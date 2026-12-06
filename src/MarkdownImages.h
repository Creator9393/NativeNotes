#pragma once
#include <filesystem>
#include <string>

struct MarkdownImageSpan {
    size_t end{};
    std::wstring target,alt;
    bool wiki{};
};
MarkdownImageSpan parseMarkdownImageSpan(const std::wstring& line,size_t start);
std::filesystem::path resolveMarkdownImage(const std::filesystem::path& note,const MarkdownImageSpan& image);
