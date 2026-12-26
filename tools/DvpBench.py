"""Build and run the desktop DVP verifier."""

from Project import Project, ParsePositiveInt


class DvpBench(Project):
  operations = {**Project.operations, "test": "Build and run CTest", "run": "Verify a DUT over TCP or Usbxch"}

  def AddOptions(self, parser, operation):
    if operation == "run":
      parser.add_argument("--transport", choices=("tcp", "usbxch"), default="tcp")
      parser.add_argument("--host", default="127.0.0.1")
      parser.add_argument("--port", type=ParsePositiveInt, default=5001)
      parser.add_argument("--serial", default="")

  def GetCmds(self, args, build, defines):
    if args.operation == "run":
      return [[str(build / self.name), "--transport", args.transport, "--host", args.host,
               "--port", str(args.port), "--serial", args.serial]]
    cmds = super().GetCmds(args, build, defines)
    if args.operation == "test":
      cmds.append(["ctest", "--test-dir", str(build), "--output-on-failure", "--no-tests=error"])
    return cmds


project = DvpBench("DvpBench", "DvpBench", "bench")

if __name__ == "__main__":
  raise SystemExit(project.Main())
