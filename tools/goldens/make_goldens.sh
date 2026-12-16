#!/bin/sh
# Rebuilds the golden files in testdata/goldens from the user's own framework sources.
#
#     make_goldens.sh <1.3 SDK SexyAppFramework dir> [<version-guarded SexyAppFramework dir>]
#
# The first folder is the 1.3 SDK drop (or set SAF13_SDK); from it come saf13_blit.bin and
# saf13_xform.bin. The second is a framework tree that guards its versions with SAF_VERSION,
# such as the decomp's (or set SAF_SHIPPED_TREE). From it, at SAF_VERSION 0x000610, the
# framework Insaniquarium shipped with, come shipped_blit.bin and default_blit.bin. The second
# is drawn by the same code with extract.py's "premultiplied", "center" and "capped" changes, which give
# saf_blit's default modes, as no framework draws them. Without the second folder only the 1.3
# files are rebuilt.
#
# extract.py copies the functions and headers the host needs into a build folder (under
# GOLDENS_BUILD, default local/goldens-build, which git ignores), a host is compiled there for
# each, and its output replaces the golden files. Nothing from the sources is written anywhere
# else. SANITIZE=1 builds each host with ASan and UBSan as well and checks that both builds
# write the same bytes.
#
# Adapted from the Sandbox core's tools/popcap_goldens/make_goldens.sh at commit c3e29f6,
# without its text goldens. The 0x000610 build follows the Sandbox's docs/2d_differences.md at
# commit 31eb703.
set -eu

here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
sdk=${1:-${SAF13_SDK:-}}
tree=${2:-${SAF_SHIPPED_TREE:-}}
if [ -z "$sdk" ] || [ ! -f "$sdk/DDImage.cpp" ]; then
  echo "usage: make_goldens.sh <1.3 SDK SexyAppFramework dir> [<version-guarded SexyAppFramework dir>]" >&2
  exit 2
fi
if [ -n "$tree" ] && [ ! -f "$tree/DDImage.cpp" ]; then
  echo "make_goldens.sh: no DDImage.cpp in $tree" >&2
  exit 2
fi
build=${GOLDENS_BUILD:-$root/local/goldens-build}
out=$root/testdata/goldens
mkdir -p "$out"

# 1.3 was built with MSVC for 32-bit Windows: signed overflow wraps (the 565 blends rely on it)
# and narrowing conversions in braces are allowed. The x87 code MSVC 7 wrote never fuses a
# multiply and an add, so the host mustn't either.
flags="-std=c++17 -w -Wno-c++11-narrowing -fwrapv -ffp-contract=off -I $here/shim -I $root/test"

# host <name> <version> <source dir> <extract.py options...>: builds build/<name>/host
host() {
  name=$1 version=$2 src=$3
  shift 3
  python3 "$here/extract.py" "$@" "$src" "$build/$name"
  ${CXX:-c++} $flags -DSAF_VERSION="$version" -I "$build/$name" -O2 "$here/host.cpp" -o "$build/$name/host"
  if [ "${SANITIZE:-0}" = 1 ]; then
    ${CXX:-c++} $flags -DSAF_VERSION="$version" -I "$build/$name" -O1 -g -fsanitize=address,undefined \
      -fno-sanitize=alignment,vptr -fno-sanitize-recover=all -fsanitize-ignorelist="$here/sanitize_ignore.txt" \
      "$here/host.cpp" -o "$build/$name/host-asan"
  fi
}

# run <name> <output files...>: runs the host, and the sanitized one when there is one
run() {
  name=$1
  shift
  "$build/$name/host" "$@"
  if [ "${SANITIZE:-0}" = 1 ]; then
    asan=""
    for f in "$@"; do asan="$asan $build/$name/$(basename "$f").asan"; done
    # shellcheck disable=SC2086
    "$build/$name/host-asan" $asan
    for f in "$@"; do cmp "$build/$name/$(basename "$f").asan" "$f"; done
    echo "$name: the sanitized host wrote the same bytes"
  fi
}

host 13 0x013000 "$sdk"
run 13 "$out/saf13_blit.bin" "$out/saf13_xform.bin"

if [ -n "$tree" ]; then
  shipped="-D SAF_VERSION=0x000610 -D _MSC_VER=1300 -U SAF_PARTNER_GAMETEAM -U SAF_PARTNER_LOC2006 -U SAF_PARTNER_ZYLOM"
  # shellcheck disable=SC2086
  host shipped 0x000610 "$tree" $shipped
  run shipped "$out/shipped_blit.bin"
  # shellcheck disable=SC2086
  host default 0x000610 "$tree" $shipped --change premultiplied --change center --change capped
  run default "$out/default_blit.bin"
fi

echo "wrote the goldens in $out; update testdata/goldens/SOURCES.md if the cases changed"
