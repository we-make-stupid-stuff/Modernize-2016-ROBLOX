// ================================
// 	ROBLOX ENGINE REWRITE
//
//	PlaceSession.cpp - PlaceSession implementation: loadPlaceRbxl, scripts on one VM, Lighting sky.
//
//	TODOS: script events/lifecycle; synthetic builder Debug-only.
// ================================
#include "place/PlaceSession.h"

#include "app/PlayerApp.h"

#include "RobloxPlatform/renderer/vulkan/VulkanRenderer.h"
#include "RobloxPlatform/runtime/RbxlReader.h"
#include "RobloxPlatform/scripting/LuauBindings.h"
#include "RobloxPlatform/scripting/LuauVM.h"

#include <cstdio>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace {

using RobloxPlatform::Renderer::ClearColor;
using RobloxPlatform::Runtime::Color3;
using RobloxPlatform::Runtime::DataModel;
using RobloxPlatform::Runtime::Instance;
using RobloxPlatform::Runtime::InstancePtr;
using RobloxPlatform::Runtime::Value;
using RobloxPlatform::Runtime::Workspace;
using RobloxPlatform::Runtime::createInstance;
using RobloxPlatform::Runtime::loadPlaceRbxl;
using RobloxPlatform::Scripting::LuauVM;
using RobloxPlatform::Scripting::installGameBindings;

// Pre-order walk: Script/LocalScript descendants with a non-empty string Source, document order.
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

// Runs each collected place script Source on vm, one [player] place-script line per script.
void runPlaceScripts(LuauVM& vm, const std::vector<Instance*>& scripts) {
    for (Instance* script : scripts) {
        std::string error;
        const bool ok = vm.runString(script->getString("Source"), &error);
        const std::string displayName = script->name().empty() ? script->className() : script->name();
        if (ok) {
            logPlayer(formatString("place-script %s ok", displayName.c_str()));
        } else {
            logPlayer(formatString("place-script %s failed %s", displayName.c_str(), error.empty() ? "unknown error" : error.c_str()));
        }
    }
}

// Lighting BackgroundColor (else Color) Color3 prop -> sky rgb; false when absent/not Color3.
bool lightingSkyColor(Instance* dataModel, float skyRgb[3]) {
    if (dataModel == nullptr) {
        return false;
    }
    Instance* lighting = dataModel->findFirstChildOfClass("Lighting");
    if (lighting == nullptr) {
        return false;
    }
    const Value* value = lighting->getProperty("BackgroundColor");
    if (value == nullptr || !std::holds_alternative<Color3>(*value)) {
        value = lighting->getProperty("Color");
    }
    if (value == nullptr || !std::holds_alternative<Color3>(*value)) {
        return false;
    }
    const Color3 color = std::get<Color3>(*value);
    skyRgb[0] = color.r;
    skyRgb[1] = color.g;
    skyRgb[2] = color.b;
    return true;
}

#ifdef ROBLOX_TEST_MODES
// Synthetic place for --selftest-scripts: Workspace + Lighting + Script (+ empty LocalScript, skipped).
InstancePtr buildSelftestScriptsDataModel() {
    InstancePtr root = createInstance("DataModel");
    root->addChild(createInstance("Workspace"));
    InstancePtr lighting = createInstance("Lighting");
    lighting->setProperty("BackgroundColor", Color3{0.2f, 0.4f, 0.6f});
    root->addChild(std::move(lighting));
    Instance* workspace = root->findFirstChildOfClass("Workspace");
    InstancePtr script = createInstance("Script");
    script->setName("SynthScript");
    script->setProperty("Source", std::string("print(\"from_place_script\")"));
    workspace->addChild(std::move(script));
    InstancePtr emptyLocal = createInstance("LocalScript");
    emptyLocal->setName("SynthEmpty");
    emptyLocal->setProperty("Source", std::string());
    workspace->addChild(std::move(emptyLocal));
    return root;
}
#endif

} // namespace

PlaceSession::PlaceSession(AppState& app)
    : app_(app) {
}

void PlaceSession::loadPlace(const std::filesystem::path& path) {
    std::string placeError;
    app_.dataModel = loadPlaceRbxl(path.u8string(), &placeError);
    if (!app_.dataModel) {
        logPlayer(formatString("place load failed %s",
                               placeError.empty() ? "unknown error"
                                                  : placeError.c_str()));
    } else {
        auto* workspace = static_cast<Workspace*>(
            app_.dataModel->findFirstChildOfClass("Workspace"));
        const std::vector<Instance*> parts =
            workspace != nullptr ? workspace->parts()
                                 : std::vector<Instance*>{};
        const std::string firstName =
            parts.empty() ? "<none>"
                          : (parts[0]->name().empty()
                                 ? parts[0]->className()
                                 : parts[0]->name());
        logPlayer(formatString(
            "place loaded parts=%zu children=%zu first=%s", parts.size(),
            workspace != nullptr ? workspace->children().size()
                                 : std::size_t{0},
            firstName.c_str()));
    }
}

#ifdef ROBLOX_TEST_MODES
void PlaceSession::buildSelftestScriptsPlace() {
    app_.dataModel = buildSelftestScriptsDataModel(); // synthetic place instead of any --localplace load
    logPlayer("selftest-scripts synthetic place built");
}
#endif

void PlaceSession::resolveLightingSky(float skyClearC[4], ClearColor& skyClear) {
    if (app_.dataModel) {
        float lightingRgb[3] = {0.0f, 0.0f, 0.0f};
        if (lightingSkyColor(app_.dataModel.get(), lightingRgb)) {
            skyClearC[0] = lightingRgb[0];
            skyClearC[1] = lightingRgb[1];
            skyClearC[2] = lightingRgb[2];
            skyClearC[3] = 1.0f;
            skyClear = ClearColor{lightingRgb[0], lightingRgb[1], lightingRgb[2], 1.0f};
            logPlayer(formatString("lighting sky=%.3f,%.3f,%.3f", static_cast<double>(lightingRgb[0]), static_cast<double>(lightingRgb[1]), static_cast<double>(lightingRgb[2])));
        }
    }
}

void PlaceSession::collectPlaceScripts(std::vector<Instance*>& out) const {
    if (app_.dataModel) {
        collectScriptsPreOrder(app_.dataModel.get(), out);
    }
}

int PlaceSession::runScriptsAndLuau(const std::vector<Instance*>& placeScripts, bool hasLuau, const std::filesystem::path& luauScript) {
    if (!placeScripts.empty() || hasLuau) {
        InstancePtr bareDataModel; // bare root for --luau only, scoped so no-place scene/cube/clear fallback is unchanged
        DataModel* gameRoot = app_.dataModel != nullptr
                                  ? static_cast<DataModel*>(app_.dataModel.get())
                                  : nullptr;
        if (gameRoot == nullptr) {
            bareDataModel = createInstance("DataModel");
            bareDataModel->addChild(createInstance("Workspace"));
            gameRoot = static_cast<DataModel*>(bareDataModel.get());
            logPlayer("luau no place loaded - bare DataModel+Workspace for game");
        }
        { // inner VM scope: VM closes before bare/app DataModel is destroyed
            LuauVM vm([](const std::string& line) {
                std::fprintf(stderr, "[lua] %s\n", line.c_str());
                std::fflush(stderr);
            });
            if (!vm.isOpen()) {
                logPlayer(hasLuau ? "luau vm create failed" : "place-script vm create failed");
                return 1;
            }
            installGameBindings(vm, gameRoot);
            runPlaceScripts(vm, placeScripts);
            if (hasLuau) {
                std::string luauError;
                if (vm.runFile(luauScript.u8string(), &luauError)) {
                    logPlayer(formatString("luau ok %s",
                                           luauScript.string().c_str()));
                } else {
                    logPlayer(formatString("luau failed %s",
                                           luauError.empty() ? "unknown error"
                                                              : luauError.c_str()));
                }
            }
            vm.close();
        }
    }
    return 0;
}
