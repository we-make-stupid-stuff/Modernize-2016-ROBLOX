// ================================
// 	ROBLOX ENGINE REWRITE
//
//	VulkanShapes.cpp - Part.Shape unit geometry generators + per-shape host-visible buffers (CLAIM #119).
//
//	TODOS: Truss geometry (see agents/vera.md CLAIM #119)
// ================================
#include "RobloxPlatform/renderer/vulkan/VulkanShapes.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace RobloxPlatform {
namespace Renderer {
namespace {

constexpr float kPi = 3.14159265358979323846f;

float length3(const float v[3]) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
void normalize3(float v[3]) {
    const float len = length3(v);
    if (len > 0.0f) { v[0] /= len; v[1] /= len; v[2] /= len; }
}
void sub3(const float a[3], const float b[3], float out[3]) { out[0] = a[0] - b[0]; out[1] = a[1] - b[1]; out[2] = a[2] - b[2]; }
void cross3(const float a[3], const float b[3], float out[3]) {
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}
float dot3(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

std::uint16_t pushVertex(ShapeMesh& mesh, const float pos[3], const float normal[3]) {
    ShapeVertex v{};
    v.position[0] = pos[0]; v.position[1] = pos[1]; v.position[2] = pos[2];
    v.normal[0] = normal[0]; v.normal[1] = normal[1]; v.normal[2] = normal[2];
    mesh.vertices.push_back(v);
    return static_cast<std::uint16_t>(mesh.vertices.size() - 1);
}

// Flat-shaded triangle with the normal recomputed from the winding and flipped to face away from
// the shape centroid (wedge/cornerwedge faces are planar, so this is exact, not a heuristic guess).
void pushFlatTri(ShapeMesh& mesh, const float a[3], const float b[3], const float c[3], const float centroid[3]) {
    float u[3]{}, v[3]{}, n[3]{};
    sub3(b, a, u); sub3(c, a, v); cross3(u, v, n); normalize3(n);
    float fc[3] = {(a[0] + b[0] + c[0]) / 3.0f, (a[1] + b[1] + c[1]) / 3.0f, (a[2] + b[2] + c[2]) / 3.0f};
    float out[3]{}; sub3(fc, centroid, out);
    const float side[3] = {n[0], n[1], n[2]};
    const std::uint16_t ia = pushVertex(mesh, a, side);
    if (dot3(n, out) >= 0.0f) {
        const std::uint16_t ib = pushVertex(mesh, b, side);
        const std::uint16_t ic = pushVertex(mesh, c, side);
        mesh.indices.push_back(ia); mesh.indices.push_back(ib); mesh.indices.push_back(ic);
    } else {
        const float inv[3] = {-n[0], -n[1], -n[2]};
        mesh.vertices[ia].normal[0] = inv[0]; mesh.vertices[ia].normal[1] = inv[1]; mesh.vertices[ia].normal[2] = inv[2];
        const std::uint16_t ib = pushVertex(mesh, b, inv);
        const std::uint16_t ic = pushVertex(mesh, c, inv);
        mesh.indices.push_back(ia); mesh.indices.push_back(ic); mesh.indices.push_back(ib);
    }
}
void pushFlatQuad(ShapeMesh& mesh, const float a[3], const float b[3], const float c[3], const float d[3], const float centroid[3]) {
    pushFlatTri(mesh, a, b, c, centroid);
    pushFlatTri(mesh, a, c, d, centroid);
}

std::uint32_t findMemoryType(const VkPhysicalDeviceMemoryProperties& memProps, std::uint32_t typeBits, VkMemoryPropertyFlags want) {
    for (std::uint32_t i = 0; i < memProps.memoryTypeCount; ++i) {
        if ((typeBits & (1u << i)) != 0 && (memProps.memoryTypes[i].propertyFlags & want) == want) return i;
    }
    return 0; // caller surfaces the bind failure as the VkResult of the create call
}

// Host-visible upload helper (VulkanSky precedent): create+alloc+bind+map+copy+unmap in one call.
VkResult createHostBufferShapes(VkDevice device, VkPhysicalDevice phys, const void* data, VkDeviceSize bytes, VkBufferUsageFlags usage,
                                VkBuffer& outBuffer, VkDeviceMemory& outMemory) {
    VkBufferCreateInfo info{}; info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO; info.size = bytes;
    info.usage = usage; info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkResult result = vkCreateBuffer(device, &info, nullptr, &outBuffer);
    VkMemoryRequirements req{};
    if (result == VK_SUCCESS) vkGetBufferMemoryRequirements(device, outBuffer, &req);
    if (result == VK_SUCCESS) {
        VkPhysicalDeviceMemoryProperties memProps{}; vkGetPhysicalDeviceMemoryProperties(phys, &memProps);
        const std::uint32_t typeIndex = findMemoryType(memProps, req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        VkMemoryAllocateInfo alloc{}; alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO; alloc.allocationSize = req.size; alloc.memoryTypeIndex = typeIndex;
        result = vkAllocateMemory(device, &alloc, nullptr, &outMemory);
    }
    if (result == VK_SUCCESS) result = vkBindBufferMemory(device, outBuffer, outMemory, 0);
    if (result == VK_SUCCESS) {
        void* mapped = nullptr;
        result = vkMapMemory(device, outMemory, 0, bytes, 0, &mapped);
        if (result == VK_SUCCESS) { std::memcpy(mapped, data, static_cast<std::size_t>(bytes)); vkUnmapMemory(device, outMemory); }
    }
    if (result != VK_SUCCESS) { // partial cleanup so destroy() stays a no-op for the failed slot
        if (outBuffer) vkDestroyBuffer(device, outBuffer, nullptr);
        outBuffer = VK_NULL_HANDLE;
        if (outMemory) vkFreeMemory(device, outMemory, nullptr);
        outMemory = VK_NULL_HANDLE;
    }
    return result;
}

void centroidOf(const float verts[][3], int count, float out[3]) {
    out[0] = out[1] = out[2] = 0.0f;
    for (int i = 0; i < count; ++i) { out[0] += verts[i][0]; out[1] += verts[i][1]; out[2] += verts[i][2]; }
    const float inv = 1.0f / static_cast<float>(count);
    out[0] *= inv; out[1] *= inv; out[2] *= inv;
}

} // namespace

bool generateBlockShape(ShapeMesh& out) {
    out.vertices.clear(); out.indices.clear();
    // Wave-8 cube table verbatim (VulkanSwapchain.cpp kSceneVertices/kCubePresentIndices): pos+normal
    // per face-quad, CCW indices; instanced Block draws stay byte-identical to the wave-8..#117 path.
    static const ShapeVertex kBlockVertices[24] = {
        {{-0.5f, -0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}}, {{0.5f, -0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}}, {{0.5f, 0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}}, {{-0.5f, 0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}},
        {{0.5f, -0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}}, {{-0.5f, -0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}}, {{-0.5f, 0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}}, {{0.5f, 0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}},
        {{0.5f, -0.5f, 0.5f}, {1.0f, 0.0f, 0.0f}}, {{0.5f, -0.5f, -0.5f}, {1.0f, 0.0f, 0.0f}}, {{0.5f, 0.5f, -0.5f}, {1.0f, 0.0f, 0.0f}}, {{0.5f, 0.5f, 0.5f}, {1.0f, 0.0f, 0.0f}},
        {{-0.5f, -0.5f, -0.5f}, {-1.0f, 0.0f, 0.0f}}, {{-0.5f, -0.5f, 0.5f}, {-1.0f, 0.0f, 0.0f}}, {{-0.5f, 0.5f, 0.5f}, {-1.0f, 0.0f, 0.0f}}, {{-0.5f, 0.5f, -0.5f}, {-1.0f, 0.0f, 0.0f}},
        {{-0.5f, 0.5f, 0.5f}, {0.0f, 1.0f, 0.0f}}, {{0.5f, 0.5f, 0.5f}, {0.0f, 1.0f, 0.0f}}, {{0.5f, 0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}}, {{-0.5f, 0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}},
        {{-0.5f, -0.5f, -0.5f}, {0.0f, -1.0f, 0.0f}}, {{0.5f, -0.5f, -0.5f}, {0.0f, -1.0f, 0.0f}}, {{0.5f, -0.5f, 0.5f}, {0.0f, -1.0f, 0.0f}}, {{-0.5f, -0.5f, 0.5f}, {0.0f, -1.0f, 0.0f}},
    };
    static const std::uint16_t kBlockIndices[36] = {0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7, 8, 9, 10, 8, 10, 11,
                                                    12, 13, 14, 12, 14, 15, 16, 17, 18, 16, 18, 19, 20, 21, 22, 20, 22, 23};
    out.vertices.assign(kBlockVertices, kBlockVertices + 24);
    out.indices.assign(kBlockIndices, kBlockIndices + 36);
    return true;
}

bool generateBallShape(ShapeMesh& out, int segments, int rings) {
    out.vertices.clear(); out.indices.clear();
    if (segments < 3 || rings < 2) return false;
    // UV sphere, pole-to-pole rings (phi 0..pi) x wrapped segments (theta 0..2pi, seam column
    // duplicated so indices stay a plain grid); normals are the radial unit directions (the model
    // scale turns this into the old ellipsoid, VS skew caveat as on the cube).
    for (int r = 0; r <= rings; ++r) {
        const float phi = kPi * static_cast<float>(r) / static_cast<float>(rings);
        const float sinPhi = std::sin(phi), cosPhi = std::cos(phi);
        for (int c = 0; c <= segments; ++c) {
            const float theta = 2.0f * kPi * static_cast<float>(c) / static_cast<float>(segments);
            const float dir[3] = {sinPhi * std::cos(theta), cosPhi, sinPhi * std::sin(theta)};
            float normal[3] = {dir[0], dir[1], dir[2]}; normalize3(normal);
            const float pos[3] = {0.5f * dir[0], 0.5f * dir[1], 0.5f * dir[2]};
            pushVertex(out, pos, normal);
        }
    }
    const int cols = segments + 1;
    for (int r = 0; r < rings; ++r) {
        for (int c = 0; c < segments; ++c) {
            const std::uint16_t a = static_cast<std::uint16_t>(r * cols + c);
            const std::uint16_t b = static_cast<std::uint16_t>(r * cols + c + 1);
            const std::uint16_t c2 = static_cast<std::uint16_t>((r + 1) * cols + c);
            const std::uint16_t d = static_cast<std::uint16_t>((r + 1) * cols + c + 1);
            out.indices.push_back(a); out.indices.push_back(b); out.indices.push_back(c2);
            out.indices.push_back(b); out.indices.push_back(d); out.indices.push_back(c2);
        }
    }
    return true;
}

bool generateCylinderShape(ShapeMesh& out, int segments) {
    out.vertices.clear(); out.indices.clear();
    if (segments < 3) return false;
    // Capped cylinder along +X (old Part cylinder, GeometryGenerator.cpp:708-714/:2268): length 1
    // along X, radius 0.5 in YZ; smooth side normals, flat cap normals (+-X).
    std::uint16_t side[2][64];
    if (segments + 1 > 64) return false;
    for (int ix = 0; ix < 2; ++ix) {
        const float x = ix == 0 ? -0.5f : 0.5f;
        for (int c = 0; c <= segments; ++c) {
            const float theta = 2.0f * kPi * static_cast<float>(c) / static_cast<float>(segments);
            const float ct = std::cos(theta), st = std::sin(theta);
            const float pos[3] = {x, 0.5f * ct, 0.5f * st};
            const float normal[3] = {0.0f, ct, st};
            side[ix][c] = pushVertex(out, pos, normal);
        }
    }
    for (int c = 0; c < segments; ++c) {
        const std::uint16_t a = side[0][c], b = side[0][c + 1], c2 = side[1][c], d = side[1][c + 1];
        out.indices.push_back(a); out.indices.push_back(b); out.indices.push_back(c2);
        out.indices.push_back(b); out.indices.push_back(d); out.indices.push_back(c2);
    }
    for (int cap = 0; cap < 2; ++cap) { // cap 1 = +X end, cap 0 = -X end
        const float sx = cap == 1 ? 1.0f : -1.0f;
        const float centrePos[3] = {0.5f * sx, 0.0f, 0.0f};
        const float capNormal[3] = {sx, 0.0f, 0.0f};
        const std::uint16_t centre = pushVertex(out, centrePos, capNormal);
        std::uint16_t rim[64];
        for (int c = 0; c <= segments; ++c) {
            const float theta = 2.0f * kPi * static_cast<float>(c) / static_cast<float>(segments);
            const float pos[3] = {0.5f * sx, 0.5f * std::cos(theta), 0.5f * std::sin(theta)};
            rim[c] = pushVertex(out, pos, capNormal);
        }
        for (int c = 0; c < segments; ++c) {
            if (cap == 1) { out.indices.push_back(centre); out.indices.push_back(rim[c]); out.indices.push_back(rim[c + 1]); }
            else { out.indices.push_back(centre); out.indices.push_back(rim[c + 1]); out.indices.push_back(rim[c]); }
        }
    }
    return true;
}

bool generateWedgeShape(ShapeMesh& out) {
    out.vertices.clear(); out.indices.clear();
    // Old Mesh::makeWedge (Mesh.cpp:418-443) at unit size: high edge along +Z (full-height back
    // face at z=+0.5), slope descending to the bottom-front edge at z=-0.5.
    static const float V[6][3] = {
        {0.5f, 0.5f, 0.5f}, {0.5f, -0.5f, 0.5f}, {0.5f, -0.5f, -0.5f},
        {-0.5f, 0.5f, 0.5f}, {-0.5f, -0.5f, 0.5f}, {-0.5f, -0.5f, -0.5f},
    };
    float centroid[3]{}; centroidOf(V, 6, centroid);
    pushFlatQuad(out, V[0], V[3], V[4], V[1], centroid); // back (+Z)
    pushFlatQuad(out, V[3], V[0], V[2], V[5], centroid); // slope (front/top)
    pushFlatTri(out, V[0], V[1], V[2], centroid);        // right (+X)
    pushFlatTri(out, V[3], V[5], V[4], centroid);        // left (-X)
    pushFlatQuad(out, V[5], V[2], V[1], V[4], centroid); // bottom (-Y)
    return true;
}

bool generateCornerWedgeShape(ShapeMesh& out) {
    out.vertices.clear(); out.indices.clear();
    // Old Mesh::makeCornerWedge (Mesh.cpp:659-687) at unit size: bottom rectangle at y=-0.5, apex
    // vertex at (+0.5,+0.5,-0.5); three slope triangles meet at the apex, +X/+Z faces are the
    // vertical half-faces hanging from the apex edges.
    static const float V[5][3] = {
        {0.5f, -0.5f, 0.5f}, {0.5f, -0.5f, -0.5f}, {-0.5f, -0.5f, -0.5f}, {-0.5f, -0.5f, 0.5f}, {0.5f, 0.5f, -0.5f},
    };
    float centroid[3]{}; centroidOf(V, 5, centroid);
    pushFlatTri(out, V[0], V[1], V[4], centroid);         // legacy norm x
    pushFlatTri(out, V[0], V[4], V[3], centroid);         // legacy norm z
    pushFlatTri(out, V[2], V[3], V[4], centroid);         // legacy norm -x
    pushFlatQuad(out, V[1], V[0], V[3], V[2], centroid);  // bottom (-Y)
    pushFlatTri(out, V[1], V[2], V[4], centroid);         // legacy norm -z
    return true;
}

bool generateShapeMesh(int shape, ShapeMesh& out) {
    switch (shape) {
        case kShapeBlock: return generateBlockShape(out);
        case kShapeBall: return generateBallShape(out);
        case kShapeCylinder: return generateCylinderShape(out);
        case kShapeWedge: return generateWedgeShape(out);
        case kShapeCornerWedge: return generateCornerWedgeShape(out);
        default: out.vertices.clear(); out.indices.clear(); return false;
    }
}

void setShapeInParams(float params[4], int shape) {
    if (!params) return;
    if (shape < kShapeBlock) shape = kShapeBlock;
    if (shape >= kShapeCount) shape = kShapeBlock;
    std::uint32_t bits = 0;
    std::memcpy(&bits, &params[3], sizeof(bits));
    bits = (bits & ~(7u << 16)) | (static_cast<std::uint32_t>(shape) << 16); // bits 16..18 = shape; low 16 spec bits preserved
    std::memcpy(&params[3], &bits, sizeof(bits));
}

int shapeIndexFromParams(const float params[4]) {
    if (!params) return kShapeBlock;
    std::uint32_t bits = 0;
    std::memcpy(&bits, &params[3], sizeof(bits));
    const int shape = static_cast<int>((bits >> 16) & 7u);
    return (shape >= kShapeBlock && shape < kShapeCount) ? shape : kShapeBlock; // values 5..7 = garbage -> Block
}

Runtime::Vec3 effectiveSizeForShape(int shape, Runtime::Vec3 size) {
    if (shape == kShapeCylinder) {
        const float d = std::min(std::fabs(size.y), std::fabs(size.z));
        size.y = d; size.z = d; // old cylinder radius = min(genSize.y,genSize.z)/2 (GeometryGenerator.cpp:725/:769)
    }
    return size; // Ball keeps full Size (ellipsoid radii Size/2, see header); others use Size verbatim
}

int shapeIndexForPart(const Runtime::Instance* part) {
    if (!part) return kShapeBlock;
    if (part->hasProperty("Shape")) { // modern enum int64 (RbxlReader format 18 stores setProperty(name,int64) verbatim, theo #23)
        const int v = static_cast<int>(part->getNumber("Shape", kShapeBlock));
        return (v >= kShapeBlock && v < kShapeCount) ? v : kShapeBlock;
    }
    if (part->hasProperty("shape")) { // 2016 streaming prop (BasicPartInstance.cpp:91): Ball0 Block1 Cylinder2 Special3
        const int v = static_cast<int>(part->getNumber("shape", 1));
        switch (v) {
            case 0: return kShapeBall;
            case 2: return kShapeCylinder;
            case 1: return kShapeBlock;
            default: return kShapeBlock; // Special(3)/garbage -> Block (old setLegacyPartTypeXml default asserts + BLOCK_PART, BasicPartInstance.cpp:127-130)
        }
    }
    const std::string& cls = part->className(); // separate 2016 classes (prod parts() collects only "Part" today; future-proof)
    if (cls == "WedgePart") return kShapeWedge;
    if (cls == "CornerWedgePart") return kShapeCornerWedge;
    return kShapeBlock;
}

VkResult VulkanShapes::create(VkDevice device, VkPhysicalDevice physicalDevice) {
    if (ready_) return VK_SUCCESS;
    if (!device || !physicalDevice) return VK_ERROR_INITIALIZATION_FAILED;
    destroy(VK_NULL_HANDLE); // clear any stale partial state before (re)create
    VkResult result = VK_SUCCESS;
    for (int shape = 0; shape < kShapeCount && result == VK_SUCCESS; ++shape) {
        ShapeMesh mesh;
        if (!generateShapeMesh(shape, mesh)) { result = VK_ERROR_INITIALIZATION_FAILED; break; }
        vertexCounts_[shape] = static_cast<std::uint32_t>(mesh.vertices.size());
        indexCounts_[shape] = static_cast<std::uint32_t>(mesh.indices.size());
        result = createHostBufferShapes(device, physicalDevice, mesh.vertices.data(),
                                        static_cast<VkDeviceSize>(mesh.vertices.size() * sizeof(ShapeVertex)),
                                        VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, vertexBuffers_[shape], vertexMemories_[shape]);
        if (result == VK_SUCCESS)
            result = createHostBufferShapes(device, physicalDevice, mesh.indices.data(),
                                            static_cast<VkDeviceSize>(mesh.indices.size() * sizeof(std::uint16_t)),
                                            VK_BUFFER_USAGE_INDEX_BUFFER_BIT, indexBuffers_[shape], indexMemories_[shape]);
    }
    if (result != VK_SUCCESS) { destroy(device); return result; }
    ready_ = true;
    return VK_SUCCESS;
}

void VulkanShapes::destroy(VkDevice device) {
    if (device) {
        for (int i = 0; i < kShapeCount; ++i) {
            if (vertexBuffers_[i]) vkDestroyBuffer(device, vertexBuffers_[i], nullptr);
            if (vertexMemories_[i]) vkFreeMemory(device, vertexMemories_[i], nullptr);
            if (indexBuffers_[i]) vkDestroyBuffer(device, indexBuffers_[i], nullptr);
            if (indexMemories_[i]) vkFreeMemory(device, indexMemories_[i], nullptr);
        }
    }
    for (int i = 0; i < kShapeCount; ++i) {
        vertexBuffers_[i] = VK_NULL_HANDLE; vertexMemories_[i] = VK_NULL_HANDLE;
        indexBuffers_[i] = VK_NULL_HANDLE; indexMemories_[i] = VK_NULL_HANDLE;
        vertexCounts_[i] = 0; indexCounts_[i] = 0;
    }
    ready_ = false;
}

} // namespace Renderer
} // namespace RobloxPlatform
