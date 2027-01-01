// Moving about: the keys and the mouse, walking, jumping and flying near the ground. Further out it is space.inc. Part
// of struct Game (game.h).

void Game::control(float dt) {
  if (ticket.open) {
    capture(false);
    panels();
    ui.end();
    in.dx = in.dy = in.wheel = 0;
    memset(in.key, 0, sizeof in.key);
    memset(in.hit, 0, sizeof in.hit);
    return;
  }
  if (in.hit[VK_F1] && !plain) {
    in.hit[VK_F1] = false;
    ticketOpen();
    return;
  }
  if (dive.on && !menuOpen && !in.hit[VK_ESCAPE]) {
    diveOn(dt);
    return;
  }
  if (in.hit[VK_ESCAPE]) {
    in.hit[VK_ESCAPE] = false;
    if (plays() && !menuOpen && menuPage == Settings::POWERPAGE) menuPage = craft_.page;  // making things has its own key, Tab
    setMenu(!menuOpen);
  }
  // the survival game has its own use for most keys; the sandbox does not get to see them
  Input mine;

  // the buttons are taken from it for this frame only: the window tells of a button when it goes down, not that it is held
  struct Held {
    bool on = false, left = false, right = false;

    ~Held() {
      if (on && !menuOpen && (in.look || testing)) in.left = left, in.right = right;
    }
  } keep;

  if (plays() && !menuOpen) {
    mine = in;
    const bool bare = surv->hand < 0 && surv->building < 0 && surv->making < 0 && !surv->inCave;
    for (const char* k = "OIJYLKGHVRBCXZTMNEQF123456789"; *k; k++)
      if (*k != 'M' && *k != 'N' && !((testing || surv->creative) && *k == 'F')) {
        in.hit[(int)*k] = false;
        if (*k != 'E') in.key[(int)*k] = false;  // E is held to take something down
      }
    in.hit[VK_DELETE] = in.hit[VK_MENU] = in.use = false;
    in.wheel = bare && clickHold ? in.wheel : 0;
    keep = { !bare, in.left, in.right };
    if (!bare) in.left = in.right = false;
    else in.right = in.right && clickHold;  // bare hands: LMB takes up earth or water, RMB throws it
  }
  if (in.hit[VK_TAB] && !editing) {
    in.hit[VK_TAB] = false;
    const bool on = !menuOpen;
    menuPage = Settings::POWERPAGE;
    setMenu(on);
  }
  stretchOrb(dt);
  jolt *= std::exp(-4.5f * dt);
  play();
  if (!plays()) {
    roadTool(dt);          // F6 road placement, F8 marking editor; consumes its clicks before the sandbox does
    roadTraffic(dt);       // F10 lane-graph traffic
    sandboxControl(dt);    // the survival game has its own ways to dig and to carry
  }
  if (menuOpen) {
    ui.wheel += (int)std::lround(in.wheel);
    in.wheel = in.dx = in.dy = 0;
    in.left = in.right = false;
    craft_.enter = in.hit[VK_RETURN];
    memset(in.key, 0, sizeof in.key);
    memset(in.hit, 0, sizeof in.hit);
  }
  hint -= dt;
  note -= dt;
  if (in.hit[VK_DELETE] && bubble) tell("The editor needs ground. The keys work here.");
  else if (in.hit[VK_DELETE] && (beach.live() || editing)) setEdit(!editing);
  if (editing) {
    ui.wheel += (int)std::lround(in.wheel);
    in.wheel = 0;
  }
  starsOn(dt);
  weather(dt);
  powers(dt);
  if (surv) {
    if (plays()) {
      survive(dt, mine);
      if (!surv->building || !menuOpen) in.left = in.left && surv->hand < 0;
    } else lookOn(dt);
    if (surv->inCave) {
      caveOn(menuOpen ? 0 : dt);
      panels();
      ui.end();
      in.dx = in.dy = in.wheel = 0;
      memset(in.hit, 0, sizeof in.hit);
      return;
    }
  }
  if (in.hit['F'] && !editing) {
    if (bubble) {
      bubble = false;
      tell("You fly on", 2);
    } else {
      fly = !fly;
      airborne = false;
    }
  }
  if (inSpace && !bubble && !editing) {
    bool want = in.right;
    for (char k : { 'R', 'B', 'C', 'V', 'X', 'Z' }) want = want || in.hit[k];
    if (want) openBubble();
  }
  if (in.hit['K'] && !editing) {
    set_.v[Settings::WEATHER] = float(((int)set_[Settings::WEATHER] + 1) % 5);
    set_.dirty = true;
    saidSky = 4;
    if (set_[Settings::WEATHER] < 0.5f) skyFor = 60;
  }
  const bool swimmingNow = inDeepWater();
  if (in.hit[VK_SPACE] && !fly && !editing && !swimmingNow) {
    if (!airborne) {
      airborne = true;
      jump = 3;
    } else if (!plays() || testing || surv->creative) {
      fly = true;
      airborne = false;
      vel.y = std::max(vel.y, jump);
      hint = 0;
    }
  }
  if (beach.live() && in.hit['G']) {
    bigWave = (float)beach.simTime;
    waveHigh = 1;
  }
  if (in.hit['P']) shot = docs + L"\\planet_screenshot.png";
  if (in.hit['M']) {
    capture(false);
    wantMenu = true;
  }
  if (in.hit['N']) mute = !mute;
  if (in.hit['U']) {
    picture.set(picture.mode + 1);
    take();
    set_.dirty = true;
    note = 4;
  }
  held = beach.stateAt(2)[0] > 0.5f;
  if (in.hit['E'] && !editing && (!inSpace || bubble)) grab = 1;
  if (beach.live() && in.hit['H']) {
    Vec3 p;
    if (looksAt(p)) boom(p, set_[Settings::BLAST]);
  }
  if (beach.live() && in.hit['V']) toss(4, sizes[4], 7);
  if (beach.live() && in.hit['R']) toss(1, 0.08f + 0.16f * (float)(rand() % 100) / 100, 7);
  if (beach.live() && in.hit['B']) toss(2, 0.19f, 7);
  if (beach.live() && in.hit['C']) toss(3, 0.24f, 5);
  if (beach.live() && in.hit['X']) toss(8, sizes[8], 1.5f);
  if (beach.live() && in.hit['Z']) toss(9, sizes[9], 1.0f);
  if (beach.live() && in.hit['T'] && !editing && (!held || beach.stateAt(2)[3] == 6)) toss(6, 0.135f, 13.0f);
  for (int k = 0; k < (int)std::size(STUFF); k++)
    if ((in.hit['1' + k] || in.hit[VK_NUMPAD1 + k]) && !editing) {
      stuff = k;
      char t[80];
      snprintf(t, sizeof t, "%s. RMB pours it, the wheel sets how much.", STUFF[k]);
      tell(t, 2.5f);
    }
  // LMB: take hold of what you point at, for as long as you press: a loose thing, or a clump of the ground or the water. RMB
  // throws it
  const bool press = in.left && !prevL, pressR = in.right && !prevR;
  prevL = in.left;
  prevR = in.right;
  // a bucket or cup in your hands: RMB tips it
  const bool bin = held && (beach.stateAt(2)[3] == 8 || beach.stateAt(2)[3] == 9);
  tip += (bin && in.right && !editing ? 1.f : -2.f) * dt * 1.1f;
  tip = std::clamp(tip, 0.f, 1.f);
  const bool stick = held && hasStick();
  traceMode = 0.f;
  if (!editing && stick && (in.look || testing) && !in.hit['E']) {
    if (press && !clickHold) traceDrag = true;
    if (!in.left) traceDrag = false;
    if (traceDrag) traceMode = press ? 1.f : 2.f;
  } else traceDrag = false;
  if (stick) clickHold = false;  // LMB may pick up a stick, but the next press starts the stroke
  if (!editing && !shovel && !stick) {
    if (clickHold && keepOrb) {
      if (press) keepOrb = false;
      else if (pressR) {
        grab = 12;
        clickHold = keepOrb = strand = false;
        in.right = false;
      }
    } else if (clickHold && !in.left) {
      if (beach.stateAt(2)[3] != 5) grab = 11;
      clickHold = false;
    } else if (clickHold && pressR && !bin) {
      grab = 12;
      clickHold = false;
      in.left = in.right = prevL = false;
    } else if (held && press && !clickHold && beach.stateAt(2)[3] != 5) {
      grab = 2;
      in.left = false;
    } else if (press && !held && beach.live()) {
      grab = 10;
      clump = (clump + 1) % 8;
      clickHold = true;
      morphPickup = in.key[VK_SHIFT];
      blobShape = 0.f;
    }
  } else clickHold = false;
  if (!clickHold) morphPickup = false;
  if (morphPickup && (grab == 10 || beach.stateAt(2)[3] == 7.f)) morphWheel(in.wheel);
  else if (fly && !editing && !beach.live()) pace = std::clamp(pace * std::pow(1.15f, in.wheel), 0.1f, 5.f);
  else if (grab != 11 && grab != 12) brush = std::clamp(brush * std::pow(1.12f, in.wheel), 0.1f, 2.5f);
  {
    const float m = 0.0016f * set_[Settings::MOUSE] * std::min(1.f, tan_() / 0.58f);
    turnX = in.dx * m;
    turnY = -in.dy * m * (set_.on(Settings::INVERT) ? -1 : 1);
    if (!(inSpace = deep())) {
      yaw -= turnX;
      pitch = std::clamp(pitch + turnY, -1.5f, 1.5f);
      roll *= std::exp(-2.5f * dt);
      if (std::fabs(roll) < 1e-4f) roll = 0;
    }
  }
  if (!syncDateWithSystem) {
    const int turn = (in.key[VK_OEM_6] ? 1 : 0) - (in.key[VK_OEM_4] ? 1 : 0);
    if (turn) {
      if (testing) sunAngle = std::fmod(sunAngle + turn * 0.25f * dt + 6.2831853f, 6.2831853f);
      else simUtcSeconds += turn * 0.25 * dt / (2.0 * 3.14159265358979323846) * 86400.0;
    }
  }
  float f = float(in.key['W']) - float(in.key['S']), r = float(in.key['D']) - float(in.key['A']),
        sp = (crouching()        ? 0.78f
              : in.key[VK_SHIFT] ? 5.5f
                                 : 1.8f) *
             (fly ? 2.f : 1.f),
        n = std::hypot(f, r);
  // In deep water a stroke pattern sets the speed: steady swim, sprint with Shift when stamina allows, slower when tired.
  if (inDeepWater()) {
    const auto& sw = sandbox::defaultSwimParams();
    const bool sprint = in.key[VK_SHIFT] && surv->stamina > 0.05f;
    sp = float(sprint ? sw.swimSprintSpeedMps : sw.swimForwardSpeedMps) * std::max(0.3f, swimSpeedFactor);
  }
  Vec3 d = fwd();
  if (n > 0) {
    f /= n;
    r /= n;
  }
  // a trunk is in the way
  float cx = std::sin(yaw), cz = std::cos(yaw);
  if (inSpace) spaceMove(dt, f, r);
  else { planetMove(dt, f, r, sp); }
  entry(dt);
  const bool low = crouching();
  // Inside a tunnel or portal cell the surface heightfield must not push the player back up: tunnel collision takes over.
  const bool inTunnel = !plays() && !inSpace && sandboxTunnelMove(dt, low);
  const float* gr = beach.stateAt(1);
  if (inTunnel) {
    airborne = false;
  } else if (airborne && !fly) {
    float g0 = !(beach.live() && beach.liveFrames > 4) ? float(std::max(terrainAt(under()), -1.4) - W.datum)
                                                       : std::max(gr[0], gr[1] - 1.48f);
    float roadH;
    if (beach.live() && beach.liveFrames > 4 && roadGround(eye.x, eye.z, roadH)) g0 = roadH;
    float floor_ = std::max(g0, surv ? standing(eye.x, eye.z, eye.y - 1.6f) : -1e9f) + 1.6f;
    jump -= grav() * dt;
    eye.y += jump * dt;
    if (inDeepWater() && eye.y < waterTop() + 0.15f) {
      // a dive into deep water: no fall hurt, you come up floating and swim on
      eye.y = waterTop() + 0.12f;
      jump = 0;
      airborne = false;
      stride = 9;
    } else if (jump <= 0 && eye.y <= floor_) {
      if (jump < -1.5f) iceBlow(eye.x, eye.z, 12 * jump * jump);
      if (surv && jump < -8.5f) hurt((-jump - 8.5f) * 0.10f, "You fell");
      eye.y = floor_;
      airborne = false;
      stride = 9;
    }
  } else if (!(beach.live() && beach.liveFrames > 4)) {
    planetGround(dt, low);
  } else if (!deepWater(dt)) {
    const float on = surv && !fly ? standing(eye.x, eye.z, eye.y - 1.6f) : -1e9f;
    float ground = std::max(gr[0], on), roadH;
    if (roadGround(eye.x, eye.z, roadH)) ground = std::max(on, roadH);  // the road is level from curb to curb
    if (on > gr[0] && on < eye.y - 2.3f ||
        !fly && surv && on < gr[0] && gr[0] < eye.y - 2.5f && standingOn > gr[0]) {  // off the edge of a floor
      airborne = true;
      jump = 0;
    }
    if (!fly && seat < 0 && eye.y - std::max(ground + 1.60f, gr[1] + 0.12f) > LEDGE) airborne = true, jump = 0;
    standingOn = on;
    float target = fly ? gr[0] + 0.15f : low ? ground + 0.60f : std::max(ground + 1.60f, gr[1] + 0.12f);
    if (fly) eye.y = std::max(eye.y, target);
    else if (seat < 0) eye.y += (target - eye.y) * (1.0f - std::exp(-dt * (low ? 12.0f : 9.0f)));
  }
  if (surv) sitDown(dt);
  stride += fly || airborne || seat >= 0 ? 0 : std::min(n, 1.0f) * sp * dt;
  stamp = false;
  if (stride > (low ? 0.47f : 0.72f)) {
    stride = 0;
    sound.stepWet = gr[2] > 0.75f;
    sound.stepOn = footing();
    sound.stepLeft = leftFoot;
    sound.step = low ? 0.24f : 0.5f;
    leftFoot = !leftFoot;
    stamp = true;
  }
  tool[0] = beach.live() && in.right && !clickHold && !held ? 2.f : 0.f;
  floatIn -= dt;
  if (tool[0] > 0 && bubble) {
    tool[0] = 0;
    if (floatIn <= 0) {
      floatIn = 0.35f;
      clump = (clump + 1) % 8;
      deed[0] = 5;
      deed[1] = std::clamp(0.18f * brush / 0.35f, 0.075f, 0.34f);
      deed[2] = 120.f + clump;
      deed[3] = (float)stuff;
    }
  }
  if (tool[0] > 0 && stuff == 4) poured_();
  {
    Vec3 q = fwd();
    aim[0] = q.x;
    aim[1] = q.y;
    aim[2] = q.z;
  }
  panels();
  if (editing && !menuOpen) editWorld();
  ui.end();
  useShovel(dt);
  in.dx = in.dy = in.wheel = 0;
  memset(in.hit, 0, sizeof in.hit);
}

void Game::planetMove(float dt, float f, float r, float sp) {
  const Vec3 d = fwd();
  const float h = std::hypot(d.x, d.z), cx = std::sin(yaw), cz = std::cos(yaw);
  Vec3 want{ (cx * f * (fly ? h : 1) - cz * r), 0, (cz * f * (fly ? h : 1) + cx * r) };
  if (fly) {
    const double alt = eye.y + W.datum, agl = std::max(0.0, alt - std::max(0.0, planet::height(under(), true)));
    sp = float(std::clamp(3.6 + agl * 0.8, 3.6, 60000.0)) * (in.key[VK_SHIFT] ? 3.f : 1.f) * (beach.live() ? 1.f : pace);
    if (editing) sp = std::min(sp, 8.f);
    if (plays() && !testing) sp = std::min(sp, in.key[VK_SHIFT] ? 30.f : 12.f);  // a small planet
    want.y = d.y * f + float(in.key[VK_SPACE]) - float(in.key[VK_CONTROL]) +
             (editing ? float(in.key['E']) - float(in.key['Q']) : 0.f);
  }
  // a boulder: slide along it
  if (!fly && beach.live() && beach.liveFrames > 4) {
    const float* w = beach.stateAt(13);
    const float l = std::hypot(w[0], w[1]);
    if (l > 0.01f) {
      const float nx = w[0] / l, nz = w[1] / l, into = std::min(0.f, want.x * nx + want.z * nz);
      want.x -= nx * into;
      want.z -= nz * into;
      if (sp > 0) {
        want.x += nx * 0.4f / sp;
        want.z += nz * 0.4f / sp;
      }
    }
  }
  // on ice you get going slowly and slide on
  const bool ice = !fly && beach.live() && beach.liveFrames > 4 &&
                   std::fabs(beach.stateAt(1)[0] + W.datum - planet::ICE) < 0.004 && planet::clime(under()).cold > 0.5;
  // In water the stroke surge pulses the forward pull and water drag slows every change of velocity.
  const bool swimDeep = inDeepWater();
  if (swimDeep) sp *= std::clamp(swimSurge, 0.2f, 1.3f);
  // a trunk is in the way
  // your weight has to be set going by your feet, and in the air there is nothing to push against
  const float k = fly ? 1 - std::exp(-dt * 3.5f) : ice ? 1 - std::exp(-dt * 2.0f) : swimDeep ? 1 - std::exp(-dt * 2.6f) : 1 - std::exp(-dt * (airborne ? 1.4f : 13.f));
  if (!fly && !swimDeep && beach.live() && beach.liveFrames > 4) sp = wading(sp, beach.stateAt(1)[1] - std::max(beach.stateAt(1)[0], eye.y - 1.6f));
  vel = { vel.x + (want.x * sp - vel.x) * k, vel.y + (want.y * sp - vel.y) * k, vel.z + (want.z * sp - vel.z) * k };
  const float over = float(planet::R / (planet::R + std::max(0.0, eye.y + W.datum)));
  if (!fly && planet::columnWorld()) {
    // cubes: half a metre is a step, a metre is a wall unless you jump. You slide along it
    const double foot = eye.y + W.datum - (crouching() ? 0.6 : 1.6), here = planet::height(under());
    auto wall = [&](double x, double z) {
      const double h = planet::height(W.chart.dir(x, z));
      return h - here > 0.8 && h - foot > 0.8;
    };
    const float ax = vel.x * over * dt, az = vel.z * over * dt, rx = std::copysign(0.2f, ax), rz = std::copysign(0.2f, az);
    if (ax != 0 && wall(eye.x + ax + rx, eye.z)) vel.x = 0;
    if (az != 0 && wall(eye.x + (vel.x != 0 ? ax : 0), eye.z + az + rz)) vel.z = 0;
  }
  eye.x += vel.x * over * dt;
  eye.z += vel.z * over * dt;
  if (surv && !fly) bump();
  if (fly) eye.y += vel.y * dt;
  else vel.y = 0;
  if (fly && plays() && !testing) eye.y = std::min(eye.y, float(std::max(0.0, terrainAt(under())) - W.datum) + 90);
  if (!fly && beach.live() && beach.liveFrames > 4) {
    const float* t = beach.stateAt(14);
    const float x = eye.x - t[0], z = eye.z - t[1], l = std::hypot(x, z), gap = t[2] + 0.30f - l;
    if (t[2] > 0 && gap > 0 && l > 1e-3f) {
      eye.x += x / l * gap;
      eye.z += z / l * gap;
    }
  }
}

// The surface of the water here and the ground under it: those of the simulated window, or of the formula, whose sea stands at 0.
// Heights are measured from W.datum
float Game::waterTop() const { return beach.live() && beach.liveFrames > 4 ? beach.stateAt(1)[1] : float(-W.datum); }

float Game::waterBed() const {
  return beach.live() && beach.liveFrames > 4 ? beach.stateAt(1)[0] : float(terrainAt(under()) - W.datum);
}

// True in deep water when the camera is not flying: floating, swimming or diving. A low place on a world without a sea is dry,
// and so are a floor or a seat over the water
bool Game::inDeepWater() const {
  if (!plays() || surv->inCave || fly || planet::body || inSpace || bubble || editing || seat >= 0) return false;
  return waterTop() - waterBed() > 1.8f && standing(eye.x, eye.z, eye.y - 1.6f) < waterTop() - 1.4f;
}

// true while your head is under the water: in a flooded cave, or in deep water when you dive with Ctrl
bool Game::headUnderWater() const {
  if (!plays()) return false;
  if (surv->inCave) return surv->cave_.water > -1e8f && surv->caveEye.y < surv->cave_.water - 0.02f;
  if (surv->creative) return false;
  return inDeepWater() && eye.y < waterTop() - 0.02f;
}

// Deep water: the stroke state sets how high you float, bob with each pull and roll the view with the crawl.
// Space swims up, Ctrl dives; without a key you drift back to the surface. False where there is no water to swim in
bool Game::deepWater(float dt) {
  if (!inDeepWater()) return false;
  const auto& sw = sandbox::defaultSwimParams();
  const sandbox::SwimStroke stroke = static_cast<sandbox::SwimStroke>(std::clamp(swimStroke, 0, 3)),
                            // coming up from a dive you end afloat: the height of the dive itself would hold you under
                            top = stroke == sandbox::SwimStroke::Dive ? sandbox::SwimStroke::Treading : stroke;
  const float level = waterTop(), bottom = waterBed() + 0.45f,
              target = level + float(sandbox::swimEyeTargetM(top, sw) + sandbox::swimStrokeBobM(top, swimPhase));
  const float dir = float(in.key[VK_SPACE]) - float(in.key[VK_CONTROL]);
  if (dir != 0.f) {
    const float v = float(dir > 0.f ? sw.swimUpSpeedMps : sw.swimDownSpeedMps) *
                    (0.55f + 0.45f * std::clamp(surv->stamina, 0.f, 1.f));
    eye.y += dir * v * dt;
  } else {
    // afloat a wave takes you with it
    const float rate = eye.y > level - 0.25f ? 9.f : 2.4f;
    eye.y += std::min((target - eye.y) * (1.f - std::exp(-dt * rate)), float(sw.swimUpSpeedMps) * dt);
  }
  eye.y = std::clamp(eye.y, std::min(bottom, target), target);
  const float rollTarget = float(sandbox::swimTorsoRollRad(stroke, swimPhase, sw));
  roll += (rollTarget - roll) * (1.f - std::exp(-dt * 5.f));
  airborne = false;
  jump = 0;
  vel.y = 0;
  return true;
}

void Game::planetGround(float dt, bool low) {
  // nothing is simulated here yet: the formula says where the ground is
  const float g = float(std::max(terrainAt(under()), fly ? 0.0 : -1.4) - W.datum);
  if (fly) {
    if (eye.y < g + 0.4f) {
      eye.y = g + 0.4f;
      vel.y = std::max(vel.y, 0.f);
    }
    return;
  }
  if (deepWater(dt)) return;
  // you come down fast from high up and gently at the end
  if (const float fall = eye.y - g - 1.6f; fall > LEDGE && fall < 60 && seat < 0) {
    airborne = true;
    jump = 0;
    return;
  }
  const float target = g + (low ? 0.6f : 1.6f), gap = target - eye.y, most = dt * std::max(8.f, std::fabs(gap) * 1.4f);
  eye.y += std::clamp(gap * (1 - std::exp(-dt * 9.f)), -most, most);
}
