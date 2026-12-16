#define UNICODE
#define _UNICODE
#include "UiLanguage.h"
#include "../resources/MenuUiStrings.h"
#include "DialogAppearance.h"
#include <windows.h>
#include "../resources/TagStrings.h"
#include "../resources/FormatStrings.h"
#include "TagSearch.h"
#include "../resources/WikiStrings.h"
#include "../resources/SplitStrings.h"
#include "NoteLinks.h"
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <gdiplus.h>
#include <richedit.h>
#include <memory>
#include <string>
#include <vector>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <algorithm>
#include <array>
#include <regex>
#include <cwctype>
#include <cstdint>
#include "Scintilla.h"
#include "SciLexer.h"
#include "TextUtil.h"
#include "AppState.h"
#include "Theme.h"
#include "Toolbar.h"
#include "ScreenLayout.h"
#include "Ids.h"
#include "SettingsSession.h"
#include "Documents.h"
#include "HelpActions.h"
#include "UpdateCheck.h"
#include "SyntaxHighlight.h"
#include "SettingsDialog.h"
#include "MarkdownPreview.h"
#include "FindReplace.h"
#include "StatusBar.h"
#include "Commands.h"
#include "WindowMessages.h"
#include "FileTree.h"
#include "VaultSearch.h"
#include "FileActions.h"
#include "Encoding.h"
#include "EditActions.h"

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "gdiplus.lib")

#include "LaunchRouting.h"
static LRESULT CALLBACK windowProc(HWND h,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_COPYDATA) return launch::receive(h,reinterpret_cast<const COPYDATASTRUCT*>(l));
    if(msg==launch::dispatch) { launch::drain(h); return 0; }
    if(msg==WM_ENABLE && w && !launch::pending.empty()) PostMessageW(h,launch::dispatch,0,0);
    return windowMessageProc(h,msg,w,l);
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR,int show) {
    LaunchGate gate;
    initSessionPath();
    loadSettings();
    queueStartupPaths(GetCommandLineW());
    if(launch::forward(queuedStartupPaths())) return 0;
    Gdiplus::GdiplusStartupInput graphicsInput;
    Gdiplus::GdiplusStartup(&graphicsToken,&graphicsInput,nullptr);
    loadRootFolder();
    if (!LoadLibraryW(L"Scintilla.dll")) { themedMessageBox(nullptr,tr(IDS_MUI_STARTUP_LIBRARY_REQUIRED),tr(IDS_MUI_STARTUP_ERROR),MB_ICONERROR); return 1; }
    lexillaLibrary=LoadLibraryW(L"lexilla.dll");
    if (lexillaLibrary) createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexillaLibrary,"CreateLexer"));
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; wc.hCursor=LoadCursorW(nullptr,IDC_ARROW); wc.hbrBackground=GetSysColorBrush(COLOR_WINDOW); wc.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(dark?1:2));
    RegisterClassW(&wc);
    WNDCLASSW barClass{}; barClass.hInstance=instance; barClass.lpszClassName=L"NativeNotesToolbar"; barClass.lpfnWndProc=toolbarProc; barClass.hCursor=LoadCursorW(nullptr,IDC_HAND); RegisterClassW(&barClass);
    HMENU menu=CreateMenu(), file=CreatePopupMenu(), edit=CreatePopupMenu(), search=CreatePopupMenu(), view=CreatePopupMenu(), notes=CreatePopupMenu(), settings=CreatePopupMenu(), help=CreatePopupMenu();
    HMENU closeMany=CreatePopupMenu(); recentMenu=CreatePopupMenu();
    HMENU openGroup=CreatePopupMenu(), saveGroup=CreatePopupMenu(), closeGroup=CreatePopupMenu();
    HMENU sessionGroup=CreatePopupMenu(), historyGroup=CreatePopupMenu();
    AppendMenuW(openGroup,MF_STRING,ID_NEW,tr(IDS_MUI_NEW_FILE));
    AppendMenuW(openGroup,MF_STRING,ID_OPEN,tr(IDS_MUI_OPEN_FILE));
    AppendMenuW(openGroup,MF_STRING,ID_OPEN_CURRENT_FOLDER,tr(IDS_MUI_OPEN_CURRENT_FOLDER));
    AppendMenuW(openGroup,MF_STRING,ID_FOLDER,tr(IDS_MUI_OPEN_WORKSPACE));
    AppendMenuW(openGroup,MF_STRING,ID_RELOAD,tr(IDS_MUI_RELOAD_FILE));
    AppendMenuW(saveGroup,MF_STRING,ID_SAVE,tr(IDS_MUI_SAVE_FILE));
    AppendMenuW(saveGroup,MF_STRING,ID_SAVE_AS,tr(IDS_MUI_SAVE_AS));
    AppendMenuW(saveGroup,MF_STRING,ID_SAVE_COPY,tr(IDS_MUI_SAVE_COPY_AS));
    AppendMenuW(saveGroup,MF_STRING,ID_SAVE_ALL,tr(IDS_MUI_SAVE_ALL));
    AppendMenuW(saveGroup,MF_STRING,ID_RENAME_CURRENT,tr(IDS_MUI_RENAME_CURRENT));
    AppendMenuW(closeGroup,MF_STRING,ID_CLOSE,tr(IDS_MUI_CLOSE_FILE));
    AppendMenuW(closeGroup,MF_STRING,ID_CLOSE_ALL,tr(IDS_MUI_CLOSE_ALL));
    AppendMenuW(closeMany,MF_STRING,ID_CLOSE_OTHERS,tr(IDS_MUI_CLOSE_OTHER));
    AppendMenuW(closeMany,MF_STRING,ID_CLOSE_UNPINNED,tr(IDS_MUI_CLOSE_UNPINNED));
    AppendMenuW(closeMany,MF_STRING,ID_CLOSE_LEFT,tr(IDS_MUI_CLOSE_LEFT));
    AppendMenuW(closeMany,MF_STRING,ID_CLOSE_RIGHT,tr(IDS_MUI_CLOSE_RIGHT));
    AppendMenuW(closeMany,MF_STRING,ID_CLOSE_UNMODIFIED,tr(IDS_MUI_CLOSE_UNMODIFIED));
    AppendMenuW(closeGroup,MF_POPUP,reinterpret_cast<UINT_PTR>(closeMany),tr(IDS_MUI_CLOSE_MULTIPLE));
    AppendMenuW(closeGroup,MF_STRING,ID_TRASH_CURRENT,tr(IDS_MUI_TRASH_CURRENT));
    AppendMenuW(sessionGroup,MF_STRING,ID_SESSION_LOAD,tr(IDS_MUI_LOAD_SESSION));
    AppendMenuW(sessionGroup,MF_STRING,ID_SESSION_SAVE,tr(IDS_MUI_SAVE_SESSION));
    AppendMenuW(historyGroup,MF_STRING,ID_PRINT,tr(IDS_MUI_PRINT));
    AppendMenuW(historyGroup,MF_STRING,ID_PRINT_NOW,tr(IDS_MUI_PRINT_NOW));
    AppendMenuW(historyGroup,MF_POPUP,reinterpret_cast<UINT_PTR>(recentMenu),tr(IDS_MUI_RECENT_FILES));
    AppendMenuW(historyGroup,MF_STRING,ID_REOPEN_CLOSED,tr(IDS_MUI_REOPEN_CLOSED));
    AppendMenuW(historyGroup,MF_STRING,ID_OPEN_ALL_RECENT,tr(IDS_MUI_OPEN_ALL_RECENT));
    AppendMenuW(historyGroup,MF_STRING,ID_CLEAR_RECENT,tr(IDS_MUI_CLEAR_RECENT));
    AppendMenuW(file,MF_POPUP,reinterpret_cast<UINT_PTR>(openGroup),tr(IDS_MUI_OPEN_GROUP));
    AppendMenuW(file,MF_POPUP,reinterpret_cast<UINT_PTR>(saveGroup),tr(IDS_MUI_SAVE_GROUP));
    AppendMenuW(file,MF_POPUP,reinterpret_cast<UINT_PTR>(createEncodingMenu()),tr(IDS_MUI_ENCODING_GROUP));
    AppendMenuW(file,MF_POPUP,reinterpret_cast<UINT_PTR>(closeGroup),tr(IDS_MUI_CLOSE_GROUP));
    AppendMenuW(file,MF_POPUP,reinterpret_cast<UINT_PTR>(sessionGroup),tr(IDS_MUI_SESSION_GROUP));
    AppendMenuW(file,MF_POPUP,reinterpret_cast<UINT_PTR>(historyGroup),tr(IDS_MUI_HISTORY_GROUP));
    AppendMenuW(file,MF_SEPARATOR,0,nullptr);
    AppendMenuW(file,MF_STRING,ID_EXIT,tr(IDS_MUI_EXIT));
    loadRecent();
    HMENU editHistory=CreatePopupMenu(), editClipboard=CreatePopupMenu(), editSelection=CreatePopupMenu();
    HMENU editLines=CreatePopupMenu(), editText=CreatePopupMenu(), editEol=CreatePopupMenu(), editMarkdown=CreatePopupMenu();
    AppendMenuW(editHistory,MF_STRING,ID_TOOL_UNDO,tr(IDS_MUI_UNDO));
    AppendMenuW(editHistory,MF_STRING,ID_TOOL_REDO,tr(IDS_MUI_REDO));
    AppendMenuW(editClipboard,MF_STRING,ID_EDIT_CUT,tr(IDS_MUI_CUT));
    AppendMenuW(editClipboard,MF_STRING,ID_EDIT_COPY,tr(IDS_MUI_COPY));
    AppendMenuW(editClipboard,MF_STRING,ID_EDIT_PASTE,tr(IDS_MUI_PASTE));
    AppendMenuW(editClipboard,MF_STRING,ID_EDIT_DELETE,tr(IDS_MUI_DELETE_SELECTION));
    AppendMenuW(editSelection,MF_STRING,ID_EDIT_SELECT_ALL,tr(IDS_MUI_SELECT_ALL));
    AppendMenuW(editSelection,MF_STRING,ID_EDIT_SELECT_LINE,tr(IDS_MUI_SELECT_LINE));
    AppendMenuW(editLines,MF_STRING,ID_EDIT_LINE_DUPLICATE,tr(IDS_MUI_DUPLICATE_LINE));
    AppendMenuW(editLines,MF_STRING,ID_EDIT_LINE_DELETE,tr(IDS_MUI_DELETE_LINE));
    AppendMenuW(editLines,MF_STRING,ID_EDIT_LINE_UP,tr(IDS_MUI_LINE_UP));
    AppendMenuW(editLines,MF_STRING,ID_EDIT_LINE_DOWN,tr(IDS_MUI_LINE_DOWN));
    AppendMenuW(editLines,MF_STRING,ID_EDIT_INDENT,tr(IDS_MUI_INDENT));
    AppendMenuW(editLines,MF_STRING,ID_EDIT_UNINDENT,tr(IDS_MUI_UNINDENT));
    AppendMenuW(editText,MF_STRING,ID_EDIT_UPPER,tr(IDS_MUI_UPPERCASE));
    AppendMenuW(editText,MF_STRING,ID_EDIT_LOWER,tr(IDS_MUI_LOWERCASE));
    AppendMenuW(editEol,MF_STRING,ID_EDIT_EOL_CRLF,tr(IDS_MUI_EOL_WINDOWS));
    AppendMenuW(editEol,MF_STRING,ID_EDIT_EOL_LF,tr(IDS_MUI_EOL_UNIX));
    AppendMenuW(editEol,MF_STRING,ID_EDIT_EOL_CR,tr(IDS_MUI_EOL_MAC));
    AppendMenuW(editText,MF_POPUP,reinterpret_cast<UINT_PTR>(editEol),tr(IDS_MUI_EOL_GROUP));
    AppendMenuW(editMarkdown,MF_STRING,ID_BOLD,tr(IDS_MUI_BOLD));
    AppendMenuW(editMarkdown,MF_STRING,ID_ITALIC,wikiUiText(IDS_FORMAT_ITALIC).c_str());
    AppendMenuW(editMarkdown,MF_STRING,ID_STRIKE,wikiUiText(IDS_FORMAT_STRIKE).c_str());
    AppendMenuW(editMarkdown,MF_STRING,ID_INLINE_CODE,wikiUiText(IDS_FORMAT_INLINE_CODE).c_str());
    AppendMenuW(editMarkdown,MF_STRING,ID_LIST,tr(IDS_MUI_LIST));
    AppendMenuW(editMarkdown,MF_STRING,ID_CHECKBOX,tr(IDS_MUI_CHECKBOX));
    AppendMenuW(editMarkdown,MF_STRING,ID_LINK,tr(IDS_MUI_LINK));
    AppendMenuW(edit,MF_POPUP,reinterpret_cast<UINT_PTR>(editHistory),tr(IDS_MUI_EDIT_HISTORY_GROUP));
    AppendMenuW(edit,MF_POPUP,reinterpret_cast<UINT_PTR>(editClipboard),tr(IDS_MUI_CLIPBOARD_GROUP));
    AppendMenuW(edit,MF_POPUP,reinterpret_cast<UINT_PTR>(editSelection),tr(IDS_MUI_SELECTION_GROUP));
    AppendMenuW(edit,MF_POPUP,reinterpret_cast<UINT_PTR>(editLines),tr(IDS_MUI_LINES_GROUP));
    AppendMenuW(edit,MF_POPUP,reinterpret_cast<UINT_PTR>(editText),tr(IDS_MUI_TEXT_GROUP));
    AppendMenuW(edit,MF_POPUP,reinterpret_cast<UINT_PTR>(editMarkdown),tr(IDS_MUI_MARKDOWN_GROUP));
    AppendMenuW(search,MF_STRING,ID_FIND,tr(IDS_MUI_FIND));
    AppendMenuW(search,MF_STRING,ID_VAULT_SEARCH,tr(IDS_MUI_VAULT_SEARCH));
    AppendMenuW(search,MF_STRING,ID_TAG_SEARCH,wikiUiText(IDS_TAG_SEARCH).c_str());
    AppendMenuW(search,MF_STRING,ID_REPLACE,tr(IDS_MUI_REPLACE));
    AppendMenuW(search,MF_STRING,ID_GO_TO_LINE,tr(IDS_MUI_GOTO_LINE));
    AppendMenuW(search,MF_STRING,ID_FIND_NEXT,tr(IDS_MUI_FIND_NEXT));
    HMENU screenMode=CreatePopupMenu(),editorDisplay=CreatePopupMenu(),viewTabs=CreatePopupMenu(),fontSize=CreatePopupMenu();
    AppendMenuW(screenMode,MF_STRING,ID_THEME,tr(IDS_MUI_SWITCH_THEME));
    AppendMenuW(screenMode,MF_STRING,ID_READ,tr(IDS_MUI_SWITCH_READ_MODE));
    AppendMenuW(screenMode,MF_STRING,ID_FOCUS_MODE,tr(IDS_MUI_FOCUS_MODE));
    AppendMenuW(screenMode,MF_STRING,ID_SPLIT_VIEW,(wikiUiText(IDS_SPLIT_VIEW)+L"\tCtrl+\\").c_str());
    AppendMenuW(screenMode,MF_STRING,ID_VIEW_ALWAYS_ON_TOP,tr(IDS_MUI_ALWAYS_ON_TOP));
    AppendMenuW(editorDisplay,MF_STRING,ID_VIEW_WRAP,tr(IDS_MUI_WORD_WRAP));
    AppendMenuW(editorDisplay,MF_SEPARATOR,0,nullptr);
    AppendMenuW(editorDisplay,MF_STRING,ID_VIEW_WHITESPACE,tr(IDS_MUI_SHOW_WHITESPACE));
    AppendMenuW(editorDisplay,MF_STRING,ID_VIEW_EOL,tr(IDS_MUI_SHOW_EOL));
    AppendMenuW(editorDisplay,MF_STRING,ID_VIEW_ALL_SYMBOLS,tr(IDS_MUI_SHOW_ALL_SYMBOLS));
    HMENU foldMenu=CreatePopupMenu();
    AppendMenuW(foldMenu,MF_STRING,ID_FOLD_ALL,tr(IDS_MUI_FOLD_ALL));
    AppendMenuW(foldMenu,MF_STRING,ID_UNFOLD_ALL,tr(IDS_MUI_UNFOLD_ALL));
    AppendMenuW(foldMenu,MF_SEPARATOR,0,nullptr);
    AppendMenuW(foldMenu,MF_STRING,ID_FOLD_CURRENT,tr(IDS_MUI_FOLD_CURRENT));
    AppendMenuW(foldMenu,MF_STRING,ID_UNFOLD_CURRENT,tr(IDS_MUI_UNFOLD_CURRENT));
    HMENU languageMenu=createLanguageMenu();
    setMainLanguageMenu(languageMenu);
    AppendMenuW(view,MF_POPUP,reinterpret_cast<UINT_PTR>(screenMode),tr(IDS_MUI_SCREEN_MODE_GROUP));
    AppendMenuW(view,MF_POPUP,reinterpret_cast<UINT_PTR>(editorDisplay),tr(IDS_MUI_EDITOR_DISPLAY_GROUP));
    AppendMenuW(view,MF_POPUP,reinterpret_cast<UINT_PTR>(foldMenu),tr(IDS_MUI_FOLD_GROUP));
    AppendMenuW(view,MF_POPUP,reinterpret_cast<UINT_PTR>(languageMenu),tr(IDS_MUI_LANGUAGE_GROUP));
    AppendMenuW(viewTabs,MF_STRING,ID_TAB_NEXT,tr(IDS_MUI_NEXT_TAB));
    AppendMenuW(viewTabs,MF_STRING,ID_TAB_PREVIOUS,tr(IDS_MUI_PREVIOUS_TAB));
    AppendMenuW(fontSize,MF_STRING,ID_FONT_BIGGER,tr(IDS_MUI_FONT_BIGGER));
    AppendMenuW(fontSize,MF_STRING,ID_FONT_SMALLER,tr(IDS_MUI_FONT_SMALLER));
    AppendMenuW(fontSize,MF_STRING,ID_FONT_RESET,tr(IDS_MUI_FONT_RESET));
    AppendMenuW(view,MF_POPUP,reinterpret_cast<UINT_PTR>(viewTabs),tr(IDS_MUI_TABS_GROUP));
    AppendMenuW(view,MF_POPUP,reinterpret_cast<UINT_PTR>(fontSize),tr(IDS_MUI_FONT_SIZE_GROUP));
    appendRightPanelMenu(view);
    AppendMenuW(notes,MF_STRING,ID_FOLDER,tr(IDS_MUI_OPEN_NOTE_FOLDER));
    AppendMenuW(notes,MF_STRING,ID_REFRESH,tr(IDS_MUI_REFRESH_VAULT));
    AppendMenuW(settings,MF_STRING,ID_SETTINGS,tr(IDS_MUI_OPEN_SETTINGS));
    AppendMenuW(settings,MF_STRING,ID_DEFAULT_APPS_SETTINGS,tr(IDS_MUI_DEFAULT_APPS));
    AppendMenuW(help,MF_STRING,ID_SHORTCUT_LIST,tr(IDS_MUI_SHORTCUT_LIST));
    AppendMenuW(help,MF_STRING,ID_COPY_DEBUG_INFO,tr(IDS_MUI_COPY_DEBUG_INFO));
    AppendMenuW(help,MF_SEPARATOR,0,nullptr);
    appendUpdateHelpMenu(help);
    AppendMenuW(help,MF_SEPARATOR,0,nullptr);
    AppendMenuW(help,MF_STRING,ID_ABOUT,tr(IDS_MUI_ABOUT));
    AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(file),tr(IDS_MUI_TOP_FILE));
    AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(edit),tr(IDS_MUI_TOP_EDIT));
    AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(search),tr(IDS_MUI_TOP_SEARCH));
    AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(view),tr(IDS_MUI_TOP_VIEW));
    AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(notes),tr(IDS_MUI_TOP_NOTE));
    AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(settings),tr(IDS_MUI_TOP_SETTINGS));
    AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(help),tr(IDS_MUI_TOP_HELP));
    HWND h=CreateWindowExW(0,wc.lpszClassName,appWindowTitle().c_str(),WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,CW_USEDEFAULT,CW_USEDEFAULT,1000,720,nullptr,menu,instance,nullptr);
    if (!h) return 1;
    applyWindowIcon();
    if (hasSavedPlacement) SetWindowPlacement(h,&savedPlacement);
    if(alwaysOnTop) SetWindowPos(h,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
    ShowWindow(h,hasSavedPlacement?savedPlacement.showCmd:show);
    SetPropW(h,launch::profile().c_str(),reinterpret_cast<HANDLE>(1));
    gate.finish();
    UpdateWindow(h);
    startUpdateSchedule(h);
    ACCEL keys[]={{FVIRTKEY|FCONTROL,'N',ID_NEW},{FVIRTKEY|FCONTROL,'T',ID_NEW},{FVIRTKEY|FCONTROL|FSHIFT,'T',ID_REOPEN_CLOSED},{FVIRTKEY|FCONTROL,'O',ID_OPEN},{FVIRTKEY|FCONTROL,'S',ID_SAVE},{FVIRTKEY|FCONTROL|FALT,'S',ID_SAVE_AS},{FVIRTKEY|FCONTROL|FSHIFT,'S',ID_SAVE_ALL},{FVIRTKEY|FCONTROL,'R',ID_RELOAD},{FVIRTKEY|FCONTROL,'P',ID_PRINT},{FVIRTKEY|FCONTROL,'W',ID_CLOSE},{FVIRTKEY|FCONTROL|FSHIFT,'W',ID_CLOSE_ALL},{FVIRTKEY|FCONTROL,'F',ID_FIND},{FVIRTKEY|FCONTROL|FSHIFT,'F',ID_VAULT_SEARCH},{FVIRTKEY|FCONTROL,'H',ID_REPLACE},{FVIRTKEY|FCONTROL,'G',ID_GO_TO_LINE},{FVIRTKEY|FCONTROL,'B',ID_BOLD},{FVIRTKEY,VK_F3,ID_FIND_NEXT},{FVIRTKEY,VK_F5,ID_REFRESH},
        {FVIRTKEY|FCONTROL,'Z',ID_TOOL_UNDO},{FVIRTKEY|FCONTROL,'Y',ID_TOOL_REDO},
        {FVIRTKEY|FCONTROL,'X',ID_EDIT_CUT},{FVIRTKEY|FCONTROL,'C',ID_EDIT_COPY},
        {FVIRTKEY|FCONTROL,'V',ID_EDIT_PASTE},{FVIRTKEY|FCONTROL,'A',ID_EDIT_SELECT_ALL},
        {FVIRTKEY|FCONTROL,'L',ID_EDIT_SELECT_LINE},{FVIRTKEY|FCONTROL,'D',ID_EDIT_LINE_DUPLICATE},
        {FVIRTKEY|FCONTROL|FSHIFT,'L',ID_EDIT_LINE_DELETE},
        {FVIRTKEY|FALT,VK_UP,ID_EDIT_LINE_UP},{FVIRTKEY|FALT,VK_DOWN,ID_EDIT_LINE_DOWN},
        {FVIRTKEY|FCONTROL,VK_TAB,ID_TAB_NEXT},
        {FVIRTKEY|FCONTROL|FSHIFT,VK_TAB,ID_TAB_PREVIOUS},
        {FVIRTKEY|FCONTROL,VK_OEM_PLUS,ID_FONT_BIGGER},{FVIRTKEY|FCONTROL,VK_ADD,ID_FONT_BIGGER},
        {FVIRTKEY|FCONTROL,VK_OEM_MINUS,ID_FONT_SMALLER},{FVIRTKEY|FCONTROL,VK_SUBTRACT,ID_FONT_SMALLER},
        {FVIRTKEY|FCONTROL,'0',ID_FONT_RESET},
        {FVIRTKEY|FCONTROL,VK_OEM_COMMA,ID_SETTINGS},
        {FVIRTKEY|FCONTROL,VK_OEM_5,ID_SPLIT_VIEW},
        rightPanelShortcuts[0],rightPanelShortcuts[1],rightPanelShortcuts[2],
        {FVIRTKEY|FCONTROL|FSHIFT,VK_F11,ID_FOCUS_MODE},
        {FVIRTKEY|FCONTROL|FALT|FSHIFT,VK_F9,ID_FOLD_ALL},{FVIRTKEY|FCONTROL|FALT|FSHIFT,VK_F10,ID_UNFOLD_ALL},
        {FVIRTKEY|FCONTROL|FALT,VK_F9,ID_FOLD_CURRENT},{FVIRTKEY|FCONTROL|FALT,VK_F10,ID_UNFOLD_CURRENT},
        {FVIRTKEY,VK_F1,ID_SHORTCUT_LIST}};
    HACCEL accelerators=CreateAcceleratorTableW(keys,static_cast<int>(std::size(keys)));
    setHelpAccelerators(accelerators);
    MSG msg{}; while(GetMessageW(&msg,nullptr,0,0)>0) {
        bool textInputKey=textInputOwnsShortcut(GetFocus(),msg.message,msg.wParam,
            (GetKeyState(VK_CONTROL)&0x8000)!=0,(GetKeyState(VK_MENU)&0x8000)!=0);
        if (textInputKey || !TranslateAcceleratorW(h,accelerators,&msg)) {
            TranslateMessage(&msg); DispatchMessageW(&msg);
        }
    }
    stopUpdateSchedule(h);
    Gdiplus::GdiplusShutdown(graphicsToken);
    return 0;
}

