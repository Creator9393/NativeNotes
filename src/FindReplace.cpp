#define UNICODE
#define _UNICODE
#include "UiLanguage.h"
#include "../resources/DocumentUiStrings.h"
#include "ThemePalette.h"
#include "AppState.h"
#include "DialogAppearance.h"
#include "UiTextLayout.h"
#include "ScreenLayout.h"
#include "Ids.h"
#include "TextUtil.h"
#include "Documents.h"
#include "MarkdownPreview.h"
#include "PreviewCodeBlocks.h"
#include "PreviewCodeAppearance.h"
#include "FindReplace.h"
#include "StatusBar.h"
#include "Scintilla.h"
#include <uxtheme.h>
#include <algorithm>
#include <regex>
#include <cwctype>
#include <cwchar>
#include <climits>

LRESULT CALLBACK findTicksProc(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR) {
    if(msg==WM_ERASEBKGND) return 1;
    if(msg==WM_PAINT) {
        PAINTSTRUCT ps{}; HDC dc=BeginPaint(h,&ps); RECT area{}; GetClientRect(h,&area);
        HBRUSH back=CreateSolidBrush(themeColor(Tone::Hover,dark?RGB(47,47,47):RGB(230,230,230),dark)); FillRect(dc,&area,back); DeleteObject(back);
        LONG length=active<0?0:static_cast<LONG>(readMode?GetWindowTextLengthW(preview):sci(documents[active].edit,SCI_GETLENGTH));
        if(length>0) for(size_t i=0;i<findMatches.size();++i) {
            int y=static_cast<int>(static_cast<long long>(findMatches[i].cpMin)*max(1,area.bottom-3)/length);
            RECT tick{0,y,area.right,min(area.bottom,y+3)};
            HBRUSH color=CreateSolidBrush(static_cast<int>(i)+1==findCurrent?(themeColor(Tone::Link,dark?RGB(76,162,230):RGB(15,108,189),dark)):(dark?RGB(224,178,82):RGB(157,93,0)));
            FillRect(dc,&tick,color); DeleteObject(color);
        }
        EndPaint(h,&ps); return 0;
    }
    return DefSubclassProc(h,msg,w,l);
}
std::string fieldText(HWND field) {
    int length=GetWindowTextLengthW(field);
    std::wstring value(length+1,L'\0');
    GetWindowTextW(field,value.data(),length+1); value.resize(length);
    return utf8(value);
}
void showFind(bool replace) {
    findVisible=true; replaceVisible=replace; layout(); InvalidateRect(mainWindow,nullptr,TRUE); SetFocus(findBox);
}
static void setPreviewHighlights(const std::vector<CHARRANGE>& oldMatches,const std::vector<CHARRANGE>& newMatches) {
    if(!preview) return;
    POINT scroll{}; CHARRANGE selection{};
    SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
    SendMessageW(preview,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&selection));
    SendMessageW(preview,WM_SETREDRAW,FALSE,0);
    CHARFORMAT2W format{}; format.cbSize=sizeof(format); format.dwMask=CFM_BACKCOLOR;
    format.dwEffects=CFE_AUTOBACKCOLOR;
    for(const auto& match:oldMatches) {
        SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&match));
        SendMessageW(preview,EM_SETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&format));
        // Unlike ordinary prose, a code run has a real background color.
        // Removing a search result must not leave a body-colored hole in it.
        const auto& blocks=readerCodeBlocks(preview);
        auto it=std::lower_bound(blocks.begin(),blocks.end(),match.cpMin,[](const auto& block,LONG pos){return block.body.cpMax<=pos;});
        for(;it!=blocks.end() && it->body.cpMin<match.cpMax;++it) {
            CHARRANGE part{max(match.cpMin,it->body.cpMin),min(match.cpMax,it->body.cpMax)};
            if(part.cpMin>=part.cpMax) continue;
            auto restore=format; restore.dwEffects=0; restore.crBackColor=previewCodeBackground();
            SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&part));
            SendMessageW(preview,EM_SETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&restore));
        }
        const auto& inlineSpans=readerInlineCodes(preview);
        auto span=std::lower_bound(inlineSpans.begin(),inlineSpans.end(),match.cpMin,[](const auto& item,LONG pos){return item.range.cpMax<=pos;});
        for(;span!=inlineSpans.end() && span->range.cpMin<match.cpMax;++span) {
            CHARRANGE part{max(match.cpMin,span->range.cpMin),min(match.cpMax,span->range.cpMax)};
            if(part.cpMin>=part.cpMax) continue;
            auto restore=format; restore.dwEffects=0; restore.crBackColor=previewInlineCodeBackground();
            SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&part));
            SendMessageW(preview,EM_SETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&restore));
        }
    }
    format.dwEffects=0; format.crBackColor=previewSearchBackground();
    for(const auto& match:newMatches) {
        SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&match));
        SendMessageW(preview,EM_SETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&format));
    }
    SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&selection));
    SendMessageW(preview,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
    SendMessageW(preview,WM_SETREDRAW,TRUE,0);
    InvalidateRect(preview,nullptr,FALSE);
    previewHighlightsValid=!newMatches.empty();
}
void hideFind() {
    findVisible=false; findHighlightKey.clear();
    if(active>=0 && readMode && previewHighlightsValid) setPreviewHighlights(findMatches,{});
    findMatches.clear(); findCurrent=findTotal=0;
    for(const auto& document:documents) { sci(document.edit,SCI_SETINDICATORCURRENT,8); sci(document.edit,SCI_INDICATORCLEARRANGE,0,sci(document.edit,SCI_GETLENGTH)); }
    layout(); InvalidateRect(mainWindow,nullptr,TRUE);
    if (active>=0) SetFocus(readMode?preview:documents[active].edit);
}
void clearPaneFindState() {
    if(readMode && previewHighlightsValid) setPreviewHighlights(findMatches,{});
    if(active>=0 && active<static_cast<int>(documents.size())) {
        auto edit=documents[active].edit;
        sci(edit,SCI_SETINDICATORCURRENT,8); sci(edit,SCI_INDICATORCLEARRANGE,0,sci(edit,SCI_GETLENGTH));
    }
    findMatches.clear(); findHighlightKey.clear(); findCurrent=findTotal=0; findRegexError=false;
    previewHighlightsValid=false;
}
bool findNext(bool previous,bool initial,bool preserve) {
    if (active<0) return false;
    auto term=fieldText(findBox);
    auto& matches=findMatches;
    auto oldMatches=readMode && previewHighlightsValid?matches:std::vector<CHARRANGE>{};
    matches.clear(); findRegexError=false;
    if(term.empty()) {
        findCurrent=findTotal=0; findHighlightKey.clear();
        if(readMode && previewHighlightsValid) setPreviewHighlights(oldMatches,{});
        HWND edit=documents[active].edit; sci(edit,SCI_SETINDICATORCURRENT,8); sci(edit,SCI_INDICATORCLEARRANGE,0,sci(edit,SCI_GETLENGTH));
        InvalidateRect(mainWindow,nullptr,FALSE); if(findTicks) InvalidateRect(findTicks,nullptr,TRUE); return false;
    }
    if(findRegex) {
        try { std::wregex check(wideUtf8(term),std::regex_constants::ECMAScript|(findCase?std::regex_constants::syntax_option_type{}:std::regex_constants::icase)); }
        catch(const std::regex_error&) {
            findRegexError=true; findCurrent=findTotal=0; findHighlightKey.clear();
            if(readMode && previewHighlightsValid) setPreviewHighlights(oldMatches,{});
            HWND edit=documents[active].edit; sci(edit,SCI_SETINDICATORCURRENT,8); sci(edit,SCI_INDICATORCLEARRANGE,0,sci(edit,SCI_GETLENGTH));
            InvalidateRect(mainWindow,nullptr,FALSE); if(findTicks) InvalidateRect(findTicks,nullptr,TRUE); return false;
        }
    }
    if(readMode) {
        std::wstring visibleTerm=wideUtf8(term);
        if(findRegex) {
            std::wstring content(GetWindowTextLengthW(preview)+1,L'\0');
            GetWindowTextW(preview,content.data(),static_cast<int>(content.size()));
            content.resize(wcslen(content.c_str()));
            std::wstring normalized; normalized.reserve(content.size());
            for(size_t i=0;i<content.size();++i) { if(content[i]==L'\r' && i+1<content.size() && content[i+1]==L'\n') ++i; normalized+=content[i]; }
            std::wregex expression(visibleTerm,std::regex_constants::ECMAScript|(findCase?std::regex_constants::syntax_option_type{}:std::regex_constants::icase));
            auto isWord=[](wchar_t ch) { return std::iswalnum(ch)!=0 || ch==L'_'; };
            for(auto it=std::wsregex_iterator(normalized.begin(),normalized.end(),expression);it!=std::wsregex_iterator() && matches.size()<10000;++it) {
                size_t begin=static_cast<size_t>(it->position()), end=begin+it->length();
                if(it->length()==0 || (findWord && ((begin>0 && isWord(normalized[begin-1])) || (end<normalized.size() && isWord(normalized[end]))))) continue;
                matches.push_back({static_cast<LONG>(begin),static_cast<LONG>(end)});
            }
        } else {
            FINDTEXTEXW find{}; find.lpstrText=visibleTerm.data();
            LONG from=0; DWORD flags=FR_DOWN|(findCase?FR_MATCHCASE:0)|(findWord?FR_WHOLEWORD:0);
            while(matches.size()<10000) {
                find.chrg={from,-1};
                if(SendMessageW(preview,EM_FINDTEXTEXW,flags,reinterpret_cast<LPARAM>(&find))<0) break;
                matches.push_back(find.chrgText); from=find.chrgText.cpMax;
            }
        }
    } else {
        HWND edit=documents[active].edit;
        auto length=sci(edit,SCI_GETLENGTH);
        int flags=(findCase?SCFIND_MATCHCASE:0)|(findWord?SCFIND_WHOLEWORD:0)|(findRegex?SCFIND_REGEXP|SCFIND_CXX11REGEX:0);
        sci(edit,SCI_SETSEARCHFLAGS,flags);
        LRESULT from=0;
        while(from<length && matches.size()<10000) {
            sci(edit,SCI_SETTARGETSTART,from); sci(edit,SCI_SETTARGETEND,length);
            if(sci(edit,SCI_SEARCHINTARGET,term.size(),reinterpret_cast<LPARAM>(term.data()))<0) break;
            auto first=sci(edit,SCI_GETTARGETSTART), last=sci(edit,SCI_GETTARGETEND);
            if(last>first) matches.push_back({static_cast<LONG>(first),static_cast<LONG>(last)});
            from=last>from?last:from+1;
        }
    }
    findTotal=static_cast<int>(matches.size()); findCurrent=0;
    std::wstring key=wideUtf8(term)+L"|"+std::to_wstring(findCase)+std::to_wstring(findWord)+std::to_wstring(findRegex)+L"|"+std::to_wstring(readMode)+L"|"+std::to_wstring(active);
    bool changed=key!=findHighlightKey || (readMode && !previewHighlightsValid);
    if(readMode && changed) {
        setPreviewHighlights(oldMatches,matches);
    }
    if(!readMode) {
        HWND edit=documents[active].edit; auto length=sci(edit,SCI_GETLENGTH);
        sci(edit,SCI_INDICSETSTYLE,8,INDIC_FULLBOX);
        sci(edit,SCI_INDICSETFORE,8,themeColor(Tone::Link,dark?RGB(82,178,255):RGB(138,207,255),dark));
        sci(edit,SCI_INDICSETALPHA,8,90);
        sci(edit,SCI_SETINDICATORCURRENT,8);
        sci(edit,SCI_INDICATORCLEARRANGE,0,length);
        for(const auto& match:matches) sci(edit,SCI_INDICATORFILLRANGE,match.cpMin,match.cpMax-match.cpMin);
    }
    findHighlightKey=key;
    if(matches.empty()) { if(!initial) MessageBeep(MB_ICONINFORMATION); InvalidateRect(mainWindow,nullptr,FALSE); if(findTicks) InvalidateRect(findTicks,nullptr,TRUE); return false; }
    LONG selectionStart=0, selectionEnd=0;
    if(readMode) { CHARRANGE selected{}; SendMessageW(preview,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&selected)); selectionStart=selected.cpMin; selectionEnd=selected.cpMax; }
    else { selectionStart=static_cast<LONG>(sci(documents[active].edit,SCI_GETSELECTIONSTART)); selectionEnd=static_cast<LONG>(sci(documents[active].edit,SCI_GETSELECTIONEND)); }
    if(preserve) {
        for(int i=0;i<findTotal;++i) if(matches[i].cpMin==selectionStart && matches[i].cpMax==selectionEnd) { findCurrent=i+1; break; }
        InvalidateRect(mainWindow,nullptr,FALSE); if(findTicks) InvalidateRect(findTicks,nullptr,TRUE);
        return true;
    }
    int index=previous?findTotal-1:0;
    if(!initial) {
        bool exact=false;
        for(int i=0;i<findTotal;++i) if(matches[i].cpMin==selectionStart && matches[i].cpMax==selectionEnd) { index=(i+(previous?findTotal-1:1))%findTotal; exact=true; break; }
        if(!exact) {
            if(previous) { for(int i=findTotal-1;i>=0;--i) if(matches[i].cpMax<=selectionStart) { index=i; break; } }
            else { for(int i=0;i<findTotal;++i) if(matches[i].cpMin>=selectionEnd) { index=i; break; } }
        }
    }
    findCurrent=index+1;
    if(readMode) { SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&matches[index])); SendMessageW(preview,EM_SCROLLCARET,0,0); if(!initial) SetFocus(preview); }
    else { sci(documents[active].edit,SCI_SETSEL,matches[index].cpMin,matches[index].cpMax); sci(documents[active].edit,SCI_SCROLLCARET); if(!initial) SetFocus(documents[active].edit); }
    InvalidateRect(mainWindow,nullptr,FALSE);
    if(findTicks) InvalidateRect(findTicks,nullptr,TRUE);
    return true;
}
void replaceOne() {
    if (active<0) return;
    auto term=fieldText(findBox), replacement=fieldText(replaceBox);
    if (term.empty()) return;
    HWND h=documents[active].edit;
    auto selected=sci(h,SCI_GETSELTEXT,0,0);
    std::string current(selected>0?static_cast<size_t>(selected):1,'\0');
    if (selected>0) sci(h,SCI_GETSELTEXT,0,reinterpret_cast<LPARAM>(current.data()));
    if (current.c_str()!=term && !findNext()) return;
    sci(h,SCI_REPLACESEL,0,reinterpret_cast<LPARAM>(replacement.c_str()));
    findNext();
}
void replaceAll() {
    if (active<0) return;
    auto term=fieldText(findBox), replacement=fieldText(replaceBox);
    if (term.empty()) return;
    HWND h=documents[active].edit;
    sci(h,SCI_BEGINUNDOACTION);
    auto start=static_cast<LRESULT>(0);
    while (start<=sci(h,SCI_GETLENGTH)) {
        sci(h,SCI_SETTARGETSTART,start); sci(h,SCI_SETTARGETEND,sci(h,SCI_GETLENGTH));
        sci(h,SCI_SETSEARCHFLAGS,0);
        auto found=sci(h,SCI_SEARCHINTARGET,term.size(),reinterpret_cast<LPARAM>(term.data()));
        if (found<0) break;
        auto replaced=sci(h,SCI_REPLACETARGET,replacement.size(),reinterpret_cast<LPARAM>(replacement.data()));
        start=found+replaced;
    }
    sci(h,SCI_ENDUNDOACTION);
}
LRESULT CALLBACK findFieldProc(HWND h,UINT message,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR) {
    if (message==WM_KEYDOWN && w==VK_RETURN) { if (h==replaceBox) replaceOne(); else { findNext(); SetFocus(findBox); } return 0; }
    if (message==WM_KEYDOWN && w==VK_ESCAPE) { hideFind(); return 0; }
    return DefSubclassProc(h,message,w,l);
}

void goToLineNumber(int line) {
    if(active<0 || active>=static_cast<int>(documents.size()) || readMode) return;
    HWND edit=documents[active].edit;
    int last=static_cast<int>(sci(edit,SCI_GETLINECOUNT));
    int target=std::clamp(line,1,max(1,last))-1;
    sci(edit,SCI_GOTOLINE,target);
    sci(edit,SCI_ENSUREVISIBLE,target);
    sci(edit,SCI_SCROLLCARET);
    SetFocus(edit);
    updateStatus();
}

static INT_PTR CALLBACK goToLineDialogProc(HWND dialog,UINT message,WPARAM w,LPARAM l) {
    if(message==WM_INITDIALOG) {
        SetWindowTextW(dialog,tr(IDS_DOC_GOTO_LINE));
        SetWindowLongPtrW(dialog,GWLP_USERDATA,static_cast<LONG_PTR>(l));
        RECT area{}; GetClientRect(dialog,&area);
        int current=active>=0?static_cast<int>(sci(documents[active].edit,SCI_LINEFROMPOSITION,sci(documents[active].edit,SCI_GETCURRENTPOS)))+1:1;
        int total=active>=0?static_cast<int>(sci(documents[active].edit,SCI_GETLINECOUNT)):1;
        std::wstring label=uiFormat(IDS_DOC_GOTO_LINE_RANGE,{std::to_wstring(total)});
        const int dpi=uiLayout::dpi(dialog);
        HFONT font=uiLayout::defaultFont(uiFont);
        auto dc=GetDC(dialog);
        auto layout=uiLayout::inputDialog(dc,font,dpi,area.right-area.left,label.c_str(),tr(IDS_DOC_GOTO),tr(IDS_DOC_CANCEL));
        if(dc) ReleaseDC(dialog,dc);
        uiLayout::sizeClient(dialog,layout.width,layout.height,dpi);
        const int x=layout.margin,width=layout.width;
        HWND caption=CreateWindowExW(0,L"STATIC",label.c_str(),WS_CHILD|WS_VISIBLE|SS_NOPREFIX,x,x,width-2*x,layout.labelHeight,dialog,nullptr,GetModuleHandleW(nullptr),nullptr);
        std::wstring initial=std::to_wstring(current);
        HWND field=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",initial.c_str(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL|ES_NUMBER,x,layout.entryY,width-2*x,layout.entryHeight,dialog,reinterpret_cast<HMENU>(1001),GetModuleHandleW(nullptr),nullptr);
        HWND ok=CreateWindowExW(0,L"BUTTON",tr(IDS_DOC_GOTO),WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,width-x-layout.cancelWidth-layout.gap-layout.okWidth,layout.buttonY,layout.okWidth,layout.buttonHeight,dialog,reinterpret_cast<HMENU>(IDOK),GetModuleHandleW(nullptr),nullptr);
        HWND cancel=CreateWindowExW(0,L"BUTTON",tr(IDS_DOC_CANCEL),WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,width-x-layout.cancelWidth,layout.buttonY,layout.cancelWidth,layout.buttonHeight,dialog,reinterpret_cast<HMENU>(IDCANCEL),GetModuleHandleW(nullptr),nullptr);
        for(HWND control:{caption,field,ok,cancel}) SendMessageW(control,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
        SetWindowTheme(field,dark?L"DarkMode_Explorer":L"Explorer",nullptr);
        SendMessageW(field,EM_SETSEL,0,-1);
        themeOwnedModal(dialog,dark,IDOK);
        SetFocus(field);
        return FALSE;
    }
    if(message==WM_COMMAND) {
        if(LOWORD(w)==IDCANCEL) { EndDialog(dialog,IDCANCEL); return TRUE; }
        if(LOWORD(w)==IDOK) {
            wchar_t value[32]{};
            GetDlgItemTextW(dialog,1001,value,32);
            wchar_t* end=nullptr;
            long long line=std::wcstoll(value,&end,10);
            if(!value[0] || !end || *end || line<1 || line>INT_MAX) {
                themedMessageBox(dialog,tr(IDS_DOC_GOTO_INVALID),tr(IDS_DOC_GOTO_LINE),MB_ICONWARNING);
                return TRUE;
            }
            *reinterpret_cast<int*>(GetWindowLongPtrW(dialog,GWLP_USERDATA))=static_cast<int>(line);
            EndDialog(dialog,IDOK);
            return TRUE;
        }
    }
    return paintOwnedModal(dialog,message,w,l,dark,1001);
}

void showGoToLine() {
    if(active<0) return;
    if(readMode) { themedMessageBox(mainWindow,tr(IDS_DOC_GOTO_EDIT_ONLY),tr(IDS_DOC_GOTO_LINE),MB_ICONINFORMATION); return; }
    alignas(DWORD) unsigned char bytes[128]{};
    auto* form=reinterpret_cast<DLGTEMPLATE*>(bytes);
    form->style=DS_MODALFRAME|WS_POPUP|WS_CAPTION|WS_SYSMENU;
    form->cx=230; form->cy=84;
    int line=0;
    if(DialogBoxIndirectParamW(GetModuleHandleW(nullptr),form,mainWindow,goToLineDialogProc,reinterpret_cast<LPARAM>(&line))==IDOK) goToLineNumber(line);
}
