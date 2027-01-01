// The window of ground round you and the chart it lies on (planet.h): where you start, and when chart and window move along with
// you. Part of struct Game (game.h).

// on the beach, the sea in front of you, late in the day
void Game::startPlanet() {
  goTo(0);
  roll = 0;
  airborne = false;
  sunAngle = 0.30f;
  planet::D3 up;
  const planet::D3 n0 = planet::landing(up);
  planet::D3 n = n0;
  for (int i = 0; i < 400 && planet::height(n) < 1.2; i++) n = planet::unit(n + up * (0.25 / planet::R));
  placeOn(n, up * -1.0 + planet::cross(n, up) * 0.9, 1.6);
  pitch = -0.16f;
  makeRoads();
  home[1] = n0;
  home[0] = planet::unit(up * -1.0);
  home[2] = planet::cross(home[0], n0);
}

void Game::placeOn(planet::D3 n, planet::D3 look, double above) {
  if (beach.world && beach.live()) closeWindow();
  planet::above = 0;
  const planet::Chart to = planet::Chart::of(n);
  if (to.id != W.chart.id) tooled = false;  // the tools come along: where they lay was measured on another chart
  W.chart = to;
  double x, z;
  W.chart.at(n, x, z);
  planet::D3 cx, cz;
  W.chart.axes(n, cx, cz);
  // the zero stays: what lies about is measured from it
  eye = { (float)x, float(std::max(planet::height(n), 0.0) + above - W.datum), (float)z };
  yaw = (float)std::atan2(planet::dot(look, cx), planet::dot(look, cz));
  vel = {};
  roll = 0;
  airborne = false;
  hadWorld = false;
  fly = above > 3;
}

void Game::closeWindow() {
  beach.wetMoon = false;
  fx.clear();
  fuses.clear();
  jobs.clear();
  beach.flush();
  beach.pg.win[2] = 0;
  beach.liveFrames = 0;
  W.save();
}

// before every frame: which chart, how high its zero is, and where the window lies
void Game::planetFrame() {
  planet::above = eye.y + W.datum - 1.0;
  planet::Gpu& p = beach.pg;
  memcpy(p.old, p.win, 16);
  p.win[3] = 0;
  p.turn = p.shift = 0;
  beach.turned = false;
  nextBody();
  if (moonTurn) {
    moonTurn = false;
    beach.turned = true;
  }
  planet::D3 n = under();
  if (eye.y + W.datum < 6000) W.lookForFalls(n);
  const bool was = beach.live();
  const double ground = terrainAt(n), agl = eye.y + W.datum - std::max(ground, 0.0),
               v = std::sqrt(vel.x * vel.x + vel.y * vel.y + vel.z * vel.z);
  const bool on = bubble || (was && !bubbled ? agl < 45 && v < 60 : agl < 32 && v < 45);
  if (bubbled && !bubble) tooled = false;
  const planet::Chart best = planet::Chart::of(n);
  bool drop = false;
  if (best.id != W.chart.id && (!was || std::hypot(eye.x, eye.z) > planet::chartSwitch())) {
    if (was) {
      closeWindow();
      drop = true;
    }
    planet::D3 cx, cz, dx, dz;
    W.chart.axes(n, cx, cz);
    const planet::D3 ahead = cx * std::sin(yaw) + cz * std::cos(yaw);
    p.from[0] = eye.x;
    p.from[1] = eye.z;
    W.chart = best;
    best.axes(n, dx, dz);
    double x, z;
    best.at(n, x, z);
    eye.x = (float)x;
    eye.z = (float)z;
    p.from[2] = eye.x;
    p.from[3] = eye.z;
    const float y1 = (float)std::atan2(planet::dot(ahead, dx), planet::dot(ahead, dz));
    p.turn = y1 - yaw;
    yaw = y1;
    const float c = std::cos(p.turn), s = std::sin(p.turn);
    vel = { vel.x * c + vel.z * s, vel.y, vel.z * c - vel.x * s };
    aim[0] = aim[1] = aim[2] = 0;
    beach.turned = true;
    cameraTurned(p.turn, p.from[0], p.from[1]);
    sandboxChartChanged();
    ((float*)beach.state.map)[15 * 4 + 3] = 0;
  }
  if (was && !on && !drop) {
    if (held || clickHold) { grab = 4; }
    closeWindow();
  }
  // a waterfall and its pool in one piece
  const bool open = on && (!was || drop);
  double datum = W.datum;
  const double local = ground - datum;
  if (!on) datum = 0;
  else if (open || local < -7.5 && datum > 0 || local > 8.5) datum = ground < 6 ? 0 : std::floor(ground - 2);
  if (bubble) datum = std::floor(bubbleAt);
  else if (on && !planet::falls.empty()) {
    const planet::D3 q = planet::falls[0].n - n;
    if (std::sqrt(planet::dot(q, q)) * planet::R < 75) datum = 0;
  }

  if (datum != W.datum) {
    const float s = float(W.datum - datum);
    vkDeviceWaitIdle(ctx.dev);
    float* st = (float*)beach.state.map;
    for (int i : { 1, 37, 4, 5, 7, 62 })
      if (st[i] > -60.f || i != 5) st[i] += s;
    p.shift = s;
    eye.y += s;
    lastCam[3].y += s;
    holdP[1] += s;
    if (spawn[3] > 0) spawn[1] += s;
    pour[1] += s;
    W.datum = datum;
    for (auto& e : fx) {
      e.p.y += s;
      if (e.kind == BEAM || e.kind == BOLT) e.c.y += s;
    }
    for (auto& j : jobs) j.p.y += s;
  }
  bubbled = bubble;
  if (on) {
    const int c[2] = { (int)std::floor(eye.x / 0.05f), (int)std::floor(eye.z / 0.05f) };
    for (int i = 0; i < 2; i++) {
      if (open) p.win[i] = (int)std::floor((c[i] - beach.N / 2) / 8.0) * 8;
      else {
        const int o = c[i] - p.win[i] - 384;
        if (std::abs(o) > 72) p.win[i] += o / 64 * 64;
      }
    }
    p.win[2] = 1;
    if (open) {
      beach.fresh = true;
      beach.liveFrames = 0;
      const planet::D3 q = toolsAt - n;
      if (!bubble && (!tooled || !drop && std::sqrt(planet::dot(q, q)) * planet::R > 150)) {
        tooled = true;
        beach.toolsNew = !plays();  // there everything has to be made by hand
        toolsAt = n;
        held = false;
      }
    }
  }
  // on dry ground, if there is some
  if (beach.toolsNew) {
    p.spot[0] = eye.x;
    p.spot[1] = eye.z;
    p.spot[2] = yaw;
    p.spot[3] = float(++visits * 40);
    float bestY = -1;
    for (int k = 0; k < 24; k++)
      for (int q = 0; q < 2; q++) {
        const double a = yaw + k * 0.2618, d = q * 4.0, x = eye.x + d * std::sin(a), z = eye.z + d * std::cos(a),
                     y = std::min(2.0, planet::height(W.chart.dir(x + 2 * std::sin(yaw), z + 2 * std::cos(yaw))));
        if (y > bestY + 0.4 * (q > 0)) {
          bestY = (float)y;
          p.spot[0] = (float)x;
          p.spot[1] = (float)z;
        }
      }
  }
  if (W.chart.id != roadChart) updateRoadMesh();
  const double altitude = eye.y + W.datum;
  W.fill(p, eye.x, eye.z, altitude, 0);
  // seasonal fields for the shaders: spin axis, lagged seasonal term, declination, hour angle, cloud and rain
  {
    const double theta = yearAngle(), dec = sandbox::seasons::solarDeclination(theta), H = double(sunAngle) - planet::PI * 0.5;
    const auto cal = sandbox::seasons::utcCalendar(simUtcSeconds);
    const planet::D3 axis = spinAxis();
    p.build[14] = planet::worldSeedFloatBits();  // terrain seed bits; 0 keeps the legacy planet
    p.build[16] = (float)axis.x;
    p.build[17] = (float)axis.y;
    p.build[18] = (float)axis.z;
    p.build[19] = (float)std::sin(theta - sandbox::seasons::thermalLagRad(cal.daysInYear));
    p.build[20] = (float)std::sin(dec);
    p.build[21] = (float)H;
    p.build[22] = std::clamp(sky.cover, 0.f, 1.f);
    p.build[23] = std::clamp(sky.rain, 0.f, 1.f);
  }
  // sky and terrain depth read the same shell and reversed-Z near values as the sandbox models
  {
    const sandbox::AtmosphereModel air = sandbox::atmosphereForRadius(planet::R);
    p.build[24] = (float)air.topAltitudeM;
    p.build[25] = (float)air.rayleighScaleHeightM;
    p.build[26] = (float)air.mieScaleHeightM;
    p.build[27] = (float)sandbox::cameraNearDistanceM(altitude);
  }
}

void Game::cameraTurned(float turn, float x0, float z0) {
  const float c = std::cos(turn), s = std::sin(turn);
  lastCam[3].x -= x0;
  lastCam[3].z -= z0;
  for (Vec3& v : lastCam) v = { v.x * c + v.z * s, v.y, v.z * c - v.x * s };
  lastCam[3].x += eye.x;
  lastCam[3].z += eye.z;
}
