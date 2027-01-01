// Procedural material and wildlife audio. The audio thread calls trigger methods
// directly and then renders the block; there is no queue and no heap allocation.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace sandbox {

enum class SurfaceMaterial : uint8_t {
  Metal = 0,
  Wood = 1,
  Stone = 2,
  Glass = 3,
  Count
};

enum class BirdKind : uint8_t {
  Songbird = 0,  // clean sweeps and gentle warbles
  Warbler = 1,   // faster trills
  Harsh = 2,     // low caws and chatter with more breath
  Owl = 3,       // slow, low hoots
  Gull = 4       // loud coastal calls
};

struct BirdPhrase {
  BirdKind kind = BirdKind::Songbird;
  float basePitch = 1.0f;  // fixed 0.85..1.20 offset for each bird
  float gain = 0.10f;
  float pan = 0.5f;
};

struct BirdNote {
  float startHz = 3200.0f;
  float endHz = 5400.0f;
  float durSec = 0.12f;
  float modHz = 42.0f;
  float modDepth = 0.14f;
  float gain = 0.25f;
  float pan = 0.5f;
  float delay = 0.0f;
};

// One syllable of a physical syrinx: a pitch-gliding oscillator with fast FM/AM trill,
// a gentle second harmonic and a short breath-noise puff at the attack.
struct BirdVoice {
  bool active = false;
  float phase = 0.0f;
  float lfoPhase = 0.0f;
  float t = 0.0f;
  float duration = 0.12f;
  float fStart = 3200.0f;
  float fEnd = 5400.0f;
  float trillHz = 42.0f;
  float trillDepth = 0.14f;  // fractional pitch wobble
  float amp = 0.25f;
  float pan = 0.5f;
  float freq = 3200.0f;
  float glide = 1.0f;
  bool glideReady = false;

  void trigger(float startHz, float endHz, float durSec, float modHz, float modDepth, float gain) noexcept {
    fStart = std::clamp(startHz, 30.0f, 16000.0f);
    fEnd = std::clamp(endHz, 30.0f, 16000.0f);
    duration = std::max(0.025f, durSec);
    trillHz = modHz;
    trillDepth = modDepth;
    amp = std::clamp(gain, 0.0f, 1.0f);
    t = phase = lfoPhase = 0.0f;
    freq = fStart;
    glideReady = false;
    active = true;
  }

  float step(float sampleRate, float whiteNoise) noexcept {
    if (!active) return 0.0f;
    const float u = t / duration;
    if (u >= 1.0f) {
      active = false;
      return 0.0f;
    }
    constexpr float kTwoPi = 6.28318530717958647692f;
    if (!glideReady) {
      glide = std::pow(fEnd / fStart, 1.0f / (duration * sampleRate));
      glideReady = true;
    }
    lfoPhase += kTwoPi * trillHz / sampleRate;
    if (lfoPhase > kTwoPi) lfoPhase -= kTwoPi;
    const float lfo = std::sin(lfoPhase);
    const float instFreq = freq * (1.0f + trillDepth * lfo);
    freq *= glide;
    phase += kTwoPi * instFreq / sampleRate;
    if (phase > kTwoPi) phase -= kTwoPi;

    const float env = std::sin(3.14159265f * u);  // sine arch: no clicks at either end
    const float am = 1.0f - 0.35f * (0.5f + 0.5f * lfo);
    const float tone = std::sin(phase) + 0.18f * std::sin(2.0f * phase);
    const float breath = whiteNoise * (0.04f + 0.12f * trillDepth) * (1.0f - u);
    t += 1.0f / sampleRate;
    return (tone * am + breath) * env * amp;
  }
};

class ProcAudioSynth {
public:
  static constexpr std::size_t kModesPerImpact = 4;
  static constexpr std::size_t kMaxImpactVoices = 24;
  static constexpr std::size_t kMaxBirdVoices = 4;
  static constexpr std::size_t kMaxBirdPending = 64;

  explicit ProcAudioSynth(float sampleRate = 48000.0f) noexcept : sampleRate_(sampleRate) {}

  void setSampleRate(float sampleRate) noexcept { sampleRate_ = std::max(8000.0f, sampleRate); }
  void setMasterGain(float gain) noexcept { masterGain_ = std::clamp(gain, 0.0f, 2.0f); }

  // Audio-thread calls: a modal impact, a whole bird phrase, or one delayed syllable.
  void triggerImpact(SurfaceMaterial material, float intensity, float pitchScale = 1.0f) noexcept {
    if (intensity < 0.02f) return;
    const MaterialPreset p = presetFor(material);
    // Subtle +/- 3% pitch jitter stops repeated bounces sounding robotic.
    const float jitter = 1.0f + 0.03f * nextNoise();
    impacts_[nextVoice_].trigger(p, intensity, pitchScale, jitter, sampleRate_);
    nextVoice_ = (nextVoice_ + 1) % kMaxImpactVoices;
  }

  void triggerBirdPhrase(const BirdPhrase& phrase) noexcept { expandBirdPhrase(phrase); }
  void triggerBirdNote(const BirdNote& note) noexcept { addPendingBird(note); }

  // Writes interleaved stereo float samples. Impacts are centered; birds are panned.
  void renderInterleavedStereo(float* out, std::size_t frames) noexcept {
    const float dt = 1.0f / sampleRate_;
    for (std::size_t i = 0; i < frames; ++i) {
      float mono = 0.0f;
      for (auto& voice : impacts_)
        if (voice.active) mono += voice.step();

      const float white = nextNoise();
      for (std::size_t j = 0; j < pendingCount_;) {
        pendingBird_[j].delay -= dt;
        if (pendingBird_[j].delay <= 0.0f) {
          triggerBird(pendingBird_[j].note);
          pendingBird_[j] = pendingBird_[--pendingCount_];
        } else {
          ++j;
        }
      }
      float birdL = 0.0f, birdR = 0.0f;
      for (auto& bird : birds_) {
        if (!bird.active) continue;
        const float s = bird.step(sampleRate_, white);
        birdL += s * (1.0f - bird.pan);
        birdR += s * bird.pan;
      }

      // Soft clip so stacked collisions and calls never wrap or harshly distort.
      out[2 * i + 0] = std::tanh((mono + birdL) * masterGain_);
      out[2 * i + 1] = std::tanh((mono + birdR) * masterGain_);
    }
  }

private:
  static constexpr float kTwoPi = 6.28318530717958647692f;

  struct MaterialPreset {
    float baseFreqHz;
    std::array<float, kModesPerImpact> ratios;  // Inharmonicity defines material timbre
    std::array<float, kModesPerImpact> gains;
    float baseDecaySec;
  };

  static constexpr MaterialPreset presetFor(SurfaceMaterial mat) noexcept {
    switch (mat) {
      case SurfaceMaterial::Metal:
        return { 420.0f, { 1.00f, 2.76f, 5.40f, 8.93f }, { 0.45f, 0.30f, 0.16f, 0.09f }, 0.55f };
      case SurfaceMaterial::Wood:
        return { 190.0f, { 1.00f, 1.58f, 2.24f, 3.12f }, { 0.55f, 0.26f, 0.13f, 0.06f }, 0.11f };
      case SurfaceMaterial::Stone:
        return { 280.0f, { 1.00f, 1.89f, 3.17f, 4.81f }, { 0.42f, 0.28f, 0.18f, 0.12f }, 0.14f };
      case SurfaceMaterial::Glass:
        return { 980.0f, { 1.00f, 2.32f, 4.19f, 6.87f }, { 0.48f, 0.27f, 0.15f, 0.10f }, 0.42f };
      case SurfaceMaterial::Count:
        break;
    }
    return { 300.0f, { 1.0f, 2.0f, 3.0f, 4.0f }, { 0.5f, 0.25f, 0.15f, 0.1f }, 0.2f };
  }

  // Damped complex resonator (coupled-form oscillator): fast, stable, no trig per sample.
  struct ModalOsc {
    float re = 0.0f;
    float im = 0.0f;
    float c = 1.0f;
    float s = 0.0f;
    float decay = 0.999f;

    void trigger(float freqHz, float amp, float decaySec, float sampleRate) noexcept {
      const float nyquistLimit = 0.45f * sampleRate;
      const float f = std::clamp(freqHz, 25.0f, nyquistLimit);
      const float w = kTwoPi * f / sampleRate;
      c = std::cos(w);
      s = std::sin(w);
      decay = std::exp(-6.907755f / std::max(4.0f, decaySec * sampleRate));  // -60 dB (RT60)
      re = 0.0f;
      im = amp;
    }

    float step() noexcept {
      const float nextRe = (re * c - im * s) * decay;
      const float nextIm = (re * s + im * c) * decay;
      re = nextRe;
      im = nextIm;
      return re;
    }
  };

  struct ImpactVoice {
    bool active = false;
    std::array<ModalOsc, kModesPerImpact> modes{};
    float energy = 0.0f;

    void trigger(const MaterialPreset& p, float intensity, float pitchScale, float jitter, float sampleRate) noexcept {
      const float amp = std::clamp(intensity, 0.0f, 1.0f);
      const float scale = std::clamp(pitchScale, 0.25f, 4.0f) * jitter;
      for (std::size_t m = 0; m < kModesPerImpact; ++m) {
        // Higher overtones die out faster in real rigid bodies.
        const float modeDecay = p.baseDecaySec / (1.0f + 0.65f * static_cast<float>(m));
        modes[m].trigger(p.baseFreqHz * p.ratios[m] * scale, amp * p.gains[m], modeDecay, sampleRate);
      }
      energy = amp;
      active = true;
    }

    float step() noexcept {
      float sum = 0.0f;
      for (auto& m : modes) sum += m.step();
      energy *= 0.9995f;
      if (energy < 1e-4f) active = false;
      return sum;
    }
  };

  float bird01() noexcept { return 0.5f + 0.5f * nextNoise(); }
  float birdRange(float a, float b) noexcept { return a + (b - a) * bird01(); }

  void addPendingBird(const BirdNote& note) noexcept {
    if (pendingCount_ >= kMaxBirdPending) return;
    pendingBird_[pendingCount_++] = { note, note.delay };
  }

  void triggerBird(const BirdNote& note) noexcept {
    std::size_t at = kMaxBirdVoices;
    for (std::size_t i = 0; i < kMaxBirdVoices; ++i)
      if (!birds_[i].active) {
        at = i;
        break;
      }
    if (at == kMaxBirdVoices) {
      at = nextBird_;
      nextBird_ = (nextBird_ + 1) % kMaxBirdVoices;
    }
    birds_[at].pan = std::clamp(note.pan, 0.0f, 1.0f);
    birds_[at].trigger(note.startHz, note.endHz, note.durSec, note.modHz, note.modDepth, note.gain);
  }

  void expandBirdPhrase(const BirdPhrase& phrase) noexcept {
    const int count = 2 + static_cast<int>(bird01() * 3.999f);  // 2 to 5 syllables
    const float pitch = std::clamp(phrase.basePitch, 0.5f, 2.0f);
    const float baseGain = std::clamp(phrase.gain, 0.0f, 1.0f);
    float at = 0.0f;
    for (int i = 0; i < count; ++i) {
      float start = 2400.0f, end = 3200.0f, dur = 0.10f, mod = 30.0f, depth = 0.08f, gap = 0.09f;
      switch (phrase.kind) {
        case BirdKind::Songbird:
          start = birdRange(2200.0f, 3400.0f);
          end = start * birdRange(0.82f, 1.28f);
          dur = birdRange(0.06f, 0.16f);
          mod = birdRange(18.0f, 48.0f);
          depth = birdRange(0.02f, 0.12f);
          gap = birdRange(0.05f, 0.13f);
          break;
        case BirdKind::Warbler:
          start = birdRange(3200.0f, 5200.0f);
          end = start * birdRange(0.72f, 1.30f);
          dur = birdRange(0.04f, 0.10f);
          mod = birdRange(35.0f, 62.0f);
          depth = birdRange(0.10f, 0.20f);
          gap = birdRange(0.045f, 0.10f);
          break;
        case BirdKind::Harsh:
          start = birdRange(700.0f, 1400.0f);
          end = start * birdRange(0.78f, 1.22f);
          dur = birdRange(0.08f, 0.18f);
          mod = birdRange(60.0f, 90.0f);
          depth = birdRange(0.20f, 0.38f);
          gap = birdRange(0.06f, 0.14f);
          break;
        case BirdKind::Owl:
          start = birdRange(340.0f, 430.0f);
          end = start * birdRange(0.94f, 1.02f);
          dur = birdRange(0.45f, 0.80f);
          mod = birdRange(4.0f, 8.0f);
          depth = birdRange(0.01f, 0.03f);
          gap = birdRange(0.20f, 0.45f);
          break;
        case BirdKind::Gull:
          start = birdRange(760.0f, 1250.0f);
          end = start * birdRange(0.75f, 1.25f);
          dur = birdRange(0.18f, 0.34f);
          mod = birdRange(8.0f, 16.0f);
          depth = birdRange(0.04f, 0.12f);
          gap = birdRange(0.06f, 0.12f);
          break;
      }
      BirdNote note;
      note.startHz = start * pitch;
      note.endHz = end * pitch;
      note.durSec = dur;
      note.modHz = mod;
      note.modDepth = depth;
      note.gain = baseGain * birdRange(0.85f, 1.0f);
      note.pan = std::clamp(phrase.pan, 0.0f, 1.0f);
      note.delay = at;
      addPendingBird(note);
      at += dur + gap;
    }
  }

  // Xorshift32 PRNG returning white noise in [-1, 1]. Audio-only; never touches simulation state.
  float nextNoise() noexcept {
    uint32_t x = rngState_;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rngState_ = x;
    return static_cast<float>(static_cast<int32_t>(x)) * (1.0f / 2147483648.0f);
  }

  float sampleRate_ = 48000.0f;
  float masterGain_ = 0.85f;
  uint32_t rngState_ = 0x6D2B79F5u;
  std::size_t nextVoice_ = 0;

  std::array<ImpactVoice, kMaxImpactVoices> impacts_{};

  struct PendingBird {
    BirdNote note;
    float delay;
  };
  std::array<PendingBird, kMaxBirdPending> pendingBird_{};
  std::size_t pendingCount_ = 0;
  std::array<BirdVoice, kMaxBirdVoices> birds_{};
  std::size_t nextBird_ = 0;
};

}  // namespace sandbox
