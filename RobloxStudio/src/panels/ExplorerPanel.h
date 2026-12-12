// ================================
// 	ROBLOX ENGINE REWRITE
//
//	ExplorerPanel.h - instance tree panel over explorer.sui (TreeView explorerTree).
//
//	TODOS: scroll offsets when the runtime TreeView gains them.
// ================================
#pragma once

#include "panels/PanelHost.h"

#include "RobloxPlatform/ui/Sui.h"

#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

class QMouseEvent;

namespace RobloxPlatform {
namespace Runtime {
class Instance;  // forward-declared: full type only in ExplorerPanelInstance.cpp
} // namespace Runtime
namespace Studio {

class ExplorerPanel : public PanelHost {
public:
    typedef std::function<void(const std::vector<int>&)> SelectionChangedCallback;
    SelectionChangedCallback selectionChanged;  // fired on programmatic and click selection change only
    SelectionChangedCallback doubleClicked;  // fired on double-click of the press-selected row (same path payload)
    explicit ExplorerPanel(QWidget* parent = 0, const std::string& suiPath = std::string());  // empty suiPath = bundled explorer.sui, else fallback
    virtual ~ExplorerPanel();
    void setTreeItems(const UI::SuiValue& items);  // nested {label,className,children} source tree; selection resets to first visible row silently
    void setRows(const std::vector<std::pair<int, std::string> >& rows);  // flat (depth,label) rows in depth-first order
    void setTree(RobloxPlatform::Runtime::Instance* workspace);  // live Runtime subtree, bare-name labels; DataModel root skipped, canonical service order, internal services hidden
    void clearTree();  // drops source+visible rows+selection, keeps filter/expanded settings
    void setSelectionByPath(const std::vector<int>& path);  // empty clears; hidden/invalid path is a no-op; fires selectionChanged on change
    bool setSelectionByFlatIndex(int flatIndex);  // visible flat index; false when out of range, fires on change
    std::vector<int> selectedPath() const { return m_selectedPath; }  // source-tree path of the selected row, empty when none
    int selectedFlatIndex() const;  // visible flat index of the selection, -1 when none/hidden
    void setFilterText(const std::string& text);  // CI substring on label+className; match or descendant-match keeps a node, children of a match are not auto-shown
    const std::string& filterText() const { return m_filterText; }
    void setExpanded(const std::vector<int>& path, bool expanded);  // collapsed node hides its whole subtree even under an active filter
    bool isExpanded(const std::vector<int>& path) const;  // default expanded=true for every path
    void expandAll();  // clears all collapse flags and rebuilds the visible rows
    void collapseAll();  // collapses every source node that has children
    static UI::SuiColor classIconColor(const std::string& className);  // Workspace grey-blue, Part blue, Camera dark, Lighting yellow, Script orange, Folder tan, else grey
    int rowCount() const { return static_cast<int>(m_visibleRows.size()); }  // visible rows after filter+collapse
    int sourceRowCount() const { return m_sourceCount; }  // rows in the unfiltered, uncollapsed source tree
    std::string labelAt(int flatIndex) const;  // visible flat index -> label, empty when out of range
    std::string classNameAt(int flatIndex) const;  // visible flat index -> className (explicit prop, else "(Class)" label suffix)
    std::string selectedLabel() const;  // label of m_selectedPath in the visible rows, empty when none

protected:
    virtual void paintContents(UI::SuiPainter& painter);  // base paint, then full-row selection correction + arrows, 16px class icons (fallback: square), labels redrawn (white when selected)
    virtual void mousePressEvent(QMouseEvent* event);  // forwards left clicks to the runtime SuiWidget tree (click-to-select)
    virtual void mouseDoubleClickEvent(QMouseEvent* event);  // forwards double clicks the same way (selection + itemActivated in runtime)

private:
    struct FlatRow {
        std::string label;
        std::string className;
        std::vector<int> path;
        int depth;
        bool hasVisibleChildren;
        bool hasChildren;
        FlatRow() : depth(0), hasVisibleChildren(false), hasChildren(false) {}
    };
    void applyItems(const UI::SuiValue& visibleItems);  // pushes pruned items + selected flat index into explorerTree "items"/"value"
    void rebuildVisible();  // prunes source by filter+collapse into m_visibleRows/items; silently rehomes a hidden selection to row 0
    void pruneLevel(const UI::SuiValue& items, const std::vector<int>& prefix, int depth, UI::SuiValue& outItems, std::vector<FlatRow>& outRows);  // DFS prune one level: kept iff filter-empty, match, or kept descendant (and shown only when expanded)
    void ensureTreeHook();  // registers the runtime selectionChanged handler once per rebuilt tree widget
    void handleTreeSelection(int flatIndex);  // runtime click -> map flat to path, store, fire selectionChanged
    void fireSelectionChanged();  // invokes selectionChanged with m_selectedPath when set
    UI::SuiValue m_sourceItems;  // full nested source tree as last set (never mutated by filter/collapse)
    std::vector<FlatRow> m_visibleRows;  // DFS preorder rows actually handed to the runtime TreeView
    std::map<std::string, bool> m_expanded;  // "0,2,1" path key -> expanded flag, absent = expanded
    std::string m_filterText;  // active filter substring, empty = no filtering
    std::vector<int> m_selectedPath;  // source-tree path of the selected row, empty = no selection
    int m_sourceCount;  // total nodes in m_sourceItems ignoring filter/collapse
    UI::SuiWidget* m_hookedTreeWidget;  // tree widget already registered for selectionChanged, null when unhooked
};

} // namespace Studio
} // namespace RobloxPlatform
