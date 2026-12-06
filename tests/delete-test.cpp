#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include <cstdio>

int main() {
    auto folder=std::filesystem::temp_directory_path()/(L"NativeNotes-delete-test-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    if(!std::filesystem::create_directory(folder)) return 1;
    struct Cleanup { std::filesystem::path path; ~Cleanup(){std::error_code ec;std::filesystem::remove_all(path,ec);} } cleanup{folder};
    auto file=folder/L"temporary.md";
    { std::ofstream out(file,std::ios::binary); out << "temporary test file\n"; }
    if(!std::filesystem::is_regular_file(file)) return 1;
    if(!permanentlyDeleteFile(file.wstring())) return 2;
    if(std::filesystem::exists(file)) return 3;
    if(permanentlyDeleteFile(file.wstring())) return 4;
    std::puts("permanent deletion passed");
    return 0;
}
