#!/usr/bin/env bash
# Tests of cmake/S2AUninstall.cmake.in (#315): the uninstall script removes the files of its manifest
# that are below the install prefix, and refuses the whole manifest, removing nothing, when a line is
# relative, has a ".." part, is outside the prefix or goes out of it through a symbolic link.
# Needs only CMake (no build): ./tools/ci/uninstall-guard-test.sh
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
TEMPLATE="$ROOT_DIR/cmake/S2AUninstall.cmake.in"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
failures=0

pass() { printf 'PASS %s\n' "$1"; }
fail() { printf 'FAIL %s\n' "$1"; failures=$((failures + 1)); }

# A fake installation under $WORK/<name>/prefix, a file outside it that must survive, and the
# uninstall script made from the template as CMakeLists.txt does.
setup() {
    local case_dir="$WORK/$1"
    PREFIX="$case_dir/prefix"
    OUTSIDE="$case_dir/outside"
    MANIFEST="$case_dir/install_manifest.txt"
    SCRIPT="$case_dir/cmake_uninstall.cmake"
    mkdir -p "$PREFIX/bin" "$PREFIX/share/scratch2arduino/blocks" "$OUTSIDE"
    echo app > "$PREFIX/bin/scratch2arduino"
    echo blocks > "$PREFIX/share/scratch2arduino/blocks/core.json"
    echo keep > "$OUTSIDE/victim"
    printf '%s\n' "$PREFIX/bin/scratch2arduino" "$PREFIX/share/scratch2arduino/blocks/core.json" > "$MANIFEST"
    sed -e "s|@S2A_UNINSTALL_MANIFEST@|$MANIFEST|" \
        -e "s|@S2A_UNINSTALL_PREFIX@|$PREFIX|g" \
        -e "s|@S2A_UNINSTALLER_DIR@|share/scratch2arduino|g" "$TEMPLATE" > "$SCRIPT"
}

# Runs the script; $1 is the case name, $2 "ok" or "refused".
run() {
    local output status=0
    output="$(cmake -P "$SCRIPT" 2>&1)" || status=$?
    if [ "$2" = ok ] && [ "$status" -ne 0 ]; then fail "$1 (exit $status): $output"; return; fi
    if [ "$2" = refused ]; then
        if [ "$status" -eq 0 ]; then fail "$1: not refused"; return; fi
        if ! grep -q "Uninstall refused" <<< "$output"; then fail "$1: no clear message: $output"; return; fi
        if [ ! -f "$OUTSIDE/victim" ]; then fail "$1: the file outside the prefix was removed"; return; fi
        if [ ! -f "$PREFIX/bin/scratch2arduino" ]; then fail "$1: files were removed before the refusal"; return; fi
    fi
    pass "$1"
}

setup valid
run "valid manifest" ok
if [ -e "$PREFIX/bin/scratch2arduino" ] || [ -e "$PREFIX/share/scratch2arduino" ]; then
    fail "valid manifest: files or folders left"
elif [ ! -d "$PREFIX/bin" ]; then
    fail "valid manifest: the shared bin folder was removed"
else
    pass "valid manifest removes the files and the empty scratch2arduino folder, keeps bin"
fi

setup outside
echo "$OUTSIDE/victim" >> "$MANIFEST"
run "path outside the prefix" refused

setup dotdot
echo "$PREFIX/bin/../../outside/victim" >> "$MANIFEST"
run "path with .." refused

setup relative
echo "outside/victim" >> "$MANIFEST"
run "relative path" refused

setup sibling
mkdir -p "${PREFIX}2"
echo keep > "${PREFIX}2/file"
echo "${PREFIX}2/file" >> "$MANIFEST"
run "sibling folder sharing the prefix's name" refused

setup symlink
ln -s "$OUTSIDE" "$PREFIX/share/scratch2arduino/link"
echo "$PREFIX/share/scratch2arduino/link/victim" >> "$MANIFEST"
run "symbolic link leading outside the prefix" refused

setup already_removed
echo "$PREFIX/share/scratch2arduino/gone/old.json" >> "$MANIFEST"
run "line whose folder is already gone" ok

setup blank_lines
printf '\n%s\n\n' "$PREFIX/bin/scratch2arduino" > "$MANIFEST.tmp" && cat "$MANIFEST" >> "$MANIFEST.tmp" && printf '\n' >> "$MANIFEST.tmp"
mv "$MANIFEST.tmp" "$MANIFEST"
run "blank lines in the manifest" ok

setup symlinked_file
ln -s "$OUTSIDE/victim" "$PREFIX/share/scratch2arduino/blocks/link.json"
echo "$PREFIX/share/scratch2arduino/blocks/link.json" >> "$MANIFEST"
run "symbolic link file inside the prefix" ok
if [ -f "$OUTSIDE/victim" ]; then pass "only the link is removed, not its target"; else fail "the target of a link was removed"; fi

if [ "$failures" -ne 0 ]; then
    printf '%d test(s) failed\n' "$failures"
    exit 1
fi
echo "All uninstall guard tests passed."
