#include "emboite/i18n.hpp"

#include <gtest/gtest.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace {

using emboite::Language;

TEST(LanguageFromLocale, RecognisesEnglishVariants) {
    EXPECT_EQ(emboite::languageFromLocale("en"), Language::English);
    EXPECT_EQ(emboite::languageFromLocale("en_US.UTF-8"), Language::English);
    EXPECT_EQ(emboite::languageFromLocale("en-GB"), Language::English);
    EXPECT_EQ(emboite::languageFromLocale("EN_us"), Language::English);
    EXPECT_EQ(emboite::languageFromLocale("en@euro"), Language::English);
}

TEST(LanguageFromLocale, RecognisesFrench) {
    EXPECT_EQ(emboite::languageFromLocale("fr"), Language::French);
    EXPECT_EQ(emboite::languageFromLocale("fr_FR.UTF-8"), Language::French);
    EXPECT_EQ(emboite::languageFromLocale("fr-CA"), Language::French);
}

TEST(LanguageFromLocale, FallsBackToFrench) {
    EXPECT_EQ(emboite::languageFromLocale(""), Language::French);
    EXPECT_EQ(emboite::languageFromLocale("C"), Language::French);
    EXPECT_EQ(emboite::languageFromLocale("POSIX"), Language::French);
    EXPECT_EQ(emboite::languageFromLocale("C.UTF-8"), Language::French);
    EXPECT_EQ(emboite::languageFromLocale("de_DE.UTF-8"), Language::French);
    EXPECT_EQ(emboite::languageFromLocale("eng"), Language::French);
}

TEST(LanguageCode, ReturnsIsoCodes) {
    EXPECT_EQ(emboite::languageCode(Language::French), "fr");
    EXPECT_EQ(emboite::languageCode(Language::English), "en");
}

TEST(Translator, FlattensNestedObjects) {
    emboite::Translator translator;
    ASSERT_TRUE(translator.load(Language::French, R"({"a": {"b": {"c": "valeur"}}, "d": "x"})").ok());
    EXPECT_EQ(translator.tr("a.b.c", Language::French), "valeur");
    EXPECT_EQ(translator.tr("d", Language::French), "x");
    EXPECT_EQ(translator.keys(Language::French), (std::vector<std::string>{"a.b.c", "d"}));
}

TEST(Translator, FallsBackToFrenchThenToTheKey) {
    emboite::Translator translator;
    ASSERT_TRUE(translator.load(Language::French, R"({"only_fr": "bonjour"})").ok());
    ASSERT_TRUE(translator.load(Language::English, R"({"both": "hello"})").ok());
    EXPECT_EQ(translator.tr("both", Language::English), "hello");
    EXPECT_EQ(translator.tr("only_fr", Language::English), "bonjour");
    EXPECT_EQ(translator.tr("missing.key", Language::English), "missing.key");
}

TEST(Translator, SubstitutesParameters) {
    emboite::Translator translator;
    ASSERT_TRUE(translator.load(Language::French, R"j({"pin": "Broche {pin} : {pin} ({state})"})j").ok());
    EXPECT_EQ(translator.tr("pin", Language::French, {{"pin", "13"}, {"state", "HAUT"}}),
              "Broche 13 : 13 (HAUT)");
    EXPECT_EQ(translator.tr("pin", Language::French), "Broche {pin} : {pin} ({state})");
}

TEST(Translator, ParameterValueContainingThePlaceholderDoesNotLoop) {
    emboite::Translator translator;
    ASSERT_TRUE(translator.load(Language::French, R"({"k": "{x}"})").ok());
    EXPECT_EQ(translator.tr("k", Language::French, {{"x", "{x}{x}"}}), "{x}{x}");
}

TEST(Translator, RejectsInvalidCatalogs) {
    emboite::Translator translator;
    const auto broken = translator.load(Language::French, "{not json");
    ASSERT_FALSE(broken.ok());
    EXPECT_EQ(broken.error().code, emboite::ErrorCode::InvalidJson);
    const auto notAnObject = translator.load(Language::French, R"(["a"])");
    ASSERT_FALSE(notAnObject.ok());
    EXPECT_EQ(notAnObject.error().code, emboite::ErrorCode::InvalidFormat);
}

TEST(DefaultTranslator, LoadsEmbeddedCatalogs) {
    EXPECT_EQ(emboite::tr("app.title", Language::French), "Emboîte");
    EXPECT_EQ(emboite::tr("editor.no_port", Language::French),
              "Branche ta carte Arduino puis choisis son port avant de téléverser.");
    EXPECT_EQ(emboite::tr("editor.no_port", Language::English),
              "Plug in your Arduino board, then pick its port before uploading.");
}

// Every string must exist in both languages: a missing English entry would silently show French.
TEST(DefaultTranslator, CatalogsHaveTheSameKeys) {
    const auto& translator = emboite::defaultTranslator();
    const auto french = translator.keys(Language::French);
    const auto english = translator.keys(Language::English);
    EXPECT_FALSE(french.empty());
    EXPECT_EQ(french, english);
}

TEST(DefaultTranslator, ProcessorMessagesExistForEveryComputer) {
    // The key depends on the computer the program is built for: check both everywhere.
    for (const char* key : {"error.rosetta_missing", "error.tool_wrong_cpu", "toolchain.rosetta_missing",
                            "toolchain.tool_wrong_cpu"}) {
        for (const Language language : emboite::kLanguages) {
            EXPECT_TRUE(emboite::defaultTranslator().has(key, language)) << key;
        }
    }
}

TEST(DefaultTranslator, EveryErrorCodeHasAMessage) {
    using emboite::ErrorCode;
    for (const ErrorCode code :
         {ErrorCode::FileNotFound, ErrorCode::ReadFailed, ErrorCode::WriteFailed,
          ErrorCode::InvalidArchive, ErrorCode::InvalidJson, ErrorCode::InvalidFormat,
          ErrorCode::UnsupportedVersion, ErrorCode::InvalidCatalog, ErrorCode::UnknownBoard, ErrorCode::ProcessFailed,
          ErrorCode::PortFailed, ErrorCode::PortBusy, ErrorCode::BoardNotResponding, ErrorCode::NetworkFailed,
          ErrorCode::ToolCannotRun,
          ErrorCode::WrongBoardPassword, ErrorCode::BluetoothFailed, ErrorCode::BluetoothOff,
          ErrorCode::BluetoothToolMissing, ErrorCode::BluetoothUnsupported, ErrorCode::AddressNotFound,
          ErrorCode::ConnectionLost, ErrorCode::LibraryTooNew}) {
        EXPECT_NE(emboite::errorMessageKey(code), "error.unknown");
        for (const Language language : emboite::kLanguages) {
            EXPECT_TRUE(emboite::defaultTranslator().has(emboite::errorMessageKey(code), language))
                << emboite::errorMessageKey(code);
        }
    }
}

TEST(DefaultTranslator, GivesTheNetworkAdviceInTheUsersLanguage) {
    // The advice used to be English text in the error details ("install the bluez package", #210).
    using emboite::ErrorCode;
    const std::string french = emboite::tr(emboite::errorMessageKey(ErrorCode::BluetoothToolMissing), Language::French);
    const std::string english = emboite::tr(emboite::errorMessageKey(ErrorCode::BluetoothToolMissing), Language::English);
    EXPECT_NE(french.find("bluez"), std::string::npos);
    EXPECT_NE(english.find("bluez"), std::string::npos);
    EXPECT_NE(french.find("Installe"), std::string::npos);
    EXPECT_NE(english.find("Install"), std::string::npos);
    // Bluetooth failures no longer speak of Wi-Fi.
    const std::string bluetooth = emboite::tr(emboite::errorMessageKey(ErrorCode::BluetoothFailed), Language::English);
    EXPECT_EQ(bluetooth.find("Wi-Fi"), std::string::npos);
}

#ifdef _WIN32
/// HKEY_LOCAL_MACHINE redirected to an empty key of the current user: the real one is never read or written.
class InstallerLanguage : public ::testing::Test {
protected:
    static constexpr const wchar_t* kSandbox = L"Software\\EmboiteTests\\InstallerLanguage";

    void SetUp() override {
        RegDeleteTreeW(HKEY_CURRENT_USER, kSandbox);
        ASSERT_EQ(RegCreateKeyExW(HKEY_CURRENT_USER, kSandbox, 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &sandbox_, nullptr),
                  ERROR_SUCCESS);
        ASSERT_EQ(RegOverridePredefKey(HKEY_LOCAL_MACHINE, sandbox_), ERROR_SUCCESS);
    }
    void TearDown() override {
        RegOverridePredefKey(HKEY_LOCAL_MACHINE, nullptr);
        RegCloseKey(sandbox_);
        RegDeleteTreeW(HKEY_CURRENT_USER, kSandbox);
    }
    static void write(const wchar_t* code) {
        const auto bytes = static_cast<DWORD>((wcslen(code) + 1) * sizeof(wchar_t));
        ASSERT_EQ(RegSetKeyValueW(HKEY_LOCAL_MACHINE, L"Software\\Emboite", L"Language", REG_SZ, code, bytes), ERROR_SUCCESS);
    }

private:
    HKEY sandbox_ = nullptr;
};

TEST_F(InstallerLanguage, IsTheOneTheInstallerWrote) {
    write(L"en");
    EXPECT_EQ(emboite::installerLanguage(), Language::English);
    write(L"fr");
    EXPECT_EQ(emboite::installerLanguage(), Language::French);
}

TEST_F(InstallerLanguage, IsUnknownWithoutAnInstallerOrWithAStrangeValue) {
    EXPECT_FALSE(emboite::installerLanguage().has_value());
    write(L"de");
    EXPECT_FALSE(emboite::installerLanguage().has_value());
    write(L"");
    EXPECT_FALSE(emboite::installerLanguage().has_value());
}
#endif

} // namespace
