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
$CC $FLAGS codec/dfe_proto.c codec/dfe_proto_v1.c tests/test_rc5_presets.c -o "$out/rc5"
"$out/frame"
"$out/vectors"
"$out/d136"
"$out/rc5"
# Old codec against the new messages. CI must have the tag, a local copy may not.
if git rev-parse -q --verify "refs/tags/v1.0.0-rc4^{commit}" >/dev/null 2>&1; then
    mkdir "$out/rc4"
    for f in dfe_proto.c dfe_proto.h dfe_proto_v1.c dfe_proto_v1.h; do
        git show "v1.0.0-rc4:codec/$f" > "$out/rc4/$f"
    done
    $CC $(echo "$FLAGS" | sed "s|-Icodec|-I$out/rc4|") "$out/rc4/dfe_proto.c" "$out/rc4/dfe_proto_v1.c" \
        tests/test_rc4_compat.c -o "$out/compat"
    "$out/compat"
elif [ -n "${CI:-}" ]; then
    echo "tag v1.0.0-rc4 is missing"; exit 1
else
    echo "SKIPPED: rc4 compatibility, no tag v1.0.0-rc4"
fi
# The rc5 codec must read and build the spectrum bands as they are.
if git rev-parse -q --verify "refs/tags/v1.0.0-rc5^{commit}" >/dev/null 2>&1; then
    mkdir "$out/rc5_codec"
    for f in dfe_proto.c dfe_proto.h dfe_proto_v1.c dfe_proto_v1.h; do
        git show "v1.0.0-rc5:codec/$f" > "$out/rc5_codec/$f"
    done
    $CC $(echo "$FLAGS" | sed "s|-Icodec|-I$out/rc5_codec|") "$out/rc5_codec/dfe_proto.c" "$out/rc5_codec/dfe_proto_v1.c" \
        tests/test_rc5_compat.c -o "$out/compat_rc5"
    "$out/compat_rc5"
elif [ -n "${CI:-}" ]; then
    echo "tag v1.0.0-rc5 is missing"; exit 1
else
    echo "SKIPPED: rc5 compatibility, no tag v1.0.0-rc5"
fi
echo "ALL TESTS PASSED"
