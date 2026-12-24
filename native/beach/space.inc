// Far out, where there is no up: flying there, where the moon and the planet are, and going from one to the other. Part of struct
// Game (game.h).

Vec3 Game::right() const {
  const Vec3 a{ -std::cos(yaw), 0, std::sin(yaw) };
  if (roll == 0) return a;
  const Vec3 u = cross(a, fwd());
  const float c = std::cos(roll), s = std::sin(roll);
  return { a.x * c + u.x * s, a.y * c + u.y * s, a.z * c + u.z * s };
}

bool Game::deep() const {
  if (!fly || editing) return false;
  if (bubble) return true;
  if (beach.live()) return false;
  static constexpr double UP[planet::BODIES] = { 20000, 7000, 4500, 4500 };
  return eye.y + W.datum > UP[planet::body];
}

// the moon keeps about 105 degrees from the sun: up at night, more than half of it lit, and seen from there the planet is a
// wide crescent
planet::D3 Game::moonWay() const {
  const double t = 0.45, a = sunAngle;
  const planet::D3 s{ -std::cos(a) * std::cos(t), std::sin(a), std::cos(a) * std::sin(t) },
      side = planet::unit({ std::sin(t) + 0.2, 0.12, std::cos(t) }),
      m = planet::unit(s * -0.26 + side * 0.94 + planet::D3{ 0, 0.25, 0 });
  return planet::unit(home[0] * m.x + home[1] * m.y + home[2] * m.z);
}

Game::Frame3 Game::frame3() const {
  const planet::D3 n = under();
  planet::D3 cx, cz;
  W.chart.axes(n, cx, cz);
  auto out = [&](Vec3 a) { return cx * a.x + n * a.y + cz * a.z; };
  const Vec3 f = fwd(), r = right();
  return { out(f), out(cross(r, f)), out(r), out(vel) };
}

void Game::settle(planet::D3 p, const Frame3& q) {  // stand at p, looking along q.F with q.U up
  const double l = std::sqrt(planet::dot(p, p));
  const planet::D3 n = p * (1 / l);
  double x, z;
  if (planet::dot(n, W.chart.N) < 0.5) W.chart = planet::Chart::of(n);
  W.chart.at(n, x, z);
  eye = { (float)x, float(l - planet::R - W.datum), (float)z };
  planet::D3 cx, cz;
  const planet::D3 m = under();
  W.chart.axes(m, cx, cz);
  auto in_ = [&](planet::D3 a) { return Vec3{ (float)planet::dot(a, cx), (float)planet::dot(a, m), (float)planet::dot(a, cz) }; };
  const Vec3 f = in_(q.F), u = in_(q.U);
  vel = in_(q.V);
  pitch = std::asin(std::clamp(f.y, -1.f, 1.f));
  yaw = std::atan2(f.x, f.z);
  const Vec3 r0{ -std::cos(yaw), 0, std::sin(yaw) }, u0 = cross(r0, fwd());
  roll = std::atan2(-(u.x * r0.x + u.y * r0.y + u.z * r0.z), u.x * u0.x + u.y * u0.y + u.z * u0.z);
}

void Game::spaceMove(float dt, float f, float r) {
  using planet::D3;
  Frame3 q = frame3();
  auto turn = [](D3& a, D3& b, double t) {
    const double c = std::cos(t), s = std::sin(t);
    const D3 x = a * c + b * s;
    b = b * c - a * s;
    a = x;
  };
  turn(q.F, q.R, turnX);
  turn(q.F, q.U, turnY);
  turn(q.U, q.R, ((bubble ? 0.f : float(in.key['E'])) - float(in.key['Q'])) * 1.1 * dt);
  q.F = planet::unit(q.F);
  q.R = planet::unit(q.R - q.F * planet::dot(q.R, q.F));
  q.U = planet::cross(q.R, q.F);
  if (bubble) {  // slowly, in metres of the small piece of world that is open here
    settle(standAt(), q);
    const Vec3 F = fwd(), R = right(), U = cross(R, F);
    const float sp = in.key[VK_SHIFT] ? 14.f : 4.f, up = float(in.key[VK_SPACE]) - float(in.key[VK_CONTROL]);
    const Vec3 to{ (F.x * f + R.x * r + U.x * up) * sp, (F.y * f + R.y * r + U.y * up) * sp,
                   (F.z * f + R.z * r + U.z * up) * sp };
    vel = mix(vel, to, 1 - std::exp(-dt * 3.5f));
    eye = add(eye, vel, dt);
    return;
  }
  const D3 p = standAt();
  static constexpr double GROUND[planet::BODIES] = { 0, 2500, 900, 900 };  // land may stand as high as this
  double near_ = std::sqrt(planet::dot(p, p)) - planet::R - GROUND[planet::body];
  for (int b = 0; b < planet::BODIES; b++) {
    const D3 o = wayTo(b);
    if (b != planet::body) near_ = std::min(near_, std::sqrt(planet::dot(o, o)) - planet::RB[b] - GROUND[b]);
  }
  near_ = std::max(near_, 50.0);
  const double most = 0.4 * near_ / std::max(dt, 1e-3f),
               sp = std::min(std::clamp(0.8 * near_, 100.0, 120000.0) * pace * (in.key[VK_SHIFT] ? 3 : 1), most);
  const D3 want = (q.F * f + q.R * r + q.U * (double(in.key[VK_SPACE]) - double(in.key[VK_CONTROL]))) * sp;
  q.V = q.V + (want - q.V) * (1 - std::exp(-dt * 3.5));
  if (const double v = std::sqrt(planet::dot(q.V, q.V)); v > most) q.V = q.V * (most / v);
  settle(p + q.V * dt, q);
}

// over to another body when you are near it. Where you look and how fast you go stay the same
void Game::nextBody() {
  if (beach.live()) return;
  int to = -1;
  if (planet::body) to = eye.y + W.datum < 450000 ? -1 : 0;
  for (int b = 1; b < planet::BODIES && !planet::body; b++) {
    const planet::D3 o = wayTo(b);
    if (std::sqrt(planet::dot(o, o)) - planet::RB[b] < 400000) to = b;
  }
  if (to < 0 || lost[to].on) return;
  const planet::D3 o = wayTo(to);
  const Frame3 q = frame3();
  goTo(to);
  settle(o * -1.0, q);
}

void Game::goTo(int b) {  // the numbers of that body; the caller says where you stand
  if (b == planet::body) return;
  if (beach.world && beach.live()) closeWindow();
  planet::toBody(b);
  W.fallsAt = { 9, 9, 9 };
  W.datum = 0;
  leanR = 0;
  W.chart = planet::Chart::of({ 0, 1, 0 });
  tooled = false;
  hadFrame = hadWorld = false;
  beach.sunDone = { 9, 9, 9 };
  W.voxOld = true;
  beach.altDone = -1e9f;  // the air is another one
  beach.turned = true;
  moonTurn = true;
  jobs.clear();
  bubble = false;
}

// ---- the page Worlds of the Esc menu
void Game::travel(int b) {
  using planet::D3;
  for (Lost& l : lost) l = {};
  if (b == planet::body && b == 0) {
    startPlanet();
    return;
  }
  goTo(b);
  roll = 0;
  airborne = false;
  sunAngle = b == 3 ? 0.20f : 0.42f;
  if (b == 0) {
    startPlanet();
    return;
  }
  // the place to begin with: where the sun stands well, a wide view from a hillside
  const float a = sunAngle, t = 0.45f;
  const D3 sun =
      planet::unit(home[0] * (-std::cos(a) * std::cos(t)) + home[1] * std::sin(a) + home[2] * (std::cos(a) * std::sin(t)));
  D3 best = home[1], look = home[0];
  if (b >= 2) {
    double score = -1e9;
    planet::above = 0;
    for (int i = 0; i < 420; i++) {
      const double r = 0.42 * std::sqrt((i + 0.5) / 420), w = i * 2.39996;
      const D3 n = planet::unit(home[1] + home[0] * (r * std::cos(w)) + home[2] * (r * std::sin(w)));
      const planet::Column c = planet::Column::of(n);
      const planet::vox::VoxCol v = c.land();
      if (v.hi > 0 || v.mat != (b == 2 ? planet::vox::M_SNOW : planet::vox::M_ASH)) continue;
      for (int k = 0; k < 8; k++) {
        const double y = k * 0.7854;
        const D3 d = planet::unit(home[0] * std::cos(y) + home[2] * std::sin(y));
        double see = 0, sky_ = -1;
        int kinds = 0;
        for (double m : { 5., 12., 30., 70., 150., 300., 600., 1100., 1800. }) {
          const planet::vox::VoxCol q = planet::Column::of(planet::unit(n + d * (m / planet::R))).land(m > 200 ? 3 : 0);
          const double e = (std::max(q.h, q.hi) - v.h - 1.7) / m;
          kinds |= 1 << q.mat | (q.hi > 0 ? 1 << (q.over == planet::vox::M_PINE ? 14 : 15) : 0);
          if (m < 40 && e > 0.02) see -= 3;
          sky_ = std::max(sky_, e);
        }
        for (int q = kinds; q; q &= q - 1) see += 1;
        see += 4 * std::min(sky_, 0.35) - 0.8 * std::fabs(planet::dot(d, sun));
        if (kinds & 1 << (b == 2 ? planet::vox::M_LAKE : planet::vox::M_LAVA)) see += 2;
        if (see > score) {
          score = see;
          best = n;
          look = d;
        }
      }
    }
  }
  placeOn(best, look, 1.6);
  pitch = -0.02f;
}

void Game::travelPage() {
  static constexpr const char* WHAT[planet::BODIES] = { "Sea, forests, deserts, mountains",
                                                        "Dust, craters, a sixth of the weight",
                                                        "A world of cubes: ice and snow, pines, floating land",
                                                        "A world of cubes: lava, ash, volcanoes, basalt" };
  ui.words("Four worlds hang in the same sky. Fly to one yourself (F, then up and out), or go at once:");
  ui.cy += 8;
  for (int b = 0; b < planet::BODIES; b++) {
    char n[24];
    snprintf(n, sizeof n, "%c%s", toupper(planet::NAME[b][0]), planet::NAME[b] + 1);
    const float x = (float)ui.cx, y = (float)ui.cy, w = (float)ui.cw, h = 74;
    const bool here = ui.over(x, y, w, h), now = b == planet::body;
    static constexpr UI::Col SKIN[planet::BODIES] = {
      { 0.30f, 0.62f, 0.72f }, { 0.72f, 0.71f, 0.68f }, { 0.76f, 0.90f, 0.96f }, { 0.92f, 0.42f, 0.22f }
    };
    ui.round(x, y, w, h, here ? UI::RAISED : UI::SHELF, 0.92f, UI::LARGE);
    ui.edge(x, y, w, h, now || here ? UI::ACCENT : UI::LINE, 0.9f, UI::LARGE);
    ui.ball(x + 38, y + h / 2, UI::LARGE, SKIN[b]);
    ui.text(x + 74, y + 14, n, UI::WHITE, 1, 1.1f);
    ui.text(x + 74, y + 41, WHAT[b], UI::SOFT);
    if (now) ui.text(x + w - ui.textW("You are here") - 18, y + 15, "You are here", UI::ACCENT);
    ui.cy += (int)h + 10;
    if (here && ui.mPressed && !now) {
      setMenu(false);
      travel(b);
      return;
    }
  }
}
