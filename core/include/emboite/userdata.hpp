#pragma once

#include "emboite/project.hpp"
#include "emboite/result.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace emboite::userdata {

/// Folder of the user's own data (recent projects, autosave...):
/// %APPDATA%\Emboite on Windows, ~/Library/Application Support/Emboite on
/// macOS, $XDG_CONFIG_HOME/emboite (~/.config/emboite) elsewhere.
/// The environment variable EMBOITE_USER_DIR replaces it (tests, portable installations).
/// Not created here: the Store creates it on the first write.
[[nodiscard]] std::filesystem::path defaultDirectory();

/// defaultDirectory(), for the program itself: the first time, the files of the folder used under
/// the old name (Scratch2Arduino, before 2.0) are copied into it.
[[nodiscard]] std::filesystem::path openDefaultDirectory();

/// Copies the files of `previous` missing in `current`, once: a mark is then left in `current`. The
/// sub-folders are not copied (on macOS, the downloaded boards are there: several GB), and `previous`
/// is left as it is. A failure is tried again at the next start.
void adoptPreviousData(const std::filesystem::path& previous, const std::filesystem::path& current);

/// Writes `bytes` to `path` through a temporary file flushed to the disk, so the old content is
/// never left half-written or empty, even after a power cut. Creates the parent folders; keeps
/// a symbolic link and the old file's permissions (POSIX).
[[nodiscard]] Status writeFileAtomically(const std::filesystem::path& path, std::string_view bytes);

/// Identifies "My blocks" files (library.json, exported .emblocs) and their version.
inline constexpr std::string_view kLibraryFormatName = "scratch2arduino-blocks";
inline constexpr int kLibraryFormatVersion = 1;

/// A group of blocks of the "My blocks" library.
struct SavedBlocks {
    std::string id;
    std::string name;
    project::Project blocks;
};

/// Serializes groups to the library format (deterministic).
[[nodiscard]] std::string libraryToJson(const std::vector<SavedBlocks>& groups);

/// Parses the library format. Groups that are not valid are skipped; a document that is not
/// a library at all is an error.
[[nodiscard]] Result<std::vector<SavedBlocks>> libraryFromJson(std::string_view json);

/// What went wrong when the user's library was read (issue #305). The editor tells the user,
/// instead of showing an empty or partial library without a word.
enum class LibraryProblem {
    None,
    Unreadable,    ///< library.json is damaged or too big: shown empty.
    CannotOpen,    ///< library.json cannot be opened now (locked, read error): shown empty, never written over.
    NewerVersion,  ///< Saved by a newer Emboîte: shown empty and never written over.
    DamagedGroups, ///< Some groups could not be read: the others are shown.
};

/// Translation key of the message telling the user about `problem` ("" for None). The message
/// takes a {folder} parameter (where the copies of a damaged library are kept) and, for
/// DamagedGroups, a {count} one.
[[nodiscard]] std::string_view libraryProblemKey(LibraryProblem problem) noexcept;

/// The user's library as read from the disk.
struct LibraryContents {
    std::vector<SavedBlocks> groups;
    LibraryProblem problem = LibraryProblem::None;
    std::size_t skippedGroups = 0; ///< Groups left out (DamagedGroups).
};

/// The user's preferences (the Settings window of the editor).
struct Settings {
    /// "fr" or "en"; empty: the language of the system.
    std::string language;
    /// Look for a newer release of Emboîte in the background at start-up.
    bool checkUpdates = true;
    /// "light" or "dark"; empty: the one of the system.
    std::string theme;
};

inline bool operator==(const Settings& a, const Settings& b) {
    return a.language == b.language && a.checkUpdates == b.checkUpdates && a.theme == b.theme;
}

/// The user's data in one folder. Every reader tolerates missing or damaged files (it
/// behaves as if they were empty): this data is a convenience, never a reason to fail.
class Store {
public:
    /// Recent projects kept in the list.
    static constexpr std::size_t kMaxRecent = 10;

    /// `owner` names this window's autosave files (the process id): two windows never write the
    /// same autosave, and one is restored only once its owner is gone (audit #295).
    explicit Store(std::filesystem::path directory, long owner = currentProcessId());

    /// The id of this process, as the Store names its own files.
    [[nodiscard]] static long currentProcessId() noexcept;

    [[nodiscard]] const std::filesystem::path& directory() const noexcept { return directory_; }

    // --- Recent projects -------------------------------------------------------------

    /// Projects opened or saved lately, newest first. Files that no longer exist are left out.
    [[nodiscard]] std::vector<std::filesystem::path> recentProjects() const;

    /// Puts `project` (made absolute) at the top of the list, without duplicates.
    [[nodiscard]] Status addRecentProject(const std::filesystem::path& project);

    /// True when `project` is in the list: the editor may only reopen those by path.
    [[nodiscard]] bool isRecentProject(const std::filesystem::path& project) const;

    // --- Autosave ------------------------------------------------------------------------

    struct Autosaved {
        project::Project project;
        /// Where the project was last saved by the user; empty for a never saved project.
        std::filesystem::path originalPath;
        /// When the autosave was written (seconds since 1970-01-01 UTC).
        std::int64_t savedAt = 0;
    };

    /// Keeps a copy of the project being edited, restored after a crash or a close without saving.
    [[nodiscard]] Status autosave(const project::Project& project, const std::filesystem::path& originalPath);

    /// The last autosave that is not another running window's, if one is there and readable.
    [[nodiscard]] std::optional<Autosaved> autosaved() const;

    /// Forgets the autosaves of this window and of the windows that are gone (the project was
    /// saved, or the user dropped it); a running window's own are left alone. An error when a
    /// file could not be removed: the work would be offered again.
    [[nodiscard]] Status clearAutosave() const;

    // --- "My blocks" -----------------------------------------------------------------
    // Groups of blocks saved by the user to reuse them in any project. They are made of
    // existing block types only (users never create new types).

    /// The library, in the order the groups were saved.
    [[nodiscard]] std::vector<SavedBlocks> library() const;

    /// The library and what went wrong while reading it. Before a change is written, a damaged
    /// library.json (unreadable, or with groups that were left out) is copied aside as
    /// library.damaged-<seconds>[-<n>].json in directory(). A library from a newer version, or
    /// one that cannot be opened now, is never written over: every change gives
    /// ErrorCode::LibraryTooNew or ErrorCode::ReadFailed.
    [[nodiscard]] LibraryContents readLibrary() const;

    /// Saves a group (`blocks`: a project holding its script(s) and the variables and
    /// functions it uses). The name is trimmed; an empty one becomes "?". Returns the
    /// stored group, with its new id.
    [[nodiscard]] Result<SavedBlocks> addToLibrary(std::string name, project::Project blocks);

    /// Renames a group; FileNotFound when there is no group `id`.
    [[nodiscard]] Status renameInLibrary(std::string_view id, std::string name);

    /// Removes a group; FileNotFound when there is no group `id`.
    [[nodiscard]] Status removeFromLibrary(std::string_view id);

    /// Writes the whole library to a .emblocs file, to share it or take it to another computer.
    /// Refused (LibraryTooNew, ReadFailed) when the library cannot be read: an empty export would
    /// look like a backup. With damaged groups, the readable ones are exported.
    [[nodiscard]] Status exportLibrary(const std::filesystem::path& file) const;

    /// Adds the groups of a .emblocs file to the library (new ids, a name already used gets
    /// " (2)", " (3)"...). Returns how many groups were added.
    [[nodiscard]] Result<std::size_t> importLibrary(const std::filesystem::path& file);

    // --- Settings --------------------------------------------------------------------

    /// The saved settings; the defaults when there are none, or for a value that is not valid.
    [[nodiscard]] Settings settings() const;

    /// Saves the settings (settings.json). An unknown language is saved as "" (the system's).
    [[nodiscard]] Status saveSettings(const Settings& settings) const;

private:
    /// Writes `groups` over the library read as `before` (see readLibrary()).
    [[nodiscard]] Status writeLibrary(const std::vector<SavedBlocks>& groups, const LibraryContents& before) const;

    [[nodiscard]] std::vector<std::filesystem::path> readRecent() const;

    std::filesystem::path directory_;
    long owner_ = 0;
};

} // namespace emboite::userdata
