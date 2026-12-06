#include "UiLanguage.h"
#include "../resources/DocumentUiStrings.h"
#include <windows.h>
#include "TextUtil.h"

std::wstring detectLineEnding(const std::string& text) {
    size_t crlf=0, lf=0, cr=0;
    for(size_t i=0;i<text.size();++i) {
        if(text[i]=='\r') {
            if(i+1<text.size() && text[i+1]=='\n') { ++crlf; ++i; }
            else ++cr;
        } else if(text[i]=='\n') ++lf;
    }
    int kinds=(crlf>0)+(lf>0)+(cr>0);
    if(kinds>1) return tr(IDS_DOC_LINE_ENDING_MIXED);
    if(lf) return L"LF";
    if(cr) return L"CR";
    return L"CRLF";
}
std::wstring groupedNumber(size_t number) {
    auto text=std::to_wstring(number);
    for(int i=static_cast<int>(text.size())-3;i>0;i-=3) text.insert(static_cast<size_t>(i),L",");
    return text;
}
std::string utf8(const std::wstring& value) {
    if (value.empty()) return {};
    int size=WideCharToMultiByte(CP_UTF8,0,value.data(),static_cast<int>(value.size()),nullptr,0,nullptr,nullptr);
    std::string result(size,'\0');
    WideCharToMultiByte(CP_UTF8,0,value.data(),static_cast<int>(value.size()),result.data(),size,nullptr,nullptr);
    return result;
}
std::wstring wideUtf8(const std::string& value) {
    if(value.empty()) return {};
    int count=MultiByteToWideChar(CP_UTF8,0,value.data(),static_cast<int>(value.size()),nullptr,0);
    std::wstring result(count,L'\0');
    if(count) MultiByteToWideChar(CP_UTF8,0,value.data(),static_cast<int>(value.size()),result.data(),count);
    return result;
}
