#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "MarkdownEditorLexer.h"
#include "MarkdownTags.h"
#include "ThemePalette.h"
#include <chrono>
#include <cstdio>

namespace {
using T=CodeToken;
using Clock=std::chrono::steady_clock;
HWND editor() {
    auto h=CreateWindowExW(WS_EX_NOACTIVATE,L"Scintilla",L"",WS_POPUP,-16000,-16000,800,600,
                           nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(h) {
        sci(h,SCI_SETCODEPAGE,SC_CP_UTF8);
        configureDocumentLexer(h,L"fixture.md");
    }
    return h;
}
void setText(HWND h,const std::string& text) {
    sci(h,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(text.c_str()));
    sci(h,SCI_COLOURISE,0,-1);
}
bool styled(HWND h,size_t first,size_t length,int style) {
    for(size_t i=first;i<first+length;++i) if(sci(h,SCI_GETSTYLEAT,i)!=style) {
        std::printf("byte %zu style=%lld expected=%d\n",i,static_cast<long long>(sci(h,SCI_GETSTYLEAT,i)),style);
        return false;
    }
    return true;
}
bool matchesCode(HWND h,size_t first,const std::wstring& info,const std::string& body) {
    auto code=highlightCode(codeFenceLanguage(info).syntax,wideUtf8(body));
    if(code->byteRuns.empty() || code->byteRuns.front().first!=0 || code->byteRuns.back().end!=body.size()) return false;
    for(const auto& run:code->byteRuns)
        if(!styled(h,first+run.first,run.end-run.first,markdownCodeStyle(run.token))) return false;
    return true;
}
void replace(HWND h,std::string& source,size_t first,size_t count,const std::string& with) {
    sci(h,SCI_SETTARGETSTART,first); sci(h,SCI_SETTARGETEND,first+count);
    sci(h,SCI_REPLACETARGET,with.size(),reinterpret_cast<LPARAM>(with.data()));
    source.replace(first,count,with);
    auto end=(std::min)(source.size(),first+(std::max)(size_t(1),with.size()));
    sci(h,SCI_COLOURISE,first,end);
}
bool sameAsFresh(HWND h,HWND fresh,const std::string& text) {
    setText(fresh,text);
    for(size_t i=0;i<text.size();++i) if(sci(h,SCI_GETSTYLEAT,i)!=sci(fresh,SCI_GETSTYLEAT,i)) {
        std::printf("incremental mismatch byte=%zu '%c' got=%lld fresh=%lld\n",i,text[i],
                    static_cast<long long>(sci(h,SCI_GETSTYLEAT,i)),static_cast<long long>(sci(fresh,SCI_GETSTYLEAT,i)));
        return false;
    }
    return true;
}
}

int main() {
    if(!LoadLibraryW(L"Scintilla.dll")) return 1;
    lexillaLibrary=LoadLibraryW(L"lexilla.dll");
    if(!lexillaLibrary || !(createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexillaLibrary,"CreateLexer")))) return 1;
    auto edit=editor(),fresh=editor(); if(!edit || !fresh) return 2;
    documents.push_back({edit,L"fixture.md"}); active=0;
    struct Case { const wchar_t* lang; const wchar_t* body; };
    const Case cases[]={
        {L"python",L"def greet():\n    \"\"\"한글 😀\n# still string\"\"\"\n    return 42 # comment\n"},
        {L"javascript",L"const name = 'Ada';\nconsole.log(`hello ${name}`);\n"},
        {L"typescript",L"interface User { name: string }\nconst n: number = 42;\n"},
        {L"c",L"int f(void) { return 42; }\n/* comment */\n"},
        {L"cpp",L"#include <iostream>\nint main() { std::cout << \"hello\"; }\n"},
        {L"csharp",L"class Demo { string Name = \"Ada\"; int N = 42; }\n"},
        {L"java",L"public class Demo { String name = \"Ada\"; }\n"},
        {L"rust",L"fn greet() { println!(\"hello\"); } // note\n"},
        {L"json",L"{\"name\": \"Ada\", \"number\": 42, \"bool\":true}\n"},
        {L"yaml",L"name: \"Ada\"\nnumber: 42 # note\n"},
        {L"html",L"<div class=\"note\">Hello</div>\n"},
        {L"css",L".note { color: red; width: 42px; }\n"},
        {L"sql",L"SELECT COUNT(*) FROM notes WHERE name='Ada'; -- note\n"},
        {L"powershell",L"function greet { Write-Host \"hello\"; $n = 42 } # note\n"},
        {L"batch",L"@echo off\nrem note\nset n=42\n"},
        {L"bash",L"function greet() { echo \"hello\"; }\n# note\n"},
        {L"markdown",L"# heading\n**bold** [[literal]] `code`\n"},
        {L"unrecognized",L"def plain(42): #tag\n[[literal]]\n"},
        {L"",L"def plain(42): #tag\n[[literal]]\n"}
    };
    struct Block { size_t opener,body,closer; std::wstring lang; std::string code; };
    std::vector<Block> blocks;
    std::string source="# Heading\n[[outside]] #tag\n";
    for(const auto& example:cases) {
        auto opener=source.size(); source+="~~~~"+utf8(example.lang)+"\n";
        auto body=source.size(); auto code=utf8(example.body); source+=code; auto closer=source.size();
        source+="~~~~\n## Following heading\n";
        blocks.push_back({opener,body,closer,example.lang,std::move(code)});
    }
    setText(edit,source);
    if(sci(edit,SCI_GETLEXER)!=SCLEX_MARKDOWN || !styled(edit,0,1,SCE_MARKDOWN_HEADER1) ||
       !styled(edit,source.find("[[outside]]"),11,markdownLinkStyle) || !styled(edit,source.find("#tag"),4,markdownTagStyle)) return 3;
    for(const auto& block:blocks) {
        if(!styled(edit,block.opener,block.body-block.opener,markdownFenceStyle) ||
           !matchesCode(edit,block.body,block.lang,block.code) || !styled(edit,block.closer,4,markdownFenceStyle) ||
           !styled(edit,block.closer+5,2,SCE_MARKDOWN_HEADER2)) {
            std::printf("language %ls failed\n",block.lang.c_str()); return 4;
        }
    }
    for(int preset=0;preset<themePresetCount;++preset) for(bool night:{false,true}) {
        themePreset=static_cast<ThemePreset>(preset); dark=night; themeEditor(edit,false);
        if(sci(edit,SCI_STYLEGETFORE,markdownFenceStyle)!=activePaletteTone(Tone::Muted)) return 5;
        for(int i=0;i<static_cast<int>(T::Count);++i) {
            const auto t=static_cast<T>(i);
            if(sci(edit,SCI_STYLEGETFORE,markdownCodeStyle(t))!=codeTokenInk(t) || sci(edit,SCI_STYLEGETUNDERLINE,markdownCodeStyle(t))) return 5;
        }
    }
    // CRLF, multibyte characters, and opening-fence indentation must map
    // the same normalized lexical runs to the actual source-byte offsets.
    source=utf8(L"# start\r\n  ```python\r\n  def greet():\r\n      x = \"한글 😀\"\r\n      return 42\r\n  ```\r\n# after\r\n");
    setText(edit,source);
    auto quoted=utf8(L"\"한글 😀\"");
    if(!styled(edit,source.find("def"),3,markdownCodeStyle(T::Keyword)) ||
       !styled(edit,source.find(quoted),quoted.size(),markdownCodeStyle(T::String)) ||
       !styled(edit,source.find("42"),2,markdownCodeStyle(T::Number)) ||
       !styled(edit,source.find("# after"),1,SCE_MARKDOWN_HEADER1)) return 6;

    // A note of many unique blocks. A partial edit recolors only the block
    // containing it, not the following blocks or the rest of the Markdown.
    clearCodeHighlightCache(); source="# start\n";
    size_t target=0,blockEnd=0;
    for(int i=0;i<110;++i) {
        source+="\n```python\n# block "+std::to_string(i)+"\n";
        for(int row=0;row<18;++row) {
            if(i==53 && row==8) target=source.size()+8;
            source+="value = 42 + calculate(\"hello\") # comment\n";
        }
        source+="```\n";
        if(i==53) blockEnd=source.size();
        source+="## Normal heading\n";
    }
    setText(edit,source);
    const auto before=codeHighlightCacheStats();
    if(before.lexed!=110 || source.substr(target,2)!="42") return 7;
    auto started=Clock::now();
    replace(edit,source,target,2,"84");
    auto elapsed=std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-started).count();
    auto after=codeHighlightCacheStats();
    if(after.lexed!=before.lexed+1 || sci(edit,SCI_GETENDSTYLED)!=blockEnd ||
       !styled(edit,target,2,markdownCodeStyle(T::Number))) {
        std::printf("cache before=%zu after=%zu styled=%lld expected=%zu\n",before.lexed,after.lexed,
                    static_cast<long long>(sci(edit,SCI_GETENDSTYLED)),blockEnd); return 8;
    }
    if(!sameAsFresh(edit,fresh,source)) return 9;
    auto unchanged=codeHighlightCacheStats().lexed;
    replace(edit,source,2,5,"title"); // normal prose, same byte count
    if(codeHighlightCacheStats().lexed!=unchanged) return 10;

    // Check incremental fence edits against a fully lexed independent
    // document, including multiple lines and temporarily unclosed fences.
    source="# Top\n```python\nvalue = '''abc\nworld\nend'''\n```\n# Outside\n```cpp\n// comment\nint n = 42;\n```\n# Last\n";
    setText(edit,source);
    auto at=source.find("world");
    replace(edit,source,at,5,"new\nworld"); if(!sameAsFresh(edit,fresh,source)) return 11;
    replace(edit,source,at,4,""); if(!sameAsFresh(edit,fresh,source)) return 12;
    auto close=source.find("```\n",source.find("end'''"));
    replace(edit,source,close,3,"xx"); if(!sameAsFresh(edit,fresh,source)) return 13;
    replace(edit,source,close,2,"```"); if(!sameAsFresh(edit,fresh,source)) return 14;
    auto language=source.find("python");
    replace(edit,source,language,6,"unknown"); if(!sameAsFresh(edit,fresh,source)) return 15;
    replace(edit,source,language,7,"python"); if(!sameAsFresh(edit,fresh,source)) return 16;
    // Making a new closing fence changes the interpretation of the old
    // closer and following headings; stale code styles must not persist.
    at=source.find("world");
    replace(edit,source,at,0,"```\n"); if(!sameAsFresh(edit,fresh,source)) return 17;
    replace(edit,source,at,4,""); if(!sameAsFresh(edit,fresh,source)) return 18;
    std::printf("Markdown embedded lexers: %zu language/unknown/plain cases, 12 shared palettes, UTF-8/CRLF, incremental fence edits; 110-block document: one block relexed in %.2f ms\n",
                std::size(cases),elapsed/1000.0);
    DestroyWindow(fresh); DestroyWindow(edit); documents.clear(); active=-1;
    return 0;
}
