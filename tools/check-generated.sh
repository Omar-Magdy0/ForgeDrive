#!/usr/bin/env bash
# Reproduce the shared middleware bindings without writing to the checkout.
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ -x venv/bin/protoc-gen-nanopb ]]; then
    export PATH="$PWD/venv/bin:$PATH"
fi
for tool in protoc protoc-gen-nanopb; do
    command -v "$tool" >/dev/null || { echo "Missing $tool" >&2; exit 1; }
done
src="$PWD/fdlib/middleware"
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
mkdir "$tmp/generated"
ln -s "$src/Daq" "$tmp/Daq"
ln -s "$src/Fdrpc" "$tmp/Fdrpc"
cp "$src/generated/generate.sh" "$tmp/generated/"
bash "$tmp/generated/generate.sh"
status=0
for schema in Daq Fdrpc; do
    for suffix in .npb.c .npb.h .pb.cc .pb.h _pb2.py; do
        file="$schema$suffix"
        if ! diff -q "$src/generated/$file" "$tmp/generated/$file"; then
            status=1
        fi
    done
done
if ((status)); then
    echo "Check generator versions and .agents/code-generation.md before regenerating." >&2
    exit 1
fi
echo "Shared DAQ and Fdrpc bindings match."
