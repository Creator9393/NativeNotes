#pragma once
#include "UiTextLayout.h"
#include "UiLanguage.h"
#include "../resources/SettingsUiStrings.h"
#include "../resources/UpdateStrings.h"
#include "../resources/ThemeStrings.h"
#include "../resources/GraphStrings.h"
#include "../resources/ImageStrings.h"
#include <initializer_list>

// Units are logical pixels. Derive horizontal groups and wrapped text
// heights using the font that is actually assigned to the controls.
struct SettingsTextLayout {
    int sidebar=194,labelSpan=155,bodyWidth=440,themeWidth=155,brightnessWidth=95,comboWidth=260;
    int folderButton=87,imageBrowse=64,imageReset=65,defaultApp=210,checkboxWidth=275;
    int webButtons[5]{77,77,77,77,85};
    int footerButton=87,guidanceHeight=36,restartHeight=24,footerTop=445;
    int left() const { return sidebar+21; }
    int field() const { return left()+labelSpan; }
    int right() const { return left()+bodyWidth; }
    int windowWidth() const { return right()+35; }
    int windowHeight() const { return footerTop+65; }
};
inline SettingsTextLayout settingsTextLayout(HDC dc,HFONT font,int dpi) {
    SettingsTextLayout out;
    const auto textWidth=[&](UINT id) {
        return uiLayout::logical(uiLayout::measure(dc,font,tr(id)).cx,dpi);
    };
    const auto widths=[&](std::initializer_list<UINT> ids,int padding) {
        int width=0;
        for(auto id:ids) width=(std::max)(width,textWidth(id)+padding);
        return width;
    };
    const auto button=[&](UINT id,int minimum) {
        return (std::max)(minimum,textWidth(id)+24);
    };
    out.sidebar=(std::max)(out.sidebar,widths({IDS_SETTINGS_GENERAL,IDS_SETTINGS_FILES,IDS_SETTINGS_WEB,IDS_SETTINGS_TITLE},42));
    out.labelSpan=(std::max)(out.labelSpan,widths({IDS_SETTINGS_THEME,IDS_SETTINGS_FONT,IDS_SETTINGS_SIZE,IDS_SETTINGS_TAB_SIZE,
        IDS_SETTINGS_DISPLAY_LANGUAGE,IDS_SETTINGS_HIDDEN,IDS_GRAPH_DEPTH},15));
    out.themeWidth=(std::max)(out.themeWidth,widths({IDS_THEME_DEFAULT,IDS_THEME_LAVENDER,IDS_THEME_PERIWINKLE,
        IDS_THEME_MAUVE,IDS_THEME_SAGE,IDS_THEME_WARMSAND},34));
    out.brightnessWidth=(std::max)(out.brightnessWidth,widths({IDS_THEME_LIGHT,IDS_THEME_DARK},34));
    out.comboWidth=(std::max)(out.comboWidth,widths({IDS_SETTINGS_LANGUAGE_SYSTEM,IDS_SETTINGS_LANGUAGE_KOREAN,
        IDS_SETTINGS_LANGUAGE_ENGLISH,IDS_SETTINGS_FOLLOW_EXPLORER,IDS_SETTINGS_ALWAYS_SHOW,
        IDS_SETTINGS_ALWAYS_HIDE,IDS_SETTINGS_FIXED_FONTS,IDS_SETTINGS_ALL_FONTS},34));
    out.folderButton=(std::max)(button(IDS_SETTINGS_BROWSE,out.folderButton),button(IDS_SETTINGS_CLEAR,out.folderButton));
    out.imageBrowse=button(IDS_IMAGE_VIEWER_BROWSE,out.imageBrowse);
    out.imageReset=button(IDS_IMAGE_VIEWER_RESET,out.imageReset);
    out.defaultApp=button(IDS_SETTINGS_DEFAULT_APP,out.defaultApp);
    out.checkboxWidth=(std::max)(out.checkboxWidth,widths({IDS_SETTINGS_SPACES,IDS_SETTINGS_WRAP,IDS_SETTINGS_NEW_WINDOW,IDS_UPDATE_AUTOMATIC},40));
    constexpr UINT webLabels[]{IDS_SETTINGS_ADD,IDS_SETTINGS_UPDATE,IDS_SETTINGS_DELETE,IDS_SETTINGS_UP,IDS_SETTINGS_DOWN};
    int webRow=47;
    for(int i=0;i<5;++i) { out.webButtons[i]=button(webLabels[i],out.webButtons[i]); webRow+=out.webButtons[i]; }
    out.footerButton=(std::max)(out.footerButton,widths({IDS_SETTINGS_OK,IDS_SETTINGS_CANCEL,IDS_SETTINGS_APPLY},24));
    out.bodyWidth=(std::max)({out.bodyWidth,webRow,out.labelSpan+out.themeWidth+10+out.brightnessWidth+25,
        out.labelSpan+out.comboWidth+25,out.labelSpan+150+out.folderButton+16,
        out.folderButton+248,out.imageBrowse+out.imageReset+16+248,
        out.defaultApp,out.checkboxWidth,out.footerButton*3+16,
        widths({IDS_SETTINGS_DEFAULT_FOLDER,IDS_IMAGE_VIEWER,IDS_SETTINGS_SEARCH_URL,IDS_SETTINGS_SITE_NAME},8)});
    const auto wrappedHeight=[&](UINT id,int minimum) {
        auto extent=uiLayout::measure(dc,font,tr(id),uiLayout::scale(out.bodyWidth,dpi));
        return (std::max)(minimum,uiLayout::logical(extent.cy,dpi)+4);
    };
    out.guidanceHeight=wrappedHeight(IDS_SETTINGS_DEFAULT_GUIDANCE,out.guidanceHeight);
    out.restartHeight=wrappedHeight(IDS_SETTINGS_LANGUAGE_RESTART,out.restartHeight);
    out.footerTop=(std::max)({out.footerTop,348+out.guidanceHeight+12,414+out.restartHeight+44});
    return out;
}
