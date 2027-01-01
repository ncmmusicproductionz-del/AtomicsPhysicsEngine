// Other stars. The universe is one seed (universe.h): out in space you look at a star, T takes you there, and you come out above
// a planet of its own: other land, another size and weight, and the light of another sun. What hangs round it, its moon, a belt and
// up to two worlds of cubes, comes from its number too (planet::systemOf). What you change there is saved under that number. Part
// of struct Game (game.h).

// a change of worldSeed from outside (the start menu) ends the visit by itself
bool Game::away() const { return star_.on && planet::worldSeed == star_.land; }

// where the moon of another star's planet stands: it keeps its own angle from the sun
planet::D3 Game::starMoon() const {
  const double t = 0.45;
  const planet::System& o = planet::sys;
  const Vec3 sun = sunHomeFor(sunAngle, yearAngle());
  const planet::D3 s{ sun.x, sun.y, sun.z },
      side = planet::unit({ std::sin(t) + 0.2, 0.12, std::cos(t) }),
      m = planet::unit(s * o.toSun + side * o.side + planet::D3{ 0, o.up, 0 });
  return planet::unit(home[0] * m.x + home[1] * m.y + home[2] * m.z) * o.way;
}

// the planet of a star that you come out at: one with land and sea if it has one, else any that is solid, else a moon. Every star
// has something to stand on
static universe::Planet worldOf(const universe::Star& s) {
  universe::Planet p[8];
  const int n = universe::planetsOf(s, p);
  int best = -1;
  float worst = 0;
  for (int i = 0; i < n; i++)  // of several the one most like home: the first ones from the star are all hot deserts
    if (const float off = std::fabs(p[i].temp - 288); p[i].land.form == universe::EARTH && (best < 0 || off < worst)) best = i, worst = off;
  if (best >= 0) return p[best];
  int k = 0;
  for (int i = 0; i < n; i++)
    if (p[i].kind != universe::GAS) k = i;
  universe::Planet o = p[k];
  const float size = o.kind == universe::GAS ? o.moon[0].radius * 0.5f + 0.4f : o.radius;
  o.land.seed = universe::mix(o.seed, 77) | 1;
  o.land.radius = std::clamp(size * 120000, 60000.f, 240000.f);
  o.land.pull = o.kind == universe::GAS ? 0.35f : o.gravity / 9.81f;
  return o;
}

static planet::D3 toD3(universe::V3 a) { return { a.x, a.y, a.z }; }

// once a frame, before anything that reads the world: the jump itself changes all of it
void Game::starsOn(float dt) {
  if (star_.on && !away()) {  // another world was chosen in the start menu
    star_.on = false;
    star_.here = {};
    star_.at = {};
    planet::toSystem(0, 0);
  }
  if (star_.phase == 1) {
    star_.warp += dt / 1.7f;
    jolt = std::max(jolt, 0.30f * star_.warp * set_[Settings::SHAKE]);
    if (star_.warp >= 1) {
      star_.warp = 1;
      star_.phase = 2;
      land(star_.to);
    }
    return;
  }
  if (star_.phase == 2) {
    // the first frames there are slow, for the land is new: they count as short ones
    star_.warp -= std::min(dt, 0.03f) / 1.3f;
    if (star_.warp <= 0) star_.warp = 0, star_.phase = 0;
  }
  star_.seen = false;
  if (!deep() || bubble || planet::wild || plays() || dive.on || editing) return;
  sky_.update(UNIVERSE, star_.here);
  // the star nearest to the middle of the picture
  const planet::D3 F = frame3().F;
  double best = 0.9975;  // the cosine of 4 degrees
  for (int i = 0; i < sky_.n; i++) {
    const planet::D3 d = toD3(sky_.star[i].pos - star_.here);
    const double l2 = planet::dot(d, d), a = planet::dot(d, F);
    if (l2 < 0.01 || a <= 0 || a * a <= best * best * l2 || hidden(d)) continue;
    best = a / std::sqrt(l2);
    star_.seen = universe::starById(UNIVERSE, sky_.star[i].id, star_.aim);
  }
  if (star_.seen && !menuOpen && in.hit['T']) jumpTo(star_.aim);
}

// behind the world you are at, or one of the others
bool Game::hidden(planet::D3 d) const {
  const planet::D3 u = planet::unit(d);
  auto by = [&](planet::D3 o, double r) {
    const double l = std::sqrt(planet::dot(o, o)), a = planet::dot(o, u);
    return a > 0 && std::sqrt(std::max(0.0, l * l - a * a)) < r;
  };
  if (by(standAt() * -1.0, planet::R)) return true;
  for (int b = 0; b < planet::BODIES; b++)
    if (b != planet::ROCK && b != planet::body && planet::has(b) && by(wayTo(b), planet::RB[b])) return true;
  return false;
}

void Game::jumpTo(const universe::Star& s) {
  if (star_.phase) return;
  star_.to = s;
  star_.phase = 1;
  star_.warp = 0;
  sound.hiss = 0.9f * loud();
  sound.thunder = 0.5f * loud();
}

// a star out of those near you, for the menu
void Game::jumpAnywhere() {
  sky_.update(UNIVERSE, star_.here);
  universe::Star s;
  for (int i = 0; i < 50; i++)
    if (universe::starById(UNIVERSE, sky_.star[rand() % std::max(1, sky_.n)].id, s) && !(s.id == star_.at.id)) break;
  if (!(s.id == star_.at.id)) jumpTo(s);
}

// the ground of another world, with its own tunnels. What you carry comes along
void Game::toLand(uint32_t seed) {
  const bool had = sandboxTunnelLoaded && seed != planet::worldSeed;
  if (had) sandboxSave();
  planet::landSeed(seed);
  if (!had) return;
  const sandbox::Inventory carried = sandboxInv;
  sandboxStore = {};
  sandboxPortals.clear();
  sandboxPortalNodeIds.clear();
  sandboxPortalNodeRevs.clear();
  sandboxTunnelMesh = {};
  sandboxTunnelLoaded = false;
  sandboxLoad();
  sandboxInv = carried;
}

// you are there
void Game::land(const universe::Star& s) {
  using planet::D3;
  if (beach.world && beach.vk && beach.live()) closeWindow();  // while the numbers are still those of the land you leave
  if (!star_.on) star_.homeSeed = (uint32_t)planet::worldSeed;
  star_.at = s;
  star_.here = s.pos;
  if (s.id.home()) {
    star_.on = false;
    star_.heat = 0;
    planet::toSystem(0, 0);
    toLand(star_.homeSeed);
  } else {
    star_.world = worldOf(s);
    star_.on = true;
    const universe::Planet& p = star_.world;
    toLand(star_.land = p.land.seed);
    star_.heat = s.T;
    planet::toSystem(p.land.seed, p.land.radius);
    planet::pull0 = std::clamp((double)p.land.pull, 0.25, 2.2);
    // its sea, warmth and rain
    planet::sys.raise = (int)std::lround(std::clamp((0.6f - p.sea) * 160, -60.f, 90.f));
    planet::sys.heat = (int)std::lround(std::clamp((p.temp - 288) / 40, -0.7f, 0.7f) * 100);
    planet::sys.rain = (int)std::lround(p.kind == universe::DESERT || p.kind == universe::LAVA ? 45 : p.land.rain * 100);
  }
  mode(false);
  // above its day side, with the edge of the world across the picture
  goTo(0);
  roll = 0;
  const D3 sun = sunVectorFor(sunAngle = 0.9f, yearAngle()),
           side = planet::unit(planet::cross(sun, D3{ 0.3, 0.8, 0.52 })), at = planet::unit(sun * 0.55 + side * 0.84) * (2.6 * planet::R);
  Frame3 q;
  q.F = planet::unit(at * -1.0 + planet::cross(at, side) * 0.12);
  q.R = planet::unit(planet::cross(q.F, sun));
  q.U = planet::cross(q.R, q.F);
  q.V = q.F * 9000.0;
  fly = true;
  settle(at, q);
  sound.boom = 0.8f * loud();
  char b[200];
  if (!star_.on) snprintf(b, sizeof b, "Home");
  else
    snprintf(b, sizeof b, "%s   a world %.0f km wide, %.1f times the weight of home   %c star, %.0f K", star_.world.name, planet::R / 500,
             planet::pull0, s.cls, s.T);
  tell(b, 9);
}

// One line: the star, the number of the home world it was left from, whether you stood on its planet, and where
void Game::keepStar(const std::wstring& file) const {
  FILE* f = platform::fopen(file, "wb");
  if (!f) return;
  const bool on = away();
  const universe::StarId i = on ? star_.at.id : universe::StarId{};
  const planet::D3 n = under();
  fprintf(f, "%d %d %d %d %u %d %.12f %.12f %.12f\r\n", i.x, i.y, i.z, i.i, on ? star_.homeSeed : (uint32_t)planet::worldSeed,
          int(on && planet::body == 0 && !fly), n.x, n.y, n.z);
  fclose(f);
}

void Game::backToStar(const std::wstring& file) {
  FILE* f = platform::fopen(file, "rb");
  if (!f) return;
  universe::StarId i;
  uint32_t from = 0;
  int foot = 0;
  planet::D3 n;
  const bool good = fscanf(f, "%d %d %d %d %u %d %lf %lf %lf", &i.x, &i.y, &i.z, &i.i, &from, &foot, &n.x, &n.y, &n.z) == 9;
  fclose(f);
  universe::Star s;
  // another home world was chosen in the start menu, or it is home you were at
  if (!good || i.home() || from != planet::worldSeed || !universe::starById(UNIVERSE, i, s)) return;
  star_.on = false;
  land(s);
  const double l = planet::dot(n, n);
  if (!foot || !(std::fabs(l - 1) < 1e-3)) return;
  startPlanet();
  placeOn(planet::unit(n), home[0], 1.7);
}

// where the stars you can go to stand in the picture, and the name of the one you look at
void Game::starMarks(int w, int h) {
  if (plays() || planet::wild || bubble || star_.phase == 1 || !deep()) return;
  const Frame3 q = frame3();
  const double T = tan_();
  struct At {
    float x, y;
    double far_;
    int i;
  } all[24];
  int n = 0;
  auto put = [&](planet::D3 d, float& x, float& y) {
    const double z = planet::dot(d, q.F);
    if (z <= 0) return false;
    x = float((planet::dot(d, q.R) / z / T * h / w + 1) * 0.5 * w);
    y = float((1 - planet::dot(d, q.U) / z / T) * 0.5 * h);
    return x > 12 && y > 50 && x < w - 12 && y < h - 50;
  };
  for (int i = 0; i < sky_.n; i++) {  // the nearest ones
    const planet::D3 d = toD3(sky_.star[i].pos - star_.here);
    At a{ 0, 0, std::sqrt(planet::dot(d, d)), i };
    if (a.far_ < 0.1 || n == 24 && a.far_ >= all[23].far_ || !put(d, a.x, a.y) || hidden(d)) continue;
    int k = n < 24 ? n++ : 23;
    for (; k > 0 && all[k - 1].far_ > a.far_; k--) all[k] = all[k - 1];
    all[k] = a;
  }
  for (int k = 0; k < n; k++) {
    const universe::Rgb c = sky_.star[all[k].i].rgb;
    const float s = 2.f + 3.f / (1 + 0.15f * (float)all[k].far_);
    ui.rect(all[k].x - s / 2, all[k].y - s / 2, s, s, 0.4f + 0.6f * c.r, 0.4f + 0.6f * c.g, 0.4f + 0.6f * c.b, 0.9f);
  }
  float x, y;
  if (!star_.seen || !put(toD3(star_.aim.pos - star_.here), x, y)) return;
  // four corners round it
  for (int k = 0; k < 4; k++) {
    const float sx = k & 1 ? 1.f : -1.f, sy = k & 2 ? 1.f : -1.f, X = x + sx * 13, Y = y + sy * 13;
    ui.rect(sx > 0 ? X - 7 : X, Y, 7, 1.5f, 1, 0.86f, 0.55f, 0.95f);
    ui.rect(X, sy > 0 ? Y - 7 : Y, 1.5f, 7, 1, 0.86f, 0.55f, 0.95f);
  }
  const planet::D3 d = toD3(star_.aim.pos - star_.here);
  char t[120];
  snprintf(t, sizeof t, "%s   %c star   %.1f light years   T: jump there", star_.aim.name, star_.aim.cls, std::sqrt(planet::dot(d, d)));
  const float tw = (float)ui.textW(t), tx = std::clamp(x - tw / 2, 8.f, w - tw - 8), ty = std::min(y + 20, h - ui.lineH - 10.f);
  ui.chip(tx - 8, ty - 4, tw + 16, ui.lineH + 8.f, 0.6f);
  ui.text(tx, ty, t, 1, 0.93f, 0.78f);
}
