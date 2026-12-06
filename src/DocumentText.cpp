#define UNICODE
#define _UNICODE
#include "UiLanguage.h"
#include "../resources/DocumentUiStrings.h"
#include "Documents.h"
#include "Scintilla.h"
#include "TextUtil.h"
#include <algorithm>
#include <filesystem>
#include <cwchar>

LRESULT sci(HWND h, unsigned int msg, WPARAM w, LPARAM l) { return SendMessageW(h, msg, w, l); }

std::wstring editorLineEnding(HWND edit) {
    auto length=static_cast<size_t>(sci(edit,SCI_GETLENGTH));
    std::string text(length+1,'\0');
    sci(edit,SCI_GETTEXT,length+1,reinterpret_cast<LPARAM>(text.data()));
    text.resize(length);
    return detectLineEnding(text);
}

std::wstring firstLineTitle(HWND edit) {
    if (!edit) return L"";
    auto bytes=static_cast<int>(std::min<LRESULT>(sci(edit,SCI_LINELENGTH,0),512));
    if (bytes<=0) return L"";
    auto data=reinterpret_cast<const char*>(sci(edit,SCI_GETRANGEPOINTER,0,bytes));
    if(!data) return L"";
    std::string line(data,static_cast<size_t>(bytes));
    while (!line.empty() && (line.back()=='\0'||line.back()=='\r'||line.back()=='\n')) line.pop_back();
    int count=MultiByteToWideChar(CP_UTF8,0,line.data(),static_cast<int>(line.size()),nullptr,0);
    if (count<=0) return L"";
    std::wstring result(count,L'\0');
    MultiByteToWideChar(CP_UTF8,0,line.data(),static_cast<int>(line.size()),result.data(),count);
    auto start=result.find_first_not_of(L" \t#");
    if(start==std::wstring::npos) return L"";
    auto end=result.find_last_not_of(L" \t");
    result=result.substr(start,end-start+1);
    for(auto& c:result) if(wcschr(L"<>:\"/\\|?*",c)) c=L' ';
    if(result.size()>80) result.resize(80);
    return result;
}

std::wstring documentName(const Document& d) {
    std::wstring name = d.path.empty() ? firstLineTitle(d.edit) : std::filesystem::path(d.path).filename().wstring();
    if(name.empty()) name=tr(IDS_DOC_NEW_NOTE);
    return name;
}

std::wstring title(const Document& d) {
    return documentName(d)+(d.dirty?L" ●":L"");
}

std::string selectedEditorText(HWND edit) {
    auto count=sci(edit,SCI_GETSELTEXT);
    if(count<=0) return {};
    std::string result(static_cast<size_t>(count)+1,'\0');
    sci(edit,SCI_GETSELTEXT,0,reinterpret_cast<LPARAM>(result.data()));
    result.resize(static_cast<size_t>(count));
    return result;
}
