#include "SettingsTextLayout.h"
#include "../resources/DocumentUiStrings.h"
#include "../resources/DialogStrings.h"
#include "../resources/WikiStrings.h"
#include <cstdio>
#include <vector>

// GDI draws the exact production font and localized text into private DIBs.
// Compare the ink of the allocated rectangle with an unclipped reference
// (same wrap width when multiline). No screen capture or DPI setting change.
namespace {
size_t rasterInk(HDC dc,HFONT font,const wchar_t* text,int width,int height,bool wrap) {
    if(width<1 || height<1 || width>4000 || height>4000) return 0;
    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=width; info.bmiHeader.biHeight=-height;
    info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32; info.bmiHeader.biCompression=BI_RGB;
    void* bits=nullptr;
    auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if(!bitmap || !bits) return 0;
    auto oldBitmap=SelectObject(dc,bitmap);
    auto* pixels=static_cast<DWORD*>(bits);
    std::fill_n(pixels,static_cast<size_t>(width)*height,0x00ffffff);
    auto oldFont=SelectObject(dc,font);
    SetBkMode(dc,TRANSPARENT); SetTextColor(dc,RGB(0,0,0));
    RECT bounds{0,0,width,height};
    DrawTextW(dc,text,-1,&bounds,DT_NOPREFIX|(wrap?DT_WORDBREAK:DT_SINGLELINE));
    GdiFlush();
    size_t result=0;
    for(size_t i=0;i<static_cast<size_t>(width)*height;++i)
        if((pixels[i]&0x00ffffff)!=0x00ffffff) ++result;
    SelectObject(dc,oldFont); SelectObject(dc,oldBitmap); DeleteObject(bitmap);
    return result;
}
bool noClip(HDC dc,HFONT font,UINT id,int width,int height,bool wrap=false) {
    const auto text=tr(id);
    auto actual=rasterInk(dc,font,text,width,height,wrap);
    auto expected=rasterInk(dc,font,text,width+(wrap?0:200),height+200,wrap);
    if(!expected || actual!=expected) {
        std::printf("Resource %u: ink clipped (%zu/%zu), %dx%d\n",id,actual,expected,width,height);
        return false;
    }
    return true;
}
bool settingsFit(HDC dc,HFONT font,int dpi) {
    const auto layout=settingsTextLayout(dc,font,dpi);
    const auto s=[&](int size){return uiLayout::scale(size,dpi);};
    const auto fit=[&](std::initializer_list<UINT> ids,int width,int height,bool wrap=false) {
        for(auto id:ids) if(!noClip(dc,font,id,s(width),s(height),wrap)) return false;
        return true;
    };
    if(layout.bodyWidth<layout.labelSpan+layout.themeWidth+10+layout.brightnessWidth ||
       layout.bodyWidth<layout.labelSpan+150+layout.folderButton+16 ||
       layout.footerTop<414+layout.restartHeight || layout.footerTop<348+layout.guidanceHeight) return false;
    if(!fit({IDS_SETTINGS_GENERAL,IDS_SETTINGS_FILES,IDS_SETTINGS_WEB},layout.sidebar-37,40) ||
       !fit({IDS_SETTINGS_THEME,IDS_SETTINGS_FONT,IDS_SETTINGS_SIZE,IDS_SETTINGS_TAB_SIZE,
             IDS_SETTINGS_DISPLAY_LANGUAGE,IDS_SETTINGS_HIDDEN,IDS_GRAPH_DEPTH},layout.labelSpan-10,24) ||
       !fit({IDS_THEME_DEFAULT,IDS_THEME_LAVENDER,IDS_THEME_PERIWINKLE,IDS_THEME_MAUVE,
             IDS_THEME_SAGE,IDS_THEME_WARMSAND},layout.themeWidth-34,28) ||
       !fit({IDS_THEME_LIGHT,IDS_THEME_DARK},layout.brightnessWidth-34,28) ||
       !fit({IDS_SETTINGS_LANGUAGE_SYSTEM,IDS_SETTINGS_LANGUAGE_KOREAN,IDS_SETTINGS_LANGUAGE_ENGLISH,
             IDS_SETTINGS_FOLLOW_EXPLORER,IDS_SETTINGS_ALWAYS_SHOW,IDS_SETTINGS_ALWAYS_HIDE,
             IDS_SETTINGS_FIXED_FONTS,IDS_SETTINGS_ALL_FONTS},layout.comboWidth-34,28) ||
       !fit({IDS_SETTINGS_SPACES,IDS_SETTINGS_WRAP,IDS_UPDATE_AUTOMATIC},layout.checkboxWidth-31,32) ||
       !fit({IDS_SETTINGS_DEFAULT_FOLDER,IDS_IMAGE_VIEWER,IDS_SETTINGS_SEARCH_URL,IDS_SETTINGS_SITE_NAME},layout.bodyWidth,24) ||
       !fit({IDS_SETTINGS_BROWSE,IDS_SETTINGS_CLEAR},layout.folderButton-24,30) ||
       !fit({IDS_IMAGE_VIEWER_BROWSE},layout.imageBrowse-24,30) ||
       !fit({IDS_IMAGE_VIEWER_RESET},layout.imageReset-24,30) ||
       !fit({IDS_SETTINGS_DEFAULT_APP},layout.defaultApp-24,26) ||
       !fit({IDS_SETTINGS_OK,IDS_SETTINGS_CANCEL,IDS_SETTINGS_APPLY},layout.footerButton-24,32) ||
       !fit({IDS_SETTINGS_DEFAULT_GUIDANCE},layout.bodyWidth,layout.guidanceHeight,true) ||
       !fit({IDS_SETTINGS_LANGUAGE_RESTART},layout.bodyWidth,layout.restartHeight,true)) return false;
    const UINT webLabels[]{IDS_SETTINGS_ADD,IDS_SETTINGS_UPDATE,IDS_SETTINGS_DELETE,IDS_SETTINGS_UP,IDS_SETTINGS_DOWN};
    for(int i=0;i<5;++i) if(!fit({webLabels[i]},layout.webButtons[i]-24,32)) return false;
    return true;
}
bool inputFit(HDC dc,HFONT font,int dpi) {
    for(UINT action:{IDS_DOC_GOTO,IDS_DOC_RENAME}) {
        auto caption=action==IDS_DOC_GOTO?uiFormat(IDS_DOC_GOTO_LINE_RANGE,{L"1000000"}):uiText(IDS_DOC_RENAME_CAPTION);
        auto layout=uiLayout::inputDialog(dc,font,dpi,uiLayout::scale(230,dpi),caption.c_str(),tr(action),tr(IDS_DOC_CANCEL));
        if(layout.buttonY<layout.entryY+layout.entryHeight ||
           layout.width<layout.okWidth+layout.cancelWidth+layout.gap+layout.margin*2 ||
           layout.height<layout.buttonY+layout.buttonHeight+layout.margin) return false;
        auto actual=rasterInk(dc,font,caption.c_str(),layout.width-2*layout.margin,layout.labelHeight,false);
        auto reference=rasterInk(dc,font,caption.c_str(),layout.width+200,layout.labelHeight+200,false);
        if(!actual || actual!=reference ||
           !noClip(dc,font,action,layout.okWidth-uiLayout::scale(24,dpi),layout.buttonHeight) ||
           !noClip(dc,font,IDS_DOC_CANCEL,layout.cancelWidth-uiLayout::scale(24,dpi),layout.buttonHeight)) return false;
    }
    return true;
}
}
int main() {
    auto dc=CreateCompatibleDC(nullptr);
    if(!dc) return 1;
    for(auto language:{DisplayLanguage::Korean,DisplayLanguage::English}) {
        setActiveDisplayLanguage(language);
        for(int dpi:{96,120,144}) {
            auto font=CreateFontW(-MulDiv(10,dpi,72),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
            const bool passed=font && settingsFit(dc,font,dpi) && inputFit(dc,font,dpi);
            if(font) DeleteObject(font);
            if(!passed) { std::printf("Layout failed: language=%d DPI=%d\n",int(language),dpi); DeleteDC(dc); return 2; }
            std::printf("Layout and raster ink verified: language=%d DPI=%d\n",int(language),dpi);
        }
    }
    DeleteDC(dc);
    return 0;
}
