#pragma once
#include "MarkdownHeading.h"
#include <variant>
#include <vector>

struct CodeFence { wchar_t marker{}; size_t length{}; size_t indent{}; };
CodeFence openingFence(const std::wstring& line);
bool closingFence(const std::wstring& line,const CodeFence& fence);
bool indentedCodeLine(const std::wstring& line);
bool markdownTagCodeLine(const std::wstring& line,CodeFence& fence);
std::vector<std::wstring> tableCells(const std::wstring& line);
bool tableDivider(const std::wstring& line,size_t columns);

// Plain Markdown data. No reader HWND, colors, or RTF in the block parser.
struct MarkdownSourceLine {
    size_t start{},end{},next{};
    std::wstring text;
};
MarkdownSourceLine markdownSourceLine(const std::wstring& source,size_t start);

struct MarkdownListLine {
    size_t marker{},content{},checkboxAt{};
    int indent{};
    bool valid{},checkbox{},unordered{};
};
MarkdownListLine markdownListLine(const std::wstring& line);

struct MarkdownSkippedBlock {};
struct MarkdownCodeBlock {
    bool fenced{},trailingNewline{};
    std::wstring info;
    std::vector<std::wstring> lines;
};
enum class MarkdownCallout { None, Note, Tip, Warning, Important, Caution };
struct MarkdownQuoteLine {
    // Offsets into the original UTF-16 source. Keep quote fragments as
    // ranges so a long quote doesn't duplicate the whole note in memory.
    size_t source{},content{},end{};
    bool title{},code{};
};
struct MarkdownQuoteBlock {
    int depth{};
    MarkdownCallout callout=MarkdownCallout::None;
    std::vector<MarkdownQuoteLine> lines;
};
struct MarkdownTableBlock {
    std::vector<std::vector<std::wstring>> rows;
    std::vector<size_t> rowStarts;
};
struct MarkdownTextBlock {
    std::wstring line;
    MarkdownHeading heading;
    MarkdownListLine list;
    size_t bulletDepth{};
};
struct ParsedMarkdownBlock {
    size_t source{};
    std::variant<MarkdownSkippedBlock,MarkdownCodeBlock,MarkdownQuoteBlock,MarkdownTableBlock,MarkdownTextBlock> content;
};

// Consume one block at a time. Only the current block is retained, as in
// the former streaming renderer; the parser never owns a second document.
class MarkdownBlockParser {
    const std::wstring& source;
    size_t at{};
    bool previousParagraph=false,afterHeading=false,listContext=false;
    std::vector<int> listIndents;
    void resetListContext();
public:
    explicit MarkdownBlockParser(const std::wstring& text):source(text) {}
    bool next(ParsedMarkdownBlock& block);
};
