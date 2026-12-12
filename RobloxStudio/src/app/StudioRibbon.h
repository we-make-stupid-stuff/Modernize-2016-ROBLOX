// ================================
// 	ROBLOX ENGINE REWRITE
//
//	StudioRibbon.h - Studio ribbon bar: 7 tabs, tool groups, play/stop signals.
//
//	TODOS: dock-toggle wiring for the View group (log-only until StudioApp links toggled(bool)); Rex RibbonIcons artwork names.
// ================================
#pragma once

#include <QtGui/QWidget>

#include <functional>
#include <map>
#include <string>
#include <vector>

class QAction;
class QButtonGroup;
class QFrame;
class QHBoxLayout;
class QPushButton;
class QRadioButton;
class QToolButton;

class StudioRibbon : public QWidget {
    Q_OBJECT
public:
    explicit StudioRibbon(QWidget* parent = 0);
    virtual ~StudioRibbon();

    void setLogger(const std::function<void(const std::string&)>& logger); // receives "ribbon <name>"; unset falls back to studioLog ([studio] prefix)
    int tabCount() const { return static_cast<int>(tabNames_.size()) + 1; } // 7 tab-strip controls: FILE menu button + 6 tabs (HOME MODEL TERRAIN TEST VIEW PLUGINS), HOME active at construct
    std::string activeTab() const;
    void setActiveTab(const std::string& tabName); // case-insensitive; unknown name incl. "FILE" is a safe no-op (FILE is a menu button, never a tab page); swaps visible groups (HOME=6, MODEL=5, TERRAIN=1, TEST=4, VIEW=4, PLUGINS=1)
    QToolButton* fileMenuButton() const { return fileButton_; } // FILE SystemButton-style dropdown (New/Open/Save/Save As -> "ribbon file-<name>"); clicking it never switches tabs
    void setSimulationPlaying(bool playing); // TEST Pause/Stop enable seam for StudioApp (PlaySession::onPlayRequested/onStopRequested exist); buttons stay disabled until called with true
    int groupCount() const { return static_cast<int>(groupByName_.size()); } // 21 groups: HOME 6 + MODEL 5 + TERRAIN 1 + TEST 4 + VIEW 4 + PLUGINS 1; keys are unique internal names (e.g. ModelTools vs Tools)
    int visibleGroupCount() const;
    bool groupVisible(const std::string& groupName) const; // false for unknown or currently hidden group
    bool toolToggleChecked(const std::string& toolName) const; // checkable state (Collisions/Join, View docks); false for unknown/plain tools
    QToolButton* toolButton(const std::string& toolName) const; // owns-by-ribbon pointer or null; objectName is "tool_<toolName>"
    QPushButton* tabButton(const std::string& tabName) const; // owns-by-ribbon pointer or null; case-insensitive tab name

Q_SIGNALS:
    void playRequested(); // Play tool only; never logs "ribbon Play"
    void stopRequested(); // Stop tool only; never logs "ribbon Stop"

public Q_SLOTS:
    void onToolButtonClicked(); // sender QAbstractButton objectName tool_<name>/radio_<name>/check_<name>/qat_<name> -> logger "ribbon <name>" (qat_ -> "ribbon qat-<name>")
    void onTabButtonClicked(); // sender QPushButton objectName "tab_<NAME>" -> setActiveTab
    void onToolboxMenuTriggered(QAction* action); // menu item -> logger "ribbon Toolbox/<item>"
    void onLockMenuTriggered(QAction* action); // menu item -> logger "ribbon Lock/<item>"
    void onPlayerCountChanged(int index); // TEST player combo -> logger "ribbon PlayerCount/<itemNoSpaces>"
    void onFileMenuTriggered(QAction* action); // FILE menu item -> logger "ribbon file-<suffix>" (action data: new/open/save/saveas)

private:
    QWidget* createGroup(const std::string& key, const std::string& caption, QWidget** buttonsRowOut); // VBox: buttons row + stretch + bottom caption label; registers groupOrder_ under unique key
    QToolButton* addToolButton(QWidget* buttonsRow, const char* displayText, const char* logName, const char* iconName, bool checkable, bool logClicks); // BIG button: 32px icon + text under; logClicks=false for Play/Stop signal buttons; toolByName_ first-registration wins for duplicate names across tabs
    QToolButton* addSmallButton(QWidget* container, const char* displayText, const char* logName, const char* iconName, bool checkable, bool checked); // SMALL button (2016 grammar): 16px icon + text right, maxHeight 22, stacked in a VBox column beside big buttons; checkable smalls show a checkbox glyph instead of an icon
    QToolButton* addTextToggle(QWidget* row, const char* displayText, const char* logName, bool checkable, bool checked); // small flat text button (checkbox-glyph style when checkable), 16px row height; buttonClass=small
    QRadioButton* addStudRadio(QWidget* row, QButtonGroup* group, const char* displayText, const char* logName, bool checked); // exclusive QButtonGroup radio logging "ribbon <logName>"
    void appendGroup(QWidget* group); // adds a VLine separator (except before the first group) then the group at stretch 0 so groups pack adjacently (trailing stretch only)
    void applyActiveTab(); // tab underline styles + group/separator visibility for activeTabIndex_
    void refreshSeparators(); // separator i visible iff groups i and i+1 are both visible
    void logTool(const std::string& message) const; // logger_ when set, else studioLog

    QHBoxLayout* contentLayout_ = nullptr;
    std::vector<std::string> tabNames_; // FILE HOME MODEL TERRAIN TEST VIEW PLUGINS
    std::map<std::string, QPushButton*> tabByName_;
    std::map<std::string, QWidget*> groupByName_;
    std::vector<std::string> groupOrder_; // creation order = content-row order
    std::vector<QFrame*> separators_; // separators_[i] sits between groupOrder_[i] and groupOrder_[i+1]
    std::map<std::string, QToolButton*> toolByName_;
    QButtonGroup* modelStudGroup_ = nullptr; // MODEL stud radios 1 Stud / 1/5th Stud / Off (exclusive, Qt-owned child)
    QButtonGroup* viewStudGroup_ = nullptr; // VIEW stud radios 2/4/16 (exclusive, Qt-owned child)
    QToolButton* fileButton_ = nullptr; // FILE menu button at tab-strip left (Qt-owned child)
    QToolButton* simPauseButton_ = nullptr; // TEST Simulation Pause (disabled until setSimulationPlaying(true))
    QToolButton* simStopButton_ = nullptr; // TEST Simulation Stop (disabled until setSimulationPlaying(true); signal already wired)
    std::function<void(const std::string&)> logger_;
    int activeTabIndex_ = 0; // HOME (tabNames_ holds the 6 switchable tabs only; FILE is a menu button, not in the roster)
};
