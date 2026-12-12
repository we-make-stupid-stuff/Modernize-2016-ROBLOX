// ================================
// 	ROBLOX ENGINE REWRITE
//
//	VulkanShapes.h - Part.Shape unit geometry (Block/Ball/Cylinder/Wedge/CornerWedge) + GPU buffers.
//
//	TODOS: Truss (legacy PartType 3 / modern 5) geometry; per-shape shadow LOD (see agents/vera.md CLAIM #119)
// ================================
#pragma once

#include "RobloxPlatform/runtime/DataModel.h" // Runtime::Instance/Vec3 for shapeForPartInstance/effectiveSizeForShape

#include <vulkan/vulkan.h>

#include <cstdint>
#include <vector>

namespace RobloxPlatform {
namespace Renderer {

// Part.Shape enum values (CLAIM #119): modern scripting Enum.PartType numbering (Block=0, Ball=1,
// Cylinder=2, Wedge=3, CornerWedge=4) as wired from the binary reader's "Shape" int64 prop.
// NOTE the two older internal enums differ and must not be conflated (vera.md CLAIM #119 cites):
// GfxBase PartType (Rendering/GfxBase/include/GfxBase/Part.h:16-27) is Ball=0,Block=1,Cylinder=2,
// Truss=3,Wedge=4,...,CornerWedge=9; the 2016 streaming "shape" prop (BasicPartInstance.cpp:91,
// LegacyPartType PartInstance.h:85-91) is Ball=0,Block=1,Cylinder=2,Special=3. shapeIndexForPart
// maps each prop name with its own table.
enum PartShape : int {
    kShapeBlock = 0,
    kShapeBall = 1,
    kShapeCylinder = 2,
    kShapeWedge = 3,
    kShapeCornerWedge = 4,
    kShapeCount = 5,
};

// Per-shape vertex stride: pos+normal floats (24B), identical to the scene VS binding0 layout
// (scene_vs/scene_inst_vs inputs loc0 pos + loc1/loc2 normal), so every shape feeds the existing
// pipelines with no shader change.
struct ShapeVertex {
    float position[3];
    float normal[3];
};
static_assert(sizeof(ShapeVertex) == 24, "shape vertex stride is pos+normal floats (matches SceneVertex)");

struct ShapeMesh {
    std::vector<ShapeVertex> vertices;
    std::vector<std::uint16_t> indices; // every shape stays under the 64k vertex cap (ball 425 verts max)
};

// Unit generators: geometry spans [-0.5,0.5] per axis (the instance model matrix carries Size,
// same convention as the wave-8 cube). Ball is a UV sphere (default 24 segments x 16 rings);
// Cylinder axis runs along +X (old GeometryGenerator::computeCylinderPosition, GeometryGenerator.cpp:708-714:
// localPos = (x*size.x/2, n.y*radius, n.z*radius), radius = min(size.y,size.z)/2 at :725/:769, Part
// dispatch addCylinder<false> at :2268-2269; the <true> vertical variant is the SpecialMesh cylinder,
// not a Part shape); Wedge/CornerWedge vertex+face sets are verbatim old Mesh::makeWedge
// (App/v8world/Mesh.cpp:418-443) / Mesh::makeCornerWedge (:659-687) at unit size, flat-shaded with
// outward face normals. Generators return false (mesh cleared) for an out-of-range shape.
bool generateShapeMesh(int shape, ShapeMesh& out);
bool generateBlockShape(ShapeMesh& out);       // verbatim wave-8 cube table (kSceneVertices/kCubePresentIndices)
bool generateBallShape(ShapeMesh& out, int segments = 24, int rings = 16);
bool generateCylinderShape(ShapeMesh& out, int segments = 24);
bool generateWedgeShape(ShapeMesh& out);
bool generateCornerWedgeShape(ShapeMesh& out);

// Shape selection rides the spare high bits of instance params[3]: packMaterialSpec (CLAIM #117)
// uses only bits 0..15 (strength byte | power byte<<8, asuint-read in the PS), so bits 16..18
// carry the shape (0..4) with zero shader/ABI change and the all-zero pre-R5 sentinel still means
// Block. setShapeInParams preserves the low spec bits; shapeIndexFromParams clamps garbage to Block.
void setShapeInParams(float params[4], int shape);
int shapeIndexFromParams(const float params[4]);

// Effective model size per shape: Block/Wedge/CornerWedge/Ball use Size as-is (old addSphere is an
// ellipsoid of radii Size/2 per axis: scale = size*(radius/minSize) = size*0.5 with radius=min/2,
// GeometryGenerator.cpp:1038/:1069/:1142/:1182 localPos = scale*normal). Cylinder diameter is
// min(Size.y,Size.z) (old radius rule above) while its length stays Size.x.
Runtime::Vec3 effectiveSizeForShape(int shape, Runtime::Vec3 size);

// Reader prop resolution (CLAIM #119): "Shape" int64 -> modern table (Block0..CornerWedge4);
// else lowercase "shape" int64 -> 2016 legacy streaming table (Ball0,Block1,Cylinder2,Special3->Block;
// BasicPartInstance.cpp:91 prop_shapeXml STREAMING "shape"); else class-name fallback for the
// separate 2016 part classes ("WedgePart" ParametricPartInstance.cpp, "CornerWedgePart"
// CornerWedgeInstance.cpp); absent everywhere (or null part) -> Block.
int shapeIndexForPart(const Runtime::Instance* part);

// Per-shape GPU geometry (CLAIM #119): one host-visible vertex+index buffer pair per shape,
// uploaded once at create (device-lifetime of the scene pipeline set, stud-texture precedent).
// Block uploads the verbatim wave-8 cube so instanced Block draws stay byte-identical; the legacy
// push path keeps its own kScene buffers and remains Block-only (documented in VulkanSwapchain.cpp).
class VulkanShapes {
public:
    VkResult create(VkDevice device, VkPhysicalDevice physicalDevice); // idempotent while handles live; failure cleans partial buffers
    void destroy(VkDevice device); // null-safe (device==VK_NULL_HANDLE resets handles only); caller owns DeviceWaitIdle

    bool ready() const { return ready_; }
    VkBuffer vertexBuffer(int shape) const { return (shape >= 0 && shape < kShapeCount) ? vertexBuffers_[shape] : VK_NULL_HANDLE; }
    VkBuffer indexBuffer(int shape) const { return (shape >= 0 && shape < kShapeCount) ? indexBuffers_[shape] : VK_NULL_HANDLE; }
    std::uint32_t vertexCount(int shape) const { return (shape >= 0 && shape < kShapeCount) ? vertexCounts_[shape] : 0; }
    std::uint32_t indexCount(int shape) const { return (shape >= 0 && shape < kShapeCount) ? indexCounts_[shape] : 0; }

private:
    VkBuffer vertexBuffers_[kShapeCount] = {};
    VkDeviceMemory vertexMemories_[kShapeCount] = {};
    VkBuffer indexBuffers_[kShapeCount] = {};
    VkDeviceMemory indexMemories_[kShapeCount] = {};
    std::uint32_t vertexCounts_[kShapeCount] = {};
    std::uint32_t indexCounts_[kShapeCount] = {};
    bool ready_ = false;
};

} // namespace Renderer
} // namespace RobloxPlatform
