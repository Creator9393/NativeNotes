#include "UiLanguage.h"
#include "../resources/DocumentUiStrings.h"
#include "FontCatalog.h"
#include <windows.h>
#include <algorithm>
#include <cwchar>

namespace {
UINT fontAlias(const std::wstring& face) {
    if(_wcsicmp(face.c_str(),L"Malgun Gothic")==0) return IDS_DOC_FONT_MALGUN_GOTHIC;
    if(_wcsicmp(face.c_str(),L"Batang")==0) return IDS_DOC_FONT_BATANG;
    if(_wcsicmp(face.c_str(),L"Dotum")==0) return IDS_DOC_FONT_DOTUM;
    if(_wcsicmp(face.c_str(),L"Gulim")==0) return IDS_DOC_FONT_GULIM;
    if(_wcsicmp(face.c_str(),L"Gungsuh")==0) return IDS_DOC_FONT_GUNGSUH;
    return 0;
}
std::wstring displayName(const std::wstring& face) {
    const auto alias=fontAlias(face);
    return alias?uiText(alias):face;
}
bool matchesKoreanFontAlias(const std::wstring& face,const std::wstring& name) {
    const auto alias=fontAlias(face);
    return alias && _wcsicmp(uiTextForLanguage(alias,DisplayLanguage::Korean).c_str(),name.c_str())==0;
}

int CALLBACK collectFont(const LOGFONTW* font,const TEXTMETRICW*,DWORD,LPARAM context) {
    auto& fonts=*reinterpret_cast<std::vector<InstalledFont>*>(context);
    std::wstring face=font->lfFaceName;
    if(face.empty() || face.front()==L'@') return 1;
    if(std::none_of(fonts.begin(),fonts.end(),[&](const auto& item){return _wcsicmp(item.face.c_str(),face.c_str())==0;}))
        fonts.push_back({displayName(face),std::move(face)});
    return 1;
}

bool alphabetical(const InstalledFont& left,const InstalledFont& right) {
    int order=CompareStringEx(L"ko-KR",NORM_IGNORECASE,left.name.c_str(),-1,right.name.c_str(),-1,nullptr,nullptr,0);
    return order==CSTR_LESS_THAN || (order==CSTR_EQUAL && _wcsicmp(left.face.c_str(),right.face.c_str())<0);
}
}

std::vector<InstalledFont> installedFonts() {
    std::vector<InstalledFont> fonts;
    HDC dc=GetDC(nullptr);
    if(dc) {
        LOGFONTW request{}; request.lfCharSet=DEFAULT_CHARSET;
        EnumFontFamiliesExW(dc,&request,reinterpret_cast<FONTENUMPROCW>(collectFont),reinterpret_cast<LPARAM>(&fonts),0);
        ReleaseDC(nullptr,dc);
    }
    std::sort(fonts.begin(),fonts.end(),alphabetical);
    return fonts;
}

std::vector<InstalledFont> preferredFixedFonts(const std::vector<InstalledFont>& fonts) {
    std::vector<InstalledFont> fixed;
    for(const wchar_t* wanted:{L"Consolas",L"D2Coding",L"Cascadia Code",L"Cascadia Mono",L"Courier New",L"Lucida Console"}) {
        auto found=std::find_if(fonts.begin(),fonts.end(),[&](const auto& item){return _wcsicmp(item.face.c_str(),wanted)==0;});
        if(found!=fonts.end()) fixed.push_back(*found);
    }
    return fixed;
}

std::wstring installedFontFace(const std::vector<InstalledFont>& fonts,const std::wstring& name) {
    auto localized=displayName(name);
    auto found=std::find_if(fonts.begin(),fonts.end(),[&](const auto& item){
        return _wcsicmp(item.face.c_str(),name.c_str())==0 || _wcsicmp(item.name.c_str(),name.c_str())==0 ||
               _wcsicmp(item.name.c_str(),localized.c_str())==0 || matchesKoreanFontAlias(item.face,name);
    });
    return found==fonts.end()?std::wstring{}:found->face;
}
