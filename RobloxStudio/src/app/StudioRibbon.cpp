// ================================
// 	ROBLOX ENGINE REWRITE
//
//	StudioRibbon.cpp - Studio ribbon bar: 7 tabs, tool groups, play/stop signals.
//
//	TODOS: dock-toggle wiring for the View group (log-only until StudioApp links toggled(bool)); Rex RibbonIcons artwork names.
// ================================
#include "app/StudioRibbon.h"

#include "app/StudioApp.h"

#include <QtGui/QAbstractButton>
#include <QtGui/QAction>
#include <QtGui/QButtonGroup>
#include <QtGui/QCheckBox>
#include <QtGui/QComboBox>
#include <QtGui/QFrame>
#include <QtGui/QGridLayout>
#include <QtGui/QHBoxLayout>
#include <QtGui/QLabel>
#include <QtGui/QMenu>
#include <QtGui/QPushButton>
#include <QtGui/QRadioButton>
#include <QtGui/QToolButton>
#include <QtGui/QVBoxLayout>

#include <algorithm>
#include <cctype>
#include <cstring>

#if defined(__has_include)
#if __has_include("app/RibbonIcons.h")
#define STUDIO_RIBBON_HAS_ICONS 1
#include "app/RibbonIcons.h"
#endif
#endif
#ifndef STUDIO_RIBBON_HAS_ICONS
#define STUDIO_RIBBON_HAS_ICONS 0
#endif

namespace {

QIcon ribbonIcon(const char* name) {
#if STUDIO_RIBBON_HAS_ICONS
    return RibbonIcons::icon(QString::fromLatin1(name)); // Rex factory (src/app/RibbonIcons.h, landed parallel): global RibbonIcons::icon(const QString&) -> QIcon
#else
    (void)name; // TODO(Rex): RibbonIcons.h absent at this build: text-only buttons until src/app/RibbonIcons.h lands via the __has_include branch above
    return QIcon();
#endif
}

std::string upperName(const std::string& name) {
    std::string out = name;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return out;
}

bool nameIn(const std::vector<std::string>& names, const std::string& name) {
    return std::find(names.begin(), names.end(), name) != names.end();
}

void setToggleText(QToolButton* button, const QString& baseText) {
    button->setText(QString(button->isChecked() ? QChar(0x2611) : QChar(0x2610)) + " " + baseText); // checkbox glyph mirrors checked state (updated on click)
}

QString toggleBaseText(QToolButton* button) {
    const QString stored = button->property("baseText").toString();
    return stored.isEmpty() ? button->text() : stored; // baseText property set by addTextToggle; glyph prefix stripped by construction
}

const char* const kTabNames[] = {"HOME", "MODEL", "TERRAIN", "TEST", "VIEW", "PLUGINS"}; // switchable tabs only; FILE is a menu button created separately at the strip left

} // namespace

StudioRibbon::StudioRibbon(QWidget* parent)
    : QWidget(parent) {
    setObjectName("StudioRibbon");
    setAutoFillBackground(true);
    setFixedHeight(120); // measured ref: 24px tab strip (#F3F3F3) + 96px white content = 120px below the title bar
    setStyleSheet("StudioRibbon { background-color: #F3F3F3; }"
                  "#tabStrip { background-color: #F3F3F3; }"
                  "#tabStrip QWidget { background-color: #F3F3F3; }"
                  "#contentRow { background-color: #FFFFFF; }"
                  "#contentRow QWidget { background-color: #FFFFFF; }"
                  "StudioRibbon QToolButton { background-color: transparent; border: 1px solid transparent; padding: 2px 3px; font-family: 'Segoe UI'; font-size: 9px; color: #222222; }"
                  "StudioRibbon QToolButton:hover { background-color: #E5F1FB; border: 1px solid #B2B2B2; }"
                  "StudioRibbon QToolButton:pressed { background-color: #CCE4F7; }"
                  "StudioRibbon QToolButton:checked { background-color: #CCE4F7; border: 1px solid #0078D7; }"
                  "#contentRow QToolButton { background-color: transparent; border: 1px solid transparent; padding: 2px 3px; font-family: 'Segoe UI'; font-size: 9px; color: #222222; }"
                  "#contentRow QToolButton:hover { background-color: #E5F1FB; border: 1px solid #B2B2B2; }"
                  "#contentRow QToolButton:pressed { background-color: #CCE4F7; }"
                  "#contentRow QToolButton:checked { background-color: #CCE4F7; border: 1px solid #0078D7; }"
                  "#contentRow QLabel { background-color: transparent; color: #3B3B3B; font-family: 'Segoe UI'; font-size: 9px; }"); // measured ref colors: #F3F3F3 strip, white content, #3B3B3B captions, Segoe UI 9px buttons

    QVBoxLayout* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    QWidget* tabStrip = new QWidget(this);
    tabStrip->setObjectName("tabStrip");
    QHBoxLayout* tabLayout = new QHBoxLayout(tabStrip);
    tabLayout->setContentsMargins(8, 2, 8, 0);
    tabLayout->setSpacing(4);
    fileButton_ = new QToolButton(tabStrip);
    fileButton_->setObjectName("fileMenuButton");
    fileButton_->setText("FILE");
    fileButton_->setToolButtonStyle(Qt::ToolButtonTextOnly);
    fileButton_->setFocusPolicy(Qt::NoFocus);
    fileButton_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    fileButton_->setStyleSheet("QToolButton { background-color: transparent; border: 1px solid transparent; border-bottom: 1px solid transparent; padding: 3px 10px 2px 10px; font-family: 'Segoe UI'; font-size: 11px; color: #000000; } QToolButton:hover { background-color: #E5F1FB; }"); // ref SystemButton: FILE opens a menu, it is not a tab page
    QMenu* fileMenu = new QMenu(fileButton_);
    fileMenu->setStyleSheet("QMenu { background-color: #FFFFFF; border: 1px solid #D4D4D4; font-family: 'Segoe UI'; font-size: 11px; padding: 2px; } QMenu::item { padding: 4px 24px 4px 12px; } QMenu::item:selected { background-color: #E5F1FB; }"); // light menu chrome
    const struct FileDef { const char* display; const char* suffix; } fileDefs[] = {{"New", "new"}, {"Open", "open"}, {"Save", "save"}, {"Save As", "saveas"}};
    for (std::size_t f = 0; f < sizeof(fileDefs) / sizeof(fileDefs[0]); ++f) {
        QAction* fileAction = fileMenu->addAction(QString::fromLatin1(fileDefs[f].display));
        fileAction->setData(QString::fromLatin1(fileDefs[f].suffix));
    }
    fileButton_->setMenu(fileMenu);
    fileButton_->setPopupMode(QToolButton::MenuButtonPopup); // clicking FILE opens the menu only; tab content never switches
    connect(fileMenu, SIGNAL(triggered(QAction*)), this, SLOT(onFileMenuTriggered(QAction*)));
    tabLayout->addWidget(fileButton_);
    const struct QatDef { const char* display; const char* suffix; const char* icon; } qatDefs[] = {{"Save", "save", "save"}, {"Undo", "undo", "undo"}, {"Redo", "redo", "redo"}};
    for (std::size_t q = 0; q < sizeof(qatDefs) / sizeof(qatDefs[0]); ++q) {
        QToolButton* qatButton = new QToolButton(tabStrip);
        qatButton->setObjectName(QString("qat_") + QString::fromLatin1(qatDefs[q].suffix));
        qatButton->setProperty("buttonClass", "qat");
        qatButton->setToolTip(QString::fromLatin1(qatDefs[q].display));
        qatButton->setIcon(ribbonIcon(qatDefs[q].icon));
        qatButton->setIconSize(QSize(16, 16));
        if (qatButton->icon().isNull()) qatButton->setText(QString::fromLatin1(qatDefs[q].display)); // text fallback until Rex batch-2 glyphs land
        qatButton->setMinimumSize(24, 20);
        qatButton->setMaximumHeight(22);
        qatButton->setFocusPolicy(Qt::NoFocus);
        qatButton->setStyleSheet("QToolButton { background-color: transparent; border: 1px solid transparent; padding: 1px 3px; font-family: 'Segoe UI'; font-size: 8px; color: #222222; } QToolButton:hover { background-color: #E5F1FB; border: 1px solid #B2B2B2; }");
        connect(qatButton, SIGNAL(clicked(bool)), this, SLOT(onToolButtonClicked())); // logs ribbon qat-<suffix>
        tabLayout->addWidget(qatButton);
    }
    QToolButton* qatMenuButton = new QToolButton(tabStrip);
    qatMenuButton->setObjectName("qat_menu");
    qatMenuButton->setProperty("buttonClass", "qat");
    qatMenuButton->setToolTip("Customize Quick Access Bar");
    qatMenuButton->setText(QString(QChar(0x25BC))); // dropdown arrow (ref customize box); click logs ribbon qat-menu, menu contents are a StudioApp seam
    qatMenuButton->setMinimumSize(18, 20);
    qatMenuButton->setMaximumHeight(22);
    qatMenuButton->setFocusPolicy(Qt::NoFocus);
    qatMenuButton->setStyleSheet("QToolButton { background-color: transparent; border: 1px solid transparent; padding: 1px 2px; font-family: 'Segoe UI'; font-size: 11px; color: #222222; } QToolButton:hover { background-color: #E5F1FB; border: 1px solid #B2B2B2; }");
    connect(qatMenuButton, SIGNAL(clicked(bool)), this, SLOT(onToolButtonClicked()));
    tabLayout->addWidget(qatMenuButton);
    tabLayout->addSpacing(6); // ref order: FILE button, QAT icons, then HOME
    for (std::size_t i = 0; i < sizeof(kTabNames) / sizeof(kTabNames[0]); ++i) {
        QPushButton* tab = new QPushButton(QString::fromLatin1(kTabNames[i]), tabStrip);
        tab->setObjectName(QString("tab_") + QString::fromLatin1(kTabNames[i]));
        tab->setFocusPolicy(Qt::NoFocus);
        tab->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        connect(tab, SIGNAL(clicked(bool)), this, SLOT(onTabButtonClicked()));
        tabLayout->addWidget(tab);
        tabNames_.push_back(kTabNames[i]);
        tabByName_[kTabNames[i]] = tab;
    }
    tabLayout->addStretch(1);
    rootLayout->addWidget(tabStrip);

    QWidget* contentRow = new QWidget(this);
    contentRow->setObjectName("contentRow");
    contentLayout_ = new QHBoxLayout(contentRow);
    contentLayout_->setContentsMargins(6, 1, 6, 2);
    contentLayout_->setSpacing(3); // separator chrome: 3px spacing + 1px line + 3px = groups pack with ~6px layout padding per side (ref ink gaps 12-22px incl. glyph insets)
    rootLayout->addWidget(contentRow);

    QWidget* row = nullptr;
    QWidget* group = nullptr;
    group = createGroup("Clipboard", "Clipboard", &row);
    addToolButton(row, "Paste", "Paste", "paste", false, true);
    QWidget* clipboardColumn = new QWidget(row);
    clipboardColumn->setObjectName("ClipboardSmallColumn");
    QVBoxLayout* clipboardLayout = new QVBoxLayout(clipboardColumn);
    clipboardLayout->setContentsMargins(0, 0, 0, 0);
    clipboardLayout->setSpacing(1);
    addSmallButton(clipboardColumn, "Copy", "Copy", "copy", false, false);
    addSmallButton(clipboardColumn, "Cut", "Cut", "cut", false, false);
    addSmallButton(clipboardColumn, "Duplicate", "Duplicate", "duplicate", false, false);
    clipboardLayout->addStretch(1);
    row->layout()->addWidget(clipboardColumn); // small stack beside big Paste (2016 grammar)
    appendGroup(group);

    group = createGroup("Tools", "Tools", &row);
    addToolButton(row, "Select", "Select", "select", false, true);
    addToolButton(row, "Move", "Move", "move", false, true);
    addToolButton(row, "Scale", "Scale", "scale", false, true);
    addToolButton(row, "Rotate", "Rotate", "rotate", false, true);
    QWidget* toolsSmallColumn = new QWidget(row);
    toolsSmallColumn->setObjectName("ToolsSmallColumn");
    QVBoxLayout* toolsSmallLayout = new QVBoxLayout(toolsSmallColumn);
    toolsSmallLayout->setContentsMargins(0, 0, 0, 0);
    toolsSmallLayout->setSpacing(1);
    addSmallButton(toolsSmallColumn, "Collisions", "Collisions", "collisions", true, true);
    addSmallButton(toolsSmallColumn, "Join", "Join", "join", true, false);
    toolsSmallLayout->addStretch(1);
    row->layout()->addWidget(toolsSmallColumn); // small checkable stack right of the big tools (2016 grammar)
    appendGroup(group);

    group = createGroup("Insert", "Insert", &row);
    QToolButton* toolboxButton = addToolButton(row, "Toolbox", "Toolbox", "toolbox", false, true);
    QMenu* toolboxMenu = new QMenu(toolboxButton);
    toolboxMenu->addAction("Part");
    toolboxMenu->addAction("Model");
    toolboxMenu->addAction("Script");
    toolboxButton->setMenu(toolboxMenu);
    toolboxButton->setPopupMode(QToolButton::MenuButtonPopup); // main click logs ribbon Toolbox; arrow opens the menu
    connect(toolboxMenu, SIGNAL(triggered(QAction*)), this, SLOT(onToolboxMenuTriggered(QAction*)));
    addToolButton(row, "Part", "Part", "part", false, true);
    appendGroup(group);

    group = createGroup("Edit", "Edit", &row);
    addToolButton(row, "Material", "Material", "material", false, true);
    addToolButton(row, "Color", "Color", "color", false, true);
    QWidget* editSmallColumn = new QWidget(row);
    editSmallColumn->setObjectName("EditSmallColumn");
    QVBoxLayout* editSmallLayout = new QVBoxLayout(editSmallColumn);
    editSmallLayout->setContentsMargins(0, 0, 0, 0);
    editSmallLayout->setSpacing(1);
    addSmallButton(editSmallColumn, "Group", "Group", "group", false, false);
    addSmallButton(editSmallColumn, "Ungroup", "Ungroup", "ungroup", false, false);
    addSmallButton(editSmallColumn, "Anchor", "Anchor", "anchor", false, false);
    editSmallLayout->addStretch(1);
    row->layout()->addWidget(editSmallColumn); // small stack beside big Material/Color (2016 grammar)
    appendGroup(group);

    group = createGroup("Terrain", "Terrain", &row);
    QWidget* terrainColumn1 = new QWidget(row);
    terrainColumn1->setObjectName("TerrainSmallColumn1");
    QVBoxLayout* terrainLayout1 = new QVBoxLayout(terrainColumn1);
    terrainLayout1->setContentsMargins(0, 0, 0, 0);
    terrainLayout1->setSpacing(1);
    addSmallButton(terrainColumn1, "Generate", "Generate", "generate", false, false);
    addSmallButton(terrainColumn1, "Add", "Add", "add", false, false);
    addSmallButton(terrainColumn1, "Paint", "Paint", "paint", false, false);
    terrainLayout1->addStretch(1);
    row->layout()->addWidget(terrainColumn1);
    QWidget* terrainColumn2 = new QWidget(row);
    terrainColumn2->setObjectName("TerrainSmallColumn2");
    QVBoxLayout* terrainLayout2 = new QVBoxLayout(terrainColumn2);
    terrainLayout2->setContentsMargins(0, 0, 0, 0);
    terrainLayout2->setSpacing(1);
    addSmallButton(terrainColumn2, "Grow", "Grow", "grow", false, false);
    addSmallButton(terrainColumn2, "Erode", "Erode", "erode", false, false);
    addSmallButton(terrainColumn2, "Smooth", "Smooth", "smooth", false, false);
    terrainLayout2->addStretch(1);
    row->layout()->addWidget(terrainColumn2); // HOME Terrain = all small, 2-col x 3-row (2016 grammar)
    appendGroup(group);

    group = createGroup("Test", "Test", &row);
    QToolButton* playButton = addToolButton(row, "Play", "Play", "play", false, false);
    playButton->setMinimumWidth(54);
    connect(playButton, SIGNAL(clicked(bool)), SIGNAL(playRequested())); // signal-to-signal: Play emits playRequested, never logs
    QToolButton* stopButton = addToolButton(row, "Stop", "Stop", "stop", false, false);
    stopButton->setMinimumWidth(54);
    connect(stopButton, SIGNAL(clicked(bool)), SIGNAL(stopRequested())); // signal-to-signal: Stop emits stopRequested, never logs
    appendGroup(group);

    group = createGroup("ModelTools", "Tools", &row);
    addToolButton(row, "Select", "Select", "select", false, true);
    addToolButton(row, "Move", "Move", "move", false, true);
    addToolButton(row, "Scale", "Scale", "scale", false, true);
    addToolButton(row, "Rotate", "Rotate", "rotate", false, true);
    addToolButton(row, "Transform", "Transform", "transform", false, true);
    QWidget* modelSmallColumn = new QWidget(row);
    modelSmallColumn->setObjectName("ModelToolsSmallColumn");
    QVBoxLayout* modelSmallLayout = new QVBoxLayout(modelSmallColumn);
    modelSmallLayout->setContentsMargins(0, 0, 0, 0);
    modelSmallLayout->setSpacing(1);
    QToolButton* lockButton = addSmallButton(modelSmallColumn, "Lock", "Lock", "lock", false, false);
    QMenu* lockMenu = new QMenu(lockButton);
    lockMenu->addAction("Lock");
    lockMenu->addAction("Unlock");
    lockButton->setMenu(lockMenu);
    lockButton->setPopupMode(QToolButton::MenuButtonPopup); // main click logs ribbon Lock; arrow opens the menu
    connect(lockMenu, SIGNAL(triggered(QAction*)), this, SLOT(onLockMenuTriggered(QAction*)));
    addSmallButton(modelSmallColumn, "Collisions", "Collisions", "collisions", true, true);
    addSmallButton(modelSmallColumn, "Join", "Join", "join", true, false);
    modelSmallLayout->addStretch(1);
    row->layout()->addWidget(modelSmallColumn); // Lock/Collisions/Join small stack right of big Transform (2016 grammar)
    QWidget* modelRadioColumn = new QWidget(row);
    modelRadioColumn->setObjectName("ModelStudRadioColumn");
    QVBoxLayout* modelRadioLayout = new QVBoxLayout(modelRadioColumn);
    modelRadioLayout->setContentsMargins(0, 0, 0, 0);
    modelRadioLayout->setSpacing(1);
    modelStudGroup_ = new QButtonGroup(modelRadioColumn);
    addStudRadio(modelRadioColumn, modelStudGroup_, "1 Stud", "Stud1", true);
    addStudRadio(modelRadioColumn, modelStudGroup_, "1/5th Stud", "Stud15", false);
    addStudRadio(modelRadioColumn, modelStudGroup_, "Off", "StudOff", false);
    modelRadioLayout->addStretch(1);
    row->layout()->addWidget(modelRadioColumn); // stud radio column beside the small stack
    appendGroup(group);

    group = createGroup("Parts", "Parts", &row);
    addToolButton(row, "Part", "Part", "part", false, true);
    addToolButton(row, "Material", "Material", "material", false, true);
    addToolButton(row, "Color", "Color", "color", false, true);
    addToolButton(row, "Surface", "Surface", "surface", false, true);
    QWidget* partsSmallColumn = new QWidget(row);
    partsSmallColumn->setObjectName("PartsSmallColumn");
    QVBoxLayout* partsSmallLayout = new QVBoxLayout(partsSmallColumn);
    partsSmallLayout->setContentsMargins(0, 0, 0, 0);
    partsSmallLayout->setSpacing(1);
    addSmallButton(partsSmallColumn, "Group", "Group", "group", false, false);
    addSmallButton(partsSmallColumn, "Ungroup", "Ungroup", "ungroup", false, false);
    addSmallButton(partsSmallColumn, "Anchor", "Anchor", "anchor", false, false);
    partsSmallLayout->addStretch(1);
    row->layout()->addWidget(partsSmallColumn); // ref 02: Group/Ungroup/Anchor smalls right of Surface inside Parts (REVIEW2 major, was deferred in #77)
    appendGroup(group);

    group = createGroup("SolidModeling", "Solid Modeling", &row);
    addToolButton(row, "Union", "Union", "union", false, true);
    addToolButton(row, "Negate", "Negate", "negate", false, true);
    addToolButton(row, "Separate", "Separate", "separate", false, true);
    appendGroup(group);

    group = createGroup("Gameplay", "Gameplay", &row);
    addToolButton(row, "Effects", "Effects", "effects", false, true);
    addToolButton(row, "Spawn", "Spawn", "spawn", false, true);
    appendGroup(group);

    group = createGroup("Advanced", "Advanced", &row);
    QToolButton* advancedObjectsButton = addToolButton(row, "Advanced Objects", "AdvancedObjects", "advanced", false, true); // Rex batch-2 glyph name is "advanced"
    advancedObjectsButton->setMinimumWidth(88);
    addToolButton(row, "Model", "Model", "model", false, true);
    addToolButton(row, "Service", "Service", "service", false, true);
    appendGroup(group);
    QWidget* scriptRow = new QWidget(group);
    scriptRow->setObjectName("AdvancedScriptRow");
    QHBoxLayout* scriptLayout = new QHBoxLayout(scriptRow);
    scriptLayout->setContentsMargins(0, 0, 0, 0);
    scriptLayout->setSpacing(4);
    addTextToggle(scriptRow, "Script", "Script", false, false);
    addTextToggle(scriptRow, "LocalScript", "LocalScript", false, false);
    addTextToggle(scriptRow, "ModuleScript", "ModuleScript", false, false);
    scriptLayout->addStretch(1);
    static_cast<QVBoxLayout*>(group->layout())->insertWidget(1, scriptRow);

    group = createGroup("TerrainTab", "Terrain", &row);
    addToolButton(row, "Generator", "Generator", "generator", false, true);
    addToolButton(row, "Builder", "Builder", "builder", false, true);
    addToolButton(row, "Remover", "Remover", "remover", false, true);
    QToolButton* elevationButton = addToolButton(row, "Elevation Adjuster", "ElevationAdjuster", "elevation", false, true); // Rex batch-2 glyph name is "elevation"
    elevationButton->setMinimumWidth(92);
    addToolButton(row, "Brush", "Brush", "brush", false, true);
    addToolButton(row, "Crater", "Crater", "crater", false, true);
    addToolButton(row, "Roads", "Roads", "roads", false, true);
    QToolButton* materialBrushButton = addToolButton(row, "Material Brush", "MaterialBrush", "materialbrush", false, true);
    materialBrushButton->setMinimumWidth(84);
    addToolButton(row, "Stamper", "Stamper", "stamper", false, true);
    addToolButton(row, "Flood Fill", "FloodFill", "floodfill", false, true);
    QToolButton* convertSmoothButton = addToolButton(row, "Convert To Smooth", "ConvertToSmooth", "converttosmooth", false, true);
    convertSmoothButton->setMinimumWidth(96);
    appendGroup(group);

    group = createGroup("Simulation", "Simulation", &row);
    QToolButton* simPlayButton = addToolButton(row, "Play", "Play", "play", false, false);
    simPlayButton->setMinimumWidth(54);
    connect(simPlayButton, SIGNAL(clicked(bool)), SIGNAL(playRequested())); // signal-to-signal: emits playRequested, never logs
    QToolButton* runScriptButton = addToolButton(row, "Run Script", "RunScript", "runscript", false, true);
    runScriptButton->setMinimumWidth(66);
    simPauseButton_ = addToolButton(row, "Pause", "Pause", "pause", false, false);
    simPauseButton_->setMinimumWidth(54);
    simPauseButton_->setEnabled(false); // greyed in ref: inert until StudioApp calls setSimulationPlaying(true); PlaySession::onPlayRequested/onStopRequested slots exist (Jude), no auto-enable here
    simStopButton_ = addToolButton(row, "Stop", "Stop", "stop", false, false);
    simStopButton_->setMinimumWidth(54);
    simStopButton_->setEnabled(false); // greyed in ref: same seam as Pause; signal stays wired so enabling on play fires stopRequested
    connect(simStopButton_, SIGNAL(clicked(bool)), SIGNAL(stopRequested())); // signal-to-signal: emits stopRequested once enabled, never logs
    appendGroup(group);

    group = createGroup("ClientsServers", "Clients and Servers", &row);
    addSmallButton(row, "Pair Test Device", "PairTestDevice", "pairdevice", false, false);
    addSmallButton(row, "Start", "Start", "startservers", false, false);
    addSmallButton(row, "Cleanup", "Cleanup", "cleanup", false, false); // small beside-icon row (2016 grammar); clientRow below keeps Server + combo
    appendGroup(group);
    QWidget* clientRow = new QWidget(group);
    clientRow->setObjectName("ClientsServersRow");
    QHBoxLayout* clientLayout = new QHBoxLayout(clientRow);
    clientLayout->setContentsMargins(0, 0, 0, 0);
    clientLayout->setSpacing(6);
    QCheckBox* serverCheck = new QCheckBox("Server", clientRow);
    serverCheck->setObjectName("check_Server");
    serverCheck->setChecked(true);
    serverCheck->setStyleSheet("QCheckBox { font-family: 'Segoe UI'; font-size: 11px; background-color: transparent; color: #222222; }");
    connect(serverCheck, SIGNAL(clicked(bool)), this, SLOT(onToolButtonClicked())); // logs ribbon Server
    clientLayout->addWidget(serverCheck);
    QComboBox* playerCombo = new QComboBox(clientRow);
    playerCombo->setObjectName("playerCountCombo");
    playerCombo->addItem("1 Player");
    playerCombo->addItem("2 Players");
    playerCombo->addItem("3 Players");
    playerCombo->addItem("4 Players");
    playerCombo->setMaximumHeight(20);
    playerCombo->setStyleSheet("QComboBox { font-family: 'Segoe UI'; font-size: 9px; padding: 1px 4px; }");
    connect(playerCombo, SIGNAL(currentIndexChanged(int)), this, SLOT(onPlayerCountChanged(int)));
    clientLayout->addWidget(playerCombo);
    clientLayout->addStretch(1);
    static_cast<QVBoxLayout*>(group->layout())->insertWidget(1, clientRow);

    group = createGroup("Emulation", "Emulation", &row);
    QToolButton* chooseDeviceButton = addToolButton(row, "Choose Device", "ChooseDevice", "choosedevice", false, true);
    chooseDeviceButton->setMinimumWidth(76);
    appendGroup(group);

    group = createGroup("Audio", "Audio", &row);
    addToolButton(row, "Mute", "Mute", "mute", true, true); // checkable main tool, logs ribbon Mute
    appendGroup(group);

    group = createGroup("Show", "Show", &row);
    QToolButton* explorerBigButton = addToolButton(row, "Explorer", "Explorer", "explorer", true, true);
    explorerBigButton->setChecked(true); // big left column (ref 06): pressed look mirrors the docked Explorer, log-only until wired
    QToolButton* propertiesBigButton = addToolButton(row, "Properties", "Properties", "properties", true, true);
    propertiesBigButton->setChecked(true); // big left column (ref 06): pressed look mirrors the docked Properties, log-only until wired
    QWidget* showColumns[6] = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
    QVBoxLayout* showColumnLayouts[6] = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
    for (int c = 0; c < 6; ++c) {
        showColumns[c] = new QWidget(row);
        showColumns[c]->setObjectName(QString("ShowSmallColumn") + QString::number(c));
        showColumnLayouts[c] = new QVBoxLayout(showColumns[c]);
        showColumnLayouts[c]->setContentsMargins(0, 0, 0, 0);
        showColumnLayouts[c]->setSpacing(1);
        row->layout()->addWidget(showColumns[c]);
    }
    const struct ShowSmallDef { const char* display; const char* logName; const char* icon; int column; bool checked; } showSmallDefs[] = {{"Start Page", "StartPage", "startpage", 0, false}, {"Game Explorer", "GameExplorer", "gameexplorer", 0, false}, {"Toolbox", "Toolbox", "toolbox", 0, true}, {"Context Help", "ContextHelp", "contexthelp", 1, false}, {"Object Browser", "ObjectBrowser", "objectbrowser", 1, false}, {"Output", "Output", "output", 2, false}, {"Script Analysis", "ScriptAnalysis", "scriptanalysis", 2, false}, {"Command Bar", "CommandBar", "commandbar", 2, true}, {"Breakpoints", "Breakpoints", "breakpoints", 3, false}, {"Call Stack", "CallStack", "callstack", 3, false}, {"Watch", "Watch", "watch", 3, false}, {"Diagnostics", "Diagnostics", "diagnostics", 4, false}, {"Task Scheduler", "TaskScheduler", "taskscheduler", 4, false}, {"Script Performance", "ScriptPerformance", "scriptperformance", 4, false}, {"Find Results", "FindResults", "findresults", 5, false}, {"Team Create", "TeamCreate", "teamcreate", 5, false}};
    for (std::size_t i = 0; i < sizeof(showSmallDefs) / sizeof(showSmallDefs[0]); ++i) {
        QToolButton* showButton = addSmallButton(showColumns[showSmallDefs[i].column], showSmallDefs[i].display, showSmallDefs[i].logName, showSmallDefs[i].icon, false, false);
        showButton->setCheckable(true);
        showButton->setChecked(showSmallDefs[i].checked); // ref pressed: Toolbox + Command Bar on, the rest off (contexthelp/objectbrowser have no Rex glyph yet: text-only smalls)
    }
    for (int c = 0; c < 6; ++c) showColumnLayouts[c]->addStretch(1);
    appendGroup(group); // Show = 2 big + 16 small icon-left toggles in 6 columns (ref 06 + XML order)

    group = createGroup("Actions", "Actions", &row);
    addToolButton(row, "Display Axis", "DisplayAxis", "displayaxis", false, true);
    addToolButton(row, "Full Screen", "FullScreen", "fullscreen", false, true);
    QToolButton* screenShotButton = addToolButton(row, "Screen Shot", "ScreenShot", "screenshot", false, true);
    screenShotButton->setMinimumWidth(72);
    QToolButton* videoRecordButton = addToolButton(row, "Video Record", "VideoRecord", "videorecord", false, true);
    videoRecordButton->setMinimumWidth(76);
    appendGroup(group);

    group = createGroup("Settings", "Settings", &row);
    QWidget* settingsRadioColumn = new QWidget(row);
    settingsRadioColumn->setObjectName("SettingsRadioColumn");
    QVBoxLayout* settingsRadioLayout = new QVBoxLayout(settingsRadioColumn);
    settingsRadioLayout->setContentsMargins(0, 0, 0, 0);
    settingsRadioLayout->setSpacing(1);
    viewStudGroup_ = new QButtonGroup(settingsRadioColumn);
    addStudRadio(settingsRadioColumn, viewStudGroup_, "2 Studs", "ViewStud2", false);
    addStudRadio(settingsRadioColumn, viewStudGroup_, "4 Studs", "ViewStud4", true);
    addStudRadio(settingsRadioColumn, viewStudGroup_, "16 Studs", "ViewStud16", false);
    settingsRadioLayout->addStretch(1);
    row->layout()->addWidget(settingsRadioColumn); // stud radios stacked column (ref 06)
    addToolButton(row, "Show Grid", "ShowGrid", "showgrid", false, true);
    QToolButton* switchWindowsButton = addToolButton(row, "Switch Windows", "SwitchWindows", "switchwindows", false, true);
    switchWindowsButton->setMinimumWidth(76);
    appendGroup(group);

    group = createGroup("Stats", "Stats", &row);
    QWidget* statsColumn1 = new QWidget(row);
    statsColumn1->setObjectName("StatsSmallColumn1");
    QVBoxLayout* statsLayout1 = new QVBoxLayout(statsColumn1);
    statsLayout1->setContentsMargins(0, 0, 0, 0);
    statsLayout1->setSpacing(1);
    addSmallButton(statsColumn1, "Stats", "Stats", "stats", false, false);
    addSmallButton(statsColumn1, "Render", "Render", "render", false, false);
    addSmallButton(statsColumn1, "Physics", "Physics", "physics", false, false);
    statsLayout1->addStretch(1);
    row->layout()->addWidget(statsColumn1);
    QWidget* statsColumn2 = new QWidget(row);
    statsColumn2->setObjectName("StatsSmallColumn2");
    QVBoxLayout* statsLayout2 = new QVBoxLayout(statsColumn2);
    statsLayout2->setContentsMargins(0, 0, 0, 0);
    statsLayout2->setSpacing(1);
    addSmallButton(statsColumn2, "Network", "Network", "network", false, false); // Network and Summary are separate smalls (XML :357-358), not one merged button
    addSmallButton(statsColumn2, "Summary", "Summary", "summary", false, false);
    statsLayout2->addStretch(1);
    row->layout()->addWidget(statsColumn2);
    addToolButton(row, "Clear", "Clear", "clear", false, true); // big red-circle Delete glyph (ref 06)
    appendGroup(group);

    group = createGroup("PluginsTools", "Tools", &row);
    QToolButton* managePluginsButton = addToolButton(row, "Manage\nPlugins", "ManagePlugins", "manageplugins", false, true);
    managePluginsButton->setMinimumWidth(52);
    managePluginsButton->setMaximumHeight(64); // narrow 2-line label like ref 07 (text bbox ~27x24px)
    QToolButton* pluginsFolderButton = addToolButton(row, "Plugins\nFolder", "PluginsFolder", "pluginsfolder", false, true);
    pluginsFolderButton->setMinimumWidth(52);
    pluginsFolderButton->setMaximumHeight(64);
    appendGroup(group); // PLUGINS = only these two big buttons (ref 07 + XML :366-369)
    contentLayout_->addStretch(1);

    activeTabIndex_ = 0; // HOME
    applyActiveTab();
}

StudioRibbon::~StudioRibbon() {
}

void StudioRibbon::setLogger(const std::function<void(const std::string&)>& logger) {
    logger_ = logger;
}

std::string StudioRibbon::activeTab() const {
    return tabNames_.empty() ? std::string() : tabNames_[static_cast<std::size_t>(activeTabIndex_)];
}

void StudioRibbon::setActiveTab(const std::string& tabName) {
    if (upperName(tabName) == "FILE") return; // FILE is a menu button: safe no-op, current tab content stays (documented API)
    const std::string upper = upperName(tabName);
    for (std::size_t i = 0; i < tabNames_.size(); ++i) {
        if (tabNames_[i] == upper) {
            activeTabIndex_ = static_cast<int>(i);
            applyActiveTab();
            return;
        }
    }
}

int StudioRibbon::visibleGroupCount() const {
    int count = 0;
    for (std::size_t i = 0; i < groupOrder_.size(); ++i) {
        if (groupVisible(groupOrder_[i])) ++count;
    }
    return count;
}

bool StudioRibbon::groupVisible(const std::string& groupName) const {
    std::map<std::string, QWidget*>::const_iterator it = groupByName_.find(groupName);
    return it != groupByName_.end() && !it->second->isHidden();
}

bool StudioRibbon::toolToggleChecked(const std::string& toolName) const {
    std::map<std::string, QToolButton*>::const_iterator it = toolByName_.find(toolName);
    return it != toolByName_.end() && it->second->isChecked();
}

QToolButton* StudioRibbon::toolButton(const std::string& toolName) const {
    std::map<std::string, QToolButton*>::const_iterator it = toolByName_.find(toolName);
    return it == toolByName_.end() ? nullptr : it->second;
}

QPushButton* StudioRibbon::tabButton(const std::string& tabName) const {
    std::map<std::string, QPushButton*>::const_iterator it = tabByName_.find(upperName(tabName));
    return it == tabByName_.end() ? nullptr : it->second;
}

void StudioRibbon::onToolButtonClicked() {
    QAbstractButton* button = qobject_cast<QAbstractButton*>(sender());
    if (button == nullptr) return;
    const std::string objectName = button->objectName().toStdString();
    std::string prefix;
    bool isQat = false;
    if (objectName.compare(0, 5, "tool_") == 0) prefix = "tool_";
    else if (objectName.compare(0, 6, "radio_") == 0) prefix = "radio_";
    else if (objectName.compare(0, 6, "check_") == 0) prefix = "check_";
    else if (objectName.compare(0, 4, "qat_") == 0) { prefix = "qat_"; isQat = true; }
    else return;
    const std::string toolName = objectName.substr(prefix.size());
    logTool(isQat ? "ribbon qat-" + toolName : "ribbon " + toolName);
    QToolButton* toolButtonWidget = qobject_cast<QToolButton*>(button);
    if (toolButtonWidget != nullptr && toolButtonWidget->isCheckable() && toolButtonWidget->toolButtonStyle() == Qt::ToolButtonTextOnly) {
        setToggleText(toolButtonWidget, toggleBaseText(toolButtonWidget)); // glyph already flipped with isChecked() on click
    }
}

void StudioRibbon::onTabButtonClicked() {
    QPushButton* button = qobject_cast<QPushButton*>(sender());
    if (button == nullptr) return;
    const std::string objectName = button->objectName().toStdString();
    const std::string prefix = "tab_";
    if (objectName.compare(0, prefix.size(), prefix) != 0) return;
    setActiveTab(objectName.substr(prefix.size()));
}

void StudioRibbon::onToolboxMenuTriggered(QAction* action) {
    if (action == nullptr) return;
    logTool("ribbon Toolbox/" + action->text().toStdString()); // menu item text is one word: Part, Model, or Script
}

void StudioRibbon::onLockMenuTriggered(QAction* action) {
    if (action == nullptr) return;
    logTool("ribbon Lock/" + action->text().toStdString()); // menu item text is one word: Lock or Unlock
}

void StudioRibbon::setSimulationPlaying(bool playing) {
    if (simPauseButton_ != nullptr) simPauseButton_->setEnabled(playing);
    if (simStopButton_ != nullptr) simStopButton_->setEnabled(playing); // StudioApp seam: call true from the play path (PlaySession::onPlayRequested), false on stop
}

void StudioRibbon::onFileMenuTriggered(QAction* action) {
    if (action == nullptr) return;
    logTool("ribbon file-" + action->data().toString().toStdString()); // action data suffix: new/open/save/saveas
}

void StudioRibbon::onPlayerCountChanged(int index) {
    (void)index;
    QComboBox* combo = qobject_cast<QComboBox*>(sender());
    if (combo == nullptr) return;
    QString itemText = combo->currentText();
    itemText.remove(' ');
    logTool("ribbon PlayerCount/" + itemText.toStdString()); // e.g. ribbon PlayerCount/2Players
}

QWidget* StudioRibbon::createGroup(const std::string& key, const std::string& caption, QWidget** buttonsRowOut) {
    QWidget* group = new QWidget(this);
    group->setObjectName(QString("group_") + QString::fromStdString(key));
    group->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred); // fixed at natural width: box layout cannot inflate group boxes (the Terrain->Test gap); leftover goes to the trailing stretch only
    QVBoxLayout* layout = new QVBoxLayout(group);
    layout->setContentsMargins(0, 0, 0, 8); // caption lifted ~8px above the group bottom (ref caption text ends ~11px above ribbon bottom)
    layout->setSpacing(1);
    QWidget* buttonsRow = new QWidget(group);
    buttonsRow->setObjectName(QString::fromStdString(key) + "ButtonsRow");
    QHBoxLayout* rowLayout = new QHBoxLayout(buttonsRow);
    rowLayout->setContentsMargins(0, 0, 0, 0);
    rowLayout->setSpacing(2);
    rowLayout->setAlignment(Qt::AlignTop); // big/small buttons share the top baseline like ref
    layout->addWidget(buttonsRow);
    layout->addStretch(1);
    QLabel* captionLabel = new QLabel(QString::fromStdString(caption), group);
    captionLabel->setObjectName(QString("groupCaption_") + QString::fromStdString(key));
    captionLabel->setAlignment(Qt::AlignCenter);
    layout->addWidget(captionLabel);
    if (buttonsRowOut != nullptr) *buttonsRowOut = buttonsRow;
    groupByName_[key] = group;
    groupOrder_.push_back(key);
    return group;
}

QToolButton* StudioRibbon::addToolButton(QWidget* buttonsRow, const char* displayText, const char* logName, const char* iconName, bool checkable, bool logClicks) {
    QToolButton* button = new QToolButton(buttonsRow);
    button->setObjectName(QString("tool_") + QString::fromLatin1(logName));
    button->setProperty("buttonClass", "big");
    button->setText(QString::fromLatin1(displayText));
    button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    button->setIcon(ribbonIcon(iconName));
    button->setIconSize(QSize(32, 32)); // chunky 2016 glyphs (Rex 24px pixmaps scale up in the button painter)
    button->setCheckable(checkable);
    button->setMinimumSize(54, 52); // ref big-button pitch ~48-54px: 54 keeps the 32px icon inset at 11px (60 gave 14px and inflated ink gaps)
    button->setMaximumHeight(52); // icon32+text block is ~49px: 52 fits without clipping (50 proven clipping); top alignment carries the baseline
    button->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    button->setFocusPolicy(Qt::NoFocus);
    static_cast<QHBoxLayout*>(buttonsRow->layout())->addWidget(button, 0, Qt::AlignTop);
    if (logClicks) connect(button, SIGNAL(clicked(bool)), this, SLOT(onToolButtonClicked()));
    if (toolByName_.find(logName) == toolByName_.end()) toolByName_[logName] = button; // first registration wins: duplicate names on other tabs (Select, Play, ...) keep the HOME instance
    return button;
}

QToolButton* StudioRibbon::addSmallButton(QWidget* container, const char* displayText, const char* logName, const char* iconName, bool checkable, bool checked) {
    QToolButton* button = new QToolButton(container);
    button->setObjectName(QString("tool_") + QString::fromLatin1(logName));
    button->setProperty("buttonClass", "small");
    button->setProperty("baseText", QString::fromLatin1(displayText));
    button->setCheckable(checkable);
    button->setChecked(checked);
    button->setFocusPolicy(Qt::NoFocus);
    button->setMinimumHeight(18);
    button->setMaximumHeight(22);
    button->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    const int textWidth = static_cast<int>(std::strlen(displayText)) * 5 + 10;
    if (checkable) {
        button->setToolButtonStyle(Qt::ToolButtonTextOnly); // checkbox glyph replaces the icon (ref Collisions/Join smalls)
        button->setStyleSheet("QToolButton { font-family: 'Segoe UI'; font-size: 9px; background-color: transparent; border: none; padding: 0px 2px; color: #222222; } QToolButton:hover { background-color: #E5F1FB; border: none; } QToolButton:checked { background-color: transparent; border: none; font-weight: bold; color: #0078D7; }");
        button->setMinimumWidth(textWidth + 16);
        setToggleText(button, QString::fromLatin1(displayText));
    } else {
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        button->setIcon(ribbonIcon(iconName));
        button->setIconSize(QSize(16, 16));
        button->setText(QString::fromLatin1(displayText));
        button->setStyleSheet("QToolButton { font-family: 'Segoe UI'; font-size: 9px; background-color: transparent; border: 1px solid transparent; padding: 1px 3px; color: #222222; } QToolButton:hover { background-color: #E5F1FB; border: 1px solid #B2B2B2; } QToolButton:pressed { background-color: #CCE4F7; } QToolButton:checked { background-color: #E5E5E5; border: 1px solid #B8B8B8; font-weight: bold; }"); // :checked grey pressed look for Show toggles enabled by the caller after creation
        button->setMinimumWidth(textWidth + 18);
    }
    connect(button, SIGNAL(clicked(bool)), this, SLOT(onToolButtonClicked()));
    container->layout()->addWidget(button);
    if (toolByName_.find(logName) == toolByName_.end()) toolByName_[logName] = button;
    return button;
}

QToolButton* StudioRibbon::addTextToggle(QWidget* row, const char* displayText, const char* logName, bool checkable, bool checked) {
    QToolButton* button = new QToolButton(row);
    button->setObjectName(QString("tool_") + QString::fromLatin1(logName));
    button->setProperty("buttonClass", "small");
    button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    button->setCheckable(checkable);
    button->setChecked(checked);
    button->setProperty("baseText", QString::fromLatin1(displayText));
    button->setStyleSheet("QToolButton { font-family: 'Segoe UI'; font-size: 11px; background-color: transparent; border: none; padding: 0px 2px; color: #222222; } QToolButton:hover { background-color: transparent; border: none; color: #000000; } QToolButton:checked { background-color: transparent; border: none; font-weight: bold; color: #0078D7; }"); // flat small text button, no floating box
    const int textWidth = static_cast<int>(std::strlen(displayText)) * 6 + (checkable ? 30 : 16);
    button->setMinimumSize(textWidth, 16);
    button->setMaximumHeight(18);
    button->setFocusPolicy(Qt::NoFocus);
    if (checkable) setToggleText(button, QString::fromLatin1(displayText));
    else button->setText(QString::fromLatin1(displayText));
    connect(button, SIGNAL(clicked(bool)), this, SLOT(onToolButtonClicked()));
    row->layout()->addWidget(button);
    if (toolByName_.find(logName) == toolByName_.end()) toolByName_[logName] = button;
    return button;
}

QRadioButton* StudioRibbon::addStudRadio(QWidget* row, QButtonGroup* group, const char* displayText, const char* logName, bool checked) {
    QRadioButton* radio = new QRadioButton(QString::fromLatin1(displayText), row);
    radio->setObjectName(QString("radio_") + QString::fromLatin1(logName));
    radio->setStyleSheet("QRadioButton { font-family: 'Segoe UI'; font-size: 11px; background-color: transparent; color: #222222; }");
    radio->setFocusPolicy(Qt::NoFocus);
    radio->setMinimumHeight(16);
    radio->setMaximumHeight(18);
    group->addButton(radio);
    radio->setChecked(checked); // exclusive group keeps exactly the checked one (MODEL 1 Stud / VIEW 4 Studs at construct)
    connect(radio, SIGNAL(clicked(bool)), this, SLOT(onToolButtonClicked()));
    row->layout()->addWidget(radio);
    return radio;
}

void StudioRibbon::appendGroup(QWidget* group) {
    if (contentLayout_->count() > 0) {
        QFrame* separator = new QFrame(this);
        separator->setObjectName(QString("separator_") + QString::number(static_cast<int>(separators_.size())));
        separator->setFrameShape(QFrame::VLine);
        separator->setFrameShadow(QFrame::Plain);
        separator->setFixedWidth(1);
        separator->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding); // 1px line spanning the full content-row height
        separator->setStyleSheet("QFrame { background-color: #D4D4D4; border: none; }"); // measured ref separator color
        contentLayout_->addWidget(separator, 0); // stretch 0: separators/groups pack at natural width, leftover goes to the single trailing stretch only
        separators_.push_back(separator);
    }
    contentLayout_->addWidget(group, 0); // stretch 0 (default would be 1 and inflate every group box with slack gaps between ink)
}

void StudioRibbon::applyActiveTab() {
    const std::string tab = activeTab();
    std::vector<std::string> visible;
    if (tab == "HOME") {
        visible.push_back("Clipboard");
        visible.push_back("Tools");
        visible.push_back("Insert");
        visible.push_back("Edit");
        visible.push_back("Terrain");
        visible.push_back("Test");
    } else if (tab == "MODEL") {
        visible.push_back("ModelTools");
        visible.push_back("Parts");
        visible.push_back("SolidModeling");
        visible.push_back("Gameplay");
        visible.push_back("Advanced");
    } else if (tab == "TERRAIN") {
        visible.push_back("TerrainTab");
    } else if (tab == "TEST") {
        visible.push_back("Simulation");
        visible.push_back("ClientsServers");
        visible.push_back("Emulation");
        visible.push_back("Audio");
    } else if (tab == "VIEW") {
        visible.push_back("Show");
        visible.push_back("Actions");
        visible.push_back("Settings");
        visible.push_back("Stats");
    } else if (tab == "PLUGINS") {
        visible.push_back("PluginsTools");
    }
    for (std::size_t i = 0; i < groupOrder_.size(); ++i) {
        std::map<std::string, QWidget*>::iterator it = groupByName_.find(groupOrder_[i]);
        if (it != groupByName_.end()) it->second->setVisible(nameIn(visible, groupOrder_[i]));
    }
    refreshSeparators();
    for (std::size_t i = 0; i < tabNames_.size(); ++i) {
        QPushButton* tabButtonWidget = tabByName_[tabNames_[i]];
        if (static_cast<int>(i) == activeTabIndex_) {
            tabButtonWidget->setStyleSheet("QPushButton { background-color: #FFFFFF; border: 1px solid #D4D4D4; border-bottom: 1px solid #FFFFFF; padding: 3px 10px 2px 10px; font-family: 'Segoe UI'; font-size: 11px; font-weight: bold; color: #0078D7; }"); // measured ref active card: white, #D4D4D4 sides, white bottom merging into content, BLUE text (no blue bottom rule)
        } else {
            tabButtonWidget->setStyleSheet("QPushButton { background-color: transparent; border: 1px solid transparent; border-bottom: 1px solid transparent; padding: 3px 10px 2px 10px; font-family: 'Segoe UI'; font-size: 11px; color: #000000; } QPushButton:hover { background-color: #E5F1FB; }");
        }
    }
    if (contentLayout_ != nullptr) contentLayout_->activate();
    updateGeometry();
}

void StudioRibbon::refreshSeparators() {
    for (std::size_t i = 0; i < separators_.size() && i + 1 < groupOrder_.size(); ++i) {
        separators_[i]->setVisible(groupVisible(groupOrder_[i]) && groupVisible(groupOrder_[i + 1]));
    }
}

void StudioRibbon::logTool(const std::string& message) const {
    if (logger_) {
        logger_(message);
    } else {
        studioLog(message);
    }
}
