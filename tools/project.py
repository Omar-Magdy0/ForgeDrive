"""Shared CMake commands, job execution, locks and run history."""

import argparse
import hashlib
import json
import os
import shlex
import signal
import subprocess
import sys
import time
import uuid
from contextlib import ExitStack, contextmanager
from datetime import datetime, timezone
from pathlib import Path
from xml.etree import ElementTree

ROOT = Path(__file__).resolve().parents[1]
STATE = ROOT / ".fd"
VENV_PYTHON = ROOT / ".venv" / ("Scripts/python.exe" if os.name == "nt" else "bin/python")
PYTHON = str(VENV_PYTHON) if VENV_PYTHON.is_file() else sys.executable


class Project:
  build_types = ("debug", "release")
  operations = {"configure": "Configure a Ninja build tree", "build": "Configure and compile", "clean": "Clean compiled artifacts or delete build directories with --all"}

  def __init__(self, name, directory, build_key, *, asan_option=None):
    self.name = name
    self.source = ROOT / directory
    self.build_key = build_key
    self.asan_option = asan_option
    if asan_option:
      self.build_types = (*self.build_types, "asan")
    self.build_root = Path(os.environ["FD_BUILD_ROOT"]).resolve() / build_key if os.getenv("FD_BUILD_ROOT") else self.source / "build"

  def add_options(self, parser, operation):
    pass

  def register(self, sub, operation):
    parser = sub.add_parser(operation, help=self.operations[operation])
    parser.set_defaults(handler=self.run, operation=operation)
    mode = parser.add_mutually_exclusive_group()
    for value in ("debug", "release"):
      mode.add_argument("--" + value, dest="mode", action="store_const", const=value)
    if self.asan_option:
      parser.add_argument("--asan", action="store_true", help="Enable AddressSanitizer (Debug only)")
    if operation == "clean":
      mode.add_argument("-a", "--all", action="store_true", help="Delete all build type directories, including caches and generated files")
    if operation in ("build", "clean", "test"):
      parser.add_argument("-j", "--jobs", type=positive, help="Maximum parallel compilation jobs")
    parser.add_argument("--dry-run", action="store_true", help="Print commands without running them")
    self.add_options(parser, operation)
    return parser

  def add_commands(self, parser):
    parser.set_defaults(handler=lambda args: parser.print_help())
    sub = parser.add_subparsers()
    for operation in self.operations:
      self.register(sub, operation)

  def main(self):
    parser = argparse.ArgumentParser(description=f"Manage {self.name} builds (Debug by default).")
    self.add_commands(parser)
    return dispatch(parser)

  def clean_candidates(self, args):
    for mode in self.build_types:
      yield self.build_root / mode

  def configuration(self, args):
    if self.asan_option:
      if args.asan and args.mode != "debug":
        raise ValueError("--asan requires Debug mode")
      value = "ON" if args.asan else "OFF"
      return self.build_root / ("asan" if args.asan else args.mode), [f"-D{self.asan_option}={value}"]
    return self.build_root / args.mode, []

  def generate(self, args, build):
    return []

  def commands(self, args, build, defines):
    compile_cmd = ["cmake", "--build", str(build)]
    if getattr(args, "jobs", None):
      compile_cmd.extend(["--parallel", str(args.jobs)])
    if args.operation == "clean":
      if not args.dry_run and not (build / "CMakeCache.txt").is_file():
        raise ValueError("No configured build tree to clean")
      return [compile_cmd + ["--target", "clean"]]
    commands = self.generate(args, build)
    if args.operation != "generate":
      commands.append(["cmake", "-S", str(self.source), "-B", str(build), "-G", "Ninja", f"-DCMAKE_BUILD_TYPE={args.mode.capitalize()}", "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON", *defines])
      if args.operation != "configure":
        commands.append(compile_cmd)
    return commands

  def run(self, args):
    if args.operation == "clean" and args.all:
      if getattr(args, "asan", False):
        raise ValueError("--all cannot be combined with --asan")
      return clean_all([self], args)
    args.mode = args.mode or "debug"
    build, defines = self.configuration(args)
    if build.resolve() != build:
      raise ValueError("Refusing a redirected build directory")
    metadata = {
      "project": self.name,
      "source_dir": str(self.source),
      "build_dir": str(build),
      "device": getattr(args, "device", None),
      "build_type": args.mode.capitalize(),
      "asan": getattr(args, "asan", False),
    }
    return execute(args.operation, self.commands(args, build, defines), metadata, build_lock_key(build), args.dry_run)


def clean_all(projects, args):
  """Remove entire build trees, including incomplete configurations."""
  commands = []
  builds = []
  for project in projects:
    for build in project.clean_candidates(args):
      if not build.is_dir():
        continue
      if build.resolve() != build:
        raise ValueError(f"Refusing redirected build directory {build}")
      builds.append(str(build))
      commands.append(["cmake", "-E", "rm", "-rf", str(build)])
  if not builds:
    print("No build directories to delete.")
    return 0
  metadata = {"project": projects[0].name if len(projects) == 1 else "all", "build_dirs": builds, "build_type": "all", "device": getattr(args, "device", None)}
  return execute("clean", commands, metadata, [build_lock_key(build) for build in builds], args.dry_run)


class BusyError(RuntimeError):
  """Another CLI operation owns a required resource."""


def utc_now():
  return datetime.now(timezone.utc).isoformat()


def command_text(command):
  return subprocess.list2cmdline(command) if os.name == "nt" else shlex.join(command)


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
      save_json(lock / "owner.json", {"run_id": run_id, "pid": os.getpid(), "started_at": utc_now(), **metadata})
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
  with subprocess.Popen(command, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace", **options) as proc:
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


def test_summary(path):
  """Collect CTest totals while preserving the original command status."""
  try:
    suite = ElementTree.parse(path).getroot()
    return {name: int(suite.get(name, 0)) for name in ("tests", "failures", "errors", "skipped", "disabled")}
  except (ElementTree.ParseError, OSError, ValueError) as exc:
    return {"error": str(exc)}


def run_job(operation, commands, metadata, key):
  run_id = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ") + "-" + uuid.uuid4().hex[:12]
  with ExitStack() as locks:
    for resource in [key] if isinstance(key, str) else key:
      locks.enter_context(acquire(resource, run_id, metadata))
    run_dir = STATE / "runs" / run_id
    run_dir.mkdir(parents=True)
    log_path = run_dir / "output.log"
    record_path = run_dir / "result.json"
    junit = run_dir / "tests.xml"
    if operation == "test":
      for command in commands:
        if command[0] == "ctest":
          command.extend(["--output-junit", str(junit)])
    result = {
      "id": run_id,
      "operation": operation,
      **metadata,
      "cwd": str(ROOT),
      "status": "running",
      "pid": os.getpid(),
      "started_at": utc_now(),
      "finished_at": None,
      "duration_s": None,
      "exit_code": None,
      "commands": commands,
      "steps": [],
      "log": str(log_path),
    }
    start = time.monotonic()
    log_path.touch()
    save_json(record_path, result)
    print(f"Run: {run_id}\nLive log: {log_path}", flush=True)

    code = 1
    try:
      if os.environ.get("GITHUB_OUTPUT"):
        with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as output:
          print(f"run_id={run_id}", file=output)
          print(f"run_dir={run_dir.relative_to(ROOT).as_posix()}", file=output)
      with log_path.open("a", encoding="utf-8", buffering=1) as log:
        for command in commands:
          step = {"command": command, "started_at": utc_now(), "exit_code": None, "duration_s": None}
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
      if junit.is_file():
        result["junit"] = str(junit)
        result["test_summary"] = test_summary(junit)
      result["exit_code"] = code
      result["status"] = "success" if code == 0 else "interrupted" if code == 130 else "failed"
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
  for path in directory.glob("*/result.json"):
    try:
      result.append((path.parent, json.loads(path.read_text(encoding="utf-8"))))
    except (OSError, ValueError):
      continue
  return sorted(result, key=lambda row: row[1].get("started_at", ""), reverse=True)


def show_jobs(limit, as_json=False):
  rows = records()[:limit]
  if as_json:
    print(json.dumps([info for _, info in rows], indent=2))
    return 0
  if not rows:
    print("No recorded engineering runs.")
    return 0
  for _, info in rows:
    subject = "/".join(str(x) for x in (info.get("project"), info.get("device"), info.get("build_type")) if x)
    elapsed = info.get("duration_s")
    elapsed = f"{elapsed:.2f}s" if elapsed is not None else "-"
    print(f"{info['id']}  {info['status']:11s}  {info['operation']:10s} {subject:30s}  exit={info.get('exit_code')}  {elapsed}")
  return 0


def show_log(run_id, follow):
  rows = records()
  chosen = next(((p, r) for p, r in rows if run_id is None or r["id"] == run_id), None)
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


def execute(operation, commands, metadata, key, dry_run):
  if dry_run:
    return print_plan(commands, metadata)
  return run_job(operation, commands, metadata, key)


def dispatch(parser, argv=None):
  args = parser.parse_args(argv)
  if not hasattr(args, "handler"):
    parser.print_help()
    return 0
  try:
    return args.handler(args)
  except (ValueError, BusyError, OSError) as exc:
    print(f"{parser.prog}: {exc}", file=sys.stderr)
    return 2
  except KeyboardInterrupt:
    return 130
