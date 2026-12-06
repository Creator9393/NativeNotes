#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "SplitView.h"
#include "BacklinkPanel.h"
#include "OutlinePanel.h"
#include "LocalGraphPanel.h"
#include "VaultSearch.h"
#include <cstdio>

namespace {
struct Fixture {
    HWND owner{},other{};
    ULONG_PTR graphics{};
    ~Fixture() {
        if(IsWindow(owner)) DestroyWindow(owner);
        if(IsWindow(other)) DestroyWindow(other);
        if(graphics) Gdiplus::GdiplusShutdown(graphics);
    }
};
struct Selection {
    LRESULT caret{},anchor{},first{},last{};
};
Selection editorSelection(HWND edit) {
    return {sci(edit,SCI_GETCURRENTPOS),sci(edit,SCI_GETANCHOR),
            sci(edit,SCI_GETSELECTIONSTART),sci(edit,SCI_GETSELECTIONEND)};
}
bool sameSelection(Selection a,Selection b) {
    return a.caret==b.caret && a.anchor==b.anchor && a.first==b.first && a.last==b.last;
}
void pump() {
    MSG message{};
    while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE))
        if(message.message!=WM_QUIT) DispatchMessageW(&message);
}
bool focused(const char* phase,HWND target) {
    if(GetFocus()==target) return true;
    std::printf("%s: expected focus=%p, actual focus=%p, active=%p\n",
                phase,static_cast<void*>(target),static_cast<void*>(GetFocus()),static_cast<void*>(GetActiveWindow()));
    return false;
}
bool focusEditor(const char* phase,HWND edit,Selection expected) {
    if(focused(phase,edit) && sci(edit,SCI_GETFOCUS) && sci(edit,SCI_GETCARETWIDTH)>0 &&
       sameSelection(editorSelection(edit),expected)) return true;
    const auto actual=editorSelection(edit);
    std::printf("%s: Scintilla focus=%lld width=%lld caret/anchor=%lld/%lld, expected=%lld/%lld\n",
                phase,static_cast<long long>(sci(edit,SCI_GETFOCUS)),static_cast<long long>(sci(edit,SCI_GETCARETWIDTH)),
                static_cast<long long>(actual.caret),static_cast<long long>(actual.anchor),
                static_cast<long long>(expected.caret),static_cast<long long>(expected.anchor));
    return false;
}
bool leave(Fixture& app,HWND target,bool focusClearedFirst=false) {
    SetActiveWindow(app.owner);
    pump();
    SetFocus(target);
    if(GetActiveWindow()!=app.owner || !focused("before deactivation",target)) return false;
    // Some native activation sequences have already cleared keyboard focus
    // by the time the frame receives the deactivation notification.
    if(focusClearedFirst) SetFocus(nullptr);
    SetActiveWindow(app.other);
    SetFocus(app.other);
    // Simulate the application-level message also delivered during an
    // external thread/process switch; the second HWND is test-owned.
    SendMessageW(app.owner,WM_ACTIVATEAPP,FALSE,0);
    pump();
    return GetActiveWindow()==app.other && focused("while inactive",app.other);
}
bool enter(Fixture& app,const char* phase,HWND target) {
    SendMessageW(app.owner,WM_ACTIVATEAPP,TRUE,0);
    SetActiveWindow(app.owner);
    pump();
    return GetActiveWindow()==app.owner && focused(phase,target);
}
bool cycle(Fixture& app,const char* phase,HWND target,bool focusClearedFirst=false) {
    return leave(app,target,focusClearedFirst) && enter(app,phase,target);
}
}

int main() {
    // No actual desktop window is shown, no foreground-window calls and no
    // user files/settings are used. The native focus and activation messages
    // run exclusively on these two hidden HWNDs in this test process.
    Fixture app;
    Gdiplus::GdiplusStartupInput graphicsInput;
    if(Gdiplus::GdiplusStartup(&app.graphics,&graphicsInput,nullptr)!=Gdiplus::Ok) return 1;
    if(!LoadLibraryW(L"Scintilla.dll")) return 2;
    lexillaLibrary=LoadLibraryW(L"lexilla.dll");
    if(!lexillaLibrary || !(createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexillaLibrary,"CreateLexer")))) return 2;
    sessionPath.clear(); rootFolder.clear();
    auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc;
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc;
    if(!RegisterClassW(&bar) || !RegisterClassW(&wc)) return 3;
    app.owner=CreateWindowExW(0,wc.lpszClassName,L"Focus regression fixture",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
                              0,0,1120,760,nullptr,nullptr,instance,nullptr);
    app.other=CreateWindowExW(WS_EX_TOOLWINDOW,L"STATIC",L"Other fixture",WS_POPUP,
                              0,0,100,80,nullptr,nullptr,instance,nullptr);
    if(!app.owner || !app.other || documents.empty()) return 4;
    MSG initial{}; PeekMessageW(&initial,app.owner,WM_APP+3,WM_APP+3,PM_REMOVE);
    SetActiveWindow(app.owner);
    newDocument(L"", "# Heading\nfirst line\nsecond line\nthird line\nlast line\n");
    if(active<0) return 4;
    const auto left=documents[active].edit;
    sci(left,SCI_SETSEL,18,11); // reverse selection: caret and anchor matter
    const auto single=editorSelection(left);
    if(!cycle(app,"single editor activation",left) || !focusEditor("single editor activation",left,single)) return 5;
    if(!cycle(app,"editor focus cleared before deactivation",left,true) ||
       !focusEditor("editor focus cleared before deactivation",left,single)) return 6;
    sci(left,SCI_SETSEL,18,18);
    const auto caretOnly=editorSelection(left);
    if(!cycle(app,"single editor caret activation",left,true) ||
       !focusEditor("single editor caret activation",left,caretOnly)) return 20;
    SendMessageW(app.owner,WM_COMMAND,ID_READ,0);
    const auto singleReader=paneReader(0);
    if(!readMode || !singleReader || !cycle(app,"single reader activation",singleReader,true) || !readMode) return 21;
    SendMessageW(app.owner,WM_COMMAND,ID_READ,0);
    if(readMode || !focusEditor("back in single editor",left,caretOnly)) return 21;

    // Exercise two selected editor controls sharing a document, with
    // independently selected ranges and a different active pane each time.
    if(!enableSplitView(true)) return 7;
    const auto rightIndex=selectedPaneDocument(1);
    if(rightIndex<0) return 7;
    const auto right=documents[rightIndex].edit;
    if(right==left || !sameDocument(left,right)) return 7;
    sci(left,SCI_SETSEL,22,13);
    sci(right,SCI_SETSEL,27,34);
    const auto leftSelection=editorSelection(left),rightSelection=editorSelection(right);
    for(int pane:{0,1,0,1}) {
        HWND edit=pane?right:left;
        if(!cycle(app,"split editor activation",edit,true) || activePane()!=pane ||
           documents[active].edit!=edit || !focusEditor("split editor activation",edit,pane?rightSelection:leftSelection) ||
           !sameSelection(editorSelection(left),leftSelection) ||
           !sameSelection(editorSelection(right),rightSelection)) return 8;
    }

    SendMessageW(app.owner,WM_COMMAND,ID_READ,0);
    HWND reader=paneReader(1);
    if(!readMode || !reader) return 9;
    CHARRANGE readerSelection{2,9};
    SendMessageW(reader,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&readerSelection));
    SendMessageW(reader,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&readerSelection));
    if(!cycle(app,"split reader activation",reader,true) || activePane()!=1 || !readMode) return 9;
    CHARRANGE afterReader{};
    SendMessageW(reader,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&afterReader));
    if(readerSelection.cpMin!=afterReader.cpMin || readerSelection.cpMax!=afterReader.cpMax) return 9;
    SendMessageW(app.owner,WM_COMMAND,ID_READ,0);
    if(readMode || !focusEditor("back in split editor",right,rightSelection)) return 10;

    for(HWND field:{tree,filterBox}) {
        if(!cycle(app,"vault focus activation",field,true) || activePane()!=1) return 11;
    }
    showVaultSearch();
    if(!cycle(app,"vault search activation",vaultResultsTree,true)) return 12;
    leaveVaultSearch();
    showFind(true);
    if(!cycle(app,"find editor activation",findBox,true) ||
       !cycle(app,"replace editor activation",replaceBox,true)) return 13;
    hideFind();
    for(auto tab:{RightPanelTab::Backlinks,RightPanelTab::Outline,RightPanelTab::Graph}) {
        selectRightPanel(app.owner,tab);
        HWND target=tab==RightPanelTab::Backlinks?GetDlgItem(app.owner,ID_BACKLINK_LIST):
                    tab==RightPanelTab::Outline?outlineWindow():localGraphWindow();
        if(!target || !cycle(app,"right panel activation",target,true) ||
           !rightPanelOpen || rightPanelTab!=tab || activePane()!=1) return 14;
    }

    // A panel may be closed while its window had the last focus. Focus
    // should then fall back to the selected editor of the current pane.
    HWND panel=localGraphWindow();
    if(!leave(app,panel,true)) return 15;
    toggleRightPanel(app.owner);
    if(rightPanelOpen || !enter(app,"hidden panel fallback",right) ||
       !focusEditor("hidden panel fallback",right,rightSelection)) return 15;
    // A destroyed child must not be mistaken for a later keyboard target.
    HWND temporary=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP,
                                  0,0,100,24,app.owner,nullptr,instance,nullptr);
    if(!temporary || !leave(app,temporary,true)) return 16;
    DestroyWindow(temporary);
    if(!enter(app,"destroyed control fallback",right)) return 16;

    // A taskbar/click activation can produce WM_ACTIVATE before the focus
    // settles. An explicit new child focus still takes precedence over any
    // deferred restoration of the earlier editor.
    SetFocus(left);
    SetFocus(app.owner);
    SendMessageW(app.owner,WM_ACTIVATE,WA_CLICKACTIVE,reinterpret_cast<LPARAM>(app.other));
    SetFocus(tree);
    pump();
    if(!focused("click chose a new control",tree)) return 17;
    if(!cycle(app,"click-chosen control activation",tree,true)) return 17;
    SetFocus(left);
    SetFocus(app.owner);
    SendMessageW(app.owner,WM_ACTIVATE,WA_CLICKACTIVE,reinterpret_cast<LPARAM>(app.other));
    pump();
    if(!focusEditor("click activation",left,leftSelection)) return 18;

    // Send only the minimize/restore sequence to the fixture, rather than
    // actually minimizing or changing the user's desktop windows.
    RECT area{}; GetClientRect(app.owner,&area);
    SendMessageW(app.owner,WM_SIZE,SIZE_MINIMIZED,0);
    SendMessageW(app.owner,WM_ACTIVATE,MAKEWPARAM(WA_INACTIVE,1),reinterpret_cast<LPARAM>(app.other));
    SetFocus(app.owner);
    SendMessageW(app.owner,WM_ACTIVATE,MAKEWPARAM(WA_ACTIVE,1),reinterpret_cast<LPARAM>(app.other));
    pump();
    if(GetFocus()==left) return 19;
    SendMessageW(app.owner,WM_SIZE,SIZE_RESTORED,MAKELPARAM(area.right,area.bottom));
    pump();
    if(!focusEditor("minimize/restore",left,leftSelection) || activePane()!=0) return 19;

    std::puts("Native focus restored: single/split editors, selections, reader, vault/search/panels, stale targets, click and minimize/restore.");
    return 0;
}
