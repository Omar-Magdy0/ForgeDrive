import argparse
import filecmp
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from project import PYTHON, ROOT, dispatch, execute

SRC = ROOT / "fdlib" / "middleware"
DST = SRC / "generated"

SCHEMAS = ("Fdrpc", "Daq")
SUFFIXES = (".npb.c", ".npb.h", ".pb.cc", ".pb.h", "_pb2.py")


def nanopb_options():
  nanopb = shutil.which("protoc-gen-nanopb", path=str(Path(sys.executable).parent)) or shutil.which("protoc-gen-nanopb")
  if not nanopb:
    raise RuntimeError("Missing protoc-gen-nanopb")
  return [f"--plugin=protoc-gen-nanopb={nanopb}", "--nanopb_opt=-e,.npb", "--nanopb_opt=-s,mangle_names:M_STRIP_PACKAGE", "--nanopb_opt=-s,long_names:false"]


def generate(out):
  subprocess.run(
    ["protoc", *nanopb_options(), "-I", "../Fdrpc", "-I", "../Daq", "--nanopb_out=.", "--nanopb_opt=-I../Fdrpc", "--nanopb_opt=-I../Daq", "--cpp_out=.", "--python_out=.", "Fdrpc.proto", "Daq.proto"],
    cwd=out,
    check=True,
  )


def add_options(parser):
  parser.add_argument("--write", action="store_true", help="Regenerate tracked middleware bindings (default is verification)")
  parser.add_argument("--dry-run", action="store_true", help="Preview the command without running it")
  parser.set_defaults(handler=middleware)


def middleware(args):
  mode = "write" if args.write else "check"
  command = [PYTHON, "-u", str(Path(__file__).resolve()), "--worker", mode]
  return execute("middleware", [command], {"binding_mode": mode}, f"bindings-{mode}", args.dry_run)


def worker(mode):
  files = [schema + suffix for schema in SCHEMAS for suffix in SUFFIXES]
  with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    for schema in SCHEMAS:
      shutil.copytree(SRC / schema, tmp / schema)
    out = tmp / "generated"
    out.mkdir()
    generate(out)
    missing = [name for name in files if not (out / name).is_file()]
    if missing:
      raise RuntimeError(f"Generation incomplete: {missing}")
    if mode == "write":
      for name in files:
        shutil.copy2(out / name, DST / name)
      print("Shared middleware bindings updated.")
      return 0
    mismatches = [name for name in files if not (DST / name).is_file() or not filecmp.cmp(out / name, DST / name, shallow=False)]
    if mismatches:
      for name in mismatches:
        print(f"Mismatch: {name}")
      return 1
    print("Shared middleware bindings match.")
    return 0


if __name__ == "__main__":
  if sys.argv[1:] in (["--worker", "check"], ["--worker", "write"]):
    sys.exit(worker(sys.argv[2]))
  parser = argparse.ArgumentParser(description="Verify or update shared middleware bindings.")
  add_options(parser)
  sys.exit(dispatch(parser))
