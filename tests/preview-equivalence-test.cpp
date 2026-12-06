#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "MarkdownPreviewInternal.h"
#include "PreviewPaneState.h"
#include "PreviewCodeBlocks.h"
#include "PreviewCodeAppearance.h"
#include "PreviewImages.h"
#include "PreviewTheme.h"
#include "MarkdownTags.h"
#include "ThemePalette.h"
#include <iomanip>
#include <iostream>
#include <sstream>

namespace {
namespace fs=std::filesystem;
// Capture the exact RTF being sent to the real RichEdit importer, and
// independently fingerprint the imported text and interaction metadata.
// The expected rows were recorded before the reading-preview refactor.
// Baseline: 0.7.0-dev, 2026-12-04 16:05:45 KST; two identical recording passes.
// Stage 19 intentionally adds callout type headers. Preserve the original
// refactor baseline; override only its 52 affected callout snapshots.
struct Digest {
    uint64_t value=14695981039346656037ull;
    void byte(uint8_t c) { value=(value^c)*1099511628211ull; }
    void number(uint64_t v) { for(int i=0;i<8;++i) { byte(static_cast<uint8_t>(v)); v>>=8; } }
    void string(const std::string& s) { number(s.size()); for(unsigned char c:s) byte(c); }
    void wide(const std::wstring& s) { number(s.size()); for(auto c:s) number(static_cast<uint16_t>(c)); }
    void range(CHARRANGE r) { number(r.cpMin); number(r.cpMax); }
    template<class T> void numbers(const std::vector<T>& v) { number(v.size()); for(auto x:v) number(x); }
};
// Stage 21 intentionally adds one ink to the end of the RTF color table and
// uses it only for explicit strong spans. Reverse those two controls in the
// captured bytes (not the imported document), leaving the original baselines
// intact. preview-bold-theme-test checks actual native ink and strong styling.
bool normalizeBoldInk(std::string& rtf) {
    static_assert(static_cast<int>(PreviewRtfColor::BoldText)==25);
    const auto ink=previewRtfColor(PreviewRtfColor::BoldText);
    const auto entry="\\red"+std::to_string(GetRValue(ink))+"\\green"+
        std::to_string(GetGValue(ink))+"\\blue"+std::to_string(GetBValue(ink))+";";
    const auto table=rtf.find("{\\colortbl ;"),end=rtf.find('}',table);
    if(table==std::string::npos || end==std::string::npos || end<table+entry.size() ||
       rtf.compare(end-entry.size(),entry.size(),entry)!=0) return false;
    rtf.erase(end-entry.size(),entry.size());
    const auto replace=[&](const std::string& before,const std::string& after) {
        for(size_t at=0;(at=rtf.find(before,at))!=std::string::npos;at+=after.size())
            rtf.replace(at,before.size(),after);
    };
    replace("{\\b\\cf25 ","{\\b ");
    replace("{\\cf1\\highlight24 ","{\\highlight24 ");
    return true;
}
struct Streams { Digest digest; int count{},reject{}; bool normalized=true; };
LRESULT CALLBACK captureStream(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data) {
    if(msg!=EM_STREAMIN || !(w&SF_RTF)) return DefSubclassProc(h,msg,w,l);
    auto& streams=*reinterpret_cast<Streams*>(data);
    auto& stream=*reinterpret_cast<EDITSTREAM*>(l);
    const auto& rtf=*reinterpret_cast<const PreviewStream*>(stream.dwCookie)->text;
    auto comparable=rtf;
    streams.normalized=normalizeBoldInk(comparable) && streams.normalized;
    streams.digest.string(comparable); ++streams.count;
    const bool reject=(streams.reject==1 && streams.count==1) || streams.reject==3 ||
        (streams.reject==2 && rtf.find("\\b\\cf11 ")!=std::string::npos);
    if(reject) { stream.dwError=ERROR_INVALID_DATA; streams.digest.number(stream.dwError); return 0; }
    auto result=DefSubclassProc(h,msg,w,l); streams.digest.number(stream.dwError); return result;
}
std::string bytes(const fs::path& path) {
    std::ifstream in(path,std::ios::binary); return {(std::istreambuf_iterator<char>(in)),{}};
}
std::wstring stablePath(std::wstring text,const fs::path& folder) {
    const auto root=folder.wstring();
    if(text.compare(0,root.size(),root)==0) text.replace(0,root.size(),L"<fixture>");
    return text;
}
Digest imported(HWND reader,const std::string& source,const fs::path& folder) {
    Digest d;
    d.wide(nativePreviewRawText(reader)); d.number(!previewWarning().empty()); d.number(previewBaseFontSize);
    PreviewPaneState state; exchangePreviewPaneState(state);
    // Swap back immediately: navigation below must use the live pane state.
    const auto headings=state.headings;
    d.numbers(headings);
    d.number(state.badges.size());
    for(const auto& badge:state.badges) { d.range(badge.range); d.wide(badge.name); }
    exchangePreviewPaneState(state);
    for(auto heading:headings) d.number(previewHeadingPosition(heading));
    d.number(previewBlockPosition(L"block-id"));
    d.number(previewActions.size());
    for(const auto& action:previewActions) {
        d.range(action.range); d.number(action.sourceByte); d.number(action.checkbox);
        d.wide(stablePath(action.url,folder)); d.number(action.internal); d.number(action.broken); d.number(action.wiki);
        d.wide(action.heading); d.wide(action.block);
    }
    d.number(previewTables.size());
    for(const auto& table:previewTables) {
        d.range(table.first); d.range(table.last); d.numbers(table.edges); d.number(table.index);
        d.number(table.firstColumn); d.number(table.dpi); d.numbers(table.lastRowPositions); d.number(table.rowCount); d.number(table.firstRow);
    }
    const auto& codes=readerCodeBlocks(reader); d.number(codes.size());
    for(const auto& code:codes) {
        d.range(code.header); d.range(code.body); d.range(code.range); d.wide(code.language);
        d.wide(code.code->code); d.number(code.widthTwips); d.number(code.fontSize);
    }
    const auto& inlines=readerInlineCodes(reader); d.number(inlines.size());
    for(const auto& code:inlines) { d.range(code.range); d.number(code.surrounding); }
    const auto& images=readerImages(reader); d.number(images.size());
    for(const auto& picture:images) {
        d.number(picture.position); d.wide(stablePath(picture.info.file.path.wstring(),folder));
        d.number(picture.info.width); d.number(picture.info.height); d.number(picture.widthTwips); d.number(picture.heightTwips); d.wide(picture.alt);
    }
    d.number(previewBodyBackground()); d.number(previewCodeBackground()); d.number(previewInlineCodeBackground());
    for(int token=0;token<static_cast<int>(CodeToken::Count);++token) d.number(previewCodeInk(static_cast<CodeToken>(token)));
    d.number(tagForeground(dark)); d.number(tagBackground(dark));
    d.string(source); // fingerprint the fixture too, so changing it cannot silently bless a new result
    return d;
}
bool createImage(const fs::path& path) {
    BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=300; info.bmiHeader.biHeight=-120; info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32;
    void* bits=nullptr; auto bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if(!bitmap || !bits) { if(bitmap) DeleteObject(bitmap); return false; }
    std::fill_n(static_cast<uint32_t*>(bits),300*120,0xff4c82dd);
    std::vector<BYTE> png; const bool ok=bitmapToPng(bitmap,png); DeleteObject(bitmap);
    return ok && !!std::ofstream(path,std::ios::binary).write(reinterpret_cast<const char*>(png.data()),png.size());
}
struct Cleanup {
    fs::path folder; HWND reader{},edit{};
    ~Cleanup() {
        if(reader) { clearPreviewImages(reader); clearPreviewCodeBlocks(reader); clearPreviewInlineCodes(reader); DestroyWindow(reader); }
        if(edit) DestroyWindow(edit);
        stopPreviewImages(); documents.clear(); active=-1;
        std::error_code ec;
        // Only files created in the private test directory, no user notes.
        for(auto name:{L"Target.md",L"image.png"}) fs::remove(folder/name,ec);
        fs::remove(folder,ec);
    }
};
}

int main(int argc,char** argv) {
    const bool record=argc==2 && std::string(argv[1])=="--print-before";
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    lexillaLibrary=LoadLibraryW(L"lexilla.dll");
    if(!lexillaLibrary || !(createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexillaLibrary,"CreateLexer")))) return 1;
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_UNAWARE);
    const auto data=fs::path(__FILE__).parent_path()/L"test-data";
    auto folder=fs::temp_directory_path()/(L"NativeNotes-preview-equivalence-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    if(!fs::create_directory(folder)) return 2;
    Cleanup cleanup{folder};
    if(!createImage(folder/L"image.png") || !(std::ofstream(folder/L"Target.md")<<"# Heading\n\ntext ^block-id\n")) return 2;
    auto instance=GetModuleHandleW(nullptr);
    auto edit=cleanup.edit=CreateWindowExW(WS_EX_NOACTIVATE,L"Scintilla",L"",WS_POPUP,-16000,-16000,980,720,nullptr,nullptr,instance,nullptr);
    preview=cleanup.reader=CreateWindowExW(WS_EX_NOACTIVATE,L"RICHEDIT50W",L"",WS_POPUP|WS_VSCROLL|ES_MULTILINE|ES_READONLY,
                                           -16000,-16000,980,720,nullptr,nullptr,instance,nullptr);
    if(!edit || !preview || GetDpiForWindow(preview)!=96) return 3;
    sci(edit,SCI_SETCODEPAGE,SC_CP_UTF8); documents.push_back({edit,(folder/L"Fixture.md").wstring(),false,false});
    active=0; readMode=true; rootFolder=folder.wstring(); editorFontSize=12;
    Streams streams;
    SetWindowSubclass(preview,captureStream,71,reinterpret_cast<DWORD_PTR>(&streams));
    std::ifstream expected(data/L"preview-refactor-baseline.txt");
    std::ifstream calloutExpected(data/L"preview-stage19-callout-baseline.txt");
    if(!record && (!expected || !calloutExpected)) { std::puts("Missing preview baseline"); return 4; }
    int compared=0,calloutsCompared=0;
    auto compare=[&](const char* label,const std::string& source,int preset,bool night,bool wrap,int reject=0,bool preserve=false) {
        themePreset=static_cast<ThemePreset>(preset); dark=night; editorWrap=wrap;
        documents[0].tableEdges={{2400,4400,8500}}; // deterministic layout, also tests saved column widths
        sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(source.c_str()));
        // Start every render with the same native zoom and exercise the preserve-zoom path separately.
        previewBaseFontSize=editorFontSize;
        SendMessageW(preview,EM_SETZOOM,preserve?86:0,preserve?100:0);
        streams={}; streams.reject=reject;
        updatePreview(preserve);
        if(!streams.count || !streams.normalized) { std::puts("Unexpected preview color table"); return false; }
        auto digest=imported(preview,source,folder);
        std::ostringstream row; row<<label<<' '<<preset<<night<<wrap<<reject<<preserve<<' '<<streams.count<<' '
            <<std::hex<<std::setw(16)<<std::setfill('0')<<streams.digest.value<<' '<<std::setw(16)<<digest.value;
        if(record) std::cout<<row.str()<<'\n';
        else {
            std::string line; std::getline(expected,line);
            const std::string kind=label;
            if(kind=="preview-terminal-callout" || kind=="preview-refactor-mixed" || kind=="recovery" || kind=="zoom") {
                std::string changed; std::getline(calloutExpected,changed);
                auto key=[](const std::string& row){return row.substr(0,row.find(' ',row.find(' ')+1));};
                if(key(line)!=key(changed) || line==changed) return false;
                line=std::move(changed);
                ++calloutsCompared;
            }
            if(line!=row.str()) { std::printf("Preview changed:\n expected %s\n observed %s\n",line.c_str(),row.str().c_str()); return false; }
        }
        ++compared; return true;
    };
    for(auto file:{L"preview-code-shape.md",L"preview-terminal-callout.md",L"preview-refactor-mixed.md"}) {
        auto source=bytes(data/file); if(source.empty()) return 5;
        auto label=utf8(fs::path(file).stem().wstring());
        for(int preset=0;preset<themePresetCount;++preset) for(bool night:{false,true}) for(bool wrap:{true,false})
            if(!compare(label.c_str(),source,preset,night,wrap)) return 6;
    }
    const auto mixed=bytes(data/L"preview-refactor-mixed.md");
    // Native importer retry, isolated block recovery, complete fallback,
    // preserved zoom, and terminal/empty syntax boundaries.
    for(int reject=1;reject<=3;++reject) if(!compare("recovery",mixed,1,true,true,reject)) return 7;
    if(!compare("zoom",mixed,1,true,false,0,true)) return 8;
    for(auto source:{"", "# Heading\n\n\n", "```python\nunterminated", "> terminal", "| a | b |\n| --- | --- |\n| 1 | 2 |", "    code\n\n    more\n"})
        if(!compare("boundary",source,0,false,true)) return 9;
    std::string extra;
    if(!record && (std::getline(expected,extra) || std::getline(calloutExpected,extra) || calloutsCompared!=52)) return 10;
    RemoveWindowSubclass(preview,captureStream,71);
    if(!record) std::printf("%d preview snapshots match (%d original, %d stage-19 callout): RTF after removing only stage-21 bold ink, native text, actions, headings, tables, code, tags, images, and recovery\n",
                            compared,compared-calloutsCompared,calloutsCompared);
    return 0;
}
