#include "HelpActions.h"
#include "AppState.h"
#include "Ids.h"
#include "../resources/AppVersion.h"
#include <commctrl.h>
#include <string>
#include <cwchar>

int main() {
    if(windowsDisplayName(10,0,21999)!=L"Windows 10 (빌드 21999)" ||
       windowsDisplayName(10,0,22000)!=L"Windows 11 (빌드 22000)" ||
       windowsDisplayName(10,0,26200)!=L"Windows 11 (빌드 26200)") return 12;
    INITCOMMONCONTROLSEX common{sizeof(common),ICC_LISTVIEW_CLASSES}; InitCommonControlsEx(&common);
    HMENU menu=CreateMenu();
    const wchar_t* categories[]={L"파일",L"편집",L"검색",L"보기",L"노트",L"설정",L"도움말"};
    int ids[]={ID_NEW,ID_EDIT_CUT,ID_FIND,ID_FOCUS_MODE,ID_REFRESH,ID_SETTINGS,ID_SHORTCUT_LIST};
    const wchar_t* names[]={L"새 파일",L"잘라내기",L"찾기",L"집중 편집 모드",L"보관함 새로고침",L"설정",L"단축키 목록"};
    for(int i=0;i<7;++i) { HMENU section=CreatePopupMenu(); AppendMenuW(section,MF_STRING,ids[i],names[i]);
        if(i==0) AppendMenuW(section,MF_STRING,ID_EXIT,L"종료\tAlt+F4");
        AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(section),categories[i]); }
    ACCEL keys[]={{FVIRTKEY|FCONTROL,'N',ID_NEW},{FVIRTKEY|FCONTROL,'T',ID_NEW},{FVIRTKEY|FCONTROL,'X',ID_EDIT_CUT},
        {FVIRTKEY|FCONTROL,'F',ID_FIND},{FVIRTKEY|FCONTROL|FSHIFT,VK_F11,ID_FOCUS_MODE},
        {FVIRTKEY,VK_F5,ID_REFRESH},{FVIRTKEY|FCONTROL,VK_OEM_COMMA,ID_SETTINGS},
        {FVIRTKEY,VK_F1,ID_SHORTCUT_LIST}};
    HACCEL accelerator=CreateAcceleratorTableW(keys,8); setHelpAccelerators(accelerator);
    auto rows=collectShortcuts(menu,accelerator);
    if(rows.size()!=8 || rows[0].category!=L"파일" || rows[0].action!=L"새 파일" || rows[0].key!=L"Ctrl+N, Ctrl+T" ||
       rows[7].category!=L"도움말" || rows[7].key!=L"F1") return 1;
    HWND owner=CreateWindowExW(0,L"STATIC",L"test",WS_OVERLAPPEDWINDOW,0,0,800,600,nullptr,menu,GetModuleHandleW(nullptr),nullptr);
    if(!owner) return 2;
    HWND dialog=showShortcutList(owner);
    if(!dialog || ListView_GetItemCount(GetDlgItem(dialog,6102))!=11) return 3;
    HWND list=GetDlgItem(dialog,6102);
    auto columnsFit=[&]() { RECT area{}; GetClientRect(list,&area);
        int sum=ListView_GetColumnWidth(list,0)+ListView_GetColumnWidth(list,1)+ListView_GetColumnWidth(list,2);
        return sum>=area.right-area.left-3 && sum<=area.right-area.left+2;
    };
    if(!columnsFit()) return 10;
    SetWindowPos(dialog,nullptr,0,0,940,540,SWP_NOMOVE|SWP_NOZORDER);
    if(!columnsFit()) return 11;
    SetWindowTextW(GetDlgItem(dialog,6101),L"보관함");
    if(ListView_GetItemCount(GetDlgItem(dialog,6102))!=1) return 4;
    dark=true; refreshShortcutListTheme();
    if(ListView_GetBkColor(GetDlgItem(dialog,6102))!=RGB(32,32,32)) return 8;
    dark=false; refreshShortcutListTheme();
    if(ListView_GetBkColor(GetDlgItem(dialog,6102))!=RGB(255,255,255)) return 9;
    rootFolder=L"C:\\PRIVATE-VAULT-CHECK";
    if(std::wcscmp(appVersion(),NN_WIDEN(NN_VERSION_TEXT))!=0 ||
       appWindowTitle()!=std::wstring(L"NativeNotes ")+NN_WIDEN(NN_VERSION_TEXT)) return 12;
    auto info=debugInformation(owner);
    if(info.find(std::wstring(L"버전: ")+appVersion())==std::wstring::npos || info.find(appBuildTime())==std::wstring::npos ||
       info.find(L"Windows:")==std::wstring::npos || info.find(L"Windows: 10.0")!=std::wstring::npos ||
       info.find(L"DPI")==std::wstring::npos || info.find(L"모니터:")==std::wstring::npos ||
       info.find(L"테마:")==std::wstring::npos || info.find(L"편집 글꼴:")==std::wstring::npos ||
       info.find(L"PRIVATE-VAULT-CHECK")!=std::wstring::npos) return 5;
    // Exercise the production copy path without overwriting the user's
    // global clipboard (which may contain non-text or delayed data).
    static std::wstring copied;
    auto privateSink=[](HWND,const std::wstring& value){copied=value; return true;};
    if(!copyDebugInformation(owner,false,privateSink)) return 6;
    if(info!=copied) return 7;
    DestroyWindow(dialog); DestroyWindow(owner); DestroyAcceleratorTable(accelerator);
    return 0;
}
