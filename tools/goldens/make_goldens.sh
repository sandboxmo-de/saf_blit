#!/bin/sh
# Rebuilds testdata/goldens/saf13_blit.bin and saf13_xform.bin from the user's own
# SexyAppFramework 1.3 SDK.
#
#     make_goldens.sh <SDK SexyAppFramework dir> [build dir]
#
# The SDK path can come from SAF13_SDK instead. extract.py copies the functions and headers the
# host needs into the build dir (default: local/goldens-build, which git ignores), the host is
# compiled there, and its output replaces the two golden files. Nothing from the SDK is written
# anywhere else. SANITIZE=1 builds the host with ASan and UBSan as well and checks
# that both builds write the same bytes.
#
# Adapted from the Sandbox core's tools/popcap_goldens/make_goldens.sh at commit c3e29f6,
# without its text goldens.
set -eu

here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
sdk=${1:-${SAF13_SDK:-}}
if [ -z "$sdk" ] || [ ! -f "$sdk/DDImage.cpp" ]; then
  echo "usage: make_goldens.sh <SDK SexyAppFramework dir> [build dir]  (or set SAF13_SDK)" >&2
  exit 2
fi
build=${2:-$root/local/goldens-build}
out=$root/testdata/goldens

python3 "$here/extract.py" "$sdk" "$build"

# 1.3 was built with MSVC for 32-bit Windows: signed overflow wraps (the 565 blends rely on it)
# and narrowing conversions in braces are allowed. The x87 code MSVC 7 wrote never fuses a
# multiply and an add, so the host mustn't either.
flags="-std=c++17 -w -Wno-c++11-narrowing -fwrapv -ffp-contract=off -I $here/shim -I $build -I $root/test"
${CXX:-c++} $flags -O2 "$here/host.cpp" -o "$build/host"
mkdir -p "$out"
"$build/host" "$out/saf13_blit.bin" "$out/saf13_xform.bin"

if [ "${SANITIZE:-0}" = 1 ]; then
  ${CXX:-c++} $flags -O1 -g -fsanitize=address,undefined -fno-sanitize=alignment,vptr \
    -fno-sanitize-recover=all "$here/host.cpp" -o "$build/host-asan"
  "$build/host-asan" "$build/saf13_blit_asan.bin" "$build/saf13_xform_asan.bin"
  cmp "$build/saf13_blit_asan.bin" "$out/saf13_blit.bin"
  cmp "$build/saf13_xform_asan.bin" "$out/saf13_xform.bin"
  echo "sanitized host wrote the same bytes"
fi

echo "wrote $out/saf13_blit.bin and saf13_xform.bin; update testdata/goldens/SOURCES.md if the cases changed"
