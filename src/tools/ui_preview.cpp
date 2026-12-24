// Renders the interface to PNG with a tiny software rasteriser, so every page
// can be reviewed without a GPU or Windows. Usage: ui_preview <outdir> [scale]
#include "../ui/app_ui.h"
#include "imgui.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>
using namespace sf;

static std::vector<float> fb;
static int W = 1120, H = 740;
static void raster(ImDrawData* dd) {
    if (dd->Textures) for (ImTextureData* t : *dd->Textures) {
        if (t->Status == ImTextureStatus_WantCreate || t->Status == ImTextureStatus_WantUpdates) { t->SetTexID(ImTextureID(intptr_t(t))); t->SetStatus(ImTextureStatus_OK); }
        if (t->Status == ImTextureStatus_WantDestroy) { t->SetTexID(ImTextureID_Invalid); t->SetStatus(ImTextureStatus_Destroyed); }
    }
    for (ImDrawList* dl : dd->CmdLists) for (auto& c : dl->CmdBuffer) {
        auto* t = reinterpret_cast<ImTextureData*>(intptr_t(c.GetTexID()));
        for (unsigned e = 0; e < c.ElemCount; e += 3) {
            const ImDrawVert* v[3];
            for (int k = 0; k < 3; ++k) v[k] = &dl->VtxBuffer[int(c.VtxOffset + dl->IdxBuffer[int(c.IdxOffset + e + unsigned(k))])];
            float ar = (v[1]->pos.x - v[0]->pos.x) * (v[2]->pos.y - v[0]->pos.y) - (v[2]->pos.x - v[0]->pos.x) * (v[1]->pos.y - v[0]->pos.y);
            if (std::fabs(ar) < 1e-6f) continue;
            int x0 = std::max({0, int(c.ClipRect.x), int(std::floor(std::min({v[0]->pos.x, v[1]->pos.x, v[2]->pos.x})))}), x1 = std::min({W, int(c.ClipRect.z), int(std::ceil(std::max({v[0]->pos.x, v[1]->pos.x, v[2]->pos.x}))) + 1});
            int y0 = std::max({0, int(c.ClipRect.y), int(std::floor(std::min({v[0]->pos.y, v[1]->pos.y, v[2]->pos.y})))}), y1 = std::min({H, int(c.ClipRect.w), int(std::ceil(std::max({v[0]->pos.y, v[1]->pos.y, v[2]->pos.y}))) + 1});
            for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
                float px = x + .5f, py = y + .5f, w[3];
                bool in = true;
                for (int k = 0; k < 3 && in; ++k) {
                    ImVec2 a = v[(k + 1) % 3]->pos, b = v[(k + 2) % 3]->pos;
                    float q = ((b.x - a.x) * (py - a.y) - (b.y - a.y) * (px - a.x)) / ar;
                    // top-left style rule: shared edges belong to one triangle
                    float dx = (b.x - a.x) * (ar > 0 ? 1 : -1), dy = (b.y - a.y) * (ar > 0 ? 1 : -1);
                    in = q > 0 || (q == 0 && (dy < 0 || (dy == 0 && dx > 0)));
                    w[k] = q;
                }
                if (!in) continue;
                float u = 0, vv = 0, col[4] = {0, 0, 0, 0};
                for (int k = 0; k < 3; ++k) {
                    u += w[k] * v[k]->uv.x; vv += w[k] * v[k]->uv.y;
                    for (int j = 0; j < 4; ++j) col[j] += w[k] * float((v[k]->col >> (8 * j)) & 255) / 255.0f;
                }
                float tx = u * t->Width - .5f, ty = vv * t->Height - .5f, s4[4] = {0, 0, 0, 0};
                int ix = int(std::floor(tx)), iy = int(std::floor(ty));
                for (int j = 0; j < 2; ++j) for (int i = 0; i < 2; ++i) {
                    int sx = std::max(0, std::min(t->Width - 1, ix + i)), sy = std::max(0, std::min(t->Height - 1, iy + j));
                    float f = (i ? tx - ix : 1 - tx + ix) * (j ? ty - iy : 1 - ty + iy);
                    const unsigned char* p = t->Pixels + (sy * t->Width + sx) * t->BytesPerPixel;
                    if (t->BytesPerPixel == 1) { s4[0] += f; s4[1] += f; s4[2] += f; s4[3] += f * p[0] / 255.0f; }
                    else for (int q = 0; q < 4; ++q) s4[q] += f * p[q] / 255.0f;
                }
                float A = s4[3] * col[3], *d = &fb[size_t(y * W + x) * 3];
                for (int j = 0; j < 3; ++j) d[j] = d[j] * (1 - A) + s4[j] * col[j] * A;
            }
        }
    }
}

int main(int argc, char** argv) {
    std::string out = argc > 1 ? argv[1] : ".";
    float sc = argc > 2 ? float(atof(argv[2])) : 1;
    auto profiles = loadProfiles("profiles");
    ImGui::CreateContext();
    ImGui::GetIO().BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
    AppUi ui;
    ui.init(sc);
    ui.addLog({"02:10:04 SenseForge started, 24 game profiles loaded", "02:10:06 DualSense connected via USB (HD haptics + speaker available)", "02:10:31 Game detected: Forza Horizon 5"});
    UserSettings us;
    UiActions act;
    act.setSettings = [](const UserSettings&, bool) {};
    auto shot = [&](const char* name, const UiStatus& st, AppUi::Page p, bool compact = false, float scroll = 0) {
        W = int((compact ? 340 : 1120) * sc); H = int((compact ? 350 : 740) * sc);
        ui.setPage(p);
        for (int i = 0; i < 90; ++i) {
            ImGuiIO& io = ImGui::GetIO();
            io.DisplaySize = ImVec2(float(W), float(H));
            io.DeltaTime = 1 / 30.f;
            io.AddMousePosEvent(W * .7f, H * .6f);
            if (scroll > 0 && i > 5 && i < 40) io.AddMouseWheelEvent(0, -scroll);
            ImGui::NewFrame();
            if (compact) ui.drawCompact(st, us, act); else ui.draw(st, us, profiles, act);
            ImGui::Render();
        }
        fb.assign(size_t(W * H) * 3, 0);
        raster(ImGui::GetDrawData());
        std::vector<unsigned char> px(fb.size());
        for (size_t i = 0; i < fb.size(); ++i) px[i] = (unsigned char)(std::min(1.0f, fb[i]) * 255 + .5f);
        stbi_write_png((out + "/" + name + ".png").c_str(), W, H, 3, px.data(), W * 3);
    };
    UiStatus none;
    UiStatus on;
    on.connected = on.usb = on.hdHaptics = true;
    on.firmware = "2.36 (Jun 10 2025)";
    on.input.valid = true; on.input.battery = 85; on.input.buttons = 8;
    UiStatus drive = on;
    drive.gameActive = drive.telemetryLive = true;
    drive.gameId = "forza_horizon_4"; drive.gameName = "Forza Horizon 4"; drive.gameExe = "forzahorizon4.exe";
    drive.mode = IntegrationMode::Replace;
    drive.left = TriggerEffect::Slope(1, 6, 1, 6); drive.right = TriggerEffect::Slope(1, 8, 2, 5);
    drive.input.r2 = 190; drive.levelL = .55f; drive.levelR = .82f; drive.input.lx = 210; drive.input.buttons = 8 | 0x20;
    drive.ownLight = true; drive.r = 255; drive.g = 153;
    UiStatus demo = on;
    demo.test = "combat"; demo.testProgress = .45f; demo.right = TriggerEffect::Weapon(4, 6, 6); demo.left = TriggerEffect::Feedback(2, 2);
    demo.levelL = demo.levelR = .6f;
    UiStatus stop = on; stop.paused = true;
    shot("home_empty", none, AppUi::Home);
    none.connectNote = "Your controller is plugged in, but DS4Windows is hiding it. If you use HidHide, add SenseForge to its list of allowed apps.";
    shot("home_blocked", none, AppUi::Home);
    shot("home_ready", on, AppUi::Home);
    shot("home_drive", drive, AppUi::Home);
    shot("games", drive, AppUi::Games);
    shot("feel", on, AppUi::Feel);
    shot("feel2", on, AppUi::Feel, false, 5);
    shot("sound", on, AppUi::Sound);
    shot("light", on, AppUi::Light);
    shot("demos", demo, AppUi::Demos);
    UiStatus upd = on; upd.update.state = UiUpdate::Available; upd.update.version = "1.4.1";
    shot("settings", upd, AppUi::Settings);
    shot("home_stop", stop, AppUi::Home);
    shot("quick", drive, AppUi::Home, true);
}
