#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "SplitView.h"
#include "NoteLinks.h"
#include "PreviewCheckbox.h"
#include <cstdio>

namespace {
namespace fs=std::filesystem;
struct ViewState { LRESULT caret,anchor,line,x,documentLine,wrapOffset; };
ViewState editorState(HWND edit) {
    const auto line=sci(edit,SCI_GETFIRSTVISIBLELINE),documentLine=sci(edit,SCI_DOCLINEFROMVISIBLE,line);
    return {sci(edit,SCI_GETCURRENTPOS),sci(edit,SCI_GETANCHOR),line,sci(edit,SCI_GETXOFFSET),
            documentLine,line-sci(edit,SCI_VISIBLEFROMDOCLINE,documentLine)};
}
bool same(ViewState a,ViewState b) {
    return a.caret==b.caret && a.anchor==b.anchor && a.documentLine==b.documentLine &&
           a.wrapOffset==b.wrapOffset && a.x==b.x;
}
POINT readerScroll(HWND reader) {
    POINT p{}; SendMessageW(reader,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&p)); return p;
}
bool same(POINT a,POINT b) { return a.x==b.x && std::abs(a.y-b.y)<=1; }
wchar_t glyph(HWND reader,LONG cp) {
    wchar_t value[2]{}; TEXTRANGEW text{{cp,cp+1},value};
    SendMessageW(reader,EM_GETTEXTRANGE,0,reinterpret_cast<LPARAM>(&text)); return value[0];
}
LONG positionFor(int pane,size_t source) {
    ScopedPaneView scope(pane);
    for(const auto& action:previewActions) if(action.checkbox && action.sourceByte==source) return action.range.cpMin;
    return -1;
}
POINTL bringIntoView(HWND reader,LONG cp,int y) {
    POINT origin{}; SendMessageW(reader,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&origin));
    POINTL point{}; SendMessageW(reader,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&point),cp);
    POINT scroll{0,(std::max)(0L,point.y-y)};
    SendMessageW(reader,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
    SendMessageW(reader,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&point),cp);
    return point;
}
void click(HWND reader,POINTL point) {
    SendMessageW(reader,WM_LBUTTONUP,0,MAKELPARAM(point.x+2,point.y+2));
}
LRESULT CALLBACK countStreams(HWND h,UINT message,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data) {
    if(message==EM_STREAMIN) ++*reinterpret_cast<int*>(data);
    return DefSubclassProc(h,message,w,l);
}
void pump() {
    MSG message{};
    while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE))
        if(message.message!=WM_QUIT) DispatchMessageW(&message);
}
}
int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    auto base=fs::temp_directory_path()/(L"NativeNotes-check-scroll-"+std::to_wstring(GetCurrentProcessId()));
    if(!fs::create_directory(base)) return 2;
    struct Cleanup { fs::path path; HWND h{}; ~Cleanup(){if(h && IsWindow(h)) DestroyWindow(h); std::error_code ec; fs::remove_all(path,ec);} } cleanup{base};
    rootFolder=base.wstring(); sessionPath=base/L"session.bin";
    std::string body="# Long task note\n";
    size_t target=0,unicodeTarget=0;
    for(int i=0;i<220;++i) {
        if(i==112) target=body.size()+3;
        if(i==120) unicodeTarget=body.size()+3;
        body+=(i==120?utf8(L"- [✓] "):"- [ ] ")+std::to_string(i)+" "+utf8(L"중간 위치 체크 유지 테스트")+"\n";
    }
    auto file=base/L"tasks.md"; std::ofstream(file,std::ios::binary)<<body;
    auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc; RegisterClassW(&bar);
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    auto h=CreateWindowExW(0,wc.lpszClassName,L"Checkbox scroll test",WS_OVERLAPPEDWINDOW,0,0,1100,720,nullptr,nullptr,instance,nullptr);
    cleanup.h=h;
    if(!h) return 3;
    pump();
    if(!loadFile(file.wstring())) return 3;
    auto edit=documents[active].edit;
    sci(edit,SCI_SETSEL,20,25); sci(edit,SCI_SETFIRSTVISIBLELINE,45);
    SendMessageW(h,WM_COMMAND,ID_READ,0);
    pump();
    auto cp=positionFor(0,target);
    if(!readMode || cp<0 || glyph(preview,cp)!=L'☐') return 4;
    auto point=bringIntoView(preview,cp,220);
    auto before=readerScroll(preview); auto editorBefore=editorState(edit);
    if(before.y<=0 || point.y<0) return 5;
    int streams[2]{};
    SetWindowSubclass(preview,countStreams,81,reinterpret_cast<DWORD_PTR>(&streams[0]));
    for(bool checked:{true,false}) {
        click(preview,point); pump();
        POINTL now{}; SendMessageW(preview,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&now),cp);
        if(!same(before,readerScroll(preview)) || now.y!=point.y || !same(editorBefore,editorState(edit)) ||
           sci(edit,SCI_GETCHARAT,target)!=(checked?'x':' ') || glyph(preview,cp)!=(checked?L'☑':L'☐') || streams[0]) {
            std::printf("single reader failed: before=%ld after=%ld position=%ld/%ld streams=%d\n",
                before.y,readerScroll(preview).y,point.y,now.y,streams[0]); return 6;
        }
    }
    if(!enableSplitView(true)) return 7;
    activatePane(0,false); layout(); pump();
    auto left=paneReader(0),right=paneReader(1);
    auto leftEdit=documents[selectedPaneDocument(0)].edit,rightEdit=documents[selectedPaneDocument(1)].edit;
    auto leftCp=positionFor(0,target),rightCp=positionFor(1,target);
    if(leftCp<0 || rightCp<0 || !sameDocument(leftEdit,rightEdit)) return 8;
    SetWindowSubclass(right,countStreams,81,reinterpret_cast<DWORD_PTR>(&streams[1]));
    auto leftPoint=bringIntoView(left,leftCp,180);
    bringIntoView(right,rightCp,390);
    auto leftScroll=readerScroll(left),rightScroll=readerScroll(right);
    if(leftScroll.y<=0 || rightScroll.y<=0 || leftScroll.y==rightScroll.y) return 9;
    auto leftState=editorState(leftEdit),rightState=editorState(rightEdit);
    streams[0]=streams[1]=0;
    for(bool checked:{true,false}) {
        click(left,leftPoint); pump();
        if(glyph(left,leftCp)!=(checked?L'☑':L'☐') || glyph(right,rightCp)!=(checked?L'☑':L'☐') ||
           !same(leftScroll,readerScroll(left)) || !same(rightScroll,readerScroll(right)) ||
           !same(leftState,editorState(leftEdit)) || !same(rightState,editorState(rightEdit)) || streams[0] || streams[1]) {
            std::printf("split readers failed: left %ld/%ld right %ld/%ld streams %d,%d\n",
                        leftScroll.y,readerScroll(left).y,rightScroll.y,readerScroll(right).y,streams[0],streams[1]);
            return 10;
        }
    }
    activatePane(1,false); SendMessageW(h,WM_COMMAND,ID_READ,0);
    if(readMode) return 11;
    sci(rightEdit,SCI_SETSEL,250,255); sci(rightEdit,SCI_SETFIRSTVISIBLELINE,70);
    activatePane(0,false); pump();
    leftCp=positionFor(0,target); leftPoint=bringIntoView(left,leftCp,185);
    leftScroll=readerScroll(left); rightState=editorState(rightEdit); leftState=editorState(leftEdit);
    streams[0]=streams[1]=0;
    click(left,leftPoint); pump();
    if(sci(rightEdit,SCI_GETCHARAT,target)!='x' || glyph(left,leftCp)!=L'☑' ||
       !same(leftScroll,readerScroll(left)) || !same(rightState,editorState(rightEdit)) ||
       !same(leftState,editorState(leftEdit)) || streams[0] || streams[1]) {
        auto l=editorState(leftEdit),r=editorState(rightEdit);
        std::printf("split edit failed glyph=%04x source=%lld scroll=%ld/%ld left=%lld,%lld,%lld/%lld,%lld,%lld right=%lld,%lld,%lld/%lld,%lld,%lld source top=%lld/%lld wrap=%lld/%lld streams=%d,%d\n",
            static_cast<unsigned>(glyph(left,leftCp)),static_cast<long long>(sci(rightEdit,SCI_GETCHARAT,target)),
            leftScroll.y,readerScroll(left).y,leftState.caret,leftState.anchor,leftState.line,l.caret,l.anchor,l.line,
            rightState.caret,rightState.anchor,rightState.line,r.caret,r.anchor,r.line,
            rightState.documentLine,r.documentLine,rightState.wrapOffset,r.wrapOffset,streams[0],streams[1]);
        return 12;
    }
    auto unicodeCp=positionFor(0,unicodeTarget);
    if(unicodeCp<0 || glyph(left,unicodeCp)!=L'☑') return 13;
    auto unicodePoint=bringIntoView(left,unicodeCp,180);
    auto unicodeScroll=readerScroll(left);
    click(left,unicodePoint); pump();
    if(sci(rightEdit,SCI_GETCHARAT,unicodeTarget)!=' ' || sci(rightEdit,SCI_GETCHARAT,unicodeTarget+1)!=']' ||
       glyph(left,positionFor(0,unicodeTarget))!=L'☐' || !same(unicodeScroll,readerScroll(left))) return 14;
    RemoveWindowSubclass(left,countStreams,81); RemoveWindowSubclass(right,countStreams,81);
    std::puts("Long note checkbox toggles keep reader and editor positions; split readers update without streaming");
    return 0;
}
