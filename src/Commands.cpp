#define UNICODE
#define _UNICODE
#include "UiLanguage.h"
#include "../resources/MenuUiStrings.h"
#include "DialogAppearance.h"
#include <windows.h>
#include "TagSearch.h"
#include "BacklinkPanel.h"
#include "SplitView.h"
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
#include "Ids.h"
#include "SettingsSession.h"
#include "Documents.h"
#include "SyntaxHighlight.h"
#include "SettingsDialog.h"
#include "MarkdownPreview.h"
#include "FindReplace.h"

#include "Commands.h"
#include "NoteActions.h"
#include "FileActions.h"
#include "EditActions.h"
#include "ViewActions.h"
#include "FileTree.h"
#include "VaultSearch.h"
#include "Folding.h"
#include "HelpActions.h"
#include "UpdateCheck.h"


LRESULT handleCommand(HWND h,WPARAM w,LPARAM l) {
        if(LOWORD(w)>=ID_LANGUAGE_BASE && LOWORD(w)<=ID_LANGUAGE_BASE+static_cast<int>(SyntaxLanguage::Diff)+1) {
            setDocumentLanguage(active,static_cast<SyntaxLanguage>(LOWORD(w)-ID_LANGUAGE_BASE-1)); return 0;
        }
        if(LOWORD(w)>=ID_RECENT_BASE && LOWORD(w)<ID_RECENT_BASE+static_cast<int>(recentFiles.size())) {
            openRecentFileCommand(h,LOWORD(w)); return 0;
        }
        if(LOWORD(w)==ID_FIND_FIELD && HIWORD(w)==EN_CHANGE) { findNext(false,true); return 0; }
        if (LOWORD(w)==ID_FILTER && HIWORD(w)==EN_CHANGE) {
            if(vaultSearchVisible()) scheduleVaultSearch();
            else { ++searchGeneration; KillTimer(h,1); SetTimer(h,1,180,nullptr); }
            return 0;
        }
        switch(LOWORD(w)) {
        case ID_VIEW_BACKLINKS: selectRightPanel(h,RightPanelTab::Backlinks,HIWORD(w)!=1); break;
        case ID_VIEW_OUTLINE: selectRightPanel(h,RightPanelTab::Outline,HIWORD(w)!=1); break;
        case ID_VIEW_GRAPH: selectRightPanel(h,RightPanelTab::Graph,HIWORD(w)!=1); break;
        case ID_RIGHT_PANEL_TOGGLE: toggleRightPanel(h); break;
        case ID_BACKLINK_LIST:
            if(HIWORD(w)==LBN_SELCHANGE) queueSelectedBacklink(h);
            break;
        case ID_SIDEBAR_TOGGLE: handleViewAction(h,w); break;
        case ID_SETTINGS: showSettingsDialog(h); break;
        case ID_DEFAULT_APPS_SETTINGS: openDefaultAppsSettings(h); break;
        case ID_TAB_LIST: { int pane=paneFromListButton(reinterpret_cast<HWND>(l)); if(pane>=0) activatePane(pane,false); showTabList(h); break; }
        case ID_TAB_NEXT: switchTab(1); break;
        case ID_TAB_PREVIOUS: switchTab(-1); break;
        case ID_NEW: case ID_OPEN: case ID_SAVE: case ID_SAVE_AS: case ID_CLOSE: case ID_OPEN_CURRENT_FOLDER:
        case ID_RELOAD: case ID_SAVE_COPY: case ID_SAVE_ALL: case ID_RENAME_CURRENT: case ID_CLOSE_ALL:
        case ID_CLOSE_OTHERS: case ID_CLOSE_UNPINNED: case ID_CLOSE_LEFT: case ID_CLOSE_RIGHT:
        case ID_CLOSE_UNMODIFIED: case ID_TRASH_CURRENT: case ID_SESSION_SAVE: case ID_SESSION_LOAD:
        case ID_PRINT: case ID_PRINT_NOW: case ID_EXIT: case ID_REOPEN_CLOSED: case ID_OPEN_ALL_RECENT:
        case ID_CLEAR_RECENT: handleFileAction(h,LOWORD(w)); break;
        case ID_ENCODING_REOPEN_BASE: case ID_ENCODING_REOPEN_BASE+1: case ID_ENCODING_REOPEN_BASE+2:
        case ID_ENCODING_REOPEN_BASE+3: case ID_ENCODING_REOPEN_BASE+4: case ID_ENCODING_REOPEN_BASE+5:
        case ID_ENCODING_CONVERT_BASE: case ID_ENCODING_CONVERT_BASE+1: case ID_ENCODING_CONVERT_BASE+2:
        case ID_ENCODING_CONVERT_BASE+3: case ID_ENCODING_CONVERT_BASE+4: case ID_ENCODING_CONVERT_BASE+5:
            handleFileAction(h,LOWORD(w)); break;
        case ID_THEME: case ID_FONT_BIGGER: case ID_FONT_SMALLER: case ID_FONT_RESET: case ID_READ:
        case ID_VIEW_WRAP: case ID_VIEW_WHITESPACE: case ID_VIEW_EOL: case ID_VIEW_ALL_SYMBOLS:
        case ID_VIEW_ALWAYS_ON_TOP: case ID_FOCUS_MODE: case ID_SPLIT_VIEW:
            handleViewAction(h,w); break;
        case ID_FOLD_ALL: case ID_UNFOLD_ALL: case ID_FOLD_CURRENT: case ID_UNFOLD_CURRENT:
            foldActiveDocument(LOWORD(w)); break;
        case ID_TOOL_NEW: SendMessageW(h,WM_COMMAND,ID_NEW,0); break;
        case ID_TOOL_OPEN: SendMessageW(h,WM_COMMAND,ID_OPEN,0); break;
        case ID_TOOL_SAVE: SendMessageW(h,WM_COMMAND,ID_SAVE,0); break;
        case ID_TOOL_UNDO: case ID_TOOL_REDO: case ID_EDIT_CUT: case ID_EDIT_COPY: case ID_EDIT_PASTE:
        case ID_EDIT_DELETE: case ID_EDIT_SELECT_ALL: case ID_EDIT_SELECT_LINE: case ID_EDIT_LINE_DUPLICATE:
        case ID_EDIT_LINE_DELETE: case ID_EDIT_LINE_UP: case ID_EDIT_LINE_DOWN: case ID_EDIT_UPPER:
        case ID_EDIT_LOWER: case ID_EDIT_INDENT: case ID_EDIT_UNINDENT: case ID_EDIT_EOL_CRLF:
        case ID_EDIT_EOL_LF: case ID_EDIT_EOL_CR: handleEditAction(w); break;
        case ID_TOOL_FIND: if(vaultSearchVisible()) leaveVaultSearch(); if(findVisible) hideFind(); else showFind(false); break;
        case ID_BOLD: formatBold(); break;
        case ID_ITALIC: formatItalic(); break;
        case ID_STRIKE: formatStrike(); break;
        case ID_INLINE_CODE: formatInlineCode(); break;
        case ID_LIST: formatLines(false); break;
        case ID_CHECKBOX: formatLines(true); break;
        case ID_LINK: formatLink(); break;
        case ID_ABOUT: {
            std::wstring message=uiFormat(IDS_MUI_ABOUT_DETAILS,{appVersion(),appBuildTime()});
            themedMessageBox(h,message.c_str(),tr(IDS_MUI_ABOUT),MB_OK|MB_ICONINFORMATION); break;
        }
        case ID_SHORTCUT_LIST: showShortcutList(h); break;
        case ID_CHECK_UPDATES: requestUpdateCheck(h); break;
        case ID_PROJECT_WEBSITE: openProjectWebsite(h); break;
        case ID_PROJECT_GITHUB: openProjectGitHub(h); break;
        case ID_COPY_DEBUG_INFO:
            if(!copyDebugInformation(h)) themedMessageBox(h,tr(IDS_MUI_DEBUG_COPY_FAILED),tr(IDS_MUI_DEBUG_COPY_ERROR),MB_OK|MB_ICONERROR);
            break;
        case ID_FOLDER: chooseFolder(); break;
        case ID_REFRESH: refreshTree(true); break;
        case ID_RENAME: renameSelected(); break;
        case ID_DELETE: deleteSelected(); break;
        case ID_DELETE_FOREVER: deleteSelected(true); break;
        case ID_FIND: if(vaultSearchVisible()) leaveVaultSearch(); showFind(false); break;
        case ID_TAG_SEARCH: showTagSearch(); break;
        case ID_VAULT_SEARCH: showVaultSearch(); break;
        case ID_VAULT_BACK: leaveVaultSearch(); break;
        case ID_VAULT_CANCEL: cancelVaultSearch(); break;
        case ID_GO_TO_LINE: showGoToLine(); break;
        case ID_REPLACE: if(vaultSearchVisible()) leaveVaultSearch(); showFind(true); break;
        case ID_FIND_NEXT: if (!findVisible && fieldText(findBox).empty()) showFind(false); else findNext(); break;
        case ID_FIND_PREVIOUS: findNext(true); break;
        case ID_FIND_CASE: findCase=!findCase; findHighlightKey.clear(); if(vaultSearchVisible()) scheduleVaultSearch(); else findNext(false,true); InvalidateRect(findCaseButton,nullptr,TRUE); InvalidateRect(vaultCaseButton,nullptr,TRUE); SetFocus(vaultSearchVisible()?filterBox:findBox); break;
        case ID_FIND_WORD: findWord=!findWord; findHighlightKey.clear(); if(vaultSearchVisible()) scheduleVaultSearch(); else findNext(false,true); InvalidateRect(findWordButton,nullptr,TRUE); InvalidateRect(vaultWordButton,nullptr,TRUE); SetFocus(vaultSearchVisible()?filterBox:findBox); break;
        case ID_FIND_REGEX: findRegex=!findRegex; findHighlightKey.clear(); if(vaultSearchVisible()) scheduleVaultSearch(); else findNext(false,true); InvalidateRect(findRegexButton,nullptr,TRUE); InvalidateRect(vaultRegexButton,nullptr,TRUE); SetFocus(vaultSearchVisible()?filterBox:findBox); break;
        case ID_REPLACE_ONE: if(!readMode) replaceOne(); break;
        case ID_REPLACE_ALL: if(!readMode) replaceAll(); break;
        case ID_FIND_CLOSE: if(vaultSearchVisible()) leaveVaultSearch(); else hideFind(); break;
        }
        return 0;
}
