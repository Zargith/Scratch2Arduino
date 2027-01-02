#include "emboite/usercode.hpp"

#include <gtest/gtest.h>
#include <string>
#include <utility>
#include <vector>

namespace {

using emboite::project::ProgramLanguage;
using emboite::usercode::Declaration;
using emboite::usercode::declarations;
using Kind = Declaration::Kind;

/// "f(a,b)=" for a function with a value, "f(a)" without, "v" for a variable, "v!" read-only.
std::vector<std::string> summary(ProgramLanguage language, const std::string& code) {
    std::vector<std::string> result;
    for (const Declaration& declaration : declarations(language, code)) {
        std::string text = declaration.name;
        if (declaration.kind == Kind::Function) {
            text += '(';
            for (std::size_t i = 0; i < declaration.parameters.size(); ++i) {
                text += (i > 0 ? "," : "") + declaration.parameters[i];
            }
            text += declaration.returnsValue ? ")=" : ")";
        } else if (declaration.readOnly) {
            text += '!';
        } else if (declaration.changedByCode) {
            text += '~'; // the code's own state: read only from blocks
        }
        result.push_back(text + "@" + std::to_string(declaration.line));
    }
    return result;
}

TEST(UserCode, FindsCppFunctionsAndGlobals) {
    const std::string code = R"cpp(#include <Servo.h>
#define PIN 9
// int commented = 1;
int score = 0, lives = 3;
const float ratio = 1.5;
volatile unsigned long ticks;
Servo arm; /* not a number */
int table[4];
const char* name = "a; void hidden() {";

void blink(int times, unsigned long pause) {
  for (int i = 0; i < times; i++) { digitalWrite(13, HIGH); }
}

static float average(float a, float b) { return (a + b) / 2; }
void setup() {}
void loop() {}
void withServo(Servo s) {}
int five(int a, int b, int c, int d, int e) { return 5; }
long seconds(void)
{
  return millis() / 1000;
}
)cpp";
    EXPECT_EQ(summary(ProgramLanguage::Cpp, code),
              (std::vector<std::string>{"score@4", "lives@4", "ratio!@5", "ticks@6", "blink(times,pause)@11",
                                        "average(a,b)=@15", "seconds()=@20"}));
}

// Reported by the user: String variables and names starting with "_" gave no block.
TEST(UserCode, FindsStringVariablesAndNamesStartingWithAnUnderscore) {
    const std::string code = R"cpp(String str = "";
float _f;
int __reserved = 1;

void incrment_str(float _str) {
    str += _str;
}

String hello() { return "hi"; }
)cpp";
    EXPECT_EQ(summary(ProgramLanguage::Cpp, code),
              (std::vector<std::string>{"str~@1", "_f@2", "incrment_str(_str)@5", "hello()=@9"}));
}

TEST(UserCode, FindsPythonFunctionsAndGlobals) {
    const std::string code = R"py("""Mes fonctions.
def hidden():
"""
speed = 120
LIMIT: int = 10
same == 3

def blink(times, pause=300):
    for _ in range(times):
        digitalWrite(13, HIGH)

def average(a, b):
    # mean
    return (a + b) / 2

def rest(*values):
    pass
square = lambda x: x * x
    indented = 1
)py";
    EXPECT_EQ(summary(ProgramLanguage::Python, code),
              (std::vector<std::string>{"speed@4", "LIMIT@5", "blink(times,pause)@8", "average(a,b)=@12"}));
}

TEST(UserCode, FindsJavaScriptFunctionsAndGlobals) {
    const std::string code = R"js(// mon code
let speed = 120
const LIMIT = 10;
var a = 1, b = { x: 2 };
const twice = (x) => 2 * x;
const text = "function hidden() {";

function blink(times, pause = 300) {
  for (let i = 0; i < times; i++) { digitalWrite(13, HIGH); }
}

function average(a, b) {
  return (a + b) / 2;
}
function rest(...values) {}
)js";
    EXPECT_EQ(summary(ProgramLanguage::JavaScript, code),
              (std::vector<std::string>{"speed@2", "LIMIT!@3", "a@4", "b@4", "text!@6", "blink(times,pause)@8",
                                        "average(a,b)=@12"}));
}

TEST(UserCode, NeverFailsOnHalfTypedCode) {
    for (const auto language : {ProgramLanguage::Cpp, ProgramLanguage::Python, ProgramLanguage::JavaScript}) {
        for (const std::string code : {"", "void f(", "int x = ", "def f(a,\n", "function f(a) { return", "\"unterminated",
                                       "/* open comment", "}}}{{{", "''' open"}) {
            EXPECT_NO_THROW((void)declarations(language, code)) << code;
            if (code.empty()) {
                EXPECT_TRUE(declarations(language, code).empty());
            }
        }
    }
    EXPECT_TRUE(declarations(ProgramLanguage::Blocks, "int x;").empty());
}

TEST(UserCode, FindsDeclarationsOfAProjectAndItsBlocks) {
    emboite::project::Project project;
    EXPECT_TRUE(emboite::usercode::declarations(project).empty());
    project.userCode = emboite::project::UserCode{ProgramLanguage::Python, "x = 1\n"};
    const auto found = emboite::usercode::declarations(project);
    ASSERT_EQ(found.size(), 1U);
    EXPECT_NE(emboite::usercode::find(found, "x", Kind::Variable), nullptr);
    EXPECT_EQ(emboite::usercode::find(found, "x", Kind::Function), nullptr);
    EXPECT_FALSE(emboite::usercode::usesUserCode(project));
    emboite::project::Block call;
    call.id = "c";
    call.type = "mycode_call";
    project.scripts.push_back({0, 0, {call}});
    EXPECT_TRUE(emboite::usercode::usesUserCode(project));
}

} // namespace

// The code's own state (changed by its functions) is read-only for blocks, in every language;
// comparisons do not count as changes.
// Audit #312: an include outside the sketch could show a file of the computer in the compiler's messages.
TEST(UserCode, FindsAnIncludeOutsideTheSketch) {
    using emboite::usercode::unsafeIncludeLine;
    EXPECT_EQ(unsafeIncludeLine("#include <Servo.h>\n#include \"mine.h\"\nvoid setup() {}\n"), 0);
    EXPECT_EQ(unsafeIncludeLine("void setup() {}\n#include \"/etc/passwd\"\n"), 2);
    EXPECT_EQ(unsafeIncludeLine("#include \"../secret.h\"\n"), 1);
    EXPECT_EQ(unsafeIncludeLine("#  include <..\\x.h>\n"), 1);
    EXPECT_EQ(unsafeIncludeLine("#include \"C:\\Users\\x.h\"\n"), 1);
    EXPECT_EQ(unsafeIncludeLine("#if __has_include(\"/etc/hosts\")\n#endif\n"), 1);
    EXPECT_EQ(unsafeIncludeLine("#include \"a..b.h\"\n"), 0); // two dots in a name are not a parent folder
    EXPECT_EQ(unsafeIncludeLine(""), 0);
    // What a line scan would miss.
    EXPECT_EQ(unsafeIncludeLine("#define P \"/etc/passwd\"\n#include P\n"), 2);              // built by a macro
    EXPECT_EQ(unsafeIncludeLine("#include \\\n\"/etc/passwd\"\n"), 1);                          // continued line
    EXPECT_EQ(unsafeIncludeLine("int a;\n#inc\\\nlude \"/etc/passwd\"\n"), 2);                // split keyword
    EXPECT_EQ(unsafeIncludeLine("#include /*\n*/ \"/etc/passwd\"\n"), 1);                       // comment across lines
    EXPECT_EQ(unsafeIncludeLine("#if __has_include(<a.h>) && __has_include(\"/etc/passwd\")\n"), 1);
    EXPECT_EQ(unsafeIncludeLine("#embed \"/etc/passwd\"\n"), 1);
    EXPECT_EQ(unsafeIncludeLine("#pragma GCC dependency \"/etc/passwd\"\n"), 1);
    EXPECT_EQ(unsafeIncludeLine("asm(\".incbin \\\"/etc/passwd\\\"\");\n"), 1);
    EXPECT_EQ(unsafeIncludeLine("#include_next \"/etc/passwd\"\n"), 1);
    EXPECT_EQ(unsafeIncludeLine("#include <..//x.h>\n"), 1); // the // is not a comment inside the path
    EXPECT_EQ(unsafeIncludeLine("#include \"\\\\host\\x.h\"\n"), 1);                              // UNC path
    // What is not an include is left alone.
    EXPECT_EQ(unsafeIncludeLine("// include \"/dev/ttyUSB0\"\nString include = \"/tmp/x\";\n"), 0);
    EXPECT_EQ(unsafeIncludeLine("/* #include \"/etc/passwd\" */\n#include <Servo.h> // ../ is fine here\n"), 0);
}

TEST(UserCode, MarksTheVariablesTheCodeChangesItself) {
    EXPECT_EQ(summary(ProgramLanguage::Cpp, "int lampe = 0;\nint avant = 1;\nint seuil = 3;\nint compte;\n"
                                            "void f() {\n  if (seuil == 2 || seuil <= 1 || seuil != 0) { lampe = 1 - lampe; }\n"
                                            "  avant += 2;\n  ++compte;\n}\n"),
              (std::vector<std::string>{"lampe~@1", "avant~@2", "seuil@3", "compte~@4", "f()@5"}));
    EXPECT_EQ(summary(ProgramLanguage::Python, "lampe = 0\nvitesse = 2\n\ndef basculer():\n    global lampe\n"
                                               "    if vitesse == 2:\n        lampe = 1 - lampe\n"),
              (std::vector<std::string>{"lampe~@1", "vitesse@2", "basculer()@4"}));
    EXPECT_EQ(summary(ProgramLanguage::JavaScript, "let lampe = 0;\nlet vitesse = 2;\nfunction basculer() {\n"
                                                   "  if (vitesse === 2) { lampe = 1 - lampe; }\n}\n"),
              (std::vector<std::string>{"lampe~@1", "vitesse@2", "basculer()@3"}));
}

namespace {

/// `count` numbers separated by commas: the contents of a picture for an OLED screen.
std::string pictureBytes(int count) {
    std::string bytes;
    for (int i = 0; i < count; ++i) {
        bytes += (i == 0 ? "0x1F" : ", 0x1F");
    }
    return bytes;
}

// Audit 2026-11-24 (#178): the declarations were read with regexes on the whole statement, which
// recurse once per character: a big picture array in "My code" overflowed the stack.
TEST(UserCode, ReadsDeclarationsWithBigValues) {
    const std::vector<std::pair<ProgramLanguage, std::string>> programs{
        {ProgramLanguage::Cpp, "const byte picture[] = {@};\nint speed = 2, list[] = {@}, size = 3;\nvoid go() {}\n"},
        {ProgramLanguage::Python, "picture = [@]\nspeed = 2\ndef go():\n    pass\n"},
        {ProgramLanguage::JavaScript, "const picture = [@];\nlet a = 1, f = (x) => x, b = [@];\nfunction go() {}\n"},
    };
    for (const auto& entry : programs) {
        const ProgramLanguage language = entry.first;
        const std::string& program = entry.second;
        const auto with = [&program](const std::string& bytes) {
            std::string code = program;
            for (auto at = code.find('@'); at != std::string::npos; at = code.find('@', at + bytes.size())) {
                code.replace(at, 1, bytes);
            }
            return code;
        };
        const auto expected = summary(language, with(pictureBytes(3)));
        EXPECT_FALSE(expected.empty());
        EXPECT_EQ(summary(language, with(pictureBytes(20000))), expected) << with(pictureBytes(3)); // 120 KB values
    }
}

// The function bodies were read with regexes too: a very long name or run of spaces in a body
// crashed them the same way (review of #178).
TEST(UserCode, ReadsFunctionBodiesWithLongNamesAndSpaces) {
    const std::string name(20000, 'a');
    const std::string spaces(20000, ' ');
    const std::vector<std::pair<ProgramLanguage, std::string>> programs{
        {ProgramLanguage::Cpp, "int x = 0;\nvoid f() { " + name + " = 1; g" + spaces + "= 1; x" + spaces + "++; }\n"},
        {ProgramLanguage::JavaScript, "let x = 0;\nfunction f() { " + name + " = 1; x" + spaces + "+= 1; }\n"},
        {ProgramLanguage::Python, "x = 0\ndef f():\n" + spaces + "y = 1\n    " + spaces + "\n    return" + spaces + "x\n"},
    };
    for (const auto& [language, code] : programs) {
        const auto found = summary(language, code);
        ASSERT_EQ(found.size(), 2U);
        EXPECT_EQ(found[0].substr(0, 1), "x");
    }
    // Still read as before: the changed variable, and the value returned.
    EXPECT_EQ(summary(ProgramLanguage::Cpp, "int x = 0;\nvoid f() { x" + spaces + "<<= 1; }\n")[0], "x~@1");
    // A function kept as one after spaces, and a long text cut after a backslash.
    EXPECT_EQ(summary(ProgramLanguage::Python, "f =" + std::string(100, ' ') + "lambda: 1\nx = 2\n"),
              (std::vector<std::string>{"x@2"}));
    EXPECT_EQ(summary(ProgramLanguage::Cpp, "String s = \"" + std::string(63, 'a') + "\\n" + std::string(100, 'b') +
                                                "\", t = \"x\";\n"),
              (std::vector<std::string>{"s@1", "t@1"}));
    EXPECT_EQ(summary(ProgramLanguage::Cpp, "int x = 0;\nint y = 0;\nvoid f() { y = x--; }\n"),
              (std::vector<std::string>{"x~@1", "y~@2", "f()@3"}));
}

} // namespace
