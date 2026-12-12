// ================================
// 	ROBLOX ENGINE REWRITE
//
//	ToolboxPanel.h - offline Toolbox panel over content/sui/toolbox.sui (search TextBox at top, results ListBox, footer Label; dock title is the header); v1 shows caller-supplied results only.
//
//	TODOS: online catalogue/search backend when networking lands; Qt input bridge in PanelHost (see .cpp hook note).
// ================================
#pragma once

#include "panels/PanelHost.h"

#include <string>
#include <vector>

namespace RobloxPlatform {
namespace Studio {

class ToolboxPanel : public PanelHost {
public:
    static const char* const kUnsupportedText;  // exact footer text while the result model is empty

    // Empty suiPath resolves the bundled content/sui/toolbox.sui, else fallback.
    explicit ToolboxPanel(QWidget* parent = 0, const std::string& suiPath = std::string());
    virtual ~ToolboxPanel();

    // Replace the offline result model; empty model -> footer shows kUnsupportedText.
    void setResults(const std::vector<std::string>& results);
    void clearResults() { setResults(std::vector<std::string>()); }
    const std::vector<std::string>& results() const { return m_results; }
    // Model rows passing the current search text (case-insensitive substring).
    std::vector<std::string> filteredResults() const;
    int rowCount() const { return static_cast<int>(filteredResults().size()); }

    // Set search text (also writes the searchBox "text" property); refilters + resyncs the ListBox.
    void setSearchText(const std::string& text);
    std::string searchText() const { return m_searchText; }

    // Selected row within filteredResults(); -1 when none (selectedText() is then empty).
    int selectedIndex() const;
    void setSelectedIndex(int index);
    std::string selectedText() const;

private:
    void hookSearchSignal();
    void resetSelectionToFirst();
    void syncList();
    std::string footerText(int visibleCount) const;

    std::vector<std::string> m_results;
    std::string m_searchText;
    int m_selectedIndex;  // index into filteredResults(), synced into the ListBox "value" property
};

} // namespace Studio
} // namespace RobloxPlatform
