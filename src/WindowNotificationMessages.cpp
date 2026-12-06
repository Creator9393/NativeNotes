#define UNICODE
#define _UNICODE
#include "UiLanguage.h"
#include "../resources/MenuUiStrings.h"
#include "DialogAppearance.h"
#include "ThemePalette.h"
#include <windows.h>
#include "TagSearch.h"
#include "WikiCompletion.h"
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
#include "MarkdownPreview.h"
#include "FindReplace.h"
#include "StatusBar.h"
#include "Commands.h"
#include "WindowMessageHandlers.h"
#include "FileTree.h"
#include "ContextMenus.h"
#include "VaultSearch.h"
#include "Folding.h"
#include "SyntaxHighlight.h"
#include "SplitView.h"
#include "OutlinePanel.h"
#include "BacklinkPanel.h"
#include "LocalGraphPanel.h"
#include "LargeDocument.h"

LRESULT handleWindowNotify(HWND h,LPARAM l) {
        auto* n=reinterpret_cast<NMHDR*>(l);
        LRESULT outlineResult=0;
        if(handleRightPanelNotify(n,outlineResult) || handleOutlineNotify(n,outlineResult)) return outlineResult;
        if(n->hwndFrom==vaultResultsTree) return handleVaultSearchNotify(n);
        if (isPaneTab(n->hwndFrom) && n->code==TCN_SELCHANGE) { selectDocument(documentForTab(n->hwndFrom,TabCtrl_GetCurSel(n->hwndFrom))); return 0; }
        if (n->hwndFrom==tree) {
            if(n->code==TVN_SELCHANGEDW && !restoringTree) {
                auto* change=reinterpret_cast<NMTREEVIEWW*>(l);
                auto path=treeItemPath(change->itemNew.hItem);
                std::error_code ec;
                if(!path.empty() && std::filesystem::is_directory(path,ec)) lastSelectedFolder=std::move(path);
            }
            if(n->code==TVN_KEYDOWN) {
                auto* key=reinterpret_cast<NMTVKEYDOWN*>(l);
                if(key->wVKey==VK_F2) { renameSelected(); return 0; }
                if(key->wVKey==VK_DELETE) {
                    deleteSelected((GetKeyState(VK_SHIFT)&0x8000)!=0);
                    return 0;
                }
                if(key->wVKey==VK_RETURN) {
                    HTREEITEM item=TreeView_GetSelection(tree);
                    if(item) {
                        TVITEMW selected{}; selected.mask=TVIF_PARAM; selected.hItem=item;
                        if(TreeView_GetItem(tree,&selected) && selected.lParam) {
                            auto* path=reinterpret_cast<std::wstring*>(selected.lParam);
                            std::error_code ec;
                            if(std::filesystem::is_directory(*path,ec)) TreeView_Expand(tree,item,TVE_TOGGLE);
                            else if(std::filesystem::is_regular_file(*path,ec)) loadFile(*path);
                        }
                    }
                    return 0;
                }
            }
            if (n->code==NM_CUSTOMDRAW) {
                auto* cd=reinterpret_cast<NMTVCUSTOMDRAW*>(l);
                if (cd->nmcd.dwDrawStage==CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
                if (cd->nmcd.dwDrawStage==CDDS_ITEMPREPAINT) {
                    bool selected=(cd->nmcd.uItemState&CDIS_SELECTED)!=0;
                    cd->clrText=themeColor(Tone::Text,dark?(selected?RGB(255,255,255):RGB(227,227,227)):(selected?RGB(0,0,0):RGB(31,31,31)));
                    cd->clrTextBk=selected?(themeColor(Tone::Selection,dark?RGB(38,79,120):RGB(204,228,247),dark)):(themeColor(Tone::Sidebar,dark?RGB(31,31,31):RGB(249,249,249),dark));
                    return CDRF_NOTIFYPOSTPAINT;
                }
                if(cd->nmcd.dwDrawStage==CDDS_ITEMPOSTPAINT) {
                    TVITEMW row{}; row.mask=TVIF_PARAM; row.hItem=reinterpret_cast<HTREEITEM>(cd->nmcd.dwItemSpec);
                    drawThemedTreeFocus(tree,cd->nmcd.hdc,row.hItem);
                    if(TreeView_GetItem(tree,&row) && row.lParam) {
                        auto* path=reinterpret_cast<std::wstring*>(row.lParam);
                        bool dirtyItem=false;
                        for(const auto& doc:documents) if(doc.dirty && !doc.path.empty() && _wcsicmp(doc.path.c_str(),path->c_str())==0) { dirtyItem=true; break; }
                        if(dirtyItem) {
                            RECT bounds{}; GetClientRect(tree,&bounds);
                            RECT itemRect{}; if(TreeView_GetItemRect(tree,row.hItem,&itemRect,FALSE)) {
                                int x=bounds.right-12, y=(itemRect.top+itemRect.bottom)/2;
                                HBRUSH dot=CreateSolidBrush(themeColor(Tone::Link,dark?RGB(76,162,230):RGB(15,108,189),dark));
                                HPEN pen=CreatePen(PS_NULL,0,0); HGDIOBJ oldBrush=SelectObject(cd->nmcd.hdc,dot), oldPen=SelectObject(cd->nmcd.hdc,pen);
                                Ellipse(cd->nmcd.hdc,x-3,y-3,x+3,y+3);
                                SelectObject(cd->nmcd.hdc,oldPen); SelectObject(cd->nmcd.hdc,oldBrush);
                                DeleteObject(pen); DeleteObject(dot);
                            }
                        }
                    }
                    return CDRF_DODEFAULT;
                }
            }
            if (n->code==TVN_ITEMEXPANDINGW) {
                auto* x=reinterpret_cast<NMTREEVIEWW*>(l);
                if(x->action==TVE_EXPAND && !restoringTree) treeFirstVisibleBeforeExpand=TreeView_GetFirstVisible(tree);
                if (x->action==TVE_EXPAND && !TreeView_GetChild(tree,x->itemNew.hItem)) {
                    auto* path=reinterpret_cast<std::wstring*>(x->itemNew.lParam);
                    if (path) fillFolder(x->itemNew.hItem,*path);
                }
            }
            if(n->code==TVN_ITEMEXPANDEDW) {
                auto* x=reinterpret_cast<NMTREEVIEWW*>(l);
                if(x->action==TVE_EXPAND && !restoringTree && treeFirstVisibleBeforeExpand) {
                    PostMessageW(h,WM_APP+5,reinterpret_cast<WPARAM>(treeFirstVisibleBeforeExpand),0);
                    treeFirstVisibleBeforeExpand=nullptr;
                }
            }
            if (n->code==NM_DBLCLK) {
                auto path=selectedTreePath(); std::error_code ec;
                if (!path.empty() && std::filesystem::is_regular_file(path,ec)) loadFile(path);
            }
            if (n->code==TVN_ENDLABELEDITW) {
                auto* x=reinterpret_cast<NMTVDISPINFOW*>(l);
                if (!x->item.pszText || !validRenameName(x->item.pszText)) {
                    if(x->item.pszText) themedMessageBox(h,tr(IDS_MUI_BAD_RENAME),tr(IDS_MUI_RENAME),MB_ICONWARNING);
                    return FALSE;
                }
                auto old=selectedTreePath();
                if (old.empty()) return FALSE;
                auto destination=std::filesystem::path(old).parent_path()/x->item.pszText;
                if (_wcsicmp(destination.c_str(),old.c_str())==0) return FALSE;
                std::error_code ec;
                if (std::filesystem::exists(destination,ec)) { themedMessageBox(h,tr(IDS_MUI_EXISTING_ITEM),tr(IDS_MUI_RENAME),MB_ICONWARNING); return FALSE; }
                if(!commitTreeRename(old,destination.wstring())) { themedMessageBox(h,tr(IDS_MUI_RENAME_FAILED),tr(IDS_MUI_ERROR),MB_ICONERROR); return FALSE; }
                PostMessageW(h,WM_APP+1,0,0); return FALSE;
            }
        }
        if(handleWikiCompletionNotify(n)) return 0;
        if (n->code==SCN_MODIFIED) {
            auto* change=reinterpret_cast<SCNotification*>(l);
            // Fenced-code lexing updates document line states and styles.
            // Neither changes note metadata; do not rebuild status/title
            // on each lexical notification while typing a code block.
            if((change->modificationType&(SC_MOD_CHANGELINESTATE|SC_MOD_CHANGESTYLE)) &&
               !(change->modificationType&(SC_MOD_INSERTTEXT|SC_MOD_DELETETEXT))) return 0;
            if((change->modificationType&(SC_MOD_INSERTTEXT|SC_MOD_DELETETEXT)) &&
               !markedLargeDocument(n->hwndFrom) &&
               (largeDocument(n->hwndFrom) || largeDocumentLine(n->hwndFrom,change->position) ||
                largeDocumentLine(n->hwndFrom,change->position+((change->modificationType&SC_MOD_INSERTTEXT)?change->length:0)))) {
                for(const auto& view:documents)
                    if(sameDocument(view.edit,n->hwndFrom)) markLargeDocument(view.edit);
                PostMessageW(h,largeDocumentMessage,reinterpret_cast<WPARAM>(n->hwndFrom),0);
            }
            if(change->modificationType&(SC_MOD_INSERTTEXT|SC_MOD_DELETETEXT)) scheduleTagSearchRefresh();
            if(change->modificationType&(SC_MOD_INSERTTEXT|SC_MOD_DELETETEXT)) {
                scheduleSessionRecovery();
                scheduleSplitReaderRefresh(n->hwndFrom);
                scheduleOutlineRefresh(n->hwndFrom);
                scheduleLocalGraphRefresh(n->hwndFrom);
            }
            if(change->modificationType&(SC_MOD_INSERTTEXT|SC_MOD_DELETETEXT))
                for(const auto& document:documents) if(document.edit==n->hwndFrom && effectiveLanguage(document)==SyntaxLanguage::Markdown) { refreshMarkdownFolds(document.edit); break; }
            if((change->modificationType&(SC_MOD_INSERTTEXT|SC_MOD_DELETETEXT)) && findVisible && !findRefreshPending && active>=0 && n->hwndFrom==documents[active].edit && findBox && GetWindowTextLengthW(findBox)>0) {
                findRefreshPending=true; PostMessageW(h,WM_APP+4,0,0);
            }
            for (size_t i=0;i<documents.size();++i) if(documents[i].edit==n->hwndFrom) {
                if(change->modificationType&(SC_MOD_INSERTTEXT|SC_MOD_DELETETEXT)) {
                    const bool large=largeDocument(documents[i].edit);
                    documents[i].characters=static_cast<size_t>(large?sci(documents[i].edit,SCI_GETLENGTH):
                        sci(documents[i].edit,SCI_COUNTCHARACTERS,0,sci(documents[i].edit,SCI_GETLENGTH)));
                    if(change->linesAdded!=0 && !large) documents[i].lineEnding=editorLineEnding(documents[i].edit);
                    synchronizeDocumentMetadata(static_cast<int>(i));
                }
                if(documents[i].path.empty()) {
                    if(static_cast<int>(i)==active) updateTitle();
                    else refreshDocumentTab(static_cast<int>(i));
                } else if(static_cast<int>(i)==active && !paneContextTemporary()) updateStatus();
                break;
            }
        }
        if(n->code==SCN_MARGINCLICK) {
            auto* click=reinterpret_cast<SCNotification*>(l);
            handleFoldMarginClick(n->hwndFrom,click->margin,click->position);
        }
        if(n->code==SCN_UPDATEUI && active>=0 && documents[active].edit==n->hwndFrom && !paneContextTemporary()) { updateStatus(); updateOutlineHighlight(); }
        if (n->code==SCN_SAVEPOINTLEFT || n->code==SCN_SAVEPOINTREACHED) {
            for (size_t i=0;i<documents.size();++i) if (documents[i].edit==n->hwndFrom) {
                documents[i].dirty=documents[i].recovered || n->code==SCN_SAVEPOINTLEFT;
                synchronizeDocumentMetadata(static_cast<int>(i));
                if (static_cast<int>(i)==active) updateTitle();
                else refreshDocumentTab(static_cast<int>(i));
                invalidatePaneTabs(); InvalidateRect(tree,nullptr,FALSE); break;
            }
        }
        return 0;
}
