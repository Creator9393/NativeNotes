#pragma once
#include "MarkdownPreview.h"

bool previewNativeRow(HWND h,LONG character,size_t columns);
bool resizePreviewTable(HWND h,const PreviewTable& table,size_t boundary,int edge);
void movePreviewTableGuide(HWND h,int x);
void clearPreviewTableGuide();
void cancelPreviewTableDrag(HWND h);
bool paintBufferedTableUpdate(HWND h);
