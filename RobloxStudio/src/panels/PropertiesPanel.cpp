// ================================
// 	ROBLOX ENGINE REWRITE
//
//	PropertiesPanel.cpp - setSelection rebuilds the selection class's rows, syncs native editors, and each apply slot writes one typed value back.
//
//	TODOS: CFrame rotation row; scroll when rows overflow the panel.
// ================================
#include "panels/PropertiesPanel.h"

#include "RobloxPlatform/runtime/DataModel.h"
#include "RobloxPlatform/ui/Sui.h"

#include <QCheckBox>
#include <QFont>
#include <QLineEdit>
#include <QMouseEvent>
#include <QResizeEvent>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>

namespace RobloxPlatform {
namespace Studio {

using namespace UI;

namespace {
enum RowKind { KindClassName, KindParent, KindName, KindTextProp, KindNumberProp, KindSize, KindColor, KindPosition, KindBoolProp, KindNumberEdit };  // value source + editor binding per row
struct RowDef { const char* key; const char* rowId; const char* valueId; const char* section; RowKind kind; };
// Workspace rows mirror old descriptors: Workspace.cpp DistributedGameTime double/Data :102, StreamingEnabled bool/Behavior :103, FilteringEnabled :106, FallenPartsDestroyHeight float/Behavior :107, AllowThirdPartySales :108, Terrain Ref/Behavior :227, CurrentCamera Ref/Data :236; PrimaryPart ModelInstance.cpp:36; Archivable = Instance base.
const RowDef kWorkspaceRows[] = {  // ref06 Workspace set, visual order
    { "ClassName", "rowClassName", "propClassNameValue", "Data", KindClassName },
    { "CurrentCamera", "rowCurrentCamera", "propCurrentCameraValue", "Data", KindTextProp },
    { "DistributedGameTime", "rowDistributedGameTime", "propDistributedGameTimeValue", "Data", KindNumberProp },
    { "Name", "rowName", "propNameValue", "Data", KindName },
    { "Parent", "rowParent", "propParentValue", "Data", KindParent },
    { "PrimaryPart", "rowPrimaryPart", "propPrimaryPartValue", "Data", KindTextProp },
    { "AllowThirdPartySales", "rowAllowThirdPartySales", "propAllowThirdPartySalesValue", "Behavior", KindBoolProp },
    { "Archivable", "rowArchivable", "propArchivableValue", "Behavior", KindBoolProp },
    { "FallenPartsDestroyHeight", "rowFallenPartsDestroyHeight", "propFallenPartsDestroyHeightValue", "Behavior", KindNumberEdit },
    { "FilteringEnabled", "rowFilteringEnabled", "propFilteringEnabledValue", "Behavior", KindBoolProp },
    { "StreamingEnabled", "rowStreamingEnabled", "propStreamingEnabledValue", "Behavior", KindBoolProp },
    { "Terrain", "rowTerrain", "propTerrainValue", "Behavior", KindTextProp },
};
const int kWorkspaceRowTotal = 12;
const RowDef kPartRows[] = {  // Part + generic fallback set (v3 rows, visual order)
    { "ClassName", "rowClassName", "propClassNameValue", "Data", KindClassName },
    { "Name", "rowName", "propNameValue", "Data", KindName },
    { "Parent", "rowParent", "propParentValue", "Data", KindParent },
    { "Size", "rowSize", "propSizeValue", "Data", KindSize },
    { "Color", "rowColor", "propColorValue", "Data", KindColor },
    { "Position", "rowPosition", "propPositionValue", "Data", KindPosition },
    { "Anchored", "rowAnchored", "propAnchoredValue", "Behavior", KindBoolProp },
};
const int kPartRowTotal = 7;
const char* const kBodyChildIds[] = { "propObjectHeader", "sectionDataHeader", "rowClassName", "rowCurrentCamera", "rowDistributedGameTime", "rowName", "rowParent", "rowPrimaryPart", "rowSize", "rowColor", "rowPosition", "sectionBehaviorHeader", "rowAllowThirdPartySales", "rowArchivable", "rowFallenPartsDestroyHeight", "rowFilteringEnabled", "rowStreamingEnabled", "rowTerrain", "rowAnchored" };  // superset propertiesBody order in properties.sui
const int kBodyChildTotal = 19;
const char* const kAllDataRowIds[] = { "rowClassName", "rowCurrentCamera", "rowDistributedGameTime", "rowName", "rowParent", "rowPrimaryPart", "rowSize", "rowColor", "rowPosition" };  // superset Data rows
const int kAllDataRowTotal = 9;
const char* const kAllBehaviorRowIds[] = { "rowAllowThirdPartySales", "rowArchivable", "rowFallenPartsDestroyHeight", "rowFilteringEnabled", "rowStreamingEnabled", "rowTerrain", "rowAnchored" };  // superset Behavior rows
const int kAllBehaviorRowTotal = 7;
const char kPlaceholder[] = "(no selection)";
// Fallback geometry mirroring properties.sui vars (margin 4, object header 20, section/row 18 + spacing 1 = pitch 19, key 144 + spacing 4); per-table tops via fallbackTopForRow().
const int kFallbackX = 152;
const int kFallbackRowHeight = 18;

std::string formatNumber(float value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.3g", static_cast<double>(value));
    return std::string(buffer);
}

std::string formatNumberDouble(double value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.3g", value);
    return std::string(buffer);
}

std::string formatVec3(const RobloxPlatform::Runtime::Vec3& value) {
    return formatNumber(value.x) + ", " + formatNumber(value.y) + ", " + formatNumber(value.z);
}

std::string formatColor(const RobloxPlatform::Runtime::Color3& value) {
    return formatNumber(value.r) + ", " + formatNumber(value.g) + ", " + formatNumber(value.b);
}

// Trim ASCII whitespace from both ends.
std::string trimText(const std::string& text) {
    std::size_t first = 0;
    while (first < text.size() && (text[first] == ' ' || text[first] == '\t' || text[first] == '\r' || text[first] == '\n')) ++first;
    std::size_t last = text.size();
    while (last > first && (text[last - 1] == ' ' || text[last - 1] == '\t' || text[last - 1] == '\r' || text[last - 1] == '\n')) --last;
    return text.substr(first, last - first);
}

// Exactly 3 comma-separated finite floats; trailing junk or a wrong count fails (caller reverts, writes nothing).
bool parseTriple(const std::string& text, float out[3]) {
    std::string parts[3];
    int count = 0;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t comma = text.find(',', start);
        if (count >= 3) return false;
        parts[count++] = trimText(text.substr(start, comma == std::string::npos ? std::string::npos : comma - start));
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    if (count != 3) return false;
    for (int i = 0; i < 3; ++i) {
        if (parts[i].empty()) return false;
        char* end = NULL;
        const float value = std::strtof(parts[i].c_str(), &end);
        if (end != parts[i].c_str() + parts[i].size()) return false;
        if (!std::isfinite(value)) return false;
        out[i] = value;
    }
    return true;
}

// One finite double, whole-token; false leaves the caller to revert text and write nothing.
bool parseDoubleValue(const std::string& text, double& out) {
    const std::string token = trimText(text);
    if (token.empty()) return false;
    char* end = NULL;
    const double value = std::strtod(token.c_str(), &end);
    if (end != token.c_str() + token.size()) return false;
    if (!std::isfinite(value)) return false;
    out = value;
    return true;
}

// Row table for tableKind (0 = generic/Part, 1 = Workspace).
const RowDef* tableRowsFor(int tableKind, int& count) {
    if (tableKind == 1) { count = kWorkspaceRowTotal; return kWorkspaceRows; }
    count = kPartRowTotal;
    return kPartRows;
}

// Display text for one row from the Instance prop bag (absent props default to 0/false/"").
std::string rowValueText(const RowDef& row, const RobloxPlatform::Runtime::Instance* inst) {
    switch (row.kind) {
        case KindClassName: return inst->className();
        case KindParent: return inst->parent() ? inst->parent()->name() : std::string();
        case KindName: return inst->name();
        case KindTextProp: return inst->getString(row.key, "");
        case KindNumberProp: return formatNumberDouble(inst->getNumber(row.key, 0));
        case KindNumberEdit: return formatNumberDouble(inst->getNumber(row.key, 0));
        case KindSize: return formatVec3(inst->partSize());
        case KindColor: return formatColor(inst->partColor());
        case KindPosition: return formatVec3(inst->partCFrame().position);
        case KindBoolProp: return inst->getBool(row.key, false) ? "true" : "false";
    }
    return std::string();
}

// One native line editor parented to the panel, styled to the $bodyFont of properties.sui.
QLineEdit* makeLineEditor(QWidget* parent, const char* objectName) {
    QLineEdit* editor = new QLineEdit(parent);
    editor->setObjectName(QString::fromLatin1(objectName));
    QFont font(QString::fromLatin1("Segoe UI"));
    font.setPixelSize(12);
    editor->setFont(font);
    editor->setFrame(false);  // flat 2016 look: plain text until focused
    editor->setStyleSheet(QString::fromLatin1("QLineEdit { background: transparent; border: none; } QLineEdit:focus { background: #FFFFFF; border: 1px solid #ABABAB; }"));
    editor->setEnabled(false);
    return editor;
}

// One flat small checkbox editor parented to the panel (2016 bool rows).
QCheckBox* makeBoolEditor(QWidget* parent, const char* objectName) {
    QCheckBox* editor = new QCheckBox(parent);
    editor->setObjectName(QString::fromLatin1(objectName));
    editor->setStyleSheet(QString::fromLatin1("QCheckBox { background: transparent; border: none; spacing: 4px; } QCheckBox::indicator { width: 12px; height: 12px; }"));
    editor->setEnabled(false);
    return editor;
}

// One collapsible section header Panel (light grey, bold title) for the fallback Sui.
std::string makeSectionSui(const char* panelId, const char* titleId, const char* title) {
    std::string section = "{\"type\":\"Panel\",\"id\":\"";
    section += panelId;
    section += "\",\"properties\":{\"height\":18,\"background\":\"#D0D0D0\",\"boxLayout\":{\"orientation\":\"horizontal\",\"spacing\":0,\"margins\":[4,0,4,0]}},\"children\":[";
    section += "{\"type\":\"Label\",\"id\":\"";
    section += titleId;
    section += "\",\"properties\":{\"text\":\"";
    section += title;
    section += "\",\"font\":\"$sectionFont\",\"foreground\":\"#000000\",\"textAlign\":\"left\",\"layoutItem\":{\"weight\":1,\"align\":\"stretch\"}}}]}";
    return section;
}

// Embedded stand-in mirroring content/sui/properties.sui ids when the file is unstaged.
std::string makeFallbackSui() {
    struct FallbackRow { const char* key; const char* rowId; const char* valueId; bool grey; bool painted; bool alt; };
    const FallbackRow visualRows[] = {  // superset propertiesBody order: 9 Data rows, then 7 Behavior rows (panel filters per class)
        { "ClassName", "rowClassName", "propClassNameValue", true, true, true },
        { "CurrentCamera", "rowCurrentCamera", "propCurrentCameraValue", true, true, false },
        { "DistributedGameTime", "rowDistributedGameTime", "propDistributedGameTimeValue", false, true, true },
        { "Name", "rowName", "propNameValue", false, false, false },
        { "Parent", "rowParent", "propParentValue", true, true, true },
        { "PrimaryPart", "rowPrimaryPart", "propPrimaryPartValue", true, true, false },
        { "Size", "rowSize", "propSizeValue", false, false, false },
        { "Color", "rowColor", "propColorValue", false, false, true },
        { "Position", "rowPosition", "propPositionValue", false, false, false },
        { "AllowThirdPartySales", "rowAllowThirdPartySales", "propAllowThirdPartySalesValue", false, false, true },
        { "Archivable", "rowArchivable", "propArchivableValue", false, false, false },
        { "FallenPartsDestroyHeight", "rowFallenPartsDestroyHeight", "propFallenPartsDestroyHeightValue", false, false, true },
        { "FilteringEnabled", "rowFilteringEnabled", "propFilteringEnabledValue", false, false, false },
        { "StreamingEnabled", "rowStreamingEnabled", "propStreamingEnabledValue", false, false, true },
        { "Terrain", "rowTerrain", "propTerrainValue", true, true, false },
        { "Anchored", "rowAnchored", "propAnchoredValue", false, false, true },
    };
    std::string body;
    const std::string header = "{\"type\":\"Label\",\"id\":\"propObjectHeader\",\"properties\":{\"text\":\"(no selection)\",\"font\":\"$objectFont\",\"foreground\":\"#000000\",\"textAlign\":\"left\",\"height\":20,\"layoutItem\":{\"align\":\"stretch\"}}}";
    body += header;
    body += ",";
    body += makeSectionSui("sectionDataHeader", "sectionDataTitle", "\xE2\x96\xBC Data");
    for (int i = 0; i < 16; ++i) {
        if (i == 9) { body += ","; body += makeSectionSui("sectionBehaviorHeader", "sectionBehaviorTitle", "\xE2\x96\xBC Behavior"); }
        const FallbackRow& row = visualRows[i];
        body += ",";
        body += "{\"type\":\"Panel\",\"id\":\"";
        body += row.rowId;
        body += "\",\"properties\":{\"height\":18,";
        if (row.alt) body += "\"background\":\"#F7F7F7\",";
        const char* fg = row.grey ? "#808080" : "#000000";  // grey rows paint grey; editable values stay hidden anchors under the editors
        body += "\"boxLayout\":{\"orientation\":\"horizontal\",\"spacing\":4,\"margins\":[0,0,0,0]}},\"children\":[";
        body += "{\"type\":\"Label\",\"properties\":{\"text\":\"";
        body += row.key;
        body += "\",\"font\":\"$bodyFont\",\"foreground\":\"";
        body += fg;
        body += "\",\"textAlign\":\"left\",\"width\":144}},";
        body += "{\"type\":\"Label\",\"id\":\"";
        body += row.valueId;
        body += "\",\"properties\":{\"visible\":";
        body += row.painted ? "true" : "false";
        body += ",\"text\":\"(no selection)\",\"font\":\"$bodyFont\",\"foreground\":\"";
        body += fg;
        body += "\",\"textAlign\":\"left\",\"layoutItem\":{\"weight\":1,\"align\":\"stretch\"}}}]}";
    }
    std::string text = "{\"version\":1,\"name\":\"PropertiesPanel\",\"vars\":{";
    text += "\"bodyFont\":{\"family\":\"Segoe UI\",\"pixelSize\":12,\"weight\":400,\"italic\":false,\"bold\":false},";
    text += "\"sectionFont\":{\"family\":\"Segoe UI\",\"pixelSize\":9,\"weight\":700,\"italic\":false,\"bold\":true},";
    text += "\"objectFont\":{\"family\":\"Segoe UI\",\"pixelSize\":11,\"weight\":400,\"italic\":false,\"bold\":false}},";
    text += "\"root\":{\"type\":\"Panel\",\"id\":\"propertiesPanel\",\"properties\":{";
    text += "\"background\":\"#F0F0F0\",\"boxLayout\":{\"orientation\":\"vertical\",\"spacing\":0,\"margins\":[0,0,0,0]}},\"children\":[";
    text += "{\"type\":\"Panel\",\"id\":\"propertiesBody\",\"properties\":{\"background\":\"#FFFFFF\",";
    text += "\"boxLayout\":{\"orientation\":\"vertical\",\"spacing\":1,\"margins\":[4,4,4,4]},";
    text += "\"layoutItem\":{\"weight\":1,\"align\":\"stretch\"}},\"children\":[";
    text += body;
    text += "]}]}}";
    return text;
}

std::string valuePart(const std::string& row) {
    const std::size_t pos = row.find(": ");
    return pos == std::string::npos ? row : row.substr(pos + 2);
}
}  // namespace

PropertiesPanel::PropertiesPanel(QWidget* parent, const std::string& suiPath)
    : PanelHost(parent), m_selection(NULL), m_rows(), m_nameEditor(NULL), m_sizeEditor(NULL),
      m_colorEditor(NULL), m_positionEditor(NULL), m_anchoredEditor(NULL), m_syncing(false),
      m_objectHeaderText(), m_dataExpanded(true), m_behaviorExpanded(true), m_detachedRows(),
      m_fallenPartsEditor(NULL), m_allowThirdPartySalesEditor(NULL), m_archivableEditor(NULL),
      m_filteringEnabledEditor(NULL), m_streamingEnabledEditor(NULL), m_tableKind(0) {
    const std::string fallback = makeFallbackSui();
    if (!suiPath.empty())
        loadDocument(suiPath) || loadDocumentFromString(fallback);
    else
        loadBundled("properties.sui", fallback);
    createEditors();
    rebuildRows(NULL);
}

PropertiesPanel::~PropertiesPanel() {}  // Qt children (editors) die with this widget; the selection is borrowed

void PropertiesPanel::setSelection(Runtime::Instance* inst) {
    m_selection = inst;
    rebuildRows(inst);
    update();
}

void PropertiesPanel::resizeEvent(QResizeEvent* event) {
    PanelHost::resizeEvent(event);
    layoutEditors();
}

void PropertiesPanel::mousePressEvent(QMouseEvent* event) {
    if (event && event->button() == Qt::LeftButton) {
        relayout();  // hit-test against fresh Sui rects
        const char* const headers[2] = { "sectionDataHeader", "sectionBehaviorHeader" };
        const char* const names[2] = { "Data", "Behavior" };
        for (int i = 0; i < 2; ++i) {
            SuiElement* header = findElement(headers[i]);
            if (header && header->rect.width > 0 && event->x() >= header->rect.x && event->x() < header->rect.right() &&
                event->y() >= header->rect.y && event->y() < header->rect.bottom()) {
                toggleSection(names[i]);
                event->accept();
                return;
            }
        }
    }
    QWidget::mousePressEvent(event);  // no PanelHost input bridge: section Panels are hit-tested by rect above (Explorer-style override)
}

void PropertiesPanel::setSectionExpanded(const std::string& section, bool expanded) {
    if (section == "Data") m_dataExpanded = expanded;
    else if (section == "Behavior") m_behaviorExpanded = expanded;
    else return;  // unknown section name: documented no-op
    applySectionVisibility();
    layoutEditors();
    update();
}

bool PropertiesPanel::isSectionExpanded(const std::string& section) const {
    if (section == "Data") return m_dataExpanded;
    if (section == "Behavior") return m_behaviorExpanded;
    return false;  // unknown section
}

void PropertiesPanel::toggleSection(const std::string& section) {
    if (section == "Data") setSectionExpanded(section, !m_dataExpanded);
    else if (section == "Behavior") setSectionExpanded(section, !m_behaviorExpanded);
}

void PropertiesPanel::applySectionVisibility() {
    SuiElement* body = findElement("propertiesBody");
    if (!body) return;
    const char* const* groups[2] = { kAllDataRowIds, kAllBehaviorRowIds };
    const int groupTotals[2] = { kAllDataRowTotal, kAllBehaviorRowTotal };
    const bool expanded[2] = { m_dataExpanded, m_behaviorExpanded };
    for (int g = 0; g < 2; ++g) {
        for (int r = 0; r < groupTotals[g]; ++r) {
            const bool present = expanded[g] && rowInCurrentTable(groups[g][r]);  // in class table AND section expanded
            const std::string rowId = groups[g][r];
            int presentAt = -1;
            for (int i = 0; i < static_cast<int>(body->children.size()); ++i)
                if (body->children[static_cast<std::size_t>(i)] && body->children[static_cast<std::size_t>(i)]->id == rowId) presentAt = i;
            int detachedAt = -1;
            for (int i = 0; i < static_cast<int>(m_detachedRows.size()); ++i)
                if (m_detachedRows[static_cast<std::size_t>(i)] && m_detachedRows[static_cast<std::size_t>(i)]->id == rowId) detachedAt = i;
            if (!present && presentAt >= 0) {  // hide: move the row subtree out of the body (solver stops allocating it)
                SuiElement* rowEl = body->children[static_cast<std::size_t>(presentAt)].get();
                if (rowEl) { rowEl->visible = false; rowEl->properties["visible"] = SuiValue(false); }  // static widget tree still paints detached rows unless invisible
                m_detachedRows.push_back(std::move(body->children[static_cast<std::size_t>(presentAt)]));
                body->children.erase(body->children.begin() + presentAt);
            } else if (present && detachedAt >= 0) {  // show: reinsert at its propertiesBody baseline position
                SuiElement* rowEl = m_detachedRows[static_cast<std::size_t>(detachedAt)].get();
                if (rowEl) { rowEl->visible = true; rowEl->properties["visible"] = SuiValue(true); }
                int baseline = 0;
                while (baseline < kBodyChildTotal && std::string(kBodyChildIds[baseline]) != rowId) ++baseline;
                int insertAt = 0;
                for (int b = 0; b < baseline; ++b)
                    for (std::size_t i = 0; i < body->children.size(); ++i)
                        if (body->children[i] && body->children[i]->id == kBodyChildIds[b]) ++insertAt;
                body->children.insert(body->children.begin() + insertAt, std::move(m_detachedRows[static_cast<std::size_t>(detachedAt)]));
                m_detachedRows.erase(m_detachedRows.begin() + detachedAt);
            }
        }
    }
    if (SuiElement* title = findElement("sectionDataTitle")) title->properties["text"] = SuiValue(m_dataExpanded ? "\xE2\x96\xBC Data" : "\xE2\x96\xB6 Data");
    if (SuiElement* title = findElement("sectionBehaviorTitle")) title->properties["text"] = SuiValue(m_behaviorExpanded ? "\xE2\x96\xBC Behavior" : "\xE2\x96\xB6 Behavior");
    relayout();
}

void PropertiesPanel::createEditors() {
    if (m_nameEditor) return;  // editors are created once and reused for every selection
    m_nameEditor = makeLineEditor(this, "propNameEditor");
    m_sizeEditor = makeLineEditor(this, "propSizeEditor");
    m_colorEditor = makeLineEditor(this, "propColorEditor");
    m_positionEditor = makeLineEditor(this, "propPositionEditor");
    m_anchoredEditor = makeBoolEditor(this, "propAnchoredEditor");
    m_fallenPartsEditor = makeLineEditor(this, "propFallenPartsDestroyHeightEditor");
    m_allowThirdPartySalesEditor = makeBoolEditor(this, "propAllowThirdPartySalesEditor");
    m_archivableEditor = makeBoolEditor(this, "propArchivableEditor");
    m_filteringEnabledEditor = makeBoolEditor(this, "propFilteringEnabledEditor");
    m_streamingEnabledEditor = makeBoolEditor(this, "propStreamingEnabledEditor");
    QObject::connect(m_nameEditor, SIGNAL(editingFinished()), this, SLOT(applyNameEdit()));  // QT_NO_KEYWORDS: SIGNAL/SLOT macros
    QObject::connect(m_sizeEditor, SIGNAL(editingFinished()), this, SLOT(applySizeEdit()));
    QObject::connect(m_colorEditor, SIGNAL(editingFinished()), this, SLOT(applyColorEdit()));
    QObject::connect(m_positionEditor, SIGNAL(editingFinished()), this, SLOT(applyPositionEdit()));
    QObject::connect(m_anchoredEditor, SIGNAL(toggled(bool)), this, SLOT(applyAnchoredEdit(bool)));
    QObject::connect(m_fallenPartsEditor, SIGNAL(editingFinished()), this, SLOT(applyFallenPartsDestroyHeightEdit()));
    QObject::connect(m_allowThirdPartySalesEditor, SIGNAL(toggled(bool)), this, SLOT(applyAllowThirdPartySalesEdit(bool)));
    QObject::connect(m_archivableEditor, SIGNAL(toggled(bool)), this, SLOT(applyArchivableEdit(bool)));
    QObject::connect(m_filteringEnabledEditor, SIGNAL(toggled(bool)), this, SLOT(applyFilteringEnabledEdit(bool)));
    QObject::connect(m_streamingEnabledEditor, SIGNAL(toggled(bool)), this, SLOT(applyStreamingEnabledEdit(bool)));
    layoutEditors();
}

void PropertiesPanel::syncEditors() {
    if (!m_nameEditor) return;
    m_syncing = true;
    const bool has = m_selection != NULL;
    m_nameEditor->setEnabled(has);
    m_sizeEditor->setEnabled(has);
    m_colorEditor->setEnabled(has);
    m_positionEditor->setEnabled(has);
    m_anchoredEditor->setEnabled(has);
    m_fallenPartsEditor->setEnabled(has);
    m_allowThirdPartySalesEditor->setEnabled(has);
    m_archivableEditor->setEnabled(has);
    m_filteringEnabledEditor->setEnabled(has);
    m_streamingEnabledEditor->setEnabled(has);
    if (!has) {
        m_nameEditor->setText(QString::fromLatin1(kPlaceholder));
        m_sizeEditor->setText(QString::fromLatin1(kPlaceholder));
        m_colorEditor->setText(QString::fromLatin1(kPlaceholder));
        m_positionEditor->setText(QString::fromLatin1(kPlaceholder));
        m_fallenPartsEditor->setText(QString::fromLatin1(kPlaceholder));
        m_anchoredEditor->setChecked(false);
        m_anchoredEditor->setText(QString::fromLatin1(kPlaceholder));
        m_allowThirdPartySalesEditor->setChecked(false);
        m_allowThirdPartySalesEditor->setText(QString::fromLatin1(kPlaceholder));
        m_archivableEditor->setChecked(false);
        m_archivableEditor->setText(QString::fromLatin1(kPlaceholder));
        m_filteringEnabledEditor->setChecked(false);
        m_filteringEnabledEditor->setText(QString::fromLatin1(kPlaceholder));
        m_streamingEnabledEditor->setChecked(false);
        m_streamingEnabledEditor->setText(QString::fromLatin1(kPlaceholder));
    } else {
        m_nameEditor->setText(QString::fromUtf8(m_selection->name().c_str()));
        m_sizeEditor->setText(QString::fromLatin1(formatVec3(m_selection->partSize()).c_str()));
        m_colorEditor->setText(QString::fromLatin1(formatColor(m_selection->partColor()).c_str()));
        m_positionEditor->setText(QString::fromLatin1(formatVec3(m_selection->partCFrame().position).c_str()));
        m_fallenPartsEditor->setText(QString::fromLatin1(formatNumberDouble(m_selection->getNumber("FallenPartsDestroyHeight", 0)).c_str()));
        m_anchoredEditor->setChecked(m_selection->partAnchored());
        m_anchoredEditor->setText(QString::fromLatin1(""));
        m_allowThirdPartySalesEditor->setChecked(m_selection->getBool("AllowThirdPartySales", false));
        m_allowThirdPartySalesEditor->setText(QString::fromLatin1(""));
        m_archivableEditor->setChecked(m_selection->getBool("Archivable", false));
        m_archivableEditor->setText(QString::fromLatin1(""));
        m_filteringEnabledEditor->setChecked(m_selection->getBool("FilteringEnabled", false));
        m_filteringEnabledEditor->setText(QString::fromLatin1(""));
        m_streamingEnabledEditor->setChecked(m_selection->getBool("StreamingEnabled", false));
        m_streamingEnabledEditor->setText(QString::fromLatin1(""));
    }
    m_syncing = false;
    layoutEditors();
}

bool PropertiesPanel::rowInCurrentTable(const std::string& rowId) const {
    int count = 0;
    const RowDef* rows = tableRowsFor(m_tableKind, count);
    for (int i = 0; i < count; ++i)
        if (rowId == rows[i].rowId) return true;
    return false;
}

int PropertiesPanel::fallbackTopForRow(const std::string& rowId) const {
    int y = 44;  // margin 4 + object header 20 + spacing 1 + section header 18 + spacing 1
    int count = 0;
    const RowDef* rows = tableRowsFor(m_tableKind, count);
    std::string prevSection;
    for (int i = 0; i < count; ++i) {
        if (rows[i].section != prevSection && std::string(rows[i].section) == "Behavior") y += 19;  // section header + spacing
        if (rowId == rows[i].rowId) return y;
        y += 19;  // row 18 + spacing 1 (pitch)
        prevSection = rows[i].section;
    }
    return 44;
}

void PropertiesPanel::layoutEditors() {
    struct EditorBinding { QWidget* editor; const char* valueId; const char* section; const char* rowId; };
    const EditorBinding bindings[] = {
        { m_nameEditor, "propNameValue", "Data", "rowName" },
        { m_sizeEditor, "propSizeValue", "Data", "rowSize" },
        { m_colorEditor, "propColorValue", "Data", "rowColor" },
        { m_positionEditor, "propPositionValue", "Data", "rowPosition" },
        { m_anchoredEditor, "propAnchoredValue", "Behavior", "rowAnchored" },
        { m_fallenPartsEditor, "propFallenPartsDestroyHeightValue", "Behavior", "rowFallenPartsDestroyHeight" },
        { m_allowThirdPartySalesEditor, "propAllowThirdPartySalesValue", "Behavior", "rowAllowThirdPartySales" },
        { m_archivableEditor, "propArchivableValue", "Behavior", "rowArchivable" },
        { m_filteringEnabledEditor, "propFilteringEnabledValue", "Behavior", "rowFilteringEnabled" },
        { m_streamingEnabledEditor, "propStreamingEnabledValue", "Behavior", "rowStreamingEnabled" },
    };
    relayout();  // refresh Sui rects at the current size before reading value-label rects
    for (int i = 0; i < 10; ++i) {
        const EditorBinding& binding = bindings[i];
        if (!binding.editor) continue;
        const bool expanded = std::string(binding.section) == "Data" ? m_dataExpanded : m_behaviorExpanded;
        if (!expanded || !rowInCurrentTable(binding.rowId)) { binding.editor->hide(); continue; }  // collapsed/out-of-table editors stay hidden (rows detached)
        binding.editor->show();
        QRect rect;
        SuiElement* value = findElement(binding.valueId);
        if (value && value->rect.width > 0 && value->rect.height > 0) {
            rect = QRect(value->rect.x, value->rect.y, value->rect.width, value->rect.height);
        } else {  // before first layout (zero size): fixed geometry matching properties.sui vars
            const int panelWidth = width() > 0 ? width() : 280;
            int w = panelWidth - kFallbackX - 4;
            if (w < 60) w = 60;
            rect = QRect(kFallbackX, fallbackTopForRow(binding.rowId), w, kFallbackRowHeight);
        }
        binding.editor->setGeometry(rect);
    }
}

void PropertiesPanel::applyNameEdit() {
    if (!m_selection || !m_nameEditor || m_syncing) return;
    m_selection->setName(m_nameEditor->text().toUtf8().constData());
    rebuildRows(m_selection);
    firePropertyChanged("Name");
}

void PropertiesPanel::applySizeEdit() {
    if (!m_selection || !m_sizeEditor || m_syncing) return;
    float v[3];
    if (!parseTriple(m_sizeEditor->text().toUtf8().constData(), v)) {  // parse failure: revert text, write nothing, no callback
        m_sizeEditor->setText(QString::fromLatin1(formatVec3(m_selection->partSize()).c_str()));
        return;
    }
    m_selection->setProperty("Size", Runtime::Vec3{v[0], v[1], v[2]});
    rebuildRows(m_selection);
    firePropertyChanged("Size");
}

void PropertiesPanel::applyColorEdit() {
    if (!m_selection || !m_colorEditor || m_syncing) return;
    float v[3];
    if (!parseTriple(m_colorEditor->text().toUtf8().constData(), v)) {  // parse failure: revert text, write nothing, no callback
        m_colorEditor->setText(QString::fromLatin1(formatColor(m_selection->partColor()).c_str()));
        return;
    }
    m_selection->setProperty("Color", Runtime::Color3{v[0], v[1], v[2]});
    rebuildRows(m_selection);
    firePropertyChanged("Color");
}

void PropertiesPanel::applyPositionEdit() {
    if (!m_selection || !m_positionEditor || m_syncing) return;
    float v[3];
    if (!parseTriple(m_positionEditor->text().toUtf8().constData(), v)) {  // parse failure: revert text, write nothing, no callback
        m_positionEditor->setText(QString::fromLatin1(formatVec3(m_selection->partCFrame().position).c_str()));
        return;
    }
    Runtime::CFrame cf = m_selection->partCFrame();  // preserve rotation, replace position only
    cf.position = Runtime::Vec3{v[0], v[1], v[2]};
    m_selection->setProperty("CFrame", cf);
    rebuildRows(m_selection);
    firePropertyChanged("Position");
}

void PropertiesPanel::applyBoolProperty(const std::string& key, bool checked) {
    if (!m_selection || m_syncing) return;
    m_selection->setProperty(key, checked);
    rebuildRows(m_selection);
    firePropertyChanged(key);
}

void PropertiesPanel::applyAnchoredEdit(bool checked) {
    if (!m_anchoredEditor) return;
    applyBoolProperty("Anchored", checked);
}

void PropertiesPanel::applyAnchoredEdit() {
    if (m_anchoredEditor) applyAnchoredEdit(m_anchoredEditor->isChecked());
}

void PropertiesPanel::applyFallenPartsDestroyHeightEdit() {
    if (!m_selection || !m_fallenPartsEditor || m_syncing) return;
    double value = 0;
    if (!parseDoubleValue(m_fallenPartsEditor->text().toUtf8().constData(), value)) {  // parse failure: revert text, write nothing, no callback
        m_fallenPartsEditor->setText(QString::fromLatin1(formatNumberDouble(m_selection->getNumber("FallenPartsDestroyHeight", 0)).c_str()));
        return;
    }
    m_selection->setProperty("FallenPartsDestroyHeight", value);  // old descriptor is float; the variant bag stores double
    rebuildRows(m_selection);
    firePropertyChanged("FallenPartsDestroyHeight");
}

void PropertiesPanel::applyAllowThirdPartySalesEdit(bool checked) {
    if (!m_allowThirdPartySalesEditor) return;
    applyBoolProperty("AllowThirdPartySales", checked);
}

void PropertiesPanel::applyAllowThirdPartySalesEdit() {
    if (m_allowThirdPartySalesEditor) applyAllowThirdPartySalesEdit(m_allowThirdPartySalesEditor->isChecked());
}

void PropertiesPanel::applyArchivableEdit(bool checked) {
    if (!m_archivableEditor) return;
    applyBoolProperty("Archivable", checked);
}

void PropertiesPanel::applyArchivableEdit() {
    if (m_archivableEditor) applyArchivableEdit(m_archivableEditor->isChecked());
}

void PropertiesPanel::applyFilteringEnabledEdit(bool checked) {
    if (!m_filteringEnabledEditor) return;
    applyBoolProperty("FilteringEnabled", checked);
}

void PropertiesPanel::applyFilteringEnabledEdit() {
    if (m_filteringEnabledEditor) applyFilteringEnabledEdit(m_filteringEnabledEditor->isChecked());
}

void PropertiesPanel::applyStreamingEnabledEdit(bool checked) {
    if (!m_streamingEnabledEditor) return;
    applyBoolProperty("StreamingEnabled", checked);
}

void PropertiesPanel::applyStreamingEnabledEdit() {
    if (m_streamingEnabledEditor) applyStreamingEnabledEdit(m_streamingEnabledEditor->isChecked());
}

void PropertiesPanel::firePropertyChanged(const std::string& key) {
    if (propertyChanged) propertyChanged(key);
}

void PropertiesPanel::rebuildRows(Runtime::Instance* inst) {
    m_tableKind = (inst && inst->className() == "Workspace") ? 1 : 0;  // Workspace table, else generic/Part (null selection = generic)
    int count = 0;
    const RowDef* table = tableRowsFor(m_tableKind, count);
    m_rows.clear();
    for (int i = 0; i < count; ++i)
        m_rows.push_back(std::string(table[i].key) + ": " + (inst ? rowValueText(table[i], inst) : std::string(kPlaceholder)));
    m_objectHeaderText = inst ? inst->className() + " \"" + inst->name() + "\"" : std::string(kPlaceholder);  // selected-object header under the dock title
    if (SuiElement* header = findElement("propObjectHeader")) header->properties["text"] = SuiValue(m_objectHeaderText);
    applySectionVisibility();  // filter superset rows to this class table (+ collapsed sections) before syncing values/editors
    syncRows();
    syncEditors();
}

void PropertiesPanel::syncRows() {
    int count = 0;
    const RowDef* table = tableRowsFor(m_tableKind, count);
    const int total = rowCount() < count ? rowCount() : count;
    for (int i = 0; i < total; ++i) {
        SuiElement* value = findElement(table[i].valueId);  // null while the row is detached (collapsed/out-of-table)
        if (value) value->properties["text"] = SuiValue(valuePart(m_rows[static_cast<std::size_t>(i)]));
    }
}

std::string PropertiesPanel::sectionOf(const std::string& property) const {
    int count = 0;
    const RowDef* table = tableRowsFor(m_tableKind, count);
    for (int i = 0; i < count; ++i)
        if (property == table[i].key) return table[i].section;
    return std::string();  // not in the current class table
}

std::string PropertiesPanel::sectionOf(int rowIndex) const {
    if (rowIndex < 0 || rowIndex >= rowCount()) return std::string();
    const std::string row = rowAt(rowIndex);
    const std::size_t colon = row.find(':');
    return sectionOf(colon == std::string::npos ? row : row.substr(0, colon));
}

std::string PropertiesPanel::rowAt(int index) const {
    if (index < 0 || index >= rowCount()) return std::string();
    return m_rows[static_cast<std::size_t>(index)];
}

} // namespace Studio
} // namespace RobloxPlatform
