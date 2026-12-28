import argparse
import filecmp
import shlex
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from Project import Dispatch, Execute, FormatCmd, PythonExe, Root

SrcDir = Root / "fdlib" / "middleware"
DstDir = SrcDir / "generated"

Schemas = ("Fdrpc", "Daq", "FdDev")
Suffixes = (".npb.c", ".npb.h", ".pb.cc", ".pb.h", "_pb2.py")


def GetNanopbOptions():
  nanopb = shutil.which("protoc-gen-nanopb", path=str(Path(sys.executable).parent)) or shutil.which("protoc-gen-nanopb")
  if not nanopb:
    raise RuntimeError("Missing protoc-gen-nanopb")
  return [f"--plugin=protoc-gen-nanopb={nanopb}", "--nanopb_opt=-e,.npb", "--nanopb_opt=-s,mangle_names:M_STRIP_PACKAGE", "--nanopb_opt=-s,long_names:false"]


def GenerateRpc(schema, stage, out, extraIncludes=()):
  out.mkdir(parents=True, exist_ok=True)
  plugin = stage / "protoc-gen-fdrpc"
  script = (SrcDir / "Fdrpc/protoc-gen-fdrpc.py").read_text(encoding="utf-8")
  plugin.write_text(script.replace('"@Python3_EXECUTABLE@"', shlex.quote(sys.executable)), encoding="utf-8")
  plugin.chmod(0o755)
  shutil.copyfile(DstDir / "Fdrpc_pb2.py", stage / "Fdrpc_pb2.py")
  cmd = ["protoc", *GetNanopbOptions(), f"--nanopb_opt=-I{schema.parent}", f"--plugin=protoc-gen-fdrpc={plugin}",
         "-I", schema.parent, "-I", SrcDir / "Fdrpc"]
  for directory in extraIncludes:
    cmd.extend(["-I", directory])
  cmd.extend(["--include_imports", f"--descriptor_set_out={out / schema.with_suffix('.desc').name}", f"--nanopb_out={out}", f"--fdrpc_out={out}", schema.name])
  print(FormatCmd(list(map(str, cmd))), flush=True)
  subprocess.run(cmd, check=True)
  subprocess.run([plugin, "--normalize-descriptor", out / schema.with_suffix(".desc").name], check=True)


def GenerateBindings(out):
  subprocess.run(
    ["protoc", *GetNanopbOptions(), "-I", "../Fdrpc", "-I", "../Daq", "--nanopb_out=.", "--nanopb_opt=-I../Fdrpc", "--nanopb_opt=-I../Daq", "--cpp_out=.", "--python_out=.", "Fdrpc.proto", "Daq.proto"],
    cwd=out,
    check=True,
  )
  GenerateRpc(out.parent / "FdDev/FdDev.proto", out.parent, out)


def AddOptions(parser):
  parser.add_argument("--write", action="store_true", help="Regenerate tracked middleware bindings (default is verification)")
  parser.add_argument("--dry-run", dest="dryRun", action="store_true", help="Preview the command without running it")
  parser.set_defaults(handler=RunMiddleware)


def RunMiddleware(args):
  mode = "write" if args.write else "check"
  cmd = [PythonExe, "-u", str(Path(__file__).resolve()), "--worker", mode]
  return Execute("middleware", [cmd], {"binding_mode": mode}, f"bindings-{mode}", args.dryRun)


def RunWorker(mode):
  files = [schema + suffix for schema in Schemas for suffix in ((".npb.c", ".npb.h", ".rpc.h", ".desc") if schema == "FdDev" else Suffixes)]
  with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    for schema in Schemas:
      shutil.copytree(SrcDir / schema, tmp / schema)
    out = tmp / "generated"
    out.mkdir()
    GenerateBindings(out)
    missing = [name for name in files if not (out / name).is_file()]
    if missing:
      raise RuntimeError(f"Generation incomplete: {missing}")
    if mode == "write":
      for name in files:
        shutil.copy2(out / name, DstDir / name)
      print("Shared middleware bindings updated.")
      return 0
    mismatches = [name for name in files if not (DstDir / name).is_file() or not filecmp.cmp(out / name, DstDir / name, shallow=False)]
    if mismatches:
      for name in mismatches:
        print(f"Mismatch: {name}")
      return 1
    print("Shared middleware bindings match.")
    return 0


if __name__ == "__main__":
  if sys.argv[1:2] == ["--generate-rpc"]:
    schema, out = map(Path, sys.argv[2:])
    GenerateRpc(schema, out, out)
    sys.exit(0)
  if sys.argv[1:] in (["--worker", "check"], ["--worker", "write"]):
    sys.exit(RunWorker(sys.argv[2]))
  parser = argparse.ArgumentParser(description="Verify or update shared middleware bindings.")
  AddOptions(parser)
  sys.exit(Dispatch(parser))
