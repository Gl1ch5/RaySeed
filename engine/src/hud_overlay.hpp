#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

namespace aether {

struct HudState {
    float fps = 0.0f;
    float frameMs = 0.0f;
    float moveSpeed = 7.5f;
    int ptSpp = 1;
    int ptBounces = 2;
    uint32_t renderW = 1280, renderH = 720;
    uint32_t displayW = 1280, displayH = 720;
    std::string rtBackendStatus = "SW-BVH";
    std::string reconstructStatus = "DLSS RR";
    bool hudVisible = true;
    bool mouseCaptured = false;
    bool menuOpen = false;
    int menuIndex = 0;
};

// Frameless Obsidian Mono v2.3 Text HUD (S = 0%, zero boxes, zero background panels).
// Renders clean JetBrains Mono typography directly over the viewport with a subtle
// soft glyph-only drop shadow for legibility on both bright sky and dark geometry.
class Ps1Hud {
public:
    static constexpr int MENU_ITEMS = 10;
    uint32_t width = 1280;
    uint32_t height = 720;
    std::vector<uint8_t> rgba;
    bool dirty = true;
    bool clearedWhenHidden = false;

    bool fontMedLoaded = false;
    bool fontRegLoaded = false;
    std::vector<uint8_t> fontMedData;
    std::vector<uint8_t> fontRegData;
    stbtt_fontinfo fontMed{};
    stbtt_fontinfo fontReg{};

    bool init(uint32_t w, uint32_t h, const std::string& fontDir = "engine/assets/fonts") {
        width = w;
        height = h;
        rgba.assign(size_t(w) * h * 4, 0);
        clearedWhenHidden = false;
        dirty = true;
        if (fontMedLoaded && fontRegLoaded) return true;

        fontMedLoaded = loadFontFile(fontDir + "/JetBrainsMono-Medium.ttf", fontMedData, fontMed);
        if (!fontMedLoaded) {
            fontMedLoaded = loadFontFile(fontDir + "/AetherMonoBold.ttf", fontMedData, fontMed);
        }
        fontRegLoaded = loadFontFile(fontDir + "/JetBrainsMono-Regular.ttf", fontRegData, fontReg);
        if (!fontRegLoaded) {
            fontRegLoaded = loadFontFile(fontDir + "/AetherMono.ttf", fontRegData, fontReg);
        }
        if (!fontRegLoaded && fontMedLoaded) { fontReg = fontMed; fontRegLoaded = true; }
        if (!fontMedLoaded && fontRegLoaded) { fontMed = fontReg; fontMedLoaded = true; }
        return true;
    }

    void render(const HudState& st) {
        if (!st.hudVisible) {
            if (!clearedWhenHidden) {
                std::memset(rgba.data(), 0, rgba.size());
                dirty = true;
                clearedWhenHidden = true;
            } else {
                dirty = false;
            }
            return;
        }
        clearedWhenHidden = false;
        std::memset(rgba.data(), 0, rgba.size());

        // Obsidian Mono v2.3 monochrome tokens (S = 0%, pure solid legibility)
        const uint8_t text1[4] = {245, 245, 245, 255}; // #F5F5F5 crisp primary
        const uint8_t text2[4] = {238, 238, 238, 244}; // calm clear secondary
        const uint8_t text3[4] = {224, 224, 224, 228}; // subtle tertiary

        // Top-left: pure frameless telemetry (4/8px grid margin: 24px left, 38px baseline)
        {
            const int x = 24;
            std::ostringstream fpsS;
            fpsS << std::fixed << std::setprecision(0) << st.fps << " fps";
            float nextX = drawText(fontMed, fontMedLoaded, x, 40, 22.0f, fpsS.str(), text1, 0.0f);

            std::ostringstream msS;
            msS << std::fixed << std::setprecision(1) << st.frameMs << " ms";
            drawText(fontReg, fontRegLoaded, int(nextX) + 16, 40, 14.0f, msS.str(), text2, 0.0f);

            std::ostringstream meta;
            meta << st.ptSpp << " spp   " << st.ptBounces << " bounces   "
                 << st.rtBackendStatus << "   " << st.reconstructStatus;
            drawText(fontReg, fontRegLoaded, x, 62, 12.5f, meta.str(), text2, 0.15f);

            std::ostringstream res;
            res << st.renderW << "x" << st.renderH << " -> " << st.displayW << "x" << st.displayH;
            drawText(fontReg, fontRegLoaded, x, 80, 12.0f, res.str(), text3, 0.15f);
        }

        // Bottom-left: calm single-line noclip state & minimal keys (zero boxes)
        {
            const int x = 24;
            const int y = int(height) - 24;
            std::ostringstream line;
            line << "noclip  " << std::fixed << std::setprecision(1) << st.moveSpeed << " m/s";
            if (!st.mouseCaptured) {
                line << "     click to look   wasd   space / ctrl   wheel speed   f11 controls   h hud";
            }
            drawText(fontReg, fontRegLoaded, x, y, 12.5f, line.str(), text2, 0.15f);
        }

        // Minimal center dot only when mouse is captured (zero crosshair lines)
        if (st.mouseCaptured) {
            int cx = int(width) / 2;
            int cy = int(height) / 2;
            const uint8_t sh[4] = {0, 0, 0, 110};
            putPixel(cx - 1, cy, sh); putPixel(cx + 1, cy, sh);
            putPixel(cx, cy - 1, sh); putPixel(cx, cy + 1, sh);
            const uint8_t dot[4] = {242, 242, 242, 230};
            putPixel(cx, cy, dot);
        }

        dirty = true;
    }

private:
    static bool loadFontFile(const std::string& path, std::vector<uint8_t>& data, stbtt_fontinfo& info) {
        std::ifstream f(path, std::ios::binary | std::ios::ate);
        if (!f.is_open()) return false;
        size_t sz = size_t(f.tellg());
        if (sz < 64) return false;
        f.seekg(0);
        data.resize(sz);
        f.read(reinterpret_cast<char*>(data.data()), std::streamsize(sz));
        return stbtt_InitFont(&info, data.data(), stbtt_GetFontOffsetForIndex(data.data(), 0)) != 0;
    }

    void blendPixel(int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t aByte) {
        if (x < 0 || y < 0 || x >= int(width) || y >= int(height) || aByte == 0) return;
        uint8_t* p = &rgba[(size_t(y) * width + size_t(x)) * 4];
        float srcA = float(aByte) / 255.0f;
        float dstA = float(p[3]) / 255.0f;
        float outA = srcA + dstA * (1.0f - srcA);
        if (outA <= 1e-4f) return;
        p[0] = uint8_t((r * srcA + p[0] * dstA * (1.0f - srcA)) / outA);
        p[1] = uint8_t((g * srcA + p[1] * dstA * (1.0f - srcA)) / outA);
        p[2] = uint8_t((b * srcA + p[2] * dstA * (1.0f - srcA)) / outA);
        p[3] = uint8_t(std::min(255.0f, outA * 255.0f));
    }

    void putPixel(int x, int y, const uint8_t c[4]) {
        blendPixel(x, y, c[0], c[1], c[2], c[3]);
    }

    // Renders text with a very subtle glyph-only shadow (no background box) for readability over bright HDR skies
    float drawText(const stbtt_fontinfo& fi, bool loaded, int x, int y, float pxH,
                   const std::string& text, const uint8_t col[4], float tracking) {
        if (!loaded) return float(x);
        float scale = stbtt_ScaleForPixelHeight(&fi, pxH);
        float curX = float(x);

        // Pass 1: ultra-subtle soft shadow strictly under glyphs
        {
            float sx = float(x);
            for (unsigned char ch : text) {
                int x0, y0, x1, y1;
                stbtt_GetCodepointBitmapBox(&fi, ch, scale, scale, &x0, &y0, &x1, &y1);
                int gw = x1 - x0, gh = y1 - y0;
                if (gw > 0 && gh > 0) {
                    std::vector<uint8_t> bmp(size_t(gw) * gh);
                    stbtt_MakeCodepointBitmap(&fi, bmp.data(), gw, gh, gw, scale, scale, ch);
                    for (int yy = 0; yy < gh; ++yy) {
                        for (int xx = 0; xx < gw; ++xx) {
                            uint8_t cov = bmp[yy * gw + xx];
                            if (cov > 6) {
                                int px = int(sx) + x0 + xx;
                                int py = y + y0 + yy;
                                blendPixel(px,     py + 1, 0, 0, 0, uint8_t(cov * 0.42f));
                                blendPixel(px + 1, py + 1, 0, 0, 0, uint8_t(cov * 0.20f));
                            }
                        }
                    }
                }
                int adv = 0, lsb = 0;
                stbtt_GetCodepointHMetrics(&fi, ch, &adv, &lsb);
                sx += float(adv) * scale + tracking;
            }
        }

        // Pass 2: crisp solid foreground glyph (slightly boosted mid-coverage for clean antialiasing)
        for (unsigned char ch : text) {
            int x0, y0, x1, y1;
            stbtt_GetCodepointBitmapBox(&fi, ch, scale, scale, &x0, &y0, &x1, &y1);
            int gw = x1 - x0, gh = y1 - y0;
            if (gw > 0 && gh > 0) {
                std::vector<uint8_t> bmp(size_t(gw) * gh);
                stbtt_MakeCodepointBitmap(&fi, bmp.data(), gw, gh, gw, scale, scale, ch);
                for (int yy = 0; yy < gh; ++yy) {
                    for (int xx = 0; xx < gw; ++xx) {
                        uint8_t cov = bmp[yy * gw + xx];
                        if (cov > 4) {
                            float cf = std::pow(float(cov) / 255.0f, 0.78f);
                            uint8_t a = uint8_t(std::min(255.0f, cf * float(col[3])));
                            blendPixel(int(curX) + x0 + xx, y + y0 + yy, col[0], col[1], col[2], a);
                        }
                    }
                }
            }
            int adv = 0, lsb = 0;
            stbtt_GetCodepointHMetrics(&fi, ch, &adv, &lsb);
            curX += float(adv) * scale + tracking;
        }
        return curX;
    }
};

} // namespace aether
