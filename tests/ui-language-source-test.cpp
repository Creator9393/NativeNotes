#include "UiLanguage.h"
#include "TextUtil.h"
#include "BacklinkPanel.h"
#include "Toolbar.h"
#include "AppState.h"
#include <filesystem>
#include <fstream>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <cstdio>
#include <utility>
#include <vector>

namespace {
namespace fs=std::filesystem;
bool hasHangul(const std::wstring& text) {
    for(const auto c:text) if((c>=0xAC00 && c<=0xD7A3)||(c>=0x1100 && c<=0x11FF)||
                             (c>=0x3130 && c<=0x318F)||(c>=0xA960 && c<=0xA97F)||
                             (c>=0xD7B0 && c<=0xD7FF)) return true;
    return false;
}
bool sourceHasLocalizedText(const fs::path& path) {
    std::ifstream input(path,std::ios::binary);
    const std::regex literal(R"re((?:u8|u|U|L)?"(?:\\.|[^"\\])*")re");
    unsigned lineNumber=0;
    for(std::string line;std::getline(input,line);) {
        ++lineNumber;
        for(std::sregex_iterator it(line.begin(),line.end(),literal),end;it!=end;++it) {
            if(!hasHangul(wideUtf8(it->str()))) continue;
            std::printf("Embedded Korean literal: %ls:%u\n",path.filename().c_str(),lineNumber);
            return true;
        }
    }
    return false;
}
bool notProductKey(const std::string& name) { return name.rfind("IDS_TEST_",0)==0; }

struct CatalogRow {
    int languages{};
    std::wstring korean,english;
};
bool decodeResourceRow(const std::string& value,std::wstring& decoded) {
    decoded.clear();
    const auto wide=wideUtf8(value);
    for(size_t i=0;i<wide.size();++i) {
        if(wide[i]==L'\\') {
            if(++i==wide.size()) return false;
            switch(wide[i]) {
            case L't': decoded+=L'\t'; break;
            case L'r': decoded+=L'\r'; break;
            case L'n': decoded+=L'\n'; break;
            case L'\\': decoded+=L'\\'; break;
            case L'"': decoded+=L'"'; break;
            default: return false;
            }
        } else if(wide[i]==L'"') {
            if(i+1==wide.size() || wide[i+1]!=L'"') return false;
            decoded+=L'"'; ++i;
        } else decoded+=wide[i];
    }
    return !decoded.empty();
}
struct ExactLanguage {
    LANGID wanted;
    bool found{};
};
BOOL CALLBACK checkEmbeddedLanguage(HMODULE,LPCWSTR,LPCWSTR,WORD language,LONG_PTR data) {
    auto& state=*reinterpret_cast<ExactLanguage*>(data);
    if(language==state.wanted) { state.found=true; return FALSE; }
    return TRUE;
}
std::wstring exactEmbeddedText(HMODULE module,UINT id,LANGID language) {
    if(id>0xffff) return {};
    const auto type=MAKEINTRESOURCEW(6); // RT_STRING
    const auto block=MAKEINTRESOURCEW((id>>4)+1);
    ExactLanguage state{language};
    // Verify the exact language before FindResourceExW, which can fall back.
    EnumResourceLanguagesW(module,type,block,checkEmbeddedLanguage,reinterpret_cast<LONG_PTR>(&state));
    if(!state.found) return {};
    const auto resource=FindResourceExW(module,type,block,language);
    if(!resource) return {};
    const auto size=SizeofResource(module,resource);
    if(size%sizeof(WORD)!=0) return {};
    auto bytes=static_cast<const WORD*>(LockResource(LoadResource(module,resource)));
    if(!bytes) return {};
    const auto end=bytes+size/sizeof(WORD);
    for(UINT slot=0;slot<16 && bytes<end;++slot) {
        const auto count=*bytes++;
        if(count>end-bytes) return {};
        if(slot==(id&15)) return std::wstring(reinterpret_cast<const wchar_t*>(bytes),count);
        bytes+=count;
    }
    return {};
}
std::vector<std::wstring> matchedTokens(const std::wstring& value,const std::wregex& pattern) {
    std::vector<std::wstring> tokens;
    for(std::wsregex_iterator it(value.begin(),value.end(),pattern),end;it!=end;++it)
        tokens.push_back(it->str());
    return tokens;
}
bool placeholdersMatch(const std::wstring& ko,const std::wstring& en) {
    // Braces can be reordered for natural sentences, but each numeric token,
    // query variable and regex quantifier must appear just as often.
    static const std::wregex braces(LR"(\{(?:[0-9]+(?:,[0-9]*)?|q)\})");
    auto koBraces=matchedTokens(ko,braces),enBraces=matchedTokens(en,braces);
    const std::multiset<std::wstring> koTokens(koBraces.begin(),koBraces.end());
    const std::multiset<std::wstring> enTokens(enBraces.begin(),enBraces.end());
    if(koTokens!=enTokens) return false;
    // A percent character in "{3}% (DPI)" is ordinary punctuation, not a
    // format conversion. Match complete printf specifiers and %% escapes.
    static const std::wregex printfSpec(
        LR"(%(?:%|(?:[0-9]+\$)?[-+#0]*(?:[0-9]+|\*)?(?:\.(?:[0-9]+|\*))?(?:hh|ll|I32|I64|[hljztLwI])?[diuoxXfFeEgGaAcCsSpn](?![A-Za-z0-9_])))");
    // Unlike numbered braces, variadic printf argument types are ordered.
    return matchedTokens(ko,printfSpec)==matchedTokens(en,printfSpec);
}
std::vector<std::wstring> shortcutSuffixes(const std::wstring& value) {
    std::vector<std::wstring> result;
    for(size_t tab=value.find(L'\t');tab!=std::wstring::npos;) {
        const auto next=value.find(L'\t',tab+1);
        result.push_back(value.substr(tab+1,next==std::wstring::npos?next:next-tab-1));
        tab=next;
    }
    return result;
}
std::multiset<std::wstring> parenthesizedShortcuts(const std::wstring& value) {
    static const std::wregex group(LR"(\(((?:(?:Ctrl|Alt|Shift|Win)\+)+[^()]+|F(?:[1-9]|1[0-9]|2[0-4])|Delete|Tab)\))");
    std::multiset<std::wstring> result;
    for(std::wsregex_iterator it(value.begin(),value.end(),group),end;it!=end;++it) {
        auto shortcut=(*it)[1].str();
        // Mouse action names are localized; physical modifier keys are not.
        const std::wstring click=L"클릭";
        if(shortcut.size()>=click.size() && shortcut.compare(shortcut.size()-click.size(),click.size(),click)==0)
            shortcut.replace(shortcut.size()-click.size(),click.size(),L"click");
        result.insert(std::move(shortcut));
    }
    return result;
}
std::vector<wchar_t> mnemonicKeys(const std::wstring& value) {
    std::vector<wchar_t> result;
    for(size_t i=0;i+1<value.size();++i) {
        if(value[i]==L'\t') break;
        if(value[i]!=L'&') continue;
        if(value[i+1]==L'&') { ++i; continue; } // Escaped ampersand.
        auto key=value[i+1];
        if(key>=L'a' && key<=L'z') key=key-L'a'+L'A';
        if((key>=L'A' && key<=L'Z') || (key>=L'0' && key<=L'9')) result.push_back(key);
    }
    return result;
}
bool shortcutAndMnemonicMatch(const std::string& name,const std::wstring& ko,const std::wstring& en) {
    const auto koSuffixes=shortcutSuffixes(ko),enSuffixes=shortcutSuffixes(en);
    if(koSuffixes!=enSuffixes || parenthesizedShortcuts(ko)!=parenthesizedShortcuts(en)) return false;
    // Only actual menu labels interpret ampersands as accelerator markers.
    const bool topLevel=name.rfind("IDS_MUI_TOP_",0)==0;
    if(topLevel || !koSuffixes.empty() || !enSuffixes.empty() || ko.find(L"(&")!=std::wstring::npos) {
        const auto koKeys=mnemonicKeys(ko),enKeys=mnemonicKeys(en);
        if(koKeys!=enKeys || (topLevel && koKeys.size()!=1)) return false;
    }
    return true;
}
bool validatorSelfTest() {
    return placeholdersMatch(L"{0}, {1}, {0}; {q}; [0-9]{2}; %zu/%s; 50% off",
                             L"{1}, {0}, {0}; {q}; [0-9]{2}; %zu/%s; 70% safe") &&
           !placeholdersMatch(L"{0}, {0}; %zu",L"{0}; %zu") &&
           !placeholdersMatch(L"%zu/%s",L"%s/%zu") &&
           !placeholdersMatch(L"{q}; [0-9]{2}",L"{query}; [0-9]{3}") &&
           shortcutAndMnemonicMatch("IDS_MUI_TOP_FILE",L"파일(&F)",L"&File") &&
           !shortcutAndMnemonicMatch("IDS_MUI_TOP_FILE",L"파일(&F)",L"F&ile") &&
           !shortcutAndMnemonicMatch("IDS_MENU",L"찾기\tF3",L"Find\tF4") &&
           !shortcutAndMnemonicMatch("IDS_TIP",L"검색 (Ctrl+F)",L"Search (Ctrl+G)") &&
           shortcutAndMnemonicMatch("IDS_HELP",L"Ctrl 키 (Ctrl+클릭)",L"Ctrl key (Ctrl+click)") &&
           shortcutAndMnemonicMatch("IDS_PROSE",L"파일 및 폴더",L"Files & folders");
}
struct DataFile {
    HMODULE handle{};
    ~DataFile() { if(handle) FreeLibrary(handle); }
};
bool checkRightPanelLanguage(DisplayLanguage language,const wchar_t* first,const wchar_t* outline,
                             const wchar_t* graph,const wchar_t* tip) {
    setActiveDisplayLanguage(language);
    rightPanelOpen=false;
    if(std::wstring_view(toolbarButtonTip(16))!=tip) return false;
    HMENU menu=CreatePopupMenu();
    if(!menu) return false;
    appendRightPanelMenu(menu);
    const wchar_t* labels[]{first,outline,graph};
    bool passed=GetMenuItemCount(menu)==3;
    for(UINT i=0;i<3;++i) {
        wchar_t actual[128]{};
        GetMenuStringW(menu,i,actual,128,MF_BYPOSITION);
        auto expected=std::wstring(labels[i])+L"\tCtrl+Alt+"+
            static_cast<wchar_t>(rightPanelShortcuts[i].key);
        passed=passed && expected==actual && GetMenuItemID(menu,i)==rightPanelShortcuts[i].cmd;
    }
    DestroyMenu(menu);
    return passed;
}
}
int main() {
    if(!validatorSelfTest()) return 11;
    const auto root=fs::current_path().parent_path().parent_path(),src=root/L"src",resources=root/L"resources";
    if(!fs::is_directory(src) || !fs::is_directory(resources)) return 1;
    size_t files=0;
    bool sourceClean=true;
    for(const auto& file:fs::directory_iterator(src)) {
        if(file.path().extension()!=L".cpp" && file.path().extension()!=L".h") continue;
        ++files;
        if(sourceHasLocalizedText(file.path())) sourceClean=false;
    }
    if(!sourceClean || files==0) return 2;

    std::map<std::string,UINT> ids;
    std::map<UINT,std::string> names;
    const std::regex define(R"(^\s*#define\s+(IDS_[A-Za-z0-9_]+)\s+(\d+)\s*$)");
    for(const auto& file:fs::directory_iterator(resources)) {
        if(file.path().extension()!=L".h") continue;
        std::ifstream input(file.path(),std::ios::binary);
        for(std::string line;std::getline(input,line);) {
            if(!line.empty() && line.back()=='\r') line.pop_back();
            std::smatch match;
            if(!std::regex_match(line,match,define)) continue;
            const auto name=match[1].str();
            if(notProductKey(name)) continue;
            const auto id=static_cast<UINT>(std::stoul(match[2].str()));
            if(!ids.emplace(name,id).second || !names.emplace(id,name).second) {
                std::printf("Duplicate resource ID: %s (%u)\n",name.c_str(),id); return 3;
            }
        }
    }
    std::map<std::string,CatalogRow> rows;
    const std::regex lang(R"(^\s*LANGUAGE\s+(\d+)\s*,\s*\d+\s*$)");
    const std::regex row(R"re(^\s*(IDS_[A-Za-z0-9_]+)\s+"(.*)"\s*$)re");
    for(const auto& file:fs::directory_iterator(resources)) {
        if(file.path().extension()!=L".rc") continue;
        std::ifstream input(file.path(),std::ios::binary);
        int language=0;
        for(std::string line;std::getline(input,line);) {
            if(!line.empty() && line.back()=='\r') line.pop_back();
            std::smatch match;
            if(std::regex_match(line,match,lang)) language=std::stoi(match[1].str());
            if(!std::regex_match(line,match,row)) continue;
            const auto name=match[1].str();
            if(notProductKey(name)) continue;
            const int bit=language==18?1:language==9?2:0;
            auto& record=rows[name];
            if(!bit || !ids.count(name) || (record.languages&bit)) {
                std::printf("Invalid/duplicate language row: %s\n",name.c_str()); return 4;
            }
            if(!decodeResourceRow(match[2].str(),bit==1?record.korean:record.english)) {
                std::printf("Invalid resource string: %s\n",name.c_str()); return 4;
            }
            record.languages|=bit;
        }
    }
    if(ids.size()<488) return 5;
    const auto package=fs::current_path()/L"NativeNotes.exe";
    DataFile app{LoadLibraryExW(package.c_str(),nullptr,LOAD_LIBRARY_AS_DATAFILE|LOAD_LIBRARY_AS_IMAGE_RESOURCE)};
    if(!app.handle) {
        std::printf("Could not open packaged NativeNotes.exe resources.\n"); return 12;
    }
    const auto testModule=GetModuleHandleW(nullptr);
    constexpr auto korean=MAKELANGID(LANG_KOREAN,SUBLANG_DEFAULT);
    constexpr auto english=MAKELANGID(LANG_ENGLISH,SUBLANG_ENGLISH_US);
    for(const auto& entry:ids) {
        const auto& record=rows[entry.first];
        const auto ko=exactEmbeddedText(app.handle,entry.second,korean),en=exactEmbeddedText(app.handle,entry.second,english);
        if(record.languages!=3 || ko.empty() || en.empty() ||
           ko!=record.korean || en!=record.english ||
           ko!=exactEmbeddedText(testModule,entry.second,korean) ||
           en!=exactEmbeddedText(testModule,entry.second,english) ||
           ko!=uiTextForLanguage(entry.second,DisplayLanguage::Korean) ||
           en!=uiTextForLanguage(entry.second,DisplayLanguage::English)) {
            std::printf("Missing KO/EN catalog entry: %s\n",entry.first.c_str()); return 6;
        }
        if(hasHangul(en)) {
            std::printf("Korean text in English resource: %s\n",entry.first.c_str()); return 8;
        }
        if(!placeholdersMatch(ko,en)) {
            std::printf("Placeholder mismatch: %s\n",entry.first.c_str()); return 9;
        }
        if(!shortcutAndMnemonicMatch(entry.first,ko,en)) {
            std::printf("Shortcut/mnemonic mismatch: %s\n",entry.first.c_str()); return 10;
        }
    }
    if(!checkRightPanelLanguage(DisplayLanguage::Korean,L"백링크",L"개요",L"그래프",L"오른쪽 패널 열기") ||
       !checkRightPanelLanguage(DisplayLanguage::English,L"Backlinks",L"Outline",L"Graph",L"Show right panel"))
        return 7;
    std::printf("%zu source files scanned; %zu exact embedded KO/EN pairs verified. English Hangul=0; placeholders, shortcuts and mnemonics match.\n",files,ids.size());
    return 0;
}
