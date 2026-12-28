# Emboîte - convenience wrapper around CMake (Linux and macOS).
#
#   make                         configure and build (Release)
#   make test                    build with the unit tests and run them
#   sudo make install            install the build (prefix chosen at `make` time)
#   sudo make uninstall          remove what `make install` installed (only files below the prefix)
#   make debug                   Debug build in build/make-debug
#   make PREFIX=$HOME/.local WEBVIEW=OFF   options: PREFIX, WEBVIEW, TESTS, BUILD_TYPE
#
# Plain `make` does not build the tests (no GoogleTest download, #315): once the sources and the
# downloaded dependencies are there (build/.../_deps), it works offline. `make test` turns them on.
#
# For a one-command install with dependencies, use ./Emboite_installer.sh instead.

CMAKE      ?= cmake
CTEST      ?= ctest
BUILD_TYPE ?= Release
BUILD_DIR  ?= build/make-$(shell echo $(BUILD_TYPE) | tr A-Z a-z)
# PREFIX (default /usr/local), WEBVIEW and TESTS are only passed to CMake when given, so a later
# plain `make` keeps the values chosen earlier. TESTS is OFF at the first configure (`make test`
# turns it ON and it stays ON for that build folder: GoogleTest is then already downloaded).
PREFIX     ?=
WEBVIEW    ?=
TESTS      ?=
JOBS       ?= $(shell nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 2)
CMAKE_ARGS ?=

.PHONY: all configure build test install uninstall debug clean help

all: build

configure:
	$(CMAKE) -S . -B "$(BUILD_DIR)" \
	    -DCMAKE_BUILD_TYPE=$(BUILD_TYPE) \
	    $(if $(PREFIX),-DCMAKE_INSTALL_PREFIX="$(abspath $(PREFIX))") \
	    $(if $(WEBVIEW),-DEMBOITE_BUILD_WEBVIEW="$(WEBVIEW)") \
	    $(if $(TESTS),-DEMBOITE_BUILD_TESTS="$(TESTS)",$(if $(wildcard $(BUILD_DIR)/CMakeCache.txt),,-DEMBOITE_BUILD_TESTS=OFF)) \
	    $(CMAKE_ARGS)

build: configure
	$(CMAKE) --build "$(BUILD_DIR)" --config $(BUILD_TYPE) --parallel $(JOBS)

test:
	$(MAKE) build TESTS=ON
	$(CTEST) --test-dir "$(BUILD_DIR)" -C $(BUILD_TYPE) --output-on-failure

# install/uninstall never rebuild, so `sudo make install` does not create root-owned build files.
install:
	@test -f "$(BUILD_DIR)/CMakeCache.txt" || { echo "Run 'make' first."; exit 1; }
# The room first (300 MB), then the new version, then the removal of 1.x and the install again: both
# have files at the same place (arduino-cli). A DESTDIR (packaging) skips the check and the removal.
	@[ -z "$(DESTDIR)" ] || exit 0; \
	probe="$$(sed -n 's/^CMAKE_INSTALL_PREFIX:[A-Z]*=//p' "$(BUILD_DIR)/CMakeCache.txt")"; \
	while [ ! -e "$$probe" ]; do probe="$$(dirname "$$probe")"; done; \
	free="$$(df -Pk "$$probe" | awk 'NR == 2 { print $$4 }')"; \
	[ "$$free" -ge 307200 ] || { echo "Not enough room: 300 MB needed, $$((free / 1024)) MB free. Nothing was changed."; exit 1; }
	$(CMAKE) --install "$(BUILD_DIR)" --config $(BUILD_TYPE)
	@[ -z "$(DESTDIR)" ] || exit 0; \
	prefix="$$(sed -n 's/^CMAKE_INSTALL_PREFIX:[A-Z]*=//p' "$(BUILD_DIR)/CMakeCache.txt")"; removed=""; \
	for old in "$$prefix/share/scratch2arduino/uninstall.cmake" \
	    "$$prefix/Scratch2Arduino.app/Contents/Resources/uninstall/uninstall.cmake"; do \
	    [ -f "$$old" ] || continue; \
	    echo "Removing the previous version (Scratch2Arduino)"; $(CMAKE) -P "$$old" || exit 1; removed=1; \
	done; \
	[ -z "$$removed" ] || $(CMAKE) --install "$(BUILD_DIR)" --config $(BUILD_TYPE)

# The copy installed with the program first: written by `make install` in the prefix (owned by root
# after `sudo make install`), it is safer than the build folder's files, which the user can edit.
# The prefix is PREFIX, else the one of the build folder, else /usr/local. Either script checks
# every line of its manifest and refuses paths outside the prefix (#315).
uninstall:
	@script=""; prefix="$(if $(PREFIX),$(abspath $(PREFIX)))"; \
	if [ -z "$$prefix" ] && [ -f "$(BUILD_DIR)/CMakeCache.txt" ]; then \
	    prefix="$$(sed -n 's/^CMAKE_INSTALL_PREFIX:[A-Z]*=//p' "$(BUILD_DIR)/CMakeCache.txt")"; \
	fi; \
	prefix="$${prefix:-/usr/local}"; \
	for candidate in "$$prefix/share/emboite/uninstall.cmake" \
	    "$$prefix/Emboite.app/Contents/Resources/uninstall/uninstall.cmake" \
	    "$$prefix/share/scratch2arduino/uninstall.cmake" \
	    "$$prefix/Scratch2Arduino.app/Contents/Resources/uninstall/uninstall.cmake"; do \
	    if [ -z "$$script" ] && [ -f "$$candidate" ]; then script="$$candidate"; fi; \
	done; \
	if [ -z "$$script" ] && [ -f "$(BUILD_DIR)/install_manifest.txt" ]; then script="$(BUILD_DIR)/cmake_uninstall.cmake"; fi; \
	if [ -z "$$script" ]; then \
	    echo "Nothing to uninstall: no installation from $(BUILD_DIR) and no uninstall.cmake under $$prefix (give PREFIX=... if it was not /usr/local)."; \
	    exit 1; \
	fi; \
	echo "$(CMAKE) -P $$script"; $(CMAKE) -P "$$script"

debug:
	$(MAKE) build BUILD_TYPE=Debug

clean:
	$(CMAKE) -E rm -rf build/make-release build/make-debug

help:
	@sed -n '1,13p' Makefile
