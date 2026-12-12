// ================================
// 	ROBLOX ENGINE REWRITE
//
//	PlaySession.cpp - place scripts on one VM, Runtime Character spawn + 16ms step tick.
//
//	TODOS: script events/lifecycle, character animation.
// ================================
#include "app/PlaySession.h"

#include "app/StudioApp.h"
#include "camera/StudioCamera.h"

#include "RobloxPlatform/runtime/Character.h"
#include "RobloxPlatform/runtime/DataModel.h"
#include "RobloxPlatform/scripting/LuauBindings.h"
#include "RobloxPlatform/scripting/LuauVM.h"

#include <chrono>
#include <vector>

namespace {

using RobloxPlatform::Runtime::Instance;
using RobloxPlatform::Scripting::LuauVM;
using RobloxPlatform::Scripting::installGameBindings;

constexpr int kPlayTimerMs = 16; // same cadence as the viewport timer; Character clamps dt internally

// Pre-order walk: Script/LocalScript descendants with a non-empty string Source, document order (Pia PlaceSession mirror).
void collectScriptsPreOrder(Instance* node, std::vector<Instance*>& out) {
    if (node == nullptr) {
        return;
    }
    for (const auto& child : node->children()) {
        Instance* current = child.get();
        if ((current->className() == "Script" || current->className() == "LocalScript") && !current->getString("Source").empty()) {
            out.push_back(current);
        }
        collectScriptsPreOrder(current, out);
    }
}

} // namespace

PlaySession::PlaySession(QObject* parent)
    : QObject(parent), character_(new RobloxPlatform::Runtime::Character) {
}

PlaySession::~PlaySession() {
    stop(); // timer dies before the character/workspace it steps
}

void PlaySession::setLogSink(std::function<void(const std::string&)> sink) {
    logSink_ = sink;
}

void PlaySession::logLine(const std::string& message) const {
    if (logSink_) {
        logSink_(message); // StudioApp binds logMirrored: stderr [studio] + Output panel
    } else {
        studioLog(message);
    }
}

bool PlaySession::runPlaceScripts(RobloxPlatform::Runtime::Instance* dataModel) {
    if (dataModel == nullptr) {
        return true; // no place loaded: nothing to run (spawn still builds its synthetic workspace)
    }
    std::vector<Instance*> scripts;
    collectScriptsPreOrder(dataModel, scripts);
    if (scripts.empty()) {
        return true; // Pia gate: no VM constructed when the place has no scripts
    }
    { // inner VM scope: VM closes here, before the DataModel it was bound to can die
        LuauVM vm([this](const std::string& line) {
            logLine(studioFormat("lua %s", line.c_str()));
        });
        if (!vm.isOpen()) {
            logLine("play-script vm create failed");
            return false; // non-fatal in Studio: spawn/present continue (documented vs Pia fatal VM path)
        }
        installGameBindings(vm, static_cast<RobloxPlatform::Runtime::DataModel*>(dataModel));
        for (Instance* script : scripts) {
            std::string error;
            const bool ok = vm.runString(script->getString("Source"), &error);
            const std::string displayName = script->name().empty() ? script->className() : script->name();
            if (ok) {
                logLine(studioFormat("play-script %s ok", displayName.c_str()));
            } else {
                logLine(studioFormat("play-script %s failed %s", displayName.c_str(), error.empty() ? "unknown error" : error.c_str()));
            }
        }
        vm.close();
    }
    return true;
}

bool PlaySession::spawnCharacter(RobloxPlatform::Runtime::Workspace* workspace) {
    if (!character_->buildCharacter(workspace)) {
        logLine("play character spawn failed");
        return false;
    }
    const std::size_t parts = character_->workspace() != nullptr ? character_->workspace()->parts().size() : std::size_t(0);
    played_ = true; // ribbon Play after --play must not re-run scripts or spawn a second character
    logLine(studioFormat("play character spawned parts=%zu", parts));
    return true;
}

void PlaySession::start() {
    if (timerId_ == 0) {
        lastTick_ = std::chrono::steady_clock::now();
        haveLastTick_ = true;
        timerId_ = startTimer(kPlayTimerMs);
    }
}

void PlaySession::stop() {
    if (timerId_ != 0) {
        killTimer(timerId_);
        timerId_ = 0;
    }
    haveLastTick_ = false;
}

void PlaySession::timerEvent(QTimerEvent* event) {
    if (event->timerId() != timerId_) {
        QObject::timerEvent(event);
        return;
    }
    if (character_->built()) {
        const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
        const float dt = haveLastTick_ ? static_cast<float>(std::chrono::duration<double>(now - lastTick_).count()) : 0.0f;
        lastTick_ = now;
        haveLastTick_ = true;
        character_->step(dt, StudioCamera::currentAzimuth()); // dt clamped inside Character (50 ms)
        if (character_->grounded() && !wasGrounded_ && !loggedLanding_) {
            loggedLanding_ = true; // first landing only, Studio-shaped line (Character also Core-logs its [player] line)
            const RobloxPlatform::Runtime::Vec3 origin = character_->origin();
            logLine(studioFormat("play landed y=%.3f", static_cast<double>(origin.y)));
        }
        wasGrounded_ = character_->grounded();
    }
}

void PlaySession::applyInputEvent(const RobloxPlatform::Platform::InputEvent& event) {
    character_->applyInputEvent(event); // WASD held-set + Space jump edge (Character-owned tracking)
}

bool PlaySession::built() const {
    return character_ != nullptr && character_->built();
}

bool PlaySession::characterCenter(float outCenter[3]) const {
    if (!built()) {
        return false;
    }
    const RobloxPlatform::Runtime::Vec3 origin = character_->origin();
    outCenter[0] = origin.x;
    outCenter[1] = origin.y;
    outCenter[2] = origin.z;
    return true;
}

void PlaySession::setPlayTarget(RobloxPlatform::Runtime::Instance* dataModel, RobloxPlatform::Runtime::Workspace* workspace) {
    playDataModel_ = dataModel;
    playWorkspace_ = workspace;
}

void PlaySession::setFilterSink(std::function<void(const std::string&)> sink) {
    filterSink_ = sink;
}

void PlaySession::setTabCloseHandler(std::function<void(int)> handler) {
    tabCloseHandler_ = handler;
}

void PlaySession::startPlay() {
    if (!played_) { // first Play (no --play): same order as the ctor path, scripts then spawn
        runPlaceScripts(playDataModel_);
        spawnCharacter(playWorkspace_);
    }
    StudioCamera::setPlayMode(true); // WASD/Space to character from here (fly keys resume on stop)
    start();
}

void PlaySession::stopPlay() {
    stop();
    StudioCamera::setPlayMode(false);
    logLine("play stopped");
}

bool PlaySession::runCommand(const std::string& source, RobloxPlatform::Runtime::Instance* dataModel) {
    if (dataModel == nullptr) {
        logLine("command failed no place loaded");
        return false;
    }
    bool ok = false;
    { // one-shot VM scope: startup VM is already closed, so the command bar gets a fresh bound VM per submit
        LuauVM vm([this](const std::string& line) {
            logLine(studioFormat("lua %s", line.c_str()));
        });
        if (!vm.isOpen()) {
            logLine("command vm create failed");
            return false;
        }
        installGameBindings(vm, static_cast<RobloxPlatform::Runtime::DataModel*>(dataModel));
        std::string error;
        ok = vm.runString(source, &error);
        if (ok) {
            logLine("command ok");
        } else {
            logLine(studioFormat("command failed %s", error.empty() ? "unknown error" : error.c_str()));
        }
        vm.close();
    }
    return ok;
}

void PlaySession::onPlayRequested() {
    startPlay();
}

void PlaySession::onStopRequested() {
    stopPlay();
}

void PlaySession::onTabCloseRequested(int index) {
    if (tabCloseHandler_) {
        tabCloseHandler_(index); // StudioApp script-tab handling first (may remove the tab; log line below uses index only)
    }
    logLine(studioFormat("document tab close requested index=%d (log only v1)", index));
}

void PlaySession::onFilterTextChanged(const QString& text) {
    if (filterSink_) {
        filterSink_(text.toStdString());
    }
}
