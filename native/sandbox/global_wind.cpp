// Include vehicle.h first so its bridge include of weather_events.h sees the global-wind declarations.
#include "vehicle.h"
#include "global_wind.h"

#include <algorithm>
#include <cmath>

namespace sandbox::global_wind {
namespace {

constexpr double Pi = 3.14159265358979323846;
constexpr double TwoPi = 6.28318530717958647692;

double gauss(double x, double width) {
  const double q = x / std::max(1e-6, width);
  return std::exp(-q * q);
}

}  // namespace

Vec3 directionOf(const PlanetAnchor& anchor) {
  const Vec3 d{ anchor.nx, anchor.ny, anchor.nz };
  return vehicle::normalized(d);
}

double GlobalWindModel::itczShiftForYear(double yearAngleRad, double amplitudeRad) {
  // Thermal equator lags the sun by the seasonal thermal lag (36 days in the seasons module).
  const double lag = 2.0 * Pi * 36.0 / 365.25;
  return std::clamp(amplitudeRad * std::sin(yearAngleRad - lag), -0.30, 0.30);
}

GlobalWindModel::GlobalWindModel(const GlobalWindSpec& spec) : spec_(spec) {
  spec_.radiusM = std::isfinite(spec_.radiusM) && spec_.radiusM > 1.0 ? spec_.radiusM : 6371000.0;
  spec_.baseWindMps = std::isfinite(spec_.baseWindMps) ? std::clamp(spec_.baseWindMps, 0.0, 60.0) : 9.0;
  spec_.coriolisOmegaRadS =
      std::isfinite(spec_.coriolisOmegaRadS) ? std::clamp(spec_.coriolisOmegaRadS, 0.0, 1.0e-3) : 7.2921159e-5;
  spec_.itczShiftRad = std::isfinite(spec_.itczShiftRad) ? std::clamp(spec_.itczShiftRad, -0.4, 0.4) : 0.0;
  spec_.waveNumber = std::isfinite(spec_.waveNumber) ? std::clamp(spec_.waveNumber, 1.0, 8.0) : 3.0;
  spec_.eddyFraction = std::isfinite(spec_.eddyFraction) ? std::clamp(spec_.eddyFraction, 0.0, 0.8) : 0.28;
  spec_.wavePeriodSeconds =
      std::isfinite(spec_.wavePeriodSeconds) && spec_.wavePeriodSeconds > 10.0 ? spec_.wavePeriodSeconds : 432000.0;
  axis_ = vehicle::normalized(spec_.spinAxis);
  if (vehicle::lengthOf(axis_) < 0.5) axis_ = Vec3{ 0.0, 0.0, 1.0 };
  // A fixed zero meridian on the equator keeps longitude deterministic.
  const Vec3 ref = std::fabs(axis_.x) < 0.9 ? Vec3{ 1.0, 0.0, 0.0 } : Vec3{ 0.0, 1.0, 0.0 };
  zeroMeridian_ = vehicle::normalized(ref - axis_ * vehicle::dot(ref, axis_));
  eastAtZero_ = vehicle::normalized(vehicle::cross(axis_, zeroMeridian_));
}

bool GlobalWindModel::tangentBasis(const Vec3& dirPlanet, Vec3& east, Vec3& north) const {
  const Vec3 n = vehicle::normalized(dirPlanet);
  if (vehicle::lengthOf(n) < 0.5) return false;
  const Vec3 e = vehicle::cross(axis_, n);
  if (vehicle::lengthOf(e) < 1e-6) {
    east = eastAtZero_;
    north = Vec3{ 0.0, 0.0, 0.0 };
    return false;
  }
  east = vehicle::normalized(e);
  north = vehicle::normalized(vehicle::cross(n, east));
  return true;
}

WindSample GlobalWindModel::sample(const Vec3& dirPlanet, double timeSeconds) const {
  WindSample out;
  if (!std::isfinite(dirPlanet.x) || !std::isfinite(dirPlanet.y) || !std::isfinite(dirPlanet.z) ||
      !std::isfinite(timeSeconds))
    return out;
  const Vec3 n = vehicle::normalized(dirPlanet);
  if (vehicle::lengthOf(n) < 0.5) return out;

  const double sinLat = std::clamp(vehicle::dot(n, axis_), -1.0, 1.0);
  const double lat = std::asin(sinLat);
  const double cosLat = std::max(1e-4, std::sqrt(std::max(0.0, 1.0 - sinLat * sinLat)));
  Vec3 east, north;
  if (!tangentBasis(n, east, north)) {
    east = eastAtZero_;
    north = vehicle::normalized(vehicle::cross(east, axis_));
  }
  // East-positive longitude measured from the model zero meridian.
  const double lon = std::atan2(vehicle::dot(n, eastAtZero_), vehicle::dot(n, zeroMeridian_));

  const double thermalLat = lat - spec_.itczShiftRad;
  const double a = std::fabs(thermalLat);
  const double sgn = thermalLat >= 0.0 ? 1.0 : -1.0;
  const double B = spec_.baseWindMps;

  // Three-cell zonal mean surface flow: trade easterlies (0-30 deg), westerlies (30-60 deg), polar easterlies.
  const double trade = -0.66 * B * gauss(a - 0.26, 0.24);       // ~15 deg peak, westward
  const double westerly = 1.04 * B * gauss(a - 0.84, 0.27);      // ~48 deg peak, eastward
  const double polar = -0.42 * B * gauss(a - 1.36, 0.18);        // ~78 deg peak, westward
  double u = trade + westerly + polar;
  // Meridional surface branches: equatorward trades/polar, poleward westerlies.
  double v = -sgn * 0.25 * B * gauss(a - 0.20, 0.25) + sgn * 0.17 * B * gauss(a - 0.87, 0.25) -
             sgn * 0.15 * B * gauss(a - 1.36, 0.18);
  // Equatorial convergence belt (ITCZ): light meridional inflow toward the thermal equator.
  v += -sgn * 0.10 * B * gauss(a, 0.08);

  // Divergence-free planetary Rossby wave in streamfunction form (plus a small phase drift with latitude).
  const double eddyBase = spec_.eddyFraction * B;
  const double theta = spec_.waveNumber * lon + TwoPi * timeSeconds / spec_.wavePeriodSeconds + 1.7 * thermalLat;
  const double ct = std::cos(theta), st = std::sin(theta);
  const double uEddy = eddyBase * (std::sin(thermalLat) * st - std::cos(thermalLat) * ct);
  const double vEddy = eddyBase * (0.5 * spec_.waveNumber) * std::cos(thermalLat) * ct;
  u += uEddy;
  v += vEddy;

  // A gentle time-varying synoptic modulation keeps the global flow alive without changing its belts.
  const double synoptic = 0.82 + 0.18 * std::sin(TwoPi * timeSeconds / spec_.wavePeriodSeconds + 0.9 * lon);
  u *= synoptic;
  v *= synoptic;

  // Remove any residual radial component so the wind is strictly tangent to the sphere.
  Vec3 wind = east * u + north * v;
  wind = wind - n * vehicle::dot(wind, n);

  const double f = 2.0 * spec_.coriolisOmegaRadS * sinLat;
  // Idealised zonal mean pressure: subtropical highs near 30 deg, subpolar lows near 60 deg, equatorial trough.
  double pressure = 1013.25 + 7.5 * gauss(a - 0.52, 0.22) - 9.0 * gauss(a - 1.05, 0.22) - 3.5 * gauss(a, 0.17) +
                    1.8 * std::cos(theta) * std::cos(thermalLat);
  const double conv = gauss(a, 0.12) + 0.8 * gauss(a - 1.05, 0.18) - 0.7 * gauss(a - 0.52, 0.20);
  const double updraft = 0.055 * B * (gauss(a, 0.12) + gauss(a - 1.05, 0.18) - 0.75 * gauss(a - 0.52, 0.20));

  out.valid = true;
  out.windPlanet = wind;
  out.speedMps = vehicle::lengthOf(wind);
  out.eastMps = u;
  out.northMps = v;
  out.updraftMps = updraft;
  out.latitudeRad = lat;
  out.thermalLatitudeRad = thermalLat;
  out.longitudeRad = lon;
  out.coriolisRadS = f;
  out.pressureHpa = pressure;
  out.convergence = conv;
  return out;
}

WindSample GlobalWindModel::sample(const PlanetAnchor& anchor, double timeSeconds) const {
  return sample(directionOf(anchor), timeSeconds);
}

}  // namespace sandbox::global_wind
