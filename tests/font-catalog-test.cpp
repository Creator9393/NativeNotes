#include "FontCatalog.h"
#include <windows.h>

int main() {
    for(int pass=0;pass<20;++pass) {
        auto fonts=installedFonts();
        if(fonts.empty() || installedFontFace(fonts,L"Consolas").empty()) return 1;
        for(const auto& font:fonts) if(font.name.empty() || font.face.empty() || font.face[0]==L'@') return 2;
    }
    return 0;
}
