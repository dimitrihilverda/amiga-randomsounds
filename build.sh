#!/usr/bin/env bash
# Build RandomSounds (AmigaOS m68k) and assemble the release.
#
# Needs: vbcc with the m68k-amigaos target + NDK headers merged into
#        $VBCC/targets/m68k-amigaos/include, Python 3 with Pillow and amitools.
set -e
root="$(cd "$(dirname "$0")" && pwd)"

export VBCC="${VBCC:-C:/Users/dimx/Downloads/vbcc_bin_win64}"
export PATH="$(cygpath -u "$VBCC" 2>/dev/null || echo "$VBCC")/bin:$PATH"

# Built against the kick13 target on purpose: it assembles kick1-compatible hunks
# and links without -Rshort, so the executable also LoadSegs on Kickstart 1.3.
# Anything newer than V34 is called only after a run-time version check.
test -f "$VBCC/targets/m68k-kick13/include/libraries/commodities.h" || {
  echo "ERROR: NDK headers missing from \$VBCC/targets/m68k-kick13/include" >&2
  exit 1
}

# vc.exe has been seen not to overwrite an existing output, which silently ships a
# stale binary - always start from a deleted one.
cd "$root"
rm -f RandomSounds

# The Windows toolchain trips over spaces in paths, so compile in a temp dir.
build="$(mktemp -d)"
trap 'rm -rf "$build"' EXIT
cp RandomSounds.c "$build/"
( cd "$build" && vc.exe +kick13 -O2 RandomSounds.c -o RandomSounds -lamiga )
test -f "$build/RandomSounds" || { echo "ERROR: compile produced no executable" >&2; exit 1; }
cp "$build/RandomSounds" ./RandomSounds

case "$(head -c 4 RandomSounds | od -An -tx1 | tr -d ' \n')" in
  000003f3) ;;
  *) echo "ERROR: output is not an Amiga HUNK_HEADER executable" >&2; exit 1 ;;
esac

python tools/build_release.py
echo "OK: RandomSounds ($(stat -c%s RandomSounds) bytes) + ADF + LHA"
