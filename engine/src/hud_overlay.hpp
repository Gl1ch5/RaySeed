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
    std::string aaStatus = "Off";
    std::string fgStatus = "Off";
    std::string latencyStatus = "Off";
    bool hudVisible = true;
    bool mouseCaptured = false;
    bool menuOpen = false;
    int menuIndex = 0;
    // Touch virtual controls (Android / mobile)
    bool touchControls = false;
    bool joyActive = false;
    float joyBaseX = 160.0f;
    float joyBaseY = 540.0f;
    float joyKnobX = 160.0f;
    float joyKnobY = 540.0f;
    float joyRadius = 84.0f;
    bool btnUpActive = false;
    bool btnDownActive = false;
    float btnUpX = 1180.0f;
    float btnUpY = 440.0f;
    float btnDownX = 1180.0f;
    float btnDownY = 540.0f;
    float btnRadius = 36.0f;
    // Top settings button & touch settings menu
    bool showTelemetry = true;
    bool settingsOpen = false;
    float btnSetX = 1136.0f;
    float btnSetY = 16.0f;
    float btnSetW = 120.0f;
    float btnSetH = 40.0f;
    float panelX = 916.0f;
    float panelY = 66.0f;
    float panelW = 340.0f;
    float panelRowH = 42.0f;
    float panelRowGap = 6.0f;
    int settingsCount = 0;
    int settingsFlashRow = -1;
    std::string settingsLabels[12];
    std::string settingsValues[12];
};

// Obsidian Mono v2.3 Text HUD (S = 0%, high-contrast translucent dark backing + crisp glyph shadow).
// Renders JetBrains Mono typography over the viewport with legibility on both bright HDR skies/clouds
// and white prototype floors.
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

        // Obsidian Mono v2.3 monochrome tokens (S = 0%, crisp legibility on bright clouds & white floors)
        const uint8_t text1[4] = {246, 246, 246, 255}; // #F6F6F6 primary
        const uint8_t text2[4] = {236, 236, 236, 248}; // #ECECEC secondary
        const uint8_t text3[4] = {218, 218, 218, 238}; // #DADADA tertiary

        // Top-left: compact telemetry with subtle dark translucent scrim
        if (st.showTelemetry) {
            const int x = 24;
            std::ostringstream fpsS;
            fpsS << std::fixed << std::setprecision(0) << st.fps << " fps";
            std::ostringstream msS;
            msS << std::fixed << std::setprecision(1) << st.frameMs << " ms";

            std::ostringstream meta;
            meta << st.ptSpp << " spp   " << st.ptBounces << " bounces   "
                 << st.rtBackendStatus << "   " << st.reconstructStatus;
            if (!st.aaStatus.empty() && st.aaStatus != "Off") meta << " + " << st.aaStatus;
            if (!st.fgStatus.empty() && st.fgStatus != "Off") meta << "   " << st.fgStatus;
            if (!st.latencyStatus.empty() && st.latencyStatus != "Off") meta << "   " << st.latencyStatus;

            std::ostringstream res;
            res << st.renderW << "x" << st.renderH << " -> " << st.displayW << "x" << st.displayH;

            float w1 = measureText(fontMed, fontMedLoaded, 22.0f, fpsS.str(), 0.0f) + 16.0f +
                       measureText(fontReg, fontRegLoaded, 14.0f, msS.str(), 0.0f);
            float w2 = measureText(fontReg, fontRegLoaded, 12.5f, meta.str(), 0.15f);
            float w3 = measureText(fontReg, fontRegLoaded, 12.0f, res.str(), 0.15f);
            int panelW = int(std::ceil(std::max({w1, w2, w3}))) + 20;
            drawScrimRect(x - 10, 14, panelW, 76, 6);

            float nextX = drawText(fontMed, fontMedLoaded, x, 40, 22.0f, fpsS.str(), text1, 0.0f);
            drawText(fontReg, fontRegLoaded, int(nextX) + 16, 40, 14.0f, msS.str(), text2, 0.0f);
            drawText(fontReg, fontRegLoaded, x, 62, 12.5f, meta.str(), text2, 0.15f);
            drawText(fontReg, fontRegLoaded, x, 80, 12.0f, res.str(), text3, 0.15f);
        }

        if (st.touchControls) {
            // Virtual WASD Joystick (bottom-left) — Obsidian Mono translucent ring + knob
            drawCircleFilled(st.joyBaseX, st.joyBaseY, st.joyRadius, 12, 12, 12, st.joyActive ? 118 : 76);
            drawCircleRing(st.joyBaseX, st.joyBaseY, st.joyRadius, 2.2f, 242, 242, 242, st.joyActive ? 195 : 120);
            // Subtle directional ticks inside joystick ring
            float tickR = st.joyRadius * 0.72f;
            drawCircleFilled(st.joyBaseX, st.joyBaseY - tickR, 2.5f, 236, 236, 236, 120);
            drawCircleFilled(st.joyBaseX, st.joyBaseY + tickR, 2.5f, 236, 236, 236, 120);
            drawCircleFilled(st.joyBaseX - tickR, st.joyBaseY, 2.5f, 236, 236, 236, 120);
            drawCircleFilled(st.joyBaseX + tickR, st.joyBaseY, 2.5f, 236, 236, 236, 120);
            // Knob
            float knobR = st.joyRadius * 0.36f;
            drawCircleFilled(st.joyKnobX, st.joyKnobY, knobR, 240, 240, 240, st.joyActive ? 215 : 140);
            drawCircleRing(st.joyKnobX, st.joyKnobY, knobR, 1.5f, 255, 255, 255, 230);

            // Vertical flight buttons (UP / DN) on right edge
            drawCircleFilled(st.btnUpX, st.btnUpY, st.btnRadius, st.btnUpActive ? 235 : 14, st.btnUpActive ? 235 : 14, st.btnUpActive ? 235 : 14, st.btnUpActive ? 185 : 95);
            drawCircleRing(st.btnUpX, st.btnUpY, st.btnRadius, 2.0f, 242, 242, 242, 175);
            drawText(fontMed, fontMedLoaded, int(st.btnUpX - 11), int(st.btnUpY + 5), 14.0f, "UP", st.btnUpActive ? (const uint8_t[4]){16,16,16,255} : text1, 0.0f);

            drawCircleFilled(st.btnDownX, st.btnDownY, st.btnRadius, st.btnDownActive ? 235 : 14, st.btnDownActive ? 235 : 14, st.btnDownActive ? 235 : 14, st.btnDownActive ? 185 : 95);
            drawCircleRing(st.btnDownX, st.btnDownY, st.btnRadius, 2.0f, 242, 242, 242, 175);
            drawText(fontMed, fontMedLoaded, int(st.btnDownX - 11), int(st.btnDownY + 5), 14.0f, "DN", st.btnDownActive ? (const uint8_t[4]){16,16,16,255} : text1, 0.0f);

            // Top-right Settings button
            {
                int bx = int(st.btnSetX), by = int(st.btnSetY), bw = int(st.btnSetW), bh = int(st.btnSetH);
                if (st.settingsOpen) {
                    drawRoundedBox(bx, by, bw, bh, 8, 238, 238, 238, 230, 255, 255, 255, 255);
                    std::string lbl = "CLOSE";
                    float lw = measureText(fontMed, fontMedLoaded, 14.0f, lbl, 0.4f);
                    const uint8_t darkTxt[4] = {16, 16, 16, 255};
                    drawText(fontMed, fontMedLoaded, bx + int((bw - lw) * 0.5f), by + int(bh * 0.5f) + 5, 14.0f, lbl, darkTxt, 0.4f);
                } else {
                    drawRoundedBox(bx, by, bw, bh, 8, 12, 12, 12, 165, 242, 242, 242, 185);
                    std::string lbl = "SETTINGS";
                    float lw = measureText(fontMed, fontMedLoaded, 14.0f, lbl, 0.4f);
                    drawText(fontMed, fontMedLoaded, bx + int((bw - lw) * 0.5f), by + int(bh * 0.5f) + 5, 14.0f, lbl, text1, 0.4f);
                }
            }

            // Touch Settings Panel
            if (st.settingsOpen && st.settingsCount > 0) {
                int pad = 12;
                int px = int(st.panelX), py = int(st.panelY), pw = int(st.panelW);
                int rowH = int(st.panelRowH), gap = int(st.panelRowGap);
                int ph = pad * 2 + st.settingsCount * rowH + std::max(0, st.settingsCount - 1) * gap;
                drawRoundedBox(px, py, pw, ph, 10, 10, 10, 10, 214, 240, 240, 240, 140);

                for (int i = 0; i < st.settingsCount && i < 8; ++i) {
                    int rx = px + pad;
                    int ry = py + pad + i * (rowH + gap);
                    int rw = pw - pad * 2;
                    bool flash = (i == st.settingsFlashRow);
                    if (flash) {
                        drawRoundedBox(rx, ry, rw, rowH, 7, 232, 232, 232, 215, 255, 255, 255, 240);
                    } else {
                        drawRoundedBox(rx, ry, rw, rowH, 7, 28, 28, 28, 185, 230, 230, 230, 85);
                    }
                    const uint8_t darkTxt[4] = {16, 16, 16, 255};
                    const uint8_t* cLbl = flash ? darkTxt : text2;
                    const uint8_t* cVal = flash ? darkTxt : text1;
                    int textY = ry + int(rowH * 0.5f) + 5;
                    drawText(fontReg, fontRegLoaded, rx + 14, textY, 13.5f, st.settingsLabels[i], cLbl, 0.25f);
                    float vw = measureText(fontMed, fontMedLoaded, 13.5f, st.settingsValues[i], 0.25f);
                    drawText(fontMed, fontMedLoaded, rx + rw - int(vw) - 14, textY, 13.5f, st.settingsValues[i], cVal, 0.25f);
                }
            }
        } else {
            // Bottom-left: single-line noclip state & minimal keys with dark translucent scrim
            const int x = 24;
            const int y = int(height) - 24;
            std::ostringstream line;
            line << "noclip  " << std::fixed << std::setprecision(1) << st.moveSpeed << " m/s";
            if (!st.mouseCaptured) {
                line << "     click to look   wasd   space / ctrl   wheel speed   f11 controls   h hud";
            }
            std::string lineStr = line.str();
            int panelW = int(std::ceil(measureText(fontReg, fontRegLoaded, 12.5f, lineStr, 0.15f))) + 20;
            drawScrimRect(x - 10, y - 16, panelW, 24, 5);
            drawText(fontReg, fontRegLoaded, x, y, 12.5f, lineStr, text2, 0.15f);
        }

        // Minimal center dot only when mouse is captured (zero crosshair lines)
        if (st.mouseCaptured) {
            int cx = int(width) / 2;
            int cy = int(height) / 2;
            const uint8_t sh[4] = {0, 0, 0, 140};
            putPixel(cx - 1, cy, sh); putPixel(cx + 1, cy, sh);
            putPixel(cx, cy - 1, sh); putPixel(cx, cy + 1, sh);
            const uint8_t dot[4] = {242, 242, 242, 236};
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

    void drawCircleFilled(float cx, float cy, float r, uint8_t cr, uint8_t cg, uint8_t cb, uint8_t ca) {
        int x0 = std::max(0, int(std::floor(cx - r - 1.5f)));
        int y0 = std::max(0, int(std::floor(cy - r - 1.5f)));
        int x1 = std::min(int(width) - 1, int(std::ceil(cx + r + 1.5f)));
        int y1 = std::min(int(height) - 1, int(std::ceil(cy + r + 1.5f)));
        for (int y = y0; y <= y1; ++y) {
            float dy = (float(y) + 0.5f) - cy;
            for (int x = x0; x <= x1; ++x) {
                float dx = (float(x) + 0.5f) - cx;
                float d = std::sqrt(dx * dx + dy * dy);
                if (d <= r + 1.0f) {
                    float cov = std::clamp(r + 0.5f - d, 0.0f, 1.0f);
                    blendPixel(x, y, cr, cg, cb, uint8_t(float(ca) * cov));
                }
            }
        }
    }

    void drawCircleRing(float cx, float cy, float r, float thickness, uint8_t cr, uint8_t cg, uint8_t cb, uint8_t ca) {
        float halfT = thickness * 0.5f;
        int x0 = std::max(0, int(std::floor(cx - r - halfT - 1.5f)));
        int y0 = std::max(0, int(std::floor(cy - r - halfT - 1.5f)));
        int x1 = std::min(int(width) - 1, int(std::ceil(cx + r + halfT + 1.5f)));
        int y1 = std::min(int(height) - 1, int(std::ceil(cy + r + halfT + 1.5f)));
        for (int y = y0; y <= y1; ++y) {
            float dy = (float(y) + 0.5f) - cy;
            for (int x = x0; x <= x1; ++x) {
                float dx = (float(x) + 0.5f) - cx;
                float d = std::abs(std::sqrt(dx * dx + dy * dy) - r);
                if (d <= halfT + 1.0f) {
                    float cov = std::clamp(halfT + 0.5f - d, 0.0f, 1.0f);
                    blendPixel(x, y, cr, cg, cb, uint8_t(float(ca) * cov));
                }
            }
        }
    }

    void drawScrimRect(int rx, int ry, int rw, int rh, int radius) {
        if (rw <= 0 || rh <= 0) return;
        int x0 = std::max(0, rx);
        int y0 = std::max(0, ry);
        int x1 = std::min(int(width), rx + rw);
        int y1 = std::min(int(height), ry + rh);
        float r = float(std::max(0, radius));
        for (int y = y0; y < y1; ++y) {
            for (int x = x0; x < x1; ++x) {
                float dx = 0.0f;
                if (x < rx + radius) dx = float(rx + radius - x);
                else if (x >= rx + rw - radius) dx = float(x - (rx + rw - radius - 1));
                float dy = 0.0f;
                if (y < ry + radius) dy = float(ry + radius - y);
                else if (y >= ry + rh - radius) dy = float(y - (ry + rh - radius - 1));
                float dist = std::sqrt(dx * dx + dy * dy);
                if (dist > r + 0.75f) continue;
                float edgeCov = (r > 0.0f) ? std::clamp(r + 0.75f - dist, 0.0f, 1.0f) : 1.0f;
                // Obsidian Mono v2.3: subtle neutral dark scrim (#0A0A0A @ ~52% alpha)
                blendPixel(x, y, 10, 10, 10, uint8_t(134.0f * edgeCov));
            }
        }
    }

    void drawRoundedBox(int rx, int ry, int rw, int rh, int radius,
                        uint8_t fr, uint8_t fg, uint8_t fb, uint8_t fa,
                        uint8_t br, uint8_t bg, uint8_t bb, uint8_t ba) {
        if (rw <= 0 || rh <= 0) return;
        int x0 = std::max(0, rx);
        int y0 = std::max(0, ry);
        int x1 = std::min(int(width), rx + rw);
        int y1 = std::min(int(height), ry + rh);
        float r = float(std::max(0, radius));
        for (int y = y0; y < y1; ++y) {
            for (int x = x0; x < x1; ++x) {
                float dx = 0.0f;
                if (x < rx + radius) dx = float(rx + radius - x);
                else if (x >= rx + rw - radius) dx = float(x - (rx + rw - radius - 1));
                float dy = 0.0f;
                if (y < ry + radius) dy = float(ry + radius - y);
                else if (y >= ry + rh - radius) dy = float(y - (ry + rh - radius - 1));
                float dist = std::sqrt(dx * dx + dy * dy);
                if (dist > r + 0.75f) continue;
                float edgeCov = (r > 0.0f) ? std::clamp(r + 0.75f - dist, 0.0f, 1.0f) : 1.0f;
                bool isBorder = (x == rx || x == rx + rw - 1 || y == ry || y == ry + rh - 1 || (r > 0.0f && dist >= r - 1.15f));
                if (isBorder) {
                    blendPixel(x, y, br, bg, bb, uint8_t(float(ba) * edgeCov));
                } else {
                    blendPixel(x, y, fr, fg, fb, uint8_t(float(fa) * edgeCov));
                }
            }
        }
    }

    float measureText(const stbtt_fontinfo& fi, bool loaded, float pxH,
                      const std::string& text, float tracking) const {
        if (!loaded) return float(text.size()) * pxH * 0.6f;
        float scale = stbtt_ScaleForPixelHeight(&fi, pxH);
        float w = 0.0f;
        for (unsigned char ch : text) {
            int adv = 0, lsb = 0;
            stbtt_GetCodepointHMetrics(&fi, ch, &adv, &lsb);
            w += float(adv) * scale + tracking;
        }
        return w;
    }

    // Renders text with a denser glyph drop shadow for high legibility over bright HDR clouds and floors
    float drawText(const stbtt_fontinfo& fi, bool loaded, int x, int y, float pxH,
                   const std::string& text, const uint8_t col[4], float tracking) {
        if (!loaded) return float(x);
        float scale = stbtt_ScaleForPixelHeight(&fi, pxH);
        float curX = float(x);

        // Pass 1: crisp multi-tap dark shadow under glyphs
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
                                blendPixel(px,     py + 1, 0, 0, 0, uint8_t(cov * 0.68f));
                                blendPixel(px + 1, py + 1, 0, 0, 0, uint8_t(cov * 0.42f));
                                blendPixel(px,     py + 2, 0, 0, 0, uint8_t(cov * 0.24f));
                            }
                        }
                    }
                }
                int adv = 0, lsb = 0;
                stbtt_GetCodepointHMetrics(&fi, ch, &adv, &lsb);
                sx += float(adv) * scale + tracking;
            }
        }

        // Pass 2: crisp solid foreground glyph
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
