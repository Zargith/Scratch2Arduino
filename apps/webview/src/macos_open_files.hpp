#pragma once

#include <filesystem>
#include <functional>

namespace emboite::webview {

/// Starts listening to the open events; to be called before the webview window is created, whose
/// constructor runs the application's launch.
void watchOpenFiles();

/// macOS: an .emboite file double-clicked in Finder (or dropped on the icon in the Dock) reaches the
/// program as an Apple Event, not in its arguments. `onOpen` is called, on the main thread, with
/// the file of that event (audit #309), at once for one that came before this call.
void onOpenFiles(std::function<void(std::filesystem::path)> onOpen);

} // namespace emboite::webview
