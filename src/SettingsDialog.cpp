#define UNICODE
#define _UNICODE
#include "ThemePalette.h"
#include "SettingsDialog.h"
#include "AppState.h"
#include "SplitView.h"
#include "DialogAppearance.h"
#include "Theme.h"
#include "Toolbar.h"
#include "Documents.h"
#include "FileTree.h"
#include "Ids.h"
#include "MarkdownPreview.h"
#include "SettingsSession.h"
#include "StatusBar.h"
#include "TextUtil.h"
#include "ViewActions.h"
#include "NoteLinks.h"
#include "../resources/ThemeStrings.h"
#include "../resources/GraphStrings.h"
#include "LocalGraphPanel.h"
#include "ImageAttachments.h"
#include "../resources/ImageStrings.h"
#include "VaultSearch.h"
#include "WebSearch.h"
#include "FontCatalog.h"
#include "UiLanguage.h"
#include "SettingsTextLayout.h"
#include "../resources/SettingsUiStrings.h"
#include "UpdateCheck.h"
#include "StoreBuild.h"
#include "../resources/UpdateStrings.h"
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <uxtheme.h>
#include <filesystem>
#include <string>

namespace {
constexpr int ID_GENERAL=5101,ID_FILES=5102,ID_WEB=5103;
constexpr int ID_THEME_CHOICE=5110,ID_FONT_NAME=5111,ID_FONT_SIZE=5112,ID_TAB_SIZE=5113;
constexpr int ID_SPACES=5114,ID_WRAP=5115,ID_APPLY=5116;
constexpr int ID_NEW_WINDOW=5118,ID_AUTO_UPDATE=5117;
constexpr int ID_FONT_PREVIEW=5135;
constexpr int ID_THEME_BRIGHTNESS=5136;
constexpr int ID_DISPLAY_LANGUAGE=5137,ID_LANGUAGE_LABEL=5138,ID_LANGUAGE_RESTART=5139;
constexpr int ID_HEADING=5120;
constexpr int ID_HIDDEN_MODE=5140,ID_DEFAULT_FOLDER=5141,ID_BROWSE_FOLDER=5142,ID_CLEAR_FOLDER=5143;
constexpr int ID_DEFAULT_APP=5144,ID_APP_GUIDANCE=5145;
constexpr int ID_GRAPH_DEPTH=5148,ID_GRAPH_DEPTH_LABEL=5149;
constexpr int ID_IMAGE_VIEWER_PATH=5150,ID_IMAGE_VIEWER_LABEL=5151,ID_IMAGE_VIEWER_BROWSE=5152,ID_IMAGE_VIEWER_RESET=5153;
constexpr int ID_WEB_LIST=5160,ID_WEB_NAME=5161,ID_WEB_URL=5162,ID_WEB_ADD=5163;
constexpr int ID_WEB_UPDATE=5164,ID_WEB_DELETE=5165,ID_WEB_UP=5166,ID_WEB_DOWN=5167;

struct SettingsValues {
    bool dark{};
    ThemePreset preset{};
    std::wstring font;
    int fontSize{},tabSize{};
    bool spaces{},wrap{};
    HiddenItemsMode hiddenMode{HiddenItemsMode::FollowExplorer};
    std::wstring defaultFolder;
    std::vector<WebSearchSite> sites;
    int graphDepth=1;
    std::wstring imageViewer;
    DisplayLanguage displayLanguage{DisplayLanguage::System};
    bool automaticUpdates=true;
    bool newWindow=false;
};
struct DialogState {
    SettingsValues values;
    int category{};
    bool showAppGuidance{};
    int dpi{96};
    SettingsTextLayout textLayout;
    HFONT font{};
    HFONT previewFont{};
    std::vector<InstalledFont> fonts;
    std::vector<InstalledFont> fontChoices;
    int lastFontIndex{-1};
};

int scaled(const DialogState& state,int value) { return MulDiv(value,state.dpi,96); }
COLORREF background() { return themeColor(Tone::Chrome,dark?RGB(28,28,28):RGB(249,249,249),dark); }
COLORREF sidebarBackground() { return themeColor(Tone::Sidebar,dark?RGB(35,35,35):RGB(238,238,238),dark); }
COLORREF inputBackground() { return themeColor(Tone::Body,dark?RGB(42,42,42):RGB(255,255,255),dark); }
COLORREF foreground() { return themeColor(Tone::Text,dark?RGB(227,227,227):RGB(31,31,31),dark); }
HBRUSH presetBrush(HBRUSH (&brushes)[themePresetCount*2],COLORREF color) {
    auto& brush=brushes[static_cast<int>(themePreset)*2+dark];
    if(!brush) brush=CreateSolidBrush(color);
    return brush;
}
HBRUSH backgroundBrush() { static HBRUSH brushes[themePresetCount*2]{}; return presetBrush(brushes,background()); }
HBRUSH sidebarBrush() { static HBRUSH brushes[themePresetCount*2]{}; return presetBrush(brushes,sidebarBackground()); }
HBRUSH inputBrush() { static HBRUSH brushes[themePresetCount*2]{}; return presetBrush(brushes,inputBackground()); }

SettingsValues currentValues() {
    return {dark,themePreset,wideUtf8(editorFontName),editorFontSize,editorTabWidth,editorUseSpaces,editorWrap,
            hiddenItemsMode.load(),defaultSaveFolder,webSearchSites,localGraphDepth,imageViewerPath,displayLanguagePreference,automaticUpdatesEnabled(),alwaysNewWindow};
}

void setDialogTheme(HWND dialog) {
    themeOwnedDialogCaption(dialog,dark);
    for(int id:{ID_THEME_CHOICE,ID_THEME_BRIGHTNESS,ID_FONT_NAME,ID_FONT_SIZE,ID_TAB_SIZE,ID_HIDDEN_MODE,ID_DEFAULT_FOLDER,ID_WEB_LIST,ID_WEB_NAME,ID_WEB_URL,ID_GRAPH_DEPTH,ID_IMAGE_VIEWER_PATH,ID_DISPLAY_LANGUAGE})
        SetWindowTheme(GetDlgItem(dialog,id),dark?L"DarkMode_Explorer":L"Explorer",nullptr);
    RedrawWindow(dialog,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_ERASE|RDW_FRAME|RDW_UPDATENOW);
}

HWND addControl(HWND dialog,const wchar_t* cls,const wchar_t* label,int id,DWORD style,
                const DialogState& state,int x,int y,int width,int height,DWORD exStyle=0) {
    HWND control=CreateWindowExW(exStyle,cls,label,WS_CHILD|WS_VISIBLE|style,
        scaled(state,x),scaled(state,y),scaled(state,width),scaled(state,height),dialog,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
    if(control && state.font) SendMessageW(control,WM_SETFONT,reinterpret_cast<WPARAM>(state.font),TRUE);
    return control;
}

void showCategory(HWND dialog,DialogState& state,int category) {
    state.category=category;
    for(int id:{ID_GENERAL,ID_FILES,ID_WEB}) InvalidateRect(GetDlgItem(dialog,id),nullptr,TRUE);
    bool general=category==0;
    for(int id:{ID_THEME_CHOICE,ID_THEME_BRIGHTNESS,ID_FONT_NAME,ID_FONT_PREVIEW,ID_FONT_SIZE,ID_TAB_SIZE,ID_SPACES,ID_WRAP,5130,5131,5132,5133,
                ID_DISPLAY_LANGUAGE,ID_LANGUAGE_LABEL,ID_LANGUAGE_RESTART,ID_NEW_WINDOW,ID_AUTO_UPDATE})
        ShowWindow(GetDlgItem(dialog,id),general?SW_SHOW:SW_HIDE);
    for(int id:{ID_HIDDEN_MODE,ID_DEFAULT_FOLDER,ID_BROWSE_FOLDER,ID_CLEAR_FOLDER,ID_DEFAULT_APP,5146,5147,ID_GRAPH_DEPTH,ID_GRAPH_DEPTH_LABEL,
                ID_IMAGE_VIEWER_PATH,ID_IMAGE_VIEWER_LABEL,ID_IMAGE_VIEWER_BROWSE,ID_IMAGE_VIEWER_RESET})
        ShowWindow(GetDlgItem(dialog,id),category==1?SW_SHOW:SW_HIDE);
    ShowWindow(GetDlgItem(dialog,ID_APP_GUIDANCE),category==1 && state.showAppGuidance?SW_SHOW:SW_HIDE);
    for(int id:{ID_WEB_LIST,ID_WEB_NAME,ID_WEB_URL,ID_WEB_ADD,ID_WEB_UPDATE,ID_WEB_DELETE,ID_WEB_UP,ID_WEB_DOWN,5168,5169})
        ShowWindow(GetDlgItem(dialog,id),category==2?SW_SHOW:SW_HIDE);
    SetWindowTextW(GetDlgItem(dialog,ID_HEADING),category==0?tr(IDS_SETTINGS_GENERAL):category==1?tr(IDS_SETTINGS_FILES):tr(IDS_SETTINGS_WEB));
}

void updateFontPreview(HWND dialog,DialogState& state) {
    auto face=installedFontFace(state.fonts,state.values.font);
    if(face.empty()) return;
    HFONT font=CreateFontW(-MulDiv(11,state.dpi,72),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,face.c_str());
    if(!font) return;
    SendMessageW(GetDlgItem(dialog,ID_FONT_PREVIEW),WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
    if(state.previewFont) DeleteObject(state.previewFont);
    state.previewFont=font;
}

void refreshWebList(HWND dialog,const DialogState& state,int selection=-1) {
    HWND list=GetDlgItem(dialog,ID_WEB_LIST);
    SendMessageW(list,LB_RESETCONTENT,0,0);
    for(const auto& site:state.values.sites) {
        auto label=site.name+L"   —   "+site.url;
        SendMessageW(list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
    }
    if(selection>=0 && selection<static_cast<int>(state.values.sites.size()))
        SendMessageW(list,LB_SETCURSEL,selection,0);
}

std::wstring controlText(HWND dialog,int id) {
    HWND control=GetDlgItem(dialog,id);
    int length=GetWindowTextLengthW(control);
    std::wstring value(static_cast<size_t>(length)+1,L'\0');
    GetWindowTextW(control,value.data(),length+1);
    value.resize(static_cast<size_t>(length));
    return value;
}

void populateControls(HWND dialog,DialogState& state) {
    HWND theme=GetDlgItem(dialog,ID_THEME_CHOICE);
    for(UINT id:{IDS_THEME_DEFAULT,IDS_THEME_LAVENDER,IDS_THEME_PERIWINKLE,IDS_THEME_MAUVE,IDS_THEME_SAGE,IDS_THEME_WARMSAND})
        SendMessageW(theme,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(wikiUiText(id).c_str()));
    SendMessageW(theme,CB_SETCURSEL,static_cast<WPARAM>(state.values.preset),0);
    HWND brightness=GetDlgItem(dialog,ID_THEME_BRIGHTNESS);
    for(UINT id:{IDS_THEME_LIGHT,IDS_THEME_DARK})
        SendMessageW(brightness,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(wikiUiText(id).c_str()));
    SendMessageW(brightness,CB_SETCURSEL,state.values.dark?1:0,0);
    SendMessageW(brightness,CB_SETMINVISIBLE,2,0);
    HWND language=GetDlgItem(dialog,ID_DISPLAY_LANGUAGE);
    for(UINT id:{IDS_SETTINGS_LANGUAGE_SYSTEM,IDS_SETTINGS_LANGUAGE_KOREAN,IDS_SETTINGS_LANGUAGE_ENGLISH})
        SendMessageW(language,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(tr(id)));
    SendMessageW(language,CB_SETCURSEL,static_cast<WPARAM>(state.values.displayLanguage),0);
    SendMessageW(language,CB_SETMINVISIBLE,3,0);
    HWND font=GetDlgItem(dialog,ID_FONT_NAME);
    auto addFont=[&](const std::wstring& name,const std::wstring& face) {
        SendMessageW(font,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name.c_str()));
        state.fontChoices.push_back({name,face});
        if(!face.empty() && state.lastFontIndex<0 && _wcsicmp(face.c_str(),state.values.font.c_str())==0)
            state.lastFontIndex=static_cast<int>(state.fontChoices.size())-1;
    };
    addFont(tr(IDS_SETTINGS_FIXED_FONTS),L"");
    for(const auto& choice:preferredFixedFonts(state.fonts)) addFont(choice.name,choice.face);
    addFont(tr(IDS_SETTINGS_ALL_FONTS),L"");
    for(const auto& choice:state.fonts) addFont(choice.name,choice.face);
    // Installed font names are not limited by the translations. Let the
    // drop-down itself expand beyond the edit field for longer names.
    if(HDC dc=GetDC(dialog)) {
        int width=scaled(state,state.textLayout.comboWidth);
        for(const auto& choice:state.fontChoices)
            width=(std::max)(width,int(uiLayout::measure(dc,state.font,choice.name.c_str()).cx)+scaled(state,34));
        MONITORINFO monitor{sizeof(monitor)};
        if(GetMonitorInfoW(MonitorFromWindow(dialog,MONITOR_DEFAULTTONEAREST),&monitor))
            width=(std::min)(width,int(monitor.rcWork.right-monitor.rcWork.left));
        SendMessageW(font,CB_SETDROPPEDWIDTH,width,0);
        ReleaseDC(dialog,dc);
    }
    if(state.lastFontIndex>=0) SendMessageW(font,CB_SETCURSEL,state.lastFontIndex,0);
    updateFontPreview(dialog,state);
    HWND size=GetDlgItem(dialog,ID_FONT_SIZE);
    for(int value=8;value<=32;++value) {
        auto label=std::to_wstring(value);
        SendMessageW(size,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
    }
    SendMessageW(size,CB_SETCURSEL,state.values.fontSize-8,0);
    HWND tab=GetDlgItem(dialog,ID_TAB_SIZE);
    for(const wchar_t* option:{L"2",L"4",L"8"}) SendMessageW(tab,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(option));
    SendMessageW(tab,CB_SETCURSEL,state.values.tabSize==2?0:state.values.tabSize==8?2:1,0);
    HWND hidden=GetDlgItem(dialog,ID_HIDDEN_MODE);
    for(const wchar_t* option:{tr(IDS_SETTINGS_FOLLOW_EXPLORER),tr(IDS_SETTINGS_ALWAYS_SHOW),tr(IDS_SETTINGS_ALWAYS_HIDE)})
        SendMessageW(hidden,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(option));
    SendMessageW(hidden,CB_SETCURSEL,static_cast<int>(state.values.hiddenMode),0);
    HWND graphDepth=GetDlgItem(dialog,ID_GRAPH_DEPTH);
    for(auto id:{IDS_GRAPH_DEPTH_ONE,IDS_GRAPH_DEPTH_TWO})
        SendMessageW(graphDepth,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(wikiUiText(id).c_str()));
    SendMessageW(graphDepth,CB_SETCURSEL,state.values.graphDepth==2?1:0,0);
    SendMessageW(graphDepth,CB_SETMINVISIBLE,2,0);
    SetWindowTextW(GetDlgItem(dialog,ID_DEFAULT_FOLDER),state.values.defaultFolder.c_str());
    SetWindowTextW(GetDlgItem(dialog,ID_IMAGE_VIEWER_PATH),state.values.imageViewer.c_str());
    SendMessageW(GetDlgItem(dialog,ID_IMAGE_VIEWER_PATH),EM_SETCUEBANNER,FALSE,
                 reinterpret_cast<LPARAM>(wikiUiText(IDS_IMAGE_VIEWER_DEFAULT).c_str()));
    refreshWebList(dialog,state);
    showCategory(dialog,state,0);
}

bool readControls(HWND dialog,DialogState& state) {
    auto choice=SendMessageW(GetDlgItem(dialog,ID_THEME_CHOICE),CB_GETCURSEL,0,0);
    if(choice>=0 && choice<themePresetCount) state.values.preset=static_cast<ThemePreset>(choice);
    state.values.dark=SendMessageW(GetDlgItem(dialog,ID_THEME_BRIGHTNESS),CB_GETCURSEL,0,0)==1;
    auto language=SendMessageW(GetDlgItem(dialog,ID_DISPLAY_LANGUAGE),CB_GETCURSEL,0,0);
    if(language<0 || language>2) return false;
    state.values.displayLanguage=static_cast<DisplayLanguage>(language);
    int fontIndex=static_cast<int>(SendMessageW(GetDlgItem(dialog,ID_FONT_NAME),CB_GETCURSEL,0,0));
    if(fontIndex<0 || fontIndex>=static_cast<int>(state.fontChoices.size()) || state.fontChoices[fontIndex].face.empty()) {
        themedMessageBox(dialog,tr(IDS_SETTINGS_PICK_FONT),tr(IDS_SETTINGS_TITLE),MB_OK|MB_ICONWARNING);
        SetFocus(GetDlgItem(dialog,ID_FONT_NAME)); return false;
    }
    state.values.font=state.fontChoices[fontIndex].face;
    int size=static_cast<int>(SendMessageW(GetDlgItem(dialog,ID_FONT_SIZE),CB_GETCURSEL,0,0));
    int tab=static_cast<int>(SendMessageW(GetDlgItem(dialog,ID_TAB_SIZE),CB_GETCURSEL,0,0));
    if(size<0 || tab<0) return false;
    state.values.fontSize=size+8;
    state.values.tabSize=tab==0?2:tab==1?4:8;
    int hidden=static_cast<int>(SendMessageW(GetDlgItem(dialog,ID_HIDDEN_MODE),CB_GETCURSEL,0,0));
    if(hidden<0 || hidden>2) return false;
    state.values.hiddenMode=static_cast<HiddenItemsMode>(hidden);
    auto graphDepth=SendMessageW(GetDlgItem(dialog,ID_GRAPH_DEPTH),CB_GETCURSEL,0,0);
    if(graphDepth==0 || graphDepth==1) state.values.graphDepth=static_cast<int>(graphDepth)+1;
    HWND folderInput=GetDlgItem(dialog,ID_DEFAULT_FOLDER);
    int length=GetWindowTextLengthW(folderInput);
    std::wstring folder(static_cast<size_t>(length)+1,L'\0');
    GetWindowTextW(folderInput,folder.data(),length+1); folder.resize(static_cast<size_t>(length));
    state.values.defaultFolder=std::move(folder);
    std::error_code error;
    if(!state.values.defaultFolder.empty() && !std::filesystem::is_directory(state.values.defaultFolder,error)) {
        themedMessageBox(dialog,tr(IDS_SETTINGS_FOLDER_INVALID),tr(IDS_SETTINGS_TITLE),MB_OK|MB_ICONWARNING);
        showCategory(dialog,state,1); return false;
    }
    state.values.imageViewer=controlText(dialog,ID_IMAGE_VIEWER_PATH);
    if(!validImageViewerPath(state.values.imageViewer)) {
        themedMessageBox(dialog,wikiUiText(IDS_IMAGE_VIEWER_INVALID).c_str(),wikiUiText(IDS_IMAGE_VIEWER).c_str(),MB_OK|MB_ICONWARNING);
        showCategory(dialog,state,1); SetFocus(GetDlgItem(dialog,ID_IMAGE_VIEWER_PATH)); return false;
    }
    return true;
}

std::wstring browseImageViewer(HWND owner,const std::wstring& initial) {
    wchar_t buffer[32768]{};
    if(initial.size()<std::size(buffer)) wcscpy_s(buffer,initial.c_str());
    auto filter=wikiUiText(IDS_IMAGE_VIEWER_PROGRAMS);
    filter.append(1,L'\0'); filter+=L"*.exe"; filter.append(2,L'\0');
    auto title=wikiUiText(IDS_IMAGE_VIEWER_PICK);
    OPENFILENAMEW picker{}; picker.lStructSize=sizeof(picker); picker.hwndOwner=owner;
    picker.lpstrFilter=filter.c_str(); picker.lpstrFile=buffer; picker.nMaxFile=static_cast<DWORD>(std::size(buffer));
    picker.lpstrTitle=title.c_str(); picker.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&picker)?std::wstring(buffer):std::wstring{};
}

std::wstring browseFolder(HWND owner,const std::wstring& initial) {
    HRESULT initialized=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    IFileOpenDialog* picker=nullptr;
    std::wstring result;
    if(SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&picker)))) {
        DWORD options=0;
        if(SUCCEEDED(picker->GetOptions(&options))) picker->SetOptions(options|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM);
        if(!initial.empty()) {
            IShellItem* initialItem=nullptr;
            if(SUCCEEDED(SHCreateItemFromParsingName(initial.c_str(),nullptr,IID_PPV_ARGS(&initialItem)))) {
                picker->SetFolder(initialItem); initialItem->Release();
            }
        }
        if(SUCCEEDED(picker->Show(owner))) {
            IShellItem* selected=nullptr;
            if(SUCCEEDED(picker->GetResult(&selected))) {
                PWSTR path=nullptr;
                if(SUCCEEDED(selected->GetDisplayName(SIGDN_FILESYSPATH,&path))) {
                    result=path; CoTaskMemFree(path);
                }
                selected->Release();
            }
        }
        picker->Release();
    }
    if(SUCCEEDED(initialized)) CoUninitialize();
    return result;
}

void applyValues(HWND dialog,DialogState& state) {
    bool themeChanged=dark!=state.values.dark || themePreset!=state.values.preset;
    bool fontSizeChanged=editorFontSize!=state.values.fontSize;
    bool wrapChanged=editorWrap!=state.values.wrap;
    bool graphDepthChanged=localGraphDepth!=state.values.graphDepth;
    localGraphDepth=state.values.graphDepth;
    editorFontName=utf8(state.values.font);
    editorFontSize=state.values.fontSize;
    editorTabWidth=state.values.tabSize;
    editorUseSpaces=state.values.spaces;
    editorWrap=state.values.wrap;
    alwaysNewWindow=state.values.newWindow;
    bool hiddenChanged=hiddenItemsMode.load()!=state.values.hiddenMode;
    hiddenItemsMode.store(state.values.hiddenMode);
    defaultSaveFolder=state.values.defaultFolder;
    webSearchSites=state.values.sites;
    saveWebSearchSites();
    if(themeChanged) applyThemeSelection(mainWindow,state.values.preset,state.values.dark);
    else {
        for(auto& document:documents) themeEditor(document.edit,document.readMode);
        if(splitViewEnabled()) refreshSplitReaders(fontSizeChanged);
        else if(readMode && wrapChanged) updatePreviewKeepingPosition();
        else if(readMode && fontSizeChanged) zoomPreviewKeepingPosition();
        saveSettings();
    }
    updateViewOptionMenus(mainWindow);
    updateToolbarTooltips();
    if(toolbar) InvalidateRect(toolbar,nullptr,FALSE);
    updateStatus();
    if(hiddenChanged) {
        if(tree) refreshTree();
        if(vaultSearchVisible()) scheduleVaultSearch();
    }
    if(graphDepthChanged) refreshLocalGraph(true);
    setDialogTheme(dialog);
}

void drawButton(const DRAWITEMSTRUCT& item,const DialogState& state) {
    int id=static_cast<int>(item.CtlID);
    bool category=id>=ID_GENERAL && id<=ID_WEB;
    bool checkbox=id==ID_SPACES || id==ID_WRAP || id==ID_NEW_WINDOW || id==ID_AUTO_UPDATE;
    bool selected=category && id-ID_GENERAL==state.category;
    bool pressed=(item.itemState&ODS_SELECTED)!=0;
    COLORREF fill=category?(selected?(themeColor(Tone::Selection,dark?RGB(49,69,88):RGB(218,233,245),dark)):sidebarBackground())
        :(pressed?themeColor(Tone::Hover,dark?RGB(66,66,66):RGB(218,218,218)):themeColor(Tone::Surface,dark?RGB(43,43,43):RGB(255,255,255)));
    HBRUSH brush=CreateSolidBrush(fill); FillRect(item.hDC,&item.rcItem,brush); DeleteObject(brush);
    if(!category && !checkbox) {
        HPEN border=CreatePen(PS_SOLID,1,themeColor(Tone::Border,dark?RGB(85,85,85):RGB(190,190,190),dark));
        HGDIOBJ old=SelectObject(item.hDC,border); HGDIOBJ oldBrush=SelectObject(item.hDC,GetStockObject(NULL_BRUSH));
        Rectangle(item.hDC,item.rcItem.left,item.rcItem.top,item.rcItem.right,item.rcItem.bottom);
        SelectObject(item.hDC,oldBrush); SelectObject(item.hDC,old); DeleteObject(border);
    }
    RECT text=item.rcItem;
    if(checkbox) {
        RECT box{text.left+scaled(state,5),text.top+scaled(state,7),text.left+scaled(state,21),text.top+scaled(state,23)};
        HPEN pen=CreatePen(PS_SOLID,1,themeColor(Tone::Muted,dark?RGB(145,145,145):RGB(95,95,95),dark));
        HGDIOBJ old=SelectObject(item.hDC,pen); HGDIOBJ oldBrush=SelectObject(item.hDC,GetStockObject(NULL_BRUSH));
        Rectangle(item.hDC,box.left,box.top,box.right,box.bottom);
        SelectObject(item.hDC,oldBrush); SelectObject(item.hDC,old); DeleteObject(pen);
        if((id==ID_SPACES?state.values.spaces:id==ID_WRAP?state.values.wrap:id==ID_NEW_WINDOW?state.values.newWindow:state.values.automaticUpdates)) {
            HPEN mark=CreatePen(PS_SOLID,scaled(state,2),themeColor(Tone::Link,dark?RGB(145,196,234):RGB(31,100,158),dark));
            HGDIOBJ previous=SelectObject(item.hDC,mark);
            MoveToEx(item.hDC,box.left+scaled(state,3),box.top+scaled(state,8),nullptr);
            LineTo(item.hDC,box.left+scaled(state,7),box.top+scaled(state,12));
            LineTo(item.hDC,box.left+scaled(state,13),box.top+scaled(state,4));
            SelectObject(item.hDC,previous); DeleteObject(mark);
        }
        text.left+=scaled(state,31);
    } else if(category) text.left+=scaled(state,17);
    SetBkMode(item.hDC,TRANSPARENT); SetTextColor(item.hDC,foreground());
    HFONT old=reinterpret_cast<HFONT>(SelectObject(item.hDC,state.font));
    wchar_t label[80]{}; GetWindowTextW(item.hwndItem,label,80);
    DrawTextW(item.hDC,label,-1,&text,DT_SINGLELINE|DT_VCENTER|(category||checkbox?DT_LEFT:DT_CENTER));
    SelectObject(item.hDC,old);
    if((item.itemState&ODS_FOCUS) && !(item.itemState&ODS_NOFOCUSRECT)) {
        auto focus=item.rcItem; InflateRect(&focus,-3,-3);
        drawThemedFocusRect(item.hDC,focus,dark);
    }
}

INT_PTR CALLBACK settingsProc(HWND dialog,UINT message,WPARAM w,LPARAM l) {
    auto* state=reinterpret_cast<DialogState*>(GetWindowLongPtrW(dialog,DWLP_USER));
    if(message==WM_INITDIALOG) {
        state=reinterpret_cast<DialogState*>(l);
        SetWindowLongPtrW(dialog,DWLP_USER,reinterpret_cast<LONG_PTR>(state));
        SetWindowTextW(dialog,tr(IDS_SETTINGS_CAPTION));
        state->dpi=GetDpiForWindow(dialog); if(state->dpi<=0) state->dpi=96;
        state->font=CreateFontW(-MulDiv(10,state->dpi,72),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        HDC dc=GetDC(dialog);
        if(dc) { state->textLayout=settingsTextLayout(dc,state->font,state->dpi); ReleaseDC(dialog,dc); }
        const auto& sizing=state->textLayout;
        const int left=sizing.left(),field=sizing.field(),right=sizing.right(),body=sizing.bodyWidth;
        auto resizeAndCenter=[&] {
            RECT outer{0,0,scaled(*state,sizing.windowWidth()),scaled(*state,sizing.windowHeight())};
            AdjustWindowRectExForDpi(&outer,GetWindowLongW(dialog,GWL_STYLE),FALSE,GetWindowLongW(dialog,GWL_EXSTYLE),state->dpi);
            RECT owner{}; GetWindowRect(GetParent(dialog),&owner);
            int width=outer.right-outer.left,height=outer.bottom-outer.top;
            SetWindowPos(dialog,nullptr,(owner.left+owner.right-width)/2,(owner.top+owner.bottom-height)/2,width,height,SWP_NOZORDER);
        };
        resizeAndCenter();
        // Native owner-drawn combos include theme margins beyond the
        // item height provided by WM_MEASUREITEM.
        auto closedComboHeight=[&](HWND combo) {
            RECT actual{}; GetWindowRect(combo,&actual);
            return uiLayout::logical(actual.bottom-actual.top,state->dpi);
        };
        for(auto category:{std::pair{ID_GENERAL,tr(IDS_SETTINGS_GENERAL)},std::pair{ID_FILES,tr(IDS_SETTINGS_FILES)},std::pair{ID_WEB,tr(IDS_SETTINGS_WEB)}})
            addControl(dialog,L"BUTTON",category.second,category.first,BS_OWNERDRAW|WS_TABSTOP,*state,8,67+(category.first-ID_GENERAL)*45,sizing.sidebar-20,40);
        addControl(dialog,L"STATIC",tr(IDS_SETTINGS_TITLE),5134,0,*state,20,16,sizing.sidebar-34,31);
        addControl(dialog,L"STATIC",tr(IDS_SETTINGS_GENERAL),ID_HEADING,0,*state,left,22,body,34);
        addControl(dialog,L"LISTBOX",L"",ID_WEB_LIST,LBS_NOTIFY|WS_TABSTOP|WS_VSCROLL|LBS_NOINTEGRALHEIGHT|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS,*state,left,67,body,137,WS_EX_CLIENTEDGE);
        addControl(dialog,L"STATIC",tr(IDS_SETTINGS_SITE_NAME),5168,0,*state,left,208,body,22);
        addControl(dialog,L"EDIT",L"",ID_WEB_NAME,ES_AUTOHSCROLL|WS_TABSTOP,*state,left,232,body,27,WS_EX_CLIENTEDGE);
        addControl(dialog,L"STATIC",tr(IDS_SETTINGS_SEARCH_URL),5169,0,*state,left,261,body,22);
        addControl(dialog,L"EDIT",L"",ID_WEB_URL,ES_AUTOHSCROLL|WS_TABSTOP,*state,left,285,body,27,WS_EX_CLIENTEDGE);
        int webX=left;
        const UINT webStrings[]{IDS_SETTINGS_ADD,IDS_SETTINGS_UPDATE,IDS_SETTINGS_DELETE,IDS_SETTINGS_UP,IDS_SETTINGS_DOWN};
        for(int i=0;i<5;++i) {
            if(i==3) webX=right-sizing.webButtons[3]-sizing.webButtons[4]-8;
            addControl(dialog,L"BUTTON",tr(webStrings[i]),ID_WEB_ADD+i,BS_OWNERDRAW|WS_TABSTOP,*state,webX,326,sizing.webButtons[i],32);
            webX+=sizing.webButtons[i]+8;
        }
        addControl(dialog,L"STATIC",tr(IDS_SETTINGS_THEME),5130,0,*state,left,75,sizing.labelSpan-10,24);
        addControl(dialog,L"COMBOBOX",L"",ID_THEME_CHOICE,CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_TABSTOP|WS_VSCROLL,*state,field,69,sizing.themeWidth,210);
        addControl(dialog,L"COMBOBOX",L"",ID_THEME_BRIGHTNESS,CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_TABSTOP|WS_VSCROLL,*state,field+sizing.themeWidth+10,69,sizing.brightnessWidth,144);
        addControl(dialog,L"STATIC",tr(IDS_SETTINGS_FONT),5131,0,*state,left,132,sizing.labelSpan-10,24);
        const auto fontCombo=addControl(dialog,L"COMBOBOX",L"",ID_FONT_NAME,CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_TABSTOP|WS_VSCROLL,*state,field,126,sizing.comboWidth,220);
        SetWindowTheme(fontCombo,dark?L"DarkMode_Explorer":L"Explorer",nullptr);
        const int sampleY=(std::max)(159,126+closedComboHeight(fontCombo)+3);
        const int generalShift=(std::max)(0,sampleY+24+3-183);
        addControl(dialog,L"STATIC",tr(IDS_SETTINGS_FONT_SAMPLE),ID_FONT_PREVIEW,0,*state,field,sampleY,sizing.comboWidth,24);
        addControl(dialog,L"STATIC",tr(IDS_SETTINGS_SIZE),5132,0,*state,left,189+generalShift,sizing.labelSpan-10,24);
        addControl(dialog,L"COMBOBOX",L"",ID_FONT_SIZE,CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_TABSTOP|WS_VSCROLL,*state,field,183+generalShift,120,210);
        addControl(dialog,L"STATIC",tr(IDS_SETTINGS_TAB_SIZE),5133,0,*state,left,246+generalShift,sizing.labelSpan-10,24);
        addControl(dialog,L"COMBOBOX",L"",ID_TAB_SIZE,CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_TABSTOP,*state,field,240+generalShift,120,120);
        addControl(dialog,L"BUTTON",tr(IDS_SETTINGS_SPACES),ID_SPACES,BS_OWNERDRAW|WS_TABSTOP,*state,left,298+generalShift,sizing.checkboxWidth,32);
        addControl(dialog,L"BUTTON",tr(IDS_SETTINGS_WRAP),ID_WRAP,BS_OWNERDRAW|WS_TABSTOP,*state,left,337+generalShift,sizing.checkboxWidth,32);
        addControl(dialog,L"STATIC",tr(IDS_SETTINGS_DISPLAY_LANGUAGE),ID_LANGUAGE_LABEL,0,*state,left,380+generalShift,sizing.labelSpan-10,24);
        const auto languageCombo=addControl(dialog,L"COMBOBOX",L"",ID_DISPLAY_LANGUAGE,CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_TABSTOP|WS_VSCROLL,*state,field,374+generalShift,sizing.comboWidth,140);
        SetWindowTheme(languageCombo,dark?L"DarkMode_Explorer":L"Explorer",nullptr);
        const int restartY=(std::max)(414,374+closedComboHeight(languageCombo)+4)+generalShift;
        addControl(dialog,L"STATIC",tr(IDS_SETTINGS_LANGUAGE_RESTART),ID_LANGUAGE_RESTART,0,*state,left,restartY,body,sizing.restartHeight);
        const int windowY=restartY+sizing.restartHeight+5;
        addControl(dialog,L"BUTTON",tr(IDS_SETTINGS_NEW_WINDOW),ID_NEW_WINDOW,BS_OWNERDRAW|WS_TABSTOP,*state,left,windowY,sizing.checkboxWidth,32);
        const int automaticY=windowY+39;
        if constexpr(!storeBuild) addControl(dialog,L"BUTTON",tr(IDS_UPDATE_AUTOMATIC),ID_AUTO_UPDATE,BS_OWNERDRAW|WS_TABSTOP,*state,left,automaticY,sizing.checkboxWidth,32);
        state->textLayout.footerTop=(std::max)(sizing.footerTop,automaticY+(storeBuild?2:39));
        addControl(dialog,L"STATIC",tr(IDS_SETTINGS_HIDDEN),5146,0,*state,left,78,sizing.labelSpan-10,24);
        addControl(dialog,L"COMBOBOX",L"",ID_HIDDEN_MODE,CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_TABSTOP,*state,field,72,sizing.comboWidth,150);
        addControl(dialog,L"STATIC",tr(IDS_SETTINGS_DEFAULT_FOLDER),5147,0,*state,left,137,body,24);
        addControl(dialog,L"EDIT",L"",ID_DEFAULT_FOLDER,ES_AUTOHSCROLL|WS_TABSTOP,*state,left,169,body-sizing.folderButton-8,30,WS_EX_CLIENTEDGE);
        addControl(dialog,L"BUTTON",tr(IDS_SETTINGS_BROWSE),ID_BROWSE_FOLDER,BS_OWNERDRAW|WS_TABSTOP,*state,right-sizing.folderButton,169,sizing.folderButton,30);
        addControl(dialog,L"BUTTON",tr(IDS_SETTINGS_CLEAR),ID_CLEAR_FOLDER,BS_OWNERDRAW|WS_TABSTOP,*state,right-sizing.folderButton,208,sizing.folderButton,30);
        addControl(dialog,L"STATIC",wikiUiText(IDS_GRAPH_DEPTH).c_str(),ID_GRAPH_DEPTH_LABEL,0,*state,left,219,sizing.labelSpan-10,24);
        addControl(dialog,L"COMBOBOX",L"",ID_GRAPH_DEPTH,CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_TABSTOP|WS_VSCROLL,*state,field,212,(std::min)(150,body-sizing.folderButton-sizing.labelSpan-16),110);
        addControl(dialog,L"STATIC",wikiUiText(IDS_IMAGE_VIEWER).c_str(),ID_IMAGE_VIEWER_LABEL,0,*state,left,263,body,21);
        addControl(dialog,L"EDIT",L"",ID_IMAGE_VIEWER_PATH,ES_AUTOHSCROLL|WS_TABSTOP,*state,left,287,body-sizing.imageBrowse-sizing.imageReset-16,30,WS_EX_CLIENTEDGE);
        addControl(dialog,L"BUTTON",wikiUiText(IDS_IMAGE_VIEWER_BROWSE).c_str(),ID_IMAGE_VIEWER_BROWSE,BS_OWNERDRAW|WS_TABSTOP,*state,right-sizing.imageReset-sizing.imageBrowse-8,287,sizing.imageBrowse,30);
        addControl(dialog,L"BUTTON",wikiUiText(IDS_IMAGE_VIEWER_RESET).c_str(),ID_IMAGE_VIEWER_RESET,BS_OWNERDRAW|WS_TABSTOP,*state,right-sizing.imageReset,287,sizing.imageReset,30);
        addControl(dialog,L"BUTTON",tr(IDS_SETTINGS_DEFAULT_APP),ID_DEFAULT_APP,BS_OWNERDRAW|WS_TABSTOP,*state,left,320,sizing.defaultApp,26);
        addControl(dialog,L"STATIC",tr(IDS_SETTINGS_DEFAULT_GUIDANCE),
                   ID_APP_GUIDANCE,0,*state,left,348,body,sizing.guidanceHeight);
        const int footerY=sizing.footerTop+13,button=sizing.footerButton;
        addControl(dialog,L"BUTTON",tr(IDS_SETTINGS_OK),IDOK,BS_OWNERDRAW|WS_TABSTOP,*state,right-3-button*3-16,footerY,button,32);
        addControl(dialog,L"BUTTON",tr(IDS_SETTINGS_CANCEL),IDCANCEL,BS_OWNERDRAW|WS_TABSTOP,*state,right-3-button*2-8,footerY,button,32);
        addControl(dialog,L"BUTTON",tr(IDS_SETTINGS_APPLY),ID_APPLY,BS_OWNERDRAW|WS_TABSTOP,*state,right-3-button,footerY,button,32);
        resizeAndCenter();
        SendMessageW(dialog,DM_SETDEFID,IDOK,0);
        populateControls(dialog,*state); setDialogTheme(dialog);
        return TRUE;
    }
    if(message==WM_CTLCOLORDLG) return reinterpret_cast<INT_PTR>(backgroundBrush());
    if(message==WM_CTLCOLORSTATIC || message==WM_CTLCOLOREDIT || message==WM_CTLCOLORLISTBOX) {
        HDC dc=reinterpret_cast<HDC>(w); bool input=message!=WM_CTLCOLORSTATIC;
        int controlId=GetDlgCtrlID(reinterpret_cast<HWND>(l));
        bool sidebar=!input && controlId==5134;
        if(controlId==ID_DEFAULT_FOLDER || controlId==ID_WEB_NAME || controlId==ID_WEB_URL || controlId==ID_WEB_LIST || controlId==ID_IMAGE_VIEWER_PATH) input=true;
        SetTextColor(dc,foreground()); SetBkColor(dc,input?inputBackground():sidebar?sidebarBackground():background());
        return reinterpret_cast<INT_PTR>(input?inputBrush():sidebar?sidebarBrush():backgroundBrush());
    }
    if(message==WM_MEASUREITEM && state) {
        auto* measure=reinterpret_cast<MEASUREITEMSTRUCT*>(l);
        if(measure->CtlType==ODT_COMBOBOX) { measure->itemHeight=scaled(*state,28); return TRUE; }
        if(measure->CtlID==ID_WEB_LIST) { measure->itemHeight=scaled(*state,23); return TRUE; }
    }
    if(message==WM_DRAWITEM && state) {
        auto* item=reinterpret_cast<DRAWITEMSTRUCT*>(l);
        if(item->CtlType==ODT_BUTTON) { drawButton(*item,*state); return TRUE; }
        if(item->CtlType==ODT_COMBOBOX || item->CtlID==ID_WEB_LIST) {
            const bool combo=item->CtlType==ODT_COMBOBOX;
            bool selected=(item->itemState&ODS_SELECTED)!=0 && (item->itemState&ODS_COMBOBOXEDIT)==0;
            HBRUSH brush=CreateSolidBrush(selected?(themeColor(Tone::Selection,dark?RGB(49,69,88):RGB(218,233,245),dark)):inputBackground());
            FillRect(item->hDC,&item->rcItem,brush); DeleteObject(brush);
            if(item->itemID!=static_cast<UINT>(-1)) {
                auto length=SendMessageW(item->hwndItem,combo?CB_GETLBTEXTLEN:LB_GETTEXTLEN,item->itemID,0);
                if(length>=0) {
                    std::wstring value(static_cast<size_t>(length)+1,L'\0');
                    SendMessageW(item->hwndItem,combo?CB_GETLBTEXT:LB_GETTEXT,item->itemID,reinterpret_cast<LPARAM>(value.data()));
                    RECT text=item->rcItem; text.left+=scaled(*state,9);
                    SetBkMode(item->hDC,TRANSPARENT); SetTextColor(item->hDC,foreground());
                    HFONT previous=reinterpret_cast<HFONT>(SelectObject(item->hDC,state->font));
                    DrawTextW(item->hDC,value.c_str(),-1,&text,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
                    SelectObject(item->hDC,previous);
                }
            }
            if((item->itemState&ODS_FOCUS) && !(item->itemState&ODS_NOFOCUSRECT))
                drawThemedFocusRect(item->hDC,item->rcItem,dark);
            return TRUE;
        }
    }
    if(message==WM_ERASEBKGND && state) {
        HDC dc=reinterpret_cast<HDC>(w); RECT area{}; GetClientRect(dialog,&area);
        FillRect(dc,&area,backgroundBrush());
        RECT side{0,0,scaled(*state,state->textLayout.sidebar),area.bottom};
        HBRUSH brush=CreateSolidBrush(sidebarBackground()); FillRect(dc,&side,brush); DeleteObject(brush);
        HPEN line=CreatePen(PS_SOLID,1,themeColor(Tone::Border,dark?RGB(57,57,57):RGB(211,211,211),dark));
        HGDIOBJ old=SelectObject(dc,line);
        MoveToEx(dc,side.right,0,nullptr); LineTo(dc,side.right,area.bottom);
        MoveToEx(dc,side.right,scaled(*state,state->textLayout.footerTop),nullptr);
        LineTo(dc,area.right,scaled(*state,state->textLayout.footerTop));
        SelectObject(dc,old); DeleteObject(line); return TRUE;
    }
    if(message==WM_COMMAND && state) {
        int id=LOWORD(w);
        if(id==ID_FONT_NAME && HIWORD(w)==CBN_SELCHANGE) {
            int index=static_cast<int>(SendMessageW(GetDlgItem(dialog,ID_FONT_NAME),CB_GETCURSEL,0,0));
            if(index>=0 && index<static_cast<int>(state->fontChoices.size())) {
                if(state->fontChoices[index].face.empty())
                    SendMessageW(GetDlgItem(dialog,ID_FONT_NAME),CB_SETCURSEL,state->lastFontIndex,0);
                else {
                    state->lastFontIndex=index;
                    state->values.font=state->fontChoices[index].face;
                    updateFontPreview(dialog,*state);
                }
            }
            return TRUE;
        }
        if(id==ID_WEB_LIST && HIWORD(w)==LBN_SELCHANGE) {
            int index=static_cast<int>(SendMessageW(GetDlgItem(dialog,ID_WEB_LIST),LB_GETCURSEL,0,0));
            if(index>=0 && index<static_cast<int>(state->values.sites.size())) {
                const auto& site=state->values.sites[index];
                SetWindowTextW(GetDlgItem(dialog,ID_WEB_NAME),site.name.c_str());
                SetWindowTextW(GetDlgItem(dialog,ID_WEB_URL),site.url.c_str());
            }
            return TRUE;
        }
        if(id>=ID_WEB_ADD && id<=ID_WEB_DOWN) {
            int index=static_cast<int>(SendMessageW(GetDlgItem(dialog,ID_WEB_LIST),LB_GETCURSEL,0,0));
            auto& sites=state->values.sites;
            if(id==ID_WEB_ADD || id==ID_WEB_UPDATE) {
                WebSearchSite site{controlText(dialog,ID_WEB_NAME),controlText(dialog,ID_WEB_URL)};
                if(!validWebSearchSite(site)) {
                    themedMessageBox(dialog,tr(IDS_SETTINGS_SITE_INVALID),tr(IDS_SETTINGS_WEB),MB_OK|MB_ICONWARNING);
                    return TRUE;
                }
                if(id==ID_WEB_ADD) { if(sites.size()>=100) return TRUE; sites.push_back(std::move(site)); index=static_cast<int>(sites.size())-1; }
                else if(index>=0 && index<static_cast<int>(sites.size())) sites[index]=std::move(site);
            } else if(index>=0 && index<static_cast<int>(sites.size())) {
                if(id==ID_WEB_DELETE) { sites.erase(sites.begin()+index); if(index>=static_cast<int>(sites.size())) --index; }
                else if(id==ID_WEB_UP && index>0) { std::swap(sites[index],sites[index-1]); --index; }
                else if(id==ID_WEB_DOWN && index+1<static_cast<int>(sites.size())) { std::swap(sites[index],sites[index+1]); ++index; }
            }
            refreshWebList(dialog,*state,index);
            return TRUE;
        }
        if(id>=ID_GENERAL && id<=ID_WEB) { showCategory(dialog,*state,id-ID_GENERAL); return TRUE; }
        if(id==ID_SPACES || id==ID_WRAP || id==ID_NEW_WINDOW || id==ID_AUTO_UPDATE) {
            bool& value=id==ID_SPACES?state->values.spaces:id==ID_WRAP?state->values.wrap:id==ID_NEW_WINDOW?state->values.newWindow:state->values.automaticUpdates;
            value=!value; InvalidateRect(GetDlgItem(dialog,id),nullptr,TRUE); return TRUE;
        }
        if(id==ID_BROWSE_FOLDER) {
            auto initial=state->values.defaultFolder.empty()?lastSaveFolder:state->values.defaultFolder;
            if(initial.empty()) initial=rootFolder;
            auto selected=browseFolder(dialog,initial);
            if(!selected.empty()) {
                state->values.defaultFolder=selected;
                SetWindowTextW(GetDlgItem(dialog,ID_DEFAULT_FOLDER),selected.c_str());
            }
            return TRUE;
        }
        if(id==ID_CLEAR_FOLDER) {
            state->values.defaultFolder.clear(); SetWindowTextW(GetDlgItem(dialog,ID_DEFAULT_FOLDER),L""); return TRUE;
        }
        if(id==ID_IMAGE_VIEWER_BROWSE) {
            auto selected=browseImageViewer(dialog,controlText(dialog,ID_IMAGE_VIEWER_PATH));
            if(!selected.empty()) SetWindowTextW(GetDlgItem(dialog,ID_IMAGE_VIEWER_PATH),selected.c_str());
            return TRUE;
        }
        if(id==ID_IMAGE_VIEWER_RESET) {
            SetWindowTextW(GetDlgItem(dialog,ID_IMAGE_VIEWER_PATH),L""); return TRUE;
        }
        if(id==ID_DEFAULT_APP) {
            if(openDefaultAppsSettings(dialog)) {
                // The guidance is about setup registration; a Store package is always registered.
                state->showAppGuidance=!storeBuild;
                ShowWindow(GetDlgItem(dialog,ID_APP_GUIDANCE),state->showAppGuidance?SW_SHOW:SW_HIDE);
            }
            return TRUE;
        }
        if(id==IDCANCEL) { EndDialog(dialog,IDCANCEL); return TRUE; }
        if(id==ID_APPLY || id==IDOK) {
            if(!readControls(dialog,*state)) return TRUE;
            if(!saveImageViewerSetting(state->values.imageViewer)) {
                themedMessageBox(dialog,wikiUiText(IDS_IMAGE_VIEWER_SAVE_FAILED).c_str(),wikiUiText(IDS_IMAGE_VIEWER).c_str(),MB_OK|MB_ICONWARNING);
                return TRUE;
            }
            if(state->values.displayLanguage!=displayLanguagePreference &&
               !saveDisplayLanguagePreference(state->values.displayLanguage)) {
                themedMessageBox(dialog,tr(IDS_SETTINGS_LANGUAGE_SAVE_FAILED),tr(IDS_SETTINGS_TITLE),MB_OK|MB_ICONWARNING);
                return TRUE;
            }
            if(!setAutomaticUpdatesEnabled(state->values.automaticUpdates)) {
                themedMessageBox(dialog,tr(IDS_UPDATE_SAVE_FAILED),tr(IDS_SETTINGS_TITLE),MB_OK|MB_ICONWARNING);
                return TRUE;
            }
            applyValues(dialog,*state);
            if(id==IDOK) EndDialog(dialog,IDOK);
            return TRUE;
        }
    }
    if(message==WM_NCDESTROY && state) {
        if(state->previewFont) { DeleteObject(state->previewFont); state->previewFont=nullptr; }
        if(state->font) { DeleteObject(state->font); state->font=nullptr; }
    }
    return FALSE;
}
}

bool openDefaultAppsSettings(HWND owner) {
    auto result=reinterpret_cast<INT_PTR>(ShellExecuteW(owner,L"open",L"ms-settings:defaultapps",nullptr,nullptr,SW_SHOWNORMAL));
    if(result>32) return true;
    themedMessageBox(owner,tr(IDS_SETTINGS_DEFAULT_ERROR),tr(IDS_SETTINGS_TITLE),MB_OK|MB_ICONWARNING);
    return false;
}

void showSettingsDialog(HWND owner) {
    DialogState state{currentValues()};
    state.fonts=installedFonts();
    auto missing=takeMissingFontNotice();
    auto availableFace=installedFontFace(state.fonts,state.values.font);
    if(availableFace.empty()) {
        if(missing.empty()) missing=state.values.font;
        state.values.font=L"Consolas";
        editorFontName="Consolas";
        for(auto& document:documents) themeEditor(document.edit,document.readMode);
        saveSettings();
    } else state.values.font=std::move(availableFace);
    if(!missing.empty()) {
        auto message=uiFormat(IDS_SETTINGS_FONT_MISSING,{missing});
        themedMessageBox(owner,message.c_str(),tr(IDS_SETTINGS_FONT),MB_OK|MB_ICONINFORMATION);
    }
    alignas(DWORD) unsigned char bytes[128]{};
    auto* form=reinterpret_cast<DLGTEMPLATE*>(bytes);
    form->style=DS_MODALFRAME|WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_CENTER;
    form->cx=420; form->cy=300;
    wchar_t* words=reinterpret_cast<wchar_t*>(bytes+sizeof(DLGTEMPLATE));
    words[0]=0; words[1]=0; words[2]=0;
    DialogBoxIndirectParamW(GetModuleHandleW(nullptr),form,owner,settingsProc,reinterpret_cast<LPARAM>(&state));
}
