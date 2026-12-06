#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "DialogAppearance.h"
#include "VaultIndex.h"
#include "TagSearch.h"
#include "MarkdownTags.h"
#include "BacklinkPanel.h"
#include "VaultIndexCache.h"
#include "VaultFolderWatch.h"
#include "VaultSearchInternal.h"
#include "MarkdownPreviewInternal.h"
#include "MarkdownHeading.h"
#include "FileActions.h"
#include "FileTree.h"
#include "Encoding.h"
#include "TextUtil.h"
#include "NoteLinks.h"
#include "../resources/VaultIndexStrings.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cwctype>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>

namespace {
using Clock=std::chrono::steady_clock;
struct Request {
    std::wstring root;
    std::filesystem::path cache;
    bool hidden{};
    HWND owner{};
    uint64_t generation{};
};
struct Candidate {
    std::filesystem::path path;
    long long modified;
    uintmax_t size;
};
std::mutex mutex;
std::condition_variable wake;
std::thread worker;
HANDLE requestEvent{};
std::atomic<uint64_t> generation{};
Request requested;
bool stopping=false;
std::shared_ptr<const VaultIndexSnapshot> published;
VaultIndexState indexState=VaultIndexState::Ready;
struct Toast { size_t done{},total{}; bool complete{},visible{}; };
Toast toast;

bool canceled(const Request& request) { return request.generation!=generation.load(); }

void extractMetadata(IndexedVaultFile& file) {
    auto append=[](auto& items,auto&& value) {
        if(items.size()<vaultMetadataLimit && value.size()<=vaultMetadataCharLimit)
            items.push_back(std::move(value));
    };
    CodeFence fence;
    std::string_view remaining=file.text;
    while(!remaining.empty()) {
        auto end=remaining.find_first_of("\r\n");
        const auto row=remaining.substr(0,end);
        if(end==std::string_view::npos) remaining={};
        else {
            if(remaining[end]=='\r' && end+1<remaining.size() && remaining[end+1]=='\n') ++end;
            remaining.remove_prefix(end+1);
        }
        auto line=wideUtf8(std::string(row));
        if(!line.empty() && line.back()==L'\r') line.pop_back();
        if(markdownTagCodeLine(line,fence) || indentedCodeLine(line) || line.size()>64*1024) continue;
        if(file.tags.size()<vaultMetadataLimit) for(auto& tag:markdownTags(line)) append(file.tags,tag.name);
        if(auto heading=markdownHeading(line);heading.level) append(file.headings,heading.text);
    }
    // Graphs, backlinks and disk/cached metadata must use the same scan,
    // including quote containers and paragraphs following them.
    file.links=markdownDocumentLinks(file.text);
}

bool collectCandidates(const Request& request,VaultIndexSnapshot& snapshot,std::vector<Candidate>& result) {
    std::vector<std::filesystem::path> folders{request.root};
    uint64_t bytes=0;
    size_t visited=0;
    while(!folders.empty() && !canceled(request)) {
        auto folder=std::move(folders.back()); folders.pop_back();
        std::error_code ec;
        for(std::filesystem::directory_iterator it(folder,std::filesystem::directory_options::skip_permission_denied,ec),end;
            !ec && it!=end && !canceled(request);it.increment(ec)) {
            if(++visited>=vaultEntryLimit) return false;
            const auto& path=it->path();
            auto attributes=GetFileAttributesW(path.c_str());
            if(attributes==INVALID_FILE_ATTRIBUTES || (attributes&FILE_ATTRIBUTE_REPARSE_POINT)) continue;
            if(attributes&FILE_ATTRIBUTE_DIRECTORY) {
                if(!vaultExcludedDirectory(path,attributes)) {
                    if(snapshot.directories.size()>=vaultDirectoryLimit) return false;
                    snapshot.directories.insert(path.wstring());
                    folders.push_back(path);
                }
                continue;
            }
            if(!vaultIndexNote(path) || !shouldDisplayTreeEntry(attributes,request.hidden) ||
               (attributes&FILE_ATTRIBUTE_SYSTEM)) continue;
            std::error_code entryError;
            auto modified=it->last_write_time(entryError);
            if(entryError) continue;
            auto size=it->file_size(entryError);
            if(!entryError && size<=maxFileBytes) {
                bytes+=size;
                if(result.size()+1>=vaultNoteLimit || bytes>vaultTextBudget) return false;
                result.push_back({path,modified.time_since_epoch().count(),size});
            }
        }
    }
    return true;
}
std::shared_ptr<const IndexedVaultFile> readFile(const Candidate& entry) {
    std::ifstream in(entry.path,std::ios::binary);
    if(!in) return {};
    std::string raw(static_cast<size_t>(entry.size),'\0');
    if(!in.read(raw.data(),raw.size()) || in.peek()!=std::char_traits<char>::eof() || in.bad()) return {};
    auto file=std::make_shared<IndexedVaultFile>();
    file->path=entry.path; file->modified=entry.modified; file->size=entry.size;
    TextEncoding encoding{};
    bool binary=false;
    file->searchable=decodeDocumentText(raw,file->text,encoding,binary) && !binary &&
        file->text.find('\0')==std::string::npos && !exceedsRichDocumentLimits(file->text);
    if(file->searchable) extractMetadata(*file);
    if(!file->searchable) file->text.clear();
    return file;
}
void sendToast(const Request& request,size_t done,size_t total,bool complete) {
    {
        std::lock_guard lock(mutex);
        if(canceled(request) || !request.owner) return;
        toast={done,total,complete,true};
    }
    PostMessageW(request.owner,vaultIndexToastMessage,static_cast<WPARAM>(request.generation),0);
}
void publishLimit(const Request& request,VaultIndexState state) {
    {
        std::lock_guard lock(mutex);
        if(canceled(request)) return;
        indexState=state;
        published.reset();
        toast={};
    }
    if(request.owner) {
        PostMessageW(request.owner,vaultIndexStateMessage,0,0);
        PostMessageW(request.owner,vaultIndexToastMessage,static_cast<WPARAM>(request.generation),0);
        PostMessageW(request.owner,backlinkRefreshMessage,0,0);
        PostMessageW(request.owner,tagSearchRefreshMessage,0,0);
    }
}
void indexVault(const Request& request) {
    if(vaultRootTooBroad(request.root)) { publishLimit(request,VaultIndexState::UnsafeRoot); return; }
    auto started=Clock::now(),lastToast=started;
    VaultFolderWatch watch(request.root);
    auto previous=std::make_shared<VaultIndexSnapshot>();
    previous->root=request.root; previous->showHidden=request.hidden;
    bool initial=true, cacheDirty=false, retried=false;
    while(!canceled(request)) {
        const bool rootChanged=watch.takeRootChanged();
        if(rootChanged && vaultRootTooBroad(request.root)) {
            publishLimit(request,VaultIndexState::UnsafeRoot); return;
        }
        auto next=std::make_shared<VaultIndexSnapshot>();
        next->root=request.root; next->showHidden=request.hidden;
        std::vector<Candidate> entries;
        if(!collectCandidates(request,*next,entries)) { publishLimit(request,VaultIndexState::LimitReached); return; }
        if(canceled(request)) return;
        if(initial) loadVaultIndexCache(request.cache,*previous);
        const auto total=entries.size();
        size_t processed=0;
        uint64_t occupied=0;
        bool retry=false;
        for(const auto& entry:entries) {
            if(canceled(request)) return;
            auto key=pathKey(entry.path.wstring());
            auto old=previous->files.find(key);
            std::shared_ptr<const IndexedVaultFile> file;
            if(!rootChanged && old!=previous->files.end() && old->second->modified==entry.modified && old->second->size==entry.size &&
               old->second->path.native()==entry.path.native()) file=old->second;
            else {
                file=readFile(entry);
                if(file) ++next->readFiles;
                else retry=true;
            }
            if(file) {
                occupied+=vaultIndexFootprint(*file);
                if(occupied>vaultIndexBudget) { publishLimit(request,VaultIndexState::LimitReached); return; }
                if(file->searchable) ++next->notes;
                next->files.emplace(std::move(key),std::move(file));
            }
            ++processed;
            auto now=Clock::now();
            if(initial && now-started>=std::chrono::seconds(1) && now-lastToast>=std::chrono::milliseconds(100)) {
                sendToast(request,processed,total,false); lastToast=now;
            }
        }
        bool changed=rootChanged || next->readFiles || next->files.size()!=previous->files.size();
        if(canceled(request)) return;
        // A warm unchanged vault never rewrites its cache. Later edits wait for quiet.
        if(initial && changed && !retry) saveVaultIndexCache(request.cache,*next);
        else cacheDirty|=changed;
        {
            std::lock_guard lock(mutex);
            if(canceled(request)) return;
            if(initial || changed) published=next;
        }
        if((initial || changed) && request.owner) {
            if(rootChanged) PostMessageW(request.owner,WM_APP+1,0,0);
            PostMessageW(request.owner,backlinkRefreshMessage,0,0);
            PostMessageW(request.owner,tagSearchRefreshMessage,0,0);
        }
        if(initial && Clock::now()-started>=std::chrono::seconds(1)) sendToast(request,next->notes,total,true);
        previous=std::move(next);
        initial=false;

        using Wake=VaultFolderWatch::Wake;
        for(;;) {
            auto signal=watch.wait(requestEvent,*previous,retry && !retried ? 750 : (cacheDirty ? 2000 : INFINITE));
            if(canceled(request)) return;
            if(signal==Wake::Request) continue; // The request event may still be set after a prior generation exited.
            if(signal==Wake::Notes) {
                const auto until=GetTickCount64()+1000;
                while(!canceled(request) && GetTickCount64()<until) {
                    if(watch.wait(requestEvent,*previous,300)==Wake::Timeout) break;
                }
                retried=false;
                break;
            }
            if(retry && !retried) { retried=true; break; }
            if(cacheDirty) {
                if(!retry) saveVaultIndexCache(request.cache,*previous);
                cacheDirty=false;
            }
        }
    }
}
void workerLoop() {
    uint64_t handled=0;
    while(true) {
        Request request;
        {
            std::unique_lock lock(mutex);
            wake.wait(lock,[&]{return stopping || requested.generation!=handled;});
            if(stopping) return;
            request=requested; handled=request.generation;
        }
        if(!request.root.empty()) indexVault(request);
    }
}
}
void startVaultIndex(const std::wstring& root,bool showHidden,const std::filesystem::path& dataDir,HWND owner,bool restart) {
    {
        std::lock_guard lock(mutex);
        if(!restart && requested.root==root && requested.hidden==showHidden && requested.owner==owner && worker.joinable()) return;
        std::filesystem::path cache;
        if(!dataDir.empty()) {
            // Use a stable per-vault filename and validate the full root in the cache header.
            uint64_t key=14695981039346656037ull;
            for(auto ch:pathKey(root)) key=(key^ch)*1099511628211ull;
            cache=dataDir/(L"vault-index-"+std::to_wstring(key)+(showHidden?L"-all.bin":L".bin"));
        }
        requested={root,std::move(cache),showHidden,owner,++generation};
        published.reset(); toast={}; indexState=VaultIndexState::Ready;
        if(!worker.joinable()) {
            requestEvent=CreateEventW(nullptr,FALSE,FALSE,nullptr);
            if(!requestEvent) return;
            stopping=false;
            worker=std::thread(workerLoop);
        } else SetEvent(requestEvent);
    }
    if(owner) {
        PostMessageW(owner,vaultIndexStateMessage,0,0);
        PostMessageW(owner,vaultIndexToastMessage,static_cast<WPARAM>(generation.load()),0);
        PostMessageW(owner,backlinkRefreshMessage,0,0);
        PostMessageW(owner,tagSearchRefreshMessage,0,0);
    }
    wake.notify_one();
}
void stopVaultIndex() {
    {
        std::lock_guard lock(mutex);
        ++generation; stopping=true; requested={}; published.reset(); toast={}; indexState=VaultIndexState::Ready;
        if(requestEvent) SetEvent(requestEvent);
    }
    wake.notify_one();
    if(worker.joinable()) worker.join();
    if(requestEvent) { CloseHandle(requestEvent); requestEvent=nullptr; }
}
std::shared_ptr<const VaultIndexSnapshot> vaultIndexSnapshot(const std::wstring& root,bool showHidden) {
    std::lock_guard lock(mutex);
    if(!published || published->root!=root || published->showHidden!=showHidden) return {};
    return published;
}
VaultIndexState vaultIndexState() {
    std::lock_guard lock(mutex);
    return indexState;
}
std::wstring vaultIndexNotice() {
    switch(vaultIndexState()) {
    case VaultIndexState::UnsafeRoot: return wikiUiText(IDS_VAULT_ROOT_UNSAFE);
    case VaultIndexState::LimitReached: return wikiUiText(IDS_VAULT_INDEX_LIMIT);
    default: return {};
    }
}
void warnUnsafeVaultRoot(HWND owner) {
    if(owner) themedMessageBox(owner,wikiUiText(IDS_VAULT_ROOT_UNSAFE).c_str(),
                         wikiUiText(IDS_VAULT_ROOT_WARNING).c_str(),MB_OK|MB_ICONWARNING);
}

void showVaultIndexToast(HWND owner,size_t done,size_t total,bool complete);
void receiveVaultIndexToast(HWND owner,WPARAM token) {
    Toast current;
    {
        std::lock_guard lock(mutex);
        if(token!=generation.load()) return;
        current=toast;
    }
    if(current.visible) showVaultIndexToast(owner,current.done,current.total,current.complete);
    else dismissVaultIndexToast(owner);
}
