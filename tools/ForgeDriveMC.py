"""Firmware and host simulation build entry point."""

import filecmp
import json
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path
from runpy import run_path

from Middleware import GenerateRpc
from Project import FormatCmd, Project, PythonExe, Root

McDir = Root / "ForgeDriveMC"
LibDir = Root / "fdlib"
PositionSources = ("Hall", "Encoder", "OpenLoop", "Model")


def ResolvePosition(dev):
  target = "host" if dev.startswith("host") else "nonHost"
  config = run_path(str(McDir / "FdDrvCfg.py"))
  try:
    position = config["firmwareConfig"][target]["position"]
  except (KeyError, TypeError) as exc:
    raise ValueError(f"Missing firmwareConfig[{target!r}]['position'] in FdDrvCfg.py") from exc
  if position not in PositionSources:
    raise ValueError(f"Invalid {target} position source {position!r}. Choose from {', '.join(PositionSources)}.")
  if position == "Model" and target != "host":
    raise ValueError("Model position feedback requires Host SIL")
  return position


def RunCmd(cmd):
  print(FormatCmd(list(map(str, cmd))), flush=True)
  subprocess.run(cmd, cwd=McDir, check=True)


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
  position = ResolvePosition(dev)
  print(f"Motor 1 position source: {position}", flush=True)
  build.mkdir(parents=True, exist_ok=True)
  with tempfile.TemporaryDirectory(dir=build) as tmp:
    stage = Path(tmp)
    drvs = stage / "FdDrv"
    # Keep the shared board configuration usable independently of the firmware build.
    cfg = stage / "FdDrvCfg.py"
    platform = "host" if dev.startswith("host") else "stm32"
    binding = "{}" if position in ("OpenLoop", "Model") else f"{{{position!r}: board['positionInputs'][{platform!r}][{position!r}]}}"
    cfg.write_text("from runpy import run_path\n"
                   f"board = run_path({str(McDir / 'FdDrvCfg.py')!r})\n"
                   f"drvCfg = {{**board['drvCfg'], **{binding}}}\n"
                   "hooks = board.get('hooks', {})\n"
                   "buildCfg = board.get('buildCfg', {})\n", encoding="utf-8")
    RunCmd([sys.executable, LibDir / "driver/Gen/Gen.py", cfg, "-d", dev, "-o", drvs])
    manifest = drvs / ".fd_manifest"
    data = json.loads(manifest.read_text(encoding="utf-8"))
    if data["error"]:
      raise RuntimeError(f"FDGEN reported errors: {data['error']}")
    data["generatedFiles"] = [str(build / "FdDrv" / Path(name).relative_to(drvs)) for name in data["generatedFiles"]]
    manifest.write_text(json.dumps(data, indent=4) + "\n", encoding="utf-8")
    GenerateRpc(McDir / "Fdmc/Fdmc.proto", stage, stage / "Fdmc", [LibDir / "middleware/Daq", LibDir / "middleware/FdDev"])
    (stage / "Fdmc/position.cmake").write_text(f"set(FDMC_POSITION {position})\n", encoding="utf-8")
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
    except ValueError as exc:
      sys.exit(str(exc))
    except subprocess.CalledProcessError as exc:
      sys.exit(exc.returncode)
  else:
    sys.exit(project.Main())
