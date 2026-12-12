// ================================
// 	ROBLOX ENGINE REWRITE
//
//	ScriptEditorPanel.h - script editor page: QPlainTextEdit (Consolas) + line-number gutter + Luau highlighting + find/replace bar + static completion popup over a Script instance Source prop.
//
//	TODOS: reflection-driven completion (static tables v1); per-instance pages owned by StudioApp tab map.
// ================================
#pragma once

#include <QtGui/QWidget>

#include <functional>
#include <string>

class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QSyntaxHighlighter;

namespace RobloxPlatform {
namespace Runtime {
class Instance; // forward-declared: full type only in ScriptEditorPanel.cpp
} // namespace Runtime
namespace Studio {

class ScriptEditorPanel : public QWidget {
public:
    explicit ScriptEditorPanel(QWidget* parent = 0);
    virtual ~ScriptEditorPanel();

    void setScript(Runtime::Instance* inst); // loads Source prop into the editor; absent/wrong-type Source = read-only + log line
    bool save(); // writes Source back via setProperty + fires onEdited; false when no script or no Source was loaded
    Runtime::Instance* script() const { return m_script; } // borrowed, never owned/deleted by this panel
    QPlainTextEdit* textEdit() const { return m_edit; }
    QLineEdit* findEdit() const { return m_findEdit; }
    QLineEdit* replaceEdit() const { return m_replaceEdit; }
    int highlightSpanCount(); // total highlighter formats across blocks (forces layout; 0 = highlighter inactive)
    bool findNext(bool backward); // find in editor, wraps once at the ends; moves cursor+selection
    int replaceAll(); // replaces every find-text occurrence, returns count
    void showFindBar(bool focusReplace); // Ctrl+F (find) / Ctrl+H (replace): bar shown + field focused+selected
    void hideFindBar(); // Esc in bar/editor: bar hidden, editor refocused
    bool findBarVisible() const;
    void refreshCompletions(); // recompute static-table candidates for the cursor word/dot prefix; popup shown when any match
    void hideCompletions();
    int completionCount() const; // candidates currently listed (0 when popup hidden/empty)

    std::function<void(Runtime::Instance*)> onEdited; // fired on successful save() (Ctrl+S in the editor or public save())
    std::function<void(const std::string&)> logLine; // optional sink; unset = stderr [studio] line

protected:
    bool eventFilter(QObject* watched, QEvent* event); // Ctrl+S/F/H + completion keys + find-bar buttons/keys + popup mouse

private:
    void logMessage(const std::string& message) const;
    bool replaceCurrent(); // replace the current find hit (if selected) then select the next hit
    void acceptCompletion(); // insert the popup's current candidate at the cursor

    Runtime::Instance* m_script;
    bool m_hasSource;
    QPlainTextEdit* m_edit;
    QWidget* m_gutter;
    QWidget* m_findBar;
    QLineEdit* m_findEdit;
    QLineEdit* m_replaceEdit;
    QPushButton* m_findNextButton;
    QPushButton* m_findPrevButton;
    QPushButton* m_replaceButton;
    QPushButton* m_replaceAllButton;
    QListWidget* m_popup;
    QSyntaxHighlighter* m_highlighter;
    int m_completionPrefixLen;
    bool m_popupShown; // own shown flag (isVisible() is false under a never-shown top-level in hidden runs)
};

} // namespace Studio
} // namespace RobloxPlatform
