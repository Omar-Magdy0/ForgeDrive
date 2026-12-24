import argparse
import importlib
import importlib.util
import re
import shutil
import traceback
import json
import sys
from pathlib import Path
from Drv import PrepareDrv
from jinja2 import Environment, FileSystemLoader, StrictUndefined, TemplateNotFound

DRV_EXTENSIONS = (".c", ".h", ".cpp")
MANIFEST_NAME = ".fd_manifest"
GEN_DIR = Path(__file__).resolve().parent
DRV_ROOT = GEN_DIR.parent
CMSIS_DIR = DRV_ROOT.parent.parent / "thirdparty/CMSIS"
FDGEN_RE = re.compile(r"^[ \t]*__FDGEN__(\w+)\s*\(([^()\n]*)\)[ \t]*;?[ \t]*(?:\r?\n|$)", re.MULTILINE)

ctx = {}
ctx["gen"] = {"toolchain.cmake": None, "CMakeLists.txt": None}
ctx["genSearchDir"] = [DRV_ROOT]
ctx["drvs"] = ["Drv", "System"]
ctx["error"] = []
ctx["warning"] = []
ctx["cmsisDir"] = CMSIS_DIR


def HasImpl(name):
  return name in ctx["drvs"] and name not in ctx["exclude"]


def RunHook(stage):
  hook = ctx.get("hooks", {}).get(stage)
  if hook is not None:
    hook(ctx)


def ResolveDrvs():
  for name in ctx["drvCfg"]:
    if not isinstance(name, str) or not re.fullmatch(r"[A-Z][A-Za-z0-9]*", name):
      raise ValueError(f"Expected a PascalCase driver module name, got {name!r}")
    if name not in ctx["drvs"]:
      ctx["drvs"].append(name)
  PrepareDrv(ctx)
  unknown = ctx["exclude"].difference(ctx["drvs"])
  if unknown:
    raise ValueError(f"Unknown driver in buildCfg.exclude: {', '.join(sorted(unknown))}")

  for drv in ctx["drvs"]:
    for ext in DRV_EXTENSIONS:
      if ext != ".h" and not HasImpl(drv):
        continue
      fileName = f"{drv}{ext}"
      ctx["gen"][fileName] = None


def ProcessDirectives(ctx, handlers):
  # Stable file order also fixes the order of callbacks sharing an IRQ.
  for file in sorted(ctx["generated"]):
    path = Path(file)
    source = path.read_text(encoding="utf-8")

    for match in FDGEN_RE.finditer(source):
      name, rawArgs = match.groups()
      loc = f"{path}:{source.count('\n', 0, match.start()) + 1}"

      handler = handlers.get(name)
      if handler is None:
        ctx.setdefault("error", []).append(f"{loc}: unknown FDGEN directive '{name}'")
        continue

      args = [arg.strip() for arg in rawArgs.split(",")]
      handler(ctx, loc, *args)


def EmitDevCmake():
  outPath = ctx["tempDir"] / "device.cmake"
  with outPath.open("w", encoding="utf-8") as out:
    for key, val in ctx["device"].items():
      cmakeKey = re.sub(r"([a-z0-9])([A-Z])", r"\1_\2", key).upper()
      out.write(f'set(DEVICE_{cmakeKey} "{str(val).upper()}")\n')
  ctx["generated"].add(str(outPath))


def GenerateDrvs():
  tempDir = ctx["outDir"] / "temp"
  ctx["tempDir"] = tempDir
  ctx["generated"] = set()
  tempDir.mkdir(parents=True, exist_ok=True)
  try:
    ctx["genSearchDir"].append(DRV_ROOT / ctx["device"]["platform"])
    genFile = DRV_ROOT / ctx["device"]["platform"] / "Gen" / "Gen.py"
    spec = importlib.util.spec_from_file_location(f"{ctx['device']['platform']}_gen", genFile)
    if spec is None or spec.loader is None:
      raise ImportError(f"Cannot load platform generator: {genFile}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    RunHook("preSetup")
    module.Setup(ctx)
    RunHook("postSetup")
    ctx["env"] = Environment(
      loader=FileSystemLoader([str(p) for p in ctx["genSearchDir"]]),
      undefined=StrictUndefined,
      keep_trailing_newline=True,
      trim_blocks=True,
      lstrip_blocks=True,
      variable_start_string="/*@",
      variable_end_string="@*/",
      block_start_string="/*@%",
      block_end_string="%@*/",
      comment_start_string="/*@#",
      comment_end_string="#@*/",
      line_statement_prefix="//@%",
      line_comment_prefix="//@#",
    )
    ctx["env"].globals["HasImpl"] = HasImpl
    if hasattr(module, "RegisterMacros"):
      module.RegisterMacros(ctx)
    for fileName, outName in ctx["gen"].items():
      outPath = tempDir / (outName or fileName)
      outPath.parent.mkdir(parents=True, exist_ok=True)
      try:
        template = ctx["env"].get_template(fileName)
      except TemplateNotFound:
        continue
      content = template.render(**ctx["drvCfg"], device=ctx["device"])
      outPath.write_text(content, encoding="utf-8")
      ctx["generated"].add(str(outPath))
    RunHook("postRender")
    if "postRender" in ctx:
      ctx["postRender"](ctx)
    if handlers := ctx.get("directives"):
      ProcessDirectives(ctx, handlers)
    RunHook("postDirectives")
    if "postDirectives" in ctx:
      ctx["postDirectives"](ctx)
    EmitDevCmake()
  except Exception:
    shutil.rmtree(tempDir, ignore_errors=True)
    raise
  # if we get here generation succeeded, we can clear anything in output path, and replace them with what is in temp
  outDir = ctx["outDir"]
  for item in outDir.iterdir():
    if item != tempDir:
      if item.is_dir():
        shutil.rmtree(item)
      else:
        item.unlink()

  for item in tempDir.iterdir():
    shutil.move(str(item), str(outDir / item.name))
  shutil.rmtree(tempDir)


def GenerateManifest():
  generatedFiles = sorted(str(ctx["outDir"] / Path(path).relative_to(ctx["tempDir"])) for path in ctx["generated"])
  manifest = {"device": ctx["device"], "generatedFiles": generatedFiles, "error": ctx["error"], "warning": ctx["warning"]}
  for i, err in enumerate(ctx["error"]):
    print(f"ERROR_{i} : {err}")
  path = ctx["outDir"] / MANIFEST_NAME
  path.write_text(json.dumps(manifest, indent=4) + "\n", encoding="utf-8")


def ResolvePlatform():
  device = ctx["device"]
  name = device["name"].strip()

  if name.startswith("stm32"):
    platform = "stm32"
  elif name.startswith("host"):
    platform = "host"
  else:
    raise Exception("Platform not supported")

  device["platform"] = platform
  devFile = DRV_ROOT / platform / "Gen" / "Dev.py"
  spec = importlib.util.spec_from_file_location(f"{platform}_gen", devFile)
  if spec is None or spec.loader is None:
    raise ImportError(f"Cannot load platform generator: {devFile}")
  module = importlib.util.module_from_spec(spec)
  spec.loader.exec_module(module)
  module.LoadDevMeta(ctx)


def LoadCfg():
  path = Path(ctx["cfgPath"])
  if path.is_file():
    spec = importlib.util.spec_from_file_location("FdDrvCfg", path)
    if spec is None or spec.loader is None:
      raise ImportError(f"Cannot load config: {path}")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
  else:
    mod = importlib.import_module(ctx["cfgPath"])
  drvCfg = getattr(mod, "drvCfg", None)
  if not isinstance(drvCfg, dict):
    raise TypeError("Configuration must define a 'drvCfg' dictionary.")
  ctx["drvCfg"] = drvCfg

  buildCfg = getattr(mod, "buildCfg", {})
  if not isinstance(buildCfg, dict):
    raise TypeError("buildCfg must be a dictionary.")
  exclude = buildCfg.get("exclude", [])
  if not isinstance(exclude, list) or not all(isinstance(name, str) for name in exclude):
    raise TypeError("buildCfg.exclude must be a list of driver names.")
  ctx["exclude"] = set(exclude)


def Main():
  parser = argparse.ArgumentParser(description="Generate ForgeDrive driver source files.")
  parser.add_argument("cfgFile", nargs="?", default="FdDrvCfg.py", help="Configuration file path or importable module name.")
  parser.add_argument("-d", "--device", type=str.lower, nargs="?", default="host", help="device used")
  parser.add_argument("-o", "--output", type=Path, default=Path("./output"), help="Output directory for generated files (relative or absolute path). Defaults to './output'.")
  args = parser.parse_args()

  try:
    ctx["cfgPath"] = args.cfgFile
    ctx["outDir"] = Path(args.output).resolve()
    ctx["device"] = {"name": args.device.lower()}
    ResolvePlatform()
    LoadCfg()
    ResolveDrvs()
    GenerateDrvs()
    GenerateManifest()

  except Exception as exc:
    print(f"Error: {exc}", file=sys.stderr)
    traceback.print_exc()
    raise SystemExit(1) from exc


if __name__ == "__main__":
  Main()
