#pragma once
#include "VaultIndex.h"
#include <string_view>

struct BacklinkRow {
    std::filesystem::path path;
    std::wstring snippet;
    size_t byteOffset{};
    int line{};
};
std::shared_ptr<const VaultIndexSnapshot> currentVaultIndex();
std::filesystem::path noteTargetFile(const std::wstring& target);
void appendMarkdownWikiLinks(const std::wstring& line,std::vector<std::wstring>& links);
std::vector<std::wstring> markdownDocumentLinks(std::string_view text);
size_t markdownBlockMarker(const std::wstring& line);
std::vector<size_t> markdownDocumentBlockLines(std::string_view text);
std::filesystem::path indexedNotePath(const VaultIndexSnapshot& index,const std::wstring& target,
                                      const std::filesystem::path& source);
inline constexpr size_t backlinkDisplayLimit=5000;
std::vector<BacklinkRow> noteBacklinks(const VaultIndexSnapshot& index,const std::filesystem::path& note,
                                     bool* truncated=nullptr);
std::wstring wikiUiText(UINT id);
std::filesystem::path createMissingLinkNote(const std::filesystem::path& root,const std::wstring& target);
bool jumpToNoteHeading(const std::wstring& heading);
bool jumpToNoteBlock(const std::wstring& id);
void openInternalPreviewLink(std::wstring path,std::wstring heading,bool broken,std::wstring block={});
void navigateBacklink(const BacklinkRow& row);
void showNoteToast(HWND owner,const std::wstring& text);
void scrollPreviewToPosition(LONG position);
