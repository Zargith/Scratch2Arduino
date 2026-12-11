#!/usr/bin/env bash
# The version of Scratch2Arduino has one source: VERSION in the project() call of CMakeLists.txt (#317).
# Every CI step that needs it (version bump check, Windows installer, release) reads it with this script,
# which fails with a clear message instead of printing an empty or partial version.
#
#   tools/ci/version.sh [ROOT]          prints the version (for example 1.3.4)
#   tools/ci/version.sh --check [ROOT]  also checks that no other file carries its own copy:
#       - installer/windows/scratch2arduino.iss has no AppVersion fallback and stops without /DAppVersion;
#       - installer/windows/README.md shows no fixed /DAppVersion=X.Y.Z;
#       - frontend/package.json keeps the placeholder 0.0.0 (or the same version).
#
# ROOT defaults to the repository holding this script. Needs only bash, awk, grep and sed.
set -euo pipefail

check=0
if [ "${1:-}" = "--check" ]; then
    check=1
    shift
fi
ROOT_DIR="${1:-$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)}"
CMAKE_FILE="$ROOT_DIR/CMakeLists.txt"

die() {
    printf 'version.sh: %s\n' "$1" >&2
    exit 1
}

[ -f "$CMAKE_FILE" ] || die "$CMAKE_FILE not found"

# Reads the project( ... ) call, comments removed, and prints the word after VERSION. Allows the call on one
# line or several, extra spaces, and a comment after the version ("VERSION 1.4.0 # note").
version=$(awk '
    { sub(/\r$/, ""); sub(/#.*/, "") }
    !inside && /^[ \t]*project[ \t]*\(/ { inside = 1 }
    inside {
        text = text " " $0
        if (index($0, ")")) { exit }
    }
    END {
        n = split(text, words, /[ \t()]+/)
        for (i = 1; i < n; i++) {
            if (words[i] == "VERSION") { print words[i + 1]; exit }
        }
    }
' "$CMAKE_FILE")

[ -n "$version" ] || die "no VERSION found in the project() call of $CMAKE_FILE"
printf '%s\n' "$version" | grep -Eq '^[0-9]+\.[0-9]+\.[0-9]+$' ||
    die "VERSION '$version' in $CMAKE_FILE is not of the form X.Y.Z"

if [ "$check" -eq 1 ]; then
    errors=0
    problem() {
        printf 'version.sh: %s\n' "$1" >&2
        errors=$((errors + 1))
    }

    iss="$ROOT_DIR/installer/windows/scratch2arduino.iss"
    if [ -f "$iss" ]; then
        if grep -Eq '^[[:space:]]*#define[[:space:]]+AppVersion[[:space:]]+"' "$iss"; then
            problem "$iss defines its own AppVersion: remove it, the CI passes /DAppVersion from CMakeLists.txt"
        fi
        if ! grep -Eq '^[[:space:]]*#error.*AppVersion' "$iss"; then
            problem "$iss must stop with #error when /DAppVersion is not given"
        fi
    else
        problem "$iss not found"
    fi

    readme="$ROOT_DIR/installer/windows/README.md"
    if [ -f "$readme" ] && grep -Eq '/DAppVersion=[0-9]' "$readme"; then
        problem "$readme shows a fixed /DAppVersion: read it with tools/ci/version.sh instead"
    fi

    package="$ROOT_DIR/frontend/package.json"
    if [ -f "$package" ]; then
        frontend=$(sed -n 's/^[[:space:]]*"version"[[:space:]]*:[[:space:]]*"\([^"]*\)".*/\1/p' "$package" | head -n 1)
        if [ -z "$frontend" ]; then
            problem "$package has no \"version\" field: keep \"version\": \"0.0.0\""
        elif [ "$frontend" != "0.0.0" ] && [ "$frontend" != "$version" ]; then
            problem "$package has version '$frontend': keep 0.0.0 (the version lives in CMakeLists.txt)"
        fi
    fi

    [ "$errors" -eq 0 ] || die "$errors problem(s) found, the version must only be written in CMakeLists.txt ($version)"
fi

printf '%s\n' "$version"
