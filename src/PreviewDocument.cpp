#define UNICODE
#define _UNICODE
#include "AppState.h"
#include "PreviewPaneState.h"
#include "PreviewImport.h"
#include "PreviewTagBadges.h"
#include "PreviewTableResize.h"
#include "MarkdownPreviewInternal.h"
#include "PreviewNative.h"
#include "PreviewTheme.h"
#include "SplitView.h"
#include "Scintilla.h"
#include "TextUtil.h"
#include "NoteLinks.h"
#include "StatusBar.h"
#include "LargeDocument.h"
#include <cmath>
#include <cwctype>

namespace {
std::vector<size_t> previewHeadings;
std::vector<LONG> headingPositions;
int previewRendering=0;
std::wstring warning;
using Microsoft::WRL::ComPtr;
}
const std::wstring& previewWarning() { return warning; }
void exchangePreviewPaneState(PreviewPaneState& state) {
    previewActions.swap(state.actions); previewTables.swap(state.tables);
    previewHeadings.swap(state.headings); warning.swap(state.warning);
    headingPositions.swap(state.headingPositions);
    exchangePreviewBadges(state.badges);
    std::swap(hoveredWiki,state.hovered); std::swap(previewBaseFontSize,state.baseFont);
    std::swap(tableDrag,state.drag); std::swap(previewHighlightsValid,state.highlights);
}
LONG previewHeadingPosition(size_t sourceByte) {
    const auto target=std::lower_bound(previewHeadings.begin(),previewHeadings.end(),sourceByte);
    if(previewRendering || !preview || target==previewHeadings.end() || *target!=sourceByte) return -1;
    if(headingPositions.size()!=previewHeadings.size()) {
        // Native paragraph positions remain correct even when tables introduce
        // extra paragraph/cell separators in GetWindowText/EM_GETTEXTRANGE.
        headingPositions.assign(previewHeadings.size(),-1);
        auto document=previewNativeDocument(preview);
        ComPtr<ITextRange> range;
        if(document && SUCCEEDED(document->Range(0,0,range.GetAddressOf()))) {
            size_t matched=0;
            LONG previous=-1;
            while(matched<headingPositions.size()) {
                LONG position=0,moved=0; float spacing=0;
                if(FAILED(range->GetStart(&position)) || position<=previous) break;
                ComPtr<ITextPara> paragraph;
                if(SUCCEEDED(range->GetPara(paragraph.GetAddressOf())) && paragraph &&
                   SUCCEEDED(paragraph->GetSpaceBefore(&spacing)) && std::abs(spacing-previewHeadingSpaceBefore/20.0f)<0.1f)
                    headingPositions[matched++]=position;
                previous=position;
                if(FAILED(range->Move(tomParagraph,1,&moved)) || moved<=0) break;
            }
        }
    }
    return headingPositions[target-previewHeadings.begin()];
}
LONG previewBlockPosition(const std::wstring& id) {
    if(previewRendering || !preview || id.empty()) return -1;
    auto document=previewNativeDocument(preview);
    if(!document) return -1;
    const auto marker=L"^"+id;
    LONG from=0;
    for(;;) {
        FINDTEXTEXW find{{from,-1},const_cast<wchar_t*>(marker.c_str()),{-1,-1}};
        if(SendMessageW(preview,EM_FINDTEXTEXW,FR_DOWN|FR_MATCHCASE,reinterpret_cast<LPARAM>(&find))<0) return -1;
        from=find.chrgText.cpMax;
        if(auto end=previewCodeEndAt(preview,find.chrgText);end>=0) { from=end; continue; }
        wchar_t after[2]{};
        TEXTRANGEW following{{from,from+1},after};
        SendMessageW(preview,EM_GETTEXTRANGE,0,reinterpret_cast<LPARAM>(&following));
        if(iswalnum(after[0]) || after[0]==L'-' || after[0]==L'_') continue;
        ComPtr<ITextRange> range; ComPtr<ITextFont> font;
        LONG protectedRun=0;
        if(SUCCEEDED(document->Range(find.chrgText.cpMin,from,range.GetAddressOf())) &&
           SUCCEEDED(range->GetFont(font.GetAddressOf())) && font &&
           SUCCEEDED(font->GetProtected(&protectedRun)) && protectedRun==tomTrue) return find.chrgText.cpMin;
    }
}

void updatePreview(bool preserveZoom) {
    struct RenderGuard { RenderGuard(){++previewRendering;} ~RenderGuard(){--previewRendering;} } guard;
    cancelPreviewTableDrag(preview);
    auto previousWarning=std::move(warning);
    warning.clear();
    previewHeadings.clear(); headingPositions.clear();
    previewActions.clear(); previewTables.clear();
    clearPreviewImages(preview); clearPreviewCodeBlocks(preview); clearPreviewInlineCodes(preview);
    previewHighlightsValid=false;
    updatePreviewTagBadges({});
    if(!preview || active<0) return;
    configurePreviewCodeWrap(preview,editorWrap);
    int zoomNumerator=0,zoomDenominator=0;
    if(preserveZoom) SendMessageW(preview,EM_GETZOOM,reinterpret_cast<WPARAM>(&zoomNumerator),reinterpret_cast<LPARAM>(&zoomDenominator));
    const int fontSize=preserveZoom && zoomNumerator>0 && zoomDenominator>0?previewBaseFontSize:editorFontSize;
    hoveredWiki=std::wstring::npos;
    const auto& document=documents[active];
    if(largeDocument(document.edit)) {
        warning=wikiUiText(IDS_LARGE_MODE);
        SetWindowTextW(preview,warning.c_str());
        if(!paneContextTemporary()) updateStatus();
        return;
    }
    auto length=static_cast<size_t>(sci(document.edit,SCI_GETLENGTH));
    std::string bytes(length+1,'\0'); sci(document.edit,SCI_GETTEXT,length+1,reinterpret_cast<LPARAM>(bytes.data())); bytes.resize(length);
    std::wstring source=wideUtf8(bytes);
    const auto anchorLines=bytes.find('^')==std::string::npos?std::vector<size_t>{}:markdownDocumentBlockLines(bytes);

    // 1. The streaming Markdown parser feeds the RTF composer.
    auto rendered=composePreviewRtf(preview,document,source,anchorLines,fontSize,zoomNumerator,zoomDenominator);
    // 2. Import exactly that RTF, with the established recovery behavior.
    auto imported=importPreviewRtf(preview,source,rendered,sessionPath,fontSize,zoomNumerator,zoomDenominator,previewBaseFontSize,warning);
    previewHeadings=std::move(rendered.headings);
    if(previousWarning!=warning && !paneContextTemporary()) updateStatus();
    if(imported.emergency) { previewHeadings.clear(); return; }
    // 3. Bind native offsets only after a successful import.
    bindPreviewMetadata(preview,rendered,imported,previewActions,previewTables);
    updatePreviewTagBadges(rendered.tags);
    previewHighlightsValid=false;
}
