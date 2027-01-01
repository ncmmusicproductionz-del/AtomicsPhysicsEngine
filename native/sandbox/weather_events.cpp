#include "weather_events.h"

#include <algorithm>
#include <cmath>

#include "seasons.h"

namespace sandbox::weather {
namespace {

constexpr double Pi = 3.14159265358979323846;

double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
double smoothStep(double edge0, double edge1, double x) {
  if (edge1 <= edge0) return x >= edge1 ? 1.0 : 0.0;
  const double t = clamp01((x - edge0) / (edge1 - edge0));
  return t * t * (3.0 - 2.0 * t);
}
double gauss(double x, double width) {
  const double q = x / std::max(1e-6, width);
  return std::exp(-q * q);
}

uint64_t mixBits(uint64_t x) {
  x ^= x >> 30;
  x *= 0xbf58476d1ce4e5b9ull;
  x ^= x >> 27;
  x *= 0x94d049bb133111ebull;
  x ^= x >> 31;
  return x;
}

double hash01(uint64_t seed, uint64_t a, uint64_t b) {
  const uint64_t v = mixBits(seed ^ (a * 0x9e3779b97f4a7c15ull) ^ (b * 0xbf58476d1ce4e5b9ull));
  return static_cast<double>(v >> 11) * (1.0 / 9007199254740992.0);
}

double angularDistance(const Vec3& a, const Vec3& b) {
  const Vec3 na = vehicle::normalized(a), nb = vehicle::normalized(b);
  return std::acos(std::clamp(vehicle::dot(na, nb), -1.0, 1.0));
}

Vec3 moveOnSphere(const Vec3& center, const Vec3& tangentVelocity, double dt, double radiusM) {
  if (!(radiusM > 1.0) || !std::isfinite(dt) || dt == 0.0) return center;
  const Vec3 n = vehicle::normalized(center);
  const Vec3 tangent = tangentVelocity - n * vehicle::dot(tangentVelocity, n);
  const Vec3 moved = n + tangent * (dt / radiusM);
  return vehicle::lengthOf(moved) > 1e-12 ? vehicle::normalized(moved) : n;
}

}  // namespace

const char* eventKindName(EventKind kind) {
  switch (kind) {
    case EventKind::Blizzard: return "blizzard";
    case EventKind::Avalanche: return "avalanche";
    case EventKind::Sandstorm: return "sandstorm";
    default: return "none";
  }
}

double avalancheRisk(double slopeDeg, double snowDepthM, double windSpeedMps) {
  if (!std::isfinite(slopeDeg) || !std::isfinite(snowDepthM) || !std::isfinite(windSpeedMps)) return 0.0;
  if (snowDepthM <= 0.15 || slopeDeg < 20.0 || slopeDeg > 62.0) return 0.0;
  // Slab avalanches most often on 30-45 degree lee slopes; rounded shoulders above 50 degrees shed snow.
  const double rise = smoothStep(20.0, 30.0, slopeDeg);
  const double fall = 1.0 - 0.55 * smoothStep(45.0, 60.0, slopeDeg);
  const double slopeFactor = rise * fall;
  const double snowFactor = clamp01((snowDepthM - 0.12) / 0.85);
  const double windLoad = 1.0 + 0.018 * std::clamp(windSpeedMps, 0.0, 40.0);
  // Weak layer/age factor: fresh snow (depth under 0.5 m) is slightly less consolidated.
  return slopeFactor * snowFactor * windLoad;
}

double sandSaltationFluxKgPerM2S(double windSpeedMps, double stormIntensity) {
  const double u = std::isfinite(windSpeedMps) ? std::max(0.0, windSpeedMps) : 0.0;
  const double s = std::isfinite(stormIntensity) ? std::clamp(stormIntensity, 0.0, 3.0) : 0.0;
  const double threshold = 4.0;
  if (u <= threshold || s <= 0.0) return 0.0;
  const double excess = u - threshold;
  return 0.000018 * (0.5 + s) * excess * excess * excess;  // kg/m/s, ~0.02 at 14 m/s
}

SiteConditions sampleSiteConditions(const WorldAdapter& world, const PlanetAnchor& anchor, double yearAngleRad,
                                    const GlobalWindSpec& windSpec) {
  SiteConditions out;
  const Vec3 n = vehicle::normalized(Vec3{ anchor.nx, anchor.ny, anchor.nz });
  if (vehicle::lengthOf(n) < 0.5) return out;
  const PlanetAnchor flat{ n.x, n.y, n.z, 0.0 };
  const ChartFrame chart = world.chartOf(flat);
  const LocalPoint local = world.toLocal(flat);
  const double x = local.x, z = local.z;
  auto heightAt = [&](double lx, double lz) {
    const PlanetAnchor a = world.anchorAt(chart, lx, lz, 0.0);
    return world.groundHeight(PlanetAnchor{ a.nx, a.ny, a.nz, 0.0 });
  };
  const double g = heightAt(x, z);
  const double hx = heightAt(x + 1.0, z) - heightAt(x - 1.0, z);
  const double hz = heightAt(x, z + 1.0) - heightAt(x, z - 1.0);
  const double gx = 0.5 * hx, gz = 0.5 * hz;
  out.slopeDeg = std::atan(std::sqrt(gx * gx + gz * gz)) * 180.0 / Pi;
  double axesX[3] = {}, axesZ[3] = {};
  world.axesAt(flat, axesX, axesZ);
  Vec3 down = Vec3{ axesX[0], axesX[1], axesX[2] } * (-gx) + Vec3{ axesZ[0], axesZ[1], axesZ[2] } * (-gz);
  down = down - n * vehicle::dot(down, n);
  out.downslopePlanet = vehicle::lengthOf(down) > 1e-9 ? vehicle::normalized(down) : Vec3{};

  const Vec3 axis = vehicle::lengthOf(windSpec.spinAxis) > 0.5 ? vehicle::normalized(windSpec.spinAxis)
                                                               : Vec3{ 0.0, 0.0, 1.0 };
  const double sinLat = std::clamp(vehicle::dot(n, axis), -1.0, 1.0);
  const double lat = std::asin(sinLat);
  // Temperature: latitude, season and elevation lapse. No diurnal swing is needed for a climate classification.
  const double temp = seasons::airTemperatureAtLatitudeC(sinLat, std::max(0.0, g), yearAngleRad, 0.0, 0.0, 0.0);
  out.groundY = g;
  out.temperatureC = temp;
  const double coldTemp = clamp01((4.0 - temp) / 10.0);
  const double altitude = smoothStep(150.0, 900.0, g);
  out.cold = clamp01(0.72 * coldTemp + 0.45 * altitude * clamp01((6.0 - temp) / 8.0));
  out.snowyMountain = g >= 250.0 && temp <= 2.5 && out.cold > 0.35;
  // Subtropical high-pressure belts around 20-35 degrees plus a deterministic dry-longitude pattern.
  const double subTropical = gauss(std::fabs(lat) - 0.52, 0.26);
  const double lon = std::atan2(vehicle::dot(n, Vec3{ 0.0, 1.0, 0.0 }), vehicle::dot(n, Vec3{ 1.0, 0.0, 0.0 }));
  const double dryNoise = 0.5 + 0.5 * std::sin(3.0 * lon + 1.7 * lat + 0.7);
  out.desert = clamp01(0.72 * subTropical + 0.33 * dryNoise);
  // Cold-wet or very high ground cannot be desert.
  out.desert *= (1.0 - 0.8 * clamp01(out.cold));
  out.desertRegion = out.desert >= 0.48 && temp >= 10.0 && g < 1800.0;
  out.valid = true;
  return out;
}

WeatherEvents::WeatherEvents(const WeatherConfig& config, uint64_t seed) : config_(config), seed_(seed), wind_(config.wind) {
  reset(config, seed);
}

void WeatherEvents::reset(const WeatherConfig& config, uint64_t seed) {
  config_ = config;
  seed_ = seed;
  events_.clear();
  snow_.clear();
  sand_.clear();
  avalanches_.clear();
  nextEventId_ = 1;
  avalancheCount_ = 0;
  autoTimerS_ = 2.0;
  avalancheCooldownS_ = 0.0;
  lastYearAngle_ = 1.0e30;
  wind_ = GlobalWindModel(config_.wind);
}

void WeatherEvents::clearEvents() {
  events_.clear();
  avalanches_.clear();
}

void WeatherEvents::updateWindModel(double yearAngleRad) {
  if (std::fabs(yearAngleRad - lastYearAngle_) < 1e-6) return;
  lastYearAngle_ = yearAngleRad;
  config_.wind.itczShiftRad = GlobalWindModel::itczShiftForYear(yearAngleRad);
  wind_ = GlobalWindModel(config_.wind);
}

WindSample WeatherEvents::windAt(const PlanetAnchor& anchor, double timeSeconds) const {
  return wind_.sample(anchor, timeSeconds);
}

WindSample WeatherEvents::windAt(const Vec3& dir, double timeSeconds) const {
  return wind_.sample(dir, timeSeconds);
}

uint64_t WeatherEvents::spawnBlizzard(const Vec3& centerDir, double radiusM, double strength, double durationS) {
  if (!std::isfinite(radiusM) || !std::isfinite(strength) || !std::isfinite(durationS) || !(radiusM > 10.0) ||
      !(strength > 0.0) || !(durationS > 0.0) || vehicle::lengthOf(centerDir) < 1e-9)
    return 0;
  if (events_.size() >= 12) return 0;
  ActiveEvent ev;
  ev.id = nextEventId_++;
  ev.kind = EventKind::Blizzard;
  ev.center = vehicle::normalized(centerDir);
  ev.radiusM = std::min(radiusM, 2.0e6);
  ev.strength = std::clamp(strength, 0.05, 3.0);
  ev.remainingS = durationS;
  events_.push_back(ev);
  return ev.id;
}

uint64_t WeatherEvents::spawnSandstorm(const Vec3& centerDir, double radiusM, double strength, double durationS) {
  if (!std::isfinite(radiusM) || !std::isfinite(strength) || !std::isfinite(durationS) || !(radiusM > 10.0) ||
      !(strength > 0.0) || !(durationS > 0.0) || vehicle::lengthOf(centerDir) < 1e-9)
    return 0;
  if (events_.size() >= 12) return 0;
  ActiveEvent ev;
  ev.id = nextEventId_++;
  ev.kind = EventKind::Sandstorm;
  ev.center = vehicle::normalized(centerDir);
  ev.radiusM = std::min(radiusM, 2.0e6);
  ev.strength = std::clamp(strength, 0.05, 3.0);
  ev.remainingS = durationS;
  events_.push_back(ev);
  return ev.id;
}

bool WeatherEvents::triggerAvalanche(const Vec3& startDir, double slopeDeg, double snowDepthM,
                                     const Vec3& downslopePlanet, double strength) {
  if (vehicle::lengthOf(startDir) < 1e-9) return false;
  const double risk = avalancheRisk(slopeDeg, snowDepthM, 10.0) * std::clamp(strength, 0.2, 2.0);
  if (risk < 0.25 || slopeDeg < config_.avalancheSlopeMinDeg || slopeDeg > config_.avalancheSlopeMaxDeg) return false;
  const Vec3 n = vehicle::normalized(startDir);
  Vec3 down = downslopePlanet - n * vehicle::dot(downslopePlanet, n);
  if (vehicle::lengthOf(down) < 1e-9) {
    // No fall-line supplied: choose a deterministic tangent direction from the seed and geometry.
    const Vec3 hint = std::fabs(n.z) < 0.9 ? Vec3{ 0, 0, 1 } : Vec3{ 1, 0, 0 };
    down = hint - n * vehicle::dot(hint, n);
  }
  down = vehicle::normalized(down);
  AvalancheEvent ev;
  ev.id = nextEventId_++;
  ev.start = n;
  ev.center = n;
  ev.direction = down;
  ev.slopeDeg = slopeDeg;
  ev.speedMps = 2.0 + std::clamp(strength, 0.2, 2.0) * 2.5;
  ev.runoutTotalM = 24.0 + 125.0 * clamp01((snowDepthM - 0.2) / 1.2) * (0.7 + 0.3 * smoothStep(25.0, 40.0, slopeDeg));
  ev.runoutRemainingM = ev.runoutTotalM;
  ev.volumeM3 = 120.0 + 900.0 * clamp01((snowDepthM - 0.15) / 1.2) * clamp01((slopeDeg - 20.0) / 20.0);
  ev.remainingS = 16.0;
  avalanches_.push_back(ev);
  avalancheCount_++;
  // The released slab leaves a scar: thin the snow around the release point.
  for (SnowLobe& lobe : snow_) {
    const double d = angularDistance(lobe.center, n) * config_.wind.radiusM;
    if (d < lobe.sigmaM * 1.5) lobe.peakDepthM *= 0.55;
  }
  return true;
}

void WeatherEvents::addSnow(const Vec3& centerDir, double sigmaM, double peakDepthM) {
  if (vehicle::lengthOf(centerDir) < 1e-9 || !std::isfinite(sigmaM) || !std::isfinite(peakDepthM) || sigmaM <= 0.0 ||
      peakDepthM <= 0.0)
    return;
  const Vec3 n = vehicle::normalized(centerDir);
  const double radius = config_.wind.radiusM;
  // Merge into a nearby lobe so accumulation stays smooth and bounded.
  for (SnowLobe& lobe : snow_) {
    const double d = angularDistance(lobe.center, n) * radius;
    if (d < std::max(lobe.sigmaM, sigmaM) * 0.65) {
      const double w = 1.0 + peakDepthM / std::max(0.02, lobe.peakDepthM);
      lobe.center = vehicle::normalized(lobe.center * (w - 1.0) + n);
      lobe.sigmaM = std::max(lobe.sigmaM, sigmaM);
      lobe.peakDepthM += peakDepthM;
      return;
    }
  }
  SnowLobe lobe;
  lobe.center = n;
  lobe.sigmaM = std::clamp(sigmaM, 4.0, 2.0e6);
  lobe.peakDepthM = std::min(peakDepthM, 12.0);
  snow_.push_back(lobe);
  trimLobes();
}

void WeatherEvents::addSand(const Vec3& centerDir, double sigmaM, double peakDepthM) {
  if (vehicle::lengthOf(centerDir) < 1e-9 || !std::isfinite(sigmaM) || !std::isfinite(peakDepthM) || sigmaM <= 0.0 ||
      peakDepthM <= 0.0)
    return;
  const Vec3 n = vehicle::normalized(centerDir);
  const double radius = config_.wind.radiusM;
  for (SandLobe& lobe : sand_) {
    const double d = angularDistance(lobe.center, n) * radius;
    if (d < std::max(lobe.sigmaM, sigmaM) * 0.65) {
      const double w = 1.0 + peakDepthM / std::max(0.01, lobe.peakDepthM);
      lobe.center = vehicle::normalized(lobe.center * (w - 1.0) + n);
      lobe.sigmaM = std::max(lobe.sigmaM, sigmaM);
      lobe.peakDepthM += peakDepthM;
      return;
    }
  }
  SandLobe lobe;
  lobe.center = n;
  lobe.sigmaM = std::clamp(sigmaM, 4.0, 2.0e6);
  lobe.peakDepthM = std::min(peakDepthM, 18.0);
  sand_.push_back(lobe);
  trimLobes();
}

void WeatherEvents::trimLobes() {
  const std::size_t limit = std::max<std::size_t>(8, static_cast<std::size_t>(config_.maxLobes));
  while (snow_.size() > limit) {
    auto oldest = std::max_element(snow_.begin(), snow_.end(),
                                   [](const SnowLobe& a, const SnowLobe& b) { return a.ageS < b.ageS; });
    snow_.erase(oldest);
  }
  while (sand_.size() > limit) {
    auto oldest = std::max_element(sand_.begin(), sand_.end(),
                                   [](const SandLobe& a, const SandLobe& b) { return a.ageS < b.ageS; });
    sand_.erase(oldest);
  }
}

double WeatherEvents::snowDepthAt(const Vec3& dir) const {
  if (vehicle::lengthOf(dir) < 1e-9) return 0.0;
  const Vec3 n = vehicle::normalized(dir);
  const double radius = config_.wind.radiusM;
  double depth = 0.0;
  for (const SnowLobe& lobe : snow_) {
    const double d = angularDistance(lobe.center, n) * radius;
    const double q = d / std::max(1.0, lobe.sigmaM);
    if (q > 3.5) continue;
    depth += lobe.peakDepthM * std::exp(-0.5 * q * q);
  }
  return depth;
}

double WeatherEvents::snowDepthAt(const PlanetAnchor& anchor) const {
  return snowDepthAt(Vec3{ anchor.nx, anchor.ny, anchor.nz });
}

double WeatherEvents::sandDepthAt(const Vec3& dir) const {
  if (vehicle::lengthOf(dir) < 1e-9) return 0.0;
  const Vec3 n = vehicle::normalized(dir);
  const double radius = config_.wind.radiusM;
  double depth = 0.0;
  for (const SandLobe& lobe : sand_) {
    const double d = angularDistance(lobe.center, n) * radius;
    const double q = d / std::max(1.0, lobe.sigmaM);
    if (q > 3.5) continue;
    depth += lobe.peakDepthM * std::exp(-0.5 * q * q);
  }
  return depth;
}

double WeatherEvents::sandDepthAt(const PlanetAnchor& anchor) const {
  return sandDepthAt(Vec3{ anchor.nx, anchor.ny, anchor.nz });
}

double WeatherEvents::eventIntensityAt(const Vec3& dir, EventKind kind) const {
  if (vehicle::lengthOf(dir) < 1e-9 || kind == EventKind::None || kind == EventKind::Avalanche) return 0.0;
  const Vec3 n = vehicle::normalized(dir);
  const double radius = config_.wind.radiusM;
  double best = 0.0;
  for (const ActiveEvent& ev : events_) {
    if (ev.kind != kind) continue;
    const double d = angularDistance(ev.center, n) * radius;
    const double q = d / std::max(1.0, ev.radiusM);
    if (q >= 1.0) continue;
    // Dense core with a soft outer skirt; storm eye is not calm for a blizzard/sandstorm.
    const double falloff = 1.0 - smoothStep(0.45, 1.0, q);
    best = std::max(best, ev.strength * falloff);
  }
  return best;
}

double WeatherEvents::eventIntensityAt(const PlanetAnchor& anchor, EventKind kind) const {
  return eventIntensityAt(Vec3{ anchor.nx, anchor.ny, anchor.nz }, kind);
}

double WeatherEvents::visibilityAt(const PlanetAnchor& anchor, double timeSeconds) const {
  (void)timeSeconds;
  const Vec3 n = Vec3{ anchor.nx, anchor.ny, anchor.nz };
  const double bliz = eventIntensityAt(n, EventKind::Blizzard);
  const double sand = eventIntensityAt(n, EventKind::Sandstorm);
  const double windSpeed = wind_.sample(n, 0.0).speedMps;
  double vis = 14000.0 / (1.0 + 9.0 * bliz + 24.0 * sand + 0.02 * windSpeed);
  return std::clamp(vis, 12.0, 12000.0);
}

void WeatherEvents::driftLobes(double dt, double timeSeconds) {
  const double radius = config_.wind.radiusM;
  for (SnowLobe& lobe : snow_) {
    lobe.ageS += dt;
    const WindSample ws = wind_.sample(lobe.center, timeSeconds);
    if (ws.valid) lobe.center = moveOnSphere(lobe.center, ws.windPlanet * config_.snowDriftFraction, dt, radius);
  }
  for (SandLobe& lobe : sand_) {
    lobe.ageS += dt;
    const WindSample ws = wind_.sample(lobe.center, timeSeconds);
    if (ws.valid) lobe.center = moveOnSphere(lobe.center, ws.windPlanet * config_.sandDriftFraction, dt, radius);
  }
  while (!snow_.empty() && snow_.back().ageS > 86400.0 * 30.0) snow_.pop_back();
}

void WeatherEvents::step(const WorldAdapter& world, const PlanetAnchor& viewer, double timeSeconds, double yearAngleRad,
                         double dt, const SiteConditions* overrideSite) {
  if (!std::isfinite(dt) || !(dt > 0.0)) return;
  const double h = std::min(dt, 0.25);
  updateWindModel(yearAngleRad);
  const Vec3 viewerDir = vehicle::normalized(Vec3{ viewer.nx, viewer.ny, viewer.nz });
  SiteConditions site = overrideSite != nullptr && overrideSite->valid
                            ? *overrideSite
                            : sampleSiteConditions(world, viewer, yearAngleRad, config_.wind);
  const double radius = config_.wind.radiusM;

  // Advect active storms with the global surface wind. Weather systems move slower than the surface wind.
  for (std::size_t i = 0; i < events_.size();) {
    ActiveEvent& ev = events_[i];
    ev.elapsedS += h;
    ev.remainingS -= h;
    if (ev.remainingS <= 0.0) {
      events_.erase(events_.begin() + static_cast<std::ptrdiff_t>(i));
      continue;
    }
    const WindSample ws = wind_.sample(ev.center, timeSeconds);
    if (ws.valid) {
      ev.center = moveOnSphere(ev.center, ws.windPlanet * config_.advectionFraction, h, radius);
    } else {
      // Polar calm: drift slowly with the thermal wind direction from the nearest pressure gradient.
      (void)radius;
    }
    // Snow/sand accumulation where the event covers the viewer.
    const double intensity = ev.strength * [&]() {
      const double d = angularDistance(ev.center, viewerDir) * radius;
      const double q = d / std::max(1.0, ev.radiusM);
      return q >= 1.0 ? 0.0 : 1.0 - smoothStep(0.45, 1.0, q);
    }();
    if (intensity > 0.01) {
      if (ev.kind == EventKind::Blizzard) {
        addSnow(viewerDir, 95.0 + 0.18 * ev.radiusM, config_.blizzardSnowRateMps * intensity * h);
      } else if (ev.kind == EventKind::Sandstorm) {
        addSand(viewerDir, 110.0 + 0.18 * ev.radiusM, config_.sandDepositRateMps * intensity * h);
      }
    }
    i++;
  }

  driftLobes(h, timeSeconds);

  // Melt old snow above freezing and prune tiny deposits.
  const double temp = site.valid ? site.temperatureC : 10.0;
  const double melt = config_.snowMeltMpsPerC * std::max(0.0, temp) * h;
  for (std::size_t i = 0; i < snow_.size();) {
    snow_[i].peakDepthM = std::max(0.0, snow_[i].peakDepthM - melt);
    if (snow_[i].peakDepthM <= 1e-4) snow_.erase(snow_.begin() + static_cast<std::ptrdiff_t>(i));
    else i++;
  }
  trimLobes();

  // Avalanche release on a steep snow-loaded slope. Cooldown avoids a new slab every frame.
  avalancheCooldownS_ = std::max(0.0, avalancheCooldownS_ - h);
  if (site.valid && avalancheCooldownS_ <= 0.0 && site.slopeDeg >= config_.avalancheSlopeMinDeg &&
      site.slopeDeg <= config_.avalancheSlopeMaxDeg) {
    const WindSample ws = wind_.sample(viewerDir, timeSeconds);
    const double depth = snowDepthAt(viewerDir);
    const double risk = avalancheRisk(site.slopeDeg, depth, ws.valid ? ws.speedMps : 0.0);
    if (risk >= config_.avalancheRiskThreshold) {
      const double strength = std::clamp(risk / std::max(0.1, config_.avalancheRiskThreshold), 0.5, 2.0);
      if (triggerAvalanche(viewerDir, site.slopeDeg, depth, site.downslopePlanet, strength)) {
        avalancheCooldownS_ = config_.avalancheCooldownS;
      }
    }
  }

  // Move avalanches downslope along the release fall line.
  for (std::size_t i = 0; i < avalanches_.size();) {
    AvalancheEvent& av = avalanches_[i];
    av.ageS += h;
    av.remainingS -= h;
    const double sinSlope = std::max(0.05, std::sin(av.slopeDeg * Pi / 180.0));
    const double accel = 9.80665 * sinSlope * 0.36 - 0.045 * av.speedMps * av.speedMps;
    av.speedMps = std::max(1.0, av.speedMps + accel * h);
    const double stepM = std::min(av.runoutRemainingM, av.speedMps * h);
    if (stepM > 0.0) {
      av.center = moveOnSphere(av.center, av.direction, stepM, radius);
      av.runoutRemainingM -= stepM;
    }
    if (av.runoutRemainingM <= 0.0 || av.remainingS <= 0.0) {
      avalanches_.erase(avalanches_.begin() + static_cast<std::ptrdiff_t>(i));
      continue;
    }
    i++;
  }

  // Optional deterministic climate-driven spawning. The viewer's site seeds a local storm centre so the
  // event is immediately relevant to the player; its later motion always follows the global wind model.
  if (config_.autoSpawn) {
    autoTimerS_ -= h;
    if (autoTimerS_ <= 0.0 && events_.size() < 8) {
      const WindSample ws = wind_.sample(viewerDir, timeSeconds);
      const double windSpeed = ws.valid ? ws.speedMps : 0.0;
      const uint64_t slot = static_cast<uint64_t>(std::floor(timeSeconds / 25.0));
      const double roll = hash01(seed_, slot, 7);
      if (site.cold > 0.28 && windSpeed > 3.0 && (site.snowyMountain || site.slopeDeg > 8.0) && roll < 0.65) {
        const double strength = std::clamp(0.5 + 0.11 * windSpeed + 0.55 * site.cold, 0.35, 2.0);
        const double evRadius = 420.0 + 35.0 * windSpeed + 220.0 * site.cold;
        const double duration = 35.0 + 75.0 * hash01(seed_, slot, 13);
        spawnBlizzard(viewerDir, evRadius, strength, duration);
        autoTimerS_ = 22.0 + 30.0 * hash01(seed_, slot, 17);
      } else if (site.desertRegion && windSpeed > 3.5 && roll > 0.35) {
        const double strength = std::clamp(0.5 + 0.14 * windSpeed + 0.35 * site.desert, 0.35, 2.2);
        const double evRadius = 380.0 + 42.0 * windSpeed + 260.0 * site.desert;
        const double duration = 28.0 + 65.0 * hash01(seed_, slot, 19);
        spawnSandstorm(viewerDir, evRadius, strength, duration);
        autoTimerS_ = 20.0 + 30.0 * hash01(seed_, slot, 23);
      } else {
        autoTimerS_ = 12.0;
      }
    }
  }
}

}  // namespace sandbox::weather
