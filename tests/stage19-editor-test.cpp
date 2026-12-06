#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "MarkdownEditorLexer.h"
#include "PreviewNative.h"
#include "PreviewTheme.h"
#include "Stage19Frame.h"
#include "../resources/PreviewStrings.h"
#include <cstdio>

namespace fs=std::filesystem;
namespace {
struct Files {
    fs::path folder; HWND window{};
    ~Files() {
        if(IsWindow(window)) DestroyWindow(window);
        std::error_code ec; fs::remove_all(folder,ec);
    }
};
RECT editorRange(HWND edit,size_t start,size_t end) {
    auto line=sci(edit,SCI_LINEFROMPOSITION,start);
    const auto x=sci(edit,SCI_POINTXFROMPOSITION,0,start);
    const auto y=sci(edit,SCI_POINTYFROMPOSITION,0,start);
    return {static_cast<LONG>(x),static_cast<LONG>(y),
            static_cast<LONG>(sci(edit,SCI_POINTXFROMPOSITION,0,end)),
            static_cast<LONG>(y+sci(edit,SCI_TEXTHEIGHT,line))};
}
bool styled(HWND edit,size_t at,size_t n,int wanted) {
    if(at==std::string::npos) return false;
    for(size_t i=at;i<at+n;++i) if(sci(edit,SCI_GETSTYLEAT,i)!=wanted) return false;
    return true;
}
bool ordinaryBrackets(HWND edit,const std::string& source,const char* label) {
    auto at=source.find(label);
    if(at==std::string::npos) return false;
    for(size_t i=at;i<at+strlen(label);++i) {
        auto style=sci(edit,SCI_GETSTYLEAT,i);
        if(style==markdownLinkStyle || style==markdownCheckboxStyle || sci(edit,SCI_STYLEGETUNDERLINE,style)) {
            std::printf("ordinary bracket %s byte %zu style=%lld\n",label,i,static_cast<long long>(style));
            return false;
        }
    }
    return true;
}
bool checkBracketPixels(HWND edit,const std::string& source,const Stage19Frame& frame,size_t at,int style,bool underline) {
    if(at==std::string::npos) return false;
    const auto foreground=static_cast<COLORREF>(sci(edit,SCI_STYLEGETFORE,style));
    auto full=editorRange(edit,at,at+3);
    auto blank=editorRange(edit,at+1,at+2);
    ++blank.left; --blank.right; // ignore neighbouring glyph antialiasing
    const auto glyphs=frame.ink(full,foreground,12);
    const auto line=frame.ink(blank,foreground,18);
    if(!frame.printed || glyphs<2 || blank.right<=blank.left || (underline?line==0:line!=0)) {
        std::printf("bracket pixels at %zu style=%d ink=%zu gap=%zu expected underline=%d\n",at,style,glyphs,line,underline);
        return false;
    }
    return true;
}
CHARRANGE findLabel(HWND view,const std::wstring& label) {
    FINDTEXTEXW query{{0,-1},const_cast<wchar_t*>(label.c_str()),{-1,-1}};
    SendMessageW(view,EM_FINDTEXTEXW,FR_DOWN,reinterpret_cast<LPARAM>(&query));
    return query.chrgText;
}
POINTL point(HWND view,LONG cp) {
    POINTL p{}; SendMessageW(view,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&p),cp); return p;
}
bool calloutHeader(HWND view,const Stage19Frame& frame,UINT labelId,const wchar_t* body,Tone role,const wchar_t* title=nullptr) {
    const auto label=wikiUiText(labelId);
    const auto header=findLabel(view,label),next=findLabel(view,title?title:body),bodyRange=findLabel(view,body);
    if(header.cpMin<0 || next.cpMin<=header.cpMax || bodyRange.cpMin<0) return false;
    auto a=point(view,header.cpMin),b=point(view,header.cpMax),c=point(view,next.cpMin);
    if(b.x<=a.x || c.y<=a.y || point(view,bodyRange.cpMin).y<=a.y) {
        std::printf("callout header positions %ld,%ld to %ld,%ld next=%ld,%ld\n",a.x,a.y,b.x,b.y,c.x,c.y);
        return false;
    }
    CHARFORMAT2W format{}; format.cbSize=sizeof(format);
    SendMessageW(view,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&header));
    SendMessageW(view,EM_GETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&format));
    CHARRANGE caret{}; SendMessageW(view,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&caret));
    RECT area{a.x,a.y,b.x,c.y};
    const auto expected=activePaletteTone(role);
    if(!(format.dwEffects&CFE_BOLD) || format.crTextColor!=expected || frame.ink(area,expected,14)<3) {
        std::printf("callout ink label=%u bold=%d actual=%lx expected=%lx pixels=%zu\n",
                    labelId,(format.dwEffects&CFE_BOLD)!=0,format.crTextColor,expected,frame.ink(area,expected,14));
        return false;
    }
    return true;
}
}
int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    lexillaLibrary=LoadLibraryW(L"lexilla.dll");
    if(!lexillaLibrary || !(createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexillaLibrary,"CreateLexer")))) return 1;
    INITCOMMONCONTROLSEX cc{sizeof(cc),ICC_WIN95_CLASSES}; InitCommonControlsEx(&cc);
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE);
    auto folder=fs::temp_directory_path()/(L"NativeNotes-stage19-editor-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    if(!fs::create_directory(folder)) return 2;
    Files files{folder}; sessionPath=folder/L"session.bin"; rootFolder=folder.wstring();
    const auto note=folder/L"Fixture.md";
    const std::string source="Plain [ ] text and [x] and [!note]\n"
        "- [ ] open task\n- [X] checked\n    - [ ] nested task\n- [q] other check\n- [ ]\n"
        "- plain [ ] bracket\nPrefix - [ ] not a task\n"
        "`- [ ]` inline code\n```python\n- [ ] # fenced\n```\n"
        "\n    - [ ] indented code\n\n[[Target|Normal link]] [ ](Target.md)\n"+std::string(500,'W')+"\n";
    {std::ofstream out(note,std::ios::binary); out<<source;}
    {std::ofstream out(folder/L"Target.md"); out<<"target";}
    auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{}; wc.hInstance=instance;
    wc.lpszClassName=L"NativeNotesToolbar"; wc.lpfnWndProc=toolbarProc; RegisterClassW(&wc);
    wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    auto h=files.window=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,wc.lpszClassName,L"Stage19 editor regression",
        WS_OVERLAPPEDWINDOW,-16000,-16000,1100,850,nullptr,nullptr,instance,nullptr);
    if(!h || !loadFile(note.wstring())) return 2;
    ShowWindow(h,SW_SHOWNOACTIVATE);
    const auto edit=documents[active].edit;
    const std::string callouts="> [!note] Custom title [[Target|title link]]\n> Note body\n\n"
        "> [!tip]\n> Tip body\n\n> [!warning]\n> Warning body\n\n"
        "> [!important]\n> Important body\n\n> [!caution]\n> Caution body\n";
    int count=0;
    for(int preset=0;preset<themePresetCount;++preset) for(bool night:{false,true}) {
        std::printf("stage19 editor preset=%d dark=%d\n",preset,night);
        if(readMode) SendMessageW(h,WM_COMMAND,ID_READ,0);
        applyThemeSelection(h,static_cast<ThemePreset>(preset),night);
        sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(source.c_str()));
        sci(edit,SCI_SETSELECTION,0,0);
        sci(edit,SCI_COLOURISE,0,-1);
        if(editorWrap) SendMessageW(h,WM_COMMAND,ID_VIEW_WRAP,0);
        sci(edit,SCI_SETTECHNOLOGY,SC_TECHNOLOGY_DIRECTWRITEDC);
        const auto bare=source.find("[ ]"),task=source.find("- [ ]")+2,real=source.find("[ ](Target.md)");
        if(!ordinaryBrackets(edit,source,"[ ] text") || !ordinaryBrackets(edit,source,"[x]") ||
           !ordinaryBrackets(edit,source,"[!note]") || !ordinaryBrackets(edit,source,"plain [ ]") ||
           !ordinaryBrackets(edit,source,"Prefix - [ ]") || !ordinaryBrackets(edit,source,"`- [ ]`") ||
           !ordinaryBrackets(edit,source,"[ ] # fenced") || !ordinaryBrackets(edit,source,"    - [ ] indented code")) return 3;
        for(const auto* label:{"- [ ] open task","- [X] checked","- [q] other check","- [ ]\n"})
            if(!styled(edit,source.find(label)+2,3,markdownCheckboxStyle) ||
               sci(edit,SCI_GETSTYLEAT,source.find(label))==markdownCheckboxStyle) return 4;
        if(!styled(edit,source.find("- [ ] nested task")+2,3,markdownCheckboxStyle)) return 4;
        if(sci(edit,SCI_STYLEGETUNDERLINE,markdownCheckboxStyle) || !sci(edit,SCI_STYLEGETUNDERLINE,markdownLinkStyle) ||
           !styled(edit,real,strlen("[ ](Target.md)"),markdownLinkStyle)) return 5;
        sci(edit,SCI_SETFIRSTVISIBLELINE,0); sci(edit,SCI_SETXOFFSET,0);
        Stage19Frame frame(edit);
        if(!checkBracketPixels(edit,source,frame,bare,static_cast<int>(sci(edit,SCI_GETSTYLEAT,bare)),false) ||
           !checkBracketPixels(edit,source,frame,task,markdownCheckboxStyle,false) ||
           !checkBracketPixels(edit,source,frame,real,markdownLinkStyle,true)) return 6;
        // Force real horizontal overflow, then turn wrapping on. The
        // Scintilla bar and old nonclient edge must both be gone.
        sci(edit,SCI_SETSCROLLWIDTH,5000);
        if(!sci(edit,SCI_GETHSCROLLBAR) || !(GetWindowLongPtrW(edit,GWL_STYLE)&WS_HSCROLL)) return 7;
        SendMessageW(h,WM_COMMAND,ID_VIEW_WRAP,0);
        sci(edit,SCI_SETTECHNOLOGY,SC_TECHNOLOGY_DIRECTWRITEDC);
        if(!editorWrap || sci(edit,SCI_GETHSCROLLBAR) || (GetWindowLongPtrW(edit,GWL_STYLE)&WS_HSCROLL) ||
           sci(edit,SCI_GETXOFFSET)) return 8;
        // Shorten the fixture so the bottom is blank and any band or old
        // scrollbar ink is detectable independently of text wrapping.
        sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("short\n"));
        Stage19Frame bottom(edit);
        const auto expected=activePaletteTone(Tone::Body);
        RECT band{100,bottom.height-8,bottom.width-16,bottom.height};
        if(!bottom.printed || bottom.ink(band,expected)!=static_cast<size_t>((band.right-band.left)*(band.bottom-band.top))) {
            std::printf("horizontal trace: last band %ldx%ld ink=%zu expected=%lx\n",band.right-band.left,band.bottom-band.top,bottom.ink(band,expected),expected);
            return 9;
        }
        sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(callouts.c_str()));
        SendMessageW(h,WM_COMMAND,ID_READ,0);
        if(!readMode || !previewWarning().empty()) return 10;
        CHARRANGE caret{}; SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&caret));
        POINT scroll{}; SendMessageW(preview,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
        Stage19Frame reading(h,preview);
        if(!reading.printed ||
           !calloutHeader(preview,reading,IDS_CALLOUT_NOTE,L"Note body",Tone::NoteInk,L"Custom title") ||
           !calloutHeader(preview,reading,IDS_CALLOUT_TIP,L"Tip body",Tone::TipInk) ||
           !calloutHeader(preview,reading,IDS_CALLOUT_WARNING,L"Warning body",Tone::WarningInk) ||
           !calloutHeader(preview,reading,IDS_CALLOUT_IMPORTANT,L"Important body",Tone::NoteInk) ||
           !calloutHeader(preview,reading,IDS_CALLOUT_CAUTION,L"Caution body",Tone::WarningInk)) return 11;
        const auto link=findLabel(preview,L"title link");
        if(std::none_of(previewActions.begin(),previewActions.end(),[&](const auto& action){
            return action.wiki && action.range.cpMin==link.cpMin && action.range.cpMax==link.cpMax;
        })) return 12;
        ++count;
    }
    std::printf("PrintWindow: %d themes, plain/task bracket ink without underlines, real link underline, clean bottom edge and separate callout title ink.\n",count);
    return count==12?0:13;
}
