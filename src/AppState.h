#pragma once
#include <windows.h>
#include <commctrl.h>
#include <richedit.h>
#include <array>
#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "MarkdownPreview.h"
#include "FileTree.h"
#include "Documents.h"
#include "BacklinkPanel.h"

using CreateLexerFn=void* (__stdcall *)(const char*);

extern HWND mainWindow,toolbar,tabs,tabListButton,sidebarToggle,preview,statusBar,tree,filterBox,findBox,replaceBox,findButton,findPreviousButton,findCaseButton,findWordButton,findRegexButton,findTips,findTicks,replaceButton,replaceAllButton,findCloseButton;
extern HIMAGELIST treeIcons;
extern HTREEITEM treeFirstVisibleBeforeExpand;
extern bool restoringTree;
extern TreeRefreshState refreshState;
extern std::wstring lastSelectedFolder;
extern int tabHover;
extern ULONG_PTR graphicsToken;
extern HICON currentSmallIcon,currentBigIcon;
extern HWND toolbarButtons[7];
extern HFONT uiFont,uiBoldFont;
extern HBRUSH filterBrush,menuBrush;
extern std::wstring statusText;
extern std::array<std::wstring,6> statusFields;
extern std::vector<std::unique_ptr<std::wstring>> menuLabels,recentMenuLabels;
extern std::vector<const std::wstring*> topMenuLabels;
extern HMODULE lexillaLibrary;
extern CreateLexerFn createLexer;
extern std::vector<Document> documents;
extern std::vector<PreviewAction> previewActions;
extern std::vector<PreviewTable> previewTables;
extern TableDrag tableDrag;
extern std::vector<std::unique_ptr<std::wstring>> treePaths;
extern std::wstring rootFolder;
extern std::wstring lastSaveFolder;
extern std::wstring defaultSaveFolder;
extern std::vector<std::wstring> recentFiles,recentlyClosedFiles;
extern HMENU recentMenu;
extern std::filesystem::path sessionPath;
extern WINDOWPLACEMENT savedPlacement;
extern bool hasSavedPlacement;
extern std::atomic<unsigned long long> searchGeneration;
extern std::mutex searchMutex;
extern std::condition_variable searchWake;
extern std::thread searchThread;
extern bool searchStop,searchPending;
extern std::wstring pendingRoot,pendingQuery;
extern unsigned long long pendingGeneration,readyGeneration;
extern std::vector<std::wstring> readyPaths;
extern int active;
extern bool dark;
extern bool editorWrap,showWhitespace,showLineEnds,alwaysOnTop;
extern int editorFontSize,previewBaseFontSize;
extern std::string editorFontName;
extern int editorTabWidth;
extern bool editorUseSpaces;
extern bool readMode,sidebarCollapsed,findVisible,replaceVisible,focusMode;
extern int findCurrent,findTotal;
extern bool findCase,findWord,findRegex,findRegexError,previewHighlightsValid,findRefreshPending;
extern std::vector<CHARRANGE> findMatches;
extern std::wstring findHighlightKey;
extern int vaultPanelWidth,backlinkPanelWidth;
extern bool rightPanelOpen;
extern RightPanelTab rightPanelTab;
extern int localGraphDepth;
