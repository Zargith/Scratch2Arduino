#include "emboite/convert.hpp"
#include "emboite/project.hpp"

#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <string>
#include <utility>
#include <vector>

namespace {

using emboite::convert::convert;
using emboite::project::ProgramLanguage;

constexpr auto kCpp = ProgramLanguage::Cpp;
constexpr auto kPython = ProgramLanguage::Python;
constexpr auto kJs = ProgramLanguage::JavaScript;

bool has(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

TEST(Convert, CppToPython) {
    const auto result = convert(R"(// Clignote
const int LED = 13;
int compteur = 0;

void clignoter(int fois) {
  for (int i = 0; i < fois; i++) {
    digitalWrite(LED, HIGH);
    delay(200);
  }
  compteur += fois;
  if (compteur > 10 && !(fois == 0)) {
    compteur = 0;
  } else if (compteur == 5) {
    Serial.println("cinq");
  } else {
    compteur++;
  }
}

float moitie(float x) {
  return x > 0 ? x / 2 : 0;
}
)",
                                kCpp, kPython);
    EXPECT_TRUE(result.toCheck.empty());
    const std::string& code = result.code;
    EXPECT_TRUE(has(code, "# Clignote\nLED = 13\ncompteur = 0\n\ndef clignoter(fois):\n    global compteur\n")) << code;
    EXPECT_TRUE(has(code, "    for i in range(fois):\n        digitalWrite(LED, HIGH)\n        delay(200)\n")) << code;
    EXPECT_TRUE(has(code, "    if compteur > 10 and not fois == 0:\n        compteur = 0\n    elif compteur == 5:\n"
                          "        print(\"cinq\")\n    else:\n        compteur += 1\n"))
        << code;
    EXPECT_TRUE(has(code, "def moitie(x):\n    return x / 2 if x > 0 else 0\n")) << code;
}

TEST(Convert, PythonToCppGuessesTheTypes) {
    const auto result = convert(R"(import time

vitesse = 0.5
nom = "robot"
actif = True

def attendre(secondes):
    time.sleep(secondes)

def doubler(n):
    return n * 2

def allumer(broche, fois):
    for i in range(1, fois + 1, 2):
        digitalWrite(broche, HIGH)
        print(i)
)",
                                kPython, kCpp);
    EXPECT_TRUE(result.toCheck.empty());
    const std::string& code = result.code;
    EXPECT_TRUE(has(code, "float vitesse = 0.5;\nString nom = \"robot\";\nbool actif = true;\n")) << code;
    EXPECT_TRUE(has(code, "void attendre(float secondes) {\n    delay(secondes * 1000);\n}")) << code;
    EXPECT_TRUE(has(code, "float doubler(float n) {\n    return n * 2;\n}")) << code;
    // Used as a pin and as a count: int.
    EXPECT_TRUE(has(code, "void allumer(int broche, int fois) {\n    for (int i = 1; i < fois + 1; i += 2) {\n")) << code;
    EXPECT_TRUE(has(code, "        Serial.println(i);\n")) << code;
}

TEST(Convert, JavaScriptToPythonAndBack) {
    const std::string js = R"(let total = 0;
const POIDS = [1, 2, 3];

function ajouter(valeur) {
    for (const p of [1, 2, 3]) {
        total += valeur * p;
    }
    while (total > 100) {
        total -= 100;
    }
    return Math.max(total, 0);
}
)";
    const auto python = convert(js, kJs, kPython);
    EXPECT_TRUE(python.toCheck.empty());
    EXPECT_TRUE(has(convert(js, kJs, kCpp).code, "const long POIDS[] = {1, 2, 3};")) << convert(js, kJs, kCpp).code;
    EXPECT_TRUE(has(python.code, "def ajouter(valeur):\n    global total\n    for p in (1, 2, 3):\n")) << python.code;
    EXPECT_TRUE(has(python.code, "    return max(total, 0)\n")) << python.code;
    const auto back = convert(python.code, kPython, kJs);
    EXPECT_TRUE(has(back.code, "for (const p of [1, 2, 3]) {")) << back.code;
    EXPECT_TRUE(has(back.code, "return Math.max(total, 0);")) << back.code;
}

TEST(Convert, KeepsParenthesesWhereTheyMatter) {
    const auto result = convert("x = (a + b) * c - (d - e)\ny = not (a and b)\nz = -(a + 1)\n", kPython, kCpp);
    EXPECT_TRUE(has(result.code, "x = (a + b) * c - (d - e);")) << result.code;
    EXPECT_TRUE(has(result.code, "y = !(a && b);")) << result.code;
    EXPECT_TRUE(has(result.code, "z = -(a + 1);")) << result.code;
    const auto python = convert("bool v = !a == b;\n", kCpp, kPython);
    EXPECT_TRUE(has(python.code, "v = (not a) == b")) << python.code;
}

TEST(Convert, KeepsWhatItDoesNotKnowAsAComment) {
    const auto result = convert("int notes[3] = {1, 2, 3};\nvoid f() {\n  g();\n}\n", kCpp, kPython);
    EXPECT_EQ(result.toCheck, std::vector<int>{1});
    EXPECT_TRUE(has(result.code, "# A convertir a la main / to convert by hand:\n# int notes[3] = {1, 2, 3};\n"))
        << result.code;
    EXPECT_TRUE(has(result.code, "def f():\n    g()\n")) << result.code;

    const auto python = convert("carre = lambda x: x * x\nprint(carre(2))\n", kPython, kJs);
    EXPECT_EQ(python.toCheck, std::vector<int>{1});
    EXPECT_TRUE(has(python.code, "print(carre(2));")) << python.code;

    // Half-typed code never stops it.
    // ... and it still hands back text to show, not an empty answer.
    EXPECT_FALSE(convert("void f( {\n  if (x\n", kCpp, kPython).code.empty());
    EXPECT_FALSE(convert("def f(:\n    if\n", kPython, kCpp).code.empty());
    EXPECT_FALSE(convert("}}}{{(", kJs, kCpp).code.empty());
}

TEST(Convert, IncludesComeBackInCpp) {
    const auto python = convert("#include <EEPROM.h>\nint f() {\n  return EEPROM.read(0);\n}\n", kCpp, kPython);
    EXPECT_EQ(python.toCheck, std::vector<int>{1});
    EXPECT_TRUE(has(python.code, "# C++: #include <EEPROM.h>\n")) << python.code;
    const auto back = convert(python.code, kPython, kCpp);
    EXPECT_TRUE(has(back.code, "#include <EEPROM.h>\n")) << back.code;
    EXPECT_TRUE(has(back.code, "return EEPROM.read(0);")) << back.code;
}

TEST(Convert, EveryExampleRoundTripsWithoutManualWork) {
    for (const auto& entry : std::filesystem::directory_iterator(EMBOITE_EXAMPLES_DIR)) {
        if (entry.path().filename().string().find("-advanced") == std::string::npos) {
            continue;
        }
        const auto project = emboite::project::load(entry.path() / "project.json");
        ASSERT_TRUE(project.ok()) << entry.path();
        ASSERT_TRUE(project.value().userCode.has_value()) << entry.path();
        const std::string& code = project.value().userCode->code;
        const ProgramLanguage from = project.value().userCode->language;
        for (const ProgramLanguage to : {kCpp, kPython, kJs}) {
            const auto there = convert(code, from, to);
            const auto back = convert(there.code, to, from);
            const bool include = code.find("#include") != std::string::npos;
            EXPECT_EQ(there.toCheck.empty(), !include || to == kCpp) << entry.path() << "\n" << there.code;
            EXPECT_FALSE(back.code.empty());
            // Every function survives.
            for (const char* name : {"feux", "angleLisse", "moyenne", "fahrenheit", "surveillerBouton", "record", "rouler", "sos"}) {
                if (code.find(std::string(name) + "(") != std::string::npos) {
                    EXPECT_TRUE(has(there.code, std::string(name) + "(")) << name << " in " << there.code;
                    EXPECT_TRUE(has(back.code, std::string(name) + "(")) << name << " in " << back.code;
                }
            }
        }
    }
}

TEST(Convert, KeepsACommentAboveTheFunctionItDescribes) {
    const auto js = convert("def a(x):\n    if x:\n        b()\n\n# About c\ndef c():\n    # inside c\n    d()\n", kPython, kJs);
    EXPECT_TRUE(has(js.code, "        b();\n    }\n}\n\n// About c\nfunction c() {\n    // inside c\n")) << js.code;
}

TEST(Convert, BlocksAreNotAText) {
    EXPECT_EQ(convert("x", ProgramLanguage::Blocks, kCpp).code, "x");
}

// Audit 2026-11-24 (#178): the converter's parser had no depth limit: code nested thousands of
// times overflowed the stack and crashed the application. Too deep, a statement is kept as a
// comment to convert by hand, and the rest is still converted.
TEST(Convert, KeepsCodeNestedTooDeeplyAsAComment) {
    constexpr int kDeep = 100000;
    std::string chain = "1";
    for (int i = 0; i < kDeep; ++i) {
        chain += " + 1";
    }
    const std::string parens = std::string(kDeep, '(') + "1" + std::string(kDeep, ')');
    const std::string minus = std::string(kDeep, '-') + "1";
    std::string blocks;
    for (int i = 0; i < 5000; ++i) {
        blocks += "if (x) {\n";
    }
    blocks += std::string(5000, '}') + "\n";
    const std::vector<std::pair<ProgramLanguage, std::string>> sources{
        {kJs, "let a = " + chain + ";\nlet b = " + parens + ";\nlet c = " + minus + ";\nlet x = 1;\n" + blocks + "let d = 2;\n"},
        {kCpp, "int a = " + chain + ";\nint b = " + parens + ";\nint c = " + minus + ";\nint d = 2;\n"},
        {kPython, "a = " + chain + "\nb = " + parens + "\nc = " + minus + "\nn = " + [] {
             std::string nots;
             for (int i = 0; i < kDeep; ++i) {
                 nots += "not ";
             }
             return nots;
         }() + "1\nd = 2\n"},
    };
    for (const auto& [from, source] : sources) {
        for (const auto to : {kCpp, kPython, kJs}) {
            if (to == from) {
                continue;
            }
            const auto result = convert(source, from, to);
            EXPECT_FALSE(result.toCheck.empty());
            EXPECT_TRUE(has(result.code, "d = 2")) << result.code.substr(0, 200);
        }
    }
}

TEST(Convert, NumbersDoNotWrapOnAvrBoards) {
    // int is 16 bits on the Uno: Python and JavaScript numbers become long, "*" of two ints is
    // computed in long, and "/" divides exactly as in Live (#289).
    for (const auto& [language, source] : std::vector<std::pair<ProgramLanguage, std::string>>{
             {kPython, "x = 1000\ny = x * 100\nlevel = analogRead(A0) * 100 / 1023\nhalf = x / 2\n"},
             {kJs, "let x = 1000;\nlet y = x * 100;\nlet level = analogRead(A0) * 100 / 1023;\nlet half = x / 2;\n"}}) {
        const auto result = convert(source, language, kCpp);
        const std::string& code = result.code;
        EXPECT_TRUE(has(code, "long x = 1000;")) << code;
        EXPECT_TRUE(has(code, "long y = x * 100;")) << code;
        EXPECT_TRUE(has(code, "float level = (float)((long)analogRead(A0) * 100) / 1023;")) << code;
        EXPECT_TRUE(has(code, "float half = (float)x / 2;")) << code;
    }
}

TEST(Convert, LocalsAndSumsDoNotWrapOnAvrBoards) {
    // Locals, loop counters and int + int are known too, and % after an exact division compiles (#289).
    const std::string source = "def lire():\n"
                               "    val = analogRead(A0)\n"
                               "    y = val * 100\n"
                               "    z = (analogRead(A0) - 512) * 100\n"
                               "    for i in range(50):\n"
                               "        w = i * 1000\n"
                               "    s = millis() / 1000 % 60\n"
                               "    return y\n";
    const std::string code = convert(source, kPython, kCpp).code;
    EXPECT_TRUE(has(code, "int val = analogRead(A0);")) << code;
    EXPECT_TRUE(has(code, "y = (long)val * 100;")) << code;
    EXPECT_TRUE(has(code, "z = (long)(analogRead(A0) - 512) * 100;")) << code;
    EXPECT_TRUE(has(code, "w = (long)i * 1000;")) << code;
    EXPECT_TRUE(has(code, "s = fmod((float)millis() / 1000, 60);")) << code;
    EXPECT_TRUE(has(code, "for (int i = 0; i < 50; i++)")) << code;
    const std::string big = convert("for i in range(40000):\n    print(i)\n", kPython, kCpp).code;
    EXPECT_TRUE(has(big, "for (long i = 0; i < 40000; i++)")) << big;
}

} // namespace
