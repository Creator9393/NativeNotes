#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include "Documents.h"
enum class FileOpenKind { Text, External, Executable };
enum class FileReadResult { Ok, Error, TooLarge };
std::wstring ioFilePath(const std::wstring& path);
FileRevision diskFileRevision(const std::wstring& path);
FileReadResult readDocumentBytes(const std::wstring& path,std::string& bytes,FileRevision& revision);
void replaceLoadedDocumentText(Document& doc,const std::string& contents);
FileOpenKind classifyFileOpen(const std::wstring& path);
void handleFileAction(HWND h,int id);
void openRecentFileCommand(HWND h,int id);
bool loadFile(const std::wstring& path,bool textOnly=false);
void queueStartupPaths(const wchar_t* commandLine);
const std::vector<std::wstring>& queuedStartupPaths();
size_t openLaunchPaths(const std::vector<std::wstring>& pending);
size_t openStartupPaths();
std::wstring chooseFile(bool save);
bool writeDocumentFile(int i,const std::wstring& path,FileRevision* savedRevision=nullptr);
std::wstring saveDialogInitialPath();
std::wstring fileDialogFallbackFolder();
bool saveDocument(int i,bool saveAs=false);
void printCurrent(bool showDialog);
void closeDocuments(int command);
void saveAllDocuments();
void reloadCurrent();
void saveCopyCurrent();
bool validRenameName(const std::wstring& name);
INT_PTR CALLBACK renameDialogProc(HWND dialog,UINT message,WPARAM w,LPARAM l);
bool chooseRenameName(std::wstring& name);
void renameCurrent();
void openCurrentFolder();
std::wstring currentFolderToOpen();
void trashCurrent();
void renameSelected();
bool commitTreeRename(const std::wstring& oldPath,const std::wstring& newPath);
bool permanentlyDeleteFile(const std::wstring& path);
void deleteSelected(bool permanent=false);
