#include "bridge.hpp"
#include "welcome_page.hpp"
#ifdef __APPLE__
#include "macos_open_files.hpp"
#endif

#include "emboite/i18n.hpp"

#include <exception>
#include <filesystem>
#include <functional>
#include <iostream>
#include <portable-file-dialogs.h>
#include <string>
#include <utility>
#include <vector>
#include <webview/webview.h>

#ifdef _WIN32
#include <windows.h>
// After windows.h, which it needs.
#include <shellapi.h>
#endif

namespace {

/// Opens the window as large as the screen: some blocks are long (16-pin LCD...) and the
/// palette and the scripts need room. The user can still make it smaller.
void maximize(webview::webview& window) {
    const auto handle = window.window();
    if (!handle.ok() || handle.value() == nullptr) {
        return;
    }
#if defined(_WIN32)
    ShowWindow(static_cast<HWND>(handle.value()), SW_MAXIMIZE);
#elif defined(__APPLE__)
    webview::detail::objc::msg_send<void>(static_cast<id>(handle.value()), sel_registerName("zoom:"), nullptr);
#else
    gtk_window_maximize(GTK_WINDOW(handle.value()));
#endif
}

/// The bridge's window: the system webview (audit #197: the bridge itself no longer needs webview.h).
class WebviewWindow final : public emboite::webview::HostWindow {
public:
    explicit WebviewWindow(webview::webview& window) : window_(window) {}

    void bind(const std::string& name, Callback callback) override {
        window_.bind(
            name,
            [callback = std::move(callback)](const std::string& id, const std::string& request, void* /*arg*/) {
                callback(id, request);
            },
            nullptr);
    }
    void resolve(const std::string& id, bool ok, const std::string& result) override {
        window_.resolve(id, ok ? 0 : 1, result);
    }
    void setTitle(const std::string& title) override { window_.set_title(title); }
    void dispatch(std::function<void()> work) override { window_.dispatch(std::move(work)); }
    void eval(const std::string& code) override { window_.eval(code); }
    void terminate() override { window_.terminate(); }

private:
    webview::webview& window_;
};

/// The window could not open (no WebView2 on Windows, no WebKitGTK on Linux): said in a message box,
/// since a program without a console shows nothing else (audit #193).
void tellCannotStart(emboite::Language language, const std::string& details) {
    std::cerr << "Emboîte: " << details << '\n';
    const std::string text = emboite::tr("webview.cannot_start", language, {{"details", details}});
    try {
        (void)pfd::message(emboite::tr("app.title", language), text, pfd::choice::ok, pfd::icon::error).result();
    } catch (...) {
        // No dialog tool either: the message already went to stderr, and this runs inside a catch handler.
        std::cerr << text << '\n';
    }
}

int run(const std::filesystem::path& startupFile) {
    // The installer's language, else the system's; the one chosen in the settings wins over both (Bridge).
    const emboite::Language language = emboite::installerLanguage().value_or(emboite::detectSystemLanguage());
    try {
        const std::string title = emboite::tr("app.title", language);

#ifdef __APPLE__
        emboite::webview::watchOpenFiles(); // before the window: its constructor starts the application
#endif
        webview::webview window(false, nullptr);
        window.set_title(title);
        window.set_size(1280, 800, WEBVIEW_HINT_NONE);
        window.set_size(960, 600, WEBVIEW_HINT_MIN);
        maximize(window);

        WebviewWindow host(window);
        emboite::webview::Bridge bridge(host, language);
        bridge.bind();
        if (!startupFile.empty()) {
            bridge.setStartupFile(startupFile);
        }
#ifdef __APPLE__
        // A project double-clicked in Finder arrives as an Apple Event once the program runs.
        emboite::webview::onOpenFiles([&bridge](std::filesystem::path file) { bridge.openFileNow(std::move(file)); });
#endif
        if (const auto frontend = emboite::webview::locateFrontend(); !frontend.empty()) {
            window.navigate(emboite::webview::fileUrl(frontend / "index.html"));
        } else {
            window.set_html(emboite::webview::welcomePage(language, emboite::tr("webview.frontend_missing", language)));
        }
        window.run();
        return 0;
    } catch (const std::exception& error) {
        tellCannotStart(language, error.what());
        return 1;
    } catch (...) {
        tellCannotStart(language, "unknown error");
        return 1;
    }
}

} // namespace

#ifdef _WIN32
int WINAPI WinMain(HINSTANCE /*instance*/, HINSTANCE /*previous*/, LPSTR /*cmdLine*/,
                   int /*showCmd*/) {
    // Lets the installer see that the program is open before updating it (AppMutex).
    HANDLE running = CreateMutexW(nullptr, FALSE, L"Scratch2ArduinoRunning");
    // The project dropped on the icon or double-clicked, in UTF-16 (any accent in its path).
    std::vector<std::filesystem::path> given;
    int count = 0;
    if (LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &count)) {
        for (int i = 1; i < count; ++i) {
            given.emplace_back(arguments[i]);
        }
        LocalFree(arguments);
    }
    const int status = run(emboite::webview::startupFileFrom(given));
    if (running != nullptr) {
        CloseHandle(running);
    }
    return status;
}
#else
int main(int argc, char** argv) {
    std::vector<std::filesystem::path> given;
    for (int i = 1; i < argc; ++i) {
        given.push_back(std::filesystem::u8path(argv[i]));
    }
    return run(emboite::webview::startupFileFrom(given));
}
#endif
