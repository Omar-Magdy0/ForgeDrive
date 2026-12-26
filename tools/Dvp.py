"""Build one embedded driver verification procedure."""

import json
import re
import sys
from pathlib import Path

from Project import Project, PythonExe, Root


def Device(value):
  dev = value.lower()
  if not re.fullmatch(r"[a-z0-9][a-z0-9_-]*", dev) or re.fullmatch(r"con|prn|aux|nul|com[1-9]|lpt[1-9]", dev):
    raise ValueError("Invalid device identifier")
  return dev


class Dvp(Project):
  operations = {**Project.operations, "generate": "Generate procedure drivers and toolchain"}

  def AddOptions(self, parser, operation):
    procedures = [p.stem.removeprefix("Pcd_") for p in (self.source / "Pcd").glob("Pcd_*.cpp")]
    parser.add_argument("--device", dest="dev", type=Device, required=operation != "clean", help="MCU part or host for SIL")
    parser.add_argument("--procedure", choices=sorted(procedures), required=operation != "clean")
    if operation != "clean":
      parser.add_argument("--config", type=Path, help="Python file adding or overriding commonCfg modules or replacing drvCfg or IoPort")
      parser.add_argument("--transport", default="usbxch", help="usbxch or a source file implementing the five Io primitives")

  def GetCfg(self, args):
    if not args.dev or not args.procedure:
      raise ValueError("Specify --device and --procedure or use clean --all")
    build = self.buildRoot / args.dev / args.procedure / args.mode
    if args.operation == "clean":
      return build, []
    source = self.source / "Io.cpp" if args.transport == "usbxch" else Path(args.transport).resolve()
    if not source.is_file():
      raise ValueError(f"Missing transport implementation: {source}")
    return build, [f"-DDVP_PROCEDURE={args.procedure}", f"-DDVP_IO_SOURCE={source}"]

  def GetCleanCandidates(self, args):
    dev = getattr(args, "dev", None) or "*"
    name = getattr(args, "procedure", None) or "*"
    for procedure in self.buildRoot.glob(f"{dev}/{name}"):
      for mode in self.buildTypes:
        yield procedure / mode

  def GetGenCmds(self, args, build):
    out = build / "FdDrv"
    platform = next((p.parent.name for p in (self.source / "platform").glob("*/FdDrvCfg.py") if args.dev.startswith(p.parent.name)), None)
    if not platform:
      raise ValueError(f"No DVP platform defaults for {args.dev}")
    config = args.config.resolve() if args.config else ""
    env = ["cmake", "-E", "env", f"DVP_PLATFORM={platform}", f"DVP_PROCEDURE={args.procedure}", f"DVP_CONFIG={config}"]
    return [
      [*env, PythonExe, str(Root / "fdlib/driver/Gen/Gen.py"), str(self.source / "FdDrvCfg.py"), "-d", args.dev, "-o", str(out)],
      [PythonExe, str(Path(__file__).resolve()), "--check", str(out / ".fd_manifest")],
    ]


project = Dvp("Dvp", "Dvp", "dvp")

if __name__ == "__main__":
  if len(sys.argv) == 3 and sys.argv[1] == "--check":
    manifest = json.loads(Path(sys.argv[2]).read_text(encoding="utf-8"))
    for warning in manifest["warning"]:
      print(warning, file=sys.stderr)
    if manifest["error"]:
      sys.exit(f"FDGEN reported errors: {manifest['error']}")
  else:
    sys.exit(project.Main())
