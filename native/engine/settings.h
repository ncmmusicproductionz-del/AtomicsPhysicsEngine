// Everything the Esc menu can change. Each setting is one number with a range and, if it costs frames, a value for each of the
// six quality levels. Kept in saves\settings.txt as "key value" lines. menu.inc hands them to the shaders in Globals::opt.
#pragma once
#include "../platform/platform.h"
#include "../sandbox/planet_parameters.h"

struct Settings {
  enum Id {
    AUTOPICK,
    SCALE,
    UPSCALER,
    SHARP,
    AUTO,
    TARGET,
    CAP,
    EASY,
    VSYNC,
    FOV,
    SHADOWS,
    AO,
    AOQ,
    REFLECT,
    REFLECTQ,
    RAYS,
    RAYSQ,
    MIST,
    CLOUDS,
    CLOUDQ,
    GROUND,
    WATERQ,
    VIEW,
    MESH,
    AREA,
    TREES,
    GRASS,
    BUSHES,
    GRAVITY,
    WAVES,
    SPEED,
    SOAK,
    SLOPE,
    DUST,
    BOUNCE,
    STEPS,
    BLAST,
    THROW,
    BRIGHT,
    CONTRAST,
    COLOUR,
    WARM,
    VIGNETTE,
    FOCUS,
    CLOUDCOVER,
    VOLUME,
    MOUSE,
    INVERT,
    SHAKE,
    SHOWFPS,
    MARKS,
    UISIZE,
    WEATHER,
    WIND,
    RAINQ,
    FLASHES,
    RECRATE,
    RECSIZE,
    RECBEST,
    RECWORDS,
    CREATIVE,
    WINDOW,
    SYNCDATE,
    SYNCMODE,
    WORLD_RADIUS,
    CLOSE_DETAIL,
    RESTLESS,
    COUNT
  };

  enum Page {
    PICTURE,
    PACKPAGE,
    DETAIL,
    DISTANCE,
    PHYSICS,
    LOOK,
    WEATHERPAGE,
    CONTROLS,
    SHOWCASE,
    POWERPAGE,
    RECORDPAGE,
    WORLDPAGE,
    CHEATS,
    PAGES
  };

  enum Kind { SLIDER, WHOLE, CHECK, PERCENT, CHOICE };

  static constexpr int LEVELS = 6;
  static constexpr const char* LEVEL[LEVELS] = { "Potato", "Low", "Medium", "High", "Ultra", "Max" };
  static constexpr const char* PAGE[PAGES] = { "Picture", "Shader packs",    "Detail",   "Distance", "Physics", "Look",
                                               "Weather", "Sound and mouse", "Showcase", "Powers",   "Record",  "World", "Cheats" };

  struct Def {
    const char *key, *name;
    Page page;
    Kind kind;
    float lo, hi, normal;
    bool graded;
    float level[LEVELS];
  };

  static constexpr Def D[COUNT] = {
    // scan.h
    { "auto_pick", "Automatic quality", PICTURE, CHECK, 0, 1, 1, false, {} },
    { "scale", "3D render scale", PICTURE, PERCENT, 0.25f, 2, 0.77f, true, { 0.40f, 0.50f, 0.67f, 0.77f, 1, 1.5f } },
    { "upscaler", "Upscaler", PICTURE, CHOICE, 0, 3, 0, true, { 0, 0, 0, 0, 0, 0 } },
    { "sharpness", "Sharpness", PICTURE, SLIDER, 0, 2, 1, false, {} },
    { "auto_scale", "Hold the target by itself", PICTURE, CHECK, 0, 1, 0, true, { 0, 0, 0, 0, 0, 0 } },
    { "target", "Target (fps)", PICTURE, WHOLE, 30, 500, 100, false, {} },
    { "cap", "Frame cap (0 = off)", PICTURE, WHOLE, 0, 500, 0, false, {} },
    // framesWanted in app.cpp
    { "easy", "Go easy on the PC", PICTURE, CHECK, 0, 1, 1, false, {} },
    { "vsync", "Vertical sync", PICTURE, CHECK, 0, 1, 0, false, {} },
    { "fov", "Field of view", PICTURE, WHOLE, 40, 110, 60, false, {} },

    { "shadows", "Shadow steps", DETAIL, WHOLE, 0, 24, 12, true, { 0, 6, 9, 12, 16, 24 } },
    { "ao", "Contact shade", DETAIL, SLIDER, 0, 2, 1, true, { 0, 0.8f, 1, 1, 1, 1 } },
    { "ao_samples", "Contact shade samples", DETAIL, WHOLE, 2, 32, 8, true, { 2, 4, 6, 8, 14, 28 } },
    { "reflections", "Mirror images", DETAIL, SLIDER, 0, 2, 1, true, { 0, 0, 1, 1, 1, 1 } },
    { "reflection_steps", "Mirror steps", DETAIL, WHOLE, 8, 80, 30, true, { 8, 12, 20, 30, 44, 72 } },
    { "rays", "Sun rays", DETAIL, SLIDER, 0, 2, 1, true, { 0, 0, 1, 1, 1, 1 } },
    { "ray_samples", "Sun ray samples", DETAIL, WHOLE, 6, 64, 20, true, { 6, 8, 14, 20, 32, 56 } },
    { "mist", "Mist", DETAIL, SLIDER, 0, 4, 1, false, {} },
    { "clouds", "Volumetric clouds", DETAIL, CHECK, 0, 1, 1, true, { 0, 1, 1, 1, 1, 1 } },
    { "cloud_steps", "Cloud steps", DETAIL, WHOLE, 16, 160, 56, true, { 16, 28, 40, 56, 84, 140 } },
    { "ground", "Ground detail", DETAIL, SLIDER, 0.2f, 2, 1, true, { 0.25f, 0.5f, 0.8f, 1, 1.3f, 1.8f } },
    { "water_half", "Cheap far water", DETAIL, CHECK, 0, 1, 1, true, { 1, 1, 1, 1, 0, 0 } },

    { "view", "Full detail out to (x)", DISTANCE, SLIDER, 0.3f, 4, 1, true, { 0.35f, 0.6f, 0.8f, 1, 1.6f, 2.5f } },
    { "mesh", "Land mesh", DISTANCE, WHOLE, 120, 640, 240, true, { 120, 160, 200, 240, 360, 480 } },
    // on the planet, from the next start: cellsFor
    { "ground_area", "Simulated ground (m across)", DISTANCE, WHOLE, 38, 77, 38, false, { 38, 38, 38, 38, 38, 38 } },
    { "trees", "Trees out to (m)", DISTANCE, WHOLE, 80, 1150, 550, true, { 160, 280, 420, 550, 800, 1150 } },
    { "grass", "Grass out to (m)", DISTANCE, WHOLE, 4, 90, 19, true, { 5, 10, 15, 19, 34, 60 } },
    { "bushes", "Plants out to (m)", DISTANCE, WHOLE, 8, 160, 48, true, { 12, 24, 36, 48, 80, 130 } },

    { "gravity", "Gravity (m/s2)", PHYSICS, SLIDER, 0, 25, 9.81f, false, {} },
    { "waves", "Wave height", PHYSICS, SLIDER, 0, 3, 1, false, {} },
    { "speed", "Speed of time", PHYSICS, SLIDER, 0, 1, 1, false, {} },
    { "soak", "Sand soaks up water", PHYSICS, CHECK, 0, 1, 1, false, {} },
    { "slope", "How steep sand stands", PHYSICS, SLIDER, 0.2f, 3, 1, false, {} },
    { "dust", "Dust", PHYSICS, SLIDER, 0, 4, 1, true, { 0.3f, 0.6f, 1, 1, 1, 1 } },
    { "bounce", "Bounce", PHYSICS, SLIDER, 0, 3, 1, false, {} },
    { "steps", "Most steps in a frame", PHYSICS, WHOLE, 1, 8, 4, true, { 2, 3, 4, 4, 4, 6 } },
    { "blast", "Blast strength", PHYSICS, SLIDER, 0.2f, 3, 1, false, {} },
    { "throw", "Throwing strength", PHYSICS, SLIDER, 0.2f, 4, 1, false, {} },

    { "brightness", "Brightness", LOOK, SLIDER, 0.3f, 2.5f, 1, false, {} },
    { "contrast", "Contrast", LOOK, SLIDER, 0.5f, 1.6f, 1, false, {} },
    { "colour", "Colour", LOOK, SLIDER, 0, 2, 1, false, {} },
    { "warmth", "Warmth", LOOK, SLIDER, -1, 1, 0, false, {} },
    { "vignette", "Dark corners", LOOK, SLIDER, 0, 1, 0, false, {} },
    { "focus", "Depth of field (0 = off)", LOOK, SLIDER, 0, 3, 1, false, {} },
    { "cloud_cover", "More or fewer clouds", WEATHERPAGE, SLIDER, -1, 1, 0, false, {} },

    { "volume", "Volume", CONTROLS, PERCENT, 0, 1.5f, 1, false, {} },
    { "mouse", "Mouse speed", CONTROLS, SLIDER, 0.2f, 4, 1, false, {} },
    { "invert", "Turn up and down around", CONTROLS, CHECK, 0, 1, 0, false, {} },
    { "shake", "Camera shake", CONTROLS, SLIDER, 0, 2, 1, false, {} },
    { "show_fps", "Show the frame rate", CONTROLS, CHECK, 0, 1, 0, false, {} },
    { "marks", "Show where you dig and aim", CONTROLS, CHECK, 0, 1, 1, false, {} },
    // UI::scaleFor
    { "ui_size", "Interface size", CONTROLS, PERCENT, 0.8f, 1.4f, 1, false, {} },

    { "weather", "Weather", WEATHERPAGE, CHOICE, 0, 4, 0, false, {} },
    { "wind", "Wind strength (x)", WEATHERPAGE, SLIDER, 0, 3, 1, false, {} },
    { "rain_drops", "Raindrops drawn", WEATHERPAGE, WHOLE, 0, 40000, 14000, true, { 2000, 5000, 9000, 14000, 22000, 36000 } },
    { "flashes", "Lightning flashes", WEATHERPAGE, CHECK, 0, 1, 1, false, {} },

    { "record_rate", "Frames a second", RECORDPAGE, CHOICE, 0, 3, 2, false, {} },
    { "record_size", "Size of the film", RECORDPAGE, CHOICE, 0, 3, 1, false, {} },
    { "record_best", "Extra detail in films", RECORDPAGE, CHECK, 0, 1, 1, false, {} },
    { "record_words", "Film the words too", RECORDPAGE, CHECK, 0, 1, 0, false, {} },

    { "creative", "Creative mode", CHEATS, CHECK, 0, 1, 0, false, {} },
    // src/main.cpp, dressWindow
    { "window", "Window", PICTURE, CHOICE, 0, 2, 0, false, {} },

    { "sync_date", "Sync with system date", LOOK, CHECK, 0, 1, 0, false, {} },
    { "sync_date_mode", "System sync mode", LOOK, CHOICE, 0, 1, 0, false, {} },
    // the sandbox world, from the next start (planet.h worldRadius). Earth's mean radius is the default.
    { "planet_km", "Planet radius (km)", WORLDPAGE, SLIDER, 120, 10000, 6371, false, {} },
    { "close_detail", "Close-up surface detail", LOOK, SLIDER, 0, 2, 1, false, {} },
    { "restless_planet", "Survival on the restless planet", WORLDPAGE, CHECK, 0, 1, 0, false, {} },
  };
  enum { WINDOWED, BORDERLESS, FULLSCREEN };
  static constexpr const char* WINDOWS[3] = { "Windowed", "Borderless window", "Full screen" };
  static constexpr const char* SKIES[5] = { "Changes by itself", "Clear", "Cloudy", "Rain", "Storm" };
  static constexpr const char* SYNC_MODES[2] = { "Date and clock (UTC)", "Date only (keep time of day)" };

  // what the settings pages say about each
  static constexpr const char* ABOUT[COUNT] = {
#include "settings_about.inc"
  };

  // the simulated ground on the planet, square, in cells of 5 cm: whole steps of 128 cells (6.4 m), 768 (38.4 m) to 1536 (76.8 m)
  static int cellsFor(float metres) {
    const int k = (int)(metres / 6.4f + 0.5f);
    return (k < 6 ? 6 : k > 12 ? 12 : k) * 128;
  }

  static constexpr const char* UPNAME[4] = { "Temporal (like FSR 2)", "Single frame (like FSR 1)", "Plain stretch",
                                             "NVIDIA DLSS" };
  static constexpr int MODES = 7;
  static constexpr const char* MODE[MODES] = { "Super (150 %)",           "Native (100 %)",  "Ultra quality (77 %)",
                                               "Quality (67 %)",          "Balanced (59 %)", "Performance (50 %)",
                                               "Ultra performance (33 %)" };
  static constexpr float MODESCALE[MODES] = { 1.5f, 1, 0.77f, 0.67f, 0.59f, 0.5f, 0.33f };

  // old: the file was written before auto_pick was there
  float v[COUNT];
  platform::Path file;
  bool dirty = false, old = false;

  Settings() {
    for (int i = 0; i < COUNT; i++) v[i] = D[i].normal;
  }

  float operator[](int i) const { return v[i]; }

  bool on(int i) const { return v[i] > 0.5f; }

  void preset(int l) {
    for (int i = 0; i < COUNT; i++)
      if (D[i].graded) v[i] = D[i].level[l];
    dirty = true;
  }

  // for a film, where a picture may take as long as it likes: everything that is accuracy or distance goes as far as it can, past
  // Max. What is taste stays
  void beyond() {
    preset(LEVELS - 1);
    for (int i : { SCALE, SHADOWS, AOQ, REFLECTQ, RAYSQ, CLOUDQ, GROUND, VIEW, MESH, TREES, GRASS, BUSHES, RAINQ, STEPS })
      v[i] = D[i].hi;
  }

  // the survival game stays light, whatever the sandbox is set to: nothing goes past High
  static inline bool soft = true;  // only a test turns it off

  void soften() {
    if (!soft) return;
    for (int i = 0; i < COUNT; i++)
      if (D[i].graded && i != EASY && i != UPSCALER && i != AUTO && i != WATERQ) v[i] = std::min(v[i], D[i].level[3]);
    v[WATERQ] = 1;
  }

  // -1: your own mixture
  int level() const {
    for (int l = 0; l < LEVELS; l++) {
      bool same = true;
      for (int i = 0; i < COUNT && same; i++)
        if (D[i].graded) same = std::fabs(v[i] - D[i].level[l]) < 0.006f * std::max(1.f, D[i].hi - D[i].lo);
      if (same) return l;
    }
    return -1;
  }

  // some of what the levels set differs
  bool graded(const Settings& o) const {
    for (int i = 0; i < COUNT; i++)
      if (D[i].graded && v[i] != o.v[i]) return true;
    return false;
  }

  void normal(Page p) {
    for (int i = 0; i < COUNT; i++)
      if (D[i].page == p) v[i] = D[i].normal;
    dirty = true;
  }

  void load(const platform::Path& f) {
    file = f;
    FILE* h = platform::fopen(f, "r");
    if (!h) return;
    char k[64];
    float x;
    old = true;
    while (fscanf(h, "%63s %f", k, &x) == 2)
      for (int i = 0; i < COUNT; i++)
        if (!strcmp(k, D[i].key) && std::isfinite(x)) {
          if (i == AUTOPICK) old = false;
          v[i] = std::clamp(x, D[i].lo, D[i].hi);
          if (D[i].kind != SLIDER && D[i].kind != PERCENT) v[i] = std::round(v[i]);
        }
    fclose(h);
  }

  void save() {
    if (!dirty || file.empty()) return;
    dirty = false;
    if (FILE* h = platform::fopen(file, "w")) {
      for (int i = 0; i < COUNT; i++) fprintf(h, "%s %.4f\n", D[i].key, v[i]);
      fclose(h);
    }
  }
};

static Settings set_;
