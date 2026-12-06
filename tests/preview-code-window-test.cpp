#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "PreviewCodeAppearance.h"
#include "PreviewCodeBlocks.h"
#include "PreviewImages.h"
#include "PreviewRecovery.h"
#include "MarkdownEditorLexer.h"
#include "ThemePalette.h"
#include <richole.h>
#include <tom.h>
#include <wrl/client.h>
#include <cmath>
#include <cstdio>

namespace {
// PrintWindow into a private memory bitmap. The owner and document are
// isolated off the desktop; no user window or desktop image is captured.
class Frame {
    HDC dc=CreateCompatibleDC(nullptr);
    HBITMAP bitmap{}; HGDIOBJ old{}; const DWORD* pixels{};
    POINT origin{}; int stride{},rows{};
public:
    LONG width{},height{}; bool printed{};
    Frame(HWND owner,HWND view) {
        RECT bounds{},area{}; GetClientRect(owner,&bounds); GetClientRect(view,&area);
        width=area.right; height=area.bottom; stride=bounds.right; rows=bounds.bottom;
        if(owner!=view) MapWindowPoints(view,owner,&origin,1);
        if(origin.x<0 || origin.y<0 || origin.x+width>stride || origin.y+height>rows || !dc) return;
        BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=stride; info.bmiHeader.biHeight=-rows; info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32;
        void* data=nullptr; bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&data,nullptr,0);
        if(!bitmap || !data) return;
        pixels=static_cast<const DWORD*>(data); old=SelectObject(dc,bitmap);
        printed=PrintWindow(owner,dc,PW_CLIENTONLY)!=FALSE; GdiFlush();
    }
    ~Frame() { if(old) SelectObject(dc,old); if(bitmap) DeleteObject(bitmap); if(dc) DeleteDC(dc); }
    COLORREF pixel(int x,int y) const {
        if(!printed || x<0 || y<0 || x>=width || y>=height) return CLR_INVALID;
        auto p=pixels[static_cast<size_t>(origin.y+y)*stride+origin.x+x];
        return RGB((p>>16)&255,(p>>8)&255,p&255);
    }
    size_t ink(RECT r,COLORREF color,int tolerance) const {
        size_t count=0;
        for(int y=r.top;y<r.bottom;++y) for(int x=r.left;x<r.right;++x) {
            auto c=pixel(x,y);
            if(c!=CLR_INVALID && abs(GetRValue(c)-GetRValue(color))<=tolerance &&
               abs(GetGValue(c)-GetGValue(color))<=tolerance && abs(GetBValue(c)-GetBValue(color))<=tolerance) ++count;
        }
        return count;
    }
};
POINTL pos(HWND reader,LONG cp) {
    POINTL result{}; SendMessageW(reader,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&result),cp); return result;
}
int dpiAtZoom(HWND reader) {
    int dpi=GetDpiForWindow(reader),num=0,den=0;
    SendMessageW(reader,EM_GETZOOM,reinterpret_cast<WPARAM>(&num),reinterpret_cast<LPARAM>(&den));
    return num>0 && den>0?MulDiv(dpi,num,den):dpi;
}
bool lineBounds(HWND reader,LONG cp,LONG& top,LONG& bottom) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IRichEditOle> ole; ComPtr<ITextDocument> doc; ComPtr<ITextRange> range;
    SendMessageW(reader,EM_GETOLEINTERFACE,0,reinterpret_cast<LPARAM>(ole.GetAddressOf()));
    if(!ole || FAILED(ole.As(&doc)) || FAILED(doc->Range(cp,cp+1,range.GetAddressOf()))) return false;
    const int flags=tomStart|tomClientCoord|tomAllowOffClient;
    LONG x=0;
    return SUCCEEDED(range->GetPoint(flags|TA_LEFT|TA_TOP,&x,&top)) &&
           SUCCEEDED(range->GetPoint(flags|TA_LEFT|TA_BOTTOM,&x,&bottom)) && bottom>top;
}
bool blankHeader(HWND reader,const PreviewCodeBlock& block,const Frame& frame) {
    auto rect=previewCodeHeaderRect(reader,block);
    int radius=(std::max)(1,MulDiv(7,dpiAtZoom(reader),96));
    const auto code=previewCodeBackground();
    if(rect.top<0 || rect.bottom>frame.height || rect.bottom<=rect.top+4) {
        std::printf("header geometry %ld,%ld,%ld,%ld frame=%ldx%ld\n",rect.left,rect.top,rect.right,rect.bottom,frame.width,frame.height); return false;
    }
    const auto right=(std::min)(rect.left+110,rect.right-radius);
    for(int y=rect.top+1;y<rect.bottom-1;++y) for(int x=rect.left+radius+1;x<right;++x) {
        if(frame.pixel(x,y)!=code) {
            std::printf("header ghost (%d,%d) actual=%06lx expected=%06lx\n",x,y,frame.pixel(x,y),code); return false;
        }
    }
    const auto button=previewCodeCopyButton(reader,block);
    return !IsRectEmpty(&button) && frame.ink(button,activePaletteTone(Tone::Selection),0)>20;
}
bool inlinePixels(HWND reader,const PreviewInlineCode& span,const Frame& frame) {
    const auto a=pos(reader,span.range.cpMin),b=pos(reader,span.range.cpMax);
    LONG top=0,bottom=0;
    if(!lineBounds(reader,span.range.cpMin,top,bottom) || a.y!=b.y || b.x<=a.x || top<0 || bottom>frame.height) {
        std::printf("inline geometry a=%ld,%ld b=%ld,%ld top=%ld bottom=%ld view=%ldx%ld\n",a.x,a.y,b.x,b.y,top,bottom,frame.width,frame.height);
        return false;
    }
    const auto bg=previewInlineCodeBackground(),body=span.surrounding;
    int fillTop=bottom,fillBottom=top,inkTop=bottom,inkBottom=top,fill=0,ink=0,leftPad=0,rightPad=0;
    const int pad=(std::max)(1,MulDiv(2,dpiAtZoom(reader),96));
    for(int y=top;y<bottom;++y) {
        for(int x=a.x;x<b.x;++x) {
            auto p=frame.pixel(x,y);
            if(p==bg) { fillTop=(std::min)(fillTop,y); fillBottom=(std::max)(fillBottom,y+1); ++fill; }
            else if(p!=body && p!=CLR_INVALID) { inkTop=(std::min)(inkTop,y); inkBottom=(std::max)(inkBottom,y+1); ++ink; }
        }
        for(int x=a.x-pad;x<a.x;++x) if(frame.pixel(x,y)==bg) ++leftPad;
        for(int x=b.x;x<b.x+pad;++x) if(frame.pixel(x,y)==bg) ++rightPad;
    }
    if(bg==body || fill<2*(b.x-a.x) || ink<10 || !leftPad || !rightPad || fillTop<=top || fillBottom>=bottom ||
       fillTop>inkTop || fillBottom<inkBottom || fillBottom-fillTop>inkBottom-inkTop+2*pad+1) {
        std::printf("inline fill=%d glyph=%d pad=%d/%d native=%ld..%ld fill=%d..%d ink=%d..%d\n",
            fill,ink,leftPad,rightPad,top,bottom,fillTop,fillBottom,inkTop,inkBottom); return false;
    }
    return true;
}
double contrast(COLORREF a,COLORREF b) {
    auto luminance=[](COLORREF c) {
        auto component=[](BYTE ch) { auto n=ch/255.0; return n<=.04045?n/12.92:std::pow((n+.055)/1.055,2.4); };
        return .2126*component(GetRValue(c))+.7152*component(GetGValue(c))+.0722*component(GetBValue(c));
    };
    auto x=luminance(a),y=luminance(b); return ((std::max)(x,y)+.05)/((std::min)(x,y)+.05);
}
bool editorPixels(HWND edit,const std::string& source,size_t at,size_t length,int style,COLORREF color) {
    if(at==std::string::npos || at+length>source.size()) return false;
    for(size_t i=at;i<at+length;++i) if(sci(edit,SCI_GETSTYLEAT,i)!=style) return false;
    auto line=sci(edit,SCI_LINEFROMPOSITION,at);
    sci(edit,SCI_SETFIRSTVISIBLELINE,(std::max)(LRESULT(0),sci(edit,SCI_VISIBLEFROMDOCLINE,line)-2));
    sci(edit,SCI_SETXOFFSET,0);
    auto x=sci(edit,SCI_POINTXFROMPOSITION,0,at),end=sci(edit,SCI_POINTXFROMPOSITION,0,at+length);
    auto y=sci(edit,SCI_POINTYFROMPOSITION,0,at),height=sci(edit,SCI_TEXTHEIGHT,line);
    Frame frame(edit,edit);
    RECT glyph{static_cast<LONG>(x),static_cast<LONG>(y),static_cast<LONG>(end),static_cast<LONG>(y+height)};
    if(!frame.printed || x<0 || y<0 || end<=x || end>frame.width || y+height>frame.height || !frame.ink(glyph,color,8)) {
        std::printf("editor %.*s: print=%d rect=%ld,%ld,%ld,%ld ink=%06lx (%zu)\n",static_cast<int>(length),source.data()+at,
            frame.printed,glyph.left,glyph.top,glyph.right,glyph.bottom,color,frame.ink(glyph,color,8)); return false;
    }
    return true;
}
struct TestFiles {
    std::filesystem::path base,notes; HWND window{};
    ~TestFiles() {
        if(IsWindow(window)) DestroyWindow(window);
        std::error_code ec;
        // Only the private, uniquely created test directory is cleaned.
        for(const auto& dir:{notes,base}) {
            if(dir.empty()) continue;
            for(auto it=std::filesystem::directory_iterator(dir,ec);!ec && it!=std::filesystem::directory_iterator();it.increment(ec))
                if(it->is_regular_file(ec)) std::filesystem::remove(it->path(),ec);
            ec.clear(); std::filesystem::remove(dir,ec);
        }
    }
};
}

int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    lexillaLibrary=LoadLibraryW(L"lexilla.dll");
    if(!lexillaLibrary || !(createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexillaLibrary,"CreateLexer")))) return 1;
    auto base=std::filesystem::temp_directory_path()/(L"NativeNotes-code-window-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    if(!std::filesystem::create_directories(base/L"notes")) return 2;
    TestFiles files{base,base/L"notes"};
    auto fixture=std::filesystem::path(__FILE__).parent_path()/L"test-data"/L"preview-code-shape.md";
    auto note=files.notes/L"Code.md";
    if(!std::filesystem::copy_file(fixture,note)) return 2;
    std::ifstream in(note,std::ios::binary); std::string source((std::istreambuf_iterator<char>(in)),{});
    if(source.empty()) return 2;
    sessionPath=base/L"session.bin"; rootFolder=files.notes.wstring(); editorFontSize=12;
    auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{}; wc.hInstance=instance;
    wc.lpszClassName=L"NativeNotesToolbar"; wc.lpfnWndProc=toolbarProc; RegisterClassW(&wc);
    wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    auto h=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,wc.lpszClassName,L"Code regression",WS_OVERLAPPEDWINDOW,
        -16000,-16000,972,785,nullptr,nullptr,instance,nullptr);
    files.window=h;
    if(!h || !loadFile(note.wstring())) return 3;
    ShowWindow(h,SW_SHOWNOACTIVATE);
    auto edit=documents[active].edit;
    int combinations=0;
    double minimum=21;
    for(int preset=0;preset<themePresetCount;++preset) for(bool night:{false,true}) for(bool wrap:{true,false}) {
        std::printf("window preset=%d dark=%d wrap=%d\n",preset,night,wrap);
        if(!readMode) SendMessageW(h,WM_COMMAND,ID_READ,0);
        applyThemeSelection(h,static_cast<ThemePreset>(preset),night);
        if(editorWrap!=wrap) SendMessageW(h,WM_COMMAND,ID_VIEW_WRAP,0);
        if(!readMode || !IsWindowVisible(preview) || !previewWarning().empty()) return 4;
        SendMessageW(preview,EM_SETZOOM,86,100);
        CHARRANGE noSelection{}; SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&noSelection));
        POINT scroll{}; SendMessageW(preview,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
        const auto& blocks=readerCodeBlocks(preview); const auto& spans=readerInlineCodes(preview);
        if(blocks.size()!=3 || spans.size()!=1) return 5;
        auto raw=nativePreviewRawText(preview);
        for(const auto& block:blocks) if(raw.substr(block.header.cpMin,block.header.cpMax-block.header.cpMin)!=L"\u00a0") return 6;
        // The same size/sidebar as the reported window: first two boxes at
        // the top, third and inline code after scrolling to the end.
        Frame top(h,preview);
        if(!top.printed || !blankHeader(preview,blocks[0],top) || !blankHeader(preview,blocks[1],top)) return 7;
        scroll.y=(std::max)(0L,pos(preview,spans.front().range.cpMin).y-(top.height-90));
        SendMessageW(preview,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
        Frame bottom(h,preview);
        if(!bottom.printed || !blankHeader(preview,blocks[2],bottom) || !inlinePixels(preview,spans.front(),bottom)) {
            POINT actual{}; SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&actual));
            std::printf("bottom capture: print=%d scroll=%ld,%ld inlineY=%ld\n",bottom.printed,actual.x,actual.y,pos(preview,spans.front().range.cpMin).y); return 8;
        }
        minimum=(std::min)(minimum,contrast(activePaletteTone(Tone::Text),previewInlineCodeBackground()));
        const auto editorBackground=activePaletteTone(Tone::Body);
        minimum=(std::min)(minimum,contrast(activePaletteTone(Tone::Muted),editorBackground));
        for(int token=0;token<static_cast<int>(CodeToken::Count);++token)
            minimum=(std::min)(minimum,contrast(codeTokenInk(static_cast<CodeToken>(token)),editorBackground));

        SendMessageW(h,WM_COMMAND,ID_READ,0);
        if(readMode || effectiveLanguage(documents[active])!=SyntaxLanguage::Markdown || !IsWindowVisible(edit)) return 9;
        sci(edit,SCI_COLOURISE,0,-1);
        // DirectWrite's on-screen target cannot print into an arbitrary DC.
        // Use its supported DC render target just for this private capture.
        const auto technology=sci(edit,SCI_GETTECHNOLOGY);
        sci(edit,SCI_SETTECHNOLOGY,SC_TECHNOLOGY_DIRECTWRITEDC);
        sci(edit,SCI_SETSELECTION,0,0);
        struct Token { const char* text; CodeToken token; size_t from; };
        const Token expected[]={{"from",CodeToken::Keyword,0},{"list_notes",CodeToken::Function,0},
            {"const",CodeToken::Keyword,source.find("```javascript")},{"\"ko-KR\"",CodeToken::String,0},
            {"int",CodeToken::Keyword,source.find("```cpp")},{"0",CodeToken::Number,source.find("return 0")}};
        for(const auto& item:expected) {
            auto at=source.find(item.text,item.from);
            if(!editorPixels(edit,source,at,strlen(item.text),markdownCodeStyle(item.token),codeTokenInk(item.token))) return 10;
            minimum=(std::min)(minimum,contrast(codeTokenInk(item.token),activePaletteTone(Tone::Body)));
        }
        if(!editorPixels(edit,source,source.find("```python"),9,markdownFenceStyle,activePaletteTone(Tone::Muted))) return 11;
        sci(edit,SCI_SETTECHNOLOGY,technology);
        ++combinations;
    }
    std::printf("PrintWindow: %d actual window theme/wrap combinations with blank copy headers, scrolled compact inline fill and editor token ink; minimum tested contrast %.2f\n",combinations,minimum);
    return minimum>=4.5?0:12;
}
