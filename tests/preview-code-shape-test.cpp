#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "PreviewCodeBlocks.h"
#include "PreviewCodeAppearance.h"
#include "PreviewRecovery.h"
#include "ThemePalette.h"
#include <richole.h>
#include <tom.h>
#include <wrl/client.h>
#include <cstdio>

namespace {
struct Frame {
    HDC dc=CreateCompatibleDC(nullptr); HBITMAP bitmap{}; HGDIOBJ old{};
    DWORD* pixels{}; LONG width{},height{}; bool printed{};
    explicit Frame(HWND view) {
        RECT area{}; GetClientRect(view,&area); width=area.right; height=area.bottom;
        BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=width; info.bmiHeader.biHeight=-height;
        info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32;
        void* bits=nullptr; bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        pixels=static_cast<DWORD*>(bits);
        if(!bitmap || !dc || !pixels) return;
        old=SelectObject(dc,bitmap);
        printed=PrintWindow(view,dc,PW_CLIENTONLY)!=FALSE;
        GdiFlush();
    }
    ~Frame(){if(old) SelectObject(dc,old); if(bitmap) DeleteObject(bitmap); if(dc) DeleteDC(dc);}
    COLORREF pixel(int x,int y) const {
        if(!pixels || x<0 || y<0 || x>=width || y>=height) return CLR_INVALID;
        const DWORD p=pixels[static_cast<size_t>(y)*width+x];
        return RGB((p>>16)&255,(p>>8)&255,p&255);
    }
};
POINTL pos(HWND reader,LONG cp) {
    POINTL p{}; SendMessageW(reader,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&p),cp); return p;
}
bool lineBounds(HWND reader,LONG cp,LONG& top,LONG& bottom) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IRichEditOle> ole; ComPtr<ITextDocument> doc; ComPtr<ITextRange> range;
    SendMessageW(reader,EM_GETOLEINTERFACE,0,reinterpret_cast<LPARAM>(ole.GetAddressOf()));
    if(!ole || FAILED(ole.As(&doc)) || FAILED(doc->Range(cp,cp+1,range.GetAddressOf()))) return false;
    LONG x=0;
    const int flags=tomStart|tomClientCoord|tomAllowOffClient;
    return SUCCEEDED(range->GetPoint(flags|TA_LEFT|TA_TOP,&x,&top)) &&
           SUCCEEDED(range->GetPoint(flags|TA_LEFT|TA_BOTTOM,&x,&bottom)) && bottom>top;
}
int effectiveDpi(HWND reader) {
    int dpi=GetDpiForWindow(reader),num=0,den=0;
    SendMessageW(reader,EM_GETZOOM,reinterpret_cast<WPARAM>(&num),reinterpret_cast<LPARAM>(&den));
    return num>0 && den>0?MulDiv(dpi,num,den):dpi;
}
bool checkBox(HWND reader,const Frame& frame,const PreviewCodeBlock& block,bool clearGutters=true) {
    RECT formatting{}; SendMessageW(reader,EM_GETRECT,0,reinterpret_cast<LPARAM>(&formatting));
    LONG lastTop=0,lastBottom=0;
    if(!lineBounds(reader,block.body.cpMax-1,lastTop,lastBottom)) return false;
    const int dpi=effectiveDpi(reader),radius=MulDiv(7,dpi,96);
    const auto header=pos(reader,block.header.cpMin),first=pos(reader,block.body.cpMin);
    // Derive the complete bounds from native character geometry, including
    // the last line's actual height, rather than asking the renderer what it filled.
    const RECT expected=previewCodeBoxRect(reader,block);
    const auto body=previewBodyBackground(),code=previewCodeBackground();
    if(expected.left!=formatting.left || expected.right!=formatting.right || expected.top!=header.y ||
       expected.right-expected.left<=2*radius || expected.bottom<=lastTop || expected.bottom>lastBottom ||
       lastBottom-expected.bottom>max(1,MulDiv(4,dpi,96))) return false;
    const int top=max(0L,expected.top),bottom=min(frame.height,expected.bottom);
    if(bottom<=top) return false;
    // Every interior pixel is inspected, not just one representative row.
    // Any document-colored hole in the header/body gap, empty rows, wrapped
    // rows, or the final line is a failure. Ink/button colors are allowed.
    for(int y=top;y<bottom;++y) {
        const bool cornerRow=y<expected.top+radius || y>=expected.bottom-radius;
        const int left=expected.left+(cornerRow?radius:0),right=expected.right-(cornerRow?radius:0);
        for(int x=left;x<right;++x) if(frame.pixel(x,y)==body || frame.pixel(x,y)==CLR_INVALID) {
            std::printf("box hole x=%d y=%d bounds=%ld,%ld,%ld,%ld first=%ld last=%ld\n",x,y,expected.left,expected.top,expected.right,expected.bottom,first.y,lastTop);
            return false;
        }
        if(clearGutters && !cornerRow && (frame.pixel(expected.left+2,y)!=code || frame.pixel(expected.right-2,y)!=code)) {
            std::printf("uneven gutter y=%d left=%06lx right=%06lx\n",y,frame.pixel(expected.left+2,y),frame.pixel(expected.right-2,y)); return false;
        }
        if(frame.pixel(expected.left-1,y)==code || frame.pixel(expected.right,y)==code) return false;
    }
    if(expected.top>=0) {
        if(frame.pixel(expected.left,expected.top)!=body || frame.pixel(expected.right-1,expected.top)!=body ||
           frame.pixel(expected.left+radius+1,expected.top)!=code) return false;
        if(expected.top>0 && frame.pixel(expected.left+8,expected.top-1)==code) return false;
        // The reserved header is blank on the left. Inspect every pixel
        // where the old invisible copy-label glyphs used to bleed through.
        const auto headerRect=previewCodeHeaderRect(reader,block);
        const auto left=headerRect.left+radius+1;
        const auto right=min(headerRect.right-radius,headerRect.left+110);
        for(int y=headerRect.top+1;y<min(frame.height,headerRect.bottom-1);++y)
            for(int x=left;x<right;++x) if(frame.pixel(x,y)!=code) {
                std::printf("ghost header ink at %d,%d (%06lx)\n",x,y,frame.pixel(x,y)); return false;
            }
    }
    if(expected.bottom<=frame.height) {
        if(frame.pixel(expected.left,expected.bottom-1)!=body || frame.pixel(expected.right-1,expected.bottom-1)!=body ||
           frame.pixel(expected.left+radius+1,expected.bottom-1)!=code) return false;
        // No short native highlight rectangle may stick out below the box.
        for(int y=expected.bottom;y<min(frame.height,lastBottom);++y) for(int x=expected.left;x<expected.right;++x)
            if(frame.pixel(x,y)==code) { std::printf("bottom spur at %d,%d\n",x,y); return false; }
    }
    return true;
}
bool checkInline(HWND reader,const Frame& frame,const PreviewInlineCode& span) {
    const auto a=pos(reader,span.range.cpMin),b=pos(reader,span.range.cpMax);
    LONG top=0,bottom=0;
    if(!lineBounds(reader,span.range.cpMin,top,bottom) || a.y!=b.y || b.x<=a.x || top<0 || bottom>frame.height) return false;
    const auto code=previewInlineCodeBackground(),surround=span.surrounding;
    int bgTop=bottom,bgBottom=top,inkTop=bottom,inkBottom=top;
    for(int y=top;y<bottom;++y) for(int x=a.x;x<b.x;++x) {
        const auto p=frame.pixel(x,y);
        if(p==code) { bgTop=min(bgTop,y); bgBottom=max(bgBottom,y+1); }
        else if(p!=surround && p!=CLR_INVALID) { inkTop=min(inkTop,y); inkBottom=max(inkBottom,y+1); }
    }
    int pad=max(1,MulDiv(2,effectiveDpi(reader),96));
    if(bgTop>=bgBottom || inkTop>=inkBottom || bgTop<=top || bgBottom>=bottom ||
       bgTop>inkTop || bgBottom<inkBottom || bgBottom-bgTop>inkBottom-inkTop+2*pad+1) {
        std::printf("inline native=%ld..%ld background=%d..%d glyph=%d..%d pad=%d\n",top,bottom,bgTop,bgBottom,inkTop,inkBottom,pad); return false;
    }
    return true;
}
void render(HWND edit,const std::string& markdown,int zoom=100) {
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(markdown.c_str())); updatePreview();
    SendMessageW(preview,EM_SETZOOM,zoom,100);
    CHARRANGE selection{}; SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&selection));
    POINT scroll{}; SendMessageW(preview,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
}
}
int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    lexillaLibrary=LoadLibraryW(L"lexilla.dll");
    if(!lexillaLibrary || !(createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexillaLibrary,"CreateLexer")))) return 1;
    auto instance=GetModuleHandleW(nullptr);
    auto edit=CreateWindowExW(0,L"Scintilla",L"",WS_POPUP,0,0,950,980,nullptr,nullptr,instance,nullptr);
    // A private, non-activating test control outside the desktop. PrintWindow
    // draws into memory; no screenshot file and no user's app is opened.
    preview=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,L"RICHEDIT50W",L"",WS_POPUP|WS_VSCROLL|ES_MULTILINE|ES_READONLY,-16000,-16000,950,980,nullptr,nullptr,instance,nullptr);
    if(!edit || !preview) return 2;
    SetWindowSubclass(preview,previewProc,1,0);
    sci(edit,SCI_SETCODEPAGE,SC_CP_UTF8);
    documents.push_back({edit,L"",false,false}); active=0; readMode=true; documents[0].readMode=true;
    const auto file=std::filesystem::current_path()/L"../../tests/test-data/preview-code-shape.md";
    std::ifstream in(file,std::ios::binary); if(!in) return 2;
    std::string markdown((std::istreambuf_iterator<char>(in)),{});
    editorFontSize=12;
    ShowWindow(preview,SW_SHOWNOACTIVATE);
    auto plain=markdown;
    auto ticks=plain.find("`Ctrl+Shift+F`"); if(ticks==std::string::npos) return 2;
    plain.replace(ticks,14,"Ctrl+Shift+F"); // same rendered text without the backticks
    int captures=0;
    for(int preset=0;preset<themePresetCount;++preset) for(bool night:{false,true}) for(bool wrap:{true,false}) {
        themePreset=static_cast<ThemePreset>(preset); dark=night; editorWrap=wrap;
        for(int zoom:{86,100}) {
            render(edit,markdown,zoom);
            const auto& blocks=readerCodeBlocks(preview);
            const auto& inlines=readerInlineCodes(preview);
            if(blocks.size()!=3 || inlines.size()!=1 || !previewWarning().empty()) return 3;
            Frame frame(preview); if(!frame.printed) return 4;
            for(size_t i=0;i<blocks.size();++i) if(!checkBox(preview,frame,blocks[i])) {
                std::printf("fixture box %zu preset=%d dark=%d wrap=%d zoom=%d\n",i,preset,night,wrap,zoom); return 5;
            }
            if(!checkInline(preview,frame,inlines.front())) {
                std::printf("fixture inline preset=%d dark=%d wrap=%d zoom=%d\n",preset,night,wrap,zoom); return 6;
            }
            auto codeBefore=pos(preview,inlines[0].range.cpMin);
            auto nextBefore=pos(preview,findPreviewText(preview,L"관련:",0).cpMin);
            render(edit,plain,zoom);
            auto codeAfter=pos(preview,findPreviewText(preview,L"Ctrl+Shift+F",0).cpMin);
            auto nextAfter=pos(preview,findPreviewText(preview,L"관련:",0).cpMin);
            if(codeBefore.x!=codeAfter.x || codeBefore.y!=codeAfter.y || nextBefore.y!=nextAfter.y) return 7;
            ++captures;
        }
    }
    SetWindowPos(preview,nullptr,0,0,460,580,SWP_NOMOVE|SWP_NOACTIVATE|SWP_NOZORDER);
    const auto longCode="```python\nstart_value = \""+std::string(140,'x')+"\" + end_value\n\nlast = 42\n```\n\n"
        "```text\n\n```\n\nAfter code\n";
    for(auto preset:{ThemePreset::Default,ThemePreset::Lavender}) for(bool night:{false,true}) for(bool wrap:{true,false}) {
        themePreset=preset; dark=night; editorWrap=wrap;
        render(edit,longCode);
        auto first=pos(preview,findPreviewText(preview,L"start_value",0).cpMin);
        auto last=pos(preview,findPreviewText(preview,L"end_value",0).cpMin);
        if((wrap && last.y<=first.y) || (!wrap && last.y!=first.y)) return 8;
        if(!wrap) {
            POINT scroll{150,0}; SendMessageW(preview,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
            POINT actual{}; SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&actual)); if(actual.x<=0) return 9;
        }
        Frame frame(preview); if(!frame.printed || readerCodeBlocks(preview).size()!=2) return 9;
        for(const auto& block:readerCodeBlocks(preview)) if(!checkBox(preview,frame,block,false)) {
            std::printf("long/empty block preset=%d dark=%d wrap=%d\n",static_cast<int>(preset),night,wrap); return 10;
        }
    }
    // Adjacent fences and a following paragraph must remain separate boxes;
    // a body-only inline literal may also wrap into several visual lines.
    themePreset=ThemePreset::Lavender; dark=true; editorWrap=true;
    const std::string adjacent="```python\na = 1\n```\n```python\nb = 2\n```\nAfter blocks\n";
    render(edit,adjacent);
    {
        Frame frame(preview);
        if(!frame.printed || readerCodeBlocks(preview).size()!=2) return 11;
        for(const auto& block:readerCodeBlocks(preview)) if(!checkBox(preview,frame,block)) {
            std::printf("adjacent boxes overlap or leak\n"); return 11;
        }
    }
    auto wrappedInline=std::string("Prefix `")+std::string(110,'a')+" Ctrl+Shift+F` suffix\nFollowing line\n";
    render(edit,wrappedInline);
    {
        const auto& spans=readerInlineCodes(preview);
        if(spans.size()!=1) return 12;
        auto first=pos(preview,spans[0].range.cpMin),end=pos(preview,spans[0].range.cpMax);
        if(end.y<=first.y) return 12;
        auto finalLine=SendMessageW(preview,EM_EXLINEFROMCHAR,0,spans[0].range.cpMax-1);
        auto start=SendMessageW(preview,EM_LINEINDEX,finalLine,0);
        PreviewInlineCode tail{{static_cast<LONG>(start),spans[0].range.cpMax},spans[0].surrounding};
        Frame frame(preview); if(!frame.printed || !checkInline(preview,frame,tail)) return 12;
    }
    // Simulate a native paint that supplies no highlight-colored pixels.
    // The compact backdrop must still be painted, not disappear entirely.
    for(bool wrap:{true,false}) {
        editorWrap=wrap; render(edit,"Prefix `Ctrl+Shift+F` suffix\nFollowing line\n",86);
        const auto& spans=readerInlineCodes(preview);
        if(spans.size()!=1) return 14;
        CHARRANGE run=spans.front().range,none{};
        SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&run));
        CHARFORMAT2W format{}; format.cbSize=sizeof(format); format.dwMask=CFM_BACKCOLOR; format.dwEffects=CFE_AUTOBACKCOLOR;
        SendMessageW(preview,EM_SETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&format));
        SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&none));
        Frame frame(preview); if(!frame.printed || !checkInline(preview,frame,spans.front())) return 14;
    }
    SetWindowPos(preview,nullptr,0,0,950,540,SWP_NOMOVE|SWP_NOACTIVATE|SWP_NOZORDER);
    render(edit,markdown);
    {
        const auto first=pos(preview,readerCodeBlocks(preview)[0].body.cpMin);
        POINT scroll{0,first.y+40}; SendMessageW(preview,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
        Frame frame(preview); if(!frame.printed) return 13;
        const auto& blocks=readerCodeBlocks(preview);
        if(pos(preview,blocks[0].header.cpMin).y>=0 || !checkBox(preview,frame,blocks[0])) return 13;
    }
    std::printf("PrintWindow: %d fixture combinations (12 themes x 2 wrap modes x 2 zooms), seamless rounded boxes, blank left header and compact inline code; long/wrapped/scrolled and empty blocks passed\n",captures);
    DestroyWindow(preview); DestroyWindow(edit); documents.clear(); active=-1;
    return 0;
}
