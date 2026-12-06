#pragma once
#include <windows.h>
#include <string>

std::string fieldText(HWND field);
void showFind(bool replace);
void hideFind();
void clearPaneFindState();
bool findNext(bool previous=false,bool initial=false,bool preserve=false);
void replaceOne();
void replaceAll();
void goToLineNumber(int line);
void showGoToLine();
LRESULT CALLBACK findTicksProc(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR);
LRESULT CALLBACK findFieldProc(HWND h,UINT message,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR);
