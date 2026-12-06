#define UNICODE
#define _UNICODE
#include "VaultIndexCache.h"
#include "VaultIndexPolicy.h"
#include "TextUtil.h"
#include "NoteLinks.h"
#include "CorruptStateBackup.h"
#include "LargeDocument.h"
#include <fstream>
#include <atomic>

namespace {
constexpr uint64_t maxCacheBytes=vaultIndexBudget;
constexpr uint32_t previousCacheVersion=0x34584956,cacheVersion=0x35584956;
class CacheStream {
    std::istream* in{};
    std::ostream* out{};
    uint64_t hash=14695981039346656037ull, offset{};
public:
    explicit CacheStream(std::istream& stream):in(&stream){}
    explicit CacheStream(std::ostream& stream):out(&stream){}
    bool bytes(char* data,size_t size) {
        if(size>maxCacheBytes-offset) return false;
        offset+=size;
        if(in && !in->read(data,size)) return false;
        if(out && !out->write(data,size)) return false;
        for(size_t i=0;i<size;++i) hash=(hash^static_cast<unsigned char>(data[i]))*1099511628211ull;
        return true;
    }
    template<class T> bool number(T& value) { return bytes(reinterpret_cast<char*>(&value),sizeof(value)); }
    bool string(std::string& value,uint32_t limit) {
        if(out && value.size()>limit) return false;
        uint32_t length=out?static_cast<uint32_t>(value.size()):0;
        if(!number(length) || length>limit) return false;
        if(in) value.resize(length);
        return bytes(value.data(),length);
    }
    bool wide(std::wstring& value) {
        auto data=out?utf8(value):std::string{};
        if(!string(data,5*1024*1024)) return false;
        if(in) value=wideUtf8(data);
        return true;
    }
    bool list(std::vector<std::wstring>& values) {
        uint32_t count=out?static_cast<uint32_t>(values.size()):0;
        if(!number(count) || count>vaultMetadataLimit) return false;
        if(in) values.resize(count);
        for(auto& value:values) if(!wide(value) || value.size()>vaultMetadataCharLimit) return false;
        return true;
    }
    bool writeEntry(const IndexedVaultFile& file) {
        auto path=file.path.wstring();
        auto modified=file.modified;
        auto size=file.size;
        uint8_t searchable=file.searchable;
        auto length=static_cast<uint32_t>(file.text.size());
        if(!wide(path) || !number(modified) || !number(size) || !number(searchable) ||
           !number(length) || length>5*1024*1024 ||
           !bytes(const_cast<char*>(file.text.data()),length)) return false;
        for(const auto* list:{&file.headings,&file.links,&file.tags}) {
            auto count=static_cast<uint32_t>(list->size());
            if(!number(count) || count>vaultMetadataLimit) return false;
            for(const auto& value:*list) {
                auto encoded=utf8(value);
                if(!string(encoded,5*1024*1024)) return false;
            }
        }
        return true;
    }
    bool entry(IndexedVaultFile& file) {
        auto path=file.path.wstring();
        uint8_t searchable=file.searchable;
        if(!wide(path) || !number(file.modified) || !number(file.size) || !number(searchable) || searchable>1 ||
           !string(file.text,5*1024*1024) || !list(file.headings) || !list(file.links) || !list(file.tags)) return false;
        if(in) { file.path=path; file.searchable=searchable!=0; }
        return true;
    }
    bool finish() {
        if(out) return !!out->write(reinterpret_cast<const char*>(&hash),sizeof(hash));
        uint64_t saved{};
        return !!in->read(reinterpret_cast<char*>(&saved),sizeof(saved)) && hash==saved &&
            in->peek()==std::char_traits<char>::eof();
    }
};
bool readCache(const std::filesystem::path& path,VaultIndexSnapshot& snapshot,bool& stale) {
    std::ifstream in(path,std::ios::binary);
    if(!in) return false;
    CacheStream stream(in);
    uint32_t magic{}, count{};
    uint8_t hidden{};
    std::wstring root;
    if(!stream.number(magic) || (magic!=cacheVersion && magic!=previousCacheVersion) || !stream.wide(root) ||
       !stream.number(hidden) || hidden>1 || !stream.number(count) || count>=vaultNoteLimit) return false;
    bool outdated=root!=snapshot.root || hidden!=static_cast<uint8_t>(snapshot.showHidden);
    uint64_t occupied=0;
    for(uint32_t i=0;i<count;++i) {
        std::wstring key;
        auto file=std::make_shared<IndexedVaultFile>();
        if(!stream.wide(key) || !stream.entry(*file) || !vaultIndexNote(file->path)) return false;
        if(file->searchable && (file->size>maxRichDocumentBytes || exceedsRichDocumentLimits(file->text))) outdated=true;
        // Reparse legacy link metadata from the cached UTF-8 body instead of
        // rereading unchanged notes or discarding a healthy cache.
        if(magic==previousCacheVersion && file->searchable) file->links=markdownDocumentLinks(file->text);
        if((occupied+=vaultIndexFootprint(*file))>vaultIndexBudget ||
           !snapshot.files.emplace(std::move(key),std::move(file)).second)
            return false;
    }
    if(!stream.finish()) return false;
    stale=outdated;
    return !stale;
}
}
void loadVaultIndexCache(const std::filesystem::path& path,VaultIndexSnapshot& snapshot) {
    if(path.empty()) return;
    bool stale=false;
    if(!readCache(path,snapshot,stale)) {
        snapshot.files.clear();
        if(!stale) backupCorruptState(path);
    }
}
void saveVaultIndexCache(const std::filesystem::path& path,const VaultIndexSnapshot& snapshot) {
    if(path.empty() || snapshot.files.size()>=vaultNoteLimit) return;
    static std::atomic<unsigned long> serial{0};
    auto temp=path;
    temp+=L"."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(++serial)+L".tmp";
    std::ofstream out(temp,std::ios::binary|std::ios::trunc);
    if(!out) return;
    CacheStream stream(out);
    uint32_t magic=cacheVersion,count=static_cast<uint32_t>(snapshot.files.size());
    auto root=snapshot.root;
    uint8_t hidden=snapshot.showHidden;
    bool good=stream.number(magic) && stream.wide(root) && stream.number(hidden) && stream.number(count);
    for(const auto& item:snapshot.files) {
        if(!good) break;
        auto key=item.first;
        good=stream.wide(key) && stream.writeEntry(*item.second);
    }
    good=good && stream.finish();
    out.close();
    if(good && out && MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING)) return;
    std::error_code ec; std::filesystem::remove(temp,ec);
}
