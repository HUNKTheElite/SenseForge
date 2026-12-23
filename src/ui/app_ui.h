// SenseForge - the interface. One portable Dear ImGui view with custom-drawn
// controls; knows nothing about Windows. Call begin/end of the ImGui frame
// outside, draw() inside.
#pragma once
#include "ui_model.h"
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

struct ImTextureData;
struct ImFont;
struct ImVec2;

namespace sf {

class AppUi {
public:
    enum Page { Home, Games, Feel, Sound, Light, Demos, Settings, PageCount };

    void init(float dpiScale);          // after ImGui::CreateContext
    void setScale(float dpiScale);
    void shutdown();                    // after the renderer backend, before DestroyContext
    void draw(const UiStatus& st, UserSettings& us, const std::vector<Profile>& profiles, const UiActions& act);
    void drawCompact(const UiStatus& st, UserSettings& us, const UiActions& act);
    void addLog(const std::vector<std::string>& lines);
    void setPage(Page p) { page_ = p; }
    Page page() const { return page_; }
    void setMaximized(bool m) { maximized_ = m; }

    // True while a transition is running, so the host knows to keep drawing.
    bool animating() const { return animating_; }
    // Title-bar drag area (client pixels): true when (x,y) should move the window.
    bool isDragArea(float x, float y) const;

private:
    float s(float v) const { return v * scale_; }
    float anim(unsigned id, float target, float speed = 14.0f);
    void followLight(const UiStatus& st);
    ImTextureData* tex(const char* layer, int width);
    void text(ImFont* f, float size, unsigned col, const char* str, float wrap = 0);
    void controller(float x, float y, float w, const UiStatus& st, bool lively, float glow);
    void sidebar(const UiStatus& st, const UiActions& act);
    void titleButtons(const UiActions& act);
    void pageHome(const UiStatus&, UserSettings&, const UiActions&);
    void pageGames(const UiStatus&, UserSettings&, const std::vector<Profile>&, const UiActions&);
    void pageFeel(const UiStatus&, UserSettings&);
    void pageSound(const UiStatus&, UserSettings&);
    void pageLight(const UiStatus&, UserSettings&, const UiActions&);
    void pageDemos(const UiStatus&, const UiActions&);
    void pageSettings(const UiStatus&, UserSettings&, const UiActions&);
    void heading(const char* title, const char* sub);
    void section(const char* title);
    void triggerView(const char* name, const TriggerEffect& e, float pull, float w, float h, bool mirror);
    // controls: return true when the value changed
    bool button(const char* id, const char* icon, const char* label, int kind = 0, float w = 0);
    bool toggle(const char* id, bool* v);
    bool slider(const char* id, float* v, float lo, float hi, const char* fmt, float mul, float w, float step = 0);
    bool segmented(const char* id, int* v, const std::vector<std::string>& opts, float w);
    bool select(const char* id, int* v, const std::vector<std::string>& opts, float w);
    bool rowToggle(const char* label, const char* help, bool* v);
    bool rowSlider(const char* label, const char* help, float* v, float lo, float hi, const char* fmt, float mul = 100, float step = 0);
    void rowText(const char* label, const char* help, float controlW);
    void markChanged(bool changed);

    float scale_ = 1;
    ImFont *display_ = nullptr, *body_ = nullptr, *semi_ = nullptr;
    std::map<std::string, ImTextureData*> tex_;
    std::unordered_map<unsigned, float> anim_;
    bool animating_ = false, animatingNext_ = false;
    Page page_ = Home;
    bool maximized_ = false;
    bool changed_ = false, dirty_ = false;    // live edit / needs saving when released
    float light_[3] = {0.25f, 0.55f, 1.0f};
    double time_ = 0;
    char search_[64] = {};
    std::vector<std::string> log_;
    bool confirmReset_ = false;
    float dragX0_ = 0, dragX1_ = 0, dragH_ = 0;
};

} // namespace sf
