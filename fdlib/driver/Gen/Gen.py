import argparse
import sys
import traceback
from pathlib import Path

from Config import LoadCfg, LoadModule
from Drv import ResolveDrvs
from Render import GenerateManifest, Render

DRV_ROOT = Path(__file__).resolve().parents[1]
CMSIS_DIR = DRV_ROOT.parent.parent / "thirdparty/CMSIS"


def RunHook(ctx, stage):
  hook = ctx["hooks"].get(stage)
  if hook is not None:
    hook(ctx)


def Generate(source: str, name: str, output: Path):
  platform = next((p for p in ("stm32", "host") if name.startswith(p)), None)
  if platform is None:
    raise ValueError(f"Platform not supported: {name}")
  backend = DRV_ROOT / platform / "Gen"
  ctx = {
    "cfgPath": source, "outDir": output.resolve(), "device": {"name": name, "platform": platform},
    "gen": {"toolchain.cmake": None, "CMakeLists.txt": None}, "genSearchDir": [DRV_ROOT],
    "drvs": ["Drv", "System"], "error": [], "warning": [], "cmsisDir": CMSIS_DIR,
  }
  LoadModule(backend / "Dev.py", f"{platform}_dev").LoadDevMeta(ctx)
  if ctx["error"]:
    raise ValueError("; ".join(ctx["error"]))
  module = LoadModule(backend / "Gen.py", f"{platform}_gen")
  ctx["configExports"] = {}
  config = LoadCfg(source, ctx)
  ctx.update(drvCfg=config.drivers, exclude=config.exclude, hooks=config.hooks)
  ResolveDrvs(ctx, module)
  ctx["genSearchDir"].append(backend.parent)
  RunHook(ctx, "preSetup")
  module.Setup(ctx)
  RunHook(ctx, "postSetup")
  Render(ctx, module, RunHook)
  GenerateManifest(ctx)


def Main():
  parser = argparse.ArgumentParser(description="Generate ForgeDrive driver source files.")
  parser.add_argument("cfgFile", nargs="?", default="FdDrvCfg.py", help="Configuration file path or importable module name.")
  parser.add_argument("-d", "--device", type=str.lower, nargs="?", default="host", help="device used")
  parser.add_argument("-o", "--output", type=Path, default=Path("./output"), help="Output directory for generated files (relative or absolute path). Defaults to './output'.")
  args = parser.parse_args()
  try:
    Generate(args.cfgFile, args.device, args.output)
  except Exception as exc:
    print(f"Error: {exc}", file=sys.stderr)
    traceback.print_exc()
    raise SystemExit(1) from exc


if __name__ == "__main__":
  Main()
