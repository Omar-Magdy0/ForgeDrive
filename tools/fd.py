#!/usr/bin/env python3
"""ForgeDrive engineering CLI. Native CMake/Ninja, no presets required."""

import argparse
from contextlib import contextmanager
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import signal
import subprocess
import sys
import time
import uuid

ROOT = Path(__file__).resolve().parents[1]
STATE = ROOT / ".fd"
PROJECTS = {
    "fdmc": "ForgeDriveMC",
    "fdtool": "ForgeTool",
    "test": "test",
}


class BusyError(RuntimeError):
    """Another CLI operation owns a required resource."""


def utc_now():
    return datetime.now(timezone.utc).isoformat()


def command_text(command):
    return (subprocess.list2cmdline(command) if os.name == "nt"
            else shlex.join(command))


def save_json(path, data):
    """Publish complete records so readers never see a partial JSON write."""
    tmp = path.with_suffix(".tmp")
    tmp.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
    # Windows readers can briefly hold the destination open.
    for attempt in range(5):
        try:
            tmp.replace(path)
            return
        except PermissionError:
            if attempt == 4:
                raise
            time.sleep(0.05)


def positive(value):
    try:
        n = int(value)
        if n < 1:
            raise ValueError()
        return n
    except ValueError:
        raise argparse.ArgumentTypeError("must be a positive integer")


def target_options(parser, project_arg=True, *, jobs=True):
    if project_arg:
        parser.add_argument("project", choices=PROJECTS)
        parser.add_argument("--device", metavar="PART",
                            help="MC target, e.g. stm32f401xc or host (required for fdmc)")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--debug", dest="mode", action="store_const",
                      const="debug", help="Debug configuration (default)")
    mode.add_argument("--release", dest="mode", action="store_const",
                      const="release", help="Release configuration")
    parser.set_defaults(mode="debug")
    parser.add_argument("--asan", action="store_true",
                        help="AddressSanitizer, host test project only")
    if jobs:
        parser.add_argument("-j", "--jobs", type=positive,
                            help="Maximum parallel compilation jobs")
    parser.add_argument("--dry-run", action="store_true",
                        help="Print commands without executing or changing files")


def target_config(args):
    """Resolve only configuration and paths; FDGEN determines MCU support."""
    project = args.project
    src = ROOT / PROJECTS[project]
    device = getattr(args, "device", None)
    mode = args.mode

    if project == "fdmc":
        if not device:
            raise ValueError("fdmc requires --device PART (use --device host for SIL)")
        # Validate a safe path component, not a hardcoded support registry.
        device = device.strip().lower()
        if not re.fullmatch(r"[a-z0-9][a-z0-9_-]*", device):
            raise ValueError("invalid device identifier")
        # Reject Windows-reserved path names as well as traversal characters.
        if re.fullmatch(r"con|prn|aux|nul|com[1-9]|lpt[1-9]", device):
            raise ValueError("invalid device directory name")
    elif device is not None:
        raise ValueError("--device applies only to fdmc")

    if args.asan and (project != "test" or mode != "debug"):
        raise ValueError("--asan requires the test project and Debug mode")

    if project == "fdmc":
        build = src / "build" / device / mode
    else:
        build = src / "build" / ("asan" if args.asan else mode)

    # No output may escape the intended project build subtree (including symlinks).
    base = (src / "build").resolve()
    build = build.resolve()
    if base not in build.parents:
        raise ValueError("build directory escapes the project build root")

    return {
        "project": project,
        "source_dir": str(src),
        "build_dir": str(build),
        "device": device,
        "build_type": mode.capitalize(),
        "asan": args.asan,
    }


def cmake_commands(config, operation, jobs=None, pattern=None, test_jobs=None):
    build = config["build_dir"]
    configure = [
        "cmake", "-S", config["source_dir"], "-B", build,
        "-G", "Ninja",
        f"-DCMAKE_BUILD_TYPE={config['build_type']}",
        "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
    ]
    if config["project"] == "fdmc":
        configure.append(f"-DDEVICE={config['device']}")
    if config["project"] == "test":
        configure.append("-DFD_TEST_ASAN=" + ("ON" if config["asan"] else "OFF"))

    compile_cmd = ["cmake", "--build", build]
    if jobs is not None:
        compile_cmd.extend(["--parallel", str(jobs)])

    if operation == "configure":
        return [configure]
    if operation == "clean":
        return [compile_cmd + ["--target", "clean"]]
    if operation == "build":
        return [configure, compile_cmd]
    if operation == "test":
        ctest = ["ctest", "--test-dir", build, "--output-on-failure",
                 "--no-tests=error"]
        if pattern is not None:
            ctest.extend(["-R", pattern])
        if test_jobs is not None:
            ctest.extend(["--parallel", str(test_jobs)])
        return [configure, compile_cmd, ctest]
    raise ValueError(f"unknown operation: {operation}")


def build_lock_key(build_dir):
    # Full canonical binary path, not just the project/device spelling.
    key = os.path.normcase(str(Path(build_dir).resolve()))
    return "build-" + hashlib.sha256(key.encode("utf-8")).hexdigest()[:24]


@contextmanager
def lock_gate():
    """Serialize only admission to the lock set, never the builds themselves."""
    locks = STATE / "locks"
    locks.mkdir(parents=True, exist_ok=True)
    gate = locks / ".gate"
    deadline = time.monotonic() + 5
    while True:
        try:
            gate.mkdir()
            break
        except FileExistsError:
            if time.monotonic() >= deadline:
                raise BusyError(f"Lock admission busy or stale: {gate}")
            time.sleep(0.05)
    try:
        yield locks
    finally:
        gate.rmdir()


@contextmanager
def acquire(key, run_id, metadata):
    """Distinct build trees run concurrently; shared binding writes do not."""
    with lock_gate() as locks:
        lock = locks / key
        if lock.exists():
            raise BusyError(f"Operation already active or stale lock: {lock}")
        if key == "bindings-write":
            if (locks / "bindings-check").exists() or any(locks.glob("build-*")):
                raise BusyError("Shared binding writes require all CLI builds/checks to finish")
        elif key.startswith("build-") or key == "bindings-check":
            if (locks / "bindings-write").exists():
                raise BusyError("Shared middleware bindings are being regenerated")
        lock.mkdir()
        try:
            save_json(lock / "owner.json", {
                "run_id": run_id, "pid": os.getpid(), "started_at": utc_now(),
                **metadata,
            })
        except BaseException:
            (lock / "owner.tmp").unlink(missing_ok=True)
            lock.rmdir()
            raise

    try:
        yield
    finally:
        # Admission holds the gate when creating a lock. Removing a completed
        # lock needs no gate: a concurrent admission can only conservatively fail.
        (lock / "owner.json").unlink(missing_ok=True)
        lock.rmdir()


def stop_child(proc):
    """Best-effort cancellation of the command and its process group."""
    if os.name == "posix":
        try:
            os.killpg(proc.pid, signal.SIGTERM)
        except ProcessLookupError:
            pass
    elif proc.poll() is None:
        try:
            proc.send_signal(signal.CTRL_BREAK_EVENT)
        except (OSError, ValueError):
            proc.terminate()
    try:
        proc.wait(timeout=5)
    except subprocess.TimeoutExpired:
        if os.name == "posix":
            try:
                os.killpg(proc.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
        else:
            proc.kill()
        proc.wait()


def invoke(command, log):
    header = f"\n[{ROOT}] {command_text(command)}\n"
    print(header, end="", flush=True)
    log.write(header)
    log.flush()

    options = {}
    if os.name == "posix":
        options["start_new_session"] = True
    elif os.name == "nt":
        options["creationflags"] = subprocess.CREATE_NEW_PROCESS_GROUP

    with subprocess.Popen(
        command, cwd=ROOT,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        text=True, encoding="utf-8", errors="replace",
        **options,
    ) as proc:
        try:
            for line in proc.stdout:
                log.write(line)
                log.flush()
                print(line, end="", flush=True)
            return proc.wait()
        except BaseException:
            stop_child(proc)
            raise


def exit_status(code):
    return code if code >= 0 else 128 - code


def run_job(operation, commands, metadata, key):
    run_id = (
        datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ") +
        "-" + uuid.uuid4().hex[:12]
    )
    with acquire(key, run_id, metadata):
        run_dir = STATE / "runs" / run_id
        run_dir.mkdir(parents=True)
        log_path = run_dir / "output.log"
        record_path = run_dir / "result.json"
        if operation == "test":
            for command in commands:
                if command[0] == "ctest": command.extend(["--output-junit", str((run_dir / "tests.xml").resolve())])
        result = {
            "id": run_id, "operation": operation,
            **metadata, "cwd": str(ROOT),
            "status": "running", "pid": os.getpid(),
            "started_at": utc_now(), "finished_at": None,
            "duration_s": None, "exit_code": None,
            "commands": commands, "steps": [], "log": str(log_path),
        }
        start = time.monotonic()
        log_path.touch()
        save_json(record_path, result)
        print(f"Run: {run_id}\nLive log: {log_path}", flush=True)

        code = 1
        try:
            with log_path.open("a", encoding="utf-8", buffering=1) as log:
                for command in commands:
                    step = {"command": command, "started_at": utc_now(),
                            "exit_code": None, "duration_s": None}
                    result["steps"].append(step)
                    save_json(record_path, result)
                    step_start = time.monotonic()
                    code = 1
                    try:
                        code = exit_status(invoke(command, log))
                    except KeyboardInterrupt:
                        code = 130
                        raise
                    except OSError as exc:
                        code = 1
                        msg = f"Cannot execute command: {exc}"
                        log.write(msg + "\n")
                        print(msg, file=sys.stderr)
                        step["error"] = msg
                    finally:
                        step["exit_code"] = code
                        step["duration_s"] = round(time.monotonic() - step_start, 3)
                        save_json(record_path, result)
                    if code:
                        break
        except KeyboardInterrupt:
            code = 130
            print("\nInterrupted.", file=sys.stderr)
        finally:
            result["exit_code"] = code
            result["status"] = ("success" if code == 0 else
                                "interrupted" if code == 130 else "failed")
            result["finished_at"] = utc_now()
            result["duration_s"] = round(time.monotonic() - start, 3)
            save_json(record_path, result)
            print(f"Result: {record_path}\nExit code: {code}", flush=True)
        return code


def print_plan(commands, metadata):
    if metadata.get("build_dir"):
        print(f"Build directory: {metadata['build_dir']}")
    print(f"Working directory: {ROOT}")
    for cmd in commands:
        print(command_text(cmd))
    print("Dry run: no command executed.")
    return 0


def records():
    directory = STATE / "runs"
    if not directory.is_dir():
        return []
    result = []
    for path in sorted(directory.glob("*/result.json"), reverse=True):
        try:
            result.append((path.parent, json.loads(path.read_text(encoding="utf-8"))))
        except (OSError, ValueError):
            continue
    return result


def show_jobs(limit):
    rows = records()[:limit]
    if not rows:
        print("No recorded engineering runs.")
        return 0
    for _, info in rows:
        subject = "/".join(str(x) for x in (
            info.get("project"), info.get("device"), info.get("build_type")
        ) if x)
        elapsed = info.get("duration_s")
        elapsed = f"{elapsed:.2f}s" if elapsed is not None else "-"
        print(f"{info['id']}  {info['status']:11s}  {info['operation']:10s}"
              f" {subject:30s}  exit={info.get('exit_code')}  {elapsed}")
    return 0


def show_log(run_id, follow):
    rows = records()
    chosen = next(((p, r) for p, r in rows
                   if run_id is None or r["id"] == run_id), None)
    if chosen is None:
        raise ValueError("run not found; use fd.py jobs")
    directory, _ = chosen
    log_path = directory / "output.log"
    record_path = directory / "result.json"
    print(f"Log: {log_path}", file=sys.stderr)
    with log_path.open("r", encoding="utf-8", errors="replace") as log:
        while True:
            chunk = log.read(65536)
            if chunk:
                print(chunk, end="", flush=True)
                continue
            if not follow:
                return 0
            info = json.loads(record_path.read_text(encoding="utf-8"))
            if info["status"] != "running":
                print(log.read(), end="", flush=True)
                return 0
            time.sleep(0.2)


def main():
    parser = argparse.ArgumentParser(
        description=__doc__,
        epilog="Examples: fd.py build fdmc --device stm32f401xc --release; "
               "fd.py build fdmc --device host; fd.py test --asan; "
               "fd.py bindings --write",
    )
    sub = parser.add_subparsers(dest="operation", metavar="COMMAND")
    sub.add_parser("help", help="Show this help")
    sub.add_parser("list", help="List supported CLI projects and configurations")

    for operation, desc in [
        ("configure", "Configure a CMake build tree"),
        ("build", "Configure and build a project"),
        ("clean", "Clean compiled artifacts without deleting the CMake cache"),
    ]:
        target_options(sub.add_parser(operation, help=desc),
                       jobs=operation != "configure")

    test = sub.add_parser("test", help="Configure, build and run host unit tests")
    target_options(test, project_arg=False)
    test.add_argument("--filter", metavar="REGEX", help="CTest test-name filter")
    test.add_argument("--test-jobs", type=positive, help="Parallel CTest jobs")

    bindings = sub.add_parser("bindings", help="Verify or regenerate shared bindings")
    bindings.add_argument("--write", action="store_true", help="Update tracked bindings")
    bindings.add_argument("--dry-run", action="store_true")
    jobs = sub.add_parser("jobs", help="Show recent engineering execution records")
    jobs.add_argument("--limit", type=positive, default=20)
    logs = sub.add_parser("logs", help="Read an execution log (latest by default)")
    logs.add_argument("run_id", nargs="?")
    logs.add_argument("-f", "--follow", action="store_true",
                      help="Follow a running job until completion")

    args = parser.parse_args()
    operation = args.operation
    if operation in (None, "help"):
        parser.print_help()
        return 0
    if operation == "list":
        print("fdmc    ForgeDriveMC  --device PART|host   --debug|--release")
        print("fdtool  ForgeTool                          --debug|--release")
        print("test  test                               --debug|--release|--asan")
        print("\nMCU support is determined by FDGEN, not by this CLI.")
        print("Use fd.py COMMAND --help for arguments.")
        return 0

    try:
        if operation == "jobs":
            return show_jobs(args.limit)
        if operation == "logs":
            return show_log(args.run_id, args.follow)

        if operation == "bindings":
            mode = "write" if args.write else "check"
            commands = [[sys.executable, "-u", str(ROOT / "tools" / "generate_bindings.py")]]
            if args.write:
                commands[0].append("--write")
            metadata = {"binding_mode": mode}
            key = f"bindings-{mode}"
        else:
            if operation == "test":
                args.project = "test"
            metadata = target_config(args)
            commands = cmake_commands(
                metadata, operation, getattr(args, "jobs", None),
                getattr(args, "filter", None), getattr(args, "test_jobs", None),
            )
            key = build_lock_key(metadata["build_dir"])

        if args.dry_run:
            return print_plan(commands, metadata)

        if operation != "bindings":
            if not (Path(metadata["source_dir"]) / "CMakeLists.txt").is_file():
                raise ValueError(f"No CMakeLists.txt in {metadata['source_dir']}")
            if operation == "clean" and not (Path(metadata["build_dir"]) / "CMakeCache.txt").is_file():
                raise ValueError("No configured build tree to clean; select an existing configuration")
        elif not (ROOT / "tools" / "generate_bindings.py").is_file():
            raise ValueError("Missing tools/generate_bindings.py")

        return run_job(operation, commands, metadata, key)
    except (ValueError, BusyError, OSError) as exc:
        print(f"fd: {exc}", file=sys.stderr)
        return 2
    except KeyboardInterrupt:
        return 130


if __name__ == "__main__":
    sys.exit(main())
