// ================================
// 	ROBLOX ENGINE REWRITE
//
//	PlaySession.h - Studio Play mode: place scripts on one VM + Runtime Character spawn/step.
//
//	TODOS: script events/lifecycle, character animation.
// ================================
#pragma once

#include "RobloxPlatform/platform/Input.h"

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QTimerEvent>

#include <chrono>
#include <functional>
#include <memory>
#include <string>

namespace RobloxPlatform {
namespace Runtime {
class Character;
class Instance;
class Workspace;
} // namespace Runtime
} // namespace RobloxPlatform

// Play session (Studio-owned copy of Pia PlaceSession logic + Runtime Character host); chrome signals land here.
class PlaySession : public QObject {
    Q_OBJECT
public:
    explicit PlaySession(QObject* parent = 0);
    ~PlaySession();

    // Log sink for [studio] lines (StudioApp binds logMirrored); unset = studioLog direct.
    void setLogSink(std::function<void(const std::string&)> sink);

    // Run Script/LocalScript Source props on ONE LuauVM in document order; false = VM create failed (logged, non-fatal).
    bool runPlaceScripts(RobloxPlatform::Runtime::Instance* dataModel);

    // Spawn the Runtime Character under workspace (null = Character-owned synthetic place); logs the spawned line.
    bool spawnCharacter(RobloxPlatform::Runtime::Workspace* workspace);

    void start(); // 16 ms tick stepping the character (Play mode only)
    void stop();

    // Forward WASD/Space/FocusLost to the character (StudioCamera play route calls this).
    void applyInputEvent(const RobloxPlatform::Platform::InputEvent& event);

    bool built() const;
    bool characterCenter(float outCenter[3]) const; // false until spawned

    // Chrome glue targets set by StudioApp (ribbon Play source + Explorer filter sink).
    void setPlayTarget(RobloxPlatform::Runtime::Instance* dataModel, RobloxPlatform::Runtime::Workspace* workspace);
    void setFilterSink(std::function<void(const std::string&)> sink);
    void setTabCloseHandler(std::function<void(int)> handler); // document tab close hook (StudioApp script-tab takeover); runs before the log line

    // Ribbon Play path: scripts+spawn once (unless --play already did), camera play switch on, tick on.
    void startPlay();
    // Ribbon Stop path: tick off, camera play switch off (WASD flies again), logs play stopped.
    void stopPlay();
    // Command bar: one-shot VM (startup VM already closed) bound to dataModel; false when no place/VM/create/run failed.
    bool runCommand(const std::string& source, RobloxPlatform::Runtime::Instance* dataModel);

public Q_SLOTS:
    void onPlayRequested(); // StudioRibbon::playRequested
    void onStopRequested(); // StudioRibbon::stopRequested
    void onTabCloseRequested(int index); // document tab close button: log only v1
    void onFilterTextChanged(const QString& text); // Explorer filter edit -> filter sink

protected:
    void timerEvent(QTimerEvent* event);

private:
    void logLine(const std::string& message) const; // sink when set, else studioLog

    std::unique_ptr<RobloxPlatform::Runtime::Character> character_;
    std::function<void(const std::string&)> logSink_;
    std::function<void(const std::string&)> filterSink_;
    std::function<void(int)> tabCloseHandler_;
    RobloxPlatform::Runtime::Instance* playDataModel_ = nullptr; // ribbon Play source, owned by StudioApp
    RobloxPlatform::Runtime::Workspace* playWorkspace_ = nullptr; // ribbon Play spawn parent, owned by StudioApp place
    bool played_ = false; // scripts+spawn already ran (--play ctor or first ribbon Play)
    int timerId_ = 0;
    bool haveLastTick_ = false;
    bool wasGrounded_ = false;
    bool loggedLanding_ = false;
    std::chrono::steady_clock::time_point lastTick_;
};
