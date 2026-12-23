// SenseForge - original haptic waveform designs.
// Each function returns synthesis layers (see HapticSynth::Transient) describing
// a sensation. Tuning lives here so it is shared by every game adapter.
#pragma once
#include "haptic_synth.h"
#include "game_state.h"
#include <vector>
#include <utility>

namespace sf::wave {

using Layers = std::vector<Transient>;
struct Step { float delay; Layers layers; };
using Sequence = std::vector<Step>;

Layers impact(float magnitude, float dirX, float dirY);
Layers shot(WeaponClass c);
Layers dryFire();
Sequence reload(WeaponClass c);
Layers gearShift(bool up, float load);
Layers footstep(Surface s, float intensity, int side);
Layers landing(float intensity);
Layers explosion(float intensity, float pan);
Layers damage(float amount, float pan);
Layers thunder(float intensity);
Layers waterEntry();
Layers swimStroke(int side);
Layers heartbeatLub(float strength);
Layers heartbeatDub(float strength);
Layers meleeHit(float strength);
Layers weaponSwitch();
Layers suspensionBump(float strength, float pan);

// Road texture parameters for a surface: centre frequency, base amplitude, grain density.
struct RoadTexture { float hz, amp, grain; };
RoadTexture roadTexture(Surface s);

} // namespace sf::wave
