#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain

int main() {
    if(!LoadLibraryW(L"Scintilla.dll")) return 1;
    const auto folder=std::filesystem::path(__FILE__).parent_path()/L"test-data";
    const std::string expected=u8"한글 테스트\r\n";
    const struct { const wchar_t* name; TextEncoding encoding; const wchar_t* label; } cases[]={
        {L"euc-kr.txt",TextEncoding::Cp949,L"ANSI (CP949)"},
        {L"utf16-le.txt",TextEncoding::Utf16Le,L"UTF-16 LE"},
        {L"utf16-be.txt",TextEncoding::Utf16Be,L"UTF-16 BE"}
    };
    HWND edit=CreateWindowExW(0,L"Scintilla",L"",WS_POPUP,0,0,400,300,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    statusBar=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,400,30,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!edit || !statusBar) return 2;
    documents.push_back({edit}); active=0;
    for(int i=0;i<3;++i) {
        std::ifstream in(folder/cases[i].name,std::ios::binary);
        if(!in) return 10+i;
        std::string original((std::istreambuf_iterator<char>(in)),{}),decoded,encoded;
        TextEncoding encoding{}; bool binary=false;
        if(!decodeDocumentText(original,decoded,encoding,binary) || binary || encoding!=cases[i].encoding || decoded!=expected) return 20+i;
        sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(decoded.c_str()));
        documents[0].encoding=encoding; documents[0].path=(folder/cases[i].name).wstring();
        updateStatus();
        if(statusFields[3]!=cases[i].label) return 30+i;
        auto target=std::filesystem::temp_directory_path()/(L"NativeNotes-encoding-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(i)+L".txt");
        if(!writeDocumentFile(0,target.wstring())) return 40+i;
        std::ifstream saved(target,std::ios::binary);
        std::string roundtrip((std::istreambuf_iterator<char>(saved)),{});
        saved.close();
        std::filesystem::remove(target);
        if(roundtrip!=original) return 50+i;
    }
    std::string text,encoded; TextEncoding encoding{}; bool binary=false;
    if(!decodeDocumentText(expected,text,encoding,binary) || encoding!=TextEncoding::Utf8 || text!=expected) return 60;
    if(!encodeDocumentText(expected,TextEncoding::Utf8Bom,encoded) || encoded.substr(0,3)!="\xef\xbb\xbf") return 61;
    if(!decodeDocumentText(encoded,text,encoding,binary) || encoding!=TextEncoding::Utf8Bom || text!=expected) return 62;
    if(encodeDocumentText(u8"한글 😀",TextEncoding::Cp949,encoded)) return 63;
    return 0;
}
