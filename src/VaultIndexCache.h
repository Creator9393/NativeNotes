#pragma once
#include "VaultIndex.h"

void loadVaultIndexCache(const std::filesystem::path& path,VaultIndexSnapshot& snapshot);
void saveVaultIndexCache(const std::filesystem::path& path,const VaultIndexSnapshot& snapshot);
