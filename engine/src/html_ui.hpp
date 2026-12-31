#pragma once
// RaySeed Lightweight HTML/CSS UI Engine (Zero-Dependency C++17)
// Parses a practical subset of HTML + CSS (<style>, inline style, #id, .class, tag, :hover),
// computes Flexbox / Absolute layout, interpolates {{var}} bindings, rasterizes antialiased
// rounded rects, borders, shadows, and TrueType text onto an RGBA8 framebuffer, and dispatches
// click events to EventBus.
#include "event_input.hpp"
#include "hud_overlay.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace aether {
namespace html_ui {

struct Color {
    uint8_t r = 0, g = 0, b = 0, a = 0;
    bool valid = false;
};

struct Length {
    float value = 0.0f;
    bool isPercent = false;
    bool isAuto = true;

    float resolve(float parentSize) const {
        if (isAuto) return 0.0f;
        return isPercent ? (value * 0.01f * parentSize) : value;
    }
};

struct Edges {
    float top = 0, right = 0, bottom = 0, left = 0;
};

struct Style {
    std::string display = "block";          // block, flex, none
    std::string flexDirection = "row";      // row, column
    std::string justifyContent = "flex-start"; // flex-start, center, flex-end, space-between
    std::string alignItems = "stretch";     // flex-start, center, flex-end, stretch
    std::string position = "relative";      // relative, absolute
    std::string textAlign = "left";         // left, center, right
    bool bold = false;

    Length width{}, height{};
    Length left{}, top{}, right{}, bottom{};
    Edges padding{}, margin{};
    float gap = 0.0f;
    float fontSize = 15.0f;
    float borderRadius = 0.0f;
    float borderWidth = 0.0f;
    float opacity = 1.0f;
    float flexGrow = 0.0f;

    Color background{};
    Color color{242, 242, 242, 255, true};
    Color borderColor{};
    bool hasShadow = false;
    float shadowOffsetY = 4.0f;
    float shadowSpread = 6.0f;
    Color shadowColor{0, 0, 0, 110, true};
};

struct CssRule {
    std::string selector; // e.g. ".card", "#hud", "button", ".btn:hover"
    bool isHover = false;
    std::string baseSelector;
    std::vector<std::pair<std::string, std::string>> decls;
};

struct DomNode {
    std::string tag;
    std::string id;
    std::vector<std::string> classes;
    std::string inlineStyle;
    std::string text;
    std::string dataEvent;
    std::string attrValue;
    std::string attrMax;
    std::vector<std::shared_ptr<DomNode>> children;

    // Computed layout rect (in screen pixels)
    float x = 0, y = 0, w = 0, h = 0;
    Style computed{};
    bool hovered = false;
};

// ---------------- String & CSS Value Helpers ----------------
inline std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

inline std::string toLower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

inline int hexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return 0;
}

inline Color parseColor(const std::string& raw) {
    std::string s = toLower(trim(raw));
    Color c{};
    if (s.empty() || s == "transparent" || s == "none") return c;
    if (s[0] == '#') {
        if (s.size() == 4) {
            c.r = uint8_t(hexVal(s[1]) * 17);
            c.g = uint8_t(hexVal(s[2]) * 17);
            c.b = uint8_t(hexVal(s[3]) * 17);
            c.a = 255; c.valid = true;
        } else if (s.size() == 7 || s.size() == 9) {
            c.r = uint8_t(hexVal(s[1]) * 16 + hexVal(s[2]));
            c.g = uint8_t(hexVal(s[3]) * 16 + hexVal(s[4]));
            c.b = uint8_t(hexVal(s[5]) * 16 + hexVal(s[6]));
            c.a = (s.size() == 9) ? uint8_t(hexVal(s[7]) * 16 + hexVal(s[8])) : 255;
            c.valid = true;
        }
        return c;
    }
    if (s.rfind("rgba(", 0) == 0 || s.rfind("rgb(", 0) == 0) {
        size_t lp = s.find('('), rp = s.rfind(')');
        if (lp != std::string::npos && rp != std::string::npos && rp > lp) {
            std::string inner = s.substr(lp + 1, rp - lp - 1);
            std::vector<float> nums;
            std::stringstream ss(inner);
            std::string tok;
            while (std::getline(ss, tok, ',')) {
                try { nums.push_back(std::stof(trim(tok))); } catch (...) {}
            }
            if (nums.size() >= 3) {
                c.r = uint8_t(std::clamp(nums[0], 0.0f, 255.0f));
                c.g = uint8_t(std::clamp(nums[1], 0.0f, 255.0f));
                c.b = uint8_t(std::clamp(nums[2], 0.0f, 255.0f));
                float a = (nums.size() >= 4) ? nums[3] : 1.0f;
                c.a = uint8_t(std::clamp((a <= 1.0f ? a * 255.0f : a), 0.0f, 255.0f));
                c.valid = true;
            }
        }
        return c;
    }
    if (s == "white") return {255, 255, 255, 255, true};
    if (s == "black") return {0, 0, 0, 255, true};
    if (s == "red")   return {230, 60, 60, 255, true};
    if (s == "green") return {60, 210, 110, 255, true};
    if (s == "blue")  return {70, 140, 240, 255, true};
    if (s == "gray" || s == "grey") return {140, 140, 140, 255, true};
    return c;
}

inline Length parseLength(const std::string& raw) {
    std::string s = toLower(trim(raw));
    Length l{};
    if (s.empty() || s == "auto") return l;
    l.isAuto = false;
    if (!s.empty() && s.back() == '%') {
        l.isPercent = true;
        s.pop_back();
    } else if (s.size() >= 2 && s.substr(s.size() - 2) == "px") {
        s = s.substr(0, s.size() - 2);
    }
    try { l.value = std::stof(s); } catch (...) { l.isAuto = true; }
    return l;
}

inline Edges parseEdges(const std::string& raw) {
    Edges e{};
    std::istringstream ss(raw);
    std::vector<float> vals;
    std::string tok;
    while (ss >> tok) {
        Length l = parseLength(tok);
        if (!l.isAuto) vals.push_back(l.value);
    }
    if (vals.size() == 1) e = {vals[0], vals[0], vals[0], vals[0]};
    else if (vals.size() == 2) e = {vals[0], vals[1], vals[0], vals[1]};
    else if (vals.size() == 3) e = {vals[0], vals[1], vals[2], vals[1]};
    else if (vals.size() >= 4) e = {vals[0], vals[1], vals[2], vals[3]};
    return e;
}

inline std::vector<std::pair<std::string, std::string>> parseDecls(const std::string& body) {
    std::vector<std::pair<std::string, std::string>> out;
    std::stringstream ss(body);
    std::string item;
    while (std::getline(ss, item, ';')) {
        size_t col = item.find(':');
        if (col == std::string::npos) continue;
        std::string k = toLower(trim(item.substr(0, col)));
        std::string v = trim(item.substr(col + 1));
        if (!k.empty() && !v.empty()) out.push_back({k, v});
    }
    return out;
}

inline void applyDecl(Style& st, const std::string& k, const std::string& v) {
    if (k == "display") st.display = toLower(v);
    else if (k == "flex-direction") st.flexDirection = toLower(v);
    else if (k == "justify-content") st.justifyContent = toLower(v);
    else if (k == "align-items") st.alignItems = toLower(v);
    else if (k == "position") st.position = toLower(v);
    else if (k == "text-align") st.textAlign = toLower(v);
    else if (k == "width") st.width = parseLength(v);
    else if (k == "height") st.height = parseLength(v);
    else if (k == "left") st.left = parseLength(v);
    else if (k == "top") st.top = parseLength(v);
    else if (k == "right") st.right = parseLength(v);
    else if (k == "bottom") st.bottom = parseLength(v);
    else if (k == "padding") st.padding = parseEdges(v);
    else if (k == "margin") st.margin = parseEdges(v);
    else if (k == "gap") st.gap = parseLength(v).value;
    else if (k == "font-size") st.fontSize = std::clamp(parseLength(v).value, 8.0f, 96.0f);
    else if (k == "font-weight") st.bold = (toLower(v) == "bold" || std::atoi(v.c_str()) >= 600);
    else if (k == "border-radius") st.borderRadius = std::max(0.0f, parseLength(v).value);
    else if (k == "opacity") { try { st.opacity = std::clamp(std::stof(v), 0.0f, 1.0f); } catch (...) {} }
    else if (k == "flex" || k == "flex-grow") { try { st.flexGrow = std::max(0.0f, std::stof(v)); } catch (...) {} }
    else if (k == "background" || k == "background-color") st.background = parseColor(v);
    else if (k == "color") st.color = parseColor(v);
    else if (k == "border") {
        std::istringstream bs(v);
        std::string t;
        while (bs >> t) {
            std::string tl = toLower(t);
            if (tl == "solid" || tl == "dashed") continue;
            if (tl == "none") { st.borderWidth = 0.0f; continue; }
            if (tl[0] == '#' || tl.rfind("rgb", 0) == 0 || tl == "white" || tl == "black" || tl == "gray") {
                st.borderColor = parseColor(t);
            } else {
                Length bl = parseLength(t);
                if (!bl.isAuto) st.borderWidth = std::max(0.0f, bl.value);
            }
        }
    } else if (k == "border-color") st.borderColor = parseColor(v);
    else if (k == "border-width") st.borderWidth = std::max(0.0f, parseLength(v).value);
    else if (k == "box-shadow") {
        st.hasShadow = (toLower(v) != "none");
    }
}

inline void parseCssBlock(const std::string& css, std::vector<CssRule>& rules) {
    size_t i = 0, n = css.size();
    while (i < n) {
        // Skip /* comments */
        if (i + 1 < n && css[i] == '/' && css[i + 1] == '*') {
            size_t end = css.find("*/", i + 2);
            i = (end == std::string::npos) ? n : end + 2;
            continue;
        }
        size_t lb = css.find('{', i);
        if (lb == std::string::npos) break;
        size_t rb = css.find('}', lb + 1);
        if (rb == std::string::npos) break;
        std::string selList = trim(css.substr(i, lb - i));
        std::string body = css.substr(lb + 1, rb - lb - 1);
        auto decls = parseDecls(body);
        std::stringstream sss(selList);
        std::string sel;
        while (std::getline(sss, sel, ',')) {
            sel = trim(sel);
            if (sel.empty()) continue;
            CssRule r;
            r.selector = sel;
            size_t hp = sel.find(":hover");
            if (hp != std::string::npos) {
                r.isHover = true;
                r.baseSelector = trim(sel.substr(0, hp));
            } else {
                r.baseSelector = sel;
            }
            r.decls = decls;
            rules.push_back(std::move(r));
        }
        i = rb + 1;
    }
}

inline bool selectorMatches(const DomNode& node, const std::string& sel) {
    if (sel.empty()) return false;
    if (sel == "*") return true;
    if (sel[0] == '#') return node.id == sel.substr(1);
    if (sel[0] == '.') {
        std::string cls = sel.substr(1);
        return std::find(node.classes.begin(), node.classes.end(), cls) != node.classes.end();
    }
    return toLower(node.tag) == toLower(sel);
}

// ---------------- Lightweight HTML Parser ----------------
class HtmlUiDocument {
public:
    std::shared_ptr<DomNode> root;
    std::vector<CssRule> rules;
    std::unordered_map<std::string, std::string> vars;
    std::string sourcePath;
    bool loaded = false;
    bool dirty = false;
    int64_t lastFileMtime = 0;
    mutable std::mutex mtx;

    bool isDirty() const {
        std::lock_guard<std::mutex> lk(mtx);
        return dirty;
    }

    void clear() {
        std::lock_guard<std::mutex> lk(mtx);
        root.reset();
        rules.clear();
        sourcePath.clear();
        loaded = false;
        dirty = true;
        lastFileMtime = 0;
    }

    void setVar(const std::string& key, const std::string& val) {
        std::lock_guard<std::mutex> lk(mtx);
        auto it = vars.find(key);
        if (it == vars.end() || it->second != val) {
            vars[key] = val;
            dirty = true;
        }
    }

    bool loadHtml(const std::string& html, const std::string& srcPath = "") {
        std::lock_guard<std::mutex> lk(mtx);
        rules.clear();
        sourcePath = srcPath;
        root = std::make_shared<DomNode>();
        root->tag = "root";
        root->inlineStyle = "width:100%;height:100%;position:relative;";

        std::vector<std::shared_ptr<DomNode>> stack;
        stack.push_back(root);

        size_t i = 0, n = html.size();
        while (i < n) {
            if (html[i] == '<') {
                // Comment <!-- ... -->
                if (html.compare(i, 4, "<!--") == 0) {
                    size_t end = html.find("-->", i + 4);
                    i = (end == std::string::npos) ? n : end + 3;
                    continue;
                }
                size_t gt = html.find('>', i + 1);
                if (gt == std::string::npos) break;
                std::string inside = trim(html.substr(i + 1, gt - i - 1));
                i = gt + 1;
                if (inside.empty() || inside[0] == '!') continue;

                // Closing tag
                if (inside[0] == '/') {
                    std::string closeTag = toLower(trim(inside.substr(1)));
                    for (int si = int(stack.size()) - 1; si >= 1; --si) {
                        if (stack[si]->tag == closeTag) {
                            stack.resize(size_t(si));
                            break;
                        }
                    }
                    continue;
                }

                bool selfClose = (!inside.empty() && inside.back() == '/');
                if (selfClose) inside.pop_back();

                // Parse tag name & attributes
                size_t sp = 0;
                while (sp < inside.size() && !std::isspace(static_cast<unsigned char>(inside[sp]))) ++sp;
                std::string tag = toLower(inside.substr(0, sp));
                std::string attrStr = (sp < inside.size()) ? inside.substr(sp) : "";

                if (tag == "style") {
                    size_t endStyle = toLower(html.substr(i)).find("</style>");
                    if (endStyle != std::string::npos) {
                        parseCssBlock(html.substr(i, endStyle), rules);
                        i += endStyle + 8;
                    }
                    continue;
                }

                auto node = std::make_shared<DomNode>();
                node->tag = tag;
                parseAttributes(attrStr, *node);
                stack.back()->children.push_back(node);
                if (!selfClose && tag != "br" && tag != "hr" && tag != "img" && tag != "input") {
                    stack.push_back(node);
                }
            } else {
                size_t nextLt = html.find('<', i);
                std::string txt = trim(html.substr(i, (nextLt == std::string::npos) ? (n - i) : (nextLt - i)));
                i = (nextLt == std::string::npos) ? n : nextLt;
                if (!txt.empty() && !stack.empty()) {
                    if (!stack.back()->text.empty()) stack.back()->text += " ";
                    stack.back()->text += txt;
                }
            }
        }
        loaded = !root->children.empty();
        dirty = true;
        return loaded;
    }

    bool loadFile(const std::string& path) {
        std::ifstream f(path);
        if (!f.is_open()) return false;
        std::stringstream ss; ss << f.rdbuf();
        bool ok = loadHtml(ss.str(), path);
        if (ok) {
            std::error_code ec;
            auto ft = std::filesystem::last_write_time(path, ec);
            if (!ec) {
                std::lock_guard<std::mutex> lk(mtx);
                lastFileMtime = int64_t(ft.time_since_epoch().count());
            }
        }
        return ok;
    }

    // Hot-reload HTML file if modified on disk
    bool pollHotReload() {
        std::string sp;
        int64_t prevMt = 0;
        {
            std::lock_guard<std::mutex> lk(mtx);
            if (!loaded || sourcePath.empty()) return false;
            sp = sourcePath;
            prevMt = lastFileMtime;
        }
        std::error_code ec;
        auto ft = std::filesystem::last_write_time(sp, ec);
        if (ec) return false;
        int64_t curMt = int64_t(ft.time_since_epoch().count());
        if (curMt != prevMt) {
            return loadFile(sp);
        }
        return false;
    }

    // Fast non-mutating hit test (used before mouse capture in WM_LBUTTONDOWN)
    bool hitTest(float mx, float my) const {
        std::lock_guard<std::mutex> lk(mtx);
        if (!loaded || !root) return false;
        std::shared_ptr<DomNode> topHit;
        visitHitLocked(root, mx, my, topHit);
        return (topHit && topHit != root);
    }

    // Resolve {{var}} templates inside text
    std::string resolveTextLocked(const std::string& raw) const {
        std::string out = raw;
        size_t pos = 0;
        while ((pos = out.find("{{", pos)) != std::string::npos) {
            size_t end = out.find("}}", pos + 2);
            if (end == std::string::npos) break;
            std::string key = trim(out.substr(pos + 2, end - pos - 2));
            auto it = vars.find(key);
            std::string rep = (it != vars.end()) ? it->second : "";
            out.replace(pos, end + 2 - pos, rep);
            pos += rep.size();
        }
        return out;
    }

    // Update hover state and optionally fire click event on EventBus
    bool handlePointer(float mx, float my, bool clicked, EventBus* bus = nullptr) {
        std::lock_guard<std::mutex> lk(mtx);
        if (!loaded || !root) return false;
        bool hitAny = false;
        std::shared_ptr<DomNode> topHit;
        visitHitLocked(root, mx, my, topHit);
        bool wasHovered = (topHit && topHit != root) ? topHit->hovered : false;
        clearHoverLocked(root);
        if (topHit && topHit != root) {
            topHit->hovered = true;
            hitAny = true;
            if (!wasHovered) dirty = true;
            if (clicked && bus && (!topHit->dataEvent.empty() || !topHit->id.empty() || topHit->tag == "button")) {
                dirty = true;
                Json payload = Json::object();
                payload["id"] = Json(topHit->id);
                payload["tag"] = Json(topHit->tag);
                payload["event"] = Json(topHit->dataEvent.empty() ? topHit->id : topHit->dataEvent);
                std::string pStr = payload.dump();
                bus->emit("ui.click", pStr);
                if (!topHit->dataEvent.empty() && topHit->dataEvent != "ui.click") {
                    bus->emit(topHit->dataEvent, pStr);
                }
            }
        }
        return hitAny;
    }

    // Layout + render directly onto Ps1Hud's RGBA8 buffer
    void renderToHud(Ps1Hud& hud) {
        std::lock_guard<std::mutex> lk(mtx);
        if (!loaded || !root || hud.rgba.empty()) return;
        float W = float(hud.width);
        float H = float(hud.height);
        computeStylesLocked(root, Style{});
        layoutNodeLocked(root, 0.0f, 0.0f, W, H, hud);
        drawNodeLocked(root, hud, 1.0f);
        dirty = false;
        hud.dirty = true;
    }

    Json toDebugJson() const {
        std::lock_guard<std::mutex> lk(mtx);
        Json j = Json::object();
        j["loaded"] = Json(loaded);
        j["sourcePath"] = Json(sourcePath);
        j["ruleCount"] = Json(int(rules.size()));
        j["varCount"] = Json(int(vars.size()));
        return j;
    }

private:
    static void parseAttributes(const std::string& attrStr, DomNode& node) {
        size_t i = 0, n = attrStr.size();
        while (i < n) {
            while (i < n && std::isspace(static_cast<unsigned char>(attrStr[i]))) ++i;
            size_t ks = i;
            while (i < n && attrStr[i] != '=' && !std::isspace(static_cast<unsigned char>(attrStr[i]))) ++i;
            std::string key = toLower(attrStr.substr(ks, i - ks));
            while (i < n && std::isspace(static_cast<unsigned char>(attrStr[i]))) ++i;
            if (i >= n || attrStr[i] != '=') continue;
            ++i;
            while (i < n && std::isspace(static_cast<unsigned char>(attrStr[i]))) ++i;
            std::string val;
            if (i < n && (attrStr[i] == '"' || attrStr[i] == '\'')) {
                char q = attrStr[i++];
                size_t vs = i;
                while (i < n && attrStr[i] != q) ++i;
                val = attrStr.substr(vs, i - vs);
                if (i < n) ++i;
            } else {
                size_t vs = i;
                while (i < n && !std::isspace(static_cast<unsigned char>(attrStr[i]))) ++i;
                val = attrStr.substr(vs, i - vs);
            }
            if (key == "id") node.id = val;
            else if (key == "class") {
                std::istringstream cs(val);
                std::string c;
                while (cs >> c) node.classes.push_back(c);
            } else if (key == "style") node.inlineStyle = val;
            else if (key == "data-event" || key == "onclick") node.dataEvent = val;
            else if (key == "value") node.attrValue = val;
            else if (key == "max") node.attrMax = val;
        }
    }

    void computeStylesLocked(const std::shared_ptr<DomNode>& node, const Style& parentSt) {
        Style st{};
        // Inherit typography
        st.color = parentSt.color;
        st.fontSize = parentSt.fontSize;
        st.bold = parentSt.bold;
        st.textAlign = parentSt.textAlign;
        // Tag defaults
        if (node->tag == "h1") { st.fontSize = 28.0f; st.bold = true; }
        else if (node->tag == "h2") { st.fontSize = 22.0f; st.bold = true; }
        else if (node->tag == "h3") { st.fontSize = 18.0f; st.bold = true; }
        else if (node->tag == "button") {
            st.padding = {8, 14, 8, 14};
            st.borderRadius = 6.0f;
            st.background = {45, 45, 48, 225, true};
            st.borderWidth = 1.0f;
            st.borderColor = {120, 120, 125, 220, true};
            st.textAlign = "center";
        }
        // Apply stylesheet rules
        for (const auto& r : rules) {
            if (r.isHover && !node->hovered) continue;
            if (selectorMatches(*node, r.baseSelector)) {
                for (const auto& kv : r.decls) applyDecl(st, kv.first, kv.second);
            }
        }
        // Apply inline style
        for (const auto& kv : parseDecls(node->inlineStyle)) {
            applyDecl(st, kv.first, kv.second);
        }
        node->computed = st;
        for (auto& ch : node->children) computeStylesLocked(ch, st);
    }

    float measureTextWidth(const Ps1Hud& hud, const std::string& text, float fontSize, bool bold) const {
        if (text.empty()) return 0.0f;
        const stbtt_fontinfo* fi = (bold && hud.fontMedLoaded) ? &hud.fontMed : (hud.fontRegLoaded ? &hud.fontReg : nullptr);
        if (!fi) return float(text.size()) * fontSize * 0.6f;
        float sc = stbtt_ScaleForPixelHeight(fi, fontSize);
        float w = 0.0f;
        for (unsigned char c : text) {
            int adv = 0, lsb = 0;
            stbtt_GetCodepointHMetrics(fi, int(c), &adv, &lsb);
            w += float(adv) * sc;
        }
        return w;
    }

    void layoutNodeLocked(const std::shared_ptr<DomNode>& node, float ox, float oy, float availW, float availH, const Ps1Hud& hud) {
        const auto& st = node->computed;
        if (st.display == "none") { node->w = 0; node->h = 0; return; }

        float w = st.width.isAuto ? (availW - st.margin.left - st.margin.right) : st.width.resolve(availW);
        float h = st.height.isAuto ? 0.0f : st.height.resolve(availH);

        // Intrinsic size for leaf text nodes with auto width/height
        std::string txt = resolveTextLocked(node->text);
        float txtW = measureTextWidth(hud, txt, st.fontSize, st.bold);
        float txtH = txt.empty() ? 0.0f : (st.fontSize * 1.25f);
        if (st.width.isAuto && node->children.empty() && !txt.empty() && node->tag != "div" && node->tag != "root") {
            w = txtW + st.padding.left + st.padding.right;
        }
        node->x = ox + st.margin.left;
        node->y = oy + st.margin.top;
        node->w = std::max(0.0f, w);

        float innerX = node->x + st.padding.left;
        float innerY = node->y + st.padding.top;
        float innerW = std::max(0.0f, node->w - st.padding.left - st.padding.right);
        float innerH = std::max(0.0f, (h > 0.0f ? h : availH) - st.padding.top - st.padding.bottom);

        bool isFlex = (st.display == "flex");
        bool isRow = (isFlex && st.flexDirection == "row");

        // Layout flow children first
        std::vector<std::shared_ptr<DomNode>> flowKids;
        for (auto& ch : node->children) {
            if (ch->computed.display == "none") continue;
            if (ch->computed.position == "absolute") continue;
            flowKids.push_back(ch);
        }

        float curX = innerX;
        float curY = innerY + (txtH > 0.0f ? (txtH + (flowKids.empty() ? 0.0f : st.gap)) : 0.0f);
        float maxRowH = 0.0f;
        float totalMain = 0.0f;

        if (isRow) {
            // Measure row children
            float fixedW = 0.0f, totalGrow = 0.0f;
            int autoCount = 0;
            for (auto& ch : flowKids) {
                if (ch->computed.flexGrow > 0.0f) totalGrow += ch->computed.flexGrow;
                else if (!ch->computed.width.isAuto) fixedW += ch->computed.width.resolve(innerW) + ch->computed.margin.left + ch->computed.margin.right;
                else autoCount++;
            }
            float gaps = flowKids.size() > 1 ? st.gap * float(flowKids.size() - 1) : 0.0f;
            float remW = std::max(0.0f, innerW - fixedW - gaps);
            for (auto& ch : flowKids) {
                float cw = innerW;
                if (ch->computed.flexGrow > 0.0f && totalGrow > 0.0f) cw = remW * (ch->computed.flexGrow / totalGrow);
                else if (!ch->computed.width.isAuto) cw = ch->computed.width.resolve(innerW) + ch->computed.margin.left + ch->computed.margin.right;
                else if (autoCount > 0) cw = remW / float(autoCount);
                layoutNodeLocked(ch, curX, curY, cw, innerH, hud);
                float span = ch->w + ch->computed.margin.left + ch->computed.margin.right;
                curX += span + st.gap;
                totalMain += span;
                maxRowH = std::max(maxRowH, ch->h + ch->computed.margin.top + ch->computed.margin.bottom);
            }
            if (flowKids.size() > 1) totalMain += gaps;
            // Apply justify-content along X
            float freeSpace = std::max(0.0f, innerW - totalMain);
            if (freeSpace > 0.5f && !flowKids.empty()) {
                if (st.justifyContent == "center") {
                    for (auto& ch : flowKids) offsetSubtree(ch, freeSpace * 0.5f, 0.0f);
                } else if (st.justifyContent == "flex-end") {
                    for (auto& ch : flowKids) offsetSubtree(ch, freeSpace, 0.0f);
                } else if (st.justifyContent == "space-between" && flowKids.size() > 1) {
                    float step = freeSpace / float(flowKids.size() - 1);
                    for (size_t ci = 1; ci < flowKids.size(); ++ci) offsetSubtree(flowKids[ci], step * float(ci), 0.0f);
                }
            }
            curY += maxRowH;
        } else {
            for (size_t ci = 0; ci < flowKids.size(); ++ci) {
                auto& ch = flowKids[ci];
                layoutNodeLocked(ch, innerX, curY, innerW, innerH, hud);
                curY += ch->h + ch->computed.margin.top + ch->computed.margin.bottom;
                if (ci + 1 < flowKids.size()) curY += st.gap;
            }
        }

        float contentH = (curY - node->y) + st.padding.bottom;
        node->h = (h > 0.0f) ? h : std::max(contentH, txtH + st.padding.top + st.padding.bottom);

        // Layout absolute-positioned children relative to this node's box
        for (auto& ch : node->children) {
            if (ch->computed.display == "none" || ch->computed.position != "absolute") continue;
            const auto& cs = ch->computed;
            float cw = cs.width.isAuto ? innerW : cs.width.resolve(node->w);
            float chH = cs.height.isAuto ? node->h : cs.height.resolve(node->h);
            layoutNodeLocked(ch, node->x, node->y, cw, chH, hud);
            float ax = node->x;
            float ay = node->y;
            if (!cs.left.isAuto) ax = node->x + cs.left.resolve(node->w);
            else if (!cs.right.isAuto) ax = (node->x + node->w) - cs.right.resolve(node->w) - ch->w;
            if (!cs.top.isAuto) ay = node->y + cs.top.resolve(node->h);
            else if (!cs.bottom.isAuto) ay = (node->y + node->h) - cs.bottom.resolve(node->h) - ch->h;
            offsetSubtree(ch, ax - ch->x, ay - ch->y);
        }
    }

    static void offsetSubtree(const std::shared_ptr<DomNode>& node, float dx, float dy) {
        if (std::fabs(dx) < 1e-4f && std::fabs(dy) < 1e-4f) return;
        node->x += dx;
        node->y += dy;
        for (auto& ch : node->children) offsetSubtree(ch, dx, dy);
    }

    static void clearHoverLocked(const std::shared_ptr<DomNode>& node) {
        node->hovered = false;
        for (auto& ch : node->children) clearHoverLocked(ch);
    }

    static void visitHitLocked(const std::shared_ptr<DomNode>& node, float mx, float my, std::shared_ptr<DomNode>& out) {
        if (node->computed.display == "none") return;
        if (mx >= node->x && mx <= node->x + node->w && my >= node->y && my <= node->y + node->h) {
            out = node;
            for (auto& ch : node->children) visitHitLocked(ch, mx, my, out);
        }
    }

    static void blendPixel(Ps1Hud& hud, int px, int py, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        if (a == 0 || px < 0 || py < 0 || px >= int(hud.width) || py >= int(hud.height)) return;
        size_t idx = (size_t(py) * hud.width + size_t(px)) * 4;
        float sa = float(a) / 255.0f;
        float da = float(hud.rgba[idx + 3]) / 255.0f;
        float outA = sa + da * (1.0f - sa);
        if (outA < 1e-5f) return;
        hud.rgba[idx + 0] = uint8_t(std::clamp((r * sa + hud.rgba[idx + 0] * da * (1.0f - sa)) / outA, 0.0f, 255.0f));
        hud.rgba[idx + 1] = uint8_t(std::clamp((g * sa + hud.rgba[idx + 1] * da * (1.0f - sa)) / outA, 0.0f, 255.0f));
        hud.rgba[idx + 2] = uint8_t(std::clamp((b * sa + hud.rgba[idx + 2] * da * (1.0f - sa)) / outA, 0.0f, 255.0f));
        hud.rgba[idx + 3] = uint8_t(std::clamp(outA * 255.0f, 0.0f, 255.0f));
    }

    static float roundedBoxSdf(float px, float py, float cx, float cy, float hx, float hy, float r) {
        float qx = std::fabs(px - cx) - (hx - r);
        float qy = std::fabs(py - cy) - (hy - r);
        float ox = std::max(qx, 0.0f), oy = std::max(qy, 0.0f);
        return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0f) - r;
    }

    static void drawRoundedRect(Ps1Hud& hud, float x, float y, float w, float h, float rad,
                                Color fill, float borderW, Color borderCol, float opacity) {
        if (w <= 0.5f || h <= 0.5f) return;
        float r = std::min(rad, std::min(w, h) * 0.5f);
        float cx = x + w * 0.5f, cy = y + h * 0.5f;
        float hx = w * 0.5f, hy = h * 0.5f;
        int x0 = std::max(0, int(std::floor(x - 1.0f)));
        int y0 = std::max(0, int(std::floor(y - 1.0f)));
        int x1 = std::min(int(hud.width) - 1, int(std::ceil(x + w + 1.0f)));
        int y1 = std::min(int(hud.height) - 1, int(std::ceil(y + h + 1.0f)));

        for (int py = y0; py <= y1; ++py) {
            for (int px = x0; px <= x1; ++px) {
                float d = roundedBoxSdf(float(px) + 0.5f, float(py) + 0.5f, cx, cy, hx, hy, r);
                float cov = std::clamp(0.5f - d, 0.0f, 1.0f);
                if (cov <= 0.0f) continue;
                if (borderW > 0.0f && borderCol.valid && d > -borderW) {
                    float a = float(borderCol.a) * cov * opacity;
                    blendPixel(hud, px, py, borderCol.r, borderCol.g, borderCol.b, uint8_t(a));
                } else if (fill.valid) {
                    float a = float(fill.a) * cov * opacity;
                    blendPixel(hud, px, py, fill.r, fill.g, fill.b, uint8_t(a));
                }
            }
        }
    }

    static void drawText(Ps1Hud& hud, const std::string& text, float x, float y, float fontSize,
                         bool bold, Color col, float opacity) {
        if (text.empty() || !col.valid) return;
        const stbtt_fontinfo* fi = (bold && hud.fontMedLoaded) ? &hud.fontMed : (hud.fontRegLoaded ? &hud.fontReg : nullptr);
        if (!fi) return;
        float sc = stbtt_ScaleForPixelHeight(fi, fontSize);
        int ascent = 0, descent = 0, lineGap = 0;
        stbtt_GetFontVMetrics(fi, &ascent, &descent, &lineGap);
        float baseline = y + float(ascent) * sc;
        float penX = x;
        for (unsigned char c : text) {
            int gw = 0, gh = 0, xoff = 0, yoff = 0;
            unsigned char* bmp = stbtt_GetCodepointBitmap(fi, 0, sc, int(c), &gw, &gh, &xoff, &yoff);
            if (bmp) {
                int bx = int(std::round(penX)) + xoff;
                int by = int(std::round(baseline)) + yoff;
                for (int ry = 0; ry < gh; ++ry) {
                    for (int rx = 0; rx < gw; ++rx) {
                        uint8_t v = bmp[ry * gw + rx];
                        if (v > 0) {
                            uint8_t a = uint8_t((float(v) * float(col.a) / 255.0f) * opacity);
                            blendPixel(hud, bx + rx, by + ry, col.r, col.g, col.b, a);
                        }
                    }
                }
                stbtt_FreeBitmap(bmp, nullptr);
            }
            int adv = 0, lsb = 0;
            stbtt_GetCodepointHMetrics(fi, int(c), &adv, &lsb);
            penX += float(adv) * sc;
        }
    }

    void drawNodeLocked(const std::shared_ptr<DomNode>& node, Ps1Hud& hud, float parentOpacity) {
        const auto& st = node->computed;
        if (st.display == "none") return;
        float op = parentOpacity * st.opacity;
        if (op <= 0.001f) return;

        if (st.hasShadow && st.background.valid) {
            drawRoundedRect(hud, node->x, node->y + st.shadowOffsetY, node->w, node->h,
                            st.borderRadius, st.shadowColor, 0.0f, {}, op);
        }
        if (st.background.valid || (st.borderWidth > 0.0f && st.borderColor.valid)) {
            drawRoundedRect(hud, node->x, node->y, node->w, node->h,
                            st.borderRadius, st.background, st.borderWidth, st.borderColor, op);
        }
        if (node->tag == "progress") {
            float val = std::strtof(resolveTextLocked(node->attrValue).c_str(), nullptr);
            float maxV = node->attrMax.empty() ? 100.0f : std::strtof(resolveTextLocked(node->attrMax).c_str(), nullptr);
            float frac = (maxV > 1e-4f) ? std::clamp(val / maxV, 0.0f, 1.0f) : 0.0f;
            Color track = st.background.valid ? st.background : Color{32, 32, 36, 220, true};
            Color fill  = st.color.valid ? st.color : Color{230, 230, 235, 255, true};
            if (!st.background.valid) drawRoundedRect(hud, node->x, node->y, node->w, node->h, st.borderRadius, track, 0.0f, {}, op);
            if (frac > 0.001f) {
                drawRoundedRect(hud, node->x, node->y, node->w * frac, node->h, st.borderRadius, fill, 0.0f, {}, op);
            }
        }
        std::string txt = resolveTextLocked(node->text);
        if (!txt.empty()) {
            float tx = node->x + st.padding.left;
            float innerW = std::max(0.0f, node->w - st.padding.left - st.padding.right);
            if (st.textAlign == "center") {
                float tw = measureTextWidth(hud, txt, st.fontSize, st.bold);
                tx = node->x + st.padding.left + std::max(0.0f, (innerW - tw) * 0.5f);
            } else if (st.textAlign == "right") {
                float tw = measureTextWidth(hud, txt, st.fontSize, st.bold);
                tx = node->x + st.padding.left + std::max(0.0f, innerW - tw);
            }
            drawText(hud, txt, tx, node->y + st.padding.top, st.fontSize, st.bold, st.color, op);
        }
        for (auto& ch : node->children) drawNodeLocked(ch, hud, op);
    }
};

} // namespace html_ui
} // namespace aether
