// ================================
// 	ROBLOX ENGINE REWRITE
//
//	GLRenderer.cpp - GL skeleton: WGL context + clear/triangle proof + scene path
//
//	TODOS: resize handling, FBO path, real device contract (see agents/gus.md)
// ================================
#include "RobloxPlatform/renderer/gl/GLRenderer.h"
#include "RobloxPlatform/core/LightingMath.h" // Core sun/lamp math (CLAIM #108; GL feeds props + uniforms only)
#include "../../assets/TextureLoader.h" // Assets DDS BC decode (CLAIM #116; same relative-include precedent as VulkanSky)

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <gdiplus.h>

#include <glad/glad.h>

namespace {

// Via wglGetProcAddress (not in glad drop).
typedef HGLRC(WINAPI* PFNWGLCREATECONTEXTATTRIBSARBPROC)(HDC, HGLRC, const int*);
#ifndef WGL_CONTEXT_MAJOR_VERSION_ARB
#define WGL_CONTEXT_MAJOR_VERSION_ARB 0x2091
#define WGL_CONTEXT_MINOR_VERSION_ARB 0x2092
#define WGL_CONTEXT_FLAGS_ARB 0x2094
#define WGL_CONTEXT_PROFILE_MASK_ARB 0x9126
#define WGL_CONTEXT_CORE_PROFILE_BIT_ARB 0x00000001
#endif

struct GLImpl {
    HWND hwnd = nullptr;
    HDC hdc = nullptr;
    HGLRC hglrc = nullptr;
    GLuint vao = 0;
    GLuint vbo = 0;
    GLuint program = 0;
    GLuint sceneVao = 0;
    GLuint sceneVbo = 0;
    GLuint sceneIbo = 0;
    GLuint sceneProgram = 0;
    GLint sceneLocModel = -1;
    GLint sceneLocViewProj = -1;
    GLint sceneLocColor = -1;
    GLint sceneLocTexEnabled = -1;
    GLint sceneLocStudTex = -1;
    GLint sceneLocAmbient = -1;
    GLint sceneLocLamp0 = -1;
    GLint sceneLocLamp1 = -1;
    GLint sceneLocSunDir = -1;
    GLint sceneLocCamPos = -1;
    GLint sceneLocSpecIntensity = -1;
    GLint sceneLocSpecPower = -1;
    GLint sceneLocFogColor = -1;
    GLint sceneLocFogParams = -1;
    GLint sceneLocLightVP = -1;
    GLint sceneLocShadowMap = -1;
    GLint sceneLocGlobalShadows = -1;
    GLint sceneLocMatDiffuse = -1;
    GLint sceneLocMatEnabled = -1;
    GLint sceneLocMatTiling = -1;
    GLint sceneLocUnlit = -1;
    GLint sceneLocStudsEnabled = -1;
    struct ShapeMeshGL { GLuint vao = 0; GLuint vbo = 0; GLuint ibo = 0; std::uint32_t indexCount = 0; bool built = false; }; // per-shape VAO cache slots 0 Block..4 CornerWedge (CLAIM #118)
    ShapeMeshGL shapeMesh[5] = {};
    GLuint matDummyTex = 0; // 1x1 white, bound on texture unit 3 when a material has no diffuse map
    struct MaterialTexGL { std::int32_t enumId = 0; GLuint tex = 0; bool tried = false; }; // per-material diffuse cache (failed loads cached too)
    std::vector<MaterialTexGL> matCache;
    std::string matDir;
    bool matDirTried = false;
    GLuint shadowFbo = 0;
    GLuint shadowTex = 0;
    GLuint shadowProgram = 0;
    GLint shadowLocModel = -1;
    GLint shadowLocLightVP = -1;
    bool shadowFailed = false; // FBO incomplete once -> stay lit (loud once, no retry)
    GLuint studTex = 0;
    int studTexW = 0;
    int studTexH = 0;
    GLuint skyVao = 0;
    GLuint skyProgram = 0;
    GLint skyLocRight = -1;
    GLint skyLocUp = -1;
    GLint skyLocForward = -1;
    GLint skyLocSunDir = -1;
    GLint skyLocHorizon = -1;
    GLint skyLocZenith = -1;
    GLint skyLocCubeTex = -1;
    GLint skyLocCubeEnabled = -1;
    GLuint skyCubeTex = 0;
    int skyCubeSize = 0;
};

const char* kVertexShader =
    "#version 330 core\n"
    "layout(location = 0) in vec2 pos;\n"
    "void main() { gl_Position = vec4(pos, 0.0, 1.0); }\n";
const char* kFragmentShader =
    "#version 330 core\n"
    "out vec4 color;\n"
    "void main() { color = vec4(1.0, 0.0, 0.0, 1.0); }\n";

bool readPixelRGBA(int x, int y, std::uint8_t out[4]) {
    GLubyte px[4] = {0, 0, 0, 0};
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    if (glGetError() != GL_NO_ERROR) {
        return false;
    }
    out[0] = px[0];
    out[1] = px[1];
    out[2] = px[2];
    out[3] = px[3];
    return true;
}

bool channelClose(std::uint8_t actual, float expectedUnit) {
    const int expected = static_cast<int>(expectedUnit * 255.0f + 0.5f);
    int diff = static_cast<int>(actual) - expected;
    if (diff < 0) {
        diff = -diff;
    }
    return diff <= 8;
}

bool colorClose(const std::uint8_t px[4], const float expected[4]) {
    return channelClose(px[0], expected[0]) && channelClose(px[1], expected[1]) &&
           channelClose(px[2], expected[2]);
}

GLuint compileShader(GLenum type, const char* source) {
    GLuint shader = glCreateShader(type);
    if (shader == 0) {
        return 0;
    }
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok != GL_TRUE) {
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

bool buildTriangle(GLImpl* impl) {
    if (impl->program != 0) {
        return true;
    }
    const float verts[6] = {-0.8f, -0.8f, 0.8f, -0.8f, 0.0f, 0.8f};
    GLuint vs = compileShader(GL_VERTEX_SHADER, kVertexShader);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, kFragmentShader);
    if (vs == 0 || fs == 0) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return false;
    }
    GLuint program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (ok != GL_TRUE) {
        glDeleteProgram(program);
        return false;
    }
    glGenVertexArrays(1, &impl->vao);
    glGenBuffers(1, &impl->vbo);
    glBindVertexArray(impl->vao);
    glBindBuffer(GL_ARRAY_BUFFER, impl->vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glBindVertexArray(0);
    impl->program = program;
    return true;
}

const char* kSceneVertexShader =
    "#version 330 core\n"
    "layout(location = 0) in vec3 position;\n"
    "layout(location = 1) in vec3 normal;\n"
    "uniform mat4 uModel;\n"
    "uniform mat4 uViewProj;\n"
    "uniform mat4 uLightVP;\n"
    "out vec3 vNormal;\n"
    "out vec3 vWorldPos;\n"
    "out float vViewW;\n"
    "out vec4 vLightPos;\n"
    "void main() { vWorldPos = (uModel * vec4(position, 1.0)).xyz; vNormal = mat3(uModel) * normal; vec4 clip = uViewProj * vec4(vWorldPos, 1.0); vViewW = clip.w; gl_Position = clip; vLightPos = uLightVP * vec4(vWorldPos, 1.0); } // vViewW = clip.w (old HPosition.w fog input, default.hlsl:96)\n";
const char* kSceneFragmentShader =
    "#version 330 core\n"
    "in vec3 vNormal;\n"
    "in vec3 vWorldPos;\n"
    "in float vViewW;\n"
    "in vec4 vLightPos;\n"
    "uniform vec4 uColor;\n"
    "uniform sampler2D uStudTex;\n"
    "uniform float uTexEnabled;\n"
    "uniform vec3 uAmbientColor;\n"
    "uniform vec3 uLamp0Color;\n"
    "uniform vec3 uLamp1Color;\n"
    "uniform vec3 uSunDir;\n"
    "uniform vec3 uCamPos;\n"
    "uniform float uSpecIntensity;\n"
    "uniform float uSpecPower;\n"
    "uniform vec3 uFogColor;\n"
    "uniform vec4 uFogParams;\n"
    "uniform sampler2D uShadowMap;\n"
    "uniform float uGlobalShadows;\n"
    "uniform sampler2D uMatDiffuse;\n"
    "uniform float uMatEnabled;\n"
    "uniform float uMatTiling;\n"
    "uniform float uUnlit;\n"
    "uniform float uStudsEnabled;\n"
    "out vec4 color;\n"
    "void main() { vec3 n = normalize(vNormal); vec3 sunDir = normalize(uSunDir); float ndotl = dot(n, sunDir); float shadowFactor = 1.0; if (uGlobalShadows > 0.5) { vec3 sc = vLightPos.xyz / vLightPos.w * 0.5 + 0.5; float d = texture(uShadowMap, sc.xy).r; float smShadow = step(d, sc.z) * clamp(9.0 - 20.0 * abs(sc.z - 0.5), 0.0, 1.0); shadowFactor = 1.0 - smShadow; } vec3 irr = uAmbientColor + clamp(ndotl, 0.0, 1.0) * uLamp0Color * shadowFactor + max(-ndotl, 0.0) * uLamp1Color; float stud = 1.0; if (uStudsEnabled > 0.5 && n.y > 0.9) { vec2 f = fract(vWorldPos.xz) - 0.5; stud = 1.0 - 0.18 * smoothstep(0.18, 0.32, length(f)); if (uTexEnabled > 0.5) { float luma = dot(texture(uStudTex, vWorldPos.xz * 0.5).rgb, vec3(0.299, 0.587, 0.114)); stud = 1.0 - 0.18 * clamp((0.77 - luma) / 0.48, 0.0, 1.0); } } vec2 matUV = abs(n.x) > abs(n.y) && abs(n.x) > abs(n.z) ? vWorldPos.zy : (abs(n.z) > abs(n.y) ? vWorldPos.xy : vWorldPos.xz); vec3 albedo = uColor.rgb * (uMatEnabled > 0.5 ? texture(uMatDiffuse, matUV * uMatTiling).rgb : vec3(1.0)); vec3 col = albedo * irr * stud; vec3 V = normalize(uCamPos - vWorldPos); float spec = step(0.0, ndotl) * uSpecIntensity * pow(clamp(dot(n, normalize(sunDir + V)), 0.0, 1.0), uSpecPower); col += uLamp0Color * spec * shadowFactor; if (uUnlit > 0.5) col = uColor.rgb; float fogAlpha = clamp((uFogParams.z - vViewW) * uFogParams.w, 0.0, 1.0); col = mix(uFogColor, col, fogAlpha); color = vec4(clamp(col, 0.0, 1.0), uColor.a); } // fog LAST after specular (old lerp(FogColor,color,saturate(fogF)), default.hlsl:314,323)\n";
constexpr int kShadowMapSizeGL = 1024; // desktop [2] (SceneManager.cpp:305,1479 quality>=14)
const char* kShadowVertexShader =
    "#version 330 core\n"
    "layout(location = 0) in vec3 position;\n"
    "uniform mat4 uLightVP;\n"
    "uniform mat4 uModel;\n"
    "void main() { gl_Position = uLightVP * uModel * vec4(position, 1.0); }\n";
const char* kShadowFragmentShader = // no colour attachment (GL_NONE): depth written by rasterizer only
    "#version 330 core\n"
    "out vec4 outColor;\n"
    "void main() { outColor = vec4(1.0); }\n";
const char* kSkyVertexShader =
    "#version 330 core\n"
    "out vec2 vClip;\n"
    "void main() { vec2 p = vec2(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0); vClip = p; gl_Position = vec4(p, 1.0, 1.0); }\n";
const char* kSkyFragmentShader =
    "#version 330 core\n"
    "in vec2 vClip;\n"
    "uniform vec3 uRight;\n"
    "uniform vec3 uUp;\n"
    "uniform vec3 uForward;\n"
    "uniform vec3 uSunDir;\n"
    "uniform vec3 uHorizon;\n"
    "uniform vec3 uZenith;\n"
    "uniform samplerCube uSkyCube;\n"
    "uniform float uCubeEnabled;\n"
    "out vec4 color;\n"
    "void main() { vec3 dir = normalize(uForward + vClip.x * uRight + vClip.y * uUp); float sunDot = dot(dir, normalize(uSunDir)); vec3 glow = vec3(0.30, 0.28, 0.22) * pow(clamp(sunDot, 0.0, 1.0), 18.0) + vec3(0.32, 0.31, 0.27) * smoothstep(0.93, 0.995, sunDot); vec3 col; if (uCubeEnabled > 0.5) { col = texture(uSkyCube, dir).rgb + glow; } else { float h = pow(clamp(dir.y, 0.0, 1.0), 0.55); col = mix(uHorizon, uZenith, h) + glow; } color = vec4(clamp(col, 0.0, 1.0), 1.0); }\n";
struct SceneVertex { float position[3]; float normal[3]; };
const SceneVertex kSceneVertices[24] = {
    {{-0.5f, -0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}}, {{0.5f, -0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}}, {{0.5f, 0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}}, {{-0.5f, 0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}},
    {{0.5f, -0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}}, {{-0.5f, -0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}}, {{-0.5f, 0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}}, {{0.5f, 0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}},
    {{0.5f, -0.5f, 0.5f}, {1.0f, 0.0f, 0.0f}}, {{0.5f, -0.5f, -0.5f}, {1.0f, 0.0f, 0.0f}}, {{0.5f, 0.5f, -0.5f}, {1.0f, 0.0f, 0.0f}}, {{0.5f, 0.5f, 0.5f}, {1.0f, 0.0f, 0.0f}},
    {{-0.5f, -0.5f, -0.5f}, {-1.0f, 0.0f, 0.0f}}, {{-0.5f, -0.5f, 0.5f}, {-1.0f, 0.0f, 0.0f}}, {{-0.5f, 0.5f, 0.5f}, {-1.0f, 0.0f, 0.0f}}, {{-0.5f, 0.5f, -0.5f}, {-1.0f, 0.0f, 0.0f}},
    {{-0.5f, 0.5f, 0.5f}, {0.0f, 1.0f, 0.0f}}, {{0.5f, 0.5f, 0.5f}, {0.0f, 1.0f, 0.0f}}, {{0.5f, 0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}}, {{-0.5f, 0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}},
    {{-0.5f, -0.5f, -0.5f}, {0.0f, -1.0f, 0.0f}}, {{0.5f, -0.5f, -0.5f}, {0.0f, -1.0f, 0.0f}}, {{0.5f, -0.5f, 0.5f}, {0.0f, -1.0f, 0.0f}}, {{-0.5f, -0.5f, 0.5f}, {0.0f, -1.0f, 0.0f}},
};
const std::uint16_t kSceneIndices[36] = {0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7, 8, 9, 10, 8, 10, 11,
                                        12, 13, 14, 12, 14, 15, 16, 17, 18, 16, 18, 19, 20, 21, 22, 20, 22, 23};
struct ShapeBuilderGL { // unit-shape mesh accumulator (CLAIM #118; flat faces for wedge/cornerwedge, smooth for ball/cylinder side)
    std::vector<SceneVertex> verts;
    std::vector<std::uint16_t> indices;
    void tri(const float a[3], const float b[3], const float c[3], const float n[3]) { // one flat triangle with explicit normal (non-indexed verts)
        const std::uint16_t base = static_cast<std::uint16_t>(verts.size());
        const float* p[3] = {a, b, c};
        for (int i = 0; i < 3; ++i) {
            SceneVertex v{};
            for (int k = 0; k < 3; ++k) { v.position[k] = p[i][k]; v.normal[k] = n[k]; }
            verts.push_back(v);
        }
        indices.push_back(base);
        indices.push_back(static_cast<std::uint16_t>(base + 1));
        indices.push_back(static_cast<std::uint16_t>(base + 2));
    }
};
void flatTriGL(ShapeBuilderGL& bld, const float a[3], const float bb[3], const float c[3], const float interior[3]) { // flat normal auto-oriented outward vs a known interior point
    float e1[3] = {bb[0] - a[0], bb[1] - a[1], bb[2] - a[2]};
    float e2[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
    const float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (len < 1e-9f) return;
    for (int k = 0; k < 3; ++k) n[k] /= len;
    const float cen[3] = {(a[0] + bb[0] + c[0]) / 3.0f, (a[1] + bb[1] + c[1]) / 3.0f, (a[2] + bb[2] + c[2]) / 3.0f};
    const float facing = n[0] * (cen[0] - interior[0]) + n[1] * (cen[1] - interior[1]) + n[2] * (cen[2] - interior[2]);
    if (facing < 0.0f) bld.tri(a, c, bb, n);
    else bld.tri(a, bb, c, n);
}
void flatQuadGL(ShapeBuilderGL& bld, const float a[3], const float bb[3], const float c[3], const float d[3], const float interior[3]) { // quad a-b-c-d as two flat tris
    flatTriGL(bld, a, bb, c, interior);
    flatTriGL(bld, a, c, d, interior);
}
void buildBallMeshGL(std::vector<SceneVertex>& verts, std::vector<std::uint16_t>& indices) { // unit sphere r .5, lat/long 24x16 smooth normals (old tessellationFactor>=6/face v1 equivalent)
    const int lon = 24, lat = 16;
    const float pi = 3.14159265f;
    for (int iy = 0; iy <= lat; ++iy) {
        const float phi = pi * static_cast<float>(iy) / static_cast<float>(lat);
        const float sp = std::sin(phi), cp = std::cos(phi);
        for (int ix = 0; ix <= lon; ++ix) {
            const float th = 2.0f * pi * static_cast<float>(ix) / static_cast<float>(lon);
            SceneVertex v{};
            v.position[0] = 0.5f * sp * std::cos(th);
            v.position[1] = 0.5f * cp;
            v.position[2] = 0.5f * sp * std::sin(th);
            for (int k = 0; k < 3; ++k) v.normal[k] = 2.0f * v.position[k];
            verts.push_back(v);
        }
    }
    const std::uint16_t stride = static_cast<std::uint16_t>(lon + 1);
    for (int iy = 0; iy < lat; ++iy) {
        for (int ix = 0; ix < lon; ++ix) {
            const std::uint16_t a = static_cast<std::uint16_t>(iy * stride + ix), b = static_cast<std::uint16_t>(a + 1), c = static_cast<std::uint16_t>(a + stride), d = static_cast<std::uint16_t>(c + 1);
            indices.push_back(a);
            indices.push_back(c);
            indices.push_back(b);
            indices.push_back(b);
            indices.push_back(c);
            indices.push_back(d);
        }
    }
}
void buildCylinderMeshGL(std::vector<SceneVertex>& verts, std::vector<std::uint16_t>& indices) { // unit cylinder axis X (2016 CYLINDER_PART addCylinder<false>), r .5, caps at +-X, 24 segments
    const int seg = 24;
    const float pi = 3.14159265f;
    auto pushVert = [&verts](float x, float y, float z, float nx, float ny, float nz) -> std::uint16_t {
        SceneVertex v{};
        v.position[0] = x; v.position[1] = y; v.position[2] = z;
        v.normal[0] = nx; v.normal[1] = ny; v.normal[2] = nz;
        verts.push_back(v);
        return static_cast<std::uint16_t>(verts.size() - 1);
    };
    std::vector<std::uint16_t> ringL, ringR; // side rings x=-.5 / +.5 (seam duplicated at i=seg)
    for (int i = 0; i <= seg; ++i) {
        const float th = 2.0f * pi * static_cast<float>(i) / static_cast<float>(seg);
        const float cy = 0.5f * std::cos(th), sz = 0.5f * std::sin(th);
        ringL.push_back(pushVert(-0.5f, cy, sz, 0.0f, std::cos(th), std::sin(th)));
        ringR.push_back(pushVert(0.5f, cy, sz, 0.0f, std::cos(th), std::sin(th)));
    }
    for (int i = 0; i < seg; ++i) {
        indices.push_back(ringL[i]);
        indices.push_back(ringR[i]);
        indices.push_back(ringL[i + 1]);
        indices.push_back(ringL[i + 1]);
        indices.push_back(ringR[i]);
        indices.push_back(ringR[i + 1]);
    }
    for (int s = 0; s < 2; ++s) { // caps: centre + rim fan, flat cap normals
        const float sx = (s == 0) ? -0.5f : 0.5f;
        const float sn = (s == 0) ? -1.0f : 1.0f;
        const std::uint16_t centre = pushVert(sx, 0.0f, 0.0f, sn, 0.0f, 0.0f);
        std::vector<std::uint16_t> rim;
        for (int i = 0; i <= seg; ++i) {
            const float th = 2.0f * pi * static_cast<float>(i) / static_cast<float>(seg);
            rim.push_back(pushVert(sx, 0.5f * std::cos(th), 0.5f * std::sin(th), sn, 0.0f, 0.0f));
        }
        for (int i = 0; i < seg; ++i) {
            indices.push_back(centre);
            indices.push_back(rim[i]);
            indices.push_back(rim[i + 1]);
        }
    }
}
void buildWedgeMeshGL(std::vector<SceneVertex>& verts, std::vector<std::uint16_t>& indices) { // vertex/face sets verbatim old Mesh.cpp makeWedge (unit .5 extents); tall face +Z, slope to -Z bottom, top edge only
    ShapeBuilderGL bld;
    const float v[6][3] = {{0.5f, 0.5f, 0.5f}, {0.5f, -0.5f, 0.5f}, {0.5f, -0.5f, -0.5f}, {-0.5f, 0.5f, 0.5f}, {-0.5f, -0.5f, 0.5f}, {-0.5f, -0.5f, -0.5f}};
    const float interior[3] = {0.0f, -0.25f, 0.0f};
    flatQuadGL(bld, v[0], v[3], v[4], v[1], interior); // back (+Z tall face)
    flatQuadGL(bld, v[3], v[0], v[2], v[5], interior); // front/top slope
    flatTriGL(bld, v[0], v[1], v[2], interior); // right (+X triangle)
    flatTriGL(bld, v[3], v[5], v[4], interior); // left (-X triangle)
    flatQuadGL(bld, v[5], v[2], v[1], v[4], interior); // bottom
    verts = bld.verts;
    indices = bld.indices;
}
void buildCornerWedgeMeshGL(std::vector<SceneVertex>& verts, std::vector<std::uint16_t>& indices) { // verbatim old Mesh.cpp makeCornerWedge: bottom rect + apex (x,y,-z), 2 vertical + 2 ramp faces
    ShapeBuilderGL bld;
    const float v[5][3] = {{0.5f, -0.5f, 0.5f}, {0.5f, -0.5f, -0.5f}, {-0.5f, -0.5f, -0.5f}, {-0.5f, -0.5f, 0.5f}, {0.5f, 0.5f, -0.5f}};
    const float interior[3] = {0.0f, -0.25f, 0.0f};
    flatTriGL(bld, v[0], v[1], v[4], interior); // +X vertical
    flatTriGL(bld, v[0], v[4], v[3], interior); // ramp (y+z plane)
    flatTriGL(bld, v[2], v[3], v[4], interior); // ramp (y-x plane)
    flatQuadGL(bld, v[1], v[0], v[3], v[2], interior); // bottom
    flatTriGL(bld, v[1], v[2], v[4], interior); // -Z vertical
    verts = bld.verts;
    indices = bld.indices;
}
using Mat4 = float[16]; // column-major: m[col*4+row]
void matMultiply(Mat4& out, const Mat4& a, const Mat4& b) {
    Mat4 r{};
    for (int c = 0; c < 4; ++c) for (int row = 0; row < 4; ++row) {
        float sum = 0.0f; for (int k = 0; k < 4; ++k) sum += a[k * 4 + row] * b[c * 4 + k]; r[c * 4 + row] = sum;
    }
    std::memcpy(out, r, sizeof(r));
}
void matPerspectiveGL(Mat4& m, float fovY, float aspect, float nearPlane, float farPlane) { // GL perspRH-no: +f Y, NDC z in [-1,1] (Vulkan variant flips both)
    std::memset(m, 0, sizeof(m)); const float f = 1.0f / std::tan(fovY * 0.5f);
    m[0] = f / aspect; m[5] = f; m[10] = (farPlane + nearPlane) / (nearPlane - farPlane); m[11] = -1.0f;
    m[14] = (2.0f * farPlane * nearPlane) / (nearPlane - farPlane);
}
float sceneFovRadGL(float fovYDeg) { return (fovYDeg > 0.0f && fovYDeg < 180.0f) ? fovYDeg * 0.0174532925f : 1.04719755f; } // invalid fov falls back to 60deg (Vera sceneFovRad)
void makeSceneAxesGL(float xAxis[3], float yAxis[3], float zAxis[3], const float eye[3], const float target[3]) { // right/up/back axes, wave-3 formulas verbatim (x from raw z, then normalize both)
    const float up[3] = {0.0f, 1.0f, 0.0f};
    zAxis[0] = eye[0] - target[0]; zAxis[1] = eye[1] - target[1]; zAxis[2] = eye[2] - target[2];
    xAxis[0] = up[1] * zAxis[2] - up[2] * zAxis[1]; xAxis[1] = up[2] * zAxis[0] - up[0] * zAxis[2]; xAxis[2] = up[0] * zAxis[1] - up[1] * zAxis[0];
    auto normalize3 = [](float v[3]) { const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (len > 0.0f) for (int i = 0; i < 3; ++i) v[i] /= len; return len; };
    if (normalize3(zAxis) <= 0.0f) { zAxis[0] = 0.0f; zAxis[1] = 0.0f; zAxis[2] = 1.0f; }
    if (normalize3(xAxis) <= 0.0f) { xAxis[0] = 1.0f; xAxis[1] = 0.0f; xAxis[2] = 0.0f; }
    yAxis[0] = zAxis[1] * xAxis[2] - zAxis[2] * xAxis[1]; yAxis[1] = zAxis[2] * xAxis[0] - zAxis[0] * xAxis[2]; yAxis[2] = zAxis[0] * xAxis[1] - zAxis[1] * xAxis[0];
}
void makeSceneViewProjGL(Mat4& out, float aspect, const float eye[3], const float target[3], float fovYDeg) { // lookAt(eye,target,+Y up) * perspRH-no(fov,near 1,far 200), Vera axes verbatim
    float xAxis[3]{}; float yAxis[3]{}; float zAxis[3]{};
    makeSceneAxesGL(xAxis, yAxis, zAxis, eye, target);
    Mat4 view{}; Mat4 persp{};
    const float axes[3][3] = {{xAxis[0], xAxis[1], xAxis[2]}, {yAxis[0], yAxis[1], yAxis[2]}, {zAxis[0], zAxis[1], zAxis[2]}};
    for (int row = 0; row < 3; ++row) {
        float dot = 0.0f; for (int c = 0; c < 3; ++c) { view[c * 4 + row] = axes[row][c]; dot += axes[row][c] * eye[c]; }
        view[12 + row] = -dot;
    }
    view[15] = 1.0f;
    matPerspectiveGL(persp, sceneFovRadGL(fovYDeg), aspect, 1.0f, 200.0f);
    matMultiply(out, persp, view);
}
void makeLightVPGL(Mat4& out, const float sunDir[3], const float center[3]) { // sun-POV ortho 128-stud box v1: eye=center-sunDir*80, half 64, near16/far144 (receiver depth .5 at centre, old shadowDepthRadius 64 either side); axes/view construction as makeSceneViewProjGL
    const float eye[3] = {center[0] - sunDir[0] * 80.0f, center[1] - sunDir[1] * 80.0f, center[2] - sunDir[2] * 80.0f};
    float xAxis[3]{}; float yAxis[3]{}; float zAxis[3]{};
    makeSceneAxesGL(xAxis, yAxis, zAxis, eye, center);
    Mat4 view{}; Mat4 ortho{};
    const float axes[3][3] = {{xAxis[0], xAxis[1], xAxis[2]}, {yAxis[0], yAxis[1], yAxis[2]}, {zAxis[0], zAxis[1], zAxis[2]}};
    for (int row = 0; row < 3; ++row) {
        float dot = 0.0f; for (int c = 0; c < 3; ++c) { view[c * 4 + row] = axes[row][c]; dot += axes[row][c] * eye[c]; }
        view[12 + row] = -dot;
    }
    view[15] = 1.0f;
    ortho[0] = 1.0f / 64.0f; ortho[5] = 1.0f / 64.0f; ortho[10] = -2.0f / 128.0f; ortho[14] = -(144.0f + 16.0f) / 128.0f; ortho[15] = 1.0f; // GL ortho RH: NDC z [-1,1] over near16..far144
    matMultiply(out, ortho, view);
}
struct SkyBasisGL { float right[3]; float up[3]; float forward[3]; };
void makeSkyBasisGL(SkyBasisGL& out, float aspect, const float eye[3], const float target[3], float fovYDeg) { // right=xAxis*(aspect*tan), up=yAxis*tan, forward=-zAxis (Vera makeSkyPush basis factors)
    float xAxis[3]{}; float yAxis[3]{}; float zAxis[3]{};
    makeSceneAxesGL(xAxis, yAxis, zAxis, eye, target);
    const float tanHalf = std::tan(sceneFovRadGL(fovYDeg) * 0.5f);
    for (int i = 0; i < 3; ++i) {
        out.right[i] = xAxis[i] * aspect * tanHalf;
        out.up[i] = yAxis[i] * tanHalf;
        out.forward[i] = -zAxis[i];
    }
}
// Lighting sun/lamp math lives in Core (RobloxPlatform::Core::computeSunSolution, vera.md #107); GL feeds props + uniforms only (CLAIM #108).
std::int32_t partShapeGL(const RobloxPlatform::Runtime::Instance* part) { // Shape prop (format18 int64; task values Block0/Ball1/Cylinder2/Wedge3/CornerWedge4, absent/other -> Block)
    const RobloxPlatform::Runtime::Value* sv = part->getProperty("Shape");
    if (sv != nullptr && std::holds_alternative<std::int64_t>(*sv)) {
        const std::int64_t v = std::get<std::int64_t>(*sv);
        if (v >= 0 && v <= 4) return static_cast<std::int32_t>(v);
    }
    return 0;
}
void applyShapeRadiusGL(Mat4& model, const RobloxPlatform::Runtime::Instance* part, std::int32_t shape) { // old min-dimension radius rules baked into model scale (CLAIM #118): Ball diameter=min(size) (GeometryGenerator:1038), Cylinder diameter=min(y,z) axis X (:725)
    if (shape != 1 && shape != 2) return;
    const RobloxPlatform::Runtime::Vec3 size = part->partSize();
    float factors[3] = {1.0f, 1.0f, 1.0f};
    if (shape == 1) {
        const float minD = std::min(size.x, std::min(size.y, size.z));
        const float dims[3] = {size.x, size.y, size.z};
        for (int c = 0; c < 3; ++c) factors[c] = dims[c] > 0.0f ? minD / dims[c] : 1.0f;
    } else {
        const float minYZ = std::min(size.y, size.z);
        factors[1] = size.y > 0.0f ? minYZ / size.y : 1.0f;
        factors[2] = size.z > 0.0f ? minYZ / size.z : 1.0f;
    }
    for (int c = 0; c < 3; ++c) for (int row = 0; row < 3; ++row) model[c * 4 + row] *= factors[c];
}
void makeSceneModelGL(Mat4& out, const RobloxPlatform::Runtime::Instance* part) { // T(pos)*R(cframe row-major)*S(size), column-major (Vera makeSceneModel)
    const RobloxPlatform::Runtime::Vec3 size = part->partSize();
    const RobloxPlatform::Runtime::CFrame cf = part->partCFrame();
    const float sizeCol[3] = {size.x, size.y, size.z};
    std::memset(out, 0, sizeof(Mat4));
    for (int col = 0; col < 3; ++col) for (int row = 0; row < 3; ++row) out[col * 4 + row] = cf.rotation[row * 3 + col] * sizeCol[col];
    out[12] = cf.position.x; out[13] = cf.position.y; out[14] = cf.position.z; out[15] = 1.0f;
}
std::string resolveStudTexturePath() { // env override wins, else content/shared/textures/Studs.png searched upward from cwd and exe dir
    char envPath[MAX_PATH] = {};
    const DWORD envLen = GetEnvironmentVariableA("ROBLOX_STUD_TEXTURE", envPath, sizeof(envPath));
    if (envLen > 0 && envLen < sizeof(envPath)) {
        return envPath;
    }
    char exePath[MAX_PATH] = {};
    std::string exeDir;
    if (GetModuleFileNameA(nullptr, exePath, sizeof(exePath)) > 0) {
        const char* slash = std::strrchr(exePath, '\\');
        if (slash != nullptr) exeDir.assign(exePath, static_cast<std::size_t>(slash - exePath) + 1);
    }
    for (int ups = 0; ups <= 5; ++ups) {
        std::string rel;
        for (int i = 0; i < ups; ++i) rel += "../";
        rel += "content/shared/textures/Studs.png";
        if (GetFileAttributesA(rel.c_str()) != INVALID_FILE_ATTRIBUTES) {
            return rel;
        }
        if (!exeDir.empty() && GetFileAttributesA((exeDir + rel).c_str()) != INVALID_FILE_ATTRIBUTES) {
            return exeDir + rel;
        }
    }
    return std::string();
}
std::string resolveSkyCubemapDir() { // env ROBLOX_SKY_TEXTURE_DIR wins verbatim, else content/shared/sky searched upward from cwd and exe dir (stud pattern)
    char envPath[MAX_PATH] = {};
    const DWORD envLen = GetEnvironmentVariableA("ROBLOX_SKY_TEXTURE_DIR", envPath, sizeof(envPath));
    if (envLen > 0 && envLen < sizeof(envPath)) {
        return envPath;
    }
    char exePath[MAX_PATH] = {};
    std::string exeDir;
    if (GetModuleFileNameA(nullptr, exePath, sizeof(exePath)) > 0) {
        const char* slash = std::strrchr(exePath, '\\');
        if (slash != nullptr) exeDir.assign(exePath, static_cast<std::size_t>(slash - exePath) + 1);
    }
    for (int ups = 0; ups <= 5; ++ups) {
        std::string rel;
        for (int i = 0; i < ups; ++i) rel += "../";
        rel += "content/shared/sky";
        if (GetFileAttributesA((rel + "/null_plainsky512_up.jpg").c_str()) != INVALID_FILE_ATTRIBUTES) {
            return rel;
        }
        if (!exeDir.empty() && GetFileAttributesA((exeDir + rel + "/null_plainsky512_up.jpg").c_str()) != INVALID_FILE_ATTRIBUTES) {
            return exeDir + rel;
        }
    }
    return std::string();
}
struct MaterialInfoGL { const char* dir; float tiling; float specPower; float specStrength; bool hasDiffuse; bool unlit; }; // Tier-B scalar table (research-materials-map.md sec5.2/6; enum ids PartMaterial.h hex)
MaterialInfoGL getMaterialInfoGL(std::int32_t enumId) { // plastic diffuse=false: its .dds IS the studs atlas (old plastic.hlsl studs.r*2 @UvStuds) - GL stud path already carries that semantic (CLAIM #116)
    switch (enumId) {
        case 0x0100: return {"plastic", 1.3f, 9.0f, 0.400f, false, false};
        case 0x0110: return {nullptr, 1.0f, 81.0f, 0.749f, false, false};
        case 0x0120: return {nullptr, 1.0f, 0.0f, 0.0f, false, true};
        case 0x0200: return {"wood", 0.2f, 32.0f, 0.251f, true, false};
        case 0x0210: return {"woodplanks", 0.2f, 53.0f, 0.278f, true, false};
        case 0x0310: return {"marble", 0.1f, 54.0f, 0.702f, true, false};
        case 0x0320: return {"slate", 0.1f, 20.0f, 0.141f, true, false};
        case 0x0330: return {"concrete", 0.15f, 22.0f, 0.149f, true, false};
        case 0x0340: return {"granite", 0.1f, 24.0f, 0.188f, true, false};
        case 0x0350: return {"brick", 0.125f, 44.0f, 0.129f, true, false};
        case 0x0360: return {"pebble", 0.1f, 22.0f, 0.071f, true, false};
        case 0x0370: return {"cobblestone", 0.2f, 22.0f, 0.212f, true, false}; // wang tiling 0.0675 + wangIndex not bound v1
        case 0x0410: return {"rust", 0.1f, 103.0f, 0.349f, true, false};
        case 0x0420: return {"diamondplate", 0.2f, 160.0f, 0.902f, true, false};
        case 0x0430: return {"aluminum", 0.1f, 240.0f, 0.933f, true, false};
        case 0x0440: return {"metal", 0.2f, 120.0f, 0.800f, true, false};
        case 0x0500: return {"grass", 0.15f, 18.0f, 0.169f, true, false};
        case 0x0510: return {"sand", 0.1f, 6.0f, 0.071f, true, false};
        case 0x0520: return {"fabric", 0.15f, 16.0f, 0.031f, true, false};
        case 0x0600: return {"ice", 0.1f, 190.0f, 1.000f, true, false};
        default: return {nullptr, 1.0f, 50.0f, 0.0f, false, false}; // terrain-only/water/legacy/unknown/absent: old default-branch scalars, colour-only
    }
}
std::string resolveMaterialsDirGL(GLImpl* impl) { // cached; env ROBLOX_MATERIAL_DIR wins, else content/shared/materials upward from cwd and exe dir (stud/sky pattern)
    if (impl->matDirTried) {
        return impl->matDir;
    }
    impl->matDirTried = true;
    char envPath[MAX_PATH] = {};
    const DWORD envLen = GetEnvironmentVariableA("ROBLOX_MATERIAL_DIR", envPath, sizeof(envPath));
    if (envLen > 0 && envLen < sizeof(envPath)) {
        impl->matDir = envPath;
        return impl->matDir;
    }
    char exePath[MAX_PATH] = {};
    std::string exeDir;
    if (GetModuleFileNameA(nullptr, exePath, sizeof(exePath)) > 0) {
        const char* slash = std::strrchr(exePath, '\\');
        if (slash != nullptr) exeDir.assign(exePath, static_cast<std::size_t>(slash - exePath) + 1);
    }
    for (int ups = 0; ups <= 5; ++ups) {
        std::string rel;
        for (int i = 0; i < ups; ++i) rel += "../";
        rel += "content/shared/materials";
        if (GetFileAttributesA((rel + "/brick/diffuse.dds").c_str()) != INVALID_FILE_ATTRIBUTES) {
            impl->matDir = rel;
            return impl->matDir;
        }
        if (!exeDir.empty() && GetFileAttributesA((exeDir + rel + "/brick/diffuse.dds").c_str()) != INVALID_FILE_ATTRIBUTES) {
            impl->matDir = exeDir + rel;
            return impl->matDir;
        }
    }
    return impl->matDir;
}
GLuint getMaterialTextureGL(GLImpl* impl, std::int32_t enumId, const MaterialInfoGL& info) { // cached diffuse upload (BC decode via Assets TextureLoader); 0 = colour-only fallback (loud once per material)
    for (const GLImpl::MaterialTexGL& slot : impl->matCache) {
        if (slot.enumId == enumId) return slot.tex;
    }
    GLImpl::MaterialTexGL slot;
    slot.enumId = enumId;
    slot.tried = true;
    impl->matCache.push_back(slot);
    if (info.dir == nullptr) {
        return 0;
    }
    const std::string dir = resolveMaterialsDirGL(impl);
    if (dir.empty()) {
        std::fprintf(stderr, "gus-mat: materials dir unresolved, colour-only fallback\n");
        return 0;
    }
    const std::string path = dir + "/" + info.dir + "/diffuse.dds";
    RobloxPlatform::Assets::LoadedImage img;
    if (!RobloxPlatform::Assets::loadImageDDSRGBA8(path.c_str(), img)) {
        std::fprintf(stderr, "gus-mat: diffuse decode failed %s, colour-only fallback\n", path.c_str());
        return 0;
    }
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(img.width), static_cast<GLsizei>(img.height), 0, GL_RGBA, GL_UNSIGNED_BYTE, img.rgba.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
    impl->matCache.back().tex = tex;
    std::fprintf(stderr, "gus-mat: %s diffuse %ux%u loaded\n", info.dir, img.width, img.height);
    return tex;
}
struct SkyFaceGL { const char* suffix; GLenum target; int rotate; }; // old Sky.cpp:350-355 NORM_X=rt/+Y=up/+Z=bk/-X=lf/-Y=dn/-Z=ft (GL/Vulkan cube order PX,NX,PY,NY,PZ,NZ); rotate = measured upload turns (up 1 = Vera k1; dn 1 = conjugate of her Vulkan k3, GL -Y table flip - rt-bottom strip matches dn-top strip fwd MAD 0.9 in PIL, GPU edge straddle proven)
const SkyFaceGL kSkyFacesGL[6] = {
    {"rt", GL_TEXTURE_CUBE_MAP_POSITIVE_X, 0}, {"lf", GL_TEXTURE_CUBE_MAP_NEGATIVE_X, 0},
    {"up", GL_TEXTURE_CUBE_MAP_POSITIVE_Y, 1}, {"dn", GL_TEXTURE_CUBE_MAP_NEGATIVE_Y, 1},
    {"bk", GL_TEXTURE_CUBE_MAP_POSITIVE_Z, 0}, {"ft", GL_TEXTURE_CUBE_MAP_NEGATIVE_Z, 0},
};
bool loadImageFileRGBA(const char* pathUtf8, int& outW, int& outH, std::vector<unsigned char>& outBottomUpRGBA) { // tiny GDI+ loader: any GDI+-readable image -> bottom-up RGBA8 rows for glTexImage2D
    const int wideLen = MultiByteToWideChar(CP_UTF8, 0, pathUtf8, -1, nullptr, 0);
    if (wideLen <= 0) {
        return false;
    }
    std::vector<wchar_t> wide(static_cast<std::size_t>(wideLen));
    if (MultiByteToWideChar(CP_UTF8, 0, pathUtf8, -1, wide.data(), wideLen) <= 0) {
        return false;
    }
    Gdiplus::GdiplusStartupInput startupInput;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &startupInput, nullptr) != Gdiplus::Ok) {
        return false;
    }
    bool ok = false;
    Gdiplus::Bitmap* bmp = Gdiplus::Bitmap::FromFile(wide.data(), FALSE);
    if (bmp != nullptr && bmp->GetLastStatus() == Gdiplus::Ok) {
        const int w = static_cast<int>(bmp->GetWidth());
        const int h = static_cast<int>(bmp->GetHeight());
        Gdiplus::BitmapData data{};
        const Gdiplus::Rect rect(0, 0, w, h);
        if (w > 0 && h > 0 && bmp->LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &data) == Gdiplus::Ok) {
            outBottomUpRGBA.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4, 0);
            const bool memoryBottomUp = data.Stride >= 0;
            for (int y = 0; y < h; ++y) {
                const long rowOffset = memoryBottomUp ? static_cast<long>(y) * data.Stride : static_cast<long>(h - 1 - y) * data.Stride;
                const unsigned char* src = reinterpret_cast<const unsigned char*>(data.Scan0) + rowOffset;
                unsigned char* dst = outBottomUpRGBA.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(w) * 4;
                for (int x = 0; x < w; ++x) {
                    const unsigned char* px = src + static_cast<std::size_t>(x) * 4;
                    const unsigned int a = px[3];
                    unsigned int r = px[2];
                    unsigned int g = px[1];
                    unsigned int b = px[0];
                    if (a > 0 && a < 255) {
                        r = (r * 255 + a / 2) / a; if (r > 255) r = 255;
                        g = (g * 255 + a / 2) / a; if (g > 255) g = 255;
                        b = (b * 255 + a / 2) / a; if (b > 255) b = 255;
                    }
                    dst[x * 4] = static_cast<unsigned char>(r);
                    dst[x * 4 + 1] = static_cast<unsigned char>(g);
                    dst[x * 4 + 2] = static_cast<unsigned char>(b);
                    dst[x * 4 + 3] = static_cast<unsigned char>(a);
                }
            }
            bmp->UnlockBits(&data);
            outW = w;
            outH = h;
            ok = true;
        }
    }
    if (bmp != nullptr) delete bmp;
    Gdiplus::GdiplusShutdown(token);
    return ok;
}
void rotateSkyFaceRGBA(std::vector<unsigned char>& px, int n, int rotate) { // Vera #102 turns on the loader buffer (both loaders emit top-down rows, verified by probe): 1 = dst(x,y)=src(y,n-1-x), 3 = dst(x,y)=src(n-1-y,x)
    if (rotate == 0 || n <= 0) {
        return;
    }
    std::vector<unsigned char> dst = px;
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) {
            const int sx = (rotate == 1) ? y : n - 1 - y;
            const int sy = (rotate == 1) ? n - 1 - x : x;
            const unsigned char* s = &px[(static_cast<std::size_t>(sy) * static_cast<std::size_t>(n) + static_cast<std::size_t>(sx)) * 4];
            unsigned char* d = &dst[(static_cast<std::size_t>(y) * static_cast<std::size_t>(n) + static_cast<std::size_t>(x)) * 4];
            d[0] = s[0];
            d[1] = s[1];
            d[2] = s[2];
            d[3] = s[3];
        }
    }
    px.swap(dst);
}
bool buildScene(GLImpl* impl) { // cached unit-cube VAO/VBO/IBO + GLSL330 program, created once per context
    if (impl->sceneProgram != 0) {
        return true;
    }
    GLuint vs = compileShader(GL_VERTEX_SHADER, kSceneVertexShader);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, kSceneFragmentShader);
    if (vs == 0 || fs == 0) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return false;
    }
    GLuint program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (ok != GL_TRUE) {
        glDeleteProgram(program);
        return false;
    }
    glGenVertexArrays(1, &impl->sceneVao);
    glGenBuffers(1, &impl->sceneVbo);
    glGenBuffers(1, &impl->sceneIbo);
    glBindVertexArray(impl->sceneVao);
    glBindBuffer(GL_ARRAY_BUFFER, impl->sceneVbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kSceneVertices), kSceneVertices, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, impl->sceneIbo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(kSceneIndices), kSceneIndices, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), reinterpret_cast<const void*>(sizeof(float) * 3));
    glBindVertexArray(0);
    impl->shapeMesh[0] = {impl->sceneVao, impl->sceneVbo, impl->sceneIbo, 36, true}; // slot 0 Block = cube VAO above (CLAIM #118)
    { // per-shape VAOs 1..4 from unit generators, created once with the scene program
        auto buildMesh = [impl](int slot, const std::vector<SceneVertex>& verts, const std::vector<std::uint16_t>& indices) {
            GLImpl::ShapeMeshGL& mesh = impl->shapeMesh[slot];
            glGenVertexArrays(1, &mesh.vao);
            glGenBuffers(1, &mesh.vbo);
            glGenBuffers(1, &mesh.ibo);
            glBindVertexArray(mesh.vao);
            glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * sizeof(SceneVertex)), verts.data(), GL_STATIC_DRAW);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.ibo);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indices.size() * sizeof(std::uint16_t)), indices.data(), GL_STATIC_DRAW);
            glEnableVertexAttribArray(0);
            glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), nullptr);
            glEnableVertexAttribArray(1);
            glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(SceneVertex), reinterpret_cast<const void*>(sizeof(float) * 3));
            glBindVertexArray(0);
            mesh.indexCount = static_cast<std::uint32_t>(indices.size());
            mesh.built = true;
        };
        std::vector<SceneVertex> verts;
        std::vector<std::uint16_t> indices;
        buildBallMeshGL(verts, indices);
        buildMesh(1, verts, indices);
        verts.clear();
        indices.clear();
        buildCylinderMeshGL(verts, indices);
        buildMesh(2, verts, indices);
        verts.clear();
        indices.clear();
        buildWedgeMeshGL(verts, indices);
        buildMesh(3, verts, indices);
        verts.clear();
        indices.clear();
        buildCornerWedgeMeshGL(verts, indices);
        buildMesh(4, verts, indices);
    }
    impl->sceneProgram = program;
    impl->sceneLocModel = glGetUniformLocation(program, "uModel");
    impl->sceneLocViewProj = glGetUniformLocation(program, "uViewProj");
    impl->sceneLocColor = glGetUniformLocation(program, "uColor");
    impl->sceneLocTexEnabled = glGetUniformLocation(program, "uTexEnabled");
    impl->sceneLocStudTex = glGetUniformLocation(program, "uStudTex");
    impl->sceneLocAmbient = glGetUniformLocation(program, "uAmbientColor");
    impl->sceneLocLamp0 = glGetUniformLocation(program, "uLamp0Color");
    impl->sceneLocLamp1 = glGetUniformLocation(program, "uLamp1Color");
    impl->sceneLocSunDir = glGetUniformLocation(program, "uSunDir");
    impl->sceneLocCamPos = glGetUniformLocation(program, "uCamPos");
    impl->sceneLocSpecIntensity = glGetUniformLocation(program, "uSpecIntensity");
    impl->sceneLocSpecPower = glGetUniformLocation(program, "uSpecPower");
    impl->sceneLocFogColor = glGetUniformLocation(program, "uFogColor");
    impl->sceneLocFogParams = glGetUniformLocation(program, "uFogParams");
    impl->sceneLocLightVP = glGetUniformLocation(program, "uLightVP");
    impl->sceneLocShadowMap = glGetUniformLocation(program, "uShadowMap");
    impl->sceneLocGlobalShadows = glGetUniformLocation(program, "uGlobalShadows");
    impl->sceneLocMatDiffuse = glGetUniformLocation(program, "uMatDiffuse");
    impl->sceneLocMatEnabled = glGetUniformLocation(program, "uMatEnabled");
    impl->sceneLocMatTiling = glGetUniformLocation(program, "uMatTiling");
    impl->sceneLocUnlit = glGetUniformLocation(program, "uUnlit");
    impl->sceneLocStudsEnabled = glGetUniformLocation(program, "uStudsEnabled");
    const std::string studPath = resolveStudTexturePath();
    int texW = 0;
    int texH = 0;
    std::vector<unsigned char> texPixels;
    if (!studPath.empty() && loadImageFileRGBA(studPath.c_str(), texW, texH, texPixels)) {
        glGenTextures(1, &impl->studTex);
        glBindTexture(GL_TEXTURE_2D, impl->studTex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, texW, texH, 0, GL_RGBA, GL_UNSIGNED_BYTE, texPixels.data());
        glGenerateMipmap(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, 0);
        impl->studTexW = texW;
        impl->studTexH = texH;
        std::fprintf(stderr, "gus-tex: stud texture loaded %dx%d from %s\n", texW, texH, studPath.c_str());
    } else {
        std::fprintf(stderr, "gus-tex: stud texture unavailable, procedural stud fallback\n");
    }
    glUseProgram(program);
    glUniform1f(impl->sceneLocTexEnabled, impl->studTex != 0 ? 1.0f : 0.0f);
    glUniform1i(impl->sceneLocStudTex, 0);
    glUniform1f(impl->sceneLocSpecPower, 64.0f); // Vera v1 global HQ specular (kSceneSpecPower/kSceneSpecStrength, CLAIM #108 retires GL 0.15/20 placeholders); per-material Tier-B scalars override per draw (CLAIM #116)
    glUniform1f(impl->sceneLocSpecIntensity, 0.35f);
    if (impl->matDummyTex == 0) {
        const std::uint8_t whitePx[4] = {255, 255, 255, 255};
        glGenTextures(1, &impl->matDummyTex);
        glBindTexture(GL_TEXTURE_2D, impl->matDummyTex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, whitePx);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    glUseProgram(0);
    return true;
}
bool buildSky(GLImpl* impl) { // cached sky program + empty VAO (fullscreen triangle via gl_VertexID, no vertex buffers), created once per context
    if (impl->skyProgram != 0) {
        return true;
    }
    GLuint vs = compileShader(GL_VERTEX_SHADER, kSkyVertexShader);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, kSkyFragmentShader);
    if (vs == 0 || fs == 0) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return false;
    }
    GLuint program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (ok != GL_TRUE) {
        glDeleteProgram(program);
        return false;
    }
    glGenVertexArrays(1, &impl->skyVao);
    impl->skyProgram = program;
    impl->skyLocRight = glGetUniformLocation(program, "uRight");
    impl->skyLocUp = glGetUniformLocation(program, "uUp");
    impl->skyLocForward = glGetUniformLocation(program, "uForward");
    impl->skyLocSunDir = glGetUniformLocation(program, "uSunDir");
    impl->skyLocHorizon = glGetUniformLocation(program, "uHorizon");
    impl->skyLocZenith = glGetUniformLocation(program, "uZenith");
    impl->skyLocCubeTex = glGetUniformLocation(program, "uSkyCube");
    impl->skyLocCubeEnabled = glGetUniformLocation(program, "uCubeEnabled");
    const std::string skyDir = resolveSkyCubemapDir();
    bool cubeOk = !skyDir.empty();
    int faceSize = 0;
    if (cubeOk) { // all 6 faces via the GDI+ seam, square + same size required else gradient fallback
        const std::string sep = (!skyDir.empty() && (skyDir.back() == '/' || skyDir.back() == '\\')) ? "" : "/";
        GLuint cubeTex = 0;
        glGenTextures(1, &cubeTex);
        glBindTexture(GL_TEXTURE_CUBE_MAP, cubeTex);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        for (const SkyFaceGL& face : kSkyFacesGL) {
            const std::string facePath = skyDir + sep + "null_plainsky512_" + face.suffix + ".jpg";
            int faceW = 0;
            int faceH = 0;
            std::vector<unsigned char> facePixels;
            if (!loadImageFileRGBA(facePath.c_str(), faceW, faceH, facePixels) || faceW <= 0 || faceW != faceH ||
                (faceSize != 0 && faceW != faceSize)) {
                cubeOk = false;
                break;
            }
            faceSize = faceW;
            rotateSkyFaceRGBA(facePixels, faceW, face.rotate);
            glTexImage2D(face.target, 0, GL_RGBA8, faceW, faceH, 0, GL_RGBA, GL_UNSIGNED_BYTE, facePixels.data());
        }
        if (cubeOk) {
            glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
            impl->skyCubeTex = cubeTex;
            impl->skyCubeSize = faceSize;
            std::fprintf(stderr, "gus-sky: cubemap loaded %dx%d from %s (up/dn uploaded rotated)\n", faceSize, faceSize, skyDir.c_str());
        } else {
            glDeleteTextures(1, &cubeTex);
        }
        glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    }
    if (!cubeOk) {
        std::fprintf(stderr, "gus-sky: cubemap unavailable, gradient fallback\n");
    }
    glUseProgram(program);
    glUniform1i(impl->skyLocCubeTex, 1);
    glUniform1f(impl->skyLocCubeEnabled, impl->skyCubeTex != 0 ? 1.0f : 0.0f);
    glUseProgram(0);
    return true;
}
bool buildShadow(GLImpl* impl) { // cached 1024 DEPTH24 FBO + depth-only program, created once; false = stay lit (loud once, no retry)
    if (impl->shadowProgram != 0) {
        return impl->shadowTex != 0;
    }
    if (impl->shadowFailed) {
        return false;
    }
    GLuint vs = compileShader(GL_VERTEX_SHADER, kShadowVertexShader);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, kShadowFragmentShader);
    if (vs == 0 || fs == 0) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        std::fprintf(stderr, "gus-shadow: depth program compile failed, shadows disabled\n");
        impl->shadowFailed = true;
        return false;
    }
    GLuint program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (ok != GL_TRUE) {
        glDeleteProgram(program);
        std::fprintf(stderr, "gus-shadow: depth program link failed, shadows disabled\n");
        impl->shadowFailed = true;
        return false;
    }
    impl->shadowProgram = program;
    impl->shadowLocLightVP = glGetUniformLocation(program, "uLightVP");
    impl->shadowLocModel = glGetUniformLocation(program, "uModel");
    glGenTextures(1, &impl->shadowTex);
    glBindTexture(GL_TEXTURE_2D, impl->shadowTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, kShadowMapSizeGL, kShadowMapSizeGL, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenFramebuffers(1, &impl->shadowFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, impl->shadowFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, impl->shadowTex, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        std::fprintf(stderr, "gus-shadow: depth FBO incomplete (0x%x), shadows disabled\n", static_cast<unsigned>(status));
        glDeleteTextures(1, &impl->shadowTex);
        impl->shadowTex = 0;
        glDeleteFramebuffers(1, &impl->shadowFbo);
        impl->shadowFbo = 0;
        glDeleteProgram(impl->shadowProgram);
        impl->shadowProgram = 0;
        impl->shadowFailed = true;
        return false;
    }
    std::fprintf(stderr, "gus-shadow: depth map %dx%d ready\n", kShadowMapSizeGL, kShadowMapSizeGL);
    return true;
}
void deleteGlObjects(GLImpl* impl) {
    if (impl->studTex != 0) {
        glDeleteTextures(1, &impl->studTex);
        impl->studTex = 0;
        impl->studTexW = 0;
        impl->studTexH = 0;
    }
    if (impl->skyCubeTex != 0) {
        glDeleteTextures(1, &impl->skyCubeTex);
        impl->skyCubeTex = 0;
        impl->skyCubeSize = 0;
    }
    if (impl->shadowTex != 0) {
        glDeleteTextures(1, &impl->shadowTex);
        impl->shadowTex = 0;
    }
    if (impl->shadowFbo != 0) {
        glDeleteFramebuffers(1, &impl->shadowFbo);
        impl->shadowFbo = 0;
    }
    if (impl->shadowProgram != 0) {
        glDeleteProgram(impl->shadowProgram);
        impl->shadowProgram = 0;
    }
    impl->shadowFailed = false;
    for (GLImpl::MaterialTexGL& slot : impl->matCache) {
        if (slot.tex != 0) {
            glDeleteTextures(1, &slot.tex);
            slot.tex = 0;
        }
    }
    impl->matCache.clear();
    impl->matDir.clear();
    impl->matDirTried = false;
    if (impl->matDummyTex != 0) {
        glDeleteTextures(1, &impl->matDummyTex);
        impl->matDummyTex = 0;
    }
    for (int s = 1; s < 5; ++s) { // shape slots 1..4 (slot 0 deleted with sceneVao/Vbo/Ibo above)
        GLImpl::ShapeMeshGL& mesh = impl->shapeMesh[s];
        if (mesh.ibo != 0) {
            glDeleteBuffers(1, &mesh.ibo);
            mesh.ibo = 0;
        }
        if (mesh.vbo != 0) {
            glDeleteBuffers(1, &mesh.vbo);
            mesh.vbo = 0;
        }
        if (mesh.vao != 0) {
            glDeleteVertexArrays(1, &mesh.vao);
            mesh.vao = 0;
        }
        mesh.indexCount = 0;
        mesh.built = false;
    }
    if (impl->skyProgram != 0) {
        glDeleteProgram(impl->skyProgram);
        impl->skyProgram = 0;
    }
    if (impl->skyVao != 0) {
        glDeleteVertexArrays(1, &impl->skyVao);
        impl->skyVao = 0;
    }
    if (impl->sceneProgram != 0) {
        glDeleteProgram(impl->sceneProgram);
        impl->sceneProgram = 0;
    }
    if (impl->sceneIbo != 0) {
        glDeleteBuffers(1, &impl->sceneIbo);
        impl->sceneIbo = 0;
    }
    if (impl->sceneVbo != 0) {
        glDeleteBuffers(1, &impl->sceneVbo);
        impl->sceneVbo = 0;
    }
    if (impl->sceneVao != 0) {
        glDeleteVertexArrays(1, &impl->sceneVao);
        impl->sceneVao = 0;
    }
    if (impl->program != 0) {
        glDeleteProgram(impl->program);
        impl->program = 0;
    }
    if (impl->vbo != 0) {
        glDeleteBuffers(1, &impl->vbo);
        impl->vbo = 0;
    }
    if (impl->vao != 0) {
        glDeleteVertexArrays(1, &impl->vao);
        impl->vao = 0;
    }
}

} // namespace
#endif // defined(_WIN32)

namespace RobloxPlatform {
namespace Renderer {

GLRenderer::GLRenderer() = default;

GLRenderer::~GLRenderer() {
    shutdown();
}

bool GLRenderer::createContext(Platform::NativeWindowHandle window) {
    return createContextInternal(window, false);
}

bool GLRenderer::createPresentContext(void* hwnd) {
    return createContextInternal(static_cast<Platform::NativeWindowHandle>(hwnd), true);
}

bool GLRenderer::createContextInternal(Platform::NativeWindowHandle window, bool requireDoubleBuffer) {
#if !defined(_WIN32)
    (void)window;
    (void)requireDoubleBuffer;
    return false;
#else
    shutdown();
    std::memset(lastClear_, 0, sizeof(lastClear_));
    std::memset(lastTriCenter_, 0, sizeof(lastTriCenter_));
    std::memset(lastPresentCenter_, 0, sizeof(lastPresentCenter_));
    std::memset(lastPresentCorner_, 0, sizeof(lastPresentCorner_));
    std::memset(lastSceneCenter_, 0, sizeof(lastSceneCenter_));
    lastResult_ = false;
    glVersion_.clear();
    glVendor_.clear();
    glMajor_ = 0;
    glMinor_ = 0;

    HWND hwnd = static_cast<HWND>(window);
    if (hwnd == nullptr || !IsWindow(hwnd)) {
        return false;
    }
    HDC hdc = GetDC(hwnd);
    if (hdc == nullptr) {
        return false;
    }

    GLImpl* impl = new GLImpl();
    impl->hwnd = hwnd;
    impl->hdc = hdc;

    int pfIndex = 0;
    PIXELFORMATDESCRIPTOR current{};
    const int existingPf = GetPixelFormat(hdc);
    if (existingPf != 0 &&
        DescribePixelFormat(hdc, existingPf, sizeof(current), &current) != 0 &&
        (current.dwFlags & PFD_SUPPORT_OPENGL) != 0 &&
        (!requireDoubleBuffer || (current.dwFlags & PFD_DOUBLEBUFFER) != 0)) {
        pfIndex = existingPf;
    } else {
        PIXELFORMATDESCRIPTOR pfd{};
        pfd.nSize = sizeof(pfd);
        pfd.nVersion = 1;
        pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        pfd.iPixelType = PFD_TYPE_RGBA;
        pfd.cColorBits = 32;
        pfd.cDepthBits = 24;
        pfd.cStencilBits = 8;
        pfd.iLayerType = PFD_MAIN_PLANE;
        pfIndex = ChoosePixelFormat(hdc, &pfd);
        if (pfIndex == 0 || !SetPixelFormat(hdc, pfIndex, &pfd)) {
            std::printf("GUS_DIAG pf=%d err=%lu\n", pfIndex, (unsigned long)GetLastError());
            delete impl;
            ReleaseDC(hwnd, hdc);
            return false;
        }
    }
    (void)pfIndex;

    HGLRC legacy = wglCreateContext(hdc);
    if (legacy == nullptr || !wglMakeCurrent(hdc, legacy)) {
        std::printf("GUS_DIAG legacy=%p err=%lu\n", (void*)legacy, (unsigned long)GetLastError());
        if (legacy) wglDeleteContext(legacy);
        delete impl;
        ReleaseDC(hwnd, hdc);
        return false;
    }

    HGLRC ctx = legacy;
    PFNWGLCREATECONTEXTATTRIBSARBPROC createAttribs =
        reinterpret_cast<PFNWGLCREATECONTEXTATTRIBSARBPROC>(
            wglGetProcAddress("wglCreateContextAttribsARB"));
    if (createAttribs != nullptr) {
        const int versions[2][2] = {{4, 3}, {3, 3}};
        for (const auto& v : versions) {
            const int attribs[] = {
                WGL_CONTEXT_MAJOR_VERSION_ARB, v[0],
                WGL_CONTEXT_MINOR_VERSION_ARB, v[1],
                WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB,
                WGL_CONTEXT_FLAGS_ARB, 0,
                0,
            };
            HGLRC core = createAttribs(hdc, nullptr, attribs);
            if (core != nullptr) {
                ctx = core;
                break;
            }
        }
    }
    if (ctx != legacy) {
        wglMakeCurrent(hdc, ctx);
        wglDeleteContext(legacy);
    }
    impl->hglrc = ctx;

    const int loaded = gladLoaderLoadGL();
    if (loaded == 0) {
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(ctx);
        delete impl;
        ReleaseDC(hwnd, hdc);
        return false;
    }

    const unsigned char* version = glGetString(GL_VERSION);
    const unsigned char* vendor = glGetString(GL_VENDOR);
    if (version) glVersion_ = reinterpret_cast<const char*>(version);
    if (vendor) glVendor_ = reinterpret_cast<const char*>(vendor);
    if (!glVersion_.empty()) {
        glMajor_ = std::atoi(glVersion_.c_str());
        const char* dot = std::strchr(glVersion_.c_str(), '.');
        if (dot) glMinor_ = std::atoi(dot + 1);
    }
    while (glGetError() != GL_NO_ERROR) {
    }

    impl_ = impl;
    contextCreated_ = true;
    return true;
#endif
}

bool GLRenderer::runSkeletonProof() {
#if !defined(_WIN32)
    std::printf("GUS_SKELETON clear=0,0,0 triCenter=0,0,0 result=false\n");
    lastResult_ = false;
    return false;
#else
    std::memset(lastClear_, 0, sizeof(lastClear_));
    std::memset(lastTriCenter_, 0, sizeof(lastTriCenter_));
    lastResult_ = false;

    GLImpl* impl = static_cast<GLImpl*>(impl_);
    bool ok = contextCreated_ && impl != nullptr && impl->hglrc != nullptr &&
              wglGetCurrentContext() == impl->hglrc;

    RECT client{};
    if (ok && GetClientRect(impl->hwnd, &client)) {
        const int w = static_cast<int>(client.right - client.left);
        const int h = static_cast<int>(client.bottom - client.top);
        if (w > 0 && h > 0) {
            glViewport(0, 0, w, h);
            glDisable(GL_DEPTH_TEST);
            glDisable(GL_BLEND);
            glClearColor(kClearColor[0], kClearColor[1], kClearColor[2], kClearColor[3]);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            glFinish();
            readPixelRGBA(0, 0, lastClear_); // corner; triangle misses it

            if (buildTriangle(impl)) {
                glUseProgram(impl->program);
                glBindVertexArray(impl->vao);
                glDrawArrays(GL_TRIANGLES, 0, 3);
                glBindVertexArray(0);
                glUseProgram(0);
                glFinish();
            }
            readPixelRGBA(w / 2, h / 2, lastTriCenter_);

            ok = colorClose(lastClear_, kClearColor) &&
                 colorClose(lastTriCenter_, kTriangleColor);
        } else {
            ok = false;
        }
    } else {
        ok = false;
    }

    std::printf("GUS_SKELETON clear=%u,%u,%u triCenter=%u,%u,%u result=%s\n",
                static_cast<unsigned>(lastClear_[0]),
                static_cast<unsigned>(lastClear_[1]),
                static_cast<unsigned>(lastClear_[2]),
                static_cast<unsigned>(lastTriCenter_[0]),
                static_cast<unsigned>(lastTriCenter_[1]),
                static_cast<unsigned>(lastTriCenter_[2]),
                ok ? "true" : "false");
    std::fflush(stdout);
    lastResult_ = ok;
    return ok;
#endif
}

bool GLRenderer::presentClearTriangle(const float clear[4], std::uint8_t* outCenterRGBA, std::uint8_t* outCornerRGBA) {
#if !defined(_WIN32)
    (void)clear;
    if (outCenterRGBA != nullptr) std::memset(outCenterRGBA, 0, 4);
    if (outCornerRGBA != nullptr) std::memset(outCornerRGBA, 0, 4);
    return false;
#else
    if (clear == nullptr) {
        return false;
    }
    GLImpl* impl = static_cast<GLImpl*>(impl_);
    if (!contextCreated_ || impl == nullptr || impl->hglrc == nullptr || wglGetCurrentContext() != impl->hglrc) {
        return false;
    }
    RECT client{};
    if (!GetClientRect(impl->hwnd, &client)) {
        return false;
    }
    const int w = static_cast<int>(client.right - client.left);
    const int h = static_cast<int>(client.bottom - client.top);
    if (w <= 0 || h <= 0) {
        return false;
    }
    glViewport(0, 0, w, h);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glClearColor(clear[0], clear[1], clear[2], clear[3]);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (!buildTriangle(impl)) {
        return false;
    }
    glUseProgram(impl->program);
    glBindVertexArray(impl->vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glUseProgram(0);
    // Read back the back buffer before SwapBuffers; afterwards its contents are undefined.
    if (outCenterRGBA != nullptr || outCornerRGBA != nullptr) {
        glReadBuffer(GL_BACK);
        glFinish();
        if (outCenterRGBA != nullptr && readPixelRGBA(w / 2, h / 2, lastPresentCenter_)) {
            std::memcpy(outCenterRGBA, lastPresentCenter_, 4);
        }
        if (outCornerRGBA != nullptr && readPixelRGBA(0, 0, lastPresentCorner_)) {
            std::memcpy(outCornerRGBA, lastPresentCorner_, 4);
        }
    }
    // Pre-swap hook composites into the back buffer that SwapBuffers is about to present.
    if (preSwapHook_) preSwapHook_();
    // Default framebuffer present; SwapBuffers flips even when the window is hidden.
    if (SwapBuffers(impl->hdc) == FALSE) {
        std::printf("GUS_DIAG swap err=%lu\n", (unsigned long)GetLastError());
        return false;
    }
    return true;
#endif
}

void GLRenderer::setSceneCamera(const float eye[3], const float target[3], float fovYDeg) { // null arrays ignored, fov stored as given
    if (eye) std::memcpy(sceneCameraEye_, eye, sizeof(sceneCameraEye_));
    if (target) std::memcpy(sceneCameraTarget_, target, sizeof(sceneCameraTarget_));
    sceneCameraFovYDeg_ = fovYDeg;
}
void GLRenderer::getSceneCamera(float eye[3], float target[3], float* outFovYDeg) const { // null outs ignored
    if (eye) std::memcpy(eye, sceneCameraEye_, sizeof(sceneCameraEye_));
    if (target) std::memcpy(target, sceneCameraTarget_, sizeof(sceneCameraTarget_));
    if (outFovYDeg) *outFovYDeg = sceneCameraFovYDeg_;
}
void GLRenderer::setSceneCameraGL(const float eye[3], const float target[3], float fovYDeg) { // alias of setSceneCamera
    setSceneCamera(eye, target, fovYDeg);
}
void GLRenderer::setLightingClockTime(float hours) { // wraps to [0,24); non-finite ignored
    if (!std::isfinite(hours)) {
        return;
    }
    double h = static_cast<double>(hours);
    h -= std::floor(h / 24.0) * 24.0;
    lightingClockTime_ = static_cast<float>(h);
}
void GLRenderer::setFogBegin(float begin) { // stored as given (old rangeBegin; no clamp traced in old setFog callers); non-finite ignored
    if (!std::isfinite(begin)) {
        return;
    }
    fogBegin_ = begin;
}
void GLRenderer::setFogEnd(float end) { // stored as given (old rangeEnd); non-finite ignored
    if (!std::isfinite(end)) {
        return;
    }
    fogEnd_ = end;
}
void GLRenderer::setFogColor(const float color[3]) { // stored as given (old FogColor); null or any non-finite comp ignored
    if (color == nullptr || !std::isfinite(color[0]) || !std::isfinite(color[1]) || !std::isfinite(color[2])) {
        return;
    }
    for (int c = 0; c < 3; ++c) fogColor_[c] = color[c];
}
void GLRenderer::getFogColor(float outColor[3]) const { // null out ignored
    if (outColor != nullptr) std::memcpy(outColor, fogColor_, sizeof(fogColor_));
}
void GLRenderer::setGlobalShadows(bool enabled) { // stored as given; depth pass runs only when on
    globalShadows_ = enabled;
}
void GLRenderer::setPreSwapHook(std::function<void()> hook) { // stored by value; nullptr clears
    preSwapHook_ = std::move(hook);
}
bool GLRenderer::renderSceneFrameGL(const Runtime::Workspace* workspace, const float clearColor[4], std::uint8_t* outCenterRGBA) { // alias of renderSceneFrame
    return renderSceneFrame(workspace, clearColor, outCenterRGBA);
}
bool GLRenderer::renderSceneFrame(const Runtime::Workspace* workspace, const float clearColor[4], std::uint8_t* outCenterRGBA) {
#if !defined(_WIN32)
    (void)workspace;
    (void)clearColor;
    if (outCenterRGBA != nullptr) std::memset(outCenterRGBA, 0, 4);
    return false;
#else
    if (outCenterRGBA != nullptr) std::memset(outCenterRGBA, 0, 4);
    if (workspace == nullptr || clearColor == nullptr) {
        return false;
    }
    GLImpl* impl = static_cast<GLImpl*>(impl_);
    if (!contextCreated_ || impl == nullptr || impl->hglrc == nullptr || wglGetCurrentContext() != impl->hglrc) {
        return false;
    }
    RECT client{};
    if (!GetClientRect(impl->hwnd, &client)) {
        return false;
    }
    const int w = static_cast<int>(client.right - client.left);
    const int h = static_cast<int>(client.bottom - client.top);
    if (w <= 0 || h <= 0 || !buildScene(impl) || !buildSky(impl)) {
        return false;
    }
    studTexLoaded_ = impl->studTex != 0;
    studTexW_ = impl->studTexW;
    studTexH_ = impl->studTexH;
    skyCubeLoaded_ = impl->skyCubeTex != 0;
    skyCubeSize_ = impl->skyCubeSize;
    std::vector<Runtime::Instance*> parts = workspace->parts();
    std::size_t partCount = parts.size();
    if (partCount > kMaxSceneParts) {
        std::fprintf(stderr, "gus-scene: %zu parts exceeds cap %u, clamping\n", partCount, kMaxSceneParts);
        partCount = kMaxSceneParts;
    }
    Core::LightingProps lightingProps{}; // Core defaults: brightness=1, colorShifts=0, latitudeDeg=41.7333 (CLAIM #108; moved up for shadow pass, CLAIM #112)
    lightingProps.clockHours = lightingClockTime_; // sole GL-owned lighting state (setLightingClockTime)
    const Core::SunSolution lighting = Core::computeSunSolution(lightingProps);
    Mat4 lightVP{};
    bool shadowsOn = false;
    if (globalShadows_ && buildShadow(impl)) {
        makeLightVPGL(lightVP, lighting.sunDir, sceneCameraTarget_);
        glBindFramebuffer(GL_FRAMEBUFFER, impl->shadowFbo);
        glViewport(0, 0, kShadowMapSizeGL, kShadowMapSizeGL);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
        glDepthMask(GL_TRUE);
        glDisable(GL_CULL_FACE);
        glDisable(GL_BLEND);
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(1.0f, 1.0f); // bias in write pass only (old: no explicit bias traced, blur/8-bit mitigated; FS formula stays literal)
        glClearDepth(1.0f);
        glClear(GL_DEPTH_BUFFER_BIT);
        glUseProgram(impl->shadowProgram);
        glUniformMatrix4fv(impl->shadowLocLightVP, 1, GL_FALSE, lightVP);
        for (std::size_t i = 0; i < partCount; ++i) {
            const std::int32_t shape = partShapeGL(parts[i]);
            Mat4 model{};
            makeSceneModelGL(model, parts[i]);
            applyShapeRadiusGL(model, parts[i], shape);
            glUniformMatrix4fv(impl->shadowLocModel, 1, GL_FALSE, model);
            glBindVertexArray(impl->shapeMesh[shape].vao);
            glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(impl->shapeMesh[shape].indexCount), GL_UNSIGNED_SHORT, nullptr);
        }
        glBindVertexArray(0);
        glUseProgram(0);
        glDisable(GL_POLYGON_OFFSET_FILL);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        shadowsOn = true;
    }
    glViewport(0, 0, w, h);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glClearColor(clearColor[0], clearColor[1], clearColor[2], clearColor[3]);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    const float aspect = static_cast<float>(w) / static_cast<float>(h);
    SkyBasisGL skyBasis{};
    makeSkyBasisGL(skyBasis, aspect, sceneCameraEye_, sceneCameraTarget_, sceneCameraFovYDeg_);
    const float skyHorizon[3] = {172.0f / 255.0f, 215.0f / 255.0f, 233.0f / 255.0f};
    const float skyZenith[3] = {107.0f / 255.0f, 187.0f / 255.0f, 232.0f / 255.0f};
    // Sky depth ALWAYS + no write (Vera): z=1.0 would fail LESS against the cleared 1.0; parts pass over it.
    glDepthFunc(GL_ALWAYS);
    glDepthMask(GL_FALSE);
    glUseProgram(impl->skyProgram);
    glUniform3fv(impl->skyLocRight, 1, skyBasis.right);
    glUniform3fv(impl->skyLocUp, 1, skyBasis.up);
    glUniform3fv(impl->skyLocForward, 1, skyBasis.forward);
    glUniform3fv(impl->skyLocSunDir, 1, lighting.sunDir);
    glUniform3fv(impl->skyLocHorizon, 1, skyHorizon);
    glUniform3fv(impl->skyLocZenith, 1, skyZenith);
    if (impl->skyCubeTex != 0) {
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_CUBE_MAP, impl->skyCubeTex);
    }
    glBindVertexArray(impl->skyVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glUseProgram(0);
    if (impl->skyCubeTex != 0) {
        glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
        glActiveTexture(GL_TEXTURE0);
    }
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    Mat4 viewProj{};
    makeSceneViewProjGL(viewProj, aspect, sceneCameraEye_, sceneCameraTarget_, sceneCameraFovYDeg_);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(-1.0f, -1.0f);
    if (impl->studTex != 0) {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, impl->studTex);
    }
    glUseProgram(impl->sceneProgram);
    glBindVertexArray(impl->sceneVao);
    glUniformMatrix4fv(impl->sceneLocViewProj, 1, GL_FALSE, viewProj);
    glUniform3fv(impl->sceneLocAmbient, 1, lighting.ambientColor); // unified AmbientColor = ambient spline (Core, vera.md #107)
    glUniform3fv(impl->sceneLocLamp0, 1, lighting.keyColor);
    glUniform3fv(impl->sceneLocLamp1, 1, lighting.fillColor);
    glUniform3fv(impl->sceneLocSunDir, 1, lighting.sunDir);
    glUniform3fv(impl->sceneLocCamPos, 1, sceneCameraEye_);
    const float fogParams[4] = {0.0f, fogBegin_, fogEnd_, fogBegin_ != fogEnd_ ? 1.0f / (fogEnd_ - fogBegin_) : 0.0f}; // old SceneManager::setFog pack verbatim (SceneManager.cpp:1197)
    glUniform3fv(impl->sceneLocFogColor, 1, fogColor_);
    glUniform4fv(impl->sceneLocFogParams, 1, fogParams);
    glUniformMatrix4fv(impl->sceneLocLightVP, 1, GL_FALSE, lightVP);
    glUniform1f(impl->sceneLocGlobalShadows, shadowsOn ? 1.0f : 0.0f);
    glUniform1i(impl->sceneLocShadowMap, 2);
    if (shadowsOn) {
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D, impl->shadowTex);
        glActiveTexture(GL_TEXTURE0);
    }
    std::vector<std::int32_t> partMats(partCount, 0x0100); // Material enum per part (RbxlReader format 18 int64; absent -> Plastic old default)
    for (std::size_t i = 0; i < partCount; ++i) {
        const Runtime::Value* mv = parts[i]->getProperty("Material");
        if (mv != nullptr && std::holds_alternative<std::int64_t>(*mv)) {
            partMats[i] = static_cast<std::int32_t>(std::get<std::int64_t>(*mv));
        }
    }
    std::vector<std::int32_t> partShapes(partCount, 0);
    for (std::size_t i = 0; i < partCount; ++i) partShapes[i] = partShapeGL(parts[i]);
    std::vector<std::size_t> drawOrder(partCount);
    for (std::size_t i = 0; i < partCount; ++i) drawOrder[i] = i;
    std::stable_sort(drawOrder.begin(), drawOrder.end(), [&partMats, &partShapes](std::size_t a, std::size_t b) { return partShapes[a] != partShapes[b] ? partShapes[a] < partShapes[b] : partMats[a] < partMats[b]; }); // grouped draws by (shape,material) (CLAIM #118/#116)
    glUniform1i(impl->sceneLocMatDiffuse, 3);
    std::int32_t curMat = 0x7FFFFFFF;
    std::int32_t curShape = -1;
    for (std::size_t oi = 0; oi < partCount; ++oi) {
        const std::size_t i = drawOrder[oi];
        if (partShapes[i] != curShape) {
            curShape = partShapes[i];
            glBindVertexArray(impl->shapeMesh[curShape].vao);
            glUniform1f(impl->sceneLocStudsEnabled, curShape == 0 ? 1.0f : 0.0f);
        }
        if (partMats[i] != curMat) {
            curMat = partMats[i];
            const MaterialInfoGL info = getMaterialInfoGL(curMat);
            const GLuint matTex = (info.hasDiffuse && info.dir != nullptr) ? getMaterialTextureGL(impl, curMat, info) : 0;
            glActiveTexture(GL_TEXTURE3);
            glBindTexture(GL_TEXTURE_2D, matTex != 0 ? matTex : impl->matDummyTex);
            glActiveTexture(GL_TEXTURE0);
            glUniform1f(impl->sceneLocMatEnabled, matTex != 0 ? 1.0f : 0.0f);
            glUniform1f(impl->sceneLocMatTiling, info.tiling);
            glUniform1f(impl->sceneLocUnlit, info.unlit ? 1.0f : 0.0f);
            glUniform1f(impl->sceneLocSpecPower, info.specPower);
            glUniform1f(impl->sceneLocSpecIntensity, info.specStrength);
        }
        Mat4 model{};
        makeSceneModelGL(model, parts[i]);
        applyShapeRadiusGL(model, parts[i], partShapes[i]);
        const Runtime::Color3 partColor = parts[i]->partColor();
        const float color[4] = {partColor.r, partColor.g, partColor.b, 1.0f};
        glUniformMatrix4fv(impl->sceneLocModel, 1, GL_FALSE, model);
        glUniform4fv(impl->sceneLocColor, 1, color);
        glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(impl->shapeMesh[partShapes[i]].indexCount), GL_UNSIGNED_SHORT, nullptr);
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
    if (impl->studTex != 0) {
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    if (shadowsOn) {
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D, 0);
        glActiveTexture(GL_TEXTURE0);
    }
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(0);
    glUseProgram(0);
    // Read back the back buffer before SwapBuffers; afterwards its contents are undefined.
    if (outCenterRGBA != nullptr) {
        glReadBuffer(GL_BACK);
        glFinish();
        if (readPixelRGBA(w / 2, h / 2, lastSceneCenter_)) {
            std::memcpy(outCenterRGBA, lastSceneCenter_, 4);
        }
    }
    // Pre-swap hook composites into the back buffer that SwapBuffers is about to present.
    if (preSwapHook_) preSwapHook_();
    if (SwapBuffers(impl->hdc) == FALSE) {
        std::printf("GUS_DIAG swap err=%lu\n", (unsigned long)GetLastError());
        return false;
    }
    return true;
#endif
}
void GLRenderer::destroyContext() {
    shutdown();
}

void GLRenderer::shutdown() {
    preSwapHook_ = nullptr;
#if defined(_WIN32)
    GLImpl* impl = static_cast<GLImpl*>(impl_);
    impl_ = nullptr;
    contextCreated_ = false;
    if (impl == nullptr) {
        return;
    }
    if (impl->hglrc != nullptr) {
        if (wglGetCurrentContext() == impl->hglrc) {
            deleteGlObjects(impl);
        } else if (wglMakeCurrent(impl->hdc, impl->hglrc)) {
            deleteGlObjects(impl);
        }
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(impl->hglrc);
    }
    if (impl->hdc != nullptr && impl->hwnd != nullptr) {
        ReleaseDC(impl->hwnd, impl->hdc);
    }
    delete impl;
#endif
}

} // namespace Renderer
} // namespace RobloxPlatform
