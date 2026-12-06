#pragma once
#include "FileActions.h"

// Shared by document IO and path retargeting. Keep revision comparison
// and localized file warnings identical at every call site.
namespace fileStorage {
bool sameFileRevision(const FileRevision& a,const FileRevision& b);
bool showFileWarning(UINT id,const wchar_t* caption=nullptr);
}
