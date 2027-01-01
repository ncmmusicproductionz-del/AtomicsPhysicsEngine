// Felling every tree that is not a palm: the axe bites a mouth into the trunk, the wood creaks and gives, and the tree turns over
// its last fibres like a pole that is let go, faster and faster, until its crown or its trunk meets the ground. What stood there
// is broken. Then it lies until somebody trims it and cuts it up. (Palms are chains of stiff bodies on the card: power.comp.)
// The state of a tree is its planet::Cut; the shapes are in shaders/broad.glsl. Included by app.cpp.

// a place on the part of the tree that has come off: y metres up its trunk, out metres towards the ground
Vec3 Game::onTrunk(const planet::Wood::Tree& t, const planet::Cut& c, float y, float out) const {
  const planet::Bole o(t.kind, t.breed, t.y, t.size);
  double x, z;
  W.chart.at(t.n, x, z);
  // no trunk is straight: how far this place is beside the cut
  float x0, z0, x1, z1;
  o.bent(c.at, x0, z0);
  o.bent(y, x1, z1);
  x1 -= x0, z1 -= z0;
  const float yaw_ = planet::Palm::part(t.y * 127.1f) * 6.2832f;
  const float a = std::fmod(c.deep - 1, 4.f), r = o.at(c.at), k = (float)planet::step(0.9, 1.4, a), up = y - c.at,
              along = -0.35f * r + out + x1 * std::cos(c.side) + z1 * std::sin(c.side), aside = z1 * std::cos(c.side) - x1 * std::sin(c.side),
              l = along * std::cos(a) + up * std::sin(a) + 0.35f * r + 0.6f * k,
              h = up * std::cos(a) - along * std::sin(a) + c.at - std::max(c.at - 0.9f * r, 0.f) * k,
              way = yaw_ + c.side;
  return { float(x) + l * std::cos(way) - aside * std::sin(way) + x0 * std::cos(yaw_) - z0 * std::sin(yaw_), float(t.y - W.datum) - 0.08f + h,
           float(z) + l * std::sin(way) + aside * std::cos(way) + x0 * std::sin(yaw_) + z0 * std::cos(yaw_) };
}

// one blow of the axe at a tree. s: what you look at (power.comp): place, height, which side, how far
void Game::bite(const planet::Wood::Tree& t, const std::array<int, 3>& who, const float* s) {
  auto& w = W.wood;
  planet::Cut& c = w.cuts[who];
  const planet::Bole o(t.kind, t.breed, t.y, t.size);
  deed[0] = 9;
  sound.chop = 0.8f * loud();
  if (c.deep < 1) {
    if (c.deep <= 0) {
      c.at = std::clamp(s[1], 0.25f, std::max(0.3f, std::min(1.6f, 0.7f * o.fork)));
      c.side = s[2];
    }
    const float r = o.at(c.at);
    c.deep += axeBite * std::max(0.020f, 0.038f / (2 * r));
    shudder[who] = std::min(1.f, 0.10f / std::max(0.10f, r));
    if (c.deep > 0.55f) sound.creak = 0.5f * (c.deep - 0.4f) * loud();
    if (c.deep > 0.80f) {
      c.deep = 0.80f;
      falling.push_back({ who, c.at, c.side, 0 });
      sound.creak = loud();
      tell("Timber! Stand aside.", 2);
    }
  } else if (std::none_of(tipping.begin(), tipping.end(), [&](const Tipping& f) { return f.who == who; })) {
    // it lies there: first the crown goes, then the trunk piece by piece from its top
    if (trimmed != who) trimmed = who, trims = 0;
    const float r = o.at(c.at), a = std::fmod(c.deep - 1, 4.f), q = std::floor((c.deep - 1) / 4), whole = o.fork - c.at;
    if ((trims += axeBite) >= 3 + (int)std::min(6.f, 9 * r)) {
      trims = 0;
      const float left = q < 0.5f ? 1.f : (17 - q) / 16, end = c.at + whole * left;
      auto log = [&](float y, float size) {
        Survival::Wreck p;
        p.item = Survival::LOG;
        p.shape = Survival::shapeOf(Survival::LOG);
        p.seed = any(0, 999);
        p.size = size;
        p.h = add({}, partOf(Survival::LOG), size);
        p.p = add(onTrunk(t, c, y), { 0, 0.25f, 0 });
        const Vec3 d = unit(add(onTrunk(t, c, y + 0.5f), onTrunk(t, c, y - 0.5f), -1));
        const float yaw_ = std::atan2(-d.z, d.x);
        p.q = upright({ 0, 1, 0 }, { std::sin(yaw_), 0, std::cos(yaw_) });
        p.v = { any(-0.4f, 0.4f), any(0.6f, 1.2f), any(-0.4f, 0.4f) };
        p.w = { any(-0.8f, 0.8f), any(-0.5f, 0.5f), any(-0.8f, 0.8f) };
        surv->wrecks.push_back(p);
      };
      const float thick_ = std::clamp(r / 0.18f, 0.6f, 1.6f);
      if (q < 0.5f) {  // the limbs come off
        for (int i = 0; i < 2 && surv; i++) log(o.tubes ? o.fork * (0.5f + 0.3f * i) : o.fork + o.limb * (0.2f + 0.4f * i), 0.62f);
        c.deep = 1 + a + 4;
        if (whole < 0.8f) c.deep = 1 + a + 4 * 17;
      } else {
        const float step_ = std::max(1.f, std::round(16 * 1.7f / std::max(whole, 0.1f)));
        if (surv) log(std::max(c.at, end - 0.5f * whole * step_ / 16), thick_);
        const float nextQ = q + step_;
        if (!surv && nextQ >= 17.f) sandboxFellTree(t, c);
        c.deep = 1 + a + 4 * std::min(17.f, nextQ);
      }
      deed[0] = 9;
      sound.rock = 0.5f * loud();
      sound.creak = 0.6f * loud();
    }
  }
  w.dirty = w.now = W.dirty = true;
}

// Sandbox tree felling uses the shared headless tree module: the trunk becomes planet-anchored log records in the
// sandbox store, and each new record becomes an engine log body through the normal sandbox spawn queue.
void Game::sandboxFellTree(const planet::Wood::Tree& t, const planet::Cut& c) {
  if (surv || planet::body || W.chart.id == 0) return;
  double height = 0.0, baseRadius = 0.0, topRadius = 0.0;
  if (t.kind >= 26) {
    const planet::Bole o(t.kind, t.breed, t.y, t.size);
    height = o.top;
    baseRadius = o.thick;
    topRadius = o.thick * 0.35;
  } else {
    const planet::Palm p(t.kind, t.y, t.size);
    height = p.H;
    baseRadius = p.thick(0.f);
    topRadius = p.thick(1.f);
  }
  if (!(height > 0.1) || !(baseRadius > topRadius) || topRadius <= 0.0) return;
  sandbox::Tree tree;
  tree.base = sandbox::PlanetAnchor{ t.n.x, t.n.y, t.n.z, t.y };
  tree.height = height;
  tree.baseRadius = baseRadius;
  tree.topRadius = topRadius;
  sandbox::AnalyticAdapter world(planet::body);
  const sandbox::TreeCutResult cut = sandbox::cutTreeToLogs(
      world, sandboxStore, tree, std::cos(c.side), std::sin(c.side), sandbox::TreeLogLength, c.at, sandbox::LogState::Static);
  if (!cut.ok) return;
  for (const sandbox::LogRecord& log : cut.logs) {
    const sandbox::PlanetAnchor mid{ log.a.nx + log.b.nx, log.a.ny + log.b.ny, log.a.nz + log.b.nz,
                                     0.5 * (log.a.height + log.b.height) };
    const double len = std::sqrt(mid.nx * mid.nx + mid.ny * mid.ny + mid.nz * mid.nz);
    const sandbox::PlanetAnchor at{ mid.nx / len, mid.ny / len, mid.nz / len, mid.height };
    float local[3];
    sandboxLocal(at, local);
    sandboxQueue.push_back(sandbox::logToEngineEdit(log, local));
  }
}

// The laser on a trunk: drawn across it, it cuts it through at once; resting on it, it burns through in a moment. The tree falls away
// from you. One that lies there is trimmed and cut up as by an axe
void Game::beamWood(float dt) {
  const bool on = etchMode == 2 && playable() && !planet::body && !bubble;
  const float *s = beach.stateAt(23), *hit = beach.stateAt(18);
  const auto* t = on && hit[3] > 4.5f && hit[3] < 5.5f && s[0] > 0.5f ? palmAt(int(s[0]) - 1) : nullptr;
  if (t && (t->kind == 36 || t->kind == 31 || t->kind == 35)) t = nullptr;
  const Vec3 d = fwd();
  auto beside = [&](Vec3 at) { return d.x * (at.z - eye.z) - d.z * (at.x - eye.x); };  // on which side of the trunk the beam is
  auto& w = W.wood;
  auto through = [&](const planet::Wood::Tree& k, float high) {
    const std::array<int, 3> who{ k.face, k.i, k.j };
    planet::Cut& c = w.cuts[who];
    if (c.deep >= 1) return;
    for (const Fell& f : falling)
      if (f.who == who) return;
    const bool other = k.kind >= 26;
    double x, z;
    W.chart.at(k.n, x, z);
    const float yaw_ = planet::Palm::part(k.y * 127.1f) * 6.2832f, dx = float(x) - eye.x, dz = float(z) - eye.z;
    c.at = other ? std::clamp(high, 0.25f, std::max(0.3f, std::min(3.f, 0.7f * planet::Bole(k.kind, k.breed, k.y, k.size).fork)))
                 : std::clamp(high / planet::Palm(k.kind, k.y, k.size).H, 0.03f, 0.85f);
    c.side = std::atan2(std::cos(yaw_) * dz - std::sin(yaw_) * dx, std::cos(yaw_) * dx + std::sin(yaw_) * dz);
    c.deep = other ? 0.80f : 0.98f;
    falling.push_back({ who, c.at, c.side, 0.6f, !other });
    sound.creak = loud();
    w.dirty = w.now = W.dirty = true;
  };
  BeamTree& b = beamTree;
  if (b.who[0] >= 0 && (!t || b.who != std::array<int, 3>{ t->face, t->i, t->j })) {  // the beam has left it: over the other side?
    if (on && b.in * beside(b.at) < 0)
      for (const auto& k : w.t)
        if (k.kind >= 24 && k.face == b.who[0] && k.i == b.who[1] && k.j == b.who[2]) {
          through(k, b.high);
          break;
        }
    b = {};
  }
  if (!t) return;
  double x, z;
  W.chart.at(t->n, x, z);
  const std::array<int, 3> who{ t->face, t->i, t->j };
  if (b.who[0] < 0) {
    b.who = who;
    b.at = { float(x), 0, float(z) };
    b.in = beside(b.at);
  }
  b.high = hit[1] - float(t->y - W.datum);
  b.rest += dt;
  const auto cut = w.cuts.find(who);
  if (cut != w.cuts.end() && cut->second.deep >= 1) {
    if (t->kind >= 26 && b.rest > 0.12f && deed[0] == 0) {
      b.rest = 0;
      bite(*t, who, s);
    }
    return;
  }
  const float r = t->kind >= 26 ? planet::Bole(t->kind, t->breed, t->y, t->size).at(1) : 0.18f;
  if (b.rest > std::clamp(1.6f * r, 0.25f, 1.5f)) through(*t, b.high);
}

// it lets go
void Game::topple(const planet::Wood::Tree& t, const Fell& f) {
  auto& w = W.wood;
  auto& c = w.cuts[f.who];
  if (c.deep >= 1 || tipping.size() >= 24) return;
  const planet::Bole o(t.kind, t.breed, t.y, t.size);
  c = { f.at, 1.02f, f.side };
  tipping.push_back({ f.who, 0.02f, f.kick / std::max(2.f, o.top) });
  shudder.erase(f.who);
  w.dirty = w.now = W.dirty = true;
}

void Game::tipOn(float dt) {
  auto& w = W.wood;
  // where a tree stands in the list the card has: that alone is changed while it falls, the table stays as it is
  auto slotOf = [&](const std::array<int, 3>& who, const planet::Wood::Tree*& t) {
    t = nullptr;
    for (int i = 0; i < 64; i++) {
      const int place = int(w.list[i][0]) - 1;
      if (place < 0) break;
      const auto* k = palmAt(place);
      if (k && k->face == who[0] && k->i == who[1] && k->j == who[2]) {
        t = k;
        return i;
      }
    }
    return -1;
  };
  const planet::Wood::Tree* t;
  for (auto it = shudder.begin(); it != shudder.end();) {
    it->second *= std::exp(-5 * dt);
    const int i = slotOf(it->first, t);
    if (i >= 0) {
      const float side = w.cuts[it->first].side;
      w.list[i][3] = beach.pg.cuts[i][3] = side + (it->second > 0.03f ? 100 * std::floor(50 * it->second) : 0);
    }
    it = it->second > 0.03f ? std::next(it) : shudder.erase(it);
  }
  bool rested = false;
  for (size_t n = 0; n < tipping.size();) {
    Tipping& f = tipping[n];
    const int i = slotOf(f.who, t);
    auto cut = w.cuts.find(f.who);
    if (cut == w.cuts.end()) {
      tipping.erase(tipping.begin() + n);
      continue;
    }
    if (i < 0) {  // you have left it, or it is not in the list yet
      if (++f.hits > 600) {
        cut->second.deep = 1 + 1.5f;
        tipping.erase(tipping.begin() + n);
      } else n++;
      continue;
    }
    planet::Cut& c = cut->second;
    const planet::Bole o(t->kind, t->breed, t->y, t->size);
    // A pole that turns over its foot: a'' = 3/2 g / H sin a. The last fibres hold it back at first, and the air holds the crown:
    // with half rho Cd A (a' l)^2 at its middle against m H^2 / 3
    const float H = std::max(1.5f, o.top - c.at), m = 700 * 3.14f * o.thick * o.thick * H * 0.6f + 20, l = 0.7f * H, area = 2.0f * o.r * o.r,
                air = planet::body ? 0 : 0.5f * 1.2f * 0.5f * area * l * l * l / (m * H * H / 3);
    bool down = false;
    for (int k = 0; k < 4 && !down; k++) {
      const float h = std::min(dt, 0.05f) / 4;
      f.w += (1.5f * grav() / H * std::sin(f.a) * (float)planet::step(0.0, 0.10, f.a + 0.03) - air * f.w * std::fabs(f.w)) * h;
      f.w = std::max(f.w, f.hits ? -9.f : 0.03f);
      f.a += f.w * h;
      c.deep = 1 + std::clamp(f.a, 0.f, 2.4f);
      if (f.a < 0.6f) continue;
      for (float u : { 0.3f, 0.5f, 0.7f, 0.9f }) {
        const float y = c.at + H * u, rest = y < o.fork && !o.tubes ? o.at(y) : 0.28f * o.r;  // a crown is a cushion, half of it breaks
        const Vec3 p = onTrunk(*t, c, y);
        if (p.y - rest < groundAt(p.x, p.z)) down = true;
      }
      down |= f.a > 2.3f;
    }
    if (down && f.w > 0) {
      const float v = f.w * l, much = std::min(1.f, 0.0012f * m * v / 10);
      if (!f.hits) {
        const Vec3 mid = onTrunk(*t, c, c.at + 0.6f * H);
        const float away = std::hypot(mid.x - eye.x, mid.z - eye.z), near__ = 1 / (1 + away / 18);
        sound.thud = std::min(1.f, 0.35f + much) * near__ * loud();
        sound.rock = 0.7f * near__ * loud();
        jolt = std::max(jolt, (0.12f + 0.5f * much) * near__ * set_[Settings::SHAKE]);
        for (float u : { 0.35f, 0.75f }) {
          const Vec3 p = onTrunk(*t, c, c.at + H * u);
          if (v > 3 && !planet::body) start(DUST, { p.x, groundAt(p.x, p.z), p.z }, std::clamp(0.18f * o.r + 0.05f * H, 0.5f, 3.f), 0.4f, 2.6f);
        }
        // what it falls on
        for (float y = 1.5f; y < H && v > 3; y += 1.6f) {
          const Vec3 p = onTrunk(*t, c, c.at + y);
          blastBuilt(p, 0.8f + 2.2f * o.thick);
          if (plays() && !fly && std::hypot(p.x - eye.x, p.z - eye.z) < 0.7f + o.thick && std::fabs(p.y - eye.y) < 2.2f)
            hurt(0.35f + 0.5f * much, "A tree fell on you");
        }
        rumble = std::max(rumble, 0.5f * much);
      }
      f.hits++;
      f.w = f.w * l > 1.2f && f.hits < 4 ? -0.20f * f.w : 0;
      f.a -= 0.004f;
      c.deep = 1 + f.a;
    }
    w.list[i][2] = beach.pg.cuts[i][2] = c.deep;
    if (down && f.w == 0) {
      tipping.erase(tipping.begin() + n);
      rested = true;
      continue;
    }
    n++;
  }
  if (rested) w.dirty = w.now = W.dirty = true;
}

// what lies there is in your way, and you can walk on it
void Game::trunkSolids() {
  const auto& w = W.wood;
  for (int i = 0; i < 64; i++) {
    const int place = int(w.list[i][0]) - 1;
    if (place < 0) break;
    const auto* t = palmAt(place);
    if (!t || t->kind < 26 || w.list[i][2] < 1.7f) continue;
    const planet::Cut c{ w.list[i][1], w.list[i][2], w.cuts.count({ t->face, t->i, t->j }) ? w.cuts.at({ t->face, t->i, t->j }).side : 0 };
    const planet::Bole o(t->kind, t->breed, t->y, t->size);
    const float q = std::floor((c.deep - 1) / 4), left = q < 0.5f ? 1.f : (17 - q) / 16, end = c.at + (o.fork - c.at) * left;
    if (left <= 0) continue;
    const Vec3 a = onTrunk(*t, c, c.at);
    if (std::hypot(a.x - eye.x, a.z - eye.z) > 30 + o.fork) continue;
    const int n = std::clamp(int((end - c.at) / 1.5f) + 1, 1, 12);
    for (int k = 0; k < n; k++) {
      const float y0 = c.at + (end - c.at) * k / n, y1 = c.at + (end - c.at) * (k + 1) / n, r = o.at(0.5f * (y0 + y1));
      const Vec3 p = onTrunk(*t, c, y0), e = onTrunk(*t, c, y1), mid{ 0.5f * (p.x + e.x), 0, 0.5f * (p.z + e.z) };
      const float l = std::max(0.05f, std::hypot(e.x - p.x, e.z - p.z)), y = 0.5f * (p.y + e.y);
      solids.push_back({ mid, -(e.z - p.z) / l, (e.x - p.x) / l, 0.5f * l, 0.85f * r, y - r, y + 0.9f * r });
    }
  }
}
