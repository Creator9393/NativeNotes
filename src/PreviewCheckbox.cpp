#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "PreviewCheckbox.h"
#include "AppState.h"
#include "Scintilla.h"
#include "SplitView.h"
#include "FindReplace.h"
#include <algorithm>

namespace {
bool mutating=false;
struct Selection {
    LRESULT anchor{},caret{},anchorSpace{},caretSpace{};
};
struct EditorPosition {
    HWND edit{};
    LRESULT topDocumentLine{},topWrappedOffset{},x{},main{};
    std::vector<Selection> selections;
    explicit EditorPosition(HWND h):edit(h),x(sci(h,SCI_GETXOFFSET)),main(sci(h,SCI_GETMAINSELECTION)) {
        const auto first=sci(h,SCI_GETFIRSTVISIBLELINE);
        topDocumentLine=sci(h,SCI_DOCLINEFROMVISIBLE,first);
        topWrappedOffset=std::max<LRESULT>(0,first-sci(h,SCI_VISIBLEFROMDOCLINE,topDocumentLine));
        auto count=sci(h,SCI_GETSELECTIONS);
        for(LRESULT i=0;i<count;++i) selections.push_back({
            sci(h,SCI_GETSELECTIONNANCHOR,i),sci(h,SCI_GETSELECTIONNCARET,i),
            sci(h,SCI_GETSELECTIONNANCHORVIRTUALSPACE,i),sci(h,SCI_GETSELECTIONNCARETVIRTUALSPACE,i)});
    }
    void restore(LRESULT start,LRESULT originalEnd) const {
        if(!IsWindow(edit) || selections.empty()) return;
        auto shifted=[&](LRESULT position) {
            if(position<=start) return position;
            if(position<originalEnd) return start+1;
            return position+1-(originalEnd-start);
        };
        if(sci(edit,SCI_GETSELECTIONS)!=static_cast<LRESULT>(selections.size())) {
            sci(edit,SCI_CLEARSELECTIONS);
            sci(edit,SCI_SETSELECTION,shifted(selections.front().caret),shifted(selections.front().anchor));
            for(size_t i=1;i<selections.size();++i)
                sci(edit,SCI_ADDSELECTION,shifted(selections[i].caret),shifted(selections[i].anchor));
        } else {
            for(size_t i=0;i<selections.size();++i) {
                const auto anchor=shifted(selections[i].anchor),caret=shifted(selections[i].caret);
                if(sci(edit,SCI_GETSELECTIONNANCHOR,i)!=anchor)
                    sci(edit,SCI_SETSELECTIONNANCHOR,i,anchor);
                if(sci(edit,SCI_GETSELECTIONNCARET,i)!=caret)
                    sci(edit,SCI_SETSELECTIONNCARET,i,caret);
            }
        }
        for(size_t i=0;i<selections.size();++i) {
            if(sci(edit,SCI_GETSELECTIONNANCHORVIRTUALSPACE,i)!=selections[i].anchorSpace)
                sci(edit,SCI_SETSELECTIONNANCHORVIRTUALSPACE,i,selections[i].anchorSpace);
            if(sci(edit,SCI_GETSELECTIONNCARETVIRTUALSPACE,i)!=selections[i].caretSpace)
                sci(edit,SCI_SETSELECTIONNCARETVIRTUALSPACE,i,selections[i].caretSpace);
        }
        if(sci(edit,SCI_GETMAINSELECTION)!=main) sci(edit,SCI_SETMAINSELECTION,main);
        // Wrapped line numbers can change when Scintilla recomputes layout
        // after a shared edit. Keep the same source line and its wrap offset.
        const auto top=sci(edit,SCI_VISIBLEFROMDOCLINE,topDocumentLine);
        const auto wrapped=std::max<LRESULT>(1,sci(edit,SCI_WRAPCOUNT,topDocumentLine));
        if(top>=0) sci(edit,SCI_SETFIRSTVISIBLELINE,top+std::min(topWrappedOffset,wrapped-1));
        sci(edit,SCI_SETXOFFSET,x);
    }
};
wchar_t characterAt(HWND h,LONG cp) {
    wchar_t text[2]{};
    TEXTRANGEW range{{cp,cp+1},text};
    return SendMessageW(h,EM_GETTEXTRANGE,0,reinterpret_cast<LPARAM>(&range))==1?text[0]:0;
}
bool replaceGlyph(HWND reader,CHARRANGE range,bool checked) {
    if(range.cpMax!=range.cpMin+1 || range.cpMin<0) return false;
    const auto old=characterAt(reader,range.cpMin),value=checked?L'☑':L'☐';
    if(old==value) return true;
    if(old!=L'☑' && old!=L'☐') return false;
    POINT scroll{};
    POINTL before{},after{};
    CHARRANGE selection{};
    SendMessageW(reader,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
    SendMessageW(reader,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&before),range.cpMin);
    SendMessageW(reader,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&selection));
    const auto length=GetWindowTextLengthW(reader);
    const bool readOnly=(GetWindowLongPtrW(reader,GWL_STYLE)&ES_READONLY)!=0;
    const bool visible=(GetWindowLongPtrW(reader,GWL_STYLE)&WS_VISIBLE)!=0;
    if(visible) SendMessageW(reader,WM_SETREDRAW,FALSE,0);
    if(readOnly) SendMessageW(reader,EM_SETREADONLY,FALSE,0);
    SendMessageW(reader,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&range));
    wchar_t glyph[]={value,0};
    SendMessageW(reader,EM_REPLACESEL,FALSE,reinterpret_cast<LPARAM>(glyph));
    SendMessageW(reader,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&selection));
    if(readOnly) SendMessageW(reader,EM_SETREADONLY,TRUE,0);
    SendMessageW(reader,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
    SendMessageW(reader,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&after),range.cpMin);
    bool inView=false;
    RECT area{}; GetClientRect(reader,&area);
    inView=before.y>=0 && before.y<area.bottom;
    if(inView && after.y!=before.y) {
        POINT adjusted{scroll.x,std::max(0L,scroll.y+after.y-before.y)};
        SendMessageW(reader,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&adjusted));
    }
    if(visible) SendMessageW(reader,WM_SETREDRAW,TRUE,0);
    // RichEdit invalidates the edited line itself. Also invalidate its
    // visible area after reenabling redraw (without streaming a new document).
    if(inView) {
        RECT row{0,std::max(0L,before.y-2),area.right,
            std::min(area.bottom,before.y+MulDiv(64,GetDpiForWindow(reader),96))};
        InvalidateRect(reader,&row,FALSE);
    }
    HideCaret(reader);
    return characterAt(reader,range.cpMin)==value && GetWindowTextLengthW(reader)==length;
}
void refreshReaderCheckbox(HWND reader,int index,size_t sourceByte,bool checked,bool remap) {
    auto found=std::find_if(previewActions.begin(),previewActions.end(),[&](const auto& item) {
        return item.checkbox && item.sourceByte==sourceByte;
    });
    if(remap || found==previewActions.end() || !replaceGlyph(reader,found->range,checked))
        updatePreviewKeepingPosition();
    capturePreviewPosition(index,reader);
}
}

bool previewCheckboxMutation() { return mutating; }
bool togglePreviewCheckbox(HWND reader,const PreviewAction& action) {
    if(!action.checkbox || active<0 || reader!=preview || !readMode) return false;
    const auto sourceByte=action.sourceByte;
    auto edit=documents[active].edit;
    const auto end=sci(edit,SCI_POSITIONAFTER,sourceByte);
    if(!sourceByte || end<=static_cast<LRESULT>(sourceByte) || end>=sci(edit,SCI_GETLENGTH) ||
       sci(edit,SCI_GETCHARAT,sourceByte-1)!='[' || sci(edit,SCI_GETCHARAT,end)!=']') return false;
    const char current=static_cast<char>(sci(edit,SCI_GETCHARAT,sourceByte));
    const char value=current==' '?'x':' ';
    std::vector<EditorPosition> positions;
    for(const auto& doc:documents) if(sameDocument(edit,doc.edit)) positions.emplace_back(doc.edit);
    const auto oldStart=sci(edit,SCI_GETTARGETSTART),oldEnd=sci(edit,SCI_GETTARGETEND);
    const auto readOnly=sci(edit,SCI_GETREADONLY);
    struct Mutation { Mutation(){mutating=true;} ~Mutation(){mutating=false;} };
    {
        Mutation guard;
        sci(edit,SCI_SETREADONLY,FALSE);
        sci(edit,SCI_SETTARGETSTART,sourceByte);
        sci(edit,SCI_SETTARGETEND,end);
        sci(edit,SCI_REPLACETARGET,1,reinterpret_cast<LPARAM>(&value));
        sci(edit,SCI_SETTARGETSTART,oldStart); sci(edit,SCI_SETTARGETEND,oldEnd);
        sci(edit,SCI_SETREADONLY,readOnly);
        for(const auto& position:positions) position.restore(static_cast<LRESULT>(sourceByte),end);
    }
    if(sci(edit,SCI_GETCHARAT,sourceByte)!=value) return false;
    const bool remap=end!=static_cast<LRESULT>(sourceByte)+1;
    if(splitViewEnabled()) {
        for(int pane=0;pane<2;++pane) {
            auto index=selectedPaneDocument(pane);
            auto view=paneReader(pane);
            if(index<0 || !documents[index].readMode || !sameDocument(edit,documents[index].edit) ||
               !(GetWindowLongPtrW(view,GWL_STYLE)&WS_VISIBLE)) continue;
            ScopedPaneView scope(pane);
            refreshReaderCheckbox(view,index,sourceByte,value=='x',remap);
        }
    } else refreshReaderCheckbox(reader,active,sourceByte,value=='x',remap);
    if(findVisible && findBox && GetWindowTextLengthW(findBox)>0) {
        findHighlightKey.clear(); findNext(false,true,true);
    }
    return true;
}
