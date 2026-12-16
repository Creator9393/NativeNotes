#include "AppState.h"
#include "ThemePalette.h"
#include "TextUtil.h"
#include "SettingsSession.h"
#include "FontCatalog.h"
#include "WebSearch.h"
#include "ImageAttachments.h"
#include "CorruptStateBackup.h"
#include "SettingsPersistenceInternal.h"
#include "UiLanguage.h"
#include "UpdateCheck.h"
#include <fstream>
#include <cstdint>
#include <sstream>
#include <utility>

static std::wstring missingSavedFont;

namespace {
DisplayLanguage loadDisplayLanguagePreference() {
    if(sessionPath.empty()) return DisplayLanguage::System;
    std::ifstream in(sessionPath.parent_path()/L"display-language.txt",std::ios::binary);
    if(!in) return DisplayLanguage::System;
    char data[16]{};
    in.read(data,sizeof(data));
    if(in.bad() || in.gcount()>=static_cast<std::streamsize>(sizeof(data))) return DisplayLanguage::System;
    std::string value(data,static_cast<size_t>(in.gcount()));
    if(value=="ko") return DisplayLanguage::Korean;
    if(value=="en") return DisplayLanguage::English;
    return DisplayLanguage::System;
}
void resetEditorSettings() {
    alwaysNewWindow=false;
    dark=false; hasSavedPlacement=false; savedPlacement={};
    editorFontSize=14; editorFontName="Consolas"; editorWrap=true;
    showWhitespace=false; showLineEnds=false; alwaysOnTop=false;
    editorTabWidth=4; editorUseSpaces=false;
    hiddenItemsMode.store(HiddenItemsMode::FollowExplorer); defaultSaveFolder.clear();
    vaultPanelWidth=backlinkPanelWidth=0;
    themePreset=ThemePreset::Default;
    rightPanelOpen=false; rightPanelTab=RightPanelTab::Backlinks; localGraphDepth=1;
    missingSavedFont.clear();
}
bool parseEditorSettings(const std::string& contents) {
    std::istringstream in(contents);
    std::vector<std::string> lines;
    for(std::string line;std::getline(in,line);) {
        if(!line.empty() && line.back()=='\r') line.pop_back();
        lines.push_back(std::move(line));
        if(lines.size()>12) return false;
    }
    if(lines.empty() || (lines[0]!="0" && lines[0]!="1")) return false;
    dark=lines[0]=="1"; size_t row=1;
    auto group=[&](auto&... values) {
        if(row>=lines.size()) return false;
        std::istringstream fields(lines[row]);
        if(!(fields>>...>>values)) return false;
        fields>>std::ws;
        if(!fields.eof()) return false;
        ++row; return true;
    };
    auto done=[&]{return row==lines.size();};
    auto boolean=[](int v){return v==0 || v==1;};
    // Old formats may end at any complete field group; an incomplete or
    // malformed group is corruption, not a partially applied preference.
    if(done()) return true;
    RECT rect{}; int maximized=0;
    if(group(rect.left,rect.top,rect.right,rect.bottom,maximized)) {
        if(!boolean(maximized)) return false;
        const auto width=static_cast<int64_t>(rect.right)-rect.left,height=static_cast<int64_t>(rect.bottom)-rect.top;
        if (width>=480 && height>=360 && width<=10000 && height<=10000 &&
            MonitorFromRect(&rect,MONITOR_DEFAULTTONULL)) {
            savedPlacement.length=sizeof(savedPlacement);
            savedPlacement.showCmd=maximized?SW_SHOWMAXIMIZED:SW_SHOWNORMAL;
            savedPlacement.rcNormalPosition=rect;
            hasSavedPlacement=true;
        }
    }
    // Prior writers without an HWND sometimes omitted only the placement row.
    if(done()) return true;
    if(!group(editorFontSize) || editorFontSize<8 || editorFontSize>32) return false;
    if(done()) return true;
    int wrap=1,white=0,eol=0,onTop=0;
    if(!group(wrap,white,eol,onTop) || !boolean(wrap) || !boolean(white) || !boolean(eol) || !boolean(onTop)) return false;
    editorWrap=wrap!=0; showWhitespace=white!=0; showLineEnds=eol!=0; alwaysOnTop=onTop!=0;
    if(done()) return true;
    int spaces=0;
    if(!group(editorTabWidth,spaces) || (editorTabWidth!=2 && editorTabWidth!=4 && editorTabWidth!=8) || !boolean(spaces)) return false;
    editorUseSpaces=spaces!=0;
    if(done()) return true;
    editorFontName=lines[row++];
    if(editorFontName.empty() || editorFontName.size()>128 || !validStateUtf8(editorFontName)) return false;
    if(done()) return true;
    int hidden=0;
    if(!group(hidden) || hidden<0 || hidden>2) return false;
    hiddenItemsMode.store(static_cast<HiddenItemsMode>(hidden));
    if(done()) return true;
    const auto& folder=lines[row++];
    if(!validStateUtf8(folder)) return false;
    defaultSaveFolder=wideUtf8(folder);
    if(defaultSaveFolder.size()>32767) return false;
    if(done()) return true;
    if(!group(vaultPanelWidth,backlinkPanelWidth) || vaultPanelWidth<0 || vaultPanelWidth>640 ||
       backlinkPanelWidth<0 || backlinkPanelWidth>640) return false;
    if(done()) return true;
    int preset=0;
    if(!group(preset) || preset<0 || preset>=themePresetCount) return false;
    themePreset=static_cast<ThemePreset>(preset);
    if(done()) return true;
    int panel=0,tab=0;
    if(!group(panel,tab,localGraphDepth) || !boolean(panel) || tab<0 || tab>2 || localGraphDepth<1 || localGraphDepth>2) return false;
    rightPanelOpen=panel!=0; rightPanelTab=static_cast<RightPanelTab>(tab);
    if(done()) return true;
    int separate=0;
    if(!group(separate) || !boolean(separate)) return false;
    alwaysNewWindow=separate!=0;
    return done();
}
}
bool saveDisplayLanguagePreference(DisplayLanguage choice) {
    if(sessionPath.empty()) return false;
    const char* value=nullptr;
    switch(choice) {
        case DisplayLanguage::System: value="system"; break;
        case DisplayLanguage::Korean: value="ko"; break;
        case DisplayLanguage::English: value="en"; break;
    }
    if(!value) return false;
    auto target=sessionPath.parent_path()/L"display-language.txt",temp=target;
    temp+=L".tmp";
    {
        std::ofstream out(temp,std::ios::binary|std::ios::trunc);
        if(!out) return false;
        out<<value;
        out.flush(); if(!out) return false;
        out.close(); if(!out) return false;
    }
    if(!MoveFileExW(temp.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temp.c_str());
        return false;
    }
    displayLanguagePreference=choice;
    return true;
}
void loadSettings() {
    loadUpdatePreferences();
    displayLanguagePreference=loadDisplayLanguagePreference();
    setActiveDisplayLanguage(displayLanguagePreference);
    loadImageViewerSetting();
    if(sessionPath.empty()) return;
    resetEditorSettings();
    loadWebSearchSites(); loadLastSaveFolder();
    const auto target=sessionPath.parent_path()/L"settings.txt";
    std::ifstream in(target,std::ios::binary);
    if(in) {
        constexpr size_t maximum=256*1024;
        std::string contents(maximum,'\0');
        in.read(contents.data(),contents.size());
        contents.resize(static_cast<size_t>(in.gcount()));
        const bool good=contents.size()<maximum && !in.bad() && parseEditorSettings(contents);
        in.close();
        if(!good) { resetEditorSettings(); backupCorruptState(target); }
    }
    auto installed=installedFonts();
    auto resolved=installedFontFace(installed,wideUtf8(editorFontName));
    if(resolved.empty()) {
        missingSavedFont=wideUtf8(editorFontName);
        editorFontName="Consolas";
    } else editorFontName=utf8(resolved);
}
std::wstring takeMissingFontNotice() {
    auto name=std::move(missingSavedFont);
    missingSavedFont.clear();
    return name;
}
void loadWebSearchSites() {
    if(sessionPath.empty()) return;
    webSearchSites=defaultWebSearchSites();
    auto target=sessionPath.parent_path()/L"web-search-sites.bin";
    std::ifstream in(target,std::ios::binary);
    if(!in) return;
    auto invalid=[&]{in.close(); backupCorruptState(target);};
    uint32_t count=0;
    in.read(reinterpret_cast<char*>(&count),sizeof(count));
    if(!in || count>100) { invalid(); return; }
    std::vector<WebSearchSite> loaded;
    for(uint32_t i=0;i<count;++i) {
        WebSearchSite site;
        for(auto* value:{&site.name,&site.url}) {
            uint32_t length=0;
            in.read(reinterpret_cast<char*>(&length),sizeof(length));
            if(!in || length>2048) { invalid(); return; }
            value->resize(length);
            in.read(reinterpret_cast<char*>(value->data()),length*sizeof(wchar_t));
            if(!in || value->find(L'\0')!=std::wstring::npos) { invalid(); return; }
        }
        if(!validWebSearchSite(site)) { invalid(); return; }
        loaded.push_back(std::move(site));
    }
    if(in.peek()!=std::char_traits<char>::eof()) { invalid(); return; }
    webSearchSites=std::move(loaded);
}
void saveWebSearchSites() {
    if(sessionPath.empty()) return;
    auto target=sessionPath.parent_path()/L"web-search-sites.bin",temp=target;
    temp+=L".tmp";
    std::ofstream out(temp,std::ios::binary|std::ios::trunc);
    if(!out) return;
    uint32_t count=static_cast<uint32_t>(webSearchSites.size());
    out.write(reinterpret_cast<const char*>(&count),sizeof(count));
    for(const auto& site:webSearchSites) for(const auto* value:{&site.name,&site.url}) {
        uint32_t length=static_cast<uint32_t>(value->size());
        out.write(reinterpret_cast<const char*>(&length),sizeof(length));
        out.write(reinterpret_cast<const char*>(value->data()),length*sizeof(wchar_t));
    }
    out.flush(); if(!out) return; out.close();
    MoveFileExW(temp.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
}

void saveSettings() {
    if (sessionPath.empty()) return;
    auto target=sessionPath.parent_path()/L"settings.txt";
    auto temp=target; temp+=L".tmp";
    {
        std::ofstream out(temp,std::ios::binary|std::ios::trunc);
        if (!out) return;
        out.put(dark?'1':'0');
        WINDOWPLACEMENT placement{}; placement.length=sizeof(placement);
        if (mainWindow && GetWindowPlacement(mainWindow,&placement)) {
            auto& r=placement.rcNormalPosition;
            out << '\n' << r.left << ' ' << r.top << ' ' << r.right << ' ' << r.bottom << ' ' << (IsZoomed(mainWindow)?1:0);
        } else out << "\n0 0 0 0 0";
        out << '\n' << editorFontSize;
        out << '\n' << (editorWrap?1:0) << ' ' << (showWhitespace?1:0) << ' '
            << (showLineEnds?1:0) << ' ' << (alwaysOnTop?1:0);
        out << '\n' << editorTabWidth << ' ' << (editorUseSpaces?1:0) << '\n' << editorFontName;
        out << '\n' << static_cast<int>(hiddenItemsMode.load()) << '\n' << utf8(defaultSaveFolder) << '\n' << vaultPanelWidth << ' ' << backlinkPanelWidth;
        out << '\n' << static_cast<int>(themePreset);
        out << '\n' << (rightPanelOpen?1:0) << ' ' << static_cast<int>(rightPanelTab) << ' ' << localGraphDepth << '\n' << (alwaysNewWindow?1:0);
        out.flush();
        if (!out) return;
    }
    MoveFileExW(temp.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
}
