# apps/webview (the application)

The Scratch2Arduino program itself: a small native C++ host that opens one window with the system
webview (WebKitGTK on Linux, WKWebView on macOS, WebView2 on Windows) and shows the block editor from
`frontend/`. The host does the work the page cannot do: files, dialogs, the serial ports, arduino-cli,
Live mode. It does this through the core library (`core/`, `s2a_core`) and the bridge.

For the parts of the application and the thread model see
[docs/architecture.md](../../docs/architecture.md#1-the-parts-of-the-application) and
[section 12](../../docs/architecture.md#12-the-bridge-and-its-threads). The recipe for adding a call
from the editor to the program is in [docs/developer-guide.md](../../docs/developer-guide.md).

## Layout

| Path | Role |
|---|---|
| `src/main.cpp` | `WebviewWindow` (implements `HostWindow` on the webview library), the window and the start-up |
| `src/welcome_page.cpp`, `.hpp` | the page shown when the editor files are missing (`webview.frontend_missing`) |
| `src/scratch2arduino.rc.in` | Windows resource template (the application icon) |
| `bridge/bridge.cpp`, `bridge.hpp` | `Bridge`: binds every `s2a_*` function the editor calls, and runs them on the right thread |
| `bridge/host_window.hpp` | `HostWindow`: what the bridge needs from a window (`bind`, `resolve`, `dispatch`) |
| `bridge/bridge_helpers.cpp`, `.hpp` | helpers shared by the bridge |
| `bridge/tests/test_bridge.cpp` | `s2a_bridge_tests`: the bridge with a fake window, and the check of `frontend/src/bridge.ts` |

The webview library is not vendored: `CMakeLists.txt` downloads a pinned release with
`FetchContent` (version 0.12.0). On Linux the build stops with a readable message when WebKitGTK is
not found by pkg-config.

## Build

The root `CMakeLists.txt` option `S2A_BUILD_WEBVIEW` (on by default) adds this folder. The presets are in
the root `CMakePresets.json`:

```bash
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
```

The target `scratch2arduino` is the application. `s2a_bundle_frontend(scratch2arduino)`
(`cmake/S2AFrontend.cmake`) builds the editor with pnpm when it is available, or takes a prebuilt
archive, and copies it next to the program (on macOS, into the bundle). The editor's `index.html` is
loaded from there: no server runs.

To test without the window, use the preset `core-only` (`S2A_BUILD_WEBVIEW=OFF`): the application is
not built, but the bridge is, and `s2a_bridge_tests` runs with a fake window (the root `CMakeLists.txt`
adds `apps/webview/bridge` when the webview or the tests are on).

## How a call reaches the core

1. The editor calls `window.s2a_<name>(...)` (typed in `frontend/src/bridge.ts`).
2. `Bridge` has bound that name with one of three helpers, which set the thread:
   - `bindSync`: a quick answer on the UI thread (for example `s2a_hello`, `s2a_convert`);
   - `async(id, work)`: a worker thread, for dialogs, builds and arduino-cli calls;
   - `bindPortCall`: one port thread, in call order, for the serial monitor and Live start and stop.
3. The answer is sent back with `HostWindow::resolve`; errors become rejected promises.

## Entry points

- `Bridge::bind()` (`bridge/bridge.cpp`): the list of every `s2a_*` function.
- `Bridge::openLiveOverUsb` and `s2a_live_start`: how Live mode gets its port and its session. Neither
  uploads the Live firmware without the user's agreement (`mayUploadFirmware`, issues #181 and #306): the
  Wi-Fi and Bluetooth setup calls answer `needsFirmware` instead, and the dialog asks.
- `Bridge::~Bridge`: the closing order (dialogs, Live outputs off, programs stopped).
- `WebviewWindow` (`src/main.cpp`): the window class that wraps the webview library (the bridge only
  sees the `HostWindow` interface).
