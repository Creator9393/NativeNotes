#pragma once
#include <windows.h>
#include <richedit.h>
#include <cstddef>
#include <string>
#include <vector>

struct InternalLink { std::wstring path; bool internal=false, broken=false; };
struct PreviewStream { const std::string* text; size_t offset; };
struct PreviewAction { CHARRANGE range; size_t sourceByte; bool checkbox; std::wstring url; bool internal=false; bool broken=false; bool wiki=false; std::wstring heading,block; };
struct PreviewTable {
    CHARRANGE first{}, last{};
    std::vector<int> edges;
    size_t index{};
    int firstColumn{},dpi{96};
    std::vector<LONG> lastRowPositions;
    size_t rowCount{},firstRow{};
};
struct TableDrag { bool active{}; size_t table{}; size_t boundary{}; int startX{}, currentX{}; };

std::vector<int> tableColumnEdges(const std::vector<std::vector<std::wstring>>& rows,int availablePixels,int dpi);
bool previewTableHit(HWND h,int x,int y,size_t& tableIndex,size_t& boundary);
LONG previewHeadingPosition(size_t sourceByte);
LONG previewBlockPosition(const std::wstring& id);
void updatePreview(bool preserveZoom=false);
const std::wstring& previewWarning();
void updatePreviewKeepingPosition();
void zoomPreviewKeepingPosition();
LRESULT CALLBACK previewProc(HWND h,UINT message,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR);
