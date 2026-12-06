#pragma once
#include <filesystem>
#include <memory>
#include <regex>
#include <string>
#include <unordered_map>
#include <vector>

inline constexpr size_t maxShown=1000;
#include "LargeDocument.h"
inline constexpr size_t maxFileBytes=maxRichDocumentBytes;

struct VaultHit {
    std::wstring path,display,matchText;
    std::shared_ptr<std::wstring> fullLine;
    int line=0;
    size_t byteStart=0,byteLength=0,highlight=0,highlightLength=0;
    size_t matchOffset=0,matchLength=0;
};
struct VaultGroup { std::wstring path; size_t count=0; std::vector<VaultHit> shown; };
struct VaultPacket { unsigned long long generation=0; size_t count=0,files=0; bool invalidRegex=false; std::vector<VaultGroup> groups; };
struct VaultRequest {
    unsigned long long generation=0;
    std::filesystem::path root;
    std::wstring term;
    bool caseSensitive=false,wholeWord=false,regex=false,showHidden=false;
    std::unordered_map<std::wstring,std::string> unsaved;
};

std::wstring pathKey(const std::wstring& path);
bool canceled(unsigned long long token);
bool scanLine(VaultPacket& packet,VaultGroup& group,const VaultRequest& request,
              const std::filesystem::path& path,const std::wstring& line,int lineNumber,
              size_t lineStart,const std::wregex* expression);
void publishProgress(unsigned long long token,size_t files,const std::filesystem::path& folder,
                     const std::filesystem::path& root);
bool searchableTextExtension(const std::filesystem::path& path);
bool validVaultUtf8(const std::string& text);
VaultPacket searchFiles(const VaultRequest& request);
unsigned long long nextVaultSearchGeneration();
void queueVaultSearch(VaultRequest request);
void cancelVaultSearchWork();
void readVaultSearchProgress(size_t& files,std::wstring& folder);
std::unique_ptr<VaultPacket> takeVaultSearchPacket();
void wakeVaultSearchWorker();
