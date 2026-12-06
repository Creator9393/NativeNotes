#pragma once
#include <string>
#include <vector>

struct InstalledFont {
    std::wstring name;
    std::wstring face;
};

std::vector<InstalledFont> installedFonts();
std::vector<InstalledFont> preferredFixedFonts(const std::vector<InstalledFont>& fonts);
std::wstring installedFontFace(const std::vector<InstalledFont>& fonts,const std::wstring& name);
