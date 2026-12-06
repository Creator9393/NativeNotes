#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "NoteLinks.h"
#include "FileActions.h"
#include "../resources/FileSafetyStrings.h"
#include <cstdio>

namespace fs=std::filesystem;
namespace {
struct TestFiles {
    fs::path folder; HWND window{};
    ~TestFiles() {
        if(IsWindow(window)) DestroyWindow(window);
        std::error_code ec;
        // Only this test's unique folder was created, never the user's vault.
        fs::remove_all(fs::path(L"\\\\?\\"+folder.wstring()),ec);
    }
};
std::string utf16Fixture(const std::wstring& text,bool little) {
    std::string result=little?"\xff\xfe":"\xfe\xff";
    for(wchar_t c:text) {
        char lo=static_cast<char>(c&255),hi=static_cast<char>(c>>8);
        result+=little?lo:hi; result+=little?hi:lo;
    }
    return result;
}
bool put(const fs::path& path,const std::string& data) {
    std::ofstream file(fs::path(ioFilePath(path.wstring())),std::ios::binary|std::ios::trunc);
    return file && static_cast<bool>(file.write(data.data(),data.size()));
}
std::string get(const fs::path& path) {
    std::ifstream file(fs::path(ioFilePath(path.wstring())),std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file),{});
}
std::string editorText() {
    auto edit=documents[active].edit;
    auto length=sci(edit,SCI_GETLENGTH);
    std::string text(static_cast<size_t>(length)+1,'\0');
    sci(edit,SCI_GETTEXT,length+1,reinterpret_cast<LPARAM>(text.data()));
    text.resize(length);
    return text;
}
void editText(const std::string& text) {
    sci(documents[active].edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(text.c_str()));
    documents[active].dirty=true;
}
struct Warning { UINT id{}; HWND owner{}; bool found{},exact{}; } warning;
void CALLBACK inspectWarning(HWND,UINT,UINT_PTR,DWORD) {
    EnumThreadWindows(GetCurrentThreadId(),[](HWND window,LPARAM)->BOOL {
        wchar_t cls[32]{}; GetClassNameW(window,cls,32);
        if(wcscmp(cls,L"#32770") || GetWindow(window,GW_OWNER)!=warning.owner || !IsWindowVisible(window)) return TRUE;
        auto body=GetDlgItem(window,2605);
        wchar_t text[512]{}; GetWindowTextW(body,text,512);
        warning.found=true; warning.exact=std::wstring(text)==wikiUiText(warning.id) && text[0];
        if(!warning.id) std::printf("unexpected notice (first code unit %u)\n",static_cast<unsigned>(text[0]));
        PostMessageW(window,WM_COMMAND,IDOK,0);
        return FALSE;
    },0);
}
template<class Run> bool rejected(UINT id,Run run) {
    warning={id,mainWindow};
    auto timer=SetTimer(nullptr,0,20,inspectWarning);
    bool result=run();
    KillTimer(nullptr,timer);
    if(result || !warning.found || !warning.exact)
        std::printf("rejection id=%u result=%d found=%d exact=%d\n",id,result,warning.found,warning.exact);
    return !result && warning.found && warning.exact;
}
template<class Run> bool allowed(Run run) {
    warning={0,mainWindow};
    auto timer=SetTimer(nullptr,0,20,inspectWarning);
    bool result=run();
    KillTimer(nullptr,timer);
    return result && !warning.found;
}
bool save() { return allowed([]{return saveDocument(active);}); }
bool caseResult(const char* name,bool pass) {
    std::printf("%s %s\n",pass?"PASS":"FAIL",name);
    return pass;
}
}

int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    lexillaLibrary=LoadLibraryW(L"lexilla.dll");
    if(!lexillaLibrary || !(createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexillaLibrary,"CreateLexer")))) return 1;
    INITCOMMONCONTROLSEX common{sizeof(common),ICC_WIN95_CLASSES}; InitCommonControlsEx(&common);
    auto dir=fs::temp_directory_path()/(L"NativeNotes-stage20-file-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    if(!fs::create_directory(dir)) return 2;
    TestFiles cleanup{dir}; sessionPath=dir/L"session.bin"; rootFolder.clear();
    const auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{}; wc.hInstance=instance;
    wc.lpszClassName=L"NativeNotesToolbar"; wc.lpfnWndProc=toolbarProc; RegisterClassW(&wc);
    wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    auto owner=cleanup.window=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,wc.lpszClassName,L"Stage20 file safety",
        WS_OVERLAPPEDWINDOW,-16000,-16000,980,700,nullptr,nullptr,instance,nullptr);
    if(!owner) return 2;

    const std::wstring wide=L"한글\r\nA\nB\rC";
    const std::string text=u8"한글\r\nA\nB\rC";
    const std::string cp949="\xc7\xd1\xb1\xdb\r\nA\nB\rC";
    const std::string added="\r\nEdited";
    struct EncodingCase {
        const char* name; TextEncoding encoding; std::string bytes,edited,decoded;
        std::wstring ending,label;
    };
    const EncodingCase cases[]={
        {"utf8-mixed",TextEncoding::Utf8,text,text+added,text,L"혼합",L"UTF-8"},
        {"utf8-bom",TextEncoding::Utf8Bom,"\xef\xbb\xbf"+text,"\xef\xbb\xbf"+text+added,text,L"혼합",L"UTF-8 BOM"},
        {"utf16-le",TextEncoding::Utf16Le,utf16Fixture(wide,true),utf16Fixture(wide+L"\r\nEdited",true),text,L"혼합",L"UTF-16 LE"},
        {"utf16-be",TextEncoding::Utf16Be,utf16Fixture(wide,false),utf16Fixture(wide+L"\r\nEdited",false),text,L"혼합",L"UTF-16 BE"},
        {"cp949",TextEncoding::Cp949,cp949,cp949+added,text,L"혼합",L"ANSI (CP949)"},
        {"empty",TextEncoding::Utf8,"",added,"",L"CRLF",L"UTF-8"},
        {"bom-only",TextEncoding::Utf8Bom,"\xef\xbb\xbf","\xef\xbb\xbf"+added,"",L"CRLF",L"UTF-8 BOM"},
        {"unicode-surrogates",TextEncoding::Utf16Le,utf16Fixture(L"😀",true),utf16Fixture(L"😀\r\nEdited",true),u8"😀",L"CRLF",L"UTF-16 LE"}
    };
    for(size_t i=0;i<std::size(cases);++i) {
        const auto& c=cases[i]; const auto path=dir/(std::to_wstring(i)+L".txt");
        if(!put(path,c.bytes) || !loadFile(path.wstring(),true)) return 10+static_cast<int>(i);
        const auto& doc=documents[active]; updateStatus();
        bool passed=doc.encoding==c.encoding && doc.revision.known && doc.revision.exists &&
            doc.lineEnding==c.ending && statusFields[3]==c.label && editorText()==c.decoded;
        // Opening and a no-edit save both preserve every byte, including BOM
        // and mixed line endings; editing must retain the selected encoding.
        passed=passed && get(path)==c.bytes && save() && get(path)==c.bytes;
        editText(c.decoded+added);
        passed=passed && save() && get(path)==c.edited && !documents[active].dirty;
        if(!caseResult(c.name,passed)) return 20+static_cast<int>(i);
    }

    struct BadCase { const char* name; std::string bytes; UINT id; };
    const BadCase invalid[]={
        {"malformed-utf8-bom",std::string("\xef\xbb\xbf")+"a\xe2\x82",IDS_FILE_LOSSY_INPUT},
        {"malformed-cp949",std::string("abc\x81"),IDS_FILE_LOSSY_INPUT},
        {"odd-utf16",std::string("\xff\xfe\x61",3),IDS_FILE_LOSSY_INPUT},
        {"unpaired-surrogate",std::string("\xff\xfe\x00\xd8",4),IDS_FILE_LOSSY_INPUT},
        {"binary-nul",std::string("a\0b",3),IDS_FILE_BINARY},
        {"binary-after-utf8-bom",std::string("\xef\xbb\xbf",3)+std::string("a\0b",3),IDS_FILE_BINARY},
        {"binary-after-utf16-bom",utf16Fixture(std::wstring(L"a\0b",3),true),IDS_FILE_BINARY},
        {"binary-control-no-nul",std::string("a\x01" "b",3),IDS_FILE_BINARY}
    };
    for(size_t i=0;i<std::size(invalid);++i) {
        const auto& c=invalid[i]; auto path=dir/(L"bad-"+std::to_wstring(i)+L".txt");
        if(!put(path,c.bytes)) return 30;
        const auto tabsBefore=documents.size(); const auto previous=editorText();
        bool passed=!loadFile(path.wstring(),true) && rejected(c.id,[&]{return loadFile(path.wstring());}) &&
            get(path)==c.bytes && documents.size()==tabsBefore && editorText()==previous;
        if(!caseResult(c.name,passed)) return 31+static_cast<int>(i);
    }
    const auto original=dir/L"external.txt";
    if(!put(original,"initial") || !loadFile(original.wstring(),true)) return 40;
    editText("editor pending");
    auto file=CreateFileW(original.c_str(),FILE_WRITE_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
    FILETIME last{};
    if(file==INVALID_HANDLE_VALUE || !GetFileTime(file,nullptr,nullptr,&last)) return 41;
    CloseHandle(file);
    if(!put(original,"changed")) return 41;
    // Same-size write with the previous timestamp still changes identity metadata.
    file=CreateFileW(original.c_str(),FILE_WRITE_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
    if(file==INVALID_HANDLE_VALUE || !SetFileTime(file,nullptr,nullptr,&last)) return 41;
    CloseHandle(file);
    if(!caseResult("external edit with same size/timestamp",rejected(IDS_FILE_CONFLICT,[&]{return saveDocument(active);}) &&
       get(original)=="changed" && documents[active].dirty && editorText()=="editor pending")) return 42;
    const auto copy=dir/L"safe-copy.txt";
    if(!caseResult("save copy after conflict",allowed([&]{return writeDocumentFile(active,copy.wstring());}) && get(copy)=="editor pending" &&
       get(original)=="changed")) return 43;
    if(!DeleteFileW(original.c_str())) return 44;
    if(!caseResult("external delete",rejected(IDS_FILE_CONFLICT,[&]{return saveDocument(active);}) &&
       !fs::exists(original) && documents[active].dirty)) return 45;

    auto locked=dir/L"locked.txt";
    if(!put(locked,"original") || !loadFile(locked.wstring(),true)) return 46;
    editText("pending");
    auto writer=CreateFileW(locked.c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);
    if(writer==INVALID_HANDLE_VALUE) return 47;
    bool lockedRejected=rejected(IDS_FILE_CONFLICT,[&]{return saveDocument(active);});
    CloseHandle(writer);
    if(!caseResult("concurrent writer blocks replacement",lockedRejected && get(locked)=="original" &&
       documents[active].dirty)) return 48;
    auto stale=locked; stale+=L".native-notes.tmp";
    if(!put(stale,"previous failed save sentinel")) return 49;
    // No collision with an earlier temp file, and successful replacement
    // leaves either the full original or the full newly flushed content.
    if(!caseResult("unique atomic-save sibling",save() && get(locked)=="pending" &&
       get(stale)=="previous failed save sentinel")) return 50;
    auto readonly=dir/L"read-only.txt";
    if(!put(readonly,"original") || !SetFileAttributesW(readonly.c_str(),FILE_ATTRIBUTE_READONLY) ||
       !loadFile(readonly.wstring(),true)) return 51;
    editText("pending");
    bool readonlyRejected=rejected(IDS_FILE_READONLY,[&]{return saveDocument(active);});
    SetFileAttributesW(readonly.c_str(),FILE_ATTRIBUTE_NORMAL);
    if(!caseResult("read-only file preserved",readonlyRejected && get(readonly)=="original" &&
       documents[active].dirty)) return 52;

    auto nested=dir;
    for(int i=0;i<5;++i) {
        nested/=L"long-"+std::to_wstring(i)+std::wstring(55,L'x');
        if(!CreateDirectoryW(ioFilePath(nested.wstring()).c_str(),nullptr)) return 53;
    }
    const auto longPath=nested/L"한글 노트 [A] #+ & 😀.txt";
    if(longPath.wstring().size()<=260 || !put(longPath,text) || !loadFile(longPath.wstring(),true)) return 54;
    editText(text+added);
    if(!caseResult("long path + special Unicode filename",save() && get(longPath)==text+added &&
       documents[active].path==longPath.wstring())) return 55;
    const auto shortPath=dir/L"노트 [A] #+ & 😀.md";
    if(!put(shortPath,text) || !loadFile(shortPath.wstring(),true)) return 56;
    editText(text+added);
    if(!caseResult("short special Unicode filename",save() && get(shortPath)==text+added)) return 57;
    std::puts("8 encoding cases, 8 malformed/binary cases, 8 external/atomic/path safety cases passed");
    return 0;
}
