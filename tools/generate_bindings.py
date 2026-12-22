import argparse
import filecmp
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "fdlib" / "middleware"
DST = SRC / "generated"

SCHEMAS = ("Fdrpc", "Daq")
SUFFIXES = (".npb.c", ".npb.h", ".pb.cc", ".pb.h", "_pb2.py")


def generate(out):
    protoc = shutil.which("protoc")

    nanopb = shutil.which(
        "protoc-gen-nanopb",
        path=str(Path(sys.executable).parent),
    ) or shutil.which("protoc-gen-nanopb")

    if not protoc or not nanopb:
        raise RuntimeError("Missing protoc or protoc-gen-nanopb")

    subprocess.run([
        protoc,
        f"--plugin=protoc-gen-nanopb={nanopb}",
        "-I", "../Fdrpc",
        "-I", "../Daq",
        "--nanopb_out=.",
        "--nanopb_opt=-I../Fdrpc",
        "--nanopb_opt=-I../Daq",
        "--nanopb_opt=-e,.npb",
        "--nanopb_opt=-s,mangle_names:M_STRIP_PACKAGE",
        "--nanopb_opt=-s,long_names:false",
        "--cpp_out=.",
        "--python_out=.",
        "Fdrpc.proto",
        "Daq.proto",
    ], cwd=out, check=True)


def main():
    parser = argparse.ArgumentParser(
        description="Generate or verify shared middleware bindings."
    )
    parser.add_argument(
        "--write",
        action="store_true",
        help="Update committed bindings instead of verifying them.",
    )
    args = parser.parse_args()

    files = [
        schema + suffix
        for schema in SCHEMAS
        for suffix in SUFFIXES
    ]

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

        if args.write:
            for name in files:
                shutil.copy2(out / name, DST / name)

            print("Shared middleware bindings updated.")
            return 0

        mismatches = [
            name for name in files
            if not (DST / name).is_file()
            or not filecmp.cmp(out / name, DST / name, shallow=False)
        ]

        if mismatches:
            for name in mismatches:
                print(f"Mismatch: {name}")

            return 1

        print("Shared middleware bindings match.")
        return 0


if __name__ == "__main__":
    sys.exit(main())
