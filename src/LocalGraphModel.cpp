#define NOMINMAX
#include "LocalGraphModel.h"
#include "NoteLinks.h"
#include "WikiLink.h"
#include "VaultIndexPolicy.h"
#include "VaultSearchInternal.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <unordered_map>

namespace fs=std::filesystem;
namespace {
constexpr size_t noNode=static_cast<size_t>(-1);
struct CatalogNode {
    std::wstring key,title,missingTarget;
    fs::path path,fallbackPath;
    bool missing{},indexed{};
    std::shared_ptr<const IndexedVaultFile> file;
    std::shared_ptr<const std::vector<std::wstring>> live;
    std::vector<size_t> outgoing,incoming;
};
std::wstring leafTitle(const fs::path& path) {
    auto name=path.stem().wstring();
    return name.empty()?path.filename().wstring():name;
}
void normalizeSeparators(std::wstring& path) {
    std::replace(path.begin(),path.end(),L'/',L'\\');
}
}
std::wstring graphNoteKey(const fs::path& path) {
    if(path.empty()) return {};
    auto normalized=path.lexically_normal().wstring();
    normalizeSeparators(normalized);
    return pathKey(normalized);
}
std::wstring graphUntitledKey(UINT_PTR document) { return L"untitled:"+std::to_wstring(document); }

struct LocalGraphCatalog::Storage {
    std::shared_ptr<const VaultIndexSnapshot> snapshot;
    std::wstring root;
    std::vector<std::wstring> liveKeys;
    std::vector<CatalogNode> nodes;
    std::unordered_map<std::wstring,size_t> existing,missing,filenames;
    std::vector<size_t> freeNodes;
    bool missingLimited{};
    size_t lookup(const fs::path& path) const {
        auto found=existing.find(graphNoteKey(path));
        return found==existing.end()?noNode:found->second;
    }
    size_t add(CatalogNode node) {
        if(!freeNodes.empty()) {
            auto id=freeNodes.back(); freeNodes.pop_back(); nodes[id]=std::move(node); return id;
        }
        nodes.push_back(std::move(node)); return nodes.size()-1;
    }
    size_t addKnown(CatalogNode node) {
        auto key=node.key; auto id=add(std::move(node)); existing.emplace(std::move(key),id); return id;
    }
    size_t unresolved(const fs::path& name,const fs::path& source,const std::wstring& raw) {
        // Keep the two direct candidates so an existing note outside the
        // index can still be opened without walking the directory tree.
        fs::path candidate;
        if(name.is_absolute()) candidate=name;
        else if(!source.empty()) candidate=source.parent_path()/name;
        else candidate=fs::path(root)/name;
        candidate=candidate.lexically_normal();
        auto key=graphNoteKey(candidate);
        auto found=missing.find(key);
        if(found!=missing.end()) return found->second;
        // The byte-limited index may still reference millions of
        // distinct missing names. Keep the UI catalog itself bounded.
        if(missing.size()>=graphMissingNodeLimit) { missingLimited=true; return noNode; }
        CatalogNode node;
        node.key=L"missing:"+key; node.path=candidate; node.title=leafTitle(name);
        if(!name.is_absolute() && !root.empty()) {
            auto fallback=(fs::path(root)/name).lexically_normal();
            if(graphNoteKey(fallback)!=key) node.fallbackPath=std::move(fallback);
        }
        node.missingTarget=parseWikiTarget(raw).note; node.missing=true;
        auto id=add(std::move(node)); missing.emplace(std::move(key),id);
        return id;
    }
    size_t resolve(const fs::path& source,const std::wstring& raw) {
        auto name=noteTargetFile(raw);
        if(name.empty()) return noNode; // a heading in the same note
        size_t known=noNode;
        if(name.is_absolute()) known=lookup(name);
        else {
            if(!source.empty()) known=lookup(source.parent_path()/name);
            if(known==noNode && !root.empty()) known=lookup(fs::path(root)/name);
            if(known==noNode && !name.has_parent_path()) {
                auto found=filenames.find(pathKey(name.filename().wstring()));
                if(found!=filenames.end()) known=found->second;
            }
        }
        return known==noNode?unresolved(name,source,raw):known;
    }
    void releaseMissing(size_t id) {
        if(!nodes[id].missing || !nodes[id].incoming.empty()) return;
        missing.erase(graphNoteKey(nodes[id].path));
        nodes[id]={}; freeNodes.push_back(id);
    }
    void rewire(size_t id) {
        // Keep the source data independently while resolving targets; adding
        // missing nodes can grow/reallocate the node vector.
        auto path=nodes[id].path;
        auto live=nodes[id].live; auto file=nodes[id].file;
        const auto* links=live?live.get():file?&file->links:nullptr;
        std::vector<size_t> next;
        if(links) {
            next.reserve(links->size());
            for(const auto& target:*links) {
                auto other=resolve(path,target);
                if(other!=noNode && other!=id) next.push_back(other);
            }
        }
        std::sort(next.begin(),next.end()); next.erase(std::unique(next.begin(),next.end()),next.end());
        auto previous=std::move(nodes[id].outgoing);
        nodes[id].outgoing=std::move(next);
        const auto& now=nodes[id].outgoing;
        for(auto target:previous) if(!std::binary_search(now.begin(),now.end(),target)) {
            auto& in=nodes[target].incoming;
            in.erase(std::remove(in.begin(),in.end(),id),in.end());
            releaseMissing(target);
        }
        for(auto target:now) if(!std::binary_search(previous.begin(),previous.end(),target))
            nodes[target].incoming.push_back(id);
    }
    void applyLive(const GraphLiveNote& note) {
        auto found=existing.find(note.key);
        if(found==existing.end()) {
            CatalogNode node;
            node.key=note.key; node.path=note.path; node.title=note.title; node.live=note.links;
            addKnown(std::move(node));
        } else {
            auto& node=nodes[found->second];
            node.title=note.title; node.live=note.links;
        }
    }
    void rebuildFilenames() {
        for(const auto& entry:existing) {
            auto id=entry.second; const auto& node=nodes[id];
            if(node.path.empty() || !vaultIndexNote(node.path) ||
               (!node.indexed && !vaultPathUnder(graphNoteKey(node.path),graphNoteKey(root)))) continue;
            auto filename=pathKey(node.path.filename().wstring());
            auto [found,inserted]=filenames.emplace(filename,id);
            if(!inserted && node.key<nodes[found->second].key) found->second=id;
        }
    }
};
LocalGraphCatalog::LocalGraphCatalog():storage(std::make_unique<Storage>()) {}
LocalGraphCatalog::~LocalGraphCatalog()=default;
void LocalGraphCatalog::clear() { storage=std::make_unique<Storage>(); }
bool LocalGraphCatalog::update(std::shared_ptr<const VaultIndexSnapshot> snapshot,const std::wstring& root,
                               const std::vector<GraphLiveNote>& live) {
    std::vector<std::wstring> keys;
    keys.reserve(live.size());
    for(const auto& note:live) keys.push_back(note.key);
    std::sort(keys.begin(),keys.end());
    bool rebuild=snapshot!=storage->snapshot || graphNoteKey(root)!=graphNoteKey(storage->root);
    if(!rebuild && keys!=storage->liveKeys) {
        // Opening or closing a buffer for an already indexed note changes
        // only that source's edges, not the indexed catalog or its lookup.
        for(const auto& key:keys) if(!storage->existing.count(key)) { rebuild=true; break; }
        for(const auto& key:storage->liveKeys) if(!std::binary_search(keys.begin(),keys.end(),key) &&
           !storage->nodes[storage->existing.at(key)].indexed) { rebuild=true; break; }
    }
    if(rebuild) {
        clear();
        auto& s=*storage; s.snapshot=std::move(snapshot); s.root=root; s.liveKeys=std::move(keys);
        if(s.snapshot) {
            std::vector<std::shared_ptr<const IndexedVaultFile>> files;
            for(const auto& entry:s.snapshot->files) {
                const auto& file=entry.second;
                if(file && file->searchable && vaultIndexNote(file->path)) files.push_back(file);
            }
            std::sort(files.begin(),files.end(),[](const auto& a,const auto& b) {
                return _wcsicmp(a->path.c_str(),b->path.c_str())<0;
            });
            for(const auto& file:files) {
                CatalogNode node; node.key=graphNoteKey(file->path); node.title=leafTitle(file->path);
                node.path=file->path; node.file=file; node.indexed=true;
                if(!s.existing.count(node.key)) s.addKnown(std::move(node));
            }
        }
        for(const auto& note:live) s.applyLive(note);
        s.rebuildFilenames();
        const auto count=s.nodes.size();
        for(size_t i=0;i<count;++i) s.rewire(i);
        return true;
    }
    auto& s=*storage;
    bool changed=false;
    for(const auto& key:s.liveKeys) if(!std::binary_search(keys.begin(),keys.end(),key)) {
        auto id=s.existing.at(key);
        auto& node=s.nodes[id]; node.live.reset(); node.title=leafTitle(node.path);
        s.rewire(id); changed=true;
    }
    s.liveKeys=std::move(keys);
    for(const auto& note:live) {
        auto id=s.existing.at(note.key);
        if(s.nodes[id].title!=note.title) { s.nodes[id].title=note.title; changed=true; }
        if(s.nodes[id].live!=note.links) {
            s.nodes[id].live=note.links; s.rewire(id); changed=true;
        }
    }
    return changed;
}
LocalGraph LocalGraphCatalog::neighborhood(const std::wstring& center,int depth) const {
    const auto& s=*storage;
    LocalGraph result;
    auto start=s.existing.find(center);
    if(start==s.existing.end()) return result;
    result.truncated=s.missingLimited;
    depth=std::clamp(depth,1,2);
    std::vector<int> level(s.nodes.size(),-1);
    std::vector<size_t> ordered{start->second},front=ordered;
    level[start->second]=0;
    for(int layer=1;layer<=depth && !front.empty();++layer) {
        std::vector<size_t> next;
        for(auto id:front) {
            auto add=[&](size_t index){if(level[index]<0) { level[index]=layer; next.push_back(index); }};
            for(auto index:s.nodes[id].outgoing) add(index);
            for(auto index:s.nodes[id].incoming) add(index);
        }
        std::sort(next.begin(),next.end(),[&](size_t a,size_t b){return s.nodes[a].key<s.nodes[b].key;});
        if(next.size()>graphDisplayNodeLimit-ordered.size()) {
            next.resize(graphDisplayNodeLimit-ordered.size());
            result.truncated=true;
        }
        ordered.insert(ordered.end(),next.begin(),next.end()); front=std::move(next);
    }
    std::vector<size_t> local(s.nodes.size(),noNode);
    for(auto id:ordered) {
        auto& node=s.nodes[id]; local[id]=result.nodes.size();
        result.nodes.push_back({node.key,node.title,node.missingTarget,node.path,node.fallbackPath,level[id],node.missing,
                                node.incoming.size(),node.outgoing.size()});
    }
    std::map<std::pair<size_t,size_t>,GraphEdge> edges;
    for(auto id:ordered) for(auto target:s.nodes[id].outgoing) {
        const auto from=local[id],to=local[target];
        if(to==noNode || from==to) continue;
        auto pair=std::minmax(from,to);
        auto found=edges.find({pair.first,pair.second});
        if(found==edges.end()) {
            if(edges.size()>=graphDisplayEdgeLimit) { result.truncated=true; continue; }
            found=edges.emplace(std::make_pair(pair.first,pair.second),GraphEdge{}).first;
        }
        auto& edge=found->second;
        edge.first=pair.first; edge.second=pair.second;
        if(from==edge.first) edge.firstToSecond=true; else edge.secondToFirst=true;
    }
    result.edges.reserve(edges.size());
    for(const auto& edge:edges) result.edges.push_back(edge.second);
    return result;
}
LocalGraphLayout radialGraphLayout(const LocalGraph& graph) {
    constexpr double pi=3.14159265358979323846,spacing=140.0;
    LocalGraphLayout result; result.points.resize(graph.nodes.size());
    for(int depth=1;depth<=2;++depth) {
        size_t count=0;
        for(const auto& node:graph.nodes) if(node.depth==depth) ++count;
        if(!count) continue;
        // The chord must fit a label; the outer ring also leaves clearance
        // from the inner ring. Zooming out later suppresses overlapping labels.
        double radius=depth==1?108.0:result.radii[1]+spacing;
        if(count>1) radius=std::max(radius,spacing/(2*std::sin(pi/static_cast<double>(count))));
        result.radii[depth]=radius;
        size_t slot=0;
        for(size_t i=0;i<graph.nodes.size();++i) if(graph.nodes[i].depth==depth) {
            double angle=-pi/2+2*pi*slot/static_cast<double>(count)+(depth==2?pi/count:0);
            result.points[i]={radius*std::cos(angle),radius*std::sin(angle)};
            ++slot;
        }
    }
    return result;
}
