#include "bridge_helpers.hpp"

#include "emboite/integrity.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>

namespace emboite::webview::detail {

bool isProgramFile(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    char magic[2] = {};
    return in.read(magic, 2) && magic[0] == 'M' && magic[1] == 'Z';
}

bool smallFile(const std::filesystem::path& file) {
    constexpr std::uintmax_t kMaxSumsBytes = 65536U; // 64 KiB
    std::error_code error;
    return std::filesystem::is_regular_file(file, error) && std::filesystem::file_size(file, error) <= kMaxSumsBytes &&
           !error;
}

bool installVerifiedUpdate(const std::string& url, const std::filesystem::path& folder, const Downloader& download,
                           const InstallerStarter& start) {
    const std::size_t slash = url.rfind('/');
    if (slash == std::string::npos) {
        return false;
    }
    const std::string fileName = url.substr(slash + 1);
    const std::filesystem::path installer = folder / "Emboite_installer.exe";
    const std::filesystem::path sumsFile = folder / "SHA256SUMS.txt";
    if (!download(url.substr(0, slash + 1) + "SHA256SUMS.txt", sumsFile, smallFile) ||
        !download(url, installer, isProgramFile)) {
        return false;
    }
    if (!verifyInstaller(installer, sumsFile, fileName)) {
        return false;
    }
    return start(installer);
}

bool verifyInstaller(const std::filesystem::path& installer, const std::filesystem::path& sumsFile,
                     const std::string& fileName) {
    std::ifstream in(sumsFile, std::ios::binary);
    const std::string sums((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (const auto verified = integrity::verifyFile(installer, sums, fileName); !verified.ok()) {
        std::cerr << "Emboîte: the downloaded installer is refused: " << verified.error().detail << '\n';
        std::error_code error;
        std::filesystem::remove(installer, error);
        return false;
    }
    return true;
}

/// Bytes of a base64 text (a "data:...;base64," prefix is skipped); invalid characters are ignored.
std::string base64Decode(std::string_view text) {
    if (const auto comma = text.find(','); text.substr(0, 5) == "data:" && comma != std::string_view::npos) {
        text.remove_prefix(comma + 1);
    }
    static constexpr std::string_view kAlphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string bytes;
    unsigned int buffer = 0;
    unsigned int bits = 0;
    for (const char c : text) {
        const auto value = kAlphabet.find(c);
        if (value == std::string_view::npos) {
            continue; // padding, line breaks
        }
        buffer = (buffer << 6) | static_cast<unsigned int>(value);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            bytes.push_back(static_cast<char>((buffer >> bits) & 0xFF));
        }
    }
    return bytes;
}

/// Base64 text of some bytes (with padding).
std::string base64Encode(std::string_view bytes) {
    static constexpr std::string_view kAlphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string text;
    text.reserve((bytes.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        const std::size_t count = std::min<std::size_t>(3, bytes.size() - i);
        unsigned int chunk = 0;
        for (std::size_t j = 0; j < 3; ++j) {
            chunk = (chunk << 8) | (j < count ? static_cast<unsigned char>(bytes[i + j]) : 0U);
        }
        for (std::size_t j = 0; j < 4; ++j) {
            text.push_back(j <= count ? kAlphabet[(chunk >> (18 - 6 * j)) & 0x3F] : '=');
        }
    }
    return text;
}

namespace {

/// The project's repository, under its current name and the one it is to be renamed to: GitHub then
/// gives the new addresses to the installations already in place.
constexpr std::array<std::string_view, 2> kRepositories{"https://github.com/Zargith/Scratch2Arduino/",
                                                        "https://github.com/Zargith/Emboite/"};

/// What follows "<repository>/<path>" in `url`; nothing when the address is not of the project.
std::optional<std::string_view> afterRepository(std::string_view url, std::string_view path) {
    for (const std::string_view repository : kRepositories) {
        if (url.substr(0, repository.size()) == repository && url.substr(repository.size(), path.size()) == path) {
            return url.substr(repository.size() + path.size());
        }
    }
    return std::nullopt;
}

} // namespace

/// An installer of a release of the project (".../releases/download/v2.0.0/Emboite_installer.exe"):
/// the only files the update downloads.
bool isReleaseInstaller(const std::string& url) {
    if (!afterRepository(url, "releases/download/") || url.size() > 300 || url.size() < 5 ||
        url.compare(url.size() - 4, 4, ".exe") != 0 || url.find("..") != std::string::npos) {
        return false;
    }
    return std::all_of(url.begin(), url.end(), [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) != 0 || std::string_view("/:.-_").find(c) != std::string_view::npos;
    });
}

bool isNewerRelease(const std::string& url, int major, int minor, int patch) {
    const auto tag = afterRepository(url, "releases/download/v");
    if (!tag) {
        return false;
    }
    constexpr std::size_t kMaxDigits = 6;
    std::array<int, 3> release{};
    std::size_t position = url.size() - tag->size();
    for (std::size_t index = 0; index < release.size(); ++index) {
        const std::size_t start = position;
        while (position < url.size() && std::isdigit(static_cast<unsigned char>(url[position])) != 0 &&
               position - start < kMaxDigits) {
            release[index] = release[index] * 10 + (url[position] - '0');
            ++position;
        }
        const char separator = index + 1 < release.size() ? '.' : '/';
        if (position == start || position >= url.size() || url[position] != separator) {
            return false; // no number, or not "v1.3.4/"
        }
        ++position;
    }
    const std::array<int, 3> running{major, minor, patch};
    return std::lexicographical_compare(running.begin(), running.end(), release.begin(), release.end());
}

bool isOlderThan(const std::filesystem::path& path, std::chrono::hours age) {
    std::error_code error;
    const auto written = std::filesystem::last_write_time(path, error);
    return !error && std::filesystem::file_time_type::clock::now() - written > age;
}

/// A page of the project's repository, with only plain URL characters: the only links the editor
/// may open in the browser.
bool isProjectPage(const std::string& url) {
    if (!afterRepository(url, "") || url.size() > 512) {
        return false;
    }
    return std::all_of(url.begin(), url.end(), [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) != 0 ||
               std::string_view("/:.-_~%?=&#+").find(c) != std::string_view::npos;
    });
}
bool hasProjectExtension(const std::filesystem::path& path) {
    std::string extension = path.extension().u8string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return extension == ".emboite";
}

bool isSavableWithoutAsking(const std::filesystem::path& path, bool isRecent) {
    if (!isRecent || !path.is_absolute() || !hasProjectExtension(path)) {
        return false;
    }
    return std::none_of(path.begin(), path.end(),
                        [](const std::filesystem::path& part) { return part == "." || part == ".."; });
}

ShutdownWatchdog::ShutdownWatchdog(std::chrono::milliseconds limit, std::function<void()> expired)
    : thread_([this, limit, expired = std::move(expired)] {
          std::unique_lock<std::mutex> lock(mutex_);
          if (!cancelled_.wait_for(lock, limit, [this] { return done_; })) {
              expired();
          }
      }) {}

ShutdownWatchdog::~ShutdownWatchdog() {
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        done_ = true;
    }
    cancelled_.notify_all();
    thread_.join();
}

} // namespace emboite::webview::detail
