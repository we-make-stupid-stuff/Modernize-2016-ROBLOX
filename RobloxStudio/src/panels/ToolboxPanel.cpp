// ================================
// 	ROBLOX ENGINE REWRITE
//
//	ToolboxPanel.cpp - caller-supplied results into resultsList ListBox; empty model collapses ListBox and centers the unsupported footer mid-panel via layout weights.
//
//	TODOS: online catalogue when networking lands; PanelHost Qt->SuiEvent input bridge (runtime textChanged hook below already feeds setSearchText once events arrive).
// ================================
#include "panels/ToolboxPanel.h"

#include "RobloxPlatform/ui/Sui.h"

#include <algorithm>
#include <cctype>

namespace RobloxPlatform {
namespace Studio {

using namespace UI;

const char* const ToolboxPanel::kUnsupportedText = "Toolbox is not supported currently";

namespace {
const int kFooterHeight = 18;  // results-state footer strip height (explicit height beats layout weight in SuiLayoutSolver category 0)

// Minimal stand-in with the same ids when content/sui/toolbox.sui is unstaged.
const char kFallbackSui[] =
    "{\"version\":1,\"name\":\"ToolboxPanel\",\"vars\":{"
    "\"bodyFont\":{\"family\":\"Segoe UI\",\"pixelSize\":12,\"weight\":400,\"italic\":false,\"bold\":false}},"
    "\"root\":{\"type\":\"Panel\",\"id\":\"toolboxPanel\",\"properties\":{"
    "\"background\":\"#F0F0F0\",\"boxLayout\":{\"orientation\":\"vertical\",\"spacing\":4,\"margins\":[0,0,0,0]}},"
    "\"children\":["
    "{\"type\":\"TextBox\",\"id\":\"searchBox\",\"properties\":{\"text\":\"\",\"placeholder\":\"Search\",\"font\":\"$bodyFont\","
    "\"height\":22,\"onTextChanged\":\"toolboxSearchChanged\",\"layoutItem\":{\"align\":\"stretch\"}}},"
    "{\"type\":\"ListBox\",\"id\":\"resultsList\",\"properties\":{\"font\":\"$bodyFont\",\"items\":[],\"value\":-1,"
    "\"layoutItem\":{\"weight\":1,\"align\":\"stretch\"}}},"
    "{\"type\":\"Label\",\"id\":\"footerLabel\",\"properties\":{\"text\":\"Toolbox is not supported currently\","
    "\"font\":\"$bodyFont\",\"textAlign\":\"center\",\"layoutItem\":{\"weight\":1,\"align\":\"stretch\"}}}]}}";

SuiValue stretchLayoutItem(int weight) {
    SuiValue item = SuiValue::makeObject();
    item.objectSet("weight", SuiValue(weight));
    item.objectSet("align", SuiValue("stretch"));
    return item;
}

std::string toLower(const std::string& text) {
    std::string out = text;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char ch) { return std::tolower(ch); });
    return out;
}
}  // namespace

ToolboxPanel::ToolboxPanel(QWidget* parent, const std::string& suiPath)
    : PanelHost(parent), m_selectedIndex(-1) {
    if (!suiPath.empty())
        loadDocument(suiPath) || loadDocumentFromString(kFallbackSui);
    else
        loadBundled("toolbox.sui", kFallbackSui);
    hookSearchSignal();
    syncList();
}

ToolboxPanel::~ToolboxPanel() {}

// Runtime signal hook: SuiTextBoxWidget fires textChanged on textInput/keyPress edits (SuiWidgets.cpp), routed here once a host delivers SuiEvents.
void ToolboxPanel::hookSearchSignal() {
    SuiWidget* root = rootWidget();
    SuiWidget* box = root ? root->findById("searchBox") : NULL;
    if (!box) return;
    box->onTextChanged([this](const SuiEvent& event) {
        if (event.payload.isString()) setSearchText(event.payload.asString());
    });
}

void ToolboxPanel::setResults(const std::vector<std::string>& results) {
    m_results = results;
    resetSelectionToFirst();
    syncList();
}

void ToolboxPanel::setSearchText(const std::string& text) {
    m_searchText = text;
    resetSelectionToFirst();
    syncList();
}

std::vector<std::string> ToolboxPanel::filteredResults() const {
    if (m_searchText.empty()) return m_results;
    const std::string needle = toLower(m_searchText);
    std::vector<std::string> visible;
    for (std::size_t i = 0; i < m_results.size(); ++i) {
        if (toLower(m_results[i]).find(needle) != std::string::npos) visible.push_back(m_results[i]);
    }
    return visible;
}

int ToolboxPanel::selectedIndex() const {
    const std::vector<std::string> visible = filteredResults();
    if (visible.empty()) return -1;
    const SuiElement* list = findElement("resultsList");
    const SuiValue* value = list ? list->findProperty("value") : NULL;
    const int index = value ? static_cast<int>(value->asInt(m_selectedIndex)) : m_selectedIndex;
    return (index >= 0 && index < static_cast<int>(visible.size())) ? index : -1;
}

void ToolboxPanel::setSelectedIndex(int index) {
    const int count = rowCount();
    m_selectedIndex = count == 0 ? -1 : std::max(0, std::min(index, count - 1));
    syncList();
}

std::string ToolboxPanel::selectedText() const {
    const int index = selectedIndex();
    if (index < 0) return std::string();
    return filteredResults()[static_cast<std::size_t>(index)];
}

void ToolboxPanel::resetSelectionToFirst() {
    m_selectedIndex = filteredResults().empty() ? -1 : 0;
}

std::string ToolboxPanel::footerText(int visibleCount) const {
    if (m_results.empty()) return std::string(kUnsupportedText);
    if (visibleCount == 0) return "No results for \"" + m_searchText + "\"";
    return std::to_string(visibleCount) + (visibleCount == 1 ? " item" : " items");
}

void ToolboxPanel::syncList() {
    const std::vector<std::string> visible = filteredResults();
    if (m_selectedIndex >= static_cast<int>(visible.size())) m_selectedIndex = visible.empty() ? -1 : 0;
    SuiElement* search = findElement("searchBox");
    if (search) search->properties["text"] = SuiValue(m_searchText);
    // Empty model: collapse ListBox (explicit height 0) so the weighted footer owns the mid-panel area and paints centered (painter AlignVCenter).
    const bool emptyModel = m_results.empty();
    SuiElement* list = findElement("resultsList");
    if (list) {
        SuiValue items = SuiValue::makeArray();
        for (std::size_t i = 0; i < visible.size(); ++i) items.arrayPush(SuiValue(visible[i]));
        list->properties["items"] = items;
        list->properties["value"] = SuiValue(m_selectedIndex);
        if (emptyModel) {
            list->properties["height"] = SuiValue(0);
        } else {
            list->properties.erase("height");
            list->properties["layoutItem"] = stretchLayoutItem(1);
        }
    }
    SuiElement* footer = findElement("footerLabel");
    if (footer) {
        footer->properties["text"] = SuiValue(footerText(static_cast<int>(visible.size())));
        // Height must be erased for weight to apply (explicit height wins over weight), restored as the results-state strip.
        if (emptyModel) {
            footer->properties.erase("height");
            footer->properties["layoutItem"] = stretchLayoutItem(1);
        } else {
            footer->properties["height"] = SuiValue(kFooterHeight);
            footer->properties.erase("layoutItem");
        }
    }
    update();
}

} // namespace Studio
} // namespace RobloxPlatform
