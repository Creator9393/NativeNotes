#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "OutlinePanel.h"
#include "AppState.h"
#include "MarkdownHeading.h"
#include "MarkdownPreviewInternal.h"
#include "TextUtil.h"
#include "NoteLinks.h"
#include "ThemePalette.h"
#include "DialogAppearance.h"
#include "LargeDocument.h"
#include "SplitView.h"
#include "AutoScroll.h"
#include "Scintilla.h"
#include "Ids.h"
#include "../resources/SplitStrings.h"
#include <commctrl.h>
#include <uxtheme.h>
#include <windowsx.h>
#include <algorithm>

namespace {
HWND outline{};
HWND sourceEdit{};
bool shown=false,dirty=true,updating=false,highlighting=false;
std::vector<OutlineHeading> entries;
std::vector<HTREEITEM> items;

int selectedRow() {
    auto selected=TreeView_GetSelection(outline);
    TVITEMW item{}; item.hItem=selected; item.mask=TVIF_PARAM;
    return selected && TreeView_GetItem(outline,&item) && item.lParam>0?static_cast<int>(item.lParam)-1:-1;
}
LRESULT CALLBACK outlineProc(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR) {
    if(msg==WM_LBUTTONUP) {
        TVHITTESTINFO hit{}; hit.pt={GET_X_LPARAM(l),GET_Y_LPARAM(l)}; TreeView_HitTest(h,&hit);
        if(hit.hItem && (hit.flags&(TVHT_ONITEMLABEL|TVHT_ONITEMRIGHT|TVHT_ONITEMICON))) {
            TVITEMW item{}; item.hItem=hit.hItem; item.mask=TVIF_PARAM;
            if(TreeView_GetItem(h,&item) && item.lParam>0) {
                auto result=DefSubclassProc(h,msg,w,l);
                navigateOutlineHeading(static_cast<size_t>(item.lParam-1)); return result;
            }
        }
    }
    if(msg==WM_KEYDOWN && w==VK_RETURN) {
        int index=selectedRow(); if(index>=0) navigateOutlineHeading(static_cast<size_t>(index));
        return 0;
    }
    if(msg==WM_NCDESTROY) {
        outline=nullptr; sourceEdit=nullptr; entries.clear(); items.clear(); shown=false; dirty=true;
    }
    return DefSubclassProc(h,msg,w,l);
}
}
std::vector<OutlineHeading> parseOutline(const std::string& bytes) {
    std::vector<OutlineHeading> result;
    CodeFence fence;
    size_t start=0; int number=0;
    while(start<bytes.size()) {
        auto end=bytes.find_first_of("\r\n",start);
        if(end==std::string::npos) end=bytes.size();
        auto line=wideUtf8(bytes.substr(start,end-start));
        if(fence.marker) {
            if(closingFence(line,fence)) fence={};
        } else {
            fence=openingFence(line);
            if(!fence.marker) {
                auto heading=markdownHeading(line);
                if(heading.level) result.push_back({static_cast<int>(heading.level),number,start,std::move(heading.text)});
            }
        }
        if(end==bytes.size()) break;
        if(bytes[end]=='\r' && end+1<bytes.size() && bytes[end+1]=='\n') ++end;
        start=end+1; ++number;
    }
    return result;
}
HWND createOutline(HWND owner) {
    if(IsWindow(outline)) return outline;
    outline=CreateWindowExW(0,WC_TREEVIEWW,L"",WS_CHILD|WS_CLIPSIBLINGS|WS_TABSTOP|TVS_SHOWSELALWAYS|
        TVS_HASBUTTONS|TVS_LINESATROOT|TVS_FULLROWSELECT|TVS_NOHSCROLL,0,0,1,1,owner,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_OUTLINE_TREE)),GetModuleHandleW(nullptr),nullptr);
    if(outline) {
        TreeView_SetExtendedStyle(outline,TVS_EX_DOUBLEBUFFER,TVS_EX_DOUBLEBUFFER);
        TreeView_SetIndent(outline,18);
        SendMessageW(outline,WM_SETFONT,reinterpret_cast<WPARAM>(uiFont),TRUE);
        SetWindowSubclass(outline,outlineProc,1,0);
        installAutoScroll(outline,AutoScrollSurface::Tree);
        themeOutline();
    }
    return outline;
}
void showOutline(bool visible) {
    if(!outline) return;
    if(shown==visible) return;
    shown=visible;
    ShowWindow(outline,visible?SW_SHOW:SW_HIDE);
    if(visible) refreshOutline(true);
    else if(mainWindow) KillTimer(mainWindow,outlineRefreshTimer);
}
HWND outlineWindow() { return outline; }
void themeOutline() {
    if(!outline) return;
    SetWindowTheme(outline,dark?L"DarkMode_Explorer":L"Explorer",nullptr);
    useThemedTreeFocus(outline);
    TreeView_SetBkColor(outline,themeColor(Tone::Sidebar,dark?RGB(31,31,31):RGB(249,249,249)));
    TreeView_SetTextColor(outline,activePaletteTone(Tone::Text));
    RedrawWindow(outline,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_UPDATENOW);
}
void scheduleOutlineRefresh(HWND edit) {
    if(!shown || active<0 || active>=static_cast<int>(documents.size()) || !sameDocument(edit,documents[active].edit)) return;
    dirty=true;
    SetTimer(mainWindow,outlineRefreshTimer,180,nullptr);
}
void refreshOutline(bool force) {
    if(!shown || !outline || paneContextTemporary() || updating) return;
    HWND edit=active>=0 && active<static_cast<int>(documents.size())?documents[active].edit:nullptr;
    if(!force && !dirty && sourceEdit==edit) { updateOutlineHighlight(); return; }
    KillTimer(mainWindow,outlineRefreshTimer);
    std::vector<OutlineHeading> next;
    if(edit && !largeDocument(edit)) {
        auto length=static_cast<size_t>(sci(edit,SCI_GETLENGTH));
        std::string text(length+1,'\0');
        sci(edit,SCI_GETTEXT,text.size(),reinterpret_cast<LPARAM>(text.data())); text.resize(length);
        next=parseOutline(text);
    }
    const bool sameStructure=sourceEdit==edit && next.size()==entries.size() &&
        std::equal(next.begin(),next.end(),entries.begin(),[](const auto& a,const auto& b) {
            return a.level==b.level && a.text==b.text;
        });
    sourceEdit=edit; entries=std::move(next); dirty=false;
    if(!sameStructure || (items.empty() && TreeView_GetCount(outline)==0)) {
        updating=true;
        SendMessageW(outline,WM_SETREDRAW,FALSE,0); TreeView_DeleteAllItems(outline); items.clear();
        std::vector<std::pair<int,HTREEITEM>> ancestors;
        for(size_t i=0;i<entries.size();++i) {
            auto& heading=entries[i];
            while(!ancestors.empty() && ancestors.back().first>=heading.level) ancestors.pop_back();
            TVINSERTSTRUCTW row{}; row.hParent=ancestors.empty()?TVI_ROOT:ancestors.back().second; row.hInsertAfter=TVI_LAST;
            row.item.mask=TVIF_TEXT|TVIF_PARAM; row.item.pszText=heading.text.data(); row.item.lParam=static_cast<LPARAM>(i+1);
            auto inserted=TreeView_InsertItem(outline,&row); items.push_back(inserted);
            ancestors.push_back({heading.level,inserted});
        }
        if(entries.empty()) {
            auto label=wikiUiText(IDS_OUTLINE_EMPTY);
            TVINSERTSTRUCTW row{}; row.hParent=TVI_ROOT; row.hInsertAfter=TVI_LAST; row.item.mask=TVIF_TEXT; row.item.pszText=label.data();
            TreeView_InsertItem(outline,&row);
        }
        for(auto item:items) if(TreeView_GetChild(outline,item)) TreeView_Expand(outline,item,TVE_EXPAND);
        SendMessageW(outline,WM_SETREDRAW,TRUE,0); InvalidateRect(outline,nullptr,TRUE);
        updating=false;
    }
    updateOutlineHighlight();
}
void updateOutlineHighlight() {
    if(!shown || !outline || updating || highlighting || dirty || active<0 ||
       active>=static_cast<int>(documents.size()) || sourceEdit!=documents[active].edit || paneContextTemporary()) return;
    highlighting=true;
    int row=-1;
    if(readMode && preview && !entries.empty()) {
        POINTL top{20,12};
        const LONG position=static_cast<LONG>(SendMessageW(preview,EM_CHARFROMPOS,0,reinterpret_cast<LPARAM>(&top)));
        for(size_t i=0;i<entries.size();++i) {
            auto cp=previewHeadingPosition(entries[i].byteOffset);
            if(cp>position) break;
            if(cp>=0) row=static_cast<int>(i);
        }
    } else {
        const auto caret=static_cast<size_t>(sci(sourceEdit,SCI_GETCURRENTPOS));
        auto found=std::upper_bound(entries.begin(),entries.end(),caret,[](size_t pos,const OutlineHeading& heading){return pos<heading.byteOffset;});
        row=static_cast<int>(found-entries.begin())-1;
    }
    HTREEITEM selection=row>=0 && static_cast<size_t>(row)<items.size()?items[row]:nullptr;
    if(TreeView_GetSelection(outline)!=selection) {
        updating=true;
        TreeView_SelectItem(outline,selection);
        updating=false;
    }
    highlighting=false;
}
bool navigateOutlineHeading(size_t index) {
    if(!shown || active<0 || index>=entries.size()) return false;
    if(dirty) {
        auto old=entries[index];
        refreshOutline(true);
        if(index>=entries.size() || entries[index].level!=old.level || entries[index].text!=old.text) return false;
    }
    if(sourceEdit!=documents[active].edit) return false;
    const auto entry=entries[index];
    sci(sourceEdit,SCI_ENSUREVISIBLE,entry.line);
    sci(sourceEdit,SCI_GOTOPOS,entry.byteOffset); sci(sourceEdit,SCI_SCROLLCARET);
    if(readMode) {
        auto position=previewHeadingPosition(entry.byteOffset);
        if(position>=0) scrollPreviewToPosition(position);
    }
    if(index<items.size()) { updating=true; TreeView_SelectItem(outline,items[index]); updating=false; }
    SetFocus(readMode?preview:sourceEdit);
    return true;
}
bool handleOutlineNotify(NMHDR* header,LRESULT& result) {
    if(!outline || header->hwndFrom!=outline) return false;
    if(header->code==NM_CUSTOMDRAW) {
        auto* draw=reinterpret_cast<NMTVCUSTOMDRAW*>(header);
        if(draw->nmcd.dwDrawStage==CDDS_PREPAINT) { result=CDRF_NOTIFYITEMDRAW; return true; }
        if(draw->nmcd.dwDrawStage==CDDS_ITEMPREPAINT) {
            const bool selected=(draw->nmcd.uItemState&CDIS_SELECTED)!=0 ||
                reinterpret_cast<HTREEITEM>(draw->nmcd.dwItemSpec)==TreeView_GetSelection(outline);
            draw->clrText=activePaletteTone(Tone::Text);
            draw->clrTextBk=selected?activePaletteTone(Tone::Selection):activePaletteTone(Tone::Sidebar);
            result=CDRF_NOTIFYPOSTPAINT; return true;
        }
        if(draw->nmcd.dwDrawStage==CDDS_ITEMPOSTPAINT) {
            drawThemedTreeFocus(outline,draw->nmcd.hdc,reinterpret_cast<HTREEITEM>(draw->nmcd.dwItemSpec));
            result=CDRF_DODEFAULT; return true;
        }
    }
    result=0; return true;
}
