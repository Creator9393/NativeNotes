#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "VaultSearchInternal.h"
#include "VaultIndex.h"
#include "VaultIndexPolicy.h"
#include "FileActions.h"
#include "FileTree.h"
#include "TextUtil.h"
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cwctype>
#include <deque>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>

std::wstring pathKey(const std::wstring& path) {
    std::wstring key=path;
    std::transform(key.begin(),key.end(),key.begin(),[](wchar_t ch){ return static_cast<wchar_t>(std::towlower(ch)); });
    return key;
}
bool searchableTextExtension(const std::filesystem::path& path) {
    auto extension=path.extension().wstring();
    if(extension.empty()) return false;
    for(const auto* text:{L".md",L".markdown",L".mdx",L".txt",L".text",L".log",L".rtf",
                          L".json",L".jsonc",L".csv",L".tsv",L".xml",L".yaml",L".yml",L".toml",
                          L".ini",L".cfg",L".conf",L".properties",L".html",L".htm",L".css",L".scss",
                          L".less",L".js",L".jsx",L".mjs",L".cjs",L".ts",L".tsx",L".py",L".rs",
                          L".c",L".cc",L".cpp",L".cxx",L".h",L".hpp",L".hxx",L".cs",L".java",
                          L".go",L".php",L".rb",L".sh",L".sql",L".tex",L".bib",L".nfo"})
        if(_wcsicmp(extension.c_str(),text)==0) return true;
    return false;
}
bool validVaultUtf8(const std::string& text) {
    return text.empty() || MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),static_cast<int>(text.size()),nullptr,0)>0;
}
static bool scanContents(VaultPacket& packet,const VaultRequest& request,const std::filesystem::path& path,
                         const std::wregex* expression,std::string contents,bool disk) {
    VaultGroup group; group.path=path.wstring();
    std::istringstream memory(std::move(contents));
    std::string bytes;
    size_t lineStart=0; int number=0;
    bool diskBom=false;
    while(std::getline(memory,bytes)) {
        if(canceled(request.generation)) return false;
        ++number;
        size_t byteCount=bytes.size()+1;
        if(disk && number==1 && bytes.size()>=3 && static_cast<unsigned char>(bytes[0])==0xef &&
           static_cast<unsigned char>(bytes[1])==0xbb && static_cast<unsigned char>(bytes[2])==0xbf) {
            bytes.erase(0,3); diskBom=true;
        }
        if(!bytes.empty() && bytes.back()=='\r') bytes.pop_back();
        if(!scanLine(packet,group,request,path,wideUtf8(bytes),number,lineStart,expression)) return false;
        lineStart+=byteCount-(number==1 && diskBom?3:0);
    }
    if(group.count) packet.groups.push_back(std::move(group));
    return true;
}
static bool scanFile(VaultPacket& packet,const VaultRequest& request,const std::filesystem::path& path,
                     const std::wregex* expression) {
    auto unsaved=request.unsaved.find(pathKey(path.wstring()));
    std::string contents;
    if(unsaved!=request.unsaved.end()) contents=unsaved->second;
    else {
        std::ifstream disk(path,std::ios::binary);
        if(!disk) return true;
        std::error_code ec;
        const auto size=std::filesystem::file_size(path,ec);
        if(ec || size>maxFileBytes) return true;
        contents.resize(static_cast<size_t>(size)+1);
        disk.read(contents.data(),static_cast<std::streamsize>(contents.size()));
        contents.resize(static_cast<size_t>(disk.gcount()));
    }
    if(exceedsRichDocumentLimits(contents) || contents.find('\0')!=std::string::npos || !validVaultUtf8(contents)) return true;
    return scanContents(packet,request,path,expression,std::move(contents),unsaved==request.unsaved.end());
}
VaultPacket searchFiles(const VaultRequest& request) {
    VaultPacket packet; packet.generation=request.generation;
    if(request.root.empty() || vaultRootTooBroad(request.root)) return packet;
    std::wregex expression;
    if(request.regex) {
        try {
            expression=std::wregex(request.term,std::regex_constants::ECMAScript|
                (request.caseSensitive?std::regex_constants::syntax_option_type{}:std::regex_constants::icase));
        } catch(const std::regex_error&) { packet.invalidRegex=true; return packet; }
    }
    auto index=vaultIndexSnapshot(request.root,request.showHidden);
    if(index) {
        const auto* pattern=request.regex?&expression:nullptr;
        for(const auto& item:index->files) {
            if(canceled(request.generation)) return packet;
            const auto& file=*item.second;
            auto unsaved=request.unsaved.find(item.first);
            if(unsaved!=request.unsaved.end()) {
                if(!exceedsRichDocumentLimits(unsaved->second) && validVaultUtf8(unsaved->second) &&
                   unsaved->second.find('\0')==std::string::npos &&
                   !scanContents(packet,request,file.path,pattern,unsaved->second,false)) return packet;
            } else if(file.searchable && !scanContents(packet,request,file.path,pattern,file.text,false)) return packet;
            ++packet.files;
        }
    }
    std::deque<std::filesystem::path> folders{request.root};
    std::mutex folderMutex,resultMutex;
    std::condition_variable folderWake;
    size_t activeFolders=0,shown=0;
    for(const auto& group:packet.groups) shown+=group.shown.size();
    bool finished=false;
    std::atomic<size_t> scanned{packet.files};
    std::atomic<DWORD> lastProgress{0};
    publishProgress(request.generation,0,request.root,request.root);
    auto report=[&](const std::filesystem::path& folder) {
        DWORD now=GetTickCount(),previous=lastProgress.load();
        if(now-previous>=100 && lastProgress.compare_exchange_strong(previous,now))
            publishProgress(request.generation,scanned.load(),folder,request.root);
    };
    auto scanWorker=[&] {
        for(;;) {
            std::filesystem::path folder;
            {
                std::unique_lock lock(folderMutex);
                folderWake.wait(lock,[&]{return finished || !folders.empty();});
                if(finished || canceled(request.generation)) return;
                folder=std::move(folders.front()); folders.pop_front(); ++activeFolders;
            }
            report(folder);
            std::error_code ec;
            for(auto it=std::filesystem::directory_iterator(folder,std::filesystem::directory_options::skip_permission_denied,ec);
                !ec && it!=std::filesystem::directory_iterator() && !canceled(request.generation);it.increment(ec)) {
                auto path=it->path();
                const auto attrs=GetFileAttributesW(path.c_str());
                if(attrs==INVALID_FILE_ATTRIBUTES || (attrs&FILE_ATTRIBUTE_REPARSE_POINT) ||
                   !shouldDisplayTreeEntry(attrs,request.showHidden)) continue;
                if(it->is_directory(ec)) {
                    if(!vaultExcludedDirectory(path,attrs)) {
                        { std::lock_guard lock(folderMutex); folders.push_back(path); }
                        folderWake.notify_one();
                    }
                } else if(it->is_regular_file(ec) && searchableTextExtension(path) &&
                          classifyFileOpen(path.wstring())==FileOpenKind::Text) {
                    if(index && vaultIndexNote(path) && index->files.count(pathKey(path.wstring()))) continue;
                    std::error_code sizeError;
                    auto bytes=it->file_size(sizeError);
                    if(sizeError || bytes>maxFileBytes) continue;
                    VaultPacket local;
                    if(!scanFile(local,request,path,request.regex?&expression:nullptr)) break;
                    ++scanned;
                    if(local.count) {
                        std::lock_guard lock(resultMutex);
                        packet.count+=local.count;
                        for(auto& group:local.groups) {
                            size_t room=maxShown-std::min(shown,maxShown);
                            if(group.shown.size()>room) group.shown.resize(room);
                            shown+=group.shown.size();
                            packet.groups.push_back(std::move(group));
                        }
                    }
                    report(folder);
                }
            }
            bool done=false;
            {
                std::lock_guard lock(folderMutex);
                --activeFolders;
                if((folders.empty() && activeFolders==0) || canceled(request.generation)) finished=true;
                done=finished;
            }
            folderWake.notify_all();
            if(done) return;
        }
    };
    unsigned int count=std::min(6u,std::max(2u,std::thread::hardware_concurrency()));
    std::vector<std::thread> workers;
    for(unsigned int i=0;i<count;++i) workers.emplace_back(scanWorker);
    folderWake.notify_all();
    for(auto& worker:workers) worker.join();
    packet.files=scanned.load();
    std::sort(packet.groups.begin(),packet.groups.end(),[](const VaultGroup& a,const VaultGroup& b) {
        return _wcsicmp(a.path.c_str(),b.path.c_str())<0;
    });
    return packet;
}
