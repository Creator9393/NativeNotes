#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "MarkdownPreview.h"
#include "ViewActions.h"
#include <cstdio>

namespace {
int failures{};
bool rejectCallout{},rejectAll{};
LRESULT CALLBACK inspectStream(HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR) {
    if(m!=EM_STREAMIN) return DefSubclassProc(h,m,w,l);
    auto& incoming=*reinterpret_cast<EDITSTREAM*>(l);
    auto& source=*reinterpret_cast<const PreviewStream*>(incoming.dwCookie)->text;
    if(rejectAll || (rejectCallout && source.find("\\b\\cf11 ")!=std::string::npos)) {
        ++failures;
        incoming.dwError=ERROR_INVALID_DATA;
        return 0;
    }
    auto result=DefSubclassProc(h,m,w,l);
    if(incoming.dwError) {
        ++failures;
        std::printf("Unexpected native stream failure: 0x%08lx\n",incoming.dwError);
    }
    return result;
}
std::wstring previewText() {
    std::wstring text(GetWindowTextLengthW(preview)+1,L'\0');
    text.resize(GetWindowTextW(preview,text.data(),static_cast<int>(text.size())));
    return text;
}
std::string fileBytes(const std::filesystem::path& path) {
    std::ifstream in(path,std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)),{});
}
bool fullyRendered() {
    auto text=previewText();
    return readMode && !failures && previewWarning().empty() &&
           text.find(L"제목1")!=std::wstring::npos && text.find(L"겹친 인용문")!=std::wstring::npos &&
           text.find(L"콜아웃")!=std::wstring::npos && text.find_first_of(L"#>")==std::wstring::npos &&
           text.find(L"[!note]")==std::wstring::npos;
}
}
int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    INITCOMMONCONTROLSEX cc{sizeof(cc),ICC_WIN95_CLASSES}; InitCommonControlsEx(&cc);
    const auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc; RegisterClassW(&bar);
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    HWND h=CreateWindowExW(0,wc.lpszClassName,L"Preview recovery",WS_OVERLAPPEDWINDOW,0,0,580,655,nullptr,nullptr,instance,nullptr);
    const auto folder=std::filesystem::temp_directory_path()/(L"NativeNotes-preview-recovery-"+std::to_wstring(GetCurrentProcessId()));
    if(!std::filesystem::create_directory(folder)) return 2;
    struct Cleanup {
        HWND h; std::filesystem::path folder;
        ~Cleanup(){if(IsWindow(h)) DestroyWindow(h); std::error_code ec; std::filesystem::remove_all(folder,ec);}
    } cleanup{h,folder};
    if(!h || !preview) return 2;
    auto fixture=std::filesystem::current_path().parent_path().parent_path()/L"tests"/L"test-data"/L"preview-terminal-callout.md";
    auto bytes=fileBytes(fixture);
    if(bytes.size()!=103 || bytes.back()=='\n' || bytes.back()=='\r') return 3;
    ShowWindow(h,SW_SHOWNOACTIVATE);
    SetWindowSubclass(preview,inspectStream,81,0);
    const auto toggle=[&] { SendMessageW(h,WM_COMMAND,ID_READ,0); };
    if(!loadFile(fixture.wstring())) return 4;
    editorFontSize=13;
    auto edit=documents[active].edit;
    for(int preset=0;preset<themePresetCount;++preset) for(bool night:{false,true}) {
        applyThemeSelection(h,static_cast<ThemePreset>(preset),night);
        failures=0;
        toggle();
        if(!fullyRendered()) return 5;
        toggle();
        // Force a modified buffer without saving the fixture.
        auto modified=bytes+" ";
        sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(modified.c_str()));
        toggle();
        if(!fullyRendered()) return 6;
        toggle();
        sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(bytes.c_str()));
        sci(edit,SCI_SETSAVEPOINT,0,0);
    }
    applyThemeSelection(h,ThemePreset::Lavender,true);
    // Old RichEdit stream failed at any terminal native row, not just a callout.
    for(auto sample:{"> one",">> two","> [!note] three","~~~\ncode\n~~~","| A | B |\n|---|---|\n| 1 | 2 |"}) {
        sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(sample));
        failures=0; toggle();
        if(failures || !previewWarning().empty()) return 7;
        toggle();
    }
    sessionPath=folder/L"session.bin";
    auto source=bytes+"\r\n\r\n# After the callout\r\n- [ ] Following task\r\n";
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(source.c_str()));
    rejectCallout=true;
    failures=0;
    toggle();
    auto body=previewText();
    auto report=fileBytes(folder/L"preview.log");
    if(!failures || previewWarning().find(L"7")==std::wstring::npos || statusText!=previewWarning() ||
       body.find(L"> [!note] 콜아웃")==std::wstring::npos || body.find(L"NN_RAW_")!=std::wstring::npos ||
       body.find(L"제목1")==std::wstring::npos || body.find(L"# 제목1")!=std::wstring::npos ||
       body.find(L"After the callout")==std::wstring::npos || body.find(L"# After the callout")!=std::wstring::npos ||
       previewActions.size()!=1 || !previewActions[0].checkbox || sci(edit,SCI_GETCHARAT,previewActions[0].sourceByte)!=' ' ||
       report.find("stage=rtf-block line=7 end=7 block=callout error=0x0000000d")==std::string::npos ||
       report.find("Following task")!=std::string::npos) return 8;
    updatePreview();
    if(fileBytes(folder/L"preview.log")!=report) return 9;
    rejectCallout=false;
    updatePreview();
    if(!previewWarning().empty() || statusText==L"" || previewText().find(L"[!note]")!=std::wstring::npos) return 10;
    rejectAll=true;
    updatePreview();
    if(previewWarning().empty() || previewText().find(L"# 제목1")==std::wstring::npos ||
       fileBytes(folder/L"preview.log").find("stage=rtf-unavailable") == std::string::npos) return 11;
    if(fileBytes(fixture)!=bytes) return 12;
    std::puts("Exact CRLF fixture: 12 themes saved/unsaved, terminal blocks, isolated line-7 recovery, status and bounded diagnostic logging passed");
    return 0;
}
