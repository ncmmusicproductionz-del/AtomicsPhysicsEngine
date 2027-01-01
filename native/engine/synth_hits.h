// Stone that breaks, blasts and dull blows. None of them has a note: a lump of stone or earth is stopped by its own grain within
// thousandths of a second, so what is heard is noise, coloured by how large the pieces are
#pragma once
#include "synth.h"

namespace synth {

// noise through a weak resonance: f its middle in Hz, damp 1 for next to no ring, less for more
struct Colour {
  float low = 0, band = 0;

  float operator()(float x, float f, float damp) {
    const float k = 2 * std::sin(PI_ * std::min(f, 7000.f) * DT);
    low += k * band;
    band += k * (x - low - 2 * damp * band);
    return band;
  }

  static constexpr float PI_ = 3.14159265f;
};

// ---- stone: a crack that opens in jerks, the body of the lump, then the pieces that knock against each other as they fall
struct Stone {
  struct Knock {
    float wait = 0, amp = 0, f = 0, len = 1, pan = 0.5f;
    Colour colour;
  } knock[40];

  int next = 0;
  float body = 0;
  Colour deep;

  void piece(float wait, float amp, float f, float len, float pan) {
    knock[next] = { wait, amp, f, len, pan, {} };
    next = (next + 1) % 40;
  }

  // e: how hard, 0 to 1. bright: 1 for stone, more for ice
  void burst(float e, float bright, Random& rnd) {
    body = std::max(body, e);
    for (int i = 0; i < 5; i++)
      piece(i * rnd.between(0.002f, 0.009f), e * rnd.between(0.6f, 1.2f), bright * rnd.between(420, 1700),
            rnd.between(0.004f, 0.010f), rnd.between(0.40f, 0.60f));
    const int n = 5 + int(17 * e);
    for (int i = 0; i < n; i++) {
      const float t = rnd(), big = rnd() * rnd();
      piece(0.05f + (0.20f + 0.65f * e) * t * t, e * (0.10f + 0.45f * big) * (1.1f - t), bright * (1900 - 1500 * std::sqrt(big)),
            0.004f + 0.012f * big, rnd.between(0.25f, 0.75f));
    }
  }

  void add(Ear& ear, const Noise& n) {
    if (body > 1e-4f) {
      ear.add(deep(n.l, 150, 0.8f) * body * 2.6f, 0.5f);
      body *= 1 - DT * 24;
    }
    for (Knock& k : knock) {
      if (k.amp < 1e-4f) continue;
      if (k.wait > 0) {
        k.wait -= DT;
        continue;
      }
      ear.add(k.colour(n.r, k.f, 0.45f) * k.amp * 1.5f, k.pan);
      k.amp *= 1 - DT / k.len;
    }
  }
};

// ---- a blast: the shock, a push of air that sinks below hearing, and a long roll that grows duller as the fire cools
struct Blast {
  float power = 0, t = 0, phase = 0, wait = 0, open = 1;
  Low a, b, c, d, slow;

  // distance in metres: the sound arrives after distance / 343 s and loses its high notes in the air
  void go(float e, float distance = 0) {
    if (e < power * std::exp(-t * 1.5f)) return;  // a louder one is still at work
    const float d = std::max(0.f, distance);
    power = e;
    t = phase = 0;
    wait = d / 343.0f;
    open = std::clamp(std::exp(-d / 600.0f), 0.12f, 1.f);
  }

  void add(Ear& ear, const Noise& n) {
    if (power <= 0) return;
    if (wait > 0) {
      wait -= DT;
      return;
    }
    t += DT;
    const float shock = std::exp(-t * 55),
                roll = std::min(1.f, t * 90) * (0.75f * std::exp(-t * 3.2f) + 0.30f * std::exp(-t * 0.95f)),
                k = cut((70 + 2600 * std::exp(-t * 7) + 260 * std::exp(-t * 1.2f)) * (0.2f + 0.8f * open)),
                rumble = 1 + 9 * slow(n.l, cut(7));
    phase += (26 + 46 * std::exp(-t * 9)) * DT;
    const float push = std::sin(TAU * phase) * std::exp(-t * 4.5f) * std::min(1.f, t * 300) * 0.85f,
                loud = power * roll * std::fabs(rumble) * 3.4f * (0.35f + 0.65f * open);
    ear.l += power * (push + n.l * shock * 0.9f * open) + b(a(n.l, k), k) * loud;
    ear.r += power * (push + n.r * shock * 0.9f * open) + d(c(n.r, k), k) * loud;
    if (t > 7) power = 0;
  }
};

// ---- something heavy set down on earth: soft, low and over at once
struct Thud {
  float amp = 0, t = 0, phase = 0;
  Colour colour;

  void go(float e) {
    amp = e;
    t = phase = 0;
  }

  void add(Ear& ear, const Noise& n) {
    if (amp < 1e-4f) return;
    t += DT;
    phase += (48 + 60 * std::exp(-t * 40)) * DT;
    const float rise = std::min(1.f, t * 350);
    ear.add((std::sin(TAU * phase) * 0.55f + colour(n.l, 210, 0.7f) * 1.5f) * amp * rise, 0.5f);
    amp *= 1 - DT * 19;
  }
};

// ---- a hammer on iron that lies on iron: the click of the blow, then the block rings in tones that are no chord, the high
// ones gone first. A second blow takes over from the first
struct Anvil {
  float amp = 0, t = 0, ring[5] = {}, phase[5] = {}, pitch = 1;
  Colour click;

  void go(float e, Random& rnd) {
    amp = e;
    t = 0;
    pitch = rnd.between(0.985f, 1.015f);
    for (float& r : ring) r = rnd.between(0.7f, 1.0f);
  }

  void add(Ear& ear, const Noise& n) {
    if (amp < 1e-4f) return;
    static constexpr float F[5] = { 587, 1571, 2893, 4307, 6011 }, LOUD[5] = { 0.20f, 0.34f, 0.26f, 0.15f, 0.08f },
                           FADE[5] = { 3.5f, 5.5f, 9, 16, 28 };
    t += DT;
    float sum = click(n.l, 3800, 0.6f) * std::exp(-t * 420) * 1.3f;
    for (int i = 0; i < 5; i++) {
      phase[i] += F[i] * pitch * DT;
      phase[i] -= std::floor(phase[i]);
      // two tones a little apart beat against each other: iron is never quite round
      sum += std::sin(6.2831853f * phase[i]) * (0.8f + 0.2f * std::sin(6.2831853f * (2.3f + i) * t)) * LOUD[i] * ring[i] *
             std::exp(-t * FADE[i]);
    }
    ear.add(sum * amp * std::min(1.f, t * 4000), 0.5f);
    if (t > 1.6f) amp = 0;
  }
};

// ---- a string in the wind: one note with its octave and fifth above it, swelling slowly as the gusts come and go
struct Harp {
  float amp = 0, to = 0, hz = 440, phase[3] = {}, t = 0;
  int held = 0;  // blocks for which the last asking still counts

  void want(float loud, float note) {
    if (loud > 0) to = loud, hz = note, held = 12;
    else if (held > 0) held--;
    else to = 0;
  }

  void add(Ear& ear) {
    if (amp < 1e-4f && to <= 0) return;
    amp += (to - amp) * DT * 2;
    t += DT;
    static constexpr float TIMES[3] = { 1, 2.003f, 2.998f }, LOUD[3] = { 0.11f, 0.05f, 0.025f };
    float sum = 0;
    for (int i = 0; i < 3; i++) {
      phase[i] += hz * TIMES[i] * DT;
      phase[i] -= std::floor(phase[i]);
      sum += std::sin(6.2831853f * phase[i]) * LOUD[i] * (0.75f + 0.25f * std::sin(6.2831853f * (0.31f + 0.23f * i) * t));
    }
    ear.add(sum * amp, 0.5f);
  }
};

// ---- hot iron in water: a rush of fine noise that spits and dies away
struct Quench {
  float amp = 0, t = 0, spit = 0;
  Colour high, low;

  void go(float e) {
    amp = e;
    t = 0;
  }

  void add(Ear& ear, const Noise& n) {
    if (amp < 1e-4f) return;
    t += DT;
    if (std::fabs(n.r) > 0.996f) spit = 1;
    spit *= 1 - DT * 160;
    const float rise = std::min(1.f, t * 60), dies = std::exp(-t * 1.7f);
    ear.add((high(n.l, 6200 - 1500 * t, 0.7f) * 0.55f + low(n.r, 2100, 0.5f) * spit * 0.9f) * amp * rise * dies, 0.5f);
    if (t > 3) amp = 0;
  }
};

}  // namespace synth
