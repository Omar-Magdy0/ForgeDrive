#!/usr/bin/env python3
"""Discover ForgeDrive projects and run their commands."""

import argparse
import json
import sys

import Dvp
import ForgeDriveMC
import ForgeTool
import middleware
import UnitTests
from project import clean_all, dispatch, positive, show_jobs, show_log

PROJECTS = [ForgeDriveMC.project, ForgeTool.project, UnitTests.project, Dvp.project]


def list_projects(args):
  if args.json:
    print(json.dumps({p.name: {"source_dir": str(p.source), "build_root": str(p.build_root), "operations": list(p.operations)} for p in PROJECTS}, indent=2))
    return 0
  for project in PROJECTS:
    print(f"{project.name:14} {', '.join(project.operations)}")
    print(f"  python3 tools/{project.name}.py --help")
  print("Use --debug (default) or --release. ForgeTool and UnitTests also support --asan in Debug.")
  print("Dvp supports --device host (default) or --device stm32f401xc.")
  print("ForgeDriveMC requires --device PART or --device host except for clean --all.")
  return 0


def normalize(argv):
  """Keep command-first invocations working for existing scripts."""
  if not argv:
    return argv
  command, *args = argv
  if command == "test":
    return ["UnitTests", "test", *args]
  choices = [p for p in PROJECTS if command in p.operations]
  if not choices:
    return argv
  names = {alias.lower(): p.name for p in choices for alias in (p.name, p.build_key)}
  names.update({"mc": "ForgeDriveMC", "tool": "ForgeTool"})
  for index, arg in enumerate(args):
    if index and args[index - 1] in ("--device", "-j", "--jobs", "--catch2-source"):
      continue
    if arg.lower() not in names:
      continue
    args.pop(index)
    if arg in ("mc", "tool") and args and not args[0].startswith("-"):
      mode = args.pop(0)
      if arg == "mc":
        device, _, mode = mode.rpartition("-")
        args.extend(["--device", device])
      if mode not in ("debug", "release"):
        raise ValueError("Expected debug or release configuration")
      args.append("--" + mode)
    return [names[arg.lower()], command, *args]
  if command == "clean":
    return argv
  if args in (["--help"], ["-h"]):
    print(f"Usage: fd.py {{{', '.join(p.name for p in choices)}}} {command} --help")
    return None
  raise ValueError(f"{command} requires a project from {', '.join(p.name for p in choices)}")


def main():
  parser = argparse.ArgumentParser(description=__doc__, epilog="Try fd.py ForgeDriveMC build --help or fd.py UnitTests test --help.")
  sub = parser.add_subparsers(metavar="COMMAND")
  projects = sub.add_parser("list", help="List projects and configurations")
  projects.add_argument("--json", action="store_true", help="Print machine-readable project information")
  projects.set_defaults(handler=list_projects)
  for project in PROJECTS:
    group = sub.add_parser(project.name, help=", ".join(project.operations))
    project.add_commands(group)
  clean = sub.add_parser("clean", help="Delete build directories for all projects")
  clean.add_argument("-a", "--all", action="store_true", required=True, help="Delete all build type directories, including firmware builds, caches and generated files")
  clean.add_argument("-j", "--jobs", type=positive, help="Maximum parallel jobs")
  clean.add_argument("--dry-run", action="store_true", help="Preview directories without deleting them")
  clean.set_defaults(operation="clean", handler=lambda args: clean_all(PROJECTS, args))
  middleware.add_options(sub.add_parser("middleware", help="Verify or regenerate shared middleware bindings"))
  jobs = sub.add_parser("jobs", help="Show recent engineering runs")
  jobs.add_argument("--limit", type=positive, default=20)
  jobs.add_argument("--json", action="store_true", help="Print full run records")
  jobs.set_defaults(handler=lambda args: show_jobs(args.limit, args.json))
  logs = sub.add_parser("logs", help="Read a run log (latest by default)")
  logs.add_argument("run_id", nargs="?")
  logs.add_argument("-f", "--follow", action="store_true")
  logs.set_defaults(handler=lambda args: show_log(args.run_id, args.follow))
  try:
    argv = normalize(sys.argv[1:])
    return 0 if argv is None else dispatch(parser, argv)
  except ValueError as exc:
    parser.error(str(exc))


if __name__ == "__main__":
  sys.exit(main())
