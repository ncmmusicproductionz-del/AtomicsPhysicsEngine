// What comes apart: built things and old ruins in a blast. Every piece that is hit becomes what it was made of, planks, logs, sticks
// and stones, and each of those is a stiff body: it flies, turns, hits the ground with its corners, slides and comes to rest. What
// hung on the pieces that are gone follows a moment later. Part of struct Game (game.h).

static constexpr size_t WRECKS = 220;

// no more than so many: the oldest splinters go first, then the oldest large parts
static void fewer(std::vector<Survival::Wreck>& w) {
  for (int large = 0; large < 2; large++)
    for (size_t i = 0; i < w.size() && w.size() > WRECKS;) {
      if (large || !w[i].whole) w.erase(w.begin() + i);
      else i++;
    }
}

// how far a blast breaks a thing, in parts of its own size: cloth and sticks far out, stone only close by
static float frailty(int shape) {
  using S = Survival;
  switch (shape) {
    case S::B_LEANTO: case S::B_DEBRIS: case S::B_TARP: case S::B_TARP_POSTS: case S::B_WATTLE: case S::B_WATTLEDOOR: case S::B_THATCH:
    case S::B_FENCE: case S::S_TENT: case S::H_GLASS: case S::H_CURTAIN: return 2.4f;
    case S::S_LOGWALL: case S::S_DOOR: case S::B_LOGWINDOW: case S::S_FLOOR: case S::S_ROOF: case S::B_POST: return 1.5f;
    case S::B_FOUNDATION: return 0.75f;
    case S::B_STONEWALL: case S::B_STONEWINDOW: case S::B_STONEDOOR: case S::B_FURNACE: case S::H_HEARTH: case S::H_CHIMNEY:
    case S::S_WALL: case S::B_ANVIL: return 1.0f;
  }
  return 1.8f;
}

// half the sizes of a loose part, as metal.glsl and gear.glsl draw it at size 1
static Vec3 partOf(int item) {
  using S = Survival;
  return item == S::PLANK   ? Vec3{ 0.61f, 0.06f, 0.125f }
         : item == S::LOG   ? Vec3{ 1.40f, 0.18f, 0.18f }
         : item == S::STICK ? Vec3{ 0.45f, 0.03f, 0.03f }
                            : Vec3{ 0.15f, 0.11f, 0.14f };
}

// a thing at `at` flies into its parts, away from `from` as fast as `push` (m/s, at its nearest side). box: its middle over its
// foot, and half its sizes
void Game::shatter(int shape, Vec3 at, float turn, float mid, Vec3 box, Vec3 from, float push) {
  using S = Survival;
  S& s = *surv;
  int what[14], n = 0;
  auto some = [&](int item, int many) {
    for (; many > 0 && n < (int)std::size(what); many--) what[n++] = item;
  };
  if (const int i = planOf(shape); i >= 0) {
    for (const S::Need& need : PIECES[i].of)
      if (need.n && (need.item == S::PLANK || need.item == S::LOG || need.item == S::STICK || need.item == S::STONE))
        some(need.item, std::min(need.n, need.item == S::STONE ? 7 : 6));
  } else some(shape == S::S_WALL || shape == S::S_ROCK ? S::STONE : S::PLANK, shape == S::S_WALL ? 9 : 4);
  for (int k = 0; k < n; k++) {
    S::Wreck w;
    w.item = what[k];
    w.shape = w.item == S::STONE ? (int)S::S_ROCK : S::shapeOf(w.item);
    w.seed = any(0, 999);
    const Vec3 half = partOf(w.item);
    const bool stone = w.item == S::STONE;
    w.size = stone ? any(1.0f, 2.1f) : w.item == S::LOG ? any(0.55f, 0.95f) : any(0.75f, 1.25f);
    w.h = add({}, half, w.size);
    w.p = add(fromAxes(at, turn, any(-0.8f, 0.8f) * box.x, mid, any(-0.8f, 0.8f) * box.z), { 0, 1, 0 }, any(-0.8f, 0.8f) * box.y);
    // it lay along the thing it was part of
    const float a = turn + 1.5708f * (box.x < box.z) + any(-0.15f, 0.15f);
    w.q = upright({ 0, 1, 0 }, { std::sin(a), 0, std::cos(a) });
    const Vec3 out = add(w.p, from, -1);
    const float l = std::max(0.6f, leng(out));
    const float v = push * std::min(1.f, 1.6f / l + 0.18f) * (stone ? 0.7f : 1.f) * any(0.6f, 1.15f);
    w.v = add(add({}, out, v / l), { any(-0.8f, 0.8f), 0.35f * v + any(0, 0.8f), any(-0.8f, 0.8f) });
    const float spin = std::min(14.f, 0.8f * v + 0.6f);
    w.w = { any(-spin, spin), any(-spin, spin), any(-spin, spin) };
    s.wrecks.push_back(w);
  }
  fewer(s.wrecks);
  dust(s, add(at, { 0, mid, 0 }));
}

// Stiff bodies on the ground. The corners that are under it push back with one impulse at their middle, with Coulomb friction
void Game::wrecksOn(float dt) {
  using S = Survival;
  S& s = *surv;
  weatherEventsOn(*this, dt);
  const float level = float(-W.datum), g = grav();
  // The same wave-aware water query the boats use: floating logs ride the live swell and storm wind.
  sandbox::AnalyticAdapter wreckWorld(planet::body);
  sandbox::vehicle::WorldWaterQuery wreckWater(wreckWorld, waves, 0.0);
  if (gWeatherInit) {
    const planet::D3 eyeDir = under();
    const auto ws = gWeatherEvents.windAt(weatherVec(eyeDir), gWeatherTime);
    if (ws.valid) wreckWater.setWindMps(ws.speedMps);
  }
  for (S::Piece& p : s.pieces)
    for (S::Piece::Cut& c : p.cut) c.hot = std::max(0.f, c.hot - dt);
  std::vector<S::Wreck> burst;
  const bool fields = fieldsOn();
  for (S::Wreck& o : s.wrecks) {
    o.age += dt;
    for (S::Piece::Cut& c : o.cut) c.hot = std::max(0.f, c.hot - dt);
    float fall = 1;
    Vec3 blown{};
    if (fields) {
      const float light = o.whole ? 0.12f : o.item == S::STONE ? 0.10f : o.item == S::LOG ? 0.25f : 0.5f;
      bool inside = false;
      blown = fieldAt(o.p, o.v, light, fall, inside);
      if (inside) {
        o.age = 1e9f;
        continue;
      }
      if (fall < 0.99f || dot3(blown, blown) > 9) {  // what lay still is picked up
        if (o.rests) o.v = add(o.v, { any(-0.1f, 0.1f), 0.1f, any(-0.1f, 0.1f) }), o.w = { any(-1, 1), any(-1, 1), any(-1, 1) };
        o.rests = false;
        o.calm = 0;
        o.age = std::min(o.age, 10.f);
      }
    }
    if (o.rests) continue;
    const bool floats = o.item != S::STONE && !planet::body;
    // Logs use the boat water query for their surface height; planks and sticks keep the mean level.
    float logWaterY = level;
    bool logOnWater = false;
    sandbox::vehicle::WaterSample logSample;
    if (floats && o.item == S::LOG) {
      const planet::D3 wd = W.chart.dir(o.p.x, o.p.z);
      const sandbox::PlanetAnchor wa{ wd.x, wd.y, wd.z, double(o.p.y) + W.datum };
      logOnWater = wreckWater.sampleWater(wa, beach.simTime, logSample) && logSample.valid;
      if (logOnWater) logWaterY = float(logSample.height) - W.datum;
    }
    const float waterLevel = logOnWater ? logWaterY : level;
    const int steps = leng(o.v) > 6 || leng(o.w) > 8 ? 3 : 2;
    const float h = std::min(dt, 0.05f) / steps;
    // one part in m^2 of the inertia of a box, along its axes, for a mass of 1
    const Vec3 I{ (o.h.y * o.h.y + o.h.z * o.h.z) / 3, (o.h.x * o.h.x + o.h.z * o.h.z) / 3, (o.h.x * o.h.x + o.h.y * o.h.y) / 3 };
    if (std::hypot(o.p.x - o.gx, o.p.z - o.gz) > 0.4f) {  // the slope of the ground here, looked up when it has moved on
      o.gx = o.p.x;
      o.gz = o.p.z;
      o.gy = groundAt(o.p.x, o.p.z);
      o.sx = (groundAt(o.p.x + 0.5f, o.p.z) - o.gy) * 2;
      o.sz = (groundAt(o.p.x, o.p.z + 0.5f) - o.gy) * 2;
    }
    const float floor_ = standing(o.p.x, o.p.z, o.p.y);
    const Vec3 slope = unit({ -o.sx, 1, -o.sz });
    for (int k = 0; k < steps; k++) {
      o.v.y -= g * fall * h;
      if (fields) {
        o.v = add(o.v, blown, h);
        if (const float l = leng(o.v); l > 45) o.v = add({}, o.v, 45 / l);
      }
      const float drag = 1 / (1 + 0.02f * leng(o.v) * h);
      o.v = add({}, o.v, drag);
      const float in_ = !planet::body ? std::clamp((waterLevel - o.p.y) / (2 * o.h.y) + 0.5f, 0.f, 1.f) : 0.f;
      if (in_ > 0) {  // wood is lighter than water: it is pushed up by what it drives away
        o.v.y += g * h * in_ * (floats ? 1.7f : 0.4f);
        if (logOnWater) {  // orbital wave velocity from the shared boat water sample
          const planet::D3 wv{ logSample.velocityPlanet.x, logSample.velocityPlanet.y, logSample.velocityPlanet.z };
          const float vx = float(planet::dot(wv, W.chart.X)), vz = float(planet::dot(wv, W.chart.Z));
          o.v.x += (vx - o.v.x) * 0.06f * h;
          o.v.z += (vz - o.v.z) * 0.06f * h;
        }
        const float wet = 1 / (1 + 2.5f * in_ * h);
        o.v = add({}, o.v, wet);
        o.w = add({}, o.w, wet);
      }
      o.p = add(o.p, o.v, h);
      const Quat d{ o.w.x, o.w.y, o.w.z, 0 }, q = o.q;
      o.q = { q.x + 0.5f * h * (d.x * q.w + d.y * q.z - d.z * q.y), q.y + 0.5f * h * (d.y * q.w + d.z * q.x - d.x * q.z),
              q.z + 0.5f * h * (d.z * q.w + d.x * q.y - d.y * q.x), q.w - 0.5f * h * (d.x * q.x + d.y * q.y + d.z * q.z) };
      const float l = 1 / std::sqrt(o.q.x * o.q.x + o.q.y * o.q.y + o.q.z * o.q.z + o.q.w * o.q.w);
      o.q = { o.q.x * l, o.q.y * l, o.q.z * l, o.q.w * l };
      const Vec3 X = o.q.turn({ 1, 0, 0 }), Y = o.q.turn({ 0, 1, 0 }), Z = o.q.turn({ 0, 0, 1 });
      Vec3 r{};
      float deep = 0, sum = 0;
      Vec3 n{ 0, 1, 0 };
      for (int c = 0; c < 8; c++) {
        const Vec3 a = add(add(add({}, X, c & 1 ? o.h.x : -o.h.x), Y, c & 2 ? o.h.y : -o.h.y), Z, c & 4 ? o.h.z : -o.h.z);
        const float land = o.gy + (o.p.x + a.x - o.gx) * o.sx + (o.p.z + a.z - o.gz) * o.sz, under_ = std::max(land, floor_) - (o.p.y + a.y);
        if (under_ <= 0) continue;
        if (under_ > deep) deep = under_, n = land >= floor_ ? slope : Vec3{ 0, 1, 0 };
        const float much = under_ + 0.004f;
        r = add(r, a, much);
        sum += much;
      }
      o.touch = sum > 0;
      if (!o.touch) continue;
      r = add({}, r, 1 / sum);
      auto ease = [&](Vec3 t) {  // the inverse of the inertia times t
        return add(add(add({}, X, dot3(X, t) / I.x), Y, dot3(Y, t) / I.y), Z, dot3(Z, t) / I.z);
      };
      const Vec3 u = add(o.v, cross(o.w, r));
      const float into = dot3(u, n);
      o.p = add(o.p, n, 0.6f * deep);
      if (o.whole && !o.cuts && into < -4) {  // a whole wall or roof that comes down hard goes to pieces
        burst.push_back(o);
        o.age = 1e9f;
        break;
      }
      if (into < 0) {
        const Vec3 kn = cross(ease(cross(r, n)), r);
        const float j = -(1 + (into < -1.2f ? 0.28f : 0.f)) * into / (1 + dot3(kn, n));
        Vec3 push = add({}, n, j);
        const Vec3 along = add(u, n, -into);
        if (const float t = leng(along); t > 1e-3f) {
          const Vec3 e = add({}, along, 1 / t), ke = cross(ease(cross(r, e)), r);
          push = add(push, e, -std::min(0.62f * j, t / (1 + dot3(ke, e))));
        }
        o.v = add(o.v, push);
        o.w = add(o.w, ease(cross(r, push)));
        if (into < -2.5f && leng(add(o.p, eye, -1)) < 40) sound.thud = std::min(0.6f, -0.05f * into) * loud();
      }
      o.w = add({}, o.w, 1 / (1 + 1.5f * h));
    }
    o.calm = o.touch && leng(o.v) < 0.35f && leng(o.w) < 0.7f ? o.calm + dt : 0;
    if (o.calm > 0.5f || o.age > 25) o.rests = true;
  }
  for (const S::Wreck& o : burst) {
    const Vec3 z = o.q.turn({ 0, 0, 1 });
    shatter(o.shape, { o.p.x, o.p.y - o.h.y, o.p.z }, std::atan2(z.x, z.z), o.h.y, o.h, add(o.p, { 0, -1.5f, 0 }), 2.2f);
    sound.chop = loud();
  }
  std::erase_if(s.wrecks, [&](const S::Wreck& o) { return o.age > 420 || o.p.y < eye.y - 200; });
  // you walk over them and take what is good
  if (plays())
    for (S::Wreck& o : s.wrecks)
      if (o.rests && !o.whole && std::hypot(o.p.x - eye.x, o.p.z - eye.z) < 0.9f && std::fabs(o.p.y - eye.y + 1.6f) < 1.2f) {
        gain(o.item, 1);
        o.age = 1e9f;
      }
}

// What a blast at p does to what somebody built, and to what lies about. R: as blastSeen counts. push: how fast the parts fly
// off, below zero: as from a blast
void Game::blastBuilt(Vec3 p, float R, float push) {
  using S = Survival;
  if (!surv || surv->inCave || planet::body) return;
  S& s = *surv;
  if (push < 0) push = std::min(24.f, 5 + 3.2f * R);
  auto hit = [&](Vec3 at, float turn, float mid, Vec3 box, int shape) {
    float u, v;
    inAxes(at, turn, p, u, v);
    const float du = std::max(0.f, std::fabs(u) - box.x), dv = std::max(0.f, std::fabs(v) - box.z),
                dy = std::max(0.f, std::fabs(p.y - at.y - mid) - box.y);
    return std::sqrt(du * du + dv * dv + dy * dy) < R * frailty(shape) * any(0.75f, 1.1f);
  };
  // the ruins, crates and rocks that were here before you
  for (const Near& o : near_) {
    const int k = o.f->shape;
    if (o.gone || k != S::S_WALL && k != S::S_CRATE && k != S::S_DRUM && k != S::S_TENT && k != S::S_LOG && k != S::S_STUMP && k != S::S_ROCK) continue;
    const Vec3 z = o.q.turn({ 0, 0, 1 });
    const float turn = std::atan2(z.x, z.z);
    const Vec3 box = k == S::S_WALL ? Vec3{ 1.4f, 0.8f, 0.2f } : Vec3{ 0.4f, 0.4f, 0.4f };
    if (!hit(o.p, turn, 0.5f, box, k)) continue;
    s.taken[o.f->id] = k == S::S_CRATE ? 1.6e15 : s.lived;
    shatter(k, o.p, turn, 0.5f, box, p, push);
  }
  if (s.pieces.empty() && s.things.empty()) return;
  std::vector<bool> piece(s.pieces.size()), thing(s.things.size());
  bool some = false;
  Vec3 at;
  float turn;
  for (size_t i = 0; i < piece.size(); i++) {
    pieceAt(s.houses[s.pieces[i].house], s.pieces[i], at, turn);
    const BuildBox b = boxOf(s.pieces[i].shape);
    piece[i] = hit(at, turn, b.mid, { b.hx, b.hy, b.hz }, s.pieces[i].shape);
    some = some || piece[i];
  }
  for (size_t i = 0; i < thing.size(); i++) {
    thingAt(s.things[i], at, turn);
    const BuildBox b = boxOf(s.things[i].shape);
    thing[i] = hit(at, turn, b.mid, { b.hx, b.hy, b.hz }, s.things[i].shape);
    some = some || thing[i];
  }
  if (some) tearDown(piece, thing, p, push);
}

// these pieces and things are gone at once; what hung on them comes down after them, the nearest first
void Game::tearDown(const std::vector<bool>& piece, const std::vector<bool>& thing, Vec3 from, float push) {
  using S = Survival;
  S& s = *surv;
  if (seat >= 0) getUp();
  const std::vector<int> before = restAll(*this);
  std::vector<S::Piece> left;
  std::vector<int> held_;
  std::vector<S::Thing> kept, gone;
  std::vector<bool> stood;
  Vec3 at;
  float turn;
  for (size_t i = 0; i < s.things.size(); i++) {
    const bool holds = thingHolds(*this, s.things[i], before);
    if (thing[i]) gone.push_back(s.things[i]);
    else kept.push_back(s.things[i]), stood.push_back(holds);
  }
  for (size_t i = 0; i < s.pieces.size(); i++) {
    if (!piece[i]) {
      left.push_back(s.pieces[i]);
      held_.push_back(before[i]);
      continue;
    }
    pieceAt(s.houses[s.pieces[i].house], s.pieces[i], at, turn);
    const BuildBox b = boxOf(s.pieces[i].shape);
    shatter(s.pieces[i].shape, at, turn, b.mid, { b.hx, b.hy, b.hz }, from, push);
  }
  s.pieces = left;
  s.things = kept;
  for (const S::Thing& t : gone) {
    thingAt(t, at, turn);
    const BuildBox b = boxOf(t.shape);
    shatter(t.shape, at, turn, b.mid, { b.hx, b.hy, b.hz }, from, push);
    spill(t);
  }
  auto later = [&](Vec3 c) { return std::min(2.5f, 0.12f + 0.09f * leng(add(c, from, -1)) + any(0, 0.15f)); };
  const std::vector<int> after = restAll(*this);
  std::vector<S::Piece> stays;
  for (size_t i = 0; i < left.size(); i++) {
    if (held_[i] < 0 || after[i] >= 0) {
      stays.push_back(left[i]);
      continue;
    }
    pieceAt(s.houses[left[i].house], left[i], at, turn);
    s.falls.push_back({ false, left[i], {}, later(at), true });
  }
  for (bool more = true; more;) {
    more = false;
    for (size_t i = 0; i < s.things.size(); i++) {
      if (!stood[i] || thingHolds(*this, s.things[i], after)) continue;
      thingAt(s.things[i], at, turn);
      spill(s.things[i]);
      s.falls.push_back({ true, {}, s.things[i], later(at), true });
      s.things.erase(s.things.begin() + i);
      stood.erase(stood.begin() + i);
      more = true;
      i--;
    }
  }
  s.pieces = stays;
  sound.chop = loud();
  sound.rock = 0.7f * loud();
}

// ---- the laser through a house

// a part of a house as one stiff body: what is left of its box by the cuts
static Survival::Wreck wholeOf(int shape, Vec3 at, float turn, float seed, const Survival::Piece::Cut* cut, int cuts) {
  using S = Survival;
  S::Wreck w;
  const BuildBox b = boxOf(shape);
  Vec3 lo{ 9, 9, 9 }, hi{ -9, -9, -9 };
  constexpr int N = 12;
  for (int i = 0; i <= N * (N + 1) * (N + 1) + N * (N + 1) + N; i++) {
    const Vec3 x{ (2.f * (i % (N + 1)) / N - 1) * b.hx, b.mid + (2.f * (i / (N + 1) % (N + 1)) / N - 1) * b.hy,
                  (2.f * (i / ((N + 1) * (N + 1))) / N - 1) * b.hz };
    bool in_ = true;
    for (int c = 0; c < cuts; c++) in_ = in_ && (!cut[c].side || dot3(cut[c].n, x) <= cut[c].d);
    if (!in_) continue;
    lo = { std::min(lo.x, x.x), std::min(lo.y, x.y), std::min(lo.z, x.z) };
    hi = { std::max(hi.x, x.x), std::max(hi.y, x.y), std::max(hi.z, x.z) };
  }
  if (hi.x < lo.x) lo = { -0.05f, 0, -0.05f }, hi = { 0.05f, 0.1f, 0.05f };
  const Vec3 mid{ 0.5f * (lo.x + hi.x), 0.5f * (lo.y + hi.y), 0.5f * (lo.z + hi.z) };
  w.whole = true;
  w.shape = shape;
  w.item = shape == S::B_STONEWALL || shape == S::B_STONEWINDOW || shape == S::B_STONEDOOR || shape == S::B_FOUNDATION ? S::STONE : S::PLANK;
  w.seed = seed;
  w.h = { std::max(0.04f, 0.5f * (hi.x - lo.x)), std::max(0.04f, 0.5f * (hi.y - lo.y)), std::max(0.04f, 0.5f * (hi.z - lo.z)) };
  w.foot = Game::add({}, mid, -1);
  w.q = upright({ 0, 1, 0 }, { std::sin(turn), 0, std::cos(turn) });
  w.p = Game::add(at, w.q.turn(mid));
  w.cuts = cuts;
  for (int c = 0; c < cuts; c++) w.cut[c] = cut[c];
  return w;
}

static bool sameThing(const Survival::Thing& a, const Survival::Thing& b) {
  return a.shape == b.shape && a.y == b.y && a.n.x == b.n.x && a.n.y == b.n.y && a.n.z == b.n.z;
}

// The beam left this piece: it is cut along the plane through your eye and the two places. A flat cut through a wall takes off its
// upper part, and all that stood on it comes down
bool Game::slicePiece(const BeamOn& o) {
  using S = Survival;
  using P = S::Piece;
  S& s = *surv;
  const auto it = std::find(s.pieces.begin(), s.pieces.end(), o.piece);
  if (it == s.pieces.end()) return false;
  Vec3 at;
  float turn;
  pieceAt(s.houses[it->house], *it, at, turn);
  Vec3 n = cross(add(o.in, eye, -1), add(o.out, eye, -1));
  if (leng(n) < 1e-4f || leng(add(o.in, o.out, -1)) < 0.12f) return false;
  n = unit(n);
  if (n.y < 0) n = add({}, n, -1);
  const Quat q = upright({ 0, 1, 0 }, { std::sin(turn), 0, std::cos(turn) });
  const Vec3 X = q.turn({ 1, 0, 0 }), Z = q.turn({ 0, 0, 1 });
  P::Cut c;
  c.n = { dot3(n, X), n.y, dot3(n, Z) };
  c.d = dot3(n, add(o.in, at, -1));
  c.hot = 5;
  const int g = it->group();
  const bool stands = g == P::EDGES || g == P::GABLES || g == P::POSTS;
  if (it->cuts >= 2) {  // too much for it
    const BuildBox b = boxOf(it->shape);
    shatter(it->shape, at, turn, b.mid, { b.hx, b.hy, b.hz }, add(at, { 0, -1, 0 }), 2);
    std::erase(s.pieces, P(*it));
  } else if (!stands || n.y < 0.45f) {
    it->cut[it->cuts++] = c;
    return true;
  } else {
    P::Cut up[2] = { { add({}, c.n, -1), -c.d, 1, 5 } };
    int ups = 1;
    for (int k = 0; k < it->cuts; k++) up[ups++] = it->cut[k];
    S::Wreck w = wholeOf(it->shape, at, turn, float(it->i * 7 + it->j * 13 + it->k * 5 + it->side * 3 + 40), up, ups);
    // it slides off the lower part, away from you, and tips over
    Vec3 out{ Z.x, 0, Z.z };
    if (dot3(out, add(at, eye, -1)) < 0) out = add({}, out, -1);
    w.v = add({ 0, 0.3f, 0 }, out, 1.3f);
    w.w = add({}, cross({ 0, 1, 0 }, out), 0.9f);
    s.wrecks.push_back(w);
    c.side = 1;
    it->cut[it->cuts++] = c;
  }
  afterSlice();
  return true;
}

// Furniture, a chimney, a post: both parts are bodies from now on, and the upper one slides off
bool Game::sliceThing(const BeamOn& o) {
  using S = Survival;
  S& s = *surv;
  const auto it = std::find_if(s.things.begin(), s.things.end(), [&](const S::Thing& t) { return sameThing(t, o.thing); });
  if (it == s.things.end()) return false;
  Vec3 at;
  float turn;
  thingAt(*it, at, turn);
  Vec3 n = cross(add(o.in, eye, -1), add(o.out, eye, -1));
  if (leng(n) < 1e-5f || leng(add(o.in, o.out, -1)) < 0.06f) return false;
  n = unit(n);
  if (n.y < 0) n = add({}, n, -1);
  const Quat q = upright({ 0, 1, 0 }, { std::sin(turn), 0, std::cos(turn) });
  const Vec3 own{ dot3(n, q.turn({ 1, 0, 0 })), n.y, dot3(n, q.turn({ 0, 0, 1 })) };
  const float d = dot3(n, add(o.in, at, -1)), seed = float(std::fmod(std::fabs(it->n.x) * 9137.0, 97.0));
  const S::Piece::Cut low{ own, d, 1, 5 }, high{ add({}, own, -1), -d, 1, 5 };
  s.wrecks.push_back(wholeOf(it->shape, at, turn, seed, &low, 1));
  S::Wreck up = wholeOf(it->shape, at, turn, seed, &high, 1);
  Vec3 out = add(at, eye, -1);
  out = unit({ out.x, 0, out.z });
  up.v = add(add({ 0, 0.3f, 0 }, out, 0.8f), n, 0.4f);
  up.w = add({}, cross({ 0, 1, 0 }, out), 0.8f);
  s.wrecks.push_back(up);
  spill(*it);
  s.things.erase(std::find_if(s.things.begin(), s.things.end(), [&](const S::Thing& t) { return sameThing(t, o.thing); }));
  afterSlice();
  return true;
}

// what stood on it or hung on it comes down
void Game::afterSlice() {
  using S = Survival;
  using P = S::Piece;
  S& s = *surv;
  Vec3 at;
  float turn;
  if (seat >= 0) getUp();
  for (S::Wreck& w : s.wrecks) w.rests = false, w.calm = 0;  // what they lay on may be gone
  const std::vector<int> rest = restAll(*this);
  std::vector<P> left;
  for (size_t i = 0; i < s.pieces.size(); i++) {
    const P& p = s.pieces[i];
    if (rest[i] >= 0) {
      left.push_back(p);
      continue;
    }
    pieceAt(s.houses[p.house], p, at, turn);
    s.wrecks.push_back(wholeOf(p.shape, at, turn, float(p.i * 7 + p.j * 13 + p.k * 5 + p.side * 3 + 40), p.cut, p.cuts));
    s.wrecks.back().w = { any(-0.25f, 0.25f), 0, any(-0.25f, 0.25f) };
  }
  s.pieces = left;
  const std::vector<int> now_ = restAll(*this);
  for (bool more = true; more;) {
    more = false;
    for (size_t i = 0; i < s.things.size(); i++)
      if (!thingHolds(*this, s.things[i], now_)) {
        spill(s.things[i]);
        s.falls.push_back({ true, {}, s.things[i], 0.1f + any(0, 0.3f), true });
        s.things.erase(s.things.begin() + i--);
        more = true;
      }
  }
  fewer(s.wrecks);
  sound.chop = loud();
}

// Once a frame: which pieces of a house does the beam cross? It goes through all of them as far as the ground behind. A piece is
// cut when the beam has come in over one of its edges and leaves over another
void Game::beamBuilt(float, float reach) {
  using S = Survival;
  const bool on = etchMode == 2 && playable() && surv && !surv->inCave && !planet::body;
  if (!on) {
    beamOn.clear();
    beamWas = false;
    return;
  }
  S& s = *surv;
  const Vec3 d = fwd();
  for (BeamOn& o : beamOn) o.now = false;
  float first = 1e9f;
  auto cross_ = [&](const S::Piece* p, const S::Thing* t) {
    Vec3 at;
    float turn;
    if (p) pieceAt(s.houses[p->house], *p, at, turn);
    else thingAt(*t, at, turn);
    if (leng(add(at, eye, -1)) > 60) return;
    const BuildBox b = boxOf(p ? p->shape : t->shape);
    const float cs = std::cos(turn), sn = std::sin(turn);
    const Vec3 e = add(eye, at, -1);
    const float from[3] = { e.x * cs - e.z * sn, e.y - b.mid, e.x * sn + e.z * cs }, way[3] = { d.x * cs - d.z * sn, d.y, d.x * sn + d.z * cs },
                half[3] = { b.hx, b.hy, b.hz };
    float t0 = 0.05f, t1 = reach + 0.4f;
    for (int k = 0; k < 3; k++) {
      const float w = std::fabs(way[k]) < 1e-5f ? 1e-5f : way[k], a = (-half[k] - from[k]) / w, c = (half[k] - from[k]) / w;
      t0 = std::max(t0, std::min(a, c));
      t1 = std::min(t1, std::max(a, c));
    }
    if (t0 >= t1) return;
    first = std::min(first, t0);
    const Vec3 x = add(eye, d, t0);
    const auto it = std::find_if(beamOn.begin(), beamOn.end(), [&](const BeamOn& o) {
      return p ? !o.free_ && o.piece == *p : o.free_ && sameThing(o.thing, *t);
    });
    if (it != beamOn.end()) it->out = x, it->now = true;
    else if (p) beamOn.push_back({ *p, x, x, beamWas, true });
    else beamOn.push_back({ {}, x, x, beamWas, true, true, *t });
  };
  for (const S::Piece& p : s.pieces) cross_(&p, nullptr);
  for (const S::Thing& t : s.things) {
    const BuildBox b = boxOf(t.shape);  // cups and cloth are left alone
    if (b.hx * b.hy * b.hz > 0.004f && t.shape != S::B_TARP && t.shape != S::B_TARP_POSTS) cross_(nullptr, &t);
  }
  if (first < 1e8f && (ctx.frame & 1)) sparks(add(eye, d, first - 0.03f), 1, false);
  std::vector<BeamOn> done;
  std::erase_if(beamOn, [&](const BeamOn& o) {
    if (o.now) return false;
    if (o.edge) done.push_back(o);
    return true;
  });
  for (const BeamOn& o : done) o.free_ ? sliceThing(o) : slicePiece(o);
  beamWas = true;
}
