#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "MarkdownPreviewInternal.h"
#include "PreviewTheme.h"
#include "PreviewCodeBlocks.h"
#include "PreviewCodeAppearance.h"
#include "PreviewImages.h"
#include <cmath>
#include <cstdio>

namespace {
double linearChannel(BYTE byte) {
    const double value=byte/255.0;
    return value<=0.04045?value/12.92:std::pow((value+0.055)/1.055,2.4);
}
double luminance(COLORREF color) {
    return 0.2126*linearChannel(GetRValue(color))+0.7152*linearChannel(GetGValue(color))+0.0722*linearChannel(GetBValue(color));
}
double contrast(COLORREF a,COLORREF b) {
    const double x=luminance(a),y=luminance(b);
    return ((std::max)(x,y)+0.05)/((std::min)(x,y)+0.05);
}
std::array<double,3> labD65(COLORREF color) {
    const double r=linearChannel(GetRValue(color)),g=linearChannel(GetGValue(color)),b=linearChannel(GetBValue(color));
    const auto lab=[](double x) { return x>216.0/24389?std::cbrt(x):(24389.0/27*x+16)/116; };
    const double x=lab((0.4124564*r+0.3575761*g+0.1804375*b)/0.95047);
    const double y=lab(0.2126729*r+0.7151522*g+0.0721750*b);
    const double z=lab((0.0193339*r+0.1191920*g+0.9503041*b)/1.08883);
    return {116*y-16,500*(x-y),200*(y-z)};
}
bool readerInk(const wchar_t* label,PreviewRtfColor role,bool strong) {
    FINDTEXTEXW find{{0,-1},const_cast<wchar_t*>(label),{-1,-1}};
    if(SendMessageW(preview,EM_FINDTEXTEXW,FR_DOWN|FR_MATCHCASE,reinterpret_cast<LPARAM>(&find))<0) {
        std::printf("Missing preview text: %ls\n",label); return false;
    }
    SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&find.chrgText));
    CHARFORMAT2W format{}; format.cbSize=sizeof(format);
    SendMessageW(preview,EM_GETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&format));
    const auto expected=previewRtfColor(role);
    if((format.dwMask&CFM_COLOR) && !(format.dwEffects&CFE_AUTOCOLOR) && format.crTextColor==expected &&
       (format.dwMask&CFM_BOLD) && !!(format.dwEffects&CFE_BOLD)==strong) return true;
    std::printf("preset=%d dark=%d text=%ls ink=%06lx expected=%06lx bold=%d expected=%d mask=%08lx\n",
        static_cast<int>(themePreset),dark,label,format.crTextColor,expected,!!(format.dwEffects&CFE_BOLD),strong,format.dwMask);
    return false;
}
struct Cleanup {
    HWND edit{},reader{};
    std::filesystem::path folder;
    ~Cleanup() {
        if(reader) {
            clearPreviewImages(reader); clearPreviewCodeBlocks(reader); clearPreviewInlineCodes(reader); DestroyWindow(reader);
        }
        if(edit) DestroyWindow(edit);
        stopPreviewImages(); documents.clear(); active=-1;
        std::error_code ec;
        if(!folder.empty()) std::filesystem::remove_all(folder,ec);
    }
};
}

int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    const auto folder=std::filesystem::temp_directory_path()/(L"NativeNotes-bold-theme-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    if(!std::filesystem::create_directory(folder)) return 2;
    Cleanup cleanup{nullptr,nullptr,folder};
    sessionPath=folder/L"session.bin"; rootFolder.clear();
    auto instance=GetModuleHandleW(nullptr);
    auto edit=cleanup.edit=CreateWindowExW(WS_EX_NOACTIVATE,L"Scintilla",L"",WS_POPUP,-16000,-16000,920,720,nullptr,nullptr,instance,nullptr);
    preview=cleanup.reader=CreateWindowExW(WS_EX_NOACTIVATE,L"RICHEDIT50W",L"",WS_POPUP|ES_MULTILINE|ES_READONLY,
                                          -16000,-16000,920,720,nullptr,nullptr,instance,nullptr);
    if(!edit || !preview) return 2;
    sci(edit,SCI_SETCODEPAGE,SC_CP_UTF8);
    documents.push_back({edit,(folder/L"Bold-theme-test.md").wstring(),false,false}); active=0; readMode=true;
    const char* source="NormalBody **BoldBody** PlainAfter\n\n"
                       "- [x] NormalTask **BoldTask**\n\n"
                       "> NormalQuote **BoldQuote**\n\n"
                       "> [!note] **CalloutTitle**\n> NormalCallout **BoldCallout**\n\n"
                       "# MainHeading **StrongHeading**\n\n"
                       "| Header | Other |\n| --- | --- |\n| NormalCell | **BoldCell** |\n\n"
                       "**BoldOuter [VisibleLink](https://example.test) `InsideCode` AfterCode**\n"
                       "`**LiteralCode**` __UnderscoreStrong__\n";
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(source));
    for(int preset=0;preset<themePresetCount;++preset) for(bool night:{false,true}) {
        themePreset=static_cast<ThemePreset>(preset); dark=night;
        using C=PreviewRtfColor;
        const auto ink=previewRtfColor(C::BoldText),plain=previewRtfColor(C::Text);
        const auto a=labD65(ink),b=labD65(plain);
        const double delta=std::hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2]);
        double lowest=contrast(ink,previewBodyBackground());
        for(auto role:{C::QuoteFill,C::NoteFill,C::TipFill,C::WarningFill,C::Code})
            lowest=(std::min)(lowest,contrast(ink,previewRtfColor(role)));
        std::printf("Preset %d dark=%d bold #%02x%02x%02x: difference %.2f, minimum contrast %.2f:1\n",
                    preset,night,static_cast<unsigned>(GetRValue(ink)),static_cast<unsigned>(GetGValue(ink)),static_cast<unsigned>(GetBValue(ink)),delta,lowest);
        // Retain glyph weight and use the strongest neutral lightness separation.
        // Some preset body colors are already close to white in dark mode.
        if(ink!=(night?RGB(255,255,255):RGB(0,0,0)) || ink==plain ||
           (night?luminance(ink)<=luminance(plain):luminance(ink)>=luminance(plain)) ||
           ink==previewRtfColor(C::Link) || ink==previewRtfColor(C::Heading) ||
           ink==previewCodeInk(CodeToken::Text) || lowest<4.5) return 3;
        for(bool wrap:{false,true}) {
            editorWrap=wrap; updatePreview();
            if(!previewWarning().empty()) return 4;
            for(auto label:{L"NormalBody",L"PlainAfter",L"NormalTask",L"NormalQuote",L"NormalCallout",L"NormalCell",L"**LiteralCode**"})
                if(!readerInk(label,C::Text,false)) return 5;
            for(auto label:{L"BoldBody",L"BoldTask",L"BoldQuote",L"BoldCallout",L"BoldCell",L"BoldOuter",L"AfterCode",L"UnderscoreStrong"})
                if(!readerInk(label,C::BoldText,true)) return 6;
            // Preserve semantic colors and the prior inherited strong style.
            if(!readerInk(L"MainHeading",C::Heading,true) || !readerInk(L"StrongHeading",C::Heading,true) ||
               !readerInk(L"CalloutTitle",C::NoteInk,true) || !readerInk(L"VisibleLink",C::Link,true) ||
               !readerInk(L"InsideCode",C::Text,true)) return 7;
        }
    }
    std::puts("24 native previews: strong/body ink, contrast, semantic colors and word wrap verified");
    return 0;
}
