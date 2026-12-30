import json
import re
import shutil
from pathlib import Path

from jinja2 import Environment, FileSystemLoader, StrictUndefined, TemplateNotFound

MANIFEST_NAME = ".fd_manifest"
FDGEN_RE = re.compile(r"^[ \t]*__FDGEN__(\w+)\s*\(([^()\n]*)\)[ \t]*;?[ \t]*(?:\r?\n|$)", re.MULTILINE)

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


def EmitDevCmake(ctx):
  outPath = ctx["tempDir"] / "device.cmake"
  with outPath.open("w", encoding="utf-8") as out:
    for key, val in ctx["device"].items():
      cmakeKey = re.sub(r"([a-z0-9])([A-Z])", r"\1_\2", key).upper()
      out.write(f'set(DEVICE_{cmakeKey} "{str(val).upper()}")\n')
  ctx["generated"].add(str(outPath))


def Render(ctx, module, RunHook):
  tempDir = ctx["outDir"] / "temp"
  ctx["tempDir"] = tempDir
  ctx["generated"] = set()
  tempDir.mkdir(parents=True, exist_ok=False)
  try:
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
    ctx["env"].globals["HasImpl"] = lambda name: name in ctx["drvs"] and name not in ctx["exclude"]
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
    RunHook(ctx, "postRender")
    if "postRender" in ctx:
      ctx["postRender"](ctx)
    if handlers := ctx.get("directives"):
      ProcessDirectives(ctx, handlers)
    RunHook(ctx, "postDirectives")
    if "postDirectives" in ctx:
      ctx["postDirectives"](ctx)
    EmitDevCmake(ctx)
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


def GenerateManifest(ctx):
  generatedFiles = sorted(str(ctx["outDir"] / Path(path).relative_to(ctx["tempDir"])) for path in ctx["generated"])
  manifest = {"device": ctx["device"], "generatedFiles": generatedFiles, "error": ctx["error"], "warning": ctx["warning"]}
  if ctx["configExports"]:
    manifest["configExports"] = ctx["configExports"]
  for i, err in enumerate(ctx["error"]):
    print(f"ERROR_{i} : {err}")
  path = ctx["outDir"] / MANIFEST_NAME
  path.write_text(json.dumps(manifest, indent=4) + "\n", encoding="utf-8")


