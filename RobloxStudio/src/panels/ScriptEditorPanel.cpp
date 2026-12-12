// ================================
// 	ROBLOX ENGINE REWRITE
//
//	ScriptEditorPanel.cpp - Luau Source <-> QPlainTextEdit (Consolas 10pt white), 36px gutter, regex-free scanner highlighter, Ctrl+F/H find-replace, static-table dot completion, Ctrl+S save.
//
//	TODOS: reflection-driven completion; multi-line string escapes edge cases (scanner v1).
// ================================
#include "panels/ScriptEditorPanel.h"

#include "RobloxPlatform/runtime/DataModel.h"

#include <QtCore/QEvent>
#include <QtGui/QColor>
#include <QtGui/QFont>
#include <QtGui/QHBoxLayout>
#include <QtGui/QKeyEvent>
#include <QtGui/QLabel>
#include <QtGui/QLineEdit>
#include <QtGui/QListWidget>
#include <QtGui/QPainter>
#include <QtGui/QPlainTextEdit>
#include <QtGui/QPushButton>
#include <QtGui/QScrollBar>
#include <QtGui/QSyntaxHighlighter>
#include <QtGui/QTextBlock>
#include <QtGui/QTextCharFormat>
#include <QtGui/QTextDocument>
#include <QtGui/QVBoxLayout>

#include <cstdio>
#include <variant>

namespace RobloxPlatform {
namespace Studio {

namespace {

// Editor subclass exposing Qt4-protected block-geometry queries publicly for the gutter (separate widget).
class ScriptTextEdit : public QPlainTextEdit {
public:
    explicit ScriptTextEdit(QWidget* parent = 0) : QPlainTextEdit(parent) {}
    using QPlainTextEdit::blockBoundingRect;
    using QPlainTextEdit::contentOffset;
    using QPlainTextEdit::firstVisibleBlock;
};

// Line-number gutter: fixed width, numbers painted from the editor's first visible block each paint.
class LineNumberGutter : public QWidget {
public:
    explicit LineNumberGutter(ScriptTextEdit* edit, QWidget* parent = 0) : QWidget(parent), m_edit(edit) {
        setFixedWidth(36); // fixed gutter width v1 (two-digit-plus numbers at 8pt)
    }

protected:
    void paintEvent(QPaintEvent* paintEvent) {
        QWidget::paintEvent(paintEvent);
        QPainter painter(this);
        painter.fillRect(rect(), QColor(0xEC, 0xEC, 0xEC)); // light-grey gutter (2016 editor chrome)
        painter.setFont(QFont("Consolas", 8));
        painter.setPen(QColor(0x66, 0x66, 0x66));
        QTextBlock block = m_edit->firstVisibleBlock();
        while (block.isValid()) {
            const QRectF blockRect = m_edit->blockBoundingRect(block).translated(m_edit->contentOffset());
            if (blockRect.top() > height()) {
                break;
            }
            if (block.isVisible() && blockRect.bottom() >= 0.0) {
                painter.drawText(QRectF(0.0, blockRect.top(), width() - 4.0, blockRect.height()), Qt::AlignRight | Qt::AlignVCenter, QString::number(block.blockNumber() + 1));
            }
            block = block.next();
        }
    }

private:
    ScriptTextEdit* m_edit;
};

// Luau scanner highlighter (manual scan): keywords dark-blue bold, strings maroon, comments grey italic, numbers teal-green, builtins purple (documented defaults, no editor ref capture; jude.md #87).
class LuauHighlighter : public QSyntaxHighlighter {
public:
    explicit LuauHighlighter(QTextDocument* document) : QSyntaxHighlighter(document), m_spanCount(0) {
        m_keywordFormat.setForeground(QColor(0x00, 0x00, 0xCC));
        m_keywordFormat.setFontWeight(QFont::Bold);
        m_stringFormat.setForeground(QColor(0xA3, 0x15, 0x15));
        m_commentFormat.setForeground(QColor(0x6A, 0x73, 0x7D));
        m_commentFormat.setFontItalic(true);
        m_numberFormat.setForeground(QColor(0x09, 0x77, 0x5A));
        m_builtinFormat.setForeground(QColor(0x7B, 0x2C, 0xBF));
    }
    void resetSpanCount() { m_spanCount = 0; } // span accounting for highlightSpanCount() (Qt4 QTextLayout has no public formats())
    int spanCount() const { return m_spanCount; }

protected:
    void highlightBlock(const QString& text) {
        const int stateLongComment = 1;
        const int stateLongString = 2;
        int state = previousBlockState();
        int i = 0;
        const int n = text.length();
        if (state == stateLongComment || state == stateLongString) { // resumed long comment/string from the previous block
            const QTextCharFormat& fmt = state == stateLongComment ? m_commentFormat : m_stringFormat;
            const int end = text.indexOf("]]", i);
            if (end < 0) {
                ++m_spanCount; setFormat(0, n, fmt);
                setCurrentBlockState(state);
                return;
            }
            ++m_spanCount; setFormat(0, end + 2, fmt);
            i = end + 2;
            state = 0;
        }
        while (i < n) {
            if (text.mid(i, 2) == "--") { // line comment, or --[[ block comment (Luau supports it)
                if (text.mid(i, 4) == "--[[") {
                    const int end = text.indexOf("]]", i + 4);
                    if (end < 0) {
                        ++m_spanCount; setFormat(i, n - i, m_commentFormat);
                        setCurrentBlockState(stateLongComment);
                        return;
                    }
                    ++m_spanCount; setFormat(i, end + 2 - i, m_commentFormat);
                    i = end + 2;
                    continue;
                }
                ++m_spanCount; setFormat(i, n - i, m_commentFormat);
                return;
            }
            const QChar c = text[i];
            if (c == '"' || c == '\'') { // quoted string with backslash escapes, to end of line at worst
                const QChar quote = c;
                int j = i + 1;
                while (j < n) {
                    if (text[j] == '\\') {
                        j += 2;
                        continue;
                    }
                    if (text[j] == quote) {
                        ++j;
                        break;
                    }
                    ++j;
                }
                ++m_spanCount; setFormat(i, j - i, m_stringFormat);
                i = j;
                continue;
            }
            if (c == '[' && i + 1 < n && text[i + 1] == '[') { // long-bracket string [[...]]
                const int end = text.indexOf("]]", i + 2);
                if (end < 0) {
                    ++m_spanCount; setFormat(i, n - i, m_stringFormat);
                    setCurrentBlockState(stateLongString);
                    return;
                }
                ++m_spanCount; setFormat(i, end + 2 - i, m_stringFormat);
                i = end + 2;
                continue;
            }
            if (c.isDigit()) { // number run (digits, dots, exponent/hex letters)
                int j = i;
                while (j < n && (text[j].isLetterOrNumber() || text[j] == '.' || text[j] == '_')) {
                    ++j;
                }
                ++m_spanCount; setFormat(i, j - i, m_numberFormat);
                i = j;
                continue;
            }
            if (c.isLetter() || c == '_') { // word: keyword / builtin / plain
                int j = i;
                while (j < n && (text[j].isLetterOrNumber() || text[j] == '_')) {
                    ++j;
                }
                const QString word = text.mid(i, j - i);
                if (isKeyword(word)) {
                    ++m_spanCount; setFormat(i, j - i, m_keywordFormat);
                } else if (isBuiltin(word)) {
                    ++m_spanCount; setFormat(i, j - i, m_builtinFormat);
                }
                i = j;
                continue;
            }
            ++i;
        }
    }

private:
    bool isKeyword(const QString& word) const {
        static const char* const kKeywords[] = {"local", "function", "end", "if", "then", "else", "elseif", "for", "while", "do", "return", "break", "continue", "repeat", "until", "in", "and", "or", "not", "nil", "true", "false"};
        for (std::size_t k = 0; k < sizeof(kKeywords) / sizeof(kKeywords[0]); ++k) {
            if (word == kKeywords[k]) {
                return true;
            }
        }
        return false;
    }
    bool isBuiltin(const QString& word) const {
        static const char* const kBuiltins[] = {"game", "script", "workspace", "Instance", "Vector3", "CFrame", "Color3", "vector", "math", "string", "table", "print", "warn", "pairs", "ipairs", "tostring", "tonumber", "spawn", "wait", "delay", "tick", "task"};
        for (std::size_t k = 0; k < sizeof(kBuiltins) / sizeof(kBuiltins[0]); ++k) {
            if (word == kBuiltins[k]) {
                return true;
            }
        }
        return false;
    }

    QTextCharFormat m_keywordFormat;
    QTextCharFormat m_stringFormat;
    QTextCharFormat m_commentFormat;
    QTextCharFormat m_numberFormat;
    QTextCharFormat m_builtinFormat;
    int m_spanCount;
};

// Static completion tables v1 (no reflection-driven intellisense): dot-trigger members per word, space-separated.
struct CompletionTable {
    const char* trigger;
    const char* members;
};
const CompletionTable kCompletionTables[] = {
    {"game", "Workspace Players Lighting ReplicatedFirst ReplicatedStorage ServerScriptService ServerStorage StarterGui StarterPack StarterPlayer Soundscape HttpService GetService PlaceId JobId"},
    {"Instance", "new"},
    {"Vector3", "new x y z"},
    {"CFrame", "new lookAt position"},
    {"Color3", "new fromRGB R G B"},
    {"vector", "create"},
    {"workspace", "Gravity CurrentCamera Terrain"},
    {"script", "Parent Name Source Disabled"},
    {"math", "floor abs max min sqrt random"},
    {"string", "format upper lower len sub"},
    {"table", "insert remove concat"},
};
const char* const kGlobalCompletions = "print warn pairs ipairs tostring tonumber vector math string table spawn wait delay tick task Instance Vector3 CFrame Color3 game script workspace";

bool hasPrefix(const QString& word, const QString& prefix) {
    return prefix.isEmpty() || word.startsWith(prefix);
}

} // namespace

ScriptEditorPanel::ScriptEditorPanel(QWidget* parent)
    : QWidget(parent), m_script(NULL), m_hasSource(false), m_edit(NULL), m_gutter(NULL), m_findBar(NULL), m_findEdit(NULL), m_replaceEdit(NULL),
      m_findNextButton(NULL), m_findPrevButton(NULL), m_replaceButton(NULL), m_replaceAllButton(NULL), m_popup(NULL), m_highlighter(NULL), m_completionPrefixLen(0), m_popupShown(false) {
    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    QWidget* editorRow = new QWidget(this);
    QHBoxLayout* rowLayout = new QHBoxLayout(editorRow);
    rowLayout->setContentsMargins(0, 0, 0, 0);
    rowLayout->setSpacing(0);
    m_edit = new ScriptTextEdit(editorRow);
    m_edit->setFont(QFont("Consolas", 10)); // monospace editor font (2016 default-look substitute)
    m_edit->setStyleSheet(QString("QPlainTextEdit { background: white; }")); // plain white editor body
    m_edit->setReadOnly(true); // until a script with a Source prop is loaded
    m_gutter = new LineNumberGutter(static_cast<ScriptTextEdit*>(m_edit), editorRow); // gutter needs the subclass geometry accessors
    rowLayout->addWidget(m_gutter);
    rowLayout->addWidget(m_edit, 1);
    layout->addWidget(editorRow, 1);
    m_highlighter = new LuauHighlighter(m_edit->document()); // parented to the document (applies to this editor only)

    m_findBar = new QWidget(this); // find/replace bar under the editor, hidden until Ctrl+F/H
    QHBoxLayout* barLayout = new QHBoxLayout(m_findBar);
    barLayout->setContentsMargins(4, 2, 4, 2);
    barLayout->setSpacing(4);
    barLayout->addWidget(new QLabel("Find:", m_findBar));
    m_findEdit = new QLineEdit(m_findBar);
    barLayout->addWidget(m_findEdit, 1);
    barLayout->addWidget(new QLabel("Replace:", m_findBar));
    m_replaceEdit = new QLineEdit(m_findBar);
    barLayout->addWidget(m_replaceEdit, 1);
    m_findNextButton = new QPushButton("Next", m_findBar);
    m_findPrevButton = new QPushButton("Prev", m_findBar);
    m_replaceButton = new QPushButton("Replace", m_findBar);
    m_replaceAllButton = new QPushButton("All", m_findBar);
    barLayout->addWidget(m_findNextButton);
    barLayout->addWidget(m_findPrevButton);
    barLayout->addWidget(m_replaceButton);
    barLayout->addWidget(m_replaceAllButton);
    m_findBar->hide();
    layout->addWidget(m_findBar);

    m_popup = new QListWidget(this); // static-table completion popup, child overlay at the cursor
    m_popup->setStyleSheet(QString("QListWidget { background: white; border: 1px solid #ABABAB; }"));
    m_popup->hide();

    m_edit->installEventFilter(this);
    m_findEdit->installEventFilter(this);
    m_replaceEdit->installEventFilter(this);
    m_findNextButton->installEventFilter(this);
    m_findPrevButton->installEventFilter(this);
    m_replaceButton->installEventFilter(this);
    m_replaceAllButton->installEventFilter(this);
    m_popup->viewport()->installEventFilter(this);
    connect(m_edit, SIGNAL(blockCountChanged(int)), m_gutter, SLOT(update())); // gutter numbers follow edits/scrolls
    connect(m_edit, SIGNAL(cursorPositionChanged()), m_gutter, SLOT(update()));
    connect(m_edit->verticalScrollBar(), SIGNAL(valueChanged(int)), m_gutter, SLOT(update()));
}

ScriptEditorPanel::~ScriptEditorPanel() {}

void ScriptEditorPanel::logMessage(const std::string& message) const {
    if (logLine) {
        logLine(message);
    } else {
        std::fprintf(stderr, "[studio] %s\n", message.c_str()); // fallback sink when StudioApp did not bind logLine
    }
}

bool ScriptEditorPanel::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_edit && event->type() == QEvent::KeyPress) {
        QKeyEvent* key = static_cast<QKeyEvent*>(event);
        if (m_popupShown) { // completion popup keys first (Esc dismisses, arrows navigate, Enter/Tab accepts)
            if (key->key() == Qt::Key_Escape) {
                hideCompletions();
                return true;
            }
            if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter || key->key() == Qt::Key_Tab) {
                acceptCompletion();
                return true;
            }
            if (key->key() == Qt::Key_Up && m_popup->currentRow() > 0) {
                m_popup->setCurrentRow(m_popup->currentRow() - 1);
                return true;
            }
            if (key->key() == Qt::Key_Down && m_popup->currentRow() + 1 < m_popup->count()) {
                m_popup->setCurrentRow(m_popup->currentRow() + 1);
                return true;
            }
        }
        if ((key->modifiers() & Qt::ControlModifier) && key->key() == Qt::Key_S) {
            save(); // Ctrl+S writes Source back (consumed either way)
            return true;
        }
        if ((key->modifiers() & Qt::ControlModifier) && key->key() == Qt::Key_F) {
            showFindBar(false);
            return true;
        }
        if ((key->modifiers() & Qt::ControlModifier) && key->key() == Qt::Key_H) {
            showFindBar(true);
            return true;
        }
        if (key->key() == Qt::Key_Escape && m_findBar->isVisible()) {
            hideFindBar();
            return true;
        }
    }
    if (watched == m_edit && event->type() == QEvent::KeyRelease) {
        refreshCompletions(); // word chars and '.' (re)evaluate the static candidate list
    }
    if (watched == m_edit && event->type() == QEvent::MouseButtonPress) {
        hideCompletions(); // clicking away dismisses the popup (cursor move alone would keep stale candidates)
    }
    if ((watched == m_findEdit || watched == m_replaceEdit) && event->type() == QEvent::KeyPress) {
        QKeyEvent* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Escape) {
            hideFindBar();
            return true;
        }
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
            if (watched == m_findEdit) {
                findNext(false);
            } else {
                replaceCurrent();
            }
            return true;
        }
    }
    if (event->type() == QEvent::MouseButtonRelease || (event->type() == QEvent::KeyPress && watched != m_edit)) {
        if (watched == m_findNextButton) {
            findNext(false);
            return true;
        }
        if (watched == m_findPrevButton) {
            findNext(true);
            return true;
        }
        if (watched == m_replaceButton) {
            replaceCurrent();
            return true;
        }
        if (watched == m_replaceAllButton) {
            replaceAll();
            return true;
        }
        if (watched == m_popup->viewport() && event->type() == QEvent::MouseButtonRelease) {
            acceptCompletion();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void ScriptEditorPanel::setScript(Runtime::Instance* inst) {
    m_script = inst;
    m_hasSource = false;
    hideCompletions();
    m_edit->setReadOnly(true);
    m_edit->setPlainText(QString());
    if (inst != nullptr) {
        const Runtime::Value* value = inst->getProperty("Source");
        if (value != nullptr && std::holds_alternative<std::string>(*value)) {
            m_hasSource = true;
            m_edit->setPlainText(QString::fromUtf8(std::get<std::string>(*value).c_str()));
            m_edit->setReadOnly(false);
            return;
        }
        const std::string label = inst->name().empty() ? inst->className() : inst->name();
        logMessage("script Source absent (read-only): " + label);
    }
}

bool ScriptEditorPanel::save() {
    if (m_script == nullptr || !m_hasSource) {
        logMessage("script save skipped: no Source loaded");
        return false;
    }
    m_script->setProperty("Source", m_edit->toPlainText().toStdString());
    if (onEdited) {
        onEdited(m_script);
    }
    return true;
}

int ScriptEditorPanel::highlightSpanCount() {
    LuauHighlighter* highlighter = static_cast<LuauHighlighter*>(m_highlighter);
    highlighter->resetSpanCount();
    highlighter->rehighlight(); // recount setFormat calls (Qt4 QTextLayout exposes no public formats())
    return highlighter->spanCount();
}

bool ScriptEditorPanel::findNext(bool backward) {
    const QString needle = m_findEdit->text();
    if (needle.isEmpty()) {
        return false;
    }
    const QTextDocument::FindFlags flags = backward ? QTextDocument::FindBackward : QTextDocument::FindFlags(0);
    if (m_edit->find(needle, flags)) {
        return true;
    }
    QTextCursor reset = m_edit->textCursor(); // wrap once to the document ends, then search again
    reset.movePosition(backward ? QTextCursor::End : QTextCursor::Start);
    m_edit->setTextCursor(reset);
    return m_edit->find(needle, flags);
}

bool ScriptEditorPanel::replaceCurrent() {
    const QString needle = m_findEdit->text();
    if (needle.isEmpty()) {
        return false;
    }
    const QTextCursor current = m_edit->textCursor();
    if (!current.hasSelection() || current.selectedText() != needle || !findNext(false)) {
        if (!current.hasSelection() || current.selectedText() != needle) {
            if (!findNext(false)) {
                return false;
            }
        }
    }
    QTextCursor hit = m_edit->textCursor();
    if (!hit.hasSelection() || hit.selectedText() != needle) {
        return false;
    }
    hit.insertText(m_replaceEdit->text());
    findNext(false); // select the next occurrence after replacing (result ignored)
    return true;
}

int ScriptEditorPanel::replaceAll() {
    const QString needle = m_findEdit->text();
    if (needle.isEmpty()) {
        return 0;
    }
    const QString replacement = m_replaceEdit->text();
    int replaced = 0;
    QTextCursor cursor(m_edit->document());
    while (true) {
        const QTextCursor hit = m_edit->document()->find(needle, cursor);
        if (hit.isNull()) {
            break;
        }
        QTextCursor editCursor = hit;
        editCursor.insertText(replacement);
        ++replaced;
        cursor = editCursor;
        if (replaced > 100000) {
            break; // pathological guard (needle inside replacement would loop forever otherwise via re-find)
        }
    }
    return replaced;
}

void ScriptEditorPanel::showFindBar(bool focusReplace) {
    m_findBar->show();
    QLineEdit* field = focusReplace ? m_replaceEdit : m_findEdit;
    field->setFocus();
    field->selectAll();
}

void ScriptEditorPanel::hideFindBar() {
    m_findBar->hide();
    m_edit->setFocus();
}

bool ScriptEditorPanel::findBarVisible() const {
    return m_findBar != NULL && m_findBar->isVisible();
}

void ScriptEditorPanel::refreshCompletions() {
    const QTextCursor cursor = m_edit->textCursor();
    const QString before = cursor.block().text().left(cursor.positionInBlock());
    int start = before.length();
    while (start > 0 && (before[start - 1].isLetterOrNumber() || before[start - 1] == '_')) {
        --start;
    }
    const QString prefix = before.mid(start);
    QString trigger;
    if (start > 0 && before[start - 1] == '.') { // dot-trigger: word immediately before the dot picks the table
        int wordStart = start - 1;
        while (wordStart > 0 && (before[wordStart - 1].isLetterOrNumber() || before[wordStart - 1] == '_')) {
            --wordStart;
        }
        trigger = before.mid(wordStart, start - 1 - wordStart);
    }
    QStringList candidates;
    if (!trigger.isEmpty()) {
        for (std::size_t t = 0; t < sizeof(kCompletionTables) / sizeof(kCompletionTables[0]); ++t) {
            if (trigger == kCompletionTables[t].trigger) {
                const QStringList members = QString(kCompletionTables[t].members).split(' ', QString::SkipEmptyParts);
                for (int m = 0; m < members.size(); ++m) {
                    if (hasPrefix(members[m], prefix)) {
                        candidates.append(members[m]);
                    }
                }
                break;
            }
        }
    } else if (!prefix.isEmpty()) {
        const QStringList globals = QString(kGlobalCompletions).split(' ', QString::SkipEmptyParts);
        for (int m = 0; m < globals.size(); ++m) {
            if (hasPrefix(globals[m], prefix)) {
                candidates.append(globals[m]);
            }
        }
    }
    m_popup->clear();
    if (candidates.isEmpty()) {
        hideCompletions();
        return;
    }
    m_popup->addItems(candidates);
    m_popup->setCurrentRow(0);
    m_completionPrefixLen = prefix.length();
    const QRect cursorRect = m_edit->cursorRect();
    m_popup->setFixedSize(220, qMin(160, candidates.size() * 22 + 6));
    m_popup->move(m_edit->mapTo(this, cursorRect.bottomLeft()) + QPoint(0, 2));
    m_popup->show();
    m_popupShown = true; // own flag: isVisible() stays false under the hidden top-level in selftest
    m_popup->raise();
}

void ScriptEditorPanel::hideCompletions() {
    if (m_popup != NULL) {
        m_popup->hide();
    }
    m_popupShown = false;
    m_completionPrefixLen = 0;
}

int ScriptEditorPanel::completionCount() const {
    return m_popupShown && m_popup != NULL ? m_popup->count() : 0;
}

void ScriptEditorPanel::acceptCompletion() {
    const int row = m_popup->currentRow();
    if (row < 0 || row >= m_popup->count()) {
        hideCompletions();
        return;
    }
    const QString chosen = m_popup->item(row)->text();
    QTextCursor cursor = m_edit->textCursor();
    cursor.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, m_completionPrefixLen); // select the typed prefix after the dot/word start
    cursor.insertText(chosen);
    m_edit->setTextCursor(cursor);
    hideCompletions();
}

} // namespace Studio
} // namespace RobloxPlatform
