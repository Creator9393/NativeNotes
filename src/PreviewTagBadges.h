#pragma once
#include <windows.h>
#include <string>
#include <vector>

struct PreviewBadge;
void exchangePreviewBadges(std::vector<PreviewBadge>& other);
void updatePreviewTagBadges(const std::vector<std::wstring>& names);
bool openPreviewTagAt(LONG position);
void paintPreviewTagBadges(HWND view,HDC dc);
void redrawPreviewTagBadges();
