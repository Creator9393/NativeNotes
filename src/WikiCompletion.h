#pragma once
#include "VaultIndex.h"
#include <commctrl.h>

std::vector<std::wstring> wikiCompletionOptions(const VaultIndexSnapshot& index,const std::wstring& query,
                                                const std::filesystem::path& source);
bool handleWikiCompletionNotify(NMHDR* notification);
void refreshWikiCompletion(HWND edit);
void themeWikiCompletion(HWND edit);
