#include "test_directories.hpp"
#include "emboite/build.hpp"

#include "emboite/codegen.hpp"

#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <sstream>
#include <string>

namespace {

namespace fs = std::filesystem;
using emboite::Language;
using emboite::process::Command;
using emboite::process::Output;
using emboite::toolchain::ArduinoCli;
using emboite::toolchain::BuildOptions;
using emboite::toolchain::BuildStep;
using namespace emboite::project;

struct FakeRunner {
    std::vector<Command> commands;
    std::vector<Output> replies;

    emboite::process::Runner runner() {
        return [this](const Command& command) -> emboite::Result<Output> {
            commands.push_back(command);
            if (replies.empty()) {
                return emboite::Error{emboite::ErrorCode::ProcessFailed, "no reply"};
            }
            Output reply = replies.front();
            replies.erase(replies.begin());
            return reply;
        };
    }
};

Output reply(std::string out, int exitCode = 0) {
    Output output;
    output.out = std::move(out);
    output.exitCode = exitCode;
    return output;
}

const std::string kInstalled =
    R"j({"platforms": [{"id": "arduino:avr", "installed_version": "1.8.8", "latest_version": "1.8.8"}]})j";
const std::string kCompileSuccess = R"j({
  "compiler_out": "Sketch uses 924 bytes (2%) of program storage space.\n", "compiler_err": "",
  "builder_result": {"build_path": "/tmp/b",
    "executable_sections_size": [{"name": "text", "size": 924, "max_size": 32256},
                                 {"name": "data", "size": 9, "max_size": 2048}]},
  "upload_result": {}, "success": true})j";

Project blink() {
    Project project;
    project.name = "Clignotant été";
    project.boardId = "uno";
    Block on;
    on.id = "on";
    on.type = "pins_builtin_led";
    on.fields["STATE"] = "ON";
    Block wait;
    wait.id = "wait";
    wait.type = "control_wait";
    wait.inputs["SECONDS"].value = "1";
    Block forever;
    forever.id = "forever";
    forever.type = "control_forever";
    forever.statements["SUBSTACK"] = {on, wait};
    Block hat;
    hat.id = "hat";
    hat.type = "events_when_program_starts";
    project.scripts.push_back({0, 0, {hat, forever}});
    return project;
}

class Build : public ::testing::Test {
protected:
    void SetUp() override {
        // A folder of its own: ctest runs each test in a process, several at once.
        options.workDirectory = fs::temp_directory_path() / ("emb-build-test-" + emboite::project::newId());
        fs::remove_all(options.workDirectory);
    }
    void TearDown() override { fs::remove_all(options.workDirectory); }

    ArduinoCli cli() { return {"arduino-cli", testDirectories(), fake.runner()}; }

    FakeRunner fake;
    BuildOptions options;
};

TEST_F(Build, WritesTheSketchAndCompiles) {
    fake.replies = {reply(kInstalled), reply(kCompileSuccess)};
    std::vector<BuildStep> steps;
    options.progress = [&steps](BuildStep step) { steps.push_back(step); };

    const auto result = emboite::toolchain::buildProject(cli(), blink(), Language::English, options);
    ASSERT_TRUE(result.ok) << result.message << "\n" << result.details;
    EXPECT_NE(result.message.find("2%"), std::string::npos) << result.message;
    EXPECT_NE(result.message.find("Arduino Uno"), std::string::npos);
    EXPECT_EQ(steps, std::vector<BuildStep>{BuildStep::Compiling});

    const fs::path ino = options.workDirectory / "sketches" / "Clignotant_ete" / "Clignotant_ete.ino";
    std::ifstream file(ino);
    std::stringstream content;
    content << file.rdbuf();
    EXPECT_EQ(content.str(), emboite::codegen::generate(blink()).source);
    ASSERT_EQ(fake.commands.size(), 2U);
    EXPECT_EQ(fake.commands[1].args.at(0), "compile");
}

TEST_F(Build, InstallsTheBoardToolsFirstWhenMissing) {
    // Listed twice: by the build, then by the install (which removes a core left without its tools).
    fake.replies = {reply(R"j({"platforms": []})j"), reply(R"j({"platforms": []})j"), reply("{}"), reply("{}"),
                    reply(kCompileSuccess)};
    std::vector<BuildStep> steps;
    options.progress = [&steps](BuildStep step) { steps.push_back(step); };
    const auto result = emboite::toolchain::buildProject(cli(), blink(), Language::French, options);
    ASSERT_TRUE(result.ok) << result.message;
    EXPECT_EQ(steps, (std::vector<BuildStep>{BuildStep::InstallingTools, BuildStep::Compiling}));
}

TEST_F(Build, InstallsTheLibrariesOfTheBlocksFirstWhenMissing) {
    Project project = blink();
    Block servo;
    servo.id = "servo";
    servo.type = "motors_servo_write";
    project.scripts.front().blocks.push_back(servo);
    project.scripts.front().blocks.erase(project.scripts.front().blocks.begin() + 1); // no forever before it
    fake.replies = {reply(kInstalled), reply(R"j({"installed_libraries": []})j"), reply("{}"), reply("{}"),
                    reply(kCompileSuccess)};
    std::vector<BuildStep> steps;
    options.progress = [&steps](BuildStep step) { steps.push_back(step); };
    const auto result = emboite::toolchain::buildProject(cli(), project, Language::English, options);
    ASSERT_TRUE(result.ok) << result.message << "\n" << result.details;
    EXPECT_EQ(steps, (std::vector<BuildStep>{BuildStep::InstallingLibraries, BuildStep::Compiling}));
    ASSERT_EQ(fake.commands.size(), 5U);
    // The board is given, so that the libraries of its package count as installed (audit #301).
    EXPECT_EQ(withoutConfigFile(fake.commands[1].args),
              (std::vector<std::string>{"lib", "list", "--fqbn", "arduino:avr:uno", "--json", "--no-color"}));
    EXPECT_EQ(withoutConfigFile(fake.commands[3].args),
              (std::vector<std::string>{"lib", "install", "Servo", "--json", "--no-color"}));
}

TEST_F(Build, InstallsTheLibrariesChosenForTheProject) {
    Project project = blink();
    project.libraries = {{"ArduinoJson", "7.2.0"}, {"Bounce2", ""}};
    fake.replies = {reply(kInstalled),
                    reply(R"j({"installed_libraries": [{"library": {"name": "Bounce2", "version": "2.7", "location": "user"}}]})j"),
                    reply("{}"), reply("{}"), reply(kCompileSuccess)};
    const auto result = emboite::toolchain::buildProject(cli(), project, Language::English, options);
    ASSERT_TRUE(result.ok) << result.message << "\n" << result.details;
    ASSERT_EQ(fake.commands.size(), 5U);
    EXPECT_EQ(withoutConfigFile(fake.commands[3].args),
              (std::vector<std::string>{"lib", "install", "ArduinoJson@7.2.0", "--json", "--no-color"}));
}

TEST_F(Build, PointsCompilerErrorsAtBlocks) {
    const auto sketch = emboite::codegen::generate(blink());
    const int line = sketch.blockLines.at("wait");
    const std::string failure = R"j({"compiler_out": "", "compiler_err": "/w/Clignotant_ete/Clignotant_ete.ino:)j" +
                                std::to_string(line) +
                                R"j(:3: error: 'oops' was not declared in this scope\n",
      "builder_result": {}, "upload_result": {}, "success": false, "error": "exit status 1"})j";
    fake.replies = {reply(kInstalled), reply(failure, 1)};
    const auto result = emboite::toolchain::buildProject(cli(), blink(), Language::French, options);
    EXPECT_FALSE(result.ok);
    EXPECT_FALSE(result.message.empty());
    EXPECT_EQ(result.blockIds, std::vector<std::string>{"wait"});
}

TEST_F(Build, PointsAnErrorOnALineSharedWithAHatAtTheInnerBlock) {
    // The hat and "forever" share their line with the first block inside them: the error is
    // about that block, whatever the ids (audit #302).
    const auto sketch = emboite::codegen::generate(blink());
    ASSERT_FALSE(sketch.wrapperBlocks.empty());
    int checked = 0;
    for (const std::string& wrapper : sketch.wrapperBlocks) {
        const int line = sketch.blockLines.at(wrapper);
        std::string inner;
        for (const auto& [id, at] : sketch.blockLines) {
            if (at == line && sketch.wrapperBlocks.count(id) == 0) {
                inner = id;
            }
        }
        if (inner.empty()) {
            continue;
        }
        const std::string failure = R"j({"compiler_out": "", "compiler_err": "/w/Clignotant_ete/Clignotant_ete.ino:)j" +
                                    std::to_string(line) +
                                    R"j(:3: error: 'oops' was not declared in this scope\n",
      "builder_result": {}, "upload_result": {}, "success": false, "error": "exit status 1"})j";
        fake.replies = {reply(kInstalled), reply(failure, 1)};
        const auto result = emboite::toolchain::buildProject(cli(), blink(), Language::French, options);
        EXPECT_EQ(result.blockIds, std::vector<std::string>{inner}) << wrapper;
        ++checked;
    }
    EXPECT_GT(checked, 0);
}

TEST_F(Build, UploadsWhenAPortIsGiven) {
    fake.replies = {reply(kInstalled), reply(kCompileSuccess), reply("{}")};
    options.port = "/dev/ttyACM0";
    const auto result = emboite::toolchain::buildProject(cli(), blink(), Language::French, options);
    ASSERT_TRUE(result.ok) << result.message << "\n" << result.details;
    ASSERT_EQ(fake.commands.size(), 3U);
    EXPECT_EQ(fake.commands[2].args.at(0), "upload");
    EXPECT_NE(result.message.find("Arduino Uno"), std::string::npos);
}

TEST_F(Build, StopsBeforeCompilingWhenTheBlocksHaveMistakes) {
    Project project = blink();
    Block condition;
    condition.id = "if";
    condition.type = "control_if"; // no condition
    project.scripts[0].blocks.insert(project.scripts[0].blocks.begin() + 1, condition);
    const auto result = emboite::toolchain::buildProject(cli(), project, Language::English, options);
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.message.find("condition"), std::string::npos) << result.message;
    EXPECT_EQ(result.blockIds, std::vector<std::string>{"if"});
    EXPECT_TRUE(fake.commands.empty()); // arduino-cli is not even started
}

TEST_F(Build, ReportsWarningsButStillBuilds) {
    Project project = blink();
    Block repeat; // empty: a warning
    repeat.id = "repeat";
    repeat.type = "control_repeat";
    auto& blocks = project.scripts.front().blocks;
    blocks.insert(blocks.begin() + 1, repeat);
    Block loose; // not attached: like a comment, no warning
    loose.id = "loose";
    loose.type = "pins_builtin_led";
    project.scripts.push_back({300, 0, {loose}});
    fake.replies = {reply(kInstalled), reply(kCompileSuccess)};
    const auto result = emboite::toolchain::buildProject(cli(), project, Language::English, options);
    ASSERT_TRUE(result.ok) << result.message;
    ASSERT_EQ(result.warnings.size(), 1U);
    EXPECT_EQ(result.warningBlockIds, std::vector<std::string>{"repeat"});
}

TEST_F(Build, KeepsTheWarningsWhenTheCompilerFails) {
    // The empty "repeat" is a warning of the blocks; the compile error must not hide it (audit #302).
    Project project = blink();
    Block repeat;
    repeat.id = "repeat";
    repeat.type = "control_repeat";
    auto& blocks = project.scripts.front().blocks;
    blocks.insert(blocks.begin() + 1, repeat);
    const std::string failure = R"j({"compiler_out": "", "compiler_err": "/w/Clignotant_ete/Clignotant_ete.ino:3:3: error: 'oops' was not declared in this scope\n",
      "builder_result": {}, "upload_result": {}, "success": false, "error": "exit status 1"})j";
    fake.replies = {reply(kInstalled), reply(failure, 1)};
    const auto result = emboite::toolchain::buildProject(cli(), project, Language::English, options);
    EXPECT_FALSE(result.ok);
    ASSERT_EQ(result.warnings.size(), 1U);
    EXPECT_EQ(result.warningBlockIds, std::vector<std::string>{"repeat"});
    EXPECT_EQ(result.details.rfind("- ", 0), 0U) << result.details; // listed in the details the child can open
}

TEST_F(Build, ExplainsAnUnknownBoard) {
    Project project = blink();
    project.boardId = "abacus";
    const auto result = emboite::toolchain::buildProject(cli(), project, Language::English, options);
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.message.find("abacus"), std::string::npos);
    EXPECT_TRUE(fake.commands.empty());
}

// --- Programs typed as text --------------------------------------------------------------

Project typed(ProgramLanguage language, std::string code) {
    Project project = blink();
    Block broken; // the blocks kept beside the text are not checked
    broken.id = "if";
    broken.type = "control_if";
    project.scripts[0].blocks.push_back(broken);
    project.language = language;
    project.code = std::move(code);
    return project;
}

const std::string kCppBlink = "void setup() {\n  pinMode(13, OUTPUT);\n}\n\nvoid loop() {\n  digitalWrite(13, HIGH);\n}\n";

TEST_F(Build, CompilesTheTypedSketchAsIs) {
    fake.replies = {reply(kInstalled), reply(kCompileSuccess)};
    const auto result = emboite::toolchain::buildProject(cli(), typed(ProgramLanguage::Cpp, kCppBlink), Language::English, options);
    ASSERT_TRUE(result.ok) << result.message << "\n" << result.details;
    std::ifstream file(options.workDirectory / "sketches" / "Clignotant_ete" / "Clignotant_ete.ino");
    std::stringstream content;
    content << file.rdbuf();
    EXPECT_EQ(content.str(), kCppBlink);
}

TEST_F(Build, InstallsTheLibrariesOfTheTypedSketch) {
    fake.replies = {reply(kInstalled), reply(R"j({"installed_libraries": []})j"), reply("{}"), reply("{}"),
                    reply(kCompileSuccess)};
    const auto result = emboite::toolchain::buildProject(
        cli(), typed(ProgramLanguage::Cpp, "#include <Servo.h>\n" + kCppBlink), Language::English, options);
    ASSERT_TRUE(result.ok) << result.message;
    EXPECT_EQ(withoutConfigFile(fake.commands[3].args),
              (std::vector<std::string>{"lib", "install", "Servo", "--json", "--no-color"}));
}

TEST_F(Build, RefusesAnEmptySketchOrOneWithoutLoop) {
    auto result = emboite::toolchain::buildProject(cli(), typed(ProgramLanguage::Cpp, " \n"), Language::English, options);
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.message.find("empty"), std::string::npos) << result.message;
    result = emboite::toolchain::buildProject(cli(), typed(ProgramLanguage::Cpp, "void setup() {}\n"), Language::French, options);
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.message.find("loop()"), std::string::npos) << result.message;
    EXPECT_TRUE(fake.commands.empty());
}

TEST_F(Build, RefusesAnIncludeOutsideTheSketchBeforeTheCompilerReadsIt) {
    // Audit #312: a shared project must not show a file of the computer in the compiler's messages.
    auto result = emboite::toolchain::buildProject(
        cli(), typed(ProgramLanguage::Cpp, "#include \"/etc/passwd\"\n" + kCppBlink), Language::English, options);
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.message.find("outside the sketch"), std::string::npos) << result.message;
    ASSERT_EQ(result.problems.size(), 1U);
    EXPECT_EQ(result.problems[0].line, 1);
    EXPECT_TRUE(fake.commands.empty()); // arduino-cli is not even started
}

TEST_F(Build, RefusesAnIncludeOutsideTheSketchInMyCode) {
    Project project = blink();
    project.userCode = UserCode{ProgramLanguage::Cpp, "void f() {}\n#include \"../x.h\"\n"};
    const auto result = emboite::toolchain::buildProject(cli(), project, Language::French, options);
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.message.find("Ligne 2"), std::string::npos) << result.message;
    ASSERT_EQ(result.problems.size(), 1U);
    EXPECT_EQ(result.problems[0].file, "user");
    EXPECT_TRUE(fake.commands.empty());
}

TEST_F(Build, FindsSetupAndLoopOutsideCommentsAndStrings) {
    // Audit #297: a "void setup(" in a comment or a string is not the function.
    const std::string commented = "// void setup() {}\n/* void setup() {} */\nconst char* s = \"void setup(\";\nvoid loop() {}\n";
    auto result = emboite::toolchain::buildProject(cli(), typed(ProgramLanguage::Cpp, commented), Language::English, options);
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.message.find("setup()"), std::string::npos) << result.message;
    // A very long single line (a minified sketch) is read without recursing.
    const std::string minified = "void setup(){}void loop(){" + std::string(200000, ' ') + "}";
    fake.replies = {reply(kInstalled), reply(kCompileSuccess)};
    result = emboite::toolchain::buildProject(cli(), typed(ProgramLanguage::Cpp, minified), Language::English, options);
    EXPECT_TRUE(result.ok) << result.message;
    // Raw strings (also with a prefix), digit separators, escaped quotes, comments continued on
    // the next line: none of them hides or invents a setup().
    for (const std::string& hidden : {
             std::string("const char* s = u8R\"(\nvoid setup() {}\n)\";\nvoid loop() {}\n"),
             std::string("const char* s = R\"x(\nvoid setup() {}\n)x\";\nvoid loop() {}\n"),
             std::string("const char* s = \"\\\" void setup(\";\nvoid loop() {}\n"),
             std::string("// a comment \\\nvoid setup() {}\nvoid loop() {}\n"),
         }) {
        result = emboite::toolchain::buildProject(cli(), typed(ProgramLanguage::Cpp, hidden), Language::English, options);
        EXPECT_FALSE(result.ok) << hidden;
    }
    fake.replies = {reply(kInstalled), reply(kCompileSuccess)};
    result = emboite::toolchain::buildProject(
        cli(), typed(ProgramLanguage::Cpp, "long n = 1'000; char q = '\"'; void  setup\n (){}\nvoid loop(){}\n"),
        Language::English, options);
    EXPECT_TRUE(result.ok) << result.message;
    // Names glued to others are not the function: "voidsetup(" or "void setupLeds(".
    result = emboite::toolchain::buildProject(cli(), typed(ProgramLanguage::Cpp, "void setupLeds(){}\nvoid loop(){}\n"),
                                          Language::English, options);
    EXPECT_FALSE(result.ok);
}

TEST_F(Build, PointsCompilerErrorsAtLinesOfTheTypedSketch) {
    const std::string failure = R"j({"compiler_out": "", "compiler_err": "/w/Clignotant_ete/Clignotant_ete.ino:6:3: error: 'digitalWrit' was not declared in this scope; did you mean 'digitalWrite'?\n/w/Clignotant_ete/Clignotant_ete.ino:7:1: error: expected ';' before '}' token\n",
      "builder_result": {}, "upload_result": {}, "success": false, "error": "exit status 1"})j";
    fake.replies = {reply(kInstalled), reply(failure, 1)};
    const auto result = emboite::toolchain::buildProject(cli(), typed(ProgramLanguage::Cpp, kCppBlink), Language::English, options);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.blockIds.empty());
    ASSERT_EQ(result.problems.size(), 2U);
    EXPECT_EQ(result.problems[0].line, 6);
    EXPECT_EQ(result.problems[0].column, 3);
    EXPECT_NE(result.problems[0].message.find("\"digitalWrit\" is unknown"), std::string::npos) << result.problems[0].message;
    EXPECT_NE(result.problems[1].message.find(';'), std::string::npos);
    EXPECT_NE(result.message.find("2 error(s). Line 6"), std::string::npos) << result.message;
}

TEST_F(Build, ChecksPythonAndJavaScriptWithoutTheBoard) {
    auto result = emboite::toolchain::buildProject(cli(), typed(ProgramLanguage::Python, "while True:\n    delay(10)\n"),
                                               Language::English, options);
    EXPECT_TRUE(result.ok) << result.message;
    result = emboite::toolchain::buildProject(cli(), typed(ProgramLanguage::JavaScript, "let x = ;\n"), Language::English, options);
    EXPECT_FALSE(result.ok);
    ASSERT_EQ(result.problems.size(), 1U);
    EXPECT_EQ(result.problems[0].line, 1);
    options.port = "/dev/ttyACM0";
    result = emboite::toolchain::buildProject(cli(), typed(ProgramLanguage::Python, "print(1)\n"), Language::English, options);
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.message.find("Live"), std::string::npos);
    EXPECT_TRUE(fake.commands.empty());
}

// --- Blocks with "My code" ---------------------------------------------------------------

Project withMyCode(ProgramLanguage language, std::string code) {
    Project project = blink();
    Block call;
    call.id = "call";
    call.type = "mycode_call";
    call.fields["NAME"] = "flash";
    call.inputs["ARG1"].value = "3";
    project.scripts[0].blocks[1].statements["SUBSTACK"].push_back(call);
    project.userCode = UserCode{language, std::move(code)};
    return project;
}

TEST_F(Build, CompilesMyCodeWithTheBlocks) {
    fake.replies = {reply(kInstalled), reply(kCompileSuccess)};
    const std::string code = "void flash(int times) {\n  for (int i = 0; i < times; i++) {}\n}\n";
    const auto result = emboite::toolchain::buildProject(cli(), withMyCode(ProgramLanguage::Cpp, code), Language::English, options);
    ASSERT_TRUE(result.ok) << result.message << "\n" << result.details;
    const fs::path folder = options.workDirectory / "sketches" / "Clignotant_ete";
    std::ifstream header(folder / "my_code.h");
    std::stringstream user;
    user << header.rdbuf();
    EXPECT_EQ(user.str(), code);
    std::ifstream ino(folder / "Clignotant_ete.ino");
    std::stringstream sketch;
    sketch << ino.rdbuf();
    EXPECT_NE(sketch.str().find("#include \"my_code.h\""), std::string::npos);
    EXPECT_NE(sketch.str().find("flash(3);"), std::string::npos) << sketch.str();
}

TEST_F(Build, PointsErrorsOfMyCodeAtItsLines) {
    const std::string failure = R"j({"compiler_out": "", "compiler_err": "/w/Clignotant_ete/my_code.h:2:3: error: 'digitalWrit' was not declared in this scope\n",
      "builder_result": {}, "upload_result": {}, "success": false, "error": "exit status 1"})j";
    fake.replies = {reply(kInstalled), reply(failure, 1)};
    const auto result = emboite::toolchain::buildProject(
        cli(), withMyCode(ProgramLanguage::Cpp, "void flash(int n) {\n  digitalWrit(13, n);\n}\n"), Language::French, options);
    EXPECT_FALSE(result.ok);
    ASSERT_EQ(result.problems.size(), 1U);
    EXPECT_EQ(result.problems[0].file, "user");
    EXPECT_EQ(result.problems[0].line, 2);
    EXPECT_NE(result.message.find("\"Mon code\" a 1 erreur(s). Ligne 2"), std::string::npos) << result.message;
}

TEST_F(Build, ReportsMissingFunctionsOfMyCode) {
    const auto result =
        emboite::toolchain::buildProject(cli(), withMyCode(ProgramLanguage::Cpp, "int other;\n"), Language::English, options);
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.message.find("\"flash\" is not"), std::string::npos) << result.message;
    EXPECT_EQ(result.blockIds, std::vector<std::string>{"call"});
    EXPECT_TRUE(fake.commands.empty());
}

TEST_F(Build, TranslatesPythonCodeToUploadTheBlocks) {
    fake.replies = {reply(kInstalled), reply(kCompileSuccess)};
    const auto result = emboite::toolchain::buildProject(
        cli(), withMyCode(ProgramLanguage::Python, "def flash(n):\n    for i in range(n):\n        delay(100)\n"),
        Language::English, options);
    ASSERT_TRUE(result.ok) << result.message << "\n" << result.details;
    std::ifstream header(options.workDirectory / "sketches" / "Clignotant_ete" / "my_code.h");
    std::stringstream user;
    user << header.rdbuf();
    EXPECT_NE(user.str().find("void flash("), std::string::npos) << user.str();
    EXPECT_NE(user.str().find("delay(100);"), std::string::npos) << user.str();
}

TEST_F(Build, SaysWhichLinesOfMyCodeCannotBeTranslated) {
    const auto result = emboite::toolchain::buildProject(
        cli(), withMyCode(ProgramLanguage::JavaScript, "function flash(n) {\n  const x = {a: [1, 2]}.a.map(v => v * 2);\n}\n"),
        Language::English, options);
    EXPECT_FALSE(result.ok);
    EXPECT_NE(result.message.find("translated to C++"), std::string::npos) << result.message;
    ASSERT_FALSE(result.problems.empty());
    EXPECT_EQ(result.problems[0].file, "user");
    EXPECT_EQ(result.problems[0].line, 2);
    EXPECT_TRUE(fake.commands.empty());
}

} // namespace
