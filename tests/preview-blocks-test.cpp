#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "MarkdownEditorLexer.h"
#include "MarkdownPreviewInternal.h"
#include "ThemePalette.h"
#include "ViewActions.h"
#include <cstdio>

namespace {
DWORD streamError{};
int failStreams{};
int streamCount{};
LRESULT CALLBACK observeStream(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR) {
    if(msg==EM_STREAMIN) ++streamCount;
    if(msg==EM_STREAMIN && failStreams>0) {
        --failStreams;
        streamError=reinterpret_cast<EDITSTREAM*>(l)->dwError=ERROR_INVALID_DATA;
        return 0;
    }
    auto result=DefSubclassProc(h,msg,w,l);
    if(msg==EM_STREAMIN) streamError=reinterpret_cast<const EDITSTREAM*>(l)->dwError;
    return result;
}
CHARRANGE rangeFor(const wchar_t* label) {
    FINDTEXTEXW query{{0,-1},const_cast<wchar_t*>(label),{-1,-1}};
    SendMessageW(preview,EM_FINDTEXTEXW,FR_DOWN,reinterpret_cast<LPARAM>(&query));
    return query.chrgText;
}
POINTL pointAt(LONG character) {
    POINTL point{};
    SendMessageW(preview,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&point),character);
    return point;
}
CHARFORMAT2W formatAt(const wchar_t* label) {
    auto range=rangeFor(label);
    CHARFORMAT2W format{}; format.cbSize=sizeof(format);
    if(range.cpMin>=0) {
        SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&range));
        SendMessageW(preview,EM_GETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&format));
        CHARRANGE start{}; SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&start));
    }
    return format;
}
void activateRange(const CHARRANGE& range) {
    auto point=pointAt(range.cpMin);
    SendMessageW(preview,WM_LBUTTONUP,0,MAKELPARAM(point.x+2,point.y+2));
}
}
int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    auto lexilla=LoadLibraryW(L"lexilla.dll");
    if(!lexilla) return 1;
    createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexilla,"CreateLexer"));
    if(!createLexer) return 1;
    INITCOMMONCONTROLSEX cc{sizeof(cc),ICC_WIN95_CLASSES}; InitCommonControlsEx(&cc);
    const auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc; RegisterClassW(&bar);
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    HWND h=CreateWindowExW(0,wc.lpszClassName,L"Preview blocks test",WS_OVERLAPPEDWINDOW,0,0,1050,730,nullptr,nullptr,instance,nullptr);
    const auto folder=std::filesystem::temp_directory_path()/(L"NativeNotes-preview-blocks-"+std::to_wstring(GetCurrentProcessId()));
    if(!std::filesystem::create_directory(folder)) return 2;
    struct Cleanup {
        HWND h; std::filesystem::path path;
        ~Cleanup(){if(IsWindow(h)) DestroyWindow(h); std::error_code ec; std::filesystem::remove_all(path,ec);}
    } cleanup{h,folder};
    if(!h || !preview) return 2;
    ShowWindow(h,SW_SHOWNOACTIVATE);
    SetWindowSubclass(preview,observeStream,19,0);
    const auto doc=utf8(L"# 제목 1\n## 제목 2\n### 제목 3\n#### 제목 4\n##### 제목 5\n###### 제목 6\n\n"
                        L"> 첫 인용\n>> 중첩 인용\n\n> [!note] 참고 제목\n> 노트 본문\n\n> [!tip] 팁 제목\n> 팁 본문\n\n"
                        L"> [!warning] 경고 제목\n> 경고 본문\n\n- [ ] 할 일\n\n[[Target|연결 노트]] [웹 주소](https://example.test)\n\n"
                        L"| *종류* | 크기 | 설명 |\n| --- | --- | --- |\n"
                        L"| 첫째 | **1216×832** | 추가 문장 |\n| 둘째 | **832×1216** | _마지막 칸_ |\n");
    const auto path=folder/L"fixture.md",target=folder/L"Target.md";
    { std::ofstream out(path,std::ios::binary); out<<doc; }
    { std::ofstream out(target,std::ios::binary); out<<"link destination"; }
    if(!loadFile(path.wstring())) return 2;
    const int fixture=active;
    auto edit=documents[active].edit;
    editorFontSize=8;
    for(int i=0;i<themePresetCount;++i) for(bool night:{false,true}) {
        applyThemeSelection(h,static_cast<ThemePreset>(i),night);
        documents[active].tableEdges.clear();
        sci(edit,SCI_COLOURISE,0,-1);
        for(auto text:{"[!note]","[ ]","[[Target","[\xec\x9b\xb9"}) {
            auto offset=doc.find(text);
            const bool link=text[1]=='[' || static_cast<unsigned char>(text[1])>=0x80;
            if(offset==std::string::npos || (sci(edit,SCI_GETSTYLEAT,offset)==markdownLinkStyle)!=link) return 3;
        }
        SendMessageW(h,WM_COMMAND,ID_READ,0);
        if(streamError || previewTables.size()!=1) {
            std::printf("preset=%d dark=%d error=%lx table=%zu\n",i,night,streamError,previewTables.size());
            return 4;
        }
        LONG lastSize=1000;
        for(int level=1;level<=6;++level) {
            auto size=formatAt((L"제목 "+std::to_wstring(level)).c_str()).yHeight;
            if(size<=0 || size>=lastSize) return 5;
            lastSize=size;
        }
        auto outer=rangeFor(L"첫 인용"),inner=rangeFor(L"중첩 인용");
        if(outer.cpMin<0 || inner.cpMin<0 || rangeFor(L"> 중첩").cpMin>=0 ||
           pointAt(inner.cpMin).x<=pointAt(outer.cpMin).x) return 6;
        if(rangeFor(L"[!note]").cpMin>=0 || formatAt(L"참고 제목").crTextColor!=activePaletteTone(Tone::NoteInk) ||
           formatAt(L"팁 제목").crTextColor!=activePaletteTone(Tone::TipInk) ||
           formatAt(L"경고 제목").crTextColor!=activePaletteTone(Tone::WarningInk)) return 7;
        auto check=std::find_if(previewActions.begin(),previewActions.end(),[](const auto& action){return action.checkbox;});
        if(check==previewActions.end()) return 8;
        const auto marker=check->sourceByte;
        activateRange(check->range);
        if(sci(edit,SCI_GETCHARAT,marker)!='x') return 9;
        check=std::find_if(previewActions.begin(),previewActions.end(),[](const auto& action){return action.checkbox;});
        if(check==previewActions.end()) return 8;
        activateRange(check->range);
        if(sci(edit,SCI_GETCHARAT,marker)!=' ') return 9;
        auto wiki=rangeFor(L"연결 노트");
        if(wiki.cpMin<0) return 10;
        activateRange(wiki);
        if(documents[active].path!=target.wstring()) return 11;
        selectDocument(fixture);
        if(!readMode || previewTables.size()!=1) return 12;
        // Validate and drag at a non-default preview magnification.
        SendMessageW(preview,EM_SETZOOM,5,4);
        auto table=previewTables.front();
        auto first=pointAt(table.first.cpMin);
        RECT viewport{}; GetClientRect(preview,&viewport);
        if(first.y<0 || first.y>=viewport.bottom) {
            POINT scroll{}; SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
            scroll.y=max(0,scroll.y+first.y-viewport.bottom*2/3);
            SendMessageW(preview,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
            first=pointAt(table.first.cpMin);
        }
        const int dpi=MulDiv(table.dpi,5,4);
        const int x=first.x-MulDiv(6,dpi,96)+MulDiv(table.edges.front(),dpi,1440);
        size_t hit=99,boundary=99;
        if(!previewTableHit(preview,x,first.y,hit,boundary) || hit || boundary) return 13;
        const int previousStreams=streamCount;
        auto secondCell=rangeFor(L"1216×832");
        auto oldCell=pointAt(secondCell.cpMin);
        POINT oldScroll{},newScroll{};
        SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&oldScroll));
        SendMessageW(preview,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,first.y));
        SendMessageW(preview,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(x+20,first.y));
        if(!tableDrag.active || pointAt(secondCell.cpMin).x!=oldCell.x || streamCount!=previousStreams) {
            std::printf("guide: preset=%d dark=%d active=%d point=%d,%ld viewport=%ld,%ld\n",
                i,night,tableDrag.active,x+20,first.y,viewport.right,viewport.bottom);
            return 19;
        }
        SendMessageW(preview,WM_LBUTTONUP,0,MAKELPARAM(x+20,first.y));
        if(streamError || previewTables.size()!=1 || previewTables[0].edges[0]<=table.edges[0] ||
           documents[active].tableEdges[0][0]!=previewTables[0].edges[0]) return 14;
        SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&newScroll));
        if(tableDrag.active || streamCount!=previousStreams || pointAt(secondCell.cpMin).x<=oldCell.x ||
           oldScroll.x!=newScroll.x || oldScroll.y!=newScroll.y) return 20;
        int zoom=0,base=0;
        SendMessageW(preview,EM_GETZOOM,reinterpret_cast<WPARAM>(&zoom),reinterpret_cast<LPARAM>(&base));
        if(!base || zoom*4!=base*5) return 18;
        SendMessageW(h,WM_COMMAND,ID_READ,0);
    }
    failStreams=1;
    SendMessageW(h,WM_COMMAND,ID_READ,0);
    if(streamError || failStreams || previewTables.empty() || previewActions.empty()) return 15;
    failStreams=2;
    updatePreview();
    if(streamError || failStreams || rangeFor(L"> [!note]").cpMin>=0 || previewTables.empty() || previewActions.empty()) return 16;
    SendMessageW(h,WM_COMMAND,ID_READ,0);
    std::string separated="LeftBody is also normal prose.\n\n"
        "| | |\n| --- | --- |\n| LeftBody | RightBody |\n\n"
        "Separate paragraph\n\n| SecondLeft | SecondRight |\n| --- | --- |\n| alpha | beta |\n";
    for(int i=0;i<70;++i) separated+="\nspacer\n";
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(separated.c_str()));
    documents[active].tableEdges.clear();
    SendMessageW(h,WM_COMMAND,ID_READ,0);
    if(previewTables.size()!=2 || previewTables[0].firstRow!=1) return 21;
    POINT desiredScroll{0,30},beforeScroll{},afterScroll{};
    SendMessageW(preview,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&desiredScroll));
    SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&beforeScroll));
    const auto firstTable=previewTables[0], otherTable=previewTables[1];
    const auto firstPosition=pointAt(firstTable.first.cpMin);
    const int edge=firstPosition.x-MulDiv(6,firstTable.dpi,96)+MulDiv(firstTable.edges[0],firstTable.dpi,1440);
    const auto rightBody=rangeFor(L"RightBody"), secondRight=rangeFor(L"SecondRight");
    const LONG rightX=pointAt(rightBody.cpMin).x, otherX=pointAt(secondRight.cpMin).x;
    const int streams=streamCount;
    SendMessageW(preview,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(edge,firstPosition.y));
    SendMessageW(preview,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(edge+8,firstPosition.y));
    SendMessageW(preview,WM_CANCELMODE,0,0);
    if(tableDrag.active || previewTables[0].edges!=firstTable.edges || pointAt(rightBody.cpMin).x!=rightX) return 22;
    SendMessageW(preview,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(edge,firstPosition.y));
    SendMessageW(preview,WM_LBUTTONUP,0,MAKELPARAM(edge+8,firstPosition.y));
    SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&afterScroll));
    if(streams!=streamCount || pointAt(rightBody.cpMin).x<=rightX || pointAt(secondRight.cpMin).x!=otherX ||
       previewTables[1].edges!=otherTable.edges || beforeScroll.y<=0 || beforeScroll.y!=afterScroll.y) return 23;
    SendMessageW(h,WM_COMMAND,ID_READ,0);
    std::string longDoc;
    for(int i=0;i<180;++i) longDoc+=doc;
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(longDoc.c_str()));
    for(auto preset:{ThemePreset::Default,ThemePreset::Lavender}) {
        applyThemeSelection(h,preset,true);
        SendMessageW(h,WM_COMMAND,ID_READ,0);
        if(streamError || GetWindowTextLengthW(preview)<32768) return 17;
        SendMessageW(h,WM_COMMAND,ID_READ,0);
    }
    std::puts("12 themes: preview, headings, nested quotes, callouts, bracket styles, link and checkbox clicks, zoomed resize and recovery passed");
    return 0;
}
