// ================================
// 	ROBLOX ENGINE REWRITE
//
//	PanelHost.cpp - SuiDocument + factory tree host; layout via SuiLayoutSolver, paint via SuiPainterQt, Qt input bridged to SuiEvents below.
//
//	TODOS: properties/ribbon hosts as separate files.
// ================================
#include "panels/PanelHost.h"

#include "ui/suiqt/SuiPainterQt.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QWheelEvent>

namespace RobloxPlatform {
namespace Studio {

using namespace UI;

PanelHost::PanelHost(QWidget* parent)
    : QWidget(parent), m_loaded(false), m_loadedFromFile(false), m_hoverWidget(NULL) {
    setAutoFillBackground(false);
    setFocusPolicy(Qt::StrongFocus);  // clicks focus the host so key events reach the bridge
    setMouseTracking(true);  // hover-enter/leave needs MouseMove delivery without a pressed button
}

namespace {
// Deepest focused widget wins (a focused child beats a focused ancestor).
SuiWidget* findFocusedWidget(SuiWidget* widget) {
    if (!widget) return NULL;
    for (int i = widget->childCount() - 1; i >= 0; --i) {
        if (SuiWidget* found = findFocusedWidget(widget->childAt(i))) return found;
    }
    return (widget->element() && widget->element()->focused) ? widget : NULL;
}

// Topmost (reverse paint order) widget under point, root itself when only the panel is hit.
SuiWidget* findWidgetAtPoint(SuiWidget* widget, const SuiPoint& point) {
    if (!widget || !widget->hitTest(point)) return NULL;
    for (int i = widget->childCount() - 1; i >= 0; --i) {
        if (SuiWidget* found = findWidgetAtPoint(widget->childAt(i), point)) return found;
    }
    return widget;
}

SuiEvent pointerSuiEvent(SuiEventType type, int x, int y, int button) {
    SuiEvent event(type);
    event.point = SuiPoint(x, y);
    event.payload = SuiValue(button);  // Qt::MouseButton int (Left=1, Right=2, Middle=4); runtime hit logic uses point+type
    return event;
}

// SuiTextBoxWidget "keyPress" payload spellings (SuiWidgets.cpp onEvent): only these named keys plus single chars act.
const char* namedKeySuiName(int key) {
    switch (key) {
    case Qt::Key_Backspace: return "Backspace";
    case Qt::Key_Delete: return "Delete";
    case Qt::Key_Left: return "Left";
    case Qt::Key_Right: return "Right";
    case Qt::Key_Home: return "Home";
    case Qt::Key_End: return "End";
    case Qt::Key_Return:
    case Qt::Key_Enter: return "Enter";
    case Qt::Key_Tab:
    case Qt::Key_Backtab: return "Tab";
    case Qt::Key_Escape: return "Escape";
    default: return NULL;
    }
}

// Printable QKeyEvent text (no control chars) rides the runtime "textInput" insert path instead of keyPress.
bool isInsertableText(const QString& text) {
    if (text.isEmpty()) return false;
    for (int i = 0; i < text.size(); ++i) {
        const ushort code = text.at(i).unicode();
        if (code < 0x20 || code == 0x7f) return false;
    }
    return true;
}
}  // namespace

PanelHost::~PanelHost() {
    clearTree();
}

void PanelHost::clearTree() {
    m_hoverWidget = NULL;  // tree widgets die with m_tree below; never deref across a rebuild
    m_tree.reset();
    m_loaded = false;
    m_loadedFromFile = false;
}

bool PanelHost::rebuildTree() {
    m_tree.reset();
    if (!m_document.rootElement()) return false;
    m_tree = SuiWidgetFactory::buildTree(m_document, SUI_BACKEND_QT);
    return m_tree != NULL;
}

bool PanelHost::loadDocument(const std::string& path) {
    clearTree();
    m_document.clear();
    if (path.empty() || !m_document.loadFromFile(path) || !m_document.isValid()) return false;
    m_loaded = rebuildTree();
    m_loadedFromFile = m_loaded;
    if (m_loaded) relayout();
    update();
    return m_loaded;
}

bool PanelHost::loadDocumentFromString(const std::string& text) {
    clearTree();
    m_document.clear();
    if (text.empty() || !m_document.loadFromString(text) || !m_document.isValid()) return false;
    m_loaded = rebuildTree();
    m_loadedFromFile = false;
    if (m_loaded) relayout();
    update();
    return m_loaded;
}

bool PanelHost::loadBundled(const std::string& fileName, const std::string& fallbackText) {
    const std::string path = resolveSuiPath(fileName);
    if (!path.empty() && loadDocument(path)) return true;
    return loadDocumentFromString(fallbackText);
}

SuiElement* PanelHost::findElement(const std::string& id) {
    return m_document.findElementById(id);
}

const SuiElement* PanelHost::findElement(const std::string& id) const {
    return m_document.findElementById(id);
}

std::string PanelHost::resolveSuiPath(const std::string& fileName) {
    const QByteArray envDir = qgetenv("RBX_SUI_DIR");
    const QStringList candidates = QStringList()
        << (envDir.isEmpty() ? QString() : QString::fromUtf8(envDir.constData()) + "/" + QString::fromUtf8(fileName.c_str()))
        << QCoreApplication::applicationDirPath() + "/content/sui/" + QString::fromUtf8(fileName.c_str())
        << QCoreApplication::applicationDirPath() + "/../../../content/sui/" + QString::fromUtf8(fileName.c_str())
        << QCoreApplication::applicationDirPath() + "/../../../RobloxStudio/content/sui/" + QString::fromUtf8(fileName.c_str())
        << QString("content/sui/") + QString::fromUtf8(fileName.c_str())
        << QString("RobloxStudio/content/sui/") + QString::fromUtf8(fileName.c_str());
    for (int i = 0; i < candidates.size(); ++i) {
        if (!candidates.at(i).isEmpty() && QFileInfo(candidates.at(i)).isFile())
            return candidates.at(i).toUtf8().constData();
    }
    return std::string();
}

void PanelHost::relayout() {
    if (!m_document.rootElement() || width() <= 0 || height() <= 0) return;
    SuiPainterQt metrics(static_cast<QPainter*>(NULL));  // QFontMetrics-backed
    SuiLayoutSolver solver;
    solver.compute(*m_document.rootElement(), SuiRect(0, 0, width(), height()),
                   m_document.vars(), &metrics);
}

void PanelHost::paintContents(SuiPainter& painter) {
    if (m_tree) m_tree->paint(painter, m_tree->paintState());
}

void PanelHost::paintInto(QPainter& painter) {
    SuiPainterQt suiPainter(&painter);
    if (!m_tree || !m_document.rootElement()) {
        suiPainter.fillRect(SuiRect(0, 0, width(), height()), SuiColor::white());
        return;
    }
    // Host owns root sizing; the active painter supplies exact text metrics.
    if (width() > 0 && height() > 0) {
        SuiLayoutSolver solver;
        solver.compute(*m_document.rootElement(), SuiRect(0, 0, width(), height()),
                       m_document.vars(), &suiPainter);
    }
    paintContents(suiPainter);
}

bool PanelHost::paintToImage(QImage& image) {
    const int w = width() > 0 ? width() : 1;
    const int h = height() > 0 ? height() : 1;
    image = QImage(w, h, QImage::Format_ARGB32);
    image.fill(qRgba(255, 255, 255, 255));
    QPainter painter(&image);
    paintInto(painter);
    painter.end();
    return !image.isNull();
}

void PanelHost::paintEvent(QPaintEvent* event) {
    (void)event;
    QPainter painter(this);
    paintInto(painter);
}

void PanelHost::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    relayout();
}

bool PanelHost::deliverSuiEvent(const SuiEvent& event) {
    if (!m_tree) return false;
    const bool consumed = m_tree->handleEvent(event);
    if (consumed) update();
    return consumed;
}

// Press delivers Pressed then (Left only) Click - the runtime's press-action contract (ExplorerPanel precedent); Right/Middle never activate.
void PanelHost::mousePressEvent(QMouseEvent* event) {
    if (!event || !m_tree) {
        QWidget::mousePressEvent(event);
        return;
    }
    setFocus();
    relayout();  // hit-test against fresh Sui rects (PropertiesPanel precedent)
    bool handled = deliverSuiEvent(pointerSuiEvent(SuiEventType::Pressed, event->x(), event->y(), static_cast<int>(event->button())));
    if (event->button() == Qt::LeftButton)
        handled = deliverSuiEvent(pointerSuiEvent(SuiEventType::Click, event->x(), event->y(), static_cast<int>(event->button()))) || handled;
    if (handled)
        event->accept();
    else
        QWidget::mousePressEvent(event);
}

void PanelHost::mouseReleaseEvent(QMouseEvent* event) {
    if (!event || !m_tree) {
        QWidget::mouseReleaseEvent(event);
        return;
    }
    relayout();
    if (deliverSuiEvent(pointerSuiEvent(SuiEventType::Released, event->x(), event->y(), static_cast<int>(event->button()))))
        event->accept();
    else
        QWidget::mouseReleaseEvent(event);
}

void PanelHost::mouseDoubleClickEvent(QMouseEvent* event) {
    if (!event || !m_tree || event->button() != Qt::LeftButton) {
        QWidget::mouseDoubleClickEvent(event);
        return;
    }
    setFocus();
    relayout();
    if (deliverSuiEvent(pointerSuiEvent(SuiEventType::DoubleClick, event->x(), event->y(), static_cast<int>(event->button()))))
        event->accept();
    else
        QWidget::mouseDoubleClickEvent(event);
}

// Hover is edge-triggered: HoverLeave routes to the state-holding child, HoverEnter hit-routes on change only (no per-move handler spam).
void PanelHost::mouseMoveEvent(QMouseEvent* event) {
    if (!event || !m_tree) {
        QWidget::mouseMoveEvent(event);
        return;
    }
    relayout();
    SuiWidget* hit = findWidgetAtPoint(m_tree.get(), SuiPoint(event->x(), event->y()));
    bool handled = false;
    if (hit != m_hoverWidget) {
        if (m_hoverWidget) handled = deliverSuiEvent(SuiEvent(SuiEventType::HoverLeave)) || handled;
        m_hoverWidget = hit;
        if (hit) handled = deliverSuiEvent(pointerSuiEvent(SuiEventType::HoverEnter, event->x(), event->y(), 0)) || handled;
    }
    if (handled)
        event->accept();
    else
        QWidget::mouseMoveEvent(event);
}

// Keys go to the focused widget directly (Custom events are not hit-routed from the root); no focused widget = root delivery.
void PanelHost::keyPressEvent(QKeyEvent* event) {
    if (!event || !m_tree) {
        QWidget::keyPressEvent(event);
        return;
    }
    SuiWidget* target = findFocusedWidget(m_tree.get());
    if (!target) target = m_tree.get();
    SuiEvent suiEvent(SuiEventType::Custom);
    if (const char* name = namedKeySuiName(event->key())) {
        suiEvent.signalName = "keyPress";
        suiEvent.payload = SuiValue(name);
    } else if (isInsertableText(event->text())) {
        suiEvent.signalName = "textInput";
        suiEvent.payload = SuiValue(std::string(event->text().toUtf8().constData()));
    } else {
        QWidget::keyPressEvent(event);
        return;
    }
    if (target->handleEvent(suiEvent)) {
        event->accept();
        update();
    } else {
        QWidget::keyPressEvent(event);
    }
}

// No runtime widget consumes keyRelease today (TextBox onEvent ignores it); delivered for handler parity, unconsumed falls through to QWidget.
void PanelHost::keyReleaseEvent(QKeyEvent* event) {
    if (!event || !m_tree) {
        QWidget::keyReleaseEvent(event);
        return;
    }
    SuiWidget* target = findFocusedWidget(m_tree.get());
    if (!target) target = m_tree.get();
    SuiEvent suiEvent(SuiEventType::Custom);
    suiEvent.signalName = "keyRelease";
    if (const char* name = namedKeySuiName(event->key()))
        suiEvent.payload = SuiValue(name);
    else if (isInsertableText(event->text()))
        suiEvent.payload = SuiValue(std::string(event->text().toUtf8().constData()));
    else
        suiEvent.payload = SuiValue(event->key());
    if (target->handleEvent(suiEvent)) {
        event->accept();
        update();
    } else {
        QWidget::keyReleaseEvent(event);
    }
}

// Wheel rides Custom "wheel" with raw Qt delta payload at the hit widget (Custom is not hit-routed); no runtime widget consumes it yet.
void PanelHost::wheelEvent(QWheelEvent* event) {
    if (!event || !m_tree) {
        QWidget::wheelEvent(event);
        return;
    }
    relayout();
    SuiEvent suiEvent(SuiEventType::Custom);
    suiEvent.signalName = "wheel";
    suiEvent.payload = SuiValue(event->delta());
    suiEvent.point = SuiPoint(event->x(), event->y());
    SuiWidget* hit = findWidgetAtPoint(m_tree.get(), suiEvent.point);
    SuiWidget* target = hit ? hit : m_tree.get();
    if (target->handleEvent(suiEvent)) {
        event->accept();
        update();
    } else {
        QWidget::wheelEvent(event);
    }
}

} // namespace Studio
} // namespace RobloxPlatform
