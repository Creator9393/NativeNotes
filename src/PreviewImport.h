#pragma once
#include "PreviewRtf.h"

struct PreviewImportResult {
    std::vector<CHARRANGE> rawRanges;
    bool emergency{};
};
PreviewImportResult importPreviewRtf(HWND reader,const std::wstring& source,PreviewRtfDocument& rendered,
                                     const std::filesystem::path& session,int fontSize,int zoomNumerator,int zoomDenominator,
                                     int& baseFontSize,std::wstring& warning);
void bindPreviewMetadata(HWND reader,PreviewRtfDocument& rendered,const PreviewImportResult& imported,
                         std::vector<PreviewAction>& actions,std::vector<PreviewTable>& tables);
