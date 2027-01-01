// The planet: starting it, one frame of it, films of it, and its tests. All the files of the game are put together here, in one
// compilation; struct Game is in game.h, its large functions in the .inc files named after what they do.
//
// It is a renderer and a simulation in Vulkan (engine.h, vk.h, shaders/): the land, the plants, every grain, wave and sound are
// worked out, almost nothing is loaded. The start menu draws with OpenGL, so the planet gets a child window that covers the
// program's window while it is played. Leaving to the menu hides it and stops its clock; coming back goes on where it was.

#ifdef _WIN32
#include <windows.h>
#include <windowsx.h>
#include <mmsystem.h>
#include <psapi.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <shlobj.h>
#endif
#include <condition_variable>
#include <mutex>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <span>
#include <map>
#include <set>
#include <memory>
#include <semaphore>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#ifdef _WIN32
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#include "../platform/platform.h"
#ifndef _WIN32
#include "../platform/platform_sdl.h"
#endif
#include "../src/data_dir.h"
#include <vulkan/vulkan.h>
#include "../platform/platform_vulkan.h"
#include "app.h"
#include "dx12.h"
#include "gl.h"
#include "../src/graphics_api.h"
#include "../src/shader_pack.h"
#ifdef _WIN32
#include "pack/pack.h"
#else
// Shader packs use Windows shader compilation; keep the engine's pack type complete for code paths that are never used.
namespace pack {
struct Running {
  int state = 2;
  std::string why = "Shader packs are available on Windows only.";
  struct { std::vector<std::string> profiles; } pack;
  void begin(VkCommandBuffer) {}
  template <class G>
  void run(VkCommandBuffer, const G&, double, double, int) {}
};
}  // namespace pack
#endif
#include <functional>
#include <deque>
#ifdef _WIN32
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "vulkan-1.lib")
#pragma comment(lib, "delayimp.lib")
#endif

// The headless sandbox module (native/sandbox) and the live sink header. The sandbox headers are included here, in
// the global namespace, so their types match the separately compiled sandbox .cpp files.
#include "../sandbox/adapter.h"
#include "../sandbox/edit_store.h"
#include "../sandbox/enso.h"
#include "../sandbox/ephemeris.h"
#include "../sandbox/geology.h"
#include "../sandbox/interaction.h"
#include "../sandbox/interior.h"
#include "../sandbox/landslides.h"
#include "../sandbox/liquefaction.h"
#include "../sandbox/tectonics.h"
#include "../sandbox/volcanoes.h"
#include "../sandbox/vortex_rings.h"
#include "../sandbox/swimming.h"
#include "../sandbox/inventory.h"
#include "../sandbox/material_physics.h"
#include "../sandbox/power_grid.h"
#include "../sandbox/prospect.h"
#include "../sandbox/raycast.h"
#include "../sandbox/recipes.h"
#include "../sandbox/sandbox_file.h"
#include "../sandbox/seasons.h"
#include "../sandbox/sinkhole.h"
#include "../sandbox/tunnel.h"
#include "../sandbox/universe.h"
#include "../sandbox/tunnel_mesh.h"
#include "../sandbox/cave_gen.h"
#include "../sandbox/surface_lod.h"
#include "../sandbox/atmosphere.h"
#include "../sandbox/vehicle.h"
#include "../sandbox/trees.h"
#include "../sandbox/crafting.h"
#include "../sandbox/solar_system.h"
#include "../sandbox/star_system.h"
#include "../sandbox/proc_audio.hpp"
#include "sandbox_sink.h"

namespace beachgame {
#include "engine_globals.h"
#include "cave.h"
#include "engine.h"
#include "sound.h"
#define UI_NO_GL
#include "../src/ui.h"

#include "settings.h"
#include "settings_rows.h"
#include "scan.h"
#include "dive.h"

#include "window.h"
#include "../src/tickets.h"
#include "png.h"
#include "picture.h"
#include "recorder.h"
#include "quat.h"
#include "survival.h"
#include "universe.h"
#include "survival_lore.inc"
#include "game.h"

// the large functions of struct Game
#include "menu.inc"
#include "weather.inc"
#include "clouds.inc"
#include "shows.inc"
#include "powers.inc"
#include "dive.inc"
#include "hands.inc"
#include "editor.inc"
#include "panels.inc"
#include "moving.inc"
#include "space.inc"
#include "stars.inc"
#include "survival.inc"
#include "survival_build.inc"
#include "survival_home.inc"
#include "survival_curios.inc"
#include "survival_play.inc"
#include "survival_hands.inc"
#include "survival_cave.inc"
#include "survival_forge.inc"
#include "survival_power.inc"
#include "survival_tectonics.inc"
#include "survival_beasts.inc"
#include "survival_craft.inc"
#include "fields.inc"
#include "wreck.inc"
#include "felling.inc"
#include "homestead.inc"
#include "charts.inc"
#include "road.inc"
#include "sandbox.inc"
#include "tunnel.inc"
#include "frame.inc"

// the one being played, and the one there is: it stays while the start menu is shown
static Game *game = nullptr, *made = nullptr;
static bool started = false;

#ifdef _WIN32
static void mouseTo(HWND h) {
  RAWINPUTDEVICE rd{ 1, 2, 0, h };
  RegisterRawInputDevices(&rd, 1, sizeof rd);
}

static void fit() {
  RECT r;
  GetClientRect(parent, &r);
  if (r.right > 0 && r.bottom > 0) MoveWindow(hwnd, 0, 0, r.right, r.bottom, FALSE);
}
#else
static void mouseTo(platform::NativeWindow) {}
static void fit() {}  // the SDL window and the Metal overlay fill the same view on non-Windows
#endif
}  // namespace beachgame

namespace app {
using namespace beachgame;

bool loaded() { return made != nullptr; }

// Headless world-creation radius (km). The future start-menu slider sets this before the first world is made; clamping and
// rebuilding the land frequencies live in planet::setWorldRadius.
double worldRadiusKm() { return planet::worldRadius / 1000.0; }

void setWorldRadiusKm(double km) { planet::setWorldRadius(km * 1000.0); }

// Solar System scale: 1.0 is true 1:1 radii and distances.
double planetScale() { return solarPlanetScale; }
void setPlanetScale(double scale) {
  if (!std::isfinite(scale) || scale <= 0.0) scale = 1.0;
  solarPlanetScale = scale;
}

// at the start: what is in this PC, and the quality that goes with it. Settings you made yourself are never touched
static void scanPc(const platform::Path& saves) {
  using S = Settings;
  scan.look(ctx);
  const bool known = scan.load(saves / "system.txt");
  if (set_.old) {
    set_.v[S::AUTOPICK] = 0;
    set_.dirty = true;
  }
  if (!set_.on(S::AUTOPICK)) {
    if (!known) {
      scan.save();
      scan.say(scan.words() + ".  Your own settings stay.  Esc, Picture: choose the quality by itself", 14);
    }
    return;
  }
  if (known && scan.level >= 0) {
    if (set_.level() != scan.level) set_.preset(scan.level);
    scan.begin(scan.level);
    return;
  }
  const int l = scan.guess();
  set_.preset(l);
  set_.v[S::AREA] = S::D[S::AREA].normal;
  scan.say("New PC: " + scan.words() + ".  Trying the quality for a few seconds", 12);
  scan.begin(l);
}

// after a graphics API failed: the functions of Vulkan are bound for good, so the next one needs a new process. Twice at most
static void startAnew() {
#ifdef _WIN32
  const std::wstring c = platform::commandLine();
  if (c.find(L"--again2") != std::wstring::npos) return;
  const std::wstring exe = platform::executablePath().wstring();
  std::wstring line = L"\"" + exe + (c.find(L"--again") != std::wstring::npos ? L"\" --again2" : L"\" --again");
  STARTUPINFOW s{ sizeof s };
  PROCESS_INFORMATION p{};
  if (CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &s, &p)) ExitProcess(0);
#endif
}

static bool startContext(platform::NativeWindow engineWindow, const platform::Path& docsDir, bool test, std::string& err) {
  parent = engineWindow;
  docs = platform::toWide(docsDir);
  testing = test;
  wantMenu = false;
  if (!started) {
    // Vulkan, DirectX 12 or OpenGL. Tests take Vulkan unless they are told otherwise, and leave no note
    auto& api = graphics::choice;
    const platform::Path savesDir = docsDir / ".." / "saves";
    if (!test) {
      api.load(savesDir);
      if (shaderpack::choice.file.empty()) shaderpack::choice.load(savesDir);
    }
#ifdef _WIN32
    static const dx12::Name NAMES[] = {
#include "shader_names.inc"
      {}
    };
    dx12::names = NAMES;
    dx12::planetAt = offsetof(Globals, PLN);
    opengl::at = { offsetof(Globals, PLN),  offsetof(Globals, UIV),  offsetof(Globals, ST),
                   offsetof(Globals, GEAR), offsetof(Globals, OUTP), offsetof(Globals, INP) };
#endif
    const int with = api.decide(graphics::fromCommandLine());
#ifdef _WIN32
    dx12::on = with == graphics::DX12;
    opengl::on = with == graphics::OPENGL;
#endif
    if (realVulkan() && !platform::loadVulkanRuntime()) {
#ifdef _WIN32
      if (api.want == graphics::VULKAN) {
        err = "There is no Vulkan on this PC. Settings, Picture: choose DirectX 12 or OpenGL, or install a current graphics driver.";
        return false;
      }
      api.found = api.now = graphics::DX12;
      dx12::on = true;
#else
      err = "There is no Vulkan on this PC. Install a current graphics driver.";
      return false;
#endif
    }
    api.begin(api.now);
    platform::NativeInstance hi = platform::currentInstance();
#ifdef _WIN32
    static bool reg = false;
    if (!reg) {
      WNDCLASSW wc{};
      wc.lpfnWndProc = proc;
      wc.hInstance = hi;
      wc.lpszClassName = L"AVEBeach";
      wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
      RegisterClassW(&wc);
      reg = true;
    }
    RECT r;
    GetClientRect(parent, &r);
    hwnd = CreateWindowExW(0, L"AVEBeach", L"", WS_CHILD, 0, 0, std::max(1L, r.right), std::max(1L, r.bottom), parent, nullptr,
                           hi, nullptr);
    if (!hwnd) {
      err = "Could not create the shared terrain window";
      return false;
    }
#else
    hwnd = platform::sdl::nativeWindow();
    if (!hwnd.display && !hwnd.window) {
      err = "Could not create the Vulkan window surface";
      return false;
    }
#endif
    try {
      ctx.init(hi, hwnd, getenv("ATOMICS_CHECK") != nullptr, false);
    } catch (const std::exception& e) {
      err = std::string(graphics::NAME[api.now]) + " could not start: " + e.what();
      api.failed(api.now);
      if (!test && !api.want) startAnew();
#ifdef _WIN32
      DestroyWindow(hwnd);
      hwnd = nullptr;
#endif
      return false;
    }
    started = true;
#ifndef _WIN32
    platform::sdl::engineEvent = handleEngineEvent;
#endif
    filmPlace.load(platform::toWide(docsDir / ".."), platform::toWide(docsDir / ".." / "saves"));
    if (test) picture.mode = 3;
    else {
      const platform::Path saves = savesDir;
      platform::createDirectory(saves);
      picture.load(saves / "picture.txt");
      set_.v[Settings::TARGET] = (float)std::clamp(platform::refreshRate(), 60, 165);
      set_.v[Settings::AUTO] = picture.mode == 0;
      if (picture.mode) set_.v[Settings::SCALE] = Picture::SIZE[picture.mode];
      set_.load(saves / "settings.txt");
      scanPc(saves);
      if (!api.news.empty()) scan.say(api.news, 14);
    }
  }
  return true;
}

static void showGame(Game* g) {
  if (!testing && game != g) g->give();
  game = g;
  ticketChar = [](unsigned w) { if (game && game->ticket.open) game->ticketInput((wchar_t)w, false); };
  ticketKey = [](unsigned w) {
    if (!game || !game->ticket.open) return false;
    if (w == VK_ESCAPE) game->ticketInput(27, false);
    else if (w == VK_RETURN && (GetKeyState(VK_CONTROL) < 0)) game->ticketInput(13, true);
    return true;  // the ticket box owns the keyboard until it closes
  };
  editing = menuOpen = false;
  ready = true;
  fit();
  platform::showEngineView(hwnd, true);
  platform::focusWindow(hwnd);
  in = {};
  ui.mDown = ui.mPressed = ui.mReleased = false;
  if (!testing) {
    mouseTo(hwnd);
    capture(true);
    game->sound.start();
  }
  game->last = now();
}

// While the shaders are made: the window answers, and says how far it is
static bool quit = false;

void closing() { quit = true; }

void end() {
  if (started) ctx.saveMade();
  graphics::choice.good();
  fflush(nullptr);
  platform::exitProcess(0);
}

static void loading(int done, int all) {
  static uint64_t shown = 0;
#ifdef _WIN32
  MSG m;
  while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
    if (m.message == WM_QUIT) quit = true;
    TranslateMessage(&m);
    DispatchMessageW(&m);
  }
#else
  SDL_Event e;
  while (SDL_PollEvent(&e))
    if (e.type == SDL_QUIT) quit = true;
#endif
  if (quit) end();
  if (platform::monotonicMilliseconds() - shown < 250) return;
  shown = platform::monotonicMilliseconds();
  wchar_t s[120];
  swprintf(s, 120, L"Preparing the world: %d of %d", done, all);
#ifdef _WIN32
  SetWindowTextW(parent, s);
  RECT r;
  GetClientRect(hwnd, &r);
  ShowWindow(hwnd, SW_SHOWNA);
  HDC dc = GetDC(hwnd);
  HBRUSH back = CreateSolidBrush(RGB(16, 20, 24)), bar = CreateSolidBrush(RGB(150, 185, 120)),
         slot = CreateSolidBrush(RGB(42, 50, 56));
  FillRect(dc, &r, back);
  const int cx = r.right / 2, cy = r.bottom / 2, w = std::min(220, cx - 10);
  RECT a{ cx - w, cy + 24, cx + w, cy + 32 }, b = a;
  b.right = b.left + 2 * w * done / std::max(1, all);
  FillRect(dc, &a, slot);
  FillRect(dc, &b, bar);
  HFONT f = CreateFontW(-22, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
  HGDIOBJ was = SelectObject(dc, f);
  SetBkMode(dc, TRANSPARENT);
  SetTextColor(dc, RGB(225, 228, 222));
  RECT t{ 0, cy - 50, r.right, cy - 20 };
  DrawTextW(dc, s, -1, &t, DT_CENTER | DT_SINGLELINE);
  SetTextColor(dc, RGB(150, 158, 160));
  RECT t2{ 0, cy - 18, r.right, cy + 12 };
  DrawTextW(dc, L"After an update this takes a few minutes, later only seconds", -1, &t2, DT_CENTER | DT_SINGLELINE);
  SelectObject(dc, was);
  DeleteObject(f);
  DeleteObject(back);
  DeleteObject(bar);
  DeleteObject(slot);
  ReleaseDC(hwnd, dc);
#else
  platform::setWindowTitleW(parent, s);
#endif
}

bool wild() { return made && made->plays(); }

void setSeed(uint32_t seed) {
  if (made) made->toLand(seed);
  else planet::landSeed(seed);
}

uint32_t seed() { return (uint32_t)planet::worldSeed; }

int window() { return (int)set_[Settings::WINDOW]; }

bool enter(platform::NativeWindow engineWindow, const platform::Path& docsDir, bool test, bool changed, bool survival,
           std::string& err) {
  if (!startContext(engineWindow, docsDir, test, err)) return false;
  Game* g = made;
  if (g && changed && !test) {
    const Settings was = set_;
    set_.load(set_.file);
    follow(was);
  }
  if (!g) {
    try {
      g = new Game;
      g->startPlanet();
      g->beach.world = &g->W;
      const platform::Path saves = docsDir / ".." / "saves";
      platform::createDirectory(saves);
      if (!test)
        g->W.load(saves / platform::pathOf(planetStem() + L".bin") /* the version and radius go into the name: old digs do not fit changed land */);
      const std::wstring cmdLine = platform::commandLine();
      if (!test)
        g->beach.cells = dx12::on ? 768 : Settings::cellsFor(set_[Settings::AREA]); /* the other shaders are made for 768 */
      else if (wcsstr(cmdLine.c_str(), L" tour") && (!wcsstr(cmdLine.c_str(), L" draft") || wcsstr(cmdLine.c_str(), L" wide")))
        g->beach.cells = 1536; /* the widest piece of ground there is */
      fit();
      g->beach.waiting = loading;
      g->beach.allAtOnce = test && !wcsstr(cmdLine.c_str(), L" begin");
      g->beach.init(ctx); /* the tests keep 768 */
      platform::DeviceContext dc = platform::windowDC(hwnd);
      ui.scale = UI::scaleFor(ctx.box.width, ctx.box.height, set_[Settings::UISIZE]);
      g->beach.letters(ui.raster(dc));
      platform::releaseDC(hwnd, dc);
      g->beach.makePlants();
      made = g;
    } catch (const std::exception& e) {
      err = std::string("The planet could not start: ") + e.what();
      auto& api = graphics::choice;
      if (err.find("VkResult -2") != std::string::npos && !test) {  // too little memory on the card: it is not the API's fault
        set_.preset(0);
        set_.save();
      } else api.failed(api.now);
      if (!test && !api.want) startAnew();
      return false;
    }
  }
  g->mode(survival, !survival && planet::wild && !g->plays());  // Sandbox goes on in the world where you left it
  if (!test && !survival && !planet::wild) g->backToStar(g->starFile());
  showGame(g);
  return true;
}

// one frame of the timing that finds the quality level for this PC
static void fitQuality(double dt) {
  // the window is of another size now
  const uint64_t px = (uint64_t)ctx.size.width * ctx.size.height;
  if (!px) return;  // minimised
  if (!scan.on && set_.on(Settings::AUTOPICK) && scan.level >= 0 && (px > scan.area * 1.25 || px < scan.area * 0.75))
    scan.begin(scan.level);
  if (const int l = scan.tick(dt, ctx.gpuMs(), px); l >= 0) {
    set_.preset(l);
    game->give();
  }
}

static void record(bool on);  // further down, with the film

void leave() {
  if (!ready) return;
  record(false);
  filmer.close();
  capture(false);
  menuOpen = false;
  set_.save();
  game->beach.flush();
  game->W.save();
  game->saveSurvival();
  game->sandboxSave();
  if (!testing && !planet::wild) game->keepStar(game->starFile());
  game->sound.stop();
  vkDeviceWaitIdle(ctx.dev);
  platform::showEngineView(hwnd, false);
  platform::focusWindow(parent);
  mouseTo(parent);
  ready = false;
  game = nullptr;
  ticketChar = nullptr;
  ticketKey = nullptr;
}

void resize() {
  if (ready && platform::windowVisible(hwnd) && !game->cine) fit();
}

// ---- the Record button and F9. What you set yourself comes back when the film ends
static Settings kept;
static int keptMode = 0;
static double filmNext = 0;

static void record(bool on) {
  using S = Settings;
  if (on == filmer.on || on && filmer.busy) return;
  Game& G = *game;
  if (on) {
    const int z = (int)set_[S::RECSIZE];
    const uint32_t high = Recorder::HIGH[z], w = high ? high * 16 / 9 : ctx.size.width & ~1u,
                   h = high ? high : ctx.size.height & ~1u;
    if (!filmer.start(ctx, testing ? filmPlace.own : filmPlace.at, w, h, Recorder::RATE[(int)set_[S::RECRATE]])) {
      G.saidFilm = 8;
      return;
    }
    G.saidFilm = 0;
    filmPlace.open = false;
    G.sound.stop();
    G.take();
    set_.save();
    kept = set_;
    keptMode = picture.mode;
    if (set_.on(S::RECBEST)) {
      set_.beyond();
      picture.mode = Picture::N;
    }
    set_.v[S::AUTO] = set_.v[S::VSYNC] = 0;
    set_.v[S::STEPS] = std::max(set_[S::STEPS], std::ceil(120.f / filmer.rate) + 1);
    set_.dirty = false;
    G.give();
    // what builds up over several pictures is there from the first
    ctx.forced = { w, h };
    ctx.resized = true;
    filmClock = 0;
    for (int i = 0; i < 12; i++) G.frame(0);
    filmNext = now();
  } else {
    filmer.finish();
    ctx.clean = nullptr;
    G.film = nullptr;
    set_ = kept;
    picture.mode = keptMode;
    G.give();
    ctx.forced = {};
    ctx.resized = true;
    filmClock = -1;
    G.saidFilm = 8;
    if (!testing) G.sound.start();
    G.last = now();
  }
}

// one picture of the film: the world moves on by exactly 1/rate s
static void filmFrame() {
  if (platform::windowMinimized(parent)) {
    platform::sleepMilliseconds(20);
    return;
  }
  const double dt = 1.0 / filmer.rate;
  Game& G = *game;
  if (!testing) G.control((float)dt);
  // nothing was drawn: the window is changing
  vk::Buffer* to = filmer.next();
  (set_.on(Settings::RECWORDS) ? G.film : ctx.clean) = to;
  const auto was = ctx.frame;
  filmClock += dt;
  G.frame(dt);
  ctx.clean = G.film = nullptr;
  if (ctx.frame == was) return;
  // never faster than life
  if (!filmer.push(G.sound)) {
    record(false);
    return;
  }
  filmNext = std::max(filmNext + dt, now() - dt);
  while (filmNext - now() > 0.001) platform::sleepMilliseconds(1);
  static double shown = 0;
  if (now() - shown > 0.5) {
    shown = now();
    char b[160];
    snprintf(b, sizeof b, "Atomics Physics Engine - recording, %.1f s of film", filmer.seconds());
    platform::setWindowTitle(parent, b);
  }
}

// How many pictures a second are worth drawing, 0 for as many as can be. More than the screen shows only heat the card; nobody
// needs many behind the menu, and next to none while another window is in front
static float framesWanted() {
  float cap = set_[Settings::CAP] >= 10 ? set_[Settings::CAP] : 0;
  if (!set_.on(Settings::EASY) || testing || scan.on || !game->beach.builder->finished()) return cap;
  auto least = [&](float f) { cap = cap > 0 ? std::min(cap, f) : f; };
  static float screen = 0;
  static double asked = -9;
  if (now() - asked > 5) {
    asked = now();
    screen = (float)platform::refreshRate();
  }
  least(screen >= 50 ? screen : 60);
  if (platform::windowMinimized(parent)) least(5);
  else if (!platform::windowActive(parent)) least(12);
  else if (menuOpen) least(30);
  return cap;
}

bool frame() {
  if (!testing) {
    if (filmer.on && in.hit[VK_ESCAPE]) {
      in.hit[VK_ESCAPE] = false;
      record(false);
      menuPage = Settings::RECORDPAGE;
      game->setMenu(true);
    } else if (in.hit[VK_F9] || filmAsked) {
      filmAsked = false;
      in.hit[VK_F9] = false;
      if (menuOpen) game->setMenu(false);
      record(!filmer.on);
    }
  }
  if (filmer.on) {
    filmFrame();
    return !wantMenu;
  }
  if (game->saidFilm > 0 && !filmer.busy) game->saidFilm -= (float)std::min(now() - game->last, 0.1);
  static double shown = 0;
  static int n = 0;
  double t = now(), dt = t - game->last;
  game->last = t;
  if (!testing) game->control((float)std::min(dt, 0.05));
  game->frame(dt);
  n++;
  if (!testing && !menuOpen && !game->cine && game->beach.builder->finished()) fitQuality(dt);
  // it runs: all shaders are there, and the card has drawn with them for a while
  static int held = 0;
  if (game->beach.builder->finished() && ++held == 600) graphics::choice.good();
  if (const float cap = framesWanted(); cap > 0) {
    const double till = t + 1.0 / cap;
    while (true) {
      const double left = till - now();
      if (left <= 0) break;
      if (left > 0.0025) platform::sleepMilliseconds(1);
      else platform::yieldProcessor();
    }
  }
  if (t - shown > 0.5) {
    char b[160];
    game->fps = n / (t - shown);
    snprintf(b, sizeof b, "Atomics Physics Engine - %s   %.0f fps   simulation %.1f ms   drawing %.1f ms",
             graphics::NAME[graphics::choice.now], n / (t - shown), ctx.ms[1], ctx.ms[3]);
    platform::setWindowTitle(parent, b);
    shown = t;
    n = 0;
  }
  return !wantMenu;
}

#include "planet_test.inc"
#include "loop_test.inc"
#include "picture_test.inc"
#include "rocks_test.inc"
#include "fall_test.inc"
#include "land_test.inc"
#include "look_test.inc"
#include "things_test.inc"
#include "gas_test.inc"
#include "sea_test.inc"
#include "cove_test.inc"
#include "plants_test.inc"
#include "dive_test.inc"
#include "menu_test.inc"
#include "tickets_test.inc"
#include "trailer.inc"
#include "tour.inc"
#include "weather_test.inc"
#include "powers_test.inc"
#include "speed_test.inc"
#include "palms_test.inc"
#include "ground_test.inc"
#include "chop_test.inc"
#include "field_test.inc"
#include "forest_test.inc"
#include "memory_test.inc"
#include "scan_test.inc"
#include "record_test.inc"
#include "grass_test.inc"
#include "clime_test.inc"
#include "fire_test.inc"
#include "ice_test.inc"
#include "moon_test.inc"
#include "world_test.inc"
#include "space_test.inc"
#include "homestead_test.inc"
#include "felling_test.inc"
#include "survival_test.inc"
#include "begin_test.inc"
#include "props_test.inc"
#include "trees_test.inc"
#include "terrain_test.inc"

}  // namespace app
