"""Firmware and host simulation build entry point."""

import filecmp
import json
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from Middleware import GetNanopbOptions
from Project import FormatCmd, Project, PythonExe, Root

McDir = Root / "ForgeDriveMC"
LibDir = Root / "fdlib"
MiddlewareDir = LibDir / "middleware"


def RunCmd(cmd):
  print(FormatCmd(list(map(str, cmd))), flush=True)
  subprocess.run(cmd, cwd=McDir, check=True)


def GenerateRpc(stage):
  out = stage / "Fdmc"
  out.mkdir()
  plugin = stage / "protoc-gen-fdrpc"
  script = (MiddlewareDir / "Fdrpc/protoc-gen-fdrpc.py").read_text(encoding="utf-8")
  plugin.write_text(script.replace('"@Python3_EXECUTABLE@"', shlex.quote(sys.executable)), encoding="utf-8")
  plugin.chmod(0o755)
  shutil.copyfile(MiddlewareDir / "generated/Fdrpc_pb2.py", stage / "Fdrpc_pb2.py")
  RunCmd(["protoc", *GetNanopbOptions(), f"--plugin=protoc-gen-fdrpc={plugin}", "-I", McDir / "Fdmc", "-I", MiddlewareDir / "Fdrpc", "-I", MiddlewareDir / "Daq", f"--nanopb_out={out}", f"--fdrpc_out={out}", "Fdmc.proto"])


def Publish(source, destination):
  """Keep timestamps of identical files so Ninja can reuse existing objects."""
  if destination.is_symlink():
    raise ValueError(f"Refusing redirected generation directory {destination}")
  destination.mkdir(exist_ok=True)
  generated = list(source.iterdir())
  originalNames = {item.name for item in generated}
  for item in generated:
    tgt = destination / item.name
    if item.is_dir():
      Publish(item, tgt)
    elif tgt.is_symlink() or not tgt.is_file() or not filecmp.cmp(item, tgt, shallow=False):
      item.replace(tgt)
  for tgt in destination.iterdir():
    if tgt.name not in originalNames:
      if tgt.is_dir() and not tgt.is_symlink():
        shutil.rmtree(tgt)
      else:
        tgt.unlink()


def GenerateFirmware(dev, build):
  build.mkdir(parents=True, exist_ok=True)
  with tempfile.TemporaryDirectory(dir=build) as tmp:
    stage = Path(tmp)
    drvs = stage / "FdDrv"
    RunCmd([sys.executable, LibDir / "driver/Gen/Gen.py", McDir / "FdDrvCfg.py", "-d", dev, "-o", drvs])
    manifest = drvs / ".fd_manifest"
    data = json.loads(manifest.read_text(encoding="utf-8"))
    if data["error"]:
      raise RuntimeError(f"FDGEN reported errors: {data['error']}")
    data["generatedFiles"] = [str(build / "FdDrv" / Path(name).relative_to(drvs)) for name in data["generatedFiles"]]
    manifest.write_text(json.dumps(data, indent=4) + "\n", encoding="utf-8")
    GenerateRpc(stage)
    for name in ("FdDrv", "Fdmc"):
      Publish(stage / name, build / name)


class ForgeDriveMC(Project):
  operations = {**Project.operations, "generate": "Generate drivers, toolchain and application bindings"}

  def AddOptions(self, parser, operation):
    parser.add_argument("--device", dest="dev", metavar="DEVICE", required=operation != "clean", type=str.lower, help="MCU part or host for SIL (optional with clean --all)")

  def GetCleanCandidates(self, args):
    if getattr(args, "dev", None) is not None:
      devs = [self.GetDevRoot(args.dev)]
    else:
      devs = sorted(self.buildRoot.glob("*"))
    for dev in devs:
      for mode in self.buildTypes:
        yield dev / mode

  def GetDevRoot(self, dev):
    if dev is None:
      raise ValueError("Specify --device or use clean --all")
    # FDGEN determines support. Only enforce a portable directory name here.
    if not re.fullmatch(r"[a-z0-9][a-z0-9_-]*", dev) or re.fullmatch(r"con|prn|aux|nul|com[1-9]|lpt[1-9]", dev):
      raise ValueError("Invalid device identifier")
    return self.buildRoot / dev

  def GetCfg(self, args):
    return self.GetDevRoot(args.dev) / args.mode, [f"-DDEVICE={args.dev}"]

  def GetGenCmds(self, args, build):
    return [[PythonExe, "-u", str(Path(__file__).resolve()), "--worker", args.dev, str(build)]]


project = ForgeDriveMC("ForgeDriveMC", "ForgeDriveMC", "fdmc")

if __name__ == "__main__":
  # Run under the selected Python environment and the parent job's lock.
  if len(sys.argv) == 4 and sys.argv[1] == "--worker":
    try:
      GenerateFirmware(sys.argv[2], Path(sys.argv[3]))
    except subprocess.CalledProcessError as exc:
      sys.exit(exc.returncode)
  else:
    sys.exit(project.Main())
