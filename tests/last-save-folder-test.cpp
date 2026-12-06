#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain

int main() {
    if(!LoadLibraryW(L"Scintilla.dll")) return 1;
    auto base=std::filesystem::temp_directory_path()/(L"NativeNotes-save-folder-test-"+std::to_wstring(GetCurrentProcessId()));
    auto saved=base/L"saved";
    std::filesystem::create_directories(saved);
    sessionPath=base/L"session.bin";
    rootFolder=base.wstring();
    HWND edit=CreateWindowExW(0,L"Scintilla",L"",WS_POPUP,0,0,400,300,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!edit) return 2;
    documents.push_back({edit,(base/L"old.md").wstring(),false,false}); active=0;
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("saved"));
    auto target=saved/L"note.md";
    if(!writeDocumentFile(0,target.wstring())) return 3;
    if(lastSaveFolder!=saved.wstring()) return 4;
    lastSaveFolder.clear();
    loadLastSaveFolder();
    if(lastSaveFolder!=saved.wstring()) return 5;
    if(saveDialogInitialPath()!=(base/L"old.md").wstring()) return 6;
    auto opened=base/L"opened";
    std::filesystem::create_directories(opened);
    auto openedFile=opened/L"opened.md";
    std::ofstream(openedFile)<<"opened";
    rememberSaveFolder(openedFile.wstring());
    if(lastSaveFolder!=opened.wstring()) return 7;
    lastSaveFolder.clear(); loadLastSaveFolder();
    if(lastSaveFolder!=opened.wstring() || fileDialogFallbackFolder()!=opened.wstring()) return 8;
    documents[0].path.clear(); active=0;
    if(saveDialogInitialPath()!=(opened/L"saved").wstring()) return 9;
    std::filesystem::remove(openedFile);
    std::filesystem::remove(opened);
    if(fileDialogFallbackFolder()!=base.wstring() || saveDialogInitialPath()!=(base/L"saved").wstring()) return 10;
    rootFolder=(base/L"missing-vault").wstring();
    wchar_t personal[MAX_PATH]{};
    if(FAILED(SHGetFolderPathW(nullptr,CSIDL_PERSONAL,nullptr,SHGFP_TYPE_CURRENT,personal)) ||
       fileDialogFallbackFolder()!=personal) return 11;
    std::filesystem::remove(target);
    std::filesystem::remove(base/L"last-save-folder.txt");
    std::filesystem::remove(saved);
    std::filesystem::remove(base);
    return 0;
}
