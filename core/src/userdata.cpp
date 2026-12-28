#include "emboite/userdata.hpp"
#include "emboite/process.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <thread>
#include "atomic_file.hpp"
#include "json_input.hpp"

#include <nlohmann/json.hpp>
#include <utility>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <csignal>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace emboite::userdata {

namespace {

namespace fs = std::filesystem;
using Json = nlohmann::json;

constexpr const char* kRecentFile = "recent.json";
constexpr const char* kSettingsFile = "settings.json";
/// Left once the files of the old folder were copied (adoptPreviousData).
constexpr const char* kAdoptedMark = "copied-from-scratch2arduino.txt";
/// Written once every autosave is copied: while another file keeps being retried, one that was
/// dismissed since is not copied again.
constexpr const char* kAutosavesMark = "autosaves-copied-from-scratch2arduino.txt";
/// Autosave files: "autosave-<owner>.emboite" and its ".json" (the old single slot "autosave.s2a" has no owner).
constexpr const char* kAutosavePrefix = "autosave";
constexpr std::uintmax_t kMaxAutosaveSize = std::uintmax_t{256} * 1024 * 1024;
/// Bigger files are not ours: they are ignored rather than read into memory.
constexpr std::uintmax_t kMaxJsonSize = std::uintmax_t{1024} * 1024;
constexpr const char* kLibraryFile = "library.json";
/// A library holds many groups: larger limit than the other files.
constexpr std::uintmax_t kMaxLibrarySize = std::uintmax_t{16} * 1024 * 1024;
constexpr std::size_t kMaxNameLength = 80;

/// Name without surrounding spaces or line breaks, not too long, never empty.
std::string cleanName(std::string name) {
    for (char& c : name) {
        if (c == '\n' || c == '\r' || c == '\t') {
            c = ' ';
        }
    }
    const auto first = name.find_first_not_of(' ');
    if (first == std::string::npos) {
        return "?";
    }
    name = name.substr(first, name.find_last_not_of(' ') - first + 1);
    if (name.size() > kMaxNameLength) {
        name.resize(kMaxNameLength);
        while (!name.empty() && (static_cast<unsigned char>(name.back()) & 0xC0U) == 0x80U) {
            name.pop_back(); // do not cut a UTF-8 character in two
        }
        if (!name.empty() && (static_cast<unsigned char>(name.back()) & 0x80U) != 0) {
            name.pop_back();
        }
    }
    return name;
}

/// Content of a small text file, or nothing when it is missing, too big or unreadable.
std::optional<std::string> readSmallFile(const fs::path& path, std::uintmax_t maxSize = kMaxJsonSize) {
    std::error_code error;
    const auto size = fs::file_size(path, error);
    if (error || size > maxSize) {
        return std::nullopt;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::string bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    if (in.bad()) {
        return std::nullopt;
    }
    return bytes;
}

std::optional<Json> readJson(const fs::path& path) {
    const auto bytes = readSmallFile(path);
    if (!bytes) {
        return std::nullopt;
    }
    Json json = detail::parseUntrustedJson(*bytes);
    if (json.is_discarded() || !json.is_object()) {
        return std::nullopt;
    }
    return json;
}

/// Absolute, normalized form used to compare paths.
fs::path normalized(const fs::path& path) {
    std::error_code error;
    fs::path absolute = fs::absolute(path, error);
    return (error ? path : absolute).lexically_normal();
}

/// FNV-1a: ties the original path of an autosave to the exact project file it was written with.
std::uint64_t contentHash(std::string_view bytes) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (const char byte : bytes) {
        hash ^= static_cast<unsigned char>(byte);
        hash *= 1099511628211ULL;
    }
    return hash;
}

/// True when a process of that id is running (an id of 0 or less is nobody's).
bool processRunning(long id) {
    if (id <= 0) {
        return false;
    }
#if defined(_WIN32)
    HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(id));
    if (handle == nullptr) {
        return false;
    }
    DWORD code = 0;
    const bool running = GetExitCodeProcess(handle, &code) != 0 && code == STILL_ACTIVE;
    CloseHandle(handle);
    return running;
#else
    return ::kill(static_cast<pid_t>(id), 0) == 0 || errno == EPERM;
#endif
}

fs::path autosaveFile(const fs::path& directory, long owner, const char* extension) {
    return directory / (std::string(kAutosavePrefix) + "-" + std::to_string(owner) + extension);
}

/// "autosave<extension>" (the old single slot) or "autosave-<digits><extension>".
bool isAutosaveName(const std::string& name, const std::string& extension) {
    const std::string prefix = kAutosavePrefix;
    if (name == prefix + extension) {
        return true;
    }
    if (name.size() <= prefix.size() + 1 + extension.size() || name.rfind(prefix + "-", 0) != 0 ||
        name.compare(name.size() - extension.size(), extension.size(), extension) != 0) {
        return false;
    }
    const std::string id = name.substr(prefix.size() + 1, name.size() - prefix.size() - 1 - extension.size());
    return std::all_of(id.begin(), id.end(), [](char c) { return c >= '0' && c <= '9'; });
}

/// An autosave, also one written before 2.0 (.s2a): nothing else is ours to delete.
bool isAutosaveName(const std::string& name) { return isAutosaveName(name, ".emboite") || isAutosaveName(name, ".s2a"); }

/// An autosave of a window that is gone for good: its id could have been given to another
/// program since, which would look like a running window for ever.
constexpr std::int64_t kAbandonedAfterSeconds = std::int64_t{7} * 24 * 3600;

/// One autosave found on disk: the project file, its owner (0: the old single slot) and its info.
struct AutosaveEntry {
    fs::path project;
    long owner = 0;
    std::optional<Json> info;

    /// True when another window that is still open owns it.
    [[nodiscard]] bool ownedByOpenWindow(long self) const {
        if (owner == self || !processRunning(owner)) {
            return false;
        }
        std::int64_t at = 0;
        if (info) {
            if (const auto found = info->find("savedAt"); found != info->end() && found->is_number_integer()) {
                at = found->get<std::int64_t>();
            }
        }
        const auto now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch());
        return at == 0 || now.count() - at < kAbandonedAfterSeconds;
    }
};

/// The autosaves of the folder, whatever their owners.
std::vector<AutosaveEntry> autosaveEntries(const fs::path& directory) {
    std::vector<AutosaveEntry> entries;
    std::error_code error;
    for (fs::directory_iterator it(directory, error), end; !error && it != end; it.increment(error)) {
        const fs::path& path = it->path();
        const std::string name = path.filename().u8string();
        if (!isAutosaveName(name) || !it->is_regular_file(error)) {
            continue;
        }
        AutosaveEntry entry{path, 0, readJson(fs::path(path).replace_extension(".json"))};
        if (entry.info) {
            if (const auto owner = entry.info->find("owner"); owner != entry.info->end() && owner->is_number_integer()) {
                entry.owner = owner->get<long>();
            }
        }
        entries.push_back(std::move(entry));
    }
    return entries;
}

/// A lock of the user data folder, held while a file is read, changed and written back: two
/// windows doing it at once would each write what they read and lose the other's change (audit
/// #295). A folder is created to take it (creating one is atomic); one left by a crashed window
/// is old enough to be taken over. Best effort: after a few seconds the work goes on without it.
class FolderLock {
public:
    explicit FolderLock(const fs::path& directory) : path_(directory / "write.lock") {
        std::error_code error;
        fs::create_directories(directory, error);
        const auto giveUp = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        while (std::chrono::steady_clock::now() < giveUp) {
            if (fs::create_directory(path_, error)) {
                held_ = true;
                return;
            }
            const auto modified = fs::last_write_time(path_, error);
            if (!error && fs::file_time_type::clock::now() - modified > std::chrono::seconds(10)) {
                fs::remove(path_, error); // left by a window that crashed
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }
    ~FolderLock() {
        if (held_) {
            std::error_code ignored;
            fs::remove(path_, ignored);
        }
    }
    FolderLock(const FolderLock&) = delete;
    FolderLock& operator=(const FolderLock&) = delete;

private:
    fs::path path_;
    bool held_ = false;
};

/// Two paths of the same file: Windows and macOS ignore the case of names (C:\\Users\\A\\p.emboite and
/// c:\\users\\a\\P.EMBOITE are one file there), Linux does not (audit #295).
bool samePath(const fs::path& left, const fs::path& right) {
#if defined(_WIN32) || defined(__APPLE__)
    const auto lower = [](const fs::path& path) {
        std::string text = path.u8string();
        for (char& c : text) {
            c = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
        }
        return text;
    };
    return lower(left) == lower(right);
#else
    return left == right;
#endif
}

/// Where the programs keep the settings of this user.
fs::path userConfigFolder() {
#if defined(_WIN32)
    fs::path base = process::environmentPath("APPDATA");
    return base.empty() ? process::environmentPath("USERPROFILE") / "AppData" / "Roaming" : base;
#elif defined(__APPLE__)
    return process::environmentPath("HOME") / "Library" / "Application Support";
#else
    fs::path base = process::environmentPath("XDG_CONFIG_HOME");
    return base.empty() ? process::environmentPath("HOME") / ".config" : base;
#endif
}

} // namespace

long Store::currentProcessId() noexcept {
#if defined(_WIN32)
    return static_cast<long>(GetCurrentProcessId());
#else
    return static_cast<long>(::getpid());
#endif
}

void adoptPreviousData(const fs::path& previous, const fs::path& current) {
    std::error_code error;
    const fs::path mark = current / kAdoptedMark;
    if (!fs::is_directory(previous, error) || fs::exists(mark, error)) {
        return;
    }
    fs::create_directories(current, error);
    if (error) {
        return;
    }
    const bool autosavesDone = fs::exists(current / kAutosavesMark, error);
    bool autosavesComplete = true;
    bool complete = true;
    fs::directory_iterator it(previous, error);
    for (const fs::directory_iterator end; !error && it != end; it.increment(error)) {
        std::error_code failure;
        const fs::path target = current / it->path().filename();
        const bool autosave = it->path().filename().u8string().rfind("autosave", 0) == 0;
        if (!it->is_regular_file(failure) || fs::exists(target, failure) || (autosave && autosavesDone)) {
            continue;
        }
        // Under another name first: a copy cut short never looks like the file. One per process, for two windows.
        fs::path partial = target;
        partial += ".partial-" + std::to_string(Store::currentProcessId());
        fs::copy_file(it->path(), partial, fs::copy_options::overwrite_existing, failure);
        if (!failure) {
            fs::rename(partial, target, failure);
        }
        if (failure) {
            std::cerr << "Emboîte: cannot copy " << it->path().filename().u8string() << ": " << failure.message() << '\n';
            fs::remove(partial, failure);
            complete = false;
            autosavesComplete = autosavesComplete && !autosave;
        }
    }
    if (autosavesComplete && !error) {
        std::ofstream(current / kAutosavesMark) << "The autosaves of the Scratch2Arduino folder were copied here.\n";
    }
    if (complete && !error) {
        std::ofstream(mark) << "The files of the Scratch2Arduino folder were copied here.\n";
    }
}

fs::path defaultDirectory() {
    if (fs::path custom = process::environmentPath("EMBOITE_USER_DIR"); !custom.empty()) {
        return custom;
    }
#if defined(_WIN32) || defined(__APPLE__)
    return userConfigFolder() / "Emboite";
#else
    return userConfigFolder() / "emboite";
#endif
}

fs::path openDefaultDirectory() {
    fs::path current = defaultDirectory();
    if (process::environmentPath("EMBOITE_USER_DIR").empty()) {
#if defined(_WIN32) || defined(__APPLE__)
        adoptPreviousData(userConfigFolder() / "Scratch2Arduino", current);
#else
        adoptPreviousData(userConfigFolder() / "scratch2arduino", current);
#endif
    }
    return current;
}

Status writeFileAtomically(const fs::path& path, std::string_view bytes) {
    return emboite::detail::writeFileAtomically(path, bytes);
}

Store::Store(fs::path directory, long owner) : directory_(std::move(directory)), owner_(owner) {}

// --- Recent projects -------------------------------------------------------------------

std::vector<fs::path> Store::readRecent() const {
    std::vector<fs::path> paths;
    const auto json = readJson(directory_ / kRecentFile);
    if (!json || !json->contains("recent") || !(*json)["recent"].is_array()) {
        return paths;
    }
    for (const Json& entry : (*json)["recent"]) {
        if (entry.is_string() && !entry.get<std::string>().empty() && paths.size() < kMaxRecent) {
            paths.push_back(fs::u8path(entry.get<std::string>()));
        }
    }
    return paths;
}

std::vector<fs::path> Store::recentProjects() const {
    std::vector<fs::path> paths = readRecent();
    paths.erase(std::remove_if(paths.begin(), paths.end(),
                               [](const fs::path& path) {
                                   std::error_code error;
                                   return !fs::is_regular_file(path, error);
                               }),
                paths.end());
    return paths;
}

namespace {

/// A file that exists but cannot be read as the expected JSON is renamed to "<name>.bad" before a new one
/// is written over it (audit #304): the child's list is not lost to a bad byte, and can be looked at.
void keepUnreadableAside(const fs::path& file) {
    std::error_code error;
    if (!fs::is_regular_file(file, error) || readJson(file)) {
        return;
    }
    fs::path aside = file;
    aside += ".bad";
    fs::rename(file, aside, error);
    if (error) { // the file is then replaced, as before
        std::cerr << "Emboîte: cannot keep " << file.filename().u8string() << " aside: " << error.message() << '\n';
    }
}

} // namespace

Status Store::addRecentProject(const fs::path& project) {
    const FolderLock lock(directory_);
    const fs::path added = normalized(project);
    keepUnreadableAside(directory_ / kRecentFile);
    std::vector<fs::path> paths = readRecent();
    paths.erase(std::remove_if(paths.begin(), paths.end(),
                               [&added](const fs::path& path) { return samePath(normalized(path), added); }),
                paths.end());
    paths.insert(paths.begin(), added);
    if (paths.size() > kMaxRecent) {
        paths.resize(kMaxRecent);
    }
    Json list = Json::array();
    for (const fs::path& path : paths) {
        list.push_back(path.u8string());
    }
    return writeFileAtomically(directory_ / kRecentFile, Json{{"recent", list}}.dump(2, ' ', false, Json::error_handler_t::replace) + "\n");
}

bool Store::isRecentProject(const fs::path& project) const {
    const fs::path wanted = normalized(project);
    const std::vector<fs::path> paths = readRecent();
    return std::any_of(paths.begin(), paths.end(), [&wanted](const fs::path& path) { return samePath(normalized(path), wanted); });
}

// --- Autosave --------------------------------------------------------------------------

Status Store::autosave(const project::Project& project, const fs::path& originalPath) {
    std::error_code error;
    fs::create_directories(directory_, error);
    if (error) {
        return Error{ErrorCode::WriteFailed, "cannot create " + directory_.u8string() + ": " + error.message()};
    }
    const fs::path file = autosaveFile(directory_, owner_, ".emboite");
    if (auto saved = project::save(project, file); !saved.ok()) {
        return saved;
    }
    // The path of the original file goes with a fingerprint of the project file written just
    // before: a crash between the two writes leaves an info that does not match, and the new
    // blocks are then never tied to the old path (audit #295).
    const auto bytes = readSmallFile(file, kMaxAutosaveSize);
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch());
    const Json info{{"originalPath", originalPath.empty() ? std::string{} : normalized(originalPath).u8string()},
                    {"savedAt", static_cast<std::int64_t>(now.count())},
                    {"owner", owner_},
                    {"contentHash", bytes ? contentHash(*bytes) : 0ULL}};
    return writeFileAtomically(autosaveFile(directory_, owner_, ".json"),
                               info.dump(2, ' ', false, Json::error_handler_t::replace) + "\n");
}

std::optional<Store::Autosaved> Store::autosaved() const {
    std::optional<Autosaved> best;
    for (const AutosaveEntry& entry : autosaveEntries(directory_)) {
        // Another window that is still open owns its autosave: not offered here.
        if (entry.ownedByOpenWindow(owner_)) {
            continue;
        }
        // A copy kept to save the user's work: read what can be read rather than lose all of it.
        auto loaded = project::load(entry.project, project::ReadOptions{true});
        if (!loaded.ok()) {
            continue;
        }
        Autosaved result{std::move(loaded).value(), {}, 0};
        if (entry.info) {
            if (const auto at = entry.info->find("savedAt"); at != entry.info->end() && at->is_number_integer()) {
                result.savedAt = at->get<std::int64_t>();
            }
            const auto path = entry.info->find("originalPath");
            const auto hash = entry.info->find("contentHash");
            const auto bytes = readSmallFile(entry.project, kMaxAutosaveSize);
            // The old single slot has no fingerprint: its path is kept as it always was.
            const bool matches = hash == entry.info->end() ? entry.owner == 0
                                                           : bytes && hash->is_number_unsigned() &&
                                                                 hash->get<std::uint64_t>() == contentHash(*bytes);
            if (matches && path != entry.info->end() && path->is_string()) {
                result.originalPath = fs::u8path(path->get<std::string>());
            }
        }
        if (!best || result.savedAt > best->savedAt) {
            best = std::move(result);
        }
    }
    return best;
}

Status Store::clearAutosave() const {
    std::optional<Error> failure;
    for (const AutosaveEntry& entry : autosaveEntries(directory_)) {
        if (entry.ownedByOpenWindow(owner_)) {
            continue; // another open window's work stays
        }
        for (const fs::path& file : {entry.project, fs::path(entry.project).replace_extension(".json")}) {
            std::error_code error;
            fs::remove(file, error);
            if (error && !failure) {
                failure = Error{ErrorCode::WriteFailed, "cannot remove " + file.u8string() + ": " + error.message()};
            }
        }
    }
    return failure ? Status(*failure) : success();
}

// --- "My blocks" -----------------------------------------------------------------------

std::string libraryToJson(const std::vector<SavedBlocks>& groups) {
    Json items = Json::array();
    for (const SavedBlocks& group : groups) {
        items.push_back(
            {{"id", group.id}, {"name", group.name}, {"blocks", Json::parse(project::toJson(group.blocks))}});
    }
    const Json document{{"format", std::string(kLibraryFormatName)},
                        {"formatVersion", kLibraryFormatVersion},
                        {"groups", items}};
    return document.dump(2, ' ', false, Json::error_handler_t::replace) + "\n";
}

namespace {

/// The text of `key`, or "" when it is missing or not a text (json::value() would throw).
std::string textField(const Json& object, const char* key) {
    const auto found = object.find(key);
    return found != object.end() && found->is_string() ? found->get<std::string>() : std::string{};
}

/// The whole number of `key`, or 0 when it is missing or not a whole number.
long long integerField(const Json& object, const char* key) {
    const auto found = object.find(key);
    return found != object.end() && found->is_number_integer() ? found->get<long long>() : 0;
}

/// Parses the library format; `problem` and `skippedGroups` tell which groups were left out.
Result<LibraryContents> parseLibrary(std::string_view json) {
    const Json document = detail::parseUntrustedJson(json);
    if (document.is_discarded()) {
        return Error{ErrorCode::InvalidJson, "the blocks file is not valid JSON"};
    }
    if (!document.is_object() || textField(document, "format") != kLibraryFormatName ||
        !document.contains("groups") || !document["groups"].is_array()) {
        return Error{ErrorCode::InvalidFormat, "not an Emboîte blocks file"};
    }
    const auto version = integerField(document, "formatVersion");
    if (version < 1 || version > kLibraryFormatVersion) {
        return Error{ErrorCode::UnsupportedVersion, "blocks file version " + std::to_string(version)};
    }
    LibraryContents contents;
    for (const Json& item : document["groups"]) {
        // A saved block group, not a project: the blocks it can read are worth keeping.
        auto blocks = item.is_object() && item.contains("blocks")
                          ? project::fromJson(item["blocks"].dump(), project::ReadOptions{true})
                          : Result<project::Project>{Error{ErrorCode::InvalidFormat, "not a group"}};
        if (!blocks.ok()) {
            ++contents.skippedGroups; // one damaged group does not hide the others
            continue;
        }
        const auto id = textField(item, "id");
        contents.groups.push_back({id.empty() ? project::newId() : id, cleanName(textField(item, "name")),
                                   std::move(blocks).value()});
    }
    if (contents.skippedGroups > 0) {
        contents.problem = LibraryProblem::DamagedGroups;
    }
    return contents;
}

/// Copies a damaged library aside, under a name no other copy has, before it is written over.
/// The copy is not flushed to the disk (fsync): it only has to outlive the final write, and the
/// damaged original stays in place when that write fails. While the final write keeps failing
/// (disk full, folder not writable), every attempt adds one more copy.
Status keepAside(const fs::path& file) {
    const auto stamp =
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    const std::string base = "library.damaged-" + std::to_string(stamp);
    constexpr int kMaxCopiesPerSecond = 1000;
    std::error_code error;
    fs::path copy = file.parent_path() / (base + ".json");
    for (int n = 2; fs::exists(copy, error); ++n) {
        if (n > kMaxCopiesPerSecond) {
            return Error{ErrorCode::WriteFailed, "cannot name the copy of the damaged library"};
        }
        copy = file.parent_path() / (base + "-" + std::to_string(n) + ".json");
    }
    fs::copy_file(file, copy, fs::copy_options::none, error);
    if (error) {
        return Error{ErrorCode::WriteFailed, "cannot keep the damaged library aside: " + error.message()};
    }
    return success();
}

} // namespace

Result<std::vector<SavedBlocks>> libraryFromJson(std::string_view json) {
    auto contents = parseLibrary(json);
    if (!contents.ok()) {
        return contents.error();
    }
    return std::move(contents.value().groups);
}

std::string_view libraryProblemKey(LibraryProblem problem) noexcept {
    switch (problem) {
    case LibraryProblem::None:
        return "";
    case LibraryProblem::Unreadable:
        return "library.unreadable";
    case LibraryProblem::CannotOpen:
        return "library.cannot_open";
    case LibraryProblem::NewerVersion:
        return "library.newer_version";
    case LibraryProblem::DamagedGroups:
        return "library.damaged_groups";
    }
    return "";
}

namespace {

enum class LibraryFile { Missing, Read, TooBig, CannotOpen };

/// Reads library.json once: Missing, Read (into `bytes`), TooBig, or CannotOpen.
LibraryFile readLibraryFileOnce(const fs::path& file, std::string& bytes) {
    std::error_code error;
    if (!fs::exists(file, error) && !error) {
        return LibraryFile::Missing;
    }
    const auto size = fs::file_size(file, error);
    if (error) {
        return LibraryFile::CannotOpen;
    }
    if (size > kMaxLibrarySize) {
        return LibraryFile::TooBig;
    }
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return LibraryFile::CannotOpen;
    }
    bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return in.bad() ? LibraryFile::CannotOpen : LibraryFile::Read;
}

/// Reads library.json, trying once more after a short wait when it cannot be opened: an
/// antivirus or a backup tool often holds a file for a moment.
LibraryFile readLibraryFile(const fs::path& file, std::string& bytes) {
    constexpr auto kRetryDelay = std::chrono::milliseconds(200);
    const LibraryFile first = readLibraryFileOnce(file, bytes);
    if (first != LibraryFile::CannotOpen) {
        return first;
    }
    std::this_thread::sleep_for(kRetryDelay);
    return readLibraryFileOnce(file, bytes);
}

LibraryContents withProblem(LibraryProblem problem) {
    LibraryContents contents;
    contents.problem = problem;
    return contents;
}

} // namespace

LibraryContents Store::readLibrary() const {
    std::string bytes;
    switch (readLibraryFile(directory_ / kLibraryFile, bytes)) {
    case LibraryFile::Missing:
        return {};
    case LibraryFile::TooBig:
        return withProblem(LibraryProblem::Unreadable);
    case LibraryFile::CannotOpen:
        return withProblem(LibraryProblem::CannotOpen);
    case LibraryFile::Read:
        break;
    }
    auto contents = parseLibrary(bytes);
    if (contents.ok()) {
        return std::move(contents).value();
    }
    const bool fromNewerVersion =
        contents.error().code == ErrorCode::UnsupportedVersion &&
        integerField(detail::parseUntrustedJson(bytes), "formatVersion") > kLibraryFormatVersion;
    return withProblem(fromNewerVersion ? LibraryProblem::NewerVersion : LibraryProblem::Unreadable);
}

std::vector<SavedBlocks> Store::library() const {
    return readLibrary().groups;
}

Status Store::writeLibrary(const std::vector<SavedBlocks>& groups, const LibraryContents& before) const {
    const fs::path file = directory_ / kLibraryFile;
    switch (before.problem) {
    case LibraryProblem::NewerVersion:
        // Its groups cannot be read here: writing would hide them from the newer version too.
        return Error{ErrorCode::LibraryTooNew, "the library was saved by a newer version"};
    case LibraryProblem::CannotOpen:
        // Not damaged, only out of reach for now: nothing is copied or replaced.
        return Error{ErrorCode::ReadFailed, "cannot open " + file.u8string()};
    case LibraryProblem::Unreadable:
    case LibraryProblem::DamagedGroups:
        // Writing would lose what could not be read: a copy is kept first (audit #190, #305).
        if (auto kept = keepAside(file); !kept.ok()) {
            return kept;
        }
        break;
    case LibraryProblem::None:
        break;
    }
    return writeFileAtomically(file, libraryToJson(groups));
}

Result<SavedBlocks> Store::addToLibrary(std::string name, project::Project blocks) {
    const FolderLock lock(directory_);
    const LibraryContents before = readLibrary();
    std::vector<SavedBlocks> groups = before.groups;
    blocks.assets.clear(); // a group is blocks only
    SavedBlocks group{project::newId(), cleanName(std::move(name)), std::move(blocks)};
    groups.push_back(group);
    if (auto written = writeLibrary(groups, before); !written.ok()) {
        return written.error();
    }
    return group;
}

Status Store::renameInLibrary(std::string_view id, std::string name) {
    const FolderLock lock(directory_);
    const LibraryContents before = readLibrary();
    std::vector<SavedBlocks> groups = before.groups;
    const auto found = std::find_if(groups.begin(), groups.end(), [id](const SavedBlocks& group) { return group.id == id; });
    if (found == groups.end()) {
        return Error{ErrorCode::FileNotFound, "no group " + std::string(id) + " in the library"};
    }
    found->name = cleanName(std::move(name));
    return writeLibrary(groups, before);
}

Status Store::removeFromLibrary(std::string_view id) {
    const FolderLock lock(directory_);
    const LibraryContents before = readLibrary();
    std::vector<SavedBlocks> groups = before.groups;
    const auto found = std::find_if(groups.begin(), groups.end(), [id](const SavedBlocks& group) { return group.id == id; });
    if (found == groups.end()) {
        return Error{ErrorCode::FileNotFound, "no group " + std::string(id) + " in the library"};
    }
    groups.erase(found);
    return writeLibrary(groups, before);
}

Status Store::exportLibrary(const fs::path& file) const {
    const LibraryContents contents = readLibrary();
    switch (contents.problem) {
    case LibraryProblem::NewerVersion:
        return Error{ErrorCode::LibraryTooNew, "the library was saved by a newer version"};
    case LibraryProblem::Unreadable:
    case LibraryProblem::CannotOpen:
        return Error{ErrorCode::ReadFailed, "the library cannot be read: nothing to export"};
    case LibraryProblem::DamagedGroups:
    case LibraryProblem::None:
        break;
    }
    return writeFileAtomically(file, libraryToJson(contents.groups));
}

Result<std::size_t> Store::importLibrary(const fs::path& file) {
    const FolderLock lock(directory_);
    std::error_code error;
    if (!fs::is_regular_file(file, error)) {
        return Error{ErrorCode::FileNotFound, file.u8string() + " does not exist"};
    }
    const auto bytes = readSmallFile(file, kMaxLibrarySize);
    if (!bytes) {
        return Error{ErrorCode::ReadFailed, "cannot read " + file.u8string()};
    }
    auto imported = libraryFromJson(*bytes);
    if (!imported.ok()) {
        return imported.error();
    }
    const LibraryContents before = readLibrary();
    std::vector<SavedBlocks> groups = before.groups;
    const auto nameUsed = [&groups](const std::string& name) {
        return std::any_of(groups.begin(), groups.end(), [&name](const SavedBlocks& group) { return group.name == name; });
    };
    for (SavedBlocks& group : imported.value()) {
        group.id = project::newId();
        if (nameUsed(group.name)) {
            int suffix = 2;
            while (nameUsed(group.name + " (" + std::to_string(suffix) + ")")) {
                ++suffix;
            }
            group.name += " (" + std::to_string(suffix) + ")";
        }
        groups.push_back(std::move(group));
    }
    if (auto written = writeLibrary(groups, before); !written.ok()) {
        return written.error();
    }
    return imported.value().size();
}

namespace {

bool knownLanguage(const std::string& code) {
    return code == "fr" || code == "en";
}

bool knownTheme(const std::string& theme) {
    return theme == "light" || theme == "dark";
}

} // namespace

Settings Store::settings() const {
    Settings settings;
    const auto json = readJson(directory_ / kSettingsFile);
    if (!json || !json->is_object()) {
        return settings;
    }
    if (const auto language = json->find("language"); language != json->end() && language->is_string() &&
                                                      knownLanguage(language->get<std::string>())) {
        settings.language = language->get<std::string>();
    }
    if (const auto check = json->find("checkUpdates"); check != json->end() && check->is_boolean()) {
        settings.checkUpdates = check->get<bool>();
    }
    if (const auto theme = json->find("theme"); theme != json->end() && theme->is_string() &&
                                                knownTheme(theme->get<std::string>())) {
        settings.theme = theme->get<std::string>();
    }
    return settings;
}

Status Store::saveSettings(const Settings& settings) const {
    const Json json{{"language", knownLanguage(settings.language) ? settings.language : std::string{}},
                    {"checkUpdates", settings.checkUpdates},
                    {"theme", knownTheme(settings.theme) ? settings.theme : std::string{}}};
    return writeFileAtomically(directory_ / kSettingsFile, json.dump(2, ' ', false, Json::error_handler_t::replace) + "\n");
}

} // namespace emboite::userdata
