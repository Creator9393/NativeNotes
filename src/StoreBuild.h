#pragma once

// Defined only by "build.cmd store" (Microsoft Store MSIX package). The Store
// updates the app and the package manifest registers aliases and file types.
#ifdef NATIVENOTES_STORE
inline constexpr bool storeBuild=true;
// Settings, session, caches and logs stay separate from the setup edition.
inline constexpr wchar_t settingsFolderName[]=L"NativeNotes-Store";
#else
inline constexpr bool storeBuild=false;
inline constexpr wchar_t settingsFolderName[]=L"NativeNotes";
#endif
