// ================================
// 	ROBLOX ENGINE REWRITE
//
//	OutputPanel.cpp - capped timestamp/severity log lines into the output ListBox "items" property (read live by the runtime).
//
//	TODOS: scroll offset when the runtime ListBox gains one; word-wrap OFF v1 (painted rows clip).
// ================================
#include "panels/OutputPanel.h"

#include "RobloxPlatform/ui/Sui.h"

#include <QString>

#include <chrono>
#include <cstdio>
#include <ctime>

namespace RobloxPlatform {
namespace Studio {

using namespace UI;

namespace {
// Minimal stand-in with the same ids when content/sui/output.sui is unstaged.
const char kFallbackSui[] =
    "{\"version\":1,\"name\":\"OutputPanel\",\"vars\":{"
    "\"bodyFont\":{\"family\":\"Segoe UI\",\"pixelSize\":12,\"weight\":400,\"italic\":false,\"bold\":false}},"
    "\"root\":{\"type\":\"Panel\",\"id\":\"outputPanel\",\"properties\":{"
    "\"background\":\"#F0F0F0\",\"boxLayout\":{\"orientation\":\"vertical\",\"spacing\":0,\"margins\":[0,0,0,0]}},"
    "\"children\":["
    "{\"type\":\"ListBox\",\"id\":\"outputList\",\"properties\":{\"font\":\"$bodyFont\",\"items\":[],\"value\":-1,"
    "\"layoutItem\":{\"weight\":1,\"align\":\"stretch\"}}}]}}";

// Local-time stamp in the exact HH:MM:SS.mmm display shape.
std::string timestampNow() {
    const std::chrono::system_clock::time_point now = std::chrono::system_clock::now();
    const std::time_t timeValue = std::chrono::system_clock::to_time_t(now);
    std::tm localTime = {};
#ifdef _WIN32
    localtime_s(&localTime, &timeValue);
#else
    localtime_r(&timeValue, &localTime);
#endif
    const long long millis = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
    const int ms = static_cast<int>(millis % 1000);
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%02d:%02d:%02d.%03d", localTime.tm_hour, localTime.tm_min, localTime.tm_sec, ms);
    return std::string(buffer);
}

// Display text for one entry: stamp, then severity marker for Warning/Error, then the raw line.
std::string makeDisplay(const std::string& line, OutputPanel::Severity severity) {
    std::string display = timestampNow();
    display += ' ';
    if (severity == OutputPanel::Severity::Warning) display += "[Warning] ";
    else if (severity == OutputPanel::Severity::Error) display += "[Error] ";
    display += line;
    return display;
}

// Row colors are the exact old-tree level palette: info #0000FF, warning #FF8000, error #FF0000.
SuiColor severityColor(OutputPanel::Severity severity) {
    if (severity == OutputPanel::Severity::Error) return SuiColor(255, 0, 0);
    if (severity == OutputPanel::Severity::Warning) return SuiColor(255, 128, 0);
    return SuiColor(0, 0, 255);
}

// Text options mirroring the runtime ListBox paint (align/wordWrap/elide from element props).
SuiTextOptions textOptionsOfList(const SuiElement* element) {
    SuiTextOptions options;
    options.align = SuiTextAlign::Left;
    options.wordWrap = element ? element->boolProperty("wordWrap", false) : false;
    options.elide = element ? element->boolProperty("elide", false) : false;
    std::string align = element ? element->stringProperty("textAlign") : std::string();
    if (align.empty() && element && element->findProperty("align") && element->findProperty("align")->isString()) align = element->findProperty("align")->asString();
    if (align == "left") options.align = SuiTextAlign::Left;
    else if (align == "center" || align == "hcenter") options.align = SuiTextAlign::HCenter;
    else if (align == "right") options.align = SuiTextAlign::Right;
    else if (align == "justify") options.align = SuiTextAlign::Justify;
    return options;
}
}  // namespace

OutputPanel::OutputPanel(QWidget* parent, const std::string& suiPath)
    : PanelHost(parent), m_maxLines(kMaxLines) {
    if (!suiPath.empty())
        loadDocument(suiPath) || loadDocumentFromString(kFallbackSui);
    else
        loadBundled("output.sui", kFallbackSui);
    syncItems(lines());
}

OutputPanel::~OutputPanel() {}

void OutputPanel::appendLine(const std::string& line, Severity severity) {
    m_lines.push_back(Entry(line, makeDisplay(line, severity), severity));
    trimToCap();
    syncItems(lines());
    update();
}

void OutputPanel::appendQStringLine(const QString& line, Severity severity) {
    appendLine(std::string(line.toUtf8().constData()), severity);
}

void OutputPanel::clear() {
    m_lines.clear();
    syncItems(lines());
    update();
}

void OutputPanel::setMaxLines(int maxLines) {
    m_maxLines = maxLines < 0 ? 0 : maxLines;
    trimToCap();
    syncItems(lines());
    update();
}

void OutputPanel::trimToCap() {
    while (static_cast<int>(m_lines.size()) > m_maxLines) m_lines.pop_front();
}

std::vector<std::string> OutputPanel::lines() const {
    std::vector<std::string> out;
    out.reserve(m_lines.size());
    for (std::size_t i = 0; i < m_lines.size(); ++i) out.push_back(m_lines[i].display);
    return out;
}

std::string OutputPanel::rawText(int index) const {
    if (index < 0 || index >= static_cast<int>(m_lines.size())) return std::string();
    return m_lines[static_cast<std::size_t>(index)].raw;
}

std::string OutputPanel::displayText(int index) const {
    if (index < 0 || index >= static_cast<int>(m_lines.size())) return std::string();
    return m_lines[static_cast<std::size_t>(index)].display;
}

OutputPanel::Severity OutputPanel::severityAt(int index) const {
    if (index < 0 || index >= static_cast<int>(m_lines.size())) return Severity::Info;
    return m_lines[static_cast<std::size_t>(index)].severity;
}

std::string OutputPanel::copyText() const {
    std::string out;
    for (std::size_t i = 0; i < m_lines.size(); ++i) {
        if (i > 0) out += '\n';
        out += m_lines[i].display;
    }
    return out;
}

void OutputPanel::syncItems(const std::vector<std::string>& visibleLines) {
    SuiElement* list = findElement("outputList");
    if (!list) return;
    SuiValue items = SuiValue::makeArray();
    for (std::size_t i = 0; i < visibleLines.size(); ++i) items.arrayPush(SuiValue(visibleLines[i]));
    list->properties["items"] = items;
    list->properties["value"] = SuiValue(-1);  // no selection highlight in a log
}

void OutputPanel::paintContents(SuiPainter& painter) {
    SuiElement* list = findElement("outputList");
    if (!list || list->rect.isEmpty() || m_lines.empty()) {
        PanelHost::paintContents(painter);
        return;
    }
    const SuiFont font = list->fontProperty(SuiFont());
    const int pixelSize = font.pixelSize;
    const int rowHeight = pixelSize > 0 ? pixelSize + 6 : 18;  // runtime ListBox formula
    const int visible = rowHeight > 0 ? list->rect.height / rowHeight : 0;
    if (visible <= 0) {
        PanelHost::paintContents(painter);
        return;
    }
    const std::size_t begin = m_lines.size() > static_cast<std::size_t>(visible)
        ? m_lines.size() - static_cast<std::size_t>(visible) : 0;
    // ListBox paint uses one element foreground for every row, so rows are drawn here in severity colors while it paints only the box chrome.
    syncItems(std::vector<std::string>());
    PanelHost::paintContents(painter);
    const SuiTextOptions options = textOptionsOfList(list);
    painter.pushClip(list->rect);
    for (std::size_t i = begin; i < m_lines.size(); ++i) {
        const int rowY = list->rect.y + static_cast<int>(i - begin) * rowHeight;
        if (rowY >= list->rect.bottom()) break;
        const SuiRect textRect(list->rect.x + 4, rowY, list->rect.width - 8, rowHeight);
        painter.drawText(textRect, font, severityColor(m_lines[i].severity), m_lines[i].display, options);
    }
    painter.popClip();
    syncItems(lines());
}

} // namespace Studio
} // namespace RobloxPlatform
