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

Root = Path(__file__).resolve().parents[1]
StateDir = Root / ".fd"
VenvPython = Root / ".venv" / ("Scripts/python.exe" if os.name == "nt" else "bin/python")
PythonExe = str(VenvPython) if VenvPython.is_file() else sys.executable


class Project:
  buildTypes = ("debug", "release")
  operations = {"configure": "Configure a Ninja build tree", "build": "Configure and compile", "clean": "Clean compiled artifacts or delete build directories with --all"}

  def __init__(self, name, directory, buildKey, *, asanOption=None):
    self.name = name
    self.source = Root / directory
    self.buildKey = buildKey
    self.asanOption = asanOption
    if asanOption:
      self.buildTypes = (*self.buildTypes, "asan")
    self.contextSource = self.source
    self.buildRoot = Path(os.environ["FD_BUILD_ROOT"]).resolve() / buildKey if os.getenv("FD_BUILD_ROOT") else self.source / "build"

  def AddOptions(self, parser, operation):
    pass

  def Register(self, sub, operation):
    parser = sub.add_parser(operation, help=self.operations[operation])
    parser.set_defaults(handler=self.Run, operation=operation)
    mode = parser.add_mutually_exclusive_group()
    for val in ("debug", "release"):
      mode.add_argument("--" + val, dest="mode", action="store_const", const=val)
    if self.asanOption:
      parser.add_argument("--asan", action="store_true", help="Enable AddressSanitizer (Debug only)")
    if operation == "clean":
      mode.add_argument("-a", "--all", action="store_true", help="Delete all build type directories, including caches and generated files")
    if operation in ("build", "clean", "test"):
      parser.add_argument("-j", "--jobs", type=ParsePositiveInt, help="Maximum parallel compilation jobs")
    parser.add_argument("--dry-run", dest="dryRun", action="store_true", help="Print commands without running them")
    self.AddOptions(parser, operation)
    return parser

  def AddCmds(self, parser):
    parser.set_defaults(handler=lambda args: parser.print_help())
    sub = parser.add_subparsers()
    for operation in self.operations:
      self.Register(sub, operation)

  def Main(self):
    parser = argparse.ArgumentParser(description=f"Manage {self.name} builds (Debug by default).")
    self.AddCmds(parser)
    return Dispatch(parser)

  def GetCleanCandidates(self, args):
    for mode in self.buildTypes:
      yield self.buildRoot / mode

  def GetCfg(self, args):
    if self.asanOption:
      if args.asan and args.mode != "debug":
        raise ValueError("--asan requires Debug mode")
      val = "ON" if args.asan else "OFF"
      return self.buildRoot / ("asan" if args.asan else args.mode), [f"-D{self.asanOption}={val}"]
    return self.buildRoot / args.mode, []

  def GetGenCmds(self, args, build):
    return []

  def GetCmds(self, args, build, defines):
    compileCmd = ["cmake", "--build", str(build)]
    if getattr(args, "jobs", None):
      compileCmd.extend(["--parallel", str(args.jobs)])
    if args.operation == "clean":
      if not args.dryRun and not (build / "CMakeCache.txt").is_file():
        raise ValueError("No configured build tree to clean")
      return [compileCmd + ["--target", "clean"]]
    cmds = self.GetGenCmds(args, build)
    if args.operation != "generate":
      cmds.append(["cmake", "-S", str(self.source), "-B", str(build), "-G", "Ninja", f"-DCMAKE_BUILD_TYPE={args.mode.capitalize()}", "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON", *defines])
      if args.operation != "configure":
        cmds.append(compileCmd)
    return cmds

  def Run(self, args):
    if args.operation == "clean" and args.all:
      if getattr(args, "asan", False):
        raise ValueError("--all cannot be combined with --asan")
      return CleanAll([self], args)
    args.mode = args.mode or "debug"
    build, defines = self.GetCfg(args)
    if build.resolve() != build:
      raise ValueError("Refusing a redirected build directory")
    metadata = {
      "project": self.name,
      "source_dir": str(self.source),
      "build_dir": str(build),
      "device": getattr(args, "dev", None),
      "build_type": args.mode.capitalize(),
      "asan": getattr(args, "asan", False),
    }
    return Execute(args.operation, self.GetCmds(args, build, defines), metadata, GetBuildLockKey(build), args.dryRun)


def CleanAll(projects, args):
  """Remove entire build trees, including incomplete configurations."""
  cmds = []
  builds = []
  for project in projects:
    for build in project.GetCleanCandidates(args):
      if not build.is_dir():
        continue
      if build.resolve() != build:
        raise ValueError(f"Refusing redirected build directory {build}")
      builds.append(str(build))
      cmds.append(["cmake", "-E", "rm", "-rf", str(build)])
  if not builds:
    print("No build directories to delete.")
    return 0
  metadata = {"project": projects[0].name if len(projects) == 1 else "all", "build_dirs": builds, "build_type": "all", "device": getattr(args, "dev", None)}
  return Execute("clean", cmds, metadata, [GetBuildLockKey(build) for build in builds], args.dryRun)


class BusyErr(RuntimeError):
  """Another CLI operation owns a required resource."""


def GetUtcNow():
  return datetime.now(timezone.utc).isoformat()


def FormatCmd(cmd):
  return subprocess.list2cmdline(cmd) if os.name == "nt" else shlex.join(cmd)


def SaveJson(path, data):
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


def ParsePositiveInt(val):
  try:
    n = int(val)
    if n < 1:
      raise ValueError()
    return n
  except ValueError:
    raise argparse.ArgumentTypeError("must be a positive integer")


def GetBuildLockKey(buildDir):
  # Full canonical binary path, not just the project/device spelling.
  key = os.path.normcase(str(Path(buildDir).resolve()))
  return "build-" + hashlib.sha256(key.encode("utf-8")).hexdigest()[:24]


@contextmanager
def LockGate():
  """Serialize only admission to the lock set, never the builds themselves."""
  locks = StateDir / "locks"
  locks.mkdir(parents=True, exist_ok=True)
  gate = locks / ".gate"
  deadline = time.monotonic() + 5
  while True:
    try:
      gate.mkdir()
      break
    except FileExistsError:
      if time.monotonic() >= deadline:
        raise BusyErr(f"Lock admission busy or stale: {gate}")
      time.sleep(0.05)
  try:
    yield locks
  finally:
    gate.rmdir()


@contextmanager
def Acquire(key, runId, metadata):
  """Distinct build trees run concurrently; shared binding writes do not."""
  with LockGate() as locks:
    lock = locks / key
    if lock.exists():
      raise BusyErr(f"Operation already active or stale lock: {lock}")
    if key == "bindings-write":
      if (locks / "bindings-check").exists() or any(locks.glob("build-*")):
        raise BusyErr("Shared binding writes require all CLI builds/checks to finish")
    elif key.startswith("build-") or key == "bindings-check":
      if (locks / "bindings-write").exists():
        raise BusyErr("Shared middleware bindings are being regenerated")
    lock.mkdir()
    try:
      SaveJson(lock / "owner.json", {"run_id": runId, "pid": os.getpid(), "started_at": GetUtcNow(), **metadata})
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


def StopChild(proc):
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


def Invoke(cmd, log, stdio=False):
  hdr = f"\n[{Root}] {FormatCmd(cmd)}\n"
  print(hdr, end="", flush=True, file=sys.stderr if stdio else sys.stdout)
  log.write(hdr)
  log.flush()
  options = {}
  if os.name == "posix":
    options["start_new_session"] = True
  elif os.name == "nt":
    options["creationflags"] = subprocess.CREATE_NEW_PROCESS_GROUP
  if stdio:
    options["stderr"] = subprocess.PIPE
  else:
    options.update(stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
  with subprocess.Popen(cmd, cwd=Root, text=True, encoding="utf-8", errors="replace", **options) as proc:
    try:
      for line in (proc.stderr if stdio else proc.stdout):
        log.write(line)
        log.flush()
        print(line, end="", flush=True, file=sys.stderr if stdio else sys.stdout)
      return proc.wait()
    except BaseException:
      StopChild(proc)
      raise


def GetExitSts(code):
  return code if code >= 0 else 128 - code


def ReadTestSummary(path):
  """Collect CTest totals while preserving the original command status."""
  try:
    suite = ElementTree.parse(path).getroot()
    return {name: int(suite.get(name, 0)) for name in ("tests", "failures", "errors", "skipped", "disabled")}
  except (ElementTree.ParseError, OSError, ValueError) as exc:
    return {"error": str(exc)}


def RunJob(operation, cmds, metadata, key):
  runId = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ") + "-" + uuid.uuid4().hex[:12]
  with ExitStack() as locks:
    for resource in [key] if isinstance(key, str) else key:
      locks.enter_context(Acquire(resource, runId, metadata))
    runDir = StateDir / "runs" / runId
    runDir.mkdir(parents=True)
    logPath = runDir / "output.log"
    recPath = runDir / "result.json"
    junitPath = runDir / "tests.xml"
    stdio = operation == "run"
    output = sys.stderr if stdio else sys.stdout
    if stdio:
      junitPath = runDir / "junit.xml"
      cmds[-1].extend(["--xml", str(junitPath)])
    if operation == "test":
      for cmd in cmds:
        if cmd[0] == "ctest":
          cmd.extend(["--output-junit", str(junitPath)])
    res = {
      "id": runId,
      "operation": operation,
      **metadata,
      "cwd": str(Root),
      "status": "running",
      "pid": os.getpid(),
      "started_at": GetUtcNow(),
      "finished_at": None,
      "duration_s": None,
      "exit_code": None,
      "commands": cmds,
      "steps": [],
      "log": str(logPath),
    }
    start = time.monotonic()
    logPath.touch()
    SaveJson(recPath, res)
    print(f"Run: {runId}\nLive log: {logPath}", flush=True, file=output)

    code = 1
    try:
      if os.environ.get("GITHUB_OUTPUT"):
        with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as out:
          print(f"run_id={runId}", file=out)
          print(f"run_dir={runDir.relative_to(Root).as_posix()}", file=out)
      with logPath.open("a", encoding="utf-8", buffering=1) as log:
        for cmd in cmds:
          step = {"command": cmd, "started_at": GetUtcNow(), "exit_code": None, "duration_s": None}
          res["steps"].append(step)
          SaveJson(recPath, res)
          stepStart = time.monotonic()
          code = 1
          try:
            code = GetExitSts(Invoke(cmd, log, stdio))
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
            step["duration_s"] = round(time.monotonic() - stepStart, 3)
            SaveJson(recPath, res)
          if code:
            break
    except KeyboardInterrupt:
      code = 130
      print("\nInterrupted.", file=sys.stderr)
    finally:
      if junitPath.is_file():
        res["junit"] = str(junitPath)
        res["test_summary"] = ReadTestSummary(junitPath)
      res["exit_code"] = code
      res["status"] = "success" if code == 0 else "interrupted" if code == 130 else "failed"
      res["finished_at"] = GetUtcNow()
      res["duration_s"] = round(time.monotonic() - start, 3)
      SaveJson(recPath, res)
      print(f"Result: {recPath}\nExit code: {code}", flush=True, file=output)
    if code == 0 and operation in ("build", "test", "clean"):
      from Context import Update
      if operation == "clean":
        Update()
      else:
        try:
          Update(metadata["project"], Path(metadata["build_dir"]))
        except (ValueError, OSError, BusyErr) as exc:
          print(f"Context update skipped: {exc}", file=sys.stderr)
    return code


def PrintPlan(cmds, metadata):
  if metadata.get("build_dir"):
    print(f"Build directory: {metadata['build_dir']}")
  print(f"Working directory: {Root}")
  for cmd in cmds:
    print(FormatCmd(cmd))
  print("Dry run: no command executed.")
  return 0


def ReadRecords():
  directory = StateDir / "runs"
  if not directory.is_dir():
    return []
  res = []
  for path in directory.glob("*/result.json"):
    try:
      res.append((path.parent, json.loads(path.read_text(encoding="utf-8"))))
    except (OSError, ValueError):
      continue
  return sorted(res, key=lambda row: row[1].get("started_at", ""), reverse=True)


def ShowJobs(lim, asJson=False):
  rows = ReadRecords()[:lim]
  if asJson:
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


def ShowLog(runId, follow):
  rows = ReadRecords()
  chosen = next(((p, r) for p, r in rows if runId is None or r["id"] == runId), None)
  if chosen is None:
    raise ValueError("run not found; use fd.py jobs")
  directory, _ = chosen
  logPath = directory / "output.log"
  recPath = directory / "result.json"
  print(f"Log: {logPath}", file=sys.stderr)
  with logPath.open("r", encoding="utf-8", errors="replace") as log:
    while True:
      chunk = log.read(65536)
      if chunk:
        print(chunk, end="", flush=True)
        continue
      if not follow:
        return 0
      info = json.loads(recPath.read_text(encoding="utf-8"))
      if info["status"] != "running":
        print(log.read(), end="", flush=True)
        return 0
      time.sleep(0.2)


def Execute(operation, cmds, metadata, key, dryRun):
  if dryRun:
    return PrintPlan(cmds, metadata)
  return RunJob(operation, cmds, metadata, key)


def Dispatch(parser, argv=None):
  args = parser.parse_args(argv)
  if not hasattr(args, "handler"):
    parser.print_help()
    return 0
  try:
    return args.handler(args)
  except (ValueError, BusyErr, OSError) as exc:
    print(f"{parser.prog}: {exc}", file=sys.stderr)
    return 2
  except KeyboardInterrupt:
    return 130
