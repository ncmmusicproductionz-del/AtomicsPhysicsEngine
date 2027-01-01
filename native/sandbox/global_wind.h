// Deterministic global air-current model for the sandbox.
//
// The surface wind is a three-cell circulation (Hadley trades, mid-latitude westerlies, polar easterlies)
// on a rotating sphere, shifted by the seasonal thermal equator (ITCZ), with a divergence-free planetary
// Rossby-wave perturbation. Wind is always tangent to the sphere, has Coriolis parameter f = 2 Omega sin(lat),
// and is defined in the same planet frame as the input direction. Weather events use this model for drift
// direction, moisture convergence and orographic lift.
#pragma once

#include <cstdint>

#include "adapter.h"
#include "vehicle.h"

namespace sandbox::global_wind {

using Vec3 = vehicle::Vec3;

struct GlobalWindSpec {
  Vec3 spinAxis{ 0.0, 0.0, 1.0 };       // unit spin axis in planet-frame coordinates (+z for seasons default)
  double radiusM = 6371000.0;            // planet radius for metric wavelength and Rossby wave speed
  double baseWindMps = 9.0;              // reference trade-wind speed; westerlies are stronger
  double coriolisOmegaRadS = 7.2921159e-5;  // planetary rotation rate
  double itczShiftRad = 0.0;             // thermal-equator latitude shift (positive north); seasons set this
  double waveNumber = 3.0;               // zonal wavenumber of the planetary Rossby wave
  double eddyFraction = 0.28;            // Rossby-wave eddy speed as a fraction of baseWindMps
  double wavePeriodSeconds = 432000.0;   // 5-day synoptic wave period
};

struct WindSample {
  bool valid = false;
  Vec3 windPlanet{};          // tangent wind velocity in planet space (m/s)
  double speedMps = 0.0;
  double eastMps = 0.0;       // +east (zonal) component
  double northMps = 0.0;      // +north (meridional) component
  double updraftMps = 0.0;    // large-scale vertical motion (+up at convergence, -down at subtropical highs)
  double latitudeRad = 0.0;   // geographic latitude
  double thermalLatitudeRad = 0.0;
  double longitudeRad = 0.0;  // east-positive from the model's zero meridian
  double coriolisRadS = 0.0;  // Coriolis parameter f = 2 Omega sin(lat)
  double pressureHpa = 1013.25;
  double convergence = 0.0;   // normalised surface convergence, roughly -1..1
};

class GlobalWindModel {
 public:
  explicit GlobalWindModel(const GlobalWindSpec& spec = {});

  // Surface wind at unit direction dirPlanet and time in seconds. Non-finite input returns invalid.
  WindSample sample(const Vec3& dirPlanet, double timeSeconds) const;
  WindSample sample(const PlanetAnchor& anchor, double timeSeconds) const;
  Vec3 windVector(const Vec3& dirPlanet, double timeSeconds) const { return sample(dirPlanet, timeSeconds).windPlanet; }

  const GlobalWindSpec& spec() const { return spec_; }
  // Tangent east/north unit vectors at a direction; false at a pole where east is undefined.
  bool tangentBasis(const Vec3& dirPlanet, Vec3& east, Vec3& north) const;
  // Seasonal ITCZ shift from the year angle: warm summer hemisphere pulls the convergence zone over.
  static double itczShiftForYear(double yearAngleRad, double amplitudeRad = 0.14);

 private:
  GlobalWindSpec spec_;
  Vec3 axis_;
  Vec3 zeroMeridian_;
  Vec3 eastAtZero_;
};

// Convenience: unit direction from a planet anchor.
Vec3 directionOf(const PlanetAnchor& anchor);

}  // namespace sandbox::global_wind
