"""Host test build and CTest entry point."""

from pathlib import Path

from Project import ParsePositiveInt, Project


class UnitTests(Project):
  operations = {**Project.operations, "test": "Configure, compile and run CTest"}

  def AddOptions(self, parser, operation):
    if operation != "clean":
      parser.add_argument("--catch2-source", dest="catch2Source", metavar="CATCH2_SOURCE", type=Path, help="Use an existing Catch2 checkout offline")
    if operation == "test":
      parser.add_argument("cfgName", nargs="?", choices=("debug", "release", "asan"))
      parser.add_argument("--filter", metavar="REGEX", help="CTest test-name filter")
      parser.add_argument("--test-jobs", dest="testJobs", metavar="TEST_JOBS", type=ParsePositiveInt, help="Parallel CTest jobs")

  def Run(self, args):
    name = getattr(args, "cfgName", None)
    if name and args.mode:
      raise ValueError("Choose a positional configuration or a mode flag")
    if name == "asan":
      args.asan = True
    elif name:
      args.mode = name
    return super().Run(args)

  def GetCfg(self, args):
    build, defines = super().GetCfg(args)
    if getattr(args, "catch2Source", None):
      defines.append(f"-DFETCHCONTENT_SOURCE_DIR_CATCH2={args.catch2Source.resolve()}")
    return build, defines

  def GetCmds(self, args, build, defines):
    cmds = super().GetCmds(args, build, defines)
    if args.operation == "test":
      ctest = ["ctest", "--test-dir", str(build), "--output-on-failure", "--no-tests=error"]
      if args.filter is not None:
        ctest.extend(["-R", args.filter])
      if args.testJobs:
        ctest.extend(["--parallel", str(args.testJobs)])
      cmds.append(ctest)
    return cmds


project = UnitTests("UnitTests", "fdlib", "test", asanOption="FD_TEST_ASAN")
project.contextSource = project.source / "test"

if __name__ == "__main__":
  raise SystemExit(project.Main())
