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

from middleware import nanopb_options
from project import PYTHON, ROOT, Project, command_text

MC = ROOT / "ForgeDriveMC"
LIB = ROOT / "fdlib"
MW = LIB / "middleware"


def run(command):
  print(command_text(list(map(str, command))), flush=True)
  subprocess.run(command, cwd=MC, check=True)


def generate_rpc(stage):
  out = stage / "fdmc_generated"
  out.mkdir()
  plugin = stage / "protoc-gen-fdrpc"
  script = (MW / "Fdrpc/protoc-gen-fdrpc.py").read_text(encoding="utf-8")
  plugin.write_text(script.replace('"@Python3_EXECUTABLE@"', shlex.quote(sys.executable)), encoding="utf-8")
  plugin.chmod(0o755)
  shutil.copyfile(MW / "generated/Fdrpc_pb2.py", stage / "Fdrpc_pb2.py")
  run(["protoc", *nanopb_options(), f"--plugin=protoc-gen-fdrpc={plugin}", "-I", MC / "Fdmc", "-I", MW / "Fdrpc", "-I", MW / "Daq", f"--nanopb_out={out}", f"--fdrpc_out={out}", "Fdmc.proto"])


def publish(source, destination):
  """Keep timestamps of identical files so Ninja can reuse existing objects."""
  if destination.is_symlink():
    raise ValueError(f"Refusing redirected generation directory {destination}")
  destination.mkdir(exist_ok=True)
  generated = list(source.iterdir())
  original_names = {item.name for item in generated}
  for item in generated:
    target = destination / item.name
    if item.is_dir():
      publish(item, target)
    elif target.is_symlink() or not target.is_file() or not filecmp.cmp(item, target, shallow=False):
      item.replace(target)
  for target in destination.iterdir():
    if target.name not in original_names:
      if target.is_dir() and not target.is_symlink():
        shutil.rmtree(target)
      else:
        target.unlink()


def generate_firmware(device, build):
  build.mkdir(parents=True, exist_ok=True)
  with tempfile.TemporaryDirectory(dir=build) as tmp:
    stage = Path(tmp)
    drivers = stage / "fd_driver_gen"
    run([sys.executable, LIB / "driver/gen/generate.py", MC / "fd_driver_conf.py", "-d", device, "-o", drivers])
    manifest = drivers / ".fd_manifest"
    data = json.loads(manifest.read_text(encoding="utf-8"))
    if data["error"]:
      raise RuntimeError(f"FDGEN reported errors: {data['error']}")
    data["generated_files"] = [str(build / "fd_driver_gen" / Path(name).relative_to(drivers / "temp")) for name in data["generated_files"]]
    manifest.write_text(json.dumps(data, indent=4) + "\n", encoding="utf-8")
    generate_rpc(stage)
    for name in ("fd_driver_gen", "fdmc_generated"):
      publish(stage / name, build / name)


class ForgeDriveMC(Project):
  operations = {**Project.operations, "generate": "Generate drivers, toolchain and application bindings"}

  def add_options(self, parser, operation):
    parser.add_argument("--device", required=operation != "clean", type=str.lower, help="MCU part or host for SIL (optional with clean --all)")

  def clean_candidates(self, args):
    if getattr(args, "device", None) is not None:
      devices = [self.device_root(args.device)]
    else:
      devices = sorted(self.build_root.glob("*"))
    for device in devices:
      for mode in self.build_types:
        yield device / mode

  def device_root(self, device):
    if device is None:
      raise ValueError("Specify --device or use clean --all")
    # FDGEN determines support. Only enforce a portable directory name here.
    if not re.fullmatch(r"[a-z0-9][a-z0-9_-]*", device) or re.fullmatch(r"con|prn|aux|nul|com[1-9]|lpt[1-9]", device):
      raise ValueError("Invalid device identifier")
    return self.build_root / device

  def configuration(self, args):
    return self.device_root(args.device) / args.mode, [f"-DDEVICE={args.device}"]

  def generate(self, args, build):
    return [[PYTHON, "-u", str(Path(__file__).resolve()), "--worker", args.device, str(build)]]


project = ForgeDriveMC("ForgeDriveMC", "ForgeDriveMC", "fdmc")

if __name__ == "__main__":
  # Run under the selected Python environment and the parent job's lock.
  if len(sys.argv) == 4 and sys.argv[1] == "--worker":
    try:
      generate_firmware(sys.argv[2], Path(sys.argv[3]))
    except subprocess.CalledProcessError as exc:
      sys.exit(exc.returncode)
  else:
    sys.exit(project.main())
