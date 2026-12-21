#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p test/build
cd test/build
cmake .. -DCMAKE_BUILD_TYPE=Debug
make
ctest --output-on-failure --no-tests=error "$@"
