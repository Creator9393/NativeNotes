#pragma once
#include "PreviewRecovery.h"
#include "PreviewImages.h"
#include "PreviewCodeBlocks.h"
#include "PreviewCodeAppearance.h"

struct Document;
struct PendingPreviewAction {
    std::wstring label,url;
    size_t sourceByte{};
    bool checkbox{},internal{},broken{},wiki{},literal{};
    std::wstring heading,block;
};
struct PendingPreviewTable {
    std::vector<std::wstring> cells;
    size_t lastRow{};
    std::vector<int> edges;
    size_t index{};
    int firstColumn{},dpi{};
    size_t rowCount{},firstRow{};
};
// One composition pass. RTF and deferred metadata stay together until
// RichEdit accepts the stream (or recovery discards a rejected block).
struct PreviewRtfDocument {
    std::string rtf;
    std::vector<PendingPreviewAction> actions;
    std::vector<std::wstring> tags;
    std::vector<PendingPreviewTable> tables;
    std::vector<size_t> headings;
    std::vector<PreviewRtfCheckpoint> checkpoints;
    PreviewImageBuilder images;
    PreviewCodeBuilder codes;
    PreviewInlineCodeBuilder inlineCodes;
    PreviewRtfDocument(HWND reader,const std::wstring& path,int fontSize,int zoomNumerator,int zoomDenominator)
        :images(reader,path,zoomNumerator,zoomDenominator),codes(reader,fontSize) {}
};
PreviewRtfDocument composePreviewRtf(HWND reader,const Document& document,const std::wstring& source,
                                    const std::vector<size_t>& anchorLines,int fontSize,int zoomNumerator,int zoomDenominator);
