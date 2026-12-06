#pragma once
#include <windows.h>
#include <array>
#include <cstddef>

extern bool dark;
enum class ThemePreset { Default, Lavender, Periwinkle, Mauve, Sage, WarmSand, Count };
inline ThemePreset themePreset=ThemePreset::Default;
enum class Tone {
    Body, Sidebar, Selection, Chrome, Surface, Hover, Text, Muted, Link, DocumentLink,
    Border, Divider, Quote, Code, Tag, Error, Comment, String, Keyword,
    Number, Added, Removed, Search,
    NoteInk, NoteFill, TipInk, TipFill, WarningInk, WarningFill,
    CodeText, CodeKeyword, CodeString, CodeNumber, CodeComment, CodeFunction, CodeProperty, InlineCode,
    Emphasis, Count
};
constexpr COLORREF colorHex(unsigned value) {
    return RGB((value>>16)&255,(value>>8)&255,value&255);
}
struct ThemePalette {
    COLORREF body,sidebar,selection,text,muted,link;
    COLORREF documentLink=link;
};
// Each row is the light/dark pair. Default's control-specific colors are
// retained at the call sites; the first row lists its document colors.
inline constexpr ThemePalette themePalettes[][2]={
    {{colorHex(0xffffff),colorHex(0xf9f9f9),colorHex(0xcce4f7),colorHex(0x1f1f1f),colorHex(0x5e5e5e),colorHex(0x0f6cbd)},
     {colorHex(0x1a1a1a),colorHex(0x1f1f1f),colorHex(0x264f78),colorHex(0xe3e3e3),colorHex(0xa3a3a3),colorHex(0x4ca2e6)}},
    {{colorHex(0xefebf7),colorHex(0xe4dff0),colorHex(0xd3c7eb),colorHex(0x262038),colorHex(0x504363),colorHex(0x502a88)},
     {colorHex(0x221e2b),colorHex(0x1b1823),colorHex(0x3d3452),colorHex(0xf2ebfb),colorHex(0xc3b5d9),colorHex(0xd8baff)}},
    {{colorHex(0xebf0f9),colorHex(0xdfd8f2),colorHex(0xc7d6f0),colorHex(0x1e283d),colorHex(0x414d6a),colorHex(0x244e91)},
     {colorHex(0x1d2230),colorHex(0x171b27),colorHex(0x34405a),colorHex(0xeaf0ff),colorHex(0xb5c4e5),colorHex(0xb3cbff)}},
    {{colorHex(0xf2ecef),colorHex(0xe6dce1),colorHex(0xd9c5ce),colorHex(0x38242d),colorHex(0x614351),colorHex(0x7a3053)},
     {colorHex(0x2a2226),colorHex(0x221b1f),colorHex(0x4a3841),colorHex(0xf9edf3),colorHex(0xdcc0cd),colorHex(0xffb8de)}},
    {{colorHex(0xecf2ee),colorHex(0xdfe8e2),colorHex(0xc5d9cc),colorHex(0x21362b),colorHex(0x405749),colorHex(0x22583f),colorHex(0x006069)},
     {colorHex(0x1e2621),colorHex(0x181f1b),colorHex(0x34473b),colorHex(0xeaf8ef),colorHex(0xb9d4c4),colorHex(0xa9ebc2)}},
    {{colorHex(0xf4efe6),colorHex(0xe8e1d5),colorHex(0xdbd0bd),colorHex(0x36291d),colorHex(0x5b4933),colorHex(0x70421c),colorHex(0x913a20)},
     {colorHex(0x2a2620),colorHex(0x221f1a),colorHex(0x4a4235),colorHex(0xf8efe0),colorHex(0xd9c8ab),colorHex(0xf5cb92)}},
};
inline constexpr int themePresetCount=static_cast<int>(ThemePreset::Count);
static_assert(std::size(themePalettes)==themePresetCount);
constexpr COLORREF blendTone(COLORREF a,COLORREF b,int weight) {
    return RGB((GetRValue(a)*(100-weight)+GetRValue(b)*weight)/100,
               (GetGValue(a)*(100-weight)+GetGValue(b)*weight)/100,
               (GetBValue(a)*(100-weight)+GetBValue(b)*weight)/100);
}
constexpr COLORREF paletteTone(const ThemePalette& p,bool night,Tone role) {
    switch(role) {
    case Tone::Body: return p.body;
    case Tone::Sidebar: return p.sidebar;
    case Tone::Selection: return p.selection;
    case Tone::Chrome: return blendTone(p.sidebar,p.body,28);
    case Tone::Surface: return blendTone(p.body,p.selection,35);
    case Tone::Hover: return blendTone(p.body,p.selection,60);
    case Tone::Text: return p.text;
    case Tone::Muted: return p.muted;
    case Tone::Link: return p.link;
    case Tone::DocumentLink: return p.documentLink;
    case Tone::Border: return blendTone(p.sidebar,p.muted,30);
    case Tone::Divider: return blendTone(p.sidebar,p.muted,55);
    case Tone::Quote: return blendTone(p.body,p.sidebar,72);
    case Tone::Code: return blendTone(p.body,p.selection,42);
    case Tone::Tag: return blendTone(p.body,p.selection,76);
    case Tone::Error: case Tone::Removed: return colorHex(night?0xffbabf:0x852334);
    case Tone::Comment: return p.muted;
    case Tone::String: return colorHex(night?0xefd0a3:0x694016);
    case Tone::Keyword: return p.link;
    case Tone::Number: return colorHex(night?0xdec7ff:0x593a7a);
    case Tone::Added: return colorHex(night?0xaddec0:0x31543a);
    case Tone::Search: return colorHex(night?0x594522:0xffe3a1);
    case Tone::NoteInk: return colorHex(night?0xaacaff:0x244d8a);
    case Tone::TipInk: return colorHex(night?0x9ee6c1:0x225b42);
    case Tone::WarningInk: return colorHex(night?0xffd398:0x794019);
    case Tone::NoteFill: return blendTone(p.body,paletteTone(p,night,Tone::NoteInk),10);
    case Tone::TipFill: return blendTone(p.body,paletteTone(p,night,Tone::TipInk),10);
    case Tone::WarningFill: return blendTone(p.body,paletteTone(p,night,Tone::WarningInk),10);
    case Tone::CodeText: return p.text;
    case Tone::CodeKeyword: return colorHex(night?0xa8c8ff:0x25488e);
    case Tone::CodeString: return colorHex(night?0xefcf9f:0x753b18);
    case Tone::CodeNumber: return colorHex(night?0xe0c5ff:0x63367c);
    case Tone::CodeComment: return colorHex(night?0xaed0b2:0x3d6547);
    case Tone::CodeFunction: return colorHex(night?0x85dfe0:0x005b66);
    case Tone::CodeProperty: return colorHex(night?0xf2aecb:0x782f52);
    case Tone::InlineCode: return blendTone(p.body,p.selection,85);
    // Weight alone is hard to distinguish in a small monospaced font.
    // Neutral ink maximizes the brightness difference without borrowing link colors.
    case Tone::Emphasis: return colorHex(night?0xffffff:0x000000);
    case Tone::Count: break;
    }
    return CLR_INVALID;
}
inline COLORREF activePaletteTone(Tone role) {
    return paletteTone(themePalettes[static_cast<int>(themePreset)][dark],dark,role);
}
inline COLORREF themeColor(Tone role,COLORREF defaultValue,bool night=dark) {
    if(themePreset==ThemePreset::Default) return defaultValue;
    return paletteTone(themePalettes[static_cast<int>(themePreset)][night],night,role);
}
COLORREF tagForeground(bool night);
COLORREF tagBackground(bool night);
