#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "PreviewCodeAppearance.h"
#include "PreviewCodeBlocks.h"
#include "PreviewNative.h"
#include "ThemePalette.h"
#include <richole.h>
#include <tom.h>
#include <wrl/client.h>
#include <algorithm>
#include <map>
#include <cmath>
#include <cstdint>

namespace {
using Microsoft::WRL::ComPtr;
std::map<HWND,std::vector<PreviewInlineCode>> inlineByReader;

ComPtr<ITextRange> textRange(ITextDocument* document,LONG first,LONG last) {
    ComPtr<ITextRange> range;
    if(document) document->Range(first,last,range.GetAddressOf());
    return range;
}
bool textPoint(ITextRange* range,int alignment,LONG& x,LONG& y) {
    return range && SUCCEEDED(range->GetPoint(tomStart|tomClientCoord|tomAllowOffClient|alignment,&x,&y));
}
bool codeBackColor(ITextDocument* document,CHARRANGE span) {
    auto range=textRange(document,span.cpMin,span.cpMax);
    ComPtr<ITextFont> font; LONG color=0;
    return range && SUCCEEDED(range->GetFont(font.GetAddressOf())) && font &&
        SUCCEEDED(font->GetBackColor(&color)) && static_cast<COLORREF>(color)==previewInlineCodeBackground();
}
struct CodeBoxGeometry {
    RECT shape{};
    LONG nativeBottom{};
};
CodeBoxGeometry boxGeometry(HWND reader,const PreviewCodeBlock& block,ITextDocument* document) {
    auto box=previewCodeHeaderRect(reader,block);
    if(box.right<=box.left) return {};
    const auto end=previewNativePosition(reader,block.body.cpMax-1);
    auto range=textRange(document,block.body.cpMax-1,block.body.cpMax);
    LONG x=0,bottom=0,baseline=0;
    const int dpi=previewEffectiveDpi(reader);
    if(!textPoint(range.Get(),TA_LEFT|TA_BOTTOM,x,bottom) || bottom<=end.y)
        bottom=end.y+std::max(1,MulDiv(block.fontSize,dpi,60))+MulDiv(100,dpi,1440);
    // Use part of the existing paragraph-after spacing as an outside gap.
    // Adjacent fences must not join at their rounded edges. Keep the final
    // glyph line and its bottom padding even when the last line is short.
    int gap=std::min(std::max(1,MulDiv(3,dpi,96)),std::max(1,MulDiv(100,dpi,1440)/2));
    if(textPoint(range.Get(),TA_LEFT|TA_BASELINE,x,baseline)) {
        const int descent=std::max(2,MulDiv(block.fontSize,dpi,72)/4);
        gap=std::min<int>(gap,std::max(0L,bottom-baseline-descent-2));
    }
    box.bottom=std::max(box.bottom,bottom-gap);
    return {box,std::max(box.bottom,bottom)};
}
struct VisibleText { LONG first{},last{}; RECT client{}; };
VisibleText visibleText(HWND reader) {
    VisibleText result; GetClientRect(reader,&result.client);
    RECT formatting{}; SendMessageW(reader,EM_GETRECT,0,reinterpret_cast<LPARAM>(&formatting));
    POINTL a{formatting.left,0},b{std::max(formatting.left,formatting.right-1),std::max(0L,result.client.bottom-1)};
    result.first=static_cast<LONG>(SendMessageW(reader,EM_CHARFROMPOS,0,reinterpret_cast<LPARAM>(&a)));
    result.last=static_cast<LONG>(SendMessageW(reader,EM_CHARFROMPOS,0,reinterpret_cast<LPARAM>(&b)));
    // A hit test at an empty part of a horizontally scrolled line (or
    // below the document) need not return the edge of the visible text.
    // Include the whole first/last display lines, not just the hit glyph.
    const LONG firstLine=static_cast<LONG>(SendMessageW(reader,EM_GETFIRSTVISIBLELINE,0,0));
    const auto first=SendMessageW(reader,EM_LINEINDEX,firstLine,0);
    if(first>=0) result.first=static_cast<LONG>(first);
    if(result.first<0) result.first=0;
    if(result.last<result.first) result.last=GetWindowTextLengthW(reader);
    else {
        const auto line=SendMessageW(reader,EM_EXLINEFROMCHAR,0,result.last);
        const auto next=SendMessageW(reader,EM_LINEINDEX,line+1,0);
        result.last=next>=0?static_cast<LONG>(next):GetWindowTextLengthW(reader);
    }
    return result;
}
std::vector<CodeBoxGeometry> visibleBoxes(HWND reader,ITextDocument* document,const VisibleText& visible) {
    std::vector<CodeBoxGeometry> boxes;
    const auto& blocks=readerCodeBlocks(reader);
    auto it=std::lower_bound(blocks.begin(),blocks.end(),visible.first,[](const auto& block,LONG cp){return block.range.cpMax<=cp;});
    if(it!=blocks.begin()) --it; // include bottom padding of a partially visible box
    for(;it!=blocks.end();++it) {
        auto box=boxGeometry(reader,*it,document);
        auto native=box.shape; native.bottom=box.nativeBottom;
        RECT intersection{};
        if(IntersectRect(&intersection,&native,&visible.client)) boxes.push_back(box);
        if(it->range.cpMin>visible.last && box.shape.top>=visible.client.bottom) break;
    }
    return boxes;
}
struct InlineLine { RECT native{}; COLORREF surrounding{}; LONG baseline{}; int em{}; };
std::vector<InlineLine> visibleInlineLines(HWND reader,ITextDocument* document,const VisibleText& visible) {
    std::vector<InlineLine> result;
    const auto& spans=readerInlineCodes(reader);
    auto it=std::lower_bound(spans.begin(),spans.end(),visible.first,[](const auto& span,LONG cp){return span.range.cpMax<=cp;});
    if(it!=spans.begin()) --it;
    const auto firstLine=SendMessageW(reader,EM_EXLINEFROMCHAR,0,visible.first);
    CHARRANGE selection{}; SendMessageW(reader,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&selection));
    const bool selected=selection.cpMin<selection.cpMax;
    const auto dpi=previewEffectiveDpi(reader);
    for(;it!=spans.end();++it) {
        // Determine visibility by native display geometry, including a
        // span at the end of the document and a horizontally scrolled line.
        if(previewNativePosition(reader,it->range.cpMin).y>=visible.client.bottom) break;
        auto begin=std::max(firstLine,SendMessageW(reader,EM_EXLINEFROMCHAR,0,it->range.cpMin));
        auto finish=SendMessageW(reader,EM_EXLINEFROMCHAR,0,it->range.cpMax-1);
        for(auto line=begin;line<=finish;++line) {
            const auto lineStart=SendMessageW(reader,EM_LINEINDEX,line,0);
            const auto next=SendMessageW(reader,EM_LINEINDEX,line+1,0);
            if(lineStart<0) continue;
            const auto first=std::max(it->range.cpMin,static_cast<LONG>(lineStart));
            const auto last=next<0?it->range.cpMax:std::min(it->range.cpMax,static_cast<LONG>(next));
            if(last<=first) continue;
            auto a=previewNativePosition(reader,first),b=previewNativePosition(reader,last);
            if(a.y>=visible.client.bottom) break;
            if(selected && first<selection.cpMax && last>selection.cpMin) continue;
            auto range=textRange(document,first,first+1);
            LONG x=0,top=a.y,bottom=0,baseline=0;
            if(!textPoint(range.Get(),TA_LEFT|TA_TOP,x,top) ||
               !textPoint(range.Get(),TA_LEFT|TA_BOTTOM,x,bottom) || bottom<=top) continue;
            ComPtr<ITextFont> font; float points=12.0f;
            if(range && SUCCEEDED(range->GetFont(font.GetAddressOf())) && font) font->GetSize(&points);
            const int em=std::max(1,static_cast<int>(std::lround(points*dpi/72.0f)));
            if(!textPoint(range.Get(),TA_LEFT|TA_BASELINE,x,baseline)) baseline=top+em;
            if(b.y!=a.y || b.x<a.x) {
                auto tail=textRange(document,last-1,last);
                LONG edge=0,y=0;
                if(!textPoint(tail.Get(),TA_RIGHT|TA_TOP,edge,y)) continue;
                b.x=edge;
            }
            RECT native{a.x,top,b.x,bottom},intersection{};
            if(IntersectRect(&intersection,&native,&visible.client)) result.push_back({native,it->surrounding,baseline,em});
        }
    }
    return result;
}

// A single temporary DIB receives the already rendered native reader. Only
// background pixels are composited; glyphs (including antialiasing), selection
// and find highlights remain the original RichEdit drawing, not redrawn text.
class NativeLayer {
    HDC dc{}; HBITMAP bitmap{}; HGDIOBJ previous{};
public:
    DWORD* pixels{}; int width{},height{};
    NativeLayer(HDC target,RECT client):width(client.right),height(client.bottom) {
        if(width<=0 || height<=0 || static_cast<uint64_t>(width)*height>64ull*1024*1024) return;
        dc=CreateCompatibleDC(target); if(!dc) return;
        BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=width; info.bmiHeader.biHeight=-height;
        info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32;
        void* data=nullptr; bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&data,nullptr,0);
        if(!bitmap || !data) return;
        previous=SelectObject(dc,bitmap);
        if(!previous || !BitBlt(dc,0,0,width,height,target,0,0,SRCCOPY)) return;
        GdiFlush(); pixels=static_cast<DWORD*>(data);
    }
    ~NativeLayer() { if(previous) SelectObject(dc,previous); if(bitmap) DeleteObject(bitmap); if(dc) DeleteDC(dc); }
    DWORD* row(int y) { return pixels+static_cast<size_t>(y)*width; }
    void present(HDC target) { if(pixels) BitBlt(target,0,0,width,height,dc,0,0,SRCCOPY); }
};
DWORD dibColor(COLORREF color) {
    return (static_cast<DWORD>(GetRValue(color))<<16)|(static_cast<DWORD>(GetGValue(color))<<8)|GetBValue(color);
}
DWORD mix(DWORD outside,DWORD inside,int coverage) {
    DWORD result=0;
    for(int shift:{0,8,16}) result|=(((outside>>shift&255)*(16-coverage)+(inside>>shift&255)*coverage+8)/16)<<shift;
    return result;
}
int roundedCoverage(const RECT& box,int radius,int x,int y) {
    if(x<box.left || x>=box.right || y<box.top || y>=box.bottom) return 0;
    if(!radius || (x>=box.left+radius && x<box.right-radius) ||
       (y>=box.top+radius && y<box.bottom-radius)) return 16;
    const int centerX=x<box.left+radius?box.left+radius:box.right-radius;
    const int centerY=y<box.top+radius?box.top+radius:box.bottom-radius;
    int coverage=0;
    // Subpixel sampling only at the four small corners. Interior pixels are
    // exact theme colors, including all the gaps and blank code lines.
    for(int sy=1;sy<=7;sy+=2) for(int sx=1;sx<=7;sx+=2) {
        const int dx=(x-centerX)*8+sx,dy=(y-centerY)*8+sy;
        if(dx*dx+dy*dy<=radius*radius*64) ++coverage;
    }
    return coverage;
}
void paintBox(NativeLayer& layer,const CodeBoxGeometry& geometry,DWORD body,DWORD code,int dpi) {
    const auto& box=geometry.shape;
    const int radius=std::max(0,std::min({MulDiv(7,dpi,96),static_cast<int>((box.right-box.left)/2),static_cast<int>((box.bottom-box.top)/2)}));
    const int top=std::max(0L,box.top),bottom=std::min<LONG>(layer.height,geometry.nativeBottom);
    for(int y=top;y<bottom;++y) {
        auto* row=layer.row(y);
        for(int x=0;x<layer.width;++x) {
            const auto original=row[x]&0xffffff;
            if(original!=body && original!=code) continue;
            // Remove the old rectangular native highlight outside the round
            // box as well, including the reserved bottom gap and a
            // horizontally scrolled line's gutter.
            auto coverage=roundedCoverage(box,radius,x,y);
            if(!coverage) row[x]=body;
            else if(coverage==16) row[x]=code;
            else row[x]=mix(body,code,coverage);
        }
    }
}
void compactInline(NativeLayer& layer,const InlineLine& item,DWORD body,DWORD code,DWORD search,int dpi,RECT formatting) {
    const DWORD surrounding=dibColor(item.surrounding);
    const auto& r=item.native;
    const int left=std::max(0L,r.left),right=std::min<LONG>(layer.width,r.right);
    const int top=std::max(0L,r.top),bottom=std::min<LONG>(layer.height,r.bottom);
    if(left>=right || top>=bottom || surrounding==code) return;
    int inkTop=bottom,inkBottom=top;
    // Use the measured glyph bounds, even if the native paint has no exact
    // highlight-colored pixels. Painting the compact fill explicitly is
    // essential after scrolling, resizing, and partial repainting.
    for(int y=top;y<bottom;++y) {
        auto* row=layer.row(y);
        for(int x=left;x<right;++x) {
            auto p=row[x]&0xffffff;
            if(p==search) continue; // retain native find highlights
            if(p!=code && p!=surrounding && p!=body) { inkTop=std::min(inkTop,y); inkBottom=std::max(inkBottom,y+1); }
        }
    }
    if(inkTop>=inkBottom) { // whitespace-only inline code
        inkTop=item.baseline-item.em*3/4;
        inkBottom=item.baseline+std::max(1,item.em/5);
    }
    const int pad=std::max(1,MulDiv(2,dpi,96));
    const int keepTop=std::max(top,inkTop-pad),keepBottom=std::min(bottom,inkBottom+pad);
    if(keepTop>=keepBottom) return;
    const int paddedLeft=std::max({0,left-pad,static_cast<int>(formatting.left)});
    const int paddedRight=std::min({layer.width,right+pad,static_cast<int>(formatting.right)});
    for(int y=top;y<bottom;++y) {
        auto* row=layer.row(y);
        if(y<keepTop || y>=keepBottom) {
            for(int x=left;x<right;++x) if((row[x]&0xffffff)==code) row[x]=surrounding;
        } else {
            for(int x=paddedLeft;x<paddedRight;++x) {
                const auto p=row[x]&0xffffff;
                if(p==surrounding || p==body || p==code) row[x]=code;
            }
        }
    }
}
}

void PreviewInlineCodeBuilder::add(const std::wstring& text,COLORREF surrounding) {
    if(!text.empty()) pending.push_back({text,surrounding==CLR_INVALID?previewBodyBackground():surrounding});
}
void PreviewInlineCodeBuilder::erase(size_t first,size_t end) {
    if(first<=end && end<=pending.size()) pending.erase(pending.begin()+first,pending.begin()+end);
}
void PreviewInlineCodeBuilder::finish(HWND reader) {
    if(pending.empty()) return;
    auto document=previewNativeDocument(reader);
    if(!document) return;
    std::vector<PreviewInlineCode> ranges;
    LONG from=0;
    for(const auto& item:pending) {
        FINDTEXTEXW find{{from,-1},const_cast<wchar_t*>(item.text.c_str()),{-1,-1}};
        while(SendMessageW(reader,EM_FINDTEXTEXW,FR_DOWN|FR_MATCHCASE,reinterpret_cast<LPARAM>(&find))>=0) {
            find.chrg.cpMin=find.chrgText.cpMax;
            if(auto end=previewCodeEndAt(reader,find.chrgText);end>=0) { find.chrg.cpMin=end; continue; }
            if(!codeBackColor(document.Get(),find.chrgText)) continue;
            ranges.push_back({find.chrgText,item.surrounding}); from=find.chrgText.cpMax; break;
        }
    }
    if(!ranges.empty()) inlineByReader[reader]=std::move(ranges);
}
const std::vector<PreviewInlineCode>& readerInlineCodes(HWND reader) {
    static const std::vector<PreviewInlineCode> empty;
    auto found=inlineByReader.find(reader); return found==inlineByReader.end()?empty:found->second;
}
void clearPreviewInlineCodes(HWND reader) { inlineByReader.erase(reader); }
bool hasPreviewCodeAppearance(HWND reader) { return !readerCodeBlocks(reader).empty() || !readerInlineCodes(reader).empty(); }

RECT previewCodeHeaderRect(HWND reader,const PreviewCodeBlock& block) {
    RECT formatting{},client{};
    SendMessageW(reader,EM_GETRECT,0,reinterpret_cast<LPARAM>(&formatting)); GetClientRect(reader,&client);
    const auto marker=previewNativePosition(reader,block.header.cpMin),body=previewNativePosition(reader,block.body.cpMin);
    const int dpi=previewEffectiveDpi(reader);
    const LONG top=marker.y;
    const LONG bottom=body.y>marker.y?body.y:marker.y+std::max(1,MulDiv(block.fontSize,dpi,60));
    return {std::max(0L,formatting.left),top,std::min(client.right,formatting.right),bottom};
}
RECT previewCodeBoxRect(HWND reader,const PreviewCodeBlock& block) {
    return boxGeometry(reader,block,previewNativeDocument(reader).Get()).shape;
}
void paintPreviewCodeBackdrops(HWND reader,HDC dc) {
    if(!dc || !hasPreviewCodeAppearance(reader)) return;
    const auto visible=visibleText(reader);
    auto document=previewNativeDocument(reader);
    auto boxes=visibleBoxes(reader,document.Get(),visible);
    auto inlineLines=visibleInlineLines(reader,document.Get(),visible);
    if(boxes.empty() && inlineLines.empty()) return;
    NativeLayer layer(dc,visible.client); if(!layer.pixels) return;
    const auto body=dibColor(previewBodyBackground()),code=dibColor(previewCodeBackground());
    const auto dpi=previewEffectiveDpi(reader);
    for(const auto& box:boxes) paintBox(layer,box,body,code,dpi);
    RECT formatting{}; SendMessageW(reader,EM_GETRECT,0,reinterpret_cast<LPARAM>(&formatting));
    const auto search=dibColor(previewSearchBackground());
    for(const auto& line:inlineLines) compactInline(layer,line,body,dibColor(previewInlineCodeBackground()),search,dpi,formatting);
    layer.present(dc);
}
