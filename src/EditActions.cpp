#define UNICODE
#define _UNICODE
#include <windows.h>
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
#include "SplitView.h"
#include "Ids.h"
#include "SettingsSession.h"
#include "Documents.h"
#include "MarkdownPreview.h"
#include "FindReplace.h"
#include "ImageAttachments.h"

#include "StatusBar.h"
#include "Commands.h"
#include "FileTree.h"


bool isNativeTextInput(HWND window) {
    if(!window || !IsWindow(window)) return false;
    wchar_t className[64]{};
    if(!GetClassNameW(window,className,64)) return false;
    bool edit=_wcsicmp(className,L"Edit")==0;
    bool richEdit=_wcsnicmp(className,L"RichEdit",8)==0;
    return (edit || richEdit) && !(GetWindowLongPtrW(window,GWL_STYLE)&ES_READONLY);
}

bool textInputOwnsShortcut(HWND window,UINT message,WPARAM key,bool controlDown,bool altDown) {
    if((message!=WM_KEYDOWN && message!=WM_SYSKEYDOWN) || !isNativeTextInput(window)) return false;
    if(key==VK_DELETE || key==VK_BACK || key==VK_HOME || key==VK_END) return true;
    if(!controlDown || altDown) return false;
    switch(key) {
        case 'C': case 'X': case 'V': case 'A': case 'Z': case 'Y': return true;
        default: return false;
    }
}

static bool focusInTextField() {
    return isNativeTextInput(GetFocus());
}

void handleEditAction(WPARAM w) {
    switch(LOWORD(w)) {
        case ID_TOOL_UNDO:
            if(focusInTextField()) SendMessageW(GetFocus(),EM_UNDO,0,0);
            else if(active>=0 && !readMode) sci(documents[active].edit,SCI_UNDO);
            break;
        case ID_TOOL_REDO: if(active>=0 && !readMode && !focusInTextField()) sci(documents[active].edit,SCI_REDO); break;
        case ID_EDIT_CUT:
            if(focusInTextField()) SendMessageW(GetFocus(),WM_CUT,0,0);
            else if(active>=0 && !readMode) sci(documents[active].edit,SCI_CUT);
            break;
        case ID_EDIT_COPY:
            if(focusInTextField()) SendMessageW(GetFocus(),WM_COPY,0,0);
            else if(readMode) SendMessageW(preview,WM_COPY,0,0);
            else if(active>=0) sci(documents[active].edit,SCI_COPY);
            break;
        case ID_EDIT_PASTE:
            if(focusInTextField()) SendMessageW(GetFocus(),WM_PASTE,0,0);
            else if(active>=0 && !readMode && !pasteClipboardImage(documents[active].edit))
                sci(documents[active].edit,SCI_PASTE);
            break;
        case ID_EDIT_DELETE:
            if(focusInTextField()) SendMessageW(GetFocus(),WM_CLEAR,0,0);
            else if(active>=0 && !readMode) sci(documents[active].edit,SCI_CLEAR);
            break;
        case ID_EDIT_SELECT_ALL:
            if(focusInTextField()) SendMessageW(GetFocus(),EM_SETSEL,0,-1);
            else if(readMode) SendMessageW(preview,EM_SETSEL,0,-1);
            else if(active>=0) sci(documents[active].edit,SCI_SELECTALL);
            break;
        case ID_EDIT_SELECT_LINE: if(active>=0 && !readMode) {
            HWND editor=documents[active].edit;
            auto line=sci(editor,SCI_LINEFROMPOSITION,sci(editor,SCI_GETCURRENTPOS));
            sci(editor,SCI_SETSEL,sci(editor,SCI_POSITIONFROMLINE,line),sci(editor,SCI_GETLINEENDPOSITION,line));
            break;
        }
        case ID_EDIT_LINE_DUPLICATE: if(active>=0 && !readMode) sci(documents[active].edit,SCI_LINEDUPLICATE); break;
        case ID_EDIT_LINE_DELETE: if(active>=0 && !readMode) sci(documents[active].edit,SCI_LINEDELETE); break;
        case ID_EDIT_LINE_UP: if(active>=0 && !readMode) sci(documents[active].edit,SCI_MOVESELECTEDLINESUP); break;
        case ID_EDIT_LINE_DOWN: if(active>=0 && !readMode) sci(documents[active].edit,SCI_MOVESELECTEDLINESDOWN); break;
        case ID_EDIT_UPPER: if(active>=0 && !readMode) sci(documents[active].edit,SCI_UPPERCASE); break;
        case ID_EDIT_LOWER: if(active>=0 && !readMode) sci(documents[active].edit,SCI_LOWERCASE); break;
        case ID_EDIT_INDENT: if(active>=0 && !readMode) sci(documents[active].edit,SCI_TAB); break;
        case ID_EDIT_UNINDENT: if(active>=0 && !readMode) sci(documents[active].edit,SCI_BACKTAB); break;
        case ID_EDIT_EOL_CRLF: case ID_EDIT_EOL_LF: case ID_EDIT_EOL_CR:
            if(active>=0 && !readMode) {
                int mode=LOWORD(w)==ID_EDIT_EOL_CRLF?SC_EOL_CRLF:LOWORD(w)==ID_EDIT_EOL_LF?SC_EOL_LF:SC_EOL_CR;
                sci(documents[active].edit,SCI_CONVERTEOLS,mode);
                sci(documents[active].edit,SCI_SETEOLMODE,mode);
                documents[active].lineEnding=mode==SC_EOL_CRLF?L"CRLF":mode==SC_EOL_LF?L"LF":L"CR";
                synchronizeDocumentMetadata(active);
                updateStatus();
            }
            break;
    }
}
