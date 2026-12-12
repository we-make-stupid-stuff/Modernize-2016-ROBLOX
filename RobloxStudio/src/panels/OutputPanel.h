// ================================
// 	ROBLOX ENGINE REWRITE
//
//	OutputPanel.h - log panel over content/sui/output.sui (ListBox outputList, timestamp+severity display lines, cap 200 default).
//
//	TODOS: scroll offset when the runtime ListBox gains one; word-wrap OFF v1 (rows clip, ListBox-style).
// ================================
#pragma once

#include "panels/PanelHost.h"

#include <deque>
#include <string>
#include <vector>

class QString;

namespace RobloxPlatform {
namespace Studio {

class OutputPanel : public PanelHost {
public:
    enum class Severity { Info, Warning, Error };

    static const int kMaxLines = 200;

    // Empty suiPath resolves the bundled content/sui/output.sui, else fallback.
    explicit OutputPanel(QWidget* parent = 0, const std::string& suiPath = std::string());
    virtual ~OutputPanel();

    // Append one line; display = HH:MM:SS.mmm + ([Warning]/[Error] marker) + raw, raw kept verbatim.
    void appendLine(const std::string& line, Severity severity = Severity::Info);
    // QString form; distinct name keeps char* unambiguous, severity mirrors appendLine.
    void appendQStringLine(const QString& line, Severity severity = Severity::Info);
    void clear();

    // Storage cap setter (default kMaxLines=200); negative clamps to 0, trims oldest immediately.
    void setMaxLines(int maxLines);
    int maxLines() const { return m_maxLines; }
    int lineCount() const { return static_cast<int>(m_lines.size()); }

    // Display lines (timestamp+marker+raw), oldest first; paint shows the newest tail window.
    std::vector<std::string> lines() const;
    // Raw line exactly as passed to appendLine; empty string when index is out of range.
    std::string rawText(int index) const;
    // Display line for one index (see lines()); empty string when index is out of range.
    std::string displayText(int index) const;
    // Stored severity for one index; Info when index is out of range.
    Severity severityAt(int index) const;
    // Clipboard-ready text: display lines joined by '\n' (no trailing newline); "" when empty.
    std::string copyText() const;

protected:
    virtual void paintContents(UI::SuiPainter& painter);

private:
    struct Entry {
        std::string raw;
        std::string display;
        Severity severity;
        Entry() : severity(Severity::Info) {}
        Entry(const std::string& rawTextValue, const std::string& displayValue, Severity severityValue)
            : raw(rawTextValue), display(displayValue), severity(severityValue) {}
    };

    void syncItems(const std::vector<std::string>& visibleLines);
    void trimToCap();

    int m_maxLines;
    std::deque<Entry> m_lines;
};

} // namespace Studio
} // namespace RobloxPlatform
