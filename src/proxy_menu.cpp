// Proxy Menu: a story-mode mod menu for GTA VI on PC (Vodka).
// GPL-3.0-or-later. Based on CocoGameOver Menu 2.4.3 (C) 2026 CocoGameOver, GPL-3.0-or-later.
//
// Story mode and offline only. The ScriptHook VI core under this plugin stops every plugin as soon as it detects
// an online session, and this menu has no online feature of any kind.
//
// What each option does in the game (natives, retries, owner ticks) comes from the ScriptHook VI trainer engine
// (samples/trainer/trainer.hpp, GPL-3.0). This file is the menu: its own renderer and page system, the vehicle
// spawner with a live 3D preview beside the menu, Horn Boost, money (proxy_wallet.cpp, a port of Kerosene's
// wallet, MIT), an array list of active modules, themes, hotkeys, German and English.
//
// Settings file: <Vodka>\mods\shvi\proxy.ini (written on the first start, changed from the menu).
#include "proxy_wallet.h"
#include "trainer.hpp"

#include <shvi/platform.h>
#include <shvi/vi_ui.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#if defined(SHVI_PLATFORM_WIN64)
#include <windows.h>
#endif

namespace {

using shvi::ui::Align;
using shvi::ui::Color;
using trainer::Ref;
using trainer::Vec3;
namespace Font = shvi::ui::font;

constexpr const char* kVersion = "1.4";
constexpr std::uint32_t kJason = 0x072B3FF4u, kLucia = 0xD058819Fu;

std::uint32_t NowMs() {
    using namespace std::chrono;
    return static_cast<std::uint32_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}
void Log(const std::string& m) { shvi::api()->log(("proxy: " + m).c_str()); }
bool Has(const char* native) { return shvi::native_exists(native); }
bool SameRef(const Ref& a, const Ref& b) { return a.lo == b.lo && a.hi == b.hi; }

// ====================================================================== settings
struct KeyName {
    const char* name;
    std::uint32_t vk;
};
// F5-F10 are left out on purpose: Vodka uses them.
constexpr KeyName kMenuKeys[] = {
    {"F4", 0x73}, {"F1", 0x70}, {"F2", 0x71}, {"F3", 0x72}, {"F11", 0x7A}, {"F12", 0x7B}, {"Insert", 0x2D}, {"Home", 0x24},
    {"End", 0x23}, {"PageUp", 0x21}, {"PageDown", 0x22}, {"Delete", 0x2E}, {"Multiply", 0x6A}, {"Divide", 0x6F},
};
constexpr KeyName kHotKeys[] = {
    {"-", 0},          {"F1", 0x70},      {"F2", 0x71},     {"F3", 0x72},      {"F11", 0x7A},     {"F12", 0x7B},
    {"Insert", 0x2D},  {"Home", 0x24},    {"End", 0x23},    {"PageUp", 0x21},  {"PageDown", 0x22}, {"Delete", 0x2E},
    {"Num*", 0x6A},    {"Num/", 0x6F},    {"Num-", 0x6D},   {"Num+", 0x6B},    {"Num1", 0x61},     {"Num7", 0x67},
};
enum HotAction { HkGod, HkRepair, HkNoclip, HkHorn, HkHeal, HkWanted, HkWaypoint, HkLastCar, HkSlowmo, HkFlip, HkCount };
const char* kHotIni[HkCount] = {"hk_god", "hk_repair", "hk_noclip", "hk_hornboost", "hk_heal", "hk_wanted", "hk_waypoint", "hk_lastcar", "hk_slowmo", "hk_flip"};

constexpr int kPlaces = 8;
struct Config {
    int lang = 0;  // 0 Deutsch, 1 English
    int menuKey = 0;  // index in kMenuKeys
    int theme = 0, side = 0, scale = 100;
    bool arrayList = true, arrayHideOpen = true, watermark = true;
    int arraySide = 0;
    bool preview = true, previewSpin = true, previewWindow = true, enterSpawned = true, replaceOld = false, spawnGod = false;
    bool hornBoost = false, autoFlip = false, noTracker = true, freeShop = false;
    int hornMode = 0, hornAccel = 30, hornMaxKmh = 320;
    int hot[HkCount] = {};
    bool experimental = false;
    std::vector<std::string> favs, recent;
    bool placeSet[kPlaces] = {};
    float place[kPlaces][4] = {};
};
Config g_cfg;
std::string g_dataDir;

const char* L(const char* de, const char* en) { return g_cfg.lang == 1 ? en : de; }
std::uint32_t MenuVk() { return kMenuKeys[std::clamp(g_cfg.menuKey, 0, static_cast<int>(std::size(kMenuKeys)) - 1)].vk; }
const char* MenuKeyName() { return kMenuKeys[std::clamp(g_cfg.menuKey, 0, static_cast<int>(std::size(kMenuKeys)) - 1)].name; }

std::string Trim(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
    std::size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    return s.substr(i);
}
bool SameText(const std::string& a, const std::string& bs) {
    const char* b = bs.c_str();
    if (a.size() != std::strlen(b)) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
    return true;
}
int ToInt(const std::string& v, int def) {
    char* end = nullptr;
    long n = std::strtol(v.c_str(), &end, 10);
    return end && end != v.c_str() ? static_cast<int>(n) : def;
}
bool ToBool(const std::string& v) { return v == "1" || SameText(v, "true") || SameText(v, "on") || SameText(v, "an"); }

void LoadConfig() {
    std::FILE* f = std::fopen((g_dataDir + "proxy.ini").c_str(), "rb");
    if (!f) return;
    char line[512];
    while (std::fgets(line, sizeof(line), f)) {
        std::string s = Trim(line);
        if (s.empty() || s[0] == '#' || s[0] == ';') continue;
        auto eq = s.find('=');
        if (eq == std::string::npos) continue;
        std::string k = Trim(s.substr(0, eq)), v = Trim(s.substr(eq + 1));
        if (SameText(k, "language")) g_cfg.lang = SameText(v, "en") ? 1 : 0;
        else if (SameText(k, "key")) {
            for (int i = 0; i < static_cast<int>(std::size(kMenuKeys)); ++i)
                if (SameText(v, kMenuKeys[i].name)) g_cfg.menuKey = i;
        } else if (SameText(k, "theme")) g_cfg.theme = std::clamp(ToInt(v, 0), 0, 4);
        else if (SameText(k, "side")) g_cfg.side = SameText(v, "left") ? 1 : 0;
        else if (SameText(k, "scale")) g_cfg.scale = std::clamp(ToInt(v, 100), 70, 140);
        else if (SameText(k, "arraylist")) g_cfg.arrayList = ToBool(v);
        else if (SameText(k, "arrayside")) g_cfg.arraySide = SameText(v, "left") ? 1 : 0;
        else if (SameText(k, "arrayhide")) g_cfg.arrayHideOpen = ToBool(v);
        else if (SameText(k, "watermark")) g_cfg.watermark = ToBool(v);
        else if (SameText(k, "preview")) g_cfg.preview = ToBool(v);
        else if (SameText(k, "previewspin")) g_cfg.previewSpin = ToBool(v);
        else if (SameText(k, "previewwindow")) g_cfg.previewWindow = ToBool(v);
        else if (SameText(k, "enter")) g_cfg.enterSpawned = ToBool(v);
        else if (SameText(k, "replace")) g_cfg.replaceOld = ToBool(v);
        else if (SameText(k, "spawngod")) g_cfg.spawnGod = ToBool(v);
        else if (SameText(k, "hornboost")) g_cfg.hornBoost = ToBool(v);
        else if (SameText(k, "autoflip")) g_cfg.autoFlip = ToBool(v);
        else if (SameText(k, "notracker")) g_cfg.noTracker = ToBool(v);
        else if (SameText(k, "freeshop")) g_cfg.freeShop = ToBool(v);
        else if (SameText(k, "hornmode")) g_cfg.hornMode = std::clamp(ToInt(v, 0), 0, 2);
        else if (SameText(k, "hornaccel")) g_cfg.hornAccel = std::clamp(ToInt(v, 30), 5, 150);
        else if (SameText(k, "hornmax")) g_cfg.hornMaxKmh = std::clamp(ToInt(v, 320), 60, 900);
        else if (SameText(k, "experimental")) g_cfg.experimental = ToBool(v);
        else if (SameText(k, "fav")) { if (!v.empty() && g_cfg.favs.size() < 60) g_cfg.favs.push_back(v); }
        else if (SameText(k, "recent")) { if (!v.empty() && g_cfg.recent.size() < 12) g_cfg.recent.push_back(v); }
        else if (k.size() == 6 && k.compare(0, 5, "place") == 0 && k[5] >= '1' && k[5] <= '8') {
            const int i = k[5] - '1';
            float p[4] = {};
            if (std::sscanf(v.c_str(), "%f,%f,%f,%f", &p[0], &p[1], &p[2], &p[3]) >= 3) {
                std::memcpy(g_cfg.place[i], p, sizeof(p));
                g_cfg.placeSet[i] = true;
            }
        } else {
            for (int h = 0; h < HkCount; ++h)
                if (SameText(k, kHotIni[h]))
                    for (int i = 0; i < static_cast<int>(std::size(kHotKeys)); ++i)
                        if (SameText(v, kHotKeys[i].name)) g_cfg.hot[h] = i;
        }
    }
    std::fclose(f);
}
void SaveConfig() {
    std::FILE* f = std::fopen((g_dataDir + "proxy.ini").c_str(), "wb");
    if (!f) return;
    std::fprintf(f, "# Proxy Menu %s - settings (changed from the menu: Einstellungen / Settings)\r\n", kVersion);
    std::fprintf(f, "# key: F1-F4, F11, F12, Insert, Home, End, PageUp, PageDown, Delete, Multiply, Divide (F5-F10 belong to Vodka)\r\n");
    std::fprintf(f, "language=%s\r\nkey=%s\r\ntheme=%d\r\nside=%s\r\nscale=%d\r\n", g_cfg.lang == 1 ? "en" : "de", MenuKeyName(), g_cfg.theme,
                 g_cfg.side == 1 ? "left" : "right", g_cfg.scale);
    std::fprintf(f, "arraylist=%d\r\narrayside=%s\r\narrayhide=%d\r\nwatermark=%d\r\n", g_cfg.arrayList ? 1 : 0, g_cfg.arraySide == 1 ? "left" : "right",
                 g_cfg.arrayHideOpen ? 1 : 0, g_cfg.watermark ? 1 : 0);
    std::fprintf(f, "preview=%d\r\npreviewspin=%d\r\nenter=%d\r\nreplace=%d\r\nspawngod=%d\r\n", g_cfg.preview ? 1 : 0, g_cfg.previewSpin ? 1 : 0,
                 g_cfg.enterSpawned ? 1 : 0, g_cfg.replaceOld ? 1 : 0, g_cfg.spawnGod ? 1 : 0);
    std::fprintf(f, "hornboost=%d\r\nhornmode=%d\r\nhornaccel=%d\r\nhornmax=%d\r\n", g_cfg.hornBoost ? 1 : 0, g_cfg.hornMode, g_cfg.hornAccel, g_cfg.hornMaxKmh);
    std::fprintf(f, "autoflip=%d\r\nnotracker=%d\r\npreviewwindow=%d\r\nfreeshop=%d\r\n", g_cfg.autoFlip ? 1 : 0, g_cfg.noTracker ? 1 : 0, g_cfg.previewWindow ? 1 : 0,
                 g_cfg.freeShop ? 1 : 0);
    std::fprintf(f, "experimental=%d\r\n", g_cfg.experimental ? 1 : 0);
    for (int h = 0; h < HkCount; ++h) std::fprintf(f, "%s=%s\r\n", kHotIni[h], kHotKeys[std::clamp(g_cfg.hot[h], 0, static_cast<int>(std::size(kHotKeys)) - 1)].name);
    for (const auto& s : g_cfg.favs) std::fprintf(f, "fav=%s\r\n", s.c_str());
    for (const auto& s : g_cfg.recent) std::fprintf(f, "recent=%s\r\n", s.c_str());
    for (int i = 0; i < kPlaces; ++i)
        if (g_cfg.placeSet[i])
            std::fprintf(f, "place%d=%.2f,%.2f,%.2f,%.3f\r\n", i + 1, g_cfg.place[i][0], g_cfg.place[i][1], g_cfg.place[i][2], g_cfg.place[i][3]);
    std::fclose(f);
}

// ====================================================================== text helpers
std::string Group(std::int64_t v) {
    const bool neg = v < 0;
    std::string d = std::to_string(neg ? -v : v), out;
    const char sep = g_cfg.lang == 1 ? ',' : '.';
    for (std::size_t i = 0; i < d.size(); ++i) {
        if (i && (d.size() - i) % 3 == 0) out += sep;
        out += d[i];
    }
    return neg ? "-" + out : out;
}
std::string Money(std::int64_t v) { return "$" + Group(v); }
// ASCII and the German umlauts to upper case.
std::string Upper(const std::string& s) {
    std::string o;
    for (std::size_t i = 0; i < s.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == 0xC3 && i + 1 < s.size()) {
            unsigned char n = static_cast<unsigned char>(s[i + 1]);
            if (n == 0xA4 || n == 0xB6 || n == 0xBC) n = static_cast<unsigned char>(n - 0x20);  // ä ö ü
            o += static_cast<char>(c);
            o += static_cast<char>(n);
            ++i;
            continue;
        }
        o += static_cast<char>(std::toupper(c));
    }
    return o;
}
// Letter spacing: a space between the characters (a space is about 0.2 em), three between words.
std::string Spaced(const std::string& s) {
    std::string o;
    for (std::size_t i = 0; i < s.size();) {
        std::size_t len = 1;
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c >= 0xF0) len = 4;
        else if (c >= 0xE0) len = 3;
        else if (c >= 0xC0) len = 2;
        if (!o.empty()) o += s[i] == ' ' ? "  " : " ";
        if (s[i] != ' ') o += s.substr(i, len);
        i += len;
    }
    return o;
}

// ====================================================================== colours and themes
Color Rgba(int r, int g, int b, int a = 255) { return Color{static_cast<std::uint8_t>(r), static_cast<std::uint8_t>(g), static_cast<std::uint8_t>(b), static_cast<std::uint8_t>(a)}; }
Color WithA(Color c, int a) { c.a = static_cast<std::uint8_t>(std::clamp(a, 0, 255)); return c; }
Color Mix(Color x, Color y, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    auto m = [t](std::uint8_t a, std::uint8_t b) { return static_cast<std::uint8_t>(a + (b - a) * t + 0.5f); };
    return Color{m(x.r, y.r), m(x.g, y.g), m(x.b, y.b), m(x.a, y.a)};
}
struct Theme {
    const char* de;
    const char* en;
    Color a, b, c;
};
const Theme kThemes[] = {
    {"Proxy Cyan", "Proxy Cyan", Rgba(0, 229, 255), Rgba(139, 92, 246), Rgba(236, 72, 153)},
    {"Toxic Grün", "Toxic Green", Rgba(57, 255, 20), Rgba(0, 229, 160), Rgba(163, 230, 53)},
    {"Blutrot", "Blood Red", Rgba(255, 23, 68), Rgba(255, 82, 82), Rgba(255, 145, 0)},
    {"Gold", "Gold", Rgba(251, 191, 36), Rgba(245, 158, 11), Rgba(253, 230, 138)},
    {"Vice Pink", "Vice Pink", Rgba(236, 72, 153), Rgba(244, 114, 182), Rgba(139, 92, 246)},
};
const Theme& Th() { return kThemes[std::clamp(g_cfg.theme, 0, static_cast<int>(std::size(kThemes)) - 1)]; }
Color Grad3(float t) {
    const Theme& th = Th();
    return t < 0.5f ? Mix(th.a, th.b, t * 2.0f) : Mix(th.b, th.c, (t - 0.5f) * 2.0f);
}
const Color kText = Rgba(230, 233, 242), kDim = Rgba(124, 130, 152), kDimmer = Rgba(84, 90, 112), kPanel = Rgba(8, 9, 16, 240),
            kPanel2 = Rgba(4, 5, 10, 242), kExp = Rgba(250, 170, 20, 235);

// ====================================================================== drawing
struct Gfx {
    shvi::vi::EngineBackend be;
    shvi::ui::Style st;  // for TextWidth: textHeight and aspect
    float s = 1.0f;      // menu size
    float X(float px) const { return px * s / 1920.0f; }
    float Y(float px) const { return px * s / 1080.0f; }
    float LH(float scale) const { return scale * s * st.textHeight; }
    float TW(const std::string& t, float scale, int font) const { return shvi::ui::TextWidth(t, scale * s, font, st); }
    std::string Fit(const std::string& t, float maxW, float scale, int font) const { return shvi::ui::FitText(t, maxW, scale * s, font, st); }
    void Rect(float x, float y, float w, float h, Color c) {
        if (c.a == 0 || w <= 0.0f || h <= 0.0f) return;
        shvi::ui::DrawCmd d;
        d.kind = shvi::ui::DrawCmd::Rect;
        d.x = x, d.y = y, d.w = w, d.h = h, d.color = c;
        be.Draw(d);
    }
    void Text(const std::string& t, float x, float y, float scale, int font, Color c, Align a = Align::Left) {
        if (t.empty() || c.a == 0) return;
        shvi::ui::DrawCmd d;
        d.kind = shvi::ui::DrawCmd::Text;
        d.text = t, d.x = x, d.y = y, d.scale = scale * s, d.font = font, d.color = c, d.align = a;
        be.Draw(d);
    }
    // Text centred vertically in a band of height h.
    void TextIn(const std::string& t, float x, float y, float h, float scale, int font, Color c, Align a = Align::Left) {
        Text(t, x, y + (h - LH(scale)) * 0.5f, scale, font, c, a);
    }
    void HGrad(float x, float y, float w, float h, Color c1, Color c2, int n) {
        for (int i = 0; i < n; ++i) {
            const float x0 = x + w * i / n, x1 = x + w * (i + 1) / n;
            Rect(x0, y, x1 - x0, h, Mix(c1, c2, (i + 0.5f) / n));
        }
    }
    void Stripe(float x, float y, float w, float h, int n, int alpha = 255) {
        for (int i = 0; i < n; ++i) {
            const float x0 = x + w * i / n, x1 = x + w * (i + 1) / n;
            Rect(x0, y, x1 - x0, h, WithA(Grad3((i + 0.5f) / n), alpha));
        }
    }
    void Outline(float x, float y, float w, float h, Color c) {
        const float tx = X(1), ty = Y(1);
        Rect(x, y, w, ty, c);
        Rect(x, y + h - ty, w, ty, c);
        Rect(x, y + ty, tx, h - 2 * ty, c);
        Rect(x + w - tx, y + ty, tx, h - 2 * ty, c);
    }
    // A keycap with a caption after it; returns the x after the caption.
    float Key(const std::string& key, const std::string& caption, float x, float y, float h) {
        const float ks = 0.185f, cs = 0.2f;
        const float kw = TW(key, ks, Font::Bold) + X(12), kh = Y(20), ky = y + (h - kh) * 0.5f;
        Rect(x, ky, kw, kh, Rgba(255, 255, 255, 16));
        Outline(x, ky, kw, kh, Rgba(255, 255, 255, 48));
        TextIn(key, x + kw * 0.5f, ky, kh, ks, Font::Bold, kText, Align::Center);
        TextIn(caption, x + kw + X(6), y, h, cs, Font::Regular, kDim);
        return x + kw + X(6) + TW(caption, cs, Font::Regular) + X(14);
    }
    // A piece of the game's picture (source sx/sy/sw/sh) scaled into x/y/w/h: the live camera window. Needs the
    // Proxy Menu core (UI_DRAW_MIRROR); false without it.
    static bool CanMirror() { return Has("UI_DRAW_MIRROR"); }
    void Mirror(float x, float y, float w, float h, float sx, float sy, float sw, float sh) {
        if (CanMirror() && w > 0.0f && h > 0.0f && sw > 0.0f && sh > 0.0f) shvi::vi::DrawMirror(x, y, w, h, sx, sy, sw, sh);
    }
};

std::vector<std::string> Wrap(const Gfx& g, const std::string& text, float maxW, float scale, int font, int maxLines) {
    std::vector<std::string> lines;
    std::string cur, word;
    auto flush = [&] {
        if (word.empty()) return;
        std::string next = cur.empty() ? word : cur + " " + word;
        if (!cur.empty() && g.TW(next, scale, font) > maxW) {
            lines.push_back(cur);
            cur = word;
        } else cur = next;
        word.clear();
    };
    for (char ch : text) {
        if (ch == ' ') flush();
        else word += ch;
    }
    flush();
    if (!cur.empty()) lines.push_back(cur);
    if (static_cast<int>(lines.size()) > maxLines) {
        lines.resize(static_cast<std::size_t>(maxLines));
        lines.back() = g.Fit(lines.back() + " ...", maxW, scale, font);
    }
    return lines;
}

// ====================================================================== toasts
struct ToastMsg {
    std::string text;
    std::uint32_t at;
};
std::deque<ToastMsg> g_toasts;
void Toast(const std::string& text) {
    if (text.empty()) return;
    if (!g_toasts.empty() && g_toasts.back().text == text) { g_toasts.back().at = NowMs(); return; }
    g_toasts.push_back({text, NowMs()});
    while (g_toasts.size() > 4) g_toasts.pop_front();
}
void DrawToasts(Gfx& g) {
    const std::uint32_t now = NowMs();
    while (!g_toasts.empty() && now - g_toasts.front().at > 4200) g_toasts.pop_front();
    float y = g.Y(28);
    for (const ToastMsg& t : g_toasts) {
        const float age = static_cast<float>(now - t.at);
        const float in = std::min(1.0f, age / 180.0f), out = std::clamp((4200.0f - age) / 300.0f, 0.0f, 1.0f);
        const float a = std::min(in, out);
        const float w = g.X(390), h = g.Y(56), x = g.X(28) - (1.0f - in) * g.X(40);
        const int al = static_cast<int>(255 * a);
        g.Rect(x, y, w, h, WithA(kPanel2, static_cast<int>(242 * a)));
        g.Rect(x, y, g.X(3), h, WithA(Th().a, al));
        g.Text(Spaced("PROXY"), x + g.X(16), y + g.Y(8), 0.17f, Font::Bold, WithA(Th().a, al));
        g.Text("●", x + w - g.X(14), y + g.Y(8), 0.16f, Font::Regular, WithA(Th().c, al), Align::Right);
        g.Text(g.Fit(t.text, w - g.X(30), 0.255f, Font::Regular), x + g.X(16), y + g.Y(26), 0.255f, Font::Regular, WithA(kText, al));
        const float left = std::clamp(1.0f - age / 4200.0f, 0.0f, 1.0f);
        g.Rect(x + g.X(3), y + h - g.Y(2), (w - g.X(3)) * left, g.Y(2), WithA(Th().a, static_cast<int>(180 * a)));
        y += h + g.Y(8);
    }
}

// ====================================================================== input
struct KeyEvt {
    std::uint32_t vk;
    bool down, repeat;
};
std::mutex g_keyMu;
std::deque<KeyEvt> g_keys;
std::atomic<bool> g_down[256];

void OnKey(std::uint32_t vk, int isDown, void*) {
    bool repeat = false;
    if (vk < 256) {
        const bool was = g_down[vk].exchange(isDown != 0);
        repeat = isDown && was;
    }
    std::lock_guard<std::mutex> lock(g_keyMu);
    if (g_keys.size() < 128) g_keys.push_back({vk, isDown != 0, repeat});
}
bool PopKey(KeyEvt& e) {
    std::lock_guard<std::mutex> lock(g_keyMu);
    if (g_keys.empty()) return false;
    e = g_keys.front();
    g_keys.pop_front();
    return true;
}
bool KeyDown(std::uint32_t vk) { return vk < 256 && g_down[vk].load(); }

// ====================================================================== menu framework
enum class Act { None, Toggle, Up, Down, Left, Right, Select, Back };
enum class RK { Button, Sub, Toggle, Int, Float, Choice, Section, Number, Info };

struct Row {
    RK kind = RK::Button;
    std::string label, hint, tag;
    Color tagColor = Rgba(255, 255, 255, 40);
    bool dim = false;
    int sub = -1;
    bool* on = nullptr;
    int* iv = nullptr;
    int imin = 0, imax = 0, istep = 1;
    float* fv = nullptr;
    float fmin = 0, fmax = 0, fstep = 0.1f;
    int dec = 1;
    std::vector<std::string> opts;
    std::int64_t* num = nullptr;
    std::int64_t nmax = 0;
    std::string unit;
    std::function<void()> act, right;
    std::function<std::string()> val;
    std::uint64_t model = 0;  // a vehicle row: the preview shows this model
    std::string modelName, modelClass;
    Row& Hint(std::string h) { hint = std::move(h); return *this; }
    Row& Tag(std::string t, Color c) { tag = std::move(t); tagColor = c; return *this; }
    Row& Dim(bool d = true) { dim = d; return *this; }
    Row& Unit(std::string u) { unit = std::move(u); return *this; }
    Row& Value(std::function<std::string()> v) { val = std::move(v); return *this; }
};

struct Page {
    std::string title;
    int index = 0;
    std::vector<Row> rows;
    int cur = -1, top = 0;
    Row& Add(Row r) { rows.push_back(std::move(r)); return rows.back(); }
    Row& Button(std::string l, std::function<void()> a) {
        Row r;
        r.kind = RK::Button, r.label = std::move(l), r.act = std::move(a);
        return Add(std::move(r));
    }
    Row& Sub(std::string l, const Page& p) {
        Row r;
        r.kind = RK::Sub, r.label = std::move(l), r.sub = p.index;
        return Add(std::move(r));
    }
    Row& Toggle(std::string l, bool* on, std::function<void()> a = {}) {
        Row r;
        r.kind = RK::Toggle, r.label = std::move(l), r.on = on, r.act = std::move(a);
        return Add(std::move(r));
    }
    Row& Int(std::string l, int* v, int mn, int mx, int step, std::function<void()> a = {}) {
        Row r;
        r.kind = RK::Int, r.label = std::move(l), r.iv = v, r.imin = mn, r.imax = mx, r.istep = std::max(1, step), r.act = std::move(a);
        return Add(std::move(r));
    }
    Row& Float(std::string l, float* v, float mn, float mx, float step, int dec, std::function<void()> a = {}) {
        Row r;
        r.kind = RK::Float, r.label = std::move(l), r.fv = v, r.fmin = mn, r.fmax = mx, r.fstep = step, r.dec = dec, r.act = std::move(a);
        return Add(std::move(r));
    }
    Row& Choice(std::string l, int* v, std::vector<std::string> o, std::function<void()> a = {}) {
        Row r;
        r.kind = RK::Choice, r.label = std::move(l), r.iv = v, r.opts = std::move(o), r.act = std::move(a);
        return Add(std::move(r));
    }
    void Section(std::string l) {
        Row r;
        r.kind = RK::Section, r.label = std::move(l);
        Add(std::move(r));
    }
    Row& Number(std::string l, std::int64_t* v, std::int64_t mx) {
        Row r;
        r.kind = RK::Number, r.label = std::move(l), r.num = v, r.nmax = mx;
        return Add(std::move(r));
    }
    Row& Info(std::string l, std::function<std::string()> v) {
        Row r;
        r.kind = RK::Info, r.label = std::move(l), r.val = std::move(v);
        return Add(std::move(r));
    }
};

class Menu {
public:
    std::vector<std::unique_ptr<Page>> pages;
    std::vector<int> stack{0};
    bool open = false;
    // number entry
    bool editing = false, fresh = false;
    std::string buf;
    int pos = 0;
    std::uint32_t moved = 0;  // last cursor change (animations)

    Page& AddPage(std::string title) {
        auto p = std::make_unique<Page>();
        p->title = std::move(title);
        p->index = static_cast<int>(pages.size());
        pages.push_back(std::move(p));
        return *pages.back();
    }
    Page& Root() { return *pages[0]; }
    Page& Cur() { return *pages[static_cast<std::size_t>(stack.back())]; }
    Row* Sel() {
        Page& p = Cur();
        Fix(p);
        if (p.cur < 0 || p.cur >= static_cast<int>(p.rows.size())) return nullptr;
        return &p.rows[static_cast<std::size_t>(p.cur)];
    }
    static bool Selectable(const Row& r) { return r.kind != RK::Section; }
    void Fix(Page& p) {
        const int n = static_cast<int>(p.rows.size());
        if (!n) { p.cur = -1; return; }
        if (p.cur >= 0 && p.cur < n && Selectable(p.rows[static_cast<std::size_t>(p.cur)])) return;
        p.cur = -1;
        for (int i = 0; i < n; ++i)
            if (Selectable(p.rows[static_cast<std::size_t>(i)])) { p.cur = i; break; }
    }
    void Move(int d) {
        Page& p = Cur();
        const int n = static_cast<int>(p.rows.size());
        if (!n) return;
        int i = p.cur < 0 ? 0 : p.cur;
        for (int k = 0; k < n; ++k) {
            i = (i + d + n) % n;
            if (Selectable(p.rows[static_cast<std::size_t>(i)])) { p.cur = i; break; }
        }
        moved = NowMs();
    }
    int MaxDigits(const Row& r) const { return std::max(1, static_cast<int>(std::to_string(std::max<std::int64_t>(1, r.nmax)).size())); }
    void StartEdit(Row& r) {
        editing = true;
        fresh = true;
        buf = *r.num > 0 ? std::to_string(*r.num) : std::string();
        pos = std::max(0, static_cast<int>(buf.size()) - 1);
    }
    void Commit() {
        Row* r = Sel();
        editing = false;
        if (!r || r->kind != RK::Number) return;
        std::int64_t v = 0;
        for (char c : buf) v = v * 10 + (c - '0');
        *r->num = std::clamp<std::int64_t>(v, 0, r->nmax);
        if (r->act) r->act();
    }
    void Digit(int d) {
        Row* r = Sel();
        if (!r || r->kind != RK::Number) return;
        if (!editing) StartEdit(*r);
        if (fresh) { buf.clear(); fresh = false; }
        if (buf == "0") buf.clear();
        if (static_cast<int>(buf.size()) < MaxDigits(*r)) buf += static_cast<char>('0' + d);
        pos = static_cast<int>(buf.size()) - 1;
    }
    void Erase() {
        fresh = false;
        if (!buf.empty()) buf.pop_back();
        pos = std::clamp(pos, 0, std::max(0, static_cast<int>(buf.size()) - 1));
    }
    void Handle(Act a) {
        if (a == Act::None) return;
        if (a == Act::Toggle) {
            open = !open;
            editing = false;
            moved = NowMs();
            return;
        }
        if (!open) return;
        Row* r = Sel();
        if (editing && r && r->kind == RK::Number) {
            const int n = static_cast<int>(buf.size());
            fresh = false;
            switch (a) {
                case Act::Up:
                case Act::Down: {
                    if (buf.empty()) { buf = "0"; pos = 0; }
                    char& c = buf[static_cast<std::size_t>(std::clamp(pos, 0, static_cast<int>(buf.size()) - 1))];
                    c = static_cast<char>('0' + ((c - '0') + (a == Act::Up ? 1 : 9)) % 10);
                    break;
                }
                case Act::Left: pos = std::max(0, pos - 1); break;
                case Act::Right:
                    if (pos < n - 1) ++pos;
                    else if (n < MaxDigits(*r)) { buf += '0'; pos = n; }
                    break;
                case Act::Select: Commit(); break;
                case Act::Back: editing = false; break;
                default: break;
            }
            return;
        }
        editing = false;
        switch (a) {
            case Act::Up: Move(-1); break;
            case Act::Down: Move(1); break;
            case Act::Left:
            case Act::Right: {
                if (!r) break;
                const int d = a == Act::Right ? 1 : -1;
                if (r->kind == RK::Int && r->iv) {
                    *r->iv = std::clamp(*r->iv + d * r->istep, r->imin, r->imax);
                    if (r->act) r->act();
                } else if (r->kind == RK::Float && r->fv) {
                    *r->fv = std::clamp(*r->fv + d * r->fstep, r->fmin, r->fmax);
                    if (r->act) r->act();
                } else if (r->kind == RK::Choice && r->iv && !r->opts.empty()) {
                    const int n = static_cast<int>(r->opts.size());
                    *r->iv = ((*r->iv + d) % n + n) % n;
                    if (r->act) r->act();
                } else if (r->kind == RK::Toggle && r->on) {
                    *r->on = !*r->on;
                    if (r->act) r->act();
                } else if (a == Act::Right && r->right) {
                    r->right();
                } else if (a == Act::Right && r->kind == RK::Sub) {
                    Handle(Act::Select);
                }
                break;
            }
            case Act::Select:
                if (!r) break;
                switch (r->kind) {
                    case RK::Sub:
                        if (r->sub > 0 && r->sub < static_cast<int>(pages.size())) {
                            stack.push_back(r->sub);
                            Fix(Cur());
                            moved = NowMs();
                        }
                        break;
                    case RK::Toggle:
                        if (r->on) *r->on = !*r->on;
                        if (r->act) r->act();
                        break;
                    case RK::Number: StartEdit(*r); break;
                    default:
                        if (r->act) r->act();
                        break;
                }
                break;
            case Act::Back:
                if (stack.size() > 1) {
                    stack.pop_back();
                    moved = NowMs();
                } else open = false;
                break;
            default: break;
        }
    }
    // For a rebuild: the open pages and their cursors.
    std::vector<std::pair<int, int>> Path() const {
        std::vector<std::pair<int, int>> p;
        for (int i : stack) p.emplace_back(i, pages[static_cast<std::size_t>(i)]->cur);
        return p;
    }
    void Restore(const std::vector<std::pair<int, int>>& path, const std::vector<int>& tops) {
        stack.clear();
        for (std::size_t k = 0; k < path.size(); ++k) {
            const int i = path[k].first;
            if (i < 0 || i >= static_cast<int>(pages.size())) break;
            stack.push_back(i);
            pages[static_cast<std::size_t>(i)]->cur = path[k].second;
            if (k < tops.size()) pages[static_cast<std::size_t>(i)]->top = tops[k];
            Fix(*pages[static_cast<std::size_t>(i)]);
        }
        if (stack.empty() || stack.front() != 0) stack.assign(1, 0);
    }
};

// ====================================================================== controller (XInput)
// RB + d-pad left opens and closes the menu; d-pad moves and changes values, A selects, B goes back.
class Pad {
public:
    float Triggers() const { return triggers_; }
    float StickY() const { return stickY_; }
    float StickX() const { return stickX_; }
    bool TakeL3() { bool v = l3_; l3_ = false; return v; }
    bool TakeNoclipToggle() { bool v = noclipToggle_; noclipToggle_ = false; return v; }
    bool L3Held() const { return (last_ & kL3) != 0; }
    bool Connected() const { return lastFound_ >= 0; }
    void Poll(Menu& menu, std::uint32_t now) {
#if defined(SHVI_PLATFORM_WIN64)
        if (!getState_) {
            if (triedLoad_) return;
            triedLoad_ = true;
            HMODULE x = LoadLibraryW(L"xinput1_4.dll");
            if (!x) x = LoadLibraryW(L"xinput9_1_0.dll");
            if (x) getState_ = reinterpret_cast<GetStateFn>(GetProcAddress(x, "XInputGetState"));
            Log(getState_ ? "XInput ready" : "XInput not available, controller off");
            if (!getState_) return;
        }
        State s{};
        int found = -1;
        for (unsigned i = 0; i < 4; ++i)
            if (getState_(i, &s) == 0) { found = static_cast<int>(i); break; }
        if (found != lastFound_) {
            Log(found >= 0 ? "controller " + std::to_string(found) + " connected" : std::string("no XInput controller"));
            lastFound_ = found;
        }
        const std::uint16_t b = found >= 0 ? s.buttons : 0;
        const std::uint16_t pressed = b & ~last_;
        last_ = b;
        if (pressed & kL3) {
            if (b & kRB) noclipToggle_ = true;
            else l3_ = true;
        }
        triggers_ = 0.0f, stickY_ = 0.0f, stickX_ = 0.0f;
        if (found >= 0) {
            triggers_ = (static_cast<float>(s.rt) - static_cast<float>(s.lt)) / 255.0f;
            const float y = static_cast<float>(s.ly) / 32767.0f, x = static_cast<float>(s.lx) / 32767.0f;
            stickY_ = std::fabs(y) < 0.25f ? 0.0f : std::clamp(y, -1.0f, 1.0f);
            stickX_ = std::fabs(x) < 0.25f ? 0.0f : std::clamp(x, -1.0f, 1.0f);
        }
        if ((b & kRB) && (pressed & kLeft)) { menu.Handle(Act::Toggle); return; }
        if (!menu.open) { held_ = 0; return; }
        if (pressed & kA) menu.Handle(Act::Select);
        if (pressed & kB) menu.Handle(Act::Back);
        if (b & kRB) return;
        static const struct { std::uint16_t bit; Act act; } dirs[] = {{kUp, Act::Up}, {kDown, Act::Down}, {kLeft, Act::Left}, {kRight, Act::Right}};
        for (const auto& d : dirs) {
            if (pressed & d.bit) { menu.Handle(d.act); held_ = d.bit; repeatAt_ = now + 380; }
            else if ((b & d.bit) && held_ == d.bit && static_cast<std::int32_t>(now - repeatAt_) >= 0) { menu.Handle(d.act); repeatAt_ = now + 90; }
        }
        if (!(b & held_)) held_ = 0;
#else
        (void)menu, (void)now;
#endif
    }

private:
#if defined(SHVI_PLATFORM_WIN64)
    struct State {  // XINPUT_STATE
        DWORD packet;
        std::uint16_t buttons;
        std::uint8_t lt, rt;
        std::int16_t lx, ly, rx, ry;
    };
    using GetStateFn = DWORD(WINAPI*)(DWORD, State*);
    GetStateFn getState_ = nullptr;
    bool triedLoad_ = false;
#endif
    static constexpr std::uint16_t kUp = 0x0001, kDown = 0x0002, kLeft = 0x0004, kRight = 0x0008, kL3 = 0x0040, kRB = 0x0200, kA = 0x1000, kB = 0x2000;
    std::uint16_t last_ = 0, held_ = 0;
    float triggers_ = 0.0f, stickY_ = 0.0f, stickX_ = 0.0f;
    bool noclipToggle_ = false, l3_ = false;
    int lastFound_ = -2;
    std::uint32_t repeatAt_ = 0;
};

// ====================================================================== modules (array list)
struct Module {
    std::string name;
    bool* on = nullptr;
    std::function<std::string()> suffix;
};
std::vector<Module> g_modules;
std::map<const bool*, float> g_moduleAnim;
void RegisterModule(const std::string& name, bool* on, std::function<std::string()> suffix = {}) {
    for (const Module& m : g_modules)
        if (m.on == on) return;
    g_modules.push_back({name, on, std::move(suffix)});
}

// ====================================================================== shared state
bool g_rebuild = true;
Pad* g_pad = nullptr;

// 0 Jason, 1 Lucia, -1 anyone else (or unknown); `hash` gets the character hash.
int Who(std::uint32_t& hash) {
    hash = 0;
    if (!Has("VI_GET_PLAYER_CHARACTER_HASH") || !Has("GET_PLAYER_INDEX")) return -2;
    hash = static_cast<std::uint32_t>(trainer::A::VI_GET_PLAYER_CHARACTER_HASH(trainer::A::GET_PLAYER_INDEX()));
    return hash == kJason ? 0 : hash == kLucia ? 1 : -1;
}

// ====================================================================== vehicles
const char* ClassName(const char* en) {
    static const struct { const char* en; const char* de; } k[] = {
        {"Boat", "Boote"}, {"Commercial", "Nutzfahrzeuge"}, {"Compact", "Kompaktwagen"}, {"Coupe", "Coupés"}, {"Cycle", "Fahrräder"},
        {"Emergency", "Einsatzfahrzeuge"}, {"Helicopter", "Hubschrauber"}, {"Industrial vehicle", "Industrie (sonstige)"},
        {"Industrial", "Industrie"}, {"Military", "Militär"}, {"Motorcycle", "Motorräder"}, {"Muscle", "Muscle-Cars"},
        {"Off road", "Geländewagen"}, {"Pickup", "Pickups"}, {"Plane", "Flugzeuge"}, {"Rail", "Züge"}, {"SUV", "SUVs"},
        {"Sedan", "Limousinen"}, {"Service", "Service"}, {"Sport classic", "Sportklassiker"}, {"Sport", "Sportwagen"},
        {"Super", "Supersportwagen"}, {"Utility", "Arbeitsfahrzeuge"}, {"Van", "Transporter"},
    };
    if (g_cfg.lang == 1) return en;
    for (const auto& e : k)
        if (!std::strcmp(e.en, en)) return e.de;
    return en;
}
int ClassRank(const char* en) {
    static const char* order[] = {"Super", "Sport", "Sport classic", "Muscle", "Coupe", "Sedan", "Compact", "SUV", "Off road", "Pickup", "Motorcycle",
                                  "Cycle", "Van", "Emergency", "Military", "Helicopter", "Plane", "Boat", "Commercial", "Industrial",
                                  "Industrial vehicle", "Utility", "Service", "Rail"};
    for (int i = 0; i < static_cast<int>(std::size(order)); ++i)
        if (!std::strcmp(order[i], en)) return i;
    return 100;
}
const trainer::ModelName* FindVehicle(const std::string& name) {
    for (const trainer::ModelName& m : trainer::kVehicleModels)
        if (SameText(name, m.name)) return &m;
    return nullptr;
}
std::string VehicleLabel(const std::string& name) {
    const trainer::ModelName* m = FindVehicle(name);
    return m && m->label ? m->label : name;
}
bool IsFav(const std::string& name) {
    for (const auto& f : g_cfg.favs)
        if (SameText(f, name)) return true;
    return false;
}
void ToggleFav(const std::string& name) {
    for (auto it = g_cfg.favs.begin(); it != g_cfg.favs.end(); ++it)
        if (SameText(*it, name)) {
            g_cfg.favs.erase(it);
            SaveConfig();
            Toast(VehicleLabel(name) + L(" aus Favoriten entfernt", " removed from favourites"));
            return;
        }
    if (g_cfg.favs.size() >= 60) { Toast(L("Maximal 60 Favoriten", "At most 60 favourites")); return; }
    g_cfg.favs.push_back(name);
    SaveConfig();
    Toast(VehicleLabel(name) + L(" zu Favoriten hinzugefügt", " added to favourites"));
}
void AddRecent(const std::string& name) {
    for (auto it = g_cfg.recent.begin(); it != g_cfg.recent.end(); ++it)
        if (SameText(*it, name)) { g_cfg.recent.erase(it); break; }
    g_cfg.recent.insert(g_cfg.recent.begin(), name);
    if (g_cfg.recent.size() > 12) g_cfg.recent.resize(12);
    SaveConfig();
    g_rebuild = true;
}

// Spawn requests: the engine answers with one "last spawned" entity at a time; each answer is matched to the
// request of the same model (a car for the player, or the preview).
enum class For { Real, Preview };
struct SpawnReq {
    std::uint64_t model;
    For who;
    std::uint32_t at;
    Vec3 pos;
};
std::vector<SpawnReq> g_reqs;
std::vector<Ref> g_myCars, g_hiddenCars, g_trash;
std::vector<std::uint64_t> g_myCarModels;
Ref g_lastCar{};
bool g_deleteCars = false, g_deleteLoot = false;
void QueueTracker(const Ref& v);
void GarageArrived(const Ref& car, std::uint64_t model);

void RememberCarModel(std::uint64_t key) {
    if (key && std::find(g_myCarModels.begin(), g_myCarModels.end(), key) == g_myCarModels.end()) g_myCarModels.push_back(key);
}
bool RealPending(std::uint32_t now) {
    for (const SpawnReq& r : g_reqs)
        if (r.who == For::Real && now - r.at < 6000) return true;
    return false;
}
// Out of sight at once (hidden, no collision, frozen, 300 m down); deleted on the next tick that may own entities.
void Discard(const Ref& v) {
    if (!trainer::Valid(v)) return;
    if (Has("DOES_ENTITY_EXIST") && !trainer::A::DOES_ENTITY_EXIST(v)) return;
    if (Has("SET_ENTITY_VISIBLE")) trainer::A::SET_ENTITY_VISIBLE(v, false);
    if (Has("SET_ENTITY_COLLISION")) trainer::A::SET_ENTITY_COLLISION(v, false, false, false);
    if (Has("FREEZE_ENTITY_POSITION")) trainer::A::FREEZE_ENTITY_POSITION(v, true);
    if (Has("SET_ENTITY_COORDS") && Has("GET_ENTITY_COORDS")) {
        Vec3 at = trainer::A::GET_ENTITY_COORDS(v, false);
        at.z -= 300.0f;
        trainer::A::SET_ENTITY_COORDS(v, at, true, false, false, false, -1.0f);
    }
    for (const Ref& r : g_trash)
        if (SameRef(r, v)) return;
    g_trash.push_back(v);
}
// Only on a tick that may own entities (script_owner_tick).
void DeleteNow(const Ref& v) {
    if (!trainer::Valid(v) || (Has("DOES_ENTITY_EXIST") && !trainer::A::DOES_ENTITY_EXIST(v))) return;
    trainer::A::SET_ENTITY_AS_MISSION_ENTITY(v, true, true);
    Ref d = v;
    trainer::A::DELETE_VEHICLE(shvi_p2u(&d));
    if (!Has("DOES_ENTITY_EXIST") || trainer::A::DOES_ENTITY_EXIST(v)) {
        bool known = false;
        for (const Ref& h : g_hiddenCars) known = known || SameRef(h, v);
        if (!known) g_hiddenCars.push_back(v);
        if (Has("SET_VEHICLE_AS_NO_LONGER_NEEDED")) {
            Ref e = v;
            trainer::A::SET_VEHICLE_AS_NO_LONGER_NEEDED(shvi_p2u(&e));
        }
    }
}

// A car of the player's arrived: the spawn options.
void RealArrived(trainer::Trainer& t, const Ref& car, std::uint64_t model) {
    g_myCars.push_back(car);
    RememberCarModel(model);
    if (g_cfg.replaceOld && trainer::Valid(g_lastCar) && !SameRef(g_lastCar, car) &&
        !(t.Context().inVehicle && SameRef(t.Context().veh, g_lastCar)))
        Discard(g_lastCar);
    g_lastCar = car;
    if (Has("SET_ENTITY_INVINCIBLE")) trainer::A::SET_ENTITY_INVINCIBLE(car, g_cfg.spawnGod);
    if (g_cfg.noTracker) QueueTracker(car);
    if (g_cfg.enterSpawned && Has("SET_PED_INTO_VEHICLE") && trainer::Valid(t.Context().ped)) trainer::A::SET_PED_INTO_VEHICLE(t.Context().ped, car, -1);
}

// ---------------------------------------------------------------------- vehicle preview
// While the cursor rests on a vehicle row, that very model stands where ENTER will put it: on the spawn point in
// front of the player (spawn.distance ahead, the same point a real spawn uses), wheels on the ground, frozen, without
// collision. It follows the player, goes when the cursor moves on or the menu closes, and becomes the real car on
// ENTER (no second spawn). The card beside the menu shows it up close: the core copies the game's picture and the
// card draws the piece around the car (UI_DRAW_MIRROR), a live camera window on the real model.
struct Preview {
    std::uint64_t want = 0, pending = 0, carModel = 0, suppress = 0, failed = 0;
    std::uint32_t wantSince = 0, pendingAt = 0, sweepAt = 0, camAt = 0;
    Ref car{};
    float heading = 0.0f;
    Vec3 boxMin = trainer::V(-1.0f, -2.4f, -0.7f), boxMax = trainer::V(1.0f, 2.4f, 0.8f);  // the model's box
    Vec3 lastAt{};
    bool placed = false;
    // camera window, smoothed (normalised picture coordinates)
    bool camOk = false;
    float camX = 0.5f, camY = 0.5f, camH = 0.3f;
    struct Asked { std::uint64_t model; Vec3 pos; std::uint32_t at; };
    std::vector<Asked> asked;

    // The spawn point: spawn.distance ahead of the player (as the trainer's own vehicle spawn).
    static bool SpawnSpot(trainer::Trainer& t, Vec3& p, float& playerHeading) {
        const trainer::Ctx& c = t.Context();
        if (!trainer::Valid(c.ped) || !Has("GET_ENTITY_COORDS") || !Has("GET_ENTITY_FORWARD_VECTOR")) return false;
        const trainer::Feature* d = t.Find("spawn.distance");
        const float dist = d ? d->f : 6.0f;
        const Vec3 me = trainer::A::GET_ENTITY_COORDS(c.ped, true), fw = trainer::A::GET_ENTITY_FORWARD_VECTOR(c.ped);
        p = trainer::V(me.x + fw.x * dist, me.y + fw.y * dist, me.z);
        playerHeading = Has("GET_ENTITY_HEADING") ? trainer::A::GET_ENTITY_HEADING(c.ped) : 0.0f;
        return true;
    }
    // The ground under p (probed from just above it, so a bridge or roof overhead doesn't count).
    static float GroundBelow(const Vec3& p, float fallback) {
        if (!Has("GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD")) return fallback;
        alignas(16) float found[4] = {};
        alignas(16) float normal[4] = {};
        if (!trainer::A::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(trainer::V(p.x, p.y, p.z + 2.5f), shvi_p2u(found), shvi_p2u(normal)))
            return fallback;
        const float z = found[0];
        return std::isfinite(z) && z > p.z - 12.0f && z < p.z + 3.0f ? z : fallback;
    }
    // The model's box in its own space; keeps the default when the game doesn't answer sensibly.
    void ReadBox(const Ref& v) {
        boxMin = trainer::V(-1.0f, -2.4f, -0.7f), boxMax = trainer::V(1.0f, 2.4f, 0.8f);
        if (!Has("GET_MODEL_DIMENSIONS") || !Has("GET_ENTITY_MODEL")) return;
        constexpr float kMark = 12345.0f;
        alignas(16) float a[8], b[8];
        for (int i = 0; i < 8; ++i) a[i] = b[i] = kMark;
        trainer::A::GET_MODEL_DIMENSIONS(trainer::A::GET_ENTITY_MODEL(v), shvi_p2u(a), shvi_p2u(b));
        // Script vectors are x,_,y,_,z,_ (8-byte slots); a packed x,y,z leaves a[4] untouched.
        const bool packed = a[4] == kMark;
        const Vec3 mn = packed ? trainer::V(a[0], a[1], a[2]) : trainer::V(a[0], a[2], a[4]);
        const Vec3 mx = packed ? trainer::V(b[0], b[1], b[2]) : trainer::V(b[0], b[2], b[4]);
        auto size = [](float lo, float hi) { return std::isfinite(lo) && std::isfinite(hi) && hi - lo > 0.3f && hi - lo < 40.0f; };
        if (size(mn.x, mx.x) && size(mn.y, mx.y) && size(mn.z, mx.z) && mn.z < 0.5f && mx.z > -0.5f) {
            boxMin = mn, boxMax = mx;
            char l[160];
            std::snprintf(l, sizeof(l), "preview: box %.2f..%.2f x %.2f..%.2f x %.2f..%.2f (%s)", mn.x, mx.x, mn.y, mx.y, mn.z, mx.z, packed ? "packed" : "slots");
            Log(l);
        }
    }
    int State() const {  // 0 off, 1 loading, 2 ready, 3 not available
        if (!g_cfg.preview) return 0;
        if (trainer::Valid(car) && carModel == want) return 2;
        if (failed && failed == want) return 3;
        return 1;
    }
    void Drop() {
        if (trainer::Valid(car)) Discard(car);
        car = Ref{};
        carModel = 0;
        placed = false;
        camOk = false;
    }
    // Stand the car on the spawn point: bottom of its box on the ground, turned or facing where the player faces.
    void Place(trainer::Trainer& t, float dt) {
        Vec3 p{};
        float ph = 0.0f;
        if (!SpawnSpot(t, p, ph)) return;
        if (g_cfg.previewSpin) {
            heading += dt * 0.75f;
            if (heading > 6.2831853f) heading -= 6.2831853f;
        } else heading = ph;
        const float ground = GroundBelow(p, p.z - 1.0f);
        const Vec3 at = trainer::V(p.x, p.y, ground - boxMin.z + 0.03f);
        // A few centimetres of the player's idle sway don't move it: only a real step does.
        if ((!placed || trainer::Dist2(at, lastAt) > 0.2f * 0.2f) && Has("SET_ENTITY_COORDS")) {
            trainer::A::SET_ENTITY_COORDS(car, at, true, false, false, false, -1.0f);
            lastAt = at;
            placed = true;
        }
        if (Has("SET_ENTITY_HEADING")) trainer::A::SET_ENTITY_HEADING(car, heading);
    }
    void Step(trainer::Trainer& t, std::uint64_t desired, float dt, std::uint32_t now) {
        if (!g_cfg.preview) desired = 0;
        if (desired != want) {
            want = desired;
            wantSince = now;
            if (suppress && desired != suppress) suppress = 0;
        }
        if (trainer::Valid(car) && (carModel != want || (Has("DOES_ENTITY_EXIST") && !trainer::A::DOES_ENTITY_EXIST(car)))) Drop();
        if (pending && now - pendingAt > 6000) {
            failed = pending;
            pending = 0;
            Log("preview: no answer in 6 s");
        }
        // One request at a time, and only once the cursor rests (scrolling through a list asks for nothing).
        if (want && want != suppress && want != failed && !trainer::Valid(car) && !pending && now - wantSince >= 350 && !RealPending(now)) {
            Vec3 p{};
            float ph = 0.0f;
            const bool ok = SpawnSpot(t, p, ph);
            if (!g_cfg.previewSpin) heading = ph;
            if (ok && t.SpawnVehicleQuiet(want, p, heading)) {
                pending = want;
                pendingAt = now;
                g_reqs.push_back({want, For::Preview, now, p});
                asked.push_back({want, p, now});
            } else failed = want;
        }
        if (trainer::Valid(car)) Place(t, dt);
        Sweep(t, now);
    }
    void Arrived(const Ref& r, std::uint64_t model) {
        if (pending == model) pending = 0;
        if (!g_cfg.preview || model != want || trainer::Valid(car)) { Discard(r); return; }
        car = r;
        carModel = model;
        failed = 0;
        placed = false;
        camOk = false;
        if (Has("SET_ENTITY_INVINCIBLE")) trainer::A::SET_ENTITY_INVINCIBLE(car, true);
        if (Has("FREEZE_ENTITY_POSITION")) trainer::A::FREEZE_ENTITY_POSITION(car, true);
        if (Has("SET_ENTITY_COLLISION")) trainer::A::SET_ENTITY_COLLISION(car, false, false, false);
        if (Has("SET_ENTITY_VISIBLE")) trainer::A::SET_ENTITY_VISIBLE(car, true);
        if (Has("SET_ENTITY_ALPHA")) trainer::A::SET_ENTITY_ALPHA(car, 255, false);
        if (Has("SET_ENTITY_LOD_DIST")) trainer::A::SET_ENTITY_LOD_DIST(car, 300);
        ReadBox(car);
    }
    bool ReadyFor(std::uint64_t model) const { return trainer::Valid(car) && carModel == model; }
    // The preview becomes the player's car, right where it stands, facing where the player faces.
    void Commit(trainer::Trainer& t) {
        const Ref v = car;
        const std::uint64_t m = carModel;
        car = Ref{};
        suppress = m;
        carModel = 0;
        placed = false;
        camOk = false;
        const trainer::Ctx& c = t.Context();
        if (trainer::Valid(c.ped) && Has("SET_ENTITY_HEADING") && Has("GET_ENTITY_HEADING"))
            trainer::A::SET_ENTITY_HEADING(v, trainer::A::GET_ENTITY_HEADING(c.ped));
        if (Has("FREEZE_ENTITY_POSITION")) trainer::A::FREEZE_ENTITY_POSITION(v, false);
        if (Has("SET_ENTITY_COLLISION")) trainer::A::SET_ENTITY_COLLISION(v, true, true, false);
        if (Has("SET_VEHICLE_ON_GROUND_PROPERLY")) trainer::A::SET_VEHICLE_ON_GROUND_PROPERLY(v, true, 0, false);
        RealArrived(t, v, m);
    }

    // Where the car is in the picture: its box's eight corners projected (normalised 0..1). False when the car is
    // not in view.
    bool ScreenBox(float& x0, float& y0, float& x1, float& y1) const {
        if (!trainer::Valid(car) || !Has("GET_SCREEN_COORD_FROM_WORLD_COORD") || !Has("GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS")) return false;
        x0 = y0 = 1e9f;
        x1 = y1 = -1e9f;
        int seen = 0;
        for (int i = 0; i < 8; ++i) {
            const Vec3 o = trainer::V(i & 1 ? boxMax.x : boxMin.x, i & 2 ? boxMax.y : boxMin.y, i & 4 ? boxMax.z : boxMin.z);
            const Vec3 w = trainer::A::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(car, o);
            alignas(8) float sx[2] = {-1.0f, 0.0f}, sy[2] = {-1.0f, 0.0f};
            if (!trainer::A::GET_SCREEN_COORD_FROM_WORLD_COORD(w, shvi_p2u(sx), shvi_p2u(sy))) continue;
            if (!std::isfinite(sx[0]) || !std::isfinite(sy[0]) || sx[0] < -0.5f || sx[0] > 1.5f || sy[0] < -0.5f || sy[0] > 1.5f) continue;
            x0 = std::min(x0, sx[0]), x1 = std::max(x1, sx[0]);
            y0 = std::min(y0, sy[0]), y1 = std::max(y1, sy[0]);
            ++seen;
        }
        return seen >= 3 && x1 > x0 && y1 > y0;
    }
    // The piece of the picture for a window of boxW x boxH (normalised) on a screen of the given aspect: the car with
    // some room around it, smoothed so the window doesn't shake. False when the car is not in view.
    bool Crop(float boxW, float boxH, float aspect, float& sx, float& sy, float& sw, float& sh) {
        float x0, y0, x1, y1;
        if (!ScreenBox(x0, y0, x1, y1)) {
            camOk = false;
            return false;
        }
        const std::uint32_t now = NowMs();
        const float dt = camAt ? std::min(0.1f, (now - camAt) / 1000.0f) : 0.016f;
        camAt = now;
        const float boxAspect = (boxW / boxH) * aspect;  // the window's shape in pixels
        const float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f;
        float need = std::max(y1 - y0, (x1 - x0) * aspect / boxAspect) * 1.22f;
        need = std::clamp(need, 0.04f, 1.0f);
        if (!camOk) {
            camX = cx, camY = cy, camH = need;
            camOk = true;
        } else {
            const float k = 1.0f - std::exp(-dt * 9.0f);
            camX += (cx - camX) * k, camY += (cy - camY) * k, camH += (need - camH) * k;
        }
        sh = camH;
        sw = sh * boxAspect / aspect;
        if (sw > 1.0f) {
            sw = 1.0f;
            sh = sw * aspect / boxAspect;
        }
        sh = std::min(sh, 1.0f);
        sx = std::clamp(camX - sw * 0.5f, 0.0f, 1.0f - sw);
        sy = std::clamp(camY - sh * 0.5f, 0.0f, 1.0f - sh);
        return true;
    }

    // A preview request the engine answered after the cursor had moved on (or that was replaced by the next request)
    // can leave a car where it was asked for: put those away too. Cars already put away (hidden far below, or ones
    // the game wouldn't delete) are left alone: moving them again each sweep is what made the log fill up.
    void Sweep(trainer::Trainer& t, std::uint32_t now) {
        asked.erase(std::remove_if(asked.begin(), asked.end(), [now](const Asked& a) { return now - a.at > 20000; }), asked.end());
        if (asked.empty() || now < sweepAt || !Has("GET_ENTITY_MODEL") || !Has("GET_ENTITY_COORDS")) return;
        sweepAt = now + 1200;
        const trainer::Ctx& c = t.Context();
        const float myZ = trainer::Valid(c.ped) ? trainer::A::GET_ENTITY_COORDS(c.ped, false).z : 0.0f;
        for (const Ref& v : t.NearbyVehicles(90.0f)) {
            if (SameRef(v, car) || (c.inVehicle && SameRef(v, c.veh))) continue;
            bool mine = false;
            for (const Ref& m : g_myCars) mine = mine || SameRef(m, v);
            for (const Ref& m : g_trash) mine = mine || SameRef(m, v);
            for (const Ref& m : g_hiddenCars) mine = mine || SameRef(m, v);
            if (mine) continue;
            const Vec3 at = trainer::A::GET_ENTITY_COORDS(v, false);
            if (at.z < myZ - 100.0f) continue;  // already put away
            const std::uint64_t model = trainer::ModelOf(v);
            for (const Asked& a : asked)
                if (a.model == model && trainer::Dist2(at, a.pos) < 8.0f * 8.0f && !(pending == model && !trainer::Valid(car) && now - pendingAt < 6000)) {
                    Log("preview: put away a late preview car");
                    Discard(v);
                    break;
                }
        }
    }
};
Preview g_preview;

bool SpawnCooldown() {
    static std::uint32_t last = 0;
    const std::uint32_t now = NowMs();
    if (last && now - last < 900) return true;
    last = now;
    return false;
}
void SpawnCar(trainer::Trainer& t, const std::string& name) {
    if (SpawnCooldown()) return;
    const std::string label = VehicleLabel(name);
    const trainer::ModelName* m = FindVehicle(name);
    const std::uint64_t key = m ? m->key : t.Names().Resolve(name);
    if (!key) { Toast(L("Unbekanntes Modell: ", "Unknown model: ") + name); return; }
    if (g_preview.ReadyFor(key)) {
        g_preview.Commit(t);
        AddRecent(name);
        Toast(label + L(" gespawnt", " spawned"));
        return;
    }
    g_preview.pending = 0;  // a new request ends the engine's watch on the preview request
    if (!t.SpawnNearby("spawn.vehicle", name)) { Toast(L("Spawnen gerade nicht möglich", "Cannot spawn right now")); return; }
    g_reqs.push_back({key, For::Real, NowMs(), Vec3{}});
    RememberCarModel(key);
    AddRecent(name);
    Toast(L("Spawne ", "Spawning ") + label + " ...");
}

// The engine reported a new entity: whose request was it?
bool g_lootWatch = false;
std::vector<Ref> g_lootMade;
struct LootPending { Ref ref; int frames; };
std::vector<LootPending> g_lootPending;
void Dispatch(trainer::Trainer& t, const Ref& r) {
    const std::uint32_t now = NowMs();
    g_reqs.erase(std::remove_if(g_reqs.begin(), g_reqs.end(), [now](const SpawnReq& q) { return now - q.at > 10000; }), g_reqs.end());
    const std::uint64_t model = Has("GET_ENTITY_MODEL") ? trainer::ModelOf(r) : 0;
    for (auto it = g_reqs.begin(); it != g_reqs.end(); ++it) {
        if (model && it->model != model) continue;
        const SpawnReq q = *it;
        g_reqs.erase(it);
        if (q.who == For::Preview) g_preview.Arrived(r, q.model);
        else {
            RealArrived(t, r, q.model);
            GarageArrived(r, q.model);
        }
        return;
    }
    if (g_lootWatch) {
        g_lootWatch = false;
        g_lootPending.push_back({r, 0});
        g_lootMade.push_back(r);
    }
}

// ---------------------------------------------------------------------- saved cars (garage)
// The car you're in, with every part on it, kept in proxy_garage.ini and spawned again as a copy. In GTA VI every look is
// a part of the game's catalogue (paint, rims, tints, neon, liveries, body and performance parts). Reading and fitting
// them uses ViceHook's exports getVehicleParts / addVehiclePart / removeVehiclePart (ViceHook 0.9.0+, MIT, Copyright (c)
// 2026 Ethan Aldrich): they also take the parts the game's own add/remove natives refuse (a paint's layers, a neon kit),
// which a copy needs. Without ViceHook only the model is saved.
struct VhParts {
    using GetFn = int (*)(Ref, std::uint32_t*, int);
    using PartFn = int (*)(Ref, std::uint32_t);
    GetFn get = nullptr;
    PartFn add = nullptr, remove = nullptr;
    std::uint32_t lookedAt = 0;
    bool Ready() {
#if defined(SHVI_PLATFORM_WIN64)
        if (get && add && remove) return true;
        const std::uint32_t now = NowMs();
        if (lookedAt && now - lookedAt < 5000) return false;
        lookedAt = now;
        HMODULE m = GetModuleHandleW(L"ViceHook.dll");
        if (!m) return false;
        get = reinterpret_cast<GetFn>(GetProcAddress(m, "getVehicleParts"));
        add = reinterpret_cast<PartFn>(GetProcAddress(m, "addVehiclePart"));
        remove = reinterpret_cast<PartFn>(GetProcAddress(m, "removeVehiclePart"));
        Log(get && add && remove ? "garage: ViceHook vehicle parts found" : "garage: ViceHook.dll has no vehicle parts (older than 0.9.0?)");
        return get && add && remove;
#else
        return false;
#endif
    }
    // The parts on v now; false when they can't be read.
    bool Read(const Ref& v, std::vector<std::uint32_t>& out) {
        out.clear();
        if (!Ready() || !trainer::Valid(v)) return false;
        static std::uint32_t buf[2048];
        const int n = get(v, buf, static_cast<int>(std::size(buf)));
        if (n < 0) return false;
        out.assign(buf, buf + std::min<int>(n, static_cast<int>(std::size(buf))));
        return true;
    }
};
VhParts g_vhParts;

struct SavedCar {
    std::string name, model;
    std::vector<std::uint32_t> parts;
    bool tuned = false;  // the parts were read when it was saved
};
std::vector<SavedCar> g_garage;
constexpr std::size_t kGarageMax = 50;
std::string GaragePath() { return g_dataDir + "proxy_garage.ini"; }
void LoadGarage() {
    g_garage.clear();
    std::FILE* f = std::fopen(GaragePath().c_str(), "rb");
    if (!f) return;
    std::string all;
    char chunk[4096];
    for (std::size_t n; (n = std::fread(chunk, 1, sizeof(chunk), f)) > 0;) all.append(chunk, n);
    std::fclose(f);
    for (std::size_t a = 0; a < all.size();) {
        std::size_t e = all.find('\n', a);
        if (e == std::string::npos) e = all.size();
        std::string line = all.substr(a, e - a);
        a = e + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("car=", 0) != 0) continue;
        std::vector<std::string> f4;
        for (std::size_t p = 4;;) {
            const std::size_t q = line.find('|', p);
            f4.push_back(line.substr(p, q == std::string::npos ? std::string::npos : q - p));
            if (q == std::string::npos) break;
            p = q + 1;
        }
        if (f4.size() < 2 || f4[1].empty()) continue;
        SavedCar s;
        s.name = f4[0].empty() ? f4[1] : f4[0];
        s.model = f4[1];
        s.tuned = f4.size() > 2 && f4[2] == "1";
        if (f4.size() > 3)
            for (std::size_t p = 0; p < f4[3].size();) {
                std::size_t q = f4[3].find(',', p);
                if (q == std::string::npos) q = f4[3].size();
                if (const unsigned long h = std::strtoul(f4[3].substr(p, q - p).c_str(), nullptr, 16)) s.parts.push_back(static_cast<std::uint32_t>(h));
                p = q + 1;
            }
        if (g_garage.size() < kGarageMax) g_garage.push_back(std::move(s));
    }
}
void SaveGarage() {
    std::FILE* f = std::fopen(GaragePath().c_str(), "wb");
    if (!f) { Toast(L("Garage konnte nicht gespeichert werden", "Could not save the garage")); return; }
    std::fprintf(f, "# Proxy Menu: gespeicherte Autos (car=Name|Modell|Tuning 1/0|Teile in hex)\r\n");
    for (const SavedCar& s : g_garage) {
        std::string name = s.name;
        for (char& c : name)
            if (c == '|' || c == '\r' || c == '\n') c = ' ';
        std::fprintf(f, "car=%s|%s|%d|", name.c_str(), s.model.c_str(), s.tuned ? 1 : 0);
        for (std::size_t i = 0; i < s.parts.size(); ++i) std::fprintf(f, i ? ",%08X" : "%08X", s.parts[i]);
        std::fprintf(f, "\r\n");
    }
    std::fclose(f);
}
const trainer::ModelName* FindVehicleKey(std::uint64_t key) {
    for (const trainer::ModelName& m : trainer::kVehicleModels)
        if (static_cast<std::uint64_t>(m.key) == key) return &m;
    return nullptr;
}
// Saves the car you're in: as a new entry, or over entry `over`.
void SaveCurrentCar(trainer::Trainer& t, int over) {
    const trainer::Ctx& c = t.Context();
    if (!c.inVehicle || !trainer::Valid(c.veh)) { Toast(L("Setz dich zuerst in das Auto, das du speichern willst", "Get into the car you want to save first")); return; }
    const trainer::ModelName* m = FindVehicleKey(trainer::ModelOf(c.veh));
    if (!m) { Toast(L("Dieses Modell kennt der Spawner nicht: es ließe sich nicht wieder spawnen", "The spawner doesn't know this model: it couldn't be spawned again")); return; }
    if (over < 0 && g_garage.size() >= kGarageMax) { Toast(L("Garage voll (50 Autos): lösch erst eins", "Garage full (50 cars): delete one first")); return; }
    SavedCar s;
    s.model = m->name;
    s.tuned = g_vhParts.Read(c.veh, s.parts);
    if (over >= 0 && over < static_cast<int>(g_garage.size())) {
        s.name = g_garage[static_cast<std::size_t>(over)].name;
        g_garage[static_cast<std::size_t>(over)] = s;
    } else {
        const std::string base = m->label ? m->label : m->name;
        std::string name = base;
        for (int n = 2;; ++n) {
            bool used = false;
            for (const SavedCar& o : g_garage) used = used || o.name == name;
            if (!used) break;
            name = base + " " + std::to_string(n);
        }
        s.name = name;
        g_garage.push_back(s);
    }
    SaveGarage();
    g_rebuild = true;
    Log("garage: saved " + s.name + " (" + s.model + "), " + std::to_string(s.parts.size()) + " parts" + (s.tuned ? "" : ", model only"));
    Toast(s.tuned ? s.name + L(" gespeichert: ", " saved: ") + std::to_string(s.parts.size()) + L(" Teile", " parts")
                  : s.name + L(" gespeichert, nur das Modell: Tuning speichern braucht ViceHook", " saved, the model only: saving the tuning needs ViceHook"));
}

// A saved car on its way: once the engine reports it, its parts go on (what it brought that the saved one didn't have
// comes off), then they're checked and the missing ones tried once more.
struct GarageWait { std::uint64_t model; SavedCar car; std::uint32_t at; };
std::vector<GarageWait> g_garageWait;
struct PartJob { Ref car; SavedCar want; std::uint32_t at; int stage, tries; };
std::vector<PartJob> g_partJobs;
Ref g_lastDriven{};
int g_popPages = 0;  // pages to go back after the next rebuild (a deleted car's page)

void SpawnSaved(trainer::Trainer& t, std::size_t i) {
    if (i >= g_garage.size() || SpawnCooldown()) return;
    const SavedCar& s = g_garage[i];
    const trainer::ModelName* m = FindVehicle(s.model);
    const std::uint64_t key = m ? m->key : t.Names().Resolve(s.model);
    if (!key) { Toast(L("Unbekanntes Modell: ", "Unknown model: ") + s.model); return; }
    g_preview.pending = 0;
    if (!t.SpawnNearby("spawn.vehicle", s.model)) { Toast(L("Spawnen gerade nicht möglich", "Cannot spawn right now")); return; }
    const std::uint32_t now = NowMs();
    g_reqs.push_back({key, For::Real, now, Vec3{}});
    g_garageWait.push_back({key, s, now});
    RememberCarModel(key);
    Toast(L("Spawne ", "Spawning ") + s.name + " ...");
}
void GarageArrived(const Ref& car, std::uint64_t model) {
    const std::uint32_t now = NowMs();
    for (auto it = g_garageWait.begin(); it != g_garageWait.end(); ++it) {
        if (it->model != model || now - it->at > 10000) continue;
        g_partJobs.push_back({car, std::move(it->car), now + 300, 0, 0});
        g_garageWait.erase(it);
        return;
    }
}
void StepGarage(trainer::Trainer& t) {
    const trainer::Ctx& c = t.Context();
    if (c.inVehicle && trainer::Valid(c.veh)) g_lastDriven = c.veh;
    const std::uint32_t now = NowMs();
    g_garageWait.erase(std::remove_if(g_garageWait.begin(), g_garageWait.end(), [now](const GarageWait& w) { return now - w.at > 10000; }), g_garageWait.end());
    for (std::size_t i = 0; i < g_partJobs.size();) {
        PartJob& j = g_partJobs[i];
        if (static_cast<std::int32_t>(now - j.at) < 0) { ++i; continue; }
        bool done = false;
        std::vector<std::uint32_t> cur;
        if (!trainer::Valid(j.car) || (Has("DOES_ENTITY_EXIST") && !trainer::A::DOES_ENTITY_EXIST(j.car))) {
            done = true;
        } else if (!j.want.tuned) {
            Toast(j.want.name + L(" gespawnt (ohne Tuning gespeichert)", " spawned (saved without tuning)"));
            done = true;
        } else if (!g_vhParts.Read(j.car, cur)) {
            Toast(j.want.name + L(": Tuning braucht ViceHook, nur das Modell gespawnt", ": the tuning needs ViceHook, spawned the model only"));
            done = true;
        } else if (j.stage == 0) {
            int off = 0, on = 0;
            for (std::uint32_t p : cur)
                if (std::find(j.want.parts.begin(), j.want.parts.end(), p) == j.want.parts.end() && g_vhParts.remove(j.car, p)) ++off;
            for (std::uint32_t p : j.want.parts)
                if (std::find(cur.begin(), cur.end(), p) == cur.end() && g_vhParts.add(j.car, p)) ++on;
            Log("garage: " + j.want.name + ": " + std::to_string(on) + " parts on, " + std::to_string(off) + " off");
            j.stage = 1;
            j.at = now + 800;
        } else {
            std::vector<std::uint32_t> missing;
            for (std::uint32_t p : j.want.parts)
                if (std::find(cur.begin(), cur.end(), p) == cur.end()) missing.push_back(p);
            if (!missing.empty() && j.tries < 2) {
                for (std::uint32_t p : missing) g_vhParts.add(j.car, p);
                ++j.tries;
                j.at = now + 800;
            } else {
                const std::size_t have = j.want.parts.size() - missing.size();
                Log("garage: " + j.want.name + ": " + std::to_string(have) + " of " + std::to_string(j.want.parts.size()) + " parts on");
                Toast(missing.empty() ? j.want.name + L(" gespawnt, komplett getunt", " spawned, fully tuned")
                                      : j.want.name + L(" gespawnt: ", " spawned: ") + std::to_string(have) + L(" von ", " of ") +
                                            std::to_string(j.want.parts.size()) + L(" Teilen drauf", " parts on"));
                done = true;
            }
        }
        if (done) g_partJobs.erase(g_partJobs.begin() + static_cast<std::ptrdiff_t>(i));
        else ++i;
    }
}
// The last car you drove, brought to the spawn point in front of you (what the phone's car delivery does).
void BringLastCar(trainer::Trainer& t) {
    const Ref v = g_lastDriven;
    const trainer::Ctx& c = t.Context();
    if (!trainer::Valid(v) || (Has("DOES_ENTITY_EXIST") && !trainer::A::DOES_ENTITY_EXIST(v))) {
        Toast(L("Dein letztes Auto ist nicht mehr da (das Spiel hat es weggeräumt): ruf ein gespeichertes", "Your last car is gone (the game cleared it): call a saved one"));
        return;
    }
    if (c.inVehicle && SameRef(c.veh, v)) { Toast(L("Du sitzt schon drin", "You're already in it")); return; }
    Vec3 p{};
    float h = 0.0f;
    if (!Preview::SpawnSpot(t, p, h) || !Has("SET_ENTITY_COORDS")) { Toast(L("Gerade nicht möglich", "Not possible right now")); return; }
    const float ground = Preview::GroundBelow(p, p.z - 1.0f);
    trainer::A::SET_ENTITY_COORDS(v, trainer::V(p.x, p.y, ground + 0.6f), true, false, false, false, -1.0f);
    if (Has("SET_ENTITY_HEADING")) trainer::A::SET_ENTITY_HEADING(v, h);
    if (Has("SET_VEHICLE_ON_GROUND_PROPERLY")) trainer::A::SET_VEHICLE_ON_GROUND_PROPERLY(v, true, 0, false);
    Toast(L("Dein letztes Auto steht vor dir", "Your last car is in front of you"));
}

// ---------------------------------------------------------------------- Horn Boost
// Hold the horn (N, or the left stick on a controller) and the car pulls forward, up to a top speed.
void StepHornBoost(trainer::Trainer& t, bool menuOpen, float dt) {
    static bool wasHeld = false;
    const trainer::Ctx& c = t.Context();
    const bool held = g_cfg.hornBoost && c.inVehicle && !menuOpen && (KeyDown('N') || (g_pad && g_pad->L3Held()));
    if (!held || !Has("SET_VEHICLE_FORWARD_SPEED") || !Has("GET_ENTITY_SPEED")) { wasHeld = false; return; }
    const float speed = trainer::A::GET_ENTITY_SPEED(c.veh), top = g_cfg.hornMaxKmh / 3.6f, accel = static_cast<float>(g_cfg.hornAccel);
    float next = speed;
    switch (g_cfg.hornMode) {
        case 0: next = speed + accel * dt; break;                        // smooth
        case 1: next = wasHeld ? speed + accel * dt : speed + accel * 0.6f; break;  // kick: a jump on press, then pulls
        case 2: next = speed + accel * 4.0f * dt; break;                 // rocket
    }
    next = std::min(next, top);
    if (next > speed) trainer::A::SET_VEHICLE_FORWARD_SPEED(c.veh, next, false);
    wasHeld = true;
}
std::string HornModeName(int m) {
    switch (m) {
        case 1: return L("Kick", "Kick");
        case 2: return L("Rakete", "Rocket");
        default: return L("Sanft", "Smooth");
    }
}

// ---------------------------------------------------------------------- money
namespace W = proxy::wallet;
const std::int64_t kQuick[] = {1000, 5000, 10000, 20000, 100000, 1000000, 10000000, 100000000, 999999999};
int g_account = 0, g_quick = 2;
std::int64_t g_amount = 10000;
std::int64_t g_bankLimit = 0;  // the most BuckMe took so far when the account said "full" (0: not seen yet)
void NoteBankFull(std::int64_t level) {
    if (level > 0 && level != g_bankLimit) {
        g_bankLimit = level;
        Log("money: BuckMe limit right now " + std::to_string(level));
    }
}
bool g_lockCash = false, g_lockBank = false;
std::int64_t g_lockCashAt = 0, g_lockBankAt = 0;
std::int64_t g_bal[4] = {};
bool g_balOk = false;
std::uint32_t g_balAt = 0, g_lockAt = 0;
struct MoneyJob {
    int kind = 0;  // 1 wallet payment, 2 BuckMe deposit
    std::int64_t before = 0;
    std::uint32_t until = 0, next = 0;
    bool quiet = false;
};
MoneyJob g_job;

void RefreshBalances(bool force) {
    const std::uint32_t now = NowMs();
    if (!force && now - g_balAt < 1000) return;
    g_balAt = now;
    if (!W::Supported()) { g_balOk = false; return; }
    std::int64_t b[4] = {};
    g_balOk = W::Balances(b) == W::Result::Ok;
    if (g_balOk) std::memcpy(g_bal, b, sizeof(b));
}
bool MoneyReady(bool quiet) {
    std::string why;
    if (!W::Supported(&why)) {
        if (!quiet) Toast(L("Geld nicht verfügbar: ", "Money not available: ") + why);
        return false;
    }
    if (g_job.kind) {
        if (!quiet) Toast(L("Moment, die letzte Buchung läuft noch", "Wait, the last booking is still running"));
        return false;
    }
    std::uint32_t ch = 0;
    if (Who(ch) == -1) {
        if (!quiet) Toast(L("Geld geht nur als Jason oder Lucia", "Money works only as Jason or Lucia"));
        return false;
    }
    return true;
}
void Fail(W::Result r, bool quiet) {
    if (r == W::Result::Ok) return;
    if (!quiet) Log(std::string("money: refused: ") + W::Text(r, false));
    if (!quiet) Toast(W::Text(r, g_cfg.lang == 0));
}
void StartWalletPay(trainer::Trainer& t, std::int64_t amount, bool quiet) {
    std::int64_t before = 0, paid = 0;
    const W::Result r = W::PayWallet(t.Context().ped, amount, &before, &paid);
    if (r != W::Result::Ok) { Fail(r, quiet); return; }
    const std::uint32_t now = NowMs();
    g_job = MoneyJob{1, before, now + 1600, now + 100, quiet};
    if (!quiet && paid < amount) Toast(L("Bargeld ist auf $20.000 begrenzt: zahle ", "Cash is capped at $20,000: paying ") + Money(paid));
}
void StartBankPay(std::int64_t amount, bool quiet) {
    std::int64_t before = 0, fits = 0;
    const W::Result r = W::PayBank(amount, &before, &fits);
    if (r == W::Result::AccountFull) {
        NoteBankFull(before);
        if (!quiet) {
            Log("money: refused: BuckMe full at " + std::to_string(before));
            Toast(L("BuckMe ist voll: das Konto nimmt gerade höchstens ", "BuckMe is full: the account takes at most ") + Money(before) +
                  L(" (das Limit wächst mit der Story)", " right now (the limit grows with the story)"));
        }
        return;
    }
    if (r != W::Result::Ok) { Fail(r, quiet); return; }
    const std::uint32_t now = NowMs();
    g_job = MoneyJob{2, before, now + 3200, now + 100, quiet};
    if (fits < amount) NoteBankFull(before + fits);
    if (!quiet && fits < amount) Toast(L("Das Konto nimmt gerade nur ", "The account takes only ") + Money(fits) + L(" (Limit wächst mit der Story)", " right now (the limit grows with the story)"));
}
void AddMoney(trainer::Trainer& t, int account, std::int64_t amount, bool quiet) {
    if (amount < 1) { if (!quiet) Toast(L("Gib zuerst einen Betrag ein", "Enter an amount first")); return; }
    if (!MoneyReady(quiet)) return;
    if (account == 0) {
        if (W::PaySupported()) { StartWalletPay(t, amount, quiet); return; }
        std::int64_t b = 0, a = 0;
        const W::Result r = W::WriteWallet(false, amount, &b, &a);
        if (r == W::Result::Ok) { if (!quiet) Toast(L("Bargeld: ", "Cash: ") + Money(b) + "  →  " + Money(a)); RefreshBalances(true); }
        else Fail(r, quiet);
    } else {
        if (!W::BankPaySupported()) { if (!quiet) Toast(W::Text(W::Result::Unsupported, g_cfg.lang == 0)); return; }
        StartBankPay(amount, quiet);
    }
}
void SetMoney(trainer::Trainer& t, int account, std::int64_t target, bool quiet) {
    if (!MoneyReady(quiet)) return;
    RefreshBalances(true);
    if (!g_balOk) { if (!quiet) Toast(L("Kontostand nicht lesbar", "Balance not readable")); return; }
    if (account == 0) {
        target = std::clamp<std::int64_t>(target, 0, W::kWalletCap);
        const std::int64_t cur = g_bal[0];
        if (target == cur) { if (!quiet) Toast(L("Bargeld ist schon ", "Cash is already ") + Money(cur)); return; }
        if (target > cur && W::PaySupported()) { StartWalletPay(t, target - cur, quiet); return; }
        if (target < 1) { if (!quiet) Toast(L("Bargeld geht nicht auf $0 (mindestens $1)", "Cash cannot go to $0 (at least $1)")); return; }
        std::int64_t b = 0, a = 0;
        const W::Result r = W::WriteWallet(true, target, &b, &a);
        if (r == W::Result::Ok) {
            Log("money: cash set " + std::to_string(b) + " -> " + std::to_string(a));
            if (!quiet) {
                Toast(L("Bargeld: ", "Cash: ") + Money(b) + "  →  " + Money(a));
                if (a < b) Toast(L("Die Geldanzeige des Spiels springt erst beim nächsten Einkauf um: gebucht ist es schon", "The game's money display only changes at your next purchase: it's booked already"));
            }
            RefreshBalances(true);
        }
        else Fail(r, quiet);
    } else {
        target = std::min<std::int64_t>(target, W::kBankCap);
        const std::int64_t cur = g_bal[1];
        if (target == cur) { if (!quiet) Toast(L("BuckMe ist schon ", "BuckMe is already ") + Money(cur)); return; }
        if (target < cur) { Fail(W::Result::WouldLower, quiet); return; }
        if (!W::BankPaySupported()) { if (!quiet) Toast(W::Text(W::Result::Unsupported, g_cfg.lang == 0)); return; }
        StartBankPay(target - cur, quiet);
    }
}
void StepMoney(trainer::Trainer& t) {
    const std::uint32_t now = NowMs();
    if (g_job.kind && now >= g_job.next) {
        g_job.next = now + 100;
        std::int64_t v = -1;
        bool ok = false;
        if (g_job.kind == 1) {
            ok = W::CashOf(t.Context().ped, &v) == W::Result::Ok;
        } else {
            std::int64_t b[4] = {};
            ok = W::Balances(b) == W::Result::Ok;
            v = b[1];
        }
        if (ok && v > g_job.before) {
            if (g_job.kind == 1) W::PostHud();
            if (!g_job.quiet) Toast((g_job.kind == 1 ? L("Bargeld: ", "Cash: ") : "BuckMe: ") + Money(g_job.before) + "  →  " + Money(v));
            Log("money: " + std::string(g_job.kind == 1 ? "cash " : "BuckMe ") + std::to_string(g_job.before) + " -> " + std::to_string(v));
            g_job.kind = 0;
            RefreshBalances(true);
        } else if (now > g_job.until) {
            if (!g_job.quiet) Toast(L("Gebucht, aber der Stand hat sich noch nicht geändert", "Booked, but the balance has not changed yet"));
            g_job.kind = 0;
        }
    }
    // Locks: keep cash / BuckMe at least at the locked amount.
    if ((g_lockCash || g_lockBank) && !g_job.kind && now - g_lockAt > 2000) {
        g_lockAt = now;
        RefreshBalances(true);
        if (!g_balOk) return;
        if (g_lockCash && g_bal[0] < g_lockCashAt) SetMoney(t, 0, g_lockCashAt, true);
        else if (g_lockBank && g_bal[1] < g_lockBankAt) AddMoney(t, 1, g_lockBankAt - g_bal[1], true);
    }
}

// Free Shopping: whatever a shop takes is paid straight back through the game's own transactions (the same payments as
// "Add amount"). Cash is kept at the game's $20,000 cap and BuckMe filled to what the account holds, so a purchase goes
// through even from $0 and costs nothing. What it can't do: the game's own checks stay, so a price charged to BuckMe
// needs a BuckMe account with room for it (its limit grows with the story).
std::uint32_t g_freeAt = 0, g_freeWaitUntil = 0;
std::int64_t g_freeFullBal = -1;            // BuckMe when the account last said it is full (or refused)
W::Result g_freeBank = W::Result::Ok;      // the account's last answer, for the status row
bool g_freeBankAsked = false;
void FreeShopReset() {
    g_freeAt = g_freeWaitUntil = 0;
    g_freeFullBal = -1;
    g_freeBank = W::Result::Ok;
    g_freeBankAsked = false;
}
void StepFreeShop(trainer::Trainer& t) {
    const std::uint32_t now = NowMs();
    if (!g_cfg.freeShop || g_job.kind || now - g_freeAt < 700) return;
    g_freeAt = now;
    if (!MoneyReady(true)) return;
    RefreshBalances(true);
    if (!g_balOk) return;
    // the pocket first: a shop takes cash for small prices
    if (g_bal[0] < W::kWalletCap) {
        SetMoney(t, 0, W::kWalletCap, true);
        return;
    }
    if (!W::BankPaySupported() || g_bal[1] >= W::kBankCap) return;
    // BuckMe: pay back what was spent at once; while the account is full, ask again only once a minute (its limit grows
    // with the story), and after a "not ready" in a few seconds.
    const bool spent = g_freeFullBal >= 0 && g_bal[1] < g_freeFullBal;
    if (!spent && static_cast<std::int32_t>(now - g_freeWaitUntil) < 0) return;
    std::int64_t before = 0, fits = 0;
    const std::int64_t ask = W::kBankCap - g_bal[1];
    g_freeBank = W::PayBank(ask, &before, &fits);
    g_freeBankAsked = true;
    switch (g_freeBank) {
        case W::Result::Ok:
            g_job = MoneyJob{2, before, now + 3200, now + 100, true};
            g_freeFullBal = before + fits;
            if (fits < ask) NoteBankFull(before + fits);
            g_freeWaitUntil = now + 60000;
            break;
        case W::Result::AccountFull:
            NoteBankFull(g_bal[1]);
            g_freeFullBal = g_bal[1];
            g_freeWaitUntil = now + 60000;
            break;
        case W::Result::Refused:
        case W::Result::AtLimit:
            g_freeFullBal = g_bal[1];
            g_freeWaitUntil = now + 60000;
            break;
        default:
            g_freeWaitUntil = now + 5000;
            break;
    }
}
// A booking by hand (0 add, 1 set exactly, 2 take off) on the chosen account. Free Shopping and a lock below the new
// amount would undo it within a second, so they go off first; the game's own limits are said before anything is booked.
void ManualMoney(trainer::Trainer& t, int kind) {
    const int acc = g_account == 1 ? 1 : 0;
    const std::int64_t amount = g_amount;
    Log(std::string("money: by hand: ") + (kind == 0 ? "add " : kind == 1 ? "set " : "take ") + (acc ? "BuckMe " : "cash ") + std::to_string(amount));
    if (amount < 1 && kind != 1) { Toast(L("Gib zuerst einen Betrag ein", "Enter an amount first")); return; }
    if (acc == 1 && kind == 2) {
        Toast(L("BuckMe kann das Menü nur erhöhen: Geld geht dort nur durch Ausgeben oder Überweisen weg",
                "The menu can only raise BuckMe: money leaves it only by spending or transferring"));
        return;
    }
    if (g_cfg.freeShop) {
        if (kind == 0) { Toast(L("Free Shopping hält dein Geld schon auf dem Höchststand", "Free Shopping already keeps your money at the top")); return; }
        g_cfg.freeShop = false;
        FreeShopReset();
        SaveConfig();
        Toast(L("Free Shopping ausgeschaltet: es hätte deinen Betrag sofort wieder aufgefüllt", "Free Shopping switched off: it would have topped your amount up again at once"));
        if (g_job.kind) { Toast(L("Drück gleich nochmal: seine letzte Buchung läuft noch", "Press again in a moment: its last booking is still running")); return; }
    }
    if (!MoneyReady(false)) return;
    RefreshBalances(true);
    if (!g_balOk) { Toast(L("Kontostand nicht lesbar", "Balance not readable")); return; }
    const std::int64_t cur = g_bal[acc];
    std::int64_t target = kind == 0 ? cur + amount : kind == 1 ? amount : cur - amount;
    bool& lock = acc ? g_lockBank : g_lockCash;
    const std::int64_t lockAt = acc ? g_lockBankAt : g_lockCashAt;
    if (lock && target < lockAt) {
        lock = false;
        Toast(acc ? L("BuckMe-Sperre ausgeschaltet", "BuckMe lock switched off") : L("Bargeld-Sperre ausgeschaltet", "Cash lock switched off"));
    }
    if (acc == 0) {
        if (target > W::kWalletCap) {
            if (cur >= W::kWalletCap) { Toast(L("Bargeld ist schon voll: das Spiel erlaubt höchstens $20.000", "Cash is already full: the game allows at most $20,000")); return; }
            Toast(L("Bargeld geht nur bis $20.000 (Grenze des Spiels): setze $20.000", "Cash only goes up to $20,000 (the game's limit): setting $20,000"));
            target = W::kWalletCap;
        }
        if (target < 1) {
            if (cur <= 1) { Toast(L("Weniger als $1 geht nicht: das Spiel löscht sonst den Bargeld-Eintrag", "Less than $1 isn't possible: the game would delete the cash entry")); return; }
            Toast(L("Weniger als $1 geht nicht: setze $1", "Less than $1 isn't possible: setting $1"));
            target = 1;
        }
        SetMoney(t, 0, target, false);
        return;
    }
    if (target < cur) { Fail(W::Result::WouldLower, false); return; }
    if (g_bankLimit && cur >= g_bankLimit && target > cur) {
        Log("money: refused: BuckMe at its limit " + std::to_string(g_bankLimit));
        Toast(L("BuckMe ist an seinem Limit (", "BuckMe is at its limit (") + Money(g_bankLimit) + L("). Das Limit wächst mit der Story", "). The limit grows with the story"));
        return;
    }
    SetMoney(t, 1, target, false);
}
std::string FreeShopBankText() {
    if (!g_balOk) return "—";
    if (!g_cfg.freeShop || !g_freeBankAsked) return Money(g_bal[1]);
    switch (g_freeBank) {
        case W::Result::Refused: return g_bal[1] > 0 ? Money(g_bal[1]) + L("  (nimmt nichts an)", "  (takes nothing)") : std::string(L("noch kein Konto", "no account yet"));
        case W::Result::AccountFull:
        case W::Result::AtLimit:
        case W::Result::Ok: return Money(g_bal[1]) + L("  (voll)", "  (full)");
        default: return Money(g_bal[1]);
    }
}

// ---------------------------------------------------------------------- outfits (from CocoGameOver Menu)
constexpr int kOutfitSlots = 6;
std::uint32_t g_outfits[2][kOutfitSlots] = {};
bool OutfitNatives() { return Has("_SET_PERSCHAR_OUTFIT") && Has("_GET_PERSCHAR_OUTFIT") && Has("VI_GET_PLAYER_CHARACTER_HASH") && Has("GET_PLAYER_INDEX"); }
void LoadOutfits() {
    std::FILE* f = std::fopen((g_dataDir + "proxy_outfits.ini").c_str(), "rb");
    if (!f) return;
    char line[128];
    while (std::fgets(line, sizeof(line), f)) {
        char who[16] = {};
        int slot = 0;
        unsigned hash = 0;
        if (std::sscanf(line, "%15[a-z]%d=%x", who, &slot, &hash) == 3 && slot >= 1 && slot <= kOutfitSlots) {
            const int w = !std::strcmp(who, "jason") ? 0 : !std::strcmp(who, "lucia") ? 1 : -1;
            if (w >= 0) g_outfits[w][slot - 1] = hash;
        }
    }
    std::fclose(f);
}
void SaveOutfits() {
    std::FILE* f = std::fopen((g_dataDir + "proxy_outfits.ini").c_str(), "wb");
    if (!f) return;
    std::fprintf(f, "# Proxy Menu: saved outfits (hash of the whole outfit)\r\n");
    for (int w = 0; w < 2; ++w)
        for (int i = 0; i < kOutfitSlots; ++i)
            if (g_outfits[w][i]) std::fprintf(f, "%s%d=0x%08X\r\n", w == 0 ? "jason" : "lucia", i + 1, g_outfits[w][i]);
    std::fclose(f);
}
void WearOutfit(std::uint32_t outfit) {
    std::uint32_t ch = 0;
    if (Who(ch) < 0) { Toast(L("Nur als Jason oder Lucia", "Only as Jason or Lucia")); return; }
    if (!outfit) { Toast(L("Dieser Platz ist leer", "That slot is empty")); return; }
    trainer::A::_SET_PERSCHAR_OUTFIT(ch, outfit);
    char b[96];
    std::snprintf(b, sizeof(b), L("Outfit angezogen (0x%08X)", "Outfit on (0x%08X)"), outfit);
    Toast(b);
}

// ---------------------------------------------------------------------- saved places
void TeleportTo(trainer::Trainer& t, float x, float y, float z, float heading) {
    trainer::Feature* fx = t.Find("tp.x");
    trainer::Feature* fy = t.Find("tp.y");
    trainer::Feature* fz = t.Find("tp.z");
    if (!fx || !fy || !fz || !t.Find("tp.go") || !t.Usable(*t.Find("tp.go"))) { Toast(L("Teleport nicht verfügbar", "Teleport not available")); return; }
    fx->f = x, fy->f = y, fz->f = z;
    t.Activate("tp.go");
    if (Has("SET_ENTITY_HEADING") && trainer::Valid(t.Context().ped)) trainer::A::SET_ENTITY_HEADING(t.Context().Target(), heading);
}

// ---------------------------------------------------------------------- confirmation
// What can't be undone asks for a second ENTER within 3 s.
bool Confirm(const std::string& key, const std::string& what) {
    static std::string last;
    static std::uint32_t at = 0;
    const std::uint32_t now = NowMs();
    if (last == key && now - at < 3000) {
        last.clear();
        return true;
    }
    last = key;
    at = now;
    Toast(L("Nochmal ENTER zum Bestätigen: ", "Press ENTER again to confirm: ") + what);
    return false;
}

// ---------------------------------------------------------------------- teleport onto the ground
// The places below come without a height. Landing the way Kerosene's teleport does (MIT, ACDevkit and the Kerosene
// contributors): the player is held over the spot near the ground's height range (the game streams collision around
// the player, so not 800 m up), the collision there is requested each frame and the ground is probed from 1000 m
// down; once the answer holds for a quarter second the player lands on it. While nothing answers the hold height
// changes (140, 8, 280, 450, 650, 850 m); if the ground never comes, the player goes back where they were.
struct Landing {
    bool on = false, inVeh = false, useHeading = false, have = false;
    float x = 0, y = 0, heading = 0, cand = 0;
    std::string label;
    Ref who{};
    Vec3 start{};
    std::uint32_t t0 = 0, holdAt = 0, settleSince = 0;
    int hold = 0;
};
Landing g_land;
constexpr float kHolds[] = {140.0f, 8.0f, 280.0f, 450.0f, 650.0f, 850.0f};

bool GroundAt(float x, float y, float* z) {
    if (!Has("GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD")) return false;
    alignas(16) float found[4] = {};
    alignas(16) float normal[4] = {};
    if (!trainer::A::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(trainer::V(x, y, 1000.0f), shvi_p2u(found), shvi_p2u(normal))) return false;
    *z = found[0];
    return std::isfinite(*z) && *z > -60.0f && *z < 1500.0f;
}
void PutAt(const Ref& e, float x, float y, float z) { trainer::A::SET_ENTITY_COORDS(e, trainer::V(x, y, z), true, false, false, false, -1.0f); }
void FreezeE(const Ref& e, bool on) {
    if (trainer::Valid(e) && Has("FREEZE_ENTITY_POSITION")) trainer::A::FREEZE_ENTITY_POSITION(e, on);
}

// z == 0: find the ground there.
void GoTo(trainer::Trainer& t, float x, float y, float z, const std::string& label, float heading = 0.0f, bool useHeading = false) {
    const trainer::Ctx& c = t.Context();
    if (!trainer::Valid(c.ped) || !Has("SET_ENTITY_COORDS") || !Has("GET_ENTITY_COORDS")) {
        Toast(L("Teleport nicht verfügbar", "Teleport not available"));
        return;
    }
    if (g_land.on) FreezeE(g_land.who, false);
    const Ref e = c.Target();
    if (z != 0.0f) {
        g_land.on = false;
        PutAt(e, x, y, z);
        if (useHeading && Has("SET_ENTITY_HEADING")) trainer::A::SET_ENTITY_HEADING(e, heading);
        if (!label.empty()) Toast(label);
        return;
    }
    Landing l;
    l.on = true, l.x = x, l.y = y, l.heading = heading, l.useHeading = useHeading, l.label = label, l.who = e, l.inVeh = c.inVehicle;
    l.start = trainer::A::GET_ENTITY_COORDS(e, false);
    l.t0 = l.holdAt = NowMs();
    g_land = l;
    FreezeE(e, true);
    PutAt(e, x, y, kHolds[0]);
    Toast(L("Teleport: ", "Teleport: ") + label + " ...");
}
void StepLanding(std::uint32_t now) {
    Landing& l = g_land;
    if (!l.on) return;
    if (!trainer::Valid(l.who) || (Has("DOES_ENTITY_EXIST") && !trainer::A::DOES_ENTITY_EXIST(l.who))) {
        l.on = false;
        return;
    }
    if (Has("REQUEST_COLLISION_AT_COORD")) trainer::A::REQUEST_COLLISION_AT_COORD(trainer::V(l.x, l.y, kHolds[l.hold]));
    float z = 0.0f;
    if (GroundAt(l.x, l.y, &z)) {
        if (!l.have || std::fabs(z - l.cand) > 0.3f) {
            l.have = true;
            l.cand = z;
            l.settleSince = now;
        } else if (now - l.settleSince >= 250) {
            PutAt(l.who, l.x, l.y, l.cand + (l.inVeh ? 0.8f : 1.0f));
            FreezeE(l.who, false);
            if (l.useHeading && Has("SET_ENTITY_HEADING")) trainer::A::SET_ENTITY_HEADING(l.who, l.heading);
            if (l.inVeh && Has("SET_VEHICLE_ON_GROUND_PROPERLY")) trainer::A::SET_VEHICLE_ON_GROUND_PROPERLY(l.who, true, 0, false);
            char b[160];
            std::snprintf(b, sizeof(b), "teleport: %s: ground %.1f found in %u ms (held at %.0f m)", l.label.c_str(), l.cand, now - l.t0, kHolds[l.hold]);
            Log(b);
            Toast(l.label);
            l.on = false;
            return;
        }
    } else l.have = false;
    if (now - l.t0 > 10000) {
        PutAt(l.who, l.start.x, l.start.y, l.start.z);
        FreezeE(l.who, false);
        Log("teleport: " + l.label + ": no ground after 10 s, back where the player was");
        Toast(L("Der Boden dort hat nicht geladen: zurück zum Start", "The ground there did not load: back where you were"));
        l.on = false;
        return;
    }
    if (!l.have && now - l.holdAt > 800) {
        l.hold = (l.hold + 1) % static_cast<int>(std::size(kHolds));
        l.holdAt = now;
        PutAt(l.who, l.x, l.y, kHolds[l.hold]);
    }
}

// ---------------------------------------------------------------------- places
// Positions: "GTA VI Landmarks Data" (CC BY 4.0) by gtadb.org and contributors, https://map.gtadb.org, as Kerosene ships
// them (data/locations.txt). Community-placed and approximate: the teleport lands on the ground next to them.
enum PlaceCat { PcAir, PcMil, PcPolice, PcFun, PcNight, PcCount };
struct Spot {
    int cat;
    const char* name;
    const char* area;
    float x, y;
    bool unconfirmed;
};
const Spot kSpots[] = {
    {PcAir, "Vice City International Airport", "Landebahn / Runway", -2860.3f, -273.3f, false},
    {PcAir, "VCIA Control Tower", "Vice City International Airport", -2382.9f, -775.3f, false},
    {PcAir, "Allied Air Hangar", "Vice City International Airport", -2147.0f, -475.7f, false},
    {PcAir, "Henry J Edwards Airport", "Watson Bay", -5905.5f, -2468.1f, false},
    {PcAir, "Wild Hog Airfield", "Port Gellhorn", -7335.1f, 3252.5f, false},
    {PcAir, "Sundown Private Airfield", "Waning Sands", -817.3f, 4359.7f, false},
    {PcAir, "Airfield", "Kelly County", -4257.0f, 5549.9f, false},
    {PcAir, "Airfield", "Mariana County", -4106.5f, -2917.1f, false},
    {PcAir, "Southpoint Airfield", "Mariana County", -2776.2f, -4421.3f, true},
    {PcMil, "Mile Zero Air Station", "Goose Key", -6956.5f, -6402.9f, false},
    {PcMil, "Wild Hog Point Radar Base", "Port Gellhorn", -7514.5f, 3241.3f, false},
    {PcMil, "Air Force Radar Station", "Maroon Key", -4276.9f, -6805.3f, true},
    {PcMil, "National Coast Guard", "Vice-Dale County", 1094.9f, -23.8f, false},
    {PcMil, "National Coast Guard", "Kelly County", -7555.3f, 1948.4f, false},
    {PcMil, "Presidential Bunker", "Sharktooth Island", 131.8f, 5297.0f, true},
    {PcMil, "Abandoned Radar Station", "Leonida", -2635.5f, -4168.6f, false},
    {PcMil, "Leonida State Prison", "Kelly County", -5045.4f, 1822.2f, false},
    {PcPolice, "Vice City Police Department", "Tequesta", -1252.6f, -1412.4f, false},
    {PcPolice, "Vice Beach Police Department", "Ocean Beach", 1494.9f, 400.2f, false},
    {PcPolice, "Capri Police Station", "Capri", -7041.9f, 192.6f, false},
    {PcPolice, "Vice City Hospital", "Rockridge", -1052.9f, 912.1f, true},
    {PcPolice, "St. Vitus Medical Center", "Vice City", 1036.6f, 2105.6f, false},
    {PcPolice, "Capri Regional Medical Center", "Capri", -6876.5f, -123.4f, false},
    {PcFun, "Vice City Casino", "Vice-Dale County", -173.1f, 3108.8f, false},
    {PcFun, "Vice City Oceanarium", "Catalan Key", 0.3f, -1754.0f, false},
    {PcFun, "Sahara Arena", "Shoreline", -306.9f, 451.0f, false},
    {PcFun, "Vice City Sign", "Vice City International Airport", -3767.2f, -462.0f, false},
    {PcFun, "Allied Crystal Stadium", "Ambrosia", -2735.3f, 4693.6f, false},
    {PcFun, "Capri City Jackals Stadium", "Capri", -6409.2f, -210.7f, false},
    {PcFun, "Gellhorn International Raceway", "Port Gellhorn", -6733.3f, 2325.4f, false},
    {PcFun, "Boone Speedway", "Hamlet", -3097.1f, -3362.1f, false},
    {PcFun, "Thrillbilly Mud Club", "Kelly County", -4006.6f, 4756.3f, false},
    {PcFun, "Evergreen Mall", "Waning Sands", -333.5f, 4052.1f, false},
    {PcFun, "Vice Museum of Art", "Washington Beach", 1792.0f, 1474.0f, false},
    {PcFun, "Mount Kalaga Visitor Center", "Lummox County", -3233.6f, 6844.6f, false},
    {PcFun, "Spaceship House", "Leonida", -5680.6f, 6857.6f, true},
    {PcFun, "Underwater Ruins", "Leonida", 529.7f, -2650.1f, true},
    {PcNight, "The Shore Club", "Bayside", -390.0f, 1066.8f, false},
    {PcNight, "NINE1NINE", "Downtown", -679.5f, 482.7f, false},
    {PcNight, "The Vault", "Downtown", -774.3f, 467.3f, false},
    {PcNight, "V-Rock Café", "Shoreline", -106.1f, -9.6f, false},
    {PcNight, "Elements Bar & Lounge", "Ocean Beach", 1685.4f, 402.2f, false},
    {PcNight, "Laurie's Cocktail Lounge", "Ocean Beach", 1626.8f, 1367.8f, false},
    {PcNight, "Hoodwinks Bar", "Salton", -645.0f, 1173.4f, true},
    {PcNight, "Merlin's Palace Casino", "Balsero", -2447.2f, 385.5f, false},
};
const char* PlaceCatName(int c) {
    switch (c) {
        case PcAir: return L("Flughäfen & Flugplätze", "Airports & airfields");
        case PcMil: return L("Militär & Sperrgebiete", "Military & restricted");
        case PcPolice: return L("Polizei & Krankenhäuser", "Police & hospitals");
        case PcFun: return L("Wahrzeichen & Freizeit", "Landmarks & leisure");
        case PcNight: return L("Nachtleben & Clubs", "Nightlife & clubs");
        default: return "?";
    }
}

// Workshops (the places marked enterable in the same data; the ones it does not mark are flagged). Which class goes
// where is a recommendation from the shops' names, not something the game states.
struct Workshop {
    const char* name;
    const char* area;
    float x, y;
    const char* forDe;
    const char* forEn;
    bool unconfirmed;
};
const Workshop kWorkshops[] = {
    {"Euroform Automotive", "Little Cuba, Vice City", -1164.0f, -119.0f, "Sport- und Supersportwagen, Coupés", "Sports and super cars, coupes", false},
    {"Stockyard Speedshop", "Stockyard, Vice City", -241.5f, 1953.8f, "Muscle-Cars und Klassiker", "Muscle cars and classics", false},
    {"Lowballers Customs", "Balsero, Vice City", -2243.9f, 287.8f, "Lowrider, Kompaktwagen, Limousinen", "Lowriders, compacts, sedans", false},
    {"Rideout Customs", "Crosstown, Vice City", -870.0f, 972.5f, "SUVs, Pickups, Geländewagen, Transporter", "SUVs, pickups, off-road, vans", false},
    {"Paradise Garage", "Watson Bay", -4088.0f, -2424.2f, "Allrounder im Westen", "All-rounder in the west", false},
    {"Motorcycle Customs", "Southside, Vice City", -2064.1f, -2109.7f, "Motorräder", "Motorcycles", true},
    {"Chip's Body Shop", "Key Lento", -2975.6f, -6461.5f, "Werkstatt in den Keys", "Workshop in the Keys", true},
    {"Qwick-Fix Autocare", "Port Gellhorn", -6279.7f, 4255.8f, "Werkstatt im Norden", "Workshop in the north", true},
};
int WorkshopForClass(const char* en) {
    if (!en) return -1;
    auto is = [en](const char* c) { return !std::strcmp(en, c); };
    if (is("Super") || is("Sport") || is("Coupe")) return 0;
    if (is("Muscle") || is("Sport classic")) return 1;
    if (is("Compact") || is("Sedan")) return 2;
    if (is("SUV") || is("Off road") || is("Pickup") || is("Van") || is("Utility") || is("Commercial")) return 3;
    if (is("Motorcycle") || is("Cycle")) return 5;
    return -1;
}
int NearestWorkshop(const Vec3& me) {
    int best = 0;
    float bd = 1e30f;
    for (int i = 0; i < static_cast<int>(std::size(kWorkshops)); ++i) {
        const float d = trainer::Dist2(me, trainer::V(kWorkshops[i].x, kWorkshops[i].y, me.z));
        if (d < bd) bd = d, best = i;
    }
    return best;
}
const trainer::ModelName* ModelInfoOf(const Ref& v) {
    if (!trainer::Valid(v) || !Has("GET_ENTITY_MODEL")) return nullptr;
    const std::uint64_t key = trainer::ModelOf(v);
    for (const trainer::ModelName& m : trainer::kVehicleModels)
        if (m.key == key) return &m;
    return nullptr;
}
// The car the player sits in, else the last one the menu spawned if it is close.
Ref MyCar(trainer::Trainer& t, float maxDist = 25.0f) {
    const trainer::Ctx& c = t.Context();
    if (c.inVehicle && trainer::Valid(c.veh)) return c.veh;
    if (trainer::Valid(g_lastCar) && trainer::Valid(c.ped) && Has("GET_ENTITY_COORDS") &&
        (!Has("DOES_ENTITY_EXIST") || trainer::A::DOES_ENTITY_EXIST(g_lastCar)) &&
        trainer::Dist2(trainer::A::GET_ENTITY_COORDS(g_lastCar, false), trainer::A::GET_ENTITY_COORDS(c.ped, true)) < maxDist * maxDist)
        return g_lastCar;
    return Ref{};
}
// The best workshop for the car the player is in (-1 when on foot), and why.
int BestWorkshop(trainer::Trainer& t, std::string* why) {
    const trainer::Ctx& c = t.Context();
    if (!c.inVehicle) return -1;
    const trainer::ModelName* m = ModelInfoOf(c.veh);
    int w = m ? WorkshopForClass(m->group) : -1;
    if (w < 0 && Has("GET_ENTITY_COORDS")) {
        w = NearestWorkshop(trainer::A::GET_ENTITY_COORDS(c.veh, false));
        if (why) *why = L("die nächste", "the nearest");
    } else if (why && m) *why = ClassName(m->group);
    return w;
}
void GoWorkshop(trainer::Trainer& t, int i) {
    if (i < 0 || i >= static_cast<int>(std::size(kWorkshops))) return;
    const Workshop& w = kWorkshops[i];
    GoTo(t, w.x, w.y, 0.0f, std::string(w.name) + "  ·  " + w.area);
}

// ---------------------------------------------------------------------- trackers (workshop access)
// Why a spawned car can't go into a workshop: in GTA VI a tracker is a vehicle part like a rim, and it comes with the
// factory preset the car was built from (most sports and super cars, every police car, the military ones), and a
// workshop turns a tracked car away. Taken off the way Kerosene does it (src/trackers.cpp, MIT), which is how the
// game's own scripts do it at a Pay 'n' Spray: native 0xBAF45734DD937C4E (vehicle, item) with each tracker item and
// the slot name "tracker". The car is also marked as the player's and not stolen. Without Kerosene's part reader the
// result can't be read back, so the call is made again at +0.35 s, +1.5 s and +5 s (the game can fit it late).
constexpr std::uint32_t kTrackerSlot = 0x8C570222u;  // joaat("tracker")
// basic_tracker, integrated_tracker, advanced_tracker, military_tracker, and a fifth one VISE lists
constexpr std::uint32_t kTrackerItems[] = {0x8BC8BE8Du, 0x3A402C7Eu, 0xBCD8A25Fu, 0x6CFDDD3Eu, 0x2147F71Cu};
bool TrackerNative() { return Has("_0xBAF45734DD937C4E"); }
void StripTracker(const Ref& v) {
    if (!trainer::Valid(v) || (Has("DOES_ENTITY_EXIST") && !trainer::A::DOES_ENTITY_EXIST(v))) return;
    if (TrackerNative()) {
        for (std::uint32_t item : kTrackerItems) shvi::nativedb::_UNNAMED::_0xBAF45734DD937C4E(v, static_cast<std::int32_t>(item));
        shvi::nativedb::_UNNAMED::_0xBAF45734DD937C4E(v, static_cast<std::int32_t>(kTrackerSlot));
    }
    if (Has("SET_VEHICLE_IS_STOLEN")) trainer::A::SET_VEHICLE_IS_STOLEN(v, false);
    if (Has("SET_VEHICLE_HAS_BEEN_OWNED_BY_PLAYER")) trainer::A::SET_VEHICLE_HAS_BEEN_OWNED_BY_PLAYER(v, true);
}
struct TrackerJob {
    Ref v;
    int step;
    std::uint32_t at;
};
std::vector<TrackerJob> g_trackerJobs;
void QueueTracker(const Ref& v) {
    for (TrackerJob& j : g_trackerJobs)
        if (SameRef(j.v, v)) { j.step = 0, j.at = NowMs() + 120; return; }
    g_trackerJobs.push_back({v, 0, NowMs() + 120});  // a new car's parts are set up in its first frames
}
void StepTrackers(std::uint32_t now) {
    static const std::uint32_t kNext[] = {350, 1150, 3500};
    for (auto it = g_trackerJobs.begin(); it != g_trackerJobs.end();) {
        if (static_cast<std::int32_t>(now - it->at) < 0) { ++it; continue; }
        StripTracker(it->v);
        if (it->step >= static_cast<int>(std::size(kNext))) { it = g_trackerJobs.erase(it); continue; }
        it->at = now + kNext[it->step++];
        ++it;
    }
}
void FreeMyCar(trainer::Trainer& t) {
    const Ref v = MyCar(t);
    if (!trainer::Valid(v)) { Toast(L("Setz dich in das Auto (oder stell dich daneben)", "Get in the car (or stand next to it)")); return; }
    if (!TrackerNative()) { Toast(L("Diese Spielversion hat den Peilsender-Aufruf nicht", "This game build lacks the tracker call")); return; }
    QueueTracker(v);
    Toast(L("Peilsender entfernt, Auto gehört jetzt dir: ab in die Werkstatt", "Tracker removed, the car is yours now: off to the workshop"));
}

// ---------------------------------------------------------------------- flip
bool FlipVehicle(const Ref& v) {
    if (!trainer::Valid(v) || !Has("SET_VEHICLE_ON_GROUND_PROPERLY")) return false;
    if (Has("GET_ENTITY_COORDS") && Has("SET_ENTITY_COORDS")) {
        const Vec3 p = trainer::A::GET_ENTITY_COORDS(v, false);
        PutAt(v, p.x, p.y, p.z + 1.0f);
    }
    if (Has("GET_ENTITY_HEADING") && Has("SET_ENTITY_HEADING")) trainer::A::SET_ENTITY_HEADING(v, trainer::A::GET_ENTITY_HEADING(v));
    trainer::A::SET_VEHICLE_ON_GROUND_PROPERLY(v, true, 0, false);
    if (Has("SET_ENTITY_VELOCITY")) trainer::A::SET_ENTITY_VELOCITY(v, trainer::V(0, 0, 0));
    return true;
}
void FlipMyCar(trainer::Trainer& t) {
    const Ref v = MyCar(t);
    if (!trainer::Valid(v)) Toast(L("Kein Auto: setz dich rein oder stell dich daneben", "No car: get in or stand next to it"));
    else if (FlipVehicle(v)) Toast(L("Auto steht wieder auf den Rädern", "Car is back on its wheels"));
    else Toast(L("Umdrehen geht in dieser Spielversion nicht", "Flipping is not available in this game build"));
}
// Auto-flip: a car that lies on its roof or side and barely moves for 1.2 s is put back on its wheels.
void StepAutoFlip(trainer::Trainer& t, std::uint32_t now) {
    static std::uint32_t since = 0, last = 0;
    const trainer::Ctx& c = t.Context();
    if (!g_cfg.autoFlip || !c.inVehicle || !Has("IS_ENTITY_UPSIDEDOWN")) { since = 0; return; }
    const bool tipped = trainer::A::IS_ENTITY_UPSIDEDOWN(c.veh) ||
                        (Has("GET_ENTITY_UPRIGHT_VALUE") && trainer::A::GET_ENTITY_UPRIGHT_VALUE(c.veh) < 0.25f);
    const bool slow = !Has("GET_ENTITY_SPEED") || trainer::A::GET_ENTITY_SPEED(c.veh) < 3.0f;
    if (!tipped || !slow) { since = 0; return; }
    if (!since) since = now;
    if (now - since >= 1200 && now - last > 2500) {
        last = now;
        since = 0;
        if (FlipVehicle(c.veh)) Toast(L("Auto-Flip: wieder auf den Rädern", "Auto-flip: back on its wheels"));
    }
}

// ---------------------------------------------------------------------- mission helpers
bool g_missionMode = false;
std::vector<std::pair<std::string, bool>> g_missionSaved;
void SetMissionMode(trainer::Trainer& t) {
    static const char* kIds[] = {"player.god", "player.neverwanted", "weapon.infclip", "veh.god", "player.stamina", "veh.autorepair"};
    if (g_missionMode) {
        g_missionSaved.clear();
        int n = 0;
        for (const char* id : kIds) {
            trainer::Feature* f = t.Find(id);
            if (!f || !t.Usable(*f) || f->kind != trainer::Kind::Toggle) continue;
            g_missionSaved.emplace_back(id, f->on);
            if (!f->on) { f->on = true; t.Activate(*f); }
            ++n;
        }
        Toast(n ? L("Missions-Modus AN: Godmode, nie gesucht, unendlich Munition, Auto unzerstörbar", "Mission mode ON: god mode, never wanted, infinite ammo, indestructible car")
                : L("Missions-Modus: keine der Optionen ist verfügbar", "Mission mode: none of its options is available"));
    } else {
        for (const auto& s : g_missionSaved)
            if (trainer::Feature* f = t.Find(s.first.c_str()); f && f->on != s.second) { f->on = s.second; t.Activate(*f); }
        g_missionSaved.clear();
        Toast(L("Missions-Modus AUS (vorherige Einstellungen zurück)", "Mission mode OFF (previous settings back)"));
    }
}
void TakeDownAttackers(trainer::Trainer& t) {
    if (!Has("IS_PED_IN_COMBAT") || !Has("SET_ENTITY_HEALTH")) { Toast(L("In dieser Spielversion nicht verfügbar", "Not available in this game build")); return; }
    const Ref me = t.Context().ped;
    int n = 0;
    for (const Ref& p : t.NearbyPeds(150.0f)) {
        if (Has("IS_ENTITY_DEAD") && trainer::A::IS_ENTITY_DEAD(p)) continue;
        if (!trainer::A::IS_PED_IN_COMBAT(p, me)) continue;
        trainer::A::SET_ENTITY_HEALTH(p, 0, Ref{}, false, false);
        ++n;
    }
    Toast(n ? std::to_string(n) + L(" Angreifer ausgeschaltet", " attackers taken down") : std::string(L("Niemand greift dich gerade an", "Nobody is attacking you right now")));
}

// ---------------------------------------------------------------------- story tools (through ViceHook)
// Passing a mission, jumping to a chapter and the rest work on the game's story flow (its runner, controller and
// content objects in the script heaps). ViceHook (github.com/0x000NULL/vicehook, MIT, Copyright (c) 2026 Ethan
// Aldrich) has the tested code for that and exports it (flowRun, getFlowState, getFlowActiveNodes). When ViceHook is
// installed next to ScriptHook VI, these rows use it; without it they say so. What ViceHook says about it applies:
// build 1.0.2.1 only; pass and jump only in free roam (the game pauses the runner while a mission runs, so a mission
// in progress can't be skipped); a jump makes real autosaves; nothing can be undone.
namespace story {
struct StoryNode {
    int chapter, order;
    std::uint32_t node;
    const char* title;
    const char* id;
    char kind;  // S story, C contact, P character, T task
    bool selfStart;
};
#include "proxy_story_table.inc"

struct VhFlow {
    int running, ticking, busy;  // BOOL
    int activeNodes;
};
struct Vh {
    using RunFn = int (*)(const char*, char*, int);
    using StateFn = int (*)(VhFlow*);
    using ActiveFn = int (*)(std::uint32_t*, int);
    RunFn run = nullptr;
    StateFn state = nullptr;
    ActiveFn active = nullptr;
    std::uint32_t lookedAt = 0;
    bool Ready() {
#if defined(SHVI_PLATFORM_WIN64)
        if (run) return true;
        const std::uint32_t now = NowMs();
        if (lookedAt && now - lookedAt < 5000) return false;
        lookedAt = now;
        HMODULE m = GetModuleHandleW(L"ViceHook.dll");
        if (!m) return false;
        run = reinterpret_cast<RunFn>(GetProcAddress(m, "flowRun"));
        state = reinterpret_cast<StateFn>(GetProcAddress(m, "getFlowState"));
        active = reinterpret_cast<ActiveFn>(GetProcAddress(m, "getFlowActiveNodes"));
        Log(run ? "story: ViceHook found, story tools on" : "story: ViceHook.dll is loaded but has no flowRun (too old?)");
        return run != nullptr;
#else
        return false;
#endif
    }
};
Vh g_vh;
VhFlow g_flow{};
bool g_flowOk = false;
std::vector<std::uint32_t> g_active;
std::uint32_t g_flowAt = 0;
struct Req {
    std::string line, what;
    std::uint32_t notBefore, until;
    bool afterJump;
};
std::deque<Req> g_q;

bool IsActive(std::uint32_t node) { return std::find(g_active.begin(), g_active.end(), node) != g_active.end(); }
void Poll(bool force) {
    const std::uint32_t now = NowMs();
    if (!g_vh.Ready() || (!force && now - g_flowAt < 600)) return;
    g_flowAt = now;
    VhFlow f{};
    g_flowOk = g_vh.state && g_vh.state(&f) != 0;
    if (g_flowOk) g_flow = f;
    if (g_vh.active) {
        static std::uint32_t ids[6000];
        const int n = g_vh.active(ids, static_cast<int>(std::size(ids)));
        if (n >= 0) {
            std::vector<std::uint32_t> now2(ids, ids + std::min<int>(n, static_cast<int>(std::size(ids))));
            std::sort(now2.begin(), now2.end());
            if (now2 != g_active) {
                g_active.swap(now2);
                g_rebuild = true;  // the offers page lists what is active
            }
        }
    }
}
int Chapter() {
    int ch = 0;
    for (const StoryNode& s : kStory)
        if (s.kind == 'S' && IsActive(s.node)) ch = std::max(ch, s.chapter);
    return ch;
}
std::string StateText() {
    if (!g_vh.Ready()) return L("ViceHook fehlt", "ViceHook missing");
    if (!g_flowOk) return L("liest ...", "reading ...");
    if (g_flow.busy) return L("Sprung läuft ...", "jump running ...");
    if (!g_flow.running) return L("angehalten", "stopped");
    if (!g_flow.ticking) return L("Mission läuft", "mission running");
    return L("freie Fahrt: bereit", "free roam: ready");
}
// Why a pass or jump can't start now, or "".
std::string Blocked() {
    if (!g_vh.Ready()) return L("Dafür muss ViceHook installiert sein (siehe LIESMICH)", "This needs ViceHook installed (see the readme)");
    Poll(true);
    if (!g_flowOk) return L("Der Story-Ablauf antwortet nicht (Spiel noch am Laden?)", "The story flow does not answer (game still loading?)");
    if (g_flow.busy) return L("Ein Sprung läuft noch: warte kurz", "A jump is still running: wait a moment");
    if (!g_flow.ticking) return L("Während einer Mission geht das nicht: erst in die freie Fahrt", "Not during a mission: get back to free roam first");
    if (!g_q.empty()) return L("Moment, die letzte Story-Aktion läuft noch", "Wait, the last story action is still running");
    return {};
}
void Queue(const char* verb, std::uint32_t node, const std::string& what, std::uint32_t delay = 0, bool afterJump = false) {
    char l[48];
    std::snprintf(l, sizeof(l), "%s 0x%08X", verb, node);
    const std::uint32_t now = NowMs();
    g_q.push_back({l, what, now + delay, now + (afterJump ? 90000u : 4000u), afterJump});
}
void QueueLine(const std::string& line, const std::string& what) {
    const std::uint32_t now = NowMs();
    g_q.push_back({line, what, now, now + 4000, false});
}
bool Retryable(const std::string& s) {
    static const char* kAgain[] = {"not the story thread", "no script thread", "doesn't run the story program", "try again", "not found from script thread"};
    for (const char* k : kAgain)
        if (s.find(k) != std::string::npos) return true;
    return false;
}
void Step(std::uint32_t now, bool pageOpen) {
    if (!g_vh.Ready()) return;
    if (pageOpen || !g_q.empty()) Poll(false);
    if (g_q.empty()) return;
    Req& r = g_q.front();
    if (static_cast<std::int32_t>(now - r.notBefore) < 0) return;
    if (r.afterJump) {
        Poll(false);
        if (!g_flowOk || g_flow.busy || !g_flow.ticking) {
            if (now > r.until) {
                Toast(L("Story: der Sprung ist nicht fertig geworden, ", "Story: the jump did not finish, ") + r.what + L(" nicht ausgeführt", " not done"));
                g_q.pop_front();
            }
            return;
        }
    }
    static char out[16384];
    out[0] = 0;
    const int ok = g_vh.run(r.line.c_str(), out, static_cast<int>(sizeof(out)));
    const std::string s = out;
    if (Retryable(s) && now < r.until) return;  // a frame of another script thread: next frame
    std::vector<std::string> lines;
    for (std::size_t a = 0; a < s.size();) {
        std::size_t b = s.find('\n', a);
        if (b == std::string::npos) b = s.size();
        if (b > a) lines.push_back(s.substr(a, b - a));
        a = b + 1;
    }
    for (const auto& l : lines) Log("story: flow " + r.line + ": " + l);
    if (r.what.empty()) {  // a listing: show what ViceHook says
        for (std::size_t i = 0; i < lines.size() && i < 2; ++i) Toast(lines[i]);
        if (lines.empty()) Toast("Story: -");
    } else {
        Toast((ok ? std::string("Story: ") : std::string(L("Story-Fehler: ", "Story error: "))) + r.what);
        if (!ok && !lines.empty()) Toast(lines.back());
    }
    g_q.pop_front();
    g_flowAt = 0;
}

void Pass(std::uint32_t node, const std::string& title) {
    if (std::string b = Blocked(); !b.empty()) { Toast(b); return; }
    if (!IsActive(node)) { Toast(title + L(" wird gerade nicht angeboten", " is not on offer right now")); return; }
    if (!Confirm("pass" + std::to_string(node), title + L(" bestehen", " pass"))) return;
    Queue("pass", node, title + L(" bestanden", " passed"));
}
void Jump(std::uint32_t node, const std::string& title) {
    if (std::string b = Blocked(); !b.empty()) { Toast(b); return; }
    if (!Confirm("jump" + std::to_string(node), L("Sprung zu ", "jump to ") + title)) return;
    Queue("jump", node, L("Sprung zu ", "Jump to ") + title + L(" gestartet", " started"));
}
void Arm(std::uint32_t node, const std::string& title) {
    if (!g_vh.Ready()) { Toast(L("Dafür muss ViceHook installiert sein (siehe LIESMICH)", "This needs ViceHook installed (see the readme)")); return; }
    Queue("arm", node, title + L(" vorgemerkt: wird bestanden, sobald sie startet", " armed: it is passed as soon as it starts"));
}
void PassNextStory() {
    for (const StoryNode& s : kStory)
        if (s.kind == 'S' && *s.title && IsActive(s.node)) { Pass(s.node, s.title); return; }
    if (std::string b = Blocked(); !b.empty()) Toast(b);
    else Toast(L("Gerade wird keine Story-Mission angeboten", "No story mission is on offer right now"));
}
// The story's end: a jump to the first "The End of the Road" node, then the seven of them armed, so each is passed as
// it comes up. Built from ViceHook's tested pieces, but this chain itself is not tested in the game.
void FinishStory() {
    if (std::string b = Blocked(); !b.empty()) { Toast(b); return; }
    if (!Confirm("finish", L("Story abschließen (Spielstand gesichert?)", "finish the story (save backed up?)"))) return;
    std::vector<const StoryNode*> end;
    for (const StoryNode& s : kStory)
        if (s.chapter == 5 && !std::strcmp(s.title, "The End of the Road")) end.push_back(&s);
    if (end.empty()) return;
    Queue("jump", end.front()->node, L("Sprung zum Finale gestartet", "Jump to the finale started"));
    std::string arm = "arm";
    char h[16];
    for (const StoryNode* s : end) {
        std::snprintf(h, sizeof(h), " 0x%08X", s->node);
        arm += h;
    }
    const std::uint32_t now = NowMs();
    g_q.push_back({arm, L("Finale vorgemerkt: die letzten Schritte werden bestanden", "Finale armed: the last steps are passed"), now + 2000, now + 90000, true});
}

// The BuckMe account comes with the chapter 1 story mission "Buck Me" (script int_bank). Stage: -1 unknown (no
// ViceHook / flow not read), 0 not reached yet, 1 on offer, 2 behind you (a later story mission is active).
constexpr std::uint32_t kBuckMeNode = 0x286E9662u;
int BuckMeStage() {
    if (!g_vh.Ready()) return -1;
    Poll(false);
    if (!g_flowOk || g_active.empty()) return -1;
    if (IsActive(kBuckMeNode)) return 1;
    int me = -1, last = -1, i = 0;
    for (const StoryNode& s : kStory) {
        if (s.node == kBuckMeNode) me = i;
        if (s.kind == 'S' && IsActive(s.node)) last = std::max(last, i);
        ++i;
    }
    return me >= 0 && last > me ? 2 : 0;
}
// Gets the account the game's way: "Buck Me" passed now if it is on offer, otherwise armed so it is passed the moment
// the game offers it (arming is lost when a save is loaded).
void UnlockBuckMe() {
    if (!g_vh.Ready()) { Toast(L("Dafür muss ViceHook installiert sein (siehe LIESMICH)", "This needs ViceHook installed (see the readme)")); return; }
    Poll(true);
    switch (BuckMeStage()) {
        case 1: Pass(kBuckMeNode, "Buck Me"); return;
        case 2: Toast(L("\"Buck Me\" liegt schon hinter dir: das Konto sollte da sein", "\"Buck Me\" is already behind you: the account should be there")); return;
        default:
            if (!Confirm("armbuckme", L("\"Buck Me\" vormerken", "arm \"Buck Me\""))) return;
            Arm(kBuckMeNode, "Buck Me");
            return;
    }
}
std::string BuckMeStageText() {
    switch (BuckMeStage()) {
        case 0: return L("kommt mit \"Buck Me\" (Kapitel 1)", "comes with \"Buck Me\" (chapter 1)");
        case 1: return L("\"Buck Me\" wird angeboten", "\"Buck Me\" is on offer");
        case 2: return L("freigeschaltet", "unlocked");
        default: return g_vh.Ready() ? L("liest ...", "reading ...") : L("ViceHook fehlt", "ViceHook missing");
    }
}
}  // namespace story

// ---------------------------------------------------------------------- feature toggles from hotkeys
bool FlipFeature(trainer::Trainer& t, const char* id, const char* name) {
    trainer::Feature* f = t.Find(id);
    if (!f || !t.Usable(*f)) { Toast(std::string(name) + L(": nicht verfügbar", ": not available")); return false; }
    f->on = !f->on;
    t.Activate(*f);
    Toast(std::string(name) + (f->on ? L(": AN", ": ON") : L(": AUS", ": OFF")));
    return f->on;
}
void RunHotkey(trainer::Trainer& t, int action) {
    switch (action) {
        case HkGod: FlipFeature(t, "player.god", "Godmode"); break;
        case HkRepair:
            if (t.Activate("veh.repair")) Toast(L("Fahrzeug repariert", "Vehicle repaired"));
            break;
        case HkNoclip: FlipFeature(t, "tp.noclip", "No-Clip"); break;
        case HkHorn:
            g_cfg.hornBoost = !g_cfg.hornBoost;
            SaveConfig();
            Toast(std::string("Horn Boost") + (g_cfg.hornBoost ? L(": AN", ": ON") : L(": AUS", ": OFF")));
            break;
        case HkHeal:
            if (t.Activate("player.heal")) Toast(L("Geheilt", "Healed"));
            break;
        case HkWanted:
            if (t.Activate("player.clearwanted")) Toast(L("Fahndung gelöscht", "Wanted level cleared"));
            break;
        case HkWaypoint: t.Activate("tp.waypoint"); break;
        case HkLastCar:
            if (g_cfg.recent.empty()) Toast(L("Noch kein Auto gespawnt", "No car spawned yet"));
            else SpawnCar(t, g_cfg.recent.front());
            break;
        case HkFlip: FlipMyCar(t); break;
        case HkSlowmo: {
            trainer::Feature* sc = t.Find("time.scale");
            if (sc && sc->f > 0.95f) sc->f = 0.35f;
            FlipFeature(t, "time.holdscale", L("Zeitlupe", "Slow motion"));
            break;
        }
        default: break;
    }
}

// ====================================================================== building the menu
class Builder {
public:
    explicit Builder(trainer::Trainer& t) : t_(t) {}
    // A row bound to one engine feature; left out when this build cannot run it (or it is experimental and off).
    bool Add(Page& p, const char* id, const std::string& label, std::string hint = {}) {
        trainer::Feature* fp = t_.Find(id);
        if (!fp || !t_.Usable(*fp)) return false;
        trainer::Feature& f = *fp;
        trainer::Trainer* t = &t_;
        auto act = [t, fp] {
            if (!t->Usable(*fp)) {
                if (fp->kind == trainer::Kind::Toggle) fp->on = false;
                Toast(!fp->available ? L("In dieser Spielversion nicht verfügbar", "Not available in this game build")
                                     : L("Experimentell: in Einstellungen freischalten", "Experimental: enable it in Settings"));
                return;
            }
            t->Activate(*fp);
        };
        Row* r = nullptr;
        switch (f.kind) {
            case trainer::Kind::Action: r = &p.Button(label, act); break;
            case trainer::Kind::Toggle:
                r = &p.Toggle(label, &f.on, act);
                RegisterModule(label, &f.on);
                break;
            case trainer::Kind::Int: r = &p.Int(label, &f.i, f.imin, f.imax, f.istep, act); break;
            case trainer::Kind::Float: r = &p.Float(label, &f.f, f.fmin, f.fmax, f.fstep, f.fstep >= 1.0f ? 0 : f.fstep >= 0.1f ? 1 : 2, act); break;
            case trainer::Kind::Choice: r = &p.Choice(label, &f.i, f.options, act); break;
        }
        if (!r) return false;
        if (f.experimental) {
            r->Tag("EXP", kExp);
            if (hint.empty()) hint = L("Experimentell: im Spiel noch nicht bestätigt, kann fehlschlagen", "Experimental: not yet confirmed in game, may fail");
        }
        if (!hint.empty()) r->Hint(std::move(hint));
        return true;
    }
    bool Usable(const char* id) {
        trainer::Feature* f = t_.Find(id);
        return f && t_.Usable(*f);
    }

private:
    trainer::Trainer& t_;
};

void CarRow(Page& p, trainer::Trainer& t, const std::string& name, bool canSpawn) {
    const trainer::ModelName* m = FindVehicle(name);
    const std::string label = m && m->label ? m->label : name;
    trainer::Trainer* tp = &t;
    Row& r = p.Button(label, [tp, name] { SpawnCar(*tp, name); });
    r.model = m ? m->key : t.Names().Resolve(name);
    r.modelName = name;
    r.modelClass = m ? ClassName(m->group) : "";
    r.right = [name] {
        ToggleFav(name);
        g_rebuild = true;
    };
    if (IsFav(name)) r.Tag("FAV", WithA(Th().c, 200));
    r.Hint(name + "   ·   ENTER " + L("spawnen", "spawn") + "   ·   → " + (IsFav(name) ? L("Favorit entfernen", "remove favourite") : L("als Favorit", "add favourite")));
    r.Dim(!canSpawn);
}

int g_storyFirst = -1, g_storyLast = -1;  // the story pages (the flow is read only while one is open)

std::unique_ptr<Menu> BuildMenu(trainer::Trainer& t) {
    auto menu = std::make_unique<Menu>();
    g_modules.clear();
    Builder b(t);
    trainer::Trainer* tp = &t;
    const bool de = g_cfg.lang == 0;

    Page& root = menu->AddPage(L("HAUPTMENÜ", "MAIN MENU"));
    Page& player = menu->AddPage(L("SPIELER", "PLAYER"));
    Page& vehicles = menu->AddPage(L("FAHRZEUGE", "VEHICLES"));
    Page& spawner = menu->AddPage(L("SPAWNER", "SPAWNER"));
    Page& favs = menu->AddPage(L("FAVORITEN", "FAVOURITES"));
    Page& recent = menu->AddPage(L("ZULETZT", "RECENT"));
    Page& money = menu->AddPage(L("GELD & KONTEN", "MONEY & ACCOUNTS"));
    Page& weapons = menu->AddPage(L("WAFFEN", "WEAPONS"));
    Page& tele = menu->AddPage("TELEPORT");
    Page& world = menu->AddPage(L("WELT", "WORLD"));
    Page& look = menu->AddPage(L("KAMERA & LOOK", "CAMERA & LOOK"));
    Page& clothes = menu->AddPage(L("KLEIDUNG", "CLOTHES"));
    Page& stash = menu->AddPage(L("ALIJOS", "STASHES"));
    Page& npcs = menu->AddPage(L("NPCS & OBJEKTE", "NPCS & OBJECTS"));
    Page& settings = menu->AddPage(L("EINSTELLUNGEN", "SETTINGS"));
    Page& hotkeys = menu->AddPage("HOTKEYS");
    Page& about = menu->AddPage("INFO");
    Page& storyP = menu->AddPage(L("STORY & MISSIONEN", "STORY & MISSIONS"));
    g_storyFirst = storyP.index;
    Page& offers = menu->AddPage(L("ANGEBOTENE MISSIONEN", "MISSIONS ON OFFER"));
    Page& armP = menu->AddPage(L("MISSIONEN VORMERKEN", "ARM MISSIONS"));
    Page& chapters = menu->AddPage(L("ZU KAPITEL SPRINGEN", "JUMP TO A CHAPTER"));
    Page& missions = menu->AddPage(L("ZU MISSION SPRINGEN", "JUMP TO A MISSION"));
    Page* chPages[5] = {};
    for (int i = 0; i < 5; ++i) chPages[i] = &menu->AddPage(std::string(L("KAPITEL ", "CHAPTER ")) + std::to_string(i + 1));
    g_storyLast = chPages[4]->index;
    Page& workshops = menu->AddPage(L("WERKSTÄTTEN", "WORKSHOPS"));
    Page& places = menu->AddPage(L("BESONDERE ORTE", "SPECIAL PLACES"));
    Page& garage = menu->AddPage(L("GESPEICHERTE AUTOS", "SAVED CARS"));
    Page& misc = menu->AddPage("MISC");
    Page* placePages[PcCount] = {};
    for (int i = 0; i < PcCount; ++i) placePages[i] = &menu->AddPage(Upper(PlaceCatName(i)));

    // ------------------------------------------------------------ root
    root.Sub(L("Spieler", "Player"), player).Hint(L("Godmode, Polizei, Bewegung, Fähigkeiten", "God mode, police, movement, abilities"));
    root.Sub(L("Fahrzeuge", "Vehicles"), vehicles).Hint(L("Spawner mit 3D-Vorschau, Horn Boost, Tuning-Optionen", "Spawner with 3D preview, Horn Boost, vehicle options"));
    root.Sub(L("Story & Missionen", "Story & Missions"), storyP).Hint(L("Missionen bestehen, zu Kapiteln springen, Missions-Helfer", "Pass missions, jump to chapters, mission helpers"));
    root.Sub(L("Geld & Konten", "Money & Accounts"), money).Hint(L("Bargeld und BuckMe auf jeden Betrag setzen", "Set cash and BuckMe to any amount"));
    root.Sub(L("Waffen", "Weapons"), weapons).Hint(L("Waffen-Packs, Munition", "Weapon packs, ammo"));
    root.Sub("Teleport", tele).Hint(L("Wegpunkt, gespeicherte Orte, No-Clip", "Waypoint, saved places, no-clip"));
    root.Sub(L("Welt", "World"), world).Hint(L("Zeit, Zeitlupe, Wetter, Verkehr", "Time, slow motion, weather, traffic"));
    root.Sub(L("Kamera & Look", "Camera & Look"), look).Hint(L("Freie Kamera, Farbfilter, Radio", "Free camera, colour filters, radio"));
    root.Sub(L("Kleidung", "Clothes"), clothes).Hint(L("Komplette Outfits speichern und anziehen", "Save and wear whole outfits"));
    root.Sub(L("Alijos", "Stashes"), stash).Hint(L("Drogenpakete des Spiels zum Verkaufen", "The game's drug packages to sell"));
    root.Sub(L("NPCs & Objekte", "NPCs & Objects"), npcs).Hint(L("Story-Charaktere, Klone, Aufräumen", "Story characters, clones, clean-up"));
    root.Sub("Misc", misc).Hint(L("Handy-Garage: Autos rufen, letztes Auto herholen", "Phone garage: call your cars, bring your last car"));
    root.Sub(L("Einstellungen", "Settings"), settings).Hint(L("Sprache, Taste, Design, Array List, Hotkeys", "Language, key, design, array list, hotkeys"));
    root.Sub("Info", about).Hint(L("Version, Steuerung, Credits", "Version, controls, credits"));

    // ------------------------------------------------------------ player
    player.Section(L("Gesundheit", "Health"));
    b.Add(player, "player.god", "Godmode", L("Unverwundbar", "Invincible"));
    b.Add(player, "player.heal", L("Heilen", "Heal"));
    b.Add(player, "player.autoheal", L("Leben immer voll", "Keep health full"));
    b.Add(player, "player.maxhealth", L("Max. Leben (200) + heilen", "Max health (200) + heal"));
    b.Add(player, "player.regen", L("Lebens-Regeneration", "Health regeneration"));
    b.Add(player, "player.vitals", L("Alle Werte auffüllen", "Restore all vitals"));
    b.Add(player, "player.keepvitals", L("Alle Werte immer voll", "Keep all vitals full"));
    b.Add(player, "player.nodamage", L("Kein Schaden", "No damage"));
    b.Add(player, "player.proofs", L("Gegen alles immun", "All damage proofs"));
    b.Add(player, "player.noragdoll", L("Kein Hinfallen (Ragdoll)", "No ragdoll"));
    player.Section(L("Polizei", "Police"));
    b.Add(player, "player.clearwanted", L("Fahndung löschen", "Clear wanted level"));
    b.Add(player, "player.neverwanted", L("Nie gesucht", "Never wanted"));
    b.Add(player, "player.setwanted", L("Fahndungslevel setzen", "Set wanted level"));
    b.Add(player, "player.maxwanted", L("Höchste Fahndungsstufe", "Max wanted level"));
    b.Add(player, "player.wantedoff", L("Fahndungssystem aus", "Wanted system off"));
    b.Add(player, "player.policeignore", L("Polizei ignoriert mich", "Police ignore me"));
    b.Add(player, "player.ignored", L("Alle ignorieren mich", "Everyone ignores me"));
    player.Section(L("Bewegung", "Movement"));
    b.Add(player, "player.stamina", L("Unendliche Ausdauer", "Infinite stamina"));
    b.Add(player, "player.breath", L("Unendlich Luft unter Wasser", "Unlimited breath underwater"));
    b.Add(player, "player.moverate", L("Laufgeschwindigkeit", "Run speed"));
    b.Add(player, "player.fastrun", L("Laufgeschwindigkeit halten", "Hold run speed"));
    b.Add(player, "tp.noclip", L("No-Clip (frei fliegen)", "No-clip (fly free)"),
          L("Kurzbefehl: RB + linker Stick-Klick. W/A/S/D oder Stick bewegen, E/RT hoch, Q/LT runter, Shift/Stick-Klick = schnell",
            "Shortcut: RB + left stick click. W/A/S/D or stick move, E/RT up, Q/LT down, Shift/stick click = fast"));
    b.Add(player, "player.jump", L("Hüpfer", "Hop"));
    b.Add(player, "player.launch", L("In die Luft schleudern", "Launch upwards"));
    b.Add(player, "player.autowalk", L("Automatisch laufen", "Auto-walk"));
    b.Add(player, "player.nogravity", L("Keine Schwerkraft", "No gravity"));
    b.Add(player, "player.nocollision", L("Keine Kollision", "No collision"));
    b.Add(player, "player.freeze", L("Position einfrieren", "Freeze position"));
    player.Section(L("Spezialfähigkeit", "Special ability"));
    b.Add(player, "player.abilityfull", L("Fähigkeit immer geladen", "Ability always charged"));
    b.Add(player, "player.ability", L("Fähigkeit aktivieren", "Activate ability"));
    b.Add(player, "player.abilitycharge", L("Fähigkeit aufladen", "Charge ability"));
    b.Add(player, "player.abilityreset", L("Fähigkeit zurücksetzen", "Reset ability"));
    b.Add(player, "player.abilityoff", L("Fähigkeit sperren", "Disable ability"));
    player.Section(L("Aussehen & Charakter", "Look & character"));
    b.Add(player, "player.switchchar", L("Zwischen Jason und Lucia wechseln", "Switch between Jason and Lucia"));
    b.Add(player, "player.bringsecond", L("Anderen Charakter herholen", "Bring the other character"));
    b.Add(player, "player.invisible", L("Unsichtbar", "Invisible"));
    b.Add(player, "player.alpha", L("Durchsichtigkeit", "Opacity"));
    b.Add(player, "player.clean", L("Blut und Wasser abwaschen", "Clean blood and water"));
    b.Add(player, "player.sweat", L("Schweiß", "Sweat"));
    b.Add(player, "player.extinguish", L("Feuer löschen", "Put out fire"));
    b.Add(player, "player.accuracy", L("Treffsicherheit", "Accuracy"));
    b.Add(player, "player.stoptasks", L("Aktion abbrechen", "Stop current action"), L("Kann in Zwischensequenzen abstürzen", "Can crash in scripted scenes"));
    b.Add(player, "player.suicide", L("Selbstmord", "Suicide"));

    // ------------------------------------------------------------ vehicles
    const bool canSpawn = b.Usable("spawn.vehicle");
    vehicles.Section(L("Spawnen", "Spawn"));
    vehicles.Sub(L("Fahrzeug-Spawner", "Vehicle spawner"), spawner)
        .Hint(L("Alle Fahrzeuge nach Klasse, mit 3D-Vorschau neben dem Menü", "Every vehicle by class, with a 3D preview beside the menu"))
        .Dim(!canSpawn);
    vehicles.Sub(L("Favoriten", "Favourites"), favs).Tag(std::to_string(g_cfg.favs.size()), Rgba(255, 255, 255, 34))
        .Hint(L("Deine Lieblingsautos: im Spawner → drücken", "Your favourite cars: press → in the spawner"));
    vehicles.Sub(L("Zuletzt gespawnt", "Recently spawned"), recent).Tag(std::to_string(g_cfg.recent.size()), Rgba(255, 255, 255, 34));
    vehicles.Sub(L("Gespeicherte Autos", "Saved cars"), garage).Tag(std::to_string(g_garage.size()), Rgba(255, 255, 255, 34))
        .Hint(L("Getunte Autos speichern und jederzeit mit allem Tuning wieder spawnen", "Save tuned cars and spawn them again any time with all their tuning"));
    if (b.Usable("spawn.vehiclecopy"))
        vehicles.Button(L("Nächstes Auto kopieren", "Copy the nearest car"), [tp] {
            if (SpawnCooldown()) return;
            tp->Activate("spawn.vehiclecopy");
        });
    b.Add(vehicles, "veh.warpnearest", L("In nächstes Auto einsteigen", "Get in the nearest car"));
    vehicles.Section("Horn Boost");
    vehicles.Toggle("Horn Boost", &g_cfg.hornBoost, [] { SaveConfig(); })
        .Hint(L("Hupe halten (N oder linker Stick) und das Auto beschleunigt", "Hold the horn (N or left stick) and the car speeds up"))
        .Dim(!Has("SET_VEHICLE_FORWARD_SPEED"));
    RegisterModule("Horn Boost", &g_cfg.hornBoost, [] { return HornModeName(g_cfg.hornMode); });
    vehicles.Choice(L("Modus", "Mode"), &g_cfg.hornMode, {HornModeName(0), HornModeName(1), HornModeName(2)}, [] { SaveConfig(); })
        .Hint(L("Sanft: zieht gleichmäßig. Kick: Ruck beim Drücken. Rakete: viermal so stark", "Smooth: steady pull. Kick: a jolt on press. Rocket: four times as strong"));
    vehicles.Int(L("Stärke", "Strength"), &g_cfg.hornAccel, 5, 150, 5, [] { SaveConfig(); }).Unit("m/s²");
    vehicles.Int(L("Höchstgeschwindigkeit", "Top speed"), &g_cfg.hornMaxKmh, 60, 900, 20, [] { SaveConfig(); }).Unit("km/h");
    vehicles.Section(L("Werkstatt & Peilsender", "Workshop & tracker"));
    vehicles.Toggle(L("Gespawnte Autos werkstatt-tauglich", "Spawned cars workshop-ready"), &g_cfg.noTracker, [] { SaveConfig(); })
        .Hint(L("Nimmt jedem gespawnten Auto den Peilsender ab und macht es zu deinem: sonst lässt die Werkstatt es nicht rein",
                "Takes the tracker off every spawned car and makes it yours: otherwise the workshop turns it away"))
        .Dim(!TrackerNative());
    vehicles.Button(L("Peilsender entfernen (dieses Auto)", "Remove the tracker (this car)"), [tp] { FreeMyCar(*tp); })
        .Hint(L("Für das Auto, in dem du sitzt (auch ein geklautes). Bei wenigen Polizei- und Militärmodellen lässt das Spiel es nicht zu",
                "For the car you sit in (a stolen one too). On a few police and military models the game refuses"))
        .Dim(!TrackerNative());
    vehicles.Button(L("Zur passenden Werkstatt", "To the right workshop"), [tp] {
        std::string why;
        const int w = BestWorkshop(*tp, &why);
        if (w < 0) { Toast(L("Setz dich zuerst in das Auto", "Get in the car first")); return; }
        QueueTracker(tp->Context().veh);
        GoWorkshop(*tp, w);
    }).Value([tp] {
        const int w = BestWorkshop(*tp, nullptr);
        return w < 0 ? std::string("—") : std::string(kWorkshops[w].name);
    }).Hint(L("Teleportiert dich mit dem Auto zur Werkstatt, die zu seiner Klasse passt (Peilsender wird vorher entfernt)",
              "Takes you and the car to the workshop that fits its class (the tracker is taken off first)"));
    vehicles.Section(L("Umgekippt?", "Tipped over?"));
    vehicles.Button(L("Auto umdrehen (Flip)", "Flip the car"), [tp] { FlipMyCar(*tp); })
        .Hint(L("Stellt dein Auto sofort wieder auf die Räder. Geht auch, wenn du daneben stehst. Hotkey möglich", "Puts your car back on its wheels at once. Also works standing next to it. Can have a hotkey"));
    vehicles.Toggle("Auto-Flip", &g_cfg.autoFlip, [] { SaveConfig(); })
        .Hint(L("Liegt dein Auto 1 Sekunde auf dem Dach oder der Seite, wird es automatisch umgedreht", "When your car lies on its roof or side for a second it is flipped back automatically"));
    RegisterModule("Auto-Flip", &g_cfg.autoFlip);
    vehicles.Section(L("Mein Fahrzeug", "My vehicle"));
    b.Add(vehicles, "veh.repair", L("Reparieren", "Repair"));
    b.Add(vehicles, "veh.autorepair", L("Automatisch reparieren", "Auto repair"));
    b.Add(vehicles, "veh.god", L("Unzerstörbar", "Indestructible"));
    b.Add(vehicles, "veh.clean", L("Waschen", "Wash"));
    b.Add(vehicles, "veh.fixtyres", L("Reifen reparieren", "Fix tyres"));
    b.Add(vehicles, "veh.seatbelt", L("Nie herausfliegen", "Never fly out"));
    b.Add(vehicles, "veh.own", L("Als eigenes markieren (nicht gestohlen)", "Mark as owned (not stolen)"));
    b.Add(vehicles, "veh.engine", L("Motor läuft", "Engine running"));
    b.Add(vehicles, "veh.extinguish", L("Feuer löschen", "Put out fire"));
    vehicles.Section(L("Leistung", "Performance"));
    b.Add(vehicles, "veh.power", L("Motorleistung (+%)", "Engine power (+%)"));
    b.Add(vehicles, "veh.maxspeed", L("Tempolimit (m/s)", "Top speed limit (m/s)"));
    b.Add(vehicles, "veh.boostspeed", L("Boost-Geschwindigkeit (m/s)", "Boost speed (m/s)"));
    b.Add(vehicles, "veh.boost", L("Boost jetzt", "Boost now"));
    b.Add(vehicles, "veh.stop", L("Sofort anhalten", "Stop dead"));
    b.Add(vehicles, "veh.launch", L("In die Luft", "Launch upwards"));
    b.Add(vehicles, "veh.burnout", "Burnout");
    b.Add(vehicles, "veh.handbrake", L("Handbremse", "Handbrake"));
    b.Add(vehicles, "veh.steerbias", L("Lenkung", "Steering bias"));
    b.Add(vehicles, "veh.nogravity", L("Keine Schwerkraft", "No gravity"));
    vehicles.Section(L("Lichter & Türen", "Lights & doors"));
    b.Add(vehicles, "veh.lights", L("Licht", "Lights"));
    b.Add(vehicles, "veh.fullbeam", L("Fernlicht", "Full beam"));
    b.Add(vehicles, "veh.hazards", L("Warnblinker", "Hazard lights"));
    b.Add(vehicles, "veh.interiorlight", L("Innenlicht", "Interior light"));
    b.Add(vehicles, "veh.alarm", L("Alarm", "Alarm"));
    b.Add(vehicles, "veh.locks", L("Türschlösser", "Door locks"));
    b.Add(vehicles, "veh.opendoors", L("Alle Türen öffnen", "Open all doors"));
    b.Add(vehicles, "veh.closedoors", L("Alle Türen schließen", "Close all doors"));
    b.Add(vehicles, "veh.breakdoors", L("Türen abreißen", "Break off doors"));
    vehicles.Section(L("Spaß", "Fun"));
    b.Add(vehicles, "veh.invisible", L("Unsichtbares Fahrzeug", "Invisible vehicle"));
    b.Add(vehicles, "veh.bursttyres", L("Reifen platzen lassen", "Burst tyres"));
    b.Add(vehicles, "veh.explode", L("Explodieren", "Explode"));
    b.Add(vehicles, "veh.delete", L("Fahrzeug löschen", "Delete vehicle"));
    vehicles.Section(L("Jasons Garage", "Jason's garage"));
    b.Add(vehicles, "veh.jasonpersonal", L("Als Jasons Auto speichern", "Make this Jason's car"),
          L("Nur als Jason im Auto. Ersetzt sein aktuelles Auto: Bestätigung abwarten, dann speichern",
            "Jason only, inside the car. Replaces his current car: wait for the confirmation, then save"));
    vehicles.Section(L("Aufräumen", "Clean up"));
    vehicles.Button(L("Meine gespawnten Autos löschen", "Delete the cars I spawned"), [] { g_deleteCars = true; })
        .Hint(L("Alle mit dem Menü gespawnten Autos im Umkreis von 300 m. Steig vorher aus deinem aus. Verkehr bleibt",
                "Every car spawned with the menu within 300 m. Get out of yours first. Traffic stays"));

    // ------------------------------------------------------------ spawner
    {
        std::vector<const trainer::ModelName*> rows;
        for (const trainer::ModelName& m : trainer::kVehicleModels) rows.push_back(&m);
        std::sort(rows.begin(), rows.end(), [](const trainer::ModelName* a, const trainer::ModelName* c) {
            const int ra = ClassRank(a->group), rc = ClassRank(c->group);
            if (ra != rc) return ra < rc;
            const int g = std::strcmp(a->group, c->group);
            if (g) return g < 0;
            return std::strcmp(a->label ? a->label : a->name, c->label ? c->label : c->name) < 0;
        });
        spawner.Section("Garage");
        spawner.Sub(L("Gespeicherte Autos", "Saved cars"), garage).Tag(std::to_string(g_garage.size()), Rgba(255, 255, 255, 34))
            .Hint(L("Getunte Autos speichern und jederzeit mit allem Tuning wieder spawnen", "Save tuned cars and spawn them again any time with all their tuning"));
        spawner.Button(L("Aktuelles Auto speichern", "Save the car you're in"), [tp] { SaveCurrentCar(*tp, -1); })
            .Hint(L("Im getunten Auto sitzen und drücken: Modell und jedes Teil werden gespeichert", "Sit in your tuned car and press: the model and every part are saved"));
        spawner.Section(L("Vorschau", "Preview"));
        spawner.Toggle(L("Fahrzeug-Vorschau", "Vehicle preview"), &g_cfg.preview, [] { SaveConfig(); })
            .Hint(L("Das Auto unter dem Cursor steht genau da, wo es beim Spawnen hinkommt (vor dir). ENTER macht es zu deinem",
                    "The car under the cursor stands exactly where it will spawn (in front of you). ENTER makes it yours"));
        spawner.Toggle(L("Vorschau-Fenster (Kamera)", "Preview window (camera)"), &g_cfg.previewWindow, [] { SaveConfig(); })
            .Hint(L("Zeigt das Vorschau-Auto zusätzlich groß im Fenster neben dem Menü, live", "Also shows the preview car up close in the window beside the menu, live"));
        spawner.Toggle(L("Vorschau drehen", "Turn the preview"), &g_cfg.previewSpin, [] { SaveConfig(); })
            .Hint(L("Aus: das Auto zeigt schon so, wie es gespawnt wird", "Off: the car already faces the way it will spawn"));
        spawner.Section(L("Kategorien", "Categories"));
        for (std::size_t i = 0; i < rows.size();) {
            std::size_t end = i;
            while (end < rows.size() && !std::strcmp(rows[end]->group, rows[i]->group)) ++end;
            const char* cls = ClassName(rows[i]->group);
            Page& page = menu->AddPage(Upper(cls));
            spawner.Sub(cls, page).Tag(std::to_string(end - i), Rgba(255, 255, 255, 34)).Dim(!canSpawn);
            page.Toggle(L("Fahrzeug-Vorschau", "Vehicle preview"), &g_cfg.preview, [] { SaveConfig(); })
                .Hint(L("An: das Auto unter dem Cursor steht am Spawnpunkt vor dir und im Fenster", "On: the car under the cursor stands on the spawn point in front of you and in the window"));
            for (; i < end; ++i) CarRow(page, t, rows[i]->name, canSpawn);
            page.cur = 1;  // start on the first car, the switch is one up
        }
        spawner.Section(L("Optionen", "Options"));
        spawner.Toggle(L("Direkt einsteigen", "Get in at once"), &g_cfg.enterSpawned, [] { SaveConfig(); });
        spawner.Toggle(L("Altes Auto ersetzen", "Replace the previous car"), &g_cfg.replaceOld, [] { SaveConfig(); })
            .Hint(L("Löscht das zuletzt gespawnte Auto, wenn ein neues kommt", "Deletes the last spawned car when a new one comes"));
        spawner.Toggle(L("Unzerstörbar spawnen", "Spawn indestructible"), &g_cfg.spawnGod, [] { SaveConfig(); });
        b.Add(spawner, "spawn.distance", L("Abstand beim Spawnen (m)", "Spawn distance (m)"));
    }
    // ------------------------------------------------------------ saved cars (garage)
    {
        garage.Button(L("Aktuelles Auto speichern", "Save the car you're in"), [tp] { SaveCurrentCar(*tp, -1); })
            .Hint(L("Setz dich in dein getuntes Auto und drück hier: Modell und jedes Teil (Lack, Felgen, Scheiben, Neon, Folien, Karosserie, Leistung) werden gespeichert",
                    "Sit in your tuned car and press here: the model and every part (paint, rims, windows, neon, wraps, body, performance) are saved"));
        garage.Info(L("Tuning mitspeichern", "Save the tuning"), [] { return std::string(g_vhParts.Ready() ? L("ja (ViceHook)", "yes (ViceHook)") : L("nein: ViceHook fehlt", "no: ViceHook missing")); })
            .Hint(L("Die Teile liest und baut ViceHook an. Ohne ViceHook wird nur das Modell gespeichert", "ViceHook reads and fits the parts. Without it only the model is saved"));
        garage.Section(std::string(L("Deine Autos", "Your cars")) + "   " + std::to_string(g_garage.size()) + " / " + std::to_string(kGarageMax));
        if (g_garage.empty())
            garage.Info(L("Noch keine Autos gespeichert", "No cars saved yet"), [] { return std::string(); })
                .Hint(L("Tune ein Auto in einer Werkstatt, setz dich rein und nimm \"Aktuelles Auto speichern\"", "Tune a car in a workshop, get in and use \"Save the car you're in\""));
        for (std::size_t i = 0; i < g_garage.size(); ++i) {
            const SavedCar& s = g_garage[i];
            Page& cp = menu->AddPage(Upper(s.name));
            const std::string label = VehicleLabel(s.model);
            const std::string parts = s.tuned ? std::to_string(s.parts.size()) + L(" Teile", " parts") : std::string(L("nur Modell", "model only"));
            garage.Sub(s.name, cp).Tag(s.tuned ? "TUNED" : L("MODELL", "MODEL"), WithA(s.tuned ? Th().a : kDim, 170)).Hint(label + "   ·   " + parts).Dim(!canSpawn);
            cp.Button(L("Spawnen", "Spawn"), [tp, i] { SpawnSaved(*tp, i); })
                .Hint(L("Kommt am Spawnpunkt vor dir, die Teile gehen kurz danach drauf", "Arrives on the spawn point in front of you, the parts go on a moment later"))
                .Dim(!canSpawn);
            cp.Info(L("Modell", "Model"), [label] { return label; });
            cp.Info(L("Tuning", "Tuning"), [parts] { return parts; });
            cp.Button(L("Mit aktuellem Auto überschreiben", "Overwrite with the car you're in"), [tp, i] {
                if (Confirm("garageover" + std::to_string(i), L("überschreiben", "overwrite"))) SaveCurrentCar(*tp, static_cast<int>(i));
            }).Hint(L("ENTER zweimal. Der Name bleibt", "ENTER twice. The name stays"));
            cp.Button(L("Löschen", "Delete"), [i] {
                if (i >= g_garage.size() || !Confirm("garagedel" + std::to_string(i), L("löschen", "delete"))) return;
                const std::string name = g_garage[i].name;
                g_garage.erase(g_garage.begin() + static_cast<std::ptrdiff_t>(i));
                SaveGarage();
                g_rebuild = true;
                g_popPages = 1;
                Toast(name + L(" gelöscht", " deleted"));
            }).Hint(L("ENTER zweimal", "ENTER twice"));
        }
    }

    // ------------------------------------------------------------ misc
    {
        misc.Section(L("Handy-Garage (Scooter Bros)", "Phone garage (Scooter Bros)"));
        misc.Info(L("Scooter Bros-App", "Scooter Bros app"), [] { return std::string(L("kommt in Kapitel 2", "comes in chapter 2")); })
            .Hint(L("Das Spiel schaltet die App mit der Kapitel-2-Mission \"Moses\" frei. Wie es das intern macht, ist noch nicht bekannt: das Menü kann sie nicht früher einschalten. Hier unten geht dasselbe ohne App",
                    "The game unlocks the app with the chapter 2 mission \"Moses\". How it does that inside isn't known yet: the menu can't switch it on early. Below does the same without the app"));
        misc.Button(L("Letztes Auto herholen", "Bring my last car"), [tp] { BringLastCar(*tp); })
            .Hint(L("Das Auto, in dem du zuletzt gesessen hast, steht sofort vor dir (wie die Lieferung der App, kostenlos)", "The car you last sat in stands in front of you at once (like the app's delivery, free)"));
        misc.Sub(L("Gespeichertes Auto rufen", "Call a saved car"), garage).Tag(std::to_string(g_garage.size()), Rgba(255, 255, 255, 34))
            .Hint(L("Deine gespeicherten Autos mit allem Tuning: eins wählen und spawnen", "Your saved cars with all their tuning: pick one and spawn it"));
        misc.Button(L("Aktuelles Auto speichern", "Save the car you're in"), [tp] { SaveCurrentCar(*tp, -1); })
            .Hint(L("Dann kannst du es hier jederzeit rufen", "Then you can call it from here any time"));
    }

    if (g_cfg.favs.empty())
        favs.Info(L("Noch keine Favoriten", "No favourites yet"), [] { return std::string(); })
            .Hint(L("Im Spawner auf einem Auto → drücken, um es hier zu speichern", "Press → on a car in the spawner to keep it here"));
    for (const auto& n : g_cfg.favs) CarRow(favs, t, n, canSpawn);
    if (g_cfg.recent.empty()) recent.Info(L("Noch nichts gespawnt", "Nothing spawned yet"), [] { return std::string(); });
    for (const auto& n : g_cfg.recent) CarRow(recent, t, n, canSpawn);

    // ------------------------------------------------------------ money
    {
        std::string why;
        const bool ok = W::Supported(&why);
        money.Info(L("Bargeld", "Cash"), [] { return g_balOk ? Money(g_bal[0]) + "  /  " + Money(W::kWalletCap) : std::string("—"); })
            .Hint(L("Das Bargeld des aktiven Charakters. Das Spiel begrenzt es auf $20.000", "The active character's cash. The game caps it at $20,000"));
        money.Info("BuckMe", [] {
            if (!g_balOk) return std::string("—");
            return g_bankLimit ? Money(g_bal[1]) + "  /  " + Money(g_bankLimit) : Money(g_bal[1]);
        }).Hint(L("Das Bankkonto. Rechts das Limit, das das Konto gerade hat (wächst mit der Story: $15.000 am Anfang)",
                  "The bank account. On the right the limit the account has right now (grows with the story: $15,000 at first)"));
        if (!ok)
            money.Info(L("Nicht verfügbar", "Not available"), [why] { return why; })
                .Hint(L("Geld funktioniert nur mit GTA VI 1.0.2.1 (Xbox-Dump für Vodka)", "Money works only with GTA VI 1.0.2.1 (Xbox dump for Vodka)"));
        money.Section("Free Shopping");
        money.Toggle("Free Shopping", &g_cfg.freeShop, [] {
            FreeShopReset();
            SaveConfig();
            if (g_cfg.freeShop)
                Toast(L("Free Shopping an: alles, was du ausgibst, kommt sofort zurück", "Free Shopping on: whatever you spend comes straight back"));
            else
                Toast(L("Free Shopping aus: dein Geld bleibt, wie es ist", "Free Shopping off: your money stays as it is"));
        }).Hint(L("Kaufen ohne Kosten, auch ab $0: Bargeld bleibt auf $20.000, BuckMe wird bis zum Limit gefüllt und nach jedem Kauf sofort zurückgezahlt. BuckMe-Preise brauchen ein BuckMe-Konto (siehe unten)",
                  "Shop for free, even from $0: cash stays at $20,000, BuckMe is filled to its limit and paid back right after every purchase. BuckMe prices need a BuckMe account (see below)"))
            .Dim(!ok);
        RegisterModule("Free Shopping", &g_cfg.freeShop);
        money.Info(L("BuckMe beim Einkaufen", "BuckMe while shopping"), [] { return FreeShopBankText(); })
            .Hint(L("\"voll\" = so viel, wie das Konto gerade hält (das Limit wächst mit der Story). \"noch kein Konto\" = erst nach der Story-Mission \"Buck Me\"",
                    "\"full\" = as much as the account holds right now (the limit grows with the story). \"no account yet\" = only after the story mission \"Buck Me\""));
        money.Info(L("BuckMe-Konto", "BuckMe account"), [] { return story::BuckMeStageText(); })
            .Hint(L("Das Spiel richtet das Konto in der Story-Mission \"Buck Me\" (Kapitel 1) ein. Vorher lehnt es BuckMe-Käufe ab",
                    "The game sets up the account in the story mission \"Buck Me\" (chapter 1). Before that it refuses BuckMe purchases"));
        money.Button(L("BuckMe-Konto freischalten (EXP)", "Unlock the BuckMe account (EXP)"), [] { story::UnlockBuckMe(); })
            .Hint(L("Besteht \"Buck Me\", ohne sie zu spielen, sobald das Spiel sie anbietet (ENTER zweimal). Braucht ViceHook. Spielstand vorher sichern: nicht im Spiel getestet, ob das Konto dabei entsteht",
                    "Passes \"Buck Me\" without playing it as soon as the game offers it (ENTER twice). Needs ViceHook. Back up your save first: not tested in game whether the account comes with it"));
        money.Section(L("Buchung", "Transaction"));
        money.Choice(L("Konto", "Account"), &g_account, {L("Bargeld", "Cash"), "BuckMe"}).Dim(!ok);
        money.Number(L("Betrag", "Amount"), &g_amount, 999999999)
            .Hint(L("ENTER, dann Zahl tippen (0-9, Backspace löscht). Controller: ◄► Stelle wählen, ▲▼ ändern, A fertig",
                    "ENTER, then type the number (0-9, Backspace erases). Controller: ◄► pick a digit, ▲▼ change it, A done"))
            .Dim(!ok);
        std::vector<std::string> quick;
        for (std::int64_t q : kQuick) quick.push_back(Money(q));
        money.Choice(L("Schnellbetrag", "Quick amount"), &g_quick, quick, [] { g_amount = kQuick[std::clamp(g_quick, 0, static_cast<int>(std::size(kQuick)) - 1)]; })
            .Hint(L("Übernimmt den Wert ins Feld Betrag", "Copies the value into Amount"))
            .Dim(!ok);
        money.Button(L("Betrag hinzufügen", "Add amount"), [tp] { ManualMoney(*tp, 0); })
            .Hint(L("Bucht den Betrag auf das gewählte Konto (wie eine echte Zahlung des Spiels). Bargeld höchstens $20.000, BuckMe bis zu seinem Limit",
                    "Books the amount into the chosen account (like a real payment of the game). Cash at most $20,000, BuckMe up to its limit"))
            .Dim(!ok);
        money.Button(L("Kontostand genau setzen", "Set balance exactly"), [tp] { ManualMoney(*tp, 1); })
            .Hint(L("Bargeld: genau der Betrag ($1 bis $20.000), auch weniger als jetzt. BuckMe: nur höher. Schaltet Free Shopping dafür aus",
                    "Cash: exactly the amount ($1 to $20,000), also less than now. BuckMe: only higher. Switches Free Shopping off for it"))
            .Dim(!ok);
        money.Button(L("Betrag abziehen", "Take amount off"), [tp] { ManualMoney(*tp, 2); })
            .Hint(L("Nimmt den Betrag vom Bargeld weg (es bleibt mindestens $1). BuckMe geht nur durch Ausgeben runter",
                    "Takes the amount off your cash (at least $1 stays). BuckMe only goes down by spending"))
            .Dim(!ok);
        money.Button(L("Bargeld auffüllen ($20.000)", "Fill cash ($20,000)"), [tp] { SetMoney(*tp, 0, W::kWalletCap, false); }).Dim(!ok);
        money.Section(L("Sperren", "Locks"));
        money.Toggle(L("Bargeld sperren", "Lock cash"), &g_lockCash, [] {
            if (g_lockCash) {
                g_lockCashAt = std::clamp<std::int64_t>(g_amount, 1, W::kWalletCap);
                Toast(L("Bargeld bleibt mindestens bei ", "Cash stays at least at ") + Money(g_lockCashAt));
            }
        }).Hint(L("Hält dein Bargeld mindestens auf dem Betrag (max. $20.000)", "Keeps your cash at least at the amount (max $20,000)")).Dim(!ok);
        RegisterModule(L("Bargeld-Sperre", "Cash lock"), &g_lockCash, [] { return Money(g_lockCashAt); });
        money.Toggle(L("BuckMe sperren", "Lock BuckMe"), &g_lockBank, [] {
            if (g_lockBank) {
                g_lockBankAt = std::clamp<std::int64_t>(g_amount, 1, W::kBankCap);
                Toast(L("BuckMe fällt nie unter ", "BuckMe never drops below ") + Money(g_lockBankAt));
            }
        }).Hint(L("Füllt BuckMe auf, sobald es unter den Betrag fällt", "Tops BuckMe up whenever it drops below the amount")).Dim(!ok);
        RegisterModule(L("BuckMe-Sperre", "BuckMe lock"), &g_lockBank, [] { return Money(g_lockBankAt); });
    }

    // ------------------------------------------------------------ story & missions
    {
        using story::kStory;
        using story::StoryNode;
        const char* needVh = L("Braucht ViceHook (kostenlos, github.com/0x000NULL/vicehook) neben ScriptHook VI. Nur in der freien Fahrt, nie während einer Mission",
                               "Needs ViceHook (free, github.com/0x000NULL/vicehook) next to ScriptHook VI. Free roam only, never during a mission");
        storyP.Section("Status");
        storyP.Info(L("Story-Werkzeuge", "Story tools"), [] { return std::string(story::g_vh.Ready() ? L("bereit (ViceHook)", "ready (ViceHook)") : L("ViceHook fehlt", "ViceHook missing")); })
            .Hint(L("Bestehen und Springen nutzen ViceHook. Ohne ViceHook gehen hier nur die Missions-Helfer", "Passing and jumping use ViceHook. Without it only the mission helpers work here"));
        storyP.Info(L("Story-Ablauf", "Story flow"), [] { return story::StateText(); });
        storyP.Info(L("Kapitel", "Chapter"), [] {
            const int c = story::Chapter();
            return c ? std::to_string(c) + " / 5" : std::string("—");
        });
        storyP.Section(L("Missions-Helfer", "Mission helpers"));
        storyP.Toggle(L("Missions-Modus", "Mission mode"), &g_missionMode, [tp] { SetMissionMode(*tp); })
            .Hint(L("Ein Schalter: Godmode, nie gesucht, unendlich Munition, Ausdauer, unzerstörbares und selbst reparierendes Auto. Aus = alles wie vorher",
                    "One switch: god mode, never wanted, infinite ammo, stamina, an indestructible self-repairing car. Off = everything as before"));
        RegisterModule(L("Missions-Modus", "Mission mode"), &g_missionMode);
        storyP.Button(L("Angreifer ausschalten", "Take down attackers"), [tp] { TakeDownAttackers(*tp); })
            .Hint(L("Alle, die dich gerade angreifen (150 m). Wer auf deiner Seite ist, bleibt", "Everyone attacking you right now (150 m). Anyone on your side stays"));
        storyP.Button(L("Zum Missionsziel (Wegpunkt)", "To the mission target (waypoint)"), [tp] {
            if (!tp->Activate("tp.waypoint")) Toast(L("Kein Wegpunkt: setz auf der Karte einen auf das Missions-Symbol", "No waypoint: set one on the mission icon on the map"));
        }).Hint(L("Setz auf der Karte einen Wegpunkt auf das Missions-Symbol und drück hier", "Set a waypoint on the mission icon on the map and press here"));
        b.Add(storyP, "player.clearwanted", L("Fahndung löschen", "Clear wanted level"));
        b.Add(storyP, "veh.repair", L("Fahrzeug reparieren", "Repair vehicle"));
        b.Add(storyP, "weapon.refill", L("Munition auffüllen", "Refill ammo"));
        storyP.Info(L("Laufende Mission sofort beenden", "End a running mission at once"), [] { return std::string(L("nicht möglich", "not possible")); })
            .Hint(L("Solange eine Mission läuft, hält das Spiel den Story-Ablauf an: von außen bestanden, liefe die Mission kaputt weiter. Bestehe Missionen bevor sie starten (unten)",
                    "While a mission runs the game holds the story flow: passed from outside, the mission would run on broken. Pass missions before they start (below)"));
        storyP.Section(L("Missionen bestehen", "Pass missions"));
        int offered = 0;
        std::vector<std::string> seen;
        for (const StoryNode& s : kStory) {
            if (!*s.title || !story::IsActive(s.node) || std::find(seen.begin(), seen.end(), s.title) != seen.end()) continue;
            seen.push_back(s.title);
            ++offered;
            const std::uint32_t node = s.node;
            const std::string title = s.title;
            Row& r = offers.Button(title, [node, title] { story::Pass(node, title); });
            r.Value([ch = s.chapter] { return std::string(L("Kapitel ", "Chapter ")) + std::to_string(ch); });
            r.Hint(std::string(L("ENTER zweimal = bestehen. Kann nicht rückgängig gemacht werden", "ENTER twice = pass. Can't be undone")) + (*s.id ? std::string("   ·   ") + s.id : std::string()));
            if (s.kind == 'S') r.Tag("STORY", WithA(Th().a, 170));
        }
        if (!offered)
            offers.Info(story::g_vh.Ready() ? L("Gerade wird nichts angeboten", "Nothing on offer right now") : L("ViceHook fehlt", "ViceHook missing"), [] { return std::string(); })
                .Hint(story::g_vh.Ready() ? L("Die Liste füllt sich, sobald das Spiel eine Mission anbietet (freie Fahrt)", "The list fills as soon as the game offers a mission (free roam)") : needVh);
        storyP.Sub(L("Angebotene Missionen", "Missions on offer"), offers).Tag(std::to_string(offered), Rgba(255, 255, 255, 34))
            .Hint(L("Die Missionen, die das Spiel gerade anbietet: eine wählen und bestehen, ohne sie zu spielen", "The missions the game offers right now: pick one and pass it without playing it"));
        storyP.Button(L("Nächste Story-Mission bestehen", "Pass the next story mission"), [] { story::PassNextStory(); })
            .Hint(std::string(L("Besteht die erste angebotene Hauptmission (ENTER zweimal). ", "Passes the first main mission on offer (ENTER twice). ")) + needVh);
        storyP.Sub(L("Selbststartende Missionen vormerken", "Arm missions that start by themselves"), armP)
            .Hint(L("Missionen, die von selbst losgehen: vorgemerkt werden sie bestanden, sobald sie kommen. Nach dem Laden eines Spielstands neu vormerken",
                    "Missions that start by themselves: armed, they are passed as they come. Arm again after loading a save"));
        storyP.Button(L("Vorgemerkte anzeigen", "Show armed missions"), [] { story::QueueLine("arm", ""); });
        storyP.Button(L("Vormerkungen löschen", "Clear armed missions"), [] { story::QueueLine("arm clear", ""); });
        storyP.Section(L("Springen", "Jump"));
        storyP.Sub(L("Zu Kapitel springen", "Jump to a chapter"), chapters).Hint(needVh);
        storyP.Sub(L("Zu Story-Mission springen", "Jump to a story mission"), missions).Hint(needVh);
        storyP.Button(L("Story abschließen", "Finish the story"), [] { story::FinishStory(); })
            .Tag("EXP", kExp)
            .Hint(L("Springt ans Finale und besteht dessen Schritte automatisch. Nicht im Spiel getestet: unbedingt vorher den Spielstand sichern",
                    "Jumps to the finale and passes its steps on its own. Not tested in game: back up your save first"));
        storyP.Section(L("Wichtig", "Important"));
        storyP.Info(L("Vorher Spielstand sichern", "Back up your save first"), [] { return std::string("!"); })
            .Hint(L("Bestehen und Springen kann man nicht rückgängig machen, und das Spiel speichert danach selbst (Autosave). Kopier vorher deinen Spielstand",
                    "Passing and jumping can't be undone, and the game saves on its own afterwards (autosave). Copy your save first"));
        // arm: missions that start by themselves
        seen.clear();
        for (const StoryNode& s : kStory) {
            if (!s.selfStart || !*s.title) continue;
            const std::string key = std::to_string(s.chapter) + s.title;
            if (std::find(seen.begin(), seen.end(), key) != seen.end()) continue;
            seen.push_back(key);
            std::vector<std::uint32_t> nodes;  // every node of that title in that chapter
            for (const StoryNode& o : kStory)
                if (o.chapter == s.chapter && o.selfStart && !std::strcmp(o.title, s.title)) nodes.push_back(o.node);
            const std::string title = s.title;
            armP.Button(std::string(L("Kap. ", "Ch. ")) + std::to_string(s.chapter) + ": " + title, [nodes, title] {
                if (!story::g_vh.Ready()) { Toast(L("Dafür muss ViceHook installiert sein (siehe LIESMICH)", "This needs ViceHook installed (see the readme)")); return; }
                std::string line = "arm";
                char h[16];
                for (std::uint32_t n : nodes) {
                    std::snprintf(h, sizeof(h), " 0x%08X", n);
                    line += h;
                }
                story::QueueLine(line, title + L(" vorgemerkt: wird bestanden, sobald sie startet", " armed: it is passed as soon as it starts"));
            }).Tag(s.kind == 'S' ? "STORY" : "", WithA(Th().a, 170));
        }
        // jumps
        for (int ch = 1; ch <= 5; ++ch) {
            const StoryNode* first = nullptr;
            int count = 0;
            seen.clear();
            for (const StoryNode& s : kStory) {
                if (s.chapter != ch || s.kind != 'S' || !*s.title) continue;
                if (!first) first = &s;
                if (std::find(seen.begin(), seen.end(), s.title) != seen.end()) continue;
                seen.push_back(s.title);
                ++count;
                const std::uint32_t node = s.node;
                const std::string title = s.title;
                Row& r = chPages[ch - 1]->Button(title, [node, title] { story::Jump(node, title); });
                if (*s.id) r.Value([id = std::string(s.id)] { return id; });
                r.Hint(L("ENTER zweimal = hierhin springen (nur freie Fahrt). Das Spiel speichert danach selbst", "ENTER twice = jump here (free roam only). The game saves on its own afterwards"));
            }
            if (!first) continue;
            const std::uint32_t node = first->node;
            const std::string title = std::string(L("Kapitel ", "Chapter ")) + std::to_string(ch);
            chapters.Button(title, [node, title] { story::Jump(node, title); })
                .Value([t1 = std::string(first->title)] { return t1; })
                .Hint(L("Springt an den Anfang des Kapitels (ENTER zweimal). Was dazwischen liegt, gilt danach als erledigt",
                        "Jumps to the start of the chapter (ENTER twice). What lies before counts as done afterwards"));
            missions.Sub(title, *chPages[ch - 1]).Tag(std::to_string(count), Rgba(255, 255, 255, 34));
        }
    }

    // ------------------------------------------------------------ weapons
    weapons.Section(L("Waffen bekommen", "Get weapons"));
    b.Add(weapons, "weapon.bestcollection", L("Größtes Waffen-Pack", "Largest weapon pack"),
          L("Ersetzt deine Waffen durch das größte Pack des Spiels (dauert ein paar Sekunden)", "Replaces your weapons with the game's largest pack (takes a few seconds)"));
    b.Add(weapons, "weapon.collection", L("Waffen-Pack", "Weapon pack"));
    b.Add(weapons, "weapon.giveall", L("Alle Waffen der Liste geben", "Give every listed weapon"));
    b.Add(weapons, "weapon.equip", L("Waffe ausrüsten", "Equip weapon"));
    b.Add(weapons, "weapon.givecount", L("Anzahl", "Amount"));
    b.Add(weapons, "weapon.give", L("Gewählte Waffe geben", "Give the selected weapon"));
    weapons.Section(L("Munition", "Ammo"));
    b.Add(weapons, "weapon.infclip", L("Unendlich Munition (kein Nachladen)", "Infinite ammo (no reload)"));
    b.Add(weapons, "weapon.autorefill", L("Munition immer voll", "Keep ammo full"));
    b.Add(weapons, "weapon.refill", L("Munition auffüllen", "Refill ammo"));
    b.Add(weapons, "weapon.fillclip", L("Magazin füllen", "Fill clip"));
    b.Add(weapons, "weapon.ammotype", L("Munitionstyp", "Ammo type"));
    b.Add(weapons, "weapon.setammo", L("Munition dieses Typs setzen", "Set ammo of that type"));
    b.Add(weapons, "weapon.removeammo", L("Alle Munition entfernen", "Remove all ammo"));
    weapons.Section(L("Sonstiges", "Other"));
    b.Add(weapons, "weapon.keepdrop", L("Waffen beim Tod behalten", "Keep weapons when dead"));
    b.Add(weapons, "weapon.drop", L("Aktuelle Waffe fallen lassen", "Drop current weapon"));
    b.Add(weapons, "weapon.hide", L("Waffen verstecken", "Hide weapons"));

    // ------------------------------------------------------------ teleport
    tele.Sub(L("Werkstätten", "Workshops"), workshops).Tag(std::to_string(std::size(kWorkshops)), Rgba(255, 255, 255, 34))
        .Hint(L("Tuning-Werkstätten mit Namen, die passende für dein Auto oder die nächste", "Tuning workshops by name, the right one for your car or the nearest"));
    tele.Sub(L("Besondere Orte", "Special places"), places)
        .Hint(L("Flughäfen, Militär, Polizei, Wahrzeichen, Clubs", "Airports, military, police, landmarks, clubs"));
    tele.Button(L("Zum Missionsziel (Wegpunkt)", "To the mission target (waypoint)"), [tp] {
        if (!tp->Activate("tp.waypoint")) Toast(L("Kein Wegpunkt: setz auf der Karte einen auf das Missions-Symbol", "No waypoint: set one on the mission icon on the map"));
    }).Hint(L("Setz auf der Karte einen Wegpunkt auf das Missions-Symbol und drück hier: das Spiel gibt die Missionsorte sonst nicht heraus",
              "Set a waypoint on the mission icon on the map and press here: the game does not hand out mission positions otherwise"));
    // ------------------------------------------------------------ workshops
    workshops.Button(L("Passende Werkstatt für mein Auto", "Right workshop for my car"), [tp] {
        std::string why;
        const int w = BestWorkshop(*tp, &why);
        if (w < 0) { Toast(L("Setz dich zuerst in das Auto", "Get in the car first")); return; }
        QueueTracker(tp->Context().veh);
        GoWorkshop(*tp, w);
    }).Value([tp] {
        const int w = BestWorkshop(*tp, nullptr);
        return w < 0 ? std::string(L("im Auto", "in a car")) : std::string(kWorkshops[w].name);
    }).Hint(L("Nach der Fahrzeugklasse (Empfehlung nach den Namen der Werkstätten). Du kommst mit dem Auto an, ohne Peilsender",
              "By the vehicle class (a recommendation from the workshops' names). You arrive with the car, without a tracker"));
    workshops.Button(L("Nächste Werkstatt", "Nearest workshop"), [tp] {
        if (!Has("GET_ENTITY_COORDS") || !trainer::Valid(tp->Context().ped)) return;
        if (tp->Context().inVehicle) QueueTracker(tp->Context().veh);
        GoWorkshop(*tp, NearestWorkshop(trainer::A::GET_ENTITY_COORDS(tp->Context().Target(), false)));
    });
    workshops.Section(L("Alle Werkstätten", "All workshops"));
    for (int i = 0; i < static_cast<int>(std::size(kWorkshops)); ++i) {
        const Workshop& w = kWorkshops[i];
        Row& r = workshops.Button(w.name, [tp, i] {
            if (tp->Context().inVehicle) QueueTracker(tp->Context().veh);
            GoWorkshop(*tp, i);
        });
        r.Value([i] { return std::string(kWorkshops[i].area); });
        r.Hint(std::string(L("Ideal für: ", "Best for: ")) + (de ? w.forDe : w.forEn) + (w.unconfirmed ? L("   ·   Ort nicht bestätigt", "   ·   place not confirmed") : ""));
        if (w.unconfirmed) r.Tag("?", Rgba(255, 255, 255, 40));
    }
    // ------------------------------------------------------------ special places
    for (int c = 0; c < PcCount; ++c) {
        int n = 0;
        for (const Spot& s : kSpots) n += s.cat == c ? 1 : 0;
        places.Sub(PlaceCatName(c), *placePages[c]).Tag(std::to_string(n), Rgba(255, 255, 255, 34));
        for (int i = 0; i < static_cast<int>(std::size(kSpots)); ++i) {
            const Spot& s = kSpots[i];
            if (s.cat != c) continue;
            Row& r = placePages[c]->Button(s.name, [tp, i] { GoTo(*tp, kSpots[i].x, kSpots[i].y, 0.0f, std::string(kSpots[i].name) + "  ·  " + kSpots[i].area); });
            r.Value([i] { return std::string(kSpots[i].area); });
            if (s.unconfirmed) r.Tag("?", Rgba(255, 255, 255, 40)).Hint(L("Ort nicht bestätigt: kann daneben liegen", "Place not confirmed: may be off"));
        }
        if (c == PcNight)
            placePages[c]->Info(L("Strip-Clubs", "Strip clubs"), [] { return std::string(L("nicht in den Ortsdaten", "not in the place data")); })
                .Hint(L("Die Ortsdaten kennen keine Strip-Clubs. Fahr einmal hin und speichere die Stelle unter Teleport > Gespeicherte Orte (→)",
                        "The place data has no strip clubs. Drive there once and save the spot under Teleport > Saved places (→)"));
    }
    places.Info(L("Quelle", "Source"), [] { return std::string("map.gtadb.org (CC BY 4.0)"); })
        .Hint(L("Positionen von der Community: ungefähr, du landest auf dem Boden daneben", "Community positions: approximate, you land on the ground next to them"));
    tele.Section(L("Schnell", "Quick"));
    b.Add(tele, "tp.waypoint", L("Zum Wegpunkt", "To waypoint"));
    b.Add(tele, "tp.clearwaypoint", L("Wegpunkt entfernen", "Remove waypoint"));
    b.Add(tele, "teleport.tosecond", L("Zum anderen Charakter", "To the other character"));
    tele.Section(L("Gespeicherte Orte", "Saved places"));
    for (int i = 0; i < kPlaces; ++i) {
        char lbl[96];
        if (g_cfg.placeSet[i])
            std::snprintf(lbl, sizeof(lbl), "%s %d   ·   %.0f, %.0f", L("Ort", "Place"), i + 1, g_cfg.place[i][0], g_cfg.place[i][1]);
        else
            std::snprintf(lbl, sizeof(lbl), "%s %d   ·   %s", L("Ort", "Place"), i + 1, L("leer", "empty"));
        Row& r = tele.Button(lbl, [tp, i] {
            if (!g_cfg.placeSet[i]) { Toast(L("Leer: mit → hier speichern", "Empty: press → to save here")); return; }
            TeleportTo(*tp, g_cfg.place[i][0], g_cfg.place[i][1], g_cfg.place[i][2], g_cfg.place[i][3]);
        });
        r.right = [tp, i] {
            const trainer::Ctx& c = tp->Context();
            if (!trainer::Valid(c.ped) || !Has("GET_ENTITY_COORDS")) return;
            const Vec3 p = trainer::A::GET_ENTITY_COORDS(c.Target(), true);
            g_cfg.place[i][0] = p.x, g_cfg.place[i][1] = p.y, g_cfg.place[i][2] = p.z - (c.inVehicle ? 0.5f : 1.0f);
            g_cfg.place[i][3] = Has("GET_ENTITY_HEADING") ? trainer::A::GET_ENTITY_HEADING(c.Target()) : 0.0f;
            g_cfg.placeSet[i] = true;
            SaveConfig();
            g_rebuild = true;
            Toast(std::string(L("Ort ", "Place ")) + std::to_string(i + 1) + L(" gespeichert", " saved"));
        };
        r.Hint(L("ENTER hinteleportieren   ·   → aktuelle Position hier speichern (bleibt nach Neustart)",
                 "ENTER teleport there   ·   → save the current position here (kept after a restart)"));
    }
    tele.Section(L("Schritte", "Steps"));
    b.Add(tele, "tp.step", L("Schrittweite / Fluggeschwindigkeit (m)", "Step / fly speed (m)"));
    b.Add(tele, "tp.forward", L("Nach vorne", "Forward"));
    b.Add(tele, "tp.up", L("Nach oben", "Up"));
    b.Add(tele, "tp.down", L("Nach unten", "Down"));
    tele.Section(L("Fliegen", "Flying"));
    b.Add(tele, "tp.noclip", L("No-Clip (frei fliegen)", "No-clip (fly free)"));
    b.Add(tele, "tp.heading", L("Blickrichtung (Grad)", "Heading (degrees)"));
    tele.Section(L("Koordinaten", "Coordinates"));
    b.Add(tele, "tp.fill", L("Aktuelle Position übernehmen", "Copy current position"));
    b.Add(tele, "tp.x", "X");
    b.Add(tele, "tp.y", "Y");
    b.Add(tele, "tp.z", "Z");
    b.Add(tele, "tp.go", L("Zu X Y Z", "Go to X Y Z"));
    b.Add(tele, "tp.streamed", L("Zu X Y Z (lädt die Gegend)", "Go to X Y Z (loads the area)"));

    // ------------------------------------------------------------ world
    world.Section(L("Zeit", "Time"));
    b.Add(world, "time.preset", L("Tageszeit", "Time of day"));
    b.Add(world, "time.hour", L("Stunde", "Hour"));
    b.Add(world, "time.minute", L("Minute", "Minute"));
    b.Add(world, "time.plus1", L("+1 Stunde", "+1 hour"));
    b.Add(world, "time.minus1", L("-1 Stunde", "-1 hour"));
    b.Add(world, "time.pause", L("Uhrzeit einfrieren", "Freeze clock"));
    b.Add(world, "time.sync", L("Echte Uhrzeit", "Follow system clock"));
    world.Section(L("Zeitlupe", "Slow motion"));
    b.Add(world, "time.scale", L("Spielgeschwindigkeit", "Game speed"));
    b.Add(world, "time.holdscale", L("Zeitlupe an", "Slow motion on"));
    b.Add(world, "world.pause", L("Welt anhalten", "Pause the world"));
    world.Section(L("Wetter", "Weather"));
    b.Add(world, "weather.type", L("Wetter", "Weather"));
    b.Add(world, "weather.hold", L("Wetter halten", "Hold weather"));
    b.Add(world, "weather.random", L("Zufälliges Wetter", "Random weather"));
    b.Add(world, "weather.cycle", L("Wetter-Wechsel (Timer)", "Weather cycle (timer)"));
    b.Add(world, "weather.cyclemin", L("Minuten pro Wechsel", "Minutes per change"));
    b.Add(world, "weather.rain", L("Regen", "Rain"));
    b.Add(world, "weather.wind", L("Wind", "Wind"));
    b.Add(world, "weather.winddir", L("Windrichtung", "Wind direction"));
    b.Add(world, "weather.clear", L("Wetter zurücksetzen", "Clear weather override"));
    world.Section(L("Verkehr & Leute", "Traffic & people"));
    b.Add(world, "world.traffic", L("Verkehrsdichte", "Traffic density"));
    b.Add(world, "world.holdtraffic", L("Verkehrsdichte anwenden", "Apply traffic density"));
    b.Add(world, "world.peds", L("Fußgängerdichte", "Pedestrian density"));
    b.Add(world, "world.holdpeds", L("Fußgängerdichte anwenden", "Apply pedestrian density"));
    b.Add(world, "world.holdambient", L("Auch für Umgebungs-NPCs", "Also for ambient peds"));
    b.Add(world, "world.nocops", L("Keine Streifenpolizei", "No random police"));
    b.Add(world, "world.notrains", L("Keine Züge", "No random trains"));
    b.Add(world, "world.noboats", L("Keine Boote", "No random boats"));
    b.Add(world, "world.flee", L("Alle fliehen vor mir", "Everyone flees from me"));
    world.Section(L("Umgebung", "Surroundings"));
    b.Add(world, "world.radius", L("Radius (m)", "Radius (m)"));
    b.Add(world, "world.cleararea", L("Gegend räumen", "Clear area"));
    b.Add(world, "world.repairvehicles", L("Autos in der Nähe reparieren", "Repair nearby vehicles"));
    b.Add(world, "world.launchvehicles", L("Autos in der Nähe hochschleudern", "Launch nearby vehicles"));
    b.Add(world, "world.explodevehicles", L("Autos in der Nähe sprengen", "Explode nearby vehicles"));
    b.Add(world, "world.deletevehicles", L("Autos in der Nähe löschen", "Delete nearby vehicles"));
    b.Add(world, "world.freezepeds", L("Fußgänger anhalten", "Stop nearby pedestrians"));
    b.Add(world, "world.killpeds", L("Fußgänger töten", "Kill nearby pedestrians"));
    b.Add(world, "world.deletepeds", L("Fußgänger löschen", "Delete nearby pedestrians"));
    b.Add(world, "world.stopfires", L("Feuer löschen", "Put out fires"));
    b.Add(world, "world.gravity", L("Schwerkraft für Autos", "Gravity for vehicles"));
    world.Section(L("Explosion", "Explosion"));
    b.Add(world, "world.explosiontype", L("Explosionstyp", "Explosion type"));
    b.Add(world, "world.explosion", L("Explosion vor mir", "Explosion ahead"));

    // ------------------------------------------------------------ camera & look
    look.Section(L("Kamera", "Camera"));
    b.Add(look, "misc.freecam", L("Freie Kamera (zum Filmen)", "Free camera (for filming)"));
    b.Add(look, "misc.freecamspeed", L("Kamera-Geschwindigkeit", "Camera speed"));
    b.Add(look, "misc.freecamfov", L("Sichtfeld", "Field of view"));
    b.Add(look, "misc.noshake", L("Kein Kamerawackeln", "No camera shake"));
    b.Add(look, "misc.camshake", L("Kamerawackeln", "Camera shake"));
    b.Add(look, "misc.stopshake", L("Wackeln stoppen", "Stop shake"));
    look.Section(L("Farbfilter", "Colour filter"));
    b.Add(look, "misc.filter", L("Filter", "Filter"));
    b.Add(look, "misc.filterhold", L("Filter behalten", "Keep filter"));
    b.Add(look, "misc.tcstrength", L("Filterstärke", "Filter strength"));
    b.Add(look, "misc.clearfx", L("Effekte entfernen", "Clear screen effects"));
    look.Section("Radio");
    b.Add(look, "misc.radionext", L("Nächster Sender", "Next station"));

    // ------------------------------------------------------------ clothes (from CocoGameOver Menu)
    {
        const bool ok = OutfitNatives();
        clothes.Button(L("Aktuelle Kleidung speichern", "Save the clothes I am wearing"), [] {
            std::uint32_t ch = 0;
            const int w = Who(ch);
            if (w < 0) { Toast(L("Nur als Jason oder Lucia", "Only as Jason or Lucia")); return; }
            int slot = 0;
            while (slot < kOutfitSlots && g_outfits[w][slot]) ++slot;
            if (slot == kOutfitSlots) { Toast(L("Schon 6 Outfits: lösche eins", "Already 6 outfits: delete one")); return; }
            g_outfits[w][slot] = static_cast<std::uint32_t>(trainer::A::_GET_PERSCHAR_OUTFIT(ch));
            SaveOutfits();
            g_rebuild = true;
            char m[96];
            std::snprintf(m, sizeof(m), L("Outfit auf Platz %d gespeichert", "Outfit saved to slot %d"), slot + 1);
            Toast(m);
        }).Hint(L("Im Kleiderschrank oder Laden anziehen, hier speichern, später überall anziehen", "Dress up in a wardrobe or shop, save it here, wear it later anywhere")).Dim(!ok);
        bool any = false;
        for (int w = 0; w < 2; ++w)
            for (int i = 0; i < kOutfitSlots; ++i) {
                if (!g_outfits[w][i]) continue;
                if (!any) clothes.Section(L("Meine Outfits", "My outfits"));
                any = true;
                char lbl[48];
                std::snprintf(lbl, sizeof(lbl), "%s %d", w == 0 ? "Jason" : "Lucia", i + 1);
                clothes.Button(lbl, [w, i] {
                    std::uint32_t ch = 0;
                    if (Who(ch) != w) { Toast(w == 0 ? L("Das ist Jasons Outfit", "That is Jason's outfit") : L("Das ist Lucias Outfit", "That is Lucia's outfit")); return; }
                    WearOutfit(g_outfits[w][i]);
                }).Hint(L("Anziehen", "Wear it")).Dim(!ok);
            }
        if (any)
            clothes.Button(L("Gespeicherte Outfits löschen", "Delete saved outfits"), [] {
                std::memset(g_outfits, 0, sizeof(g_outfits));
                SaveOutfits();
                g_rebuild = true;
            });
        clothes.Section(L("Outfits des Spiels", "Game outfits"));
        clothes.Button(L("Jason: Angel-Look (oben ohne)", "Jason: fishing look (shirtless)"), [] {
            std::uint32_t ch = 0;
            if (Who(ch) != 0) { Toast(L("Nur als Jason", "Only as Jason")); return; }
            WearOutfit(0x88E30CA0u);
        }).Dim(!ok);
    }

    // ------------------------------------------------------------ stashes (from CocoGameOver Menu)
    {
        const bool ok = b.Usable("spawn.object");
        struct Loot { const char* model; const char* de; const char* en; };
        static const Loot kLoot[] = {{"prop_am_com_drugs_coke_bagged_01a", "Kokain (Beutel 1)", "Cocaine (bag 1)"},
                                     {"prop_am_com_drugs_coke_bagged_01b", "Kokain (Beutel 2)", "Cocaine (bag 2)"},
                                     {"prop_am_com_drugs_coke_bagged_crowex_01a", "Kokain (Crowex)", "Cocaine (Crowex)"},
                                     {"prop_am_com_drugs_meth_bagged_01a", "Meth", "Meth"},
                                     {"prop_am_com_drugs_weed_bagged_01a", "Gras", "Weed"},
                                     {"prop_am_com_drugs_ecstacy_bagged_01a", "Ecstasy", "Ecstasy"},
                                     {"prop_am_com_drugs_pharma_bagged_01a", "Pillen", "Pharma pills"}};
        stash.Section(L("Drogen", "Drugs"));
        for (const Loot& it : kLoot) {
            std::string model = it.model;
            stash.Button(L(it.de, it.en), [tp, model] {
                g_lootWatch = true;
                Toast(tp->SpawnNearby("spawn.object", model) ? L("Liegt vor dir: mit Y aufheben", "On the ground in front of you: pick it up with Y")
                                                             : L("Konnte nicht erstellt werden", "Could not create it"));
            }).Hint(it.model).Dim(!ok);
        }
        stash.Section(L("Aufräumen", "Clean up"));
        stash.Button(L("Alijos in der Nähe löschen", "Delete stash items nearby"), [] { g_deleteLoot = true; })
            .Hint(L("Entfernt die mit dem Menü erstellten Pakete im Umkreis von 60 m", "Removes packages made with the menu within 60 m"));
    }

    // ------------------------------------------------------------ npcs & objects
    npcs.Section(L("Story-Charaktere", "Story characters"));
    b.Add(npcs, "spawn.character", L("Charakter", "Character"));
    b.Add(npcs, "spawn.charspawn", L("Hier spawnen", "Spawn here"));
    b.Add(npcs, "spawn.charbring", L("Herholen", "Bring here"));
    b.Add(npcs, "spawn.chardespawn", L("Wegschicken", "Despawn"));
    npcs.Section(L("Kopien", "Copies"));
    b.Add(npcs, "spawn.clone", L("Mich klonen", "Clone me"));
    b.Add(npcs, "spawn.pedcopy", L("Nächsten NPC kopieren", "Copy the nearest ped"));
    b.Add(npcs, "spawn.objectcopy", L("Nächstes Objekt kopieren", "Copy the nearest object"));
    npcs.Section(L("Aufräumen", "Clean up"));
    b.Add(npcs, "spawn.deletepeds", L("NPCs in der Nähe löschen", "Delete nearby peds"));
    b.Add(npcs, "spawn.deletevehicles", L("Fahrzeuge in der Nähe löschen", "Delete nearby vehicles"));

    // ------------------------------------------------------------ settings
    settings.Section(L("Sprache & Steuerung", "Language & controls"));
    settings.Choice(L("Sprache", "Language"), &g_cfg.lang, {"Deutsch", "English"}, [] {
        SaveConfig();
        g_rebuild = true;
    });
    {
        std::vector<std::string> keys;
        for (const KeyName& k : kMenuKeys) keys.push_back(k.name);
        settings.Choice(L("Menü-Taste", "Menu key"), &g_cfg.menuKey, keys, [] { SaveConfig(); })
            .Hint(L("Gilt sofort. F5-F10 gehören Vodka. Controller: immer RB + links", "Applies at once. F5-F10 belong to Vodka. Controller: always RB + left"));
    }
    settings.Sub("Hotkeys", hotkeys).Hint(L("Tasten für Godmode, Reparieren, No-Clip, Horn Boost ...", "Keys for god mode, repair, no-clip, Horn Boost ..."));
    settings.Section(L("Design", "Design"));
    {
        std::vector<std::string> themes;
        for (const Theme& th : kThemes) themes.push_back(de ? th.de : th.en);
        settings.Choice(L("Farbschema", "Colour theme"), &g_cfg.theme, themes, [] { SaveConfig(); g_rebuild = true; });
    }
    settings.Choice(L("Menü-Position", "Menu position"), &g_cfg.side, {L("Rechts", "Right"), L("Links", "Left")}, [] { SaveConfig(); });
    settings.Int(L("Menü-Größe", "Menu size"), &g_cfg.scale, 70, 140, 5, [] { SaveConfig(); }).Unit("%");
    settings.Section("Array List");
    settings.Toggle(L("Array List anzeigen", "Show array list"), &g_cfg.arrayList, [] { SaveConfig(); })
        .Hint(L("Liste der eingeschalteten Module am Bildschirmrand", "List of the modules that are on, at the screen edge"));
    settings.Choice(L("Position", "Position"), &g_cfg.arraySide, {L("Oben rechts", "Top right"), L("Oben links", "Top left")}, [] { SaveConfig(); });
    settings.Toggle(L("Ausblenden, wenn Menü offen", "Hide while the menu is open"), &g_cfg.arrayHideOpen, [] { SaveConfig(); });
    settings.Toggle(L("Wasserzeichen", "Watermark"), &g_cfg.watermark, [] { SaveConfig(); });
    settings.Section(L("Erweitert", "Advanced"));
    settings.Toggle(L("Experimentelle Optionen", "Experimental options"), &g_cfg.experimental, [tp] {
        tp->settings.allowExperimental = g_cfg.experimental;
        SaveConfig();
        g_rebuild = true;
    }).Hint(L("Zeigt mehr Optionen, die im Spiel noch nicht bestätigt sind: können fehlschlagen", "Shows more options not yet confirmed in game: they may fail"));

    // ------------------------------------------------------------ hotkeys
    {
        std::vector<std::string> keys;
        for (const KeyName& k : kHotKeys) keys.push_back(k.name);
        const char* names[HkCount] = {"Godmode",
                                      L("Reparieren", "Repair"),
                                      "No-Clip",
                                      "Horn Boost",
                                      L("Heilen", "Heal"),
                                      L("Fahndung löschen", "Clear wanted"),
                                      L("Zum Wegpunkt", "To waypoint"),
                                      L("Letztes Auto spawnen", "Spawn last car"),
                                      L("Zeitlupe", "Slow motion"),
                                      L("Auto umdrehen", "Flip car")};
        hotkeys.Section(L("Taste pro Aktion (nur bei geschlossenem Menü)", "Key per action (menu closed only)"));
        for (int h = 0; h < HkCount; ++h)
            hotkeys.Choice(names[h], &g_cfg.hot[h], keys, [] { SaveConfig(); }).Hint(L("- = keine Taste. Nicht dieselbe wie die Menü-Taste", "- = no key. Not the same as the menu key"));
    }

    // ------------------------------------------------------------ about
    about.Info("Proxy Menu", [] { return std::string("v") + kVersion; }).Hint(L("Story-Modus-Menü für GTA VI auf dem PC (Vodka)", "Story mode menu for GTA VI on PC (Vodka)"));
    about.Info(L("Menü-Taste", "Menu key"), [] { return std::string(MenuKeyName()) + L("  ·  Controller RB + ◄", "  ·  controller RB + ◄"); });
    about.Info(L("Nur Story-Modus", "Story mode only"), [] { return std::string(L("offline", "offline")); })
        .Hint(L("Bei einer Online-Sitzung schaltet sich alles selbst ab", "Everything switches itself off in an online session"));
    about.Section("Credits");
    about.Info("CocoGameOver Menu", [] { return std::string("GPL-3.0"); }).Hint(L("Grundlage dieses Menüs (CocoGameOver)", "The base of this menu (CocoGameOver)"));
    about.Info("ScriptHook VI", [] { return std::string("GPL-3.0"); }).Hint(L("Plugin-Kern und Trainer-Engine", "Plugin core and trainer engine"));
    about.Info("Kerosene", [] { return std::string("MIT"); })
        .Hint(L("Geld-Funktionen: Copyright (c) 2026 ACDevkit und die Kerosene-Mitwirkenden", "Money functions: Copyright (c) 2026 ACDevkit and the Kerosene contributors"));
    about.Info(L("Quellcode", "Source code"), [] { return std::string("GPL-3.0"); }).Hint(L("Liegt dem Download bei (quellcode.zip)", "Included with the download (quellcode.zip)"));
    return menu;
}

// ====================================================================== rendering
struct MenuAnim {
    float selY = -1.0f;
    int page = -1, cur = -1;
    std::uint32_t selAt = 0;
};
MenuAnim g_anim;

float RowH(const Gfx& g, const Row& r) { return r.kind == RK::Section ? g.Y(30) : g.Y(40); }

std::string ValueText(const Row& r) {
    char b[64];
    if (r.kind == RK::Int && r.iv) std::snprintf(b, sizeof(b), "%d", *r.iv);
    else if (r.kind == RK::Float && r.fv) std::snprintf(b, sizeof(b), "%.*f", r.dec, *r.fv);
    else return {};
    std::string s = b;
    if (!r.unit.empty()) s += " " + r.unit;
    return s;
}

// Draws one row's right-hand widget; returns its width.
float DrawWidget(Gfx& g, const Menu& m, const Row& r, float xr, float y, float h, bool sel) {
    const Theme& th = Th();
    const Color accent = th.a;
    const float cy = y + h * 0.5f;
    switch (r.kind) {
        case RK::Sub: {
            g.TextIn("›", xr, y, h, 0.34f, Font::Bold, sel ? accent : kDim, Align::Right);
            return g.TW("›", 0.34f, Font::Bold);
        }
        case RK::Toggle: {
            const bool on = r.on && *r.on;
            const float w = g.X(44), bh = g.Y(20), x = xr - w, by = cy - bh * 0.5f;
            if (on) {
                g.Rect(x, by, w, bh, WithA(accent, 70));
                g.Outline(x, by, w, bh, accent);
                g.Rect(x + w - g.X(3) - g.X(16), by + g.Y(3), g.X(16), bh - g.Y(6), Rgba(255, 255, 255));
            } else {
                g.Rect(x, by, w, bh, Rgba(255, 255, 255, 14));
                g.Outline(x, by, w, bh, WithA(kDim, 150));
                g.Rect(x + g.X(3), by + g.Y(3), g.X(16), bh - g.Y(6), kDim);
            }
            return w;
        }
        case RK::Int:
        case RK::Float: {
            float t = 0.0f;
            if (r.kind == RK::Int && r.iv && r.imax > r.imin) t = static_cast<float>(*r.iv - r.imin) / static_cast<float>(r.imax - r.imin);
            if (r.kind == RK::Float && r.fv && r.fmax > r.fmin) t = (*r.fv - r.fmin) / (r.fmax - r.fmin);
            t = std::clamp(t, 0.0f, 1.0f);
            const float w = g.X(120), x = xr - w, th2 = g.Y(4);
            g.Rect(x, cy - th2 * 0.5f, w, th2, Rgba(255, 255, 255, 26));
            const int n = 10;
            for (int i = 0; i < n; ++i) {
                const float x0 = x + w * t * i / n, x1 = x + w * t * (i + 1) / n;
                g.Rect(x0, cy - th2 * 0.5f, x1 - x0, th2, Mix(th.a, th.b, (i + 0.5f) / n));
            }
            g.Rect(x + w * t - g.X(4), cy - g.Y(7), g.X(8), g.Y(14), sel ? Rgba(255, 255, 255) : Rgba(200, 204, 220));
            const std::string v = ValueText(r);
            g.TextIn(v, x - g.X(12), y, h, 0.25f, Font::Bold, sel ? kText : kDim, Align::Right);
            return w + g.X(12) + g.TW(v, 0.25f, Font::Bold);
        }
        case RK::Choice: {
            const std::string v = r.iv && !r.opts.empty() ? r.opts[static_cast<std::size_t>(std::clamp(*r.iv, 0, static_cast<int>(r.opts.size()) - 1))] : std::string();
            const std::string fit = g.Fit(v, g.X(190), 0.27f, Font::Bold);
            const float aw = g.TW("›", 0.3f, Font::Bold), vw = g.TW(fit, 0.27f, Font::Bold);
            g.TextIn("›", xr, y, h, 0.3f, Font::Bold, sel ? accent : kDimmer, Align::Right);
            g.TextIn(fit, xr - aw - g.X(10), y, h, 0.27f, Font::Bold, sel ? kText : kDim, Align::Right);
            g.TextIn("‹", xr - aw - g.X(20) - vw, y, h, 0.3f, Font::Bold, sel ? accent : kDimmer, Align::Right);
            return aw * 2 + vw + g.X(20);
        }
        case RK::Number: {
            const bool edit = sel && m.editing;
            std::string digits = edit ? m.buf : (r.num ? std::to_string(*r.num) : "0");
            if (digits.empty()) digits = "";
            // grouped display, and where each digit sits in it
            std::string shown = "$";
            std::vector<std::size_t> at;
            const char sep = g_cfg.lang == 1 ? ',' : '.';
            for (std::size_t i = 0; i < digits.size(); ++i) {
                if (i && (digits.size() - i) % 3 == 0) shown += sep;
                at.push_back(shown.size());
                shown += digits[i];
            }
            const float w = g.X(180), bh = g.Y(26), x = xr - w, by = cy - bh * 0.5f;
            g.Rect(x, by, w, bh, Rgba(0, 0, 0, 130));
            g.Outline(x, by, w, bh, edit ? accent : sel ? WithA(accent, 120) : WithA(kDim, 110));
            const float ts = 0.27f, tx = xr - g.X(10);
            g.TextIn(shown, tx, by, bh, ts, Font::Bold, edit ? Rgba(255, 255, 255) : kText, Align::Right);
            if (edit) {
                const float total = g.TW(shown, ts, Font::Bold), x0 = tx - total;
                if (!digits.empty() && !m.fresh) {
                    const int p = std::clamp(m.pos, 0, static_cast<int>(digits.size()) - 1);
                    const float dx = x0 + g.TW(shown.substr(0, at[static_cast<std::size_t>(p)]), ts, Font::Bold);
                    const float dw = g.TW(shown.substr(at[static_cast<std::size_t>(p)], 1), ts, Font::Bold);
                    g.Rect(dx, by + bh - g.Y(5), dw, g.Y(2), accent);
                } else if ((NowMs() / 450) % 2 == 0) {
                    g.Rect(tx + g.X(3), by + g.Y(5), g.X(2), bh - g.Y(10), accent);
                }
                if (m.fresh && !digits.empty()) g.Rect(x0 - g.X(3), by + g.Y(4), total + g.X(6), bh - g.Y(8), WithA(accent, 50));
            }
            return w;
        }
        case RK::Info:
        case RK::Button: {
            if (!r.val) return 0.0f;
            const std::string v = g.Fit(r.val(), g.X(240), 0.26f, Font::Bold);
            g.TextIn(v, xr, y, h, 0.26f, Font::Bold, r.kind == RK::Info ? (sel ? accent : WithA(accent, 220)) : kDim, Align::Right);
            return g.TW(v, 0.26f, Font::Bold);
        }
        default: return 0.0f;
    }
}

struct Frame {
    float x, y, w, bottom;
};

Frame DrawMenu(Gfx& g, Menu& m, float dt) {
    const Theme& th = Th();
    const float W = g.X(500);
    const float x = g_cfg.side == 0 ? 1.0f - g.X(64) - W : g.X(64);
    float y = g.Y(80);
    const std::uint32_t now = NowMs();

    // ---------------- header
    const float hh = g.Y(118);
    g.Rect(x, y, W, hh, Rgba(6, 7, 13, 246));
    g.HGrad(x, y, W, hh, WithA(th.a, 62), WithA(th.c, 46), 24);
    for (int i = 0; i < 6; ++i) g.Rect(x, y + hh * (0.4f + i * 0.1f), W, hh * 0.1f, Rgba(0, 0, 0, 14 + i * 12));
    for (int px = 25; px < 500; px += 25) g.Rect(x + g.X(static_cast<float>(px)), y, g.X(1), hh, Rgba(255, 255, 255, 9));
    for (int py = 24; py < 118; py += 24) g.Rect(x, y + g.Y(static_cast<float>(py)), W, g.Y(1), Rgba(255, 255, 255, 9));
    for (int py = 1; py < 118; py += 4) g.Rect(x, y + g.Y(static_cast<float>(py)), W, g.Y(1), Rgba(0, 0, 0, 40));
    {  // corner brackets
        const float L1 = g.X(14), L2 = g.Y(14), tx = g.X(2), ty = g.Y(2), in = g.X(8), inY = g.Y(8);
        const Color c = WithA(th.a, 230);
        g.Rect(x + in, y + inY, L1, ty, c), g.Rect(x + in, y + inY, tx, L2, c);
        g.Rect(x + W - in - L1, y + inY, L1, ty, c), g.Rect(x + W - in - tx, y + inY, tx, L2, c);
        g.Rect(x + in, y + hh - inY - ty, L1, ty, c), g.Rect(x + in, y + hh - inY - L2, tx, L2, c);
        g.Rect(x + W - in - L1, y + hh - inY - ty, L1, ty, c), g.Rect(x + W - in - tx, y + hh - inY - L2, tx, L2, c);
    }
    const float ts = 0.98f, tx = x + g.X(28), ty = y + g.Y(16);
    const float jitter = (now / 90) % 37 == 0 ? g.X(2) : 0.0f;  // a short glitch now and then
    g.Text("PROXY", tx - g.X(3) - jitter, ty, ts, Font::Display, WithA(th.a, 215));
    g.Text("PROXY", tx + g.X(3) + jitter, ty, ts, Font::Display, WithA(th.c, 215));
    g.Text("PROXY", tx, ty, ts, Font::Display, Rgba(255, 255, 255));
    const float tw = g.TW("PROXY", ts, Font::Display);
    {
        const float mx = tx + tw + g.X(14), my = y + g.Y(34), mh = g.Y(26), mw = g.TW("MENU", 0.27f, Font::Bold) + g.X(18);
        g.Rect(mx, my, mw, mh, WithA(th.a, 34));
        g.Outline(mx, my, mw, mh, th.a);
        g.TextIn("MENU", mx + mw * 0.5f, my, mh, 0.27f, Font::Bold, th.a, Align::Center);
    }
    g.Text(std::string("v") + kVersion + "   ·   STORY MODE   ·   " + MenuKeyName(), tx + g.X(2), y + g.Y(86), 0.205f, Font::Bold, Rgba(170, 176, 200));
    g.Text("0x50 52 4F 58 59", x + W - g.X(24), y + g.Y(20), 0.18f, Font::Regular, kDim, Align::Right);
    g.Text("SHVI  ·  1.0.2.1", x + W - g.X(24), y + g.Y(38), 0.18f, Font::Bold, WithA(th.a, 210), Align::Right);
    for (int i = 0; i < 4; ++i) {  // signal bars
        const float bw = g.X(5), bhh = g.Y(6.0f + 4.0f * i), bx = x + W - g.X(24) - (3 - i) * g.X(8) - bw;
        g.Rect(bx, y + g.Y(100) - bhh, bw, bhh, i < 3 || (now / 600) % 2 ? th.a : WithA(th.a, 60));
    }
    y += hh;
    g.Stripe(x, y, W, g.Y(4), 28);
    y += g.Y(4);

    // ---------------- breadcrumb
    Page& p = m.Cur();
    m.Fix(p);
    const float bh = g.Y(36);
    g.Rect(x, y, W, bh, kPanel2);
    {
        float bx = x + g.X(20);
        for (std::size_t k = 0; k < m.stack.size(); ++k) {
            const bool last = k + 1 == m.stack.size();
            const std::string seg = k == 0 ? "PROXY" : m.pages[static_cast<std::size_t>(m.stack[k])]->title;
            const std::string fit = g.Fit(seg, g.X(200), 0.22f, Font::Bold);
            g.TextIn(fit, bx, y, bh, 0.22f, Font::Bold, last ? th.a : kDim);
            bx += g.TW(fit, 0.22f, Font::Bold);
            if (!last) {
                g.TextIn("  ›  ", bx, y, bh, 0.22f, Font::Bold, kDimmer);
                bx += g.TW("  ›  ", 0.22f, Font::Bold);
            }
        }
        int selectable = 0, idx = 0;
        for (int i = 0; i < static_cast<int>(p.rows.size()); ++i)
            if (Menu::Selectable(p.rows[static_cast<std::size_t>(i)])) {
                ++selectable;
                if (i <= p.cur) idx = selectable;
            }
        char cnt[32];
        std::snprintf(cnt, sizeof(cnt), "%d / %d", idx, selectable);
        g.TextIn(cnt, x + W - g.X(20), y, bh, 0.22f, Font::Bold, kDim, Align::Right);
    }
    y += bh;

    // ---------------- rows
    const int n = static_cast<int>(p.rows.size());
    const int maxVis = 11;
    if (p.cur >= 0) {
        if (p.cur < p.top) p.top = p.cur;
        if (p.cur >= p.top + maxVis) p.top = p.cur - maxVis + 1;
        // keep a section heading above the first visible row when it fits
        if (p.top > 0 && p.rows[static_cast<std::size_t>(p.top - 1)].kind == RK::Section && p.cur - (p.top - 1) < maxVis) --p.top;
    }
    p.top = std::clamp(p.top, 0, std::max(0, n - maxVis));
    const int last = std::min(n, p.top + maxVis);
    float areaH = 0.0f;
    for (int i = p.top; i < last; ++i) areaH += RowH(g, p.rows[static_cast<std::size_t>(i)]);
    if (n == 0) areaH = g.Y(40);
    g.Rect(x, y, W, areaH, kPanel);
    // selection bar (slides between rows)
    float selTarget = y;
    for (int i = p.top; i < last && i < p.cur; ++i) selTarget += RowH(g, p.rows[static_cast<std::size_t>(i)]);
    if (g_anim.page != m.stack.back() || g_anim.selY < 0.0f) g_anim.selY = selTarget;
    if (g_anim.cur != p.cur || g_anim.page != m.stack.back()) g_anim.selAt = now;
    g_anim.page = m.stack.back();
    g_anim.cur = p.cur;
    g_anim.selY += (selTarget - g_anim.selY) * std::min(1.0f, dt * 20.0f);
    if (p.cur >= p.top && p.cur < last) {
        const float sh = g.Y(40), sy = g_anim.selY;
        g.HGrad(x, sy, W, sh, WithA(th.a, 70), WithA(th.a, 0), 14);
        g.Rect(x, sy, g.X(4), sh, th.a);
        g.Rect(x, sy, W, g.Y(1), WithA(th.a, 110));
        g.Rect(x, sy + sh - g.Y(1), W, g.Y(1), WithA(th.a, 110));
    }
    const float slide = std::min(1.0f, (now - g_anim.selAt) / 140.0f);
    float ry = y;
    for (int i = p.top; i < last; ++i) {
        const Row& r = p.rows[static_cast<std::size_t>(i)];
        const float h = RowH(g, r);
        if (r.kind == RK::Section) {
            const std::string s = Spaced(Upper(r.label));
            g.TextIn(s, x + g.X(22), ry + g.Y(4), h, 0.185f, Font::Bold, WithA(th.a, 230));
            const float sx = x + g.X(22) + g.TW(s, 0.185f, Font::Bold) + g.X(12);
            g.Rect(sx, ry + g.Y(4) + h * 0.5f, x + W - g.X(20) - sx, g.Y(1), WithA(th.a, 55));
            ry += h;
            continue;
        }
        const bool sel = i == p.cur;
        const float xr = x + W - g.X(20);
        const float ww = DrawWidget(g, m, r, xr, ry, h, sel);
        float tagW = 0.0f;
        if (!r.tag.empty()) {
            const float tws = g.TW(r.tag, 0.17f, Font::Bold) + g.X(12), thh = g.Y(18);
            const float tgx = xr - ww - (ww > 0 ? g.X(10) : 0.0f) - tws;
            g.Rect(tgx, ry + (h - thh) * 0.5f, tws, thh, r.tagColor);
            g.TextIn(r.tag, tgx + tws * 0.5f, ry + (h - thh) * 0.5f, thh, 0.17f, Font::Bold, Rgba(255, 255, 255, 230), Align::Center);
            tagW = tws + g.X(10);
        }
        const float lx = x + g.X(22) + (sel ? g.X(6) * slide : 0.0f);
        const float maxW = xr - ww - tagW - g.X(16) - lx;
        const Color c = r.dim ? kDimmer : sel ? Rgba(255, 255, 255) : kText;
        g.TextIn(g.Fit(r.label, maxW, 0.29f, sel ? Font::Bold : Font::Regular), lx, ry, h, 0.29f, sel ? Font::Bold : Font::Regular, c);
        ry += h;
    }
    if (n == 0) g.TextIn(L("Leer", "Empty"), x + g.X(22), ry, g.Y(40), 0.28f, Font::Regular, kDim);
    if (n > maxVis) {  // scroll bar
        const float trackH = areaH - g.Y(8), ty0 = y + g.Y(4);
        g.Rect(x + W - g.X(6), ty0, g.X(2), trackH, Rgba(255, 255, 255, 20));
        const float frac = static_cast<float>(maxVis) / n, pos = static_cast<float>(p.top) / std::max(1, n - maxVis);
        g.Rect(x + W - g.X(6), ty0 + (trackH - trackH * frac) * pos, g.X(2), trackH * frac, th.a);
    }
    y += std::max(areaH, g.Y(40));

    // ---------------- footer
    const float fh = g.Y(34);
    g.Rect(x, y, W, fh, kPanel2);
    {
        float kx = x + g.X(16);
        const Row* r = m.Sel();
        if (m.editing) {
            kx = g.Key("0-9", L("Tippen", "Type"), kx, y, fh);
            kx = g.Key("◄►", L("Stelle", "Digit"), kx, y, fh);
            kx = g.Key("ENTER", "OK", kx, y, fh);
            g.Key("BACK", L("Abbruch", "Cancel"), kx, y, fh);
        } else {
            kx = g.Key("↑↓", L("Wählen", "Move"), kx, y, fh);
            kx = g.Key("ENTER", r && r->kind == RK::Sub ? L("Öffnen", "Open") : L("OK", "OK"), kx, y, fh);
            kx = g.Key("BACK", L("Zurück", "Back"), kx, y, fh);
            if (r && (r->kind == RK::Int || r->kind == RK::Float || r->kind == RK::Choice)) g.Key("←→", L("Wert", "Value"), kx, y, fh);
            else if (r && r->right) g.Key("→", r->model ? L("Favorit", "Favourite") : L("Speichern", "Save"), kx, y, fh);
        }
    }
    y += fh;
    g.Stripe(x, y, W, g.Y(2), 28);
    y += g.Y(2);

    // ---------------- description
    const Row* r = m.Sel();
    if (r && !r->hint.empty()) {
        y += g.Y(8);
        const auto lines = Wrap(g, r->hint, W - g.X(40), 0.235f, Font::Regular, 3);
        const float lh = g.Y(22), dh = g.Y(16) + lh * lines.size();
        g.Rect(x, y, W, dh, kPanel);
        g.Rect(x, y, g.X(3), dh, th.a);
        float ly = y + g.Y(8);
        for (const auto& l : lines) {
            g.TextIn(l, x + g.X(20), ly, lh, 0.235f, Font::Regular, Rgba(190, 196, 214));
            ly += lh;
        }
        y += dh;
    }
    return Frame{x, g.Y(80), W, y};
}

// The card beside the menu while a vehicle row is selected: a live camera window on the preview car (the real model,
// standing on the spawn point), then what it is.
void DrawVehicleCard(Gfx& g, const Frame& f, const Row& r) {
    const Theme& th = Th();
    const float W = g.X(360), gap = g.X(16);
    const float x = g_cfg.side == 0 ? f.x - gap - W : f.x + f.w + gap;
    const float y = f.y;
    const bool cam = g_cfg.previewWindow;
    const float camH = cam ? g.Y(196) : 0.0f;
    const float h = g.Y(120) + (cam ? camH + g.Y(12) : 0.0f) + g.Y(10) + g.Y(24) * 3 + g.Y(8) + g.Y(42);
    g.Rect(x, y, W, h, Rgba(6, 7, 13, 238));
    g.Stripe(x, y, W, g.Y(3), 18);
    const int state = g_preview.State();
    const std::uint32_t now = NowMs();
    g.Text(Spaced(L("FAHRZEUG-VORSCHAU", "VEHICLE PREVIEW")), x + g.X(20), y + g.Y(16), 0.165f, Font::Bold, WithA(th.a, 230));
    const Color dot = state == 2 ? Rgba(52, 211, 153) : state == 3 ? Rgba(255, 82, 82) : state == 1 ? Rgba(251, 191, 36) : kDim;
    g.Text("●", x + W - g.X(20), y + g.Y(14), 0.2f, Font::Regular, (state == 1 && (now / 350) % 2) ? WithA(dot, 90) : dot, Align::Right);
    g.Text(g.Fit(r.label, W - g.X(40), 0.62f, Font::Display), x + g.X(20), y + g.Y(40), 0.62f, Font::Display, Rgba(255, 255, 255));
    g.Text(g.Fit(Upper(r.modelClass) + "   ·   " + r.modelName, W - g.X(40), 0.2f, Font::Bold), x + g.X(20), y + g.Y(92), 0.2f, Font::Bold, kDim);
    float cy = y + g.Y(120);

    // ---- camera window
    if (cam) {
        const float bx = x + g.X(12), bw = W - g.X(24), by = cy, bh = camH;
        g.Rect(bx, by, bw, bh, Rgba(14, 16, 26, 255));
        float sx = 0, sy = 0, sw = 0, sh = 0;
        bool live = false;
        std::string msg;
        if (!Gfx::CanMirror()) msg = L("Fenster braucht den Proxy-Kern (neu installieren)", "The window needs the Proxy core (reinstall)");
        else if (state == 0) msg = L("Vorschau aus", "Preview off");
        else if (state == 1) msg = L("Lädt ...", "Loading ...");
        else if (state == 3) msg = L("Nicht verfügbar", "Not available");
        else if (g_preview.Crop(bw, bh, g.st.aspect, sx, sy, sw, sh)) live = true;
        else msg = L("Auto nicht im Bild: Kamera drehen", "Car out of view: turn the camera");
        if (live) {
            g.Mirror(bx, by, bw, bh, sx, sy, sw, sh);
            // a soft fade at the bottom for the caption
            for (int i = 0; i < 6; ++i) g.Rect(bx, by + bh - g.Y(30) + g.Y(5) * i, bw, g.Y(5), Rgba(6, 7, 13, static_cast<std::uint8_t>(30 + i * 30)));
            g.Text("●", bx + g.X(12), by + g.Y(9), 0.17f, Font::Regular, (now / 600) % 2 ? Rgba(255, 70, 90) : WithA(Rgba(255, 70, 90), 110));
            g.Text("LIVE", bx + g.X(28), by + g.Y(10), 0.16f, Font::Bold, Rgba(255, 255, 255, 220));
            g.Text(L("steht am Spawnpunkt vor dir", "stands on the spawn point in front of you"), bx + bw - g.X(12), by + bh - g.Y(24), 0.17f,
                   Font::Regular, Rgba(220, 224, 236), Align::Right);
        } else {
            g.TextIn(msg, bx + bw * 0.5f, by, bh, 0.22f, Font::Regular, kDim, Align::Center);
        }
        // corner brackets in the theme colour
        const float cl = g.X(16), ct = g.Y(2), cw = g.X(2), ch = g.Y(16);
        const Color cc = WithA(th.a, 220);
        g.Rect(bx, by, cl, ct, cc), g.Rect(bx, by, cw, ch, cc);
        g.Rect(bx + bw - cl, by, cl, ct, cc), g.Rect(bx + bw - cw, by, cw, ch, cc);
        g.Rect(bx, by + bh - ct, cl, ct, cc), g.Rect(bx, by + bh - ch, cw, ch, cc);
        g.Rect(bx + bw - cl, by + bh - ct, cl, ct, cc), g.Rect(bx + bw - cw, by + bh - ch, cw, ch, cc);
        cy += camH + g.Y(12);
    }

    g.Rect(x + g.X(20), cy, W - g.X(40), g.Y(1), Rgba(255, 255, 255, 26));
    cy += g.Y(10);
    struct Line { const char* k; std::string v; Color c; };
    const char* st = state == 2 ? L("Steht am Spawnpunkt", "On the spawn point") : state == 1 ? L("Lädt ...", "Loading ...") : state == 3 ? L("Nicht verfügbar", "Not available") : L("Aus", "Off");
    const Line lines[] = {
        {L("Klasse", "Class"), r.modelClass, kText},
        {L("Vorschau", "Preview"), st, dot},
        {L("Favorit", "Favourite"), IsFav(r.modelName) ? L("Ja", "Yes") : L("Nein", "No"), IsFav(r.modelName) ? th.c : kDim},
    };
    for (const Line& l : lines) {
        g.TextIn(l.k, x + g.X(20), cy, g.Y(24), 0.22f, Font::Regular, kDim);
        g.TextIn(g.Fit(l.v, W - g.X(140), 0.22f, Font::Bold), x + W - g.X(20), cy, g.Y(24), 0.22f, Font::Bold, l.c, Align::Right);
        cy += g.Y(24);
    }
    g.Rect(x + g.X(20), y + h - g.Y(42), W - g.X(40), g.Y(1), Rgba(255, 255, 255, 26));
    float kx = x + g.X(20);
    kx = g.Key("ENTER", L("Spawnen", "Spawn"), kx, y + h - g.Y(38), g.Y(32));
    g.Key("→", L("Favorit", "Favourite"), kx, y + h - g.Y(38), g.Y(32));
}

// The modules that are on, sorted by width, at the top corner.
void DrawArrayList(Gfx& g, bool menuOpen, float dt) {
    if (!g_cfg.arrayList) return;
    const bool hide = menuOpen && g_cfg.arrayHideOpen;
    // With the menu open on the same side the list would sit behind it: only the watermark stays (it shows the count).
    const bool behindMenu = menuOpen && g_cfg.side == g_cfg.arraySide;
    struct Item { const Module* m; std::string text; float w; float a; };
    std::vector<Item> items;
    const float scale = 0.25f;
    for (const Module& m : g_modules) {
        float& a = g_moduleAnim[m.on];
        const bool on = m.on && *m.on && !hide && !behindMenu;
        a += ((on ? 1.0f : 0.0f) - a) * std::min(1.0f, dt * 12.0f);
        if (a < 0.02f) continue;
        std::string text = m.name;
        std::string suf = m.suffix ? m.suffix() : std::string();
        items.push_back({&m, text, g.TW(text, scale, Font::Bold) + (suf.empty() ? 0.0f : g.TW("  " + suf, scale, Font::Regular)), a});
    }
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.w > b.w; });
    const bool right = g_cfg.arraySide == 0;
    const float edge = g.X(14);
    float y = g.Y(14);
    if (g_cfg.watermark && !hide) {
        int active = 0;
        for (const Module& m : g_modules) active += m.on && *m.on ? 1 : 0;
        const std::string rest = std::string(" v") + kVersion + "   ·   " + std::to_string(active) + L(" AKTIV", " ACTIVE");
        const float pw = g.TW("PROXY", 0.36f, Font::Display), rw = g.TW(rest, 0.2f, Font::Bold);
        const float w = pw + rw + g.X(28), h = g.Y(34);
        const float x = right ? 1.0f - edge - w : edge;
        g.Rect(x, y, w, h, Rgba(6, 7, 13, 225));
        g.Stripe(x, y + h - g.Y(2), w, g.Y(2), 12);
        g.TextIn("PROXY", x + g.X(12), y, h - g.Y(2), 0.36f, Font::Display, Th().a);
        g.TextIn(rest, x + g.X(12) + pw, y, h - g.Y(2), 0.2f, Font::Bold, kDim);
        y += h + g.Y(4);
    }
    const float ih = g.Y(27);
    for (std::size_t i = 0; i < items.size(); ++i) {
        const Item& it = items[i];
        const float w = it.w + g.X(24);
        const float off = (1.0f - it.a) * (w + edge);
        const float x = right ? 1.0f - edge - w + off : edge - off;
        const Color c = Grad3(items.size() > 1 ? static_cast<float>(i) / (items.size() - 1) : 0.0f);
        const int al = static_cast<int>(255 * it.a);
        g.Rect(x, y, w, ih * it.a, Rgba(6, 7, 13, static_cast<int>(205 * it.a)));
        g.Rect(right ? x : x + w - g.X(3), y, g.X(3), ih * it.a, WithA(c, al));
        const std::string suf = it.m->suffix ? it.m->suffix() : std::string();
        const float tx = x + g.X(right ? 13 : 11);
        g.TextIn(it.text, tx, y, ih * it.a, scale, Font::Bold, WithA(Rgba(240, 242, 250), al));
        if (!suf.empty()) g.TextIn("  " + suf, tx + g.TW(it.text, scale, Font::Bold), y, ih * it.a, scale, Font::Regular, WithA(c, al));
        y += ih * it.a;
    }
}

// ====================================================================== loot and deletes (from CocoGameOver Menu)
void StepLoot(trainer::Trainer& t) {
    static int placedCount = 0;
    for (auto it = g_lootPending.begin(); it != g_lootPending.end();) {
        const Ref r = it->ref;
        const int f = ++it->frames;
        if (f == 15) {
            if (Has("SET_ENTITY_VISIBLE")) trainer::A::SET_ENTITY_VISIBLE(r, true);
            if (Has("SET_ENTITY_ALPHA")) trainer::A::SET_ENTITY_ALPHA(r, 255, false);
            if (Has("SET_ENTITY_LOD_DIST")) trainer::A::SET_ENTITY_LOD_DIST(r, 200);
            if (Has("SET_ENTITY_COORDS") && Has("GET_ENTITY_FORWARD_VECTOR") && Has("GET_ENTITY_COORDS") && trainer::Valid(t.Context().ped)) {
                const Vec3 me = trainer::A::GET_ENTITY_COORDS(t.Context().ped, true);
                const Vec3 fw = trainer::A::GET_ENTITY_FORWARD_VECTOR(t.Context().ped);
                const float side = 0.5f * static_cast<float>((placedCount++ % 5) - 2);
                trainer::A::SET_ENTITY_COORDS(r, trainer::V(me.x + fw.x * 1.5f + fw.y * side, me.y + fw.y * 1.5f - fw.x * side, me.z), true, false, false, false, -1.0f);
            }
        } else if (f == 40) {
            if (Has("PLACE_OBJECT_ON_GROUND_PROPERLY")) trainer::A::PLACE_OBJECT_ON_GROUND_PROPERLY(r, false, false);
            it = g_lootPending.erase(it);
            continue;
        }
        ++it;
    }
}
void StepOwnerWork(trainer::Trainer& t) {
    const bool want = g_deleteCars || g_deleteLoot || !g_trash.empty();
    if (!want || shvi::script_owner_tick() != SHVI_OK) return;
    // preview cars and replaced cars
    for (const Ref& v : g_trash) DeleteNow(v);
    g_trash.clear();
    if (g_deleteCars) {
        g_deleteCars = false;
        std::vector<Ref> doomed = g_myCars;
        if (!g_myCarModels.empty() && Has("GET_ENTITY_MODEL"))
            for (Ref v : t.NearbyVehicles(300.0f))
                if (std::find(g_myCarModels.begin(), g_myCarModels.end(), trainer::ModelOf(v)) != g_myCarModels.end()) {
                    bool dup = false;
                    for (const Ref& d : doomed) dup = dup || SameRef(d, v);
                    if (!dup) doomed.push_back(v);
                }
        const Ref mine = t.Context().inVehicle ? t.Context().veh : Ref{};
        int n = 0, kept = 0;
        for (const Ref& v : doomed) {
            if (!trainer::Valid(v) || (Has("DOES_ENTITY_EXIST") && !trainer::A::DOES_ENTITY_EXIST(v))) continue;
            if (SameRef(v, g_preview.car)) continue;
            bool hidden = false;
            for (const Ref& h : g_hiddenCars) hidden = hidden || SameRef(h, v);
            if (hidden) continue;
            if (trainer::Valid(mine) && SameRef(v, mine)) { ++kept; continue; }
            if (Has("SET_ENTITY_VISIBLE")) trainer::A::SET_ENTITY_VISIBLE(v, false);
            if (Has("SET_ENTITY_COLLISION")) trainer::A::SET_ENTITY_COLLISION(v, false, false, false);
            if (Has("FREEZE_ENTITY_POSITION")) trainer::A::FREEZE_ENTITY_POSITION(v, true);
            if (Has("SET_ENTITY_COORDS") && Has("GET_ENTITY_COORDS")) {
                Vec3 at = trainer::A::GET_ENTITY_COORDS(v, false);
                at.z -= 300.0f;
                trainer::A::SET_ENTITY_COORDS(v, at, true, false, false, false, -1.0f);
            }
            DeleteNow(v);
            ++n;
        }
        g_myCars.clear();
        if (trainer::Valid(mine)) g_myCars.push_back(mine);
        Log("delete spawned cars: " + std::to_string(n) + " removed, " + std::to_string(kept) + " kept (player inside)");
        Toast(n ? L("Gespawnte Autos gelöscht", "Spawned cars deleted")
                : kept ? L("Steig aus, um dein Auto zu löschen", "Get out of the car to delete it")
                       : L("Keine gespawnten Autos in der Nähe", "No spawned cars nearby"));
    }
    if (g_deleteLoot) {
        g_deleteLoot = false;
        static const char* kModels[] = {"prop_am_com_drugs_coke_bagged_01a", "prop_am_com_drugs_coke_bagged_01b", "prop_am_com_drugs_coke_bagged_crowex_01a",
                                        "prop_am_com_drugs_meth_bagged_01a", "prop_am_com_drugs_weed_bagged_01a", "prop_am_com_drugs_ecstacy_bagged_01a",
                                        "prop_am_com_drugs_pharma_bagged_01a"};
        std::vector<trainer::ModelKey> keys;
        for (const char* m : kModels)
            if (trainer::ModelKey k = t.Names().Resolve(m)) keys.push_back(k);
        std::vector<Ref> doomed = g_lootMade;
        g_lootMade.clear();
        if (Has("GET_ENTITY_MODEL"))
            for (Ref e : t.NearbyObjects(60.0f))
                if (std::find(keys.begin(), keys.end(), trainer::ModelOf(e)) != keys.end()) doomed.push_back(e);
        int n = 0;
        for (Ref e : doomed) {
            if (!trainer::Valid(e) || (Has("DOES_ENTITY_EXIST") && !trainer::A::DOES_ENTITY_EXIST(e))) continue;
            if (Has("SET_ENTITY_VISIBLE")) trainer::A::SET_ENTITY_VISIBLE(e, false);
            if (Has("SET_ENTITY_COLLISION")) trainer::A::SET_ENTITY_COLLISION(e, false, false, false);
            if (Has("SET_ENTITY_AS_MISSION_ENTITY")) trainer::A::SET_ENTITY_AS_MISSION_ENTITY(e, true, true);
            if (Has("DELETE_OBJECT")) trainer::A::DELETE_OBJECT(shvi_p2u(&e));
            ++n;
        }
        Toast(n ? L("Alijos gelöscht", "Stash items deleted") : L("Keine Alijos in der Nähe", "No stash items nearby"));
    }
}

// ====================================================================== keys
void HandleKey(const KeyEvt& e, Menu& m, trainer::Trainer& t, int& shiftPresses) {
    if (!e.down) return;
    const std::uint32_t vk = e.vk;
    if (vk == MenuVk()) {
        if (!e.repeat) m.Handle(Act::Toggle);
        return;
    }
    if (m.open) {
        const Row* r = m.Sel();
        const bool number = r && r->kind == RK::Number;
        if (m.editing) {
            if (vk >= '0' && vk <= '9') { m.Digit(static_cast<int>(vk - '0')); return; }
            if (vk >= 0x60 && vk <= 0x69) { m.Digit(static_cast<int>(vk - 0x60)); return; }
            if (vk == 0x08) { m.Erase(); return; }
            if (vk == 0x1B) { m.Handle(Act::Back); return; }
        } else if (number && vk >= '0' && vk <= '9') {
            m.Digit(static_cast<int>(vk - '0'));
            return;
        }
        switch (vk) {
            case 0x26: case 0x68: m.Handle(Act::Up); break;       // Up, Numpad8
            case 0x28: case 0x62: m.Handle(Act::Down); break;     // Down, Numpad2
            case 0x25: case 0x64: m.Handle(Act::Left); break;     // Left, Numpad4
            case 0x27: case 0x66: m.Handle(Act::Right); break;    // Right, Numpad6
            case 0x0D: case 0x65: if (!e.repeat) m.Handle(Act::Select); break;  // Return, Numpad5
            case 0x08: case 0x60: if (!e.repeat) m.Handle(Act::Back); break;    // Back, Numpad0
            default: break;
        }
        return;
    }
    if (e.repeat) return;
    if (vk == 0x10 || vk == 0xA0 || vk == 0xA1) ++shiftPresses;
    for (int h = 0; h < HkCount; ++h) {
        const int k = g_cfg.hot[h];
        if (k > 0 && k < static_cast<int>(std::size(kHotKeys)) && kHotKeys[k].vk == vk) RunHotkey(t, h);
    }
}

// ====================================================================== script
void ScriptMain(void*) {
    using namespace shvi;
    trainer::Trainer t;
    t.settings.showStatus = false;
    t.settings.allowExperimental = g_cfg.experimental;
    {
        std::vector<std::string> names;
        if (std::FILE* f = std::fopen((g_dataDir + "trainer_names.txt").c_str(), "rb")) {
            char line[256];
            while (std::fgets(line, sizeof(line), f)) {
                std::string n = Trim(line);
                if (!n.empty()) names.push_back(n);
            }
            std::fclose(f);
        }
        t.AddModelNames(names);
    }
    for (const char* id : {"tp.noclip", "misc.freecam", "veh.fixtyres", "weapon.autorefill", "world.holdpeds"})
        if (trainer::Feature* f = t.Find(id)) f->checked = "ScriptHook VI docs/TRAINER.md: confirmed in the running game";

    Gfx g;
    Pad pad;
    g_pad = &pad;
    std::unique_ptr<Menu> menu;
    std::uint32_t lastRefresh = 0, last = NowMs();
    int lastUsable = -1;
    bool welcomed = false, turbo = false, wasOpen = false;
    float turboBase = 5.0f;
    std::string lastNotice;
    Ref seen{};

    Log(std::string("started v") + kVersion + ", key " + MenuKeyName() + ", language " + (g_cfg.lang == 1 ? "en" : "de"));
    {
        std::string why;
        if (W::Supported(&why)) Log("money: available");
        else Log("money: not available (" + why + ")");
    }

    for (;;) {
        const std::uint32_t now = NowMs();
        const float dt = std::clamp((now - last) / 1000.0f, 0.0f, 0.1f);
        last = now;

        // The host binds its native table once the game is ready: look again every two seconds.
        if (g_rebuild || now - lastRefresh > 2000) {
            lastRefresh = now;
            t.Refresh();
            int usable = 0;
            for (auto& f : t.Features()) usable += t.Usable(f) ? 1 : 0;
            if (g_rebuild || usable != lastUsable || !menu) {
                const bool open = menu && menu->open;
                std::vector<std::pair<int, int>> path;
                std::vector<int> tops;
                if (menu) {
                    path = menu->Path();
                    for (int i : menu->stack) tops.push_back(menu->pages[static_cast<std::size_t>(i)]->top);
                }
                g_rebuild = false;
                menu = BuildMenu(t);
                menu->Restore(path, tops);
                for (; g_popPages > 0 && menu->stack.size() > 1; --g_popPages) menu->stack.pop_back();
                g_popPages = 0;
                menu->open = open;
                lastUsable = usable;
            }
        }
        Menu& m = *menu;

        // keys and controller
        int shiftPresses = 0;
        for (KeyEvt e; PopKey(e);) HandleKey(e, m, t, shiftPresses);
        pad.Poll(m, now);
        if (m.open != wasOpen) {
            wasOpen = m.open;
            g_anim.selY = -1.0f;
            if (m.open) RefreshBalances(true);
        }

        // no-clip shortcuts (RB + left stick click; turbo with Shift or a stick click)
        if (pad.TakeNoclipToggle()) FlipFeature(t, "tp.noclip", "No-Clip");
        {
            const bool l3 = pad.TakeL3();
            trainer::Feature* nc = t.Find("tp.noclip");
            trainer::Feature* sp = t.Find("tp.step");
            if (nc && sp) {
                if (!nc->on && turbo) { sp->f = turboBase; turbo = false; }
                if (nc->on && (l3 || shiftPresses) && !m.open) {
                    turbo = !turbo;
                    if (turbo) { turboBase = sp->f; sp->f = turboBase * 8.0f; }
                    else sp->f = turboBase;
                    Toast(turbo ? L("Schnell fliegen: AN", "Fast flight: ON") : L("Schnell fliegen: AUS", "Fast flight: OFF"));
                }
            }
        }
        const bool typing = m.open;
        auto key = [typing](std::uint32_t vk) { return !typing && KeyDown(vk) ? 1 : 0; };
        t.SetNoclipInput(std::clamp(static_cast<float>(key('W') + key(0x69) - key('S') - key(0x63)) + pad.StickY(), -1.0f, 1.0f));
        t.SetNoclipStrafe(std::clamp(static_cast<float>(key('D') - key('A')) + pad.StickX(), -1.0f, 1.0f));
        if (trainer::Feature* nc = t.Find("tp.noclip"); nc && nc->on && Has("DISABLE_CONTROL_ACTION")) {
            trainer::A::DISABLE_CONTROL_ACTION(0, 0xFDA83190u, false);  // INPUT_MOVE_UD
            trainer::A::DISABLE_CONTROL_ACTION(0, 0x4D8FB4C1u, false);  // INPUT_MOVE_LR
            trainer::A::DISABLE_CONTROL_ACTION(0, 0x8FFC75D6u, false);  // INPUT_SPRINT
            trainer::A::DISABLE_CONTROL_ACTION(0, 0x07CE1E61u, false);  // INPUT_ATTACK (RT: up)
            trainer::A::DISABLE_CONTROL_ACTION(0, 0xF84FA74Fu, false);  // INPUT_AIM (LT: down)
        }
        t.SetNoclipVertical(m.open ? 0.0f : std::clamp(static_cast<float>(key('E') - key('Q')) + pad.Triggers(), -1.0f, 1.0f));

        t.Tick();
        if (!welcomed && trainer::Valid(t.Context().ped)) {
            welcomed = true;
            Toast(std::string("Proxy Menu v") + kVersion + L("  ·  ", "  ·  ") + MenuKeyName() + L(" oder RB + links", " or RB + left"));
        }
        if (m.open) vi::DisableMenuControls();

        // engine notices as toasts (our own spawn message is shown instead of the engine's)
        if (t.HasNotice()) {
            const std::string& s = t.Status();
            if (s != lastNotice) {
                lastNotice = s;
                if (s.rfind("Spawning ", 0) != 0) Toast(s);
            }
        } else lastNotice.clear();

        // spawned entities, preview, horn boost, money
        {
            const Ref nr = t.LastSpawned();
            if (trainer::Valid(nr) && !SameRef(nr, seen)) {
                seen = nr;
                Dispatch(t, nr);
            }
        }
        const Row* sel = m.open ? m.Sel() : nullptr;
        g_preview.Step(t, sel ? sel->model : 0, dt, now);
        StepHornBoost(t, m.open, dt);
        StepMoney(t);
        StepFreeShop(t);
        StepGarage(t);
        if (m.open) RefreshBalances(false);
        StepLoot(t);
        StepOwnerWork(t);
        StepTrackers(now);
        StepAutoFlip(t, now);
        StepLanding(now);
        story::Step(now, m.open && m.stack.back() >= g_storyFirst && m.stack.back() <= g_storyLast);

        // drawing
        g.s = g_cfg.scale / 100.0f;
        DrawArrayList(g, m.open, dt);
        if (m.open) {
            const Frame f = DrawMenu(g, m, dt);
            if (const Row* r = m.Sel(); r && r->model) DrawVehicleCard(g, f, *r);
        }
        {
            const float keep = g.s;
            g.s = 1.0f;
            DrawToasts(g);
            g.s = keep;
        }
        wait(0);
    }
}

}  // namespace

extern "C" SHVI_PLUGIN_EXPORT int shvi_plugin_load(const shvi_api* a) {
    if (!shvi_api_compatible(a)) return SHVI_E_ABI_MISMATCH;
    shvi::api() = a;
    {
        char dir[1024] = {};
        shvi_mod_data_dir(dir, sizeof(dir));
        g_dataDir = dir;
    }
    for (auto& d : g_down) d.store(false);
    LoadConfig();
    SaveConfig();
    LoadOutfits();
    LoadGarage();
    proxy::wallet::SetLog([](const char* m) { shvi::api()->log(m); });
    const int rc = a->keyboard_register(&OnKey, nullptr);
    if (rc != SHVI_OK) return rc;
    return a->script_register(SHVI_THIS_MODULE, ScriptMain, nullptr);
}
