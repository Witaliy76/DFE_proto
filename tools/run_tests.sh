#!/bin/sh
# SPDX-License-Identifier: MIT
# Local checks: sh tools/run_tests.sh   (CC=clang to switch compiler, -s for sanitizers)
set -eu
cd "$(dirname "$0")/.."
CC=${CC:-cc}
FLAGS="-std=c99 -O1 -Wall -Wextra -Wpedantic -Werror -Icodec -Itests"
if [ "${1:-}" = "-s" ]; then
    FLAGS="$FLAGS -g -fsanitize=address,undefined -fno-sanitize-recover=all"
fi
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
python3 tools/gen_vectors.py --check
$CC $FLAGS codec/dfe_proto.c tests/test_frame.c -o "$out/frame"
$CC $FLAGS codec/dfe_proto.c codec/dfe_proto_v1.c tests/test_vectors.c -o "$out/vectors"
$CC $FLAGS codec/dfe_proto.c codec/dfe_proto_v1.c tests/test_d136.c -o "$out/d136"
"$out/frame"
"$out/vectors"
"$out/d136"
echo "ALL TESTS PASSED"
