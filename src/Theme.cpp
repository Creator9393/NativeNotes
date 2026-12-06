#define UNICODE
#define _UNICODE
#include "ThemePalette.h"
#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <memory>
#include <string>
#include <iterator>
#include <cstring>
#include "Scintilla.h"
#include "SciLexer.h"
#include "TextUtil.h"
#include "AppState.h"
#include "Theme.h"
#include "Documents.h"
#include "Folding.h"
#include "VaultSearch.h"
#include "SyntaxHighlight.h"
#include "WikiCompletion.h"
#include "MarkdownEditorLexer.h"
#include "MarkdownTags.h"
#include "LargeDocument.h"
#include "DialogAppearance.h"
#include "SplitView.h"
#include "PreviewTheme.h"

namespace {
const wchar_t* previewFontFace(PreviewFont role) { return role==PreviewFont::Document?L"Consolas":L"Segoe UI"; }
void appendRtfColor(std::string& out,COLORREF color) {
    out+="\\red"+std::to_string(GetRValue(color))+"\\green"+std::to_string(GetGValue(color))+"\\blue"+std::to_string(GetBValue(color))+";";
}
}
COLORREF tagForeground(bool night) { return themeColor(Tone::Link,night?RGB(156,208,255):RGB(20,76,130),night); }
COLORREF tagBackground(bool night) { return themeColor(Tone::Tag,night?RGB(44,65,85):RGB(222,238,253),night); }
COLORREF codeTokenInk(CodeToken token) {
    constexpr Tone tones[]{Tone::CodeText,Tone::CodeKeyword,Tone::CodeString,Tone::CodeNumber,Tone::CodeComment,Tone::CodeFunction,Tone::CodeProperty};
    static_assert(std::size(tones)==static_cast<size_t>(CodeToken::Count));
    return activePaletteTone(tones[static_cast<size_t>(token)]);
}
COLORREF previewRtfColor(PreviewRtfColor color) {
    const auto index=static_cast<int>(color);
    static_assert(previewInlineRtfColor==firstPreviewCodeRtfColor+static_cast<int>(CodeToken::Count));
    if(index>=firstPreviewCodeRtfColor && index<previewInlineRtfColor)
        return codeTokenInk(static_cast<CodeToken>(index-firstPreviewCodeRtfColor));
    switch(color) {
    case PreviewRtfColor::Text: return themeColor(Tone::Text,dark?RGB(227,227,227):RGB(31,31,31));
    case PreviewRtfColor::Heading: return themeColor(Tone::Link,dark?RGB(76,162,230):RGB(15,108,189));
    case PreviewRtfColor::Code: return themeColor(Tone::Code,dark?RGB(47,47,47):RGB(230,230,230));
    case PreviewRtfColor::BrokenLink: return themeColor(Tone::Error,dark?RGB(241,112,123):RGB(196,43,28));
    case PreviewRtfColor::QuoteFill: return themeColor(Tone::Quote,dark?RGB(22,22,22):RGB(245,245,245));
    case PreviewRtfColor::QuoteEdge: return themeColor(Tone::Link,dark?RGB(94,105,116):RGB(160,172,184));
    case PreviewRtfColor::TagInk: return tagForeground(dark);
    case PreviewRtfColor::TagFill: return tagBackground(dark);
    case PreviewRtfColor::Border: return themeColor(Tone::Border,dark?RGB(47,47,47):RGB(230,230,230));
    case PreviewRtfColor::Link: return themeColor(Tone::DocumentLink,dark?RGB(76,162,230):RGB(15,108,189));
    case PreviewRtfColor::NoteInk: return activePaletteTone(Tone::NoteInk);
    case PreviewRtfColor::NoteFill: return activePaletteTone(Tone::NoteFill);
    case PreviewRtfColor::TipInk: return activePaletteTone(Tone::TipInk);
    case PreviewRtfColor::TipFill: return activePaletteTone(Tone::TipFill);
    case PreviewRtfColor::WarningInk: return activePaletteTone(Tone::WarningInk);
    case PreviewRtfColor::WarningFill: return activePaletteTone(Tone::WarningFill);
    case PreviewRtfColor::InlineCode: return themeColor(Tone::InlineCode,dark?RGB(54,54,54):RGB(229,229,229));
    case PreviewRtfColor::BoldText: return activePaletteTone(Tone::Emphasis);
    default: return CLR_INVALID;
    }
}
std::string previewRtfHeader(int fontSize) {
    std::string out="{\\rtf1\\ansi\\deff0{\\fonttbl{\\f0 "+utf8(previewFontFace(PreviewFont::Document))+";}}{\\colortbl ;";
    for(int i=1;i<static_cast<int>(PreviewRtfColor::Count);++i) appendRtfColor(out,previewRtfColor(static_cast<PreviewRtfColor>(i)));
    return out+"}\\viewkind4\\uc1\\pard\\cf1\\f0\\fs"+std::to_string(fontSize*2)+" ";
}
int previewHeadingHalfPoints(int fontSize,size_t level) {
    constexpr int scale[]{190,165,145,125,112,100};
    return MulDiv(fontSize*2,scale[level-1],100);
}
COLORREF previewBodyBackground() { return themeColor(Tone::Body,dark?RGB(26,26,26):RGB(255,255,255)); }
COLORREF previewCodeBackground() { return previewRtfColor(PreviewRtfColor::Code); }
COLORREF previewInlineCodeBackground() { return previewRtfColor(PreviewRtfColor::InlineCode); }
COLORREF previewCodeInk(CodeToken token) { return codeTokenInk(token); }
COLORREF previewSearchBackground() { return themeColor(Tone::Search,dark?RGB(107,83,24):RGB(255,224,138)); }
COLORREF previewTableGuideInk() { return themeColor(Tone::Link,RGB(76,162,230)); }
COLORREF previewFocusScrollbarBackground() { return themeColor(Tone::Chrome,RGB(32,32,32)); }
COLORREF previewFocusScrollbarInk() { return themeColor(Tone::Divider,RGB(104,104,104)); }
HFONT createPreviewFont(PreviewFont role,int pixelHeight) {
    return CreateFontW(-pixelHeight,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,previewFontFace(role));
}
HFONT previewImageLabelFont() { return uiFont?uiFont:static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT)); }

void applyWindowIcon() {
    if(!mainWindow) return;
    auto instance=GetModuleHandleW(nullptr);
    int resource=dark?1:2;
    HICON iconSmall=static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(resource),IMAGE_ICON,16,16,LR_DEFAULTCOLOR));
    HICON iconBig=static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(resource),IMAGE_ICON,32,32,LR_DEFAULTCOLOR));
    if(iconSmall) { SendMessageW(mainWindow,WM_SETICON,ICON_SMALL,reinterpret_cast<LPARAM>(iconSmall)); if(currentSmallIcon) DestroyIcon(currentSmallIcon); currentSmallIcon=iconSmall; }
    if(iconBig) { SendMessageW(mainWindow,WM_SETICON,ICON_BIG,reinterpret_cast<LPARAM>(iconBig)); if(currentBigIcon) DestroyIcon(currentBigIcon); currentBigIcon=iconBig; }
}

void styleMenuItems(HMENU menu) {
    bool menuBar=menu==GetMenu(mainWindow);
    for(int i=0;i<GetMenuItemCount(menu);++i) {
        MENUITEMINFOW info{}; info.cbSize=sizeof(info); info.fMask=MIIM_FTYPE|MIIM_SUBMENU;
        if(!GetMenuItemInfoW(menu,i,TRUE,&info) || (info.fType&MFT_SEPARATOR)) continue;
        wchar_t label[256]{}; GetMenuStringW(menu,i,label,256,MF_BYPOSITION);
        auto name=std::make_unique<std::wstring>(label);
        MENUITEMINFOW style{}; style.cbSize=sizeof(style); style.fMask=MIIM_FTYPE|MIIM_DATA;
        style.fType=info.fType|MFT_OWNERDRAW; style.dwItemData=reinterpret_cast<ULONG_PTR>(name.get());
        if(menuBar) topMenuLabels.push_back(name.get());
        SetMenuItemInfoW(menu,i,TRUE,&style); menuLabels.push_back(std::move(name));
        if(info.hSubMenu && info.hSubMenu!=recentMenu) styleMenuItems(info.hSubMenu);
    }
}

void themeMenu() {
    if(menuBrush) DeleteObject(menuBrush);
    menuBrush=CreateSolidBrush(themeColor(Tone::Chrome,dark?RGB(32,32,32):RGB(243,243,243),dark));
    MENUINFO info{}; info.cbSize=sizeof(info); info.fMask=MIM_BACKGROUND|MIM_APPLYTOSUBMENUS; info.hbrBack=menuBrush;
    SetMenuInfo(GetMenu(mainWindow),&info); DrawMenuBar(mainWindow);
}

void themeEditor(HWND h,bool editorReadMode) {
    SetWindowTheme(h,dark?L"DarkMode_Explorer":L"Explorer",nullptr);
    const COLORREF bg=themeColor(Tone::Body,dark?RGB(26,26,26):RGB(255,255,255),dark);
    const COLORREF fg=themeColor(Tone::Text,dark?RGB(227,227,227):RGB(31,31,31),dark);
    sci(h,SCI_STYLESETBACK,STYLE_DEFAULT,bg);
    sci(h,SCI_STYLESETFORE,STYLE_DEFAULT,fg);
    sci(h,SCI_SETTECHNOLOGY,SC_TECHNOLOGY_DIRECTWRITE);
    sci(h,SCI_STYLESETFONT,STYLE_DEFAULT,reinterpret_cast<LPARAM>(editorFontName.c_str()));
    sci(h,SCI_STYLESETSIZEFRACTIONAL,STYLE_DEFAULT,editorFontSize*100);
    sci(h,SCI_STYLECLEARALL);
    const COLORREF accent=themeColor(Tone::Link,dark?RGB(140,196,242):RGB(11,79,138),dark);
    const COLORREF muted=editorReadMode?(themeColor(Tone::Muted,dark?RGB(94,94,94):RGB(166,166,166),dark)):(themeColor(Tone::Muted,dark?RGB(140,140,140):RGB(120,120,120),dark));
    std::wstring syntaxPath;
    SyntaxLanguage syntaxLanguage=SyntaxLanguage::Auto;
    for(const auto& document:documents) if(document.edit==h) { syntaxPath=document.path; syntaxLanguage=document.languageOverride; break; }
    const char* lexer=syntaxLanguage==SyntaxLanguage::Auto?lexerForPath(syntaxPath):nullptr;
    bool markdown=!largeDocument(h) && (syntaxLanguage==SyntaxLanguage::Markdown || (syntaxLanguage==SyntaxLanguage::Auto && lexer && strcmp(lexer,"markdown")==0));
    if(markdown) {
    for (int style=SCE_MARKDOWN_HEADER1;style<=SCE_MARKDOWN_HEADER6;++style) {
        sci(h,SCI_STYLESETFORE,style,accent); sci(h,SCI_STYLESETBOLD,style,1);
    }
    for (int style : {SCE_MARKDOWN_STRONG1,SCE_MARKDOWN_STRONG2}) sci(h,SCI_STYLESETBOLD,style,1);
    for (int style : {SCE_MARKDOWN_EM1,SCE_MARKDOWN_EM2}) sci(h,SCI_STYLESETITALIC,style,1);
    // Scintilla exposes strikeout as a lexer style, not a font attribute.
    // Keep the source delimiters visible and use the theme's muted ink for it.
    sci(h,SCI_STYLESETFORE,SCE_MARKDOWN_STRIKEOUT,muted);
    for (int style : {SCE_MARKDOWN_LINE_BEGIN,SCE_MARKDOWN_PRECHAR,SCE_MARKDOWN_ULIST_ITEM,SCE_MARKDOWN_OLIST_ITEM}) sci(h,SCI_STYLESETFORE,style,muted);
    sci(h,SCI_STYLESETFORE,SCE_MARKDOWN_LINK,fg);
    sci(h,SCI_STYLESETUNDERLINE,SCE_MARKDOWN_LINK,0);
    sci(h,SCI_STYLESETFORE,markdownLinkStyle,themeColor(Tone::DocumentLink,accent));
    sci(h,SCI_STYLESETUNDERLINE,markdownLinkStyle,1);
    sci(h,SCI_STYLESETFORE,markdownCheckboxStyle,accent);
    sci(h,SCI_STYLESETUNDERLINE,markdownCheckboxStyle,0);
    sci(h,SCI_STYLESETFORE,markdownTagStyle,tagForeground(dark));
    sci(h,SCI_STYLESETFORE,SCE_MARKDOWN_CODE,themeColor(Tone::String,dark?RGB(214,182,132):RGB(130,75,20),dark));
    sci(h,SCI_STYLESETFORE,SCE_MARKDOWN_CODEBK,themeColor(Tone::String,dark?RGB(214,182,132):RGB(130,75,20),dark));
    sci(h,SCI_STYLESETFORE,markdownFenceStyle,activePaletteTone(Tone::Muted));
    for(int i=0;i<static_cast<int>(CodeToken::Count);++i) {
        const auto token=static_cast<CodeToken>(i);
        sci(h,SCI_STYLESETFORE,markdownCodeStyle(token),codeTokenInk(token));
    }
    } else if(!largeDocument(h)) applySyntaxStyles(h,syntaxPath,dark,syntaxLanguage);
    sci(h,SCI_SETCARETFORE,themeColor(Tone::Text,dark?RGB(240,240,240):RGB(20,20,20),dark));
    sci(h,SCI_SETCARETWIDTH,editorReadMode?0:1);
    sci(h,SCI_SETSELFORE,1,themeColor(Tone::Text,dark?RGB(255,255,255):RGB(0,0,0),dark));
    sci(h,SCI_SETSELBACK,1,themeColor(Tone::Selection,dark?RGB(38,79,120):RGB(204,228,247),dark));
    sci(h,SCI_SETMARGINBACKN,0,themeColor(Tone::Sidebar,dark?RGB(31,31,31):RGB(249,249,249),dark));
    sci(h,SCI_STYLESETFORE,STYLE_LINENUMBER,themeColor(Tone::Muted,dark?RGB(125,125,125):RGB(130,130,130),dark));
    sci(h,SCI_STYLESETBACK,STYLE_LINENUMBER,themeColor(Tone::Sidebar,dark?RGB(31,31,31):RGB(249,249,249),dark));
    sci(h,SCI_SETCARETLINEVISIBLE,editorReadMode?0:1);
    sci(h,SCI_SETCARETLINEBACK,themeColor(Tone::Surface,dark?RGB(34,40,49):RGB(245,248,252),dark));
    sci(h,SCI_SETMARGINWIDTHN,0,editorReadMode?0:48);
    themeFolding(h,dark,editorReadMode);
    if(largeDocument(h)) sci(h,SCI_SETMARGINWIDTHN,1,0);
    sci(h,SCI_SETMARGINLEFT,0,editorReadMode?20:0);
    setSharedReadOnly(h,editorReadMode);
    applyEditorViewOptions(h);
    themeWikiCompletion(h);
    if(!largeDocument(h)) sci(h,SCI_COLOURISE,0,-1);
}

void themeEditor(HWND h) { themeEditor(h,readMode); }

void applyEditorViewOptions(HWND h) {
    if(!h) return;
    const COLORREF symbolColor=themeColor(Tone::Muted,dark?RGB(112,112,112):RGB(153,153,153),dark);
    const auto oldWrap=sci(h,SCI_GETWRAPMODE);
    const bool wrap=editorWrap && !largeDocument(h);
    const bool staleBar=wrap && (GetWindowLongPtrW(h,GWL_STYLE)&WS_HSCROLL);
    sci(h,SCI_SETWRAPMODE,wrap?SC_WRAP_WORD:SC_WRAP_NONE);
    sci(h,SCI_SETHSCROLLBAR,!wrap);
    if(wrap) {
        sci(h,SCI_SETXOFFSET,0);
        ShowScrollBar(h,SB_HORZ,FALSE);
    }
    if(staleBar || oldWrap!=sci(h,SCI_GETWRAPMODE))
        RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_FRAME);
    sci(h,SCI_SETTABWIDTH,editorTabWidth);
    sci(h,SCI_SETUSETABS,editorUseSpaces?FALSE:TRUE);
    sci(h,SCI_SETWHITESPACEFORE,TRUE,symbolColor);
    sci(h,SCI_STYLESETFORE,STYLE_CONTROLCHAR,symbolColor);
    sci(h,SCI_SETVIEWWS,showWhitespace?SCWS_VISIBLEALWAYS:SCWS_INVISIBLE);
    sci(h,SCI_SETVIEWEOL,showLineEnds?TRUE:FALSE);
}

HBITMAP treeIconBitmap(int size,bool folder,COLORREF ink) {
    HDC screen=GetDC(nullptr), dc=CreateCompatibleDC(screen);
    HBITMAP bitmap=CreateCompatibleBitmap(screen,size,size);
    HGDIOBJ oldBitmap=SelectObject(dc,bitmap);
    RECT bounds{0,0,size,size}; HBRUSH mask=CreateSolidBrush(RGB(255,0,255)); FillRect(dc,&bounds,mask); DeleteObject(mask);
    HPEN pen=CreatePen(PS_SOLID,max(2,MulDiv(2,size,16)),ink);
    HGDIOBJ oldPen=SelectObject(dc,pen);
    auto pixel=[&](int value){return MulDiv(value,size,16);};
    auto line=[&](int x1,int y1,int x2,int y2){MoveToEx(dc,pixel(x1),pixel(y1),nullptr); LineTo(dc,pixel(x2),pixel(y2));};
    if(folder) {
        line(2,5,6,5); line(6,5,8,7); line(8,7,14,7); line(14,7,14,13);
        line(14,13,2,13); line(2,13,2,5);
    } else {
        line(4,2,10,2); line(10,2,13,5); line(13,5,13,14);
        line(13,14,4,14); line(4,14,4,2); line(10,2,10,5); line(10,5,13,5);
    }
    SelectObject(dc,oldPen); DeleteObject(pen);
    SelectObject(dc,oldBitmap); DeleteDC(dc); ReleaseDC(nullptr,screen);
    return bitmap;
}

void updateTreeIcons() {
    if(!tree) return;
    int dpi=GetDpiForWindow(tree); if(dpi<=0) dpi=96;
    int size=max(16,MulDiv(16,dpi,96));
    HIMAGELIST images=ImageList_Create(size,size,ILC_COLOR24|ILC_MASK,2,1);
    if(!images) return;
    COLORREF ink=themeColor(Tone::Muted,dark?RGB(163,163,163):RGB(94,94,94),dark);
    for(bool folder:{true,false}) {
        HBITMAP icon=treeIconBitmap(size,folder,ink);
        ImageList_AddMasked(images,icon,RGB(255,0,255)); DeleteObject(icon);
    }
    TreeView_SetImageList(tree,images,TVSIL_NORMAL);
    if(treeIcons) ImageList_Destroy(treeIcons);
    treeIcons=images;
    TreeView_SetItemHeight(tree,max(MulDiv(24,dpi,96),size+6));
}

void themeFolder() {
    if(IsWindow(findTips)) {
        // A visual-style tooltip ignores TTM_SETTIP*COLOR. Disable that
        // style so the native control paints the actual palette colors,
        // while keeping its normal text measurement and hover behavior.
        SetWindowTheme(findTips,L"",L"");
        SendMessageW(findTips,TTM_SETTIPBKCOLOR,activePaletteTone(Tone::Surface),0);
        SendMessageW(findTips,TTM_SETTIPTEXTCOLOR,activePaletteTone(Tone::Text),0);
        // Tooltips are owned popups rather than children of the main window.
        // Repaint a currently open tip explicitly when the palette changes.
        if(IsWindowVisible(findTips)) {
            SendMessageW(findTips,TTM_UPDATE,0,0);
            RedrawWindow(findTips,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_FRAME|RDW_UPDATENOW);
        }
    }
    if (!tree || !filterBox) return;
    if(mainWindow) themeOwnedDialogCaption(mainWindow,dark,true);
    SetWindowTheme(tree,dark?L"DarkMode_Explorer":L"Explorer",nullptr);
    useThemedTreeFocus(tree);
    SetWindowTheme(tabs,dark?L"DarkMode_Explorer":L"Explorer",nullptr);
    themeTabScrollButtons(tabs);
    SetWindowTheme(preview,dark?L"DarkMode_Explorer":L"Explorer",nullptr);
    RedrawWindow(preview,nullptr,nullptr,RDW_INVALIDATE|RDW_FRAME|RDW_UPDATENOW);
    SetWindowTheme(statusBar,dark?L"DarkMode_Explorer":L"Explorer",nullptr);
    const COLORREF bg=themeColor(Tone::Sidebar,dark?RGB(31,31,31):RGB(249,249,249),dark);
    TreeView_SetBkColor(tree,bg);
    TreeView_SetTextColor(tree,themeColor(Tone::Text,dark?RGB(227,227,227):RGB(31,31,31),dark));
    updateTreeIcons();
    if (filterBrush) DeleteObject(filterBrush);
    filterBrush=CreateSolidBrush(themeColor(Tone::Body,dark?RGB(26,26,26):RGB(255,255,255),dark));
    InvalidateRect(filterBox,nullptr,TRUE);
    if (findBox) InvalidateRect(findBox,nullptr,TRUE);
    if (replaceBox) InvalidateRect(replaceBox,nullptr,TRUE);
    InvalidateRect(tree,nullptr,TRUE);
    themeVaultSearchControls();
}

