#pragma once
#include "MarkdownPreview.h"
struct PreviewBadge { CHARRANGE range; std::wstring name; };
struct PreviewPaneState {
    std::vector<PreviewAction> actions;
    std::vector<PreviewTable> tables;
    std::vector<size_t> headings;
    std::vector<LONG> headingPositions;
    std::vector<PreviewBadge> badges;
    std::wstring warning;
    size_t hovered=std::wstring::npos;
    int baseFont=14;
    TableDrag drag{};
    bool highlights{};
};
void exchangePreviewPaneState(PreviewPaneState& state);
