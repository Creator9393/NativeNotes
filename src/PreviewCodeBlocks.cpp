#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "PreviewCodeBlocks.h"
#include "PreviewCodeAppearance.h"
#include "PreviewNative.h"
#include "AppState.h"
#include "ThemePalette.h"
#include "MarkdownPreviewInternal.h"
#include "NoteLinks.h"
#include "../resources/PreviewStrings.h"
#include <richole.h>
#include <tom.h>
#include <wrl/client.h>
#include <algorithm>
#include <map>
#include <cstring>

namespace {
using Microsoft::WRL::ComPtr;
std::map<HWND,std::vector<PreviewCodeBlock>> blocksByReader;

void fill(HDC dc,RECT rect,COLORREF color) {
    if(IsRectEmpty(&rect)) return;
    SetDCBrushColor(dc,color); FillRect(dc,&rect,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}
void appendCodeBody(std::string& rtf,const HighlightedCode& code) {
    // Run colors are independent of the theme; the RTF palette is replaced
    // on theme changes. Emit native selectable text, not a bitmap of code.
    const auto end=code.code.size() && code.code.back()==L'\n'?code.code.size()-1:code.code.size();
    for(const auto& run:code.runs) {
        if(run.first>=end) break;
        rtf+="{\\cf"+std::to_string(firstPreviewCodeRtfColor+static_cast<int>(run.token))+" ";
        for(size_t start=run.first;start<std::min(run.end,end);) {
            auto last=std::min(run.end,end);
            // Bound the scan to this run, even on an enormous logical line.
            auto newline=static_cast<size_t>(std::find(code.code.begin()+start,code.code.begin()+last,L'\n')-code.code.begin());
            if(newline==last) { rtfText(rtf,code.code.substr(start,last-start)); break; }
            rtfText(rtf,code.code.substr(start,newline-start)); rtf+="\\line "; start=newline+1;
        }
        rtf+='}';
    }
    if(!end) rtf+=' ';
}
bool isHeader(ITextDocument* document,CHARRANGE match,const std::wstring& nativeText,PreviewCodeBlock& block) {
    ComPtr<ITextRange> range; ComPtr<ITextFont> font;
    LONG protectedRun=0;
    if(!document || FAILED(document->Range(match.cpMin,match.cpMax,range.GetAddressOf())) ||
       FAILED(range->GetFont(font.GetAddressOf())) || !font ||
       FAILED(font->GetProtected(&protectedRun)) || protectedRun!=tomTrue) return false;
    if(FAILED(range->StartOf(tomParagraph,tomMove,nullptr)) || FAILED(range->GetStart(&block.range.cpMin)) ||
       block.range.cpMin!=match.cpMin) return false;
    // GT_RAWTEXT uses native character offsets: paragraph breaks are CR,
    // soft line breaks are VT, and images/table separators are not expanded.
    // A collapsed TOM range at a paragraph boundary belongs to the preceding
    // paragraph on some RichEdit versions, so map the following body directly.
    if(match.cpMax<0 || static_cast<size_t>(match.cpMax)>=nativeText.size() || nativeText[match.cpMax]!=L'\r') return false;
    block.body.cpMin=match.cpMax+1;
    auto end=nativeText.find(L'\r',block.body.cpMin);
    block.body.cpMax=static_cast<LONG>(end==std::wstring::npos?nativeText.size():end+1);
    block.header=match; block.range.cpMax=block.body.cpMax;
    return block.body.cpMax>block.body.cpMin;
}
struct HeaderLayout { RECT header{},language{},button{}; int labelPixels{}; };
HeaderLayout headerLayout(HWND reader,const PreviewCodeBlock& block) {
    RECT client{}; GetClientRect(reader,&client);
    const int dpi=previewEffectiveDpi(reader);
    const int label=std::max(10,MulDiv(block.fontSize*4,dpi,360));
    const auto header=previewCodeHeaderRect(reader,block);
    if(header.right-header.left<8 || header.bottom<=0 || header.top>=client.bottom || IsRectEmpty(&header)) return {};
    const int gap=std::max(2,MulDiv(6,dpi,96));
    const LONG buttonWidth=std::max<LONG>(MulDiv(64,dpi,96),label*4+gap*2);
    const LONG buttonRight=header.right-gap;
    const LONG buttonHeight=std::min<LONG>(header.bottom-header.top-2,std::max(label+MulDiv(6,dpi,96),MulDiv(20,dpi,96)));
    const LONG buttonTop=header.top+(header.bottom-header.top-buttonHeight)/2;
    RECT button{std::max(header.left+1,buttonRight-buttonWidth),buttonTop,buttonRight,buttonTop+buttonHeight};
    RECT language{header.left+gap,buttonTop,button.left-gap,button.bottom};
    return {header,language,button,label};
}
template<class Visitor> void visibleHeaders(HWND reader,Visitor visit) {
    auto found=blocksByReader.find(reader);
    if(found==blocksByReader.end()) return;
    RECT client{}; GetClientRect(reader,&client);
    POINTL top{0,0},bottom{client.right-1,client.bottom-1};
    auto first=SendMessageW(reader,EM_CHARFROMPOS,0,reinterpret_cast<LPARAM>(&top));
    auto last=SendMessageW(reader,EM_CHARFROMPOS,0,reinterpret_cast<LPARAM>(&bottom));
    auto it=std::lower_bound(found->second.begin(),found->second.end(),first,[](const auto& block,LRESULT at) {
        return block.header.cpMax<at;
    });
    if(it!=found->second.begin()) --it;
    for(;it!=found->second.end();++it) {
        auto layout=headerLayout(reader,*it);
        if(!IsRectEmpty(&layout.header)) visit(*it,layout);
        if(it->header.cpMin>last) break;
    }
}

}

void PreviewCodeBuilder::append(std::string& rtf,const std::vector<std::wstring>& lines,bool trailingNewline,
                                const CodeLanguage& language,int viewportTwips) {
    std::wstring source;
    for(size_t i=0;i<lines.size();++i) { if(i) source+=L'\n'; source+=lines[i]; }
    if(trailingNewline && !lines.empty()) source+=L'\n';
    auto code=highlightCode(language.syntax,source);
    rtf+="\\pard\\ql\\li120\\ri120\\sb60\\sa60\\f0\\fs"+std::to_string(fontSize*2)+" ";
    // A protected nonprinting space reserves the native header line. The
    // localized copy label is painted only in the real button, never in RTF.
    rtf+="{\\protect ";
    rtfText(rtf,L"\u00a0");
    rtf+="}\\par \\pard\\ql\\li120\\ri120\\sb0\\sa100\\f0\\fs"+std::to_string(fontSize*2)+"{\\highlight"+rtfColorNumber(PreviewRtfColor::Code)+" ";
    appendCodeBody(rtf,*code);
    rtf+="}\\par ";
    pending.push_back({{},{},{},language.label,std::move(code),viewportTwips,fontSize,0});
}
void PreviewCodeBuilder::erase(size_t first,size_t end) {
    if(first<=end && end<=pending.size()) pending.erase(pending.begin()+first,pending.begin()+end);
}
void PreviewCodeBuilder::finish(const std::wstring& nativeText) {
    if(pending.empty()) return;
    auto document=previewNativeDocument(reader);
    if(!document) return;
    size_t from=0;
    for(auto& block:pending) {
        bool matched=false;
        for(auto at=nativeText.find(L'\u00a0',from);at!=std::wstring::npos;at=nativeText.find(L'\u00a0',at+1)) {
            if(at+1>=nativeText.size() || nativeText[at+1]!=L'\r') continue;
            CHARRANGE match{static_cast<LONG>(at),static_cast<LONG>(at+1)};
            if(!isHeader(document.Get(),match,nativeText,block)) continue;
            from=block.range.cpMax; matched=true; break;
        }
        if(!matched) return;
    }
    blocksByReader[reader]=std::move(pending);
}
const std::vector<PreviewCodeBlock>& readerCodeBlocks(HWND reader) {
    static const std::vector<PreviewCodeBlock> empty;
    auto found=blocksByReader.find(reader); return found==blocksByReader.end()?empty:found->second;
}
LONG previewCodeEndAt(HWND reader,CHARRANGE match) {
    const auto& blocks=readerCodeBlocks(reader);
    auto found=std::lower_bound(blocks.begin(),blocks.end(),match.cpMin,[](const auto& block,LONG at){return block.range.cpMax<=at;});
    return found!=blocks.end() && found->range.cpMin<match.cpMax?found->range.cpMax:-1;
}
RECT previewCodeCopyButton(HWND reader,const PreviewCodeBlock& block) { return headerLayout(reader,block).button; }
bool previewCodeCopyHit(HWND reader,POINT point) {
    bool hit=false; visibleHeaders(reader,[&](auto&,const auto& layout){if(PtInRect(&layout.button,point)) hit=true;}); return hit;
}
bool copyCodeToClipboard(HWND owner,const std::wstring& code) {
    std::wstring text; text.reserve(code.size());
    for(wchar_t ch:code) { if(ch==L'\n') text+=L'\r'; text+=ch; }
    auto buffer=GlobalAlloc(GMEM_MOVEABLE,(text.size()+1)*sizeof(wchar_t));
    if(!buffer) return false;
    auto* memory=GlobalLock(buffer);
    if(!memory) { GlobalFree(buffer); return false; }
    memcpy(memory,text.c_str(),(text.size()+1)*sizeof(wchar_t)); GlobalUnlock(buffer);
    if(!OpenClipboard(owner)) { GlobalFree(buffer); return false; }
    bool ok=EmptyClipboard() && SetClipboardData(CF_UNICODETEXT,buffer)!=nullptr;
    CloseClipboard(); if(!ok) GlobalFree(buffer);
    return ok;
}
bool copyPreviewCodeAt(HWND reader,POINT point,CodeClipboardSink copy) {
    bool hit=false;
    visibleHeaders(reader,[&](auto& block,const auto& layout) {
        if(hit || !PtInRect(&layout.button,point)) return;
        hit=true;
        if(copy && copy(mainWindow?mainWindow:reader,block.code->code)) {
            block.copiedUntil=GetTickCount64()+1500;
            SetTimer(reader,previewCodeCopyTimer,150,nullptr);
            InvalidateRect(reader,&layout.header,FALSE);
        } else showNoteToast(mainWindow?mainWindow:reader,wikiUiText(IDS_PREVIEW_CODE_COPY_FAILED));
    });
    return hit;
}
void previewCodeTimer(HWND reader) {
    auto found=blocksByReader.find(reader);
    bool waiting=false,changed=false;
    if(found!=blocksByReader.end()) for(auto& block:found->second) if(block.copiedUntil) {
        if(block.copiedUntil<=GetTickCount64()) { block.copiedUntil=0; changed=true; }
        else waiting=true;
    }
    if(!waiting) KillTimer(reader,previewCodeCopyTimer);
    if(changed) InvalidateRect(reader,nullptr,FALSE);
}
void clearPreviewCodeBlocks(HWND reader) {
    if(reader) KillTimer(reader,previewCodeCopyTimer);
    blocksByReader.erase(reader);
}
void paintPreviewCodeControls(HWND reader,HDC dc) {
    if(!dc) return;
    const auto now=GetTickCount64();
    const int saved=SaveDC(dc);
    SetBkMode(dc,TRANSPARENT);
    visibleHeaders(reader,[&](const auto& block,const auto& layout) {
        auto font=createPreviewFont(PreviewFont::Label,layout.labelPixels);
        auto old=font?SelectObject(dc,font):nullptr;
        SetTextColor(dc,previewCodeInk(CodeToken::Text));
        auto language=layout.language;
        if(!IsRectEmpty(&language) && !block.language.empty())
            DrawTextW(dc,block.language.c_str(),-1,&language,DT_RIGHT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        fill(dc,layout.button,activePaletteTone(Tone::Selection));
        auto border=CreateSolidBrush(activePaletteTone(Tone::Divider));
        if(border) { FrameRect(dc,&layout.button,border); DeleteObject(border); }
        auto label=wikiUiText(block.copiedUntil>now?IDS_PREVIEW_CODE_COPIED:IDS_PREVIEW_CODE_COPY);
        auto button=layout.button;
        DrawTextW(dc,label.c_str(),-1,&button,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        if(old) SelectObject(dc,old); if(font) DeleteObject(font);
    });
    if(saved) RestoreDC(dc,saved);
}
void configurePreviewCodeWrap(HWND reader,bool wrap) {
    if(!reader) return;
    const auto style=GetWindowLongPtrW(reader,GWL_STYLE);
    const auto next=wrap?style&~(WS_HSCROLL|ES_AUTOHSCROLL):style|WS_HSCROLL|ES_AUTOHSCROLL;
    if(next!=style) SetWindowLongPtrW(reader,GWL_STYLE,next);
    SendMessageW(reader,EM_SETTARGETDEVICE,0,wrap?0:1);
    if(wrap) ShowScrollBar(reader,SB_HORZ,FALSE);
}
