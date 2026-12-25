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

// Minimalist RaySeed HUD overlay rasterizer (zero game-specific clutter)
class Ps1Hud {
public:
    static constexpr int MENU_ITEMS = 10;
    uint32_t width = 1280;
    uint32_t height = 720;
    std::vector<uint8_t> rgba;
    bool dirty = true;
    bool fontLoaded = false;
    std::vector<uint8_t> fontData;
    stbtt_fontinfo font{};

    bool init(uint32_t w, uint32_t h, const std::string& fontDir = "fonts") {
        width = w; height = h;
        rgba.assign(size_t(w) * h * 4, 0);
        const char* candidates[] = {"/AetherMonoBold.ttf", "/AetherMono.ttf", "/AetherPS1.ttf"};
        for (const char* c : candidates) {
            std::string path = fontDir + c;
            std::ifstream f(path, std::ios::binary | std::ios::ate);
            if (!f.is_open()) continue;
            size_t sz = size_t(f.tellg()); f.seekg(0);
            fontData.resize(sz);
            f.read(reinterpret_cast<char*>(fontData.data()), std::streamsize(sz));
            if (stbtt_InitFont(&font, fontData.data(), stbtt_GetFontOffsetForIndex(fontData.data(), 0))) {
                fontLoaded = true;
                break;
            }
        }
        return true;
    }

    void render(const HudState& st) {
        std::memset(rgba.data(), 0, rgba.size());
        if (!st.hudVisible) { dirty = true; return; }

        const uint8_t bg[4]     = {10, 12, 16, 198};
        const uint8_t border[4] = {96, 108, 124, 210};
        const uint8_t white[4]  = {234, 238, 244, 255};
        const uint8_t muted[4]  = {148, 158, 172, 235};
        const uint8_t accent[4] = {104, 184, 255, 255};

        // Top-left compact telemetry badge
        {
            int x = 16, y = 14, w = 296, h = 58;
            fillRect(x, y, w, h, bg);
            drawFrame(x, y, w, h, border, accent);
            drawText(x + 12, y + 20, 13.0f, "RAYSEED", white);
            std::ostringstream fpsS;
            fpsS << std::fixed << std::setprecision(0) << st.fps << " FPS";
            drawText(x + w - 68, y + 20, 13.0f, fpsS.str(), accent);
            fillRect(x + 10, y + 27, w - 20, 1, border);
            std::ostringstream l2;
            l2 << st.ptSpp << "SPP " << st.ptBounces << "B | " << st.rtBackendStatus << " | " << st.reconstructStatus;
            drawText(x + 12, y + 42, 10.5f, l2.str(), white);
            std::ostringstream l3;
            l3 << st.renderW << "x" << st.renderH << " -> " << st.displayW << "x" << st.displayH
               << "  " << std::fixed << std::setprecision(1) << st.frameMs << " ms";
            drawText(x + 12, y + 54, 9.5f, l3.str(), muted);
        }

        // Bottom-left tiny noclip hint
        {
            int x = 16, y = int(height) - 38, w = 440, h = 24;
            fillRect(x, y, w, h, bg);
            drawFrame(x, y, w, h, border, accent);
            std::ostringstream s;
            s << "NOCLIP " << std::fixed << std::setprecision(1) << st.moveSpeed
              << " m/s  |  WASD+SPACE/CTRL  WHEEL:SPD  F11:STUDIO  H:HUD";
            drawText(x + 10, y + 16, 9.5f, s.str(), st.mouseCaptured ? muted : white);
        }

        // Tiny center dot when mouse locked
        if (st.mouseCaptured) {
            int cx = int(width) / 2, cy = int(height) / 2;
            fillRect(cx - 1, cy - 1, 3, 3, bg);
            putPixel(cx, cy, accent);
        }
        dirty = true;
    }

private:
    void putPixel(int x, int y, const uint8_t c[4]) {
        if (x < 0 || y < 0 || x >= int(width) || y >= int(height)) return;
        uint8_t* p = &rgba[(size_t(y) * width + size_t(x)) * 4];
        float a = c[3] / 255.0f;
        float inv = 1.0f - a;
        p[0] = uint8_t(c[0] * a + p[0] * inv);
        p[1] = uint8_t(c[1] * a + p[1] * inv);
        p[2] = uint8_t(c[2] * a + p[2] * inv);
        p[3] = uint8_t(std::min(255.0f, float(p[3]) + float(c[3])));
    }
    void fillRect(int x, int y, int w, int h, const uint8_t c[4]) {
        for (int yy = y; yy < y + h; ++yy)
            for (int xx = x; xx < x + w; ++xx) putPixel(xx, yy, c);
    }
    void drawFrame(int x, int y, int w, int h, const uint8_t b[4], const uint8_t ac[4]) {
        fillRect(x, y, w, 1, b); fillRect(x, y + h - 1, w, 1, b);
        fillRect(x, y, 1, h, b); fillRect(x + w - 1, y, 1, h, b);
        fillRect(x, y, 6, 1, ac); fillRect(x, y, 1, 6, ac);
        fillRect(x + w - 6, y + h - 1, 6, 1, ac); fillRect(x + w - 1, y + h - 6, 1, 6, ac);
    }
    void drawText(int x, int y, float pxH, const std::string& text, const uint8_t col[4]) {
        if (!fontLoaded) return;
        float scale = stbtt_ScaleForPixelHeight(&font, pxH);
        float curX = float(x);
        for (char ch : text) {
            int x0, y0, x1, y1;
            stbtt_GetCodepointBitmapBox(&font, ch, scale, scale, &x0, &y0, &x1, &y1);
            int gw = x1 - x0, gh = y1 - y0;
            if (gw > 0 && gh > 0) {
                std::vector<uint8_t> bmp(size_t(gw) * gh);
                stbtt_MakeCodepointBitmap(&font, bmp.data(), gw, gh, gw, scale, scale, ch);
                for (int yy = 0; yy < gh; ++yy)
                    for (int xx = 0; xx < gw; ++xx) {
                        uint8_t a = uint8_t((uint32_t(bmp[yy * gw + xx]) * col[3]) / 255u);
                        if (a > 8) { uint8_t c[4] = {col[0], col[1], col[2], a}; putPixel(int(curX) + x0 + xx, y + y0 + yy, c); }
                    }
            }
            int adv, lsb;
            stbtt_GetCodepointHMetrics(&font, ch, &adv, &lsb);
            curX += float(adv) * scale;
        }
    }
};

} // namespace aether
