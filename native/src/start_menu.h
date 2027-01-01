// The start menu: over pictures of the world the name of the game, the two games as cards, and a row of buttons. The settings,
// the shader packs and what is new open as a page in their place. Choosing a game opens its own screen, where it is set up and
// started. Included by main.cpp.
#pragma once
#include "graphics_api.h"
#include "title_sand.h"
#include "ui.h"
#include "whats_new.h"
#include "../engine/settings.h"
#include "../engine/settings_rows.h"
#include "../engine/shaders/planet_scale.glsl"
#include "../src/tickets.h"
#include <functional>

struct StartMenu {
  enum Choice { NONE = -1, PLAY, SURVIVAL, SETTINGS_PAGE, PACKS_PAGE, NEWS_PAGE, QUIT, CHOICES, TICKETS_PAGE = CHOICES };
  enum Screen { HOME, SANDBOX, SURVIVAL_MODE };

  // SETTINGS_PAGE, PACKS_PAGE, NEWS_PAGE, or NONE: the two games
  int page = NONE;
  Screen screen = HOME, returnScreen = HOME;
  std::string seedText;  // optional Survival world seed; empty is the original world
  bool seedFocus = false, startNow = false;
  // a key pressed since the last picture
  int key = 0;
  // the game must read the settings again
  bool changed = false;
  // empty in a test run: then nothing is read or written
  std::wstring settingsFile;
  int screenHz = 60;
  // world-creation radius in kilometres, applied before the first sandbox world is made
  double worldRadiusKm = worldparams::EarthRadiusKm;
  bool radiusChosen = false;
  bool worldCreate = false;  // the Create World window stands over the menu

  struct Box {
    int x, y, w, h;
  };

  Box startBox_{ 0, 0, 0, 0 };  // where the launch button of the current mode screen stands, for tests
  Box createButtonBox_{ 0, 0, 0, 0 }, createBackBox_{ 0, 0, 0, 0 };  // the world-creation buttons, for tests
  bool worldCreationOpen() const { return worldCreate; }

  // the screen of a game: a page in the middle, on its left what can be set, on its right a picture and words
  struct Desk {
    float bx, by, bw, bh, lx, ly, lw, lh, rx, rw, rowW;
    static constexpr float PAD = 18;

    Desk(int W, int H) {
      bw = std::min(W - 60.f, 1200.f), bh = std::min(H - 60.f, 780.f), bx = std::floor((W - bw) / 2), by = std::floor((H - bh) / 2);
      lx = bx + 28, ly = by + 104, lw = std::floor(bw * 0.54f), lh = bh - 132, rx = lx + lw + 24, rw = bx + bw - 28 - rx, rowW = lw - 2 * PAD;
    }

    float x() const { return lx + PAD; }

    // one of n side by side in a row at y
    Box part(int k, int n, float y, float h) const {
      const float w = (rowW - (n - 1) * 8) / n;
      return { int(x() + k * (w + 8)), int(y), int(w), int(h) };
    }

    // where the rows stand: the launch button, the seed, what comes below it, the last row
    float launch() const { return ly + 16; }

    float seed() const { return ly + 104; }

    float below() const { return ly + 156; }

    float last() const { return ly + lh - 58; }
  };

  Box sandboxPresetBox(UI& ui, int k) const { return Desk(ui.wide(), ui.tall()).part(k, 3, Desk(ui.wide(), ui.tall()).below(), 36); }

  Box sandboxTabBox(UI& ui, int k) const { return Desk(ui.wide(), ui.tall()).part(k, 4, Desk(ui.wide(), ui.tall()).below() + 48, 32); }

  Box seedFieldBox(UI& ui) const {
    const Desk d(ui.wide(), ui.tall());
    return { int(d.x()), int(d.seed()), int(d.rowW - 156), 38 };
  }

  Box ticketListBox_{ 0, 0, 0, 0 }, ticketReportBox_{ 0, 0, 0, 0 };  // the Tickets page controls, for tests
  tickets::Draft ticket;  // F1 issue report typed on the start menu
  int ticketScroll = 0;
  int ticketSelected = 0;
  std::function<void(const std::wstring&)> capture;  // main.cpp reads the OpenGL frame into a PNG path
  std::wstring thumbLoaded;
  int tab() const { return sandboxTab; }
  const Settings& options() const { return set_; }
  void ticketInput(wchar_t ch, bool submit = false) {
    if (!ticket.open) return;
    if (ch == 27) {
      ticketCancel();
      return;
    }
    if (ch == 13 && submit) {
      ticketSave();
      return;
    }
    ticket.typeChar(ch, false);
  }

  Box sandboxTicketsBox(UI& ui) const { return Desk(ui.wide(), ui.tall()).part(1, 3, Desk(ui.wide(), ui.tall()).last(), 42); }

  Box footerTicketsBox(UI& ui) const {
    const int W = ui.wide(), H = ui.tall();
    return { (W - 150) / 2, H - 50, 150, 34 };
  }

  void reportNow() {
    const int id = tickets::nextId();
    const std::wstring p = tickets::shotPath(id);
    if (capture) capture(p);
    report(id, p);
  }

  // where the parts stand, for a window of W x H units
  struct Layout {
    int W, H, left, title, cards, cardW, cardH, row, bw;
    bool two;  // the buttons stand in two rows

    Layout(int W, int H) : W(W), H(H) {
      left = std::clamp(W / 15, 28, 120);
      cardW = std::min(410, (W - 2 * left - GAP) / 2);
      cardH = std::clamp(int(H * 0.31f), 130, 280);
      two = cardW < 300;
      const int all = TITLE + cardH + GAP + (two ? 2 : 1) * (TALL + 12) + 50;
      title = std::max(8, (H - all) * 2 / 5);
      cards = title + TITLE;
      row = cards + cardH + GAP;
      const int n = two ? 2 : 4;
      bw = (2 * cardW + GAP - (n - 1) * 12) / n;
    }

    Box button(int i) const {
      if (i <= SURVIVAL) return { left + i * (cardW + GAP), cards, cardW, cardH };
      const int k = i - SETTINGS_PAGE, n = two ? 2 : 4;
      return { left + k % n * (bw + 12), row + k / n * (TALL + 12), bw, TALL };
    }

    UI::Page open() const {
      const int edge = std::clamp(H / 22, 12, 44), w = std::min(W - 2 * std::min(left, 64), 1120), h = std::min(H - 2 * edge, 860);
      return { (W - w) / 2, (H - h) / 2, w, h };
    }
  };

  void open(int p) {
    page = p;
    scroll = 0;
    if (p == PACKS_PAGE) settingsPage = Settings::PACKPAGE;
    else if (settingsPage == Settings::PACKPAGE) settingsPage = Settings::PICTURE;
    read();
  }

  // the settings as they lie on the disk
  void read() {
    if (settingsFile.empty()) return;
    set_ = Settings();
    set_.v[Settings::TARGET] = (float)std::clamp(screenHz, 60, 165);
    set_.load(settingsFile);
    // a file from before the game chose by itself: those numbers are yours
    if (set_.old) set_.v[Settings::AUTOPICK] = 0;
  }

  uint32_t seedHash() const {
    if (seedText.empty()) return 0;
    uint32_t h = 2166136261u;
    for (unsigned char c : seedText) {
      h ^= c;
      h *= 16777619u;
    }
    return h ? h : 1;
  }

  std::string randomSeed() const {
    static uint32_t tick = 0;
    tick = tick * 1664525u + 1013904223u + (uint32_t)platform::monotonicMilliseconds();
    char b[16];
    snprintf(b, sizeof b, "%06x", (tick >> 8) & 0xFFFFFFu);
    return b;
  }

  bool typing() const { return ticket.open || (screen == SURVIVAL_MODE || screen == SANDBOX) && seedFocus; }
  bool ticketOpen() const { return ticket.open; }

  // F1 on the start menu: the capture is already on disk, so open the box over this frame
  void report(int id, const std::wstring& shot) {
    ticket.id = id;
    ticket.shot = shot;
    ticket.open = true;
    ticket.body.clear();
    ticket.category = "Bug";
    ticketScroll = 0;
    key = 0;
  }

  void typeChar(wchar_t w) {
    if (ticket.open) {
      ticketInput(w, false);
      return;
    }
    if (w == 8 && !seedText.empty()) seedText.pop_back();
    else if (w == 27) seedFocus = false;
    else if (w == 13) seedFocus = false;  // leaving the seed field does not launch the world
    else if (w >= 32 && w < 127 && (isalnum((unsigned char)w) || w == '-' || w == '_') && seedText.size() < 16)
      seedText.push_back((char)w);
    key = 0;
  }

  // draws everything; what was chosen: PLAY, SURVIVAL, QUIT or NONE. trouble: what went wrong, or null. place: what the
  // picture behind shows
  int draw(UI& ui, double now, bool started, const char* trouble, const char* place) {
    const int W = ui.wide(), H = ui.tall();
    const Layout l(W, H);
    int go = NONE;
    if (key == VK_ESCAPE) {
      key = 0;
      if (ticket.open) {
        ticketCancel();
        return NONE;
      }
      if (worldCreate) {
        worldCreate = false;
        return NONE;
      }
      if (page != NONE) {
        page = NONE;
        screen = returnScreen;
        returnScreen = HOME;
        return NONE;
      }
      if (screen != HOME) {
        screen = HOME;
        returnScreen = HOME;
        seedFocus = false;
        return NONE;
      }
      page = NONE;
    }
    // the picture steps back while a page lies over it
    const float away = ui.spring(0xd1a, page != NONE || screen != HOME ? 1.f : 0.f, 120, 1);
    if (away > 0.004f) ui.rect(0, 0, (float)W, (float)H, 0.012f, 0.040f, 0.055f, 0.42f * std::min(1.f, away));
    const size_t from = ui.verts.size();
    const float in = ui.enter(0x3e00u + (page + 1) * 8 + screen);
    if (worldCreate) go = worldCreationWindow(ui, now);
    else if (page == NONE) {
      if (screen == SANDBOX) go = sandboxScreen(ui, now, started);
      else if (screen == SURVIVAL_MODE) go = survivalScreen(ui, now, started);
      else go = home(ui, now, started, place);
    } else if (page == NEWS_PAGE) news(ui, l.open());
    else if (page == TICKETS_PAGE) ticketsPage(ui, l.open());
    else settings(ui, l.open());
    ui.arrive(from, in);
    if (ticket.open) ticketModal(ui, now);
    if (trouble) {
      const int w = std::min(620, W - 60), h = ui.paragraph(0, 0, w - 74, trouble, UI::WHITE, 1, false);
      const float x = (W - w) / 2.f, y = (float)H - h - 60;
      ui.glass(x, y, (float)w, h + 30.f, 1);
      ui.sign(UI::BLAST, x + 18, y + 14, UI::CORAL);
      ui.paragraph((int)x + 54, (int)y + 16, w - 74, trouble, UI::WHITE);
    }
    saveSettings();
    key = 0;
    if (go == NEWS_PAGE || go == SETTINGS_PAGE || go == PACKS_PAGE || go == TICKETS_PAGE) {
      returnScreen = screen;
      open(go);
      return NONE;
    }
    if (go == PLAY || go == SURVIVAL) screen = HOME;
    return go;
  }

private:
  // the height of the name with the line under it, the room between the cards, and the height of a button
  static constexpr int TITLE = 172, GAP = 20, TALL = 48;
  static constexpr float PICTURE = 1.5f;  // the shape of the pictures of the two games
  TitleSand sand;
  int picked = PLAY, mouseX = -1, mouseY = -1, settingsPage = Settings::PICTURE, version = 0;
  bool keys = false;  // the arrows were used last, not the mouse
  int scroll = 0, sandboxTab = Settings::WORLDPAGE;

  void saveSettings() {
    if (set_.dirty && !uiIdle) {
      if (!settingsFile.empty()) set_.save();
      set_.dirty = false;
      changed = true;
    }
  }
  bool uiIdle = false;  // set while a mouse button is held, as in settings()

  // a key with words in its middle; on: the one to press, or the one that is chosen
  bool plate(UI& ui, const Box& b, uintptr_t id, const char* label, bool on = false, float big = 1) {
    const bool over = ui.over((float)b.x, (float)b.y, (float)b.w, (float)b.h) && !ui.wantsMouse;
    if (over && ui.mPressed) ui.active = id;
    const bool held = over && ui.mDown && ui.active == id, hit = over && ui.mReleased && ui.active == id;
    const float g = ui.keyFace(id, (float)b.x, (float)b.y, (float)b.w, (float)b.h, on, over, held, UI::seedOf(id));
    ui.text(b.x + (b.w - ui.textW(label, big)) / 2.f, b.y + (b.h - (big > 1.02f ? ui.high[UI::SUB] : ui.lineH - 3)) / 2.f, label,
            on ? UI::INK : UI::mix(UI::SOFT, UI::WHITE, 0.7f + 0.3f * g), 1, big);
    return hit;
  }

  int home(UI& ui, double now, bool started, const char* place) {
    const int W = ui.wide(), H = ui.tall();
    const Layout l(W, H);
    // the land stays in sight: only behind the words it is dark
    ui.shade(0, 0, std::min((float)W, l.left + 2.f * l.cardW + 420), (float)H, 0.74f, 0);
    ui.shadeDown(0, H - 130.f, (float)W, 130, 0, 0.62f);
    sand.draw(ui, "ATOMICS", l.left - 4.f, l.title - 2.f, now);
    ui.text(l.left + 1.f, l.title + 119.f, "A whole planet of sand, water and stone. Dig, build, blow it up.", UI::INK, 0.55f, 1.1f);
    ui.text((float)l.left, l.title + 117.f, "A whole planet of sand, water and stone. Dig, build, blow it up.", UI::WHITE, 0.95f, 1.1f);
    const int go = buttons(ui, l, started);
    if (const int t = footer(ui, l, place); t != NONE) return t;
    return go;
  }

  // a game: its picture up to the edges, its name on the darkness below. It comes towards you under the mouse
  void card(UI& ui, const Box& b, int k, const char* name, const char* about, bool lit, bool held) {
    const uintptr_t id = 0xca4du + k * 16;
    const float x = (float)b.x, y = (float)b.y, w = (float)b.w, h = (float)b.h, at = ui.spring(id, lit ? 1.f : 0.f, 300, 0.55f),
                press = ui.spring(id + 1, held ? 1.f : 0.f, 900, 0.7f), g = std::clamp(at, 0.f, 1.f), grow = 5 * at - 6 * press;
    ui.matter(x, y, w, h, UI::PLATE, 0, 1, 11 + k, grow);
    // as much of the picture as has the card's shape, closer when lit
    const float shape = w / h / PICTURE, zoom = 1.02f + 0.07f * ui.spring(id + 2, lit ? 1.f : 0.f, 60, 1), u = std::min(1.f, shape) / zoom,
                v = std::min(1.f, 1 / shape) / zoom;
    ui.roundPicture(x, y, w, h, 2 + k, 0.5f - u / 2, 0.5f - v / 2, 0.5f + u / 2, 0.5f + v / 2, 1, grow);
    ui.roundPicture(x, y, w, h, -1, 0, 0, 1, 1, 0.97f, grow);
    ui.edge(x - grow, y - grow, w + 2 * grow, h + 2 * grow, UI::WHITE, 0.14f * (1 - g), UI::LARGE);
    if (g > 0.01f) ui.matter(x, y, w, h, UI::RING, 0, g, 0, grow);
    const float up = 3 * at;
    ui.text(x + 22, y + h - 72 - up, name, UI::WHITE, 1, 1.9f);
    ui.text(x + 22, y + h - 34 - up, about, UI::mix(UI::SOFT, UI::WHITE, 0.35f + 0.65f * g));
    ui.matter(x + w - 58, y + h - 58, 38, 38, g > 0.5f ? UI::SAND : UI::KEY, g > 0.5f ? 0 : 2 * g, 1, 5, 1.5f * at);
    ui.sign(UI::RIGHT, x + w - 51 + 2 * at, y + h - 51, g > 0.5f ? UI::INK : UI::WHITE);
  }

  int buttons(UI& ui, const Layout& l, bool started) {
    static constexpr const char* names[CHOICES] = { "Sandbox", "Survival", "Settings", "Shader packs", "What's new", "Quit" };
    static constexpr UI::Icon signs[CHOICES] = { UI::PLAY, UI::PLAY, UI::GEAR, UI::SPARK, UI::NEWS, UI::DOOR };
    const char* const about[] = { started ? "Back to where you were" : "Every power, every planet, no limits",
                                  "A small wild planet. Craft, hunt, build" };
    int go = NONE;
    if (const int step = key == VK_DOWN || key == VK_RIGHT || key == VK_TAB ? 1 : key == VK_UP || key == VK_LEFT ? CHOICES - 1 : 0) {
      picked = (picked + step) % CHOICES;
      if (!shaderpack::available && picked == PACKS_PAGE) picked = (picked + (step == 1 ? 1 : CHOICES - 1)) % CHOICES;
      keys = true;
    }
    if (key == VK_RETURN || key == VK_SPACE) go = picked;
    // the mouse takes over only when it moves
    const bool moved = ui.mx != mouseX || ui.my != mouseY;
    mouseX = ui.mx;
    mouseY = ui.my;
    if (moved) keys = false;
    for (int i = 0; i < CHOICES; i++) {
      if (!shaderpack::available && i == PACKS_PAGE) continue;
      const Box b = l.button(i);
      const float x = (float)b.x, y = (float)b.y, w = (float)b.w, h = (float)b.h;
      const bool over = ui.over(x, y, w, h), byKey = keys && i == picked;
      const uintptr_t id = 0x1530u + i;
      if (over && moved) picked = i;
      if (over && ui.mPressed) ui.active = id;
      const bool held = over && ui.mDown && ui.active == id;
      if (over && ui.mReleased && ui.active == id) go = i;
      if (i <= SURVIVAL) card(ui, b, i, names[i], about[i], over || byKey, held);
      else {
        const float g = ui.keyFace(id, x, y, w, h, false, over || byKey, held, 41 + i), from = x + std::max(10.f, (w - ui.textW(names[i]) - 34) / 2);
        ui.sign(signs[i], from, y + (h - 24) / 2, UI::mix(UI::SOFT, UI::ACCENT, g));
        ui.text(from + 34, y + (h - ui.lineH + 3) / 2, names[i], UI::WHITE);
      }
      if (byKey && i > SURVIVAL) ui.matter(x, y, w, h, UI::RING, 0, 1, 0, 2);
    }
    // the two cards open their own screen; their launch buttons return PLAY or SURVIVAL
    if (go == PLAY || go == SURVIVAL) {
      screen = go == PLAY ? SANDBOX : SURVIVAL_MODE;
      seedFocus = false;
      startNow = false;
      return NONE;
    }
    return go;
  }

  // ---- what the two screens share: the page with its name, and the row for the seed of the world
  void desk(UI& ui, const Desk& d, const char* name, const char* line) {
    ui.matter(d.bx, d.by, d.bw, d.bh, UI::SLAB, 0, 1, 23);
    ui.carved(d.bx + 32, d.by + 22, name);
    ui.text(d.bx + 33, d.by + 62, line, UI::SOFT);
    ui.matter(d.lx, d.ly, d.lw, d.lh, UI::WELL, 0, 1, 31);
  }

  void seedRow(UI& ui, const Desk& d, double now) {
    ui.text(d.x(), d.seed() - 25, "World seed", UI::WHITE);
    const char* what = "Leave it empty for the original world";
    ui.text(d.x() + d.rowW - ui.textW(what), d.seed() - 25, what, UI::SOFT, 0.9f);
    const Box f = seedFieldBox(ui);
    const bool here = ui.over((float)f.x, (float)f.y, (float)f.w, (float)f.h);
    const float g = ui.ease(0x5eed1u, seedFocus);
    ui.matter((float)f.x, (float)f.y, (float)f.w, (float)f.h, UI::GROOVE, std::max(g, 0.6f * ui.ease(0x5eed2u, here)), 1, 7);
    if (g > 0.01f) ui.matter((float)f.x, (float)f.y, (float)f.w, (float)f.h, UI::RING, 0, 0.85f * g);
    const std::string shown = seedText.empty() ? seedFocus ? "" : "default world" : seedText;
    const float ty = f.y + (f.h - ui.lineH + 3) / 2.f;
    ui.text(f.x + 14.f, ty, shown.c_str(), seedText.empty() ? UI::SOFT : UI::WHITE);
    if (seedFocus && (int)(now * 2) % 2 == 0) ui.rect(f.x + 15.f + ui.textW(shown.c_str()), ty, 2, ui.lineH - 2.f, UI::ACCENT);
    if (here && ui.mPressed) {
      seedFocus = true;
      ui.active = 0x8003u;
    }
    if (plate(ui, { f.x + f.w + 10, f.y, 68, f.h }, 0x8004u, "Roll")) seedText = randomSeed();
    if (plate(ui, { f.x + f.w + 86, f.y, 70, f.h }, 0x8005u, "Clear")) seedText.clear();
  }

  // the last row: the way to everything else, and back. NONE, SETTINGS_PAGE or TICKETS_PAGE
  int lastRow(UI& ui, const Desk& d) {
    if (plate(ui, d.part(0, 3, d.last(), 42), 0x8020u, "All settings")) return SETTINGS_PAGE;
    if (plate(ui, d.part(1, 3, d.last(), 42), 0x8022u, "Tickets")) return TICKETS_PAGE;
    if (plate(ui, d.part(2, 3, d.last(), 42), 0x8021u, "Back (Esc)")) screen = HOME;
    return NONE;
  }

  // paragraphs from y down to `to`; what does not fit whole is left out
  template <size_t N>
  void notes(UI& ui, const Desk& d, float y, float to, const char* const (&lines)[N]) {
    for (const char* t : lines) {
      const int h = ui.paragraph(0, 0, (int)d.rw - 22, t, UI::SOFT, 1, false);
      if (y + h > to) break;
      ui.matter(d.rx + 2, y + 5, 7, 7, UI::BAR, 0, 1, UI::GOLD);
      ui.paragraph((int)d.rx + 22, (int)y, (int)d.rw - 22, t, UI::mix(UI::SOFT, UI::WHITE, 0.6f));
      y += h + 12;
    }
  }

  // ---- Survival: the world, its weather and what can happen to you there
  int survivalScreen(UI& ui, double now, bool started) {
    using S = Settings;
    const int W = ui.wide(), H = ui.tall();
    const Desk d(W, H);
    desk(ui, d, "Survival", "A small wild planet. Gather, craft, build, get through the night.");
    const Box begin = d.part(0, 2, d.launch(), 50), fresh = d.part(1, 2, d.launch(), 50);
    startBox_ = begin;
    if (plate(ui, begin, 0x7001u, started ? "Continue (Enter)" : "Begin (Enter)", true, 1.1f)) startNow = true;
    if (plate(ui, fresh, 0x7002u, "New world, fresh seed", false, 1.1f)) {
      seedText = randomSeed();
      seedFocus = false;
      startNow = true;
    }
    seedRow(ui, d, now);

    ui.cx = (int)d.x();
    ui.cy = (int)d.below();
    ui.cw = (int)d.rowW;
    ui.text(d.x(), (float)ui.cy, "Weather", UI::WHITE);
    ui.cy += 24;
    static constexpr const char* SKY[4] = { "Clear", "Cloudy", "Rain", "Storm" };
    if (const int k = ui.segments(SKY, 4, (int)std::lround(set_.v[S::WEATHER])); k >= 0) {
      set_.v[S::WEATHER] = (float)k;
      set_.dirty = true;
    }
    ui.cy += 6;
    const int labels = ui.labelW, rows = ui.rowH;
    ui.labelW = (int)d.rowW - 100;
    ui.rowH = 42;
    const auto flip = [&](const char* name, int which) {
      bool on = set_.on(which);
      if (ui.cy + ui.rowH < d.last() - 6 && ui.checkbox(name, on)) {
        set_.v[which] = on;
        set_.dirty = true;
      }
    };
    flip("Creative mode: every tool, nothing hurts", S::CREATIVE);
    flip("Restless planet: earthquakes and volcanoes, with a save of its own", S::RESTLESS);
    ui.labelW = labels;
    ui.rowH = rows;
    if (const int go = lastRow(ui, d); go != NONE) return go;

    static constexpr const char* FIRST[] = { "You land with empty hands. Sticks, flint and fibre lie in the woods: carve a knife, then a spear or a bow.",
                                             "Behind the outcrops are caves with copper, coal and iron. Smelt the ore, then hammer the bar at an anvil.",
                                             "Raise walls, a roof and a hearth before dark. Tab makes things, E uses them, B builds.",
                                             "Another seed gives another land, with other rivers and another place to begin." };
    const float high = std::min(d.lh * 0.44f, d.rw / PICTURE), shape = d.rw / high / PICTURE, u = std::min(1.f, shape), v = std::min(1.f, 1 / shape);
    ui.matter(d.rx, d.ly, d.rw, high, UI::PLATE);
    ui.roundPicture(d.rx, d.ly, d.rw, high, 3, 0.5f - u / 2, 0.5f - v / 2, 0.5f + u / 2, 0.5f + v / 2);
    ui.edge(d.rx, d.ly, d.rw, high, UI::WHITE, 0.16f, UI::LARGE);
    ui.text(d.rx + 2, d.ly + high + 20, "Your first day", UI::ACCENT, 1, 1.1f);
    notes(ui, d, d.ly + high + 54, d.ly + d.lh, FIRST);
    if (startNow || key == VK_RETURN && !seedFocus) {
      startNow = false;
      return SURVIVAL;
    }
    return NONE;
  }

  // ---- Sandbox
  void applyWorldRadius(double km) {
    using S = Settings;
    km = worldparams::clampRadiusKm(km);
    worldRadiusKm = km;
    set_.v[S::WORLD_RADIUS] = (float)km;
    const double g = worldparams::gravityMps2ForRadiusKm(km);
    set_.v[S::GRAVITY] = (float)std::clamp(g, (double)S::D[S::GRAVITY].lo, (double)S::D[S::GRAVITY].hi);
    set_.dirty = true;
    changed = true;
    radiusChosen = true;
  }

  void openWorldCreation() {
    worldRadiusKm = worldparams::clampRadiusKm((double)set_.v[Settings::WORLD_RADIUS]);
    worldCreate = true;
    seedFocus = false;
    startNow = false;
    key = 0;
  }

  void sandboxPreset(int k) {
    using S = Settings;
    if (k == 0) {  // Calm beach
      set_.v[S::WEATHER] = 0;
      set_.v[S::WAVES] = 0.2f;
      set_.v[S::WIND] = 0.2f;
      set_.v[S::CLOUDCOVER] = -0.6f;
      applyWorldRadius(worldparams::EarthRadiusKm);
      seedText.clear();
      seedFocus = false;
    } else if (k == 1) {  // Low gravity
      set_.v[S::GRAVITY] = 1.62f;
    } else if (k == 2) {  // Storm world
      set_.v[S::WEATHER] = 3;
      set_.v[S::WAVES] = 2.6f;
      set_.v[S::WIND] = 2.5f;
      set_.v[S::CLOUDCOVER] = 0.7f;
    }
    set_.dirty = true;
    changed = true;
  }

  // a window into the night: the planet as large as you set it, and the worlds round it
  void sky_(UI& ui, float x, float y, float w, float h) {
    ui.matter(x, y, w, h, UI::PLATE, 0, 1, 41);
    ui.round(x, y, w, h, { 0.004f, 0.007f, 0.016f }, 0.94f, UI::LARGE);
    ui.edge(x, y, w, h, UI::WHITE, 0.16f, UI::LARGE);
    uint32_t r = 77;
    const auto any = [&] {
      r = r * 1664525u + 1013904223u;
      return float(r >> 8) / 16777216.f;
    };
    for (int i = 0; i < 90; i++) {
      const float a = any(), b = any(), c = any(), size = c > 0.9f ? 2.f : 1.f;
      ui.rect(x + 8 + a * (w - 18), y + 8 + b * (h - 18), size, size, c > 0.6f ? UI::WHITE : UI::SOFT, 0.25f + 0.6f * c * c);
    }
    const float m = std::min(w, h),
                big = m * (0.34f + 0.28f * std::clamp((set_.v[Settings::WORLD_RADIUS] - (float)worldparams::MinRadiusKm) /
                                                          (float)(worldparams::MaxRadiusKm - worldparams::MinRadiusKm), 0.f, 1.f));
    const auto globe = [&](int which, float u, float v, float size) {
      ui.matter(x + u * w - size / 2, y + v * h - size / 2, size, size, UI::Matter(UI::GLOBE + which));
    };
    globe(3, 0.76f, 0.26f, m * 0.17f);
    globe(4, 0.14f, 0.24f, m * 0.13f);
    globe(5, 0.88f, 0.66f, m * 0.12f);
    globe(0, 0.13f, 0.74f, m * 0.15f);
    globe(2, 0.47f, 0.52f, big);
  }

  int sandboxScreen(UI& ui, double now, bool started) {
    using S = Settings;
    const int W = ui.wide(), H = ui.tall();
    const Desk d(W, H);
    // No ui.wantsMouse here: plate() needs the mouse for every button on this page.
    static constexpr const char* SKIES[4] = { "clear", "cloudy", "rain", "storm" };
    char head[220];
    snprintf(head, sizeof head, "A planet of %.0f km, %s sky, gravity %.2f. Every power is yours.", set_.v[S::WORLD_RADIUS],
             SKIES[std::clamp((int)std::lround(set_.v[S::WEATHER]), 0, 3)], set_.v[S::GRAVITY]);
    desk(ui, d, "Sandbox", head);
    startBox_ = d.part(0, 1, d.launch(), 50);
    if (plate(ui, startBox_, 0x8001u, started ? "Continue (Enter)" : "Launch (Enter)", true, 1.1f)) {
      if (started) return PLAY;
      openWorldCreation();
      return NONE;
    }
    seedRow(ui, d, now);

    // quick presets that write real settings
    static constexpr const char* PRESETS[3] = { "Calm beach", "Low gravity", "Storm world" };
    for (int k = 0; k < 3; k++)
      if (plate(ui, sandboxPresetBox(ui, k), 0x8008u + k, PRESETS[k])) sandboxPreset(k);

    // real settings pages: the world, space, physics and weather
    static constexpr int TABS[4] = { S::WORLDPAGE, S::PHYSICS, S::DISTANCE, S::WEATHERPAGE };
    static constexpr const char* NAMES[4] = { "World", "Physics", "Distance", "Weather" };
    ui.cx = (int)d.x();
    ui.cy = (int)d.below() + 48;
    ui.cw = (int)d.rowW;
    int on = 0;
    for (int k = 0; k < 4; k++)
      if (TABS[k] == sandboxTab) on = k;
    if (const int k = ui.segments(NAMES, 4, on); k >= 0) sandboxTab = TABS[k];
    const float y = ui.cy + 6.f, listBottom = d.last() - 12;
    ui.clipped = true;
    ui.clipX0 = d.lx + 6;
    ui.clipY0 = y - 4;
    ui.clipX1 = d.lx + d.lw - 6;
    ui.clipY1 = listBottom;
    ui.cx = (int)d.x();
    ui.cy = (int)y;
    ui.cw = (int)d.rowW - 10;
    if (ui.over(d.lx, y, d.lw, listBottom - y)) scroll -= ui.wheel;
    const int lwKeep = ui.labelW, rhKeep = ui.rowH;
    const bool now_ = settingsRows(ui, set_, sandboxTab, 0, "DLSS by NVIDIA. It needs an RTX card; on others the first kind is used.");
    ui.labelW = lwKeep;
    ui.rowH = rhKeep;
    ui.clipped = false;
    if (now_) set_.dirty = true;
    if (const int go = lastRow(ui, d); go != NONE) return go;

    // on the right: the sky you will stand under, two gauges and a short guide to the keys
    static constexpr const char* GUIDE[] = { "Space twice: take off. F: land. Tab: powers.",
                                             "F2, F3 and F4 open the sandbox tools. F1 reports an issue.",
                                             "43 powers: black hole, tornado, volcano, flood, meteors, a nuke.",
                                             "The moon is 1,500 km up. Rime and Ember wait beyond it." };
    // in a low window the sky gives way to the words, and what still does not fit is left out
    float words = 0;
    for (const char* t : GUIDE) words += ui.paragraph(0, 0, (int)d.rw - 22, t, UI::SOFT, 1, false) + 12;
    const float chartH = std::clamp(d.lh - 124 - words, std::min(110.f, d.lh * 0.42f), d.lh * 0.52f), gy = d.ly + chartH + 18;
    sky_(ui, d.rx, d.ly, d.rw, chartH);
    char rbuf[96], gbuf[64];
    snprintf(rbuf, sizeof rbuf, "%.0f km", set_.v[S::WORLD_RADIUS]);
    snprintf(gbuf, sizeof gbuf, "%.2f m/s2", set_.v[S::GRAVITY]);
    const auto gauge = [&](float at, uintptr_t id, const char* label, const char* value, float full) {
      ui.text(d.rx + 2, at, label, UI::SOFT);
      ui.text(d.rx + d.rw - ui.textW(value) - 2, at, value, UI::ACCENT);
      ui.matter(d.rx, at + 25, d.rw, 8, UI::GROOVE, 0, 1, 3);
      ui.matter(d.rx, at + 25, std::max(8.f, d.rw * std::clamp(ui.glide(id, full, 160, 0.8f), 0.f, 1.f)), 8, UI::BAR, 0, 1, UI::GOLD);
    };
    gauge(gy, 0x9a1u, "Planet radius", rbuf,
          (set_.v[S::WORLD_RADIUS] - (float)worldparams::MinRadiusKm) /
              (float)(worldparams::MaxRadiusKm - worldparams::MinRadiusKm));
    gauge(gy + 46, 0x9a2u, "Gravity", gbuf, set_.v[S::GRAVITY] / 25.f);
    notes(ui, d, gy + 100, d.ly + d.lh, GUIDE);
    if (ui.over(d.lx, y, d.lw, listBottom - y)) ui.wantsMouse = true;  // the wheel belongs to the clipped settings list
    if (startNow || (key == VK_RETURN && !seedFocus)) {
      startNow = false;
      if (started) return PLAY;
      openWorldCreation();
    }
    return NONE;
  }

  // The window before a new sandbox world: one radius slider, the physical values it sets, and the way in.
  int worldCreationWindow(UI& ui, double now) {
    using S = Settings;
    const int W = ui.wide(), H = ui.tall();
    ui.rect(0, 0, (float)W, (float)H, 0.012f, 0.040f, 0.055f, 0.78f);
    const float bw = std::min((float)W - 32.f, 840.f), bh = std::min((float)H - 32.f, 610.f);
    const float bx = std::floor((W - bw) / 2), by = std::floor((H - bh) / 2), px = bx + 32, pw = bw - 64;
    const size_t from = ui.verts.size();
    const float in = ui.enter(0x77c1u);
    ui.matter(bx, by, bw, bh, UI::SLAB, 0, 1, 57);
    ui.carved(px, by + 24, "Create World", UI::WHITE, 2);
    ui.text(px, by + 64, "Set the planet radius before you join. Mass, gravity and escape speed follow it.", UI::SOFT);

    const float slideY = by + 104;
    ui.cx = (int)px;
    ui.cy = (int)slideY;
    ui.cw = (int)pw;
    ui.labelW = 220;
    ui.rowH = 44;
    double km = std::clamp(worldRadiusKm, worldparams::MinRadiusKm, worldparams::MaxRadiusKm);
    if (ui.sliderD("Planet radius", km, worldparams::MinRadiusKm, worldparams::MaxRadiusKm, "%.0f km")) {
      applyWorldRadius(std::round(km));
    }
    worldRadiusKm = worldparams::clampRadiusKm(worldRadiusKm);
    const worldparams::Derived p = worldparams::deriveFromRadiusKm(worldRadiusKm);

    char meters[96];
    snprintf(meters, sizeof meters, "%.0f m  (%.0f km)", p.radiusM, p.radiusKm);
    ui.text(px, slideY + 58, "Radius in metres", UI::SOFT);
    ui.text(px + pw - ui.textW(meters), slideY + 58, meters, UI::ACCENT);

    const float panelY = by + 190, panelH = 224;
    ui.matter(px, panelY, pw, panelH, UI::WELL, 0, 1, 61);
    char mkmass[64], mkg[64], mbuf[144], gbuf[64], ebuf[64], dbuf[64];
    const double earthMasses = p.massKg / worldparams::EarthMassKg;
    snprintf(mkmass, sizeof mkmass, "%.2f Earth masses", earthMasses);
    snprintf(mkg, sizeof mkg, "%.3g kg", p.massKg);
    snprintf(mbuf, sizeof mbuf, "%s  (%s)", mkmass, mkg);
    snprintf(gbuf, sizeof gbuf, "%.2f m/s2", p.gravityMps2);
    snprintf(ebuf, sizeof ebuf, "%.2f km/s", p.escapeVelocityMps / 1000.0);
    snprintf(dbuf, sizeof dbuf, "%.0f kg/m3", p.meanDensityKgM3);
    const auto stat = [&](float y, const char* label, const char* value) {
      ui.text(px + 18, y, label, UI::SOFT);
      ui.text(px + pw - 18 - ui.textW(value), y, value, UI::WHITE);
    };
    stat(panelY + 18, "Mean density", dbuf);
    stat(panelY + 58, "Mass", mbuf);
    stat(panelY + 98, "Surface gravity", gbuf);
    stat(panelY + 138, "Escape speed", ebuf);
    ui.text(px + 18, panelY + 184, "Earth's mean density is kept, so mass grows with radius cubed.", UI::SOFT, 0.9f);

    ui.text(px, panelY + panelH + 16,
            "Gravity is the actual pull in the world. A larger planet pulls harder; a smaller one pulls less.", UI::SOFT, 0.9f);

    int go = NONE;
    const Box create{ (int)px, (int)(by + bh - 68), std::min(250, (int)(pw * 0.45f)), 46 };
    const Box back{ (int)(px + pw - 160), (int)(by + bh - 68), 160, 46 };
    createButtonBox_ = create;
    createBackBox_ = back;
    if (plate(ui, create, 0x77c3u, "Create World", true, 1.05f)) go = PLAY;
    if (plate(ui, back, 0x77c4u, "Back (Esc)")) worldCreate = false;
    if (key == VK_RETURN) go = PLAY;
    ui.arrive(from, in);
    ui.wantsMouse = true;
    if (go == PLAY) {
      applyWorldRadius(worldRadiusKm);
      worldCreate = false;
      seedFocus = false;
      startNow = false;
    }
    return go;
  }

  // ---- F1 tickets on the start menu

  void ticketSave() {
    if (!ticket.open) return;
    char m[240];
    snprintf(m, sizeof m, "Start menu, seed=%s, radius=%.0f km", seedText.empty() ? "default" : seedText.c_str(),
             set_.v[Settings::WORLD_RADIUS]);
    tickets::save(ticket, m);
    ticket.open = false;
    ticketSelected = 0;
  }

  void ticketCancel() {
    if (!ticket.open) return;
    ticket.open = false;
    platform::removeFile(ticket.shot);
  }

  static std::string ticketFile(const std::wstring& p) {
    const size_t cut = p.find_last_of(L"\\/");
    return tickets::narrow(cut == std::wstring::npos ? p : p.substr(cut + 1));
  }

  void ticketThumb(UI& ui, const std::wstring& path) {
    if (path == thumbLoaded) return;
    thumbLoaded = path;
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;
    if (!tickets::readPng(path, w, h, rgba) || w < 2 || h < 2) {
      ui.backTex[7] = 0;
      return;
    }
    if (!ui.backTex[7]) glGenTextures(1, &ui.backTex[7]);
    glBindTexture(GL_TEXTURE_2D, ui.backTex[7]);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  }

  void ticketModal(UI& ui, double now) {
    ui.wantsMouse = true;
    const int W = ui.wide(), H = ui.tall();
    const float bw = std::min((float)W - 40.f, 880.f), bh = std::min((float)H - 40.f, 560.f);
    const float bx = std::floor((W - bw) / 2), by = std::floor((H - bh) / 2), tx = bx + 24, tw = bw - 48;
        ui.rect(0, 0, (float)W, (float)H, 0.012f, 0.040f, 0.055f, 0.55f);
    const size_t from = ui.verts.size();
    const float in = ui.enter(0x71c7u);
    ui.matter(bx, by, bw, bh, UI::SLAB, 0, 1, 7);
    ui.text(bx + 24, by + 20, "Report an issue (F1)", UI::WHITE, 1, 1.7f);
    ui.text(bx + 24, by + 62, ("Picture saved with this ticket: " + ticketFile(ticket.shot)).c_str(), UI::SOFT);
    static const char* CAT[] = { "Bug", "Visual", "Performance", "Idea" };
    ui.cx = (int)tx;
    ui.cy = (int)by + 96;
    for (const char* c : CAT)
      if (ui.button(c, ticket.category == c, 130, 34)) ticket.category = c;
    const float ty = by + 146, th = bh - 240;
    ui.matter(tx, ty, tw, th, UI::GROOVE, 0.3f, 1, 5);
    ui.text(tx + 12, ty + 10, "Description (Enter for a new line, Ctrl+Enter to save, Esc to cancel)", UI::SOFT, 0.9f);
    std::vector<std::string> lines;
    std::string line;
    for (const char* p = ticket.body.c_str(); *p; p++) {
      if (*p == '\n') {
        lines.push_back(line);
        line.clear();
      } else {
        const std::string next = line + *p;
        if (!line.empty() && ui.textW(next.c_str()) > (int)tw - 28) {
          lines.push_back(line);
          line = std::string(1, *p);
        } else line = next;
      }
    }
    lines.push_back(line);
    const float rowH = ui.lineH + 4.f;
    const int show = std::max(1, int((th - 46) / rowH));
    ticketScroll = std::clamp(ticketScroll, 0, std::max(0, (int)lines.size() - show));
    ui.clipped = true;
    ui.clipX0 = tx + 2;
    ui.clipY0 = ty + 34;
    ui.clipX1 = tx + tw - 2;
    ui.clipY1 = ty + th - 2;
    for (int i = ticketScroll; i < (int)lines.size() && i < ticketScroll + show; i++)
      ui.text(tx + 12, ty + 36 + (i - ticketScroll) * rowH, lines[i].c_str(), UI::WHITE);
    const int caretRow = (int)lines.size() - 1 - ticketScroll;
    if (caretRow >= 0 && caretRow < show && (int)(now * 2) % 2 == 0)
      ui.rect(tx + 12 + ui.textW(lines.back().c_str()), ty + 36 + caretRow * rowH, 2, (float)ui.lineH, UI::ACCENT);
    ui.clipped = false;
    ui.cx = (int)tx;
    ui.cy = (int)by + (int)bh - 56;
    const bool saved = ui.button("Save ticket", true, 150, 40);
    const bool cancel = ui.button("Cancel", false, 110, 40);
    const bool folder = ui.button("Open folder", false, 150, 40);
    ui.text(bx + bw - 24 - ui.textW("Ctrl+Enter saves"), by + bh - 43, "Ctrl+Enter saves", UI::SOFT);
    ui.arrive(from, in);
    if (saved) ticketSave();
    else if (cancel) ticketCancel();
    else if (folder) platform::openExternal(tickets::dir());
  }

  void ticketsPage(UI& ui, const UI::Page& p) {
    ui.wantsMouse = true;
    ui.pageBegin(p, "Tickets", scroll);
    const auto all = tickets::list();
    const float x = (float)p.left(), y = (float)p.y + UI::Page::HEAD, w = (float)p.wide(), h = (float)p.h - UI::Page::HEAD - UI::Page::FOOT;
    const float lw = std::min(320.f, w * 0.38f), rx = x + lw + 18, rw = w - lw - 18;
    const float rowH = 66.f;
    const int show = std::max(1, int(h / rowH));
    scroll = std::clamp(scroll, 0, std::max(0, (int)all.size() - show));
    ui.matter(x, y, lw, h, UI::WELL, 0, 1, 13);
    ticketListBox_ = { int(x), int(y), int(lw), int(h) };
    if (ui.over(x, y, lw, h)) scroll -= ui.wheel;
    for (int i = scroll; i < (int)all.size() && i < scroll + show; i++) {
      const float ry = y + (i - scroll) * rowH;
      const bool on = i == ticketSelected;
      if (ui.over(x + 4, ry, lw - 8, rowH - 4) && ui.mPressed) {
        ticketSelected = i;
        ui.active = 0x9100u + i;
      }
      ui.matter(x + 6, ry + 4, lw - 12, rowH - 6, on ? UI::SAND : UI::KEY, 0, 1, i);
      char b[180];
      snprintf(b, sizeof b, "T-%04d  %s  %s", all[i].id, all[i].when.c_str(), all[i].category.c_str());
      ui.text(x + 14, ry + 8, b, on ? UI::INK : UI::WHITE);
      const size_t nl = all[i].body.find('\n');
      ui.text(x + 14, ry + 34, all[i].body.substr(0, nl).c_str(), on ? UI::INK : UI::SOFT, 0.9f);
    }
    if (all.empty()) ui.paragraph((int)x + 14, (int)y + 14, (int)lw - 28, "No tickets yet. Press F1 to report an issue.", UI::SOFT);
    ui.matter(rx, y, rw, h, UI::WELL, 0, 1, 17);
    ticketSelected = std::clamp(ticketSelected, 0, std::max(0, (int)all.size() - 1));
    if (!all.empty()) {
      const auto& t = all[ticketSelected];
      const float th = std::min(220.f, h * 0.46f);
      ticketThumb(ui, t.shot);
      if (ui.backTex[7]) ui.roundPicture(rx + 16, y + 16, rw - 32, th, 7, 0, 0, 1, 1, 1);
      float dy = y + th + 28;
      char b[240];
      snprintf(b, sizeof b, "T-%04d  %s  %s", t.id, t.when.c_str(), t.category.c_str());
      ui.text(rx + 16, dy, b, UI::WHITE, 1, 1.1f);
      dy += ui.lineH + 12;
      ui.text(rx + 16, dy, t.meta.c_str(), UI::SOFT, 0.9f);
      dy += ui.lineH + 14;
      ui.paragraph((int)(rx + 16), (int)dy, (int)(rw - 32), t.body.c_str(), UI::SOFT);
    } else ui.text(rx + 16, y + 16, "Every report keeps the picture you saw and what you wrote.", UI::SOFT);
    ui.pageEnd(p, scroll, "");
    ui.cx = p.left();
    ui.cy = p.y + p.h - 54;
    ticketReportBox_ = { p.left(), p.y + p.h - 54, 230, 40 };
    if (ui.button("Report an issue (F1)", true, 230, 40)) reportNow();
    if (ui.button("Open folder", false, 150, 40)) platform::openExternal(tickets::dir());
    back(ui, p);
  }

  int footer(UI& ui, const Layout& l, const char* place) {
    const Box b = footerTicketsBox(ui);
    const float y = b.y + (b.h - ui.lineH + 3) / 2.f;
    // the credit NVIDIA's DLSS licence asks for. It stands above the key where the window is too narrow for both
    const std::string credit = std::string(NEWS[0].title).substr(0, std::string(NEWS[0].title).find(':')) + "     NVIDIA DLSS by NVIDIA";
    ui.text((float)l.left, l.left + ui.textW(credit.c_str()) + 12 < b.x ? y : y - 34, credit.c_str(), UI::SOFT, 0.95f);
    if (plate(ui, b, 0x6001u, "Tickets (F1)")) return TICKETS_PAGE;
    if (*place) {
      const float x = (float)l.W - l.left - ui.textW(place);
      ui.sign(UI::PEAKS, x - 32, y - 4, UI::ACCENT);
      ui.text(x, y, place, UI::WHITE, 0.95f);
    }
    return NONE;
  }

  // the way back, in the lower corner of the rail
  void back(UI& ui, const UI::Page& p) {
    ui.cx = p.x + 20;
    ui.cy = p.y + p.h - 56;
    if (ui.button("Back (Esc)", false, p.rail - 28, 40, UI::BACK)) {
      page = NONE;
      screen = returnScreen;
      returnScreen = HOME;
    }
  }

  void news(UI& ui, const UI::Page& p) {
    // the versions are the tabs
    std::vector<int> from;
    for (int i = 0; i < (int)std::size(NEWS); i++)
      if (!NEWS[i].text) from.push_back(i);
    ui.pageBegin(p, NEWS[from[version]].title, scroll);
    ui.cy += 4;
    for (int i = from[version] + 1; i < (int)std::size(NEWS) && NEWS[i].text; i++) {
      ui.text((float)ui.cx, (float)ui.cy, NEWS[i].title, UI::ACCENT, 1, 1.1f);
      ui.cy += ui.high[UI::SUB] + 4;
      ui.words(NEWS[i].text, UI::mix(UI::SOFT, UI::WHITE, 0.6f));
      ui.cy += 16;
    }
    ui.pageEnd(p, scroll, "README.md, beside Play.bat, explains every key and power.");
    ui.cy = p.y + 24;
    for (int k = 0; k < (int)from.size(); k++) {
      ui.cx = p.x + 20;
      // the number alone: the rest is the heading of the page. Kept, for a tab is known by where its name lies
      static std::string names[32];
      std::string& name = names[k & 31];
      if (name.empty()) name = NEWS[from[k]].title, name.resize(std::min(name.size(), name.find(':')));
      if (ui.tab(name.c_str(), UI::NEWS, k == version, p.rail - 28, 40)) {
        version = k;
        scroll = 0;
      }
    }
    back(ui, p);
  }

  void settings(UI& ui, const UI::Page& p) {
    using S = Settings;
    S& s = set_;
    const S was = s;
    const auto& api = graphics::choice;
    const int runs = api.want ? api.want : api.now ? api.now : api.found;
    ui.pageBegin(p, S::PAGE[settingsPage], scroll);
    const bool now = settingsPage == S::PACKPAGE
                         ? (shaderpack::page(ui, runs == graphics::VULKAN), false)
                         : settingsRows(ui, s, settingsPage, 0, "DLSS by NVIDIA. It needs an RTX card; on others the first kind is used.");
    ui.pageEnd(p, scroll, "Point at a setting to read what it does. Changes are saved at once.");
    static constexpr int LIST[] = { S::PICTURE, S::PACKPAGE, S::DETAIL, S::DISTANCE, S::PHYSICS, S::LOOK, S::WEATHERPAGE, S::WORLDPAGE, S::CONTROLS, S::CHEATS };
    ui.cy = p.y + 24;
    const int tall = std::min(42, (p.h - 100) / (int)std::size(LIST) - 2);
    for (int k : LIST) {
      if (!shaderpack::available && k == S::PACKPAGE) continue;
      ui.cx = p.x + 20;
      if (ui.tab(S::PAGE[k], pageSign<UI>(k), k == settingsPage, p.rail - 28, tall)) {
        settingsPage = k;
        scroll = 0;
      }
    }
    uiIdle = ui.mDown;
    back(ui, p);
    if (now) {
      // your own choice stays
      if (s.graded(was) && s.on(S::AUTOPICK) == was.on(S::AUTOPICK)) s.v[S::AUTOPICK] = 0;
      s.dirty = true;
    }
  }
};
