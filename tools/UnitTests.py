"""Host test build and CTest entry point."""

from pathlib import Path

from project import Project, positive


class UnitTests(Project):
  operations = {**Project.operations, "test": "Configure, compile and run CTest"}

  def add_options(self, parser, operation):
    if operation != "clean":
      parser.add_argument("--catch2-source", type=Path, help="Use an existing Catch2 checkout offline")
    if operation == "test":
      parser.add_argument("configuration_name", nargs="?", choices=("debug", "release", "asan"))
      parser.add_argument("--filter", metavar="REGEX", help="CTest test-name filter")
      parser.add_argument("--test-jobs", type=positive, help="Parallel CTest jobs")

  def run(self, args):
    name = getattr(args, "configuration_name", None)
    if name and args.mode:
      raise ValueError("Choose a positional configuration or a mode flag")
    if name == "asan":
      args.asan = True
    elif name:
      args.mode = name
    return super().run(args)

  def configuration(self, args):
    build, defines = super().configuration(args)
    if getattr(args, "catch2_source", None):
      defines.append(f"-DFETCHCONTENT_SOURCE_DIR_CATCH2={args.catch2_source.resolve()}")
    return build, defines

  def commands(self, args, build, defines):
    commands = super().commands(args, build, defines)
    if args.operation == "test":
      ctest = ["ctest", "--test-dir", str(build), "--output-on-failure", "--no-tests=error"]
      if args.filter is not None:
        ctest.extend(["-R", args.filter])
      if args.test_jobs:
        ctest.extend(["--parallel", str(args.test_jobs)])
      commands.append(ctest)
    return commands


project = UnitTests("UnitTests", "test", "test", asan_option="FD_TEST_ASAN")

if __name__ == "__main__":
  raise SystemExit(project.main())
