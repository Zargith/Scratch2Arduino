#pragma once

#include "emboite/boards.hpp"
#include "emboite/i18n.hpp"
#include "emboite/result.hpp"

#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace emboite::project {

/// Identifies project.json files and their format version.
inline constexpr std::string_view kFormatName = "scratch2arduino-project";
/// Newest format this version reads. A project is written with the oldest version able to hold
/// it: block projects stay at 1 (older Emboîte versions open them). Projects with code
/// are version 2 in a bare project.json (code inline) and version 3 in an .emboite archive (code in
/// its own file beside project.json): older versions refuse them with a clear "update" message
/// instead of opening them without their code.
inline constexpr int kFormatVersion = 3;
/// Name of the JSON document inside an .emboite archive.
inline constexpr std::string_view kProjectEntry = "project.json";
/// Prefix of the asset entries inside an .emboite archive (images, sounds, saved blocks...).
inline constexpr std::string_view kAssetsPrefix = "assets/";
/// Picture of the project shown in the recent projects list (PNG, optional).
inline constexpr std::string_view kThumbnailEntry = "thumbnail.png";
/// Largest thumbnail kept: a bigger one is refused on save and ignored on open.
inline constexpr std::size_t kMaxThumbnailSize = std::size_t{512} * 1024;

/// Nullable owning pointer with value semantics (deep copy). Lets Block contain blocks.
template <typename T> class Box {
public:
    Box() = default;
    Box(T value) : ptr_(std::make_unique<T>(std::move(value))) {} // NOLINT(google-explicit-constructor)
    Box(const Box& other) : ptr_(other.ptr_ ? std::make_unique<T>(*other.ptr_) : nullptr) {}
    Box(Box&&) noexcept = default;
    Box& operator=(const Box& other) {
        if (this != &other) {
            ptr_ = other.ptr_ ? std::make_unique<T>(*other.ptr_) : nullptr;
        }
        return *this;
    }
    Box& operator=(Box&&) noexcept = default;
    ~Box() = default;

    explicit operator bool() const noexcept { return ptr_ != nullptr; }
    [[nodiscard]] T* get() const noexcept { return ptr_.get(); }
    T& operator*() const noexcept { return *ptr_; }
    T* operator->() const noexcept { return ptr_.get(); }
    void reset() noexcept { ptr_.reset(); }

private:
    std::unique_ptr<T> ptr_;
};

struct Block;

/// Blocks attached one below the other (a script, or the inside of a C-block).
using Stack = std::vector<Block>;

/// Content of a number, text or condition slot.
struct Input {
    std::string value; ///< What the user typed in the slot (shown when no block is plugged in).
    Box<Block> block;  ///< Reporter or boolean block plugged into the slot, if any.
};

/// One block of a script. Arguments are stored by name, as declared in the block catalog.
/// Projects may be incomplete or reference unknown block types: nothing here is checked
/// while editing; the validator reports problems at Build/Run.
struct Block {
    std::string id;                            ///< Unique within the project.
    std::string type;                          ///< Block catalog type, e.g. "pins_digital_write".
    std::map<std::string, std::string> fields; ///< Pin, dropdown and variable arguments.
    std::map<std::string, Input> inputs;       ///< Number, text and boolean arguments.
    std::map<std::string, Stack> statements;   ///< Stacks inside C-blocks.
};

/// A stack of blocks placed on the workspace.
struct Script {
    double x = 0;
    double y = 0;
    Stack blocks;
};

struct Variable {
    std::string id;
    std::string name;
    double initialValue = 0;
};

/// A function made by the user: a "define" script, run by "call" blocks.
struct Function {
    std::string id;
    std::string name;
    /// Names of its number inputs, in the order of the slots of the "call" blocks (ARG1, ARG2...);
    /// empty for a function without inputs. Read inside the function by "parameter" blocks.
    std::vector<std::string> parameters;
};

/// Most inputs a function can have (slots ARG1..ARG4 of "call").
inline constexpr std::size_t kMaxFunctionParameters = 4;

/// How the program of a project is written.
enum class ProgramLanguage {
    Blocks,     ///< Scratch-style blocks (the scripts).
    Cpp,        ///< Arduino C++ sketch typed by the user (compiled and uploaded like the blocks).
    Python,     ///< Python run on the computer, driving the board through the Live mode.
    JavaScript, ///< JavaScript run on the computer, driving the board through the Live mode.
};

/// "blocks", "cpp", "python", "javascript" (the value stored in project.json).
[[nodiscard]] std::string_view programLanguageId(ProgramLanguage language) noexcept;
/// The language of an id of programLanguageId(); nullopt when unknown.
[[nodiscard]] std::optional<ProgramLanguage> programLanguageFromId(std::string_view id) noexcept;

/// The code files of a project inside an .emboite archive.
enum class CodeFile {
    MyCode,  ///< "My code" beside the blocks: my_code.cpp / .py / .js
    Program, ///< Whole program of a text project: program.cpp / .py / .js
};

/// Name of a code file in an .emboite archive, e.g. "my_code.py" ("" for ProgramLanguage::Blocks).
[[nodiscard]] std::string codeFileName(CodeFile file, ProgramLanguage language);

/// Code written by the user beside the blocks (the "My code" file): its functions and global
/// variables become blocks of the "My code" category. C++ is compiled with the blocks (Upload);
/// Python and JavaScript run on the computer with the blocks (Live mode).
struct UserCode {
    ProgramLanguage language = ProgramLanguage::Cpp; ///< Cpp, Python or JavaScript.
    std::string code;
};

/// An Arduino library the project needs besides those of its blocks (for code typed in
/// "My code" or a C++ program). Installed by the Build when missing, so the project builds
/// on another computer too.
struct Library {
    std::string name;    ///< Name in the Arduino registry ("ArduinoJson").
    std::string version; ///< Empty: any version (the latest is installed when missing).
};

struct Project {
    std::string name;
    std::string boardId{BoardDatabase::kDefaultBoardId};
    std::vector<Variable> variables;
    std::vector<Function> functions;
    std::vector<Script> scripts;
    /// Language the program is written in. A text project keeps its blocks (scripts): going back
    /// to the blocks finds them as they were.
    ProgramLanguage language = ProgramLanguage::Blocks;
    /// The program of a text project (C++, Python or JavaScript source), empty for blocks.
    std::string code;
    /// The user's own code file, used with the blocks (block projects only).
    std::optional<UserCode> userCode;
    /// Libraries chosen in the library manager.
    std::vector<Library> libraries;
    /// Extra files stored in the archive under assets/ (path without the prefix -> bytes).
    std::map<std::string, std::string> assets;
    /// PNG picture of the project (thumbnail.png in the archive), empty when there is none.
    std::string thumbnail;
    /// Version of Emboîte that saved the .emboite archive ("" when unknown). Written by
    /// toArchive(), read by fromArchive(); not part of toJson().
    std::string savedWith;
};

/// A new project: default board and a "when the program starts" block, named in `language`.
[[nodiscard]] Project newProject(Language language);

/// A random identifier for blocks and variables.
[[nodiscard]] std::string newId();

/// Calls `visit(const Block&)` for every block of the project, scripts in order, depth first.
template <typename Visitor> void forEachBlock(const Stack& stack, Visitor&& visit);

template <typename Visitor> void forEachBlock(const Block& block, Visitor&& visit) {
    visit(block);
    for (const auto& [name, input] : block.inputs) {
        if (input.block) {
            forEachBlock(*input.block, visit);
        }
    }
    for (const auto& [name, stack] : block.statements) {
        forEachBlock(stack, visit);
    }
}

template <typename Visitor> void forEachBlock(const Stack& stack, Visitor&& visit) {
    for (const Block& block : stack) {
        forEachBlock(block, visit);
    }
}

template <typename Visitor> void forEachBlock(const Project& project, Visitor&& visit) {
    for (const Script& script : project.scripts) {
        forEachBlock(script.blocks, visit);
    }
}

// --- project.json --------------------------------------------------------------------

/// Serializes the project (without assets) to project.json. Deterministic: the same project
/// always gives the same bytes (sorted keys, 2-space indentation, final newline).
[[nodiscard]] std::string toJson(const Project& project);

/// How a reader treats a project made with a newer Emboîte (audit #188).
struct ReadOptions {
    /// False: a newer format version, or a part this version does not know (a top-level key added
    /// later), gives ErrorCode::UnsupportedVersion, so that nothing is lost silently at the next
    /// save. True (the user accepted the loss): what this version understands is read, the rest
    /// is left out.
    bool acceptNewer = false;
};

/// Parses project.json, upgrading older format versions. Only the structure is checked.
[[nodiscard]] Result<Project> fromJson(std::string_view json, ReadOptions options = {});

// --- .emboite archives ---------------------------------------------------------------------

/// Builds the bytes of an .emboite archive. Deterministic. Layout:
///   project.json    blocks and settings; code is referenced by file name ({"file": "my_code.py"})
///   my_code.<ext>   "My code" file beside the blocks (when there is one)
///   program.<ext>   whole program of a text project (C++, Python or JavaScript)
///   thumbnail.png   picture of the project (when there is one)
///   assets/...      extra files
[[nodiscard]] Result<std::string> toArchive(const Project& project);

/// Reads an .emboite archive from memory.
[[nodiscard]] Result<Project> fromArchive(std::string_view bytes, ReadOptions options = {});

/// Saves an .emboite file. Writes a temporary file first, so an existing project is never left
/// half-written.
[[nodiscard]] Status save(const Project& project, const std::filesystem::path& path);

/// The thumbnail of an .emboite file without reading the whole project ("" when it has none, or when
/// the file cannot be read: it is only a picture).
[[nodiscard]] std::string thumbnailOf(const std::filesystem::path& path);

/// Opens an .emboite file.
/// Reads an .emboite archive, or a bare project.json (as in examples/projects).
[[nodiscard]] Result<Project> load(const std::filesystem::path& path, ReadOptions options = {});

} // namespace emboite::project
