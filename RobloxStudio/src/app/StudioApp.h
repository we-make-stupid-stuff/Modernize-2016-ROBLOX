// ================================
// 	ROBLOX ENGINE REWRITE
//
//	StudioApp.h - Studio main window, args, place load, [studio] logs.
//
//	TODOS: View-group dock toggles, command history persistence.
// ================================
#pragma once

#include "RobloxPlatform/assets/AssetResolver.h"
#include "RobloxPlatform/runtime/DataModel.h"

#include <QtGui/QMainWindow>

#include <cstdio>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

struct StudioOptions {
    std::vector<std::filesystem::path> contentRoots; // explicit --content, order = priority
    std::filesystem::path localPlace;
    bool hasLocalPlace = false;
#ifdef ROBLOX_TEST_MODES
    bool selftest = false; // Debug-only: hidden 60-frame smoke run (Release: flag unknown, exit 2)
#endif
    bool show = false;
    bool viewportOff = false; // --viewport-off or RBX_STUDIO_VIEWPORT=off: black viewport, no GL/Vulkan present
    bool play = false; // --play: run place scripts + spawn/step Runtime Character after place load
#ifdef ROBLOX_TEST_MODES
    bool chromeTest = false; // Debug-only: hidden 60-frame run then offscreen window grab to chrome_grab.png
#endif
    bool help = false;
    std::filesystem::path exeDir; // from argv[0], default-roots base
};

// Sequential parse; false on usage error, --help stops parse (exit 0 in main).
bool parseStudioOptions(int argc, char* argv[], StudioOptions& opts);

void printStudioUsage(std::FILE* out);

// Timestamped stderr [studio] logging, shared by the Studio TUs.
void studioLog(const std::string& message);
std::string studioFormat(const char* fmt, ...);

class StudioViewport;
class PlaySession;
class StudioRibbon;
class StudioCommandBar;
class QDockWidget;
class QLineEdit;
class QTabWidget;
class QToolBar;

namespace RobloxPlatform {
namespace Studio {
class ExplorerPanel;
class OutputPanel;
class PropertiesPanel;
class ToolboxPanel;
class ScriptEditorPanel;
} // namespace Studio
} // namespace RobloxPlatform

class StudioApp : public QMainWindow {
public:
    explicit StudioApp(const StudioOptions& opts);
    ~StudioApp();

    // Create the viewport central widget and initialize its child window/backends; false = log + exit 1.
    bool initialize();

    // Show (only --show normal mode), run the viewport timer + exec loop, final [studio] logs; returns exit code.
    int run();

protected:
    void closeEvent(QCloseEvent* event);

private:
    // stderr [studio] line plus Output panel mirror for the routed lines (place/present/shutdown).
    void logMirrored(const std::string& message);
    void createPanelDocks();
    void createChrome(); // ribbon (top) + tabbar + Toolbox left + explorer/properties filters + command bar (bottom)
    void openScriptEditor(RobloxPlatform::Runtime::Instance* inst); // per-instance editor tab (reuse+focus if open), switches the document tabs
    void applyDockWidths(); // right column 300 + Toolbox 280 via dock minimum widths (ctor pre-show + shown path)
    void toggleOutputDock(); // VIEW Output toggle: show sets 180px height target (min 140 + bottom-splitter setSizes), hide flips visibility

    StudioOptions opts_;
    RobloxPlatform::Assets::AssetResolver resolver_;
    RobloxPlatform::Runtime::InstancePtr dataModel_; // loaded place root; null when none/failed
    RobloxPlatform::Runtime::Workspace* sceneWorkspace_ = nullptr;
    StudioViewport* viewport_ = nullptr; // central widget, Qt-owned child
    PlaySession* playSession_ = nullptr; // --play scripts+character+tick, Qt-owned child (null unless --play)
    QDockWidget* outputDock_ = nullptr; // "Output" bottom dock, Qt-owned child
    QDockWidget* explorerDock_ = nullptr; // "Explorer" right dock, Qt-owned child
    QDockWidget* propertiesDock_ = nullptr; // "Properties" right dock below Explorer, Qt-owned child
    RobloxPlatform::Studio::OutputPanel* outputPanel_ = nullptr; // inside outputDock_
    RobloxPlatform::Studio::ExplorerPanel* explorerPanel_ = nullptr; // inside explorerDock_
    RobloxPlatform::Studio::PropertiesPanel* propertiesPanel_ = nullptr; // inside propertiesDock_
    QToolBar* ribbonBar_ = nullptr; // top toolbar hosting ribbon_ (Qt-owned child)
    StudioRibbon* ribbon_ = nullptr; // Otto StudioRibbon inside ribbonBar_
    QTabWidget* documentTabs_ = nullptr; // document pages: [0]=viewport page, then one script-editor page per open script instance
    QString documentTitle_; // loaded place file name for tab [0] (set in ctor load, consumed in initialize)
    std::map<RobloxPlatform::Runtime::Instance*, int> scriptTabs_; // script instance (borrowed) -> document tab index
    QDockWidget* toolboxDock_ = nullptr; // "Toolbox" left dock, Qt-owned child
    RobloxPlatform::Studio::ToolboxPanel* toolboxPanel_ = nullptr; // inside toolboxDock_
    QLineEdit* explorerFilter_ = nullptr; // above explorerPanel_ inside explorerDock_ wrapper
    QLineEdit* propertiesSearch_ = nullptr; // above propertiesPanel_ inside propertiesDock_ wrapper (no-op filter v1)
    StudioCommandBar* commandBar_ = nullptr; // bottom-most bar in its own dock below Output
    bool wantVisible_ = false;
    int targetFrames_ = 0; // 0 = unlimited (shown normal mode)
};
