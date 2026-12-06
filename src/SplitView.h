#pragma once
#include <windows.h>
#include <vector>
#include "MarkdownPreview.h"

bool splitViewEnabled();
int activePane();
int splitRatio();
int paneOfTab(HWND tab);
int paneOfReader(HWND reader);
int paneAtScreenPoint(POINT where);
int selectedPaneDocument(int pane);
int documentForTab(HWND tab,int local);
int tabForDocument(int index);
std::vector<int> paneDocuments(int pane);
HWND paneTab(int pane);
HWND paneListButton(int pane);
HWND paneReader(int pane);
HWND paneFrame(int pane);
HWND splitDivider();
int paneFromListButton(HWND button);
bool isPaneTab(HWND tab);
void rebuildPaneTabs();
void refreshDocumentTab(int index);
void invalidatePaneTabs();
void selectSplitDocument(int index);
void activatePane(int pane,bool focus=false);
void activatePaneForWindow(HWND window);
bool toggleSplitView();
bool enableSplitView(bool duplicateCurrent=true);
void disableSplitView();
int duplicateDocumentInPane(int index,int pane,bool select=true);
bool moveDocumentToPane(int from,int pane,int localSlot);
void closeSplitDocument(int index);
void resetSplitViewForSession();
void restoreSplitSelections(int pane,int leftIndex,int rightIndex,int ratio);
void setSplitRatio(int ratio);
void layoutSplitViews(int x,int width,int tabTop,int top,int height);
RECT activePaneContentRect();
void refreshSplitAppearance(bool render=true);
void refreshSplitReaders(bool zoom=false);
void scheduleSplitReaderRefresh(HWND edit);
void processSplitReaderRefresh();
void stopSplitView();
int documentIndex(HWND edit);
bool sameDocument(HWND a,HWND b);
int otherDocumentView(int index);
void synchronizeDocumentMetadata(int source,bool retheme=false);
void setSharedReadOnly(HWND edit,bool readOnly);
void refreshSharedReadOnly(HWND edit);
bool paneContextTemporary();
void capturePaneScrolls();
inline constexpr UINT splitReaderRefreshMessage=WM_APP+20;

// Scoped rendering/painting of an inactive reader without making it the current pane.
class ScopedPaneView {
    int previous{-1};
    int previousActive{-1};
    bool previousRead{};
public:
    explicit ScopedPaneView(int pane);
    ~ScopedPaneView();
    ScopedPaneView(const ScopedPaneView&)=delete;
    ScopedPaneView& operator=(const ScopedPaneView&)=delete;
};
