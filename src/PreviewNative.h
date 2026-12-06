#pragma once
#include <windows.h>
#include <richedit.h>
#include <richole.h>
#include <tom.h>
#include <wrl/client.h>
#include <string>

// The native reader's character offsets, TOM interface and DPI/zoom
// conversions are shared by import, navigation and all overlay painters.
Microsoft::WRL::ComPtr<ITextDocument> previewNativeDocument(HWND reader);
std::wstring nativePreviewRawText(HWND reader);
POINTL previewNativePosition(HWND reader,LONG cp);
int previewDpi(HWND reader);
int previewZoomedDpi(int dpi,int numerator,int denominator);
int previewEffectiveDpi(HWND reader,int baseDpi);
inline int previewEffectiveDpi(HWND reader) { return previewEffectiveDpi(reader,previewDpi(reader)); }
