// Every power with the real controls, water from the brush, rocks cut and broken, the sandbox in space and on the moon, and the
// moon blown up. Included by beachmap.cpp.
std::string testPowers(void (*pump)(), const wchar_t* only) {
  while (only && *only == L' ') only++;  // a space after the name is not a part to run
  std::string log;
  char b[400];
  Game& G = *game;
  using P = Game::Power;
  G.hint = -1;
  auto run = [&](int n) {
    for (int i = 0; i < n; i++) {
      pump();
      G.control(1 / 60.f);
      G.frame(1 / 60.0);
    }
  };
  auto say = [&](const char* what, bool good) {
    snprintf(b, sizeof b, "%-64s %s\n", what, good ? "ok" : "FAILED");
    log += b;
  };
  auto pic = [&](const std::wstring& n) {
    G.shot = docs + L"\\powers_" + n + L".png";
    run(1);
  };
  auto want = [&](const wchar_t* w) { return !only || !*only || wcsstr(only, w); };
  auto speed = [&](const char* what) {
    vkDeviceWaitIdle(ctx.dev);
    const double a = now();
    run(120);
    vkDeviceWaitIdle(ctx.dev);
    const double ms = (now() - a) * 1000 / 120;
    snprintf(b, sizeof b, "  %-34s %6.2f ms, %4.0f fps\n", what, ms, 1000 / ms);
    log += b;
  };
  auto use = [&](int p, int frames = 1) {
    G.power = p;
    G.using_ = false;
    in.key['Y'] = true;
    run(frames);
    in.key['Y'] = false;
  };
  auto count = [&](int type) {
    int n = 0;
    for (int i = 0; i < 224; i++) n += (int)G.beach.stateAt(32 + i)[3] == type;
    return n;
  };
  const planet::D3 start = G.home[1], sea = G.home[0], side = planet::cross(start, sea);
  auto off = [&](planet::D3 n, double ahead, double r) {
    const planet::D3 f = planet::unit(sea - n * planet::dot(sea, n)), q = planet::cross(f, n);
    return planet::unit(n + f * (ahead / planet::R) + q * (r / planet::R));
  };
  set_.v[Settings::WEATHER] = 1;
  auto stand = [&](double ahead, double r, planet::D3 look, float pitch) {
    G.placeOn(off(start, ahead, r), look, 1.7);
    G.pitch = pitch;
    run(160);
  };
  auto ground = [&](Vec3 p) {
    const auto S = ctx.read(G.beach.S[G.beach.s]);
    const int x = (int)std::floor(p.x / 0.05f), z = (int)std::floor(p.z / 0.05f);
    const int N = G.beach.N;
    return S[size_t(((z % N) + N) % N * N + ((x % N) + N) % N) * 4];
  };
  auto water = [&] {
    const auto U = ctx.read(G.beach.U[G.beach.u]);
    double w = 0;
    for (size_t i = 0; i < U.size(); i += 4) w += U[i];
    return w * 0.0025;
  };
  auto aimAt = [&](Vec3 p) { G.lookAt(G.eye, p); };
  auto lookTo = [&](planet::D3 o) {
    planet::D3 cx, cz;
    G.W.chart.axes(G.under(), cx, cz);
    const planet::D3 u = planet::unit(o);
    G.yaw = (float)std::atan2(planet::dot(u, cx), planet::dot(u, cz));
    G.pitch = (float)std::asin(std::clamp(planet::dot(u, G.under()), -1.0, 1.0));
  };
  if (want(L"cut")) {
    stand(-6, 0, sea * -1.0, -0.45f);
    speed("nothing going on");
    in.hit['5'] = true;
    run(1);
    say("5 takes water", G.stuff == 4);
    const double w0 = water();
    G.brush = 0.6f;
    in.right = true;
    run(90);
    pic(L"a1_pouring");
    in.right = false;
    const double w1 = water();
    run(40);
    pic(L"a2_puddle");
    snprintf(b, sizeof b, "  %.2f cubic metres poured\n", w1 - w0);
    log += b;
    say("RMB pours water", w1 - w0 > 0.05);
    G.brush = 0.35f;
    in.hit[VK_NUMPAD1] = true;
    run(1);
    say("numpad 1 takes sand", G.stuff == 0);
    // a name on the sand with the laser, and on a rock with laser and chisel
    stand(-6, 12, sea * -1.0, -0.5f);
    const float y0 = G.yaw, p0 = G.pitch;
    auto write = [&](int key, float size) {
      // ATOM, one stroke after another
      const float L[][5] = { { 0, 0, 0.35f, 1, 1 },     { 0.35f, 1, 0.7f, 0, 0 },     { 0.15f, 0.4f, 0.55f, 0.4f, 1 },
                             { 0.85f, 1, 1.45f, 1, 1 }, { 1.15f, 1, 1.15f, 0, 1 },    { 1.65f, 0, 1.65f, 1, 1 },
                             { 1.65f, 1, 2.2f, 1, 0 },  { 2.2f, 1, 2.2f, 0, 0 },      { 2.2f, 0, 1.65f, 0, 0 },
                             { 2.45f, 0, 2.45f, 1, 1 }, { 2.45f, 1, 2.75f, 0.4f, 0 }, { 2.75f, 0.4f, 3.05f, 1, 0 },
                             { 3.05f, 1, 3.05f, 0, 0 } };
      for (auto& s : L) {
        for (int i = 0; i <= 14; i++) {
          const float t = i / 14.f, x = s[0] + (s[2] - s[0]) * t - 1.5f, y = s[1] + (s[3] - s[1]) * t - 0.5f;
          G.yaw = y0 - x * size;
          G.pitch = p0 + y * size * 1.2f;
          if (s[4] > 0 && i == 0) {
            in.key[key] = false;
            run(3);
          }
          in.key[key] = true;
          run(1);
        }
      }
      in.key[key] = false;
      G.yaw = y0;
      G.pitch = p0;
    };
    write('L', 0.20f);
    in.key['L'] = true;
    run(6);
    pic(L"b1_laser_hot");
    in.key['L'] = false;
    run(420);
    pic(L"b2_laser_cold");
    in.hit[VK_DELETE] = false;
    Vec3 d = G.fwd();
    G.sizes[1] = 0.75f;
    G.put(1, { G.eye.x + d.x * 2.6f, G.eye.y - 0.6f, G.eye.z + d.z * 2.6f });
    run(150);
    {
      const float* r = G.beach.stateAt(32 + G.slot);
      aimAt({ r[0], r[1], r[2] });
    }
    const float y1 = G.yaw, p1 = G.pitch;
    (void)y1;
    run(5);
    say("you point at the rock", G.beach.stateAt(18)[3] == 3);
    pic(L"c0_rock");
    {
      const float ys = G.yaw;
      auto line = [&](float x0, float y0_, float x1, float y1_, int key) {
        for (int i = 0; i <= 20; i++) {
          const float t = i / 20.f;
          G.yaw = ys - (x0 + (x1 - x0) * t);
          G.pitch = p1 + y0_ + (y1_ - y0_) * t;
          run(1);
          in.key[key] = true;
        }
        in.key[key] = false;
        run(2);
      };
      G.power = P::LASER;
      line(-0.16f, -0.08f, -0.08f, 0.12f, 'L');
      line(-0.08f, 0.12f, 0, -0.08f, 'L');
      line(-0.13f, 0.0f, -0.03f, 0.0f, 'L');
      pic(L"c1_rock_laser");
      G.power = P::CHISEL;
      line(0.06f, -0.08f, 0.06f, 0.12f, 'Y');
      line(0.02f, 0.12f, 0.14f, 0.12f, 'Y');
      G.yaw = ys;
      G.pitch = p1;
      run(300);
      pic(L"c2_rock_cut");
    }
    // and broken
    // the pieces may still be rolling: keep aiming at it, as a player does
    const int rocks = count(1);
    use(P::HAMMER);
    run(12);
    pic(L"d1_hammer");
    run(120);
    const int more = count(1);
    pic(L"d2_pieces");
    snprintf(b, sizeof b, "  %d rocks before, %d after\n", rocks, more);
    log += b;
    say("the hammer breaks a rock into pieces", more >= rocks + 5);
    {
      Vec3 q;
      float best = 9;
      int piece = 128;
      for (int i = 128; i < 224; i++) {
        const float* r = G.beach.stateAt(32 + i);
        const float l = std::hypot(r[0] - G.eye.x, std::hypot(r[1] - G.eye.y, r[2] - G.eye.z));
        if ((int)r[3] == 1 && l < best) {
          best = l;
          piece = i;
          q = { r[0], r[1], r[2] };
        }
      }
      const Vec3 was = q;
      for (int k = 0; k < 12; k++) {
        const float* r = G.beach.stateAt(32 + piece);
        q = { r[0], r[1], r[2] };
        aimAt(q);
        run(1);
      }
      snprintf(b, sizeof b, "  the piece aimed at rolled %.2f m in 12 frames\n",
               std::hypot(q.x - was.x, std::hypot(q.y - was.y, q.z - was.z)));
      log += b;
      in.left = true;
      run(30);
      {
        const float* h = G.beach.stateAt(2);
        const float* g0 = G.beach.stateAt(0);
        snprintf(b, sizeof b, "  nearest piece %.2f m away, ground hit %.2f m away, held %.0f type %.0f\n", best,
                 std::hypot(g0[0] - G.eye.x, std::hypot(g0[1] - G.eye.y, g0[2] - G.eye.z)), h[0], h[3]);
        log += b;
      }
      say("and you can pick a piece up", G.beach.stateAt(2)[3] == 1);
      in.left = false;
      run(20);
    }
    G.pitch = -0.25f;
    in.hit['C'] = true;
    run(100);
    {
      const float* r = G.beach.stateAt(32 + G.slot);
      aimAt({ r[0], r[1], r[2] });
    }
    run(3);
    const int crates = count(3);
    use(P::HAMMER);
    run(60);
    pic(L"d3_crate");
    say("a crate breaks into boards", count(3) >= crates + 7 || G.beach.stateAt(22)[0] > 4.6f);
    {
      stand(-6, -15, sea * -1.0, -0.3f);
      in.hit['B'] = true;
      run(90);
      const float* r = G.beach.stateAt(32 + G.slot);
      aimAt({ r[0], r[1], r[2] });
      run(2);
      use(P::GROW, 60);
      pic(L"d4_grown");
      use(P::CANNON, 40);
      pic(L"d5_cannon");
    }
  }
  if (want(L"fields")) {
    struct One {
      int p;
      int after;
      const wchar_t* n;
      double ahead, side;
      planet::D3 look;
      float pitch;
    };

    const planet::D3 in_ = sea * -1.0;
    for (const One& o : { One{ P::BLACKHOLE, 150, L"e1_blackhole", -6, 30, in_, -0.14f },
                          { P::TWISTER, 240, L"e2_tornado", -6, 60, in_, 0.1f },
                          { P::ZEROG, 240, L"e3_zero_gravity", -6, 90, in_, -0.1f },
                          { P::FLIPG, 200, L"e4_flip", -6, 120, in_, -0.1f },
                          { P::DOME, 60, L"e5_dome", -6, 150, in_, -0.1f },
                          { P::RAISE, 200, L"f1_hill", -8, 180, in_, -0.16f },
                          { P::SINK, 200, L"f2_sinkhole", -8, 210, in_, -0.3f },
                          { P::ERUPT, 700, L"f3_volcano", -10, 240, in_, -0.1f },
                          { P::SPOUT, 200, L"f4_geyser", -10, 270, in_, -0.05f },
                          { P::SHAKEN, 200, L"f5_quake", -8, 300, in_, -0.2f },
                          { P::FLOODED, 420, L"g1_flood", -8, 330, in_, -0.3f },
                          { P::SPIN, 420, L"g2_whirlpool", 14, 0, sea, -0.35f },
                          { P::PART, 420, L"g3_parted", 6, 40, sea, -0.2f } }) {
      if (only && wcsstr(only, L"some") && o.p != P::BLACKHOLE && o.p != P::TWISTER && o.p != P::ERUPT && o.p != P::SPIN &&
          o.p != P::SHAKEN)
        continue;
      stand(o.ahead, o.side, o.look, o.pitch);
      if (o.p == P::ZEROG || o.p == P::FLIPG)
        for (int i = 0; i < 8; i++) {
          in.hit["RBCV"[i % 4]] = true;
          run(14);
        }
      if (o.p == P::PART || o.p == P::SPIN) G.eye.y += 1.5f, G.fly = true;
      run(2);
      const Vec3 p = G.spot();
      const float y = ground(p);
      use(o.p);
      run(o.after);
      pic(o.n);
      const std::string n(o.n, o.n + wcslen(o.n));
      speed(n.c_str());
      if (o.p == P::RAISE) say("the hill stands", ground(p) > y + 1.2f);
      if (o.p == P::SINK) say("the sinkhole is deep", ground(p) < y - 1.5f);
      if (o.p == P::DOME) {
        G.eye = Game::add(G.eye, G.fwd(), 9);
        G.yaw += 3.14f;
        run(5);
        pic(L"e6_dome_outside");
      }
    }
    stand(-6, 360, in_, -0.1f);
    use(P::LEAP);
    float top = 0;
    const float y0 = G.eye.y;
    for (int i = 0; i < 260 && (i < 3 || G.airborne); i++) {
      run(1);
      top = std::max(top, G.eye.y - y0);
    }
    snprintf(b, sizeof b, "  super jump %.1f m\n", top);
    log += b;
    say("the super jump is about 10 m", top > 8 && top < 12);
    for (int i = 0; i < 6; i++) {
      in.hit["RBC"[i % 3]] = true;
      run(9);
    }
    use(P::TRACTOR, 70);
    pic(L"h1_tractor");
    use(P::SHOVE);
    run(6);
    pic(L"h2_push");
    use(P::FREEZE);
    const double t0 = G.beach.simTime;
    run(30);
    say("time stands still", G.beach.simTime == t0);
    use(P::FREEZE);
    run(2);
    say("and goes on", G.beach.simTime > t0);
  }
  if (want(L"bombs")) {
    struct One {
      int p;
      int a, b;
      const wchar_t* n;
      double side;
      float pitch;
    };

    for (const One& o : { One{ P::CANBOMB, 124, 40, L"i1_can", 400, -0.15f },
                          { P::CLUSTER, 126, 24, L"i2_cluster", 430, -0.1f },
                          { P::IMPLODE, 60, 34, L"i3_implosion", 460, -0.15f },
                          { P::AIRSTRIKE, 66, 60, L"i4_airstrike", 490, -0.1f },
                          { P::ONEMETEOR, 80, 24, L"i5_meteor", 520, 0.05f },
                          { P::SHOWER, 260, 120, L"i6_shower", 550, 0.1f },
                          { P::THUNDER, 4, 12, L"i7_lightning", 580, 0.1f },
                          { P::ORBITAL, 60, 120, L"i8_orbital", 610, 0.05f },
                          { P::NUKE, 96, 150, L"i9_nuke", 650, 0.1f } }) {
      stand(-10, o.side, sea * -1.0, o.pitch);
      const Vec3 p = G.spot();
      const float y = ground(p);
      use(o.p);
      run(o.a);
      pic(std::wstring(o.n) + L"_1");
      run(o.b);
      pic(std::wstring(o.n) + L"_2");
      if (o.p == P::NUKE) {
        run(700);
        G.pitch = -0.2f;
        run(20);
        pic(L"i9_nuke_3");
        snprintf(b, sizeof b, "  the nuke dug %.1f m deep\n", y - ground(p));
        log += b;
        speed("after the nuke");
      }
      if (o.p == P::ORBITAL) {
        run(120);
        say("the orbital beam bores a hole", ground(p) < y - 1.0f);
      }
    }
    speed("nothing going on, after it all");
  }
  if (want(L"sky")) {
    G.sunAngle = 3.5f;
    stand(-6, 700, side, 0);
    for (int i = 0; i < 60 && planet::dot(planet::unit(G.other()), G.under()) < 0.35; i++) G.sunAngle += 0.1f;
    run(60);
    G.yaw = 0;
    G.pitch = -1;
    run(2);
    in.hit['J'] = true;
    run(2);
    say("J does nothing when you look away", !G.gone());
    lookTo(G.other());
    run(10);
    pic(L"j0_moon");
    in.hit['J'] = true;
    run(2);
    say("J blows up the moon", G.gone());
    run(60);
    pic(L"j1_cracks");
    run(44);
    pic(L"j2_flash");
    run(50);
    pic(L"j3_after");
    run(110);
    pic(L"j4_ring");
    run(110);
    pic(L"j5_shock");
    run(240);
    pic(L"j6_pieces");
    run(360);
    pic(L"j7_falling");
    G.pitch -= 0.35f;
    run(300);
    pic(L"j8_horizon");
    run(360);
    G.pitch = -0.1f;
    run(60);
    pic(L"j9_chaos");
    speed("the moon in pieces");
    run(1300);
    lookTo(G.other());
    run(5);
    pic(L"k1_later");
    use(P::PUTBACK);
    run(500);
    say("and it can be put back", !G.gone());
    pic(L"k2_back");
  }
  if (want(L"space")) {
    G.sunAngle = 0.9f;
    G.placeOn(start, sea, 90000);
    G.fly = true;
    G.pitch = -0.35f;
    run(30);
    say("out in space", G.inSpace && !G.beach.live());
    in.hit['B'] = true;
    run(40);
    say("the sandbox opens there", G.bubble && G.beach.live());
    for (int i = 0; i < 10; i++) {
      in.hit["RBCVZ"[i % 5]] = true;
      G.yaw += 0.07f;
      run(12);
    }
    for (int k = 0; k < 5; k++) {
      G.stuff = k;
      G.brush = 0.5f;
      in.right = true;
      run(4);
      in.right = false;
      G.yaw -= 0.16f;
      run(40);
    }
    G.yaw += 0.3f;
    run(60);
    pic(L"l1_space");
    const int n = count(2) + count(7);
    snprintf(b, sizeof b, "  %d balls and clumps floating\n", n);
    log += b;
    say("things float there", n >= 6);
    speed("in space");
    in.key['W'] = true;
    run(60);
    in.key['W'] = false;
    use(P::BLACKHOLE);
    run(150);
    pic(L"l2_space_hole");
    G.stuff = 0;
    G.brush = 0.35f;
    in.hit['F'] = true;
    run(5);
    say("F flies on", !G.bubble && !G.beach.live() && G.inSpace);
    G.goTo(1);
    const planet::D3 S =
                         [&] {
                           const float a = G.sunAngle, t = 0.45f;
                           return planet::unit(G.home[0] * (-std::cos(a) * std::cos(t)) + G.home[1] * std::sin(a) +
                                               G.home[2] * (std::cos(a) * std::sin(t)));
                         }(),
                     Q = G.moonWay() * -1.0,
                     spot = planet::unit(S * 0.45 + planet::unit(Q + S * -planet::dot(Q, S)) * 0.5 + planet::cross(S, Q) * 0.6);
    G.placeOn(spot, Q, 1.7);
    G.pitch = -0.35f;
    run(200);
    G.stuff = 4;
    G.brush = 0.6f;
    const double w0 = water();
    in.right = true;
    run(100);
    in.right = false;
    const double w1 = water();
    run(60);
    pic(L"m1_water_on_moon");
    run(240);
    snprintf(b, sizeof b, "  water on the moon: %.2f, then %.2f, five seconds later %.2f cubic metres\n", w0, w1, water());
    log += b;
    say("you can pour water on the moon", w1 > w0 + 0.05 && w1 < w0 + 5);
    G.stuff = 0;
    G.brush = 0.35f;
    in.hit['R'] = true;
    run(40);
    in.hit['C'] = true;
    run(60);
    use(P::ONEMETEOR);
    run(110);
    pic(L"m2_meteor_on_moon");
    lookTo(G.other());
    run(5);
    pic(L"m3_planet");
    in.hit['J'] = true;
    run(2);
    say("J blows up the planet from the moon", G.gone());
    run(150);
    pic(L"m4_planet_gone");
    run(300);
    pic(L"m5_planet_later");
    use(P::PUTBACK);
    run(400);
    G.startPlanet();
    run(100);
  }
  // open, fairly level land near the start, `skip` metres along from the first that is found
  auto meadow = [&](double skip) {
    planet::D3 cx, cz;
    planet::Chart::of(start).axes(start, cx, cz);
    for (int r = 4; r < 700; r++)
      for (int i = 0; i < 8 * r; i++) {
        const double a = 2 * planet::PI * i / (8 * r);
        const planet::D3 n = planet::unit(start + (cx * std::cos(a) + cz * std::sin(a)) * (r * 30 / planet::R));
        const double y = planet::height(n, true);
        if (y > 10 && y < 45 && planet::grade(n) < 0.12 && planet::Wood::density(n, y) < 0.02)
          return planet::unit(n + cx * (skip / planet::R));
      }
    return start;
  };
  // how much of a nuke's crater is really dug: a ring at 0.7 of its radius, looked at in 72 places
  if (want(L"crater")) {
    const float R = 1.15f * std::pow(36.f, 0.6f);
    for (int k = 0; k < 4; k++) {
      G.placeOn(meadow(70.0 * k), sea, 1.7);
      G.yaw = k * 1.5708f;
      G.pitch = -0.1f;
      run(160);
      use(P::NUKE);
      Vec3 at{};
      for (int i = 0; i < 200 && at.x == 0; i++) {
        run(1);
        if (G.beach.pg.knock[3] > G.beach.simTime - 0.1) at = { G.beach.pg.knock[0], G.beach.pg.knock[1], G.beach.pg.knock[2] };
      }
      run(400);
      const auto S = ctx.read(G.beach.S[G.beach.s]), M = ctx.read(G.beach.M[G.beach.s]);
      const int N = G.beach.N;
      const int32_t* w = G.beach.pg.win;
      int dug = 0, inside = 0;
      for (int i = 0; i < 72; i++) {
        const float a = i * 0.0872665f;
        const int x = (int)std::floor((at.x + 0.7f * R * std::cos(a)) / 0.05f),
                  z = (int)std::floor((at.z + 0.7f * R * std::sin(a)) / 0.05f);
        if (x < w[0] || x >= w[0] + N || z < w[1] || z >= w[1] + N) continue;
        inside++;
        const size_t c = size_t(((z % N) + N) % N * N + ((x % N) + N) % N) * 4;
        dug += S[c] < M[c + 3] - 0.3f;
      }
      snprintf(b, sizeof b, "  looking %3d degrees: the nuke fell %.1f m away, %d of 72 places simulated, %d dug\n", k * 90,
               std::hypot(at.x - G.eye.x, at.z - G.eye.z), inside, dug);
      log += b;
      say("a nuke digs its whole crater", dug >= 68);
      pic(L"o" + std::to_wstring(k) + L"_crater");
    }
  }
  // the same as a film: from above, then once round the crater. Only when asked for by name; needs ffmpeg
  if (only && wcsstr(only, L"film")) {
    set_.v[Settings::RECSIZE] = 1;
    set_.v[Settings::RECRATE] = 2;
    G.placeOn(meadow(0), sea, 9);
    G.fly = true;
    G.pitch = -0.42f;
    run(200);
    const Vec3 from = G.eye;
    record(true);
    if (!filmer.on) return log + "  " + filmer.said() + "\n";
    Vec3 at{};
    for (int i = 0; i < 1440; i++) {
      pump();
      if (i == 40 || i == 41) {
        G.power = P::NUKE;
        in.key['Y'] = i == 40;
        G.using_ = false;
      }
      G.control(1 / 60.f);
      if (at.x == 0 && G.beach.pg.knock[3] > G.beach.simTime - 0.1)
        at = { G.beach.pg.knock[0], G.beach.pg.knock[1], G.beach.pg.knock[2] };
      if (i > 420 && at.x != 0) {  // round it, always the same distance away
        const float t = (i - 420) / 1020.f, d = std::hypot(from.x - at.x, from.z - at.z),
                    a = std::atan2(from.z - at.z, from.x - at.x) + 6.2832f * t * t * (3 - 2 * t);
        G.eye = { at.x + d * std::cos(a), from.y, at.z + d * std::sin(a) };
        G.vel = {};
        G.lookAt(G.eye, at);
      }
      filmFrame();
    }
    record(false);
    filmer.close();
    run(5);
    log += "  " + filmer.said() + "\n";
  }
  if (want(L"menu")) {
    G.startPlanet();
    run(200);
    G.picked = 6;
    run(2);
    pic(L"n1_hud");
    in.hit[VK_TAB] = true;
    run(3);
    say("Tab opens the list of powers", menuOpen && menuPage == Settings::POWERPAGE);
    pic(L"n2_list");
    in.hit[VK_TAB] = true;
    run(2);
    say("and closes it", !menuOpen);
    menuPage = 0;
  }
  set_.v[Settings::WEATHER] = 0;
  return log;
}
