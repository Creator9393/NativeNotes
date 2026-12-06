#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain

int main() {
    documents.push_back({nullptr,L"C:\\Users\\Example\\Downloads\\note.md",false,false});
    active=0;
    rootFolder=L"C:\\Users\\Example\\Vault";
    if(currentFolderToOpen()!=L"C:\\Users\\Example\\Downloads") return 1;
    documents[active].path.clear();
    if(currentFolderToOpen()!=rootFolder) return 2;
    rootFolder.clear();
    wchar_t personal[MAX_PATH]{};
    if(FAILED(SHGetFolderPathW(nullptr,CSIDL_PERSONAL,nullptr,SHGFP_TYPE_CURRENT,personal))) return 3;
    if(currentFolderToOpen()!=personal) return 4;
    return 0;
}
