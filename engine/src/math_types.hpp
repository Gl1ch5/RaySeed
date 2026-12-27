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

// Halton low-discrepancy sequence (1-based index, prime base 2 or 3)
inline float haltonSequence(uint32_t idx, uint32_t base) {
    float f = 1.0f;
    float r = 0.0f;
    while (idx > 0u) {
        f /= float(base);
        r += f * float(idx % base);
        idx /= base;
    }
    return r;
}

// Compute Halton(2, 3) subpixel jitter in [-0.5, 0.5] pixels over phaseCount phases (8..16)
inline void computeHaltonJitter(uint32_t frameIdx, float& outX, float& outY, uint32_t phaseCount = 16u) {
    uint32_t phases = (phaseCount < 1u) ? 16u : phaseCount;
    uint32_t jIdx = (frameIdx % phases) + 1u;
    outX = haltonSequence(jIdx, 2u) - 0.5f;
    outY = haltonSequence(jIdx, 3u) - 0.5f;
}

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

inline std::string toLowerAscii(const std::string& rawStr) {
    std::string s = rawStr;
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}

// Layer 1: Unified reconstruction / denoiser selector (Windows + Linux)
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
    std::string s = toLowerAscii(rawStr);
    if (s == "raw" || s == "off" || s == "raw_pt" || s == "none") { out = ReconstructMode::Raw; return true; }
    if (s == "svgf") { out = ReconstructMode::Svgf; return true; }
    if (s == "nrd_reblur" || s == "reblur" || s == "nrd") { out = ReconstructMode::NrdReblur; return true; }
    if (s == "nrd_relax" || s == "relax") { out = ReconstructMode::NrdRelax; return true; }
    if (s == "dlss_rr" || s == "dlssrr" || s == "dlss") { out = ReconstructMode::DlssRR; return true; }
    return false;
}

// Layer 2: Upscaler / Anti-Aliasing selector
enum class UpscalerMode : uint32_t {
    Off = 0,
    Taa = 1,
    DlssSR = 2,
    Fsr = 3,
    XeSS = 4,
    // Legacy alias kept for source compatibility
    None = Off
};

inline constexpr uint32_t kUpscalerModeCount = 5;

inline const char* upscalerModeName(UpscalerMode m) {
    switch (m) {
        case UpscalerMode::Taa:    return "TAA";
        case UpscalerMode::DlssSR: return "DLSS SR";
        case UpscalerMode::Fsr:    return "AMD FSR";
        case UpscalerMode::XeSS:   return "Intel XeSS";
        default:                   return "Off";
    }
}

inline const char* upscalerModeId(UpscalerMode m) {
    switch (m) {
        case UpscalerMode::Taa:    return "taa";
        case UpscalerMode::DlssSR: return "dlss_sr";
        case UpscalerMode::Fsr:    return "fsr";
        case UpscalerMode::XeSS:   return "xess";
        default:                   return "off";
    }
}

inline bool parseUpscalerMode(const std::string& rawStr, UpscalerMode& out) {
    std::string s = toLowerAscii(rawStr);
    if (s == "off" || s == "none" || s == "native") { out = UpscalerMode::Off; return true; }
    if (s == "taa") { out = UpscalerMode::Taa; return true; }
    if (s == "dlss_sr" || s == "dlss" || s == "dlaa") { out = UpscalerMode::DlssSR; return true; }
    if (s == "fsr" || s == "amd_fsr") { out = UpscalerMode::Fsr; return true; }
    if (s == "xess" || s == "intel_xess") { out = UpscalerMode::XeSS; return true; }
    return false;
}

enum class UpscalerPreset : uint32_t {
    NativeAA = 0, // Native 100% / DLAA
    Quality = 1,
    Balanced = 2,
    Performance = 3
};

inline constexpr uint32_t kUpscalerPresetCount = 4;

inline const char* upscalerPresetName(UpscalerPreset p, bool isDlss = false) {
    switch (p) {
        case UpscalerPreset::NativeAA:    return isDlss ? "DLAA" : "Native AA";
        case UpscalerPreset::Quality:     return "Quality";
        case UpscalerPreset::Balanced:    return "Balanced";
        case UpscalerPreset::Performance: return "Performance";
        default:                          return "Quality";
    }
}

inline const char* upscalerPresetId(UpscalerPreset p) {
    switch (p) {
        case UpscalerPreset::NativeAA:    return "native";
        case UpscalerPreset::Quality:     return "quality";
        case UpscalerPreset::Balanced:    return "balanced";
        case UpscalerPreset::Performance: return "performance";
        default:                          return "quality";
    }
}

inline bool parseUpscalerPreset(const std::string& rawStr, UpscalerPreset& out) {
    std::string s = toLowerAscii(rawStr);
    if (s == "native" || s == "native_aa" || s == "dlaa") { out = UpscalerPreset::NativeAA; return true; }
    if (s == "quality") { out = UpscalerPreset::Quality; return true; }
    if (s == "balanced") { out = UpscalerPreset::Balanced; return true; }
    if (s == "performance" || s == "perf") { out = UpscalerPreset::Performance; return true; }
    return false;
}

inline float upscalerPresetScale(UpscalerPreset p) {
    switch (p) {
        case UpscalerPreset::NativeAA:    return 1.0f;
        case UpscalerPreset::Quality:     return 1.0f / 1.5f;
        case UpscalerPreset::Balanced:    return 1.0f / 1.7f;
        case UpscalerPreset::Performance: return 0.5f;
        default:                          return 1.0f;
    }
}

// Layer 3: Frame Generation selector
enum class FrameGenMode : uint32_t {
    Off = 0,
    DlssG = 1,
    FsrFg = 2,
    XeSSFg = 3
};

inline constexpr uint32_t kFrameGenModeCount = 4;

inline const char* frameGenModeName(FrameGenMode m) {
    switch (m) {
        case FrameGenMode::DlssG:  return "DLSS-G";
        case FrameGenMode::FsrFg:  return "FSR FG";
        case FrameGenMode::XeSSFg: return "XeSS FG";
        default:                   return "Off";
    }
}

inline const char* frameGenModeId(FrameGenMode m) {
    switch (m) {
        case FrameGenMode::DlssG:  return "dlss_g";
        case FrameGenMode::FsrFg:  return "fsr_fg";
        case FrameGenMode::XeSSFg: return "xess_fg";
        default:                   return "off";
    }
}

inline bool parseFrameGenMode(const std::string& rawStr, FrameGenMode& out) {
    std::string s = toLowerAscii(rawStr);
    if (s == "off" || s == "none") { out = FrameGenMode::Off; return true; }
    if (s == "dlss_g" || s == "dlssg" || s == "dlss_fg") { out = FrameGenMode::DlssG; return true; }
    if (s == "fsr_fg" || s == "fsrfg") { out = FrameGenMode::FsrFg; return true; }
    if (s == "xess_fg" || s == "xessfg") { out = FrameGenMode::XeSSFg; return true; }
    return false;
}

inline int sanitizeFrameGenMult(int mult) {
    if (mult == 2 || mult == 3 || mult == 4 || mult == 6) return mult;
    if (mult <= 2) return 2;
    if (mult == 5) return 4;
    return 6;
}

// Layer 4: Low Latency selector
enum class LatencyMode : uint32_t {
    Off = 0,
    Reflex = 1,
    AntiLag2 = 2,
    Reflex2Latewarp = 3
};

inline constexpr uint32_t kLatencyModeCount = 4;

inline const char* latencyModeName(LatencyMode m) {
    switch (m) {
        case LatencyMode::Reflex:          return "NVIDIA Reflex";
        case LatencyMode::AntiLag2:        return "AMD Anti-Lag 2";
        case LatencyMode::Reflex2Latewarp: return "Reflex 2 (Latewarp)";
        default:                           return "Off";
    }
}

inline const char* latencyModeId(LatencyMode m) {
    switch (m) {
        case LatencyMode::Reflex:          return "reflex";
        case LatencyMode::AntiLag2:        return "antilag2";
        case LatencyMode::Reflex2Latewarp: return "latewarp";
        default:                           return "off";
    }
}

inline bool parseLatencyMode(const std::string& rawStr, LatencyMode& out) {
    std::string s = toLowerAscii(rawStr);
    if (s == "off" || s == "none") { out = LatencyMode::Off; return true; }
    if (s == "reflex" || s == "reflex1" || s == "nv_reflex") { out = LatencyMode::Reflex; return true; }
    if (s == "antilag2" || s == "anti_lag2" || s == "antilag" || s == "amd_antilag2") { out = LatencyMode::AntiLag2; return true; }
    if (s == "latewarp" || s == "reflex2" || s == "reflex2_latewarp" || s == "framewarp") { out = LatencyMode::Reflex2Latewarp; return true; }
    return false;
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

// Pipeline selector: Pure Path Tracing vs Cyberpunk 2077-style Hybrid RTX
enum class RenderPipelineMode : uint32_t {
    PathTracing = 0,
    HybridRtx   = 1
};

inline const char* renderPipelineModeName(RenderPipelineMode m) {
    return (m == RenderPipelineMode::HybridRtx) ? "Hybrid RTX" : "Path Tracing";
}
inline const char* renderPipelineModeId(RenderPipelineMode m) {
    return (m == RenderPipelineMode::HybridRtx) ? "hybrid" : "pt";
}
inline bool parseRenderPipelineMode(const std::string& rawStr, RenderPipelineMode& out) {
    std::string s = toLowerAscii(rawStr);
    if (s == "pt" || s == "pathtracing" || s == "path_tracing") { out = RenderPipelineMode::PathTracing; return true; }
    if (s == "hybrid" || s == "hybrid_rtx" || s == "hybridrtx") { out = RenderPipelineMode::HybridRtx; return true; }
    return false;
}

enum class HybridGiPreset : uint32_t {
    Medium = 0,  // DDGI + RTAO (0 long diffuse rays)
    Ultra  = 1,  // 0.5 rpp checkerboard medium-range diffuse + emissive + DDGI
    Psycho = 2   // 1 rpp full 1-bounce diffuse GI + emissive + DDGI
};

inline const char* hybridGiPresetId(HybridGiPreset p) {
    switch (p) {
        case HybridGiPreset::Medium: return "medium";
        case HybridGiPreset::Ultra:  return "ultra";
        default:                     return "psycho";
    }
}
inline bool parseHybridGiPreset(const std::string& rawStr, HybridGiPreset& out) {
    std::string s = toLowerAscii(rawStr);
    if (s == "medium" || s == "med") { out = HybridGiPreset::Medium; return true; }
    if (s == "ultra")                { out = HybridGiPreset::Ultra;  return true; }
    if (s == "psycho" || s == "high") { out = HybridGiPreset::Psycho; return true; }
    return false;
}

enum class HybridReflMode : uint32_t {
    Off  = 0,  // DDGI fallback only
    On   = 1,  // 0.5 rpp checkerboard + roughness cutoff
    Full = 2   // 1.0 rpp full + roughness cutoff
};

inline const char* hybridReflModeId(HybridReflMode m) {
    switch (m) {
        case HybridReflMode::Off:  return "off";
        case HybridReflMode::Full: return "full";
        default:                   return "on";
    }
}
inline bool parseHybridReflMode(const std::string& rawStr, HybridReflMode& out) {
    std::string s = toLowerAscii(rawStr);
    if (s == "off" || s == "false" || s == "0") { out = HybridReflMode::Off;  return true; }
    if (s == "on"  || s == "true"  || s == "1" || s == "half" || s == "checkerboard") { out = HybridReflMode::On; return true; }
    if (s == "full" || s == "2") { out = HybridReflMode::Full; return true; }
    return false;
}

struct HybridConfig {
    HybridGiPreset giPreset = HybridGiPreset::Psycho;
    HybridReflMode reflections = HybridReflMode::On;
    bool shadows = true;
    bool rtao = true;
    float roughnessCutoff = 0.65f;
    float ddgiHysteresis = 0.96f;
    float ddgiProbeSpacing = 2.0f;
    float rtaoRadius = 1.8f;
};

// Lean SceneUBO — matches engine/shaders/common.glsl byte-for-byte!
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
    Vec4 jitterParams;        // 384  (xy = jitterCurr [-0.5,0.5] px, zw = jitterPrev [-0.5,0.5] px)
    Mat4 latewarpReproj;      // 400  (renderedVP * inverse(freshVP) for Latewarp shader reprojection)
    Vec4 hybridParams0;       // 464  (x = pipeline 0=pt/1=hybrid, y = giPreset 0..2, z = reflMode 0..2, w = shadows 0/1)
    Vec4 hybridParams1;       // 480  (x = rtao 0/1, y = roughnessCutoff, z = ddgiHysteresis, w = ddgiReset 0/1)
    Vec4 ddgiOrigin_spacing;  // 496  (xyz = volume world origin, w = probeSpacing)
    Vec4 ddgiGrid_scroll;     // 512  (xyz = integer toroidal scroll offset, w = raysPerProbe)
    Vec4 ddgiPrevOrigin;      // 528  (xyz = previous volume origin, w = rtaoRadius)
};

static_assert(sizeof(GpuObject) == 64, "GpuObject must be 64 bytes");
static_assert(sizeof(GpuMaterial) == 48, "GpuMaterial must be 48 bytes");
static_assert(sizeof(GpuLight) == 64, "GpuLight must be 64 bytes");
static_assert(sizeof(SceneUBO) == 544, "SceneUBO must be 544 bytes");
static_assert((sizeof(SceneUBO) % 16) == 0, "SceneUBO must be 16-byte aligned for std140");

} // namespace aether
