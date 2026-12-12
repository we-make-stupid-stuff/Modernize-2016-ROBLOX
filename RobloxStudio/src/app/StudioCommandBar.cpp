// ================================
// 	ROBLOX ENGINE REWRITE
//
//	StudioCommandBar.cpp - Studio command bar: QLineEdit + submit handler seam + Up/Down history (no Luau here).
//
//	TODOS: StudioApp dock + PlaySession runString glue land in a later claim (Jude).
// ================================
#include "app/StudioCommandBar.h"

#include <QtCore/QEvent>
#include <QtCore/QString>
#include <QtGui/QHBoxLayout>
#include <QtGui/QKeyEvent>
#include <QtGui/QLineEdit>

namespace {

std::string qstringToUtf8(const QString& text) { return std::string(text.toUtf8().constData()); }

void showRecall(QLineEdit* edit, const std::string& entry) {
    edit->setText(QString::fromUtf8(entry.c_str()));
    edit->setCursorPosition(static_cast<int>(entry.size())); // recall leaves the cursor at the end, typing appends
}

} // namespace

StudioCommandBar::StudioCommandBar(QWidget* parent) : QWidget(parent), lineEdit_(0), historyIndex_(-1) {
    lineEdit_ = new QLineEdit(this);
    lineEdit_->setPlaceholderText(QString::fromUtf8("Run a command"));
    QHBoxLayout* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(lineEdit_);
    lineEdit_->installEventFilter(this); // Enter/Esc/Up/Down are claimed before QLineEdit sees them
    setFocusProxy(lineEdit_); // bar-level setFocus() lands in the edit, where the keys arrive
    connect(lineEdit_, SIGNAL(returnPressed()), this, SLOT(submit())); // fallback if a Return ever bypasses the filter
}

StudioCommandBar::~StudioCommandBar() {
}

void StudioCommandBar::setSubmitHandler(SubmitHandler handler) {
    submitHandler_ = handler;
}

std::string StudioCommandBar::text() const {
    return qstringToUtf8(lineEdit_->text());
}

void StudioCommandBar::setText(const std::string& text) {
    lineEdit_->setText(QString::fromUtf8(text.c_str()));
    resetNavigation();
}

void StudioCommandBar::setText(const QString& text) {
    lineEdit_->setText(text);
    resetNavigation();
}

void StudioCommandBar::setPlaceholder(const std::string& text) {
    lineEdit_->setPlaceholderText(QString::fromUtf8(text.c_str()));
}

void StudioCommandBar::setPlaceholder(const QString& text) {
    lineEdit_->setPlaceholderText(text);
}

std::string StudioCommandBar::placeholder() const {
    return qstringToUtf8(lineEdit_->placeholderText());
}

void StudioCommandBar::clearHistory() {
    history_.clear();
    resetNavigation();
}

void StudioCommandBar::submit() {
    const std::string submitted = text();
    if (submitted.empty()) {
        return; // Enter on an empty edit is a no-op: no callback, no history entry
    }
    history_.push_back(submitted);
    resetNavigation();
    lineEdit_->clear(); // cleared before the callback so the handler observes the post-submit bar
    if (submitHandler_) {
        submitHandler_(submitted);
    }
}

void StudioCommandBar::clear() {
    lineEdit_->clear();
    resetNavigation();
}

void StudioCommandBar::historyPrevious() {
    if (history_.empty()) {
        return;
    }
    if (historyIndex_ < 0) {
        draft_ = text();
        historyIndex_ = static_cast<int>(history_.size()) - 1;
    } else if (historyIndex_ > 0) {
        --historyIndex_;
    } else {
        return; // already at the oldest entry; keep the shown text untouched
    }
    showRecall(lineEdit_, history_[historyIndex_]);
}

void StudioCommandBar::historyNext() {
    if (historyIndex_ < 0) {
        return;
    }
    if (historyIndex_ + 1 < static_cast<int>(history_.size())) {
        ++historyIndex_;
        showRecall(lineEdit_, history_[historyIndex_]);
        return;
    }
    const std::string restored = draft_;
    resetNavigation();
    showRecall(lineEdit_, restored);
}

bool StudioCommandBar::handleCommandKey(int key) {
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        submit(); // the filter consumes Return, so the returnPressed connect above cannot double-submit
        return true;
    }
    if (key == Qt::Key_Escape) {
        clear();
        return true;
    }
    if (key == Qt::Key_Up) {
        historyPrevious();
        return true;
    }
    if (key == Qt::Key_Down) {
        historyNext();
        return true;
    }
    return false;
}

bool StudioCommandBar::eventFilter(QObject* watched, QEvent* event) {
    if (watched == lineEdit_ && event->type() == QEvent::KeyPress) {
        QKeyEvent* keyEvent = static_cast<QKeyEvent*>(event);
        if (handleCommandKey(keyEvent->key())) {
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void StudioCommandBar::keyPressEvent(QKeyEvent* event) {
    if (handleCommandKey(event->key())) {
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void StudioCommandBar::resetNavigation() {
    historyIndex_ = -1;
    draft_.clear();
}
