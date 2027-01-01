// Atomics Physics Engine: the window, the start menu and the test runs. The planet itself is beach/app.cpp, which draws with
// Vulkan in a window of its own over this one; this one draws the menu with OpenGL.
#include "glload.h"
#include <intrin.h>
#include "data_dir.h"
#include "ui.h"
#include "../menu/places.h"
#include "menu_shots.h"
#include "start_menu.h"
#include "../engine/app.h"
#include "graphics_api.h"
#include "shader_pack.h"
#include <shellapi.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

#pragma comment(lib, "opengl32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "shell32.lib")

// on a laptop with two graphics cards: the strong one, please (the drivers of NVIDIA and AMD look for these names)
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

// the program is made for processors with AVX: on an older one it says so before anything else runs, instead of closing silently
#pragma warning(disable : 4073)
#pragma init_seg(lib)
static const bool newEnough = [] {
  int r[4];
  __cpuid(r, 1);
  if ((r[2] >> 27 & 3) == 3 && (_xgetbv(0) & 6) == 6) return true;  // the processor has it, and Windows keeps its registers
  MessageBoxA(nullptr, "This processor is too old for the game: it has no AVX.", "Atomics Physics Engine", MB_ICONERROR);
  ExitProcess(1);
}();

static double now() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
}

static HWND hwnd;
static HDC hdc;
static HGLRC menuContext = nullptr;
static int winW = 1600, winH = 900;
static UI ui;
static MenuShots shots;
static StartMenu startMenu;
// testRun: your mouse and keys must not disturb it. playing: the planet covers this window
static bool running = true, testRun = false, playing = false;
// what went wrong, at the foot of the menu
static std::string msg;
static double msgTill = 0;
static const wchar_t* TITLE = L"Atomics Physics Engine";

// ---- screenshots: PNG, stored without packing
static uint32_t crc32b(const uint8_t* d, size_t n, uint32_t c = 0xFFFFFFFF) {
  static uint32_t T[256];
  static bool init = false;
  if (!init) {
    for (uint32_t i = 0; i < 256; i++) {
      uint32_t k = i;
      for (int j = 0; j < 8; j++) k = k & 1 ? 0xEDB88320 ^ (k >> 1) : k >> 1;
      T[i] = k;
    }
    init = true;
  }
  for (size_t i = 0; i < n; i++) c = T[(c ^ d[i]) & 255] ^ (c >> 8);
  return c;
}

static void writePNG(const platform::Path& path, int W, int H, const std::vector<uint8_t>& rgba) {
  std::vector<uint8_t> raw;
  for (int y = H - 1; y >= 0; y--) {
    raw.push_back(0);
    for (int x = 0; x < W; x++) {
      const uint8_t* p = &rgba[((size_t)y * W + x) * 4];
      raw.insert(raw.end(), p, p + 3);
    }
  }
  std::vector<uint8_t> z = { 0x78, 0x01 };
  size_t pos = 0;
  uint32_t a = 1, b = 0;
  for (uint8_t c : raw) {
    a = (a + c) % 65521;
    b = (b + a) % 65521;
  }
  while (pos < raw.size()) {
    size_t n = std::min<size_t>(65535, raw.size() - pos);
    z.push_back(pos + n == raw.size() ? 1 : 0);
    z.push_back(n & 255);
    z.push_back(n >> 8);
    z.push_back(~n & 255);
    z.push_back((~n >> 8) & 255);
    z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n);
    pos += n;
  }
  uint32_t ad = (b << 16) | a;
  for (int i = 3; i >= 0; i--) z.push_back((ad >> (i * 8)) & 255);
  FILE* f = platform::fopen(path, "wb");
  if (!f) return;
  auto be = [&](uint32_t v) {
    uint8_t q[4] = { uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v) };
    fwrite(q, 1, 4, f);
  };
  auto chunk = [&](const char* t, const std::vector<uint8_t>& d) {
    be((uint32_t)d.size());
    std::vector<uint8_t> td(t, t + 4);
    td.insert(td.end(), d.begin(), d.end());
    fwrite(td.data(), 1, td.size(), f);
    be(crc32b(td.data(), td.size()) ^ 0xFFFFFFFF);
  };
  const uint8_t sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
  fwrite(sig, 1, 8, f);
  std::vector<uint8_t> ih = { uint8_t(W >> 24),
                              uint8_t(W >> 16),
                              uint8_t(W >> 8),
                              uint8_t(W),
                              uint8_t(H >> 24),
                              uint8_t(H >> 16),
                              uint8_t(H >> 8),
                              uint8_t(H),
                              8,
                              2,
                              0,
                              0,
                              0 };
  chunk("IHDR", ih);
  chunk("IDAT", z);
  chunk("IEND", {});
  fclose(f);
}

static std::wstring docsDir() {
  const platform::Path d = DataDir::get().root / "docs";
  platform::createDirectory(d);
  return d.wstring();
}

static void screenshotAt(const std::wstring& path) {
  std::vector<uint8_t> px((size_t)winW * winH * 4);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
  glReadPixels(0, 0, winW, winH, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
  writePNG(path, winW, winH, px);
}

static void screenshot(const std::wstring& name) {
  screenshotAt(docsDir() + L"\\" + name + L".png");
}

// ---- the window
static int dress = Settings::WINDOWED;
static void coverScreen();

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (testRun && ((m >= WM_MOUSEFIRST && m <= WM_MOUSELAST) || (m >= WM_KEYFIRST && m <= WM_KEYLAST)))
    return DefWindowProcW(h, m, w, l);
  switch (m) {
    case WM_CLOSE:
      running = false;
      app::closing();
      return 0;
    case WM_SIZE:
      winW = std::max(1, (int)LOWORD(l));
      winH = std::max(1, (int)HIWORD(l));
      app::resize();
      return 0;
    case WM_ACTIVATEAPP:
      if (!w && dress == Settings::FULLSCREEN) ShowWindow(h, SW_MINIMIZE);
      break;
    case WM_DISPLAYCHANGE:
      if (dress != Settings::WINDOWED && !IsIconic(h)) coverScreen();
      break;
    case WM_MOUSEMOVE:
      ui.px = (short)LOWORD(l);
      ui.py = (short)HIWORD(l);
      return 0;
    case WM_LBUTTONDOWN:
      SetCapture(h);
      ui.mDown = ui.mPressed = true;
      return 0;
    case WM_LBUTTONUP:
      ReleaseCapture();
      ui.mDown = false;
      ui.mReleased = true;
      return 0;
    case WM_MOUSEWHEEL: ui.wheel += (short)HIWORD(w) / WHEEL_DELTA; return 0;
    case WM_DROPFILES: {
      // shader packs: into their folder
      wchar_t p[MAX_PATH];
      for (UINT i = 0; DragQueryFileW((HDROP)w, i, p, MAX_PATH); i++) {
        const std::filesystem::path f = p;
        std::error_code e;
        if (_wcsicmp(f.extension().c_str(), L".zip") == 0) std::filesystem::copy_file(f, shaderpack::choice.folder / f.filename(), e);
        if (!e || e == std::errc::file_exists) startMenu.open(StartMenu::PACKS_PAGE);
      }
      DragFinish((HDROP)w);
      return 0;
    }
    case WM_KEYDOWN:
      if (!(l & (1 << 30))) {
        if (startMenu.ticketOpen()) {
          if (w == VK_ESCAPE) startMenu.ticketInput(27, false);
          else if (w == VK_RETURN && (GetKeyState(VK_CONTROL) < 0)) startMenu.ticketInput(13, true);
          return 0;
        }
        if (w == VK_F1) {
          startMenu.reportNow();
          return 0;
        }
        // Escape while typing the seed only leaves the field; any other key is for the menu
        if (startMenu.typing() && w == VK_ESCAPE) startMenu.typeChar(27);
        else startMenu.key = (int)w;
      }
      return 0;
    case WM_CHAR:
      // typing a world seed or an F1 issue report
      if (startMenu.typing()) {
        startMenu.typeChar((wchar_t)w);
        return 0;
      }
      break;
  }
  return DefWindowProcW(h, m, w, l);
}

typedef HGLRC(WINAPI* PFNWGLCREATECONTEXTATTRIBSARBPROC)(HDC, HGLRC, const int*);
typedef BOOL(WINAPI* PFNWGLSWAPINTERVALEXTPROC)(int);

static bool createWindow(HINSTANCE inst) {
  WNDCLASSEXW wc{ sizeof wc };
  wc.style = CS_OWNDC;
  wc.lpfnWndProc = WndProc;
  wc.hInstance = inst;
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  wc.lpszClassName = L"AVE";
  wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
  RegisterClassExW(&wc);
  RECT r{ 0, 0, winW, winH };
  AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
  hwnd = CreateWindowExW(0, L"AVE", TITLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left,
                         r.bottom - r.top, nullptr, nullptr, inst, nullptr);
  // a screen that the window does not fit on
  RECT room{};
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &room, 0);
  if (!testRun && (r.right - r.left > room.right - room.left || r.bottom - r.top > room.bottom - room.top)) ShowWindow(hwnd, SW_MAXIMIZE);
  DragAcceptFiles(hwnd, !testRun);
  hdc = GetDC(hwnd);
  PIXELFORMATDESCRIPTOR pfd{ sizeof pfd, 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER, PFD_TYPE_RGBA, 32 };
  pfd.cDepthBits = 24;
  pfd.cStencilBits = 8;
  SetPixelFormat(hdc, ChoosePixelFormat(hdc, &pfd), &pfd);
  HGLRC tmp = wglCreateContext(hdc);
  wglMakeCurrent(hdc, tmp);
  auto create = (PFNWGLCREATECONTEXTATTRIBSARBPROC)wglGetProcAddress("wglCreateContextAttribsARB");
  if (!create) return false;
  const int attr[] = { WGL_CONTEXT_MAJOR_VERSION_ARB,    4, WGL_CONTEXT_MINOR_VERSION_ARB, 5, WGL_CONTEXT_PROFILE_MASK_ARB,
                       WGL_CONTEXT_CORE_PROFILE_BIT_ARB, 0 };
  HGLRC ctx = create(hdc, nullptr, attr);
  if (!ctx) return false;
  // the menu waits for the screen: it needs no more
  wglMakeCurrent(hdc, ctx);
  menuContext = ctx;
  wglDeleteContext(tmp);
  if (auto every = (PFNWGLSWAPINTERVALEXTPROC)wglGetProcAddress("wglSwapIntervalEXT")) every(testRun ? 0 : 1);
  return glLoadAll();
}

// windowed, borderless or full screen, as the settings say. Both big ones cover the screen the window is on; full screen also
// makes itself small when another program comes to the front (WndProc)
static void coverScreen() {
  MONITORINFO m{ sizeof m };
  if (!GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &m)) return;
  const RECT& r = m.rcMonitor;
  SetWindowPos(hwnd, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
}

static void dressWindow() {
  static WINDOWPLACEMENT before{ sizeof before };  // where the window was
  const int want = playing ? app::window() : (int)set_[Settings::WINDOW];
  if (want == dress || testRun || IsIconic(hwnd)) return;
  const int was = dress;
  dress = want;
  if (want == Settings::WINDOWED) {
    SetWindowLongPtrW(hwnd, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
    SetWindowPlacement(hwnd, &before);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
  } else if (was == Settings::WINDOWED) {
    GetWindowPlacement(hwnd, &before);
    SetWindowLongPtrW(hwnd, GWL_STYLE, WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE);
    coverScreen();
  }
}

static void play(bool survival) {
  std::string e;
  SetCursor(LoadCursor(nullptr, IDC_WAIT));
  // before, because the planet looks how much memory is free
  shots.release();
  if (!survival && !app::loaded() && startMenu.radiusChosen) app::setWorldRadiusKm(startMenu.worldRadiusKm);
  if (app::enter(hwnd, docsDir(), testRun, startMenu.changed, survival, e)) {
    playing = true;
    startMenu.changed = false;
  } else {
    msg = e;
    msgTill = now() + 8;
  }
}

static void stopPlaying() {
  app::leave();
  playing = false;
  startMenu.read();  // the Esc menu may have changed them
  SetWindowTextW(hwnd, TITLE);
}

static void menu() {
  // the planet has a context of its own when it is drawn with OpenGL
  if (wglGetCurrentContext() != menuContext) wglMakeCurrent(hdc, menuContext);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glViewport(0, 0, winW, winH);
  glClearColor(0.04f, 0.05f, 0.07f, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  if (const float s = UI::scaleFor(winW, winH, set_[Settings::UISIZE]); s != ui.scale && !ui.mDown) {
    ui.scale = s;
    ui.letters(hdc);
  }
  ui.begin(winW, winH);
  shots.draw(ui, now());
  const int go =
      startMenu.draw(ui, now(), app::loaded(), now() < msgTill ? msg.c_str() : nullptr, shots.place());
  ui.end();
  SwapBuffers(hdc);
  if (go == StartMenu::QUIT) running = false;
  if (go == StartMenu::PLAY || go == StartMenu::SURVIVAL) {
    app::setSeed(startMenu.seedHash());
    play(go == StartMenu::SURVIVAL);
  }
}

static void pump() {
  MSG m;
  while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
    TranslateMessage(&m);
    DispatchMessageW(&m);
  }
}

// ---- --beach-shot <name> ...: the planet is opened from the menu, tested by engine/*_test.inc, and the report goes to
// docs/<file>.txt
static void report(const wchar_t* name, const std::string& log) {
  if (FILE* f = platform::fopen(platform::Path(docsDir()) / (std::wstring(name) + L".txt"), "wb")) {
    fwrite(log.data(), 1, log.size(), f);
    fclose(f);
  }
}

static void frames(int n) {
  for (int i = 0; i < n && running; i++) {
    pump();
    menu();
  }
}

static void clickBox(const StartMenu::Box& b) {
  ui.px = int((b.x + b.w / 2) * ui.scale);
  ui.py = int((b.y + b.h / 2) * ui.scale);
  ui.mDown = ui.mPressed = true;
  frames(1);
  ui.mDown = false;
  ui.mReleased = true;
  frames(1);
}

static void click(int button) {
  clickBox(StartMenu::Layout(ui.wide(), ui.tall()).button(button));
}

// open a game from the home screen: its card, the mode screen's launch button, and the Create World window
static void startGame(int go) {
  click(go);
  frames(1);  // let the mode screen draw, so startBox_ is the launch button
  clickBox(startMenu.startBox_);
  if (startMenu.worldCreationOpen()) {
    frames(1);  // let the Create World window draw, so createButtonBox_ is set
    clickBox(startMenu.createButtonBox_);
  }
}

// --shot check: every control on the Sandbox console and Tickets page, reported to docs\menu_nav.txt
static void menuNav() {
  std::string log;
  auto say = [&](const char* what, bool ok) {
    char b[180];
    snprintf(b, sizeof b, "%s %s\n", what, ok ? "ok" : "FAILED");
    log += b;
  };
  auto wait = [](double s) {
    for (const double till = now() + s; now() < till;) frames(1);
  };
  auto sizeOf = [](const std::wstring& p) {
    FILE* f = platform::fopen(p, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fclose(f);
    return (int)n;
  };
  startMenu.screen = StartMenu::HOME;
  startMenu.page = StartMenu::NONE;
  startMenu.seedFocus = false;
  startMenu.startNow = false;
  startMenu.key = 0;
  click(StartMenu::PLAY);
  frames(2);
  say("Sandbox console opens", startMenu.screen == StartMenu::SANDBOX);
  static constexpr int TABS[4] = { Settings::WORLDPAGE, Settings::PHYSICS, Settings::DISTANCE, Settings::WEATHERPAGE };
  bool tabs = true;
  for (int k = 0; k < 4; k++) {
    clickBox(startMenu.sandboxTabBox(ui, k));
    frames(1);
    tabs = tabs && startMenu.tab() == TABS[k];
  }
  say("All four Sandbox tabs switch", tabs);
  clickBox(startMenu.sandboxPresetBox(ui, 0));
  frames(1);
  say("Calm beach sets weather, waves, gravity and default seed",
      startMenu.options().v[Settings::WEATHER] == 0 && startMenu.options().v[Settings::WAVES] <= 0.5f &&
          std::fabs(startMenu.options().v[Settings::GRAVITY] - 9.81f) < 0.05f && startMenu.seedText.empty());
  clickBox(startMenu.sandboxPresetBox(ui, 1));
  frames(1);
  say("Low gravity sets 1.62", std::fabs(startMenu.options().v[Settings::GRAVITY] - 1.62f) < 0.01f);
  clickBox(startMenu.sandboxPresetBox(ui, 2));
  frames(1);
  say("Storm world sets storm wind and waves",
      startMenu.options().v[Settings::WEATHER] == 3 && startMenu.options().v[Settings::WIND] >= 2.f &&
          startMenu.options().v[Settings::WAVES] >= 2.f);
  clickBox(startMenu.sandboxPresetBox(ui, 0));
  wait(0.3);
  screenshot(L"native_menu_sandbox_calm");
  clickBox(startMenu.startBox_);
  frames(1);
  say("Launch opens the Create World window on Earth's radius",
      startMenu.worldCreationOpen() && std::fabs(startMenu.worldRadiusKm - 6371.0) < 0.5);
  screenshot(L"native_menu_world_create");
  clickBox(startMenu.createBackBox_);
  frames(1);
  say("Back closes the Create World window", !startMenu.worldCreationOpen());
  clickBox(startMenu.seedFieldBox(ui));
  startMenu.typeChar(L'a');
  startMenu.typeChar(L'b');
  startMenu.typeChar(13);
  frames(1);
  say("Enter leaves the seed field without launching",
      !startMenu.seedFocus && !startMenu.startNow && startMenu.screen == StartMenu::SANDBOX && startMenu.seedText == "ab");
  startMenu.seedText.clear();
  clickBox(startMenu.sandboxTicketsBox(ui));
  frames(2);
  say("Tickets button opens the Tickets page", startMenu.page == StartMenu::TICKETS_PAGE);
  wait(0.3);
  screenshot(L"native_menu_tickets");
  startMenu.reportNow();
  frames(1);
  const int id = startMenu.ticket.id;
  const std::wstring shot = startMenu.ticket.shot, txt = tickets::textPath(id);
  say("F1 captures the menu frame into a ticket PNG", startMenu.ticket.open && sizeOf(shot) > 100);
  wait(0.2);
  screenshot(L"native_menu_ticket_box");
  for (wchar_t c : std::wstring(L"Menu issue")) startMenu.typeChar(c);
  startMenu.ticketInput(13, true);
  frames(1);
  say("Ticket saves with its text", !startMenu.ticket.open && sizeOf(txt) > 20 && sizeOf(shot) > 100);
  platform::removeFile(txt);
  platform::removeFile(shot);
  startMenu.reportNow();
  frames(1);
  const std::wstring dropped = startMenu.ticket.shot;
  startMenu.ticketInput(27);
  frames(1);
  say("Esc cancels the ticket and drops its PNG", !startMenu.ticket.open && sizeOf(dropped) < 0);
  startMenu.key = VK_ESCAPE;
  frames(1);
  startMenu.key = VK_ESCAPE;
  frames(1);
  clickBox(startMenu.footerTicketsBox(ui));
  frames(2);
  say("Home footer opens the Tickets page", startMenu.page == StartMenu::TICKETS_PAGE && startMenu.screen == StartMenu::HOME);
  startMenu.key = VK_ESCAPE;
  frames(1);
  report(L"menu_nav", log);
}

// --shot: the start menu and its pages, docs\native_menu*.png
static void shootMenu() {
  auto wait = [](double seconds) {
    for (const double till = now() + seconds; now() < till;) frames(1);
  };
  auto at = [](float x, float y) {
    ui.px = int(x * ui.scale);
    ui.py = int(y * ui.scale);
  };
  wait(0.7);
  screenshot(L"native_menu_falling");
  wait(2);
  screenshot(L"native_menu");
  const StartMenu::Layout l(ui.wide(), ui.tall());
  at(l.left + 150.f, l.title + 40.f);
  wait(0.6);
  screenshot(L"native_menu_title");
  at(l.button(StartMenu::SURVIVAL).x + 60.f, l.cards + 60.f);
  wait(0.4);
  screenshot(L"native_menu_card");
  // the two mode screens
  click(StartMenu::SURVIVAL);
  wait(0.4);
  screenshot(L"native_menu_survival");
  startMenu.key = VK_ESCAPE;
  frames(1);
  click(StartMenu::PLAY);
  wait(0.4);
  screenshot(L"native_menu_sandbox");
  startMenu.key = VK_ESCAPE;
  frames(1);
  const struct {
    int page;
    const wchar_t* name;
  } P[] = { { StartMenu::NEWS_PAGE, L"native_menu_news" }, { StartMenu::PACKS_PAGE, L"native_menu_packs" }, { StartMenu::SETTINGS_PAGE, L"native_menu_settings" } };
  for (auto& p : P) {
    click(p.page);
    const UI::Page o = l.open();
    at(o.left() + 120.f, o.y + 300.f);
    wait(0.4);
    screenshot(p.name);
    if (p.page == StartMenu::SETTINGS_PAGE)
      for (int k = 2; k < 8; k++) {  // the other pages of the rail
        at(o.x + 60.f, o.y + 24.f + 44 * k + 20);
        ui.mDown = ui.mPressed = true;
        frames(1);
        ui.mDown = false;
        ui.mReleased = true;
        frames(1);
        at(o.left() + 120.f, o.y + 190.f);
        wait(0.4);
        screenshot(std::wstring(p.name) + std::to_wstring(k));
      }
    startMenu.key = VK_ESCAPE;
    frames(1);
  }
  // small and narrow windows
  RECT full;
  GetWindowRect(hwnd, &full);
  const std::pair<int, int> SIZES[] = { { 1024, 640 }, { 900, 900 } };
  for (auto [w, h] : SIZES) {
    SetWindowPos(hwnd, nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    wait(2.5);  // the sand of the name has settled
    screenshot(L"native_menu_home" + std::to_wstring(w));
    click(StartMenu::PLAY);
    wait(0.4);
    screenshot(L"native_menu_sandbox" + std::to_wstring(w));
    startMenu.key = VK_ESCAPE;
    frames(1);
  }
  SetWindowPos(hwnd, nullptr, 0, 0, full.right - full.left, full.bottom - full.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  wait(MenuShots::STANDS);
  screenshot(L"native_menu_next");
  menuNav();
}

static void runTests(const wchar_t* line) {
  using namespace app;

  // the first word found in the command line decides
  struct Test {
    const wchar_t *word, *file;
    std::string (*run)(const wchar_t* rest);
  };

  static const Test TESTS[] = {
    { L" trailer", L"trailer",
      [](const wchar_t* r) {
        const std::wstring only = std::wstring(r) + L" ";
        return filmTrailer(pump, only.find_first_of(L"0123456789") == std::wstring::npos ? L"" : only.c_str());
      } },
    { L" tour", L"tour", [](const wchar_t*) { return filmTour(pump); } },
    { L" loop", L"loop", [](const wchar_t*) { return testLoop(pump, 12); } },
    { L" picture", L"picture", [](const wchar_t*) { return testPicture(pump); } },
    { L" screens", L"screens", [](const wchar_t*) { return testWeather(pump, L" art"); } },
    { L" weather", L"weather", [](const wchar_t* r) { return testWeather(pump, r); } },
    { L" powers", L"powers", [](const wchar_t* r) { return testPowers(pump, r); } },
    { L" rocks", L"rocks", [](const wchar_t*) { return testRocks(pump); } },
    { L" falls", L"falls", [](const wchar_t*) { return testFalls(pump); } },
    { L" look", L"look", [](const wchar_t*) { return testLook(pump); } },
    { L" peaks", L"peaks", [](const wchar_t*) { return testPeaks(pump); } },
    { L" force", L"force", [](const wchar_t*) { return testForce(pump); } },
    { L" terrain", L"terrain", [](const wchar_t*) { return testTerrain(pump); } },
    { L" speed", L"speed", [](const wchar_t*) { return testSpeed(pump); } },
    { L" menu", L"menu", [](const wchar_t*) { return testMenu(pump); } },
    { L" tickets", L"tickets", [](const wchar_t*) { return testTickets(); } },
    { L" scenery", L"scenery", [](const wchar_t*) { return testScenery(pump); } },
    { L" planet", L"planet", [](const wchar_t* r) { return testPlanet(pump, !wcsstr(r, L" tools")); } }
  };
  for (const Test& t : TESTS)
    if (const wchar_t* at = wcsstr(line, t.word)) {
      frames(3);
      screenshot(L"screen_main");
      startGame(StartMenu::PLAY);
      std::string log = playing ? wcsstr(line, L" modes") ? "" : t.run(at + wcslen(t.word)) : "The planet FAILED: " + msg;
      if (playing) stopPlaying();
      frames(3);
      screenshot(L"screen_back");
      if (wcsstr(t.word, L" menu")) {
        const double from = now();
        startGame(StartMenu::PLAY);
        char b[120];
        snprintf(b, sizeof b, "Back into the same planet after %.2f s %s\n", now() - from,
                 playing && now() - from < 5 ? "ok" : "FAILED");
        log += b;
        if (!playing) log += "  the game says: " + (msg.empty() ? "nothing" : msg) + "\n";
        if (playing) stopPlaying();
        // the other game, and back
        for (int go : { StartMenu::SURVIVAL, StartMenu::PLAY }) {
          const double t0 = now();
          startGame(go);
          snprintf(b, sizeof b, "%s after %.2f s %s\n", go == StartMenu::SURVIVAL ? "Into Survival" : "Back to the Sandbox", now() - t0,
                   playing && app::wild() == (go == StartMenu::SURVIVAL) ? "ok" : "FAILED");
          log += b;
          if (playing) stopPlaying();
        }
      }
      report(t.file, log);
      return;
    }
  report(L"error", "No such test FAILED\n");
}

// something is broken at the start: say so; a test run writes it down instead of waiting for a click
static void complain(const char* text) {
  if (testRun) report(L"error", std::string(text) + " FAILED\n");
  else MessageBoxA(nullptr, text, "Atomics Physics Engine", MB_ICONERROR);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmd, int) {
  testRun = cmd && wcsstr(cmd, L"-shot");
  // the dots of the screen as they are, not a stretched picture
  if (!testRun) SetProcessDPIAware();
  if (!createWindow(inst)) {
    complain("OpenGL 4.5 is not available. Please install the graphics driver from NVIDIA, AMD or Intel. Over Remote Desktop the game does not run.");
    return 1;
  }
  if (!ui.init(hdc)) {
    complain("The menu could not be drawn.");
    return 1;
  }
  startMenu.capture = screenshotAt;
  shots.start(testRun ? 0 : (int)(platform::monotonicMilliseconds() / 1000));
  startMenu.screenHz = GetDeviceCaps(hdc, VREFRESH);
  if (!testRun) {
    const std::wstring saves = docsDir() + L"\\..\\saves";
    platform::createDirectory(saves);
    startMenu.settingsFile = saves + L"\\settings.txt";
    startMenu.read();
    graphics::choice.load(saves);
    shaderpack::choice.load(saves);
  }
  try {
    if (const wchar_t* t = cmd ? wcsstr(cmd, L"--beach-shot") : nullptr) {
      runTests(t + 12);
      app::end();
    }
    if (testRun) {
      shootMenu();
      return 0;
    }
    while (running) {
      pump();
      if (!running) break;
      dressWindow();
      if (!playing) menu();
      else if (!app::frame()) stopPlaying();
    }
    if (playing) stopPlaying();
    app::end();
  } catch (const std::exception& e) {
    std::string s = std::string("The game had to stop: ") + e.what();
    auto& api = graphics::choice;
    const int was = api.now;
    api.failed(was);  // the note first: the box may stay open for long
    if (!testRun && !api.want && was && api.found != was) s += std::string(". The next start will use ") + graphics::NAME[api.found];
    complain(s.c_str());
    ExitProcess(1);
  }  // the graphics card gave up, mostly
  return 0;
}
