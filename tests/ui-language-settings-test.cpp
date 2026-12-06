#include "AppState.h"
#include "UiLanguage.h"
#include "SettingsSession.h"
#include "../resources/WikiStrings.h"
#include "../resources/SettingsUiStrings.h"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace fs=std::filesystem;
namespace {
std::string readFile(const fs::path& path) {
    std::ifstream in(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(in),{}};
}
struct Cleanup {
    fs::path folder;
    ~Cleanup() { std::error_code error; fs::remove_all(folder,error); }
};
}

int main() {
    using Language=DisplayLanguage;
    constexpr auto korean=MAKELANGID(LANG_KOREAN,SUBLANG_DEFAULT);
    constexpr auto english=MAKELANGID(LANG_ENGLISH,SUBLANG_ENGLISH_US);
    constexpr auto japanese=MAKELANGID(LANG_JAPANESE,SUBLANG_DEFAULT);
    if(resolveDisplayLanguage(Language::System,korean)!=Language::Korean ||
       resolveDisplayLanguage(Language::System,english)!=Language::English ||
       resolveDisplayLanguage(Language::System,japanese)!=Language::English ||
       resolveDisplayLanguage(Language::Korean,japanese)!=Language::Korean ||
       resolveDisplayLanguage(Language::English,korean)!=Language::English) return 1;

    setActiveDisplayLanguage(Language::Korean);
    auto koreanPointer=tr(IDS_BACKLINKS);
    if(std::wstring_view(koreanPointer)!=L"백링크") return 2;
    setActiveDisplayLanguage(Language::English);
    if(uiText(IDS_BACKLINKS)!=L"Backlinks" || std::wstring_view(koreanPointer)!=L"백링크" ||
       uiTextForLanguage(IDS_BACKLINKS,Language::Korean)!=L"백링크") return 3;
    if(chooseUiTranslation(Language::Korean,L"",L"English only")!=L"English only" ||
       chooseUiTranslation(Language::English,L"한국어 원문",L"")!=L"한국어 원문" ||
       chooseUiTranslation(Language::Korean,L"한국어 원문",L"English")!=L"한국어 원문" ||
       chooseUiTranslation(Language::English,L"한국어 원문",L"English")!=L"English" ||
       !chooseUiTranslation(Language::English,L"",L"").empty() || !uiText(0xffff).empty()) return 4;
    if(uiFormat(IDS_SETTINGS_FONT_MISSING,{L"Fixture {0}"})!=
       L"Could not find the saved font ‘Fixture {0}’. Switched to Consolas." ||
       uiFormat(IDS_SETTINGS_SEARCH_URL,{L"unused"})!=L"Search URL ({q} = search term)" ||
       uiText(IDS_SETTINGS_LANGUAGE_KOREAN)!=L"Korean") return 5;
    setActiveDisplayLanguage(Language::Korean);
    if(uiFormat(IDS_SETTINGS_FONT_MISSING,{L"Fixture {0}"})!=
       L"저장된 글꼴 ‘Fixture {0}’을 찾을 수 없어 Consolas로 바꿨습니다." ||
       uiFormat(IDS_SETTINGS_SEARCH_URL,{L"unused"})!=L"검색 주소 ({q} = 검색어)" ||
       uiText(IDS_SETTINGS_LANGUAGE_KOREAN)!=L"한국어") return 15;

    const auto base=fs::temp_directory_path()/(L"NativeNotes-ui-language-"+std::to_wstring(GetCurrentProcessId())+L"-"+
                                            std::to_wstring(GetTickCount64()));
    if(!fs::create_directory(base)) return 6;
    Cleanup cleanup{base};
    sessionPath=base/L"session.bin";
    auto original=base/L"settings.txt",language=base/L"display-language.txt";
    const std::string legacy="1\n0 0 1000 700 0\n18\n0 1 0 0\n2 1\nConsolas\n2\n\n240 280\n0\n1 2 2";
    std::ofstream(original,std::ios::binary)<<legacy;
    loadSettings();
    const auto defaults=resolveDisplayLanguage(Language::System,GetUserDefaultUILanguage());
    auto settingsPreserved=[&] { return dark && editorFontSize==18 && !editorWrap && showWhitespace &&
        editorTabWidth==2 && editorUseSpaces && localGraphDepth==2 && rightPanelOpen &&
        rightPanelTab==RightPanelTab::Graph && readFile(original)==legacy; };
    if(displayLanguagePreference!=Language::System || activeDisplayLanguage()!=defaults ||
       !settingsPreserved() || fs::exists(language)) return 7;
    if(!saveDisplayLanguagePreference(Language::Korean) || readFile(language)!="ko" ||
       activeDisplayLanguage()!=defaults || !settingsPreserved()) return 8;
    loadSettings();
    if(displayLanguagePreference!=Language::Korean || activeDisplayLanguage()!=Language::Korean ||
       uiText(IDS_BACKLINKS)!=L"백링크" || !settingsPreserved()) return 9;
    if(!saveDisplayLanguagePreference(Language::English) || activeDisplayLanguage()!=Language::Korean ||
       readFile(language)!="en" || !settingsPreserved()) return 10;
    loadSettings();
    if(displayLanguagePreference!=Language::English || activeDisplayLanguage()!=Language::English ||
       uiText(IDS_BACKLINKS)!=L"Backlinks" || !settingsPreserved()) return 11;
    if(!saveDisplayLanguagePreference(Language::System) || readFile(language)!="system") return 12;
    loadSettings();
    if(displayLanguagePreference!=Language::System || activeDisplayLanguage()!=defaults ||
       !settingsPreserved()) return 13;
    std::ofstream(language,std::ios::binary|std::ios::trunc)<<"invalid-preference";
    loadSettings();
    if(displayLanguagePreference!=Language::System || activeDisplayLanguage()!=defaults ||
       !settingsPreserved() || readFile(language)!="invalid-preference") return 14;
    std::puts("Display language default, explicit resources, fallback, stable strings, format tokens and isolated restart persistence passed.");
    return 0;
}
