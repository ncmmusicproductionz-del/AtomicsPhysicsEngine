// The weather: which kind comes next, lightning and thunder, and the numbers of it all for the card. Part of struct Game
// (game.h).

planet::D3 Game::spinAxis() const {
  using planet::D3;
  constexpr double t = 0.45;
  const D3 ex = planet::unit(home[0] * (-std::cos(t)) + home[2] * std::sin(t)), ec = planet::cross(ex, home[1]);
  return planet::unit(ec * std::cos(sandbox::seasons::OBLIQUITY_RAD) + home[1] * std::sin(sandbox::seasons::OBLIQUITY_RAD));
}

double Game::yearAngle() const { return sandbox::seasons::yearAngle(simUtcSeconds); }

// Longitude in degrees, east positive, from the start meridian around the spin axis.
double Game::longitudeDeg() const {
  using planet::D3;
  const D3 P = spinAxis();
  D3 Q = home[1] - P * planet::dot(home[1], P);
  if (planet::dot(Q, Q) < 1e-12) Q = D3{ 1, 0, 0 } - P * P.x;
  Q = planet::unit(Q);
  const D3 R = planet::cross(P, Q), n = planet::unit(under());
  return std::atan2(planet::dot(n, R), planet::dot(n, Q)) * 180.0 / sandbox::seasons::PI;
}

double Game::localSolarHour() const {
  return sandbox::seasons::localSolarHour(simUtcSeconds, longitudeDeg());
}

// One UTC timestamp drives the calendar, the local solar day and the sun. Sync reads the OS clock in UTC only;
// date-only mode copies the system date and keeps the game's time of day.
void Game::updateClock(double dt) {
  using namespace sandbox::seasons;
  if (!clockInit) {
    if (W.clockLoaded) {
      simUtcSeconds = W.simUtcSeconds;
      timeScale = W.timeScale;
      syncDateWithSystem = W.syncDateWithSystem;
      syncDateOnly = W.syncDateOnly;
      set_.v[Settings::SYNCDATE] = syncDateWithSystem ? 1.f : 0.f;
      set_.v[Settings::SYNCMODE] = syncDateOnly ? 1.f : 0.f;
      set_.v[Settings::SPEED] = (float)timeScale;
      speedOfTime = (float)timeScale;
    } else {
      // a new calendar starts at the March equinox, morning on the start meridian
      simUtcSeconds = utcFromCivil(2026, 3, 20, 7, 0, 0);
      timeScale = std::clamp((double)set_[Settings::SPEED], 0.0, 10.0);
      syncDateWithSystem = set_.on(Settings::SYNCDATE);
      syncDateOnly = set_[Settings::SYNCMODE] > 0.5f;
      speedOfTime = (float)timeScale;
    }
    systemZoneOffset = systemTimeZoneOffsetSeconds();
    clockInit = true;
  }
  const bool wantSync = set_.on(Settings::SYNCDATE);
  const bool wantOnly = set_[Settings::SYNCMODE] > 0.5f;
  const bool turnedOn = wantSync && !syncDateWithSystem;
  syncDateWithSystem = wantSync;
  syncDateOnly = wantOnly;
  timeScale = std::clamp((double)speedOfTime, 0.0, 10.0);
  const double rate = timeRate();
  if (syncDateWithSystem) {
    const double sys = systemUtcSeconds();
    if (syncDateOnly) {
      // keep our seconds of the day, but take the computer's UTC calendar date
      const double sysDay = std::floor(sys / SECONDS_PER_DAY) * SECONDS_PER_DAY;
      if (turnedOn || std::floor(simUtcSeconds / SECONDS_PER_DAY) != std::floor(sysDay / SECONDS_PER_DAY)) {
        simUtcSeconds = sysDay + utcSecondsOfDay(simUtcSeconds);
      }
      simUtcSeconds += dt * rate;
      simUtcSeconds = sysDay + utcSecondsOfDay(simUtcSeconds);
    } else {
      simUtcSeconds = sys;
    }
  } else {
    simUtcSeconds += dt * rate;
  }
  // The clock drives the sun in normal play. Tests and films set sunAngle directly for their pictures.
  if (!testing && !cine) sunAngle = (float)sunAngleFromUtc(simUtcSeconds, longitudeDeg());
  W.simUtcSeconds = simUtcSeconds;
  W.timeScale = timeScale;
  W.syncDateWithSystem = syncDateWithSystem;
  W.syncDateOnly = syncDateOnly;
  W.clockLoaded = true;
}

// The sun from hour angle H and the seasonal declination. The home place lies at 23.5 degrees north, so the equinox noon sun
// stands high there and the summer solstice sun passes overhead.
planet::D3 Game::sunVectorFor(float a, double theta) const {
  using planet::D3;
  const D3 P = spinAxis();
  const D3 Q = planet::unit(home[1] - P * planet::dot(home[1], P));
  const D3 R = planet::cross(P, Q);
  const double H = double(a) - planet::PI * 0.5, dec = sandbox::seasons::solarDeclination(theta), cd = std::cos(dec), sd = std::sin(dec);
  return Q * (cd * std::cos(H)) + R * (cd * std::sin(H)) + P * sd;
}

// The same sun in the home frame, which planetSun expects.
Vec3 Game::sunHomeFor(float a, double theta) const {
  const planet::D3 w = sunVectorFor(a, theta);
  return { (float)planet::dot(w, home[0]), (float)planet::dot(w, home[1]), (float)planet::dot(w, home[2]) };
}

float Game::airTempC(const planet::D3& n, double height) const {
  if (planet::isSolid(planet::body)) {  // mean surface temperatures of the home system, less the lapse with height
    static constexpr float base[] = { 167.f, 464.f, -63.f, -229.f, -105.f, -243.f, -241.f, -239.f };
    return base[planet::body - planet::SOLID_FIRST] - 0.0065f * (float)height;
  }
  const double sinLat = planet::dot(planet::unit(n), spinAxis());
  const double H = double(sunAngle) - planet::PI * 0.5;
  return (float)sandbox::seasons::airTemperatureAtLatitudeC(sinLat, height, yearAngle(), H, sky.cover, sky.rain);
}

void Game::strike(float away, float side) {
  const float a = yaw + side;
  bolt[0] = std::sin(a);
  bolt[1] = std::cos(a);
  bolt[2] = float(rand() % 4000);
  bolt[3] = away;
  flashT = 0;
  claps.push_back({ beach.simTime + away / 343, std::clamp(1.15f - away / 5200, 0.2f, 1.f) });
}

void Game::weather(float dt) {
  const int want = std::clamp((int)set_[Settings::WEATHER], 0, 4);
  if (want) {
    kind = weatherNext = want;
    skyFor = 60;
  } else if (testing) kind = 1;
  else if ((skyFor -= dt) <= 0) {
    static const int next[5][3] = { { 1, 1, 1 }, { 2, 2, 2 }, { 1, 3, 3 }, { 2, 4, 2 }, { 3, 3, 2 } };
    kind = weatherNext;  // chosen ahead, so that a weather glass can tell of it
    weatherNext = next[kind][rand() % 3];
    skyFor = kind == 1 ? any(150, 360) : any(70, 170);
  }
  const Sky& t = SKIES[kind];
  const float k = 1 - std::exp(-dt / 7);
  sky = { sky.cover + (t.cover - sky.cover) * k, sky.gloom + (t.gloom - sky.gloom) * k, sky.rain + (t.rain - sky.rain) * k,
          sky.wind + (t.wind - sky.wind) * k };
  if (sky.rain < 0.004f && t.rain == 0) sky.rain = 0;
  damp = std::clamp(damp + dt * (sky.rain > 0.05f ? 0.07f * sky.rain : -0.012f), 0.f,
                    std::max(damp, std::min(1.f, 0.35f + sky.rain)));
  blown += windy() * dt;
  saidSky -= dt;
  W.drift = W.drift + planet::D3{ 0.6, 0.35, 0.7 } * (dt * (4.5 + 0.9 * sky.wind * set_[Settings::WIND]) / planet::worldRadius);
  if (sky.gloom > 0.85f && set_.on(Settings::FLASHES) && high(1500, 3500) > 0 && !testing && (strikeIn -= dt) <= 0) {
    strikeIn = any(3, 14);
    strike(400 + 4800 * std::pow(any(0, 1), 1.4f), rand() % 3 ? any(-0.6f, 0.6f) : any(-3.1f, 3.1f));
  }
  flashT += dt;
  flash = flashT < 0.75f ? std::exp(-flashT * 9) + 0.8f * std::exp(-std::fabs(flashT - 0.16f) * 30) +
                               0.5f * std::exp(-std::fabs(flashT - 0.34f) * 24)
                         : 0;
  if (flashT >= 0.75f) bolt[3] = 0;
  for (size_t i = 0; i < claps.size();)
    if (claps[i].at <= beach.simTime) {
      if (!mute) sound.thunder = set_[Settings::VOLUME] * claps[i].power * high(1500, 6000);
      claps.erase(claps.begin() + i);
    } else i++;
}

void Game::skyNumbers(Globals& g) {
  // the way the clouds go, level with the ground
  g.wind[0] = 0.8f;
  g.wind[1] = 0.6f;
  {
    const planet::D3 d{ -0.6, -0.35, -0.7 };
    const float x = (float)planet::dot(d, W.chart.X), z = (float)planet::dot(d, W.chart.Z), l = std::max(1e-4f, std::hypot(x, z));
    g.wind[0] = x / l;
    g.wind[1] = z / l;
  }
  // in cold air it snows most of the time, now more, now less
  g.wind[2] = windy();
  g.wind[3] = blown;
  const float low = high(1200, 1700);
  const float frost = !planet::body
                          ? (float)sandbox::seasons::snowFraction(airTempC(under(), std::max(0.0, planet::height(under()))))
                          : 0.f,
              flurry = frost * std::max(0.f, 0.22f + 0.30f * std::sin(blown * 0.006f));
  g.weather[0] = std::max(sky.rain, flurry) * low;
  g.weather[1] = sky.gloom * high(1500, 3500);
  g.weather[2] = !planet::body ? damp : 0;
  g.weather[3] = set_.on(Settings::FLASHES) ? flash * high(1500, 4000) : 0;
  if (planet::columnWorld()) {  // snow falls on Rime, ash on Ember
    const float y = eye.y + (float)W.datum, thin = float(1 - planet::step(900, 1500, y));
    g.weather[0] = thin * (planet::body == 2 ? 0.34f + 0.20f * std::sin(blown * 0.011f) : 0.22f);
    g.weather[1] = 0;
  }
  g.drift[0] = (float)W.drift.x;
  g.drift[1] = (float)W.drift.y;
  g.drift[2] = (float)W.drift.z;
  g.drift[3] = set_[Settings::RAINQ];
  memcpy(g.bolt, bolt, 16);
  if (!planet::body) {
    // without a moon to pull at it the sea comes to rest within half a minute, and it wakes again when the moon is put back
    const Lost& moon = lost[1];
    const float pull = !moon.on    ? 1.f
                       : moon.back ? std::clamp(1 - moon.age / 30, 0.f, 1.f)
                                   : std::clamp(1 - (moon.age - SPLIT - PULL_LATE) / 25, 0.f, 1.f);
    seaPull += (pull - seaPull) * (1 - std::exp(-1.8f * g.brush[3]));
    if (moon.on && !moon.back && seaPull < 0.05f && !seaTold && !inSpace) tell("Without the moon the sea has come to rest.", 6);
    seaTold = moon.on && seaPull < 0.05f || seaTold && moon.on;
    g.sea[0] *= (0.75f + 0.05f * g.wind[2]) * seaPull * seaPull;
  }
}
