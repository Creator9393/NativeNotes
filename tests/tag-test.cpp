#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "MarkdownTags.h"
#include "TagSearch.h"
#include "WikiCompletion.h"
#include "NoteLinks.h"
#include "PreviewTagBadges.h"
#include "../resources/WikiStrings.h"
#include <cstdio>

namespace fs=std::filesystem;
namespace {
template<class Ready> bool awaitTagState(Ready ready) {
    const auto end=GetTickCount64()+5000;
    do {
        MSG message{};
        while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE))
            if(message.message!=WM_QUIT) DispatchMessageW(&message);
        if(ready()) return true;
        Sleep(10);
    } while(GetTickCount64()<end);
    return false;
}
std::string editorContents(HWND edit) {
    auto size=sci(edit,SCI_GETLENGTH);
    std::string text(static_cast<size_t>(size)+1,'\0');
    sci(edit,SCI_GETTEXT,text.size(),reinterpret_cast<LPARAM>(text.data()));
    text.resize(size); return text;
}
LRESULT CALLBACK countPaint(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR ptr) {
    if(msg==WM_PAINT) ++*reinterpret_cast<int*>(ptr);
    return DefSubclassProc(h,msg,w,l);
}
bool badgePixels(HWND view,bool darkMode) {
    FINDTEXTEXW find{{0,-1},const_cast<wchar_t*>(L"#독서"),{}};
    if(SendMessageW(view,EM_FINDTEXTEXW,FR_DOWN,reinterpret_cast<LPARAM>(&find))<0) return false;
    // The rendered badge has one nonbreaking space on each side.
    POINTL left{},right{};
    SendMessageW(view,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&left),find.chrgText.cpMin-1);
    SendMessageW(view,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&right),find.chrgText.cpMax+1);
    RECT rc{}; GetClientRect(view,&rc);
    if(left.x<1 || left.y<0 || left.y>=rc.bottom || right.x<=left.x+8) return false;
    HWND owner=GetParent(view);
    RECT ownerClient{},origin{};
    GetClientRect(owner,&ownerClient); GetWindowRect(view,&origin);
    MapWindowPoints(nullptr,owner,reinterpret_cast<POINT*>(&origin),2);
    HDC dc=CreateCompatibleDC(nullptr);
    HBITMAP bitmap=CreateBitmap(ownerClient.right,ownerClient.bottom,1,32,nullptr);
    auto old=SelectObject(dc,bitmap);
    const auto fill=tagBackground(darkMode);
    const bool printed=PrintWindow(owner,dc,PW_CLIENTONLY)!=FALSE;
    SetViewportOrgEx(dc,origin.left,origin.top,nullptr);
    int top=-1,bottom=-1;
    for(LONG y=left.y;y<(std::min)(rc.bottom,left.y+40);++y) {
        if(GetPixel(dc,left.x+4,y)==fill) {
            if(top<0) top=y;
            bottom=y;
        }
    }
    bool ok=printed && top>=0 && bottom-top>=5 &&
        GetPixel(dc,left.x,top)==GetPixel(dc,left.x-1,(top+bottom)/2) &&
        GetPixel(dc,left.x,top)!=fill && GetPixel(dc,left.x,(top+bottom)/2)==fill;
    if(!ok) std::printf("Badge dark=%d bbox=%ld,%ld:%ld top=%d bottom=%d corner=%lx center=%lx\n",
        darkMode,left.x,left.y,right.x,top,bottom,
        GetPixel(dc,left.x,top),GetPixel(dc,left.x,(top+bottom)/2));
    if(!ok) {
        SendMessageW(view,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&find.chrgText));
        CHARFORMAT2W style{}; style.cbSize=sizeof(style);
        SendMessageW(view,EM_GETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&style));
        CHARRANGE caret{0,0};
        SendMessageW(view,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&caret));
        std::printf("Printed=%d fill=%lx style bg=%lx fg=%lx mask=%lx effect=%lx\n",
            printed,fill,style.crBackColor,style.crTextColor,style.dwMask,style.dwEffects);
        for(int row=0;row<28;row+=3) std::printf("y+%d p0=%lx p4=%lx p12=%lx p20=%lx\n",row,
            GetPixel(dc,left.x,left.y+row),GetPixel(dc,left.x+4,left.y+row),
            GetPixel(dc,left.x+12,left.y+row),GetPixel(dc,left.x+20,left.y+row));
    }
    SelectObject(dc,old); DeleteObject(bitmap); DeleteDC(dc);
    return ok;
}
bool tagDialogCentered(HWND owner,HWND dialog) {
    RECT inner{},outer{};
    GetClientRect(owner,&inner);
    MapWindowPoints(owner,nullptr,reinterpret_cast<POINT*>(&inner),2);
    GetWindowRect(dialog,&outer);
    return GetWindow(dialog,GW_OWNER)==owner &&
           outer.left>=inner.left && outer.top>=inner.top &&
           outer.right<=inner.right && outer.bottom<=inner.bottom &&
           std::abs(inner.left+inner.right-outer.left-outer.right)<=2 &&
           std::abs(inner.top+inner.bottom-outer.top-outer.bottom)<=2;
}
bool tagDialogPixels(HWND dialog,bool night) {
    RECT area{}; GetClientRect(dialog,&area);
    HDC dc=CreateCompatibleDC(nullptr);
    HBITMAP bitmap=CreateBitmap(area.right,area.bottom,1,32,nullptr);
    const auto old=SelectObject(dc,bitmap);
    bool ok=PrintWindow(dialog,dc,PW_CLIENTONLY)!=FALSE;
    auto pixel=[&](int x,int y,COLORREF want,const char* part) {
        const auto actual=GetPixel(dc,x,y);
        if(actual!=want) {
            std::printf("Tag dialog %s dark=%d at (%d,%d): %lx != %lx\n",part,night,x,y,actual,want);
            ok=false;
        }
    };
    pixel(3,3,night?RGB(33,33,33):RGB(246,246,246),"background");
    for(int id:{3001,3002}) {
        HWND list=GetDlgItem(dialog,id);
        RECT client{},row{};
        GetClientRect(list,&client);
        auto selected=SendMessageW(list,LB_GETCURSEL,0,0);
        if(selected<0 || SendMessageW(list,LB_GETITEMRECT,selected,reinterpret_cast<LPARAM>(&row))==LB_ERR) {
            ok=false; continue;
        }
        POINT origin{}; MapWindowPoints(list,dialog,&origin,1);
        pixel(origin.x+client.right-8,origin.y+(row.top+row.bottom)/2,
              night?RGB(44,75,103):RGB(210,232,251),"selected row");
        pixel(origin.x+8,origin.y+client.bottom-8,
              night?RGB(26,26,26):RGB(255,255,255),"list background");
    }
    POINT button{}; MapWindowPoints(GetDlgItem(dialog,3003),dialog,&button,1);
    pixel(button.x+8,button.y+8,night?RGB(48,48,48):RGB(236,236,236),"open button");
    SelectObject(dc,old); DeleteObject(bitmap); DeleteDC(dc);
    return ok;
}
struct BrokenDialogCheck { HWND owner{}; bool passed{}; int attempts{}; };
BrokenDialogCheck brokenDialog;
void CALLBACK checkBrokenDialog(HWND,UINT,UINT_PTR,DWORD) {
    EnumThreadWindows(GetCurrentThreadId(),[](HWND window,LPARAM raw)->BOOL {
        auto& check=*reinterpret_cast<BrokenDialogCheck*>(raw);
        wchar_t type[16]{};
        GetClassNameW(window,type,16);
        if(wcscmp(type,L"#32770")!=0 || GetWindow(window,GW_OWNER)!=check.owner) return TRUE;
        if(!IsWindowVisible(window)) return FALSE;
        RECT area{}; GetClientRect(window,&area);
        HDC dc=CreateCompatibleDC(nullptr);
        HBITMAP bitmap=CreateBitmap(area.right,area.bottom,1,32,nullptr);
        auto old=SelectObject(dc,bitmap);
        POINT button{};
        MapWindowPoints(GetDlgItem(window,IDCANCEL),window,&button,1);
        const bool centered=tagDialogCentered(check.owner,window);
        const bool printed=PrintWindow(window,dc,PW_CLIENTONLY)!=FALSE;
        wchar_t title[256]{},body[512]{};
        GetWindowTextW(window,title,256);
        GetDlgItemTextW(window,1202,body,512);
        auto expected=wikiUiText(IDS_BROKEN_NOTE_BODY);
        if(auto token=expected.find(L"%s");token!=std::wstring::npos) expected.replace(token,2,L"Missing fixture");
        check.passed=centered && printed &&
            title==wikiUiText(IDS_BROKEN_NOTE) && body==expected && std::wstring(title)!=std::wstring(body) &&
            GetPixel(dc,3,3)==(dark?RGB(33,33,33):RGB(246,246,246)) &&
            GetPixel(dc,button.x+5,button.y+5)==(dark?RGB(48,48,48):RGB(236,236,236));
        if(!check.passed && check.attempts==4) std::printf("Broken dialog: centered=%d print=%d bg=%lx button=%lx style=%lx\n",
            centered,printed,GetPixel(dc,3,3),GetPixel(dc,button.x+5,button.y+5),
            GetWindowLongW(GetDlgItem(window,IDCANCEL),GWL_STYLE));
        SelectObject(dc,old); DeleteObject(bitmap); DeleteDC(dc);
        if(check.passed || ++check.attempts>=5) PostMessageW(window,WM_COMMAND,IDCANCEL,0);
        return FALSE;
    },reinterpret_cast<LPARAM>(&brokenDialog));
}
}
int main() {
    const auto text=utf8(L"# 제목 #제외\n태그: #독서 #여행/일본 #Work_2-주간 #123 "
                         L"https://example.test/path#앵커 www.example.test/#주소 "
                         L"[링크](note.md#문서) [[노트#제목]] \x60#인라인\x60\n"
                         L"~~~cpp\n#코드\n~~~\n    #들여쓰기\n");
    const std::vector<std::wstring> expected{L"독서",L"여행/일본",L"Work_2-주간"};
    if(markdownDocumentTags(text)!=expected || !markdownTags(L"#",true).empty() ||
       markdownTags(L"태그 #",true).size()!=1) return 1;
    if(!LoadLibraryW(L"Scintilla.dll")) return 2;
    auto lexilla=LoadLibraryW(L"lexilla.dll");
    if(!lexilla) return 3;
    createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexilla,"CreateLexer"));
    if(!createLexer) return 4;
    auto base=fs::temp_directory_path()/(L"NativeNotes-tag-test-"+std::to_wstring(GetCurrentProcessId()));
    auto root=base/L"notes";
    if(!fs::create_directories(root)) return 5;
    struct Cleanup { fs::path path; ~Cleanup(){std::error_code ec; fs::remove_all(path,ec);} } cleanup{base};
    rootFolder=root.wstring(); sessionPath=base/L"session.bin";
    hiddenItemsMode.store(HiddenItemsMode::Hide);
    auto first=root/L"first.md",second=root/L"second.md";
    std::ofstream(first,std::ios::binary)<<text;
    std::ofstream(second,std::ios::binary)<<utf8(L"다른 노트 #여행 #독서\n");
    auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc; RegisterClassW(&bar);
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    HWND h=CreateWindowExW(0,wc.lpszClassName,L"Tag test",WS_OVERLAPPEDWINDOW,0,0,950,650,nullptr,nullptr,instance,nullptr);
    struct WindowCleanup { HWND h; ~WindowCleanup(){if(IsWindow(h)) DestroyWindow(h);} } windowCleanup{h};
    if(!h || !awaitTagState([]{return !!currentVaultIndex();}) || !loadFile(first.wstring())) return 6;
    auto catalog=currentVaultTags();
    if(catalog.size()!=2 || catalog[first]!=expected || tagUsage(catalog,true)[L"여행"]!=2 ||
       notesWithTag(catalog,L"여행").size()!=2 || notesWithTag(catalog,L"여행/일본").size()!=1) return 7;
    auto edit=documents[active].edit;
    sci(edit,SCI_COLOURISE,0,-1);
    for(const auto* token:{L"#독서",L"#여행/일본",L"#Work_2-주간",L"#제외",L"#123",L"#앵커",L"#주소",
                           L"#문서",L"#인라인",L"#코드",L"#들여쓰기"}) {
        auto bytes=utf8(token);
        auto offset=text.find(bytes);
        const bool wanted=token==std::wstring(L"#독서") || token==std::wstring(L"#여행/일본") ||
                          token==std::wstring(L"#Work_2-주간");
        if(offset==std::string::npos || (sci(edit,SCI_GETSTYLEAT,offset)==markdownTagStyle)!=wanted) {
            std::printf("Tag style mismatch at %zu (style=%lld, wanted=%d)\n",offset,sci(edit,SCI_GETSTYLEAT,offset),wanted);
            return 8;
        }
    }
    ShowWindow(h,SW_SHOWNOACTIVATE);
    SendMessageW(h,WM_COMMAND,ID_READ,0);
    int paints=0;
    SetWindowSubclass(preview,countPaint,94,reinterpret_cast<DWORD_PTR>(&paints));
    for(int i=0;i<4;++i) {
        paints=0;
        SendMessageW(h,WM_COMMAND,ID_THEME,0);
        if(!paints || !badgePixels(preview,dark)) return 9;
    }
    RemoveWindowSubclass(preview,countPaint,94);
    FINDTEXTEXW badge{{0,-1},const_cast<wchar_t*>(L"#독서"),{}};
    if(SendMessageW(preview,EM_FINDTEXTEXW,FR_DOWN,reinterpret_cast<LPARAM>(&badge))<0 ||
       !openPreviewTagAt(badge.chrgText.cpMin)) return 13;
    auto found=FindWindowExW(nullptr,nullptr,L"NativeNotesTagSearch",nullptr);
    if(!found || SendMessageW(GetDlgItem(found,3002),LB_GETCOUNT,0,0)!=2) return 14;
    DestroyWindow(found);
    SendMessageW(h,WM_COMMAND,ID_READ,0);
    for(bool isDark:{false,true}) {
        if(dark!=isDark) SendMessageW(h,WM_COMMAND,ID_THEME,0);
        auto input=utf8(L"본문 #여");
        sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(input.c_str()));
        sci(edit,SCI_GOTOPOS,input.size());
        refreshWikiCompletion(edit);
        if(!sci(edit,SCI_AUTOCACTIVE) ||
           static_cast<uint32_t>(sci(edit,SCI_GETELEMENTCOLOUR,SC_ELEMENT_LIST_BACK))!=
               ((isDark?RGB(37,37,38):RGB(255,255,255))|0xff000000u) ||
           static_cast<uint32_t>(sci(edit,SCI_GETELEMENTCOLOUR,SC_ELEMENT_LIST_SELECTED_BACK))!=
               ((isDark?RGB(43,79,112):RGB(0,103,192))|0xff000000u)) return 10;
        sci(edit,SCI_AUTOCCOMPLETE);
        if(editorContents(edit)!=utf8(L"본문 #여행")) return 11;
    }
    auto unsaved=utf8(L"본문 #새태그 #여행/일본");
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(unsaved.c_str()));
    showTagSearch(L"여행");
    auto panel=FindWindowExW(nullptr,nullptr,L"NativeNotesTagSearch",nullptr);
    if(!panel || SendMessageW(GetDlgItem(panel,3002),LB_GETCOUNT,0,0)!=2 ||
       !tagUsage(currentVaultTags(),true).count(L"새태그")) return 12;
    if(!tagDialogCentered(h,panel)) return 16;
    for(int i=0;i<4;++i) {
        SendMessageW(h,WM_COMMAND,ID_THEME,0);
        if(!tagDialogPixels(panel,dark) || !tagDialogCentered(h,panel)) return 17;
    }
    std::ofstream(second,std::ios::binary|std::ios::trunc)<<utf8(L"외부 수정 #갱신후\n");
    if(!awaitTagState([&]{return SendMessageW(GetDlgItem(panel,3002),LB_GETCOUNT,0,0)==1 &&
                               tagUsage(currentVaultTags(),true).count(L"갱신후")==1;})) return 15;
    DestroyWindow(panel);
    for(bool night:{false,true}) {
        if(dark!=night) SendMessageW(h,WM_COMMAND,ID_THEME,0);
        brokenDialog={h,false};
        auto timer=SetTimer(nullptr,0,10,checkBrokenDialog);
        if(!timer) return 18;
        openInternalPreviewLink(L"Missing fixture^block-id|Alias",L"",true);
        KillTimer(nullptr,timer);
        if(!brokenDialog.passed) {
            std::printf("Broken link dialog did not match the theme or owner bounds (dark=%d)\n",night);
            return 19;
        }
    }
    std::puts("Tag parser, index, editor, badge pixels, completion, and owned search dialog pixels passed");
    return 0;
}
