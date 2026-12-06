#pragma once
#include "SyntaxHighlight.h"
#include <memory>
#include <vector>

enum class CodeToken : unsigned char { Text, Keyword, String, Number, Comment, Function, Property, Count };
struct CodeRun { size_t first{},end{}; CodeToken token{}; };
struct HighlightedCode {
    // UTF-16 offsets refer to code (normalized LF), not to the Markdown source.
    std::wstring code;
    std::vector<CodeRun> runs;
    // Corresponding UTF-8 byte offsets, for Scintilla's Markdown editor.
    std::vector<CodeRun> byteRuns;
};
struct CodeLanguage { SyntaxLanguage syntax=SyntaxLanguage::Plain; std::wstring label; };
struct CodeCacheStats { size_t lexed{},hits{},entries{},bytes{}; };
constexpr size_t codeCacheBudget=16*1024*1024;
CodeLanguage codeFenceLanguage(const std::wstring& info);
COLORREF codeTokenInk(CodeToken token);
std::shared_ptr<const HighlightedCode> highlightCode(SyntaxLanguage language,const std::wstring& code);
CodeCacheStats codeHighlightCacheStats();
void clearCodeHighlightCache();
