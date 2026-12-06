#pragma once
#include "VaultIndex.h"
#include <memory>
#include <string>
#include <vector>

struct GraphLiveNote {
    std::wstring key;
    std::filesystem::path path;
    std::wstring title;
    std::shared_ptr<const std::vector<std::wstring>> links;
};
struct GraphNode {
    std::wstring key,title,missingTarget;
    std::filesystem::path path,fallbackPath;
    int depth{};
    bool missing{};
    size_t incoming{},outgoing{};
};
struct GraphEdge {
    size_t first{},second{};
    bool firstToSecond{},secondToFirst{};
};
struct LocalGraph {
    std::vector<GraphNode> nodes;
    std::vector<GraphEdge> edges;
    bool truncated{};
};
inline constexpr size_t graphDisplayNodeLimit=2000, graphDisplayEdgeLimit=12000, graphMissingNodeLimit=20000;
std::wstring graphNoteKey(const std::filesystem::path& path);
std::wstring graphUntitledKey(UINT_PTR document);

// Index metadata is reused without reopening files. Live buffer changes replace
// only that source's adjacency until the indexed note catalog changes.
class LocalGraphCatalog {
    struct Storage;
    std::unique_ptr<Storage> storage;
public:
    LocalGraphCatalog();
    ~LocalGraphCatalog();
    void clear();
    // Returns whether the catalog or a live source has changed.
    bool update(std::shared_ptr<const VaultIndexSnapshot> snapshot,const std::wstring& root,
                const std::vector<GraphLiveNote>& live);
    LocalGraph neighborhood(const std::wstring& center,int depth) const;
};

struct GraphPoint { double x{},y{}; };
struct LocalGraphLayout {
    std::vector<GraphPoint> points;
    double radii[3]{};
};
LocalGraphLayout radialGraphLayout(const LocalGraph& graph);
