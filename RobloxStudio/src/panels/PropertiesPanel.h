// ================================
// 	ROBLOX ENGINE REWRITE
//
//	PropertiesPanel.h - hybrid panel: object header + per-class Data/Behavior rows over Sui labels; native editors write typed values back to the Instance.
//
//	TODOS: CFrame rotation row; scroll when rows overflow the panel.
// ================================
#pragma once

#include "panels/PanelHost.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

class QCheckBox;
class QLineEdit;
class QMouseEvent;
class QResizeEvent;

namespace RobloxPlatform {
namespace Runtime {
class Instance;  // forward-declared: full type only in PropertiesPanel.cpp
} // namespace Runtime
namespace Studio {

class PropertiesPanel : public PanelHost {
    Q_OBJECT
public:
    // Empty suiPath resolves the bundled content/sui/properties.sui, else fallback.
    explicit PropertiesPanel(QWidget* parent = 0, const std::string& suiPath = std::string());
    virtual ~PropertiesPanel();

    // Fired after a successful writeback with the row key ("Name"/"Size"/"Color"/"Position"/"Anchored"); empty = no callback.
    std::function<void(const std::string&)> propertyChanged;

    // Sync editors + the inst class's rows from inst (null shows the generic table disabled, "(no selection)").
    void setSelection(Runtime::Instance* inst);
    std::string objectHeaderText() const { return m_objectHeaderText; }  // <ClassName> "<Name>", or "(no selection)"
    // Sections are "Data" (ClassName/Name/Parent/Size/Color/Position) and "Behavior" (Anchored); unknown names are no-ops.
    void setSectionExpanded(const std::string& section, bool expanded);
    bool isSectionExpanded(const std::string& section) const;
    void toggleSection(const std::string& section);
    void clearSelection() { setSelection(NULL); }
    Runtime::Instance* selection() const { return m_selection; }  // borrowed, never owned/deleted by this panel
    int rowCount() const { return static_cast<int>(m_rows.size()); }
    std::string rowAt(int index) const;  // "Key: value" line, empty when out of range
    std::vector<std::string> rows() const { return m_rows; }

    // Borrowed child editors, created once in the constructor and owned by this panel.
    QLineEdit* nameEditor() const { return m_nameEditor; }
    QLineEdit* sizeEditor() const { return m_sizeEditor; }
    QLineEdit* colorEditor() const { return m_colorEditor; }
    QLineEdit* positionEditor() const { return m_positionEditor; }
    QCheckBox* anchoredEditor() const { return m_anchoredEditor; }
    QLineEdit* fallenPartsDestroyHeightEditor() const { return m_fallenPartsEditor; }  // Workspace Behavior number editor
    QCheckBox* allowThirdPartySalesEditor() const { return m_allowThirdPartySalesEditor; }  // Workspace Behavior bool editors
    QCheckBox* archivableEditor() const { return m_archivableEditor; }
    QCheckBox* filteringEnabledEditor() const { return m_filteringEnabledEditor; }
    QCheckBox* streamingEnabledEditor() const { return m_streamingEnabledEditor; }

    // Section ("Data"/"Behavior") of a property in the current class table, "" when absent; int form takes a rowAt() index.
    std::string sectionOf(const std::string& property) const;
    std::string sectionOf(int rowIndex) const;

    // Place editors over their Sui value-label rects (fixed fallback geometry before first layout).
    void layoutEditors();

public Q_SLOTS:
    // Write one editor back to the selection; parse failures revert the text and write nothing.
    void applyNameEdit();
    void applySizeEdit();
    void applyColorEdit();
    void applyPositionEdit();
    void applyAnchoredEdit(bool checked);
    void applyAnchoredEdit();  // reads anchoredEditor()->isChecked()
    void applyFallenPartsDestroyHeightEdit();
    void applyAllowThirdPartySalesEdit(bool checked);
    void applyAllowThirdPartySalesEdit();
    void applyArchivableEdit(bool checked);
    void applyArchivableEdit();
    void applyFilteringEnabledEdit(bool checked);
    void applyFilteringEnabledEdit();
    void applyStreamingEnabledEdit(bool checked);
    void applyStreamingEnabledEdit();

protected:
    virtual void resizeEvent(QResizeEvent* event);  // PanelHost relayout, then layoutEditors()
    virtual void mousePressEvent(QMouseEvent* event);  // section-header hit toggles that section, else base handling

private:
    void rebuildRows(Runtime::Instance* inst);
    void syncRows();
    void applySectionVisibility();  // detach/reinsert rows absent from the class table or in collapsed sections + retitle headers
    void applyBoolProperty(const std::string& key, bool checked);  // typed bool writeback + resync + callback
    bool rowInCurrentTable(const std::string& rowId) const;  // per-class table membership by Sui row id
    int fallbackTopForRow(const std::string& rowId) const;  // pre-layout editor Y walking the current table layout
    void createEditors();  // once, in the constructor; connects editingFinished/toggled to the apply slots
    void syncEditors();  // push selection values into editors (inert while m_syncing)
    void firePropertyChanged(const std::string& key);

    Runtime::Instance* m_selection;  // non-owning; caller must setSelection(NULL) before deleting the instance
    std::vector<std::string> m_rows;  // rebuilt from scratch on every setSelection call
    QLineEdit* m_nameEditor;  // owned by this panel (Qt child), never deleted manually
    QLineEdit* m_sizeEditor;
    QLineEdit* m_colorEditor;
    QLineEdit* m_positionEditor;
    QCheckBox* m_anchoredEditor;
    bool m_syncing;  // true during syncEditors so editor signals cannot write back
    std::string m_objectHeaderText;  // last header line pushed to propObjectHeader
    bool m_dataExpanded;  // Data section state (rows detached into m_detachedRows while false)
    bool m_behaviorExpanded;  // Behavior section state
    std::vector<std::unique_ptr<UI::SuiElement> > m_detachedRows;  // rows removed from propertiesBody (collapsed section or not in class table)
    QLineEdit* m_fallenPartsEditor;  // Workspace only; created once, hidden under other tables
    QCheckBox* m_allowThirdPartySalesEditor;
    QCheckBox* m_archivableEditor;
    QCheckBox* m_filteringEnabledEditor;
    QCheckBox* m_streamingEnabledEditor;
    int m_tableKind;  // 0 = generic/Part table, 1 = Workspace table (see PropertiesPanel.cpp)
};

} // namespace Studio
} // namespace RobloxPlatform
