#pragma once
#include "CodeHighlight.h"

// Disjoint from Lexilla Markdown, Scintilla's reserved styles, and tags.
inline constexpr int markdownFenceStyle=64;
// Lexilla's LINK also marks bare bracket pairs. Only our validated link
// spans may be underlined; task markers have their own non-link ink.
inline constexpr int markdownLinkStyle=121;
inline constexpr int markdownCheckboxStyle=122;
inline constexpr int markdownCodeStyle(CodeToken token) { return markdownFenceStyle+1+static_cast<int>(token); }
inline constexpr bool markdownFencedCodeStyle(int style) {
    return style>=markdownFenceStyle && style<markdownCodeStyle(CodeToken::Count);
}
void* wrapMarkdownEditorLexer(void* lexer);
