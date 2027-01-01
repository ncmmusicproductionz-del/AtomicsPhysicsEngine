// The survival game as it is played: hands and tools, animals, what flies, the caves, needs, and what is drawn of it all.
// Where things are is in survival.inc. Part of struct Game (game.h).

using Sv = Survival;


static float dot3(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// how far p is from the line a b
static float toLine(Vec3 p, Vec3 a, Vec3 b) {
  const Vec3 d = Game::add(b, a, -1), q = Game::add(p, a, -1);
  const float t = std::clamp(dot3(q, d) / std::max(1e-9f, dot3(d, d)), 0.f, 1.f);
  return leng(Game::add(q, d, -t));
}

void Game::gain(int item, int n) {
  surv->have[item] += n;
  char t[80];
  if (surv->creative) snprintf(t, sizeof t, "+%d %s", n, Sv::NAME[item]);
  else snprintf(t, sizeof t, "+%d %s   (%d)", n, Sv::NAME[item], surv->have[item]);
  tell(t, 1.8f);
}

void Game::hurt(float much, const char* why) {
  Sv& s = *surv;
  if (s.creative || s.safeFor > 0) return;
  s.health -= much;
  jerk(0.25f);
  if (s.health > 0) return;
  // you wake up in your bed, or where you began, without half of what you carried but for your tools
  for (int i = 0; i < Sv::ITEMS; i++)
    if (!Sv::held(i)) s.have[i] /= 2;
  s.health = 1;
  s.breath = s.stamina = 1;
  s.food = s.drink = 0.6f;
  if (s.inCave) leaveCave();
  s.at = s.bed;
  startSurvival();
  char t[120];
  snprintf(t, sizeof t, "%s. You wake up %s, half of what you carried is gone.", why,
           planet::dot(s.bed, s.bed) > 0.5 ? "in your bed" : "by the river");
  tell(t, 7);
}

// everything near you, once a frame: what there is to see, to bump into and to take
void Game::lookRound() {
  Sv& s = *surv;
  solids.clear();
  trunks.clear();
  near_.clear();
  if (s.inCave) return;
  if (!planet::wild) {  // an old homestead on the large planet: nothing else of that game is there
    buildSolids();
    trunkSolids();
    return;
  }
  const planet::D3 n = under();
  s.budget = 90;
  auto solid = [&](Vec3 c, float turn, float hx, float hz, float low, float high) {
    solids.push_back({ c, std::sin(turn), std::cos(turn), hx, hz, low, high });
  };
  auto put_ = [&](const Sv::Find& f, bool gone_) {
    Near o;
    o.f = &f;
    poseOf(f, o.p, o.q);
    o.gone = gone_;
    o.far_ = std::hypot(o.p.x - eye.x, o.p.z - eye.z);
    const Vec3 z = o.q.turn({ 0, 0, 1 });
    const float turn = std::atan2(z.x, z.z), y = o.p.y;
    if (o.far_ < 14) {
      switch (f.shape) {
        case Sv::S_WALL: solid(o.p, turn, 1.45f, 0.16f, y - 1, y + 1.7f); break;
        case Sv::S_CRATE: solid(o.p, turn, 0.41f, 0.41f, y - 1, y + 0.84f); break;
        case Sv::S_DRUM: solid(o.p, turn, 0.27f, 0.27f, y - 1, y + 0.90f); break;
        case Sv::S_LOG: solid(o.p, turn, 1.45f * f.size, 0.22f * f.size, y - 1, y + 0.42f * f.size); break;
        case Sv::S_STUMP: solid(o.p, turn, 0.26f * f.size, 0.26f * f.size, y - 1, y + 0.5f * f.size); break;
        case Sv::S_ROCK:
          if (f.size > 1.4f) solid(o.p, turn, 0.17f * f.size, 0.17f * f.size, y - 1, y + 0.24f * f.size);
          break;
        case Sv::S_MOUTH: {  // the rock on both sides of the way in, and behind it (shaders/mouth.glsl: the three forms)
          const Vec3 x = o.q.turn({ 1, 0, 0 });
          const int form = int(f.seed) % 3;
          const float half_ = form == 0 ? 2.6f : form == 1 ? 2.0f : 1.9f;
          for (float k : { -1.f, 1.f })
            solid(add(add(o.p, x, (half_ + 2.1f) * k), z, -1.0f), turn, 1.95f, 1.7f, y - 2, y + 3.0f);
          solid(add(o.p, z, -4.0f), turn, half_ + 1.6f, 1.3f, y - 2, y + 3.0f);
          break;
        }
      }
    }
    near_.push_back(o);
  };
  Sv::squares(n, Sv::LARGE, 170, [&](int f, int i, int j) {
    const Sv::Site& q = s.siteAt(f, i, j);
    for (const Sv::Find& p : q.parts) {
      auto t = s.taken.find(p.id);
      if (t != s.taken.end() && (p.shape != Sv::S_CRATE || t->second > 1.5e15)) continue;
      put_(p, t != s.taken.end());
    }
  });
  if (eye.y + W.datum < 200)
    Sv::squares(n, Sv::SMALL, 34, [&](int f, int i, int j) {
      const Sv::Find* p = s.findAt(f, i, j);
      if (!p) return;
      auto t = s.taken.find(p->id);
      if (t != s.taken.end()) {
        if (s.lived - t->second < 1500) return;  // it has grown or fallen again
        s.taken.erase(t);
      }
      if (s.cleared(p->n)) return;
      put_(*p, false);
    });
  buildSolids();  // what you built
  trunkSolids();
  // trunks, for what flies: x, how thick, z
  if (!s.shots.empty() || !s.birds.empty()) {
    const auto& wood = W.wood;
    for (size_t i = 0; i < std::min<size_t>(wood.order.size(), 420); i++) {
      const auto& t = wood.t[(wood.at[1] + wood.order[i].first & wood.SIDE - 1) +
                             wood.SIDE * (wood.at[2] + wood.order[i].second & wood.SIDE - 1)];
      if (t.kind < 24 || t.kind >= 36) continue;
      double x, z;
      W.chart.at(t.n, x, z);
      trunks.push_back({ (float)x, 0.10f + 0.12f * t.size, (float)z });
    }
  }
}

// ---- animals

void Game::flyBirds(float dt) {
  Sv& s = *surv;
  using B = Sv::Bird;
  s.birdIn -= dt;
  if (s.birdIn < 0 && s.birds.size() < 14 && !s.inCave) {
    s.birdIn = any(0.5f, 3);
    const float a = any(0, 6.283f), r = any(45, 75);
    const Vec3 c{ eye.x + r * std::sin(a), 0, eye.z + r * std::cos(a) };
    const bool wet = planet::height(W.chart.dir(c.x, c.z), true) < -0.3;
    const int shape = wet                ? Sv::S_DUCK
                      : any(0, 1) < 0.6f ? Sv::S_SONGBIRD
                                         : Sv::S_CROW,
              many = shape == Sv::S_CROW ? 1 + rand() % 2 : 2 + rand() % 3;
    for (int i = 0; i < many; i++) {
      B b;
      b.shape = shape;
      b.p = { c.x + any(-4, 4), 0, c.z + any(-4, 4) };
      b.p.y = groundAt(b.p.x, b.p.z) + any(9, 20);
      b.goal = { eye.x + any(-25, 25), b.p.y, eye.z + any(-25, 25) };
      b.seed = any(0, 999);
      b.beat = any(0, 1);
      b.t = any(4, 14);
      s.birds.push_back(b);
    }
  }
  for (B& b : s.birds) {
    const float g = groundAt(b.p.x, b.p.z), away = std::hypot(b.p.x - eye.x, b.p.z - eye.z);
    b.t -= dt;
    const bool small_ = b.shape == Sv::S_SONGBIRD;
    if (b.does == B::FALLS) {
      b.v.y -= grav() * dt;
      const float drag = std::exp(-0.5f * dt);
      b.v = { b.v.x * drag, b.v.y * drag, b.v.z * drag };
      b.p = add(b.p, b.v, dt);
      b.roll += b.spin * dt;
      if (b.p.y < g + 0.06f) {
        b.p.y = g + 0.06f;
        b.does = B::LIES;
        b.t = 400;
        b.roll = 1.9f;
        sound.thud = 0.3f * loud();
      }
      continue;
    }
    if (b.does == B::LIES) continue;
    if (b.does == B::SITS) {
      // it hops off when you come, a running foot is heard from farther
      const float fear = in.key[VK_SHIFT] ? 15.f : crouching() ? 4.5f : 8.5f;
      if (b.t < 0 || away < fear) {
        b.does = B::FLIES;
        const float a = std::atan2(b.p.x - eye.x, b.p.z - eye.z) + any(-0.6f, 0.6f);
        b.goal = { b.p.x + 40 * std::sin(a), g + any(8, 16), b.p.z + 40 * std::cos(a) };
        b.v = { 2 * std::sin(a), 3, 2 * std::cos(a) };
        b.t = any(8, 20);
        b.beat = any(0, 1);
      }
      continue;
    }
    Vec3 to = add(b.goal, b.p, -1);
    float l = leng(to);
    const bool lands = b.goal.y < groundAt(b.goal.x, b.goal.z) + 0.5f;
    if (lands && l < 0.5f) {
      b.does = B::SITS;
      b.p = b.goal;
      b.v = {};
      b.t = any(6, 30);
      continue;
    }
    if (l < 4 && !lands || b.t < 0 && !lands) {
      b.t = any(8, 18);
      const bool down = any(0, 1) < 0.5f && away > 12;
      const float a = any(0, 6.283f), r = any(8, 34);
      b.goal = { (away > 60 ? eye.x : b.p.x) + r * std::sin(a), 0, (away > 60 ? eye.z : b.p.z) + r * std::cos(a) };
      const double land = planet::height(W.chart.dir(b.goal.x, b.goal.z));
      const float gy = groundAt(b.goal.x, b.goal.z);
      const bool fits = b.shape == Sv::S_DUCK ? land < -0.2 : land > 0.1;
      b.goal.y = down && fits ? gy + (b.shape == Sv::S_DUCK ? 0.10f
                                      : small_              ? 0.047f
                                                            : 0.15f)
                              : gy + any(6, small_ ? 12.f : 20.f);
      to = add(b.goal, b.p, -1);
      l = std::max(leng(to), 0.01f);
    }
    const float fast = (small_ ? 7.f : 9.f) * (lands ? std::clamp(l / 6, 0.12f, 1.f) : 1);
    const Vec3 want = add({}, to, fast / std::max(l, 0.01f));
    const float k = 1 - std::exp(-dt * (lands && l < 5 ? 4.f : 1.3f));
    const Vec3 was = b.v;
    b.v = mix(b.v, want, k);
    if (b.p.y < g + 1.2f && !lands) b.v.y += 6 * dt;
    const Vec3 before = b.p;
    b.p = add(b.p, b.v, dt);
    b.p.y = std::max(b.p.y, g + 0.05f);
    Vec3 hit;
    int of;
    if (away < 40 && !solids.empty() && blocked(before, b.p, hit, of)) b.p = before, b.v = { 0, 3, 0 }, b.t = 0;  // walls
    const float turn = (was.x * b.v.z - was.z * b.v.x) / std::max(0.5f, dot3(b.v, b.v)) / std::max(dt, 1e-3f);
    b.roll += (std::clamp(-turn * 0.5f, -0.9f, 0.9f) - b.roll) * std::min(1.f, 4 * dt);
    if (std::hypot(b.v.x, b.v.z) > 0.2f) b.yaw = std::atan2(b.v.x, b.v.z);
    // it beats when it climbs and glides when it sinks
    const float rate = (small_ ? 11.f : b.shape == Sv::S_DUCK ? 7.f : 4.2f) * (b.v.y < -0.8f && !lands ? 0.12f : 1.f);
    b.beat = std::fmod(b.beat + rate * dt, 1.f);
  }
  std::erase_if(s.birds,
                [&](const B& b) { return std::hypot(b.p.x - eye.x, b.p.z - eye.z) > 130 || b.does == B::LIES && b.t < 0; });
}

void Game::swimFish(float dt) {
  Sv& s = *surv;
  const float level = float(-W.datum);
  auto bed = [&](float x, float z) { return float(planet::height(W.chart.dir(x, z)) - W.datum); };
  s.fishIn -= dt;
  if (s.fishIn < 0 && s.fish.size() < 9) {
    s.fishIn = 0.4f;
    const float a = any(0, 6.283f), r = any(4, 24), x = eye.x + r * std::sin(a), z = eye.z + r * std::cos(a), b = bed(x, z);
    if (b < level - 0.45f) {
      Sv::Fish f;
      f.shape = planet::swamp(W.chart.dir(x, z), 99) > 0.3 || any(0, 1) < 0.35f ? Sv::S_CARP : Sv::S_TROUT;
      f.p = f.goal = { x, std::max(b + 0.12f, level - any(0.18f, 0.9f)), z };
      f.seed = any(0, 999);
      f.yaw = a;
      s.fish.push_back(f);
    }
  }
  for (Sv::Fish& f : s.fish) {
    if (f.dead) {
      f.p.y += (level - 0.03f - f.p.y) * std::min(1.f, dt);
      continue;
    }
    f.t -= dt;
    f.fear = std::max(0.f, f.fear - dt);
    const float away = std::hypot(f.p.x - eye.x, f.p.z - eye.z);
    if (away < 2.6f && eye.y - 1.6f < level && f.fear <= 0) {
      f.fear = 2;
      f.t = 0;
    }
    if (f.t < 0) {
      f.t = any(2, 6);
      float a = any(0, 6.283f), r = any(1, 5);
      if (f.fear > 0) {
        a = std::atan2(f.p.x - eye.x, f.p.z - eye.z) + any(-0.7f, 0.7f);
        r = 6;
      } else if (s.cast && std::hypot(f.p.x - s.bob.x, f.p.z - s.bob.z) < 9) {  // it has seen the bait
        a = std::atan2(s.bob.x - f.p.x, s.bob.z - f.p.z);
        r = std::hypot(f.p.x - s.bob.x, f.p.z - s.bob.z);
      }
      for (int k = 0; k < 5; k++, a += 1.3f, r *= 0.8f) {
        const float x = f.p.x + r * std::sin(a), z = f.p.z + r * std::cos(a), b = bed(x, z);
        if (b > level - 0.4f) continue;
        f.goal = { x, std::max(b + 0.12f, level - any(0.15f, 1.0f)), z };
        break;
      }
    }
    const Vec3 to = add(f.goal, f.p, -1);
    const float l = std::hypot(to.x, to.z), fast = f.fear > 0 ? 2.6f : std::min(0.55f, l);
    f.speed += (fast - f.speed) * std::min(1.f, 3 * dt);
    if (l > 0.05f) f.yaw += std::remainder(std::atan2(to.x, to.z) - f.yaw, 6.2831853f) * std::min(1.f, 3.5f * dt);
    Vec3 q = f.p;
    q.x += std::sin(f.yaw) * f.speed * dt;
    q.z += std::cos(f.yaw) * f.speed * dt;
    if (bed(q.x, q.z) > level - 0.3f) f.t = 0, f.yaw += 2 * dt;
    else f.p = q;
    f.p.y += std::clamp(to.y, -0.2f, 0.2f) * dt;
    f.p.y = std::clamp(f.p.y, bed(f.p.x, f.p.z) + 0.10f, level - 0.10f);
    f.beat += (2 + 9 * f.speed) * dt;
  }
  std::erase_if(s.fish, [&](const Sv::Fish& f) { return std::hypot(f.p.x - eye.x, f.p.z - eye.z) > 34; });
}

// ---- spears, arrows, bits of rock, the float

void Game::flyThings(float dt) {
  Sv& s = *surv;
  if (!s.inCave) wrecksOn(dt * timeRate());
  using B = Sv::Bird;
  const float level = float(-W.datum);
  for (Sv::Shot& o : s.shots) {
    o.age += dt;
    if (o.stuck) {
      if (o.bird >= 0 && o.bird < (int)s.birds.size() && s.birds[o.bird].seed == o.seed) o.p = s.birds[o.bird].p;
      continue;
    }
    // a slender thing: little drag, and it turns into its way
    const bool wet = !s.inCave && o.p.y < level;
    const float fast = leng(o.v), drag = std::exp(-(wet ? 5.f : (o.item == Sv::ARROW ? 0.0022f : 0.0012f) * fast) * dt);
    o.v = { o.v.x * drag, o.v.y * drag - grav() * dt * (wet ? 0.15f : 1.f), o.v.z * drag };
    const Vec3 from = o.p, to = add(o.p, o.v, dt), tip = add(to, unit(o.v), 0.3f);
    for (size_t i = 0; i < s.birds.size(); i++) {
      B& b = s.birds[i];
      if (b.does == B::LIES || b.does == B::FALLS || toLine(b.p, from, tip) > (b.shape == Sv::S_SONGBIRD ? 0.16f : 0.27f))
        continue;
      b.does = B::FALLS;
      b.v = add(b.v, o.v, 0.15f);
      b.spin = any(5, 11);
      o.stuck = true;
      o.bird = (int)i;
      o.seed = b.seed;
      sound.thud = 0.5f * loud();
      tell("Hit!", 1.5f);
      // the others are off
      for (B& c : s.birds)
        if (c.does == B::SITS) c.t = 0;
      break;
    }
    if (o.stuck || beastShot(o, from, tip)) continue;
    for (Sv::Fish& f : s.fish)
      if (!f.dead && !s.inCave && toLine(f.p, from, tip) < 0.22f) {
        f.dead = true;
        sound.splash = 0.6f * loud();
        tell("Speared a fish. E takes it.", 2);
      }
    if (!s.inCave && from.y >= level && to.y < level && planet::height(W.chart.dir(to.x, to.z)) < 0) {
      sound.splash = 0.4f * loud();
      for (Sv::Fish& f : s.fish) f.fear = 2.5f, f.t = 0;
    }
    Vec3 at;
    int what;
    if (blocked(from, tip, at, what)) {
      o.p = add(at, unit(o.v), o.item == Sv::ARROW ? -0.33f : -0.72f);
      o.stuck = true;
      (what == 2 ? sound.chop : sound.thud) = std::min(1.f, fast / 40) * loud();
    } else o.p = to;
  }
  std::erase_if(s.shots, [&](const Sv::Shot& o) { return o.age > 900 || o.p.y < eye.y - 90; });
  if (s.shots.size() > 40) s.shots.erase(s.shots.begin());
  // shavings are light: the air slows them, they flutter down and stay for a while
  for (Sv::Chip& o : s.chips) {
    o.age += dt;
    if (o.rests) continue;
    o.v.y -= grav() * dt;
    o.v = add({}, o.v, std::exp(-3.2f * dt));
    o.p = add(o.p, o.v, dt);
    o.turn += o.spin * dt;
    float floor_;
    if (s.inCave) {
      const cave::V c = s.cave_.corner;
      floor_ = s.cave_.at({ o.p.x - c.x, o.p.y - c.y, o.p.z - c.z }) < 0.012f ? o.p.y : -1e9f;
    } else floor_ = std::max(groundAt(o.p.x, o.p.z), standing(o.p.x, o.p.z, o.p.y)) + 0.010f;
    if (o.p.y <= floor_) {
      o.p.y = floor_;
      o.rests = true;
    }
  }
  std::erase_if(s.chips, [](const Sv::Chip& o) { return o.age > 240; });
  if (s.chips.size() > 90) s.chips.erase(s.chips.begin(), s.chips.end() - 90);
  // broken rock falls, rolls and comes to rest
  for (Sv::Lump& o : s.lumps) {
    o.age += dt;
    if (o.rests || !s.inCave) continue;
    o.v.y -= grav() * dt;
    const cave::V c = s.cave_.corner;
    const float r = 0.13f * o.size + 0.02f;
    o.p = add(o.p, o.v, dt);
    const cave::V l{ o.p.x - c.x, o.p.y - c.y, o.p.z - c.z };
    const float d = s.cave_.at(l);
    if (d < r) {
      const cave::V nn = s.cave_.normal(l);
      const Vec3 q{ nn.x, nn.y, nn.z };
      const float into = dot3(o.v, q);
      o.p = add(o.p, q, r - d);
      if (into < 0) {
        const Vec3 along = add(o.v, q, -into);
        o.v = add(add({}, along, 0.72f), q, -0.28f * into);
        o.spin = leng(along) / std::max(r, 0.03f);
        if (into < -1.2f) sound.rock = std::min(0.5f, -into * 0.10f) * loud();
      }
      if (leng(o.v) < 0.25f && q.y > 0.5f) o.rests = true;
    }
    o.turn += o.spin * dt;
  }
  std::erase_if(s.lumps, [](const Sv::Lump& o) { return o.age > 600; });
  if (s.cast) {
    if (s.bob.y > level + 0.02f || s.bobV.y > 0) {
      s.bobV.y -= grav() * dt;
      s.bob = add(s.bob, s.bobV, dt);
      const float g = float(planet::height(W.chart.dir(s.bob.x, s.bob.z)) - W.datum);
      if (g > level - 0.25f && s.bob.y < std::max(g, level) + 0.03f) {
        s.cast = false;
        tell("The hook has to land in deeper water.", 2);
      } else if (s.bob.y <= level + 0.02f) {
        s.bobV = {};
        s.bob.y = level + 0.01f;
        s.biteIn = any(5, 14);
        sound.splash = 0.35f * loud();
      }
    } else {
      s.biteIn -= dt;
      // a fish close by bites sooner
      for (const Sv::Fish& f : s.fish)
        if (!f.dead && std::hypot(f.p.x - s.bob.x, f.p.z - s.bob.z) < 1.2f) s.biteIn -= 2 * dt;
      if (!s.bites && s.biteIn < 0) {
        s.bites = true;
        s.biteFor = 1.3f;
        sound.splash = 0.3f * loud();
      }
      if (s.bites && (s.biteFor -= dt) < 0) {
        s.bites = false;
        s.biteIn = any(4, 11);
      }
      s.bob.y = level + 0.01f +
                (s.bites ? -0.10f + 0.04f * std::sin(30 * s.biteFor) : 0.012f * std::sin(3 * (float)beach.simTime));
    }
    if (std::hypot(s.bob.x - eye.x, s.bob.z - eye.z) > 24) s.cast = false;
  }
}

// ---- hands

// a blow lands: what does it do?
void Game::strike() {
  Sv& s = *surv;
  const Vec3 e = s.inCave ? s.caveEye : eye, d = fwd();
  Vec3 at;
  int what;
  Sv::Tool tool = Sv::tool(s.hand);
  if (s.hand >= 0 && s.keen[s.hand] > 0) {  // fresh from the grindstone
    s.keen[s.hand]--;
    tool.damage *= 1.3f, tool.chop *= 1.35f;
  }
  const float reach = tool.reach;
  if (forgeBlow()) return;
  if (hitBeast(e, d, reach, tool.damage)) {
    jerk(0.08f);
    sound.thud = 0.6f * loud();
    return;
  }
  // game you can reach
  for (Sv::Bird& b : s.birds)
    if (!s.inCave && b.does != Sv::Bird::LIES && b.does != Sv::Bird::FALLS && toLine(b.p, e, add(e, d, reach)) < 0.28f) {
      b.does = Sv::Bird::FALLS;
      b.v = add({ 0, 1, 0 }, d, 3);
      b.spin = 7;
      tell("Hit!", 1.5f);
      return;
    }
  for (Sv::Fish& f : s.fish)
    if (!s.inCave && !f.dead && toLine(f.p, e, add(e, d, reach + 0.6f)) < 0.24f) {
      f.dead = true;
      sound.splash = 0.7f * loud();
      tell("Got it. E takes the fish.", 2);
      return;
    }
  if (tool.chop > 0 && !s.inCave) {
    // a log or a stump of the forest floor gives wood
    for (const Near& o : near_)
      if ((o.f->shape == Sv::S_LOG || o.f->shape == Sv::S_STUMP) &&
          toLine(add(o.p, { 0, 0.2f, 0 }), e, add(e, d, 2.6f)) < (o.f->shape == Sv::S_LOG ? 0.9f : 0.5f)) {
        sound.chop = loud();
        jerk(0.05f);
        if (++blows_[o.f->id] >= std::ceil((o.f->shape == Sv::S_LOG ? 6 : 4) / tool.chop)) {
          blows_.erase(o.f->id);
          s.taken[o.f->id] = s.lived;
          gain(Sv::LOG, o.f->shape == Sv::S_LOG ? 4 : 1);
        }
        return;
      }
    const size_t down = falling.size();
    const float* t = beach.stateAt(23);
    const bool tree = t[0] > 0.5f && t[3] < 3;
    axeBite = std::max(1.f, tool.chop);  // copper, iron and a fresh edge go deeper
    swing();
    axeBite = 1;
    if (tree && rand() % 3 == 0) gain(Sv::STICK, 1);
    if (falling.size() > down && falling.back().palm) gain(Sv::LOG, 6);  // other trees are cut up where they lie
    return;
  }
  if (!blocked(e, add(e, d, reach), at, what)) {
    sound.creak = 0.08f * loud();
    return;
  }
  if (tool.mine > 0) {
    jerk(0.12f);
    sound.rock = 0.9f * loud();
    if (!s.inCave) {  // a boulder of the land breaks, as with the hammer
      use(HAMMER, true, 0);
      const float* h = beach.stateAt(18);
      if (h[3] > 2.5f && h[3] < 3.5f && beach.stateAt(22)[0] < 3) gain(Sv::STONE, 1);
      return;
    }
    const cave::V c = s.cave_.corner, p{ at.x - c.x + d.x * 0.12f, at.y - c.y + d.y * 0.12f, at.z - c.z + d.z * 0.12f };
    const cave::V nn = s.cave_.normal({ at.x - c.x, at.y - c.y, at.z - c.z });
    float got[cave::ROCKS];
    if (s.cave_.rockAt({ at.x - c.x, at.y - c.y, at.z - c.z }) == cave::IRON && tool.mine < 2) {
      tell("Iron. Stone only rings off it: it wants a copper pickaxe.", 2.5f);
      return;
    }
    if (!s.cave_.dig(p, 0.36f * (0.88f + 0.12f * tool.mine), got, tool.mine < 2)) {
      tell("This rock does not give.", 1.5f);
      return;
    }
    static constexpr int GIVES[cave::ROCKS] = { Sv::STONE, Sv::STONE, -1,          Sv::FLINT, Sv::COAL,
                                                Sv::IRON,  Sv::FLINT, Sv::CRYSTAL, Sv::STONE, Sv::COPPER_ORE };
    for (int k = 0; k < cave::ROCKS; k++) {
      if (GIVES[k] < 0 || got[k] <= 0) continue;
      caveGot[k] += got[k];
      // the veins hold just as much rock as they shall give lumps (cave.h)
      const bool ore = k == cave::COAL || k == cave::IRON || k == cave::CRYSTAL || k == cave::COPPER;
      const float each = k == cave::GRAVEL ? 40.f : ore ? cave::LUMP : 16.f;  // litres to a lump
      while (caveGot[k] > each) {
        caveGot[k] -= each;
        Sv::Lump l;
        l.item = GIVES[k];
        l.p = add(at, { nn.x, nn.y, nn.z }, 0.22f);
        l.v = { nn.x * any(0.6f, 1.8f) + any(-0.7f, 0.7f), any(0.2f, 1.6f), nn.z * any(0.6f, 1.8f) + any(-0.7f, 0.7f) };
        l.size = any(0.35f, 0.6f);
        l.seed = any(0, 999);
        l.spin = any(3, 9);
        s.lumps.push_back(l);
      }
    }
    return;
  }
  (what == 2 ? sound.chop : sound.thud) = 0.5f * loud();
}

// what E would do, and its words; doIt: do it
bool Game::reachFor(bool doIt, std::string& words) {
  Sv& s = *surv;
  const Vec3 e = s.inCave ? s.caveEye : eye, d = fwd();
  auto looksTo = [&](Vec3 p, float r) {
    const Vec3 q = add(p, e, -1);
    const float l = leng(q);
    return l < 2.9f && toLine(p, e, add(e, d, 3.2f)) < r;
  };
  for (size_t i = 0; i < s.shots.size(); i++)
    if (s.shots[i].stuck && s.shots[i].cave == s.inCave && looksTo(s.shots[i].p, 0.5f)) {
      words = std::string("E  take the ") + (s.shots[i].item == Sv::ARROW ? "arrow" : "spear");
      if (doIt) {
        gain(s.shots[i].item, 1);
        s.shots.erase(s.shots.begin() + i);
      }
      return true;
    }
  if (!s.inCave && buildUse(doIt, words)) return true;  // doors
  if (seat >= 0) {
    words = "Resting. Any step gets you up";
    if (doIt) getUp();
    return true;
  }
  if (curioUse(doIt, words)) return true;
  if (homeUse(doIt, words)) return true;
  if (s.inCave) {
    const float foot = e.y - 1.7f;
    if (s.cave_.water > -1e8f && pitch < -0.25f && foot < s.cave_.water + 0.5f) {
      words = "E  drink";
      if (doIt) drinkUp();
      return true;
    }
    return false;
  }
  if (forgeReach(doIt, words)) return true;
  for (size_t i = 0; i < s.birds.size(); i++)
    if (s.birds[i].does == Sv::Bird::LIES && looksTo(s.birds[i].p, 0.5f)) {
      words = "E  take the bird";
      if (doIt) {
        const bool small_ = s.birds[i].shape == Sv::S_SONGBIRD;
        gain(Sv::MEAT, small_ ? 1 : 2);
        gain(Sv::FEATHER, small_ ? 2 : 4);
        for (Sv::Shot& o : s.shots)
          if (o.bird == (int)i) gain(o.item, 1), o.age = 1e9f;
          else if (o.bird > (int)i) o.bird--;
        s.birds.erase(s.birds.begin() + i);
      }
      return true;
    }
  if (beastReach(doIt, words)) return true;
  for (size_t i = 0; i < s.fish.size(); i++)
    if (s.fish[i].dead && looksTo(s.fish[i].p, 0.7f)) {
      words = "E  take the fish";
      if (doIt) {
        gain(Sv::MEAT, 2);
        s.fish.erase(s.fish.begin() + i);
      }
      return true;
    }
  for (Sv::Fire& f : s.fires) {
    const Vec3 p = localOf(f.n, f.y);
    if (f.left <= 0 && !f.coal || std::hypot(p.x - eye.x, p.z - eye.z) > 2.6f || !looksTo(add(p, { 0, 0.2f, 0 }), 0.9f))
      continue;
    const bool lays = s.have[Sv::LOG] > 0 && f.logs < 4;
    words = f.coal                  ? "E  take the charcoal"
            : s.have[Sv::MEAT]      ? "E  roast meat"
            : lays                  ? "E  lay a log in for charcoal"
            : s.have[Sv::STICK] > 1 ? "E  put wood on"
            : f.logs                ? "The logs are charring"
                                    : "A fire. Bring meat, logs for charcoal, or sticks to feed it";
    if (!doIt) return true;
    if (f.coal) gain(Sv::CHARCOAL, f.coal), f.coal = 0;
    else if (s.have[Sv::MEAT]) {
      if (roastFor <= 0) roastFor = 4;
    } else if (lays) {
      s.have[Sv::LOG]--;
      f.logs++;
      f.left = std::max(f.left, 0.f) + CHAR_TIME;
      sound.thud = 0.25f * loud();
    } else if (s.have[Sv::STICK] > 1) {
      s.have[Sv::STICK] -= 2;
      f.left += 240;
      tell("The fire will last longer.", 2);
    }
    return true;
  }
  const Near* best = nullptr;
  float most = 0.55f;
  for (const Near& o : near_) {
    if (o.far_ > 3.2f) continue;
    const int k = o.f->shape;
    if (k == Sv::S_WALL || k == Sv::S_RUBBLE || k == Sv::S_MOUTH || k == Sv::S_FIRE ||
        k == Sv::S_LOG || k == Sv::S_STUMP) {
      if ((k == Sv::S_LOG || k == Sv::S_STUMP) && looksTo(add(o.p, { 0, 0.2f, 0 }), 0.8f))
        words = s.anyAxe() ? "Chop it with the axe" : "An axe would split this";
      continue;
    }
    const float up = k == Sv::S_REEDS ? 0.7f : k == Sv::S_FERN ? 0.25f : k == Sv::S_CRATE || k == Sv::S_DRUM ? 0.45f : k == Sv::S_TENT ? 0.7f : 0.08f;
    const Vec3 p = add(o.p, { 0, up, 0 });
    if (leng(add(p, e, -1)) > 2.9f) continue;
    const float l = toLine(p, e, add(e, d, 3.2f)) - (k == Sv::S_TENT ? 0.5f : 0.f);
    if (l < most) {
      most = l;
      best = &o;
    }
  }
  if (best) {
    struct Yield {
      int shape, item, n;
      const char* words;
    };

    static constexpr Yield Y[] = {
      { Sv::S_STICK, Sv::STICK, 1, "E  take the stick" }, { Sv::S_ROCK, Sv::STONE, 1, "E  take the stone" },
      { Sv::S_FLINT, Sv::FLINT, 1, "E  take the flint" }, { Sv::S_REEDS, Sv::FIBRE, 2, "E  pull fibre from the reeds" },
      { Sv::S_FERN, Sv::FIBRE, 1, "E  pull fibre" },      { Sv::S_FEATHER, Sv::FEATHER, 1, "E  take the feather" }
    };
    const Sv::Find& f = *best->f;
    for (const Yield& y : Y)
      if (y.shape == f.shape) {
        words = f.shape == Sv::S_ROCK && f.size > 1.5f ? "Too heavy. A pickaxe breaks it" : y.words;
        if (doIt && !(f.shape == Sv::S_ROCK && f.size > 1.5f)) {
          gain(y.item, f.shape == Sv::S_REEDS && s.have[Sv::KNIFE] ? 4 : y.n);
          s.taken[f.id] = s.lived;
          if (f.shape == Sv::S_FERN && Sv::rnd(f.id, 77) < 0.4) gain(Sv::HERBS, 1);  // they grow in the same shade
          (y.item == Sv::FIBRE ? sound.creak : sound.thud) = 0.25f * loud();
        }
        return true;
      }
    // what the Survey left is good for the house
    if (f.shape == Sv::S_DRUM || f.shape == Sv::S_TENT || f.shape == Sv::S_CRATE && best->gone) {
      const bool tent = f.shape == Sv::S_TENT;
      words = f.shape == Sv::S_DRUM ? "E  take the drum apart for scrap metal"
              : !tent               ? "E  break up the empty crate"
              : s.knife()           ? "E  cut the canvas loose"
                                    : "A knife would cut this canvas loose";
      if (doIt && (!tent || s.knife())) {
        s.taken[f.id] = 2e15;
        if (tent) gain(Sv::CANVAS, 2);
        else {
          if (f.shape == Sv::S_CRATE) gain(Sv::PLANK, 3);
          gain(Sv::SCRAP, f.shape == Sv::S_DRUM ? 2 : 1);
        }
        (tent ? sound.creak : sound.thud) = 0.6f * loud();
      }
      return true;
    }
    if (f.shape == Sv::S_CRATE || f.shape == Sv::S_PACK) {
      words = best->gone ? "Empty" : f.shape == Sv::S_CRATE ? "E  open the crate" : "E  search the pack";
      if (doIt && !best->gone) {
        s.taken[f.id] = 1e15;
        const int k = int(3 * Sv::rnd(f.id, 7));
        if (f.shape == Sv::S_CRATE) gain(k == 0 ? Sv::LOG : k == 1 ? Sv::COAL : Sv::IRON, 3);
        else {
          gain(Sv::FIBRE, 4);
          gain(k == 0 ? Sv::ARROW : k == 1 ? Sv::FLINT : Sv::ROAST, k == 0 ? 5 : 2);
        }
        sound.creak = 0.6f * loud();
      }
      return true;
    }
    if (f.shape == Sv::S_RIFLE) {
      words = "Rusted solid. No use any more";
      return true;
    }
  }
  // clay: from the bank of a river and out of the swamp
  if (pitch < -0.6f) {
    for (float t = 0.6f; t < 3.2f; t += 0.15f) {
      const Vec3 p = add(e, d, t);
      if (p.y > groundAt(p.x, p.z)) continue;
      const planet::D3 n = W.chart.dir(p.x, p.z);
      planet::D3 g;
      const double h = planet::height(n), v = planet::noise(21, n, &g), l = std::sqrt(planet::dot(g, g)),
                   away = std::fabs(v) * planet::R / std::max(l, 1.0);
      if (h > 0.03 && h < 2.5 && (planet::swamp(n, 99) > 0.35 || planet::riverGate(n) > 0.5 && away < 11)) {
        words = "E  dig clay";
        if (doIt && s.clayIn <= 0) {
          s.clayIn = 0.8f;
          gain(Sv::CLAY, 1);
          jerk(0.04f);
          sound.thud = 0.35f * loud();
        }
        return true;
      }
      if (h > -0.3 && h < 4 && footing() == synth::Steps::SAND) {
        words = "E  dig sand";
        if (doIt && s.clayIn <= 0) {
          s.clayIn = 0.6f;
          gain(Sv::SAND, 1);
          sound.thud = 0.2f * loud();
        }
        return true;
      }
      break;
    }
  }
  const float* w = beach.stateAt(9);
  if (w[3] > 0 && std::hypot(w[0] - eye.x, w[2] - eye.z) < 2.6f) {
    words = "E  drink";
    if (doIt) drinkUp();
    return true;
  }
  return !words.empty();
}

void Game::drinkUp() {
  surv->drink = std::min(1.f, surv->drink + 0.25f);
  sound.splash = 0.35f * loud();
  tell("Cold and clear.", 1.2f);
}

void Game::craft(int i) {
  Sv& s = *surv;
  const Sv::Recipe& r = Sv::BOOK[i];
  if (r.where == Sv::ANVIL) return startForge(Sv::forgedShape(r.makes));
  if (r.where == Sv::FURNACE) return tell("Feed the furnace by hand: look at it and press E.", 3);
  if (r.where == Sv::BENCH && !stationNear(Sv::B_WORKBENCH, 3.5f)) return tell("Stand by a workbench for that.", 2.5f);
  if (!s.can(r)) {
    tell(r.carved && !s.knife()                   ? "You need a knife to carve that."
         : r.makes == Sv::PLANK && !s.anyAxe()    ? "You need an axe to split planks."
                                                  : "You have not got all you need.",
         2.5f);
    return;
  }
  if (r.makes >= Sv::PIECE) return buildPick(r.makes - Sv::PIECE);
  if (r.makes >= Sv::FIREPLACE) {
    static constexpr int SHAPES[5] = { Sv::S_FIRE, Sv::S_FLOOR, Sv::S_LOGWALL, Sv::S_DOOR, Sv::S_ROOF };
    buildPick(SHAPES[r.makes - Sv::FIREPLACE]);
    return;
  }
  s.making = i;
  s.makeT = 0;
  s.building = -1;
}

// what is in the hands is ready
void Game::craftDone() {
  Sv& s = *surv;
  const Sv::Recipe& r = Sv::BOOK[s.making];
  if (r.where == Sv::JOB) jobDone(r.makes);
  else if (s.can(r)) {
    // Stone tools and fired clay follow the shared headless crafting rules.
    bool craftRuleOk = true;
    if (r.makes == Sv::AXE || r.makes == Sv::PICK) {
      sandbox::ItemLedger ledger;
      ledger.add(sandbox::Material::StoneShard, uint32_t(std::max(0, s.have[Sv::STONE])));
      const sandbox::KnapTool tool = r.makes == Sv::AXE ? sandbox::KnapTool::Axe : sandbox::KnapTool::ProspectingPick;
      craftRuleOk = sandbox::knapStoneTool(tool, ledger).ok;
    } else if (r.makes == Sv::H_BOWL || r.makes == Sv::H_JUG || r.makes == Sv::H_CUPS || r.makes == Sv::H_POT) {
      sandbox::ItemLedger ledger;
      ledger.add(sandbox::CraftItem::Clay, uint32_t(std::max(0, s.have[Sv::CLAY]) * 2));
      craftRuleOk = sandbox::formClay(sandbox::ClayForm::Bowl, 1, ledger).ok;
    }
    if (!craftRuleOk) {
      tell("The material will not take that shape.", 2.5f);
      s.making = -1;
      return;
    }
    s.pay(r);
    gain(r.makes, r.n);
    if (Sv::held(r.makes)) s.hand = r.makes;
  }
  s.making = -1;
}

// the cheat Creative mode: every tool and more than enough of everything, no needs, no harm, and flying (moving.inc)
void Game::creative(float dt) {
  Sv& s = *surv;
  s.safeFor = std::max(0.f, s.safeFor - dt);
  const bool on = set_.on(Settings::CREATIVE);
  if (on != s.creative) {
    if (on) {
      std::copy(s.have, s.have + Sv::ITEMS, s.bag);
      tell("Creative mode. Everything is free, nothing hurts. Space twice: fly. F: land.", 6);
    } else {
      std::copy(s.bag, s.bag + Sv::ITEMS, s.have);
      if (s.hand >= 0 && !s.have[s.hand]) s.hand = -1;
      s.making = s.building = -1;
      if (!testing) fly = false;
      s.safeFor = 6;  // you may be high up
      tell("Creative mode is off. You have your own things again.", 4);
    }
    s.creative = on;
  }
  if (!on) return;
  for (int i = 0; i < Sv::ITEMS; i++) s.have[i] = Sv::held(i) ? 1 : 999;
  s.health = s.food = s.drink = s.warmth = s.breath = s.stamina = 1;
  s.torchLeft = 300;
  s.lanternLeft = 600;
}

// the ground has another map now: what moves comes along
void Game::chartOn() {
  Sv& s = *surv;
  if (s.chart != W.chart.id) {
    if (s.chart && s.on.id == s.chart) {
      auto over = [&](Vec3& p, float d) {
        double x, z;
        W.chart.at(s.on.dir(p.x, p.z), x, z);
        p = { (float)x, p.y + d, (float)z };
      };
      for (auto& b : s.birds) over(b.p, 0), over(b.goal, 0);
      for (auto& f : s.fish) over(f.p, 0), over(f.goal, 0);
      for (auto& o : s.shots) over(o.p, 0);
      for (auto& o : s.wrecks) over(o.p, 0), o.gx = 1e9f;
    }
    s.cast = false;
    s.on = W.chart;
    s.chart = W.chart.id;
  }
}

// one frame of the player's hands. mine: the keys as they were pressed, taken from the sandbox
void Game::survive(float dt, const Input& mine) {
  Sv& s = *surv;
  s.lived += dt;
  creative(dt);
  s.dark = std::max(0.f, s.dark - 1.6f * dt);
  // needs: food lasts 25 minutes, water 15
  const bool runs = in.key[VK_SHIFT] && std::hypot(vel.x, vel.z) > 3;
  const float slow = s.rested > 0 ? 0.6f : 1.f;  // rested by your own fire
  s.food = std::max(0.f, s.food - dt / 1500 * (runs ? 1.8f : 1) * slow);
  s.drink = std::max(0.f, s.drink - dt / 900 * (runs ? 1.8f : 1) * slow);
  // ---- swimming: one stroke oscillator drives posture, surge, breath stamina and drowning
  const sandbox::SwimParams& sw = sandbox::defaultSwimParams();
  const bool deepNow = inDeepWater();
  double headDepthM = 0.0;
  if (deepNow)
    headDepthM = std::max(0.0, double(waterTop() - eye.y));
  else if (s.inCave && s.cave_.water > -1e8f)
    headDepthM = std::max(0.0, double(s.cave_.water - s.caveEye.y));
  const bool under = headDepthM > 0.02;
  const bool moveKey = in.key['W'] || in.key['S'] || in.key['A'] || in.key['D'];
  const bool sprintSwim = deepNow && moveKey && in.key[VK_SHIFT] && s.stamina > 0.05f;
  double effort = 0.0;
  if (deepNow) {
    if (sprintSwim)
      effort = 1.3;
    else if (moveKey)
      effort = 0.55;
    else if (in.key[VK_SPACE] || in.key[VK_CONTROL])
      effort = 0.4;
    else
      effort = 0.12;
  } else if (s.inCave && s.cave_.water > -1e8f && moveKey) {
    effort = 0.35;
  }
  const double speedCmd = deepNow && moveKey ? (sprintSwim ? 0.9 : 0.45) : 0.0;
  swimHeadDepthM = float(headDepthM);
  swimSpeedCmd = float(speedCmd);
  swimEffort = float(effort);
  swimActive = deepNow || under || (s.inCave && s.cave_.water > -1e8f);
  swimStroke = int(sandbox::swimStrokeFor(speedCmd, headDepthM, sw));
  if (swimActive) {
    const double freq = sandbox::swimStrokeFrequencyHz(static_cast<sandbox::SwimStroke>(swimStroke), sw) *
                        (sprintSwim ? 1.15 : 1.0);
    swimPhase = sandbox::advanceSwimPhase(swimPhase, freq, dt);
  }
  swimSurge = float(sandbox::swimStrokeSurge(static_cast<sandbox::SwimStroke>(std::clamp(swimStroke, 0, 3)), swimPhase));
  if (s.creative) {
    s.breath = s.stamina = 1.f;
    swimSpeedFactor = 1.f;
  } else {
    sandbox::SwimBreathState bst{ s.breath, s.stamina };
    const sandbox::SwimBreathResult br = sandbox::stepSwimBreath(bst, sw, dt, headDepthM, effort);
    s.breath = float(bst.breath);
    s.stamina = float(bst.stamina);
    swimSpeedFactor = float(br.speedFactor);
    if (br.drowningDamage > 0.0 && (s.health -= float(br.drowningDamage)) <= 0.f) hurt(0.01f, "You drowned");
  }
  if (s.food <= 0 || s.drink <= 0) {
    if ((s.health -= dt / 120) <= 0) hurt(0.01f, s.food <= 0 ? "You starved" : "You died of thirst");
  } else if (!under && s.food > 0.3f && s.drink > 0.3f) s.health = std::min(1.f, s.health + dt / 150);
  for (Sv::Fire& f : s.fires) f.left -= dt;
  std::erase_if(s.fires, [](const Sv::Fire& f) { return f.left < -120 && !f.logs && !f.coal; });
  chartOn();
  lookRound();
  if (!s.inCave) {
    prepareCave();
    flyBirds(dt);
    swimFish(dt);
    beastsOn(dt);
  }
  flyThings(dt);
  forgeTick(dt);
  powerTick(dt);
  tectonicsTick(dt);  // the geological clock: slab sinking, faults loading and snapping, felt earthquakes
  const Vec3 e = s.inCave ? s.caveEye : eye;
  // lumps of rock you walk over go into the bag
  for (Sv::Lump& o : s.lumps)
    if (o.age > 0.5f && std::hypot(o.p.x - e.x, o.p.z - e.z) < 0.75f && std::fabs(o.p.y - e.y + 1.6f) < 1.2f) {
      gain(o.item, 1);
      o.age = 1e9f;
      sound.thud = 0.15f * loud();
    }
  if (s.lit()) {
    if ((s.torchLeft -= dt) < 0) {
      s.torchLeft = 300;
      if (--s.have[Sv::TORCH] <= 0) {
        if (s.hand == Sv::TORCH) s.hand = -1;
        tell("The torch has burnt down.", 3);
      }
    }
  }
  if (roastFor > 0 && (roastFor -= dt) <= 0 && s.have[Sv::MEAT]) {
    s.have[Sv::MEAT]--;
    gain(Sv::ROAST, 1);
  }
  s.swing = std::max(0.f, s.swing - dt / Sv::tool(s.hand).time);
  homeTick(dt);
  curioTick(dt);
  buildTick(dt);
  craftTick(dt);
  if (menuOpen || editing) return;

  // ---- choosing: number keys, or the wheel through what you own
  int own[Sv::ITEMS], n = 0;
  for (int i = 0; i < Sv::ITEMS; i++)
    if (Sv::held(i) && s.have[i] > 0) own[n++] = i;
  const int was = s.hand;
  if (s.making < 0) buildKeys(mine);
  if ((mine.hit['Q'] || mine.hit['0']) && s.building < 0) s.hand = -1;
  for (int k = 0; k < n && k < 9; k++)
    if (mine.hit['1' + k] && s.building < 0) s.hand = s.hand == own[k] ? -1 : own[k];
  if (n && std::fabs(mine.wheel) > 0.5f && !clickHold && s.building < 0) {
    int at = -1;
    for (int k = 0; k < n; k++)
      if (own[k] == s.hand) at = k;
    at = (at + 1 + (mine.wheel > 0 ? 1 : n) + n + 1) % (n + 1) - 1;
    s.hand = at < 0 ? -1 : own[at];
  }
  if (s.hand >= 0 && s.have[s.hand] <= 0) s.hand = -1;
  if (s.hand != was) {
    s.building = -1;
    s.draw = s.swing = 0;
    s.cast = false;
  }

  // ---- a mark of your own in the grip of a weapon
  if (mine.hit['C'] && s.making < 0 && s.hand >= Sv::KNIFE && s.hand != Sv::TORCH && s.hand != Sv::LANTERN && s.hand != Sv::LIGHTER && s.knife()) {
    for (int i = 0; i < Sv::RECIPES; i++)
      if (Sv::BOOK[i].makes == Sv::NOTCH) s.making = i, s.makeT = 0, s.building = -1;
    s.notching = s.hand;
  }

  // ---- eating
  if (mine.hit['F'] && !s.creative) {
    if (s.have[Sv::ROAST]) {
      s.have[Sv::ROAST]--;
      s.food = std::min(1.f, s.food + 0.35f);
      tell("That was good.", 1.5f);
    } else if (s.have[Sv::JERKY]) {
      s.have[Sv::JERKY]--;
      s.food = std::min(1.f, s.food + 0.28f);
      tell("Tough and salty.", 1.5f);
    } else if (s.have[Sv::MEAT]) {
      s.have[Sv::MEAT]--;
      s.food = std::min(1.f, s.food + 0.12f);
      tell("Raw. Your stomach turns: roast it at a fire.", 3);
      hurt(0.08f, "Raw meat");
    } else tell("Nothing to eat. Hunt birds or catch fish.", 2);
  }

  // ---- making something takes both hands and some time
  if (s.making >= 0) {
    const Sv::Recipe& r = Sv::BOOK[s.making];
    const float a = s.makeT;
    if (mine.right) {
      s.making = -1;
      craft_.more = 0;
      return;
    }
    if (r.carved) {
      // the knife moves while you hold the button, and ends the stroke it has begun
      const int i = int(a / Sv::STROKE);
      const float in_ = a / Sv::STROKE - i;
      if (mine.left && in.look | testing || in_ > 0.02f) s.makeT += std::min(dt, 0.1f);
      const float to = s.makeT / Sv::STROKE - i;
      if (in_ < Sv::REACH && to >= Sv::REACH) sound.creak = 0.35f * loud();
      if (to >= 0.97f && in_ < 0.97f) {  // the shaving comes off
        sound.chop = 0.16f * loud();
        for (int c = 0; c < 3; c++) {
          Sv::Chip o;
          o.seed = float((i * 7 + c * 31 + int(s.lived * 10)) % 997);
          const float x = std::fmod(o.seed * 0.618f, 1.f) - 0.5f, y = std::fmod(o.seed * 0.377f, 1.f);
          o.p = add(s.chipAt, s.chipV, -0.02f * c);
          o.v = add(add({}, s.chipV, 0.55f + 0.5f * y),
                    { 2.2f * x, 0.6f + 1.3f * y, 2.4f * (std::fmod(o.seed * 0.713f, 1.f) - 0.5f) });
          o.spin = 9 + 20 * y;
          s.chips.push_back(o);
        }
      }
    } else {
      s.makeT += dt;
      if (std::floor(a * 2.2f) != std::floor(s.makeT * 2.2f)) sound.thud = 0.22f * loud();
    }
    if (s.makeT >= (r.carved ? Sv::STROKES * Sv::STROKE : r.seconds)) craftDone();
    return;
  }

  const bool L = mine.left && in.look | testing, R = mine.right, press = L && !s.wasL, let = !L && s.wasL, pressR = R && !s.wasR;
  s.wasL = L;
  s.wasR = R;

  // ---- building
  if (s.building >= 0) {
    buildMode(dt, mine, press, pressR);
    return;
  }

  // ---- the tool in your hand
  const bool cross_ = s.hand == Sv::CROSSBOW;
  if (carveHome(dt, L)) {
  } else if (s.hand == Sv::HAMMER && hammerWork(mine, press)) {
  } else if (s.hand == Sv::BOW || cross_) {
    if (L && s.have[Sv::ARROW] > 0) {
      if (s.draw <= 0) sound.creak = (cross_ ? 0.5f : 0.25f) * loud();
      s.draw = std::min(1.f, s.draw + dt / (cross_ ? 1.8f : 0.9f));
    } else if (press) tell("No arrows.", 1.5f);
    // the crossbow holds its string only when it is spanned to the end
    if (let && s.draw > (cross_ ? 0.99f : 0.25f) && s.have[Sv::ARROW] > 0) {
      s.have[Sv::ARROW]--;
      Sv::Shot o;
      o.item = Sv::ARROW;
      o.cave = s.inCave;
      const Vec3 d = fwd();
      o.p = add(add(e, d, 0.5f), right(), 0.05f);
      o.p.y -= 0.05f;
      o.v = add({}, d, cross_ ? 72.f : 12 + 40 * s.draw);  // 52 m/s at full draw of the bow
      o.seed = any(0, 999);
      s.shots.push_back(o);
      sound.thud = 0.4f * loud();
      jerk(0.03f);
    }
    if (!L) s.draw = std::max(0.f, s.draw - 7 * dt);
  } else if ((s.hand == Sv::SPEAR || s.hand == Sv::IRON_SPEAR) && pressR) {
    s.have[s.hand]--;
    Sv::Shot o;
    o.item = s.hand;
    o.cave = s.inCave;
    o.p = add(add(e, fwd(), 0.6f), right(), 0.2f);
    o.v = add(add({}, fwd(), 19), { 0, 1, 0 });
    o.seed = any(0, 999);
    s.shots.push_back(o);
    if (!s.have[s.hand]) s.hand = -1;
  } else if (s.hand == Sv::ROD) {
    if (press && !s.cast) {
      s.cast = true;
      s.bites = false;
      s.swing = 1;
      s.struck = true;
      s.bob = add(e, fwd(), 1.5f);
      s.bobV = add(add({}, fwd(), 9), { 0, 3, 0 });
    } else if (press) {
      if (s.bites) {
        gain(Sv::MEAT, 2);
        tell("A fish! Roast it at a fire.", 3);
        sound.splash = 0.8f * loud();
        if (!s.fish.empty()) s.fish.pop_back();
      }
      s.cast = s.bites = false;
    }
  } else if (s.hand >= 0 && s.hand != Sv::TORCH && s.hand != Sv::LANTERN && s.hand != Sv::LIGHTER) {
    if (L && s.swing <= 0) {
      s.swing = 1;
      s.struck = false;
    }
    if (s.swing > 0 && s.swing < 0.55f && !s.struck) {
      s.struck = true;
      strike();
    }
  }
  // with the hammer in hand E is also held to take something down: it acts when the key is let go
  if (mine.hit['E']) eWaits = true;
  prompt.clear();
  const bool there = reachFor(false, prompt);
  if (eWaits && (s.hand != Sv::HAMMER || !mine.key['E'])) {
    eWaits = false;
    std::string w;
    if (there) reachFor(true, w);
  }
}

// ---- what is drawn of it: the things near you, nearest last does not matter, the card sorts by depth
void Game::stage(Globals& g) {
  Sv& s = *surv;

  struct Out {
    float at[3];
    uint32_t kind;
    float turn[4], size, seed, pose, glow;
  };

  static_assert(sizeof(Out) == 48);
  static constexpr uint32_t SLICES = 96;
  uint8_t* m = (uint8_t*)beach.GEAR[beach.vk->frame % vk::Context::FRAMES].map;
  uint32_t* head = (uint32_t*)m;
  float* lamp = (float*)(m + 16);
  static std::vector<Out> out;
  out.resize(Beach::THINGS);
  uint32_t n = 0, lamps = 0;
  const Vec3 e = g.cam;
  auto put_ = [&](Vec3 p, Quat q, int kind, float size, float seed, float pose = 0, float glow = 0) {
    if (n >= (uint32_t)Beach::THINGS - SLICES) return;
    Out& o = out[n++];
    o = { { p.x, p.y, p.z }, (uint32_t)kind, { q.x, q.y, q.z, q.w }, size, seed, pose, glow };
  };
  // The laser's cuts through the last thing put: two planes in one of the last places of the list, which are never drawn. How long
  // the thing's quaternion is says which place (gearwalk.glsl)
  uint32_t slices = 0;
  auto cutBy = [&](const Sv::Piece::Cut* c, int many) {
    if (!many || !n || slices >= SLICES) return;
    Out o{};
    memcpy(o.at, &c[0].n, 12);
    o.size = c[0].d;
    o.seed = c[0].side ? 1.f : 2.f;
    if (many > 1) {
      memcpy(o.turn, &c[1].n, 12);
      o.turn[3] = c[1].d;
      o.pose = c[1].side ? 1.f : 2.f;
    }
    o.glow = std::clamp(std::max(c[0].hot, many > 1 ? c[1].hot : 0.f) / 5, 0.f, 1.f);
    memcpy(m + 160 + sizeof(Out) * (Beach::THINGS - 1 - slices), &o, sizeof o);
    for (float& q : out[n - 1].turn) q *= 2.f + slices;
    slices++;
  };
  auto light = [&](Vec3 p, float w) {
    if (lamps >= 8) return;
    float* l = lamp + 4 * lamps++;
    l[0] = p.x;
    l[1] = p.y;
    l[2] = p.z;
    l[3] = w;
  };
  // the things in your hands first: gear.vert knows them by their number
  stageHands(g, put_, light);
  const uint32_t inHand = n;
  const Vec3 R = g.right, U = g.up, F = g.fwd;
  auto seen = [&](Vec3 p, float r) {  // is a ball in the picture?
    const Vec3 d = add(p, e, -1);
    const float z = dot3(d, F), x = std::fabs(dot3(d, R)), y = std::fabs(dot3(d, U));
    return z > -r && x < z / g.fx + 1.6f * r + 0.2f && y < z / g.fy + 1.6f * r + 0.2f;
  };
  const Quat still;
  for (const Sv::Shot& o : s.shots)
    if (o.cave == s.inCave && seen(o.p, 1)) {
      const Vec3 d = unit(o.v);
      const Vec3 a = std::fabs(d.y) < 0.9f ? Vec3{ 0, 1, 0 } : Vec3{ 1, 0, 0 }, x = unit(cross(d, a));
      put_(o.p, Quat::of(x, d, cross(x, d)), o.item == Sv::ARROW ? Sv::S_ARROW : Sv::S_SPEAR, 1, o.seed);
    }
  for (const Sv::Chip& o : s.chips)
    if (leng(add(o.p, e, -1)) < 9 && seen(o.p, 0.03f)) {
      const float a = 0.5f * o.turn, b = o.seed;
      put_(o.p, Quat{ std::sin(a) * std::cos(b), std::sin(a) * std::sin(b), 0, std::cos(a) }, Sv::S_CHIP, 1.3f, o.seed);
    }
  if (!s.inCave)
    for (const Sv::Wreck& o : s.wrecks)
      if (seen(o.p, o.h.x + 0.1f) && leng(add(o.p, e, -1)) < 60 + 80 * o.h.x) {
        const float gone_ = std::clamp((o.age - 400) / 20, 0.f, 1.f);  // at last it sinks into the ground
        put_(add(add(o.p, { 0, -0.4f * gone_, 0 }), o.q.turn(o.foot)), o.q, o.shape, o.size, o.seed);
        cutBy(o.cut, o.cuts);
      }
  for (const Sv::Lump& o : s.lumps)
    if (o.age < 600 && seen(o.p, 0.4f)) {
      const float a = o.turn / 2;
      put_(add(o.p, { 0, -0.1f * o.size, 0 }), Quat{ std::sin(a), 0, 0, std::cos(a) },
           o.item == Sv::FLINT || o.item == Sv::COPPER_ORE || o.item == Sv::IRON || o.item == Sv::COAL ? Sv::shapeOf(o.item)
                                                                                                       : Sv::S_ROCK,
           o.size, o.seed, o.item == Sv::CRYSTAL ? 4.f : 0.f, 0);
    }
  if (s.inCave)  // what the Hollow Survey left in there
    for (const cave::Prop& o : s.cave_.camp) {
      const cave::V c = s.cave_.corner;
      static constexpr int SHAPE[] = { Sv::S_DRUM, Sv::S_CRATE, Sv::S_PACK, Sv::S_RIFLE };
      const Vec3 p{ o.x + c.x, o.y + c.y - 0.03f, o.z + c.z };
      if (seen(p, 1)) put_(p, upright({ 0, 1, 0 }, { std::sin(o.turn), 0, std::cos(o.turn) }), SHAPE[o.what], 1, 11.f + o.what);
    }
  if (s.inCave)  // the crystals in their hollow, as long as the rock under them holds
    for (const cave::Cave::Shard& o : s.cave_.shards) {
      const cave::V c = s.cave_.corner;
      const Vec3 p{ o.at.x + c.x, o.at.y + c.y, o.at.z + c.z };
      if (s.cave_.at(o.at - o.n * 0.12f) <= 0 && seen(p, 1))
        put_(p, upright({ o.n.x, o.n.y, o.n.z }, std::fabs(o.n.z) < 0.9f ? Vec3{ 0, 0, 1 } : Vec3{ 1, 0, 0 }), Sv::S_ROCK, o.size,
             31.f + o.size * 7, 5.f);
    }
  if (!s.inCave) {
    for (const Sv::Bird& b : s.birds) {
      if (!seen(b.p, 0.6f) || leng(add(b.p, e, -1)) > 95) continue;
      const Vec3 ahead{ std::sin(b.yaw), std::clamp(b.does == Sv::Bird::FLIES ? b.v.y * 0.06f : 0.f, -0.5f, 0.5f),
                        std::cos(b.yaw) },
          side{ std::cos(b.yaw), 0, -std::sin(b.yaw) };
      const Vec3 up = add(add({}, { 0, 1, 0 }, std::cos(b.roll)), side, std::sin(b.roll));
      put_(b.p, upright(up, ahead), b.shape, 1, b.seed,
           b.does == Sv::Bird::SITS   ? -1.f
           : b.does == Sv::Bird::LIES ? 0.30f
                                      : b.beat);
    }
    for (const Sv::Fish& f : s.fish)
      if (seen(f.p, 0.4f))
        put_(f.p, upright(f.dead ? Vec3{ 1, 0.1f, 0 } : Vec3{ 0, 1, 0 }, { std::sin(f.yaw), 0, std::cos(f.yaw) }), f.shape, 1,
             f.seed, f.dead ? 0.f : 0.6f * std::sin(f.beat));
    if (s.cast) put_(s.bob, upright({ 0, 0, 1 }, { 0, 1, 0 }), Sv::S_FEATHER, 1.2f, 3);
    const std::vector<Shown> built = buildShown();
    for (const Shown& o : built)
      if (leng(add(o.p, e, -1)) < (planet::wild ? 160 : 320) && seen(add(o.p, { 0, 1, 0 }), 2.4f)) {
        const uint32_t was = n;
        put_(o.p, o.q, o.kind, o.size, o.seed, o.pose, o.glow);
        if (n > was) cutBy(o.cut, o.cuts);
      }
    // the nearest eight lights, whether their flame is in the picture or behind you
    struct Burns {
      Vec3 p;
      float much, far_;
    };

    std::vector<Burns> all;
    auto burns = [&](Vec3 p, float much, float till) {
      if (const float l = leng(add(p, e, -1)); l < till) all.push_back({ p, much, l });
    };
    for (const Shown& o : built) {
      if (o.glow <= 0) continue;
      const Vec3 z = o.q.turn({ 0, 0, 1 });
      if (const Lamp* l = lampOf(o.kind))
        burns(add(add(o.p, { 0, l->up, 0 }), z, l->ahead), l->much * (o.kind == Sv::B_GENERATOR ? std::max(0.f, o.glow) : 1.f), 40);
      if (o.kind == Sv::H_HEARTH) burns(add(add(o.p, { 0, 0.40f, 0 }), z, 0.48f), 1.9f * o.glow, 50);
    }
    for (const Sv::Fire& f : s.fires)
      if (f.left > 0) burns(add(localOf(f.n, f.y), { 0, 0.5f, 0 }), 1.6f, 60);
    std::sort(all.begin(), all.end(), [](const Burns& a, const Burns& b) { return a.far_ < b.far_; });
    for (const Burns& b : all) light(b.p, b.much);
    // small things only near you: farther off they are less than a dot
    for (const Near& o : near_) {
      static constexpr float TILL[] = { 170, 90, 90, 90, 130, 40, 30, 22, 0, 0, 0, 0 };
      const int k = o.f->shape;
      const float till = k <= Sv::S_STICK                         ? TILL[k]
                         : k == Sv::S_MOUTH                       ? 170.f
                         : k == Sv::S_FLINT || k == Sv::S_FEATHER ? 14.f
                         : k == Sv::S_ROCK                        ? 26 * o.f->size
                         : k == Sv::S_FERN                        ? 25.f
                                                                  : 34.f;
      if (o.far_ > till || !seen(add(o.p, { 0, 0.6f, 0 }), k == Sv::S_MOUTH                    ? 8.f
                                                           : k <= Sv::S_TENT || k == Sv::S_LOG ? 2.1f
                                                                                               : 1))
        continue;
      // no popping: at the edge it sinks into the ground
      const float in_ = std::clamp((till - o.far_) / (0.12f * till), 0.f, 1.f);
      put_(add(o.p, { 0, -0.5f * o.f->size * (1 - in_), 0 }), o.q, k, o.f->size, o.f->seed, k == Sv::S_MOUTH ? std::hypot(o.f->lean[0], o.f->lean[1]) : k == Sv::S_FIRE ? 1.f : 0.f);
    }
  }
  for (const Thing& o : forgeThings()) {
    if (leng(add(o.p, e, -1)) > 50 || !seen(o.p, 0.6f)) continue;
    if (o.kind) put_(o.p, o.q, o.kind, o.size, o.seed, o.pose, o.glow);
    else light(o.p, 1.5f * o.glow);
  }
  beastStage(put_);
  for (const Shown& o : gallery) put_(o.p, o.q, o.kind, 1, o.seed, o.pose, o.glow);
  // near ones first, so that the card need not walk through what they hide. What you hold stays in front
  std::sort(out.begin() + inHand, out.begin() + n, [&](const Out& a, const Out& b) {
    auto far_ = [&](const Out& o) {
      return (o.at[0] - e.x) * (o.at[0] - e.x) + (o.at[1] - e.y) * (o.at[1] - e.y) + (o.at[2] - e.z) * (o.at[2] - e.z);
    };
    return far_(a) < far_(b);
  });
  memcpy(m + 160, out.data(), n * sizeof(Out));
  head[0] = n;
  head[1] = lamps;
  head[2] = s.inCave;
  head[3] = inHand;
  float* c = lamp + 32;
  c[0] = s.inCave ? s.cave_.water : -1e9f;
  c[1] = std::clamp((sunUp(sunAngle) + 0.1f) * 3, 0.03f, 1.f);
  beach.roofed += ((beach.indoors ? 1.f : 0.f) - beach.roofed) * (1 - std::exp(-5 * g.brush[3]));
  c[2] = beach.roofed;
  c[3] = 0;
  beach.families = 0;
  for (uint32_t i = 0; i < n; i++) beach.families |= 1u << std::min(out[i].kind / 100, 4u);
  beach.things = n;
  beach.thingsHeld = inHand;
  beach.inCave = s.inCave;
}

// ---- on the screen

void Game::survivalWords(int w, int h) {
  Sv& s = *surv;
  if (toldFor > 0) {
    const float x = (w - ui.textW(told)) / 2.f, y = h * 0.16f;
    ui.chip(x - 10, y - 5, ui.textW(told) + 20.f, ui.lineH + 10.f, 0.75f * std::clamp(toldFor * 2, 0.f, 1.f));
    ui.text(x, y, told, 1, 1, 1, std::clamp(toldFor * 2, 0.f, 1.f));
  }
  if (s.dark > 0) ui.rect(0, 0, (float)w, (float)h, 0, 0, 0, std::min(1.f, 1.4f * s.dark));
  const bool showBreath = !s.creative && s.breath < 0.999f;
  const bool showStamina = !s.creative && s.stamina < 0.999f;
  const int extraRows = int(showBreath) + int(showStamina);
  const float bw = 150, x0 = 16, y0 = h - (74.f + 19.f * extraRows);

  ui.chip(x0 - 8, y0 - 9, bw + 82.f, 72.f + 19.f * extraRows, 0.5f);
  if (s.creative) {
    ui.text(x0, y0 - 2, "Creative mode", 1, 0.92f, 0.70f, 0.95f);
    ui.text(x0, y0 + 17, s.inCave ? "Everything is free" : fly ? "F: land" : "Space twice: fly", 0.86f, 0.88f, 0.86f, 0.9f);
  }
  // one line: its name and how much there is. It throbs when little is left
  float at = y0;
  const auto bar = [&](const char* name, float v, UI::Fill what, float low) {
    ui.text(x0 + 2, at - 2, name, 0.90f, 0.93f, 0.90f, 0.95f);
    ui.meter(x0 + 60, at + 3, bw, 8, v, what, v < low ? 0.65f + 0.35f * std::sin(7 * (float)s.lived) : 1);
    at += 19;
  };
  if (!s.creative) {
    bar("Health", s.health, UI::HEALTH, 0.2f);
    bar("Food", s.food, UI::FOOD, 0.2f);
    bar("Water", s.drink, UI::WATER, 0.2f);
  }
  if (showBreath) bar("Breath", s.breath, UI::BREATH, 0.25f);
  if (showStamina) bar("Stamina", s.stamina, UI::STAMINA, 0.2f);
  // what you own, by number
  float x = x0 + bw + 88, up = 0;
  int k = 0;
  for (int i = 0; i < Sv::ITEMS; i++) {
    if (!Sv::held(i) || !s.have[i]) continue;
    char t[60];
    if (s.have[i] > 1) snprintf(t, sizeof t, "%d  %s x%d", ++k, Sv::NAME[i], s.have[i]);
    else snprintf(t, sizeof t, "%d  %s", ++k, Sv::NAME[i]);
    const float l = ui.textW(t) + 16.f;
    if (x + l > w - 8) x = x0 + bw + 88, up += ui.lineH + 12;
    const float y = h - ui.lineH - 14.f - up;
    // what you hold stands out in sand
    const float g = ui.spring(0x4a4du + i * 8, s.hand == i ? 1.f : 0.f), lit = std::clamp(g, 0.f, 1.f);
    ui.chip(x, y, l, ui.lineH + 8.f, 0.45f);
    if (lit > 0.01f) ui.matter(x, y, l, ui.lineH + 8.f, UI::SAND, 0, lit, 9, 1.5f * g);
    ui.text(x + 8, y + 4, t, UI::mix({ 0.92f, 0.95f, 0.93f }, UI::INK, lit));
    x += l + 6;
  }
  if (const char* g = goalWords(); g && s.making < 0 && !s.inCave && !s.creative && !fly) {
    const std::string next = std::string("Next: ") + g;
    ui.chip(10, 10, ui.textW(next.c_str()) + 20.f, ui.lineH + 10.f, 0.35f);
    ui.text(20, 15, next.c_str(), 0.86f, 0.88f, 0.86f, 0.85f);
  }
  const char* help = s.hand == Sv::BOW        ? "Hold LMB to draw"
                     : s.hand == Sv::CROSSBOW ? "Hold LMB to span, let go to shoot"
                     : s.hand == Sv::SPEAR || s.hand == Sv::IRON_SPEAR ? "LMB thrust   RMB throw"
                     : s.hand == Sv::ROD   ? s.bites  ? "It bites!  LMB"
                                             : s.cast ? "Wait for the float to dip"
                                                      : "LMB cast"
                     : s.hand == Sv::LIGHTER ? "It lights the way. Never wears out"
                      : !k                  ? "Tab: make things.  B: build.  Look for flint, sticks and fibre (ferns, reeds).  E picks up"
                                           : "";
  std::string line = !prompt.empty() ? prompt : help;
  if (prompt.empty() && inDeepWater())
    line = "Space  swim up     Ctrl  dive     Shift  sprint     WASD  stroke";
  if (s.hand == Sv::BOW || s.hand == Sv::CROSSBOW) line += "   " + std::to_string(s.have[Sv::ARROW]) + " arrows";
  if (s.making >= 0) {
    const Sv::Recipe& r = Sv::BOOK[s.making];
    line = std::string(r.carved ? "Carving: " : "Making: ") + Sv::nameOf(r.makes);
    if (r.carved) line = std::string("Hold LMB to carve: ") + Sv::nameOf(r.makes) + "   RMB stop";
    const float l = 220, cx = (w - l) / 2, cy = h * 0.885f;
    ui.meter(cx, cy, l, 8, s.makeT / (r.carved ? Sv::STROKES * Sv::STROKE : r.seconds), UI::GOLD);
  }
  if (roastFor > 0) line = "Roasting...";
  curioHud(w, h);
  buildHud(w, h);
  if (s.building >= 0) line.clear();
  if (!line.empty()) {
    const float l = (float)ui.textW(line.c_str()), px = (w - l) / 2, py = h * (s.making >= 0 ? 0.90f : 0.74f);
    ui.chip(px - 10, py - 5, l + 20, ui.lineH + 10.f, 0.55f);
    ui.text(px, py, line.c_str(), 1, 1, 1);
  }
}
