// ================================
// 	ROBLOX ENGINE REWRITE
//
//	StudioApp.cpp - Studio main window, args, place load, [studio] logs.
//
//	TODOS: View-group dock toggles, command history persistence.
// ================================
#include "app/StudioApp.h"

#include "app/PlaySession.h"
#include "app/StudioCommandBar.h"
#include "app/StudioRibbon.h"
#include "camera/StudioCamera.h"
#include "panels/ExplorerPanel.h"
#include "panels/OutputPanel.h"
#include "panels/PropertiesPanel.h"
#include "panels/ScriptEditorPanel.h"
#include "panels/ToolboxPanel.h"
#include "viewport/StudioViewport.h"

#include "RobloxPlatform/runtime/RbxlReader.h"

#include <QtGui/QApplication>
#include <QtGui/QCloseEvent>
#include <QtGui/QDockWidget>
#include <QtGui/QImage>
#include <QtGui/QKeyEvent>
#include <QtGui/QLineEdit>
#include <QtGui/QSplitter>
#include <QtGui/QPlainTextEdit>
#include <QtGui/QTabWidget>
#include <QtGui/QToolButton>
#include <QtGui/QToolBar>
#include <QtGui/QVBoxLayout>

#include <algorithm>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <ctime>
#include <system_error>

namespace {

namespace fs = std::filesystem;
using RobloxPlatform::Assets::AssetResolver;
using RobloxPlatform::Runtime::Instance;
using RobloxPlatform::Runtime::InstancePtr;
using RobloxPlatform::Runtime::Value;
using RobloxPlatform::Runtime::Workspace;
using RobloxPlatform::Runtime::createInstance;
using RobloxPlatform::Runtime::loadPlaceRbxl;

constexpr const char* kWindowTitle = "RobloxStudio (rewrite)";
constexpr int kWindowWidth = 1600; // default window 1600x900 (1024x768 starved the docks/ribbon; review blocker)
constexpr int kWindowHeight = 900;
constexpr int kShownWidth = 1600; // shown-window default/restore size (maximized on top of it when shown)
constexpr int kShownHeight = 900;
#ifdef ROBLOX_TEST_MODES
constexpr int kSelftestFrames = 60; // Debug test modes only (gated with --selftest/--chrome-test)
#endif
constexpr int kNormalHiddenMaxFrames = 300;

// Timestamped stderr logging (Pia shell shape).
std::string timestampNow() {
    using namespace std::chrono;
    const auto now = system_clock::now();
    const auto ms = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
    const std::time_t tt = system_clock::to_time_t(now);
    std::tm tmv{};
#if defined(_WIN32)
    if (::localtime_s(&tmv, &tt) != 0) { // MSVC: global ::localtime_s, not std::
        return "??:??:??.???";
    }
#else
    if (std::localtime_r(&tt, &tmv) == nullptr) {
        return "??:??:??.???";
    }
#endif
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d.%03lld", tmv.tm_hour, tmv.tm_min, tmv.tm_sec, static_cast<long long>(ms.count()));
    return buf;
}

fs::path exeDirFromArgv0(const char* argv0) {
    std::error_code ec;
    fs::path exeDir;
    if (argv0 != nullptr && argv0[0] != '\0') {
        exeDir = fs::path(argv0).parent_path();
    }
    if (exeDir.empty()) {
        return fs::current_path(ec);
    }
    const fs::path absoluteDir = fs::absolute(exeDir, ec);
    return ec ? exeDir : absoluteDir;
}

std::vector<fs::path> defaultContentRoots(const fs::path& exeDir) {
    const fs::path candidates[] = {
        exeDir / "content",
        exeDir / ".." / "content" / "shared",
        exeDir / ".." / "content" / "player",
    };
    std::vector<fs::path> roots;
    for (std::size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); ++i) {
        std::error_code ec;
        if (fs::is_directory(candidates[i], ec)) {
            roots.push_back(candidates[i]);
        }
    }
    return roots;
}

bool isStudioDirectory(const fs::path& path) {
    std::error_code ec;
    return fs::is_directory(path, ec);
}

// Create any missing standard services under the DataModel root, in list order; returns how many were created.
int ensureStandardServices(Instance* root) {
    if (root == nullptr) {
        return 0;
    }
    struct ServiceSpec { const char* name; const char* className; }; // Soundscape's class is SoundService (name != class)
    const ServiceSpec kServices[] = {{"Players", "Players"}, {"Lighting", "Lighting"}, {"ReplicatedFirst", "ReplicatedFirst"}, {"ReplicatedStorage", "ReplicatedStorage"}, {"ServerScriptService", "ServerScriptService"}, {"ServerStorage", "ServerStorage"}, {"StarterGui", "StarterGui"}, {"StarterPack", "StarterPack"}, {"StarterPlayer", "StarterPlayer"}, {"Soundscape", "SoundService"}, {"HttpService", "HttpService"}};
    int created = 0;
    for (std::size_t i = 0; i < sizeof(kServices) / sizeof(kServices[0]); ++i) {
        if (root->findFirstChild(kServices[i].name) != nullptr || root->findFirstChildOfClass(kServices[i].className) != nullptr) {
            continue; // dedup by name OR class (fixture SoundService-named-Soundscape must not duplicate)
        }
        InstancePtr service = createInstance(kServices[i].className); // generic Instance for service classes (no dedicated Runtime types yet)
        if (!service) {
            continue;
        }
        service->setName(kServices[i].name); // service Name (2016 label); class stays the spec class above
        root->addChild(std::move(service));
        ++created;
    }
    return created;
}

// Mirrors ExplorerPanelInstance.cpp visible-children rules (hidden internals filtered; DataModel level canonical-sorted) - keep in sync with that TU.
bool isHiddenExplorerClass(const std::string& className) {
    const char* hidden[] = {"NonReplicatedCSGDictionaryService", "NonReplicatedCSGDictionary", "CSGDictionaryService", "CSGDictionary", "TeleportService", "CollectionService", "PhysicsService", "TweenService", "Geometry", "RenderHooksService", "RenderHooks"};
    for (std::size_t i = 0; i < sizeof(hidden) / sizeof(hidden[0]); ++i) {
        if (className == hidden[i]) {
            return true;
        }
    }
    return false;
}

// Canonical 2016 Explorer order rank (mirrors ExplorerPanelInstance.cpp canonicalRank).
int explorerCanonicalRank(Instance* inst) {
    const char* order[] = {"Workspace", "Players", "Lighting", "ReplicatedFirst", "ReplicatedStorage", "ServerScriptService", "ServerStorage", "StarterGui", "StarterPack", "StarterPlayer", "Soundscape", "HttpService"};
    for (std::size_t i = 0; i < sizeof(order) / sizeof(order[0]); ++i) {
        if (inst->className() == order[i] || inst->name() == order[i]) {
            return static_cast<int>(i);
        }
    }
    return static_cast<int>(sizeof(order) / sizeof(order[0]));
}

// Visible Explorer children of parent (hidden filtered; DataModel level canonical-sorted), in source-tree order.
std::vector<Instance*> explorerVisibleChildren(Instance* parent) {
    std::vector<Instance*> kids;
    if (parent == nullptr) {
        return kids;
    }
    for (std::size_t i = 0; i < parent->children().size(); ++i) {
        Instance* kid = parent->children()[i].get();
        if (kid != nullptr && !isHiddenExplorerClass(kid->className())) {
            kids.push_back(kid);
        }
    }
    if (parent->className() == "DataModel") {
        std::stable_sort(kids.begin(), kids.end(), [](Instance* a, Instance* b) { return explorerCanonicalRank(a) < explorerCanonicalRank(b); });
    }
    return kids;
}

// Explorer source path (indexes into explorerVisibleChildren levels from the DataModel root) -> Instance*; empty/invalid = null.
Instance* pathToInstance(Instance* root, const std::vector<int>& path) {
    Instance* cur = root;
    for (std::size_t i = 0; i < path.size(); ++i) {
        if (cur == nullptr) {
            return nullptr;
        }
        const std::vector<Instance*> kids = explorerVisibleChildren(cur);
        if (path[i] < 0 || static_cast<std::size_t>(path[i]) >= kids.size()) {
            return nullptr;
        }
        cur = kids[static_cast<std::size_t>(path[i])];
    }
    return cur;
}

// Script-class check for the editor takeover (selection + double-click both route here).
bool isScriptInstance(Instance* inst) {
    return inst != nullptr && (inst->className() == "Script" || inst->className() == "LocalScript" || inst->className() == "ModuleScript");
}

} // namespace

void studioLog(const std::string& message) {
    std::fprintf(stderr, "%s [studio] %s\n", timestampNow().c_str(), message.c_str());
    std::fflush(stderr);
}

std::string studioFormat(const char* fmt, ...) {
    char buf[1024];
    std::va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    return buf;
}

void printStudioUsage(std::FILE* out) {
    std::fprintf(out,
                 "Usage: RobloxStudio [options]\n"
                 "  --content <dir>     Content root (repeatable, first wins).\n"
                 "                      Explicit roots replace the defaults below.\n"
                 "  --localplace <file> Local .rbxl place to load; loaded places render\n"
                 "                      the scene when its .spv resolves, else clear.\n"
#if defined(ROBLOX_TEST_MODES)
                 "  --selftest          Hidden smoke test: 60 timer frames, then quit 0.\n"
                 "                      The window is never shown in this mode.\n"
                 "  --show              Show the window (normal mode only; ignored\n"
                 "                      with --selftest). Default: hidden.\n"
#else
                 "  --show              Show the window (normal mode only). Default: hidden.\n"
#endif
                 "  --viewport-off      Black viewport, no GL/Vulkan present (env RBX_STUDIO_VIEWPORT=off same; arg wins).\n"
                 "  --play                Play mode: run place scripts, spawn character, WASD/Space drive it.\n"
#if defined(ROBLOX_TEST_MODES)
                 "  --chrome-test         Hidden chrome grab: 60 frames, render window to chrome_grab.png, quit.\n"
#endif
                 "  --help              Print this usage and exit 0.\n"
                 "Unknown options or missing values: usage here, exit 2.\n"
                 "Defaults (only with no --content, existing dirs only):\n"
                 "  <exeDir>/content\n"
                 "  <exeDir>/../content/shared\n"
                 "  <exeDir>/../content/player\n");
    std::fflush(out);
}

bool parseStudioOptions(int argc, char* argv[], StudioOptions& opts) {
    opts.exeDir = exeDirFromArgv0(argc > 0 ? argv[0] : nullptr);
    opts.viewportOff = false; // env fallback below; --viewport-off arg wins over env
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i] != nullptr ? argv[i] : "";
        if (arg == "--help") {
            opts.help = true;
            return true;
        }
#if defined(ROBLOX_TEST_MODES)
        if (arg == "--selftest") {
            opts.selftest = true;
            continue;
        }
#endif
        if (arg == "--show") {
            opts.show = true;
            continue;
        }
        if (arg == "--viewport-off") {
            opts.viewportOff = true;
            continue;
        }
        if (arg == "--play") {
            opts.play = true;
            continue;
        }
#if defined(ROBLOX_TEST_MODES)
        if (arg == "--chrome-test") {
            opts.chromeTest = true;
            continue;
        }
#endif
        if (arg == "--content") {
            if (i + 1 >= argc || argv[i + 1] == nullptr || argv[i + 1][0] == '\0') {
                return false;
            }
            opts.contentRoots.push_back(fs::path(argv[++i]));
            continue;
        }
        if (arg == "--localplace") {
            if (i + 1 >= argc || argv[i + 1] == nullptr || argv[i + 1][0] == '\0') {
                return false;
            }
            opts.localPlace = fs::path(argv[++i]);
            opts.hasLocalPlace = true; // repeated flag: last one wins
            continue;
        }
        const std::string contentPrefix = "--content=";
        if (arg.compare(0, contentPrefix.size(), contentPrefix) == 0) {
            const std::string value = arg.substr(contentPrefix.size());
            if (value.empty()) {
                return false;
            }
            opts.contentRoots.push_back(fs::path(value));
            continue;
        }
        const std::string localPlacePrefix = "--localplace=";
        if (arg.compare(0, localPlacePrefix.size(), localPlacePrefix) == 0) {
            const std::string value = arg.substr(localPlacePrefix.size());
            if (value.empty()) {
                return false;
            }
            opts.localPlace = fs::path(value);
            opts.hasLocalPlace = true; // repeated flag: last one wins
            continue;
        }
        return false; // unknown argument (including positionals and Qt-only flags)
    }
    if (!opts.viewportOff) {
        const char* envOff = nullptr; // only exact "off" disables; arg above wins
        char* envDup = nullptr;
#if defined(_WIN32)
        std::size_t envLen = 0;
        if (::_dupenv_s(&envDup, &envLen, "RBX_STUDIO_VIEWPORT") == 0) {
            envOff = envDup; // _dupenv_s: getenv is C4996-deprecated on MSVC
        }
#else
        envOff = std::getenv("RBX_STUDIO_VIEWPORT");
#endif
        if (envOff != nullptr && std::strcmp(envOff, "off") == 0) {
            opts.viewportOff = true;
        }
        std::free(envDup);
    }
    return true;
}

void StudioApp::logMirrored(const std::string& message) {
    studioLog(message); // stderr line unchanged; panel gets the same message text
    if (outputPanel_ != nullptr) {
        outputPanel_->appendLine(message);
    }
}

void StudioApp::createPanelDocks() {
    outputDock_ = new QDockWidget("Output", this);
    outputPanel_ = new RobloxPlatform::Studio::OutputPanel(outputDock_);
    outputDock_->setWidget(outputPanel_);
    addDockWidget(Qt::BottomDockWidgetArea, outputDock_);
    outputDock_->setVisible(false); // 2016 default: Output hidden (ribbon VIEW toggle shows it; no zombie 0px header)
    explorerDock_ = new QDockWidget("Explorer", this);
    explorerPanel_ = new RobloxPlatform::Studio::ExplorerPanel(explorerDock_);
    explorerDock_->setWidget(explorerPanel_);
    addDockWidget(Qt::RightDockWidgetArea, explorerDock_);
    propertiesDock_ = new QDockWidget("Properties", this);
    propertiesPanel_ = new RobloxPlatform::Studio::PropertiesPanel(propertiesDock_);
    propertiesDock_->setWidget(propertiesPanel_);
    addDockWidget(Qt::RightDockWidgetArea, propertiesDock_);
    splitDockWidget(explorerDock_, propertiesDock_, Qt::Vertical); // right-below Explorer
}

void StudioApp::applyDockWidths() {
    if (explorerDock_ != nullptr && propertiesDock_ != nullptr) {
        explorerDock_->setMinimumWidth(300); // Qt4 QMainWindow has no resizeDocks (Qt5 API): min-width drives the right column (300 ~= ref 15% @1920)
        propertiesDock_->setMinimumWidth(300); // same column: both docks floor at 300 so the area never collapses to ~132
    }
    if (toolboxDock_ != nullptr) {
        toolboxDock_->setMinimumWidth(280); // left Toolbox starts 280 wide (2016 ref ~279)
    }
}

void StudioApp::toggleOutputDock() {
    if (outputDock_ == nullptr) {
        return;
    }
    if (outputDock_->isVisible()) {
        outputDock_->setVisible(false);
        return;
    }
    outputDock_->setMinimumHeight(140); // shown-state height floor (round-1/3 blocker: freshly shown dock crushed to 0px)
    outputDock_->setVisible(true);
    outputDock_->resize(outputDock_->width(), 180); // height hint first (Qt4 dock resize pre-polish is advisory)
    const QList<QSplitter*> splitters = findChildren<QSplitter*>(); // bottom-area splitter owns Output+command heights; internal layout child (Qt4 has no public splitter())
    for (int s = 0; s < splitters.size(); ++s) {
        QSplitter* splitter = splitters[s];
        const int idx = splitter->indexOf(outputDock_);
        if (splitter->orientation() == Qt::Vertical && idx >= 0 && splitter->count() == 2 && splitter->height() > 220) {
            QList<int> sizes = splitter->sizes();
            sizes[idx] = 180;
            sizes[1 - idx] = splitter->height() - 180;
            splitter->setSizes(sizes); // splitter sizes are the authority the dock resize alone cannot beat
            break;
        }
    }
    logMirrored(studioFormat("output dock shown h=%d", outputDock_->height()));
}

void StudioApp::createChrome() {
    ribbonBar_ = addToolBar("Ribbon"); // top strip: title -> ribbon -> tabbar -> workspace
    ribbonBar_->setMovable(false);
    ribbon_ = new StudioRibbon(ribbonBar_);
    ribbon_->setLogger([this](const std::string& message) {
        if (message == "ribbon Output" && outputDock_ != nullptr) { toggleOutputDock(); if (ribbon_->toolButton("Output") != nullptr) ribbon_->toolButton("Output")->setChecked(outputDock_->isVisible()); return; } // VIEW Output toggle via toggleOutputDock (height-managed); button synced
        if (message == "ribbon Explorer" && explorerDock_ != nullptr) { explorerDock_->setVisible(!explorerDock_->isVisible()); if (ribbon_->toolButton("Explorer") != nullptr) ribbon_->toolButton("Explorer")->setChecked(explorerDock_->isVisible()); return; } // VIEW Explorer toggle (button synced)
        if (message == "ribbon Properties" && propertiesDock_ != nullptr) { propertiesDock_->setVisible(!propertiesDock_->isVisible()); if (ribbon_->toolButton("Properties") != nullptr) ribbon_->toolButton("Properties")->setChecked(propertiesDock_->isVisible()); return; } // VIEW Properties toggle (button synced)
        logMirrored(message);
    });
    ribbonBar_->addWidget(ribbon_);
    QObject::connect(ribbon_, SIGNAL(playRequested()), playSession_, SLOT(onPlayRequested())); // Play -> PlaySession play path
    QObject::connect(ribbon_, SIGNAL(stopRequested()), playSession_, SLOT(onStopRequested())); // Stop -> play stopped log

    documentTabs_ = new QTabWidget(this); // top of the central container (placed in initialize)
    documentTabs_->setDocumentMode(true);
    documentTabs_->setTabsClosable(true);
    documentTabs_->setStyleSheet(QString("QTabWidget::pane { border: none; } QTabBar::tab { background: #D8D8D8; color: #222222; padding: 3px 8px; } QTabBar::tab:selected { background: white; }")); // 2016 tab bar: light-grey strip, white active tab
    QObject::connect(documentTabs_, SIGNAL(tabCloseRequested(int)), playSession_, SLOT(onTabCloseRequested(int)));

    toolboxDock_ = new QDockWidget("Toolbox", this);
    toolboxPanel_ = new RobloxPlatform::Studio::ToolboxPanel(toolboxDock_);
    toolboxDock_->setWidget(toolboxPanel_);
    addDockWidget(Qt::LeftDockWidgetArea, toolboxDock_);

    if (explorerDock_ != nullptr && explorerPanel_ != nullptr) { // filter edit in a wrapper column above the tree
        QWidget* wrap = new QWidget(explorerDock_);
        QVBoxLayout* layout = new QVBoxLayout(wrap);
        layout->setContentsMargins(0, 0, 0, 0);
        explorerFilter_ = new QLineEdit(wrap);
        explorerFilter_->setPlaceholderText("Filter workspace (Ctrl+Shift+X)");
        layout->addWidget(explorerFilter_);
        layout->addWidget(explorerPanel_);
        explorerDock_->setWidget(wrap);
        QObject::connect(explorerFilter_, SIGNAL(textChanged(const QString&)), playSession_, SLOT(onFilterTextChanged(const QString&)));
    }
    if (propertiesDock_ != nullptr && propertiesPanel_ != nullptr) { // search edit above Properties (no-op filter v1)
        QWidget* wrap = new QWidget(propertiesDock_);
        QVBoxLayout* layout = new QVBoxLayout(wrap);
        layout->setContentsMargins(0, 0, 0, 0);
        propertiesSearch_ = new QLineEdit(wrap);
        propertiesSearch_->setPlaceholderText("Search Properties");
        layout->addWidget(propertiesSearch_);
        layout->addWidget(propertiesPanel_);
        propertiesDock_->setWidget(wrap);
    }

    QDockWidget* commandDock = new QDockWidget("", this); // bottom-most bar under Output, dock furniture stripped
    commandDock->setTitleBarWidget(new QWidget(commandDock));
    commandDock->setFeatures(QDockWidget::DockWidgetFeatures(0));
    commandBar_ = new StudioCommandBar(commandDock);
    commandBar_->setSubmitHandler([this](const std::string& text) {
        logMirrored(studioFormat("> %s", text.c_str())); // command echo into Output, then the VM result lines
        if (playSession_ != nullptr) {
            playSession_->runCommand(text, dataModel_.get());
        }
    });
    commandDock->setWidget(commandBar_);
    addDockWidget(Qt::BottomDockWidgetArea, commandDock);
    if (outputDock_ != nullptr) {
        splitDockWidget(outputDock_, commandDock, Qt::Vertical); // command bar below Output
    }
}

void StudioApp::openScriptEditor(Instance* inst) {
    if (inst == nullptr || documentTabs_ == nullptr) {
        return;
    }
    const std::map<Instance*, int>::const_iterator found = scriptTabs_.find(inst);
    if (found != scriptTabs_.end()) {
        documentTabs_->setCurrentIndex(found->second); // already open: focus it, keep unsaved edits
        return;
    }
    RobloxPlatform::Studio::ScriptEditorPanel* editor = new RobloxPlatform::Studio::ScriptEditorPanel(documentTabs_);
    editor->logLine = [this](const std::string& message) { logMirrored(message); };
    editor->onEdited = [this](Instance* edited) {
        if (edited != nullptr) {
            logMirrored(studioFormat("script saved %s", edited->name().empty() ? edited->className().c_str() : edited->name().c_str()));
        }
    };
    editor->setScript(inst);
    editor->winId(); // new tab page widgets are uncreated until shown; force for PrintWindow-after-open (Qt4 create() is protected)
    editor->setAttribute(Qt::WA_DontShowOnScreen, true); // offscreen-show idiom for the new page (created+painted, never displayed)
    const QString title = QString::fromUtf8(inst->name().empty() ? inst->className().c_str() : inst->name().c_str());
    const int index = documentTabs_->addTab(editor, title); // one editor page per script instance (viewport stays tab 0)
    scriptTabs_[inst] = index;
    documentTabs_->setCurrentIndex(index);
}

StudioApp::StudioApp(const StudioOptions& opts) : opts_(opts) {
    setWindowTitle(kWindowTitle);
    resize(kWindowWidth, kWindowHeight);
    createPanelDocks(); // before place load so its lines mirror and Explorer can take the tree
    playSession_ = new PlaySession(this); // always: ribbon Play + command bar use it even without --play
    playSession_->setLogSink([this](const std::string& message) { logMirrored(message); });
    playSession_->setFilterSink([this](const std::string& text) { if (explorerPanel_ != nullptr) explorerPanel_->setFilterText(text); });
    StudioCamera::setPlayKeySink([this](const RobloxPlatform::Platform::InputEvent& event) { if (playSession_ != nullptr) playSession_->applyInputEvent(event); });
    StudioCamera::setPlayFollowCenter([this](float center[3]) { return playSession_ != nullptr && playSession_->characterCenter(center); });
    if (opts_.play) { // camera play switch on now; ribbon Play turns it on later via PlaySession::startPlay
        StudioCamera::setPlayMode(true);
    }
    createChrome(); // ribbon/tabbar/toolbox/filters/command bar (silent: no log lines)
    setStyleSheet(QString("QDockWidget::title { background: #D0D0D0; color: #222222; text-align: center; font-weight: normal; padding: 3px 4px; }")); // 2016 dock headers #D0D0D0 centered; dock titles are the single panel headers
    applyDockWidths(); // pre-show dock widths (right 300 / Toolbox 280) so hidden grab + first show lay out untruncated
    if (ribbon_ != nullptr && ribbon_->toolButton("Output") != nullptr) { ribbon_->toolButton("Output")->setChecked(false); } // Output dock starts hidden (2016); VIEW glyph refreshes on first click
    if (explorerPanel_ != nullptr) { // Explorer selection -> Properties rows + GL overlay (borrowed ptrs; viewport null until initialize)
        explorerPanel_->selectionChanged = [this](const std::vector<int>& path) {
            Instance* inst = pathToInstance(dataModel_.get(), path);
            if (propertiesPanel_ != nullptr) {
                propertiesPanel_->setSelection(inst);
            }
            if (viewport_ != nullptr) {
                viewport_->setSelectedInstance(inst);
            }
            if (isScriptInstance(inst)) {
                openScriptEditor(inst); // 2016 takeover: script selection opens its editor tab
            }
        };
        explorerPanel_->doubleClicked = [this](const std::vector<int>& path) {
            Instance* inst = pathToInstance(dataModel_.get(), path);
            if (isScriptInstance(inst)) {
                openScriptEditor(inst); // double-click opens the same per-instance editor tab
            }
        };
    }
    if (playSession_ != nullptr) {
        playSession_->setTabCloseHandler([this](int index) {
            std::map<Instance*, int>::iterator found = scriptTabs_.begin();
            for (; found != scriptTabs_.end(); ++found) {
                if (found->second == index) {
                    break;
                }
            }
            if (found != scriptTabs_.end() && index > 0) { // script tab close: drop the page, focus returns to the viewport tab
                QWidget* page = documentTabs_->widget(index);
                documentTabs_->removeTab(index);
                delete page;
                scriptTabs_.erase(found);
                for (std::map<Instance*, int>::iterator it = scriptTabs_.begin(); it != scriptTabs_.end(); ++it) {
                    if (it->second > index) {
                        --it->second;
                    }
                }
                documentTabs_->setCurrentIndex(0);
            }
        });
    }

    const bool explicitRoots = !opts_.contentRoots.empty();
    const std::vector<fs::path> roots = explicitRoots ? opts_.contentRoots : defaultContentRoots(opts_.exeDir);
    resolver_.configure(roots);
    const std::vector<fs::path>& configuredRoots = resolver_.contentRoots();

    std::size_t resolvedCount = 0;
    for (std::size_t i = 0; i < configuredRoots.size(); ++i) {
        if (isStudioDirectory(configuredRoots[i])) {
            ++resolvedCount;
        }
    }
#if defined(ROBLOX_TEST_MODES)
    wantVisible_ = opts_.show && !opts_.selftest && !opts_.chromeTest; // hidden in selftest/chrome-test (no focus steal)
    const char* const modeName = opts_.selftest ? "selftest" : "normal";
#else
    wantVisible_ = opts_.show; // Release: no test modes, show is the only visibility input
    const char* const modeName = "normal";
#endif
    studioLog(studioFormat("config content_roots=%zu resolved=%zu localplace=%s mode=%s show=%s", configuredRoots.size(), resolvedCount, opts_.hasLocalPlace ? opts_.localPlace.string().c_str() : "<offline-none>", modeName, wantVisible_ ? "true" : "false"));
    studioLog(explicitRoots ? "content roots source=explicit(--content)" : studioFormat("content roots source=default exeDir=%s", opts_.exeDir.string().c_str()));
    for (std::size_t i = 0; i < configuredRoots.size(); ++i) {
        studioLog(studioFormat("content root[%zu]=%s (%s)", i, configuredRoots[i].string().c_str(), isStudioDirectory(configuredRoots[i]) ? "exists" : "missing"));
    }
    if (opts_.hasLocalPlace) {
        std::error_code ec;
        studioLog(studioFormat("localplace exists=%s", fs::is_regular_file(opts_.localPlace, ec) ? "true" : "false"));
        std::string placeError;
        dataModel_ = loadPlaceRbxl(opts_.localPlace.u8string(), &placeError);
        if (!dataModel_) {
            logMirrored(studioFormat("place load failed %s", placeError.empty() ? "unknown error" : placeError.c_str()));
        } else {
            sceneWorkspace_ = static_cast<Workspace*>(dataModel_->findFirstChildOfClass("Workspace"));
            const std::vector<RobloxPlatform::Runtime::Instance*> parts = sceneWorkspace_ != nullptr ? sceneWorkspace_->parts() : std::vector<RobloxPlatform::Runtime::Instance*>();
            const std::string firstName = parts.empty() ? "<none>" : (parts[0]->name().empty() ? parts[0]->className() : parts[0]->name());
            logMirrored(studioFormat("place loaded parts=%zu children=%zu first=%s", parts.size(), sceneWorkspace_ != nullptr ? sceneWorkspace_->children().size() : std::size_t(0), firstName.c_str()));
            setWindowTitle(QString::fromUtf8(opts_.localPlace.string().c_str()) + QString::fromUtf8(" - ROBLOX Studio")); // title bar on load success
            documentTitle_ = QString::fromUtf8(opts_.localPlace.filename().string().c_str()); // viewport tab [0] title (page added in initialize)
            const int ensured = ensureStandardServices(dataModel_.get()); // missing standard services only; never on null place
            logMirrored(studioFormat("services ensured=%d", ensured));
            if (explorerPanel_ != nullptr) {
                explorerPanel_->setTree(dataModel_.get()); // DataModel root: Workspace+services siblings (root row game (DataModel) v1; 2016 = top-level services)
                explorerPanel_->setSelectionByPath(std::vector<int>()); // clear first: setTree silently preselects row 0, so {0} alone would early-return unfired
                explorerPanel_->setSelectionByPath(std::vector<int>(1, 0)); // fires selectionChanged -> Properties Workspace rows + overlay sync at rest (round-3 blocker 3)
                logMirrored(studioFormat("selection sync %s", explorerPanel_->selectedLabel().c_str()));
            }
        }
    }
    if (opts_.play && playSession_ != nullptr) { // after the loaded line: scripts on one VM (scoped), then spawn (world final)
        playSession_->runPlaceScripts(dataModel_.get());
        playSession_->spawnCharacter(sceneWorkspace_);
        if (sceneWorkspace_ != nullptr) { // character parts joined the workspace tree: refresh panels
            if (explorerPanel_ != nullptr) {
                explorerPanel_->setTree(dataModel_.get()); // keep DataModel root so ensured services stay visible after spawn
            }
            // Properties not re-selected after spawn either (blank until Explorer selection)
        }
    }
    playSession_->setPlayTarget(dataModel_.get(), sceneWorkspace_); // ribbon Play + command VM source (nulls when no place)
}

StudioApp::~StudioApp() {
    if (playSession_ != nullptr) {
        playSession_->stop();
    }
    StudioCamera::setPlayMode(false); // clear statics so no lambda outlives this app
    StudioCamera::setPlayKeySink(nullptr);
    StudioCamera::setPlayFollowCenter(nullptr);
    if (viewport_ != nullptr) {
        viewport_->shutdownRenderers();
    }
}

bool StudioApp::initialize() {
    QWidget* viewportPage = new QWidget(documentTabs_); // document tab [0]: viewport page (script editor pages follow)
    QVBoxLayout* viewportLayout = new QVBoxLayout(viewportPage);
    viewportLayout->setContentsMargins(0, 0, 0, 0);
    viewportLayout->setSpacing(0);
    viewport_ = new StudioViewport(viewportPage); // WA_NativeWindow host (set in its ctor)
    viewportLayout->addWidget(viewport_, 1);
    documentTabs_->addTab(viewportPage, documentTitle_.isEmpty() ? QString("Viewport") : documentTitle_);
    setCentralWidget(documentTabs_);
    viewport_->setGeometry(0, 0, kWindowWidth, kWindowHeight);
#if defined(ROBLOX_TEST_MODES)
    targetFrames_ = (opts_.selftest || opts_.chromeTest) ? kSelftestFrames : (wantVisible_ ? 0 : kNormalHiddenMaxFrames);
#else
    targetFrames_ = wantVisible_ ? 0 : kNormalHiddenMaxFrames; // Release: normal hidden cap only, no test cap
#endif
    viewport_->setTargetFrames(targetFrames_);
    viewport_->setViewportEnabled(!opts_.viewportOff); // --viewport-off / RBX_STUDIO_VIEWPORT=off -> black, no present
    if (!viewport_->initializeViewport(sceneWorkspace_, resolver_)) {
        return false;
    }
    studioLog(studioFormat("window created title=\"%s\" size=%dx%d visible=%s handle=%p", kWindowTitle, kWindowWidth, kWindowHeight, isVisible() ? "true" : "false", viewport_->nativeHandle()));
    winId(); // force-create main + central + viewport before exec (Qt4 create() is protected; public winId() creates likewise)
    if (centralWidget() != nullptr) {
        centralWidget()->winId(); // document-tabs page host: created now so PrintWindow paint reaches the viewport page
    }
    if (viewport_ != nullptr) {
        viewport_->winId(); // WA_NativeWindow viewport host explicit
    }
    ensurePolished(); // polish internal widgets (dock title bars etc.) so they exist when the first paint arrives
    setAttribute(Qt::WA_DontShowOnScreen, true); // Qt4 offscreen-show idiom: show() creates+polishes+paints the backing store without displaying (PrintWindow needs internally-visible widgets)
    show(); // top-level only: normal layout path (per-descendant show() blew the window min-width out in probe); Output dock stays hidden by its own flag
    update(); // schedule a paint so the created tree has content when PrintWindow arrives
#if defined(ROBLOX_TEST_MODES)
    if (opts_.selftest && sceneWorkspace_ != nullptr && dataModel_.get() != nullptr) { // hidden-run overlay exercise: select BasePlate via the same walker the click callback uses
        Instance* part = sceneWorkspace_->findFirstChild("BasePlate");
        int wsIndex = -1;
        int partIndex = -1;
        if (part != nullptr) { // indexes into the Explorer-visible lists (canonical root level), same mapping the walker resolves
            const std::vector<Instance*> rootKids = explorerVisibleChildren(dataModel_.get());
            for (std::size_t i = 0; i < rootKids.size(); ++i) {
                if (rootKids[i] == sceneWorkspace_) wsIndex = static_cast<int>(i);
            }
            const std::vector<Instance*> wsKids = explorerVisibleChildren(sceneWorkspace_);
            for (std::size_t i = 0; i < wsKids.size(); ++i) {
                if (wsKids[i] == part) partIndex = static_cast<int>(i);
            }
        }
        if (part != nullptr && wsIndex >= 0 && partIndex >= 0) {
            const std::vector<int> path = {wsIndex, partIndex};
            Instance* walked = pathToInstance(dataModel_.get(), path);
            if (walked != nullptr) {
                viewport_->setSelectedInstance(walked);
                if (propertiesPanel_ != nullptr) {
                    propertiesPanel_->setSelection(walked);
                }
                logMirrored(studioFormat("selection overlay on %s", walked->name().empty() ? walked->className().c_str() : walked->name().c_str()));
            }
        }
        InstancePtr synth = createInstance("Script"); // IDE exercise: synthetic script through the real open path (same fn double-click calls)
        synth->setName("StudioSelftestScript");
        synth->setProperty("Source", std::string());
        Instance* synthRaw = synth.get();
        sceneWorkspace_->addChild(std::move(synth));
        openScriptEditor(synthRaw);
        const std::map<Instance*, int>::const_iterator synthTab = scriptTabs_.find(synthRaw);
        RobloxPlatform::Studio::ScriptEditorPanel* editor = synthTab != scriptTabs_.end() ? static_cast<RobloxPlatform::Studio::ScriptEditorPanel*>(documentTabs_->widget(synthTab->second)) : nullptr;
        if (editor != nullptr && editor->textEdit() != nullptr) {
            editor->textEdit()->setPlainText(QString("local x = game.Workspace\nprint(x)"));
            const int spans = editor->highlightSpanCount();
            editor->showFindBar(false);
            editor->findEdit()->setText(QString("print"));
            const bool foundPrint = editor->findNext(false);
            editor->textEdit()->setPlainText(QString("game")); // completion probe: type '.' like a user (real key events through the editor filter)
            editor->textEdit()->moveCursor(QTextCursor::End);
            QKeyEvent dotPress(QEvent::KeyPress, Qt::Key_Period, Qt::NoModifier, QString("."));
            QKeyEvent dotRelease(QEvent::KeyRelease, Qt::Key_Period, Qt::NoModifier, QString("."));
            QApplication::sendEvent(editor->textEdit(), &dotPress);
            QApplication::sendEvent(editor->textEdit(), &dotRelease);
            const int completions = editor->completionCount();
            editor->hideCompletions();
            editor->textEdit()->setPlainText(QString("print(1)\nprint(2)"));
            const bool saved = editor->save();
            const Value* sourceValue = synthRaw->getProperty("Source");
            const bool sourceOk = saved && sourceValue != nullptr && std::holds_alternative<std::string>(*sourceValue) && std::get<std::string>(*sourceValue) == "print(1)\nprint(2)";
            const bool ideOk = spans > 0 && foundPrint && completions > 0 && sourceOk;
            logMirrored(studioFormat("script-editor ide %s lines=%d completions=%d spans=%d", ideOk ? "ok" : "FAILED", editor->textEdit()->blockCount(), completions, spans));
        }
        toggleOutputDock(); // exercise the height-managed show path in hidden selftest (log line is the proof)
    }
    if (opts_.chromeTest) {
        toggleOutputDock(); // grab must show the Output body at height (round-3 blocker 1 proof)
    }
#endif
    return true;
}

int StudioApp::run() {
    if (wantVisible_) {
        resize(kShownWidth, kShownHeight); // restore/default size under the maximization (1600x900)
        showMaximized(); // shown Studio opens maximized (hidden runs never reach here)
        applyDockWidths(); // re-assert dock widths at maximized size
        studioLog(studioFormat("window shown size=%dx%d maximized=%s", width(), height(), isMaximized() ? "true" : "false")); // actual post-show geometry snapshot (pre-exec; polish may lag)
    }
    studioLog(studioFormat("viewport loop start frames=%s timerMs=16", targetFrames_ > 0 ? studioFormat("%d", targetFrames_).c_str() : "unlimited"));
    if (playSession_ != nullptr && opts_.play) {
        playSession_->start(); // 16 ms play tick alongside the viewport timer (GL: physics only, no camera)
    }
    viewport_->start();
    (void)qApp->exec();
    viewport_->stop();
    if (playSession_ != nullptr) {
        playSession_->stop();
    }
#if defined(ROBLOX_TEST_MODES)
    bool chromeGrabbed = false;
    if (opts_.chromeTest) { // hidden grab: render() paints the chrome without show() (native viewport child may stay blank)
        QImage grab(size(), QImage::Format_ARGB32);
        grab.fill(0xFFFFFFFF);
        render(&grab);
        chromeGrabbed = grab.save("chrome_grab.png");
        unsigned nonwhite = 0;
        for (int y = 0; y < grab.height(); y += 4) {
            for (int x = 0; x < grab.width(); x += 4) {
                const QRgb px = grab.pixel(x, y);
                if (px != 0xFFFFFFFF && (px & 0xFF000000) != 0) {
                    ++nonwhite;
                }
            }
        }
        logMirrored(studioFormat("JUDE_CHROME ribbon=%d tabs=%d toolbox=%d cmdbar=%d present=%d nonwhite=%u saved=%s", ribbon_ != nullptr ? 1 : 0, documentTabs_ != nullptr ? 1 : 0, toolboxPanel_ != nullptr ? 1 : 0, commandBar_ != nullptr ? 1 : 0, viewport_->presentedFrames(), nonwhite, chromeGrabbed ? "true" : "false"));
    }
#endif

    const int presented = viewport_->presentedFrames();
    const bool failed = viewport_->frameFailed();
    std::uint8_t center[4] = {0, 0, 0, 0};
    viewport_->frame0Center(center);
    const std::string backend = viewport_->backendName();
    const int lastResult = viewport_->lastResult();
    const std::uint32_t readbackAvg = viewport_->frame0ReadbackAvg();
    viewport_->shutdownRenderers(); // while the child HWND still lives

    logMirrored(studioFormat("viewport present=%d center=%u,%u,%u,%u readbackAvg=%u backend=%s result=%d", presented, static_cast<unsigned>(center[0]), static_cast<unsigned>(center[1]), static_cast<unsigned>(center[2]), static_cast<unsigned>(center[3]), static_cast<unsigned>(readbackAvg), backend.c_str(), lastResult));
#if defined(ROBLOX_TEST_MODES)
    const bool selftestOk = !opts_.selftest || (presented >= kSelftestFrames && !failed && !viewport_->closeRequested());
    if (failed || !selftestOk || (opts_.chromeTest && !chromeGrabbed)) {
#else
    if (failed) { // Release: no selftest verdict (normal runs end on close or the hidden 300-frame cap)
#endif
        logMirrored(studioFormat("shutdown failed frames=%d", presented));
        return 1;
    }
    logMirrored(studioFormat("shutdown clean frames=%d", presented));
    return 0;
}

void StudioApp::closeEvent(QCloseEvent* event) {
    QMainWindow::closeEvent(event); // QApplication quitOnLastWindowClosed ends exec(); run() tears down after
}
