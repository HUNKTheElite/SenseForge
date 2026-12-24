#include "app_ui.h"
#include "assets.h"
#include "../core/audio_haptics.h"
#include "../core/settings_menus.h"
#include "../core/version.h"
#include "imgui.h"
#include "imgui_internal.h"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STB_IMAGE_STATIC
#include "stb_image.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace sf {

namespace {
// ---- palette: slate blues lit by the controller's own light
constexpr ImU32 BG = IM_COL32(23, 28, 43, 255), SIDE = IM_COL32(18, 22, 35, 255), PANEL = IM_COL32(32, 39, 58, 255),
                RAISED = IM_COL32(45, 54, 79, 255), LINE = IM_COL32(56, 66, 94, 255), TEXT = IM_COL32(238, 242, 250, 255),
                MUTED = IM_COL32(159, 171, 199, 255), ACCENT = IM_COL32(92, 157, 255, 255), ACCENT_HI = IM_COL32(128, 180, 255, 255),
                ON_ACCENT = IM_COL32(10, 20, 42, 255), GOOD = IM_COL32(90, 214, 164, 255), WARN = IM_COL32(255, 186, 84, 255),
                BAD = IM_COL32(255, 112, 122, 255);

#define IC_HOME "\xEE\x83\xB5"
#define IC_PAD "\xEE\x83\x9F"
#define IC_WAVES "\xEE\x8A\x83"
#define IC_AUDIO "\xEE\x95\x9A"
#define IC_BULB "\xEE\x87\x82"
#define IC_VOL "\xEE\x86\xAB"
#define IC_MUTE "\xEE\x86\xAC"
#define IC_PLAY "\xEE\x84\xBC"
#define IC_GEAR "\xEE\x85\x94"
#define IC_BAT_CHG "\xEE\x81\x94"
#define IC_BAT_FULL "\xEE\x81\x95"
#define IC_BAT_LOW "\xEE\x81\x96"
#define IC_BAT_MED "\xEE\x81\x97"
#define IC_USB "\xEE\x8D\x96"
#define IC_BT "\xEE\x81\x9C"
#define IC_SEARCH "\xEE\x85\x91"
#define IC_FOLDER "\xEE\x89\x87"
#define IC_MIN "\xEE\x84\x9C"
#define IC_X "\xEE\x86\xB2"
#define IC_MAX "\xEE\x84\x93"
#define IC_CAR "\xEE\x87\x95"
#define IC_MOUNTAIN "\xEE\x88\xB1"
#define IC_CROSS "\xEE\x82\xAC"
#define IC_FEET "\xEE\x8E\xB9"
#define IC_RAIN "\xEE\x82\x8E"
#define IC_HEART "\xEE\x8D\xAE"
#define IC_PLANE "\xEE\x87\x9E"
#define IC_SHIELD "\xEE\x87\xBF"
#define IC_ALERT "\xEE\x86\x93"
#define IC_STOP "\xEE\x82\x83"
#define IC_OCT "\xEE\x84\xA8"
#define IC_POWER "\xEE\x85\x80"
#define IC_PIP "\xEE\x8E\xAF"
#define IC_RESET "\xEE\x85\x88"
#define IC_DOWN "\xEE\x81\xAD"
#define IC_LOVE "\xEE\x83\xB2"
#define IC_PAUSE "\xEE\x84\xAE"

float clamp01(float v) { return std::max(0.0f, std::min(1.0f, v)); }
ImU32 mix(ImU32 a, ImU32 b, float t) {
    t = clamp01(t);
    ImVec4 x = ImGui::ColorConvertU32ToFloat4(a), y = ImGui::ColorConvertU32ToFloat4(b);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(x.x + (y.x - x.x) * t, x.y + (y.y - x.y) * t, x.z + (y.z - x.z) * t, x.w + (y.w - x.w) * t));
}
ImU32 alpha(ImU32 c, float a) { return (c & 0x00FFFFFF) | (ImU32(clamp01(a) * float((c >> 24) & 255)) << 24); }

// Soft radial light, drawn as a few smooth rings (no blur pass, no extra texture).
void glowDisc(ImDrawList* dl, ImVec2 c, float rx, float ry, ImU32 col, float a) {
    if (a <= 0.004f) return;
    constexpr int SEG = 40, RINGS = 10;
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    dl->PrimReserve(SEG * (6 * (RINGS - 1) + 3), SEG * RINGS + 1);
    ImDrawIdx base = ImDrawIdx(dl->_VtxCurrentIdx);
    dl->PrimWriteVtx(c, uv, alpha(col, a));
    for (int r = 1; r <= RINGS; ++r) {
        float t = float(r) / RINGS, fall = (1 - t * t) * (1 - t * t);
        for (int i = 0; i < SEG; ++i) {
            float an = 6.2831853f * float(i) / SEG;
            dl->PrimWriteVtx(ImVec2(c.x + std::cos(an) * rx * t, c.y + std::sin(an) * ry * t), uv, alpha(col, a * fall));
        }
    }
    auto id = [&](int r, int i) { return ImDrawIdx(base + 1 + (r - 1) * SEG + (i % SEG)); };
    for (int i = 0; i < SEG; ++i) {
        dl->PrimWriteIdx(base); dl->PrimWriteIdx(id(1, i)); dl->PrimWriteIdx(id(1, i + 1));
        for (int r = 1; r < RINGS; ++r) {
            dl->PrimWriteIdx(id(r, i)); dl->PrimWriteIdx(id(r + 1, i)); dl->PrimWriteIdx(id(r + 1, i + 1));
            dl->PrimWriteIdx(id(r, i)); dl->PrimWriteIdx(id(r + 1, i + 1)); dl->PrimWriteIdx(id(r, i + 1));
        }
    }
}

// Decodes an effect block into 10 zone heights (0..1) for display.
void zones(const TriggerEffect& e, float out[10], const char*& label) {
    for (int i = 0; i < 10; ++i) out[i] = 0;
    label = "Free";
    unsigned z = unsigned(e.bytes[1]) | (unsigned(e.bytes[2]) << 8);
    auto span = [&](float h) {
        int a = -1, b = -1;
        for (int i = 0; i < 10; ++i) if (z & (1u << i)) { if (a < 0) a = i; b = i; }
        for (int i = std::max(0, a); a >= 0 && i <= b; ++i) out[i] = h;
    };
    switch (e.mode()) {
        case 0x21: case 0x26: {
            uint32_t f = uint32_t(e.bytes[3]) | (uint32_t(e.bytes[4]) << 8) | (uint32_t(e.bytes[5]) << 16) | (uint32_t(e.bytes[6]) << 24);
            for (int i = 0; i < 10; ++i) if (z & (1u << i)) out[i] = float(((f >> (3 * i)) & 7) + 1) / 8.0f;
            label = e.mode() == 0x21 ? "Resistance" : "Vibration";
            break;
        }
        case 0x25: span(float(e.bytes[3] + 1) / 8.0f); label = "Trigger break"; break;
        case 0x22: span(float((e.bytes[3] & 7) + 1) / 8.0f); label = "Bow tension"; break;
        case 0x23: span(0.6f); label = "Double pulse"; break;
        case 0x27: span(float(std::max(e.bytes[3] & 7, (e.bytes[3] >> 3) & 7) + 1) / 8.0f); label = "Machine pulse"; break;
        default: break;
    }
}

const char* demoIcon(const std::string& n) {
    if (n == "drive") return IC_CAR;
    if (n == "offroad") return IC_MOUNTAIN;
    if (n == "combat") return IC_CROSS;
    if (n == "onfoot") return IC_FEET;
    if (n == "weather") return IC_RAIN;
    if (n == "vitals") return IC_HEART;
    return IC_PLANE;
}
struct DemoInfo { const char *id, *name, *what; };
const DemoInfo kDemos[] = {
    {"drive", "Drive", "Launch, gear changes, rumble strip, hard braking and a crash"},
    {"offroad", "Off-road", "Dirt, gravel, suspension hits and a jump"},
    {"combat", "Combat", "Pistol, rifle and shotgun, reloads and an explosion"},
    {"onfoot", "On foot", "Footsteps on seven surfaces, then a swim"},
    {"weather", "Weather", "Rain building into a thunderstorm"},
    {"vitals", "Low health", "Taking damage and a quickening heartbeat"},
    {"flight", "Flight", "Helicopter rotor and wind"},
};
const char* demoName(const std::string& id) {
    for (auto& d : kDemos) if (id == d.id) return d.name;
    return id.c_str();
}
std::string sentenceFeatures(uint8_t m) {
    std::string s = featureNames(m);
    auto p = s.rfind(", ");
    if (p != std::string::npos) s.replace(p, 2, " and ");
    return s;
}
} // namespace

// ================================================================= setup
void AppUi::init(float dpi) {
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    auto add = [&](assets::Blob b) {
        ImFontConfig c;
        c.FontDataOwnedByAtlas = false;
        ImFont* f = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(b.data), int(b.size), 16, &c);
        ImFontConfig ic;
        ic.FontDataOwnedByAtlas = false;
        ic.MergeMode = true;
        ic.GlyphOffset = ImVec2(0, 2.5f);
        assets::Blob i = assets::fontIcons();
        io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(i.data), int(i.size), 16, &ic);
        return f;
    };
    body_ = add(assets::fontText());
    semi_ = add(assets::fontSemi());
    display_ = add(assets::fontDisplay());
    tex_.clear();
    anim_.clear();
    setScale(dpi);
}

void AppUi::setScale(float dpi) {
    scale_ = std::max(0.75f, dpi);
    ImGuiStyle st;
    st.WindowPadding = ImVec2(0, 0);
    st.WindowBorderSize = 0;
    st.ChildBorderSize = 0;
    st.PopupBorderSize = 1;
    st.PopupRounding = 10;
    st.FrameRounding = 9;
    st.ScrollbarSize = 10;
    st.ScrollbarRounding = 5;
    st.ItemSpacing = ImVec2(0, 0);
    st.FramePadding = ImVec2(12, 8);
    st.ScaleAllSizes(scale_);
    st.FontSizeBase = 15;
    st.FontScaleDpi = scale_;
    auto c = [&](ImGuiCol i, ImU32 v) { st.Colors[i] = ImGui::ColorConvertU32ToFloat4(v); };
    c(ImGuiCol_WindowBg, BG); c(ImGuiCol_ChildBg, 0); c(ImGuiCol_PopupBg, PANEL); c(ImGuiCol_Border, LINE); c(ImGuiCol_Text, TEXT);
    c(ImGuiCol_TextDisabled, MUTED); c(ImGuiCol_FrameBg, PANEL); c(ImGuiCol_FrameBgHovered, RAISED); c(ImGuiCol_FrameBgActive, RAISED);
    c(ImGuiCol_Button, PANEL); c(ImGuiCol_ButtonHovered, RAISED); c(ImGuiCol_ButtonActive, RAISED);
    c(ImGuiCol_Header, alpha(ACCENT, .22f)); c(ImGuiCol_HeaderHovered, RAISED); c(ImGuiCol_HeaderActive, RAISED);
    c(ImGuiCol_ScrollbarBg, 0); c(ImGuiCol_ScrollbarGrab, LINE); c(ImGuiCol_ScrollbarGrabHovered, MUTED); c(ImGuiCol_ScrollbarGrabActive, MUTED);
    c(ImGuiCol_NavCursor, ACCENT_HI); c(ImGuiCol_TextSelectedBg, alpha(ACCENT, .4f));
    ImGui::GetStyle() = st;
}

ImTextureData* AppUi::tex(const char* layer, int width) {
    std::string key = std::string(layer) + std::to_string(width);
    auto it = tex_.find(key);
    if (it != tex_.end()) return it->second;
    assets::Blob b = assets::art(layer, width);
    int w = 0, h = 0, n = 0;
    unsigned char* px = stbi_load_from_memory(b.data, int(b.size), &w, &h, &n, 4);
    ImTextureData* t = nullptr;
    if (px) {
        t = IM_NEW(ImTextureData)();
        t->Create(ImTextureFormat_RGBA32, w, h);
        std::memcpy(t->Pixels, px, size_t(w) * size_t(h) * 4);
        t->UseColors = true;
        t->RefCount = 1;
        stbi_image_free(px);
        ImGui::RegisterUserTexture(t);
    }
    tex_[key] = t;
    return t;
}

float AppUi::anim(unsigned id, float target, float speed) {
    auto it = anim_.find(id);
    if (it == anim_.end()) { anim_[id] = target; return target; }
    float& v = it->second;
    float d = target - v;
    if (std::fabs(d) < 0.004f) { v = target; return v; }
    v += d * (1.0f - std::exp(-speed * std::min(0.05f, ImGui::GetIO().DeltaTime)));
    animatingNext_ = true;
    return v;
}

void AppUi::addLog(const std::vector<std::string>& l) {
    log_.insert(log_.end(), l.begin(), l.end());
    if (log_.size() > 400) log_.erase(log_.begin(), log_.begin() + long(log_.size() - 400));
}

bool AppUi::isDragArea(float x, float y) const { return y >= 0 && y < dragH_ && x >= dragX0_ && x < dragX1_; }
void AppUi::markChanged(bool c) { if (c) changed_ = dirty_ = true; }

// ================================================================= controls
void AppUi::text(ImFont* f, float size, unsigned col, const char* str, float wrap) {
    ImGui::PushFont(f, size);
    ImGui::PushStyleColor(ImGuiCol_Text, col);
    if (wrap > 0) ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap);
    ImGui::TextUnformatted(str);
    if (wrap > 0) ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

// kind: 0 quiet, 1 primary, 2 danger outline, 3 text only
bool AppUi::button(const char* id, const char* icon, const char* label, int kind, float w) {
    ImGui::PushFont(semi_, 14.5f);
    ImVec2 ts = ImGui::CalcTextSize(label), is = icon ? ImGui::CalcTextSize(icon) : ImVec2(0, 0);
    float gap = icon && *label ? s(8) : 0, pad = s(*label ? 16 : 10);
    ImVec2 size(w > 0 ? w : ts.x + is.x + gap + pad * 2, s(38)), p = ImGui::GetCursorScreenPos();
    bool hit = ImGui::InvisibleButton(id, size, ImGuiButtonFlags_EnableNav);
    float h = anim(ImGui::GetItemID(), ImGui::IsItemActive() ? 1.0f : ImGui::IsItemHovered() ? 0.65f : 0.0f, 18);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 q(p.x + size.x, p.y + size.y);
    ImU32 fg = TEXT;
    float r = s(10);
    if (kind == 1) { dl->AddRectFilled(p, q, mix(ACCENT, ACCENT_HI, h), r); fg = ON_ACCENT; }
    else if (kind == 2) { dl->AddRectFilled(p, q, alpha(BAD, .10f + .16f * h), r); dl->AddRect(p, q, alpha(BAD, .55f), r); fg = BAD; }
    else if (kind == 0) dl->AddRectFilled(p, q, mix(PANEL, RAISED, .35f + h * .65f), r);
    else fg = mix(MUTED, TEXT, h);
    float x = p.x + (size.x - ts.x - is.x - gap) / 2, y = p.y + (size.y - ts.y) / 2;
    if (icon) dl->AddText(ImVec2(x, y), fg, icon);
    dl->AddText(ImVec2(x + is.x + gap, y), fg, label);
    ImGui::PopFont();
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return hit;
}

bool AppUi::toggle(const char* id, bool* v) {
    ImVec2 size(s(44), s(26)), p = ImGui::GetCursorScreenPos();
    bool hit = ImGui::InvisibleButton(id, size, ImGuiButtonFlags_EnableNav);
    if (hit) *v = !*v;
    float t = anim(ImGui::GetItemID(), *v ? 1.0f : 0.0f, 16), r = size.y / 2;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), mix(RAISED, ACCENT, t), r);
    if (t < .99f) dl->AddRect(p, ImVec2(p.x + size.x, p.y + size.y), alpha(MUTED, .45f * (1 - t)), r);
    dl->AddCircleFilled(ImVec2(p.x + r + t * (size.x - 2 * r), p.y + r), r - s(4), mix(MUTED, IM_COL32_WHITE, t));
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return hit;
}

bool AppUi::slider(const char* id, float* v, float lo, float hi, const char* fmt, float mul, float w, float step) {
    float valueW = s(52), trackW = w - valueW;
    ImVec2 p = ImGui::GetCursorScreenPos(), size(trackW, s(26));
    ImGui::InvisibleButton(id, size, ImGuiButtonFlags_EnableNav);
    bool active = ImGui::IsItemActive(), hover = ImGui::IsItemHovered(), changed = false;
    float knob = s(9), x0 = p.x + knob, x1 = p.x + trackW - knob, y = p.y + size.y / 2, nv = *v;
    if (step <= 0) step = (hi - lo) / 100.0f;
    if (active && ImGui::IsMouseDown(0)) nv = lo + clamp01((ImGui::GetIO().MousePos.x - x0) / (x1 - x0)) * (hi - lo);
    if (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible) {   // keyboard adjustment
        ImGui::SetItemKeyOwner(ImGuiKey_LeftArrow);
        ImGui::SetItemKeyOwner(ImGuiKey_RightArrow);
        float k = std::max(step, (hi - lo) / 20.0f);
        if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) nv -= k;
        if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) nv += k;
    }
    nv = std::max(lo, std::min(hi, lo + std::round((nv - lo) / step) * step));
    if (std::fabs(nv - *v) > 1e-5f && (active || ImGui::IsItemFocused())) { *v = nv; changed = true; }
    float t = clamp01((*v - lo) / (hi - lo)), kx = x0 + t * (x1 - x0);
    float h = anim(ImGui::GetItemID(), active ? 1.0f : hover ? 0.6f : 0.0f, 16);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float th = s(2.5f);
    dl->AddRectFilled(ImVec2(p.x, y - th), ImVec2(p.x + trackW, y + th), RAISED, th);
    if (t > 0) dl->AddRectFilled(ImVec2(p.x, y - th), ImVec2(kx, y + th), ACCENT, th);
    if (h > .01f) dl->AddCircleFilled(ImVec2(kx, y), knob + s(6) * h, alpha(ACCENT, .22f * h));
    dl->AddCircleFilled(ImVec2(kx, y), knob, IM_COL32(244, 247, 253, 255));
    char b[32];
    std::snprintf(b, sizeof b, fmt, double(*v * mul));
    ImGui::PushFont(semi_, 14);
    ImVec2 ts = ImGui::CalcTextSize(b);
    dl->AddText(ImVec2(p.x + w - ts.x, y - ts.y / 2), *v <= lo && lo == 0 ? MUTED : TEXT, *v <= lo && lo == 0 && mul == 100 ? "Off" : b);
    ImGui::PopFont();
    if (hover) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return changed;
}

bool AppUi::segmented(const char* id, int* v, const std::vector<std::string>& o, float w) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = s(38), cw = w / float(o.size());
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), PANEL, s(10));
    ImGui::PushID(id);
    float pos = anim(ImGui::GetID("sel"), float(*v), 16);
    dl->AddRectFilled(ImVec2(p.x + pos * cw + s(3), p.y + s(3)), ImVec2(p.x + (pos + 1) * cw - s(3), p.y + h - s(3)), ACCENT, s(8));
    bool ch = false;
    ImGui::PushFont(semi_, 14);
    for (int i = 0; i < int(o.size()); ++i) {
        ImGui::SetCursorScreenPos(ImVec2(p.x + float(i) * cw, p.y));
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("o", ImVec2(cw, h), ImGuiButtonFlags_EnableNav) && *v != i) { *v = i; ch = true; }
        bool hov = ImGui::IsItemHovered();
        ImVec2 ts = ImGui::CalcTextSize(o[size_t(i)].c_str());
        dl->AddText(ImVec2(p.x + (float(i) + .5f) * cw - ts.x / 2, p.y + (h - ts.y) / 2),
                    std::fabs(pos - float(i)) < .5f ? ON_ACCENT : hov ? TEXT : MUTED, o[size_t(i)].c_str());
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::PopID();
    }
    ImGui::PopFont();
    ImGui::PopID();
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy(ImVec2(w, h));
    return ch;
}

bool AppUi::select(const char* id, int* v, const std::vector<std::string>& o, float w) {
    ImVec2 p = ImGui::GetCursorScreenPos(), size(w, s(38));
    ImGui::PushID(id);
    if (ImGui::InvisibleButton("b", size, ImGuiButtonFlags_EnableNav)) ImGui::OpenPopup("menu");
    bool open = ImGui::IsPopupOpen("menu");
    float h = anim(ImGui::GetID("b"), open ? 1.0f : ImGui::IsItemHovered() ? .6f : 0.0f);
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + size.y), mix(PANEL, RAISED, .35f + .65f * h), s(10));
    ImGui::PushFont(semi_, 14.5f);
    int cur = std::max(0, std::min(int(o.size()) - 1, *v));
    float ty = p.y + (size.y - ImGui::GetFontSize()) / 2;
    dl->PushClipRect(p, ImVec2(p.x + w - s(34), p.y + size.y), true);
    dl->AddText(ImVec2(p.x + s(14), ty), TEXT, o[size_t(cur)].c_str());
    dl->PopClipRect();
    dl->AddText(ImVec2(p.x + w - s(28), ty), MUTED, IC_DOWN);
    ImGui::PopFont();
    bool ch = false;
    ImGui::SetNextWindowPos(ImVec2(p.x, p.y + size.y + s(4)));
    ImGui::SetNextWindowSizeConstraints(ImVec2(w, 0), ImVec2(w, s(340)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(s(6), s(6)));
    if (ImGui::BeginPopup("menu")) {
        for (int i = 0; i < int(o.size()); ++i) {
            ImGui::PushID(i);
            ImVec2 q = ImGui::GetCursorScreenPos();
            float rw = ImGui::GetContentRegionAvail().x, rh = s(34);
            bool hit = ImGui::InvisibleButton("i", ImVec2(rw, rh), ImGuiButtonFlags_EnableNav);
            ImDrawList* d2 = ImGui::GetWindowDrawList();
            if (ImGui::IsItemHovered() || ImGui::IsItemFocused()) d2->AddRectFilled(q, ImVec2(q.x + rw, q.y + rh), RAISED, s(7));
            ImGui::PushFont(i == cur ? semi_ : body_, 14.5f);
            d2->AddText(ImVec2(q.x + s(10), q.y + (rh - ImGui::GetFontSize()) / 2), i == cur ? ACCENT_HI : TEXT, o[size_t(i)].c_str());
            ImGui::PopFont();
            if (i == cur && ImGui::IsWindowAppearing()) ImGui::SetScrollHereY();
            if (hit) { ch = i != *v; *v = i; ImGui::CloseCurrentPopup(); }
            ImGui::PopID();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
    ImGui::PopID();
    return ch;
}

void AppUi::heading(const char* title, const char* sub) {
    text(display_, 28, TEXT, title);
    ImGui::Dummy(ImVec2(0, s(4)));
    text(body_, 15, MUTED, sub, std::min(ImGui::GetContentRegionAvail().x, s(640)));
    ImGui::Dummy(ImVec2(0, s(22)));
}
void AppUi::section(const char* title) {
    ImGui::Dummy(ImVec2(0, s(18)));
    text(display_, 18, TEXT, title);
    ImGui::Dummy(ImVec2(0, s(6)));
}

// Label + help on the left; leaves the cursor at the control on the right.
void AppUi::rowText(const char* label, const char* help, float cw) {
    float w = ImGui::GetContentRegionAvail().x, h = s(help && *help ? 58 : 46);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddLine(ImVec2(p.x, p.y + h), ImVec2(p.x + w, p.y + h), alpha(LINE, .55f));
    float y = p.y + (help && *help ? s(9) : (h - s(15)) / 2 - s(2));
    dl->PushClipRect(p, ImVec2(p.x + w - cw - s(16), p.y + h), true);
    dl->AddText(semi_, s(15), ImVec2(p.x, y), TEXT, label);
    if (help && *help) dl->AddText(body_, s(13.5f), ImVec2(p.x, y + s(21)), MUTED, help);
    dl->PopClipRect();
    ImGui::Dummy(ImVec2(w, h));
    ImVec2 next = ImGui::GetCursorScreenPos();
    ImGui::GetCurrentWindow()->DC.CursorPosPrevLine = next;
    ImGui::SetCursorScreenPos(ImVec2(p.x + w - cw, p.y + (h - s(26)) / 2));
}
bool AppUi::rowToggle(const char* label, const char* help, bool* v) {
    ImVec2 at = ImGui::GetCursorScreenPos();
    rowText(label, help, s(44));
    bool c = toggle(label, v);
    ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + s(help && *help ? 58 : 46) + 1));
    ImGui::Dummy(ImVec2(0, 0));
    markChanged(c);
    return c;
}
bool AppUi::rowSlider(const char* label, const char* help, float* v, float lo, float hi, const char* fmt, float mul, float step) {
    ImVec2 at = ImGui::GetCursorScreenPos();
    float cw = std::min(s(300), ImGui::GetContentRegionAvail().x * .5f);
    rowText(label, help, cw);
    bool c = slider(label, v, lo, hi, fmt, mul, cw, step);
    ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + s(help && *help ? 58 : 46) + 1));
    ImGui::Dummy(ImVec2(0, 0));
    markChanged(c);
    return c;
}

// ================================================================= controller
void AppUi::controller(float x, float y, float w, const UiStatus& st, bool lively, float glow) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    int px = w <= s(1) * 250 && w <= 260 ? 240 : w <= 660 ? 600 : 1200;
    float k = w / 1200.0f, h = 800 * k;
    ImVec2 a(x, y), b(x + w, y + h);
    ImU32 light = ImGui::ColorConvertFloat4ToU32(ImVec4(light_[0], light_[1], light_[2], 1));
    ImTextureData *body = tex("body", px), *gl = tex("glow", px), *co = tex("core", px);
    auto P = [&](float ax, float ay) { return ImVec2(x + ax * k, y + ay * k); };
    glowDisc(dl, P(600, 300), 900 * k, 640 * k, light, .34f * glow);
    if (body) dl->AddImage(body->GetTexRef(), a, b);
    if (gl) dl->AddImage(gl->GetTexRef(), a, b, ImVec2(0, 0), ImVec2(1, 1), alpha(light, glow));
    if (co) dl->AddImage(co->GetTexRef(), a, b, ImVec2(0, 0), ImVec2(1, 1), alpha(IM_COL32_WHITE, glow * .9f));
    if (!lively) return;

    // Haptics: arcs leaving each grip, wider and brighter with the actuator level.
    auto arcs = [&](float cx, float dir, float lvl) {
        for (int i = 0; i < 3; ++i) {
            float on = clamp01(lvl * 3.2f - float(i) * .8f);
            if (on <= .01f) continue;
            float r = (150 + 44 * float(i)) * k, mid = dir < 0 ? 3.1415927f - .22f : .22f;
            dl->PathArcTo(P(cx, 560), r, mid - .62f, mid + .62f, 24);
            dl->PathStroke(alpha(light, on * .9f), 0, std::max(1.5f, 7 * k));
        }
    };
    arcs(215, -1, st.levelL);
    arcs(985, 1, st.levelR);

    const InputState& in = st.input;
    if (!st.connected || !in.valid) return;
    auto press = [&](float cx, float cy, float r) {
        glowDisc(dl, P(cx, cy), r * 2.1f * k, r * 2.1f * k, ACCENT, .7f);
        dl->AddCircleFilled(P(cx, cy), r * k, alpha(ACCENT, .9f));
    };
    unsigned bt = in.buttons, hat = bt & 15;
    if (bt & 0x10) press(866, 322, 24);
    if (bt & 0x20) press(922, 378, 24);
    if (bt & 0x40) press(978, 322, 24);
    if (bt & 0x80) press(922, 266, 24);
    if (hat < 8) {
        if (hat == 7 || hat <= 1) press(278, 286, 16);
        if (hat >= 1 && hat <= 3) press(314, 322, 16);
        if (hat >= 3 && hat <= 5) press(278, 358, 16);
        if (hat >= 5) press(242, 322, 16);
    }
    if (bt & 0x1000) press(380, 234, 12);
    if (bt & 0x2000) press(820, 234, 12);
    auto stick = [&](float cx, float cy, int sx, int sy, bool down) {
        float dx = float(sx - 128) / 128.0f, dy = float(sy - 128) / 128.0f;
        if (std::fabs(dx) < .08f && std::fabs(dy) < .08f && !down) return;
        dl->AddCircleFilled(P(cx + dx * 34, cy + dy * 34), 13 * k, down ? ACCENT_HI : ACCENT);
    };
    stick(436, 470, in.lx, in.ly, bt & 0x4000);
    stick(764, 470, in.rx, in.ry, bt & 0x8000);
    if (in.l2 > 5) glowDisc(dl, P(345, 140), 110 * k, 62 * k, ACCENT_HI, .75f * float(in.l2) / 255);
    if (in.r2 > 5) glowDisc(dl, P(855, 140), 110 * k, 62 * k, ACCENT_HI, .75f * float(in.r2) / 255);
}

void AppUi::triggerView(const char* name, const TriggerEffect& e, float pull, float w, float h, bool mirror) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float z[10];
    const char* label;
    zones(e, z, label);
    dl->AddText(semi_, s(15), p, TEXT, name);
    ImVec2 ls = body_->CalcTextSizeA(s(14), FLT_MAX, 0, label);
    dl->AddText(body_, s(14), ImVec2(p.x + w - ls.x, p.y + s(1)), std::strcmp(label, "Free") ? ACCENT_HI : MUTED, label);
    float top = p.y + s(32), bot = p.y + h, gap = s(4), bw = (w - gap * 9) / 10;
    ImGui::PushID(name);
    for (int i = 0; i < 10; ++i) {
        int slot = mirror ? 9 - i : i;
        float bx = p.x + float(slot) * (bw + gap), v = anim(ImGui::GetID(i), z[i], 20);
        bool passed = pull * 10 > float(i) + .15f;
        dl->AddRectFilled(ImVec2(bx, top), ImVec2(bx + bw, bot), alpha(RAISED, passed ? .95f : .5f), s(4));
        if (v > .01f) dl->AddRectFilled(ImVec2(bx, bot - (bot - top) * v), ImVec2(bx + bw, bot), passed ? ACCENT_HI : alpha(ACCENT, .7f), s(4));
        else if (passed) dl->AddRectFilled(ImVec2(bx, bot - s(4)), ImVec2(bx + bw, bot), ACCENT_HI, s(2));
    }
    ImGui::PopID();
    ImGui::Dummy(ImVec2(w, h));
}

// ================================================================= frame
void AppUi::sidebar(const UiStatus& st, const UiActions& act) {
    static const struct { const char *icon, *name; } nav[PageCount] = {
        {IC_HOME, "Home"}, {IC_PAD, "Games"}, {IC_WAVES, "Feel"}, {IC_AUDIO, "Game sound"},
        {IC_BULB, "Speaker and light"}, {IC_PLAY, "Demos"}, {IC_GEAR, "Settings"}};
    float w = s(216), H = ImGui::GetWindowHeight();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 o = ImGui::GetWindowPos();
    dl->AddRectFilled(o, ImVec2(o.x + w, o.y + H), SIDE);
    controller(o.x + s(16), o.y + s(16), s(54), st, false, 1);
    dl->AddText(display_, s(19), ImVec2(o.x + s(78), o.y + s(22)), TEXT, "SenseForge");
    float y0 = s(84), rh = s(42);
    float sel = anim(ImGui::GetID("nav"), float(page_), 18);
    dl->AddRectFilled(ImVec2(o.x + s(12), o.y + y0 + sel * rh), ImVec2(o.x + w - s(12), o.y + y0 + sel * rh + s(38)), PANEL, s(10));
    for (int i = 0; i < PageCount; ++i) {
        ImGui::SetCursorPos(ImVec2(s(12), y0 + float(i) * rh));
        ImGui::PushID(i);
        ImVec2 p = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("n", ImVec2(w - s(24), s(38)), ImGuiButtonFlags_EnableNav)) page_ = Page(i);
        bool on = page_ == i, hov = ImGui::IsItemHovered();
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImU32 c = on ? TEXT : hov ? mix(MUTED, TEXT, .6f) : MUTED;
        dl->AddText(semi_, s(17), ImVec2(p.x + s(12), p.y + s(8)), on ? ACCENT_HI : c, nav[i].icon);
        dl->AddText(semi_, s(15), ImVec2(p.x + s(42), p.y + s(9.5f)), c, nav[i].name);
        ImGui::PopID();
    }
    // Update card: only there when there is something to do.
    const UiUpdate& up = st.update;
    bool busy = up.state == UiUpdate::Downloading || up.state == UiUpdate::Installing;
    if (up.state == UiUpdate::Available || busy) {
        ImGui::SetCursorPos(ImVec2(s(12), H - s(222)));
        ImVec2 p = ImGui::GetCursorScreenPos(), z(w - s(24), s(56)), q(p.x + z.x, p.y + z.y);
        if (ImGui::InvisibleButton("update", z, ImGuiButtonFlags_EnableNav) && !busy && act.installUpdate) act.installUpdate();
        bool hov = ImGui::IsItemHovered() && !busy;
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        float h = anim(ImGui::GetItemID(), hov ? 1.0f : 0.0f);
        dl->AddRectFilled(p, q, alpha(ACCENT, .16f + .10f * h), s(10));
        if (busy) {
            dl->PushClipRect(p, ImVec2(p.x + z.x * (up.state == UiUpdate::Installing ? 1.0f : up.progress), q.y), true);
            dl->AddRectFilled(p, q, alpha(ACCENT, .30f), s(10));
            dl->PopClipRect();
        }
        char pc[40];
        std::snprintf(pc, sizeof pc, "Downloading, %d%%", int(up.progress * 100));
        std::string t = "Update to " + up.version;
        dl->AddText(semi_, s(17), ImVec2(p.x + s(12), p.y + s(18)), ACCENT_HI, IC_RESET);
        dl->AddText(semi_, s(14), ImVec2(p.x + s(42), p.y + s(9)), TEXT, t.c_str());
        dl->AddText(body_, s(12.5f), ImVec2(p.x + s(42), p.y + s(30)), MUTED,
                    up.state == UiUpdate::Downloading ? pc : up.state == UiUpdate::Installing ? "Restarting" : "Restarts SenseForge");
    }
    // Tip link: quiet until pointed at.
    {
        ImGui::SetCursorPos(ImVec2(s(12), H - s(158)));
        ImVec2 p = ImGui::GetCursorScreenPos(), z(w - s(24), s(56)), q(p.x + z.x, p.y + z.y);
        if (ImGui::InvisibleButton("tip", z, ImGuiButtonFlags_EnableNav) && act.openTipPage) act.openTipPage();
        float h = anim(ImGui::GetItemID(), ImGui::IsItemHovered() || ImGui::IsItemFocused() ? 1.0f : 0.0f);
        const ImU32 love = IM_COL32(255, 138, 160, 255);
        dl->AddRectFilled(p, q, alpha(PANEL, .45f + .55f * h), s(10));
        dl->AddText(semi_, s(17), ImVec2(p.x + s(12), p.y + s(18)), love, IC_LOVE);
        dl->AddText(semi_, s(14), ImVec2(p.x + s(42), p.y + s(9)), mix(TEXT, love, h), "Enjoy the app? Give a tip");
        dl->AddText(body_, s(12.5f), ImVec2(p.x + s(42), p.y + s(30)), MUTED, "Made free with love");
        if (ImGui::IsItemHovered()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) {
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(s(10), s(7)));
                ImGui::SetTooltip("Opens Ko-fi in your browser");
                ImGui::PopStyleVar();
            }
        }
    }
    ImGui::SetCursorPos(ImVec2(s(12), H - s(86)));
    if (button("stop", st.paused ? IC_PLAY : IC_OCT, st.paused ? "Resume feedback" : "Stop all feedback", st.paused ? 1 : 2, w - s(24))) act.togglePause();
    const char* k = "Ctrl + Alt + End";
    ImVec2 ks = body_->CalcTextSizeA(s(13), FLT_MAX, 0, k);
    dl->AddText(body_, s(13), ImVec2(o.x + (w - ks.x) / 2, o.y + H - s(36)), MUTED, k);
}

void AppUi::titleButtons(const UiActions& act) {
    float W = ImGui::GetWindowWidth(), bw = s(46), bh = s(34);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const char* ic[4] = {IC_PIP, IC_MIN, IC_MAX, IC_X};
    const char* tip[4] = {"Quick panel (Ctrl + Alt + Home)", "Minimize", maximized_ ? "Restore" : "Maximize", "Close"};
    const std::function<void()>* fn[4] = {&act.toggleCompact, &act.minimize, &act.toggleMaximize, &act.close};
    for (int i = 0; i < 4; ++i) {
        ImGui::SetCursorPos(ImVec2(W - bw * float(4 - i), 0));
        ImGui::PushID(100 + i);
        ImVec2 p = ImGui::GetCursorScreenPos();
        bool hit = ImGui::InvisibleButton("t", ImVec2(bw, bh));
        float h = anim(ImGui::GetItemID(), ImGui::IsItemHovered() ? 1.0f : 0.0f, 20);
        if (h > .01f) dl->AddRectFilled(p, ImVec2(p.x + bw, p.y + bh), alpha(i == 3 ? IM_COL32(222, 62, 76, 255) : RAISED, h));
        dl->AddText(semi_, s(15), ImVec2(p.x + (bw - s(15)) / 2, p.y + s(7)), mix(MUTED, IM_COL32_WHITE, h), ic[i]);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) {
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(s(10), s(7)));
            ImGui::SetTooltip("%s", tip[i]);
            ImGui::PopStyleVar();
        }
        ImGui::PopID();
        if (hit && *fn[i]) (*fn[i])();
    }
    dragX0_ = 0;
    dragX1_ = W - bw * 4;
    dragH_ = s(34);
}

// The interface is lit by whatever the controller is showing.
void AppUi::followLight(const UiStatus& st) {
    float target[3] = {0.25f, 0.55f, 1.0f};
    if (st.ownLight && (st.r | st.g | st.b)) {
        float m = float(std::max({st.r, st.g, st.b})) / 255.0f, up = std::max(m, .55f) / m;
        target[0] = st.r / 255.0f * up; target[1] = st.g / 255.0f * up; target[2] = st.b / 255.0f * up;
    }
    for (int i = 0; i < 3; ++i) light_[i] = anim(9000u + unsigned(i), target[i], 10);
}

void AppUi::shutdown() {
    for (auto& [k, t] : tex_) if (t) IM_DELETE(t);
    tex_.clear();
    anim_.clear();
    body_ = semi_ = display_ = nullptr;
}

void AppUi::draw(const UiStatus& st, UserSettings& us, const std::vector<Profile>& profiles, const UiActions& act) {
    animatingNext_ = false;
    changed_ = false;
    time_ += ImGui::GetIO().DeltaTime;
    followLight(st);

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGui::Begin("SenseForge", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                            ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse);
    sidebar(st, act);
    float sx = s(216);
    ImGui::SetCursorPos(ImVec2(sx, s(34)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(page_ == Home ? 0 : s(36), page_ == Home ? 0 : s(6)));
    ImGui::PushID(int(page_));   // separate scroll position per page
    ImGui::BeginChild("page", ImVec2(ImGui::GetWindowWidth() - sx, ImGui::GetWindowHeight() - s(34)), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    switch (page_) {
        case Home: pageHome(st, us, act); break;
        case Games: pageGames(st, us, profiles, act); break;
        case Feel: pageFeel(st, us); break;
        case Sound: pageSound(st, us); break;
        case Light: pageLight(st, us, act); break;
        case Demos: pageDemos(st, act); break;
        default: pageSettings(st, us, act); break;
    }
    if (page_ != Home) ImGui::Dummy(ImVec2(0, s(28)));
    ImGui::EndChild();
    ImGui::PopID();
    titleButtons(act);
    ImGui::End();

    // Apply edits at once; write settings.ini only when the control is released.
    bool held = ImGui::IsMouseDown(0);
    if (changed_ || (dirty_ && !held)) {
        act.setSettings(us, !held);
        if (!held) dirty_ = false;
    }
    animating_ = animatingNext_;
}

// ================================================================= pages
void AppUi::pageHome(const UiStatus& st, UserSettings& us, const UiActions& act) {
    float W = ImGui::GetWindowWidth(), H = ImGui::GetWindowHeight(), deck = s(262), hero = std::max(s(330), H - deck);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 o = ImGui::GetWindowPos();

    // The controller: the one light source on the page.
    float cw = std::min(W * .56f, (hero - s(10)) * 1.5f), cx = o.x + W - cw - s(26), cy = o.y + (hero - cw * 2 / 3) / 2 - s(8);
    float g = st.paused ? .12f : st.connected ? 1.0f : .72f;
    dl->PushClipRect(ImVec2(o.x, o.y - s(34)), ImVec2(o.x + W, o.y + H));   // let the light reach the title bar
    controller(cx, cy, cw, st, true, anim(ImGui::GetID("glow"), g, 6));
    dl->PopClipRect();

    std::string title, sub;
    ImU32 note = MUTED;
    bool demo = !st.test.empty();
    if (st.paused) { title = "Feedback is stopped"; sub = "Nothing is sent to your controller until you resume."; }
    else if (demo) { title = std::string("Demo: ") + demoName(st.test); sub = st.connected ? "Hold the controller to feel each effect as it plays."
                                                                     : "Watch the effects here, or connect a controller to feel them."; }
    else if (st.gameActive) {
        title = st.gameId == "generic" ? (st.gameExe.empty() ? "Game detected" : st.gameExe) : st.gameName;
        if (st.background) sub = "Paused while the game is in the background.";
        else if (st.mode == IntegrationMode::Passive) sub = "This game drives the controller itself, so SenseForge leaves it alone.";
        else if (st.mode == IntegrationMode::Augment) sub = (st.pcNative ? "The game handles " + sentenceFeatures(st.pcNative) + ". " : std::string()) + "SenseForge adds " +
                                                           sentenceFeatures(uint8_t(st.ps5Features & ~st.pcNative)) + ".";
        else sub = st.telemetryLive ? "Feedback is driven by the game's live data." : "Feedback is driven by the game's sound.";
    } else if (!st.connected) { title = "Connect your controller"; sub = st.connectNote.empty() ? "Plug in a DualSense with a USB cable for full haptics. Bluetooth works with standard rumble." : st.connectNote; }
    else { title = "Ready to play"; sub = "Start a game and SenseForge loads its profile for you."; }

    float lx = s(36), lw = W - cw - s(80);
    ImGui::SetCursorPos(ImVec2(lx, std::max(s(20), hero * .5f - s(132))));
    ImGui::BeginGroup();
    text(display_, 32, TEXT, title.c_str(), lw);
    ImGui::Dummy(ImVec2(0, s(8)));
    text(body_, 16, note, sub.c_str(), lw);
    ImGui::Dummy(ImVec2(0, s(20)));
    if (st.paused) { if (button("resume", IC_PLAY, "Resume feedback", 1)) act.togglePause(); }
    else if (demo) { if (button("stopdemo", IC_STOP, "Stop demo", 1)) act.stopTest(); }
    else if (!st.gameActive) { if (button("demo", IC_PLAY, "Try a demo", 1)) page_ = Demos; }
    if (st.connected) {
        ImGui::Dummy(ImVec2(0, s(20)));
        auto line = [&](const char* ic, const std::string& t, ImU32 c) {
            ImVec2 p = ImGui::GetCursorScreenPos();
            dl->AddText(body_, s(16), p, c, ic);
            dl->AddText(body_, s(14.5f), ImVec2(p.x + s(26), p.y + s(1)), MUTED, t.c_str());
            ImGui::Dummy(ImVec2(lw, s(25)));
        };
        line(st.usb ? IC_USB : IC_BT, std::string(st.edge ? "DualSense Edge" : "DualSense") + (st.usb ? " by USB" : " by Bluetooth, standard rumble"), MUTED);
        const InputState& in = st.input;
        if (in.valid) {
            bool low = in.battery <= 15 && in.batteryState == InputState::Discharging, chg = in.batteryState == InputState::Charging;
            line(chg ? IC_BAT_CHG : low ? IC_BAT_LOW : in.battery > 70 ? IC_BAT_FULL : IC_BAT_MED,
                 std::to_string(in.battery) + "% battery" + (chg ? ", charging" : in.batteryState == InputState::Full ? ", fully charged" : low ? ", charge soon" : ""),
                 low ? WARN : chg ? GOOD : MUTED);
        }
        if (st.antiCheat) line(IC_SHIELD, "Anti-cheat running", MUTED);
        if (st.usb && !st.hdHaptics && !st.hapticsNote.empty()) line(IC_ALERT, "Haptics audio device not found", WARN);
    }
    ImGui::EndGroup();

    // Console strip: what the controller is doing, then the controls people reach for.
    float y = hero;
    dl->AddRectFilled(ImVec2(o.x, o.y + y), ImVec2(o.x + W, o.y + H + s(40)), PANEL);
    float pad = s(36), gap = s(36), third = (W - pad * 2 - gap * 2) / 3, vh = s(92);
    ImGui::SetCursorPos(ImVec2(pad, y + s(24)));
    triggerView("Left trigger", st.left, st.input.valid ? st.input.l2 / 255.0f : 0, third, vh, false);
    ImGui::SetCursorPos(ImVec2(pad + third + gap, y + s(24)));
    {
        ImVec2 p = ImGui::GetCursorScreenPos();
        dl->AddText(semi_, s(15), p, TEXT, "Haptics");
        float lv[2] = {st.levelL, st.levelR};
        const char* nm[2] = {"Left", "Right"};
        for (int i = 0; i < 2; ++i) {
            float by = p.y + s(40) + float(i) * s(28), bx = p.x + s(48), n = 24, sw = (third - s(48) - s(3) * (n - 1)) / n;
            dl->AddText(body_, s(14), ImVec2(p.x, by - s(3)), MUTED, nm[i]);
            for (int j = 0; j < int(n); ++j) {
                bool on = lv[i] * n > float(j) + .3f;
                dl->AddRectFilled(ImVec2(bx + float(j) * (sw + s(3)), by), ImVec2(bx + float(j) * (sw + s(3)) + sw, by + s(12)),
                                  on ? (j > 20 ? WARN : ACCENT) : alpha(RAISED, .8f), s(2));
            }
        }
    }
    ImGui::SetCursorPos(ImVec2(pad + (third + gap) * 2, y + s(24)));
    triggerView("Right trigger", st.right, st.input.valid ? st.input.r2 / 255.0f : 0, third, vh, false);

    float y2 = y + s(140);
    dl->AddLine(ImVec2(o.x + pad, o.y + y2), ImVec2(o.x + W - pad, o.y + y2), alpha(LINE, .8f));
    float half = (W - pad * 2 - s(56)) / 2;
    auto quick = [&](float qx, float qy, const char* label, auto ctl) {
        ImGui::SetCursorPos(ImVec2(qx, qy + s(3)));
        text(semi_, 15, TEXT, label);
        ImGui::SetCursorPos(ImVec2(qx + s(148), qy));
        ctl();
    };
    float q1 = y2 + s(22), q2 = q1 + s(44);
    quick(pad, q1, "Overall strength", [&] { markChanged(slider("mast", &us.gains.master, 0, 1.5f, "%.0f%%", 100, half - s(148), .05f)); });
    quick(pad, q2, "Speaker volume", [&] { markChanged(slider("vol", &us.gains.speakerVolume, 0, 1, "%.0f%%", 100, half - s(148), .01f)); });
    float rx = pad + half + s(56);
    auto sw = [&](float qy, const char* label, bool* v) {
        ImGui::SetCursorPos(ImVec2(rx, qy + s(3)));
        text(semi_, 15, TEXT, label);
        ImGui::SetCursorPos(ImVec2(W - pad - s(44), qy));
        markChanged(toggle(label, v));
    };
    sw(q1, "Adaptive triggers", &us.triggers);
    sw(q2, "Reactive light", &us.lightbar);
}

void AppUi::pageGames(const UiStatus& st, UserSettings& us, const std::vector<Profile>& profiles, const UiActions& act) {
    heading("Games", "SenseForge loads the right profile when a game starts. There is nothing to launch or set per game unless a note below says so.");
    rowToggle("Enhance games that aren't listed", "Uses the game's sound when a fullscreen game has no profile", &us.enhanceUnknown);
    ImGui::Dummy(ImVec2(0, s(18)));
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x, bw = s(190);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(s(38), s(10)));
    ImGui::PushFont(body_, 15);
    ImGui::SetNextItemWidth(w - bw - s(12));
    ImGui::InputTextWithHint("##find", "Find a game", search_, sizeof search_);
    ImGui::GetWindowDrawList()->AddText(body_, s(16), ImVec2(p.x + s(13), p.y + s(9)), MUTED, IC_SEARCH);
    ImGui::PopFont();
    ImGui::PopStyleVar();
    ImGui::SameLine(0, s(12));
    if (button("folder", IC_FOLDER, "Open profiles folder", 0, bw)) act.openProfilesFolder();

    std::string q = toLower(search_);
    int shown = 0;
    auto group = [&](const char* title, auto pred) {
        bool first = true;
        for (auto& g : profiles) {
            if (!pred(g) || (!q.empty() && toLower(g.name).find(q) == std::string::npos)) continue;
            if (first) { section(title); first = false; }
            ++shown;
            bool active = st.gameActive && st.gameId == g.id;
            std::string how;
            if (g.mode == IntegrationMode::Passive) how = "The game drives the controller";
            else {
                how = g.mode == IntegrationMode::Augment ? "Adds " + sentenceFeatures(uint8_t(g.ps5Features & ~g.pcNative)) : std::string("Feedback");
                how += g.adapter == "audio" ? " from game sound" : " from live game data";
            }
            std::string setup = g.adapter == "forza" ? "Turn on Data Out: 127.0.0.1, port 5300" : g.adapter == "f1" ? "Turn on UDP telemetry: 127.0.0.1, port 20777"
                              : g.adapter == "outgauge" ? "Turn on OutGauge: 127.0.0.1, port 4444" : "";
            ImVec2 at = ImGui::GetCursorScreenPos();
            float rw = ImGui::GetContentRegionAvail().x, rh = s(46);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            if (active) dl->AddRectFilled(ImVec2(at.x - s(12), at.y + s(2)), ImVec2(at.x + rw + s(12), at.y + rh - s(2)), alpha(ACCENT, .16f), s(10));
            else dl->AddLine(ImVec2(at.x, at.y + rh), ImVec2(at.x + rw, at.y + rh), alpha(LINE, .5f));
            float col = std::max(s(270), rw * .42f);
            dl->PushClipRect(at, ImVec2(at.x + col - s(12), at.y + rh), true);
            dl->AddText(semi_, s(15), ImVec2(at.x, at.y + s(13)), active ? ACCENT_HI : TEXT, g.name.c_str());
            dl->PopClipRect();
            dl->PushClipRect(at, ImVec2(at.x + rw, at.y + rh), true);
            dl->AddText(body_, s(14), ImVec2(at.x + col, at.y + (setup.empty() ? s(14) : s(5))), MUTED, how.c_str());
            if (!setup.empty()) dl->AddText(body_, s(13), ImVec2(at.x + col, at.y + s(24)), WARN, setup.c_str());
            dl->PopClipRect();
            if (active) {
                const char* t = "Playing";
                ImVec2 ts = semi_->CalcTextSizeA(s(14), FLT_MAX, 0, t);
                dl->AddText(semi_, s(14), ImVec2(at.x + rw - ts.x, at.y + s(14)), ACCENT_HI, t);
            }
            ImGui::Dummy(ImVec2(rw, rh));
        }
    };
    group("Enhanced by SenseForge", [](const Profile& g) { return g.mode == IntegrationMode::Replace; });
    group("Adds what the PC version is missing", [](const Profile& g) { return g.mode == IntegrationMode::Augment; });
    group("Already complete on PC", [](const Profile& g) { return g.mode == IntegrationMode::Passive; });
    if (!shown) {
        ImGui::Dummy(ImVec2(0, s(26)));
        text(body_, 15, MUTED, "No game matches. Games without a profile still work through their sound.");
    }
}

void AppUi::pageFeel(const UiStatus&, UserSettings& us) {
    heading("Feel", "Set how strong each kind of feedback is, and which PS5 game's controller options to use.");
    text(display_, 18, TEXT, "Strength");
    ImGui::Dummy(ImVec2(0, s(6)));
    auto pct = [&](const char* l, const char* h, float* v) { rowSlider(l, h, v, 0, 1.5f, "%.0f%%", 100, .05f); };
    pct("Everything", "Scales all haptics together", &us.gains.master);
    pct("Vehicles", "Engine, road, gears and crashes", &us.gains.vehicle);
    pct("Weapons", "Shots and recoil", &us.gains.weapon);
    pct("Footsteps", "Steps and landings", &us.gains.footsteps);
    pct("Environment", "Explosions and weather", &us.gains.environment);
    pct("Damage and health", "Hits and heartbeat (demos only for now)", &us.gains.vitals);
    pct("Button clicks", "A small tap when you press a button", &us.gains.inputHaptics);
    pct("Bluetooth rumble", "Strength of standard rumble without a cable", &us.btRumble);

    section("Controller options");
    std::vector<std::string> names;
    int cur = 0;
    for (size_t i = 0; i < settingsMenus().size(); ++i) {
        names.push_back(i == 0 ? "PS5 console" : settingsMenus()[i].title);
        if (settingsMenus()[i].id == us.menuId) cur = int(i);
    }
    ImVec2 at = ImGui::GetCursorScreenPos();
    float cw = std::min(s(320), ImGui::GetContentRegionAvail().x * .5f);
    rowText("Options from", "Shows the same choices that game has on PS5", cw);
    ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, ImGui::GetCursorScreenPos().y - s(6)));
    if (select("menu", &cur, names, cw)) { us.menuId = settingsMenus()[size_t(cur)].id; markChanged(true); }
    ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + s(59)));
    const SettingsMenu* m = findSettingsMenu(us.menuId);
    if (!m) return;
    ImGui::PushID(m->id.c_str());
    for (auto& o : m->options) {
        std::string key = toLower(m->id + "." + o.label);
        auto it = us.menuValues.find(key);
        float v = it == us.menuValues.end() ? o.defaultValue : it->second;
        bool ch = false;
        if (o.kind == MenuOption::Toggle) {
            bool b = v > .5f;
            ch = rowToggle(o.label.c_str(), o.help.c_str(), &b);
            v = b ? 1.0f : 0.0f;
        } else if (o.kind == MenuOption::Slider) {
            ch = rowSlider(o.label.c_str(), o.help.c_str(), &v, o.minV, o.maxV, "%.0f", 1, std::max(1.0f, o.step));
        } else {
            ImVec2 a2 = ImGui::GetCursorScreenPos();
            float sw = std::min(s(94) * float(o.choices.size()), ImGui::GetContentRegionAvail().x * .56f);
            size_t longest = 0;
            for (auto& c : o.choices) longest = std::max(longest, c.size());
            bool seg = longest <= 12;
            if (!seg) sw = cw;
            rowText(o.label.c_str(), o.help.c_str(), sw);
            ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, ImGui::GetCursorScreenPos().y - s(6)));
            int i = int(v + .5f);
            ch = seg ? segmented(o.label.c_str(), &i, o.choices, sw) : select(o.label.c_str(), &i, o.choices, sw);
            v = float(i);
            ImGui::SetCursorScreenPos(ImVec2(a2.x, a2.y + s(59)));
            ImGui::Dummy(ImVec2(0, 0));
            markChanged(ch);
        }
        if (ch) us.menuValues[key] = v;
    }
    ImGui::PopID();
}

void AppUi::pageSound(const UiStatus& st, UserSettings& us) {
    heading("Game sound", "Games that don't share live data are felt through their sound. SenseForge listens only while such a game is running.");
    rowSlider("Strength", "How strongly game sound is turned into haptics", &us.gains.passthrough, 0, 1.5f, "%.0f%%", 100, .05f);
    section("Character");
    float w = ImGui::GetContentRegionAvail().x, gap = s(10);
    int n = int(tonePresets().size()) + 1, cols = 4;
    float tw = (w - gap * float(cols - 1)) / float(cols), th = s(92);
    ImVec2 o = ImGui::GetCursorScreenPos();
    static const char* names[] = {"Automatic", "Balanced", "Punchy", "Deep rumble", "Fine texture", "Cinematic", "Music", "Feel the sound"};
    static const char* what[] = {"Picks one by genre", "A bit of everything", "Shooters", "Driving, explosions", "Surfaces, rain", "Story games", "Rhythm", "Accessibility"};
    for (int i = 0; i < n; ++i) {
        std::string id = i == 0 ? "auto" : tonePresets()[size_t(i - 1)].id;
        bool on = us.tone == id;
        ImVec2 p(o.x + float(i % cols) * (tw + gap), o.y + float(i / cols) * (th + gap)), q(p.x + tw, p.y + th);
        ImGui::SetCursorScreenPos(p);
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("tone", ImVec2(tw, th), ImGuiButtonFlags_EnableNav)) { us.tone = id; markChanged(true); }
        float h = anim(ImGui::GetItemID(), on ? 1.0f : ImGui::IsItemHovered() ? .3f : 0.0f);
        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p, q, mix(PANEL, IM_COL32(43, 66, 112, 255), h), s(12));
        if (on) dl->AddRect(p, q, ACCENT, s(12), 0, s(1.5f));
        dl->AddText(semi_, s(15), ImVec2(p.x + s(14), p.y + s(12)), TEXT, names[i]);
        dl->AddText(body_, s(13), ImVec2(p.x + s(14), p.y + s(32)), on ? mix(MUTED, TEXT, .5f) : MUTED, what[i]);
        if (i > 0) {   // the preset's real five-band shape
            auto& eq = tonePresets()[size_t(i - 1)].s.eq;
            float bw = (tw - s(28) - s(16)) / 5;
            for (int b = 0; b < 5; ++b) {
                float bx = p.x + s(14) + float(b) * (bw + s(4)), bh = s(20) * eq[size_t(b)] / 1.3f;
                dl->AddRectFilled(ImVec2(bx, q.y - s(12) - bh), ImVec2(bx + bw, q.y - s(12)), on ? ACCENT_HI : alpha(MUTED, .5f), s(2));
            }
        }
        ImGui::PopID();
    }
    ImGui::SetCursorScreenPos(o);
    ImGui::Dummy(ImVec2(w, float((n + cols - 1) / cols) * (th + gap)));

    section("Fine-tuning");
    const TonePreset* tp = findTonePreset(us.tone);
    float vg = us.voiceGuard < 0 ? (tp ? tp->s.voiceGuard : .6f) : us.voiceGuard, gt = us.gate < 0 ? (tp ? tp->s.gate : .25f) : us.gate;
    if (rowSlider("Voice Guard", "Softens vibration while characters are talking", &vg, 0, 1, "%.0f%%", 100, .05f)) us.voiceGuard = vg;
    if (rowSlider("Background filter", "Ignores constant quiet sound such as wind or hum", &gt, 0, 1, "%.0f%%", 100, .05f)) us.gate = gt;
    rowToggle("Left and right", "Sound from the left is felt on the left", &us.stereoHaptics);
    ImVec2 a = ImGui::GetCursorScreenPos();
    float cw = std::min(s(360), ImGui::GetContentRegionAvail().x * .55f);
    rowText("Feel", "The raw sound, recognised moments, or both", cw);
    ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, ImGui::GetCursorScreenPos().y - s(6)));
    markChanged(segmented("mode", &us.audioMode, {"Both", "Sound only", "Moments only"}, cw));
    ImGui::SetCursorScreenPos(ImVec2(a.x, a.y + s(59)));
    ImGui::Dummy(ImVec2(0, 0));
    (void)st;
}

void AppUi::pageLight(const UiStatus& st, UserSettings& us, const UiActions& act) {
    heading("Speaker and light", "Sounds from the controller itself, and the light around the touchpad.");
    text(display_, 18, TEXT, "Controller speaker");
    ImGui::Dummy(ImVec2(0, s(6)));
    rowSlider("Volume", "Sets the speaker inside the controller", &us.gains.speakerVolume, 0, 1, "%.0f%%", 100, .01f);
    rowSlider("Effect sounds", "Clicks, impacts and splashes added by SenseForge", &us.gains.speaker, 0, 1.5f, "%.0f%%", 100, .05f);
    rowToggle("Mute", "Turns the controller speaker off", &us.speakerMute);
    ImGui::Dummy(ImVec2(0, s(14)));
    if (st.connected && st.usb) { if (button("test", IC_VOL, "Play test sound")) act.testSpeaker(); }
    else text(body_, 14.5f, MUTED, "Connect the controller by USB to use its speaker.");
    section("Light");
    rowToggle("React to the game", "Shift lights while driving, colours by situation", &us.lightbar);
    static const char* idle[] = {"Leave as is", "Blue", "Breathing", "Rainbow", "Battery"};
    ImVec2 a = ImGui::GetCursorScreenPos();
    float cw = std::min(s(500), ImGui::GetContentRegionAvail().x * .68f);
    rowText("When no game is running", "", cw);
    ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, a.y + s(4)));
    markChanged(segmented("idle", &us.idleLight, std::vector<std::string>(idle, idle + 5), cw));
    ImGui::SetCursorScreenPos(ImVec2(a.x, a.y + s(47)));
    ImGui::Dummy(ImVec2(0, 0));
}

void AppUi::pageDemos(const UiStatus& st, const UiActions& act) {
    heading("Demos", st.connected ? "Hold the controller and pick a scene to feel what SenseForge can do." : "Pick a scene to watch the effects. Connect a controller to feel them too.");
    float w = ImGui::GetContentRegionAvail().x, cw = std::min(s(400), w * .52f);
    ImVec2 o = ImGui::GetCursorScreenPos();
    float listW = w - cw - s(28), rh = s(58);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    controller(o.x + listW + s(28), o.y + s(10), cw, st, true, st.paused ? .12f : 1);
    ImGui::SetCursorScreenPos(ImVec2(o.x + listW + s(28), o.y + s(30) + cw * 2 / 3));
    float tw = (cw - s(24)) / 2;
    triggerView("Left trigger", st.left, st.input.valid ? st.input.l2 / 255.0f : 0, tw, s(84), false);
    ImGui::SetCursorScreenPos(ImVec2(o.x + listW + s(52) + tw, o.y + s(30) + cw * 2 / 3));
    triggerView("Right trigger", st.right, st.input.valid ? st.input.r2 / 255.0f : 0, tw, s(84), false);
    for (int i = 0; i < 7; ++i) {
        const DemoInfo& d = kDemos[i];
        bool on = st.test == d.id;
        ImVec2 p(o.x, o.y + float(i) * (rh + s(6))), q(p.x + listW, p.y + rh);
        ImGui::SetCursorScreenPos(p);
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("d", ImVec2(listW, rh), ImGuiButtonFlags_EnableNav)) { if (on) act.stopTest(); else act.runTest(d.id); }
        bool hov = ImGui::IsItemHovered();
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        float h = anim(ImGui::GetItemID(), on ? 1.0f : hov ? .5f : 0.0f);
        dl->AddRectFilled(p, q, mix(PANEL, RAISED, h), s(12));
        if (on) {
            dl->PushClipRect(p, ImVec2(p.x + listW * st.testProgress, q.y), true);
            dl->AddRectFilled(p, q, alpha(ACCENT, .28f), s(12));
            dl->PopClipRect();
        }
        dl->AddText(semi_, s(20), ImVec2(p.x + s(16), p.y + s(18)), on || hov ? ACCENT_HI : MUTED, on ? IC_STOP : demoIcon(d.id));
        dl->PushClipRect(p, ImVec2(q.x - s(10), q.y), true);
        dl->AddText(semi_, s(15), ImVec2(p.x + s(52), p.y + s(9)), TEXT, d.name);
        dl->AddText(body_, s(13), ImVec2(p.x + s(52), p.y + s(31)), MUTED, d.what);
        dl->PopClipRect();
        ImGui::PopID();
    }
    ImGui::Dummy(ImVec2(0, s(4)));
}

void AppUi::pageSettings(const UiStatus& st, UserSettings& us, const UiActions& act) {
    heading("Settings", "How SenseForge behaves on this PC.");
    rowToggle("Pause in the background", "Stops feedback when you switch away from the game", &us.autoPause);
    rowToggle("Keep running when closed", "Closing the window leaves SenseForge in the tray with the interface unloaded", &us.closeToTray);
    ImGui::Dummy(ImVec2(0, s(16)));
    if (button("compact", IC_PIP, "Open quick panel")) act.toggleCompact();
    ImGui::SameLine(0, s(10));
    if (button("reset", IC_RESET, confirmReset_ ? "Reset every setting?" : "Reset settings", confirmReset_ ? 2 : 0)) {
        if (confirmReset_) { us.reset(); markChanged(true); }
        confirmReset_ = !confirmReset_;
    } else if (confirmReset_ && ImGui::IsMouseClicked(0)) confirmReset_ = false;

    section("Updates");
    {
        const UiUpdate& up = st.update;
        std::string info = "Version " SF_VERSION, help;
        char pc[40];
        std::snprintf(pc, sizeof pc, "Downloading, %d%%", int(up.progress * 100));
        switch (up.state) {
            case UiUpdate::Checking: help = "Checking GitHub"; break;
            case UiUpdate::Current: help = "You have the latest version"; break;
            case UiUpdate::Available: help = "Version " + up.version + " is ready to install. Your settings are kept."; break;
            case UiUpdate::Downloading: help = pc; break;
            case UiUpdate::Installing: help = "Restarting"; break;
            case UiUpdate::Failed: help = up.note; break;
            default: help = "Updates come from SenseForge's GitHub page"; break;
        }
        ImVec2 at = ImGui::GetCursorScreenPos();
        float bw = s(150);
        rowText(info.c_str(), help.c_str(), bw);
        ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, ImGui::GetCursorScreenPos().y - s(6)));
        bool busy = up.state == UiUpdate::Checking || up.state == UiUpdate::Downloading || up.state == UiUpdate::Installing;
        ImGui::BeginDisabled(busy);
        if (up.state == UiUpdate::Available) { if (button("upd", IC_RESET, "Update now", 1, bw)) act.installUpdate(); }
        else if (button("chk", IC_RESET, busy ? "Working" : "Check now", 0, bw)) act.checkUpdate();
        ImGui::EndDisabled();
        ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + s(59)));
        ImGui::Dummy(ImVec2(0, 0));
    }
    rowToggle("Look for updates", "Asks GitHub once a day. Nothing installs until you say so.", &us.checkUpdates);
    ImGui::Dummy(ImVec2(0, s(14)));
    if (button("gh", nullptr, "Open GitHub page")) act.openGitHub();

    section("Details");
    auto kv = [&](const char* k, const std::string& v) {
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddText(body_, s(14), p, MUTED, k);
        dl->PushClipRect(p, ImVec2(p.x + ImGui::GetContentRegionAvail().x, p.y + s(24)), true);
        dl->AddText(body_, s(14), ImVec2(p.x + s(150), p.y), TEXT, v.c_str());
        dl->PopClipRect();
        ImGui::Dummy(ImVec2(0, s(25)));
    };
    kv("Firmware", st.firmware.empty() ? "No controller connected" : st.firmware);
    kv("Haptics", st.hdHaptics ? "Streaming over USB" : st.connected && !st.usb ? "Standard rumble over Bluetooth" : "Asleep until needed");
    if (st.gameActive) kv("Profile", st.gameName + (st.gameExe.empty() ? "" : " (" + st.gameExe + ")"));
    if (!st.telemetry.empty()) kv("Game data", st.telemetry);
    if (!st.audio.empty()) kv("Game sound", st.audio);
    char b[64];
    std::snprintf(b, sizeof b, "%.2f ms of work per update", double(st.cpuMs));
    kv("Engine", b);
    kv("Game contact", "None: no mods, injection, memory access or simulated input");

    section("Activity");
    ImGui::PushStyleColor(ImGuiCol_ChildBg, SIDE);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, s(12));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(s(16), s(12)));
    ImGui::BeginChild("log", ImVec2(0, s(210)), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PushFont(body_, 13.5f);
    ImGuiListClipper clip;
    clip.Begin(int(log_.size()), s(21));
    while (clip.Step())
        for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
            ImVec2 p = ImGui::GetCursorScreenPos();
            const std::string& l = log_[size_t(i)];
            std::string t = l.substr(0, std::min<size_t>(8, l.size())), m = l.size() > 9 ? l.substr(9) : "";
            ImGui::GetWindowDrawList()->AddText(p, MUTED, t.c_str());
            ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + s(72), p.y), TEXT, m.c_str());
            ImGui::Dummy(ImVec2(s(72) + ImGui::CalcTextSize(m.c_str()).x, s(21)));
        }
    ImGui::PopFont();
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - s(4)) ImGui::SetScrollHereY(1);
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

// ================================================================= quick panel
void AppUi::drawCompact(const UiStatus& st, UserSettings& us, const UiActions& act) {
    animatingNext_ = false;
    changed_ = false;
    followLight(st);
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGui::Begin("quick", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse);
    float W = ImGui::GetWindowWidth(), pad = s(20);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 o = ImGui::GetWindowPos();
    controller(o.x + pad - s(6), o.y + s(14), s(84), st, false, st.paused ? .12f : 1);
    std::string t = st.paused ? "Feedback is stopped" : !st.test.empty() ? std::string("Demo: ") + demoName(st.test) : st.gameActive ? (st.gameId == "generic" ? st.gameExe : st.gameName) : "No game running";
    dl->PushClipRect(o, ImVec2(o.x + W - s(44), o.y + s(80)), true);
    dl->AddText(display_, s(17), ImVec2(o.x + s(112), o.y + s(24)), TEXT, t.c_str());
    std::string b = !st.connected ? "No controller" : st.input.valid ? std::to_string(st.input.battery) + "% battery" : "Connected";
    dl->AddText(body_, s(13.5f), ImVec2(o.x + s(112), o.y + s(47)), MUTED, b.c_str());
    dl->PopClipRect();
    auto row = [&](float y, const char* label, auto ctl) {
        dl->AddText(semi_, s(14.5f), ImVec2(o.x + pad, o.y + y + s(4)), TEXT, label);
        ctl(y);
    };
    float cw = W - pad * 2 - s(76);
    auto sl = [&](float y, const char* label, float* v, float hi, float step) {
        row(y, label, [&](float yy) { ImGui::SetCursorPos(ImVec2(W - pad - cw, yy)); markChanged(slider(label, v, 0, hi, "%.0f%%", 100, cw, step)); });
    };
    sl(s(92), "Strength", &us.gains.master, 1.5f, .05f);
    sl(s(130), "Sound", &us.gains.passthrough, 1.5f, .05f);
    sl(s(168), "Speaker", &us.gains.speakerVolume, 1, .01f);
    auto tg = [&](float y, const char* label, bool* v) {
        row(y, label, [&](float yy) { ImGui::SetCursorPos(ImVec2(W - pad - s(44), yy)); markChanged(toggle(label, v)); });
    };
    tg(s(212), "Adaptive triggers", &us.triggers);
    tg(s(248), "Reactive light", &us.lightbar);
    ImGui::SetCursorPos(ImVec2(pad, s(292)));
    if (button("stop", st.paused ? IC_PLAY : IC_OCT, st.paused ? "Resume" : "Stop all", st.paused ? 1 : 2, (W - pad * 2 - s(10)) / 2)) act.togglePause();
    ImGui::SameLine(0, s(10));
    if (button("full", IC_MAX, "Full window", 0, (W - pad * 2 - s(10)) / 2)) act.toggleCompact();
    ImGui::SetCursorPos(ImVec2(W - s(40), s(6)));
    if (button("x", IC_X, "", 3, s(34)) && act.close) act.close();
    dl->AddRect(o, ImVec2(o.x + W, o.y + ImGui::GetWindowHeight()), LINE);
    dragX0_ = 0; dragX1_ = W - s(44); dragH_ = s(84);
    ImGui::End();
    bool held = ImGui::IsMouseDown(0);
    if (changed_ || (dirty_ && !held)) {
        act.setSettings(us, !held);
        if (!held) dirty_ = false;
    }
    animating_ = animatingNext_;
}

} // namespace sf
