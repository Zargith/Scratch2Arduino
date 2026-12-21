#include "s2a/userdata.hpp"
#include "s2a/codegen.hpp"
#include "s2a/project.hpp"

#include <algorithm>

#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <thread>
#include <iterator>
#include <vector>
#include <string>

namespace {

namespace fs = std::filesystem;
using s2a::userdata::Store;

class TempDir {
public:
    TempDir() : path_(fs::temp_directory_path() / ("s2a-userdata-" + s2a::project::newId())) {}
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    TempDir(TempDir&&) = delete;
    TempDir& operator=(TempDir&&) = delete;
    ~TempDir() {
        std::error_code ignored;
        fs::remove_all(path_, ignored);
    }
    [[nodiscard]] const fs::path& path() const { return path_; }

private:
    fs::path path_;
};

void touch(const fs::path& path) {
    fs::create_directories(path.parent_path());
    std::ofstream(path) << "x";
}

void write(const fs::path& path, const std::string& content) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << content;
}

TEST(UserData, EmptyFolderHasNothing) {
    const TempDir dir;
    const Store store(dir.path() / "data"); // does not exist yet
    EXPECT_TRUE(store.recentProjects().empty());
    EXPECT_FALSE(store.autosaved().has_value());
    EXPECT_FALSE(store.isRecentProject(dir.path() / "a.s2a"));
    EXPECT_TRUE(store.clearAutosave().ok()); // nothing to remove: no error
}

TEST(UserData, RecentProjectsNewestFirstWithoutDuplicates) {
    const TempDir dir;
    Store store(dir.path() / "data");
    const fs::path a = dir.path() / "a.s2a";
    const fs::path b = dir.path() / "b été.s2a"; // non-ASCII on purpose
    touch(a);
    touch(b);
    ASSERT_TRUE(store.addRecentProject(a).ok());
    ASSERT_TRUE(store.addRecentProject(b).ok());
    ASSERT_TRUE(store.addRecentProject(dir.path() / "." / "a.s2a").ok()); // same file, other spelling

    const auto recent = store.recentProjects();
    ASSERT_EQ(recent.size(), 2U);
    EXPECT_EQ(recent[0], a.lexically_normal());
    EXPECT_EQ(recent[1], b.lexically_normal());
    EXPECT_TRUE(store.isRecentProject(b));
    EXPECT_FALSE(store.isRecentProject(dir.path() / "other.s2a"));

    // Read again by another store (next start of the program).
    EXPECT_EQ(Store(dir.path() / "data").recentProjects(), recent);
}

// Audit #304: a recent list that cannot be read is kept aside, not silently overwritten.
TEST(UserData, KeepsAnUnreadableRecentListAsideBeforeWritingANewOne) {
    const TempDir dir;
    fs::create_directories(dir.path());
    {
        std::ofstream(dir.path() / "recent.json") << "{ this is not json";
    }
    Store store(dir.path());
    ASSERT_TRUE(store.addRecentProject(dir.path() / "a.s2a").ok());
    EXPECT_TRUE(fs::exists(dir.path() / "recent.json.bad"));
    std::ifstream kept(dir.path() / "recent.json.bad");
    const std::string bytes{std::istreambuf_iterator<char>(kept), std::istreambuf_iterator<char>()};
    EXPECT_EQ(bytes, "{ this is not json");
    EXPECT_TRUE(store.isRecentProject(dir.path() / "a.s2a"));
}

TEST(UserData, RecentProjectsAreCappedAndSkipMissingFiles) {
    const TempDir dir;
    Store store(dir.path());
    for (std::size_t i = 0; i < Store::kMaxRecent + 3; ++i) {
        const fs::path file = dir.path() / ("p" + std::to_string(i) + ".s2a");
        touch(file);
        ASSERT_TRUE(store.addRecentProject(file).ok());
    }
    auto recent = store.recentProjects();
    ASSERT_EQ(recent.size(), Store::kMaxRecent);
    EXPECT_EQ(recent.front().filename(), fs::path("p12.s2a"));

    fs::remove(dir.path() / "p12.s2a");
    recent = store.recentProjects();
    EXPECT_EQ(recent.size(), Store::kMaxRecent - 1);
    EXPECT_EQ(recent.front().filename(), fs::path("p11.s2a"));
}

TEST(UserData, DamagedFilesAreIgnored) {
    const TempDir dir;
    write(dir.path() / "recent.json", "{ not json");
    write(dir.path() / "autosave.s2a", "garbage");
    Store store(dir.path());
    EXPECT_TRUE(store.recentProjects().empty());
    EXPECT_FALSE(store.autosaved().has_value());

    write(dir.path() / "recent.json", R"({"recent": [42, "", null]})");
    EXPECT_TRUE(store.recentProjects().empty());

    // A damaged list is replaced by the next addition.
    const fs::path a = dir.path() / "a.s2a";
    touch(a);
    ASSERT_TRUE(store.addRecentProject(a).ok());
    EXPECT_EQ(store.recentProjects().size(), 1U);
}

TEST(UserData, AutosaveRoundTripAndClear) {
    const TempDir dir;
    Store store(dir.path() / "data");
    s2a::project::Project project = s2a::project::newProject(s2a::Language::French);
    project.name = "Mon robot";
    project.variables.push_back({"v1", "vitesse", 2});

    ASSERT_TRUE(store.autosave(project, dir.path() / "robot.s2a").ok());
    auto restored = store.autosaved();
    ASSERT_TRUE(restored.has_value());
    EXPECT_EQ(s2a::project::toJson(restored->project), s2a::project::toJson(project));
    EXPECT_EQ(restored->originalPath, (dir.path() / "robot.s2a").lexically_normal());
    EXPECT_GT(restored->savedAt, 0);

    // A never saved project has no original path.
    ASSERT_TRUE(store.autosave(project, {}).ok());
    restored = store.autosaved();
    ASSERT_TRUE(restored.has_value());
    EXPECT_TRUE(restored->originalPath.empty());

    EXPECT_TRUE(store.clearAutosave().ok());
    EXPECT_FALSE(store.autosaved().has_value());
}

// Audit #295: two windows adding to "My blocks" at the same time lose nothing.
TEST(UserData, TwoWindowsAddingToTheLibraryLoseNothing) {
    const TempDir dir;
    const auto addMany = [&dir](int count) {
        Store window(dir.path()); // its own Store, as another window has
        for (int i = 0; i < count; ++i) {
            ASSERT_TRUE(window.addToLibrary("g" + std::to_string(i), s2a::project::newProject(s2a::Language::French)).ok());
        }
    };
    std::thread first([&] { addMany(15); });
    std::thread second([&] { addMany(15); });
    first.join();
    second.join();
    EXPECT_EQ(Store(dir.path()).library().size(), 30U);
}

// Audit #295: each window has its own autosave; one is restored only when its window is gone.
constexpr long kDeadWindow = 2147480000; // no process has such an id
TEST(UserData, ARunningWindowsAutosaveIsNotOfferedNorCleared) {
    const TempDir dir;
    s2a::project::Project project = s2a::project::newProject(s2a::Language::French);
    project.name = "Fenetre A";
    // The owner is this very process: it counts as another window that is still open.
    Store windowA(dir.path(), Store::currentProcessId());
    ASSERT_TRUE(windowA.autosave(project, {}).ok());

    Store windowB(dir.path(), 7); // another id: a second window
    EXPECT_FALSE(windowB.autosaved().has_value());
    EXPECT_TRUE(windowB.clearAutosave().ok());
    EXPECT_TRUE(windowA.autosaved().has_value()); // B did not take A's work away
}

TEST(UserData, TheAutosaveOfAClosedWindowIsOfferedAndThenCleared) {
    const TempDir dir;
    s2a::project::Project project = s2a::project::newProject(s2a::Language::French);
    project.name = "Plantage";
    Store crashed(dir.path(), kDeadWindow);
    ASSERT_TRUE(crashed.autosave(project, dir.path() / "robot.s2a").ok());

    Store next(dir.path(), Store::currentProcessId());
    const auto restored = next.autosaved();
    ASSERT_TRUE(restored.has_value());
    EXPECT_EQ(restored->project.name, "Plantage");
    EXPECT_EQ(restored->originalPath, (dir.path() / "robot.s2a").lexically_normal());
    EXPECT_TRUE(next.clearAutosave().ok());
    EXPECT_FALSE(next.autosaved().has_value());
}

TEST(UserData, ANewAutosaveIsNeverTiedToThePathOfAnOlderOne) {
    const TempDir dir;
    s2a::project::Project first = s2a::project::newProject(s2a::Language::French);
    first.name = "Ancien";
    Store crashed(dir.path(), kDeadWindow);
    ASSERT_TRUE(crashed.autosave(first, dir.path() / "ancien.s2a").ok());
    // The crash: the project file of a newer project was written, the info was not.
    s2a::project::Project second = s2a::project::newProject(s2a::Language::French);
    second.name = "Nouveau";
    ASSERT_TRUE(s2a::project::save(second, dir.path() / ("autosave-" + std::to_string(kDeadWindow) + ".s2a")).ok());

    const auto restored = Store(dir.path(), Store::currentProcessId()).autosaved();
    ASSERT_TRUE(restored.has_value());
    EXPECT_EQ(restored->project.name, "Nouveau");
    EXPECT_TRUE(restored->originalPath.empty()); // saving would not overwrite ancien.s2a
}

#if defined(_WIN32) || defined(__APPLE__)
TEST(UserData, RecentPathsDifferingOnlyByCaseAreOneFile) {
    const TempDir dir;
    Store store(dir.path());
    const fs::path file = dir.path() / "Robot.s2a";
    touch(file);
    ASSERT_TRUE(store.addRecentProject(file).ok());
    EXPECT_TRUE(store.isRecentProject(dir.path() / "ROBOT.S2A"));
    ASSERT_TRUE(store.addRecentProject(dir.path() / "robot.s2a").ok());
    EXPECT_EQ(store.recentProjects().size(), 1U);
}
#endif

TEST(UserData, WriteFileAtomicallyReplacesContent) {
    const TempDir dir;
    const fs::path file = dir.path() / "sub" / "file.txt";
    ASSERT_TRUE(s2a::userdata::writeFileAtomically(file, "one").ok());
    ASSERT_TRUE(s2a::userdata::writeFileAtomically(file, "two").ok());
    std::ifstream in(file);
    std::string content;
    in >> content;
    EXPECT_EQ(content, "two");
    EXPECT_FALSE(fs::exists(dir.path() / "sub" / "file.txt.tmp"));
}

/// A group: "set score to 0" then "call flash" (uses a variable and a function).
s2a::project::Project group() {
    s2a::project::Project blocks;
    blocks.name = "groupe";
    blocks.variables.push_back({"v1", "score", 0});
    blocks.functions.push_back({"f1", "flash", {}});
    s2a::project::Block set;
    set.id = "b1";
    set.type = "variables_set";
    set.fields["VARIABLE"] = "v1";
    set.inputs["VALUE"].value = "0";
    s2a::project::Block call;
    call.id = "b2";
    call.type = "functions_call";
    call.fields["FUNCTION"] = "f1";
    blocks.scripts.push_back({0, 0, {set, call}});
    return blocks;
}

// Audit #328: save a group, use it in a project, save and reopen the .s2a, generate the same sketch.
TEST(UserData, ASavedGroupUsedInAProjectSurvivesSavingAndReopening) {
    const TempDir dir;
    Store store(dir.path() / "data");
    ASSERT_TRUE(store.addToLibrary("Remise", group()).ok());
    const auto groups = store.library();
    ASSERT_EQ(groups.size(), 1U);

    // What the editor does when a group is dropped on a project: its parts join the project.
    s2a::project::Project project = s2a::project::newProject(s2a::Language::English);
    const s2a::project::Project& taken = groups[0].blocks;
    project.variables.insert(project.variables.end(), taken.variables.begin(), taken.variables.end());
    project.functions.insert(project.functions.end(), taken.functions.begin(), taken.functions.end());
    s2a::project::Block hat;
    hat.id = "hat";
    hat.type = "events_when_program_starts";
    s2a::project::Script script = taken.scripts[0];
    script.blocks.insert(script.blocks.begin(), hat);
    project.scripts.push_back(script);

    const auto bytes = s2a::project::toArchive(project);
    ASSERT_TRUE(bytes.ok());
    const auto reopened = s2a::project::fromArchive(bytes.value());
    ASSERT_TRUE(reopened.ok());
    EXPECT_EQ(s2a::codegen::generate(reopened.value()).source, s2a::codegen::generate(project).source);
    EXPECT_NE(s2a::codegen::generate(project).source.find("score"), std::string::npos);
}

// A group from another computer with block types this version does not know is kept as it is:
// importing never throws away what it cannot read, and the project loads.
TEST(UserData, ImportingAGroupWithUnknownBlockTypesKeepsItsBlocks) {
    const TempDir dir;
    Store source(dir.path() / "source");
    s2a::project::Project strange = group();
    strange.scripts[0].blocks[0].type = "from_a_newer_version";
    ASSERT_TRUE(source.addToLibrary("Nouveau", strange).ok());
    const fs::path file = dir.path() / "groups.json";
    ASSERT_TRUE(source.exportLibrary(file).ok());

    Store target(dir.path() / "target");
    const auto imported = target.importLibrary(file);
    ASSERT_TRUE(imported.ok());
    EXPECT_EQ(imported.value(), 1U);
    const auto groups = target.library();
    ASSERT_EQ(groups.size(), 1U);
    EXPECT_EQ(groups[0].blocks.scripts[0].blocks[0].type, "from_a_newer_version");
}

TEST(UserData, LibraryAddRenameRemove) {
    const TempDir dir;
    Store store(dir.path() / "data");
    EXPECT_TRUE(store.library().empty());

    auto first = store.addToLibrary("  Remise à zéro\n", group());
    ASSERT_TRUE(first.ok());
    EXPECT_EQ(first.value().name, "Remise à zéro");
    auto second = store.addToLibrary("", group());
    ASSERT_TRUE(second.ok());
    EXPECT_EQ(second.value().name, "?");
    EXPECT_NE(first.value().id, second.value().id);

    auto groups = Store(dir.path() / "data").library();
    ASSERT_EQ(groups.size(), 2U);
    EXPECT_EQ(groups[0].name, "Remise à zéro");
    EXPECT_EQ(s2a::project::toJson(groups[0].blocks), s2a::project::toJson(group()));

    ASSERT_TRUE(store.renameInLibrary(second.value().id, "Clignoter").ok());
    EXPECT_EQ(store.library()[1].name, "Clignoter");
    ASSERT_TRUE(store.removeFromLibrary(first.value().id).ok());
    groups = store.library();
    ASSERT_EQ(groups.size(), 1U);
    EXPECT_EQ(groups[0].name, "Clignoter");

    EXPECT_EQ(store.renameInLibrary("missing", "x").error().code, s2a::ErrorCode::FileNotFound);
    EXPECT_EQ(store.removeFromLibrary("missing").error().code, s2a::ErrorCode::FileNotFound);
}

TEST(UserData, LibraryNamesAreShortened) {
    const TempDir dir;
    Store store(dir.path());
    std::string longName;
    for (int i = 0; i < 100; ++i) {
        longName += "é"; // 2 bytes each: the cut must not split one
    }
    auto added = store.addToLibrary(longName, group());
    ASSERT_TRUE(added.ok());
    EXPECT_LE(added.value().name.size(), 80U);
    EXPECT_EQ(added.value().name.size() % 2, 0U);
}

TEST(UserData, LibrarySurvivesExportAndImport) {
    const TempDir dir;
    Store home(dir.path() / "home");
    ASSERT_TRUE(home.addToLibrary("Remise à zéro", group()).ok());
    ASSERT_TRUE(home.addToLibrary("Clignoter", group()).ok());
    const fs::path file = dir.path() / "mes blocs.s2ablocks";
    ASSERT_TRUE(home.exportLibrary(file).ok());

    // Another computer, which already has a group with the same name.
    Store school(dir.path() / "school");
    ASSERT_TRUE(school.addToLibrary("Clignoter", group()).ok());
    auto imported = school.importLibrary(file);
    ASSERT_TRUE(imported.ok());
    EXPECT_EQ(imported.value(), 2U);
    const auto groups = school.library();
    ASSERT_EQ(groups.size(), 3U);
    EXPECT_EQ(groups[1].name, "Remise à zéro");
    EXPECT_EQ(groups[2].name, "Clignoter (2)");
    EXPECT_EQ(s2a::project::toJson(groups[1].blocks), s2a::project::toJson(group()));
    EXPECT_NE(groups[1].id, home.library()[0].id); // new ids

    // Importing twice keeps adding, with other names.
    ASSERT_TRUE(school.importLibrary(file).ok());
    EXPECT_EQ(school.library().back().name, "Clignoter (3)");
}

TEST(UserData, LibraryImportRejectsOtherFiles) {
    const TempDir dir;
    Store store(dir.path());
    write(dir.path() / "bad.s2ablocks", "{ nope");
    EXPECT_EQ(store.importLibrary(dir.path() / "bad.s2ablocks").error().code, s2a::ErrorCode::InvalidJson);
    write(dir.path() / "project.s2ablocks", R"({"format": "scratch2arduino-project", "groups": []})");
    EXPECT_EQ(store.importLibrary(dir.path() / "project.s2ablocks").error().code, s2a::ErrorCode::InvalidFormat);
    write(dir.path() / "future.s2ablocks", R"({"format": "scratch2arduino-blocks", "formatVersion": 99, "groups": []})");
    EXPECT_EQ(store.importLibrary(dir.path() / "future.s2ablocks").error().code, s2a::ErrorCode::UnsupportedVersion);
    EXPECT_EQ(store.importLibrary(dir.path() / "missing.s2ablocks").error().code, s2a::ErrorCode::FileNotFound);

    // A damaged group is skipped, the others are kept.
    const std::string valid = s2a::userdata::libraryToJson({{"g1", "ok", group()}});
    std::string mixed = valid;
    mixed.replace(mixed.find("\"groups\": ["), 11, R"("groups": [{"name": "broken", "blocks": 3},)");
    write(dir.path() / "mixed.s2ablocks", mixed);
    auto imported = store.importLibrary(dir.path() / "mixed.s2ablocks");
    ASSERT_TRUE(imported.ok());
    EXPECT_EQ(imported.value(), 1U);
    EXPECT_TRUE(store.library().size() == 1U && store.library()[0].name == "ok");
}

// Audit 2026-11-24 (#169): json::value() threw type_error when a field had another type, and
// the exception escaped every library call (a corrupt library.json broke each start).
TEST(UserData, LibraryWithWronglyTypedFieldsDoesNotThrow) {
    const TempDir dir;
    Store store(dir.path());
    write(dir.path() / "text-version.s2ablocks", R"({"format": "scratch2arduino-blocks", "formatVersion": "1", "groups": []})");
    auto imported = store.importLibrary(dir.path() / "text-version.s2ablocks");
    ASSERT_FALSE(imported.ok());
    EXPECT_EQ(imported.error().code, s2a::ErrorCode::UnsupportedVersion);
    write(dir.path() / "number-format.s2ablocks", R"({"format": 5, "formatVersion": 1, "groups": []})");
    EXPECT_EQ(store.importLibrary(dir.path() / "number-format.s2ablocks").error().code, s2a::ErrorCode::InvalidFormat);

    // Wrongly typed name and id: the group is kept with a fresh id and an empty name.
    std::string odd = s2a::userdata::libraryToJson({{"g1", "ok", group()}});
    odd.replace(odd.find("\"id\": \"g1\""), 10, R"("id": 12)");
    odd.replace(odd.find("\"name\": \"ok\""), 12, R"("name": 5)");
    write(dir.path() / "library.json", odd);
    std::vector<s2a::userdata::SavedBlocks> library;
    ASSERT_NO_THROW(library = store.library());
    ASSERT_EQ(library.size(), 1U);
    EXPECT_FALSE(library[0].id.empty());
    EXPECT_NO_THROW((void)store.addToLibrary("new", group()));
}

// Audit 2026-11-24: a file nested very deep overflowed the stack when its blocks were read.
TEST(UserData, LibraryNestedTooDeepIsRefused) {
    const TempDir dir;
    Store store(dir.path());
    const std::size_t depth = 200000;
    const std::string deep = R"({"format": "scratch2arduino-blocks", "formatVersion": 1, "groups": [{"blocks": )" +
                             std::string(depth, '[') + std::string(depth, ']') + "}]}";
    write(dir.path() / "deep.s2ablocks", deep);
    EXPECT_EQ(store.importLibrary(dir.path() / "deep.s2ablocks").error().code, s2a::ErrorCode::InvalidJson);
    write(dir.path() / "library.json", deep);
    EXPECT_TRUE(store.library().empty());
}

// Audit 2026-11-24 (#190): an unreadable library.json looked empty, and the next saved group
// replaced it: every saved group was lost. It is kept aside first.
TEST(UserData, KeepsAnUnreadableLibraryAsideBeforeWriting) {
    const TempDir dir;
    Store store(dir.path());
    write(dir.path() / "library.json", "{ damaged");
    EXPECT_TRUE(store.library().empty());
    ASSERT_TRUE(store.addToLibrary("new", group()).ok());
    std::vector<fs::path> backups;
    for (const auto& entry : fs::directory_iterator(dir.path())) {
        if (entry.path().filename().u8string().rfind("library.damaged", 0) == 0) {
            backups.push_back(entry.path());
        }
    }
    ASSERT_EQ(backups.size(), 1U);
    std::ifstream in(backups[0], std::ios::binary);
    EXPECT_EQ(std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()), "{ damaged");
    EXPECT_EQ(store.library().size(), 1U);
}

std::vector<fs::path> damagedCopies(const fs::path& dir) {
    std::vector<fs::path> copies;
    for (const auto& entry : fs::directory_iterator(dir)) {
        if (entry.path().filename().u8string().rfind("library.damaged", 0) == 0) {
            copies.push_back(entry.path());
        }
    }
    return copies;
}

std::string contentOf(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// Issue #305: an unreadable library looked empty without a word. The editor is now told.
TEST(UserData, ReportsAnUnreadableLibrary) {
    const TempDir dir;
    const Store store(dir.path());
    EXPECT_EQ(store.readLibrary().problem, s2a::userdata::LibraryProblem::None);
    write(dir.path() / "library.json", "{ damaged");
    const auto contents = store.readLibrary();
    EXPECT_EQ(contents.problem, s2a::userdata::LibraryProblem::Unreadable);
    EXPECT_TRUE(contents.groups.empty());
}

// Issue #305: a library saved by a newer version looked empty, and the next saved group moved
// all the previous ones into a file the child did not know about. It is now left untouched.
TEST(UserData, NeverOverwritesALibraryFromANewerVersion) {
    const TempDir dir;
    Store store(dir.path());
    std::string future = s2a::userdata::libraryToJson({{"g1", "old", group()}});
    future.replace(future.find("\"formatVersion\": 1"), 18, "\"formatVersion\": 99");
    write(dir.path() / "library.json", future);

    const auto contents = store.readLibrary();
    EXPECT_EQ(contents.problem, s2a::userdata::LibraryProblem::NewerVersion);
    EXPECT_TRUE(contents.groups.empty());

    const auto added = store.addToLibrary("new", group());
    ASSERT_FALSE(added.ok());
    EXPECT_EQ(added.error().code, s2a::ErrorCode::LibraryTooNew);
    const fs::path file = dir.path() / "other.s2ablocks";
    ASSERT_TRUE(Store(dir.path() / "other").exportLibrary(file).ok());
    const auto imported = store.importLibrary(file);
    ASSERT_FALSE(imported.ok());
    EXPECT_EQ(imported.error().code, s2a::ErrorCode::LibraryTooNew);

    EXPECT_EQ(contentOf(dir.path() / "library.json"), future);
    EXPECT_TRUE(damagedCopies(dir.path()).empty());
}

// Issue #305: a group whose blocks do not load was skipped, and the next rename wrote the file
// without it: lost for good. The whole file is now copied aside before it is rewritten.
TEST(UserData, KeepsACopyBeforeDroppingADamagedGroup) {
    const TempDir dir;
    Store store(dir.path());
    std::string mixed = s2a::userdata::libraryToJson({{"g1", "ok", group()}});
    mixed.replace(mixed.find("\"groups\": ["), 11, R"("groups": [{"id": "g0", "name": "broken", "blocks": 3},)");
    write(dir.path() / "library.json", mixed);

    const auto contents = store.readLibrary();
    EXPECT_EQ(contents.problem, s2a::userdata::LibraryProblem::DamagedGroups);
    EXPECT_EQ(contents.skippedGroups, 1U);
    ASSERT_EQ(contents.groups.size(), 1U);
    EXPECT_EQ(contents.groups[0].name, "ok");

    ASSERT_TRUE(store.renameInLibrary("g1", "renamed").ok());
    const auto copies = damagedCopies(dir.path());
    ASSERT_EQ(copies.size(), 1U);
    EXPECT_EQ(contentOf(copies[0]), mixed);
    EXPECT_EQ(store.readLibrary().problem, s2a::userdata::LibraryProblem::None);
    EXPECT_EQ(store.library()[0].name, "renamed");
}

// Two damaged libraries kept aside in the same second must not overwrite each other.
TEST(UserData, KeepsEveryDamagedCopy) {
    const TempDir dir;
    Store store(dir.path());
    write(dir.path() / "library.json", "{ first");
    ASSERT_TRUE(store.addToLibrary("a", group()).ok());
    write(dir.path() / "library.json", "{ second");
    ASSERT_TRUE(store.addToLibrary("b", group()).ok());
    const auto copies = damagedCopies(dir.path());
    ASSERT_EQ(copies.size(), 2U);
    std::vector<std::string> contents{contentOf(copies[0]), contentOf(copies[1])};
    std::sort(contents.begin(), contents.end());
    EXPECT_EQ(contents, (std::vector<std::string>{"{ first", "{ second"}));
}

// Review of #305: a library.json that cannot be opened right now (locked by an antivirus, a read
// error) is not damaged: it is neither copied aside nor replaced, and the change is refused.
TEST(UserData, NeverReplacesALibraryThatCannotBeOpened) {
    const TempDir dir;
    Store store(dir.path());
    fs::create_directories(dir.path() / "library.json"); // exists, but cannot be read as a file
    EXPECT_EQ(store.readLibrary().problem, s2a::userdata::LibraryProblem::CannotOpen);
    const auto added = store.addToLibrary("new", group());
    ASSERT_FALSE(added.ok());
    EXPECT_EQ(added.error().code, s2a::ErrorCode::ReadFailed);
    const auto exported = store.exportLibrary(dir.path() / "out.s2ablocks");
    ASSERT_FALSE(exported.ok());
    EXPECT_EQ(exported.error().code, s2a::ErrorCode::ReadFailed);
    EXPECT_TRUE(fs::is_directory(dir.path() / "library.json"));
    EXPECT_TRUE(damagedCopies(dir.path()).empty());
}

// Review of #305: an export of a library that cannot be read looked like a backup but was empty.
TEST(UserData, ExportRefusesALibraryItCannotRead) {
    const TempDir dir;
    const Store store(dir.path());
    const fs::path out = dir.path() / "out.s2ablocks";

    write(dir.path() / "library.json", "{ damaged");
    auto exported = store.exportLibrary(out);
    ASSERT_FALSE(exported.ok());
    EXPECT_EQ(exported.error().code, s2a::ErrorCode::ReadFailed);
    EXPECT_FALSE(fs::exists(out));

    std::string future = s2a::userdata::libraryToJson({{"g1", "old", group()}});
    future.replace(future.find("\"formatVersion\": 1"), 18, "\"formatVersion\": 99");
    write(dir.path() / "library.json", future);
    exported = store.exportLibrary(out);
    ASSERT_FALSE(exported.ok());
    EXPECT_EQ(exported.error().code, s2a::ErrorCode::LibraryTooNew);
    EXPECT_FALSE(fs::exists(out));

    // With damaged groups, the readable ones are exported.
    std::string mixed = s2a::userdata::libraryToJson({{"g1", "ok", group()}});
    mixed.replace(mixed.find("\"groups\": ["), 11, R"("groups": [{"id": "g0", "blocks": 3},)");
    write(dir.path() / "library.json", mixed);
    ASSERT_TRUE(store.exportLibrary(out).ok());
    const auto groups = s2a::userdata::libraryFromJson(contentOf(out));
    ASSERT_TRUE(groups.ok());
    ASSERT_EQ(groups.value().size(), 1U);
    EXPECT_EQ(groups.value()[0].name, "ok");
}

TEST(UserData, EveryLibraryProblemHasAMessage) {
    using s2a::userdata::LibraryProblem;
    for (const LibraryProblem problem :
         {LibraryProblem::Unreadable, LibraryProblem::CannotOpen, LibraryProblem::NewerVersion,
          LibraryProblem::DamagedGroups}) {
        const std::string key(s2a::userdata::libraryProblemKey(problem));
        ASSERT_FALSE(key.empty());
        for (const s2a::Language language : s2a::kLanguages) {
            EXPECT_TRUE(s2a::defaultTranslator().has(key, language)) << key;
        }
    }
    EXPECT_TRUE(s2a::userdata::libraryProblemKey(LibraryProblem::None).empty());
}

// Audit 2026-11-24 (#187): a file name in Latin-1 (Linux) threw out of the recent projects.
TEST(UserData, RemembersAFileNameThatIsNotUtf8) {
    const TempDir dir;
    Store store(dir.path());
    const fs::path file = dir.path() / std::string("caf\xe9.s2a");
    touch(file);
    EXPECT_NO_THROW((void)store.addRecentProject(file));
}

TEST(UserData, DefaultDirectoryIsNamedAfterTheProgram) {
    const fs::path dir = s2a::userdata::defaultDirectory();
    EXPECT_FALSE(dir.empty());
}

} // namespace

TEST(UserData, SettingsHaveDefaultsAndAreSaved) {
    const TempDir dir;
    const Store store(dir.path() / "data");
    const s2a::userdata::Settings defaults = store.settings();
    EXPECT_EQ(defaults.language, "");
    EXPECT_TRUE(defaults.checkUpdates);

    s2a::userdata::Settings chosen;
    chosen.language = "en";
    chosen.checkUpdates = false;
    chosen.theme = "dark";
    ASSERT_TRUE(store.saveSettings(chosen).ok());
    EXPECT_EQ(store.settings(), chosen);

    chosen.language = "klingon"; // not a language of the application: the system's is used
    chosen.theme = "pink";       // nor a theme
    ASSERT_TRUE(store.saveSettings(chosen).ok());
    EXPECT_EQ(store.settings().language, "");
    EXPECT_EQ(store.settings().theme, "");
}

TEST(UserData, DamagedSettingsGiveTheDefaults) {
    const TempDir dir;
    fs::create_directories(dir.path());
    std::ofstream(dir.path() / "settings.json") << R"({"language": 3, "checkUpdates": "no"})";
    const Store store(dir.path());
    EXPECT_EQ(store.settings(), s2a::userdata::Settings{});
    std::ofstream(dir.path() / "settings.json") << "not json";
    EXPECT_EQ(store.settings(), s2a::userdata::Settings{});
}
