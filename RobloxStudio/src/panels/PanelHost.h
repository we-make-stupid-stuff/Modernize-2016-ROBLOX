// ================================
// 	ROBLOX ENGINE REWRITE
//
//	PanelHost.h - generic QWidget host for one Sui .sui panel (Studio panels: namespace RobloxPlatform::Studio; Sui types live in RobloxPlatform::UI).
//
//	TODOS: properties/ribbon hosts as separate files; scroll offsets when runtime gains them.
// ================================
#pragma once

#include "RobloxPlatform/ui/Sui.h"

#include <QWidget>

#include <memory>
#include <string>

class QImage;
class QKeyEvent;
class QMouseEvent;
class QPainter;
class QWheelEvent;

namespace RobloxPlatform {
namespace Studio {

class PanelHost : public QWidget {
public:
    explicit PanelHost(QWidget* parent = 0);
    virtual ~PanelHost();

    PanelHost(const PanelHost&) = delete;
    PanelHost& operator=(const PanelHost&) = delete;

    // Load a .sui file and rebuild the widget tree; false leaves a blank panel.
    bool loadDocument(const std::string& path);
    // Load an embedded .sui string (fallback when content staging lags).
    bool loadDocumentFromString(const std::string& text);
    bool isLoaded() const { return m_loaded; }
    // True when the current document came from a file (not the fallback string).
    bool loadedFromFile() const { return m_loadedFromFile; }

    UI::SuiDocument* document() { return &m_document; }
    const UI::SuiDocument* document() const { return &m_document; }
    UI::SuiWidget* rootWidget() { return m_tree.get(); }
    UI::SuiElement* findElement(const std::string& id);
    const UI::SuiElement* findElement(const std::string& id) const;

    // Re-run layout at the current size with metrics-only QFontMetrics sizing.
    void relayout();
    // Layout + paint into an existing QPainter (paintEvent path and tests).
    void paintInto(QPainter& painter);
    // Render the whole panel into a QImage without showing the widget.
    bool paintToImage(QImage& image);

    // Resolve "<name>" under content/sui via RBX_SUI_DIR/exe/cwd candidates; empty when not found.
    static std::string resolveSuiPath(const std::string& fileName);

protected:
    virtual void paintEvent(QPaintEvent* event);
    virtual void resizeEvent(QResizeEvent* event);
    // Input bridge: Qt mouse/key/wheel events become SuiEvents delivered to the runtime tree (mapping in PanelHost.cpp); subclass overrides of these replace the bridge for that event and must forward themselves (ExplorerPanel pattern - never call PanelHost::*Event from an override or delivery doubles).
    virtual void mousePressEvent(QMouseEvent* event);
    virtual void mouseMoveEvent(QMouseEvent* event);
    virtual void mouseReleaseEvent(QMouseEvent* event);
    virtual void mouseDoubleClickEvent(QMouseEvent* event);
    virtual void keyPressEvent(QKeyEvent* event);
    virtual void keyReleaseEvent(QKeyEvent* event);
    virtual void wheelEvent(QWheelEvent* event);
    // Paint hook run after layout; default paints the widget tree.
    virtual void paintContents(UI::SuiPainter& painter);
    // Load the resolved bundled file, else the embedded fallback text.
    bool loadBundled(const std::string& fileName, const std::string& fallbackText);

private:
    bool rebuildTree();
    void clearTree();
    bool deliverSuiEvent(const UI::SuiEvent& event);  // rootWidget()->handleEvent + update() when consumed

    UI::SuiDocument m_document;               // declared first: destroyed last
    std::unique_ptr<UI::SuiWidget> m_tree;    // widgets point into m_document
    bool m_loaded;
    bool m_loadedFromFile;
    UI::SuiWidget* m_hoverWidget;             // widget currently holding runtime hover (nulled on tree rebuild)
};

} // namespace Studio
} // namespace RobloxPlatform
