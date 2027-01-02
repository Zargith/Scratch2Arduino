#include "atomic_file.hpp"

#include <atomic>
#include <string>
#include <system_error>

#ifdef _WIN32
#include <chrono>
#include <thread>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace emboite::detail {

namespace {

namespace fs = std::filesystem;

/// Links followed at most, like the system's own limit: a loop of links ends there.
constexpr int kMaxLinks = 40;

/// The file to replace: the target of a symbolic link (followed by hand, so that a link to a
/// file not created yet stays a link too), so that the link itself stays.
fs::path fileToReplace(const fs::path& path) {
    fs::path current = path;
    for (int hop = 0; hop < kMaxLinks; ++hop) {
        std::error_code error;
        if (!fs::is_symlink(current, error)) {
            return current;
        }
        fs::path target = fs::read_symlink(current, error);
        if (error) {
            return current;
        }
        current = target.is_absolute() ? target : current.parent_path() / target;
    }
    return path; // a loop of links: the link itself is replaced
}

/// A temporary name of its own for each write, beside the file: two windows saving the same
/// file at once never write into the same temporary file (audit #295).
fs::path temporaryFor(const fs::path& path) {
    static std::atomic<unsigned> counter{0};
#ifdef _WIN32
    const unsigned long process = GetCurrentProcessId();
#else
    const long process = static_cast<long>(::getpid());
#endif
    fs::path temporary = path;
    temporary += "." + std::to_string(process) + "-" + std::to_string(++counter) + ".tmp";
    return temporary;
}

#ifdef _WIN32

std::string lastError() {
    return std::system_category().message(static_cast<int>(GetLastError()));
}

Status writeAndFlush(const fs::path& temporary, std::string_view bytes) {
    const HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return Error{ErrorCode::WriteFailed, "cannot create " + temporary.u8string() + ": " + lastError()};
    }
    bool written = true;
    while (written && !bytes.empty()) {
        const DWORD chunk = bytes.size() > 0x40000000U ? 0x40000000U : static_cast<DWORD>(bytes.size());
        DWORD done = 0;
        written = WriteFile(file, bytes.data(), chunk, &done, nullptr) != 0 && done > 0;
        bytes.remove_prefix(done);
    }
    written = written && FlushFileBuffers(file) != 0;
    written = CloseHandle(file) != 0 && written;
    if (!written) {
        return Error{ErrorCode::WriteFailed, "cannot write " + temporary.u8string() + ": " + lastError()};
    }
    return success();
}

/// Tries at most, a moment apart: an antivirus or a cloud folder often holds a file just saved.
constexpr int kReplaceAttempts = 5;
constexpr auto kReplacePause = std::chrono::milliseconds(50);

Status replace(const fs::path& temporary, const fs::path& path) {
    // A hidden or system file stays so (the temporary file was made with plain attributes).
    const DWORD old = GetFileAttributesW(path.c_str());
    if (old != INVALID_FILE_ATTRIBUTES && (old & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) != 0) {
        SetFileAttributesW(temporary.c_str(), old & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_ARCHIVE));
    }
    for (int attempt = 1;; ++attempt) {
        if (MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0) {
            return success();
        }
        const DWORD code = GetLastError();
        const bool held = code == ERROR_SHARING_VIOLATION || code == ERROR_LOCK_VIOLATION || code == ERROR_ACCESS_DENIED;
        if (!held || attempt == kReplaceAttempts) {
            return Error{ErrorCode::WriteFailed, "cannot replace " + path.u8string() + ": " +
                                                     std::system_category().message(static_cast<int>(code))};
        }
        std::this_thread::sleep_for(kReplacePause);
    }
}

#else

std::string lastError() {
    return std::generic_category().message(errno);
}

/// fsync, and on macOS F_FULLFSYNC: there fsync leaves the data in the drive's cache.
bool flushToDisk(int file) {
#ifdef __APPLE__
    if (::fcntl(file, F_FULLFSYNC) == 0) {
        return true;
    }
#endif
    return ::fsync(file) == 0;
}

Status writeAndFlush(const fs::path& temporary, const fs::path& path, std::string_view bytes) {
    // O_EXCL | O_NOFOLLOW: never write through a file or a link someone else put there.
    const int file = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0666);
    if (file < 0) {
        return Error{ErrorCode::WriteFailed, "cannot create " + temporary.u8string() + ": " + lastError()};
    }
    bool written = true;
    struct stat old {};
    if (::stat(path.c_str(), &old) == 0) {
        written = ::fchmod(file, old.st_mode & 0777) == 0; // the new file keeps the old one's permissions
    }
    while (written && !bytes.empty()) {
        const ssize_t done = ::write(file, bytes.data(), bytes.size());
        if (done < 0 && errno == EINTR) {
            continue;
        }
        written = done > 0;
        if (written) {
            bytes.remove_prefix(static_cast<std::size_t>(done));
        }
    }
    written = written && flushToDisk(file);
    const std::string reason = written ? std::string{} : lastError();
    written = ::close(file) == 0 && written;
    if (!written) {
        return Error{ErrorCode::WriteFailed, "cannot write " + temporary.u8string() + ": " + reason};
    }
    return success();
}

Status replace(const fs::path& temporary, const fs::path& path) {
    if (std::rename(temporary.c_str(), path.c_str()) != 0) {
        return Error{ErrorCode::WriteFailed, "cannot replace " + path.u8string() + ": " + lastError()};
    }
    // The rename itself reaches the disk with the folder (best effort: some file systems refuse).
    const fs::path folder = path.has_parent_path() ? path.parent_path() : fs::path(".");
    const int directory = ::open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (directory >= 0) {
        (void)::fsync(directory);
        (void)::close(directory);
    }
    return success();
}

#endif

} // namespace

Status writeFileAtomically(const fs::path& requested, std::string_view bytes) {
    const fs::path path = fileToReplace(requested);
    std::error_code error;
    if (path.has_parent_path()) {
        fs::create_directories(path.parent_path(), error);
        if (error) {
            return Error{ErrorCode::WriteFailed, "cannot create " + path.parent_path().u8string() + ": " + error.message()};
        }
    }
    const fs::path temporary = temporaryFor(path);
#ifdef _WIN32
    Status status = writeAndFlush(temporary, bytes);
#else
    Status status = writeAndFlush(temporary, path, bytes);
#endif
    if (status.ok()) {
        status = replace(temporary, path);
    }
    if (!status.ok()) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
    }
    return status;
}

} // namespace emboite::detail
