// What is written over the picture while you play: the panels of the editor, the words on screen, and where the other body is.
// Part of struct Game (game.h).

void Game::panels() {
  if (const float s = UI::scaleFor(ctx.box.width, ctx.box.height, set_[Settings::UISIZE]); s != ui.scale && !ui.mDown) {
    ui.scale = s;
    HDC dc = GetDC(hwnd);
    beach.letters(ui.raster(dc));
    ReleaseDC(hwnd, dc);
  }
  ui.begin(ctx.box.width, ctx.box.height);
  const int W = ui.wide(), H = ui.tall();
  if (plain) return;
  const bool crafts = surv && menuOpen && menuPage == Settings::POWERPAGE;
  if (surv) craftPictures();
  if (set_.on(Settings::SHOWFPS) || menuOpen && !crafts) {
    char t[64];
    snprintf(t, sizeof t, "%.0f fps", fps);
    const float x = W - ui.textW(t) - 20.f, y = float(editing ? 60 : 8);
    ui.chip(x, y, ui.textW(t) + 14.f, ui.lineH + 6.f, 0.6f);
    ui.text(x + 7, y + 3, t, 0.75f, 1.0f, 0.85f);
  }
  if (menuOpen) {
    if (crafts) craftScreen(W, H);
    else craft_.page = menuPage, menu(W, H);
    return;
  }
  if (!filmer.on && saidFilm <= 0 && scan.saidFor > 0) {
    const float x = (W - ui.textW(scan.said.c_str())) / 2.f, y = ui.lineH + 22.f;
    ui.chip(x - 10, y, ui.textW(scan.said.c_str()) + 20.f, ui.lineH + 8.f, 0.7f);
    ui.text(x, y + 4, scan.said.c_str(), 1, 0.95f, 0.92f);
  }
  if (filmer.on && !set_.on(Settings::RECWORDS) || saidFilm > 0) {  // only on your screen, not in the film
    char t[200];
    if (filmer.on) snprintf(t, sizeof t, "REC  %.1f s of film   F9 = stop", filmer.seconds());
    else snprintf(t, sizeof t, "%s", filmer.said().c_str());
    const float x = (W - ui.textW(t)) / 2.f, y = ui.lineH + 22.f;
    ui.chip(x - 22, y, ui.textW(t) + 32.f, ui.lineH + 8.f, 0.7f);
    if (filmer.on) ui.rect(x - 14, y + ui.lineH / 2.f, 8, 8, 0.95f, 0.15f, 0.12f, 1);
    ui.text(x, y + 4, t, 1, 0.95f, 0.92f);
  }
  if (dive.on && !menuOpen) {
    diveWords(W, H);
    return;
  }
  if (!editing && (in.look || testing)) {  // a small crosshair, brighter over something you can take
    const float *t = beach.stateAt(10), *w = beach.stateAt(9);
    const bool can = !shovel && !held && t[3] < 3.6f, wet = can && w[3] > 0;
    const float x = std::floor(W / 2.f), y = std::floor(H / 2.f), a = can ? 0.95f : 0.50f, r = wet ? 0.55f : 1.f,
                g = wet ? 0.88f : 1.f;
    if (!held) {
      const float L[5][4] = { { -1, -1, 2, 2 }, { -8, -1, 4, 2 }, { 4, -1, 4, 2 }, { -1, -8, 2, 4 }, { -1, 4, 2, 4 } };
      for (int k = 0; k < (can ? 5 : 1); k++)
        ui.rect(x + L[k][0] - 1, y + L[k][1] - 1, L[k][2] + 2, L[k][3] + 2, 0, 0, 0, 0.35f * a);
      for (int k = 0; k < (can ? 5 : 1); k++) ui.rect(x + L[k][0], y + L[k][1], L[k][2], L[k][3], r, g, 1, a);
    } else if (hasStick()) {
      const char* s = "Hold LMB and aim at dry ground to trace   E put stick down";
      ui.chip(6, H - ui.lineH - 12.f, ui.textW(s) + 12.f, ui.lineH + 8.f, 0.55f);
      ui.text(12, H - ui.lineH - 8.f, s, 1, 0.94f, 0.80f);
      ui.rect(x - 2, y - 2, 4, 4, 0, 0, 0, 0.5f);
      ui.rect(x - 1, y - 1, 2, 2, 1, 1, 1, 0.8f);
    } else if (clickHold && !shovel) {
      const char* s = beach.stateAt(2)[3] >= 8                  ? "Hold RMB = pour   Let go = put down"
                      : morphPickup && beach.stateAt(2)[3] == 7 ? "Wheel: flatten / stretch   Release: drop   RMB: throw"
                      : in.loose ? "Drag an end of it as far as you like   Wheel: nearer or further   Alt: mouse back"
                      : keepOrb  ? "Click = drop   RMB = throw   Alt = pull it longer"
                                 : "Let go = drop   RMB = throw   Alt = pull it out long with the mouse";
      ui.text(W / 2.f - ui.textW(s) / 2.f, H - 2.f * ui.lineH - 18.f, s, 1, 1, 1, 0.8f);
    }
  }
  if (note > 0 && !editing) {
    char t[120];
    snprintf(t, sizeof t, "Picture: %s   drawn at %u x %u, shown at %u x %u   %.0f fps   U = next", Picture::NAME[picture.mode],
             ctx.low.width, ctx.low.height, ctx.size.width, ctx.size.height, fps);
    const float x = W - ui.textW(t) - 20.f, y = set_.on(Settings::SHOWFPS) ? 8.f + ui.lineH + 10 : 8.f;
    ui.chip(x, y, ui.textW(t) + 14.f, ui.lineH + 8.f, 0.7f);
    ui.text(x + 7, y + 4, t, 0.9f, 0.96f, 1.0f);
  }
  if (!editing) {
    char t[240];
    const double alt = eye.y + this->W.datum - (planet::body ? std::max(0.0, planet::height(under(), true)) : 0),
                 v = std::sqrt(vel.x * vel.x + vel.y * vel.y + vel.z * vel.z);
    static constexpr const char* AT[planet::BODIES] = { "", "Moon   ", "Rime   ", "Ember   " };
    const char* at = AT[planet::body];
    char how[32];
    if (alt > 2000) snprintf(how, sizeof how, "%.1f km up", alt / 1000);
    else snprintf(how, sizeof how, "%.0f m up", alt);
    char go[32];
    if (v > 2000) snprintf(go, sizeof go, "%.1f km/s", v / 1000);
    else snprintf(go, sizeof go, "%.0f m/s", v);
    if (bubble) snprintf(t, sizeof t, "%s%s   no gravity   WASD, Space, Ctrl: float   Shift faster   F: fly on", at, how);
    else if (!fly) snprintf(t, sizeof t, "%sGravity %.2f m/s2   Space: jump   Space again in the air: fly", at, grav());
    else if (inSpace)
      snprintf(t, sizeof t, "%s%s   %s   speed x%.1f (wheel)   WASD fly   Space / Ctrl up, down   Q / E roll   Shift faster", at,
               how, go, pace);
    else
      snprintf(t, sizeof t, "%s%s   %s   speed x%.1f (wheel)   WASD fly   Space / Ctrl up, down   Shift faster   F land", at, how,
               go, pace);
    if (fly || !surv && (hint > 0 || planet::body)) {
      ui.chip(6, 8, ui.textW(t) + 14.f, ui.lineH + 8.f, 0.6f);
      ui.text(13, 12, t, 0.9f, 0.96f, 1.0f);
    }
  }
  if (!editing && saidSky > 0) {
    char t[120];
    snprintf(t, sizeof t, "Weather: %s   wind %.0f m/s   K = next", Settings::SKIES[(int)set_[Settings::WEATHER]], windy());
    ui.chip(6, 14.f + ui.lineH + 8, ui.textW(t) + 14.f, ui.lineH + 8.f, 0.6f);
    ui.text(13, 18.f + ui.lineH + 8, t, 0.9f, 0.96f, 1.0f);
  }
  if (!editing && inSpace) marker(W, H);
  if (sandboxOn && sandboxReady && !surv && !editing) sandboxHudWords(W, H);
  if (surv && !editing) {
    survivalWords(W, H);
    if (!in.look && !testing) {
      const char* s = "Click to play   (Tab = make things, Esc = settings)";
      ui.chip(W / 2.f - ui.textW(s) / 2.f - 10, H / 2.f + 25, ui.textW(s) + 20.f, ui.lineH + 9.f, 0.7f);
      ui.text(W / 2.f - ui.textW(s) / 2.f, H / 2.f + 30, s, 1, 1, 1);
    }
    return;
  }
  if (!editing) powerPanels(W, H);
  if (!editing) {
    if (crouching()) {
      ui.chip(6, H - 2.0f * ui.lineH - 24, 72, ui.lineH + 6, 0.77f);
      ui.text(13, H - 2.0f * ui.lineH - 21, "CROUCH", 0.77f, 0.94f, 0.86f);
    }
    const float* disc = beach.stateAt(8);
    const int result = (int)disc[0];
    if (result == 2 && (discBest < 0.f || disc[1] < discBest)) discBest = disc[1];
    discStatus = result;

    const char* s =
        shovel ? (load > 0 ? "LMB tip the sand out   RMB fling it   E put the shovel down"
                           : "LMB scoop sand   E put the shovel down")
               : "LMB take clump   Shift+LMB + wheel reshape   RMB pile   E pick up   Ctrl crouch   Delete editor   Esc settings";
    const float a = std::clamp(hint, 0.f, 1.f);
    if (a > 0 && !hasStick()) {
      ui.chip(6, H - ui.lineH - 12.f, ui.textW(s) + 12.f, ui.lineH + 8.f, 0.45f * a);
      ui.text(12, H - ui.lineH - 8.f, s, 1, 1, 1, a);
    }
    if (!in.look && !testing) {
      s = "Click to play   (Delete = editor, Esc = settings)";
      ui.chip(W / 2.f - ui.textW(s) / 2.f - 10, H / 2.f + 25, ui.textW(s) + 20.f, ui.lineH + 9.f, 0.7f);
      ui.text(W / 2.f - ui.textW(s) / 2.f, H / 2.f + 30, s, 1, 1, 1);
    }
    return;
  }
  const int chosen = (int)beach.stateAt(2)[2];
  const UI::Workbench pane{ W, H };
  const int wasPage = editorPage;
  ui.editorShell(pane, "PLANET EDITOR", "Shoreline tools  /  RMB-drag to look", editorPage);
  if (editorPage != wasPage) {
    place = 0;
    painting = false;
  }
  ui.cx = W - 334;
  ui.cy = 9;
  if (ui.button("Main menu", false, 84)) wantMenu = true;
  if (ui.button("Screenshot", false, 94)) shot = docs + L"\\planet_screenshot.png";
  if (ui.button("Play (Delete)", true, 134)) {
    setEdit(false);
    return;
  }
  static const char* titles[] = { "INSPECTOR", "PROP LIBRARY", "GROUND SCULPT", "SEA & LIGHT" };
  ui.editorDock(pane, titles[editorPage], editorOffsets[editorPage]);
  if (editorPage == 1 && ui.header("Add things", openAdd)) {
    ui.label("Spawn: puts one in front of you.");
    ui.label("Place: then click the ground.");
    for (int t : { 5, 4, 3, 2, 1, 8, 9 }) {
      ui.cx = ui.cx0();
      ui.text((float)ui.cx, ui.cy + 4.f, NAME[t], 0.86f, 0.89f, 0.93f);
      ui.cx = ui.cx0() + ui.cw - 132;
      if (ui.button("Place", place == t + 2, 62)) place = place == t + 2 ? 0 : t + 2;
      if (ui.button("Spawn", true, 62)) {
        Vec3 d = fwd();
        put(t, { eye.x + d.x * 1.6f, eye.y + d.y * 1.6f, eye.z + d.z * 1.6f });
      }
      ui.newline();
    }
    ui.cx = ui.cx0();
    ui.sliderF("Rock size (m)", sizes[1], 0.04f, 0.6f);
    ui.sliderF("Ball size (m)", sizes[2], 0.05f, 0.6f);
    ui.sliderF("Crate size (m)", sizes[3], 0.08f, 0.6f);
    if (ui.button("Remove all added", false)) order(6);
    ui.newline();
  }
  if (editorPage == 2 && ui.header("Brush tools", openScene)) {
    if (ui.button("Dig", place == 1)) place = 1;
    if (ui.button("Pile", place == 2)) place = 2;
    if (ui.button("Pull", place == PULL)) place = PULL;
    if (ui.button("Select", place == 0)) place = 0;
    ui.newline();
    ui.label("Pile up:");
    for (int k = 0; k < 5; k++)
      if (ui.button(STUFF[k], stuff == k)) {
        stuff = k;
        place = 2;
      }
    ui.newline();
    ui.sliderF("Brush (m)", brush, 0.1f, 2.5f);
    ui.label(place == PULL ? "Take the ground with LMB and drag it." : "Hold LMB to shape the ground.");
  }
  if (editorPage == 0 && ui.header("Selected prop", openInsp)) {
    if (!chosen) ui.label("LMB something on the beach to select it.");
    else {
      const float* b = beach.stateAt(6);
      ui.label(NAME[std::clamp((int)b[0], 0, 10)], 0.92f, 0.96f, 1.0f);
      ui.labelf("Mass      %.2f kg", b[1]);
      ui.labelf("Speed     %.1f m/s", b[2]);
      ui.labelf("Height    %.0f cm", b[3] * 200);
      if (ui.button("Bigger", false)) order(7, 1.15f);
      if (ui.button("Smaller", false)) order(7, 1 / 1.15f);
      if (ui.button("Lift 1 m", false)) order(8);
      if (ui.button("Delete")) order(5);
      ui.newline();
    }
  }
  if (editorPage == 3 && ui.header("Sea and time", openSea)) {
    ui.sliderF("Wave height", waves, 0, 2);
    ui.sliderF("Speed of time", speedOfTime, 0, 1);
    ui.checkbox("Sand soaks up water", soak);
    if (ui.button("Big wave (G)")) {
      bigWave = (float)beach.simTime;
      waveHigh = 1;
    }
    if (ui.button("Reset the land", false)) reset = true;
    ui.newline();
  }
  if (editorPage == 3 && ui.header("Picture", openPicture)) {
    for (int k = 0; k < Picture::N; k++) {
      if (k == 3) ui.newline();
      if (ui.button(Picture::NAME[k], picture.mode == k, 84)) picture.set(k);
    }
    ui.newline();
    ui.labelf("Drawn at %u x %u", ctx.low.width, ctx.low.height);
    ui.sliderF("Sharpness", picture.sharpen, 0, 1.5f);
  }
  if (editorPage == 3 && ui.header("Light and sound", openLook)) {
    ui.sliderF("Sun", sunAngle, -0.05f, 3.19f);
    ui.sliderF("Brightness", exposure, 0.3f, 2.5f);
    bool on = !mute;
    ui.checkbox("Sound (N)", on);
    mute = !on;
  }
  ui.editorDockEnd(pane, editorOffsets[editorPage]);
  char timing[140];
  snprintf(timing, sizeof timing, "FRAME  %.1f ms   |   SIM  %.1f ms   |   DRAW  %.1f ms   |   %.0f FPS",
           fps > 0 ? 1000 / fps : 0, ctx.ms[1], ctx.ms[3], fps);
  ui.editorFooter(pane, timing,
                  editorBlob      ? "Blob: LMB move   Shift+LMB rotate   Wheel shape   E drop"
                  : place == PULL ? "Hold LMB on the ground and drag: up, down or sideways   Wheel how wide"
                  : place == 0    ? "LMB drag   Wheel distance   RMB look"
                  : place < 3     ? "Hold LMB to sculpt   Wheel brush size"
                                  : "LMB on the sand to place the selected prop");
}

// in space: where the other body is, with its distance; at the edge of the picture if it is out of sight
void Game::marker(int w, int h) {
  const double far_ = std::sqrt(planet::dot(other(), other())) - planet::RB[planet::partner()];
  const planet::D3 o = planet::unit(other()), n = under();
  planet::D3 cx, cz;
  W.chart.axes(n, cx, cz);
  const Vec3 d{ (float)planet::dot(o, cx), (float)planet::dot(o, n), (float)planet::dot(o, cz) }, F = fwd(), R = right(),
                                                                                                  U = cross(R, F);
  auto on = [&](Vec3 a) { return a.x * d.x + a.y * d.y + a.z * d.z; };
  const float T = tan_(), z = on(F);
  float x = on(R) / T * h / w, y = on(U) / T;
  const bool seen_ = z > 0.01f && std::fabs(x / z) < 0.96f && std::fabs(y / z) < 0.92f;
  if (seen_) {
    x /= z;
    y /= z;
  } else {
    const float m = std::max(std::fabs(x) / 0.92f, std::fabs(y) / 0.86f) + 1e-6f;
    x /= m;
    y /= m;
  }
  char t[64];
  snprintf(t, sizeof t, "%s%s  %.0f km", planet::body ? "Planet" : "Moon", gone() ? " (in pieces)" : "", far_ / 1000);
  const float r = std::asin(std::min(1.0, planet::RB[planet::partner()] / (far_ + 1))) / T * h * 0.5f, px = (x + 1) * 0.5f * w,
              py = (1 - y) * 0.5f * h, tw = (float)ui.textW(t);
  if (seen_ && r > h * 0.3f) return;
  const float tx = std::clamp(px - tw / 2, 8.f, w - tw - 8),
              ty = std::clamp(py + (seen_ ? r + 8 : 0), 40.f, (float)h - ui.lineH - 8);
  ui.chip(tx - 6, ty - 3, tw + 12, ui.lineH + 6.f, 0.55f);
  ui.text(tx, ty, t, 0.9f, 0.96f, 1.0f);
}
