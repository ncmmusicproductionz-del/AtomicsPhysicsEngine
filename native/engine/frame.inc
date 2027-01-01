// One frame: the numbers for the card, the sums, the picture and the sound. Part of struct Game (game.h).

// The shader pack that is chosen, from its file to its first picture. It is made ready beside the game, which goes on looking as
// it does until then; and wherever a pack knows nothing of the place (a cave, under water, high above the planet), it looks so too
void Game::packPart(Globals& g) {
#ifndef _WIN32
  (void)g;
  beach.packed = false;
  return;
#else
  auto& want = shaderpack::choice;
  static int turn = 0;
  static std::vector<std::unique_ptr<pack::Running>> old;
  if (testing && want.folder.empty())
    if (const wchar_t* f = _wgetenv(L"ATOMICS_PACK")) {
      const std::filesystem::path p = f;
      want.folder = p.parent_path();
      want.name = want.utf8(p.filename());
      if (const char* q = getenv("ATOMICS_PACK_PROFILE")) want.profile = q;
      want.turn++;
    }
  if (want.turn != turn) {
    turn = want.turn;
    if (beach.pack) old.push_back(std::move(beach.pack));
    if (!want.name.empty() && realVulkan()) {
      beach.pack = std::make_unique<pack::Running>(ctx, want.path(), want.profile);
      beach.makePackPipelines(ctx);
      want.news = "It is being made ready.";
    }
  }
  // one that is still being made cannot be broken off
  std::erase_if(old, [](auto& p) { return p->state != 0; });
  beach.packed = false;
  pack::Running* p = beach.pack.get();
  while (testing && p && (p->state == 0 || (p->state == 1 && !beach.packBuilder->finished()))) platform::sleepMilliseconds(20);
  if (p) beach.packBuilder->take();
  if (!p || p->state == 0) return;
  if (p->state == 2) {
    if (want.news != p->why) {
      want.news = p->why;
      if (testing) printf("PACK: %s\n", p->why.c_str());
      static std::string said;
      said = ("The shader pack does not work: " + p->why).substr(0, 180);
      tell(said.c_str(), 14);
    }
    return;
  }
  if (want.profiles.empty()) want.profiles = p->pack.profiles;
  if (!beach.packBuilder->finished()) return;
  want.news = "It lights the land, the sky and the water.";
  const planet::D3 n = under();
  const double up = eye.y + W.datum;
  const bool wet = beach.live() && !planet::columnWorld() && beach.liveFrames > 4 && eye.y < beach.stateAt(1)[1];
  const sandbox::PlanetaryInterior& interior = sandbox::PlanetaryInterior::cached(planet::body, planet::R, sandbox::InteriorMode::Physical);
  const sandbox::D3 interiorHere{ n.x, n.y, n.z };
  const double interiorTempK = interior.sampleInterior(interiorHere, 0.0).temperatureK;
  beach.packAt.height = up;
  beach.packAt.cold = planet::body == 2 || (planet::body == 0 && (planet::clime(n).cold > 0.5 || interiorTempK < 273.15));
  beach.packed = !wet && !inSpace && !dive.on && !(surv && surv->inCave) &&
                  (planet::body == 0 || planet::body == 2 || planet::body == 3) && up < 3000;
  if (!beach.packed) return;
  // what it does itself, or does not know: our mirrors, contact shade, rays, mist and clouds
  g.opt[1][2] = g.opt[2][0] = g.opt[2][2] = g.opt[3][0] = g.opt[9][0] = 0;
#endif
}

void Game::picturePart(Globals& g, double dt) {
  const double gpu = ctx.gpuMs();
  packPart(g);
  const bool nv = set_[Settings::UPSCALER] > 2.5f && !beach.packed, had = ctx.useDlss;
  // its pictures are made for one size
  if (beach.packed) ctx.choose(std::min(1.f, set_[Settings::SCALE]));
  else if (planet::wild && !cine) {
    wildPicture.most = Settings::soft ? std::min(set_[Settings::SCALE], 0.77f) : std::min(1.f, set_[Settings::SCALE]);
    wildPicture.least = std::min(0.55f, wildPicture.most);
    wildPicture.target = std::max(66.f, std::min(picture.target, 90.f));
    static const bool still = testing && !wcsstr(platform::commandLineC(), L" auto");  // measurements want the same number of pixels
    ctx.choose(still ? wildPicture.most : wildPicture.size(dt, gpu), nv, true);
  } else if (!cine && !testing && set_.on(Settings::AUTOPICK) && !scan.on && scan.level == 0) {
    // a card that is too weak even for the lowest level: fewer pixels, until it keeps up
    static Picture weak;
    weak.mode = 0;
    weak.most = set_[Settings::SCALE];
    weak.least = 0.25f;
    weak.target = 62;
    ctx.choose(weak.size(dt, gpu), nv, true);
  } else ctx.choose(cine ? 1.f : picture.size(dt, gpu), nv, picture.mode == 0);
  if (ctx.useDlss != had) hadFrame = false;
  ctx.frameMs = float(dt * 1000);
  const float lw = (float)ctx.low.width, lh = (float)ctx.low.height, W = (float)ctx.size.width, H = (float)ctx.size.height;
  auto halton = [](int i, int b) {
    float f = 1, r = 0;
    while (i > 0) {
      f /= b;
      r += f * (i % b);
      i /= b;
    }
    return r;
  };
  shiftNo++;
  const int n = 1 + shiftNo % (ctx.useDlss && ctx.scale < 0.45f ? 80 : 32);
  g.jit[0] = halton(n, 2) - 0.5f;
  g.jit[1] = halton(n, 3) - 0.5f;
  g.jit[2] = 0.8f * lw / W / set_[Settings::GROUND];
  g.jit[3] = float(shiftNo % 64);
  if (beach.packed && g.opt[3][3] < 1) g.opt[3][3] = 1;
  if ((set_[Settings::UPSCALER] > 0.5f || beach.packed) && !nv) g.jit[0] = g.jit[1] = g.jit[3] = 0;
  g.res[0] = lw;
  g.res[1] = lh;
  g.res[2] = W;
  g.res[3] = H;
  g.res2[0] = picture.sharpen * (0.10f + 0.10f * (1 - lw / W));
  g.res2[1] = nv && ctx.useDlss ? 0.f : 1.f;
  const Vec3 d{ lastCam[3].x - eye.x, lastCam[3].y - eye.y, lastCam[3].z - eye.z };
  const bool same = hadFrame && !ctx.histNew &&
                    std::fabs(d.x) + std::fabs(d.y) + std::fabs(d.z) < 3 + 0.3f * float(std::fabs(eye.y));
  float* to_[4] = { g.wasR, g.wasU, g.wasF, g.wasP };
  const Vec3 v[4] = { lastCam[0], lastCam[1], lastCam[2], d };
  bool true_ = false;
  {
    // higher up the flat chart is no good for this: take the last camera from its place in space
    const Frame3 q = frame3();
    const planet::D3 p = standAt(), n = under();
    if (!beach.live() && hadWorld && hadFrame && !ctx.histNew) {
      planet::D3 cx, cz;
      this->W.chart.axes(n, cx, cz);
      const planet::D3 m[4] = { wasTo.R, wasTo.U, wasTo.F, wasAt - p };
      for (int i = 0; i < 4; i++) {
        to_[i][0] = (float)planet::dot(m[i], cx);
        to_[i][1] = (float)planet::dot(m[i], n);
        to_[i][2] = (float)planet::dot(m[i], cz);
      }
      g.wasP[3] = 1;
      true_ = true;
    }
    wasTo = q;
    wasAt = p;
    hadWorld = true;
  }
  if (!true_)
    for (int i = 0; i < 4; i++) {
      to_[i][0] = v[i].x;
      to_[i][1] = v[i].y;
      to_[i][2] = v[i].z;
    }
  if (!true_) g.wasP[3] = same ? 1.f : 0.f;
  lastCam[0] = g.right;
  lastCam[1] = g.up;
  lastCam[2] = g.fwd;
  lastCam[3] = eye;
  hadFrame = true;
}

Vec3 Game::planetSun(Vec3 s) const {
  const planet::D3 w = home[0] * s.x + home[1] * s.y + home[2] * s.z, n = under();
  planet::D3 cx, cz;
  W.chart.axes(n, cx, cz);
  return { (float)planet::dot(w, cx), (float)planet::dot(w, n), (float)planet::dot(w, cz) };
}

// hand the GPU's sums to the synthesiser
void Game::hear() {
  const float *a = beach.stateAt(3), *e = beach.stateAt(4), *h = beach.stateAt(5);
  const float on = loud();
  auto lev = [&](float v, float k) { return on * (1 - std::exp(-v * k)); };
  sound.crashL = lev(a[0], 0.10f);
  sound.crashR = lev(a[1], 0.10f);
  sound.fizzL = lev(a[2], 0.05f);
  sound.fizzR = lev(a[3], 0.05f);
  sound.hissL = lev(e[0], 0.07f);
  sound.hissR = lev(e[1], 0.07f);
  const bool moon = planet::body;
  sound.under = inSpace ? 0.9f : moon && !planet::columnWorld() ? 0.75f : eye.y < beach.stateAt(1)[1] ? 1.f : 0.f;
  {
    const float w = windy() * (planet::columnWorld() ? float(1 - planet::step(1500, 4000, eye.y + W.datum)) : high(3000, 14000));
    sound.wind = on * std::min(1.f, std::pow(std::max(0.f, w - 2) / 17, 1.2f));
    sound.rain = on * (sky.rain * high(1200, 1700));
  }
  if (--listenIn < 0) {
    listenIn = 20;
    listen();
  }
  if (surv && surv->inCave) {  // no wind, no birds: only what you do, and it rings
    sound.crashL = sound.crashR = sound.fizzL = sound.fizzR = sound.hissL = sound.hissR = 0;
    sound.wind = sound.rain = sound.under = 0;
    sound.place.life = sound.place.leaves = 0;
    sound.place.echo = 0.9f;
    listenIn = 0;
  }
  sound.dig = on * (tool[0] > 0 ? 0.5f : 0.f);
  // a level that jumps up is a new hit
  const float ev[3] = { e[2], e[3], h[0] };
  std::atomic<float>* to[3] = { &sound.rock, &sound.thud, &sound.splash };
  for (int i = 0; i < 3; i++) {
    if (ev[i] > seen[i] + 0.02f) *to[i] = on * std::min(1.f, ev[i]);
    seen[i] = std::max(ev[i], seen[i] * 0.85f);
  }
}

// what the foot comes down on
int Game::footing() {
  using S = synth::Steps;
  const float* f = beach.stateAt(13);
  if (planet::columnWorld()) {
    const int m = planet::Column::of(under()).land().mat;
    if (planet::body == 2) return m == planet::block::M_SNOW ? S::SNOW : m == planet::block::M_GREYROCK ? S::ROCK : S::ICE;
    return m == planet::block::M_ASH ? S::GRAVEL : S::ROCK;
  }
  if (planet::isSolid(planet::body)) return planet::hasAir(planet::body) ? S::SAND : S::ROCK;
  if (planet::body) return S::SAND;
  const planet::D3 n = under();
  const bool ice = std::fabs(beach.stateAt(1)[0] + W.datum - planet::ICE) < 0.004;
  if (planet::clime(n).cold > 0.5) return ice ? S::ICE : S::SNOW;
  if (!beach.live()) return S::EARTH;
  if (f[3] > 0.5f) return S::ROCK;
  const int m = (int)f[2];
  const float dirt = (m & 15) / 15.f, stone = (m >> 4 & 15) / 15.f, moss = (m >> 8 & 15) / 15.f;
  if (stone > 0.5f) return S::GRAVEL;
  if (dirt + moss < 0.5f) return S::SAND;
  return beach.stateAt(1)[0] + W.datum > 3 ? S::GRASS : S::EARTH;
}

// the place you hear: its trees, climate and hour
void Game::listen() {
  auto& p = sound.place;
  const float up = high(60, 260), on = mute || planet::body || inSpace ? 0.f : set_[Settings::VOLUME] * up;
  const planet::D3 n = under();
  const planet::Clime c = planet::clime(n);
  float much = 0, side = 0, grove = 0;
  const Vec3 r = right();
  const auto& wood = W.wood;
  for (size_t i = 0; i < std::min<size_t>(wood.order.size(), 520); i++) {  // the nearest squares: they are sorted by distance
    const auto& t = wood.t[(wood.at[1] + wood.order[i].first & wood.SIDE - 1) +
                           wood.SIDE * (wood.at[2] + wood.order[i].second & wood.SIDE - 1)];
    if (t.kind < 24 || t.kind >= 36) continue;
    const planet::D3 d = t.n - n;
    const double q = planet::dot(d, d) * planet::R * planet::R;
    if (q > 60 * 60) continue;
    double x, z;
    W.chart.at(t.n, x, z);
    const float dx = float(x) - eye.x, dz = float(z) - eye.z, w = t.size / (1 + float(q) / 150);
    much += w;
    grove += t.size;
    side += w * (dx * r.x + dz * r.z) / std::sqrt(float(q) + 4);
  }
  p.trees = 1 - std::exp(-much * 0.45f);
  p.treesPan = std::clamp(0.5f + 0.4f * side / (much + 0.3f), 0.f, 1.f);
  p.jungle = (float)c.jungle;
  p.blossom = (float)c.blossom;
  p.desert = (float)c.desert;
  p.cold = (float)c.cold;
  p.day = std::clamp((planetSun(sunHomeFor(sunAngle, yearAngle())).y + 0.06f) / 0.16f, 0.f, 1.f);
  const double y = eye.y + W.datum;
  p.shore = c.cold > 0.5 ? 0.f : float(1 - planet::step(4, 16, y));
  p.echo = planet::body ? 0.f : 0.16f + 0.5f * (1 - std::exp(-grove * 0.03f)) + 0.35f * (float)planet::step(60, 400, y);
  p.life = 0.8f * on;
  p.leaves = on * p.trees * std::clamp((windy() - 0.5f) / 9, 0.06f, 1.f);
}

void Game::frame(double dt) {
  {
    const float want = cine || planet::wild ? 1.f
                       : picture.mode == Picture::N
                           ? std::min(set_[Settings::SCALE],
                                      std::min(3830.f / std::max(1u, ctx.size.width), 2170.f / std::max(1u, ctx.size.height)))
                           : 1.f,
                big = want > 1.001f ? want : 1.f;
    if (std::fabs(big - ctx.big) > 0.004f && !ui.mDown) {
      ctx.big = big;
      ctx.resized = true;
    }
    const bool sync = !testing && set_.on(Settings::VSYNC);
    if (sync != ctx.vsync) {
      ctx.vsync = sync;
      ctx.resized = true;
    }
  }
  // serial: one queue, when each pass is timed on its own
  ctx.serial = beach.profile || (beach.old & 32);
  VkCommandBuffer c = ctx.begin();
  if (!c) {
    platform::sleepMilliseconds(5);
    return;
  }
  if (reset) {
    beach.forget(beach.pg.win, nullptr);
    beach.toolsNew = !plays();
    reset = false;
    beach.fresh = true;
    bigWave = -100;
    slot = 97;
    load = 0;
    clickHold = morphPickup = editorBlob = blobDrag = blobRotate = keepOrb = strand = false;
    blobShape = 0.f;
    jobs.clear();
  }
  {
    float* o = (float*)beach.UIV[ctx.frame % vk::Context::FRAMES].map;
    beach.uiN = (uint32_t)std::min<size_t>(ui.verts.size() / 8, beach.UIMAX);
    for (uint32_t i = 0; i < beach.uiN; i++) {
      const float* v = &ui.verts[i * 8];
      o[0] = v[0] / ui.screenW * 2 - 1;
      o[1] = v[1] / ui.screenH * 2 - 1;
      memcpy(o + 2, v + 2, 24);
      o += 8;
    }
  }
  if (cine) beach.uiN = 0;  // a film without writing on it
  updateClock(dt);
  planetFrame();
  const Vec3 outside = eye;
  if (surv && surv->inCave) eye = surv->caveEye;  // the place outside waits meanwhile
  // a blast shakes you
  const float yaw0 = yaw, pitch0 = pitch;
  if (jolt > 0.002f) {
    const float t = (float)(filmClock >= 0 ? filmClock : now());
    yaw += 0.016f * jolt * (std::sin(61 * t) + 0.6f * std::sin(97 * t + 1));
    pitch += 0.020f * jolt * (std::sin(73 * t + 2) + 0.6f * std::sin(113 * t));
  }
  Globals g{};
  g.cam = eye;
  g.time = (float)beach.simTime;
  Vec3 d = fwd();
  g.fwd = d;
  g.right = right();
  g.up = { g.right.y * d.z - g.right.z * d.y, g.right.z * d.x - g.right.x * d.z, g.right.x * d.y - g.right.y * d.x };
  const float aspect = (float)ctx.size.width / ctx.size.height, tanV = tan_();
  g.fy = 1 / tanV;
  g.fx = g.fy / aspect;
  // the fan of the mesh covers the directions on screen; looking steeply down or up it goes all the way round
  float half = 0;
  for (int i = 0; i < 4; i++) {
    const float x = (i & 1 ? 1 : -1) / g.fx, y = (i & 2 ? 1 : -1) / g.fy, ex = d.x + g.right.x * x + g.up.x * y,
                ez = d.z + g.right.z * x + g.up.z * y, along = ex * std::sin(yaw) + ez * std::cos(yaw),
                side = ez * std::sin(yaw) - ex * std::cos(yaw);
    half = std::max(half, along <= 0.05f ? 3.1416f : std::atan2(std::fabs(side), along));
  }
  if (std::fabs(roll) > 0.3f) half = 3.1416f;
  g.azMid = yaw;
  g.azHalf = half > 1.5f ? 3.14159265f : std::min(3.14159265f, half + 0.05f);
  const planet::D3 sunW = sunVector();
  g.sun = planetSun(sunHomeFor(sunAngle, yearAngle()));
  g.day[0] = g.sun.x;
  g.day[1] = g.sun.y;
  g.day[2] = g.sun.z;
  {
    // once the sun is well down it gives the light
    const planet::D3 o = other(), n = under(), w = planet::unit(o);
    planet::D3 cx, cz;
    W.chart.axes(n, cx, cz);
    const Vec3 m{ (float)planet::dot(w, cx), (float)planet::dot(w, n), (float)planet::dot(w, cz) };
    g.moon[0] = m.x;
    g.moon[1] = m.y;
    g.moon[2] = m.z;
    g.moon[3] = float(planet::RB[planet::partner()] / std::sqrt(planet::dot(o, o)));
    {
      using sandbox::ephemeris::Vec3;
      const planet::D3 moonM = middle(1), moonUnit = planet::unit(moonM);
      const Vec3 m{ moonM.x, moonM.y, moonM.z }, mu{ moonUnit.x, moonUnit.y, moonUnit.z },
          s{ sunW.x, sunW.y, sunW.z };
      const auto phase = sandbox::ephemeris::moonPhase(s, mu);
      const auto lunar = sandbox::ephemeris::lunarShadow(m, s, planet::RB[0], planet::RB[1],
                                                         sandbox::ephemeris::kSunRadiusM, sandbox::ephemeris::kSunDistanceM);
      sandbox::ephemeris::SolarEclipse solar;
      if (planet::body == 0) {
        const planet::D3 eyeM = standAt();
        solar = sandbox::ephemeris::solarEclipse({ eyeM.x, eyeM.y, eyeM.z }, m, s, planet::RB[1],
                                                  sandbox::ephemeris::kSunRadiusM, sandbox::ephemeris::kSunDistanceM);
      }
      g.moonState[0][0] = float(lunar.umbraCoverage);
      g.moonState[0][1] = float(lunar.penumbraCoverage);
      g.moonState[0][2] = float(std::min(lunar.hOverUmbra, 2.0));
      g.moonState[0][3] = float(std::min(lunar.umbraOverMoon, 8.0));
      g.moonState[1][0] = float(solar.totalFactor);
      g.moonState[1][1] = float(solar.annularFactor);
      g.moonState[1][2] = float(solar.coverage);
      g.moonState[1][3] = float(solar.moonAngularRadiusRad > 1e-9 ? solar.angularSeparationRad / solar.moonAngularRadiusRad : 9.0);
      g.moonState[2][0] = float(phase.cosPhase);
      g.moonState[2][1] = float(phase.illuminatedFraction);
      g.moonState[2][2] = float(phase.planetSunlitFromMoon);
      g.moonState[2][3] = float(lunar.umbraRadiusM / std::max(planet::RB[0], 1.0));
    }
    beach.pg.blockOn[1] = planet::body == 2 ? 1 : 2;
    beach.pg.blockOn[2] = planet::body == 3 ? 1 : 3;
    for (int i = 0; i < 2; i++) {
      const planet::D3 v = wayTo(beach.pg.blockOn[1 + i]);
      const double l = std::sqrt(planet::dot(v, v));
      float* p = beach.pg.worlds[i];
      if (!planet::has(beach.pg.blockOn[1 + i])) {
        std::fill_n(p, 4, 0.f);
        continue;
      }
      p[0] = float(planet::dot(v, cx) / l);
      p[1] = float(planet::dot(v, n) / l);
      p[2] = float(planet::dot(v, cz) / l);
      p[3] = float(planet::RB[beach.pg.blockOn[1 + i]] / l);
    }
    if (g.sun.y < -0.10f && m.y > 0.04f) {
      g.day[3] = std::clamp((-0.10f - g.sun.y) / 0.10f, 0.f, 1.f) * std::clamp((m.y - 0.04f) / 0.12f, 0.f, 1.f);
      g.sun = m;
    }
  }
  g.brush[0] = tool[0];
  g.brush[1] = brush;
  g.brush[2] = 0.55f;
  g.brush[3] = (float)std::min(dt, 0.05);
  if (shovel && tool[0] > 0) {
    g.brush[1] = BITE;
    g.brush[2] = DEEP * dig;
    g.brush[3] = 1;
  }
  if (shovel) memcpy(g.paint, loadMat, 12);
  else if (stuff == 5) g.paint[1] = 2;  // lava is gravel that glows (isLavaPaint in common.glsl)
  else if (stuff) g.paint[stuff - 1] = 1;
  powerNumbers(g, (float)std::min(dt, 0.05) * timeRate());
  g.grab[0] = 120.f + clump;
  g.grab[1] = std::clamp(0.18f * brush / 0.35f, 0.075f, 0.34f);
  g.grab[2] = 0.70f * g.grab[1];
  g.grab[3] = tip * tip * (3 - 2 * tip);
  float side = leftFoot ? 0.11f : -0.11f;
  g.foot[0] = eye.x - g.right.x * side;
  g.foot[1] = eye.z - g.right.z * side;
  g.foot[2] = yaw;
  g.foot[3] = stamp ? 1.f : 0.f;
  stamp = false;
  for (int i = 0; i < 4; i++) {
    g.spawn[i] = spawn[i];
    g.spawnV[i] = spawnV[i];
  }
  g.ctl[0] = grab;
  g.ctl[1] = (float)slot;
  g.ctl[2] = fly || testing ? 0.f : 1.f;
  g.ctl[3] = editing ? 1.f : 0.f;
  sandboxFrame(g, dt);
  if (aim[0] == 0 && aim[1] == 0 && aim[2] == 0) {
    aim[0] = d.x;
    aim[1] = d.y;
    aim[2] = d.z;
  }
  for (int i = 0; i < 3; i++) g.aim[i] = aim[i];
  g.tool[0] = shovel ? 1.f : 0.f;
  g.tool[1] = std::max(0.f, load - poured);
  g.tool[2] = loadWet;
  for (int i = 0; i < 4; i++) {
    g.pour[i] = pour[i];
    g.pourV[i] = pourV[i];
    g.holdP[i] = holdP[i];
    g.holdQ[i] = holdQ[i];
  }
  g.aim[3] = (morphPickup || editorBlob) ? 2.f + blobShape : 0.f;
  g.holdP[3] = editorBlob ? (blobDrag ? 2.f : 1.f) : 0.f;
  if (strand && !editorBlob) {
    auto world = [&](Vec3 v) {
      return Vec3{ g.right.x * v.x + g.up.x * v.y + g.fwd.x * v.z, g.right.y * v.x + g.up.y * v.y + g.fwd.y * v.z,
                   g.right.z * v.x + g.up.z * v.y + g.fwd.z * v.z };
    };
    const Vec3 C = add(eye, world(add(endA, endB)), 0.5f), hf = world(add(endB, endA, -1));
    g.aim[3] = 0;
    g.holdP[0] = C.x;
    g.holdP[1] = C.y;
    g.holdP[2] = C.z;
    g.holdP[3] = 3;
    g.holdQ[0] = 0.5f * hf.x;
    g.holdQ[1] = 0.5f * hf.y;
    g.holdQ[2] = 0.5f * hf.z;
    g.holdQ[3] = 0;
  }
  g.tool[3] = traceMode;
  if (grab == 14) {
    g.holdQ[0] = blobRoll;
    g.holdQ[1] = blobPitch;
  }
  pour[3] = 0;
  spawn[3] = grab = 0;
  hear();
  // under trees the eye opens wider, and closes again in the open or looking up at the sky
  float shade = 0;
  if (planet::body == 0) {
    const planet::D3 n = under();
    const double y = planet::height(n, true), up = eye.y + W.datum - y;
    if (up < 12)
      shade = float(std::min(1.0, planet::Wood::density(n, y) / 0.24) * planet::step(12, 5, up)) *
              (1 - 0.8f * std::clamp(d.y, 0.f, 1.f));
  }
  eyeWide += (shade - eyeWide) * float(1 - std::exp(-std::min(dt, 0.1) / 0.8));
  const float light = exposure * (1 + 0.45f * eyeWide);
  g.sea[0] = waves;
  g.sea[1] = bigWave;
  g.sea[2] = soak ? 1.f : 0.f;
  g.sea[3] = walls ? -light : light;
  options(g);
  // Real Solar System: keep the camera in double heliocentric coordinates, subtract it from every body, then cast
  // the small chart-relative vector to float for the sky and its planet billboards.
  {
    using sandbox::solar::Vec3d;
    sandbox::solar::SolarSystem sys;
    sys.setPlanetScale(solarPlanetScale);
    const double t = beach.simTime;
    const planet::D3 n = under();
    planet::D3 cx, cz;
    W.chart.axes(n, cx, cz);
    sandbox::solar::Body home = sandbox::solar::Body::Earth;
    switch (planet::body) {
      case 1: home = sandbox::solar::Body::Moon; break;
      case planet::MERCURY: home = sandbox::solar::Body::Mercury; break;
      case planet::VENUS: home = sandbox::solar::Body::Venus; break;
      case planet::MARS: home = sandbox::solar::Body::Mars; break;
      case planet::PLUTO: home = sandbox::solar::Body::Pluto; break;
      case planet::CERES: home = sandbox::solar::Body::Ceres; break;
      case planet::ERIS: home = sandbox::solar::Body::Eris; break;
      case planet::HAUMEA: home = sandbox::solar::Body::Haumea; break;
      case planet::MAKEMAKE: home = sandbox::solar::Body::Makemake; break;
      default: break;
    }
    const sandbox::solar::BodyState hs = sys.state(home, t);
    const Vec3d up{ n.x, n.y, n.z }, right{ cx.x, cx.y, cx.z }, fwd{ cz.x, cz.y, cz.z };
    const Vec3d local = up * (planet::R + double(eye.y + W.datum)) + right * double(eye.x) + fwd * double(eye.z);
    const Vec3d cam = hs.heliocentricM + local;
    const double arr[3] = { cam.x, cam.y, cam.z };
    beach.setSolar(arr, cx, n, cz, t);
  }
  picturePart(g, dt);
  diveNumbers(g);
  beach.things = 0;
  beach.inCave = false;
  if (surv && !planet::body && !bubble && eye.y + W.datum < 1500) stage(g);
  yaw = yaw0;
  pitch = pitch0;
  beach.record(c, g, dive.on ? 0 : dt * timeRate());
  eye = outside;
  // begun before the driver was done with the long shaders
  if (const bool early = !beach.builder->finished(); early != saidEarly) {
    saidEarly = early;
    if (early) tell("The graphics driver is still working on the fine details. They appear as they get ready.", 12);
    else tell("All details are ready.");
  }
  vk::Buffer s;
  if (!shot.empty()) s = ctx.buffer((VkDeviceSize)ctx.size.width * ctx.size.height * 4, false);
  auto sz = ctx.size;
  ctx.end(c, film ? film : shot.empty() ? nullptr : &s);
  if (!shot.empty()) {
    vkDeviceWaitIdle(ctx.dev);
    writePng(shot, (uint8_t*)s.map, sz.width, sz.height);
    ctx.destroy(s);
    shot.clear();
  }
}
