#include "s2a/userdata.hpp"
#include "s2a/process.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <thread>
#include "atomic_file.hpp"
#include "json_input.hpp"

#include <nlohmann/json.hpp>
#include <utility>

namespace s2a::userdata {

namespace {

namespace fs = std::filesystem;
using Json = nlohmann::json;

constexpr const char* kRecentFile = "recent.json";
constexpr const char* kSettingsFile = "settings.json";
constexpr const char* kAutosaveFile = "autosave.s2a";
constexpr const char* kAutosaveInfoFile = "autosave.json";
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

} // namespace

fs::path defaultDirectory() {
    if (fs::path custom = process::environmentPath("S2A_USER_DIR"); !custom.empty()) {
        return custom;
    }
#if defined(_WIN32)
    fs::path base = process::environmentPath("APPDATA");
    if (base.empty()) {
        base = process::environmentPath("USERPROFILE") / "AppData" / "Roaming";
    }
    return base / "Scratch2Arduino";
#elif defined(__APPLE__)
    return process::environmentPath("HOME") / "Library" / "Application Support" / "Scratch2Arduino";
#else
    fs::path base = process::environmentPath("XDG_CONFIG_HOME");
    if (base.empty()) {
        base = process::environmentPath("HOME") / ".config";
    }
    return base / "scratch2arduino";
#endif
}

Status writeFileAtomically(const fs::path& path, std::string_view bytes) {
    return s2a::detail::writeFileAtomically(path, bytes);
}

Store::Store(fs::path directory) : directory_(std::move(directory)) {}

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

Status Store::addRecentProject(const fs::path& project) {
    const fs::path added = normalized(project);
    std::vector<fs::path> paths = readRecent();
    paths.erase(std::remove_if(paths.begin(), paths.end(),
                               [&added](const fs::path& path) { return normalized(path) == added; }),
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
    return std::any_of(paths.begin(), paths.end(), [&wanted](const fs::path& path) { return normalized(path) == wanted; });
}

// --- Autosave --------------------------------------------------------------------------

Status Store::autosave(const project::Project& project, const fs::path& originalPath) {
    std::error_code error;
    fs::create_directories(directory_, error);
    if (error) {
        return Error{ErrorCode::WriteFailed, "cannot create " + directory_.u8string() + ": " + error.message()};
    }
    if (auto saved = project::save(project, directory_ / kAutosaveFile); !saved.ok()) {
        return saved;
    }
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch());
    const Json info{{"originalPath", originalPath.empty() ? std::string{} : normalized(originalPath).u8string()},
                    {"savedAt", static_cast<std::int64_t>(now.count())}};
    return writeFileAtomically(directory_ / kAutosaveInfoFile, info.dump(2, ' ', false, Json::error_handler_t::replace) + "\n");
}

std::optional<Store::Autosaved> Store::autosaved() const {
    std::error_code error;
    if (!fs::is_regular_file(directory_ / kAutosaveFile, error)) {
        return std::nullopt;
    }
    // A copy kept to save the user's work: read what can be read rather than lose all of it.
    auto loaded = project::load(directory_ / kAutosaveFile, project::ReadOptions{true});
    if (!loaded.ok()) {
        return std::nullopt;
    }
    Autosaved result{std::move(loaded).value(), {}, 0};
    if (const auto info = readJson(directory_ / kAutosaveInfoFile)) {
        if (const auto path = info->find("originalPath"); path != info->end() && path->is_string()) {
            result.originalPath = fs::u8path(path->get<std::string>());
        }
        if (const auto at = info->find("savedAt"); at != info->end() && at->is_number_integer()) {
            result.savedAt = at->get<std::int64_t>();
        }
    }
    return result;
}

void Store::clearAutosave() const {
    std::error_code ignored;
    fs::remove(directory_ / kAutosaveFile, ignored);
    fs::remove(directory_ / kAutosaveInfoFile, ignored);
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
        return Error{ErrorCode::InvalidFormat, "not a Scratch2Arduino blocks file"};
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

} // namespace s2a::userdata
