// ================================
// 	ROBLOX ENGINE REWRITE
//
//	RbxlReader.cpp - binary .rbxl subset reader (INST/PROP/PRNT/END).
//
//	TODOS: reflection types, resolved refs, terrain/mesh payloads.
// ================================
#include "RobloxPlatform/runtime/RbxlReader.h"

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace RobloxPlatform::Runtime {
namespace {

// Bounds-checked cursor over one decompressed chunk; first failure sticks.
struct Cursor {
    const std::uint8_t* data = nullptr;
    std::size_t size = 0;
    std::size_t off = 0;
    std::string error;

    bool fail(const char* msg) {
        if (error.empty()) error = msg;
        return false;
    }

    std::size_t remain() const { return size - off; }

    bool bytes(void* out, std::size_t n) {
        if (n > remain()) return fail("rbxl: chunk read past end");
        std::memcpy(out, data + off, n);
        off += n;
        return true;
    }

    bool u8(std::uint8_t& v) { return bytes(&v, 1); }

    bool u32(std::uint32_t& v) {
        std::uint8_t b[4] = {};
        if (!bytes(b, 4)) return false;
        v = static_cast<std::uint32_t>(b[0]) | (static_cast<std::uint32_t>(b[1]) << 8) |
            (static_cast<std::uint32_t>(b[2]) << 16) | (static_cast<std::uint32_t>(b[3]) << 24);
        return true;
    }

    bool f32(float& v) {
        std::uint32_t bits = 0;
        if (!u32(bits)) return false;
        std::memcpy(&v, &bits, 4);
        return true;
    }

    bool f64(double& v) {
        std::uint8_t b[8] = {};
        if (!bytes(b, 8)) return false;
        std::uint64_t bits = 0;
        for (int i = 0; i < 8; ++i) bits |= static_cast<std::uint64_t>(b[i]) << (8 * i);
        std::memcpy(&v, &bits, 8);
        return true;
    }

    bool str(std::string& v) {
        std::uint32_t n = 0;
        if (!u32(n)) return false;
        if (n > remain()) return fail("rbxl: string length past chunk end");
        v.assign(reinterpret_cast<const char*>(data + off), n);
        off += n;
        return true;
    }
};

bool decodeInt(std::uint32_t v, std::int32_t& out) {
    const std::uint32_t r = (v >> 1) ^ (0u - (v & 1u));
    std::memcpy(&out, &r, 4);
    return true;
}

float decodeFloatBits(std::uint32_t v) {
    const std::uint32_t bits = (v >> 1) | (v << 31);
    float f = 0.0f;
    std::memcpy(&f, &bits, 4);
    return f;
}

// Interleaved byte-plane vectors (old readIntVector/readUIntVector/readFloatVector).
bool intVector(Cursor& c, std::size_t n, std::vector<std::int32_t>& out) {
    if (n > c.remain() / 4) return c.fail("rbxl: int vector past chunk end");
    out.clear();
    out.reserve(n);
    const std::size_t base = c.off;
    for (std::size_t i = 0; i < n; ++i) {
        const std::uint32_t v = (static_cast<std::uint32_t>(c.data[base + i]) << 24) |
                                (static_cast<std::uint32_t>(c.data[base + n + i]) << 16) |
                                (static_cast<std::uint32_t>(c.data[base + 2 * n + i]) << 8) |
                                static_cast<std::uint32_t>(c.data[base + 3 * n + i]);
        std::int32_t d = 0;
        decodeInt(v, d);
        out.push_back(d);
    }
    c.off += 4 * n;
    return true;
}

bool uintVector(Cursor& c, std::size_t n, std::vector<std::uint32_t>& out) {
    if (n > c.remain() / 4) return c.fail("rbxl: uint vector past chunk end");
    out.clear();
    out.reserve(n);
    const std::size_t base = c.off;
    for (std::size_t i = 0; i < n; ++i) {
        out.push_back((static_cast<std::uint32_t>(c.data[base + i]) << 24) |
                      (static_cast<std::uint32_t>(c.data[base + n + i]) << 16) |
                      (static_cast<std::uint32_t>(c.data[base + 2 * n + i]) << 8) |
                      static_cast<std::uint32_t>(c.data[base + 3 * n + i]));
    }
    c.off += 4 * n;
    return true;
}

bool floatVector(Cursor& c, std::size_t n, std::vector<float>& out) {
    if (n > c.remain() / 4) return c.fail("rbxl: float vector past chunk end");
    out.clear();
    out.reserve(n);
    const std::size_t base = c.off;
    for (std::size_t i = 0; i < n; ++i) {
        const std::uint32_t v = (static_cast<std::uint32_t>(c.data[base + i]) << 24) |
                                (static_cast<std::uint32_t>(c.data[base + n + i]) << 16) |
                                (static_cast<std::uint32_t>(c.data[base + 2 * n + i]) << 8) |
                                static_cast<std::uint32_t>(c.data[base + 3 * n + i]);
        out.push_back(decodeFloatBits(v));
    }
    c.off += 4 * n;
    return true;
}

bool idVector(Cursor& c, std::size_t n, std::vector<std::int32_t>& out) {
    if (!intVector(c, n, out)) return false;
    std::int32_t last = 0;
    for (std::size_t i = 0; i < n; ++i) {
        out[i] += last;
        last = out[i];
    }
    return true;
}

// Minimal LZ4 block decompressor (old chunks are LZ4 blocks, not frames).
bool lz4Decompress(const std::uint8_t* src, std::size_t srcSize, std::size_t expected, std::vector<std::uint8_t>& out) {
    out.clear();
    out.reserve(expected);
    std::size_t ip = 0;
    while (ip < srcSize) {
        const std::uint8_t token = src[ip++];
        std::size_t litLen = token >> 4;
        if (litLen == 15) {
            while (true) {
                if (ip >= srcSize || out.size() > expected) return false;
                const std::uint8_t b = src[ip++];
                litLen += b;
                if (b != 255) break;
            }
        }
        if (litLen > srcSize - ip || litLen > expected - out.size()) return false;
        out.insert(out.end(), src + ip, src + ip + litLen);
        ip += litLen;
        if (ip >= srcSize) break;
        if (srcSize - ip < 2) return false;
        const std::size_t offset = static_cast<std::size_t>(src[ip]) | (static_cast<std::size_t>(src[ip + 1]) << 8);
        ip += 2;
        if (offset == 0 || offset > out.size()) return false;
        std::size_t matchLen = (token & 0xF) + 4;
        if ((token & 0xF) == 15) {
            while (true) {
                if (ip >= srcSize) return false;
                const std::uint8_t b = src[ip++];
                matchLen += b;
                if (b != 255) break;
            }
        }
        if (matchLen > expected - out.size()) return false;
        std::size_t from = out.size() - offset;
        for (std::size_t i = 0; i < matchLen; ++i) out.push_back(out[from + i]);
    }
    return out.size() == expected;
}

// NormalId order from old NormalId.h: X, Y, Z, X_NEG, Y_NEG, Z_NEG.
void orientToRowMajor(int orientId, float rot[9]) {
    static const float kNormals[6][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {-1, 0, 0}, {0, -1, 0}, {0, 0, -1}};
    const float* vx = kNormals[(orientId / 6) % 6];
    const float* vy = kNormals[orientId % 6];
    const float vz[3] = {vx[1] * vy[2] - vx[2] * vy[1], vx[2] * vy[0] - vx[0] * vy[2], vx[0] * vy[1] - vx[1] * vy[0]};
    const float* cols[3] = {vx, vy, vz};
    for (int col = 0; col < 3; ++col)
        for (int row = 0; row < 3; ++row) rot[row * 3 + col] = cols[col][row];
}

// Quaternion (x,y,z,w) to row-major matrix, formula from old Quaternion.cpp.
void quatToRowMajor(float x, float y, float z, float w, float rot[9]) {
    const float xx = 2.0f * x * x;
    const float xy = 2.0f * x * y;
    const float xz = 2.0f * x * z;
    const float wx = 2.0f * w * x;
    const float wy = 2.0f * w * y;
    const float wz = 2.0f * w * z;
    const float yy = 2.0f * y * y;
    const float yz = 2.0f * y * z;
    const float zz = 2.0f * z * z;
    rot[0] = 1.0f - (yy + zz);
    rot[1] = xy - wz;
    rot[2] = xz + wy;
    rot[3] = xy + wz;
    rot[4] = 1.0f - (xx + zz);
    rot[5] = yz - wx;
    rot[6] = xz - wy;
    rot[7] = yz + wx;
    rot[8] = 1.0f - (xx + yy);
}

// UTF-8 to filesystem path (narrow MSVC paths are ANSI, not UTF-8).
std::filesystem::path pathFromUtf8(const std::string& utf8) {
#if defined(_WIN32)
    std::wstring wide;
    for (std::size_t i = 0; i < utf8.size();) {
        const auto b0 = static_cast<unsigned char>(utf8[i]);
        std::uint32_t cp = 0;
        std::size_t n = 0;
        if (b0 < 0x80) { cp = b0; n = 1; }
        else if ((b0 & 0xE0) == 0xC0 && i + 1 < utf8.size()) { cp = b0 & 0x1F; n = 2; }
        else if ((b0 & 0xF0) == 0xE0 && i + 2 < utf8.size()) { cp = b0 & 0x0F; n = 3; }
        else if ((b0 & 0xF8) == 0xF0 && i + 3 < utf8.size()) { cp = b0 & 0x07; n = 4; }
        else return std::filesystem::path(utf8);
        bool bad = false;
        for (std::size_t k = 1; k < n; ++k) {
            const auto bk = static_cast<unsigned char>(utf8[i + k]);
            if ((bk & 0xC0) != 0x80) bad = true;
            cp = (cp << 6) | (bk & 0x3F);
        }
        if (bad) return std::filesystem::path(utf8);
        i += n;
        if (cp < 0x10000) {
            wide.push_back(static_cast<wchar_t>(cp));
        } else {
            cp -= 0x10000;
            wide.push_back(static_cast<wchar_t>(0xD800 + (cp >> 10)));
            wide.push_back(static_cast<wchar_t>(0xDC00 + (cp & 0x3FF)));
        }
    }
    return std::filesystem::path(wide);
#else
    return std::filesystem::path(utf8);
#endif
}

struct TypeInfo {
    std::string className;
    std::vector<Instance*> instances;
};

bool readWholeFile(const std::string& pathUtf8, std::vector<std::uint8_t>& out, std::string& error) {
    std::ifstream in(pathFromUtf8(pathUtf8), std::ios::binary | std::ios::ate);
    if (!in) {
        error = "rbxl: cannot open file: " + pathUtf8;
        return false;
    }
    const std::streampos end = in.tellg();
    if (end < 0) {
        error = "rbxl: cannot size file: " + pathUtf8;
        return false;
    }
    out.resize(static_cast<std::size_t>(end));
    in.seekg(0, std::ios::beg);
    if (!out.empty() && !in.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()))) {
        error = "rbxl: short read: " + pathUtf8;
        return false;
    }
    return true;
}

std::uint32_t le32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

bool applyStringProp(Instance* inst, const std::string& name, const std::string& v) {
    if (name == "Name") {
        inst->setName(v);
        inst->setProperty("Name", v);
    } else {
        inst->setProperty(name, v);
    }
    return true;
}

// Palette data (id,r,g,b) from old-tree ROBLOX2016 App/util/BrickColor.cpp insert() table (208 entries).
struct BrickColorEntry { std::uint32_t number; std::uint8_t r, g, b; };
constexpr BrickColorEntry kBrickColors[] = {
        {1,242,243,243},{2,161,165,162},{3,249,233,153},{5,215,197,154},
        {6,194,218,184},{9,232,186,200},{11,128,187,219},{12,203,132,66},
        {18,204,142,105},{21,196,40,28},{22,196,112,160},{23,13,105,172},
        {24,245,205,48},{25,98,71,50},{26,27,42,53},{27,109,110,108},
        {28,40,127,71},{29,161,196,140},{36,243,207,155},{37,75,151,75},
        {38,160,95,53},{39,193,202,222},{40,236,236,236},{41,205,84,75},
        {42,193,223,240},{43,123,182,232},{44,247,241,141},{45,180,210,228},
        {47,217,133,108},{48,132,182,141},{49,248,241,132},{50,236,232,222},
        {100,238,196,182},{101,218,134,122},{102,110,153,202},{103,199,193,183},
        {104,107,50,124},{105,226,155,64},{106,218,133,65},{107,0,143,156},
        {108,104,92,67},{110,67,84,147},{111,191,183,177},{112,104,116,172},
        {113,228,173,200},{115,199,210,60},{116,85,165,175},{118,183,215,213},
        {119,164,189,71},{120,217,228,167},{121,231,172,88},{123,211,111,76},
        {124,146,57,120},{125,234,184,146},{126,165,165,203},{127,220,188,129},
        {128,174,122,89},{131,156,163,168},{133,213,115,61},{134,216,221,86},
        {135,116,134,157},{136,135,124,144},{137,224,152,100},{138,149,138,115},
        {140,32,58,86},{141,39,70,45},{143,207,226,247},{145,121,136,161},
        {146,149,142,163},{147,147,135,103},{148,87,88,87},{149,22,29,50},
        {150,171,173,172},{151,120,144,130},{153,149,121,119},{154,123,46,47},
        {157,255,246,123},{158,225,164,194},{168,117,108,98},{176,151,105,91},
        {178,180,132,85},{179,137,135,136},{180,215,169,75},{190,249,214,46},
        {191,232,171,45},{192,105,64,40},{193,207,96,36},{194,163,162,165},
        {195,70,103,164},{196,35,71,139},{198,142,66,133},{199,99,95,98},
        {200,130,138,93},{208,229,228,223},{209,176,142,68},{210,112,149,120},
        {211,121,181,181},{212,159,195,233},{213,108,129,183},{216,143,76,42},
        {217,124,92,70},{218,150,112,159},{219,107,98,155},{220,167,169,206},
        {221,205,98,152},{222,228,173,200},{223,220,144,149},{224,240,213,160},
        {225,235,184,127},{226,253,234,141},{232,125,187,221},{268,52,43,117},
        {301,80,109,84},{302,91,93,105},{303,0,16,176},{304,44,101,29},
        {305,82,124,174},{306,51,88,130},{307,16,42,220},{308,61,21,133},
        {309,52,142,64},{310,91,154,76},{311,159,161,172},{312,89,34,89},
        {313,31,128,29},{314,159,173,192},{315,9,137,207},{316,123,0,123},
        {317,124,156,107},{318,138,171,133},{319,185,196,177},{320,202,203,209},
        {321,167,94,155},{322,123,47,123},{323,148,190,129},{324,168,189,153},
        {325,223,223,222},{327,151,0,0},{328,177,229,166},{329,152,194,219},
        {330,255,152,220},{331,255,89,89},{332,117,0,0},{333,239,184,56},
        {334,248,217,109},{335,231,231,236},{336,199,212,228},{337,255,148,148},
        {338,190,104,98},{339,86,36,36},{340,241,231,199},{341,254,243,187},
        {342,224,178,208},{343,212,144,189},{344,150,85,85},{345,143,76,42},
        {346,211,190,150},{347,226,220,188},{348,237,234,234},{349,233,218,218},
        {350,136,62,62},{351,188,155,93},{352,199,172,120},{353,202,191,163},
        {354,187,179,178},{355,108,88,75},{356,160,132,79},{357,149,137,136},
        {358,171,168,158},{359,175,148,131},{360,150,103,102},{361,86,66,54},
        {362,126,104,63},{363,105,102,92},{364,90,76,66},{365,106,57,9},
        {1001,248,248,248},{1002,205,205,205},{1003,17,17,17},{1004,255,0,0},
        {1005,255,175,0},{1006,180,128,255},{1007,163,75,75},{1008,193,190,66},
        {1009,255,255,0},{1010,0,0,255},{1011,0,32,96},{1012,33,84,185},
        {1013,4,175,236},{1014,170,85,0},{1015,170,0,170},{1016,255,102,204},
        {1017,255,175,0},{1018,18,238,212},{1019,0,255,255},{1020,0,255,0},
        {1021,58,125,21},{1022,127,142,100},{1023,140,91,159},{1024,175,221,255},
        {1025,255,201,201},{1026,177,167,255},{1027,159,243,233},{1028,204,255,204},
        {1029,255,255,204},{1030,255,204,153},{1031,98,37,209},{1032,255,0,191},
};
// Binary search palette by id; false (out untouched) for unknown ids.
bool brickColorToColor3(std::uint32_t number, Color3& out) {
    std::size_t lo = 0;
    std::size_t hi = sizeof(kBrickColors) / sizeof(kBrickColors[0]);
    while (lo < hi) {
        const std::size_t mid = lo + (hi - lo) / 2;
        if (number == kBrickColors[mid].number) {
            out = Color3{kBrickColors[mid].r / 255.0f, kBrickColors[mid].g / 255.0f, kBrickColors[mid].b / 255.0f};
            return true;
        }
        if (number < kBrickColors[mid].number) hi = mid;
        else lo = mid + 1;
    }
    return false;
}

bool decodeProp(Cursor& c, const std::string& name, std::uint8_t format, std::vector<Instance*>& insts, std::uint64_t& skipped) {
    const std::size_t n = insts.size();
    switch (format) {
    case 1: // bpfString: u32 length + bytes, per instance sequential.
        for (std::size_t i = 0; i < n; ++i) {
            std::string v;
            if (!c.str(v)) return false;
            applyStringProp(insts[i], name, v);
        }
        return true;
    case 2: // bpfBool: one byte per instance sequential.
        for (std::size_t i = 0; i < n; ++i) {
            std::uint8_t v = 0;
            if (!c.u8(v)) return false;
            insts[i]->setProperty(name, v != 0);
        }
        return true;
    case 3: { // bpfInt: interleaved zigzag vector.
        std::vector<std::int32_t> vals;
        if (!intVector(c, n, vals)) return false;
        for (std::size_t i = 0; i < n; ++i) insts[i]->setProperty(name, static_cast<std::int64_t>(vals[i]));
        return true;
    }
    case 4: { // bpfFloat: interleaved sign-rotated vector, stored as double.
        std::vector<float> vals;
        if (!floatVector(c, n, vals)) return false;
        for (std::size_t i = 0; i < n; ++i) insts[i]->setProperty(name, static_cast<double>(vals[i]));
        return true;
    }
    case 5: // bpfDouble: sequential 8-byte doubles.
        for (std::size_t i = 0; i < n; ++i) {
            double v = 0.0;
            if (!c.f64(v)) return false;
            insts[i]->setProperty(name, v);
        }
        return true;
    case 11: { // bpfBrickColor: palette id -> Color3, unknown id -> grey fallback.
        std::vector<std::uint32_t> vals;
        if (!uintVector(c, n, vals)) return false;
        const Color3 grey{0.5f, 0.5f, 0.5f};
        for (std::size_t i = 0; i < n; ++i) {
            Color3 color = grey;
            brickColorToColor3(vals[i], color);
            insts[i]->setProperty(name, color);
            if (name == "BrickColor") insts[i]->setProperty("Color", color);
        }
        return true;
    }
    case 12: { // bpfColor3: interleaved r, then g, then b float vectors.
        std::vector<float> r, g, b;
        if (!floatVector(c, n, r) || !floatVector(c, n, g) || !floatVector(c, n, b)) return false;
        for (std::size_t i = 0; i < n; ++i) insts[i]->setProperty(name, Color3{r[i], g[i], b[i]});
        return true;
    }
    case 14: { // bpfVector3: interleaved x, then y, then z float vectors.
        std::vector<float> x, y, z;
        if (!floatVector(c, n, x) || !floatVector(c, n, y) || !floatVector(c, n, z)) return false;
        for (std::size_t i = 0; i < n; ++i) {
            const Vec3 v{x[i], y[i], z[i]};
            insts[i]->setProperty(name, v);
            if (name == "size") insts[i]->setProperty("Size", v);
        }
        return true;
    }
    case 16: // bpfCFrameMatrix (exact) / bpfCFrameQuat: rotations first, then tx/ty/tz vectors.
    case 17: {
        std::vector<CFrame> frames(n);
        for (std::size_t i = 0; i < n; ++i) {
            std::uint8_t orient = 0;
            if (!c.u8(orient)) return false;
            if (orient != 0) {
                orientToRowMajor(orient - 1, frames[i].rotation);
            } else if (format == 16) {
                for (int k = 0; k < 9; ++k)
                    if (!c.f32(frames[i].rotation[k])) return false;
            } else {
                float qx = 0, qy = 0, qz = 0, qw = 0;
                if (!c.f32(qx) || !c.f32(qy) || !c.f32(qz) || !c.f32(qw)) return false;
                quatToRowMajor(qx, qy, qz, qw, frames[i].rotation);
            }
        }
        std::vector<float> tx, ty, tz;
        if (!floatVector(c, n, tx) || !floatVector(c, n, ty) || !floatVector(c, n, tz)) return false;
        for (std::size_t i = 0; i < n; ++i) {
            frames[i].position = Vec3{tx[i], ty[i], tz[i]};
            insts[i]->setProperty(name, frames[i]);
        }
        return true;
    }
    case 18: { // bpfEnum: interleaved uint vector, stored as int64.
        std::vector<std::uint32_t> vals;
        if (!uintVector(c, n, vals)) return false;
        for (std::size_t i = 0; i < n; ++i) insts[i]->setProperty(name, static_cast<std::int64_t>(vals[i]));
        return true;
    }
    case 19: { // bpfRef: interleaved delta id vector, stored unresolved as int64 id.
        std::vector<std::int32_t> vals;
        if (!idVector(c, n, vals)) return false;
        for (std::size_t i = 0; i < n; ++i) insts[i]->setProperty(name, static_cast<std::int64_t>(vals[i]));
        return true;
    }
    default:
        ++skipped;
        return true;
    }
}

InstancePtr loadImpl(const std::string& pathUtf8, std::string& error) {
    std::vector<std::uint8_t> file;
    if (!readWholeFile(pathUtf8, file, error)) return nullptr;
    if (file.size() < 32) {
        error = "rbxl: file too small for header";
        return nullptr;
    }
    static const std::uint8_t kMagic[8] = {'<', 'r', 'o', 'b', 'l', 'o', 'x', '!'};
    static const std::uint8_t kSig[6] = {0x89, 0xFF, 0x0D, 0x0A, 0x1A, 0x0A};
    if (std::memcmp(file.data(), kMagic, 8) != 0) {
        error = "rbxl: bad magic (not a binary .rbxl)";
        return nullptr;
    }
    if (std::memcmp(file.data() + 8, kSig, 6) != 0) {
        error = "rbxl: bad header signature";
        return nullptr;
    }
    const std::uint16_t version = static_cast<std::uint16_t>(file[14] | (file[15] << 8));
    if (version != 0) {
        error = "rbxl: unsupported version";
        return nullptr;
    }
    const std::uint32_t typeCount = le32(file.data() + 16);
    const std::uint32_t objectCount = le32(file.data() + 20);
    if (typeCount > 4000000u || objectCount > 16000000u) {
        error = "rbxl: implausible type/object counts in header";
        return nullptr;
    }
    std::vector<TypeInfo> types(typeCount);
    std::vector<InstancePtr> pool(objectCount);
    InstancePtr root = createInstance("DataModel");
    std::uint64_t skippedProps = 0;
    bool sawEnd = false;
    std::size_t off = 32;
    while (off + 16 <= file.size()) {
        const std::uint8_t* hdr = file.data() + off;
        const std::uint32_t compressed = le32(hdr + 4);
        const std::uint32_t size = le32(hdr + 8);
        const std::size_t payloadSize = compressed != 0 ? compressed : size;
        off += 16;
        if (payloadSize > file.size() - off) {
            error = "rbxl: chunk payload past end of file";
            return nullptr;
        }
        if (size > (256u << 20)) {
            error = "rbxl: chunk decompressed size implausible";
            return nullptr;
        }
        std::vector<std::uint8_t> raw;
        const std::uint8_t* payload = file.data() + off;
        if (compressed == 0) {
            raw.assign(payload, payload + size);
        } else if (!lz4Decompress(payload, compressed, size, raw)) {
            error = "rbxl: LZ4 chunk decompress failed";
            return nullptr;
        }
        const std::string chunkName(reinterpret_cast<const char*>(hdr), 4);
        off += payloadSize;
        Cursor c;
        c.data = raw.data();
        c.size = raw.size();
        if (chunkName == "INST") {
            std::uint32_t typeIndex = 0;
            if (!c.u32(typeIndex)) { error = c.error; return nullptr; }
            if (typeIndex >= types.size()) { error = "rbxl: INST type index out of bounds"; return nullptr; }
            std::string className;
            if (!c.str(className)) { error = c.error; return nullptr; }
            types[typeIndex].className = className;
            std::uint8_t format = 0;
            if (!c.u8(format) || format > 1) { error = c.error.empty() ? "rbxl: bad INST format" : c.error; return nullptr; }
            std::uint32_t count = 0;
            if (!c.u32(count)) { error = c.error; return nullptr; }
            std::vector<std::int32_t> ids;
            if (!idVector(c, count, ids)) { error = c.error; return nullptr; }
            if (format == 1 && count > c.remain()) { error = "rbxl: INST service flags past chunk end"; return nullptr; }
            if (format == 1) c.off += count;
            for (std::uint32_t i = 0; i < count; ++i) {
                const std::int32_t id = ids[i];
                if (id < 0 || static_cast<std::uint32_t>(id) >= objectCount) { error = "rbxl: INST id out of bounds"; return nullptr; }
                if (pool[static_cast<std::size_t>(id)]) { error = "rbxl: duplicate instance id"; return nullptr; }
                pool[static_cast<std::size_t>(id)] = createInstance(className);
                types[typeIndex].instances.push_back(pool[static_cast<std::size_t>(id)].get());
            }
        } else if (chunkName == "PROP") {
            std::uint32_t typeIndex = 0;
            if (!c.u32(typeIndex)) { error = c.error; return nullptr; }
            if (typeIndex >= types.size()) { error = "rbxl: PROP type index out of bounds"; return nullptr; }
            std::string propName;
            if (!c.str(propName)) { error = c.error; return nullptr; }
            if (!types[typeIndex].instances.empty()) {
                std::uint8_t format = 0;
                if (!c.u8(format)) { error = c.error; return nullptr; }
                if (!decodeProp(c, propName, format, types[typeIndex].instances, skippedProps)) { error = c.error; return nullptr; }
            }
        } else if (chunkName == "PRNT") {
            std::uint8_t format = 0;
            if (!c.u8(format)) { error = c.error; return nullptr; }
            if (format != 0) { error = "rbxl: bad PRNT format"; return nullptr; }
            std::uint32_t count = 0;
            if (!c.u32(count)) { error = c.error; return nullptr; }
            std::vector<std::int32_t> oids, pids;
            if (!idVector(c, count, oids) || !idVector(c, count, pids)) { error = c.error; return nullptr; }
            for (std::uint32_t i = 0; i < count; ++i) {
                const std::int32_t oid = oids[i];
                const std::int32_t pid = pids[i];
                if (oid < 0 || static_cast<std::uint32_t>(oid) >= objectCount) { error = "rbxl: PRNT object id out of bounds"; return nullptr; }
                InstancePtr& slot = pool[static_cast<std::size_t>(oid)];
                if (!slot) continue;
                Instance* parent = nullptr;
                if (pid == -1) {
                    parent = root.get();
                } else {
                    if (pid < 0 || static_cast<std::uint32_t>(pid) >= objectCount) { error = "rbxl: PRNT parent id out of bounds"; return nullptr; }
                    if (pid == oid) continue;
                    parent = pool[static_cast<std::size_t>(pid)] ? pool[static_cast<std::size_t>(pid)].get() : nullptr;
                    if (parent == nullptr) {
                        Instance* ws = root->findFirstChildOfClass("Workspace");
                        parent = ws != nullptr ? ws : root.get();
                    }
                }
                parent->addChild(std::move(slot));
            }
        } else if (chunkName == std::string("END\0", 4)) {
            sawEnd = true;
            break;
        }
    }
    if (!sawEnd) {
        error = "rbxl: unexpected end of file (no END chunk)";
        return nullptr;
    }
    Instance* workspace = root->findFirstChildOfClass("Workspace");
    if (workspace == nullptr) {
        root->addChild(createInstance("Workspace"));
        workspace = root->findFirstChildOfClass("Workspace");
    }
    for (std::size_t i = 0; i < pool.size(); ++i) {
        if (pool[i]) workspace->addChild(std::move(pool[i]));
    }
    return root;
}

} // namespace

InstancePtr loadPlaceRbxl(const std::string& pathUtf8, std::string* error) {
    if (error != nullptr) error->clear();
    try {
        std::string localError;
        InstancePtr result = loadImpl(pathUtf8, localError);
        if (!result && error != nullptr) *error = localError;
        return result;
    } catch (...) {
        if (error != nullptr) *error = "rbxl: load failed (exception)";
        return nullptr;
    }
}

} // namespace RobloxPlatform::Runtime
