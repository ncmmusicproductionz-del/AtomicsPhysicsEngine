// What stands on the settings pages: the same in the Esc menu (menu.inc) and in the start menu (src/start_menu.h), which draw
// with different kinds of UI.
#pragma once
#include "../src/graphics_api.h"
#include "../src/shader_pack.h"

// the sign of a page in the rail
template <class U>
constexpr typename U::Icon pageSign(int page) {
  using S = Settings;
  switch (page) {
    case S::PACKPAGE: return U::SPARK;
    case S::DETAIL: return U::LAYERS;
    case S::DISTANCE: return U::PEAKS;
    case S::PHYSICS: return U::ATOM;
    case S::LOOK: return U::DROP;
    case S::WEATHERPAGE: return U::CLOUD;
    case S::CONTROLS: return U::SPEAKER;
    case S::SHOWCASE: return U::BLAST;
    case S::POWERPAGE: return U::BOLT;
    case S::RECORDPAGE: return U::FILM;
    case S::WORLDPAGE: return U::PLANET;
    case S::CHEATS: return U::BOLT;
    default: return U::MONITOR;
  }
}

template <class U>
void graphicsRow(U& ui) {
  auto& api = graphics::choice;
  static const std::vector<std::string> names(graphics::NAME, graphics::NAME + graphics::APIS);
  const int y = ui.cy;
  if (ui.choice("Graphics", api.want, names)) api.save();
  std::string s = "Try another one if the game crashes. Vulkan is the fastest, and the only one with DLSS and shader packs.";
  if (api.want == graphics::AUTO)
    s = std::string("Now ") + graphics::NAME[api.now ? api.now : api.found] +
        ". It takes what suits your card, and changes by itself after a crash.";
  if (ui.over(ui.cx - 10.f, (float)y, ui.cw + 20.f, float(ui.cy - y))) ui.tip = s;
  if (api.now && api.now != (api.want ? api.want : api.found))
    ui.label("Close the game and start it again to change over.", U::ACCENT);
}

// everything of one page that is a number. cells: how wide the simulated ground is now, 0 before it is there. dlss: what to say
// when DLSS is chosen. True when something changed
template <class U>
bool settingsRows(U& ui, Settings& s, int page, int cells, const char* dlss) {
  using S = Settings;
  bool changed = false;
  ui.labelW = 236;
  ui.rowH = 40;
  // the first row that a group begins with, and its name
  auto heading = [](int i) -> const char* {
    switch (i) {
      case S::SCALE: return "Size and sharpness";
      case S::AUTO: return "Frame rate";
      case S::SHADOWS: return "Light and shade";
      case S::MIST: return "Air and clouds";
      case S::GROUND: return "Ground and water";
      case S::GRAVITY: return "Forces";
      case S::SOAK: return "Sand and things";
      case S::BLAST: return "Your strength";
      case S::VOLUME: return "Sound";
      case S::MOUSE: return "Mouse and camera";
      case S::UISIZE: return "On the screen";
      default: return nullptr;
    }
  };
  // what is said about the row that began at y
  auto explain = [&](int y, const char* text) {
    if (ui.over(ui.cx0() - 10.f, (float)y, ui.cw + 20.f, float(ui.cy - y))) ui.tip = text;
  };
  if (page == S::PICTURE || page == S::DETAIL || page == S::DISTANCE) {
    ui.cx = ui.cx0();
    const int y = ui.cy, l = s.level(), k = ui.segments(S::LEVEL, S::LEVELS, l);
    if (k >= 0) {
      s.preset(k);
      s.v[S::AUTOPICK] = 0;
      changed = true;
    }
    explain(y, l < 0 ? "The quality of everything together. Now it is your own mixture; click a level to go back to one."
                     : "The quality of everything together. Lower is faster.");
  }
  if (page == S::PICTURE) {
    int k = std::clamp((int)s[S::WINDOW], 0, 2);
    static const std::vector<std::string> names(S::WINDOWS, S::WINDOWS + 3);
    const int y = ui.cy;
    if (ui.choice("Window", k, names)) {
      s.v[S::WINDOW] = (float)k;
      changed = true;
    }
    explain(y, S::ABOUT[S::WINDOW]);
    graphicsRow(ui);
  }
  if (page == S::WEATHERPAGE) {
    int k = std::clamp((int)s[S::WEATHER], 0, 4);
    static const std::vector<std::string> names(S::SKIES, S::SKIES + 5);
    const int y = ui.cy;
    if (ui.choice("Weather", k, names)) {
      s.v[S::WEATHER] = (float)k;
      changed = true;
    }
    explain(y, S::ABOUT[S::WEATHER]);
  }
  if (page == S::LOOK) {
    int k = std::clamp((int)s[S::SYNCMODE], 0, 1);
    static const std::vector<std::string> names(S::SYNC_MODES, S::SYNC_MODES + 2);
    const int y = ui.cy;
    if (ui.choice("System sync", k, names)) {
      s.v[S::SYNCMODE] = (float)k;
      changed = true;
    }
    explain(y, S::ABOUT[S::SYNCMODE]);
  }
  for (int i = 0; i < S::COUNT; i++) {
    const S::Def& d = S::D[i];
    if (d.page != page || d.kind == S::CHOICE) continue;
    if (const char* h = heading(i)) ui.heading(h);
    if (i == S::SCALE) {
      int m = std::clamp((int)s[S::UPSCALER], 0, 3), q = S::MODES;
      static const std::vector<std::string> names(S::UPNAME, S::UPNAME + 4);
      const int y = ui.cy;
      if (ui.choice("Upscaler", m, names)) {
        s.v[S::UPSCALER] = (float)m;
        changed = true;
      }
      explain(y, m == 3 ? dlss : S::ABOUT[S::UPSCALER]);
      for (int k = 0; k < S::MODES; k++)
        if (!s.on(S::AUTO) && std::fabs(s[S::SCALE] - S::MODESCALE[k]) < 0.004f) q = k;
      static const std::vector<std::string> modes = [] {
        std::vector<std::string> v(S::MODE, S::MODE + S::MODES);
        v.push_back("Your own");
        return v;
      }();
      const int was = q, z = ui.cy;
      if (ui.choice("Upscaling", q, modes)) {
        if (q == S::MODES) q = was ? 0 : S::MODES - 1;
        s.v[S::SCALE] = S::MODESCALE[q];
        s.v[S::AUTO] = 0;
        changed = true;
      }
      explain(
          z,
          "How large the picture is drawn before it is stretched to the window. Quality and Balanced are good and much faster.");
    }
    float& v = s.v[i];
    const int y = ui.cy, wide = ui.cw;
    // room for the arrow that puts it back
    const bool own = !d.graded && std::fabs(v - d.normal) > 0.0005f;
    ui.cw -= 30;
    if (d.kind == S::CHECK) {
      bool b = v > 0.5f;
      if (ui.checkbox(d.name, b)) changed = true;
      v = b;
    } else {
      const bool percent = d.kind == S::PERCENT;
      const float by = percent ? 100.f : 1.f;
      float p = v * by;
      ui.keyFor = &v;
      bool moved = false;
      if (ui.sliderF(d.name, p, d.lo * by, d.hi * by, percent ? "%.0f %%" : d.kind == S::WHOLE ? "%.0f" : "%.2f")) {
        v = d.kind == S::SLIDER ? p : std::round(p) / by;
        changed = true;
        moved = true;
        if (i == S::SCALE) s.v[S::AUTO] = 0;
      }
      ui.keyFor = nullptr;
      if (i == S::WORLD_RADIUS && moved) {
        const float gravity = (float)worldparams::gravityMps2ForRadiusKm(v);
        s.v[S::GRAVITY] = std::clamp(gravity, S::D[S::GRAVITY].lo, S::D[S::GRAVITY].hi);
      }
    }
    ui.cw = wide;
    explain(y, S::ABOUT[i]);
    if (own) {
      const float x = float(ui.cx0() + wide - 24);
      const bool here = ui.over(x - 3, y + 5.f, 30, 30);
      ui.sign(U::RESET, x, y + 8.f, here ? U::ACCENT : U::SOFT);
      if (here) {
        ui.tip = "Put this one back to normal.";
        if (ui.mPressed) {
          v = d.normal;
          changed = true;
        }
      }
    }
    if (i == S::AREA) {
      const int n = S::cellsFor(v);
      if (graphics::choice.now == graphics::DX12) ui.label("With DirectX 12 it stays at 38.4 m.");
      else if (n != cells && cells)
        ui.labelf("%.1f m from the next start, about %.0f MB on the card.", n * 0.05f,
                  n * (double)n * 16 * 15 / 1e6 + 25.0 * n * n * 4 / 1e6);
    }
    if (i == S::GRAVITY) {
      static constexpr const char* WHERE[] = { "Earth", "Moon", "Mars", "Jupiter", "None" };
      static constexpr float G[] = { 9.81f, 1.62f, 3.71f, 24.8f, 0 };
      int now = -1;
      for (int k = 0; k < 5; k++)
        if (std::fabs(v - G[k]) < 0.02f) now = k;
      if (const int k = ui.segments(WHERE, 5, now); k >= 0) {
        v = G[k];
        changed = true;
      }
    }
  }
  if (page == S::CHEATS) {
    ui.cy += 8;
    ui.words("For the Survival game. While it is on:");
    ui.words("Every tool is yours, and making and building cost nothing.");
    ui.words("Nothing hurts you, and you do not get hungry, thirsty or cold.");
    ui.words("Press Space twice to fly outdoors, and F to land.");
    ui.words("Your own things are kept, and come back when you turn it off. What you build stays.");
  }
  if (page <= S::CONTROLS || page == S::RECORDPAGE || page == S::CHEATS) {
    ui.cy += 14;
    ui.cx = ui.cx0();
    if (ui.button("Reset this page", false, 0, 0, U::RESET)) {
      s.normal((S::Page)page);
      changed = true;
    }
    if (page == S::DISTANCE && ui.button("As far as it goes", false)) {
      for (int i = 0; i < S::COUNT; i++)
        if (S::D[i].page == S::DISTANCE) s.v[i] = S::D[i].level[5];
      changed = true;
    }
    if (page == S::PICTURE) {
      // asks once more
      static uint64_t asked = 0;
      const bool sure = platform::monotonicMilliseconds() - asked < 4000;
      if (ui.button(sure ? "Really reset everything?" : "Reset all settings", sure)) {
        if (sure) {
          for (int k = 0; k < S::PAGES; k++) s.normal((S::Page)k);
          changed = true;
          asked = 0;
        } else asked = platform::monotonicMilliseconds();
      }
    }
    ui.newline();
  }
  ui.cx = ui.cx0();
  ui.labelW = 130;
  ui.rowH = 28;
  return changed;
}
