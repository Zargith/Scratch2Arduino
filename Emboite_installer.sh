#!/usr/bin/env bash
# Emboîte installer for Linux and macOS.
# Installs the build dependencies, builds Emboîte with CMake and installs it.
#
#   ./Emboite_installer.sh                    install system-wide (/usr/local on Linux; ~/Applications on macOS)
#   ./Emboite_installer.sh --user             install for the current user only (~/.local on Linux)
#   ./Emboite_installer.sh --boards esp32     also download optional boards (esp32, esp8266...)
#   ./Emboite_installer.sh --uninstall        remove a previous installation
#   ./Emboite_installer.sh --deps-only        only install the system dependencies (no build)
#   ./Emboite_installer.sh --help             all options
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OS="$(uname -s)"
PREFIX=""
INSTALL_DEPS=1
DEPS_ONLY=0
ASSUME_YES=0
UNINSTALL=0
BOARDS=""
BUILD_DIR="$ROOT_DIR/build/install-release"
CMAKE_MIN="3.25"

# --- Messages (French by default, English when the locale is English) ----------
case "${LC_ALL:-${LC_MESSAGES:-${LANG:-}}}" in
    en*) LANG_UI=en ;;
    *) LANG_UI=fr ;;
esac
say() { if [ "$LANG_UI" = en ]; then printf '%s\n' "$2"; else printf '%s\n' "$1"; fi; }
step() { printf '\n\033[1;36m==> %s\033[0m\n' "$(say "$1" "$2")"; }
fail() { printf '\n\033[1;31m%s\033[0m\n' "$(say "$1" "$2")" >&2; exit 1; }

usage() {
    say "Utilisation : ./Emboite_installer.sh [options]" "Usage: ./Emboite_installer.sh [options]"
    cat <<'USAGE'
  --prefix DIR      installation prefix (macOS: folder receiving the .app bundle)
  --user            per-user install (Linux: ~/.local, macOS: ~/Applications)
  --no-deps         do not install system dependencies
  --deps-only       only install the system dependencies, then stop (no build)
  --build-dir DIR   build directory (default: build/install-release)
  -y, --yes         do not ask for confirmation when installing packages
  --boards LIST     also download these optional board packages, comma-separated
                    (esp32, esp8266...: see "emboite-cli board list"); the Arduino AVR boards are
                    downloaded at the first Check, Upload or Live (Internet needed once), the
                    others can also be installed in its Settings
  --uninstall       remove a previous installation
  -h, --help        show this help
USAGE
}

while [ $# -gt 0 ]; do
    case "$1" in
        --prefix) PREFIX="${2:?--prefix needs a directory}"; shift ;;
        --prefix=*) PREFIX="${1#*=}" ;;
        --user) if [ "$OS" = Darwin ]; then PREFIX="$HOME/Applications"; else PREFIX="$HOME/.local"; fi ;;
        --no-deps) INSTALL_DEPS=0 ;;
        --deps-only) DEPS_ONLY=1 ;;
        --build-dir) BUILD_DIR="${2:?--build-dir needs a directory}"; shift ;;
        -y|--yes) ASSUME_YES=1 ;;
        --boards) BOARDS="${2:?--boards needs a list such as esp32,esp8266}"; shift ;;
        --boards=*) BOARDS="${1#*=}" ;;
        --uninstall) UNINSTALL=1 ;;
        -h|--help) usage; exit 0 ;;
        *) usage; fail "Option inconnue : $1" "Unknown option: $1" ;;
    esac
    shift
done

if [ "$DEPS_ONLY" -eq 1 ] && [ "$INSTALL_DEPS" -eq 0 ]; then
    fail "--deps-only et --no-deps ne vont pas ensemble." "--deps-only and --no-deps cannot be used together."
fi
if [ "$DEPS_ONLY" -eq 1 ] && [ "$UNINSTALL" -eq 1 ]; then
    fail "--deps-only et --uninstall ne vont pas ensemble." "--deps-only and --uninstall cannot be used together."
fi

if [ -z "$PREFIX" ]; then
    if [ "$OS" = Darwin ]; then PREFIX="$HOME/Applications"; else PREFIX="/usr/local"; fi
fi
# A relative --prefix is made absolute from the current folder (#315): CMake would read it from the
# build folder, and the uninstall script refuses a prefix that is not absolute.
case "$PREFIX" in
    /*) ;;
    *) PREFIX="$PWD/$PREFIX" ;;
esac
if [ -d "$PREFIX" ]; then PREFIX="$(cd "$PREFIX" && pwd)"; fi
while [ "${PREFIX%/}" != "$PREFIX" ]; do PREFIX="${PREFIX%/}"; done
[ -n "$PREFIX" ] || fail "Le préfixe d'installation ne peut pas être la racine /." "The installation prefix cannot be the root folder /."

SUDO=""
if [ "$(id -u)" -ne 0 ] && command -v sudo >/dev/null 2>&1; then SUDO="sudo"; fi

# Stops with a clear message when a step needs root but the script is neither root nor able to use
# sudo (#315), instead of a raw "permission denied" from the command. $1/$2: what needs root (fr/en).
need_root() {
    if [ "$(id -u)" -eq 0 ] || [ -n "$SUDO" ]; then return 0; fi
    fail "$1 demande les droits administrateur, mais tu n'es pas root et sudo est introuvable. Lance ce script en root, ou installe pour toi seul avec --user (ou --prefix vers un dossier à toi), ou installe les dépendances toi-même puis relance avec --no-deps." \
         "$2 needs administrator rights, but you are not root and sudo was not found. Run this script as root, or install for yourself only with --user (or --prefix to a folder of yours), or install the dependencies yourself and run again with --no-deps."
}

# Runs a command as root only when the prefix is not writable by the current user.
as_prefix_owner() {
    local probe="$PREFIX"
    while [ ! -e "$probe" ]; do probe="$(dirname "$probe")"; done
    if [ -w "$probe" ]; then
        "$@"
    else
        need_root "Écrire dans $PREFIX" "Writing to $PREFIX"
        ${SUDO} "$@"
    fi
}

# Before 2.0 the program was named Scratch2Arduino: the scripts that remove it.
OLD_UNINSTALLERS=("$PREFIX/Scratch2Arduino.app/Contents/Resources/uninstall/uninstall.cmake"
    "$PREFIX/share/scratch2arduino/uninstall.cmake")

# --- Uninstall -------------------------------------------------------------------
if [ "$UNINSTALL" -eq 1 ]; then
    step "Désinstallation d'Emboîte" "Uninstalling Emboîte"
    # The copy installed with the program works without the build folder (audit #207).
    UNINSTALLER=""
    for candidate in "$PREFIX/Emboite.app/Contents/Resources/uninstall/uninstall.cmake" \
        "$PREFIX/share/emboite/uninstall.cmake" \
        "${OLD_UNINSTALLERS[@]}"; do
        if [ -f "$candidate" ]; then UNINSTALLER="$candidate"; break; fi
    done
    if [ -z "$UNINSTALLER" ] && [ -f "$BUILD_DIR/install_manifest.txt" ]; then
        UNINSTALLER="$BUILD_DIR/cmake_uninstall.cmake"
    fi
    [ -n "$UNINSTALLER" ] ||
        fail "Aucune installation trouvée dans $PREFIX ni dans $BUILD_DIR." "No installation found in $PREFIX or in $BUILD_DIR."
    as_prefix_owner cmake -P "$UNINSTALLER"
    say "Emboîte a été désinstallé." "Emboîte has been uninstalled."
    exit 0
fi

# --- Dependencies ----------------------------------------------------------------
install_linux_deps() {
    local yes_flag=() packages=()
    need_root "L'installation des paquets" "Installing packages"
    if command -v apt-get >/dev/null 2>&1; then
        if [ "$ASSUME_YES" -eq 1 ]; then yes_flag=(-y); fi
        packages=(build-essential cmake git pkg-config libwebkit2gtk-4.1-dev zenity)
        ${SUDO} apt-get update
        ${SUDO} apt-get install "${yes_flag[@]}" "${packages[@]}"
    elif command -v dnf >/dev/null 2>&1; then
        if [ "$ASSUME_YES" -eq 1 ]; then yes_flag=(-y); fi
        packages=(gcc-c++ make cmake git pkgconf-pkg-config webkit2gtk4.1-devel zenity)
        ${SUDO} dnf install "${yes_flag[@]}" "${packages[@]}"
    elif command -v pacman >/dev/null 2>&1; then
        if [ "$ASSUME_YES" -eq 1 ]; then yes_flag=(--noconfirm); fi
        packages=(base-devel cmake git pkgconf webkit2gtk-4.1 zenity)
        ${SUDO} pacman -S --needed "${yes_flag[@]}" "${packages[@]}"
    else
        fail "Gestionnaire de paquets non reconnu. Installe toi-même : un compilateur C++17, CMake >= $CMAKE_MIN, pkg-config et WebKitGTK 4.1, puis relance avec --no-deps." \
             "Unknown package manager. Install manually: a C++17 compiler, CMake >= $CMAKE_MIN, pkg-config and WebKitGTK 4.1, then run again with --no-deps."
    fi
}

install_macos_deps() {
    if ! xcode-select -p >/dev/null 2>&1; then
        xcode-select --install || true
        fail "Installe les outils de ligne de commande Xcode (une fenêtre s'est ouverte), puis relance ./Emboite_installer.sh." \
             "Install the Xcode command line tools (a window opened), then run ./Emboite_installer.sh again."
    fi
    command -v brew >/dev/null 2>&1 ||
        fail "Homebrew est requis : https://brew.sh" "Homebrew is required: https://brew.sh"
    brew install cmake
}

# True when everything needed to build is already installed, so updates skip the package manager.
deps_present() {
    command -v cmake >/dev/null 2>&1 || return 1
    command -v c++ >/dev/null 2>&1 || command -v g++ >/dev/null 2>&1 || command -v clang++ >/dev/null 2>&1 || return 1
    # A build tool for CMake: make (its default generator) or ninja (#315).
    command -v make >/dev/null 2>&1 || command -v ninja >/dev/null 2>&1 || return 1
    if [ "$OS" = Linux ]; then
        command -v pkg-config >/dev/null 2>&1 || return 1
        pkg-config --exists webkit2gtk-4.1 || pkg-config --exists webkitgtk-6.0 || return 1
        command -v zenity >/dev/null 2>&1 || command -v kdialog >/dev/null 2>&1 || return 1
    fi
    return 0
}

if [ "$INSTALL_DEPS" -eq 1 ] && deps_present; then
    step "Dépendances déjà installées" "Dependencies already installed"
elif [ "$INSTALL_DEPS" -eq 1 ]; then
    step "Installation des dépendances" "Installing dependencies"
    case "$OS" in
        Linux) install_linux_deps ;;
        Darwin) install_macos_deps ;;
        *) fail "Système non pris en charge : $OS (sous Windows, utilise Emboite_installer.exe)." \
                "Unsupported system: $OS (on Windows, use Emboite_installer.exe)." ;;
    esac
fi

command -v cmake >/dev/null 2>&1 || fail "CMake est introuvable." "CMake not found."
cmake_version="$(cmake --version | head -n1 | awk '{print $3}')"
if [ "$(printf '%s\n%s\n' "$CMAKE_MIN" "$cmake_version" | sort -V | head -n1)" != "$CMAKE_MIN" ]; then
    fail "CMake $cmake_version est trop ancien (>= $CMAKE_MIN requis)." \
         "CMake $cmake_version is too old (>= $CMAKE_MIN required)."
fi

# --deps-only (run by the CI in Fedora and Arch Linux containers, #316): what was just installed must
# be enough to build (CMake recent enough included), so a wrong name in a package list above fails.
if [ "$DEPS_ONLY" -eq 1 ]; then
    if ! deps_present; then
        if [ "$OS" = Linux ]; then
            fail "Des dépendances manquent encore après leur installation (compilateur C++, make ou ninja, CMake, pkg-config, WebKitGTK 4.1, zenity ou kdialog)." \
                 "Some dependencies are still missing after installing them (C++ compiler, make or ninja, CMake, pkg-config, WebKitGTK 4.1, zenity or kdialog)."
        fi
        fail "Des dépendances manquent encore après leur installation (outils de ligne de commande Xcode avec make et le compilateur C++, CMake)." \
             "Some dependencies are still missing after installing them (Xcode command line tools with make and the C++ compiler, CMake)."
    fi
    step "Dépendances installées (CMake $cmake_version)" "Dependencies installed (CMake $cmake_version)"
    exit 0
fi

# A build tool for CMake: make, else ninja (used for a new build folder when make is missing).
generator=()
if ! command -v make >/dev/null 2>&1; then
    command -v ninja >/dev/null 2>&1 ||
        fail "Ni make ni ninja n'est installé : installe l'un des deux (paquet make ou ninja-build), puis relance." \
             "Neither make nor ninja is installed: install one of them (package make or ninja-build), then run again."
    if [ ! -f "$BUILD_DIR/CMakeCache.txt" ] && [ -z "${CMAKE_GENERATOR:-}" ]; then generator=(-G Ninja); fi
fi

# --- Build -----------------------------------------------------------------------
cmake_args=(
    -S "$ROOT_DIR" -B "$BUILD_DIR"
    ${generator[@]+"${generator[@]}"}
    -DCMAKE_BUILD_TYPE=Release
    "-DCMAKE_INSTALL_PREFIX=$PREFIX"
    -DEMBOITE_BUILD_WEBVIEW=ON
    -DEMBOITE_BUILD_TESTS=OFF
)

jobs="$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 2)"

if [ -f "$BUILD_DIR/CMakeCache.txt" ]; then
    say "Compilation précédente trouvée : seules les modifications seront recompilées." \
        "Previous build found: only the changes will be recompiled."
fi

step "Configuration (CMake)" "Configuring (CMake)"
cmake "${cmake_args[@]}"

step "Compilation" "Building"
cmake --build "$BUILD_DIR" --parallel "$jobs"

# An installation takes about 70 MB, and the previous version stays until the new one is there.
NEEDED_MB=300
probe="$PREFIX"
while [ ! -e "$probe" ]; do probe="$(dirname "$probe")"; done
free_mb=$(($(df -Pk "$probe" | awk 'NR == 2 { print $4 }') / 1024))
[ "$free_mb" -ge "$NEEDED_MB" ] ||
    fail "Pas assez de place dans $PREFIX : $NEEDED_MB Mo nécessaires, $free_mb Mo libres. Rien n'a été modifié." \
        "Not enough room in $PREFIX: $NEEDED_MB MB needed, $free_mb MB free. Nothing was changed."

step "Installation dans $PREFIX" "Installing into $PREFIX"
as_prefix_owner cmake --install "$BUILD_DIR"

# The previous version goes once the new one is installed, then the install is done again: both have
# files at the same place (arduino-cli), which removing the old one takes away.
removed=0
for old in "${OLD_UNINSTALLERS[@]}"; do
    if [ -f "$old" ]; then
        step "Suppression de l'ancienne version (Scratch2Arduino)" "Removing the previous version (Scratch2Arduino)"
        as_prefix_owner cmake -P "$old"
        removed=1
    fi
done
if [ "$removed" -eq 1 ]; then as_prefix_owner cmake --install "$BUILD_DIR"; fi
# Keep the build tree owned by the user even after a sudo install.
if [ -f "$BUILD_DIR/install_manifest.txt" ] && [ ! -O "$BUILD_DIR/install_manifest.txt" ] && [ -n "$SUDO" ]; then
    ${SUDO} chown "$(id -u):$(id -g)" "$BUILD_DIR/install_manifest.txt"
fi

# Versions before 0.4 installed two variants under other names: remove them.
for old in bin/scratch2arduino-webview bin/scratch2arduino-native \
           share/applications/scratch2arduino-webview.desktop share/applications/scratch2arduino-native.desktop \
           scratch2arduino-webview.app scratch2arduino-native.app; do
    if [ -e "$PREFIX/$old" ]; then as_prefix_owner rm -rf "${PREFIX:?}/$old"; fi
done

if [ "$OS" = Linux ] && command -v update-desktop-database >/dev/null 2>&1; then
    as_prefix_owner update-desktop-database -q "$PREFIX/share/applications" 2>/dev/null || true
fi

# Optional boards, for the user running this script (they go in their own data folder, never root's).
if [ -n "$BOARDS" ]; then
    step "Cartes supplémentaires : $BOARDS" "More boards: $BOARDS"
    IFS=',' read -r -a board_ids <<< "$BOARDS"
    "$BUILD_DIR/tools/emboite-cli/emboite-cli" board install "${board_ids[@]}" --lang "$LANG_UI" ||
        say "Les cartes n'ont pas pu être installées : réessaie plus tard dans les Paramètres d'Emboîte." \
            "The boards could not be installed: try again later in the Settings of Emboîte."
fi

step "Terminé !" "Done!"
if [ "$OS" = Darwin ]; then
    say "L'application est dans $PREFIX." "The application is in $PREFIX."
else
    say "Lance : $PREFIX/bin/emboite" "Run: $PREFIX/bin/emboite"
    say "Elle apparaît aussi dans le menu des applications." "It also appears in the applications menu."
fi
say "Pour désinstaller : ./Emboite_installer.sh --uninstall" "To uninstall: ./Emboite_installer.sh --uninstall"
