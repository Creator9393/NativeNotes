#define UNICODE
#define _UNICODE
#include "StoreBuild.h"
#include "UpdateCheck.h"
#include "HelpActions.h"
#include "AppState.h"
#include "SettingsSession.h"
#include "Ids.h"
#include "UiLanguage.h"
#include "../../resources/MenuUiStrings.h"
#include <shlobj.h>
#include <filesystem>

static_assert(storeBuild,"Compile with NATIVENOTES_STORE.");

int main() {
    for(auto language:{DisplayLanguage::Korean,DisplayLanguage::English}) {
        setActiveDisplayLanguage(language);
        auto menu=CreatePopupMenu();
        appendUpdateHelpMenu(menu);
        if(GetMenuItemCount(menu)!=2 || GetMenuItemID(menu,0)!=ID_PROJECT_WEBSITE ||
           GetMenuItemID(menu,1)!=ID_PROJECT_GITHUB) return 1;
        DestroyMenu(menu);
        const std::wstring expected=language==DisplayLanguage::Korean?L"Microsoft Store 버전":L"Microsoft Store version";
        if(aboutText().find(expected)==std::wstring::npos) return 2;
    }
    // Neither automatic nor manual paths may create a timer (a check always does).
    // An empty sessionPath keeps the test away from real settings.
    sessionPath.clear();
    auto owner=CreateWindowExW(0,L"STATIC",L"Store fixture",WS_OVERLAPPED,0,0,10,10,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!owner) return 3;
    startUpdateSchedule(owner);
    requestUpdateCheck(owner);
    if(KillTimer(owner,0x6A17) || KillTimer(owner,0x6A18)) return 4;
    DestroyWindow(owner);
    // The Store edition must never use the setup edition's settings folder.
    wchar_t local[MAX_PATH]{};
    if(FAILED(SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,local))) return 5;
    const auto folder=std::filesystem::path(local)/L"NativeNotes-Store";
    std::error_code ec;
    const bool existed=std::filesystem::exists(folder,ec);
    sessionPath=std::filesystem::path(local)/L"NativeNotes"/L"session.bin";
    initSessionPath();
    if(!existed) std::filesystem::remove(folder,ec); // removes only an empty folder
    if(sessionPath!=folder/L"session.bin") return 6;
    const auto fixture=std::filesystem::temp_directory_path()/
        (L"NN-store-marker-"+std::to_wstring(GetCurrentProcessId()));
    if(!std::filesystem::create_directory(fixture,ec)) return 7;
    const auto marker=fixture/L"NativeNotes.portable";
    HANDLE file=CreateFileW(marker.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE) return 8;
    CloseHandle(file);
    const bool redirected=initPortableSessionPath(fixture/L"NativeNotes.exe");
    std::filesystem::remove(marker,ec);
    std::filesystem::remove(fixture,ec);
    if(redirected || sessionPath!=folder/L"session.bin") return 9;
    return 0;
}
