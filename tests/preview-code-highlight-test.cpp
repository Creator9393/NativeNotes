#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "CodeHighlight.h"
#include "PreviewCodeBlocks.h"
#include "PreviewCodeAppearance.h"
#include "ThemePalette.h"
#include "PreviewImages.h"
#include "PreviewRecovery.h"
#include "../resources/PreviewStrings.h"
#include <richole.h>
#include <tom.h>
#include <wrl/client.h>
#include <chrono>
#include <cmath>
#include <cstdio>

namespace {
using T=CodeToken;
using Clock=std::chrono::steady_clock;
struct Expect { const wchar_t* text; T role; };
bool hasRole(const HighlightedCode& result,const Expect& expected) {
    auto begin=result.code.find(expected.text);
    if(begin==std::wstring::npos) return false;
    auto end=begin+wcslen(expected.text);
    for(const auto& run:result.runs) if(run.first<=begin && run.end>=end) {
        if(run.token==expected.role) return true;
        std::printf("token mismatch '%ls': role=%d expected=%d\n",expected.text,static_cast<int>(run.token),static_cast<int>(expected.role));
        return false;
    }
    std::printf("token split '%ls'\n",expected.text); return false;
}
bool lex(const wchar_t* language,const wchar_t* source,std::initializer_list<Expect> expected) {
    auto info=codeFenceLanguage(language);
    if(info.syntax==SyntaxLanguage::Plain || info.label.empty()) { std::printf("unknown: %ls\n",language); return false; }
    auto result=highlightCode(info.syntax,source);
    for(auto value:expected) if(!hasRole(*result,value)) { std::printf("language: %ls\n",language); return false; }
    size_t at=0;
    for(const auto& run:result->runs) { if(run.first!=at || run.end<=run.first) return false; at=run.end; }
    return at==result->code.size();
}
bool languages() {
    if(!lex(L"PYTHON extra-info",L"def greet():\n    # return 9\n    return '안녕 😀' + str(42)\n",
       {{L"def",T::Keyword},{L"greet",T::Function},{L"# return 9",T::Comment},{L"'안녕 😀'",T::String},{L"str",T::Function},{L"42",T::Number}})) return false;
    if(!lex(L"javascript",L"function greet() { return `hello`; } // comment\nconst n = 42;\n",
       {{L"function",T::Keyword},{L"greet",T::Function},{L"`hello`",T::String},{L"// comment",T::Comment},{L"42",T::Number}})) return false;
    if(!lex(L"ts",L"interface Thing {}\nfunction count(): number { return 5; }\n",
       {{L"interface",T::Keyword},{L"count",T::Function},{L"5",T::Number}})) return false;
    if(!lex(L"c",L"int sum(int x) { /* note */ return x+42; }\n",
       {{L"int",T::Keyword},{L"sum",T::Function},{L"/* note */",T::Comment},{L"42",T::Number}})) return false;
    if(!lex(L"c++",L"auto greet() { return \"hello\"; }\n",
       {{L"auto",T::Keyword},{L"greet",T::Function},{L"\"hello\"",T::String}})) return false;
    if(!lex(L"csharp",L"public string Greet() { return \"hello\"; }\n",
       {{L"public",T::Keyword},{L"Greet",T::Function},{L"\"hello\"",T::String}})) return false;
    if(!lex(L"java",L"public int count() { return 12; } // note\n",
       {{L"public",T::Keyword},{L"count",T::Function},{L"12",T::Number},{L"// note",T::Comment}})) return false;
    if(!lex(L"rust",L"fn greet() { let n = 42; println!(\"hello\"); } // note\n",
       {{L"fn",T::Keyword},{L"greet",T::Function},{L"42",T::Number},{L"println",T::Function},{L"\"hello\"",T::String},{L"// note",T::Comment}})) return false;
    if(!lex(L"json",L"{\"name\": \"Ada\", \"count\": 42, \"ok\": true}\n",
       {{L"\"name\"",T::Property},{L"\"Ada\"",T::String},{L"42",T::Number},{L"true",T::Keyword}})) return false;
    if(!lex(L"yaml",L"name: \"Ada\"\ncount: 42\nok: true\n# note\n",
       {{L"name",T::Property},{L"\"Ada\"",T::String},{L"42",T::Number},{L"true",T::Keyword},{L"# note",T::Comment}})) return false;
    if(!lex(L"html",L"<div class=\"main\">Hello</div><!-- note -->\n",
       {{L"div",T::Keyword},{L"class",T::Property},{L"\"main\"",T::String},{L"<!-- note -->",T::Comment}})) return false;
    if(!lex(L"css",L"div { margin: 12px; font-family: \"Consolas\"; } /* note */\n",
       {{L"div",T::Keyword},{L"margin",T::Property},{L"12",T::Number},{L"\"Consolas\"",T::String},{L"/* note */",T::Comment}})) return false;
    if(!lex(L"sql",L"SELECT COUNT(*) FROM notes WHERE title='Ada' AND id=42; -- note\n",
       {{L"SELECT",T::Keyword},{L"COUNT",T::Function},{L"'Ada'",T::String},{L"42",T::Number},{L"-- note",T::Comment}})) return false;
    if(!lex(L"powershell",L"function greet { Write-Host \"hello\"; $n = 42 } # note\n",
       {{L"function",T::Keyword},{L"greet",T::Function},{L"Write-Host",T::Function},{L"\"hello\"",T::String},{L"42",T::Number},{L"# note",T::Comment}})) return false;
    if(!lex(L"bat",L"@echo off\nrem note\nset name=\"Ada\"\nset n=42\n",
       {{L"echo",T::Keyword},{L"rem note",T::Comment},{L"\"Ada\"",T::String},{L"42",T::Number}})) return false;
    if(!lex(L"bash",L"function greet() { echo \"hello\"; }\n# note\nn=42\n",
       {{L"function",T::Keyword},{L"greet",T::Function},{L"\"hello\"",T::String},{L"# note",T::Comment},{L"42",T::Number}})) return false;
    if(!lex(L"markdown",L"# Heading\n\n**bold**\n`literal`\n",
       {{L"# Heading",T::Keyword},{L"**bold**",T::Keyword},{L"`literal`",T::String}})) return false;
    for(const auto name:{L"",L"not-a-language",L"text"}) {
        auto info=codeFenceLanguage(name); auto plain=highlightCode(info.syntax,L"def greet(42): # text");
        if(info.syntax!=SyntaxLanguage::Plain || plain->runs.size()!=1 || plain->runs.front().token!=T::Text) return false;
    }
    return true;
}

double luminance(COLORREF c) {
    auto component=[](BYTE ch) { const auto v=ch/255.0; return v<=0.04045?v/12.92:std::pow((v+0.055)/1.055,2.4); };
    return .2126*component(GetRValue(c))+.7152*component(GetGValue(c))+.0722*component(GetBValue(c));
}
double contrast(COLORREF a,COLORREF b) {
    const auto x=luminance(a),y=luminance(b); return (std::max)(x+.05,y+.05)/(std::min)(x+.05,y+.05);
}
struct MemoryPaint {
    HDC dc=CreateCompatibleDC(nullptr); HBITMAP bitmap{}; HGDIOBJ previous{};
    explicit MemoryPaint(HWND view) {
        RECT area{}; GetClientRect(view,&area);
        auto render=GetDC(view); bitmap=CreateCompatibleBitmap(render,area.right,area.bottom); ReleaseDC(view,render);
        previous=SelectObject(dc,bitmap);
        SendMessageW(view,WM_PRINTCLIENT,reinterpret_cast<WPARAM>(dc),PRF_CLIENT|PRF_ERASEBKGND);
    }
    ~MemoryPaint(){SelectObject(dc,previous); DeleteObject(bitmap); DeleteDC(dc);}
    bool contains(RECT area,COLORREF color) const {
        for(LONG y=area.top;y<area.bottom;++y) for(LONG x=area.left;x<area.right;++x) {
            auto pixel=GetPixel(dc,x,y);
            if(pixel!=CLR_INVALID && abs(GetRValue(pixel)-GetRValue(color))<=5 &&
               abs(GetGValue(pixel)-GetGValue(color))<=5 && abs(GetBValue(pixel)-GetBValue(color))<=5) return true;
        }
        return false;
    }
    int neutralBright(RECT area) const {
        int count=0;
        for(LONG y=area.top;y<area.bottom;++y) for(LONG x=area.left;x<area.right;++x) {
            auto pixel=GetPixel(dc,x,y);
            if(pixel==CLR_INVALID) continue;
            int high=(std::max)({GetRValue(pixel),GetGValue(pixel),GetBValue(pixel)});
            int low=(std::min)({GetRValue(pixel),GetGValue(pixel),GetBValue(pixel)});
            if(low>=210 && high-low<=9) ++count;
        }
        return count;
    }
    bool differs(const MemoryPaint& other,RECT area) const {
        for(LONG y=area.top;y<area.bottom;++y) for(LONG x=area.left;x<area.right;++x)
            if(GetPixel(dc,x,y)!=GetPixel(other.dc,x,y)) return true;
        return false;
    }
};
POINTL position(HWND view,LONG cp) {
    POINTL p{}; SendMessageW(view,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&p),cp); return p;
}
CHARFORMAT2W format(HWND view,CHARRANGE range) {
    CHARFORMAT2W value{}; value.cbSize=sizeof(value);
    CHARRANGE saved{}; SendMessageW(view,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&saved));
    SendMessageW(view,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&range));
    SendMessageW(view,EM_GETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&value));
    SendMessageW(view,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&saved)); return value;
}
void render(HWND edit,const std::wstring& markdown) {
    auto bytes=utf8(markdown); sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(bytes.c_str())); updatePreview();
}
std::wstring copied;
bool receiveCode(HWND,const std::wstring& code) { copied=code; return true; }
void diagnoseBlocks(HWND reader) {
    auto raw=nativePreviewRawText(reader);
    std::printf("raw len=%zu: ",raw.size());
    for(auto c:raw.substr(0,180)) std::printf("%04x ",static_cast<unsigned>(c));
    std::puts("");
    std::wstring label=L"\u00a0";
    auto at=raw.find(label);
    CHARRANGE match{static_cast<LONG>(at),static_cast<LONG>(at+1)};
    using Microsoft::WRL::ComPtr;
    ComPtr<IRichEditOle> ole; ComPtr<ITextDocument> doc; ComPtr<ITextRange> range; ComPtr<ITextFont> font;
    SendMessageW(reader,EM_GETOLEINTERFACE,0,reinterpret_cast<LPARAM>(ole.GetAddressOf()));
    if(!ole || FAILED(ole.As(&doc)) || FAILED(doc->Range(match.cpMin,match.cpMax,range.GetAddressOf()))) return;
    LONG protectedRun=0,start=-1,end=-1,body=-1,bodyEnd=-1;
    range->GetFont(font.GetAddressOf()); font->GetProtected(&protectedRun);
    auto h1=range->StartOf(tomParagraph,tomMove,nullptr); range->GetStart(&start);
    auto h2=range->EndOf(tomParagraph,tomMove,nullptr); range->GetEnd(&end);
    auto h3=range->SetRange(match.cpMax+1,match.cpMax+1); range->GetStart(&body);
    auto h4=range->EndOf(tomParagraph,tomMove,nullptr); range->GetEnd(&bodyEnd);
    std::printf("labelSize=%zu match=%ld-%ld protected=%ld start=%ld (%lx) header end=%ld (%lx) body=%ld (%lx) body end=%ld (%lx)\n",
        label.size(),match.cpMin,match.cpMax,protectedRun,start,h1,end,h2,body,h3,bodyEnd,h4);
}
}

int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    lexillaLibrary=LoadLibraryW(L"lexilla.dll");
    if(!lexillaLibrary || !(createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexillaLibrary,"CreateLexer")))) return 1;
    if(!languages()) return 2;
    clearCodeHighlightCache();
    auto instance=GetModuleHandleW(nullptr);
    HWND edit=CreateWindowExW(0,L"Scintilla",L"",WS_POPUP,0,0,760,520,nullptr,nullptr,instance,nullptr);
    preview=CreateWindowExW(0,L"RICHEDIT50W",L"",WS_POPUP|WS_VSCROLL|ES_MULTILINE|ES_READONLY,0,0,760,520,nullptr,nullptr,instance,nullptr);
    if(!edit || !preview) return 3;
    SetWindowSubclass(preview,previewProc,1,0);
    sci(edit,SCI_SETCODEPAGE,SC_CP_UTF8);
    documents.push_back({edit,L"",false,false}); active=0; readMode=true; documents[0].readMode=true;
    const std::wstring source=L"def greet():\n    # comment\n    return \"hello\" + str(42)\n\tmessage = \"안녕 😀\"\n    복사\n    [[plain]]\n";
    const auto markdown=L"```python meta\n"+source+L"```\n\n[[plain]]\n```mystery\ndef uncolored(42)\n```\n";
    double minimum=21.0;
    size_t lexed=0;
    int paintFailures=0;
    for(int preset=0;preset<themePresetCount;++preset) for(bool night:{false,true}) {
        themePreset=static_cast<ThemePreset>(preset); dark=night;
        render(edit,markdown);
        const auto& blocks=readerCodeBlocks(preview);
        if(blocks.size()!=2 || blocks[0].language!=L"Python" || blocks[1].language!=L"mystery" || blocks[0].code->code!=source || !previewWarning().empty()) {
            std::printf("blocks=%zu warning=%ls preset=%d dark=%d\n",blocks.size(),previewWarning().c_str(),preset,night); diagnoseBlocks(preview); return 4;
        }
        const auto literal=findPreviewText(preview,L"[[plain]]",blocks[0].body.cpMin);
        const auto linked=findPreviewText(preview,L"plain",literal.cpMax);
        if(previewActions.size()!=1 || literal.cpMin<blocks[0].body.cpMin || literal.cpMax>blocks[0].body.cpMax ||
           linked.cpMin<blocks[0].range.cpMax || previewActions[0].range.cpMin!=linked.cpMin) return 5;
        auto raw=nativePreviewRawText(preview).substr(blocks[0].body.cpMin,blocks[0].body.cpMax-blocks[0].body.cpMin);
        std::replace(raw.begin(),raw.end(),L'\v',L'\n');
        std::replace(raw.begin(),raw.end(),L'\r',L'\n');
        if(raw!=source) { std::printf("native code body length %zu expected %zu\n",raw.size(),source.size()); return 21; }
        // There must be no copy-label text in any reserved header, even
        // when the actual code itself contains the localized word.
        auto native=nativePreviewRawText(preview);
        for(const auto& block:blocks) if(native.substr(block.header.cpMin,block.header.cpMax-block.header.cpMin)!=L"\u00a0") return 25;
        for(int i=0;i<static_cast<int>(T::Count);++i) {
            const auto ratio=contrast(previewCodeInk(static_cast<T>(i)),previewCodeBackground());
            minimum=(std::min)(minimum,ratio);
            if(ratio<4.5) { std::printf("code contrast %d/%d/%d: %.2f\n",preset,night,i,ratio); return 6; }
        }
        if(contrast(previewCodeInk(T::Text),activePaletteTone(Tone::Selection))<4.5) return 6;
        auto clearSelection=CHARRANGE{0,0}; SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&clearSelection));
        POINT scroll{}; SendMessageW(preview,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
        MemoryPaint frame(preview);
        for(auto expected:{Expect{L"def",T::Keyword},Expect{L"greet",T::Function},Expect{L"# comment",T::Comment},Expect{L"\"hello\"",T::String},Expect{L"42",T::Number}}) {
            auto range=findPreviewText(preview,expected.text,blocks[0].header.cpMax);
            auto a=position(preview,range.cpMin),b=position(preview,range.cpMax);
            auto style=format(preview,range);
            RECT glyph{a.x,a.y,b.x,a.y+20};
            if(range.cpMin<0 || style.crTextColor!=previewCodeInk(expected.role) || a.y!=b.y ||
               !frame.contains(glyph,previewCodeInk(expected.role)) || (night && frame.neutralBright(glyph)>2)) {
                std::printf("render %ls / %d dark=%d fg=%06lx expected=%06lx cp=%ld pos=%ld,%ld-%ld,%ld\n",
                    expected.text,preset,night,style.crTextColor,previewCodeInk(expected.role),range.cpMin,a.x,a.y,b.x,b.y);
                ++paintFailures;
            }
        }
        auto unknown=findPreviewText(preview,L"def uncolored",blocks[1].header.cpMax);
        if(unknown.cpMin<0 || format(preview,unknown).crTextColor!=previewCodeInk(T::Text)) return 8;
        auto button=previewCodeCopyButton(preview,blocks[0]);
        if(IsRectEmpty(&button) || button.right<650 || !frame.contains({button.left+1,button.top+1,button.right-1,button.bottom-1},activePaletteTone(Tone::Selection))) return 9;
        if(!frame.contains({button.left-90,button.top,button.left-5,button.bottom},previewCodeInk(T::Text))) return 19;
        const auto codeLine=position(preview,blocks[0].body.cpMin);
        if(!frame.contains({650,codeLine.y+2,680,codeLine.y+12},previewCodeBackground())) return 18;
        POINT hit{(button.left+button.right)/2,(button.top+button.bottom)/2};
        if(!previewCodeCopyHit(preview,hit) || !copyPreviewCodeAt(preview,hit,receiveCode) || copied!=source ||
           blocks[0].copiedUntil<=GetTickCount64()) return 10;
        if(preset==0 && !night) {
            MemoryPaint copiedFrame(preview);
            if(!frame.differs(copiedFrame,button)) return 22;
            auto second=previewCodeCopyButton(preview,blocks[1]);
            if(IsRectEmpty(&second) || !copyPreviewCodeAt(preview,{(second.left+second.right)/2,(second.top+second.bottom)/2},receiveCode) ||
               copied!=L"def uncolored(42)\n") return 23;
        }
        if(preset==0 && !night) lexed=codeHighlightCacheStats().lexed;
        else if(codeHighlightCacheStats().lexed!=lexed) return 11;
    }
    Sleep(1550); previewCodeTimer(preview);
    for(const auto& block:readerCodeBlocks(preview)) if(block.copiedUntil) return 12;
    // Find/clear in an isolated hidden test window; the code background must
    // be restored, not replaced by the normal document background.
    mainWindow=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,100,60,nullptr,nullptr,instance,nullptr);
    findBox=CreateWindowExW(0,L"EDIT",L"greet",WS_CHILD,0,0,80,20,mainWindow,nullptr,instance,nullptr);
    if(!mainWindow || !findBox || !findNext(false,true)) return 24;
    auto greet=findPreviewText(preview,L"greet",0);
    SetWindowTextW(findBox,L""); findNext(false,true);
    if(format(preview,greet).crBackColor!=previewCodeBackground()) return 24;
    render(edit,L"보통 글자 `inline literal` 뒤 문장\n");
    auto inlineCode=findPreviewText(preview,L"inline literal",0);
    if(readerInlineCodes(preview).size()!=1 || inlineCode.cpMin<0 || format(preview,inlineCode).crBackColor!=previewInlineCodeBackground()) return 26;
    SetWindowTextW(findBox,L"inline"); if(!findNext(false,true)) return 26;
    SetWindowTextW(findBox,L""); findNext(false,true);
    if(format(preview,inlineCode).crBackColor!=previewInlineCodeBackground()) return 26;
    DestroyWindow(mainWindow); mainWindow=findBox=nullptr;

    auto longLine=L"```python\nstart_value = \""+std::wstring(420,L'x')+L"\" + end_value\n```\n";
    editorWrap=true; render(edit,longLine);
    auto first=findPreviewText(preview,L"start_value",0),last=findPreviewText(preview,L"end_value",0);
    if(first.cpMin<0 || last.cpMin<0 || position(preview,last.cpMin).y<=position(preview,first.cpMin).y) return 13;
    editorWrap=false; render(edit,longLine);
    first=findPreviewText(preview,L"start_value",0); last=findPreviewText(preview,L"end_value",0);
    auto firstPosition=position(preview,first.cpMin),lastPosition=position(preview,last.cpMin);
    if(first.cpMin<0 || last.cpMin<0 || lastPosition.y!=firstPosition.y || lastPosition.x<=760) {
        std::printf("nowrap positions start=%ld,%ld end=%ld,%ld width=%d\n",firstPosition.x,firstPosition.y,lastPosition.x,lastPosition.y,
            readerCodeBlocks(preview).empty()?0:readerCodeBlocks(preview)[0].widthTwips); return 14;
    }
    SendMessageW(preview,WM_HSCROLL,SB_LINERIGHT,0);
    POINT scrolled{}; SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scrolled));
    if(scrolled.x<=0 || position(preview,last.cpMin).x>=lastPosition.x) { std::printf("horizontal scroll x=%ld\n",scrolled.x); return 15; }
    editorWrap=true;
    clearCodeHighlightCache();
    std::wstring big=L"# Code performance\n";
    for(int block=0;block<30;++block) {
        big+=L"```python\n# block "+std::to_wstring(block)+L"\n";
        for(int line=0;line<70;++line) big+=L"    return calculate(42, \"text\") # note\n";
        big+=L"```\n";
    }
    const auto cold=Clock::now(); render(edit,big); const auto warm=Clock::now();
    const auto before=codeHighlightCacheStats(); updatePreview(); const auto after=Clock::now();
    const auto reused=codeHighlightCacheStats();
    if(readerCodeBlocks(preview).size()!=30 || !previewWarning().empty() || before.lexed!=30 || reused.lexed!=before.lexed || reused.hits<30 || reused.bytes>codeCacheBudget) return 16;
    auto coldMs=std::chrono::duration_cast<std::chrono::milliseconds>(warm-cold).count();
    auto warmMs=std::chrono::duration_cast<std::chrono::milliseconds>(after-warm).count();
    if(coldMs>12000 || warmMs>12000) return 17;
    std::wstring single=L"```python\n";
    for(int line=0;line<5000;++line) single+=L"value = calculate(42, \"text\") # note\n";
    single+=L"ending_value = 123\n```\n";
    auto singleStart=Clock::now(); render(edit,single); auto singleEnd=Clock::now();
    auto singleMs=std::chrono::duration_cast<std::chrono::milliseconds>(singleEnd-singleStart).count();
    const auto ending=findPreviewText(preview,L"ending_value",0);
    if(readerCodeBlocks(preview).size()!=1 || ending.cpMin<0 || ending.cpMax>readerCodeBlocks(preview)[0].body.cpMax ||
       !previewWarning().empty() || singleMs>12000) return 25;
    auto singleStats=codeHighlightCacheStats(); updatePreview();
    if(codeHighlightCacheStats().lexed!=singleStats.lexed || codeHighlightCacheStats().hits!=singleStats.hits+1) return 26;
    for(int i=0;i<430;++i) highlightCode(SyntaxLanguage::Python,L"value = "+std::to_wstring(i)+L"\n");
    if(codeHighlightCacheStats().entries>384 || codeHighlightCacheStats().bytes>codeCacheBudget) return 27;
    std::printf("All fence languages, native text and copy action; 12 themes min contrast %.2f:1; 30 blocks/2100 lines cold=%lld ms warm=%lld ms, cached=%zu, bytes=%zu\n",
        minimum,static_cast<long long>(coldMs),static_cast<long long>(warmMs),reused.hits,reused.bytes);
    std::printf("Single code block/5001 lines: %lld ms; cache eviction passed\n",static_cast<long long>(singleMs));
    DestroyWindow(preview); DestroyWindow(edit); documents.clear(); active=-1; clearCodeHighlightCache();
    return paintFailures?7:0;
}
