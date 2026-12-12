// ================================
// 	ROBLOX ENGINE REWRITE
//
//	DataModel.h - Instance tree: DataModel/Workspace/Part + properties.
//
//	TODOS: reflection metadata, events (.Changed), replication.
// ================================
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace RobloxPlatform::Runtime {

struct Vec3 { float x = 0, y = 0, z = 0; }; // 3D vector (studs)
struct Color3 { float r = 0, g = 0, b = 0; }; // RGB 0..1
struct CFrame { // position + row-major 3x3 rotation
    Vec3 position;
    float rotation[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    static CFrame identity() { return {}; }
};
using Value = std::variant<bool, std::int64_t, double, std::string, Vec3, Color3, CFrame>; // property value

class Instance {
public:
    explicit Instance(std::string className);
    virtual ~Instance();
    Instance(const Instance&) = delete;
    Instance& operator=(const Instance&) = delete;

    const std::string& className() const { return className_; } // e.g. "Part"
    const std::string& name() const { return name_; } // instance Name property
    void setName(std::string n) { name_ = std::move(n); }
    Instance* parent() const { return parent_; } // null at root
    const std::vector<std::unique_ptr<Instance>>& children() const { return children_; } // direct children
    void addChild(std::unique_ptr<Instance> child); // reparents, takes ownership
    Instance* findFirstChild(const std::string& name) const; // direct children, by Name
    Instance* findFirstChildOfClass(const std::string& className) const; // direct children, by class
    void collectDescendantsOfClass(const std::string& className, std::vector<Instance*>& out) const; // all depths

    void setProperty(const std::string& name, Value v); // typed property bag
    const Value* getProperty(const std::string& name) const; // null if absent
    bool hasProperty(const std::string& name) const { return getProperty(name) != nullptr; }
    std::string getString(const std::string& name, const std::string& fallback = "") const;
    double getNumber(const std::string& name, double fallback = 0) const;
    bool getBool(const std::string& name, bool fallback = false) const;
    Vec3 getVec3(const std::string& name, Vec3 fallback = {}) const;
    Color3 getColor(const std::string& name, Color3 fallback = {}) const;
    CFrame getCFrame(const std::string& name, CFrame fallback = CFrame::identity()) const;

    // Part/Code convenience (valid on Part instances; inert elsewhere).
    Vec3 partSize() const { return getVec3("Size", {4, 1, 2}); }
    Color3 partColor() const { return getColor("Color", {0.5f, 0.5f, 0.5f}); }
    CFrame partCFrame() const { return getCFrame("CFrame"); }
    bool partAnchored() const { return getBool("Anchored", false); }

private:
    std::string className_;
    std::string name_;
    Instance* parent_ = nullptr;
    std::vector<std::unique_ptr<Instance>> children_;
    std::vector<std::pair<std::string, Value>> properties_; // ordered bag (small N)
};

using InstancePtr = std::unique_ptr<Instance>;
InstancePtr createInstance(const std::string& className); // Part/Workspace/DataModel/Lighting/Camera aware

class DataModel final : public Instance { // game root
public:
    DataModel();
    Instance* workspace() const { return findFirstChildOfClass("Workspace"); } // may be null
};
class Workspace final : public Instance {
public:
    Workspace();
    std::vector<Instance*> parts() const; // descendant Parts, document order
};

} // namespace RobloxPlatform::Runtime
