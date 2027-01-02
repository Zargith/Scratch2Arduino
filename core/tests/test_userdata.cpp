#include "emboite/userdata.hpp"
#include "emboite/codegen.hpp"
#include "emboite/project.hpp"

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
using emboite::userdata::Store;

class TempDir {
public:
    TempDir() : path_(fs::temp_directory_path() / ("emb-userdata-" + emboite::project::newId())) {}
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

// Before 2.0 the program was named Scratch2Arduino, and so was its folder.
TEST(UserData, CopiesTheFilesOfTheOldFolderOnce) {
    const TempDir dir;
    const fs::path previous = dir.path() / "Scratch2Arduino";
    const fs::path current = dir.path() / "Emboite";
    write(previous / "settings.json", R"({"language": "en", "theme": "dark"})");
    write(previous / "library.json", "old library");
    write(previous / "arduino" / "data" / "big.bin", "boards");
    write(current / "library.json", "new library");
    write(previous / "recent.json", "recent");
    write(previous / "autosave-123.s2a", "autosave of a window"); // 1.5.0 kept one per window

    emboite::userdata::adoptPreviousData(previous, current);
    EXPECT_TRUE(fs::exists(current / "recent.json"));
    EXPECT_TRUE(fs::exists(current / "autosave-123.s2a"));
    EXPECT_EQ(Store(current).settings().theme, "dark");
    std::ifstream kept(current / "library.json");
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>(kept), {}), "new library"); // never written over
    EXPECT_FALSE(fs::exists(current / "arduino")); // several GB: used where they are
    EXPECT_TRUE(fs::exists(previous / "settings.json"));

    // Only once: a file removed since does not come back.
    fs::remove(current / "settings.json");
    emboite::userdata::adoptPreviousData(previous, current);
    EXPECT_FALSE(fs::exists(current / "settings.json"));
}

TEST(UserData, ARetriedCopyDoesNotBringADismissedAutosaveBack) {
    const TempDir dir;
    const fs::path previous = dir.path() / "Scratch2Arduino";
    const fs::path current = dir.path() / "Emboite";
    write(previous / "library.json", "old library");
    write(previous / "autosave-123.s2a", "autosave");
    // A folder where the library is first copied to: that copy fails.
    const fs::path blocked = current / ("library.json.partial-" + std::to_string(Store::currentProcessId()));
    fs::create_directories(blocked / "kept");

    emboite::userdata::adoptPreviousData(previous, current);
    ASSERT_TRUE(fs::exists(current / "autosave-123.s2a"));
    fs::remove(current / "autosave-123.s2a");
    fs::remove_all(blocked);
    emboite::userdata::adoptPreviousData(previous, current);
    EXPECT_TRUE(fs::exists(current / "library.json"));
    EXPECT_FALSE(fs::exists(current / "autosave-123.s2a"));
}

TEST(UserData, AnAutosaveThatCouldNotBeCopiedIsTriedAgain) {
    const TempDir dir;
    const fs::path previous = dir.path() / "Scratch2Arduino";
    const fs::path current = dir.path() / "Emboite";
    write(previous / "autosave-123.s2a", "autosave");
    const fs::path blocked = current / ("autosave-123.s2a.partial-" + std::to_string(Store::currentProcessId()));
    fs::create_directories(blocked / "kept");

    emboite::userdata::adoptPreviousData(previous, current);
    ASSERT_FALSE(fs::exists(current / "autosave-123.s2a"));
    fs::remove_all(blocked);
    emboite::userdata::adoptPreviousData(previous, current);
    EXPECT_TRUE(fs::exists(current / "autosave-123.s2a"));
}

TEST(UserData, NoOldFolderCreatesNothing) {
    const TempDir dir;
    emboite::userdata::adoptPreviousData(dir.path() / "Scratch2Arduino", dir.path() / "Emboite");
    EXPECT_FALSE(fs::exists(dir.path() / "Emboite"));
}

TEST(UserData, RestoresAndClearsAnAutosaveOfTheOldName) {
    const TempDir dir;
    emboite::project::Project project;
    project.name = "ancien";
    fs::create_directories(dir.path());
    ASSERT_TRUE(emboite::project::save(project, dir.path() / "autosave.s2a").ok());
    const Store store(dir.path());
    const auto restored = store.autosaved();
    ASSERT_TRUE(restored.has_value());
    EXPECT_EQ(restored->project.name, "ancien");
    EXPECT_TRUE(store.clearAutosave().ok());
    EXPECT_FALSE(fs::exists(dir.path() / "autosave.s2a"));
}

TEST(UserData, EmptyFolderHasNothing) {
    const TempDir dir;
    const Store store(dir.path() / "data"); // does not exist yet
    EXPECT_TRUE(store.recentProjects().empty());
    EXPECT_FALSE(store.autosaved().has_value());
    EXPECT_FALSE(store.isRecentProject(dir.path() / "a.emboite"));
    EXPECT_TRUE(store.clearAutosave().ok()); // nothing to remove: no error
}

TEST(UserData, RecentProjectsNewestFirstWithoutDuplicates) {
    const TempDir dir;
    Store store(dir.path() / "data");
    const fs::path a = dir.path() / "a.emboite";
    const fs::path b = dir.path() / "b été.emboite"; // non-ASCII on purpose
    touch(a);
    touch(b);
    ASSERT_TRUE(store.addRecentProject(a).ok());
    ASSERT_TRUE(store.addRecentProject(b).ok());
    ASSERT_TRUE(store.addRecentProject(dir.path() / "." / "a.emboite").ok()); // same file, other spelling

    const auto recent = store.recentProjects();
    ASSERT_EQ(recent.size(), 2U);
    EXPECT_EQ(recent[0], a.lexically_normal());
    EXPECT_EQ(recent[1], b.lexically_normal());
    EXPECT_TRUE(store.isRecentProject(b));
    EXPECT_FALSE(store.isRecentProject(dir.path() / "other.emboite"));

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
    ASSERT_TRUE(store.addRecentProject(dir.path() / "a.emboite").ok());
    EXPECT_TRUE(fs::exists(dir.path() / "recent.json.bad"));
    std::ifstream kept(dir.path() / "recent.json.bad");
    const std::string bytes{std::istreambuf_iterator<char>(kept), std::istreambuf_iterator<char>()};
    EXPECT_EQ(bytes, "{ this is not json");
    EXPECT_TRUE(store.isRecentProject(dir.path() / "a.emboite"));
}

TEST(UserData, RecentProjectsAreCappedAndSkipMissingFiles) {
    const TempDir dir;
    Store store(dir.path());
    for (std::size_t i = 0; i < Store::kMaxRecent + 3; ++i) {
        const fs::path file = dir.path() / ("p" + std::to_string(i) + ".emboite");
        touch(file);
        ASSERT_TRUE(store.addRecentProject(file).ok());
    }
    auto recent = store.recentProjects();
    ASSERT_EQ(recent.size(), Store::kMaxRecent);
    EXPECT_EQ(recent.front().filename(), fs::path("p12.emboite"));

    fs::remove(dir.path() / "p12.emboite");
    recent = store.recentProjects();
    EXPECT_EQ(recent.size(), Store::kMaxRecent - 1);
    EXPECT_EQ(recent.front().filename(), fs::path("p11.emboite"));
}

TEST(UserData, DamagedFilesAreIgnored) {
    const TempDir dir;
    write(dir.path() / "recent.json", "{ not json");
    write(dir.path() / "autosave.emboite", "garbage");
    Store store(dir.path());
    EXPECT_TRUE(store.recentProjects().empty());
    EXPECT_FALSE(store.autosaved().has_value());

    write(dir.path() / "recent.json", R"({"recent": [42, "", null]})");
    EXPECT_TRUE(store.recentProjects().empty());

    // A damaged list is replaced by the next addition.
    const fs::path a = dir.path() / "a.emboite";
    touch(a);
    ASSERT_TRUE(store.addRecentProject(a).ok());
    EXPECT_EQ(store.recentProjects().size(), 1U);
}

TEST(UserData, AutosaveRoundTripAndClear) {
    const TempDir dir;
    Store store(dir.path() / "data");
    emboite::project::Project project = emboite::project::newProject(emboite::Language::French);
    project.name = "Mon robot";
    project.variables.push_back({"v1", "vitesse", 2});

    ASSERT_TRUE(store.autosave(project, dir.path() / "robot.emboite").ok());
    auto restored = store.autosaved();
    ASSERT_TRUE(restored.has_value());
    EXPECT_EQ(emboite::project::toJson(restored->project), emboite::project::toJson(project));
    EXPECT_EQ(restored->originalPath, (dir.path() / "robot.emboite").lexically_normal());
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
            ASSERT_TRUE(window.addToLibrary("g" + std::to_string(i), emboite::project::newProject(emboite::Language::French)).ok());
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
    emboite::project::Project project = emboite::project::newProject(emboite::Language::French);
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
    emboite::project::Project project = emboite::project::newProject(emboite::Language::French);
    project.name = "Plantage";
    Store crashed(dir.path(), kDeadWindow);
    ASSERT_TRUE(crashed.autosave(project, dir.path() / "robot.emboite").ok());

    Store next(dir.path(), Store::currentProcessId());
    const auto restored = next.autosaved();
    ASSERT_TRUE(restored.has_value());
    EXPECT_EQ(restored->project.name, "Plantage");
    EXPECT_EQ(restored->originalPath, (dir.path() / "robot.emboite").lexically_normal());
    EXPECT_TRUE(next.clearAutosave().ok());
    EXPECT_FALSE(next.autosaved().has_value());
}

TEST(UserData, ANewAutosaveIsNeverTiedToThePathOfAnOlderOne) {
    const TempDir dir;
    emboite::project::Project first = emboite::project::newProject(emboite::Language::French);
    first.name = "Ancien";
    Store crashed(dir.path(), kDeadWindow);
    ASSERT_TRUE(crashed.autosave(first, dir.path() / "ancien.emboite").ok());
    // The crash: the project file of a newer project was written, the info was not.
    emboite::project::Project second = emboite::project::newProject(emboite::Language::French);
    second.name = "Nouveau";
    ASSERT_TRUE(emboite::project::save(second, dir.path() / ("autosave-" + std::to_string(kDeadWindow) + ".emboite")).ok());

    const auto restored = Store(dir.path(), Store::currentProcessId()).autosaved();
    ASSERT_TRUE(restored.has_value());
    EXPECT_EQ(restored->project.name, "Nouveau");
    EXPECT_TRUE(restored->originalPath.empty()); // saving would not overwrite ancien.emboite
}

#if defined(_WIN32) || defined(__APPLE__)
TEST(UserData, RecentPathsDifferingOnlyByCaseAreOneFile) {
    const TempDir dir;
    Store store(dir.path());
    const fs::path file = dir.path() / "Robot.emboite";
    touch(file);
    ASSERT_TRUE(store.addRecentProject(file).ok());
    EXPECT_TRUE(store.isRecentProject(dir.path() / "ROBOT.EMBOITE"));
    ASSERT_TRUE(store.addRecentProject(dir.path() / "robot.emboite").ok());
    EXPECT_EQ(store.recentProjects().size(), 1U);
}
#endif

TEST(UserData, WriteFileAtomicallyReplacesContent) {
    const TempDir dir;
    const fs::path file = dir.path() / "sub" / "file.txt";
    ASSERT_TRUE(emboite::userdata::writeFileAtomically(file, "one").ok());
    ASSERT_TRUE(emboite::userdata::writeFileAtomically(file, "two").ok());
    std::ifstream in(file);
    std::string content;
    in >> content;
    EXPECT_EQ(content, "two");
    EXPECT_FALSE(fs::exists(dir.path() / "sub" / "file.txt.tmp"));
}

/// A group: "set score to 0" then "call flash" (uses a variable and a function).
emboite::project::Project group() {
    emboite::project::Project blocks;
    blocks.name = "groupe";
    blocks.variables.push_back({"v1", "score", 0});
    blocks.functions.push_back({"f1", "flash", {}});
    emboite::project::Block set;
    set.id = "b1";
    set.type = "variables_set";
    set.fields["VARIABLE"] = "v1";
    set.inputs["VALUE"].value = "0";
    emboite::project::Block call;
    call.id = "b2";
    call.type = "functions_call";
    call.fields["FUNCTION"] = "f1";
    blocks.scripts.push_back({0, 0, {set, call}});
    return blocks;
}

// Audit #328: save a group, use it in a project, save and reopen the .emboite, generate the same sketch.
TEST(UserData, ASavedGroupUsedInAProjectSurvivesSavingAndReopening) {
    const TempDir dir;
    Store store(dir.path() / "data");
    ASSERT_TRUE(store.addToLibrary("Remise", group()).ok());
    const auto groups = store.library();
    ASSERT_EQ(groups.size(), 1U);

    // What the editor does when a group is dropped on a project: its parts join the project.
    emboite::project::Project project = emboite::project::newProject(emboite::Language::English);
    const emboite::project::Project& taken = groups[0].blocks;
    project.variables.insert(project.variables.end(), taken.variables.begin(), taken.variables.end());
    project.functions.insert(project.functions.end(), taken.functions.begin(), taken.functions.end());
    emboite::project::Block hat;
    hat.id = "hat";
    hat.type = "events_when_program_starts";
    emboite::project::Script script = taken.scripts[0];
    script.blocks.insert(script.blocks.begin(), hat);
    project.scripts.push_back(script);

    const auto bytes = emboite::project::toArchive(project);
    ASSERT_TRUE(bytes.ok());
    const auto reopened = emboite::project::fromArchive(bytes.value());
    ASSERT_TRUE(reopened.ok());
    EXPECT_EQ(emboite::codegen::generate(reopened.value()).source, emboite::codegen::generate(project).source);
    EXPECT_NE(emboite::codegen::generate(project).source.find("score"), std::string::npos);
}

// A group from another computer with block types this version does not know is kept as it is:
// importing never throws away what it cannot read, and the project loads.
TEST(UserData, ImportingAGroupWithUnknownBlockTypesKeepsItsBlocks) {
    const TempDir dir;
    Store source(dir.path() / "source");
    emboite::project::Project strange = group();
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
    EXPECT_EQ(emboite::project::toJson(groups[0].blocks), emboite::project::toJson(group()));

    ASSERT_TRUE(store.renameInLibrary(second.value().id, "Clignoter").ok());
    EXPECT_EQ(store.library()[1].name, "Clignoter");
    ASSERT_TRUE(store.removeFromLibrary(first.value().id).ok());
    groups = store.library();
    ASSERT_EQ(groups.size(), 1U);
    EXPECT_EQ(groups[0].name, "Clignoter");

    EXPECT_EQ(store.renameInLibrary("missing", "x").error().code, emboite::ErrorCode::FileNotFound);
    EXPECT_EQ(store.removeFromLibrary("missing").error().code, emboite::ErrorCode::FileNotFound);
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
    const fs::path file = dir.path() / "mes blocs.emblocs";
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
    EXPECT_EQ(emboite::project::toJson(groups[1].blocks), emboite::project::toJson(group()));
    EXPECT_NE(groups[1].id, home.library()[0].id); // new ids

    // Importing twice keeps adding, with other names.
    ASSERT_TRUE(school.importLibrary(file).ok());
    EXPECT_EQ(school.library().back().name, "Clignoter (3)");
}

TEST(UserData, LibraryImportRejectsOtherFiles) {
    const TempDir dir;
    Store store(dir.path());
    write(dir.path() / "bad.emblocs", "{ nope");
    EXPECT_EQ(store.importLibrary(dir.path() / "bad.emblocs").error().code, emboite::ErrorCode::InvalidJson);
    write(dir.path() / "project.emblocs", R"({"format": "scratch2arduino-project", "groups": []})");
    EXPECT_EQ(store.importLibrary(dir.path() / "project.emblocs").error().code, emboite::ErrorCode::InvalidFormat);
    write(dir.path() / "future.emblocs", R"({"format": "scratch2arduino-blocks", "formatVersion": 99, "groups": []})");
    EXPECT_EQ(store.importLibrary(dir.path() / "future.emblocs").error().code, emboite::ErrorCode::UnsupportedVersion);
    EXPECT_EQ(store.importLibrary(dir.path() / "missing.emblocs").error().code, emboite::ErrorCode::FileNotFound);

    // A damaged group is skipped, the others are kept.
    const std::string valid = emboite::userdata::libraryToJson({{"g1", "ok", group()}});
    std::string mixed = valid;
    mixed.replace(mixed.find("\"groups\": ["), 11, R"("groups": [{"name": "broken", "blocks": 3},)");
    write(dir.path() / "mixed.emblocs", mixed);
    auto imported = store.importLibrary(dir.path() / "mixed.emblocs");
    ASSERT_TRUE(imported.ok());
    EXPECT_EQ(imported.value(), 1U);
    EXPECT_TRUE(store.library().size() == 1U && store.library()[0].name == "ok");
}

// Audit 2026-11-24 (#169): json::value() threw type_error when a field had another type, and
// the exception escaped every library call (a corrupt library.json broke each start).
TEST(UserData, LibraryWithWronglyTypedFieldsDoesNotThrow) {
    const TempDir dir;
    Store store(dir.path());
    write(dir.path() / "text-version.emblocs", R"({"format": "scratch2arduino-blocks", "formatVersion": "1", "groups": []})");
    auto imported = store.importLibrary(dir.path() / "text-version.emblocs");
    ASSERT_FALSE(imported.ok());
    EXPECT_EQ(imported.error().code, emboite::ErrorCode::UnsupportedVersion);
    write(dir.path() / "number-format.emblocs", R"({"format": 5, "formatVersion": 1, "groups": []})");
    EXPECT_EQ(store.importLibrary(dir.path() / "number-format.emblocs").error().code, emboite::ErrorCode::InvalidFormat);

    // Wrongly typed name and id: the group is kept with a fresh id and an empty name.
    std::string odd = emboite::userdata::libraryToJson({{"g1", "ok", group()}});
    odd.replace(odd.find("\"id\": \"g1\""), 10, R"("id": 12)");
    odd.replace(odd.find("\"name\": \"ok\""), 12, R"("name": 5)");
    write(dir.path() / "library.json", odd);
    std::vector<emboite::userdata::SavedBlocks> library;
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
    write(dir.path() / "deep.emblocs", deep);
    EXPECT_EQ(store.importLibrary(dir.path() / "deep.emblocs").error().code, emboite::ErrorCode::InvalidJson);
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
    EXPECT_EQ(store.readLibrary().problem, emboite::userdata::LibraryProblem::None);
    write(dir.path() / "library.json", "{ damaged");
    const auto contents = store.readLibrary();
    EXPECT_EQ(contents.problem, emboite::userdata::LibraryProblem::Unreadable);
    EXPECT_TRUE(contents.groups.empty());
}

// Issue #305: a library saved by a newer version looked empty, and the next saved group moved
// all the previous ones into a file the child did not know about. It is now left untouched.
TEST(UserData, NeverOverwritesALibraryFromANewerVersion) {
    const TempDir dir;
    Store store(dir.path());
    std::string future = emboite::userdata::libraryToJson({{"g1", "old", group()}});
    future.replace(future.find("\"formatVersion\": 1"), 18, "\"formatVersion\": 99");
    write(dir.path() / "library.json", future);

    const auto contents = store.readLibrary();
    EXPECT_EQ(contents.problem, emboite::userdata::LibraryProblem::NewerVersion);
    EXPECT_TRUE(contents.groups.empty());

    const auto added = store.addToLibrary("new", group());
    ASSERT_FALSE(added.ok());
    EXPECT_EQ(added.error().code, emboite::ErrorCode::LibraryTooNew);
    const fs::path file = dir.path() / "other.emblocs";
    ASSERT_TRUE(Store(dir.path() / "other").exportLibrary(file).ok());
    const auto imported = store.importLibrary(file);
    ASSERT_FALSE(imported.ok());
    EXPECT_EQ(imported.error().code, emboite::ErrorCode::LibraryTooNew);

    EXPECT_EQ(contentOf(dir.path() / "library.json"), future);
    EXPECT_TRUE(damagedCopies(dir.path()).empty());
}

// Issue #305: a group whose blocks do not load was skipped, and the next rename wrote the file
// without it: lost for good. The whole file is now copied aside before it is rewritten.
TEST(UserData, KeepsACopyBeforeDroppingADamagedGroup) {
    const TempDir dir;
    Store store(dir.path());
    std::string mixed = emboite::userdata::libraryToJson({{"g1", "ok", group()}});
    mixed.replace(mixed.find("\"groups\": ["), 11, R"("groups": [{"id": "g0", "name": "broken", "blocks": 3},)");
    write(dir.path() / "library.json", mixed);

    const auto contents = store.readLibrary();
    EXPECT_EQ(contents.problem, emboite::userdata::LibraryProblem::DamagedGroups);
    EXPECT_EQ(contents.skippedGroups, 1U);
    ASSERT_EQ(contents.groups.size(), 1U);
    EXPECT_EQ(contents.groups[0].name, "ok");

    ASSERT_TRUE(store.renameInLibrary("g1", "renamed").ok());
    const auto copies = damagedCopies(dir.path());
    ASSERT_EQ(copies.size(), 1U);
    EXPECT_EQ(contentOf(copies[0]), mixed);
    EXPECT_EQ(store.readLibrary().problem, emboite::userdata::LibraryProblem::None);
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
    EXPECT_EQ(store.readLibrary().problem, emboite::userdata::LibraryProblem::CannotOpen);
    const auto added = store.addToLibrary("new", group());
    ASSERT_FALSE(added.ok());
    EXPECT_EQ(added.error().code, emboite::ErrorCode::ReadFailed);
    const auto exported = store.exportLibrary(dir.path() / "out.emblocs");
    ASSERT_FALSE(exported.ok());
    EXPECT_EQ(exported.error().code, emboite::ErrorCode::ReadFailed);
    EXPECT_TRUE(fs::is_directory(dir.path() / "library.json"));
    EXPECT_TRUE(damagedCopies(dir.path()).empty());
}

// Review of #305: an export of a library that cannot be read looked like a backup but was empty.
TEST(UserData, ExportRefusesALibraryItCannotRead) {
    const TempDir dir;
    const Store store(dir.path());
    const fs::path out = dir.path() / "out.emblocs";

    write(dir.path() / "library.json", "{ damaged");
    auto exported = store.exportLibrary(out);
    ASSERT_FALSE(exported.ok());
    EXPECT_EQ(exported.error().code, emboite::ErrorCode::ReadFailed);
    EXPECT_FALSE(fs::exists(out));

    std::string future = emboite::userdata::libraryToJson({{"g1", "old", group()}});
    future.replace(future.find("\"formatVersion\": 1"), 18, "\"formatVersion\": 99");
    write(dir.path() / "library.json", future);
    exported = store.exportLibrary(out);
    ASSERT_FALSE(exported.ok());
    EXPECT_EQ(exported.error().code, emboite::ErrorCode::LibraryTooNew);
    EXPECT_FALSE(fs::exists(out));

    // With damaged groups, the readable ones are exported.
    std::string mixed = emboite::userdata::libraryToJson({{"g1", "ok", group()}});
    mixed.replace(mixed.find("\"groups\": ["), 11, R"("groups": [{"id": "g0", "blocks": 3},)");
    write(dir.path() / "library.json", mixed);
    ASSERT_TRUE(store.exportLibrary(out).ok());
    const auto groups = emboite::userdata::libraryFromJson(contentOf(out));
    ASSERT_TRUE(groups.ok());
    ASSERT_EQ(groups.value().size(), 1U);
    EXPECT_EQ(groups.value()[0].name, "ok");
}

TEST(UserData, EveryLibraryProblemHasAMessage) {
    using emboite::userdata::LibraryProblem;
    for (const LibraryProblem problem :
         {LibraryProblem::Unreadable, LibraryProblem::CannotOpen, LibraryProblem::NewerVersion,
          LibraryProblem::DamagedGroups}) {
        const std::string key(emboite::userdata::libraryProblemKey(problem));
        ASSERT_FALSE(key.empty());
        for (const emboite::Language language : emboite::kLanguages) {
            EXPECT_TRUE(emboite::defaultTranslator().has(key, language)) << key;
        }
    }
    EXPECT_TRUE(emboite::userdata::libraryProblemKey(LibraryProblem::None).empty());
}

// Audit 2026-11-24 (#187): a file name in Latin-1 (Linux) threw out of the recent projects.
TEST(UserData, RemembersAFileNameThatIsNotUtf8) {
    const TempDir dir;
    Store store(dir.path());
    const fs::path file = dir.path() / std::string("caf\xe9.emboite");
    touch(file);
    EXPECT_NO_THROW((void)store.addRecentProject(file));
}

TEST(UserData, DefaultDirectoryIsNamedAfterTheProgram) {
    const fs::path dir = emboite::userdata::defaultDirectory();
#if defined(_WIN32) || defined(__APPLE__)
    EXPECT_EQ(dir.filename(), "Emboite");
#else
    EXPECT_EQ(dir.filename(), "emboite");
#endif
}

} // namespace

TEST(UserData, SettingsHaveDefaultsAndAreSaved) {
    const TempDir dir;
    const Store store(dir.path() / "data");
    const emboite::userdata::Settings defaults = store.settings();
    EXPECT_EQ(defaults.language, "");
    EXPECT_TRUE(defaults.checkUpdates);

    emboite::userdata::Settings chosen;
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
    EXPECT_EQ(store.settings(), emboite::userdata::Settings{});
    std::ofstream(dir.path() / "settings.json") << "not json";
    EXPECT_EQ(store.settings(), emboite::userdata::Settings{});
}
