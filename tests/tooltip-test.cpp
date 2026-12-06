#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include <cstdio>
#include <uxtheme.h>
#include "ViewActions.h"

namespace {
bool tooltipThemeMatches(ThemePreset preset,bool night) {
  const auto& palette=themePalettes[static_cast<int>(preset)][night];
  const auto background=paletteTone(palette,night,Tone::Surface);
  const auto text=paletteTone(palette,night,Tone::Text);
  // Color setters are ignored by a visual-style tooltip, so assert the
  // control has no applied tooltip visual style as well as both colors.
  if(HTHEME themed=OpenThemeData(findTips,L"TOOLTIP")) { CloseThemeData(themed); return false; }
  return static_cast<COLORREF>(SendMessageW(findTips,TTM_GETTIPBKCOLOR,0,0))==background &&
         static_cast<COLORREF>(SendMessageW(findTips,TTM_GETTIPTEXTCOLOR,0,0))==text;
}
bool tooltipToolsUnchanged(int expectedCount,LRESULT expectedWidth) {
  if(SendMessageW(findTips,TTM_GETTOOLCOUNT,0,0)!=expectedCount ||
     SendMessageW(findTips,TTM_GETMAXTIPWIDTH,0,0)!=expectedWidth) return false;
  for(int index=0;index<toolbarButtonCount;++index) {
    wchar_t text[1024]{};
    TTTOOLINFOW info{}; info.cbSize=TTTOOLINFOW_V2_SIZE;
    info.hwnd=toolbar; info.uId=static_cast<UINT_PTR>(index+1); info.lpszText=text;
    SendMessageW(findTips,TTM_GETTEXTW,std::size(text),reinterpret_cast<LPARAM>(&info));
    if(std::wstring(text)!=toolbarButtonTip(index)) return false;
  }
  return true;
}
}

int main() {
  if(findVisible) return 4;
  Gdiplus::GdiplusStartupInput graphicsInput{};
  if(Gdiplus::GdiplusStartup(&graphicsToken,&graphicsInput,nullptr)!=Gdiplus::Ok) return 24;
  struct GraphicsCleanup { ~GraphicsCleanup() { Gdiplus::GdiplusShutdown(graphicsToken); } } graphicsCleanup;
  auto instance=GetModuleHandleW(nullptr);
  LoadLibraryW(L"Scintilla.dll");
  WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc; RegisterClassW(&bar);
  WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
  HWND h=CreateWindowExW(0,L"NativeNotesWindow",L"Tooltip test",WS_OVERLAPPEDWINDOW,0,0,800,600,nullptr,nullptr,instance,nullptr);
  struct WindowCleanup { HWND h; ~WindowCleanup() { if(IsWindow(h)) DestroyWindow(h); } } cleanup{h};
  if(IsWindowVisible(findBox) || IsWindowVisible(findCaseButton)) return 5;
  wchar_t titleText[256]{}; GetWindowTextW(h,titleText,256);
  if(std::wstring(titleText).find(L"NativeNotes")==std::wstring::npos) return 6;
  std::printf("main=%d tips=%d count=%lld error=%lu\n",IsWindow(h),IsWindow(findTips),static_cast<long long>(SendMessageW(findTips,TTM_GETTOOLCOUNT,0,0)),GetLastError());
  int count=static_cast<int>(SendMessageW(findTips,TTM_GETTOOLCOUNT,0,0)); std::printf("registered=%d\n",count); if(count!=13+toolbarButtonCount) return 2; for(int i=1;i<=toolbarButtonCount;++i) { TTTOOLINFOW info{}; info.cbSize=TTTOOLINFOW_V2_SIZE; info.hwnd=toolbar; info.uId=i; if(!SendMessageW(findTips,TTM_GETTOOLINFOW,0,reinterpret_cast<LPARAM>(&info))) return 3; }
  for(HWND button : {findCloseButton,replaceButton,replaceAllButton,statusBar}) { TTTOOLINFOW info{}; info.cbSize=TTTOOLINFOW_V2_SIZE; info.uFlags=TTF_IDISHWND; info.hwnd=h; info.uId=reinterpret_cast<UINT_PTR>(button); if(!IsWindow(button) || !SendMessageW(findTips,TTM_GETTOOLINFOW,0,reinterpret_cast<LPARAM>(&info))) return 23; }
  // Exercise the hidden native control without showing or hovering a popup
  // on the real desktop. Startup and every palette transition use the same
  // production theme application (sessionPath is empty in this fixture).
  const ThemePreset savedPreset=themePreset; const bool savedDark=dark;
  const auto maxTipWidth=SendMessageW(findTips,TTM_GETMAXTIPWIDTH,0,0);
  if(!tooltipThemeMatches(savedPreset,savedDark)) return 25;
  for(int preset=0;preset<themePresetCount;++preset) for(bool night:{false,true}) {
    const auto selected=static_cast<ThemePreset>(preset);
    applyThemeSelection(h,selected,night);
    if(!tooltipThemeMatches(selected,night) || !tooltipToolsUnchanged(count,maxTipWidth)) {
      std::printf("Tooltip theme regression: preset=%d dark=%d\n",preset,night);
      return 26;
    }
  }
  applyThemeSelection(h,savedPreset,savedDark);
  if(!tooltipThemeMatches(savedPreset,savedDark) || !tooltipToolsUnchanged(count,maxTipWidth)) return 27;
  if(!IsWindow(tabListButton) || !treeIcons || ImageList_GetImageCount(treeIcons)!=2 || !TreeView_GetImageList(tree,TVSIL_NORMAL)) return 9;
  auto treeStyle=static_cast<DWORD>(GetWindowLongPtrW(tree,GWL_STYLE));
  if(!(treeStyle&TVS_NOHSCROLL) || (treeStyle&TVS_HASLINES)) return 13;
  auto statusSample=utf8(L"가나\r\n다");
  sci(documents[active].edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(statusSample.c_str()));
  sci(documents[active].edit,SCI_GOTOPOS,sci(documents[active].edit,SCI_GETLENGTH));
  updateStatus();
  if(statusFields[0]!=L"줄 2, 열 2" || statusFields[1]!=L"4자" ||
     statusFields[2]!=L"Markdown" || statusFields[3]!=L"UTF-8" || statusFields[4]!=L"CRLF" || statusFields[5]!=L"100%") return 19;
  documents[active].bom=true; editorFontSize=21; updateStatus();
  if(statusFields[3]!=L"UTF-8 BOM" || statusFields[5]!=L"150%") return 20;
  documents[active].bom=false; editorFontSize=14;
  if(detectLineEnding("one\ntwo")!=L"LF" || detectLineEnding("one\rtwo")!=L"CR" || detectLineEnding("one\r\ntwo\n")!=L"혼합") return 21;
  auto folder=std::filesystem::temp_directory_path()/(L"NativeNotesLinkClickTest-"+std::to_wstring(GetCurrentProcessId()));
  std::filesystem::create_directories(folder);
  auto target=folder/L"대상.md";
  { std::ofstream file(target,std::ios::binary); file << "# destination\n"; }
  documents[active].path=(folder/L"시작.md").wstring();
  auto source=utf8(L"[[대상]]");
  sci(documents[active].edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(source.c_str()));
  readMode=true; updatePreview();
  if(previewActions.size()!=1 || previewActions[0].broken) return 7;
  POINTL point{};
  SendMessageW(preview,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&point),previewActions[0].range.cpMin);
  previewProc(preview,WM_LBUTTONUP,0,MAKELPARAM(point.x+2,point.y+2),0,0);
  if(documents.size()!=2 || documents[active].path!=target.wstring()) return 8;
  SendMessageW(h,WM_COMMAND,ID_TAB_NEXT,0);
  if(active!=0) return 17;
  SendMessageW(h,WM_COMMAND,ID_TAB_PREVIOUS,0);
  if(active!=1 || documents[active].path!=target.wstring()) return 18;
  rootFolder=folder.wstring(); refreshTree(); syncTreeSelection();
  if(selectedTreePath()!=target.wstring()) return 12;
  auto subfolder=folder/L"12-folder";
  std::filesystem::create_directory(subfolder);
  { std::ofstream file(subfolder/L"child.md",std::ios::binary); file << "child\n"; }
  for(int i=0;i<12;++i) { std::ofstream file(folder/(L"file"+std::to_wstring(i)+L".md"),std::ios::binary); file << "test\n"; }
  refreshTree(); MoveWindow(tree,0,0,248,120,TRUE);
  auto folderItem=findTreePath(TreeView_GetRoot(tree),subfolder.wstring());
  if(!folderItem) return 14;
  TreeView_SelectItem(tree,folderItem);
  auto topBefore=TreeView_GetFirstVisible(tree);
  NMTVKEYDOWN enter{}; enter.hdr.hwndFrom=tree; enter.hdr.code=TVN_KEYDOWN; enter.wVKey=VK_RETURN;
  SendMessageW(h,WM_NOTIFY,0,reinterpret_cast<LPARAM>(&enter));
  MSG pending{}; while(PeekMessageW(&pending,h,WM_APP+5,WM_APP+5,PM_REMOVE)) DispatchMessageW(&pending);
  if(!(TreeView_GetItemState(tree,folderItem,TVIS_EXPANDED)&TVIS_EXPANDED) || TreeView_GetFirstVisible(tree)!=topBefore) return 15;
  SendMessageW(h,WM_NOTIFY,0,reinterpret_cast<LPARAM>(&enter));
  if(TreeView_GetItemState(tree,folderItem,TVIS_EXPANDED)&TVIS_EXPANDED) return 16;
  TreeView_Expand(tree,folderItem,TVE_EXPAND);
  while(PeekMessageW(&pending,h,WM_APP+5,WM_APP+5,PM_REMOVE)) DispatchMessageW(&pending);
  auto visibleBeforeRefresh=treeItemPath(TreeView_GetFirstVisible(tree));
  { std::ofstream file(subfolder/L"newly-added.md",std::ios::binary); file << "new\n"; }
  SendMessageW(h,WM_COMMAND,ID_REFRESH,0);
  auto refreshedFolder=findTreePath(TreeView_GetRoot(tree),subfolder.wstring());
  if(!refreshedFolder || !(TreeView_GetItemState(tree,refreshedFolder,TVIS_EXPANDED)&TVIS_EXPANDED) ||
     !findTreePath(TreeView_GetChild(tree,refreshedFolder),(subfolder/L"newly-added.md").wstring()) ||
     treeItemPath(TreeView_GetFirstVisible(tree))!=visibleBeforeRefresh) return 22;
  auto longName=std::wstring(100,L'가')+L".md";
  if(tabLabel(Document{nullptr,longName,false,false}).find(L"…")==std::wstring::npos) return 10;
  for(int i=0;i<12;++i) newDocument(L"긴_탭_이름_"+std::to_wstring(i)+std::wstring(40,L'가')+L".md");
  RECT first{}, last{}, list{};
  TabCtrl_GetItemRect(tabs,0,&first);
  TabCtrl_GetItemRect(tabs,TabCtrl_GetItemCount(tabs)-1,&last);
  GetWindowRect(tabListButton,&list);
  if(TabCtrl_GetItemCount(tabs)!=14 || first.right-first.left>230 || last.right-last.left>230 || list.right-list.left!=28) return 11;
  std::filesystem::remove_all(folder);
  DestroyWindow(h);
  return 0;
}


