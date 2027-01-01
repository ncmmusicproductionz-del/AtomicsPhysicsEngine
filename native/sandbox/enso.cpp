#include "enso.h"

#include <algorithm>
#include <cmath>

#include "landslides.h"

namespace sandbox {

namespace {
double finiteOr(double value, double fallback) { return std::isfinite(value) ? value : fallback; }
double nonNegativeFinite(double value) { return std::max(0.0, finiteOr(value, 0.0)); }
double clamp01(double value) { return std::clamp(finiteOr(value, 0.0), 0.0, 1.0); }

double wrapPi(double radians) {
  double t = std::fmod(radians + seasons::PI, 2.0 * seasons::PI);
  if (t < 0.0) t += 2.0 * seasons::PI;
  return t - seasons::PI;
}

std::uint64_t splitmix64(std::uint64_t& state) {
  std::uint64_t z = (state += 0x9e3779b97f4a7c15ull);
  z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
  z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
  return z ^ (z >> 31);
}
}  // namespace

EnsoEligibility ensoEligibility(double f_ocean_eq, double surfacePressurePa, double omegaRotRadPerS) {
  EnsoEligibility out;
  const double ocean = std::isfinite(f_ocean_eq) ? std::clamp(f_ocean_eq, 0.0, 1.0) : 0.0;
  const double pressure = std::isfinite(surfacePressurePa) ? std::max(surfacePressurePa, 0.0) : 0.0;
  const double omega = std::isfinite(omegaRotRadPerS) ? std::fabs(omegaRotRadPerS) : 0.0;
  out.f_ocean_eq = ocean;
  out.P_surf = pressure;
  out.omega_rot = omega;
  out.has_ocean = ocean >= 0.20;
  out.has_air = pressure >= 1.0e4;
  out.fast_rot = omega >= 2.0e-5;
  out.enso_on = out.has_ocean && out.has_air && out.fast_rot;
  return out;
}

const char* ensoPhaseName(EnsoPhase phase) {
  switch (phase) {
    case EnsoPhase::ElNino: return "El Nino";
    case EnsoPhase::LaNina: return "La Nina";
    default: return "Neutral";
  }
}

EnsoPhase ensoPhaseForT(double T_E) {
  if (std::isfinite(T_E) && T_E >= 0.5) return EnsoPhase::ElNino;
  if (std::isfinite(T_E) && T_E <= -0.5) return EnsoPhase::LaNina;
  return EnsoPhase::Neutral;
}

EnsoModel::EnsoModel(const EnsoParams& params, std::uint64_t worldSeed, double radiusM)
    : params_(params), radiusM_(std::isfinite(radiusM) && radiusM > 0.0 ? radiusM : EnsoEarthRadiusM) {
  eligibility_ = ensoEligibility(params_.f_ocean_eq, params_.P_surf, params_.omega_rot);
  rngState_ = worldSeed ? worldSeed : 0x9e3779b97f4a7c15ull;
  rngState_ ^= 0x454e534f5f57494eull;  // "ENSO_WIN"
  // Mix the world seed so nearby seeds give independent stochastic wind histories.
  (void)splitmix64(rngState_);
}

double EnsoModel::H_therm() const {
  const double h = finiteOr(params_.H_therm, 150.0);
  return std::clamp(h, 50.0, 300.0);
}

EnsoState EnsoModel::makeState() const {
  EnsoState state;
  state.H_therm = H_therm();
  state.active = active();
  state.phase = EnsoPhase::Neutral;
  return state;
}

double EnsoModel::bjerknesRateForPhi(double phiSeasonRad) const {
  const double cs = std::clamp(finiteOr(params_.c_s, 0.25), 0.0, 0.5);
  const double R0 = nonNegativeFinite(params_.R_0);
  const double peak = finiteOr(params_.phi_peak, 1.5 * seasons::PI);
  return R0 * (1.0 + cs * std::cos(phiSeasonRad - peak));
}

double EnsoModel::bjerknesRate(double phiSeasonRad) const {
  return bjerknesRateForPhi(seasons::wrapTurn(finiteOr(phiSeasonRad, 0.0)));
}

double EnsoModel::dipole(double latitudeRad, double longitudeRad) const {
  if (!active()) return 0.0;
  const double lat = std::clamp(finiteOr(latitudeRad, 0.0), -0.5 * seasons::PI, 0.5 * seasons::PI);
  const double lon = finiteOr(longitudeRad, 0.0);
  const double basin = finiteOr(params_.basinLonDeg, 180.0) * seasons::DEG;
  const double dlon = wrapPi(lon - basin);
  // Equatorial basin lobe plus weaker mid-latitude teleconnection bands; both keep the east/west sign.
  const double eq = std::exp(-(lat / 0.55) * (lat / 0.55));
  const double mid = 0.35 * std::exp(-std::pow((std::fabs(lat) - 0.75) / 0.28, 2.0));
  return std::clamp(std::sin(dlon) * (eq + mid), -1.0, 1.0);
}

double EnsoModel::rainMultiplier(double T_E, double D_enso) const {
  const double k = std::max(0.0, finiteOr(params_.k_rain, 0.25));
  const double t = finiteOr(T_E, 0.0);
  const double d = std::clamp(finiteOr(D_enso, 0.0), -1.0, 1.0);
  return std::clamp(1.0 + k * d * t, 0.15, 2.5);
}

double EnsoModel::localRainMultiplier(const EnsoState& state, double latitudeRad, double longitudeRad) const {
  return rainMultiplier(state.T_E, dipole(latitudeRad, longitudeRad));
}

double EnsoModel::nextNormal() {
  if (hasSpareNormal_) {
    hasSpareNormal_ = false;
    return spareNormal_;
  }
  auto uniform = [&]() {
    // Strictly inside (0, 1), 53 bits of precision.
    const std::uint64_t bits = splitmix64(rngState_) >> 11;
    return (static_cast<double>(bits) + 0.5) / 9007199254740992.0;
  };
  const double u1 = uniform();
  const double u2 = uniform();
  const double radius = std::sqrt(-2.0 * std::log(u1));
  const double angle = 2.0 * seasons::PI * u2;
  spareNormal_ = radius * std::sin(angle);
  hasSpareNormal_ = true;
  return radius * std::cos(angle);
}

void EnsoModel::step(EnsoState& state, double dtSeconds, double phiSeasonStart, double yearSeconds) {
  const double phiStart = seasons::wrapTurn(finiteOr(phiSeasonStart, 0.0));
  state.H_therm = H_therm();
  state.active = active();
  if (!active()) {
    state.T_E = 0.0;
    state.h_W = 0.0;
    state.xi_wind = 0.0;
    state.h_norm = 0.0;
    state.phase = EnsoPhase::Neutral;
    state.phi_season = phiStart;
    return;
  }

  const double Tmax = std::max(0.0, finiteOr(params_.T_E_max, 5.0));
  const double hTherm = H_therm();
  const double hMax = 0.5 * hTherm;
  double T = std::clamp(finiteOr(state.T_E, 0.0), -Tmax, Tmax);
  double hW = std::clamp(finiteOr(state.h_W, 0.0), -hMax, hMax);
  double xi = finiteOr(state.xi_wind, 0.0);

  const bool validDt = std::isfinite(dtSeconds) && dtSeconds > 0.0;
 double phiEnd = phiStart;
  if (validDt) {
    const double year = (std::isfinite(yearSeconds) && yearSeconds > 0.0) ? yearSeconds : EnsoEarthYearSeconds;
    const double seasonRate = 2.0 * seasons::PI / year;
    const double substepsD = std::ceil(dtSeconds / EnsoMaxSubstepSeconds);
    // Guard absurd fast-forward inputs without changing normal climate time-warp behaviour.
    const long long substeps =
        std::clamp<long long>(static_cast<long long>(std::min(substepsD, 2.0e7)), 1, 20000000);
    const double h = dtSeconds / static_cast<double>(substeps);

    const double F1 = finiteOr(params_.F_1, 9.5e-10);
    const double F2 = finiteOr(params_.F_2, 4.8e-7);
    const double gamma = nonNegativeFinite(params_.gamma_r);
    const double eNl = nonNegativeFinite(params_.e_nl);
    const double tau = std::max(finiteOr(params_.tau_wind, 2.5e6), 1.0);
    const double sigma = nonNegativeFinite(params_.sigma_wind);
    const double alpha = std::exp(-h / tau);
    const double noiseScale = sigma * std::sqrt(std::max(0.0, (1.0 - alpha * alpha) * tau * 0.5));

    auto derivative = [&](double Tt, double ht, double Rbj, double& dT, double& dh) {
      dT = Rbj * Tt + F1 * ht - eNl * Tt * Tt * Tt + xi;
      dh = -gamma * ht - F2 * Tt;
    };

    for (long long i = 0; i < substeps; i++) {
      const double phi0 = seasons::wrapTurn(phiStart + seasonRate * (static_cast<double>(i) * h));
      const double phiMid = seasons::wrapTurn(phi0 + 0.5 * seasonRate * h);
      const double phi1 = seasons::wrapTurn(phi0 + seasonRate * h);
      const double R0 = bjerknesRateForPhi(phi0);
      const double Rm = bjerknesRateForPhi(phiMid);
      const double R1 = bjerknesRateForPhi(phi1);

      double k1T = 0.0, k1h = 0.0, k2T = 0.0, k2h = 0.0, k3T = 0.0, k3h = 0.0, k4T = 0.0, k4h = 0.0;
      derivative(T, hW, R0, k1T, k1h);
      derivative(T + 0.5 * h * k1T, hW + 0.5 * h * k1h, Rm, k2T, k2h);
      derivative(T + 0.5 * h * k2T, hW + 0.5 * h * k2h, Rm, k3T, k3h);
      derivative(T + h * k3T, hW + h * k3h, R1, k4T, k4h);
      const double nextT = T + (h / 6.0) * (k1T + 2.0 * k2T + 2.0 * k3T + k4T);
      const double nextH = hW + (h / 6.0) * (k1h + 2.0 * k2h + 2.0 * k3h + k4h);
      T = std::clamp(std::isfinite(nextT) ? nextT : T, -Tmax, Tmax);
      hW = std::clamp(std::isfinite(nextH) ? nextH : hW, -hMax, hMax);

      if (noiseScale > 0.0) xi = alpha * xi + noiseScale * nextNormal();
      else xi = alpha * xi;
      if (!std::isfinite(xi)) xi = 0.0;
      phiEnd = phi1;
    }
  } else {
    phiEnd = phiStart;
  }

  state.T_E = T;
  state.h_W = hW;
  state.xi_wind = xi;
  state.H_therm = hTherm;
  state.h_norm = hW / std::max(hTherm, 1.0);
  state.phi_season = phiEnd;
  state.phase = ensoPhaseForT(T);
}

double ensoRainRateMps(double baseRainfallRateMps, double rainMultiplier) {
  const double rain = nonNegativeFinite(baseRainfallRateMps);
  const double mult = std::clamp(finiteOr(rainMultiplier, 1.0), 0.15, 2.5);
  return rain * mult;
}

double ensoDegreeOfSaturation(double baseSaturation, double T_E, double D_enso,
                              double saturationThreshold) {
  double saturation = clamp01(baseSaturation);
  if (std::isfinite(T_E) && std::isfinite(D_enso) && D_enso * T_E > 0.0) {
    saturation = std::max(saturation, clamp01(saturationThreshold));
  }
  return saturation;
}

void ensoStepSinkhole(SinkholeCoverState& state, double dtSeconds, double baseRainfallRateMps, double T_E,
                      double D_enso, const EnsoParams& ensoParams, const SinkholeParams& sinkParams) {
  const double k = std::max(0.0, finiteOr(ensoParams.k_rain, 0.25));
  const double t = finiteOr(T_E, 0.0);
  const double d = std::clamp(finiteOr(D_enso, 0.0), -1.0, 1.0);
  const double mult = std::clamp(1.0 + k * d * t, 0.15, 2.5);
  stepSinkholeCover(state, dtSeconds, baseRainfallRateMps, mult, sinkParams);
}

}  // namespace sandbox
