// Black holes, tornadoes, earthquakes and the bubbles, for what the processor moves: the planks and stones of broken houses
// (wreck.inc). They also pull trees and houses apart. The card does the same to sand, water and loose bodies (powers() in
// shaders/powers.glsl): the formulas here are those. Part of struct Game (game.h).

// ---- global air-current weather events (blizzards, avalanches, sandstorms) ----
static sandbox::weather::WeatherEvents gWeatherEvents;
static bool gWeatherInit = false, gWeatherActive = false;
static double gWeatherTime = 0.0, gWeatherStamp = -1.0;
static uint64_t gWeatherAvalancheSeen = 0;

static sandbox::weather::Vec3 weatherVec(const planet::D3& d) { return { d.x, d.y, d.z }; }

static double weatherClamp01(double v) { return std::clamp(v, 0.0, 1.0); }

// Keeps the weather events in step with the global wind model at the player's site. Called from both the
// sandbox road hook and the survival wreck step; the sim-time stamp makes it run once per frame.
static void weatherEventsOn(Game& game, float dt) {
  (void)dt;
  if (planet::body || game.bubble || planet::columnWorld() || planet::foreign || !game.beach.live() ||
      game.surv && game.surv->inCave) {
    gWeatherActive = false;
    return;
  }
  const double stamp = game.beach.simTime;
  if (!gWeatherInit) {
    sandbox::weather::WeatherConfig cfg;
    cfg.wind.spinAxis = weatherVec(game.spinAxis());
    cfg.wind.radiusM = planet::R;
    cfg.wind.baseWindMps = 9.0;
    gWeatherEvents.reset(cfg, planet::worldSeed ^ 0x6a09e667ull);
    gWeatherInit = true;
    gWeatherStamp = stamp;
    gWeatherAvalancheSeen = 0;
  }
  if (stamp <= gWeatherStamp + 1e-7) return;
  const double h = std::clamp(stamp - gWeatherStamp, 0.0, 0.25);
  gWeatherStamp = stamp;
  gWeatherTime = stamp;
  if (!(h > 0.0)) return;

  const planet::D3 n = game.under();
  const double heightM = std::max(0.0, double(game.eye.y) + game.W.datum);
  const double g0 = game.groundAt(game.eye.x, game.eye.z);
  const double gx = (game.groundAt(game.eye.x + 1.0f, game.eye.z) - game.groundAt(game.eye.x - 1.0f, game.eye.z)) * 0.5;
  const double gz = (game.groundAt(game.eye.x, game.eye.z + 1.0f) - game.groundAt(game.eye.x, game.eye.z - 1.0f)) * 0.5;
  const sandbox::weather::Vec3 nv = weatherVec(n);
  sandbox::weather::Vec3 down = weatherVec(game.W.chart.X) * (-gx) + weatherVec(game.W.chart.Z) * (-gz);
  down = down - nv * sandbox::vehicle::dot(down, nv);
  const bool hasDown = sandbox::vehicle::lengthOf(down) > 1e-9;

  sandbox::weather::SiteConditions site;
  site.valid = true;
  site.groundY = double(g0) + game.W.datum;
  site.slopeDeg = std::atan(std::sqrt(gx * gx + gz * gz)) * 180.0 / 3.14159265358979323846;
  site.downslopePlanet = hasDown ? sandbox::vehicle::normalized(down) : sandbox::weather::Vec3{};
  const double temp = double(game.airTempC(n, heightM));
  site.temperatureC = temp;
  const planet::Clime cl = planet::clime(n);
  const double coldTemp = weatherClamp01((4.0 - temp) / 9.0);
  const double altitude = weatherClamp01((heightM - 150.0) / 750.0);
  site.cold = weatherClamp01(std::max(cl.cold, 0.75 * coldTemp * (0.35 + 0.65 * altitude)));
  site.desert = weatherClamp01(cl.desert);
  site.snowyMountain = site.cold > 0.28 && (heightM >= 180.0 || cl.cold > 0.5 || site.slopeDeg > 16.0);
  site.desertRegion = cl.desert > 0.35 && temp >= 8.0;

  const sandbox::PlanetAnchor viewer{ n.x, n.y, n.z, heightM };
  sandbox::AnalyticAdapter world(planet::body);
  gWeatherEvents.step(world, viewer, stamp, game.yearAngle(), h, &site);
  gWeatherActive = !gWeatherEvents.activeEvents().empty() || !gWeatherEvents.snowLobes().empty() ||
                   !gWeatherEvents.sandLobes().empty();

  // A newly released slab knocks down trees and buildings downslope of the player.
  if (gWeatherEvents.avalancheCount() > gWeatherAvalancheSeen) {
    gWeatherAvalancheSeen = gWeatherEvents.avalancheCount();
    const float fx = std::sin(game.yaw), fz = std::cos(game.yaw);
    const float px = game.eye.x + fx * 2.0f, pz = game.eye.z + fz * 2.0f;
    const Vec3 p{ px, game.groundAt(px, pz), pz };
    game.fellTrees(p, 4.0f);
    game.blastBuilt(p, 4.5f, 4.0f);
    for (int i = 0; i < 3; i++) game.start(Game::DUST, p, 2.6f, 1.4f, 3.2f);
  }

  // Sandstorm: visible blowing dust puffs around the player while the storm covers the site.
  const double sand = gWeatherEvents.eventIntensityAt(viewer, sandbox::weather::EventKind::Sandstorm);
  if (sand > 0.16 && game.fx.size() < 48) {
    for (int i = 0; i < 2; i++) {
      const float ang = Game::any(0.0f, 6.2831853f), rad = Game::any(2.0f, 9.0f);
      const float px = game.eye.x + std::cos(ang) * rad, pz = game.eye.z + std::sin(ang) * rad;
      game.start(Game::DUST, { px, game.groundAt(px, pz) + 0.15f, pz }, 1.6f + float(sand), float(sand), 2.4f);
    }
  }
}

// Local global-model wind speed (m/s) for the water query and other frame hooks.
static double weatherWindSpeedAt(const Game& game, const planet::D3& n) {
  if (!gWeatherInit) return 0.0;
  const sandbox::weather::WindSample ws = gWeatherEvents.windAt(weatherVec(n), gWeatherTime);
  return ws.valid ? ws.speedMps : 0.0;
}

// the wind inside a tornado
static Vec3 twisterWind(Vec3 A, float R, float S, Vec3 p) {
  const float dx = A.x - p.x, dz = A.z - p.z, y = p.y - A.y, H = 4.5f * R, l = std::max(std::hypot(dx, dz), 0.05f);
  if (y < -2 || y > H || l > 2.4f * R) return {};
  const float core = R * (0.16f + 0.34f * std::max(y, 0.f) / H), q = l / core, round_ = S * (q < 1 ? q : 1 / q), ux = dx / l, uz = dz / l,
              in_ = S * 0.45f * (float)planet::step(0.8, 1.6, q) * (float)planet::step(0.6 * H, 0.0, y);
  return { -uz * round_ + ux * in_, S * 0.75f * std::exp(-0.18f * q * q) * (float)planet::step(H, 0.7 * H, y), ux * round_ + uz * in_ };
}

bool Game::fieldsOn() const {
  if (gWeatherActive) return true;
  if (tractor) return true;
  for (const Effect& e : fx)
    if (e.age >= 0 && (e.kind <= SHIELD || e.kind == GEYSER || e.kind == QUAKE || e.kind == PUSH)) return true;
  return false;
}

// What pushes a loose thing at p that moves with v. light: 1 for dust, less for heavy things. fall: what is left of gravity.
// inside: it is in a black hole and gone
Vec3 Game::fieldAt(Vec3 p, Vec3 v, float light, float& fall, bool& inside) const {
  Vec3 a{};
  auto pull = [&](Vec3 to) {
    const Vec3 d = add(to, p, -1);
    if (leng(d) > 13) return;
    a = add(add(a, d, 34 * std::min(1.f, 2 * light + 0.15f)), v, -7);
    fall = 0;
  };
  if (tractor) pull(add(eye, fwd(), 4.2f));
  for (const Effect& e : fx) {
    if (e.age < 0) continue;
    const Vec3 d = add(e.p, p, -1);
    const float R = e.R, S = e.S, l = std::max(leng(d), 0.02f);
    if (l > 12 * R + 4) continue;
    switch (e.kind) {
      case HOLE: {
        if (l < 0.45f * R) inside = true;
        if (l > 8 * R) break;
        const Vec3 u = add({}, d, 1 / l), side = cross({ 0.15f, 1, 0.1f }, u);
        const float g = std::min(S * R * R / (l * l + 0.05f * R * R), 160.f) * (float)planet::step(8.0 * R, 5.0 * R, l);
        a = add(add(a, u, g), side, 0.45f * g / std::max(leng(side), 1e-3f));
        a = add(a, v, -1.2f * (float)planet::step(2.5 * R, R, l));
        fall *= (float)planet::step(R, 4.0 * R, l);
        break;
      }
      case TORNADO: {
        const Vec3 w = twisterWind(e.p, R, S, p);
        if (dot3(w, w) > 0.01f) a = add(a, add(w, v, -1), 0.35f + 4.65f * light);
        break;
      }
      case FLOATS:
        if (l < R) fall = 0, a = add(add(a, { 0, 0.22f, 0 }), v, -0.25f);
        break;
      case FLIPPED:
        if (l < R) fall = -1;
        break;
      case SHIELD:
        if (l < R + 0.3f && l > 0.45f * R) a = add(a, d, -std::max(0.f, 90 + 60 * dot3(v, d) / l) / l);
        break;
      case QUAKE:
        if (l < R && p.y - groundAt(p.x, p.z) < 0.6f)
          a = add(a, { any(-0.75f, 0.75f) * S, any(-0.3f, 1.9f) * S, any(-0.75f, 0.75f) * S },
                  (float)planet::step(0.0, 0.4, e.age) * (float)planet::step(e.life, e.life - 1.0, e.age));
        break;
      case PUSH:
        if (l < R && -dot3(d, e.c) > 0.55f * l)
          a = add(a, add(add(e.c, d, -0.35f / l), { 0, 0.15f, 0 }), S * (1 - l / R) * std::max(light, 0.12f));
        break;
      case GEYSER:
        if (std::hypot(d.x, d.z) < 0.8f * R && d.y < 0.5f && d.y > -S * S / 22)
          a = add(a, { 2 * d.x, 34 * std::max(light, 0.3f), 2 * d.z });
        break;
    }
  }
  // Weather-event wind drag on loose parts, always from the global air-current model.
  if (gWeatherActive && gWeatherInit) {
    const planet::D3 n = W.chart.dir(p.x, p.z);
    const sandbox::PlanetAnchor aa{ n.x, n.y, n.z, double(p.y) + W.datum };
    const sandbox::weather::WindSample ws = gWeatherEvents.windAt(weatherVec(n), gWeatherTime);
    if (ws.valid) {
      const double sand = gWeatherEvents.eventIntensityAt(aa, sandbox::weather::EventKind::Sandstorm);
      const double bliz = gWeatherEvents.eventIntensityAt(aa, sandbox::weather::EventKind::Blizzard);
      if (sand > 0.04 || bliz > 0.04) {
        const planet::D3 w{ ws.windPlanet.x, ws.windPlanet.y, ws.windPlanet.z };
        const Vec3 localWind{ float(planet::dot(w, W.chart.X)), float(planet::dot(w, n)), float(planet::dot(w, W.chart.Z)) };
        const float coupling = float((0.42 * sand + 0.18 * bliz) * std::max(0.15, double(light)));
        a = add(a, add(localWind, v, -1), coupling);
      }
    }
  }
  return a;
}

// Three times a second they take what stands: the houses near them go to parts, which then fly in the wind above, and trees fall
void Game::ravage(float t) {
  if ((ravageIn -= t) > 0 || t <= 0 || planet::body || bubble || surv && surv->inCave) return;
  ravageIn = 0.3f;
  float hum = 0;
  for (size_t i = 0; i < fx.size(); i++) {
    const Effect e = fx[i];  // a copy: what breaks may start effects of its own
    if (e.age < 0) continue;
    const float near_ = 1 / (1 + 0.06f * leng(add(e.p, eye, -1)));
    if (e.kind == TORNADO) {
      hum = std::max(hum, 0.45f * near_);
      fellTrees(e.p, 0.5f * e.R);
      blastBuilt(e.p, 0.75f * e.R, 3);
    } else if (e.kind == HOLE) {  // it eats its way outwards
      const float far_ = e.R * std::min(5.5f, 1.5f + 0.4f * e.age);
      hum = std::max(hum, 0.35f * near_);
      fellTrees(e.p, 0.6f * far_);
      blastBuilt(e.p, far_, 1.5f);
    } else if (e.kind == QUAKE) {
      const float a = any(0, 6.283f), r = e.R * std::sqrt(any(0, 1)), x = e.p.x + r * std::cos(a), z = e.p.z + r * std::sin(a);
      fellTrees({ x, groundAt(x, z), z }, 1.6f);
      if (surv && !surv->pieces.empty()) {  // one part of a house gives way, and what hung on it follows
        Vec3 at;
        float turn;
        const Survival::Piece& o = surv->pieces[rand() % surv->pieces.size()];
        pieceAt(surv->houses[o.house], o, at, turn);
        if (std::hypot(at.x - e.p.x, at.z - e.p.z) < e.R) blastBuilt(add(at, { 0, boxOf(o.shape).mid, 0 }), 0.35f, 1);
      }
    }
  }
  if (hum > 0.03f) sound.hiss = hum * loud();
}

// a blast sets off the cans round it, one after the other as it gets there, and any bomb that still waits
void Game::chain(Vec3 p, float power_) {
  if (power_ < 0.6f || plays()) return;
  const float R = 2.4f * std::pow(power_, 0.6f) + 0.3f;
  for (int i = 0; i < Beach::BODIES; i++) {
    const float* b = beach.stateAt(32 + i);
    if (b[3] < 0.5f) continue;
    const float d = std::hypot(b[0] - p.x, std::hypot(b[1] - p.y, b[2] - p.z));
    if (d > R) continue;
    const double at = beach.simTime + 0.05 + d / 16;
    auto it = std::find_if(fuses.begin(), fuses.end(), [&](const Fuse& f) { return f.slot == i; });
    if (it != fuses.end()) it->at = std::min(it->at, at);
    else if ((int)b[3] == 4) fuses.push_back({ i, 0, at, 0.9f });
  }
}
