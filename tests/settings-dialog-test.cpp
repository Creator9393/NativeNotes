#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "FontCatalog.h"
#include "ImageAttachments.h"
#include "UiLanguage.h"
#include "UiTextLayout.h"
#include "../resources/SettingsUiStrings.h"
#include "../resources/ThemeStrings.h"
#include <cstdio>
#include <thread>

static HWND waitForSettingsDialog() {
    for(int attempt=0;attempt<300;++attempt) {
        for(HWND dialog=nullptr;(dialog=FindWindowExW(nullptr,dialog,L"#32770",tr(IDS_SETTINGS_CAPTION)))!=nullptr;) {
            if(GetWindow(dialog,GW_OWNER)!=mainWindow || !IsWindowVisible(dialog)) continue;
            if(SendMessageW(GetDlgItem(dialog,5111),CB_GETCOUNT,0,0)>2 &&
               SendMessageW(GetDlgItem(dialog,5112),CB_GETCOUNT,0,0)==25) return dialog;
        }
        Sleep(10);
    }
    return nullptr;
}

static bool comboHasText(HWND dialog,int id,int index,const wchar_t* expected) {
    HWND combo=GetDlgItem(dialog,id);
    const auto length=SendMessageW(combo,CB_GETLBTEXTLEN,index,0);
    if(length<0) return false;
    std::wstring text(static_cast<size_t>(length)+1,L'\0');
    const auto copied=SendMessageW(combo,CB_GETLBTEXT,index,reinterpret_cast<LPARAM>(text.data()));
    if(copied<0 || copied>length) return false;
    text.resize(static_cast<size_t>(copied));
    return text==expected;
}

static int fontChoice(HWND dialog,const wchar_t* name) {
    return static_cast<int>(SendMessageW(GetDlgItem(dialog,5111),CB_FINDSTRINGEXACT,-1,reinterpret_cast<LPARAM>(name)));
}
static bool brightnessListVisible(HWND combo) {
    SendMessageW(combo,CB_SHOWDROPDOWN,TRUE,0);
    COMBOBOXINFO info{sizeof(info)};
    RECT list{};
    const auto rowHeight=SendMessageW(combo,CB_GETITEMHEIGHT,0,0);
    const bool ok=GetComboBoxInfo(combo,&info) && IsWindowVisible(info.hwndList) &&
                  GetClientRect(info.hwndList,&list) && rowHeight>0 && list.bottom>=2*rowHeight;
    SendMessageW(combo,CB_SHOWDROPDOWN,FALSE,0);
    return ok;
}

static bool visibleTextFits(HWND dialog,std::initializer_list<int> controls) {
    RECT area{}; GetClientRect(dialog,&area);
    const int dpi=uiLayout::dpi(dialog);
    std::vector<std::pair<int,RECT>> occupied;
    for(int id:controls) {
        auto control=GetDlgItem(dialog,id);
        if(!control || !IsWindowVisible(control)) return false;
        RECT outer{}; GetWindowRect(control,&outer);
        MapWindowPoints(nullptr,dialog,reinterpret_cast<POINT*>(&outer),2);
        if(outer.left<0 || outer.top<0 || outer.right>area.right || outer.bottom>area.bottom) return false;
        for(const auto& before:occupied) {
            RECT overlap{};
            if(IntersectRect(&overlap,&before.second,&outer)) {
                std::printf("Settings controls %d and %d overlap (%ld,%ld - %ld,%ld)\n",
                            id,before.first,overlap.left,overlap.top,overlap.right,overlap.bottom); return false;
            }
        }
        occupied.push_back({id,outer});
        RECT inner{}; GetClientRect(control,&inner);
        wchar_t type[32]{}; GetClassNameW(control,type,32);
        const auto font=reinterpret_cast<HFONT>(SendMessageW(control,WM_GETFONT,0,0));
        bool ok=true;
        if(_wcsicmp(type,L"Button")==0) {
            auto padding=id==5114 || id==5115 || id==5117 || id==5118?31:id>=5101 && id<=5103?17:12;
            const auto size=uiLayout::measureWindow(control,font,uiLayout::windowText(control).c_str());
            ok=size.cx<=inner.right-uiLayout::scale(padding,dpi) && size.cy<=inner.bottom;
        } else if(_wcsicmp(type,L"Static")==0) {
            const auto size=uiLayout::measureWindow(control,font,uiLayout::windowText(control).c_str(),inner.right);
            ok=size.cx<=inner.right && size.cy<=inner.bottom;
        } else if(_wcsicmp(type,L"ComboBox")==0 && id!=5111) {
            const auto count=SendMessageW(control,CB_GETCOUNT,0,0);
            for(LRESULT item=0;item<count && ok;++item) {
                auto length=SendMessageW(control,CB_GETLBTEXTLEN,item,0);
                if(length<0) { ok=false; break; }
                std::wstring text(static_cast<size_t>(length)+1,L'\0');
                SendMessageW(control,CB_GETLBTEXT,item,reinterpret_cast<LPARAM>(text.data()));
                const auto size=uiLayout::measureWindow(control,font,text.c_str());
                ok=size.cx<=inner.right-uiLayout::scale(25,dpi) &&
                   size.cy<=SendMessageW(control,CB_GETITEMHEIGHT,0,0);
            }
        }
        if(!ok) { std::printf("Settings control %d text does not fit at DPI %d\n",id,dpi); return false; }
    }
    return true;
}

int main() {
    auto fonts=installedFonts();
    if(fonts.empty() || installedFontFace(fonts,L"Consolas")!=L"Consolas") return 9;
    for(const auto& font:fonts) if(font.name.empty() || font.face.empty() || font.face[0]==L'@') return 10;
    for(size_t i=1;i<fonts.size();++i)
        if(CompareStringEx(L"ko-KR",NORM_IGNORECASE,fonts[i-1].name.c_str(),-1,fonts[i].name.c_str(),-1,nullptr,nullptr,0)==CSTR_GREATER_THAN) return 14;
    auto fixed=preferredFixedFonts(fonts);
    if(fixed.empty() || fixed.front().face!=L"Consolas") return 11;
    auto folder=std::filesystem::temp_directory_path()/(L"NativeNotes-settings-dialog-"+std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(folder);
    sessionPath=folder/L"session.bin"; rootFolder.clear();
    if(!saveDisplayLanguagePreference(DisplayLanguage::Korean)) return 21;
    setActiveDisplayLanguage(DisplayLanguage::Korean);
    if(!LoadLibraryW(L"Scintilla.dll")) return 1;
    auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc; RegisterClassW(&bar);
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    HMENU menu=CreateMenu(),view=CreatePopupMenu(),symbols=CreatePopupMenu();
    for(int i=0;i<3;++i) AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(CreatePopupMenu()),L"기타");
    AppendMenuW(view,MF_STRING,ID_THEME,L"테마"); AppendMenuW(view,MF_STRING,ID_READ,L"읽기");
    AppendMenuW(view,MF_STRING,ID_VIEW_WRAP,L"자동 줄바꿈");
    AppendMenuW(view,MF_POPUP,reinterpret_cast<UINT_PTR>(symbols),L"기호 보기");
    AppendMenuW(view,MF_STRING,ID_VIEW_ALWAYS_ON_TOP,L"항상 위");
    AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(view),L"보기");
    HWND window=CreateWindowExW(0,L"NativeNotesWindow",L"Settings test",WS_OVERLAPPEDWINDOW,0,0,800,600,nullptr,menu,instance,nullptr);
    if(!window) return 2;
    ShowWindow(window,SW_SHOWNOACTIVATE);
    std::atomic<bool> categoryHidden{false},lightPalette{false},darkPalette{false},comboTextCorrect{false},fontListCorrect{false};
    std::thread apply([&] {
        HWND dialog=waitForSettingsDialog(); if(!dialog) return;
        auto lightBrush=reinterpret_cast<HBRUSH>(SendMessageW(dialog,WM_CTLCOLORDLG,0,0));
        LOGBRUSH lightColor{}; GetObjectW(lightBrush,sizeof(lightColor),&lightColor);
        lightPalette=lightColor.lbColor==RGB(249,249,249);
        comboTextCorrect=comboHasText(dialog,5110,0,L"기본") && comboHasText(dialog,5110,1,L"라벤더") &&
            comboHasText(dialog,5110,2,L"페리윙클") && comboHasText(dialog,5110,3,L"모브") &&
            comboHasText(dialog,5110,4,L"세이지") && comboHasText(dialog,5110,5,L"웜 샌드") &&
            comboHasText(dialog,5136,0,L"밝게") && comboHasText(dialog,5136,1,L"어둡게") &&
            comboHasText(dialog,5112,0,L"8") && comboHasText(dialog,5112,24,L"32") &&
            comboHasText(dialog,5113,0,L"2") && comboHasText(dialog,5113,1,L"4") && comboHasText(dialog,5113,2,L"8") &&
            comboHasText(dialog,5140,0,L"탐색기 설정 따르기") && comboHasText(dialog,5140,1,L"항상 표시") &&
            comboHasText(dialog,5140,2,L"항상 숨김") && comboHasText(dialog,5148,0,L"1단계") &&
            comboHasText(dialog,5148,1,L"2단계") && SendMessageW(GetDlgItem(dialog,5148),CB_GETCOUNT,0,0)==2;
        fontListCorrect=comboHasText(dialog,5111,0,L"── 고정폭 글꼴 ──") &&
            comboHasText(dialog,5111,1,L"Consolas") &&
            fontChoice(dialog,L"Courier New")>=0 &&
            GetWindowTextLengthW(GetDlgItem(dialog,5135))>0 &&
            SendMessageW(GetDlgItem(dialog,5135),WM_GETFONT,0,0)!=0;
        SendMessageW(dialog,WM_COMMAND,5102,0);
        categoryHidden=!IsWindowVisible(GetDlgItem(dialog,5110)) && IsWindowVisible(GetDlgItem(dialog,5148));
        SendMessageW(GetDlgItem(dialog,5148),CB_SETCURSEL,1,0);
        SendMessageW(dialog,WM_COMMAND,5101,0);
        SendMessageW(GetDlgItem(dialog,5136),CB_SETCURSEL,1,0);
        SendMessageW(GetDlgItem(dialog,5111),CB_SETCURSEL,fontChoice(dialog,L"Courier New"),0);
        SendMessageW(GetDlgItem(dialog,5112),CB_SETCURSEL,10,0);
        SendMessageW(GetDlgItem(dialog,5113),CB_SETCURSEL,0,0);
        SendMessageW(dialog,WM_COMMAND,5114,0);
        SendMessageW(dialog,WM_COMMAND,5115,0);
        SendMessageW(dialog,WM_COMMAND,5117,0);
        SendMessageW(dialog,WM_COMMAND,5118,0);
        PostMessageW(dialog,WM_COMMAND,5116,0);
        PostMessageW(dialog,WM_COMMAND,IDCANCEL,0);
    });
    showSettingsDialog(window); apply.join();
    if(!categoryHidden || !lightPalette || !comboTextCorrect || !fontListCorrect || !dark || editorFontName!="Courier New" || editorFontSize!=18 || editorTabWidth!=2 ||
       !editorUseSpaces || editorWrap || localGraphDepth!=2 || automaticUpdatesEnabled() ||
       sci(documents[active].edit,SCI_GETTABWIDTH)!=2 || sci(documents[active].edit,SCI_GETUSETABS)!=0 ||
       sci(documents[active].edit,SCI_GETWRAPMODE)!=SC_WRAP_NONE) return 3;
    dark=false; editorFontName="Consolas"; editorFontSize=14; editorTabWidth=4; editorUseSpaces=false; editorWrap=true; localGraphDepth=1;
    loadSettings();
    if(!dark || editorFontName!="Courier New" || editorFontSize!=18 || editorTabWidth!=2 || !editorUseSpaces || editorWrap || localGraphDepth!=2 || !alwaysNewWindow || automaticUpdatesEnabled()) return 4;
    std::thread cancel([&] {
        HWND dialog=waitForSettingsDialog(); if(!dialog) return;
        auto nightBrush=reinterpret_cast<HBRUSH>(SendMessageW(dialog,WM_CTLCOLORDLG,0,0));
        LOGBRUSH nightColor{}; GetObjectW(nightBrush,sizeof(nightColor),&nightColor);
        darkPalette=nightColor.lbColor==RGB(28,28,28);
        SendMessageW(GetDlgItem(dialog,5110),CB_SETCURSEL,1,0);
        SendMessageW(GetDlgItem(dialog,5136),CB_SETCURSEL,0,0);
        SendMessageW(GetDlgItem(dialog,5111),CB_SETCURSEL,fontChoice(dialog,L"Consolas"),0);
        SendMessageW(GetDlgItem(dialog,5148),CB_SETCURSEL,0,0);
        SendMessageW(dialog,WM_COMMAND,5114,0);
        SendMessageW(dialog,WM_COMMAND,5117,0);
        SendMessageW(dialog,WM_COMMAND,5118,0);
        PostMessageW(dialog,WM_COMMAND,IDCANCEL,0);
    });
    showSettingsDialog(window); cancel.join();
    if(!darkPalette || !dark || editorFontName!="Courier New" || editorUseSpaces!=true || localGraphDepth!=2 || !alwaysNewWindow || automaticUpdatesEnabled()) return 5;
    loadSettings();
    if(!dark || editorFontName!="Courier New" || editorFontSize!=18 || editorTabWidth!=2 || !editorUseSpaces || editorWrap) return 6;
    std::thread confirm([] {
        HWND dialog=waitForSettingsDialog(); if(!dialog) return;
        SendMessageW(GetDlgItem(dialog,5112),CB_SETCURSEL,11,0);
        PostMessageW(dialog,WM_COMMAND,IDOK,0);
    });
    showSettingsDialog(window); confirm.join();
    if(editorFontSize!=19) return 7;
    editorFontSize=14; loadSettings();
    if(editorFontSize!=19) return 8;
    editorFontName="NativeNotesMissingFontForTest";
    saveSettings();
    loadSettings();
    if(editorFontName!="Consolas" || takeMissingFontNotice()!=L"NativeNotesMissingFontForTest") return 12;
    std::atomic<bool> fallbackChoice{false};
    std::thread fallback([&] {
        HWND dialog=waitForSettingsDialog(); if(!dialog) return;
        fallbackChoice=SendMessageW(GetDlgItem(dialog,5111),CB_GETCURSEL,0,0)==fontChoice(dialog,L"Consolas");
        PostMessageW(dialog,WM_COMMAND,IDCANCEL,0);
    });
    showSettingsDialog(window); fallback.join();
    if(!fallbackChoice) return 13;
    std::thread applyPreset([] {
        HWND dialog=waitForSettingsDialog(); if(!dialog) return;
        SendMessageW(GetDlgItem(dialog,5110),CB_SETCURSEL,4,0);
        SendMessageW(GetDlgItem(dialog,5136),CB_SETCURSEL,0,0);
        PostMessageW(dialog,WM_COMMAND,IDOK,0);
    });
    showSettingsDialog(window); applyPreset.join();
    if(themePreset!=ThemePreset::Sage || dark) return 14;
    themePreset=ThemePreset::Default; dark=true; loadSettings();
    if(themePreset!=ThemePreset::Sage || dark) return 15;
    for(int preset=0;preset<themePresetCount;++preset) for(bool night:{false,true}) {
        int oldPreset=static_cast<int>(themePreset),oldBrightness=dark?1:0;
        std::atomic<bool> checked=false;
        std::thread choices([&] {
            HWND dialog=waitForSettingsDialog(); if(!dialog) return;
            HWND theme=GetDlgItem(dialog,5110), brightness=GetDlgItem(dialog,5136);
            checked=SendMessageW(theme,CB_GETCOUNT,0,0)==themePresetCount &&
                    SendMessageW(brightness,CB_GETCOUNT,0,0)==2 &&
                    SendMessageW(theme,CB_GETCURSEL,0,0)==oldPreset &&
                    SendMessageW(brightness,CB_GETCURSEL,0,0)==oldBrightness && brightnessListVisible(brightness);
            SendMessageW(theme,CB_SETCURSEL,preset,0);
            SendMessageW(brightness,CB_SETCURSEL,night?1:0,0);
            PostMessageW(dialog,WM_COMMAND,IDOK,0);
        });
        showSettingsDialog(window); choices.join();
        if(!checked || static_cast<int>(themePreset)!=preset || dark!=night) return 16;
        SendMessageW(window,WM_COMMAND,ID_THEME,0); // Toolbar command.
        if(static_cast<int>(themePreset)!=preset || dark==night) return 17;
    }
    wchar_t viewer[32768]{}; GetModuleFileNameW(nullptr,viewer,32768);
    std::atomic<bool> viewerControls{false};
    std::thread chooseViewer([&] {
        HWND dialog=waitForSettingsDialog(); if(!dialog) return;
        SendMessageW(dialog,WM_COMMAND,5102,0);
        auto input=GetDlgItem(dialog,5150);
        viewerControls=IsWindowVisible(input) && IsWindowVisible(GetDlgItem(dialog,5152)) &&
            IsWindowVisible(GetDlgItem(dialog,5153)) && textInputOwnsShortcut(input,WM_KEYDOWN,'V',true,false);
        SetWindowTextW(input,viewer); PostMessageW(dialog,WM_COMMAND,IDOK,0);
    });
    showSettingsDialog(window); chooseViewer.join();
    if(!viewerControls || imageViewerPath!=viewer) return 18;
    imageViewerPath.clear(); loadSettings();
    if(imageViewerPath!=viewer) return 19;
    std::thread resetViewer([&] {
        HWND dialog=waitForSettingsDialog(); if(!dialog) return;
        SendMessageW(dialog,WM_COMMAND,5102,0);
        SendMessageW(dialog,WM_COMMAND,5153,0); PostMessageW(dialog,WM_COMMAND,IDOK,0);
    });
    showSettingsDialog(window); resetViewer.join(); loadSettings();
    if(!imageViewerPath.empty()) return 20;
    std::atomic<bool> languageControls{false};
    std::thread chooseLanguage([&] {
        HWND dialog=waitForSettingsDialog(); if(!dialog) return;
        HWND language=GetDlgItem(dialog,5137);
        languageControls=IsWindowVisible(language) && IsWindowVisible(GetDlgItem(dialog,5139)) &&
            SendMessageW(language,CB_GETCOUNT,0,0)==3 && SendMessageW(language,CB_GETCURSEL,0,0)==1 &&
            comboHasText(dialog,5137,0,L"시스템 기본값") && comboHasText(dialog,5137,1,L"한국어") &&
            comboHasText(dialog,5137,2,L"English");
        SendMessageW(dialog,WM_COMMAND,5102,0);
        languageControls=languageControls && !IsWindowVisible(language);
        SendMessageW(dialog,WM_COMMAND,5101,0);
        SendMessageW(language,CB_SETCURSEL,2,0);
        PostMessageW(dialog,WM_COMMAND,IDOK,0);
    });
    showSettingsDialog(window); chooseLanguage.join();
    if(!languageControls || displayLanguagePreference!=DisplayLanguage::English ||
       activeDisplayLanguage()!=DisplayLanguage::Korean) return 22;
    loadSettings();
    if(activeDisplayLanguage()!=DisplayLanguage::English || uiText(IDS_THEME_LIGHT)!=L"Light") return 23;
    std::atomic<bool> englishControls{false};
    std::thread cancelLanguage([&] {
        HWND dialog=waitForSettingsDialog(); if(!dialog) return;
        HWND language=GetDlgItem(dialog,5137);
        englishControls=SendMessageW(language,CB_GETCURSEL,0,0)==2 && comboHasText(dialog,5136,0,L"Light") &&
            comboHasText(dialog,5137,0,L"System default") && comboHasText(dialog,5137,1,L"Korean") &&
            visibleTextFits(dialog,{5101,5102,5103,5134,5120,5130,5110,5136,5131,5111,5135,5132,5112,5133,
                                 5113,5114,5115,5138,5137,5139,5118,5117,IDOK,IDCANCEL,5116});
        SendMessageW(dialog,WM_COMMAND,5102,0);
        englishControls=visibleTextFits(dialog,{5146,5140,5147,5141,5142,5143,5149,5148,5151,
                                             5150,5152,5153,5144}) && englishControls;
        SendMessageW(dialog,WM_COMMAND,5103,0);
        englishControls=visibleTextFits(dialog,{5160,5168,5161,5169,5162,5163,5164,5165,5166,5167}) && englishControls;
        SendMessageW(dialog,WM_COMMAND,5101,0);
        SendMessageW(language,CB_SETCURSEL,0,0);
        PostMessageW(dialog,WM_COMMAND,IDCANCEL,0);
    });
    showSettingsDialog(window); cancelLanguage.join();
    const bool passed=englishControls && displayLanguagePreference==DisplayLanguage::English;
    DestroyWindow(window);
    std::filesystem::remove_all(folder);
    return passed?0:24;
}
