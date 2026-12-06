#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "PreviewCodeBlocks.h"

static DWORD CALLBACK collectRtf(DWORD_PTR cookie,LPBYTE bytes,LONG size,LONG* written) {
    reinterpret_cast<std::string*>(cookie)->append(reinterpret_cast<const char*>(bytes),size);
    *written=size; return 0;
}

int main() {
    auto instance=GetModuleHandleW(nullptr);
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    HWND edit=CreateWindowExW(0,L"Scintilla",L"",WS_POPUP,0,0,500,400,nullptr,nullptr,instance,nullptr);
    preview=CreateWindowExW(0,L"RICHEDIT50W",L"",WS_POPUP|ES_MULTILINE|ES_READONLY,0,0,500,400,nullptr,nullptr,instance,nullptr);
    if(!edit || !preview) return 2;
    documents.push_back({edit,L"",false,false}); active=0;
    auto render=[&](const char* markdown) {
        sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(markdown)); updatePreview();
        std::wstring text(GetWindowTextLengthW(preview)+1,L'\0');
        GetWindowTextW(preview,text.data(),static_cast<int>(text.size()));
        std::string rtf; EDITSTREAM stream{reinterpret_cast<DWORD_PTR>(&rtf),0,collectRtf};
        SendMessageW(preview,EM_STREAMOUT,SF_RTF,reinterpret_cast<LPARAM>(&stream));
        return std::pair{text,rtf};
    };
    auto [plain,rtf]=render("before\n```python\n# heading\n**bold** [[link]] [web](url)\n```\nafter");
    if(plain.find(L"# heading")==std::wstring::npos || plain.find(L"**bold** [[link]] [web](url)")==std::wstring::npos ||
       plain.find(L"python")!=std::wstring::npos || plain.find(L"```")!=std::wstring::npos ||
       plain.find(L"after")==std::wstring::npos || !previewActions.empty() ||
       readerCodeBlocks(preview).size()!=1 || readerCodeBlocks(preview)[0].language!=L"Python") return 3;
    FINDTEXTEXW found{}; found.chrg={0,-1}; found.lpstrText=const_cast<LPWSTR>(L"# heading");
    if(SendMessageW(preview,EM_FINDTEXTEXW,FR_DOWN,reinterpret_cast<LPARAM>(&found))<0) return 4;
    SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&found.chrgText));
    CHARFORMAT2W style{}; style.cbSize=sizeof(style);
    SendMessageW(preview,EM_GETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&style));
    if(style.dwEffects&CFE_BOLD || wcscmp(style.szFaceName,L"Consolas")!=0 || style.crBackColor!=previewCodeBackground()) return 5;
    auto [unclosed,unclosedRtf]=render("```\n# raw\n**raw**\n[[link]]");
    if(unclosed.find(L"# raw")==std::wstring::npos || unclosed.find(L"**raw**")==std::wstring::npos ||
       unclosed.find(L"[[link]]")==std::wstring::npos || !previewActions.empty() ||
       readerCodeBlocks(preview).size()!=1) return 6;
    auto [tilde,tildeRtf]=render("~~~~lang\n# raw\n~~~\n~~~~\n# after");
    if(tilde.find(L"~~~")==std::wstring::npos || tilde.find(L"~~~~")!=std::wstring::npos ||
       tilde.find(L"# raw")==std::wstring::npos || tilde.find(L"after")==std::wstring::npos ||
       readerCodeBlocks(preview).size()!=1) return 7;
    auto [indented,indentedRtf]=render("paragraph\n\n    # code\n    **raw**\n    [[link]]\nnormal");
    if(indented.find(L"# code")==std::wstring::npos || indented.find(L"**raw**")==std::wstring::npos ||
       indented.find(L"[[link]]")==std::wstring::npos || !previewActions.empty() ||
       readerCodeBlocks(preview).size()!=1) return 8;
    DestroyWindow(edit); DestroyWindow(preview); documents.clear(); active=-1;
    return 0;
}
