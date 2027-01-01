// What you hear. The game sets levels once a frame and drops events in; a thread of its own synthesizes the world (synth*.h),
// the material impacts and syrinx bird calls (../sandbox/proc_audio.hpp) and feeds the sound card. The GPU says how much
// water is breaking and running near you (sound.comp).
#pragma once
#include "../platform/platform.h"
#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#else
#include <SDL_audio.h>
#endif
#include <atomic>
#include <thread>
#include "synth_hits.h"
#include "synth_life.h"
#include "synth_beasts.h"
#ifdef _MSC_VER
#pragma comment(lib, "winmm.lib")
#endif

struct Sound {
  static constexpr int RATE = synth::RATE, BLOCK = 512, BLOCKS = 4;
  // levels, 0 to about 1
  std::atomic<float> crashL{ 0 }, crashR{ 0 }, fizzL{ 0 }, fizzR{ 0 }, hissL{ 0 }, hissR{ 0 }, under{ 0 }, dig{ 0 };
  std::atomic<float> wind{ 0 }, rain{ 0 }, fire{ 0 }, firePan{ 0.5f };
  // events: how strong. The sound thread takes them
  std::atomic<float> thunder{ 0 }, boom{ 0 }, rock{ 0 }, ice{ 0 }, thud{ 0 }, splash{ 0 }, step{ 0 };
  std::atomic<float> creak{ 0 }, chop{ 0 }, clang{ 0 }, hiss{ 0 };
  std::atomic<float> hoof{ 0 }, call{ 0 }, callPan{ 0.5f };  // the animals of the land
  std::atomic<float> harp{ 0 }, harpHz{ 440 };              // a wind harp near you: how loud, its note
  std::atomic<float> boomDistance{ 0 };  // metres from the blast to the ear
  std::atomic<int> callKind{ 0 };
  std::atomic<bool> stepWet{ false }, stepLeft{ false };
  std::atomic<int> stepOn{ 0 };  // synth::Steps::On

  // where you are, and how loud its living things are
  struct Place {
    std::atomic<float> trees{ 0 }, treesPan{ 0.5f }, day{ 1 }, jungle{ 0 }, blossom{ 0 }, desert{ 0 }, cold{ 0 }, shore{ 0 },
        echo{ 0 }, life{ 0 }, leaves{ 0 };
  } place;

  void start() {
#ifdef _WIN32
    WAVEFORMATEX f{};
    f.wFormatTag = WAVE_FORMAT_PCM;
    f.nChannels = 2;
    f.nSamplesPerSec = RATE;
    f.wBitsPerSample = 16;
    f.nBlockAlign = 4;
    f.nAvgBytesPerSec = RATE * 4;
    ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    // no sound card: stay silent
    if (waveOutOpen(&out, WAVE_MAPPER, &f, (DWORD_PTR)ready, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
      out = nullptr;
      return;
    }
    for (int i = 0; i < BLOCKS; i++) {
      head[i].lpData = (LPSTR)pcm[i];
      head[i].dwBufferLength = BLOCK * 4;
      waveOutPrepareHeader(out, &head[i], sizeof(WAVEHDR));
      head[i].dwFlags |= WHDR_DONE;
    }
    on = true;
    th = std::thread([this] { feed(); });
#else
    SDL_AudioSpec want{};
    want.freq = RATE;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = BLOCK;
    SDL_AudioSpec have{};
    device = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!device) return;  // no sound card: stay silent
    SDL_PauseAudioDevice(device, 0);
    on = true;
    th = std::thread([this] { feed(); });
#endif
  }

  void stop() {
#ifdef _WIN32
    if (!out) return;
    on = false;
    SetEvent(ready);
    th.join();
    waveOutReset(out);
    for (auto& h : head) waveOutUnprepareHeader(out, &h, sizeof(WAVEHDR));
    waveOutClose(out);
    out = nullptr;
#else
    if (!device) return;
    on = false;
    if (th.joinable()) th.join();
    SDL_ClearQueuedAudio(device);
    SDL_CloseAudioDevice(device);
    device = 0;
#endif
  }

  ~Sound() { stop(); }

  void fill(float* to, int n) {  // n stereo samples
    takeEvents();
    const int frames = std::min(n, 1024);
    float extra[1024 * 2] = {};
    contact.renderInterleavedStereo(extra, static_cast<std::size_t>(frames));
    const float moving = std::min(1.f, 1.2f * (hissL + hissR)), crash[2] = { crashL, crashR }, windTo = wind, rainTo = rain,
                fireTo = fire, firePlace = firePan, digTo = dig, underTo = under, foam[2] = { fizzL, fizzR };
    const synth::Place here{ place.trees,  place.treesPan, place.day,   place.jungle, place.blossom,
                             place.desert, place.cold,     place.shore, place.echo };
    const float life = place.life, rustle = place.leaves, rough = std::min(1.f, 1.6f * rainTo + 0.5f * windTo * windTo);
    const float side = here.treesPan;
    if ((nextBird -= n / float(RATE)) <= 0) {
      const float birdLife = (here.day < 0.25f ? 0.16f * here.trees : 0.22f + 0.78f * std::max(here.trees, 0.8f * here.shore)) *
                             (1 - 0.9f * here.desert) * (1 - 0.8f * here.cold) * (1 - rough);
      nextBird = rnd.between(0.7f, 5.5f) / std::max(0.03f, birdLife);
      if (birdLife > 0.04f && life > 0.05f) {
        sandbox::BirdPhrase p;
        p.basePitch = rnd.between(0.85f, 1.20f);
        p.pan = rnd.between(0.08f, 0.92f);
        p.gain = std::min(0.18f, (0.05f + 0.10f * birdLife) * std::min(1.f, 0.35f + life));
        if (here.day < 0.25f)
          p.kind = sandbox::BirdKind::Owl;
        else if (here.shore > 0.5f && rnd() < 0.55f - 0.3f * here.trees)
          p.kind = sandbox::BirdKind::Gull;
        else if (here.jungle > 0.5f && rnd() < here.jungle)
          p.kind = rnd() < 0.5f ? sandbox::BirdKind::Warbler : sandbox::BirdKind::Songbird;
        else
          p.kind = rnd() < 0.55f ? sandbox::BirdKind::Songbird : sandbox::BirdKind::Warbler;
        contact.triggerBirdPhrase(p);
      }
    }
    for (int i = 0; i < n; i++) {
      const synth::Noise now = noise();
      synth::Ear ear;
      const float hx = i < frames ? extra[2 * i] : 0.f, hy = i < frames ? extra[2 * i + 1] : 0.f;
      // the open sea has the breakers, a quiet shore the small waves on its stones
      surf.add(ear, now, crash[0], crash[1]);
      fizz.add(ear, now, foam[0], foam[1], rnd);
      water.add(ear, now, moving, rnd);
      gale.add(ear, now, windTo, rnd);
      shower.add(ear, now, rainTo, rnd);
      flames.add(ear, now, fireTo, firePlace, rnd);
      leaves.add(ear, now, rustle, side, here.cold, rnd);
      night.add(ear, here, now, life, rough, rnd);
      ping.add(ear);
      strings.add(ear);
      storm.add(ear, now);
      ground.add(ear, now, digTo, rnd);
      synth::Ear hard;  // the short loud sounds, which come back from the land
      stone.add(hard, now);
      blast.add(hard, now);
      blow.add(hard, now);
      anvil.add(hard, now);
      quench.add(hard, now);
      animals.add(hard, now);
      ear.l += hard.l + hx;
      ear.r += hard.r + hy;
      const float back = steps.add(ear, rnd) + trunk.add(ear, now, rnd) + 0.35f * (hard.l + hard.r) + 0.35f * (hx + hy);
      echo.add(ear, back, here.echo);
      ears.change(ear, underTo);
      to[2 * i] = ear.l;
      to[2 * i + 1] = ear.r;
    }
  }

private:
  void feed() {
    platform::setCurrentThreadPriority(platform::ThreadPriority::TimeCritical);
    platform::enableAudioDenormalFlush();  // numbers next to nothing are nothing: the tail of the echo took five times the work
    float b[BLOCK * 2];
#ifdef _WIN32
    while (on) {
      for (int i = 0; i < BLOCKS; i++)
        if (head[i].dwFlags & WHDR_DONE) {
          fill(b, BLOCK);
          for (int k = 0; k < BLOCK * 2; k++) pcm[i][k] = (int16_t)(b[k] * 32000);
          waveOutWrite(out, &head[i], sizeof(WAVEHDR));
        }
      WaitForSingleObject(ready, 50);
    }
#else
    int16_t q[BLOCK * 2];
    while (on) {
      if (SDL_GetQueuedAudioSize(device) > (uint32_t)(BLOCK * 4 * (BLOCKS - 1))) {
        platform::sleepMilliseconds(2);
        continue;
      }
      fill(b, BLOCK);
      for (int k = 0; k < BLOCK * 2; k++) q[k] = (int16_t)(std::clamp(b[k], -1.f, 1.f) * 32000);
      SDL_QueueAudio(device, q, sizeof q);
    }
#endif
  }

  void takeEvents() {
    using namespace sandbox;
    auto hit = [&](SurfaceMaterial m, float e, float pitch) {
      if (e > 0) contact.triggerImpact(m, std::clamp(e, 0.f, 1.f), pitch);
    };
    if (float e = rock.exchange(0); e > 0) {
      // big pieces are deep and slow, small ones follow
      const float pitch = rnd.between(0.78f, 1.22f);
      hit(SurfaceMaterial::Stone, 0.9f * e, pitch);
      hit(SurfaceMaterial::Stone, 0.45f * e, pitch * 1.65f);
      stone.burst(0.55f * e, rnd.between(0.75f, 1.15f), rnd);
    }
    if (float e = ice.exchange(0); e > 0) {
      hit(SurfaceMaterial::Glass, 0.85f * e, rnd.between(0.85f, 1.25f));
      if (e > 0.6f) hit(SurfaceMaterial::Glass, 0.5f * e, rnd.between(1.4f, 2.0f));
      stone.burst(0.45f * e, 1.9f, rnd);
      ping.crack(e);
    }
    if (float e = boom.exchange(0); e > 0) {
      blast.go(e, boomDistance.exchange(0));
      ground.debris(0.35f * e);
    }
    if (float e = thud.exchange(0); e > 0) blow.go(e);
    if (float e = splash.exchange(0); e > 0) water.hit(std::min(e, 1.f), rnd.between(0.35f, 0.65f));
    if (float e = step.exchange(0); e > 0) {
      // wet ground slaps and throws drops; the other surfaces follow the material under the foot
      if (stepWet) {
        ground.step(e, true);
        water.hit(0.10f * e, 0.5f);
        water.drip(4);
      } else {
        steps.step(e, (synth::Steps::On)stepOn.load(), stepLeft);
      }
    }
    if (float e = hoof.exchange(0); e > 0) animals.hoof(e);
    if (float e = call.exchange(0); e > 0) animals.call(e, callKind, callPan);
    if (float e = chop.exchange(0); e > 0) {
      hit(SurfaceMaterial::Wood, 0.9f * e, rnd.between(0.85f, 1.25f));
      blow.go(0.25f * e);
    }
    if (float e = creak.exchange(0); e > 0) trunk.start(e);
    if (float e = clang.exchange(0); e > 0) anvil.go(e, rnd);
    strings.want(harp.exchange(0), harpHz);  // (asked anew by the game each time, so it dies away when left)
    if (float e = hiss.exchange(0); e > 0) quench.go(e);
    if (float e = thunder.exchange(0); e > 0) storm.strike(e, rnd);
  }

  synth::Noise noise() {
    synth::Noise n;
    n.l = rnd.noise();
    n.r = rnd.noise();
    n.highL = n.l - high[0](n.l, synth::cut(2600));
    n.highR = n.r - high[1](n.r, synth::cut(2600));
    const float m = mid[0](n.l, synth::cut(2200));
    n.band = m - mid[1](m, synth::cut(350));
    return n;
  }

  synth::Random rnd;
  synth::Low high[2], mid[2];
  synth::Stone stone;
  synth::Blast blast;
  synth::Thud blow;
  synth::Anvil anvil;
  synth::Harp strings;
  synth::Quench quench;
  synth::Animals animals;
  synth::Water water;
  synth::Surf surf;
  synth::Wind gale;
  synth::Rain shower;
  synth::IcePing ping;
  synth::Fire flames;
  synth::Thunder storm;
  synth::Ground ground;
  synth::Under ears;
  synth::Night night;
  synth::Leaves leaves;
  synth::Fizz fizz;
  synth::Steps steps;
  synth::Creak trunk;
  synth::Echo echo;
  sandbox::ProcAudioSynth contact{ float(RATE) };
  float nextBird = 1.5f;
#ifdef _WIN32
  HWAVEOUT out = nullptr;
  HANDLE ready = nullptr;
  WAVEHDR head[BLOCKS] = {};
  int16_t pcm[BLOCKS][BLOCK * 2] = {};
#else
  SDL_AudioDeviceID device = 0;
#endif
  std::thread th;
  std::atomic<bool> on{ false };
};
