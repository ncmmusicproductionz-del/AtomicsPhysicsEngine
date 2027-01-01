// Far out, where there is no up: flying there, where the moon and the planet are, and going from one to the other. Part of struct
// Game (game.h).
#include "../sandbox/space_flight.h"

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
  static constexpr double UP[planet::BODIES] = { 20000, 7000, 4500, 4500, 0, 7000, 7000, 7000, 7000, 7000, 7000, 7000, 7000 };
  return eye.y + W.datum > (planet::body == planet::ROCK ? planet::R * 0.75 : planet::wild && !planet::body ? 9000 : UP[planet::body]);
}

// The moon's orbit in the sky plane. The reference plane is the great circle the sun follows; the orbit is
// tilted 5.145 degrees, eccentric and slowly node-precessing. A shorter game month lets the ellipse be seen in a play session.
planet::D3 Game::moonPosition() const {
  using planet::D3;
  if (away()) return starMoon();
  constexpr double t = 0.45, gameMonthS = 900.0, nodeMonths = 12.0;
  const D3 ex = planet::unit(home[0] * (-std::cos(t)) + home[2] * std::sin(t)), ey = home[1],
           ez = planet::cross(ex, ey), xref = ex * -1.0;
  sandbox::ephemeris::KeplerOrbit orbit =
      sandbox::ephemeris::moonOrbit(planet::MOONWAY, gameMonthS, -2.0 * sandbox::ephemeris::PI / (nodeMonths * gameMonthS));
  orbit.meanAnomalyAtEpochRad = 0.9;
  const sandbox::ephemeris::OrbitState st = sandbox::ephemeris::orbitState(orbit, beach.simTime);
  return xref * st.positionM.x + ez * st.positionM.y + ey * st.positionM.z;
}

planet::D3 Game::moonWay() const { return planet::unit(moonPosition()); }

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
  static constexpr double GROUND[planet::BODIES] = { 0, 2500, 900, 900, 0, 3500, 3500, 3500, 3500, 3500, 3500, 3500, 3500 };  // land may stand as high as this
  double near_ = std::sqrt(planet::dot(p, p)) - planet::R - (planet::body == planet::ROCK ? 0.25 * planet::R : GROUND[planet::body]);
  for (int b = 0; b < planet::BODIES; b++) {
    if (b == planet::ROCK || !planet::has(b)) continue;
    const D3 o = wayTo(b);
    if (b != planet::body) near_ = std::min(near_, std::sqrt(planet::dot(o, o)) - planet::RB[b] - GROUND[b]);
  }
  if (!rocks.empty()) near_ = std::min(near_, std::max(toRock(rocks[0]) - 1.25 * rocks[0].R, 1500.0));
  near_ = std::max(near_, 50.0);
  // The speed follows the clearance from the nearest surface: it grows in outer space without an upper cap and
  // falls smoothly near the next body. Braking is quicker than acceleration, so the ship meets the falling target
  // without overshooting.
  const double mult = double(pace) * (in.key[VK_SHIFT] ? 3.0 : 1.0),
               most = 0.4 * near_ / std::max(dt, 1e-3f),
               sp = std::min(spaceFlightSpeedMps(near_, mult), most);
  const D3 want = (q.F * f + q.R * r + q.U * (double(in.key[VK_SPACE]) - double(in.key[VK_CONTROL]))) * sp;
  const double speedNow = std::sqrt(planet::dot(q.V, q.V)),
               rate = spaceFlightResponseRate(speedNow, sp, mult);
  q.V = q.V + (want - q.V) * (1 - std::exp(-dt * rate));
  if (const double v = std::sqrt(planet::dot(q.V, q.V)); v > most) q.V = q.V * (most / v);
  // The moon goes round at 15 km/s. Close to it, or among its pieces, you go along: else you would never catch up with a small one,
  // where you fly slowly
  D3 along{};
  if (!planet::body && planet::has(1)) {
    const D3 moon = middle(1), by = moon - moonWas, off = p - moon;
    if (planet::dot(by, by) < 2000.0 * 2000.0)  // not when it was put elsewhere
      along = by * std::clamp(2 - std::sqrt(planet::dot(off, off)) / (5 * planet::RB[1]), 0.0, 1.0);
    moonWas = moon;
  }
  settle(p + q.V * dt + along, q);
}

// ---- loose rocks: the belt, and what is left of a world that was blown up
// what a loose stone of the belt is made of, as rockColour in planetground.glsl has it: planet::System::stone
static int stoneOf(uint32_t seed) {
  const double w = (planet::hash((seed ^ (uint32_t)planet::worldSeed) + 11u) >> 8) / 16777216.0;
  return w < 0.45 ? 1 : w < 0.75 ? 2 : w < 0.90 ? 3 : 4;
}

void Game::findRocks() {
  using planet::D3;
  rocks.clear();
  if (bubble) return;
  const D3 me = middle(planet::body) + standAt();
  auto rnd = [](uint32_t a, uint32_t b) { return planet::hash(a * 0x9e3779b9u ^ planet::hash(b + 0x85ebca6bu)); };
  auto part = [](uint32_t h) { return (h >> 8) / 16777216.0; };
  for (int b = 0; b < 2; b++) {
    const Lost& l = lost[b];
    if (!l.on || l.back || l.age < SPLIT + 5) continue;
    const double out = 1 - std::exp(-(l.age - SPLIT) / 9);
    for (uint32_t i = 0; i < 16; i++) {
      const uint32_t s = uint32_t(l.seed * 100000) + 131 * b;
      const double y = 1 - (i + 0.5) / 8, r = std::sqrt(1 - y * y), a = i * 2.39996 + l.seed * 6;
      const D3 u = planet::unit(D3{ r * std::cos(a), y, r * std::sin(a) } +
                                D3{ part(rnd(i, s)) - 0.5, part(rnd(i, s + 1)) - 0.5, part(rnd(i, s + 2)) - 0.5 } * 0.7),
               c = middle(b) + u * (planet::RB[b] * (1 + (2.2 + 1.6 * part(rnd(i, s + 3))) * out));
      const double h = part(rnd(i, s + 4));
      rocks.push_back({ b, rnd(i, s + 5) & 0xfffff, std::clamp(planet::RB[b] * (0.07 + 0.16 * h * h), 1500.0, 9000.0), c.x, c.y, c.z });
    }
  }
  // the belt is a lattice of cells 60 km wide, some with a rock in them
  const planet::System& belt = planet::sys;
  const double cell = 60000, B0 = belt.in_, B1 = belt.out_, THICK = belt.thick, up = planet::dot(me, belt.belt),
               flat = std::sqrt(std::max(0.0, planet::dot(me, me) - up * up));
  if (std::fabs(up) < THICK + 150000 && flat > B0 - 150000 && flat < B1 + 150000) {
    const int o[3] = { (int)std::floor(me.x / cell), (int)std::floor(me.y / cell), (int)std::floor(me.z / cell) };
    for (int k = 0; k < 125; k++) {
      const int x = o[0] + k % 5 - 2, y = o[1] + k / 5 % 5 - 2, z = o[2] + k / 25 - 2;
      const uint32_t s = planet::hash(uint32_t(x) * 0x9e3779b9u ^ planet::hash(uint32_t(y) * 0x85ebca6bu ^ planet::hash(uint32_t(z) + 7u)));
      if (part(s) > belt.share) continue;
      const D3 c{ (x + 0.2 + 0.6 * part(rnd(s, 1))) * cell, (y + 0.2 + 0.6 * part(rnd(s, 2))) * cell, (z + 0.2 + 0.6 * part(rnd(s, 3))) * cell };
      const double u = planet::dot(c, belt.belt), f = std::sqrt(std::max(0.0, planet::dot(c, c) - u * u)), h = part(rnd(s, 4));
      if (std::fabs(u) > THICK || f < B0 || f > B1) continue;
      uint32_t id = s & 0xfffff;
      if (belt.stone && part(rnd(s, 50)) < 0.8)  // four out of five are of the kind this belt is made of
        for (uint32_t i = 0; i < 40 && stoneOf(id) != belt.stone; i++) id = rnd(s, 51 + i) & 0xfffff;
      rocks.push_back({ -1, id, 1500 + belt.big * h * h * h, c.x, c.y, c.z });
    }
  }
  if (planet::body == planet::ROCK) std::erase_if(rocks, [&](const planet::Loose& l) { return toRock(l) < planet::R * 12; });
  std::sort(rocks.begin(), rocks.end(), [&](const planet::Loose& a, const planet::Loose& b) { return toRock(a) < toRock(b); });
  if (rocks.size() > 22) rocks.resize(22);
}

// The laser in space: a rock is cut through between the two places where the beam came over its edge and left it, and the halves
// drift apart. Once a frame
void Game::beamRocks(float dt) {
  using planet::D3;
  for (SlicedRock& o : slicedRocks) {
    o.age += dt;
    o.gap = 0.012 + 0.30 * (1 - std::exp(-o.age / 14));
  }
  if (etchMode != 2 || beach.live()) {
    beamRocks_.clear();
    beamRockWas = false;
    return;
  }
  const D3 me = middle(planet::body) + standAt(), n = under();
  D3 cx, cz;
  W.chart.axes(n, cx, cz);
  const Vec3 f = fwd();
  const D3 d = planet::unit(cx * double(f.x) + n * double(f.y) + cz * double(f.z));
  std::vector<std::pair<uint32_t, D3>> now_;
  for (const planet::Loose& l : rocks) {
    const D3 c = D3{ l.x, l.y, l.z } - me;
    const double along = planet::dot(c, d), off2 = planet::dot(c, c) - along * along;
    const auto it = std::find_if(beamRocks_.begin(), beamRocks_.end(), [&](const auto& o) { return o.first == l.seed; });
    const bool known = it != beamRocks_.end();
    if (along > 0 && off2 < l.R * l.R) {
      if (known) now_.push_back(*it);
      else if (beamRockWas) now_.push_back({ l.seed, d });
      continue;
    }
    if (!known || slicedRock(l.seed)) continue;
    D3 a = planet::cross(it->second, d);
    const double wide = std::sqrt(planet::dot(a, a));
    if (wide < 0.2 * l.R / std::sqrt(planet::dot(c, c))) continue;
    a = a * (1 / wide);
    const double off = planet::dot(a, c) * -1 / l.R;
    if (std::fabs(off) > 0.85) continue;
    if (slicedRocks.size() > 40) slicedRocks.erase(slicedRocks.begin());
    slicedRocks.push_back({ l.seed, a, off, 0.012, 0 });
    tell("You cut an asteroid in two. Fly between the halves", 5);
    sound.rock = loud();
  }
  beamRocks_ = now_;
  beamRockWas = true;
}

// what sky.frag needs of them, the farthest first
void Game::rockNumbers() {
  using planet::D3;
  float(*o)[4] = beach.rockList;
  const D3 me = middle(planet::body) + standAt(), n = under();
  D3 cx, cz;
  W.chart.axes(n, cx, cz);
  auto fire = [&](int of) { return of < 0 ? 0.f : float(std::exp(-std::max(0.f, lost[of].age - SPLIT) / 500)); };
  int k = 0;
  size_t parts = 0;
  for (const planet::Loose& l : rocks) parts += slicedRock(l.seed) ? 2 : 1;
  std::vector<std::pair<planet::Loose, float>> list;  // a cut one is there twice, each time with the other half gone
  for (size_t i = rocks.size(); i-- > 0;) {
    planet::Loose l = rocks[i];
    const SlicedRock* s = slicedRock(l.seed);
    if (parts > 22 && !s) {  // no room: the farthest is left out
      parts--;
      continue;
    }
    if (!s) {
      list.push_back({ l, 0.f });
      continue;
    }
    // the way across the cut on an octahedron, 8 bits each, and how far off the middle it is, 7 bits
    const double sum = std::fabs(s->n.x) + std::fabs(s->n.y) + std::fabs(s->n.z);
    double u = s->n.x / sum, v = s->n.y / sum;
    if (s->n.z < 0) {
      const double u0 = u;
      u = (1 - std::fabs(v)) * (u >= 0 ? 1 : -1);
      v = (1 - std::fabs(u0)) * (v >= 0 ? 1 : -1);
    }
    const int code = int(std::lround((u + 1) * 127.5)) + 256 * int(std::lround((v + 1) * 127.5)) + 65536 * int(std::lround((s->off + 1) * 63.5));
    const double see = planet::dot(D3{ l.x, l.y, l.z } - me, s->n);
    for (int k = 0; k < 2; k++) {  // the half on the far side first
      const double side = (k == 0) == (see > 0) ? 1 : -1;
      planet::Loose h = l;
      h.x += s->n.x * side * s->gap * l.R, h.y += s->n.y * side * s->gap * l.R, h.z += s->n.z * side * s->gap * l.R;
      list.push_back({ h, float(side * (code + 1)) });
    }
  }
  if (list.size() > 22) list.erase(list.begin(), list.end() - 22);
  for (const auto& [l, cut] : list) {
    const D3 d = D3{ l.x, l.y, l.z } - me;
    const SlicedRock* s = cut != 0 ? slicedRock(l.seed) : nullptr;
    const double far_ = std::sqrt(planet::dot(d, d));
    const float a[8] = { float(planet::dot(d, cx) / far_), float(planet::dot(d, n) / far_), float(planet::dot(d, cz) / far_),
                         float(l.R / far_),                float(planet::body == planet::ROCK ? l.seed ^ planet::rock.seed : l.seed),                 float(3 + l.of),
                         s ? std::exp(-s->age / 18) : fire(l.of), cut };
    memcpy(o[2 * k++], a, sizeof a);
  }
  beach.rockN = k;
  const planet::System& s = planet::sys;
  const float e[16] = { float(me.x / 1e6), float(me.y / 1e6), float(me.z / 1e6), 0,
                        float(s.belt.x), float(s.belt.y), float(s.belt.z), planet::body == planet::ROCK ? fire(planet::rock.of) : 0.f,
                        float(planet::worldSeed & 65535), float(planet::worldSeed >> 16), float(planet::RB[0] / 1e6), 0,
                        float(s.in_ / 1e6), float(s.out_ / 1e6), float(s.stone), float(s.bright) };
  memcpy(o[44], e, sizeof e);
}

// ---- coming down out of space: the air holds you back
void Game::entry(float dt) {
  const bool air = planet::body == 0 && fly && !bubble && !editing;
  const double alt = eye.y + W.datum, v = std::sqrt(vel.x * vel.x + vel.y * vel.y + vel.z * vel.z);
  entryPress = 0;
  if (!air || v <= 300) return;
  // the air thins out as sky.comp has it
  const double rho = 1.225 * std::exp(-std::max(alt, 0.0) / (planet::wild ? 700 : 8000));
  // half rho v^2 Cd A / m, for a capsule: it slows you, however hard you push. Solved at the end of the step, so it never overshoots
  constexpr double SHAPE = 1.0 / 2 * 1.2 / 1100;
  const double slow = 1 / (1 + SHAPE * rho * v * dt);
  vel = { float(vel.x * slow), float(vel.y * slow), float(vel.z * slow) };
  entryPress = float(SHAPE * rho * v * v);
}

// over to another body when you are near it. Where you look and how fast you go stay the same
void Game::nextBody() {
  if (beach.live()) return;
  int to = -1;
  findRocks();
  const Frame3 q0 = frame3();
  if (planet::body == planet::ROCK) {  // away from a rock: back into the numbers of a world that still stands
    if (eye.y + W.datum < 11 * planet::R) return;
    const int b = lost[0].on ? lost[1].on ? 2 : 1 : 0;
    const planet::D3 o = wayTo(b);
    goTo(b);
    settle(o * -1.0, q0);
    return;
  }
  if (!rocks.empty() && toRock(rocks[0]) < 7 * rocks[0].R && !slicedRock(rocks[0].seed)) {  // (a cut one is flown through)
    planet::rock = rocks[0];
    const planet::D3 o = wayTo(planet::ROCK);
    goTo(planet::ROCK);
    settle(o * -1.0, q0);
    return;
  }
  if (planet::isSolid(planet::body)) {  // away from a solid planet: on to the nearest body, if there is one close enough
    double best = 400000;
    for (int b = 0; b < planet::BODIES; b++) {
      if (b == planet::body || b == planet::ROCK || !planet::has(b) || lost[b].on) continue;
      const planet::D3 o = wayTo(b);
      const double d = std::sqrt(planet::dot(o, o)) - planet::RB[b];
      if (d < best) {
        best = d;
        to = b;
      }
    }
    if (to < 0) return;
  } else {
    if (planet::body) to = eye.y + W.datum < 450000 ? -1 : 0;
    for (int b = 1; b < planet::BODIES && !planet::body; b++) {
      if (b == planet::ROCK || !planet::has(b)) continue;
      const planet::D3 o = wayTo(b);
      if (std::sqrt(planet::dot(o, o)) - planet::RB[b] < 400000) to = b;
    }
  }
  if (to < 0 || lost[to].on) return;
  const planet::D3 o = wayTo(to);
  const Frame3 q = frame3();
  goTo(to);
  settle(o * -1.0, q);
}

void Game::goTo(int b) {  // the numbers of that body; the caller says where you stand
  if (b == planet::body && b != planet::ROCK) return;
  if (beach.world && beach.live()) closeWindow();
  planet::toBody(b);
  W.fallsAt = { 9, 9, 9 };
  W.datum = 0;
  W.chart = planet::Chart::of({ 0, 1, 0 });
  tooled = false;
  hadFrame = hadWorld = false;
  beach.sunDone = { 9, 9, 9 };
  W.blockOld = true;
  beach.altDone = -1e9f;  // the air is another one
  beach.turned = true;
  moonTurn = true;
  jobs.clear();
  bubble = false;
}

// ---- the page Worlds of the Esc menu
constexpr uint32_t UNIVERSE = 0x5f3759df;  // the seed of all stars (stars.inc)

void Game::travel(int b) {
  using planet::D3;
  if (planet::wild && !plays()) mode(false);  // from Zaluskia back into the large sky
  if (b != planet::ROCK || !lost[0].on && !lost[1].on)
    for (Lost& l : lost) l = {};
  if (b == planet::body && b == 0) {
    startPlanet();
    return;
  }
  if (b == planet::ROCK) {
    // a piece of what you blew up, if you did, else one out of the belt: any of them
    if (planet::body != 0 && !lost[0].on) goTo(0);
    std::vector<planet::Loose> some;
    for (int i = 0; i < 60 && some.size() < 6; i++) {
      const planet::Loose was = planet::rock;
      const double a = any(0, 6.283f);
      const D3 up = planet::sys.belt, x = planet::unit(planet::cross(up, { 1, 0, 0 })), z = planet::cross(x, up),
               c = (x * std::cos(a) + z * std::sin(a)) * (0.5 * (planet::sys.in_ + planet::sys.out_));
      if (!lost[0].on && !lost[1].on) settle(c - middle(planet::body), frame3());
      findRocks();
      for (const planet::Loose& l : rocks)
        if (l.of < 0 == (!lost[0].on && !lost[1].on) && l.R > 1800) some.push_back(l);
      planet::rock = was;
    }
    if (some.empty()) return;
    planet::rock = some[rand() % some.size()];
    goTo(planet::ROCK);
    roll = 0;
    const D3 sun = sunVector(),
             side = planet::unit(planet::cross(sun, D3{ 0.3, 0.8, 0.52 }));
    placeOn(planet::unit(sun * 0.45 + side * 0.9), side * -1.0 + planet::cross(sun, side) * 1.2, 1.7);
    pitch = -0.05f;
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
  const D3 sun = sunVectorFor(sunAngle, yearAngle());
  D3 best = home[1], look = home[0];
  if (b >= 2 && b < planet::SOLID_FIRST) {
    double score = -1e9;
    planet::above = 0;
    for (int i = 0; i < 420; i++) {
      const double r = 0.42 * std::sqrt((i + 0.5) / 420), w = i * 2.39996;
      const D3 n = planet::unit(home[1] + home[0] * (r * std::cos(w)) + home[2] * (r * std::sin(w)));
      const planet::Column c = planet::Column::of(n);
      const planet::block::BlockCol v = c.land();
      if (v.hi > 0 || v.mat != (b == 2 ? planet::block::M_SNOW : planet::block::M_ASH)) continue;
      for (int k = 0; k < 8; k++) {
        const double y = k * 0.7854;
        const D3 d = planet::unit(home[0] * std::cos(y) + home[2] * std::sin(y));
        double see = 0, sky_ = -1;
        int kinds = 0;
        for (double m : { 5., 12., 30., 70., 150., 300., 600., 1100., 1800. }) {
          const planet::block::BlockCol q = planet::Column::of(planet::unit(n + d * (m / planet::R))).land(m > 200 ? 3 : 0);
          const double e = (std::max(q.h, q.hi) - v.h - 1.7) / m;
          kinds |= 1 << q.mat | (q.hi > 0 ? 1 << (q.over == planet::block::M_PINE ? 14 : 15) : 0);
          if (m < 40 && e > 0.02) see -= 3;
          sky_ = std::max(sky_, e);
        }
        for (int q = kinds; q; q &= q - 1) see += 1;
        see += 4 * std::min(sky_, 0.35) - 0.8 * std::fabs(planet::dot(d, sun));
        if (kinds & 1 << (b == 2 ? planet::block::M_LAKE : planet::block::M_LAVA)) see += 2;
        if (see > score) {
          score = see;
          best = n;
          look = d;
        }
      }
    }
  }
  if (b >= planet::SOLID_FIRST) {  // a solid planet: land on its day side, at a place of its own
    const double k = 0.40 * double(b - planet::SOLID_FIRST);
    best = planet::unit(sun + home[2] * (0.32 + 0.10 * (b % 3)) + home[0] * (0.30 * std::sin(k)));
    look = planet::unit(planet::cross(best, sun) + home[1] * 0.05);
    if (planet::dot(look, look) < 1e-6) look = home[0];
  }
  placeOn(best, look, 1.6);
  pitch = -0.02f;
}

// Rime and Ember are at home. Such a world at another star has a name of its own
std::string Game::bodyName(int b) const {
  char n[40];
  if (away() && (b == 2 || b == 3)) universe::makeName(universe::mix(planet::sys.cubes, uint32_t(b)), n, sizeof n);
  else snprintf(n, sizeof n, "%c%s", toupper(planet::NAME[b][0]), planet::NAME[b] + 1);
  return n;
}

void Game::travelPage() {
  static constexpr const char* WHAT[planet::BODIES] = { "Sea, forests, deserts, mountains",
                                                        "Dust, craters, a sixth of the weight",
                                                        "A frozen world: ice and snow, pines, floating land",
                                                        "A burning world: lava, ash, volcanoes, basalt",
                                                        "One of the stones of the belt, or a piece of a world you blew up",
                                                        "Scorched grey rock, craters, a small heavy pull",
                                                        "Thick yellow clouds, hot ochre plains, heavy air",
                                                        "Rust-red desert, craters, thin dusty air, polar ice",
                                                        "Tan icy plains far from the sun, a small pull",
                                                        "Dark grey rock and craters in the belt",
                                                        "Pale ice and rock far out, a very small pull",
                                                        "Bright white ice, a small fast-spinning dwarf planet",
                                                        "Red-brown ice and rock at the edge of the belt" };
  char line[200];
  if (away()) {
    const int n = 2 + planet::has(2) + planet::has(3);
    snprintf(line, sizeof line, "You are at the star %s. %s worlds hang in its sky, with a belt of loose rocks. Fly there yourself (F, then up and out), or go at once:",
             star_.at.name, n == 2 ? "Two" : n == 3 ? "Three" : "Four");
  } else snprintf(line, sizeof line, "Worlds hang in the same sky, with a belt of loose rocks, and there are stars without end. Fly there yourself (F, then up and out), or go at once:");
  ui.words(line);
  ui.cy += 8;
  // the small planet has a sky of its own; the homestead is somewhere on the large one
  if (ui.placeKey("Zaluskia", "A small wild planet: swamps, woods, animals, ruins and caves", 0, planet::wild) && !planet::wild) {
    setMenu(false);
    mode(false, true);
    return;
  }
  if (ui.placeKey(away() ? star_.world.name : "Another star", away() ? "You are far from home. Click: fly back"
                                                                     : "A jump to a sun near this one, and a planet nobody has seen. Or look at a star out in space and press T", 4, away())) {
    setMenu(false);
    if (planet::wild) mode(false);
    universe::Star s;
    if (!away()) jumpAnywhere();
    else if (universe::starById(UNIVERSE, {}, s)) jumpTo(s);
    return;
  }
  if (ui.placeKey("An old homestead", "Somebody lived here. The nearest of a few houses on the planet", 1, false)) {
    setMenu(false);
    if (!toFarm()) tell("There is none near here. Another seed of the world may have one.", 4);
    return;
  }
  for (int b = 0; b < planet::BODIES; b++) {
    if (!planet::has(b)) continue;
    char what[80];
    if (b == 1 && away())
      snprintf(what, sizeof what, "Dust, craters, %.0f km wide, a %s of the weight at home", planet::RB[1] / 500,
               planet::pullOf(1) < 0.092 ? "twelfth" : planet::pullOf(1) < 0.115 ? "tenth" : planet::pullOf(1) < 0.142 ? "eighth" : "sixth");
    else snprintf(what, sizeof what, "%s", WHAT[b]);
    const bool now = b == planet::body && !(planet::wild && !b);
    const int icon = b <= planet::ROCK ? 2 + b : 7 + (b - planet::SOLID_FIRST);
    if (ui.placeKey(bodyName(b).c_str(), what, icon, now) && (!now || b == planet::ROCK)) {
      setMenu(false);
      travel(b);
      return;
    }
  }
}
