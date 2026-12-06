#pragma once
#include <string>

struct MarkdownHeading {
    size_t level{};
    std::wstring text;
};
inline MarkdownHeading markdownHeading(const std::wstring& line) {
    const auto first=line.find_first_not_of(L' ');
    if(first>3) return {};
    auto end=first;
    while(end<line.size() && line[end]==L'#') ++end;
    if(end==first || end-first>6 || end==line.size() || (line[end]!=L' ' && line[end]!=L'\t')) return {};
    const auto title=line.find_first_not_of(L" \t",end);
    if(title==std::wstring::npos) return {};
    auto tail=line.find_last_not_of(L" \t")+1;
    auto closing=tail;
    while(closing>title && line[closing-1]==L'#') --closing;
    if(closing>title && closing<tail && (line[closing-1]==L' ' || line[closing-1]==L'\t'))
        tail=line.find_last_not_of(L" \t",closing-1)+1;
    return {end-first,line.substr(title,tail-title)};
}
