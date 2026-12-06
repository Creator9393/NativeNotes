#pragma once
#include <string>
#include <string_view>

struct WikiSpan {
    size_t end;
    bool literal;
    std::wstring label, target;
};
WikiSpan parseWikiSpan(const std::wstring& line,size_t start);

// The display label is independent of the note identity and its anchor.
struct WikiTarget {
    std::wstring note,heading,block;
};
WikiTarget parseWikiTarget(std::wstring_view target);

struct InlineCodeSpan {
    size_t end,first,last;
    bool closed;
};
InlineCodeSpan parseInlineCodeSpan(const std::wstring& line,size_t start);
