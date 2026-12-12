// ================================
// 	ROBLOX ENGINE REWRITE
//
//	ExplorerPanelInstance.cpp - Runtime::Instance subtree -> Explorer TreeView items (separate TU: panel test links DataModel.cpp only).
//
//	TODOS: none here; selection/filter/icons in ExplorerPanel.cpp; DataModel roots skip the root row, canonical order, hidden internals.
// ================================
#include "panels/ExplorerPanel.h"

#include "RobloxPlatform/runtime/DataModel.h"
#include "RobloxPlatform/ui/Sui.h"

#include <algorithm>
#include <string>
#include <vector>

namespace RobloxPlatform {
namespace Studio {

using namespace UI;

namespace {
// Caps keep a pathological/cyclic graph from recursing forever (tree is acyclic).
const int kMaxDepth = 64;
const int kMaxNodes = 5000;

std::string labelOf(RobloxPlatform::Runtime::Instance* instance) {
    return instance->name().empty() ? instance->className() : instance->name();
}
bool isHiddenClass(const std::string& className) {  // Internal services 2016 Explorer never lists (ref01/ref05 roster ends at HttpService; names verified in fixture INST strings + REVIEW2 crop).
    const char* hidden[] = { "NonReplicatedCSGDictionaryService", "NonReplicatedCSGDictionary", "CSGDictionaryService", "CSGDictionary", "TeleportService", "CollectionService", "PhysicsService", "TweenService", "Geometry", "RenderHooksService", "RenderHooks", "InsertService", "SocialService", "GamePassService", "Debris", "TimerService", "ScriptInformationProvider", "CookiesService", "ContextActionService", "ScriptService", "AssetService", "Selection", "LuaWebService" };
    for (std::size_t i = 0; i < sizeof(hidden) / sizeof(hidden[0]); ++i)
        if (className == hidden[i]) return true;
    return false;
}
bool isHiddenInstance(RobloxPlatform::Runtime::Instance* instance) {  // Class denylist plus the fixture's generic-class FilteredSelection holders.
    return isHiddenClass(instance->className()) || (instance->className() == "Instance" && instance->name() == "FilteredSelection");
}
int canonicalRank(RobloxPlatform::Runtime::Instance* instance) {  // Canonical 2016 Explorer order from the ref01-home/ref05 roster (no old-code isExplorerItem exists - grep empty).
    const char* order[] = { "Workspace", "Players", "Lighting", "ReplicatedFirst", "ReplicatedStorage", "ServerScriptService", "ServerStorage", "StarterGui", "StarterPack", "StarterPlayer", "Soundscape", "HttpService" };
    for (std::size_t i = 0; i < sizeof(order) / sizeof(order[0]); ++i)
        if (instance->className() == order[i] || instance->name() == order[i]) return static_cast<int>(i);
    return static_cast<int>(sizeof(order) / sizeof(order[0]));
}

SuiValue buildItems(RobloxPlatform::Runtime::Instance* instance, int depth, int& budget) {
    SuiValue node = SuiValue::makeObject();
    node.objectSet("label", SuiValue(labelOf(instance)));
    node.objectSet("name", SuiValue(instance->name()));
    node.objectSet("className", SuiValue(instance->className()));
    if (depth >= kMaxDepth || budget <= 0) return node;
    const std::vector<std::unique_ptr<RobloxPlatform::Runtime::Instance> >& kids = instance->children();
    SuiValue children = SuiValue::makeArray();
    for (std::size_t i = 0; i < kids.size() && budget > 0; ++i) {
        if (!kids[i] || isHiddenInstance(kids[i].get())) continue;
        --budget;
        children.arrayPush(buildItems(kids[i].get(), depth + 1, budget));
    }
    if (!children.empty()) node.objectSet("children", children);
    return node;
}
}  // namespace

void ExplorerPanel::setTree(RobloxPlatform::Runtime::Instance* workspace) {
    if (!workspace) {
        clearTree();
        return;
    }
    int budget = kMaxNodes;
    SuiValue root = SuiValue::makeArray();
    if (workspace->className() == "DataModel") { // 2016: Workspace+services top-level, no game root row
        const std::vector<std::unique_ptr<RobloxPlatform::Runtime::Instance> >& kids = workspace->children();
        std::vector<std::size_t> order;
        for (std::size_t i = 0; i < kids.size(); ++i)
            if (kids[i] && !isHiddenInstance(kids[i].get())) order.push_back(i);
        std::stable_sort(order.begin(), order.end(), [&kids](std::size_t a, std::size_t b) { return canonicalRank(kids[a].get()) < canonicalRank(kids[b].get()); });
        for (std::size_t n = 0; n < order.size() && budget > 0; ++n) {
            --budget;
            root.arrayPush(buildItems(kids[order[n]].get(), 0, budget));
        }
    } else {
        root.arrayPush(buildItems(workspace, 0, budget));
    }
    setTreeItems(root);
}

} // namespace Studio
} // namespace RobloxPlatform
