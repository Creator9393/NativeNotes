#define UNICODE
#define _UNICODE
#include "UiLanguage.h"
#include "../resources/DocumentUiStrings.h"
#include "DialogAppearance.h"
#include <windows.h>
#include <commctrl.h>
#include <string>
#include <vector>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <cstdint>
#include <climits>
#include <string_view>
#include <utility>
#include "Scintilla.h"
#include "TextUtil.h"
#include "AppState.h"
#include "SplitView.h"
#include "Ids.h"
#include "SettingsSession.h"
#include "Documents.h"
#include "MarkdownPreview.h"
#include "Encoding.h"
#include "LargeDocument.h"
#include "../resources/FileSafetyStrings.h"
#include "NoteLinks.h"

static bool convertToWide(std::string_view bytes,UINT codepage,DWORD flags,std::wstring& result) {
    if(bytes.empty()) { result.clear(); return true; }
    if(bytes.size()>INT_MAX) return false;
    int count=MultiByteToWideChar(codepage,flags,bytes.data(),static_cast<int>(bytes.size()),nullptr,0);
    if(count<=0) return false;
    result.resize(count);
    return MultiByteToWideChar(codepage,flags,bytes.data(),static_cast<int>(bytes.size()),result.data(),count)==count;
}

static bool convertFromWide(const std::wstring& value,UINT codepage,DWORD flags,std::string& result,bool* substituted=nullptr) {
    if(value.empty()) { result.clear(); return true; }
    if(value.size()>INT_MAX) return false;
    BOOL usedDefault=FALSE;
    BOOL* used=(codepage==CP_UTF8)?nullptr:&usedDefault;
    int count=WideCharToMultiByte(codepage,flags,value.data(),static_cast<int>(value.size()),nullptr,0,nullptr,used);
    if(count<=0 || usedDefault) { if(substituted) *substituted=usedDefault!=FALSE; return false; }
    result.resize(count); usedDefault=FALSE;
    if(WideCharToMultiByte(codepage,flags,value.data(),static_cast<int>(value.size()),result.data(),count,nullptr,used)!=count || usedDefault) {
        if(substituted) *substituted=usedDefault!=FALSE;
        return false;
    }
    return true;
}

static bool validUtf8(std::string_view bytes) {
    return bytes.empty() || (bytes.size()<=INT_MAX &&
        MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes.data(),static_cast<int>(bytes.size()),nullptr,0)>0);
}
static bool containsBinaryControls(std::string_view text) {
    // NUL and other non-whitespace C0 bytes cannot occur in ordinary
    // document text. Interpret UTF-16 first; its byte NULs are normal.
    for(unsigned char c:text) if(c<32 && c!='\t' && c!='\r' && c!='\n' && c!='\f' && c!='\v') return true;
    return false;
}
static bool decodeBytes(std::string_view bytes,TextEncoding encoding,std::string& contents) {
    if(encoding==TextEncoding::Utf8 || encoding==TextEncoding::Utf8Bom) {
        if(!validUtf8(bytes)) return false;
        contents.assign(bytes); return true;
    }
    std::wstring wide;
    if(encoding==TextEncoding::Cp949 || encoding==TextEncoding::ShiftJis) {
        const UINT page=encoding==TextEncoding::Cp949?949:932;
        if(!convertToWide(bytes,page,MB_ERR_INVALID_CHARS,wide)) return false;
        // Reject a valid-looking legacy byte sequence if it cannot be
        // encoded back exactly. An unchanged save must not alter bytes.
        std::string roundtrip;
        if(!convertFromWide(wide,page,WC_NO_BEST_FIT_CHARS,roundtrip) || std::string_view(roundtrip)!=bytes) return false;
    } else {
        if(bytes.size()%2) return false;
        wide.resize(bytes.size()/2);
        for(size_t i=0;i<wide.size();++i) {
            auto a=static_cast<unsigned char>(bytes[2*i]),b=static_cast<unsigned char>(bytes[2*i+1]);
            wide[i]=static_cast<wchar_t>(encoding==TextEncoding::Utf16Le?(a|(b<<8)):((a<<8)|b));
        }
    }
    return convertFromWide(wide,CP_UTF8,WC_ERR_INVALID_CHARS,contents);
}

bool decodeDocumentText(const std::string& input,std::string& contents,TextEncoding& encoding,bool& binary) {
    binary=false; contents.clear();
    std::string_view bytes=input;
    if(bytes.substr(0,3)=="\xef\xbb\xbf") { encoding=TextEncoding::Utf8Bom; bytes.remove_prefix(3); }
    else if(bytes.substr(0,2)=="\xff\xfe") { encoding=TextEncoding::Utf16Le; bytes.remove_prefix(2); }
    else if(bytes.substr(0,2)=="\xfe\xff") { encoding=TextEncoding::Utf16Be; bytes.remove_prefix(2); }
    else {
        if(containsBinaryControls(bytes)) { binary=true; return false; }
        if(validUtf8(bytes)) { encoding=TextEncoding::Utf8; contents.assign(bytes); return true; }
        encoding=TextEncoding::Cp949;
    }
    if(!decodeBytes(bytes,encoding,contents)) { contents.clear(); return false; }
    if(containsBinaryControls(contents)) { binary=true; contents.clear(); return false; }
    return true;
}

bool encodeDocumentText(const std::string& contents,TextEncoding encoding,std::string& output) {
    if(encoding==TextEncoding::Utf8 || encoding==TextEncoding::Utf8Bom) {
        if(!validUtf8(contents)) return false;
        output=encoding==TextEncoding::Utf8Bom?"\xef\xbb\xbf":""; output+=contents; return true;
    }
    std::wstring wide;
    if(!convertToWide(contents,CP_UTF8,MB_ERR_INVALID_CHARS,wide)) return false;
    if(encoding==TextEncoding::Cp949 || encoding==TextEncoding::ShiftJis)
        return convertFromWide(wide,encoding==TextEncoding::Cp949?949:932,WC_NO_BEST_FIT_CHARS,output);
    output=encoding==TextEncoding::Utf16Le?"\xff\xfe":"\xfe\xff";
    for(wchar_t c:wide) {
        if(encoding==TextEncoding::Utf16Le) { output.push_back(static_cast<char>(c&255)); output.push_back(static_cast<char>((c>>8)&255)); }
        else { output.push_back(static_cast<char>((c>>8)&255)); output.push_back(static_cast<char>(c&255)); }
    }
    return true;
}

bool decodeDocumentTextAs(const std::string& input,TextEncoding encoding,std::string& contents) {
    contents.clear();
    std::string_view bytes=input;
    if(encoding==TextEncoding::Utf8Bom && bytes.substr(0,3)=="\xef\xbb\xbf") bytes.remove_prefix(3);
    if(encoding==TextEncoding::Utf16Le && bytes.substr(0,2)=="\xff\xfe") bytes.remove_prefix(2);
    if(encoding==TextEncoding::Utf16Be && bytes.substr(0,2)=="\xfe\xff") bytes.remove_prefix(2);
    if(!decodeBytes(bytes,encoding,contents) || containsBinaryControls(contents)) { contents.clear(); return false; }
    return true;
}

const wchar_t* encodingDisplayName(TextEncoding encoding) {
    switch(encoding) {
    case TextEncoding::Utf8: return tr(IDS_DOC_ENC_UTF8);
    case TextEncoding::Utf8Bom: return tr(IDS_DOC_ENC_UTF8_BOM);
    case TextEncoding::Utf16Le: return tr(IDS_DOC_ENC_UTF16_LE);
    case TextEncoding::Utf16Be: return tr(IDS_DOC_ENC_UTF16_BE);
    case TextEncoding::Cp949: return tr(IDS_DOC_ENC_CP949);
    case TextEncoding::ShiftJis: return tr(IDS_DOC_ENC_SHIFT_JIS);
    }
    return tr(IDS_DOC_ENC_UTF8);
}
const TextEncoding encodingChoices[]={TextEncoding::Utf8,TextEncoding::Utf8Bom,TextEncoding::Cp949,
                                              TextEncoding::Utf16Le,TextEncoding::Utf16Be,TextEncoding::ShiftJis};

HMENU createEncodingMenu() {
    HMENU root=CreatePopupMenu(),reopen=CreatePopupMenu(),convert=CreatePopupMenu();
    for(int i=0;i<6;++i) {
        UINT checked=active>=0 && active<static_cast<int>(documents.size()) && documents[active].encoding==encodingChoices[i]?MF_CHECKED:MF_UNCHECKED;
        AppendMenuW(reopen,MF_STRING|checked,ID_ENCODING_REOPEN_BASE+i,encodingDisplayName(encodingChoices[i]));
        AppendMenuW(convert,MF_STRING|checked,ID_ENCODING_CONVERT_BASE+i,encodingDisplayName(encodingChoices[i]));
    }
    AppendMenuW(root,MF_POPUP,reinterpret_cast<UINT_PTR>(reopen),tr(IDS_DOC_ENC_REOPEN_AS));
    AppendMenuW(root,MF_POPUP,reinterpret_cast<UINT_PTR>(convert),tr(IDS_DOC_ENC_CONVERT));
    return root;
}

void updateEncodingMenuChecks() {
    if(active<0 || active>=static_cast<int>(documents.size()) || !mainWindow) return;
    HMENU menu=GetMenu(mainWindow);
    if(!menu) return;
    HMENU file=GetSubMenu(menu,0);
    HMENU encoding=file?GetSubMenu(file,2):nullptr;
    if(!encoding) return;
    for(int group=0;group<2;++group) {
        HMENU choices=GetSubMenu(encoding,group);
        if(!choices) continue;
        for(int i=0;i<6;++i)
            CheckMenuItem(choices,group==0?ID_ENCODING_REOPEN_BASE+i:ID_ENCODING_CONVERT_BASE+i,
                          MF_BYCOMMAND|(documents[active].encoding==encodingChoices[i]?MF_CHECKED:MF_UNCHECKED));
    }
}

bool reopenCurrentAs(TextEncoding encoding,bool confirmDirty) {
    if(active<0 || active>=static_cast<int>(documents.size()) || documents[active].path.empty()) return false;
    auto& doc=documents[active];
    if(confirmDirty && doc.dirty && themedMessageBox(mainWindow,tr(IDS_DOC_ENC_DISCARD_CHANGES),tr(IDS_DOC_ENC_REOPEN_AS),MB_YESNO|MB_ICONWARNING)!=IDYES) return false;
    FileRevision revision;
    std::string bytes,contents;
    const auto result=readDocumentBytes(doc.path,bytes,revision);
    if(result==FileReadResult::TooLarge) {
        themedMessageBox(mainWindow,wikiUiText(IDS_LARGE_OPEN_LIMIT).c_str(),tr(IDS_DOC_ENC_CONFIRM),MB_ICONWARNING); return false;
    }
    if(result!=FileReadResult::Ok) { themedMessageBox(mainWindow,tr(IDS_DOC_ENC_REOPEN_FAILED),tr(IDS_DOC_ERROR),MB_ICONERROR); return false; }
    if(!decodeDocumentTextAs(bytes,encoding,contents) || contents.find('\0')!=std::string::npos) {
        themedMessageBox(mainWindow,tr(IDS_DOC_ENC_CANT_READ),tr(IDS_DOC_ENC_CONFIRM),MB_ICONWARNING); return false;
    }
    if(contents.size()>maxEditableFileBytes) {
        themedMessageBox(mainWindow,wikiUiText(IDS_LARGE_OPEN_LIMIT).c_str(),tr(IDS_DOC_ENC_CONFIRM),MB_ICONWARNING); return false;
    }
    replaceLoadedDocumentText(doc,contents);
    doc.encoding=encoding; doc.bom=encoding==TextEncoding::Utf8Bom; doc.dirty=false; doc.recovered=false; doc.revision=revision;
    doc.lineEnding=detectLineEnding(contents);
    doc.characters=static_cast<size_t>(sci(doc.edit,SCI_COUNTCHARACTERS,0,sci(doc.edit,SCI_GETLENGTH)));
    synchronizeDocumentMetadata(active);
    sci(doc.edit,SCI_SETSAVEPOINT);
    if(readMode) updatePreview();
    updateTitle(); writeSession(); return true;
}

bool convertCurrentEncoding(TextEncoding encoding,bool confirmLossy) {
    if(active<0 || active>=static_cast<int>(documents.size())) return false;
    auto& doc=documents[active];
    auto length=static_cast<size_t>(sci(doc.edit,SCI_GETLENGTH));
    std::string contents(length+1,'\0');
    sci(doc.edit,SCI_GETTEXT,length+1,reinterpret_cast<LPARAM>(contents.data())); contents.resize(length);
    std::string encoded;
    if(!encodeDocumentText(contents,encoding,encoded)) {
        if(encoding!=TextEncoding::Cp949 && encoding!=TextEncoding::ShiftJis) return false;
        if(confirmLossy && themedMessageBox(mainWindow,tr(IDS_DOC_ENC_LOSSY_CONVERT),
                                      tr(IDS_DOC_ENC_CONVERT),MB_YESNO|MB_ICONWARNING)!=IDYES) return false;
        if(!confirmLossy) return false;
        std::wstring wide;
        if(!convertToWide(contents,CP_UTF8,MB_ERR_INVALID_CHARS,wide)) return false;
        UINT codepage=encoding==TextEncoding::Cp949?949:932;
        int size=WideCharToMultiByte(codepage,WC_NO_BEST_FIT_CHARS,wide.data(),static_cast<int>(wide.size()),nullptr,0,nullptr,nullptr);
        if(size<=0) return false;
        encoded.resize(size);
        if(WideCharToMultiByte(codepage,WC_NO_BEST_FIT_CHARS,wide.data(),static_cast<int>(wide.size()),encoded.data(),size,nullptr,nullptr)!=size) return false;
        std::string replaced;
        if(!decodeDocumentTextAs(encoded,encoding,replaced)) return false;
        sci(doc.edit,SCI_SETREADONLY,0);
        sci(doc.edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(replaced.c_str()));
        if(readMode) setSharedReadOnly(doc.edit,true);
        doc.characters=static_cast<size_t>(sci(doc.edit,SCI_COUNTCHARACTERS,0,sci(doc.edit,SCI_GETLENGTH)));
        if(readMode) updatePreview();
    }
    doc.encoding=encoding; doc.bom=encoding==TextEncoding::Utf8Bom; doc.dirty=true;
    synchronizeDocumentMetadata(active);
    updateTitle(); writeSession(); return true;
}

