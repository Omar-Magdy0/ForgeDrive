#!/usr/bin/env bash
set -e

cd "$(dirname "$0")"

FDRPC_DIR="../Fdrpc"
DAQ_DIR="../Daq"

protoc \
    --plugin=protoc-gen-nanopb="$(command -v protoc-gen-nanopb)" \
    -I "${FDRPC_DIR}" \
    -I "${DAQ_DIR}" \
    --nanopb_out=. \
    --nanopb_opt=-I"${FDRPC_DIR}" \
    --nanopb_opt=-I"${DAQ_DIR}" \
    --nanopb_opt=-e,.npb \
    --nanopb_opt=-s,mangle_names:M_STRIP_PACKAGE \
    --nanopb_opt=-s,long_names:false \
    --cpp_out=. \
    --python_out=. \
    Fdrpc.proto \
    Daq.proto