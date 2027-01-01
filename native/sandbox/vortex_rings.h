// Volcanic vortex rings (steam rings like Mount Etna and Stromboli) on top of the volcano module. Headless SI physics:
// no renderer, files or world edits.
//
// A clean gas pulse from a low-viscosity basaltic vent forms a ring when the slug length over vent diameter is near the
// universal pinch-off formation number (about 3.6-4.5). The ring climbs by its own circulation (Kelvin-Saffman), warmed
// by steam buoyancy through vertical impulse, and widens by entrainment R(s) = R0 + alpha_e s. Hot water vapor mixed
// with ambient air condenses into a white cloud below the dew point (Magnus-Tetens saturation over the local pressure).
// Every length is normalized by the planet radius, ambient temperature and gravity come from the interior surface
// profile and the atmosphere is parameterized in fractions of the radius, so ring sizes, circulations and ambient
// pressures scale with the planet on the 120 km and 600 km test planets.
#pragma once

#include <cstdint>
#include <vector>

#include "adapter.h"
#include "geology.h"
#include "interior.h"
#include "volcanoes.h"

namespace sandbox {

double magnusTetensSaturationPa(double temperatureK);
// Saturation water mass fraction at temperature T and pressure P: eps * e_s(T) / (P - (1 - eps) * e_s(T)) with
// eps = 0.622 and e_s capped at 0.99 P.
double saturationVaporFraction(double temperatureK, double pressurePa);
// Kelvin-Saffman self-propulsion of a thin vortex ring: Gamma / (4 pi R) * (ln(8 R / a) - 1/4).
double kelvinSaffmanSpeedMps(double circulationM2PerS, double majorRadiusM, double coreRadiusM);
// Ambient pressure and temperature above the surface at altitudeM on a planet of radiusM.
double ringAmbientPressurePa(double altitudeM, double radiusM, double surfacePressurePa, double scaleHeightFraction);
double ringAmbientTemperatureK(double altitudeM, double radiusM, double surfaceTemperatureK, double lapseFactor);
const char* vortexRingStateName(bool alive, bool brokeDown);

struct VortexRingParams {
  // Formation number and initial geometry.
  double optimalFormationNumber = 4.0;  // L_s / D at pinch-off (3.6-4.5 in the lab)
  double formationMin = 0.8;            // shorter slugs dissipate without a ring
  double formationMax = 4.5;            // longer slugs leave the extra gas as an ordinary plume wake
  double initialRadiusOfVent = 1.15;    // R0 / R_vent as the shear layer rolls up
  double initialCoreFraction = 0.20;    // a0 / R0
  double slugGasFraction = 0.012;       // clean gas volume / erupted volume for a basaltic puff
  double gasExitSpeedMps = 30.0;        // U0
  double ventRadiusOfCrater = 0.12;     // vent radius / crater radius
  double maxViscosityPaS = 2.0e4;       // only low-viscosity basaltic melt makes clean rings
  // Entrainment, buoyancy and breakdown.
  double entrainmentCoefficient = 0.02;  // alpha_e in R(s) = R0 + alpha_e s
  double coreGrowthCoefficient = 0.012;  // da/ds
  double breakdownSlenderness = 0.45;    // a / R at which the core breaks down
  double circulationFloorM2PerS = 0.2;
  double maxClimbFraction = 0.08;        // altitude limit above the vent / R
  // Physical metre bounds: rings stay local phenomena on Earth-sized planets instead of growing with R_p.
  double maxVentRadiusM = 1000.0;        // vent radius cap in metres
  double maxStartAltitudeM = 20000.0;    // vent rim height cap in metres
  double maxClimbM = 50000.0;            // climb cap in metres (also limited by maxClimbFraction * R)
  double maxAgeSeconds = 180.0;
  // Atmosphere (fractions of R for scale height and lapse so the same parameters work at any radius).
  double atmosphereScaleHeightFraction = 0.20;
  double surfacePressurePa = 101325.0;
  double ambientVaporFraction = 0.009;
  double temperatureLapseFactor = 0.25;  // T_amb = T_surface * (1 - lapse * zeta)
  // Ring gas and steam.
  double initialTemperatureFraction = 0.60;  // T_ring / source temperature at the vent
  double initialVaporMassFraction = 0.90;    // water vapor share of clean volcanic gas
  double fallbackSourceTemperatureK = 1200.0;
  double gasConstantDry = 287.0;
  double gasConstantSteam = 461.5;
  // Ambient wind in the local tangent plane: drift and shear tilt of the ring axis.
  double windSpeedMps = 3.0;
  double windShearPerS = 0.01;
};

// One vortex ring: its place on the sphere, axis, geometry, circulation, impulse and steam state.
struct VortexRing {
  int id = 0;
  int vent = -1;
  D3 center{};                // unit direction from the planet middle
  D3 axis{};                  // unit propagation axis (tilts with wind shear)
  double altitudeM = 0;       // height over the surface
  double startAltitudeM = 0;  // vent rim height
  double climbM = 0;          // altitudeM - startAltitudeM
  double majorRadiusM = 0, coreRadiusM = 0;
  double ventRadiusM = 0;
  double circulationM2PerS = 0;
  double impulseKgMps = 0;
  double totalMassKg = 0, vaporMassKg = 0;
  double densityKgM3 = 0;
  double temperatureK = 0;
  double cloudFraction = 0;   // condensed liquid cloud fraction max(0, q_r - q_sat)
  double ascentSpeedMps = 0;
  double formationNumber = 0; // L_s / D of the pulse
  double plumeWakeFraction = 0;
  double ageSeconds = 0;
  double breakdownAltitudeM = 0;
  bool alive = true, brokeDown = false;
  double surfaceTemperatureK = 288.0, gravityMps2 = 8.9;
  int steps = 0;
};

class VortexRingSystem {
 public:
  VortexRingSystem(const PlanetaryInterior& interior, uint64_t seed, const VortexRingParams& params = {});

  // A volcano eruption can puff a ring: clean low-viscosity effusive gas pulses become the ring's gas slug.
  bool spawnFromEruption(const VolcanoEruption& e, const VolcanoVent& vent);
  // Steps every ring in real seconds (not the accelerated geological clock).
  void step(double dt);
  void clear();

  int ringCount() const { return static_cast<int>(rings_.size()); }
  const VortexRing& ring(int index) const { return rings_[static_cast<std::size_t>(index)]; }
  const std::vector<VortexRing>& rings() const { return rings_; }
  int activeCount() const;
  int totalSpawned() const { return spawned_; }
  int totalDissolved() const { return dissolved_; }
  double timeSeconds() const { return time_; }
  double radiusM() const { return radius_; }
  double maxClimbMeters() const;
  uint64_t seed() const { return seed_; }
  const VortexRingParams& params() const { return params_; }
  // Ambient surface values of the planet (interior profile at the surface).
  double surfaceTemperatureK() const { return surfaceTemperatureK_; }
  double surfaceGravityMps2() const { return surfaceGravityMps2_; }

 private:
  const PlanetaryInterior* interior_ = nullptr;
  VortexRingParams params_;
  uint64_t seed_ = 1;
  double radius_ = 1.0;
  double time_ = 0.0;
  double surfaceTemperatureK_ = 288.0, surfaceGravityMps2_ = 8.9;
  std::vector<VortexRing> rings_;
  int spawned_ = 0, dissolved_ = 0, maxRings_ = 32;
};

}  // namespace sandbox
