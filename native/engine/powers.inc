// The powers: what each of them is called, what it does when you use it, and everything that goes on afterwards. Part of struct
// Game (game.h). The card does the work (shaders/power.comp, powers.glsl, fx.frag); here is only what starts where, and
// when it ends.

void Game::ignite(const planet::Wood::Tree* t, float q) {
  if (!t || t->kind < 24 || t->kind > 33) return;
  auto& w = W.wood;
  auto it = w.burns.find({ t->face, t->i, t->j });
  if (it == w.burns.end()) {
    if (w.burns.size() > 4000) return;
    planet::Burn b;
    b.kind = t->kind;
    b.y = t->y;
    b.size = t->size;
    b.n = t->n;
    it = w.burns.insert({ { t->face, t->i, t->j }, b }).first;
    w.dirty = w.now = true;
  }
  planet::Burn& b = it->second;
  if (b.lit || b.done >= 1) return;
  b.heat += q;
  if (b.heat >= 1) {
    b.heat = 1;
    b.lit = true;
    sound.thud = 0.4f * loud();
  }
}

void Game::burn(float dt, float rain) {  // once a frame. dt: seconds of the world
  auto& w = W.wood;
  auto& pg = beach.pg;
  const float* s = beach.stateAt(18);
  if (planet::body == 3) {
    // Ember: runtime lava contact burns vegetation and boils water to steam in fire.comp.
    memset(pg.fire, 0, sizeof pg.fire);
    memset(pg.burn, 0, sizeof pg.burn);
    pg.fire[0] = 1;
    pg.fire[1] = 1;
    fireFor = 0;
    sound.fire = 0;
    return;
  }
  const bool on = !planet::body && !bubble && beach.live() && beach.liveFrames > 4;
  memset(pg.fire, 0, sizeof pg.fire);
  memset(pg.burn, 0, sizeof pg.burn);
  sound.fire = 0;
  if (!on) {
    fireFor = 0;
    return;
  }
  const float* f = beach.stateAt(25);
  if (etchMode == 2) {
    fireFor = std::max(fireFor, 2.f);
    if (s[3] > 3.5f && s[3] < 6.5f) {  // 7: a prop, which does not burn
      const int place = int(beach.stateAt(23)[0]) - 1;
      ignite(palmAt(place), dt / 0.7f);
    }
  }
  if (scorched && f[0] > 0.5f) fireFor = std::max(fireFor, 2.f);
  if (scorched && f[3] > 0.5f) ignite(palmAt(int(f[3]) - 1), dt * 0.6f);
  int lit = 0;
  for (auto& [k, b] : w.burns) lit += b.lit;
  spreadIn -= dt;
  const bool spread = spreadIn <= 0;
  if (spread) spreadIn = 0.5f;
  std::vector<std::array<int, 3>> gone, next;
  for (auto& [k, b] : w.burns) {
    const bool palm = b.kind < 26, fir = b.kind == 32;
    const float T = palm ? 34.f : fir ? 38.f : b.kind == 29 ? 80.f : b.kind == 33 ? 25.f : 50.f;
    if (b.lit) {
      b.up = std::min(1.f, b.up + dt / (fir ? 5.f : 8.f) * (0.35f + b.up));
      b.done += dt / T * (b.up < 0.5f ? 0.4f : 1.f);
      b.heat = std::min(1.f, b.heat + 0.2f * dt) - 0.35f * rain * dt;
      W.dirty = true;
      if (b.heat < 0.3f) b.lit = false;
      if (b.done >= 1) {
        b.done = 1;
        b.lit = false;
      }
      if (palm && b.done > 0.80f && !b.fell) {
        b.fell = true;
        const auto c = w.cuts.find(k);
        if (falling.size() < 12 && (c == w.cuts.end() || c->second.deep < 1))
          falling.push_back({ k, 0.06f + any(0, 0.12f), any(0, 6.283f), 0 });
      }
      if (spread && lit < 24 && rain < 0.4f)
        for (const auto& t : w.t) {
          if (t.kind < 24 || t.kind == 34 || t.kind == 35) continue;
          const planet::D3 d = t.n - b.n;
          const double l = std::sqrt(planet::dot(d, d)) * planet::R;
          if (l > 9 || l < 0.05) continue;
          const float chance = 0.5f * 0.10f * std::exp(-float(l) / 2.8f) * (fir ? 1.8f : 1.f) *
                               (t.kind == 32   ? 1.6f
                                : t.kind == 29 ? 0.5f
                                               : 1.f) *
                               b.heat * (b.done > 0.05f);
          if (any(0, 1) < chance) next.push_back({ t.face, t.i, t.j });
        }
    } else {
      b.heat *= std::exp(-dt / (b.done > 0.5f ? 14.f : 3.f));
      if (b.heat < 0.02f) {
        b.heat = 0;
        if (b.done < 0.02f) gone.push_back(k);
      }
    }
  }
  for (auto& k : gone) w.burns.erase(k);
  for (auto& k : next)
    for (const auto& t : w.t)
      if (t.face == k[0] && t.i == k[1] && t.j == k[2]) {
        ignite(&t, 2);
        break;
      }
  std::vector<std::pair<float, const planet::Burn*>> near_;
  for (auto& [k, b] : w.burns)
    if (b.place >= 0) {
      const planet::D3 d = b.n - under();
      near_.push_back({ float(std::sqrt(planet::dot(d, d)) * planet::R) - (b.lit ? 400.f : 0.f), &b });
    }
  std::sort(near_.begin(), near_.end(), [](auto& a, auto& b) { return a.first < b.first; });
  const int n = (int)std::min<size_t>(64, near_.size());
  for (int i = 0; i < n; i++) {
    const planet::Burn& b = *near_[i].second;
    float* q = pg.burn[i];
    q[0] = float(b.place + 1);
    q[1] = b.heat;
    q[2] = b.done;
    q[3] = b.up;
    if (b.heat > 0.02f) fireFor = std::max(fireFor, 1.f);
  }
  fireFor = std::max(0.f, fireFor - dt);
  if (fireFor > 0) scorched = true;
  pg.fire[0] = fireFor > 0;
  pg.fire[1] = scorched;
  pg.fire[2] = rain;
  pg.fire[3] = (float)n;
  if (fireFor > 0) {
    sound.fire = std::min(1.f, 0.9f * std::sqrt(std::max(0.f, f[1]))) * loud();
    sound.firePan = std::clamp(0.5f + 0.4f * f[2], 0.1f, 0.9f);
  }
}

bool Game::onIce(float x, float z) const {
  if (planet::body) return false;
  const planet::D3 n = W.chart.dir(x, z);
  return planet::clime(n).cold > 0.2 && std::fabs(planet::height(n) - planet::ICE) < 1e-3;
}

void Game::iceBlow(float x, float z, float E, float hole) {  // E: joule
  if (!onIce(x, z)) return;
  const planet::D3 n = W.chart.dir(x, z);
  Blow* b = nullptr;
  for (auto& o : blows) {
    const planet::D3 d = o.n - n;
    if (std::sqrt(planet::dot(d, d)) * planet::R < std::max(0.45f, 0.8f * o.hole)) b = &o;
  }
  if (!b) {
    if (blows.size() >= 60) blows.erase(blows.begin());
    Blow o;
    o.n = n;
    o.seed = std::floor(any(0, 4000));
    o.born = (float)beach.simTime;
    blows.push_back(o);
    b = &blows.back();
  }
  const float before = b->E;
  b->E += E;
  b->goal = std::clamp(std::max(0.34f * std::cbrt(b->E), 2.6f * hole), b->goal, 15.f);
  if (E > 60 || std::floor(before / 120) != std::floor(b->E / 120))
    sound.ice = std::min(1.f, 0.35f + 0.06f * std::cbrt(b->E)) * loud();
  const float r = std::min(4.5f, std::max(hole, b->E > 300 ? 0.30f * std::cbrt(b->E / 260) : 0.f));
  if (r > b->hole + (b->hole > 0 ? 0.12f : 0.f)) {
    if (!b->due) b->was = b->hole;
    b->hole = r;
    b->due = true;
  }
}

void Game::iceStep(float dt) {
  auto& pg = beach.pg;
  memset(pg.ice, 0, sizeof pg.ice);
  memset(pg.ices, 0, sizeof pg.ices);
  pg.ices[2] = W.wood.tall;
  pg.ices[3] = planet::body == planet::ROCK ? 3 + planet::rock.of : planet::wild && !planet::body;
  if (planet::body || !beach.live() || beach.liveFrames < 5) return;
  const float* e = beach.stateAt(256);
  if (e[3] != iceSeen) {
    if (e[3] > 0 && iceSeen != 0) iceBlow(e[0], e[1], e[2]);
    iceSeen = e[3] != 0 ? e[3] : -1;
  }
  const float* s = beach.stateAt(18);
  if (etchMode == 2 && s[3] == 1) iceBlow(s[0], s[2], 1100 * dt);
  const float now = (float)beach.simTime;
  std::erase_if(blows, [&](const Blow& b) { return now - b.born > 500; });
  std::vector<std::pair<double, Blow*>> o;
  for (auto& b : blows) {
    b.reach += (b.goal - b.reach) * (1 - std::exp(-11 * dt));
    const planet::D3 d = b.n - under();
    const double l = std::sqrt(planet::dot(d, d)) * planet::R;
    if (l < 60) o.push_back({ l, &b });
  }
  std::sort(o.begin(), o.end(), [](auto& a, auto& b) { return a.first < b.first; });
  const int n = (int)std::min<size_t>(16, o.size());
  for (int i = 0; i < n; i++) {
    Blow& b = *o[i].second;
    double x, z;
    W.chart.at(b.n, x, z);
    if (b.due && deed[0] == 0) {
      b.due = false;
      b.broke = now;
      deed[0] = 11;
      deed[1] = (float)i;
      sound.ice = loud();
      sound.splash = 0.6f * loud();
    }
    float *A = pg.ice[2 * i], *B = pg.ice[2 * i + 1];
    A[0] = (float)x;
    A[1] = (float)z;
    A[2] = b.due ? b.was : b.hole;
    A[3] = b.reach;
    B[0] = b.seed;
    B[1] = now - b.born;
    B[2] = b.was;
    B[3] = now - b.broke;
    if (B[3] < 0.25f) pg.ices[1] = 1;
  }
  pg.ices[0] = n;
}

// what you see of a blast, and the trees it takes
void Game::blastSeen(Vec3 p, float s) {
  const float R = 1.15f * std::pow(s, 0.6f);
  if (p.y < float(planet::ICE - W.datum) + 1.5f * R) iceBlow(p.x, p.z, 5000 * s, 0.85f * R);
  fellTrees(p, R);
  blastBuilt(p, R);
  if (plays()) shockFelt(p, s);
  if (s < 0.45f) return;
  fireFor = std::max(fireFor, 4.f);
  if (s < 8) start(FIREBALL, { p.x, p.y + 0.3f * R, p.z }, 0.9f * R, s, 3.4f + 0.9f * R);
  else {
    start(MUSHROOM, p, 1.5f * R, s, 13);
    start(FIREBALL, { p.x, p.y + 0.4f * R, p.z }, 1.3f * R, s, 4);
    flashT = 0;
    if (s > 30) {
      if (!mute) sound.thunder = loud();
      rumble = 2.5f;
      if (std::hypot(p.x - eye.x, p.z - eye.z) < 120) hitStop = 0.14f;
    }
  }
  const bool air = planet::hasAir(planet::body) && planet::body != 1 && planet::body != planet::ROCK || bubble;
  if (!bubble && s > 0.8f && p.y - float(groundAt(p.x, p.z)) < 1.2f * R && p.y > -W.datum - 0.5) {
    const Vec3 foot{ p.x, groundAt(p.x, p.z), p.z };
    if (air) start(DUST, foot, R, s, 3.5f + 0.8f * R, {}, {}, 0, 0.05f);
    if (air && s < 8) start(PLUME, foot, 0.75f * R, s, 11 + 2 * R, {}, {}, 0, 0.7f);
  }
  if (s > 0.8f) start(SHELL, { p.x, p.y + 0.3f, p.z }, 0.6f * R, 1, 0.35f + 0.05f * R);
}

const planet::Wood::Tree* Game::palmAt(int place) const {
  const auto& w = W.wood;
  if (place < 0 || place >= (int)w.placed.size() || w.placed[place] < 0) return nullptr;
  const auto& t = w.t[w.placed[place]];
  return t.kind >= 24 ? &t : nullptr;
}

bool Game::touchDrift(float kick) {
  const float* s = beach.stateAt(23);
  const auto* t = s[0] > 0.5f ? palmAt(int(s[0]) - 1) : nullptr;
  if (!t || t->kind != 36) return false;
  const std::array<int, 3> who{ t->face, t->i, t->j };
  if (W.wood.cuts.count(who)) return true;
  for (auto& f : falling)
    if (f.who == who) return true;
  falling.insert(falling.begin(), Fell{ who, 0, 1.5708f - yaw, kick });
  return true;
}

// one blow of the axe: into the palm you look at, else into what lies there
void Game::swing() {
  const float* s = beach.stateAt(23);
  const auto* t = s[0] > 0.5f && s[3] < 2.6f ? palmAt(int(s[0]) - 1) : nullptr;
  jerk(0.05f);
  if (t && t->kind == 36) {
    touchDrift(-1);
    sound.chop = 0.8f * loud();
    return;
  }
  deed[1] = 0.04f;
  if (!t) {
    const float* h = beach.stateAt(18);
    if (h[3] == 1 && beach.stateAt(22)[0] < 3.4f) iceBlow(h[0], h[2], 75);
    deed[0] = 8;
    sound.thud = (beach.stateAt(18)[3] > 2.5f && beach.stateAt(22)[0] < 3.4f ? 0.7f : 0.15f) * loud();
    return;
  }
  auto& w = W.wood;
  const std::array<int, 3> who{ t->face, t->i, t->j };
  planet::Cut& c = w.cuts[who];
  if (t->kind >= 26) {
    bite(*t, who, s);
    return;
  }
  if (c.deep >= 1) return;
  const planet::Palm p(t->kind, t->y, t->size);
  if (c.deep <= 0) {
    c.at = std::clamp(s[1], 0.10f / p.H, 0.85f);
    c.side = s[2];
  }
  c.deep += axeBite * 0.038f / (2 * p.thick(c.at));
  deed[0] = 9;
  sound.chop = 0.8f * loud();
  w.dirty = w.now = W.dirty = true;
  if (c.deep > 0.93f || p.load(c.at, c.deep, c.side, grav()) > 4.5e7f) {
    c.deep = std::min(c.deep, 0.98f);
    falling.push_back({ who, c.at, c.side, 0, true });
    sound.creak = loud();
  }
}

void Game::fallNext() {  // once a frame, when no other deed is done in it
  if (deed[0] == 0 && !planet::body && !bubble && playable()) {
    // driftwood you reach for, burn or walk into
    if (beach.stateAt(18)[3] == 6 && (etchMode == 2 || power != AXE && power != HAMMER && in.left && beach.stateAt(23)[3] < 4))
      touchDrift(0);
    if (++driftLook % 8 == 0 && falling.empty())
      for (const auto& t : W.wood.t)
        if (t.kind == 36) {
          const planet::D3 d = t.n - under();
          if (planet::dot(d, d) > 9 / (planet::R * planet::R) || W.wood.cuts.count({ t.face, t.i, t.j })) continue;
          double x, z;
          W.chart.at(t.n, x, z);
          const planet::D3 a = planet::unit(t.n + planet::D3{ t.along[0], t.along[1], t.along[2] } * (1 / planet::R));
          double x1, z1;
          W.chart.at(a, x1, z1);
          const double ax = x1 - x, az = z1 - z, q = std::clamp((eye.x - x) * ax + (eye.z - z) * az, -2.4 * t.size, 2.4 * t.size);
          if (std::hypot(eye.x - x - q * ax, eye.z - z - q * az) < 0.9) {
            falling.push_back({ { t.face, t.i, t.j }, 0, 0, 0 });
            break;
          }
        }
  }
  if (falling.empty() || deed[0] != 0) return;
  const Fell f = falling.front();
  falling.erase(falling.begin());
  auto& w = W.wood;
  for (size_t i = 0; i < w.placed.size(); i++)
    if (w.placed[i] >= 0) {
      const auto& t = w.t[w.placed[i]];
      if (t.kind < 24 || t.face != f.who[0] || t.i != f.who[1] || t.j != f.who[2]) continue;
      if (t.kind == 36) {
        if (w.cuts.count(f.who)) return;
        deed[0] = 12;
        deed[1] = (float)i;
        deed[2] = f.kick;
        deed[3] = f.side;
        w.cuts[f.who] = { 0, 1, 0 };
        w.dirty = w.now = W.dirty = true;
        beach.logs = true;
        return;
      }
      if (t.kind >= 26) {
        topple(t, f);
        return;
      }
      deed[0] = 7;
      deed[1] = (float)i;
      deed[2] = f.at + 2 * std::floor(std::clamp(f.kick, 0.f, 12.f) * 10);
      deed[3] = f.side;
      w.cuts[f.who] = { f.at, 1, f.side };
      w.dirty = w.now = W.dirty = true;
      beach.logs = true;
      sound.rock = 0.7f * loud();
      return;
    }
}

void Game::fellTrees(Vec3 p, float R) {
  if (planet::body || R < 0.9f) return;
  const planet::D3 n = W.chart.dir(p.x, p.z);
  const double r = 1.7 * R / planet::R;
  // a palm comes down whole, away from the blast
  for (auto& t : W.wood.t)
    if (t.kind >= 0) {
      const planet::D3 d = t.n - n;
      if (planet::dot(d, d) < r * r) {
        if (t.kind == 37 || t.kind == 38 || t.kind < 24) {
          t.kind = -1;
          W.wood.dirty = true;
          continue;
        }
        const std::array<int, 3> who{ t.face, t.i, t.j };
        auto it = W.wood.cuts.find(who);
        if (it != W.wood.cuts.end() && it->second.deep >= 1 || falling.size() > 12) continue;
        double x, z;
        W.chart.at(t.n, x, z);
        if (t.kind == 36) {
          falling.push_back({ who, 0, std::atan2(float(z) - p.z, float(x) - p.x),
                              std::min(6.f, 3 * R / std::max(0.5f, float(std::hypot(x - p.x, z - p.z)))) });
          continue;
        }
        if (t.kind == 31 || t.kind == 35) continue;
        const bool other = t.kind >= 26;
        const planet::Bole o(other ? t.kind : 28, t.breed, t.y, t.size);
        if (other && R < 1.6f * o.thick) continue;  // a giant does not notice
        const planet::Palm k(t.kind, t.y, t.size);
        const float yaw_ = planet::Palm::part(t.y * 127.1f) * 6.2832f, dx = float(x) - p.x, dz = float(z) - p.z,
                    l = std::max(0.3f, std::hypot(dx, dz));
        falling.push_back({ who, other ? std::min(0.45f, 0.3f * o.fork) : std::min(0.35f / k.H, 0.5f),
                            std::atan2(std::cos(yaw_) * dz - std::sin(yaw_) * dx, std::cos(yaw_) * dx + std::sin(yaw_) * dz),
                            std::min(9.f, 4 * R / l) });
        sound.creak = 0.7f * loud();
      }
    }
}

void Game::meteor(Vec3 to, float strength, float R, float wait, Vec3 from) {
  const float l = std::sqrt(from.x * from.x + from.y * from.y + from.z * from.z), T = std::max(0.2f, l / 48);
  start(METEOR, add(to, from), R, strength, T, {}, { -from.x / T, -from.y / T, -from.z / T }, strength, wait);
}

void Game::bomb(int type, float size, float speed, int what, float after, float strength) {
  if (spawn[3] != 0) return;
  toss(type, size, speed);
  fuses.push_back({ slot, what, beach.simTime + after, strength });
}

void Game::poured_() {
  if (planet::body) beach.wetMoon = true;
}

void Game::openBubble() {
  if (bubble || !deep() || beach.live()) return;
  bubble = true;
  bubbleAt = eye.y + W.datum;
  vel = {};
  tell("You float. The sandbox works here: RMB makes a ball of your material, R B C V X Z throw things. F flies on.", 9);
}

float Game::offTarget() const {
  const planet::D3 o = other();
  const Frame3 q = frame3();
  const double l = std::sqrt(planet::dot(o, o));
  return float(std::acos(std::clamp(planet::dot(o, q.F) / l, -1.0, 1.0)) -
               std::asin(std::min(1.0, planet::RB[planet::partner()] / l)));
}

void Game::blowUp() {
  const char* n = planet::body ? "planet" : "moon";
  char t[140];
  Lost& l = lost[planet::partner()];
  if (l.on) {
    snprintf(t, sizeof t, "The %s is in pieces already. The power \"Put it back\" mends it.", n);
    tell(t);
    return;
  }
  const planet::D3 o = other();
  const bool low = planet::dot(planet::unit(o), under()) < 0.02 && !inSpace;
  if (low || offTarget() > 0.21f) {
    if (low) snprintf(t, sizeof t, "The %s is below the horizon. [ and ] change the time of day.", n);
    else snprintf(t, sizeof t, "Look at the %s first.", n);
    tell(t);
    return;
  }
  l = { true, false, 0.001f, any(0.05f, 0.95f), 0 };
  snprintf(t, sizeof t, "The %s is coming apart. Its pieces are on their way to you.", n);
  tell(t, 6);
  sound.boom = 0.5f * loud();
}

void Game::debris(Lost& l, float dt) {
  const float was = l.age;
  if (l.back) {
    l.age = std::min(l.age, 30.f) - 5 * dt;
    if (l.age <= 0) l = {};
    return;
  }
  l.age += dt;
  const float a = l.age;
  auto at = [&](float t) { return was < t && a >= t; };
  const bool ground = playable() && !bubble;
  if (at(SPLIT)) {
    skyFlash = 5;
    jerk(0.5f);
    sound.boom = loud();
  }
  if (at(6)) {
    sound.thunder = loud();
    sound.boom = loud();
    rumble = 2.2f;
    jerk(1);
    if (ground) {
      tell("The shock wave", 3);
      const planet::D3 o = planet::unit(other()), n = under();
      planet::D3 cx, cz;
      W.chart.axes(n, cx, cz);
      const float x = -(float)planet::dot(o, cx), z = -(float)planet::dot(o, cz), h = std::max(0.2f, std::hypot(x, z));
      const Vec3 f{ x / h, 0, z / h };
      start(PUSH, add(eye, f, -14), 46, 34, 0.5f, f);
      start(QUAKE, { eye.x, groundAt(eye.x, eye.z), eye.z }, 19, 5, 3);
      for (int i = 0; i < 6; i++) start(SHELL, add(eye, f, -16.f + 4 * i), 4, 1, 0.8f, {}, {}, 0, 0.08f * i);
    }
  }
  // a great piece comes down behind the horizon
  for (int i = 0; i < FALLING; i++)
    if (at(22.f + 5 * i)) {
      skyFlash = 3.2f - 0.3f * i;
      rumble = 2.5f;
      arrives = beach.simTime + 2.5;
      jerk(0.5f);
    }
  if (ground && a > 10 && a < 46)
    if (const int n = int((a - 10) / 1.5f); n >= l.said) {
      l.said = n + 1;
      const float an = any(0, 6.283f), d = any(6, 15), x = eye.x + d * std::cos(an), z = eye.z + d * std::sin(an);
      const bool big = n == 9 || n == 17;
      meteor({ x, groundAt(x, z), z }, big ? 9.f : any(0.6f, 2.4f), big ? 1.6f : any(0.2f, 0.6f), 0,
             { any(-40, 40), 60, any(-40, 40) });
    }
}

// ---- using one. press: the key has just gone down
void Game::use(int P, bool press, float dt) {
  switch (P) {  // these work anywhere
    case BLOWUP:
      if (press) blowUp();
      return;
    case PUTBACK:
      if (!press) return;
      if (gone()) {
        lost[planet::partner()].back = true;
        tell("Time runs backwards out there.", 3);
      } else tell("Nothing is broken up there.");
      return;
    case FREEZE:
      if (press) {
        frozen = !frozen;
        sound.ice = 0.3f * loud();
        tell(frozen ? "Time stands still" : "Time goes on", 2);
      }
      return;
    case SLOW:
      if (press) {
        slowTo = slowTo < 1 ? 1.f : 0.2f;
        tell(slowTo < 1 ? "Slow motion" : "Normal speed", 2);
      }
      return;
    case LEAP:
      if (!press) return;
      if (fly) tell("Land first (F).");
      else {
        airborne = true;
        jump = 14 * std::sqrt(std::max(0.2f, grav() / 9.81f));
      }
      return;
    case LASER: etchMode = 2; return;
  }
  if (!playable()) {
    if (press) {
      openBubble();
      if (!bubble && !beach.live()) tell("Come down to the ground first.");
    }
    return;
  }
  const Vec3 d = fwd(), flat{ std::sin(yaw), 0, std::cos(yaw) };
  const float* hit = beach.stateAt(18);
  if (bubble && (P >= SHAKEN && P <= TSUNAMI || P == AIRSTRIKE || P == ROCKETJUMP || P == NUKE)) {
    if (press) tell("That one needs ground under it.");
    return;
  }
  switch (P) {  // these work for as long as you hold the key
    case CHISEL: etchMode = 1; return;
    case AXE:
      if ((swingIn -= dt) <= 0) {
        swingIn = 0.42f;
        swing();
      }
      return;
    case CANNON:
      if ((shotIn -= dt) <= 0 && spawn[3] == 0) {
        shotIn = 0.11f;
        toss(1, any(0.09f, 0.14f), 26 / std::max(0.2f, set_[Settings::THROW]));
        sound.thud = 0.35f * loud();
      }
      return;
    case GROW:
    case SHRINK:
      deed[0] = P == GROW ? 2.f : 3.f;
      deed[1] = dt;
      ray = { BEAM,
              add(add(eye, right(), 0.16f), { 0, -0.2f, 0 }),
              0.012f,
              1,
              0.5f,
              1,
              hit[3] > 0.5f ? Vec3{ hit[0], hit[1], hit[2] } : add(eye, d, 40),
              {},
              0.5f,
              0 };
      rayOn = true;
      return;
    case TRACTOR: tractor = true; return;
  }
  if (!press) return;
  if (P == PLANCKDIVE) {
    if (beach.diveDraw) diveInto();
    else tell("The graphics driver is still preparing the dive. A moment please.");
    return;
  }
  Vec3 p = spot();
  picked = std::max(picked, 3.f);  // the ring stays a while where it was used
  switch (P) {  // what you hear of it; the others are heard by what they do
    case CANBOMB: case CRATEBOMB: case CLUSTER: case DEPTHS: sound.thud = 0.3f * loud(); break;
    case IMPLODE: case BLACKHOLE: case TWISTER: case AIRSTRIKE: case ONEMETEOR: case SHOWER: case ORBITAL: sound.hiss = 0.5f * loud(); break;
    case RAISE: case SINK: case ERUPT: case SHAKEN: sound.rock = 0.8f * loud(); break;
    case SPOUT: case FLOODED: case DRAINED: case SPIN: case PART: sound.splash = 0.6f * loud(); break;
    case ZEROG: case FLIPG: case DOME: sound.ice = 0.25f * loud(); break;
  }
  switch (P) {
    case CANBOMB: bomb(4, sizes[4], 9, 0, 2, 1.1f); break;
    case CRATEBOMB: bomb(3, 0.2f, 7, 0, 5, 2.4f); break;
    case CLUSTER: bomb(2, 0.16f, 11, 1, 1.8f, 1); break;
    case DEPTHS: bomb(1, 0.16f, 8, 0, 3, 2.2f); break;
    case IMPLODE:
      start(HOLE, { p.x, p.y + 1.1f, p.z }, 0.7f, 420, 1.3f);
      blastAfter(1.35f, { p.x, p.y + 0.2f, p.z }, 2.6f);
      break;
    case NUKE:
      p = spot(15, 17);
      if (std::hypot(p.x - eye.x, p.z - eye.z) < 12) {
        p = { eye.x + flat.x * 14, 0, eye.z + flat.z * 14 };
        p.y = groundAt(p.x, p.z);
      }
      meteor(p, 36, 0.35f, 0, { -flat.x * 7, 120, -flat.z * 7 });
      sound.hiss = 0.7f * loud();
      tell("Incoming", 2);
      break;
    case AIRSTRIKE:
      for (int i = 0; i < 9; i++) {
        const float k = 1.6f * i, x = p.x + flat.x * k, z = p.z + flat.z * k;
        meteor({ x, i ? groundAt(x, z) : p.y, z }, 1.3f, 0.14f, 0.16f * i, { -flat.x * 14, 48, -flat.z * 14 });
      }
      break;
    case ONEMETEOR: meteor(p, 3.2f, 0.7f, 0); break;
    case SHOWER:
      for (int i = 0; i < 16; i++) {
        const float a = any(0, 6.283f), r = 9 * std::sqrt(any(0, 1)), x = p.x + r * std::cos(a), z = p.z + r * std::sin(a);
        meteor({ x, bubble ? p.y : groundAt(x, z), z }, any(0.6f, 2), any(0.18f, 0.5f), 0.6f * i + any(0, 0.3f));
      }
      break;
    case THUNDER:
      start(BOLT, add(p, { any(-9, 9), 60, any(-9, 9) }), 5, 1, 0.45f, p);
      flashT = 0;
      sound.thunder = loud();
      blastAfter(0.02f, p, 0.9f);
      break;
    case ORBITAL:
      start(BEAM, add(p, { 0, 90, 0 }), 0.35f, 1, 2.8f, { p.x, p.y - 4, p.z });
      for (int i = 0; i < 8; i++) blastAfter(0.25f + 0.3f * i, { p.x, p.y - 0.35f * i, p.z }, 1.1f);
      break;
    case CAMPFIRE:
      if (hit[3] != 1 && hit[3] != 3 || beach.stateAt(22)[0] > 14) {
        tell("Look at dry ground near you.");
        break;
      }
      deed[0] = 10;
      fireFor = 5;
      sound.thud = 0.6f * loud();
      break;
    case HAMMER:
      if (beach.stateAt(18)[3] == 6 && beach.stateAt(22)[0] < 4.6f && touchDrift(1.5f)) {
        sound.thud = 0.8f * loud();
        jerk(0.1f);
        break;
      }
      deed[0] = 1;
      deed[1] = 4;
      if (hit[3] == 1 && beach.stateAt(22)[0] < 4.6f) iceBlow(hit[0], hit[2], 130);
      (hit[3] > 2.5f && beach.stateAt(22)[0] < 4.6f ? sound.rock : sound.thud) = 0.8f * loud();
      jerk(0.1f);
      break;
    case SHOVE:
      start(PUSH, add(eye, d, -0.5f), 13, 190, 0.22f, d);
      for (int i = 0; i < 2; i++)
        start(SHELL, add(eye, d, 2.2f + 2 * i), 0.5f, 1, 0.45f, {}, { d.x * 9, d.y * 9, d.z * 9 }, 0, 0.08f * i);
      sound.boom = 0.25f * loud();
      break;
    case BLACKHOLE: start(HOLE, add(p, { 0, bubble ? 0.f : 2, 0 }), 1.1f, 170, 14); break;
    case TWISTER: start(TORNADO, p, 5, 17, 25, {}, { flat.x * 0.8f, 0, flat.z * 0.8f }); break;
    case ZEROG: start(FLOATS, p, 6, 1, 25); break;
    case FLIPG: start(FLIPPED, p, 5, 1, 9); break;
    case DOME: start(SHIELD, { eye.x, eye.y - (bubble ? 0.f : 1.4f), eye.z }, 3.6f, 1, 30); break;
    case SHAKEN:
      start(QUAKE, { eye.x, groundAt(eye.x, eye.z), eye.z }, 19, 9, 8);
      shakeFor = 8;
      break;
    case RAISE: start(HILL, p, 3.6f, 1.2f, 2.5f); break;
    case SINK: start(PIT, p, 3.2f, 1.6f, 2.5f); break;
    case ERUPT:
      start(VOLCANO, p, 4.5f, 11, 30);
      cutOnce = true;
      break;
    case SPOUT:
      start(GEYSER, p, 1.2f, 15, 14);
      poured_();
      break;
    case FLOODED:
      start(FLOOD, p, 6, 0.16f, 8);
      poured_();
      break;
    case DRAINED: start(DRAIN, p, 7, 0.5f, 10); break;
    case SPIN:
      if (beach.stateAt(9)[3] > 0 || hit[3] == 2) start(WHIRL, p, 6, 5, 25);
      else tell("Look at the water.");
      break;
    case PART: start(PARTING, { eye.x, p.y, eye.z }, 19, 1.7f, 40, flat); break;
    case TSUNAMI:
      if (planet::body) tell("There is no sea here.");
      else show(TIDE);
      break;
    case ROCKETJUMP:
      if (fly) {
        tell("Land first (F).");
        break;
      }
      blastAfter(0, { eye.x, eye.y - 1.6f, eye.z }, 0.8f);
      airborne = true;
      jump = 11.5f * std::sqrt(std::max(0.2f, grav() / 9.81f));
      break;
  }
}

// once a frame: keys, fuses, and everything that flies or burns out
void Game::powers(float dt) {
  etchMode = 0;
  tractor = rayOn = false;
  deed[0] = 0;
  toldFor -= dt;
  picked -= dt;
  skyFlash *= std::exp(-1.6f * dt);
  rumble -= dt;
  hitStop -= dt;
  const float t = std::min(dt, 0.05f) * timeRate();
  if (!editing && !menuOpen) {
    if (in.hit['O']) {
      power = (power + 1) % POWERS;
      picked = 6;
    }
    if (in.hit['I']) {
      power = (power + POWERS - 1) % POWERS;
      picked = 6;
    }
    if (in.hit['J']) use(BLOWUP, true, dt);
    const bool down = in.use || in.key['Y'];
    if (down) use(power, !using_, dt);
    using_ = down && !(bubble && !playable());
    if (in.key['L']) use(LASER, false, dt);
  } else using_ = false;
  if (etchMode > 0 && playable()) cutOnce = true;
  if (gone()) debris(lost[planet::partner()], t);
  if (arrives > 0 && beach.simTime >= arrives) {
    arrives = -1;
    sound.boom = loud();
    jerk(0.6f);
  }
  if (rumble > 0) jolt = std::max(jolt, 0.22f * set_[Settings::SHAKE]);
  if ((shakeFor -= t) > 0 && t > 0) {
    jolt = std::max(jolt, 0.35f * set_[Settings::SHAKE]);
    if (rand() % 22 == 0) sound.boom = 0.35f * loud();
  }
  swingIn = std::max(0.f, swingIn - (using_ ? 0 : dt));
  if (!playable()) return;
  ravage(t);
  if (!fuses.empty() && t > 0 && (tickIn -= t) <= 0) {  // the next bomb ticks, faster and faster
    double left = 9;
    for (const Fuse& f : fuses) left = std::min(left, f.at - beach.simTime);
    tickIn = std::clamp(0.2f * (float)left, 0.07f, 0.5f);
    sound.clang = 0.10f * loud();
  }
  for (size_t i = 0; i < fuses.size(); i++)
    if (beach.simTime >= fuses[i].at) {  // one a frame
      const Fuse f = fuses[i];
      const float* b = beach.stateAt(32 + f.slot);
      fuses.erase(fuses.begin() + i);
      if (b[3] < 0.5f) break;
      const Vec3 p{ b[0], b[1], b[2] };
      deed[0] = 6;
      deed[2] = (float)f.slot;
      blastAfter(0, p, f.strength);
      if (f.what == 1)
        for (int k = 0; k < 8; k++) {
          const float a = k * 0.785f + any(-0.3f, 0.3f), r = any(2, 4.5f), x = p.x + r * std::cos(a), z = p.z + r * std::sin(a);
          meteor({ x, bubble ? p.y : groundAt(x, z), z }, any(0.6f, 1), 0.09f, 0.1f + 0.07f * k, { p.x - x, 5, p.z - z });
        }
      break;
    }
  fallNext();
  tipOn(t);
  std::vector<Effect> done, more;
  for (Effect& e : fx) {
    e.age += t;
    if (e.age < 0) continue;
    if (e.kind == VOLCANO && e.age > 0.8f && e.age < e.life - 1.5f && (e.seed -= t) < 0) {
      e.seed = any(0.25f, 0.6f);
      more.push_back(e);
    }
    if (e.kind == TORNADO) {
      e.v.x += any(-1, 1) * 2.2f * t;
      e.v.z += any(-1, 1) * 2.2f * t;
    }
    e.p = add(e.p, e.v, t);
    if (e.age >= e.life && e.blow > 0) done.push_back(e);
  }
  fx.erase(std::remove_if(fx.begin(), fx.end(), [](const Effect& e) { return e.age >= e.life; }), fx.end());
  for (auto& e : done) blastAfter(0, e.p, e.blow);
  for (auto& e : more) {  // a volcano throws fire and rocks
    const float up = groundAt(e.p.x, e.p.z) + std::min(0.09f * e.age, 2.6f), a = any(0, 6.283f);
    start(FIREBALL, { e.p.x, std::max(e.p.y, up), e.p.z }, any(0.9f, 1.6f), 1, any(0.9f, 1.5f), {}, { 0, 3.5f, 0 });
    later({ beach.simTime,
            1,
            any(0.07f, 0.2f),
            { e.p.x, std::max(e.p.y, up) + 1, e.p.z },
            { 4 * std::cos(a), any(8, 13), 4 * std::sin(a) },
            false });
  }
}

// ---- rings that lie on the ground: where you dig and how wide, how far the chosen power reaches, where something comes down
void Game::marks(std::vector<Effect>& list, float dt) {
  markFor = markWide > 0 && brush != markWide ? 1.5f : std::max(0.f, markFor - dt);
  markWide = brush;
  if (!set_.on(Settings::MARKS) || editing || menuOpen || dive.on || !(in.look || testing)) return;
  auto ring = [&](Vec3 p, float R, Vec3 c, float near_ = 0, bool look = false) {
    if (list.size() < 22 && R > 0) list.push_back({ MARK, p, R, near_, 0, 1, c, {}, look ? 1.f : 0.f, 0 });
  };
  const Vec3 PALE{ 1, 0.96f, 0.86f }, BLUE{ 0.35f, 0.85f, 1 }, VIOLET{ 0.62f, 0.16f, 1 }, RED{ 1, 0.07f, 0.02f };
  if (surv && surv->inCave) {  // the pickaxe, on whatever wall it would hit
    Vec3 at;
    int what;
    if (surv->hand < 0) return;
    const Survival::Tool t = Survival::tool(surv->hand);
    if (t.mine > 0 && blocked(surv->caveEye, add(surv->caveEye, fwd(), t.reach), at, what)) ring(at, 0.36f * (0.88f + 0.12f * t.mine), PALE);
    return;
  }
  if (!playable()) return;
  for (const Effect& e : fx)  // it comes down there, and the inner ring closes until it does
    if (e.kind == METEOR && e.blow >= 3)
      ring(add(e.p, e.v, e.life - std::max(e.age, 0.f)), 1.15f * std::pow(e.blow, 0.6f), RED, std::clamp(e.age / e.life, 0.01f, 1.f));
  if (bubble || plays()) return;
  if (picked > 0) {
    static constexpr struct {
      int p;
      float R;
    } REACH[] = { { IMPLODE, 2 },  { NUKE, 9.9f }, { ONEMETEOR, 2.3f }, { SHOWER, 9 }, { THUNDER, 1.1f }, { ORBITAL, 1.2f }, { BLACKHOLE, 5 },
                  { TWISTER, 5 },  { ZEROG, 6 },   { FLIPG, 5 },        { RAISE, 3.6f }, { SINK, 3.2f },  { ERUPT, 4.5f },   { SPOUT, 1.2f },
                  { FLOODED, 6 },  { DRAINED, 7 }, { SPIN, 6 } };
    for (const auto& o : REACH)
      if (o.p == power) ring(power == NUKE ? spot(15, 17) : spot(), o.R, VIOLET);  // sand and grass have neither this colour
  }
  const float *hit = beach.stateAt(0), *over = beach.stateAt(18);
  if (hit[3] < 0.5f || etchMode > 0) return;
  const Vec3 at{ hit[0], hit[1], hit[2] };
  const float far_ = std::hypot(at.x - eye.x, std::hypot(at.y - eye.y, at.z - eye.z));
  if (sandboxOn) {
    if (far_ < 6) ring(at, (float)sandbox::DigRadius, PALE, 0, true);
  } else if (shovel) {
    if (far_ < 2.7f && load == 0) ring(at, BITE, PALE, 0, true);
  } else if (!held) {
    if (tool[0] > 0 || markFor > 0 && !fly) ring(at, brush, BLUE, 0, true);
    if (tool[0] <= 0 && far_ < 3.6f && over[3] < 1.5f) ring(at, std::clamp(0.18f * brush / 0.35f, 0.075f, 0.34f), PALE, 0, true);
  }
}

// ---- for the card: those that act first, then what is only seen
void Game::powerNumbers(Globals& g, float dt) {
  std::vector<Effect> list;
  const Vec3 d = fwd(), r = right(), u = cross(r, d);
  const float* s = beach.stateAt(18);
  std::fill_n(g.boom, 4, 0.f);
  if (playable()) {
    // the farthest first, so that nearer smoke lies over it
    std::vector<const Effect*> seen;
    for (auto& e : fx) seen.push_back(&e);
    auto away = [&](const Effect* e) { return std::hypot(e->p.x - eye.x, e->p.y - eye.y, e->p.z - eye.z); };
    std::stable_sort(seen.begin(), seen.end(), [&](auto* a, auto* b) { return away(a) > away(b); });
    // the light of a blast on what stands round it. It cools as in shaders/fx.frag
    for (auto* e : seen) {
      if (e->age < 0 || (e->kind != FIREBALL && e->kind != MUSHROOM)) continue;
      const float cool = e->kind == MUSHROOM ? 0.72f : 1.5f / (0.30f + 0.34f * std::sqrt(e->R)),
                  w = 2.2f * e->R * e->R * std::exp(-cool * e->age);
      if (w < 0.01f || w <= g.boom[3]) continue;
      g.boom[0] = e->p.x;
      g.boom[1] = e->p.y + e->R * (0.4f + 0.9f * (1 - std::exp(-0.6f * e->age)));
      g.boom[2] = e->p.z;
      g.boom[3] = w;
    }
    for (int acting = 1; acting >= 0; acting--) {
      auto one = [&](const Effect* e) { return e->age >= 0 && (e->kind < FIREBALL) == (acting == 1); };
      // when there are too many, the farthest are left out
      int over = (int)std::count_if(seen.begin(), seen.end(), one) - ((acting ? 16 : 18) - (int)list.size());
      for (auto* e : seen)
        if (one(e) && over-- <= 0) list.push_back(*e);
      if (acting && tractor) list.push_back({ PULLED, add(eye, d, 4.2f), 13, 1, 1, 2, {}, {}, 0, 0 });
      if (acting) g.powN[0] = (float)list.size();
    }
    for (auto& f : fuses) {
      const float* b = beach.stateAt(32 + f.slot);
      if (b[3] > 0.5f && list.size() < 21) list.push_back({ SPARK, { b[0], b[1] + 0.12f, b[2] }, 0.22f, 1, 1, 2, {}, {}, 0, 0 });
    }
    if (rayOn) list.push_back(ray);
  }
  marks(list, dt);
  if (etchMode == 2) {
    const float far_ = playable() && s[3] > 0.5f ? std::hypot(s[0] - eye.x, std::hypot(s[1] - eye.y, s[2] - eye.z)) : 120.f;
    beamFar = far_;
    for (int k = -1; k < 2; k += 2)
      list.push_back(
          { BEAM, add(add(add(eye, r, 0.07f * k), u, -0.055f), d, 0.1f), 0.006f, 0, 0.5f, 1, add(eye, d, far_), {}, 0, 0 });
  }
  beamBuilt(dt, beamFar);
  beamRocks(dt);
  beamWood(dt);
  g.powN[1] = (float)std::min<size_t>(24, list.size());
  g.powN[2] = dt;
  g.powN[3] = cutOnce;
  for (size_t i = 0; i < list.size() && i < 24; i++) {
    const Effect& e = list[i];
    float *A = g.powA[i], *B = g.powB[i], *C = g.powC[i];
    A[0] = e.p.x;
    A[1] = e.p.y;
    A[2] = e.p.z;
    A[3] = (float)e.kind;
    B[0] = e.R;
    B[1] = e.S;
    B[2] = e.age;
    B[3] = e.life;
    Vec3 c = e.c;
    if (e.kind == METEOR)
      c = add(e.p, e.v, -std::min(14 * e.R + 2, 12.f) / std::max(0.1f, std::sqrt(e.v.x * e.v.x + e.v.y * e.v.y + e.v.z * e.v.z)));
    C[0] = c.x;
    C[1] = c.y;
    C[2] = c.z;
    C[3] = e.seed;
  }
  burn(std::min(dt, 0.05f) * timeRate(), g.weather[0] * (1 - 0.85f * (float)planet::step(0.4, 0.7, beach.pg.clime[3])));
  iceStep(std::min(dt, 0.05f) * timeRate());
  const float k = brush / 0.35f;
  g.etch[0] = etchMode;
  g.etch[1] = std::clamp((etchMode == 2 ? 0.017f : 0.022f) * k, 0.011f, 0.10f);
  g.etch[2] = etchMode == 2 ? 0.026f : 0.036f;
  g.etch[3] = etchMode > 0 && etching;
  etching = etchMode > 0 && playable();
  memcpy(g.act, deed, 16);
  deed[0] = 0;
  const Lost& l = lost[planet::partner()];
  g.gone[0] = l.on ? std::max(l.age, 0.001f) : 0;
  g.gone[1] = l.seed;
  g.gone[2] = skyFlash;
  g.gone[3] = std::floor(away() ? star_.heat : 0) + 0.99f * star_.warp;  // the sun of another star, and the jump there
  rockNumbers();
}

// ---- the page of the Esc menu (Tab opens it), and what the screen says about powers
void Game::powerPage() {
  // a case of tools: one drawer for each kind, and in it a key for every power, with its sign
  const int names = 126, gap = 8, many = std::clamp((ui.cw - names) / 158, 2, 6), bw = (ui.cw - names + gap) / many - gap, bh = 42, step = bh + 6;
  for (int i = 0; i < POWERS;) {
    const char* group = POWER[i].group;
    int n = 1;
    while (i + n < POWERS && !strcmp(POWER[i + n].group, group)) n++;
    const int rows = (n + many - 1) / many, y = ui.cy, h = rows * step + 6;
    ui.matter(ui.cx0() - 8.f, (float)y, ui.cw + 14.f, (float)h, UI::WELL, 0, 1, i);
    ui.text(ui.cx0() + 4.f, y + 6 + (bh - ui.high[UI::SUB]) / 2.f, group, UI::ACCENT, 1, 1.1f);
    for (int k = 0; k < n; k++) {
      const int p = i + k;
      const float X = float(ui.cx0() + names + k % many * (bw + gap)), Y = float(y + 6 + k / many * step);
      if (ui.over(X, Y, (float)bw, (float)bh)) ui.tip = std::string(POWER[p].name) + ". " + POWER[p].what;
      if (ui.powerKey(POWER[p].name, p, X, Y, (float)bw, (float)bh, p == power)) {
        power = p;
        picked = 6;
        setMenu(false);
        return;
      }
    }
    ui.cx = ui.cx0();
    ui.cy = y + h + 8;
    i += n;
  }
  ui.cy += 4;
  ui.words(
      "Click one to take it. Y or the middle mouse button uses it, O and I go to the next and the last, Tab opens this list. "
      "L: laser eyes. J: blow up what is in the sky.");
}

void Game::powerPanels(int w, int h) {
  if (frozen && !dive.on) ui.rect(0, 0, (float)w, (float)h, 0.35f, 0.60f, 1, 0.07f);  // you see that time stands still
  if (toldFor > 0) {
    const float x = (w - ui.textW(told)) / 2.f, y = h * 0.16f;
    ui.chip(x - 10, y - 5, ui.textW(told) + 20.f, ui.lineH + 10.f, 0.75f * std::clamp(toldFor * 2, 0.f, 1.f));
    ui.text(x, y, told, 1, 1, 1, std::clamp(toldFor * 2, 0.f, 1.f));
  }
  if (roadToolInfo[0]) {
    const float x = 16.f, y = h - ui.lineH - 14.f, tw = ui.textW(roadToolInfo);
    ui.chip(x, y, tw + 16.f, ui.lineH + 8.f, 0.72f);
    ui.text(x + 8.f, y + 4.f, roadToolInfo, 0.95f, 0.98f, 1.f);
  }
  char t[260];
  if (picked > 0) snprintf(t, sizeof t, "%s: %s   Y = use   O / I = other   Tab = list", POWER[power].name, POWER[power].what);
  else snprintf(t, sizeof t, "Y  %s%s", POWER[power].name, frozen ? "   time stands still" : slowTo < 1 ? "   slow motion" : "");
  const float x = w - ui.textW(t) - 20.f, y = h - ui.lineH - 12.f - (picked > 0 && hint > 0 ? ui.lineH + 10.f : 0.f);
  ui.chip(x, y, ui.textW(t) + 14.f, ui.lineH + 8.f, 0.6f);
  ui.text(x + 7, y + 4, t, 0.9f, 0.96f, 1);
}
