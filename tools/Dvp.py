"""Build isolated driver verification procedures using the shared project runner."""

import runpy

from project import PYTHON, Project


class Dvp(Project):
  devices = ("host", "stm32f401xc")
  operations = {**Project.operations, "generate": "Generate private driver trees", "run": "Verify a running procedure over Usbxch or serial"}

  def register(self, sub, operation):
    if operation != "run":
      return super().register(sub, operation)
    parser = sub.add_parser(operation, help=self.operations[operation], allow_abbrev=False)
    runpy.run_path(str(self.source / "verify.py"))["add_options"](parser)
    return parser

  def add_options(self, parser, operation):
    parser.add_argument("--device", choices=self.devices, default="host", type=str.lower)
    if operation == "build":
      parser.add_argument("--target", metavar="dvp_NAME", help="Compile one generated procedure")
    if operation != "clean":
      parser.add_argument("--transport", choices=("usbxch",), default="usbxch")

  def configuration(self, args):
    defines = [f"-DDEVICE={args.device}"]
    if args.operation in ("build", "configure"):
      defines.append(f"-DDVP_TRANSPORT={args.transport}")
    return self.build_root / args.device / args.mode, defines

  def clean_candidates(self, args):
    devices = (args.device,) if getattr(args, "device", None) else self.devices
    for device in devices:
      for mode in self.build_types:
        yield self.build_root / device / mode

  def generate(self, args, build):
    return [[PYTHON, str(self.source / "generate.py"), "--device", args.device, "--build", str(build), "--transport", args.transport]]

  def commands(self, args, build, defines):
    commands = super().commands(args, build, defines)
    if getattr(args, "target", None):
      if not args.target.startswith("dvp_") or not args.target.isidentifier():
        raise ValueError("Expected dvp_NAME")
      commands[-1].extend(["--target", args.target])
    return commands


project = Dvp("Dvp", "Dvp", "dvp")

if __name__ == "__main__":
  raise SystemExit(project.main())
