// senseforge-sim: runs a scripted scenario through the complete engine
// (adapters' universal model -> feedback engine -> synth/triggers/lightbar)
// without hardware. Writes the haptic actuator signal + speaker channel to a
// WAV file and the trigger/lightbar timeline to CSV.
//
//   senseforge-sim <scenario> [out.wav] [out.csv] [--menu spiderman2 --opt "Vibration Setting=1"]
#include "../core/feedback_engine.h"
#include "../core/haptic_synth.h"
#include "../core/scenarios.h"
#include "../core/settings_menus.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

using namespace sf;

static void writeWav(const std::string& path, const std::vector<float>& inter, int ch, int sr) {
    std::ofstream f(path, std::ios::binary);
    auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    uint32_t bytes = uint32_t(inter.size() * 2);
    f.write("RIFF", 4); u32(36 + bytes); f.write("WAVEfmt ", 8); u32(16); u16(1); u16(uint16_t(ch));
    u32(uint32_t(sr)); u32(uint32_t(sr * ch * 2)); u16(uint16_t(ch * 2)); u16(16); f.write("data", 4); u32(bytes);
    for (float x : inter) {
        int16_t s = int16_t(std::max(-1.0f, std::min(1.0f, x)) * 32767);
        f.write(reinterpret_cast<const char*>(&s), 2);
    }
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: senseforge-sim <scenario> [out.wav] [out.csv] [--menu id --opt \"Label=value\"]...\nscenarios:");
        for (auto& n : ScenarioPlayer::names()) std::printf(" %s", n.c_str());
        std::printf("\n       senseforge-sim --send-gta <seconds>\n");
        return 1;
    }
    std::string scen = argv[1];
    std::string wav = argc > 2 && argv[2][0] != '-' ? argv[2] : scen + ".wav";
    std::string csv = argc > 3 && argv[3][0] != '-' ? argv[3] : scen + ".csv";

    const int SR = 48000;
    HapticSynth synth(SR);
    FeedbackEngine engine(synth);
    Profile prof;
    prof.id = "sim";
    prof.mode = IntegrationMode::Replace;
    prof.gains.speaker = 0.8f;
    ModuleGains user;
    for (int i = 2; i < argc; ++i) {
        if (std::string(argv[i]) == "--menu" && i + 1 < argc) {
            if (auto* m = findSettingsMenu(argv[++i])) { applyMenuDefaults(*m, user); prof.settingsMenu = m->id; }
        } else if (std::string(argv[i]) == "--opt" && i + 1 < argc) {
            std::string kv = argv[++i];
            auto eq = kv.find('=');
            if (auto* m = findSettingsMenu(prof.settingsMenu); m && eq != std::string::npos)
                for (auto& o : m->options)
                    if (o.label == kv.substr(0, eq)) applyMenuValue(o, std::stof(kv.substr(eq + 1)), user);
        }
    }
    engine.setProfile(prof, true);
    engine.setUserGains(user);

    ScenarioPlayer sp;
    if (!sp.start(scen)) { std::fprintf(stderr, "unknown scenario %s\n", scen.c_str()); return 1; }
    GameContext ctx;
    InputState in;
    const int TICK = 120;
    const int frames = SR / TICK;
    std::vector<float> L(static_cast<size_t>(frames)), R(static_cast<size_t>(frames)), S(static_cast<size_t>(frames)), out;
    std::ofstream tl(csv);
    tl << "time,context,left_trigger,right_trigger,r,g,b,player_leds,voices\n";
    double now = 0;
    float peak = 0;
    double sumSq = 0;
    size_t samples = 0;
    int ticks = 0;
    std::string lastL, lastR;
    int triggerChanges = 0;
    while (sp.step(ctx, 1.0f / TICK)) {
        in.r2 = (ctx.state.weapon.clipSize > 0 && ctx.state.weapon.ammoInClip == 0) ? uint8_t((ticks / 30) % 2 ? 255 : 0) : 0;
        EngineFrame f = engine.update(ctx, in, now, 1.0f / TICK);
        synth.render(L.data(), R.data(), frames);
        synth.renderSpeaker(S.data(), frames);
        for (int i = 0; i < frames; ++i) {
            out.push_back(L[size_t(i)]); out.push_back(R[size_t(i)]); out.push_back(S[size_t(i)]);
            peak = std::max(peak, std::max(std::fabs(L[size_t(i)]), std::fabs(R[size_t(i)])));
            sumSq += double(L[size_t(i)]) * L[size_t(i)];
            if (!std::isfinite(L[size_t(i)]) || !std::isfinite(R[size_t(i)])) { std::fprintf(stderr, "NaN in output\n"); return 2; }
        }
        samples += size_t(frames);
        if (engine.lastTriggerL != lastL || engine.lastTriggerR != lastR) {
            ++triggerChanges;
            lastL = engine.lastTriggerL; lastR = engine.lastTriggerR;
        }
        if (ticks % 12 == 0)
            tl << now << ',' << contextName(f.context) << ',' << engine.lastTriggerL << ',' << engine.lastTriggerR << ','
               << int(f.hid.r) << ',' << int(f.hid.g) << ',' << int(f.hid.b) << ',' << int(f.hid.playerLeds) << ','
               << synth.activeVoices() << '\n';
        now += 1.0 / TICK;
        ++ticks;
    }
    writeWav(wav, out, 3, SR);
    std::printf("scenario=%s duration=%.1fs events=%d trigger_changes=%d peak=%.3f rms=%.4f -> %s, %s\n", scen.c_str(), now,
                engine.eventsProcessed, triggerChanges, peak, std::sqrt(sumSq / double(std::max<size_t>(1, samples))),
                wav.c_str(), csv.c_str());
    return 0;
}
