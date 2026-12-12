// ================================
// 	ROBLOX ENGINE REWRITE
//
//	DataModel.cpp - Instance tree + typed property bag.
//
//	TODOS: reflection metadata, events (.Changed), replication.
// ================================
#include "RobloxPlatform/runtime/DataModel.h"

#include <algorithm>

namespace RobloxPlatform::Runtime {

Instance::Instance(std::string className) : className_(std::move(className)) {}
Instance::~Instance() = default;

void Instance::addChild(InstancePtr child) {
    if (!child) return;
    child->parent_ = this;
    children_.push_back(std::move(child));
}
Instance* Instance::findFirstChild(const std::string& name) const {
    for (auto& c : children_) if (c->name_ == name) return c.get();
    return nullptr;
}
Instance* Instance::findFirstChildOfClass(const std::string& className) const {
    for (auto& c : children_) if (c->className_ == className) return c.get();
    return nullptr;
}
void Instance::collectDescendantsOfClass(const std::string& className, std::vector<Instance*>& out) const {
    for (auto& c : children_) {
        if (c->className_ == className) out.push_back(c.get());
        c->collectDescendantsOfClass(className, out);
    }
}
void Instance::setProperty(const std::string& name, Value v) {
    for (auto& p : properties_) if (p.first == name) { p.second = std::move(v); return; }
    properties_.emplace_back(name, std::move(v));
}
const Value* Instance::getProperty(const std::string& name) const {
    for (auto& p : properties_) if (p.first == name) return &p.second;
    return nullptr;
}
std::string Instance::getString(const std::string& name, const std::string& fallback) const {
    const Value* v = getProperty(name);
    return (v && std::holds_alternative<std::string>(*v)) ? std::get<std::string>(*v) : fallback;
}
double Instance::getNumber(const std::string& name, double fallback) const {
    const Value* v = getProperty(name);
    if (!v) return fallback;
    if (std::holds_alternative<double>(*v)) return std::get<double>(*v);
    if (std::holds_alternative<std::int64_t>(*v)) return static_cast<double>(std::get<std::int64_t>(*v));
    return fallback;
}
bool Instance::getBool(const std::string& name, bool fallback) const {
    const Value* v = getProperty(name);
    return (v && std::holds_alternative<bool>(*v)) ? std::get<bool>(*v) : fallback;
}
Vec3 Instance::getVec3(const std::string& name, Vec3 fallback) const {
    const Value* v = getProperty(name);
    return (v && std::holds_alternative<Vec3>(*v)) ? std::get<Vec3>(*v) : fallback;
}
Color3 Instance::getColor(const std::string& name, Color3 fallback) const {
    const Value* v = getProperty(name);
    return (v && std::holds_alternative<Color3>(*v)) ? std::get<Color3>(*v) : fallback;
}
CFrame Instance::getCFrame(const std::string& name, CFrame fallback) const {
    const Value* v = getProperty(name);
    return (v && std::holds_alternative<CFrame>(*v)) ? std::get<CFrame>(*v) : fallback;
}

InstancePtr createInstance(const std::string& className) {
    if (className == "DataModel") return std::make_unique<DataModel>();
    if (className == "Workspace") return std::make_unique<Workspace>();
    return std::make_unique<Instance>(className); // Part etc. = generic Instance + properties
}
DataModel::DataModel() : Instance("DataModel") { setName("game"); } // name_ is private; setter is the derived-class path
Workspace::Workspace() : Instance("Workspace") { setName("Workspace"); }
std::vector<Instance*> Workspace::parts() const {
    std::vector<Instance*> out;
    collectDescendantsOfClass("Part", out);
    return out;
}

} // namespace RobloxPlatform::Runtime
