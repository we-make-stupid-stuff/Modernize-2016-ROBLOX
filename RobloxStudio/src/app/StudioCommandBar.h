// ================================
// 	ROBLOX ENGINE REWRITE
//
//	StudioCommandBar.h - Studio command bar: one QLineEdit, Enter submits a Luau string, Up/Down browse history, Esc clears.
//
//	TODOS: Jude glue in StudioApp (later claim) docks this bar and connects the handler to a PlaySession LuauVM runString seam; no Luau runs in this widget.
// ================================
#pragma once

#include <QtGui/QWidget>

#include <functional>
#include <string>
#include <vector>

class QLineEdit;
class QString;

// Bottom-dock command bar; the submit handler is the only way submitted text leaves the widget.
class StudioCommandBar : public QWidget {
    Q_OBJECT
public:
    typedef std::function<void(const std::string&)> SubmitHandler;

    explicit StudioCommandBar(QWidget* parent = 0);
    virtual ~StudioCommandBar();

    // Install the submit receiver (empty = submissions only enter history); takes the Luau source verbatim, untrimmed.
    void setSubmitHandler(SubmitHandler handler);
    SubmitHandler submitHandler() const { return submitHandler_; }

    // Current edit text as UTF-8 bytes (the same bytes the handler receives).
    std::string text() const;

    // Programmatic set; also drops any in-progress history navigation (draft discarded).
    void setText(const std::string& text);
    void setText(const QString& text);

    // Placeholder shown while the edit is empty; default "Run a command".
    void setPlaceholder(const std::string& text);
    void setPlaceholder(const QString& text);
    std::string placeholder() const;

    // Submitted entries, oldest first; history navigation never adds entries.
    int historyCount() const { return static_cast<int>(history_.size()); }
    std::vector<std::string> history() const { return history_; }

    // Forget all submitted entries and reset navigation (Esc/clear() only clear the edit, never this).
    void clearHistory();

    // The owned edit (focus proxy target; delivered keys are filtered here for Enter/Esc/Up/Down).
    QLineEdit* lineEdit() const { return lineEdit_; }

public Q_SLOTS:
    // Enter path: non-empty text is appended to history, the edit is cleared, then the handler runs with the submitted copy.
    void submit();

    // Clear the edit text and reset navigation (Esc lands here); history itself is kept.
    void clear();

    // Up: first press stashes the draft and recalls the newest entry; further presses walk older, stopping at the oldest.
    void historyPrevious();

    // Down: walk newer; past the newest restores the stashed draft and leaves navigation.
    void historyNext();

protected:
    bool eventFilter(QObject* watched, QEvent* event);
    void keyPressEvent(QKeyEvent* event);

private:
    bool handleCommandKey(int key); // true = consumed (Enter/Esc/Up/Down); shared by filter, keyPressEvent, and the Return path
    void resetNavigation(); // historyIndex_ = -1 (not navigating) and the stashed draft is dropped

    QLineEdit* lineEdit_; // Qt-owned child of this widget
    SubmitHandler submitHandler_;
    std::vector<std::string> history_;
    int historyIndex_; // -1 = not navigating; otherwise the history_ entry currently shown
    std::string draft_; // edit text stashed by the first Up; restored by Down past the newest entry
};
