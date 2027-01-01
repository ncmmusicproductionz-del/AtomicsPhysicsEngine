// ENSO: Equatorial Ocean-Atmosphere Oscillation. A low-latitude ocean basin is eligible when it has enough
// equatorial liquid ocean, enough surface air pressure and fast enough rotation to trap equatorial waves.
// An eligible basin evolves a two-state Jin recharge-discharge oscillator (eastern SST anomaly T_E and
// thermocline depth anomaly h_W) with seasonal Bjerknes phase locking and seeded Ornstein-Uhlenbeck westerly
// wind-burst forcing. T_E maps into a signed regional dipole D_enso and a precipitation multiplier rain_mult
// that feeds the existing local rainfall, Section 6 landslide, Section 7 liquefaction and Section 8
// cover-collapse sinkhole paths. All physical lengths stay in metres (H_therm is never radius-scaled).
#pragma once

#include <cstdint>

#include "seasons.h"
#include "sinkhole.h"

namespace sandbox {

inline constexpr double EnsoEarthOmegaRotRadPerS = 7.2921e-5;
inline constexpr double EnsoEarthRadiusM = 6371000.0;
inline constexpr double EnsoEarthYearSeconds = 3.15576e7;
inline constexpr double EnsoMaxSubstepSeconds = 86400.0;

struct EnsoEligibility {
  double f_ocean_eq = 0.0;   // liquid ocean fraction within +/-30 deg latitude
  double P_surf = 0.0;       // mean surface pressure (Pa)
  double omega_rot = 0.0;    // sidereal rotation rate (rad/s)
  bool has_ocean = false;    // f_ocean_eq >= 0.20
  bool has_air = false;      // P_surf >= 1.0e4 Pa
  bool fast_rot = false;     // |omega_rot| >= 2.0e-5 rad/s
  bool enso_on = false;
};

EnsoEligibility ensoEligibility(double f_ocean_eq, double surfacePressurePa, double omegaRotRadPerS);

struct EnsoParams {
  // Basin eligibility inputs (defaults: an Earth-like low-latitude ocean basin).
  double f_ocean_eq = 0.70;
  double P_surf = 101325.0;
  double omega_rot = EnsoEarthOmegaRotRadPerS;

  // Jin recharge-discharge oscillator, Earth-scale reference values.
  double c_s = 0.25;       // seasonal modulation strength, clamped to [0, 0.5]
  double R_0 = 1.2e-8;     // baseline Bjerknes growth rate (1/s)
  double F_1 = 9.5e-10;    // thermocline-to-SST feedback (K/(m s))
  double F_2 = 4.8e-7;     // equatorial heat-discharge coupling (m/(K s))
  double gamma_r = 1.9e-8; // collective damping/discharge rate (1/s)
  double e_nl = 2.2e-9;    // cubic nonlinear damping (1/(K^2 s))
  double T_E_max = 5.0;    // safety clamp (K)
  double H_therm = 150.0;  // mean thermocline depth (m), clamped to [50, 300] m

  // Seasonal phase lock: late boreal autumn/winter peak (December solstice in seasons::yearAngle).
  double phi_peak = 1.5 * seasons::PI;

  // Seeded Ornstein-Uhlenbeck westerly wind-burst forcing.
  // tau_wind is in seconds; sigma_wind is the OU white-noise diffusion coefficient (K/s per sqrt(s) form).
  // The exact sub-step update xi = alpha xi + sigma_wind*sqrt((1-alpha^2)*tau/2)*N is stationary-timestep
  // consistent and deterministic per seed. sigma_wind = 6e-11 gives ~2-7 yr irregular events with defaults.
  double tau_wind = 2.5e6;
  double sigma_wind = 6.0e-11;

  // Regional rainfall dipole and multiplier.
  double basinLonDeg = 180.0;  // central longitude of the equatorial basin (default: Pacific dateline)
  double k_rain = 0.25;        // precipitation sensitivity (1/K)
};

enum class EnsoPhase : std::uint8_t { Neutral = 0, ElNino = 1, LaNina = 2 };

const char* ensoPhaseName(EnsoPhase phase);
EnsoPhase ensoPhaseForT(double T_E);

struct EnsoState {
  double T_E = 0.0;          // eastern-basin SST anomaly (K): >0 El Nino, <0 La Nina
  double h_W = 0.0;          // thermocline depth anomaly (m): >0 recharged warm water
  double xi_wind = 0.0;      // stochastic westerly wind-burst forcing (K/s)
  double H_therm = 150.0;    // bounded mean thermocline depth (physical metres)
  double h_norm = 0.0;       // h_W / max(H_therm, 1)
  double phi_season = 0.0;   // seasonal phase angle (rad, [0, 2*pi)) at the last step
  EnsoPhase phase = EnsoPhase::Neutral;
  bool active = false;       // false = basin gate failed; T_E and h_W are clamped to zero
};

class EnsoModel {
 public:
  EnsoModel(const EnsoParams& params = {}, std::uint64_t worldSeed = 1,
            double radiusM = EnsoEarthRadiusM);

  bool active() const { return eligibility_.enso_on; }
  const EnsoEligibility& eligibility() const { return eligibility_; }
  const EnsoParams& params() const { return params_; }
  // Stored for reporting only: H_therm and all oscillator lengths stay in physical metres, never scaled by R_p.
  double radiusM() const { return radiusM_; }
  double H_therm() const;

  EnsoState makeState() const;

  // R_bj = R_0 * (1 + c_s * cos(phi_season - phi_peak)).
  double bjerknesRate(double phiSeasonRad) const;

  // Signed regional dipole D_enso(lat, lon) in [-1, +1]: positive on the warmed eastern side of the
  // equatorial basin and wet teleconnection bands, negative on the cooled/subsiding western side.
  double dipole(double latitudeRad, double longitudeRad) const;

  // rain_mult = clamp(1 + k_rain * D_enso * T_E, 0.15, 2.5).
  double rainMultiplier(double T_E, double D_enso) const;
  double localRainMultiplier(const EnsoState& state, double latitudeRad, double longitudeRad) const;

  // Advances T_E, h_W and xi_wind by dtSeconds on the seasonal/climate clock. dt is split into sub-steps of at
  // most 86400 s. phiSeasonStart is the orbital season angle at the start of the step; the phase advances by
  // yearSeconds over the step so a single large orbital fast-forward step keeps seasonal locking continuous.
  void step(EnsoState& state, double dtSeconds, double phiSeasonStart = 0.0,
            double yearSeconds = EnsoEarthYearSeconds);

 private:
  double bjerknesRateForPhi(double phiSeasonRad) const;
  double nextNormal();

  EnsoParams params_;
  EnsoEligibility eligibility_;
  double radiusM_ = EnsoEarthRadiusM;
  std::uint64_t rngState_ = 1;
  bool hasSpareNormal_ = false;
  double spareNormal_ = 0.0;
};

// Scales the existing local precipitation rate by rain_mult (dimensionless, clamped [0.15, 2.5]).
double ensoRainRateMps(double baseRainfallRateMps, double rainMultiplier);

// Wet-anomaly coupling for Section 7: when D_enso * T_E > 0 shallow layers stay saturated at S_r >= threshold
// (default 0.95); otherwise the supplied saturation passes through unchanged.
double ensoDegreeOfSaturation(double baseSaturation, double T_E, double D_enso,
                              double saturationThreshold = 0.95);

// Convenience coupling for Section 8: computes rain_mult from T_E and D_enso and steps the sinkhole cover.
void ensoStepSinkhole(SinkholeCoverState& state, double dtSeconds, double baseRainfallRateMps, double T_E,
                      double D_enso, const EnsoParams& ensoParams = {}, const SinkholeParams& sinkParams = {});

}  // namespace sandbox
