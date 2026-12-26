#!/usr/bin/env python3
"""Discover ForgeDrive projects and run their commands."""

import argparse
import json
import sys

import Context
import Dvp
import DvpBench
import ForgeDriveMC
import ForgeTool
import Middleware
import UnitTests
from Project import CleanAll, Dispatch, ParsePositiveInt, ShowJobs, ShowLog

Projects = [ForgeDriveMC.project, ForgeTool.project, Dvp.project, DvpBench.project, UnitTests.project]


def ListProjects(args):
  if args.json:
    print(json.dumps({p.name: {"source_dir": str(p.source), "build_root": str(p.buildRoot), "operations": list(p.operations)} for p in Projects}, indent=2))
    return 0
  for project in Projects:
    print(f"{project.name:14} {', '.join(project.operations)}")
    print(f"  python3 tools/{project.name}.py --help")
  print("Use --debug (default) or --release. ForgeTool and UnitTests also support --asan in Debug.")
  print("ForgeDriveMC requires --device PART or --device host except for clean --all.")
  print("Dvp requires --device and --procedure except for clean --all. See fd.py Dvp build --help.")
  return 0


def NormalizeArgs(argv):
  """Keep command-first invocations working for existing scripts."""
  if not argv:
    return argv
  cmd, *args = argv
  if cmd == "test":
    return ["UnitTests", "test", *args]
  choices = [p for p in Projects if cmd in p.operations]
  if not choices:
    return argv
  names = {alias.lower(): p.name for p in choices for alias in (p.name, p.buildKey)}
  names.update({"mc": "ForgeDriveMC", "tool": "ForgeTool"})
  for idx, arg in enumerate(args):
    if idx and args[idx - 1] in ("--device", "--procedure", "--config", "--transport", "-j", "--jobs", "--catch2-source"):
      continue
    if arg.lower() not in names:
      continue
    args.pop(idx)
    if arg in ("mc", "tool") and args and not args[0].startswith("-"):
      mode = args.pop(0)
      if arg == "mc":
        dev, _, mode = mode.rpartition("-")
        args.extend(["--device", dev])
      if mode not in ("debug", "release"):
        raise ValueError("Expected debug or release configuration")
      args.append("--" + mode)
    return [names[arg.lower()], cmd, *args]
  if cmd == "clean":
    return argv
  if args in (["--help"], ["-h"]):
    print(f"Usage: fd.py {{{', '.join(p.name for p in choices)}}} {cmd} --help")
    return None
  raise ValueError(f"{cmd} requires a project from {', '.join(p.name for p in choices)}")


def Main():
  parser = argparse.ArgumentParser(description=__doc__, epilog="Try fd.py ForgeDriveMC build --help or fd.py UnitTests test --help.")
  sub = parser.add_subparsers(metavar="COMMAND")
  listParser = sub.add_parser("list", help="List projects and configurations")
  listParser.add_argument("--json", action="store_true", help="Print machine-readable project information")
  listParser.set_defaults(handler=ListProjects)
  Context.Register(sub.add_parser("context", help="List or select clangd compilation contexts"), Projects)
  for project in Projects:
    group = sub.add_parser(project.name, help=", ".join(project.operations))
    project.AddCmds(group)
  clean = sub.add_parser("clean", help="Delete build directories for all projects")
  clean.add_argument("-a", "--all", action="store_true", required=True, help="Delete all build type directories, including firmware builds, caches and generated files")
  clean.add_argument("-j", "--jobs", type=ParsePositiveInt, help="Maximum parallel jobs")
  clean.add_argument("--dry-run", dest="dryRun", action="store_true", help="Preview directories without deleting them")
  clean.set_defaults(operation="clean", handler=lambda args: CleanAll(Projects, args))
  Middleware.AddOptions(sub.add_parser("middleware", help="Verify or regenerate shared middleware bindings"))
  jobs = sub.add_parser("jobs", help="Show recent engineering runs")
  jobs.add_argument("--limit", dest="lim", metavar="LIMIT", type=ParsePositiveInt, default=20)
  jobs.add_argument("--json", action="store_true", help="Print full run records")
  jobs.set_defaults(handler=lambda args: ShowJobs(args.lim, args.json))
  logs = sub.add_parser("logs", help="Read a run log (latest by default)")
  logs.add_argument("runId", metavar="RUN_ID", nargs="?")
  logs.add_argument("-f", "--follow", action="store_true")
  logs.set_defaults(handler=lambda args: ShowLog(args.runId, args.follow))
  try:
    argv = NormalizeArgs(sys.argv[1:])
    return 0 if argv is None else Dispatch(parser, argv)
  except ValueError as exc:
    parser.error(str(exc))


if __name__ == "__main__":
  sys.exit(Main())
