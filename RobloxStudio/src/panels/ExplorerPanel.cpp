// ================================
// 	ROBLOX ENGINE REWRITE
//
//	ExplorerPanel.cpp - source tree pruned by filter+collapse into runtime TreeView items; selection by path; class icon overlay.
//
//	TODOS: scroll offsets when the runtime TreeView gains them.
// ================================
#include "panels/ExplorerPanel.h"

#include "app/RibbonIcons.h"
#include "ui/suiqt/SuiPainterQt.h"
#include "RobloxPlatform/ui/Sui.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPolygon>

#include <algorithm>
#include <cctype>

namespace RobloxPlatform {
namespace Studio {

using namespace UI;

namespace {
// Minimal stand-in with the same ids when content/sui/explorer.sui is unstaged.
const char kFallbackSui[] =
    "{\"version\":1,\"name\":\"ExplorerPanel\",\"vars\":{"
    "\"bodyFont\":{\"family\":\"Segoe UI\",\"pixelSize\":14,\"weight\":400,\"italic\":false,\"bold\":false}},"
    "\"root\":{\"type\":\"Panel\",\"id\":\"explorerPanel\",\"properties\":{"
    "\"background\":\"#FFFFFF\",\"boxLayout\":{\"orientation\":\"vertical\",\"spacing\":4,\"margins\":[0,0,0,0]}},"
    "\"children\":["
    "{\"type\":\"TreeView\",\"id\":\"explorerTree\",\"properties\":{\"font\":\"$bodyFont\",\"items\":[],\"value\":-1,"
    "\"layoutItem\":{\"weight\":1,\"align\":\"stretch\"}}}]}}";
std::string itemLabel(const SuiValue& item) {
    const char* keys[] = { "label", "text", "name", "title" };
    for (std::size_t i = 0; i < 4; ++i) {
        const SuiValue* value = item.find(keys[i]);
        if (value && value->isString()) return value->asString();
    }
    return item.isString() ? item.asString() : std::string();
}
std::string itemClassName(const SuiValue& item, const std::string& label) {
    const char* keys[] = { "className", "class" };
    for (std::size_t i = 0; i < 2; ++i) {
        const SuiValue* value = item.find(keys[i]);
        if (value && value->isString() && !value->asString().empty()) return value->asString();
    }
    if (label.size() > 3 && label[label.size() - 1] == ')') {
        const std::size_t open = label.rfind(" (");
        if (open != std::string::npos) return label.substr(open + 2, label.size() - open - 3);
    }
    return std::string();
}
std::string lowerOf(const std::string& text) {
    std::string out = text;
    for (std::size_t i = 0; i < out.size(); ++i) out[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(out[i])));
    return out;
}
bool matchesFilter(const std::string& label, const std::string& className, const std::string& lowerFilter) {
    return lowerOf(label).find(lowerFilter) != std::string::npos || lowerOf(className).find(lowerFilter) != std::string::npos;
}
std::string pathKey(const std::vector<int>& path) {
    std::string key;
    for (std::size_t i = 0; i < path.size(); ++i) {
        if (i) key += ",";
        key += std::to_string(path[i]);
    }
    return key;
}
int countNodes(const SuiValue& items) {
    if (!items.isArray()) return 0;
    int total = 0;
    for (int i = 0; i < items.size(); ++i) {
        const SuiValue* item = items.at(i);
        if (!item) continue;
        ++total;
        const SuiValue* children = item->find("children");
        if (children && children->isArray()) total += countNodes(*children);
    }
    return total;
}
void collectCollapsible(const SuiValue& items, const std::vector<int>& prefix, std::vector<std::vector<int> >& out) {
    if (!items.isArray()) return;
    for (int i = 0; i < items.size(); ++i) {
        const SuiValue* item = items.at(i);
        if (!item) continue;
        std::vector<int> path = prefix;
        path.push_back(i);
        const SuiValue* children = item->find("children");
        if (children && children->isArray() && !children->empty()) {
            out.push_back(path);
            collectCollapsible(*children, path, out);
        }
    }
}
SuiValue buildLevel(const std::vector<std::pair<int, std::string> >& rows, std::size_t& pos, int depth) {
    SuiValue level = SuiValue::makeArray();
    while (pos < rows.size() && std::max(0, rows[pos].first) == depth) {
        SuiValue node = SuiValue::makeObject();
        node.objectSet("label", SuiValue(rows[pos].second));
        ++pos;
        if (pos < rows.size() && std::max(0, rows[pos].first) > depth)
            node.objectSet("children", buildLevel(rows, pos, std::max(0, rows[pos].first)));
        level.arrayPush(node);
    }
    return level;
}
}  // namespace

ExplorerPanel::ExplorerPanel(QWidget* parent, const std::string& suiPath)
    : PanelHost(parent), m_sourceCount(0), m_hookedTreeWidget(NULL) {
    if (!suiPath.empty())
        loadDocument(suiPath) || loadDocumentFromString(kFallbackSui);
    else
        loadBundled("explorer.sui", kFallbackSui);
    ensureTreeHook();
}

ExplorerPanel::~ExplorerPanel() {}

UI::SuiColor ExplorerPanel::classIconColor(const std::string& className) {
    if (className == "Workspace") return SuiColor(128, 144, 160);
    if (className == "Part") return SuiColor(40, 110, 200);
    if (className == "Camera") return SuiColor(45, 45, 45);
    if (className == "Lighting") return SuiColor(240, 190, 40);
    if (className == "Script" || className == "LocalScript" || className == "ModuleScript") return SuiColor(230, 120, 30);
    if (className == "Folder") return SuiColor(190, 160, 105);
    return SuiColor(150, 150, 150);
}

void ExplorerPanel::applyItems(const SuiValue& visibleItems) {
    SuiElement* tree = findElement("explorerTree");
    if (!tree) return;
    tree->properties["items"] = visibleItems.isArray() ? visibleItems : SuiValue::makeArray();
    tree->properties["value"] = SuiValue(selectedFlatIndex());
    ensureTreeHook();
    update();
}

void ExplorerPanel::pruneLevel(const SuiValue& items, const std::vector<int>& prefix, int depth, SuiValue& outItems, std::vector<FlatRow>& outRows) {
    if (!items.isArray()) return;
    const std::string lowerFilter = lowerOf(m_filterText);
    for (int i = 0; i < items.size(); ++i) {
        const SuiValue* item = items.at(i);
        if (!item) continue;
        std::vector<int> path = prefix;
        path.push_back(i);
        const std::string label = itemLabel(*item);
        const std::string className = itemClassName(*item, label);
        SuiValue childItems = SuiValue::makeArray();
        std::vector<FlatRow> childRows;
        const SuiValue* children = item->find("children");
        if (children && children->isArray()) pruneLevel(*children, path, depth + 1, childItems, childRows);
        const bool matches = m_filterText.empty() || matchesFilter(label, className, lowerFilter);
        if (!m_filterText.empty() && !matches && childItems.empty()) continue;
        const bool showChildren = isExpanded(path) && !childItems.empty();
        FlatRow row;
        row.label = label;
        row.className = className;
        row.path = path;
        row.depth = depth;
        row.hasVisibleChildren = showChildren;
        row.hasChildren = children && children->isArray() && !children->empty();
        outRows.push_back(row);
        if (showChildren) outRows.insert(outRows.end(), childRows.begin(), childRows.end());
        SuiValue node = SuiValue::makeObject();
        if (item->isObject()) {
            const SuiObject& source = item->asObject();
            for (SuiObject::const_iterator it = source.begin(); it != source.end(); ++it)
                if (it->first != "children") node.objectSet(it->first, it->second);
        }
        node.objectSet("label", SuiValue(label));
        if (!className.empty()) node.objectSet("className", SuiValue(className));
        if (showChildren) node.objectSet("children", childItems);
        outItems.arrayPush(node);
    }
}

void ExplorerPanel::rebuildVisible() {
    m_visibleRows.clear();
    SuiValue visibleItems = SuiValue::makeArray();
    std::vector<int> prefix;
    pruneLevel(m_sourceItems, prefix, 0, visibleItems, m_visibleRows);
    if (selectedFlatIndex() < 0) m_selectedPath = m_visibleRows.empty() ? std::vector<int>() : m_visibleRows[0].path;
    applyItems(visibleItems);
}

void ExplorerPanel::setTreeItems(const SuiValue& items) {
    m_sourceItems = items.isArray() ? items : SuiValue::makeArray();
    m_sourceCount = countNodes(m_sourceItems);
    m_selectedPath.clear();
    rebuildVisible();
}

void ExplorerPanel::setRows(const std::vector<std::pair<int, std::string> >& rows) {
    std::size_t pos = 0;
    SuiValue root = rows.empty() ? SuiValue::makeArray()
                                 : buildLevel(rows, pos, std::max(0, rows[0].first));
    setTreeItems(root);
}

void ExplorerPanel::clearTree() {
    m_sourceItems = SuiValue::makeArray();
    m_sourceCount = 0;
    m_selectedPath.clear();
    rebuildVisible();
}

int ExplorerPanel::selectedFlatIndex() const {
    if (m_selectedPath.empty()) return -1;
    for (std::size_t i = 0; i < m_visibleRows.size(); ++i)
        if (m_visibleRows[i].path == m_selectedPath) return static_cast<int>(i);
    return -1;
}

void ExplorerPanel::fireSelectionChanged() {
    if (selectionChanged) selectionChanged(m_selectedPath);
}

void ExplorerPanel::setSelectionByPath(const std::vector<int>& path) {
    if (path.empty()) {
        if (m_selectedPath.empty()) return;
        m_selectedPath.clear();
        if (SuiElement* tree = findElement("explorerTree")) tree->properties["value"] = SuiValue(-1);
        update();
        fireSelectionChanged();
        return;
    }
    int flatIndex = -1;
    for (std::size_t i = 0; i < m_visibleRows.size(); ++i)
        if (m_visibleRows[i].path == path) flatIndex = static_cast<int>(i);
    if (flatIndex < 0 || path == m_selectedPath) return;
    m_selectedPath = path;
    if (SuiElement* tree = findElement("explorerTree")) tree->properties["value"] = SuiValue(flatIndex);
    update();
    fireSelectionChanged();
}

bool ExplorerPanel::setSelectionByFlatIndex(int flatIndex) {
    if (flatIndex < 0 || flatIndex >= static_cast<int>(m_visibleRows.size())) return false;
    if (m_visibleRows[static_cast<std::size_t>(flatIndex)].path == m_selectedPath) return true;
    m_selectedPath = m_visibleRows[static_cast<std::size_t>(flatIndex)].path;
    if (SuiElement* tree = findElement("explorerTree")) tree->properties["value"] = SuiValue(flatIndex);
    update();
    fireSelectionChanged();
    return true;
}

void ExplorerPanel::handleTreeSelection(int flatIndex) {
    if (flatIndex < 0 || flatIndex >= static_cast<int>(m_visibleRows.size())) return;
    const std::vector<int> path = m_visibleRows[static_cast<std::size_t>(flatIndex)].path;
    if (path == m_selectedPath) return;
    m_selectedPath = path;
    update();
    fireSelectionChanged();
}

void ExplorerPanel::ensureTreeHook() {
    SuiWidget* root = rootWidget();
    if (!root) return;
    SuiWidget* treeWidget = root->findById("explorerTree");
    if (!treeWidget || treeWidget == m_hookedTreeWidget) return;
    m_hookedTreeWidget = treeWidget;
    treeWidget->onSelectionChanged([this](const SuiEvent& event) { handleTreeSelection(event.itemIndex); });
}

void ExplorerPanel::setFilterText(const std::string& text) {
    if (text == m_filterText) return;
    m_filterText = text;
    rebuildVisible();
}

void ExplorerPanel::setExpanded(const std::vector<int>& path, bool expanded) {
    if (path.empty()) return;
    m_expanded[pathKey(path)] = expanded;
    rebuildVisible();
}

bool ExplorerPanel::isExpanded(const std::vector<int>& path) const {
    const std::map<std::string, bool>::const_iterator it = m_expanded.find(pathKey(path));
    return it == m_expanded.end() ? true : it->second;
}

void ExplorerPanel::expandAll() {
    m_expanded.clear();
    rebuildVisible();
}

void ExplorerPanel::collapseAll() {
    std::vector<std::vector<int> > paths;
    std::vector<int> prefix;
    collectCollapsible(m_sourceItems, prefix, paths);
    for (std::size_t i = 0; i < paths.size(); ++i) m_expanded[pathKey(paths[i])] = false;
    rebuildVisible();
}

std::string ExplorerPanel::labelAt(int flatIndex) const {
    if (flatIndex < 0 || flatIndex >= static_cast<int>(m_visibleRows.size())) return std::string();
    return m_visibleRows[static_cast<std::size_t>(flatIndex)].label;
}

std::string ExplorerPanel::classNameAt(int flatIndex) const {
    if (flatIndex < 0 || flatIndex >= static_cast<int>(m_visibleRows.size())) return std::string();
    return m_visibleRows[static_cast<std::size_t>(flatIndex)].className;
}

std::string ExplorerPanel::selectedLabel() const {
    return labelAt(selectedFlatIndex());
}

void ExplorerPanel::paintContents(SuiPainter& painter) {
    PanelHost::paintContents(painter);
    const SuiElement* tree = findElement("explorerTree");
    if (!tree || tree->rect.isEmpty()) return;
    const SuiRect rect = tree->rect;
    const SuiFont font = tree->fontProperty(SuiFont());
    const int rowHeight = font.pixelSize > 0 ? font.pixelSize + 6 : 18;
    const SuiColor foreground = tree->colorProperty("foreground", SuiColor::black());
    const SuiColor background = tree->colorProperty("background", SuiColor::white());
    const int selected = selectedFlatIndex();
    const SuiTextOptions options;
    const SuiColor selectionColor(99, 147, 211);  // sampled ref-05 selected-row average (#6393D3), overlay-corrects the runtime pale fill
    SuiPainterQt* qtSuiPainter = dynamic_cast<SuiPainterQt*>(&painter);
    QPainter* qtPainter = qtSuiPainter ? qtSuiPainter->qtPainter() : NULL;
    for (std::size_t i = 0; i < m_visibleRows.size(); ++i) {
        const int rowY = rect.y + static_cast<int>(i) * rowHeight;
        if (rowY >= rect.bottom()) break;
        const bool isSelected = static_cast<int>(i) == selected;
        const int slotX = rect.x + 4 + m_visibleRows[i].depth * 14;
        if (isSelected) {
            painter.fillRect(SuiRect(rect.x, rowY, rect.width, rowHeight), selectionColor);
        } else {
            painter.fillRect(SuiRect(slotX, rowY, rect.right() - slotX, rowHeight), background);
        }
        const int iconSize = rowHeight >= 16 ? 16 : rowHeight;  // native 16px class icons at the 20px pitch
        const SuiRect iconRect(slotX + 12, rowY + (rowHeight - iconSize) / 2, iconSize, iconSize);
        const SuiRect labelRect(slotX + 12 + iconSize + 2, rowY, rect.right() - slotX - 12 - iconSize - 2, rowHeight);
        if (labelRect.width > 0) painter.drawText(labelRect, font, isSelected ? SuiColor::white() : foreground, m_visibleRows[i].label, options);
        if (m_visibleRows[i].hasChildren) {
            const bool expanded = isExpanded(m_visibleRows[i].path);
            const int centerY = rowY + rowHeight / 2;
            if (qtPainter) {
                QPolygon arrow;
                if (expanded) {
                    arrow << QPoint(slotX + 1, centerY - 4) << QPoint(slotX + 11, centerY - 4) << QPoint(slotX + 6, centerY + 4);
                } else {
                    arrow << QPoint(slotX + 2, centerY - 5) << QPoint(slotX + 2, centerY + 5) << QPoint(slotX + 10, centerY);
                }
                qtPainter->save();
                qtPainter->setBrush(QColor(30, 30, 30));
                qtPainter->setPen(Qt::NoPen);
                qtPainter->drawPolygon(arrow);
                qtPainter->restore();
            } else if (expanded) {
                painter.drawLine(SuiPoint(slotX + 1, centerY - 4), SuiPoint(slotX + 11, centerY - 4), SuiColor(30, 30, 30), 1);
                painter.drawLine(SuiPoint(slotX + 1, centerY - 4), SuiPoint(slotX + 6, centerY + 4), SuiColor(30, 30, 30), 1);
                painter.drawLine(SuiPoint(slotX + 11, centerY - 4), SuiPoint(slotX + 6, centerY + 4), SuiColor(30, 30, 30), 1);
            } else {
                painter.drawLine(SuiPoint(slotX + 2, centerY - 5), SuiPoint(slotX + 2, centerY + 5), SuiColor(30, 30, 30), 1);
                painter.drawLine(SuiPoint(slotX + 2, centerY - 5), SuiPoint(slotX + 10, centerY), SuiColor(30, 30, 30), 1);
                painter.drawLine(SuiPoint(slotX + 2, centerY + 5), SuiPoint(slotX + 10, centerY), SuiColor(30, 30, 30), 1);
            }
        }
        const QIcon classIcon = RibbonIcons::classIcon(QString::fromStdString(m_visibleRows[i].className));
        const QPixmap iconPixmap = classIcon.isNull() ? QPixmap() : classIcon.pixmap(iconSize, iconSize);
        if (qtPainter && !iconPixmap.isNull()) {
            qtPainter->drawPixmap(iconRect.x, iconRect.y, iconSize, iconSize, iconPixmap);
        } else {
            painter.fillRect(iconRect, classIconColor(m_visibleRows[i].className));
            painter.drawBorder(iconRect, SuiColor(60, 60, 60), 1);
        }
    }
}

void ExplorerPanel::mousePressEvent(QMouseEvent* event) {
    if (!event || event->button() != Qt::LeftButton || !rootWidget()) {
        QWidget::mousePressEvent(event);
        return;
    }
    ensureTreeHook();
    SuiEvent suiEvent(SuiEventType::Click);
    suiEvent.point = SuiPoint(event->x(), event->y());
    if (rootWidget()->handleEvent(suiEvent)) {
        event->accept();
        update();
        return;
    }
    QWidget::mousePressEvent(event);
}

void ExplorerPanel::mouseDoubleClickEvent(QMouseEvent* event) {
    if (!event || event->button() != Qt::LeftButton || !rootWidget()) {
        QWidget::mouseDoubleClickEvent(event);
        return;
    }
    ensureTreeHook();
    SuiEvent suiEvent(SuiEventType::DoubleClick);
    suiEvent.point = SuiPoint(event->x(), event->y());
    const bool handled = rootWidget()->handleEvent(suiEvent);
    if (doubleClicked && !m_selectedPath.empty()) {
        doubleClicked(m_selectedPath); // double-click acts on the press-selected row (press precedes dblclick)
    }
    if (handled) {
        event->accept();
        update();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

} // namespace Studio
} // namespace RobloxPlatform
