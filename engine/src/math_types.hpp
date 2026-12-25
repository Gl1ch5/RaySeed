#pragma once
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

namespace aether {

struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    Vec3() = default;
    Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3 operator/(float s) const { return {x / s, y / s, z / s}; }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
};

inline float dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float length(const Vec3& v) { return std::sqrt(dot(v, v)); }
inline Vec3 normalize(const Vec3& v) {
    float l = length(v);
    return (l > 1e-6f) ? (v / l) : Vec3(0, 1, 0);
}

struct alignas(16) Vec4 {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
    Vec4() = default;
    Vec4(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}
    Vec4(const Vec3& v, float w_) : x(v.x), y(v.y), z(v.z), w(w_) {}
};

struct alignas(16) Mat4 {
    float m[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};

    static Mat4 viewMatrix(const Vec3& eye, const Vec3& right, const Vec3& up, const Vec3& forward) {
        Mat4 v{};
        v.m[0] = right.x;    v.m[4] = right.y;    v.m[8]  = right.z;    v.m[12] = -dot(right, eye);
        v.m[1] = up.x;       v.m[5] = up.y;       v.m[9]  = up.z;       v.m[13] = -dot(up, eye);
        v.m[2] = -forward.x; v.m[6] = -forward.y; v.m[10] = -forward.z; v.m[14] = dot(forward, eye);
        v.m[3] = 0.0f;       v.m[7] = 0.0f;       v.m[11] = 0.0f;       v.m[15] = 1.0f;
        return v;
    }

    static Mat4 projMatrix(float tanHalfFov, float aspect, float zNear = 0.1f, float zFar = 600.0f) {
        Mat4 p{};
        std::memset(p.m, 0, sizeof(p.m));
        float f = 1.0f / tanHalfFov;
        p.m[0]  = f / aspect;
        p.m[5]  = f;
        // Vulkan NDC Z in [0, 1]: zNear -> 0.0, zFar -> 1.0 (right-handed camera looking down -Z)
        p.m[10] = zFar / (zNear - zFar);
        p.m[11] = -1.0f;
        p.m[14] = (zFar * zNear) / (zNear - zFar);
        return p;
    }

    static Mat4 mul(const Mat4& a, const Mat4& b) {
        Mat4 out{};
        for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 4; ++r) {
                float sum = 0.0f;
                for (int k = 0; k < 4; ++k) sum += a.m[k * 4 + r] * b.m[c * 4 + k];
                out.m[c * 4 + r] = sum;
            }
        return out;
    }

    static Mat4 inverse(const Mat4& a) {
        const float* m = a.m;
        float inv[16];
        inv[0] = m[5]*m[10]*m[15] - m[5]*m[11]*m[14] - m[9]*m[6]*m[15] + m[9]*m[7]*m[14] + m[13]*m[6]*m[11] - m[13]*m[7]*m[10];
        inv[4] = -m[4]*m[10]*m[15] + m[4]*m[11]*m[14] + m[8]*m[6]*m[15] - m[8]*m[7]*m[14] - m[12]*m[6]*m[11] + m[12]*m[7]*m[10];
        inv[8] = m[4]*m[9]*m[15] - m[4]*m[11]*m[13] - m[8]*m[5]*m[15] + m[8]*m[7]*m[13] + m[12]*m[5]*m[11] - m[12]*m[7]*m[9];
        inv[12] = -m[4]*m[9]*m[14] + m[4]*m[10]*m[13] + m[8]*m[5]*m[14] - m[8]*m[6]*m[13] - m[12]*m[5]*m[10] + m[12]*m[6]*m[9];
        inv[1] = -m[1]*m[10]*m[15] + m[1]*m[11]*m[14] + m[9]*m[2]*m[15] - m[9]*m[3]*m[14] - m[13]*m[2]*m[11] + m[13]*m[3]*m[10];
        inv[5] = m[0]*m[10]*m[15] - m[0]*m[11]*m[14] - m[8]*m[2]*m[15] + m[8]*m[3]*m[14] + m[12]*m[2]*m[11] - m[12]*m[3]*m[10];
        inv[9] = -m[0]*m[9]*m[15] + m[0]*m[11]*m[13] + m[8]*m[1]*m[15] - m[8]*m[3]*m[13] - m[12]*m[1]*m[11] + m[12]*m[3]*m[9];
        inv[13] = m[0]*m[9]*m[14] - m[0]*m[10]*m[13] - m[8]*m[1]*m[14] + m[8]*m[2]*m[13] + m[12]*m[1]*m[10] - m[12]*m[2]*m[9];
        inv[2] = m[1]*m[6]*m[15] - m[1]*m[7]*m[14] - m[5]*m[2]*m[15] + m[5]*m[3]*m[14] + m[13]*m[2]*m[7] - m[13]*m[3]*m[6];
        inv[6] = -m[0]*m[6]*m[15] + m[0]*m[7]*m[14] + m[4]*m[2]*m[15] - m[4]*m[3]*m[14] - m[12]*m[2]*m[7] + m[12]*m[3]*m[6];
        inv[10] = m[0]*m[5]*m[15] - m[0]*m[7]*m[13] - m[4]*m[1]*m[15] + m[4]*m[3]*m[13] + m[12]*m[1]*m[7] - m[12]*m[3]*m[5];
        inv[14] = -m[0]*m[5]*m[14] + m[0]*m[6]*m[13] + m[4]*m[1]*m[14] - m[4]*m[2]*m[13] - m[12]*m[1]*m[6] + m[12]*m[2]*m[5];
        inv[3] = -m[1]*m[6]*m[11] + m[1]*m[7]*m[10] + m[5]*m[2]*m[11] - m[5]*m[3]*m[10] - m[9]*m[2]*m[7] + m[9]*m[3]*m[6];
        inv[7] = m[0]*m[6]*m[11] - m[0]*m[7]*m[10] - m[4]*m[2]*m[11] + m[4]*m[3]*m[10] + m[8]*m[2]*m[7] - m[8]*m[3]*m[6];
        inv[11] = -m[0]*m[5]*m[11] + m[0]*m[7]*m[9] + m[4]*m[1]*m[11] - m[4]*m[3]*m[9] - m[8]*m[1]*m[7] + m[8]*m[3]*m[5];
        inv[15] = m[0]*m[5]*m[10] - m[0]*m[6]*m[9] - m[4]*m[1]*m[10] + m[4]*m[2]*m[9] + m[8]*m[1]*m[6] - m[8]*m[2]*m[5];
        float det = m[0]*inv[0] + m[1]*inv[4] + m[2]*inv[8] + m[3]*inv[12];
        Mat4 out{};
        if (std::abs(det) < 1e-12f) return out;
        float invDet = 1.0f / det;
        for (int i = 0; i < 16; ++i) out.m[i] = inv[i] * invDet;
        return out;
    }

    static Mat4 trs(const Vec3& pos, const Vec3& rot, const Vec3& sc) {
        float cx = std::cos(rot.x), sx = std::sin(rot.x);
        float cy = std::cos(rot.y), sy = std::sin(rot.y);
        float cz = std::cos(rot.z), szr = std::sin(rot.z);
        float r00 = cz * cy, r01 = cz * sy * sx - szr * cx, r02 = cz * sy * cx + szr * sx;
        float r10 = szr * cy, r11 = szr * sy * sx + cz * cx, r12 = szr * sy * cx - cz * sx;
        float r20 = -sy,      r21 = cy * sx,                 r22 = cy * cx;
        Mat4 out{};
        out.m[0] = r00 * sc.x; out.m[4] = r01 * sc.y; out.m[8]  = r02 * sc.z; out.m[12] = pos.x;
        out.m[1] = r10 * sc.x; out.m[5] = r11 * sc.y; out.m[9]  = r12 * sc.z; out.m[13] = pos.y;
        out.m[2] = r20 * sc.x; out.m[6] = r21 * sc.y; out.m[10] = r22 * sc.z; out.m[14] = pos.z;
        out.m[3] = 0.0f;       out.m[7] = 0.0f;       out.m[11] = 0.0f;       out.m[15] = 1.0f;
        return out;
    }

    static Mat4 lookAtPerspective(const Vec3& eye, const Vec3& right, const Vec3& up,
                                  const Vec3& forward, float tanHalfFov, float aspect,
                                  float zNear = 0.1f, float zFar = 600.0f) {
        return mul(projMatrix(tanHalfFov, aspect, zNear, zFar), viewMatrix(eye, right, up, forward));
    }
};

struct Quat {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;
    Quat() = default;
    Quat(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}
    Quat normalized() const {
        float l = std::sqrt(x * x + y * y + z * z + w * w);
        return (l > 1e-8f) ? Quat(x / l, y / l, z / l, w / l) : Quat(0, 0, 0, 1);
    }
    void toMat3RowMajor(float r[3][3]) const {
        float xx = x * x, yy = y * y, zz = z * z;
        float xy = x * y, xz = x * z, yz = y * z;
        float wx = w * x, wy = w * y, wz = w * z;
        r[0][0] = 1.0f - 2.0f * (yy + zz); r[0][1] = 2.0f * (xy - wz);        r[0][2] = 2.0f * (xz + wy);
        r[1][0] = 2.0f * (xy + wz);        r[1][1] = 1.0f - 2.0f * (xx + zz); r[1][2] = 2.0f * (yz - wx);
        r[2][0] = 2.0f * (xz - wy);        r[2][1] = 2.0f * (yz + wx);        r[2][2] = 1.0f - 2.0f * (xx + yy);
    }
};

struct RtMeshInstance {
    int slot = 0;
    Vec3 pos{0, 0, 0};
    Quat rot{};
    Vec3 scale{1, 1, 1};
    uint32_t mask = 0x01u;
};

struct alignas(16) GpuObject {
    Vec4 pos_type;
    Vec4 size_param;
    Vec4 rot_matId;
    Vec4 anim_flags;
};

struct alignas(16) GpuMaterial {
    Vec4 albedo_metallic;
    Vec4 emissive_strength;
    Vec4 pbr_params; // x = roughness, y = clearcoat, z = transmission, w = detailId
};

struct alignas(16) GpuLight {
    Vec4 pos_radius;
    Vec4 color_intensity;
    Vec4 dir_type;
    Vec4 extra;
};

struct alignas(16) GpuBvhNode {
    Vec4 aabbMin_leftFirst;
    Vec4 aabbMax_primCount;
};
static_assert(sizeof(GpuBvhNode) == 32, "GpuBvhNode must be 32 bytes");

// Unified reconstruction / denoiser selector (Windows + Linux)
enum class ReconstructMode : uint32_t {
    Raw = 0,
    Svgf = 1,
    NrdReblur = 2,
    NrdRelax = 3,
    DlssRR = 4,
    // Legacy alias kept for source compatibility
    Off = Raw
};

inline constexpr uint32_t kReconstructModeCount = 5;

inline const char* reconstructModeName(ReconstructMode m) {
    switch (m) {
        case ReconstructMode::Raw:       return "RAW";
        case ReconstructMode::Svgf:      return "SVGF";
        case ReconstructMode::NrdReblur: return "NRD REBLUR";
        case ReconstructMode::NrdRelax:  return "NRD RELAX";
        case ReconstructMode::DlssRR:    return "DLSS RR";
        default:                         return "RAW";
    }
}

inline const char* reconstructModeId(ReconstructMode m) {
    switch (m) {
        case ReconstructMode::Raw:       return "raw";
        case ReconstructMode::Svgf:      return "svgf";
        case ReconstructMode::NrdReblur: return "nrd_reblur";
        case ReconstructMode::NrdRelax:  return "nrd_relax";
        case ReconstructMode::DlssRR:    return "dlss_rr";
        default:                         return "raw";
    }
}

inline bool parseReconstructMode(const std::string& rawStr, ReconstructMode& out) {
    std::string s = rawStr;
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    if (s == "raw" || s == "off" || s == "raw_pt" || s == "none") { out = ReconstructMode::Raw; return true; }
    if (s == "svgf") { out = ReconstructMode::Svgf; return true; }
    if (s == "nrd_reblur" || s == "reblur" || s == "nrd") { out = ReconstructMode::NrdReblur; return true; }
    if (s == "nrd_relax" || s == "relax") { out = ReconstructMode::NrdRelax; return true; }
    if (s == "dlss_rr" || s == "dlssrr" || s == "dlss") { out = ReconstructMode::DlssRR; return true; }
    return false;
}

enum class UpscalerMode : uint32_t {
    None = 0,
    DlssRR = 1,
    Fsr = 2
};

inline const char* upscalerModeName(UpscalerMode m) {
    switch (m) {
        case UpscalerMode::DlssRR: return "DLSS RR";
        case UpscalerMode::Fsr:    return "AMD FSR";
        default:                   return "Native";
    }
}

enum class RrPreset : uint32_t { Default = 0, PresetD = 1, PresetE = 2, PresetF = 3 };
inline const char* rrPresetName(RrPreset p) {
    switch (p) {
        case RrPreset::PresetD: return "PRESET D";
        case RrPreset::PresetE: return "PRESET E";
        case RrPreset::PresetF: return "PRESET F";
        default:                return "DEFAULT";
    }
}

enum class ToneMapMode : int { AgX = 0, AcesFilmic = 1, KhronosNeutral = 2, Reinhard = 3 };
inline const char* toneMapModeName(ToneMapMode m) {
    switch (m) {
        case ToneMapMode::AcesFilmic:     return "ACES Filmic";
        case ToneMapMode::KhronosNeutral: return "Khronos PBR Neutral";
        case ToneMapMode::Reinhard:       return "Reinhard";
        default:                          return "AgX";
    }
}

struct ColorGradingSettings {
    ToneMapMode toneMapMode = ToneMapMode::AgX;
    float manualEV          = 0.0f;
    bool autoExposure       = false;
    float adaptSpeedUp      = 2.2f;
    float adaptSpeedDown    = 1.2f;
    float minEV             = -3.0f;
    float maxEV             = 4.0f;
    float targetLuminance   = 0.18f;
    float lutIntensity      = 1.0f;
    int selectedLutIndex    = 0;
};

// Lean SceneUBO — matches RaySeed/shaders/common.glsl byte-for-byte!
struct alignas(16) SceneUBO {
    Vec4 camPos_fov;          // 0
    Vec4 camRight_aspect;     // 16
    Vec4 camUp_time;          // 32
    Vec4 camForward_frame;    // 48
    Mat4 prevViewProj;        // 64
    Mat4 currViewProj;        // 128
    Vec4 sunDir_intensity;    // 192
    Vec4 sunColor_fogDensity; // 208
    Vec4 skyTop_giStrength;   // 224
    Vec4 skyHorizon_reflStr;  // 240
    Vec4 renderParams;        // 256
    Vec4 flags;               // 272
    Vec4 postParams;          // 288
    Vec4 colorParams;         // 304
    Vec4 autoExpParams;       // 320
    Vec4 extraParams;         // 336  (w = infiniteGround 0/1)
    Vec4 worldParams;         // 352  (x = maxTraceDist, y = groundProtoId 20..25, z = sunSpecScale, w = hazeDensity)
    Vec4 skyProcParams;       // 368  (x = skyMode 0=hdri/1=procedural, y = turbidity, z = sunElevationDeg, w = sunAzimuthDeg)
};

static_assert(sizeof(GpuObject) == 64, "GpuObject must be 64 bytes");
static_assert(sizeof(GpuMaterial) == 48, "GpuMaterial must be 48 bytes");
static_assert(sizeof(GpuLight) == 64, "GpuLight must be 64 bytes");
static_assert(sizeof(SceneUBO) == 384, "SceneUBO must be 384 bytes");

} // namespace aether
