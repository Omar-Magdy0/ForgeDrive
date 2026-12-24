"""Generate one private FDGEN tree per procedure."""
import argparse
import json
import re
import runpy
import subprocess
import sys
from pathlib import Path

from Transport import usbxch

TRANSPORTS = {"usbxch": usbxch}
GENERATOR = Path(__file__).resolve().parents[1] / "fdlib/driver/gen/generate.py"


def generate(device, build, transport="usbxch"):
  root = build.resolve() / "generated"
  if root.is_symlink():
    raise ValueError("Redirected generated directory")
  root.mkdir(parents=True, exist_ok=True)
  if any((root / name).is_symlink() for name in ("targets.cmake", "toolchain.cmake", "selection.cmake")):
    raise ValueError("Redirected generated metadata")
  targets = []
  names = set()
  toolchain = None
  for module in sorted(Path(__file__).parent.glob("*/config.py")):
    for name, code, settings in runpy.run_path(str(module))["procedures"](device, transport):
      if not module.parent.name.isidentifier() or not re.fullmatch(r"[A-Za-z0-9_-]{1,57}", code):
        raise ValueError(f"Invalid module or procedure code for {name}")
      if not name.isidentifier() or name in names:
        raise ValueError(f"Invalid or duplicate target {name}")
      names.add(name)
      output = root / name
      settings.setdefault("drv", {})["standalone"] = True
      settings.setdefault("systick", {})
      TRANSPORTS[transport].configure(settings)
      render(device, output, settings)
      content = (output / "toolchain.cmake").read_bytes()
      if toolchain is not None and toolchain != content:
        raise ValueError("Incompatible toolchains in one device build")
      toolchain = content
      targets.append(f"add_procedure({module.parent.name} {name} {code})")
  if not targets:
    raise ValueError("No procedures for selected device")
  (root / "toolchain.cmake").write_bytes(toolchain)
  (root / "selection.cmake").write_text(f"set(generated_transport {transport})\n")
  (root / "targets.cmake").write_text("\n".join(targets) + "\n")


def render(device, output, settings):
  config = output.with_suffix(".py")
  if output.is_symlink() or config.is_symlink() or (output / "temp").is_symlink():
    raise ValueError("Redirected generation path")
  if output.exists() and any(output.iterdir()) and not (output / ".fd_manifest").is_file():
    raise ValueError(f"Refusing to replace unrecognized directory {output}")
  config.write_text(f"config = {settings!r}\n")
  subprocess.run([sys.executable, GENERATOR, config, "-d", device, "-o", output], check=True)
  manifest = output / ".fd_manifest"
  data = json.loads(manifest.read_text())
  if data["error"]:
    raise ValueError(data["error"])
  for warning in data["warning"]:
    print("FDGEN warning:", warning)
  data["generated_files"] = [str(output / Path(path).relative_to(output / "temp")) for path in data["generated_files"]]
  manifest.write_text(json.dumps(data, indent=2) + "\n")


if __name__ == "__main__":
  parser = argparse.ArgumentParser(description=__doc__)
  parser.add_argument("--device", required=True, choices=("host", "stm32f401xc"))
  parser.add_argument("--build", required=True, type=Path)
  parser.add_argument("--transport", choices=TRANSPORTS, default="usbxch")
  args = parser.parse_args()
  generate(args.device, args.build, args.transport)
