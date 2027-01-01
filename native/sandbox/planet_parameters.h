// Planet physical values derived from one radius, using Earth's mean density as the model.
// Mass grows with radius cubed, surface gravity and escape speed grow with radius.
// No namespace is opened by the caller; worldparams is a named namespace, so it is safe inside beachgame.
#pragma once

namespace worldparams {

inline constexpr double EarthRadiusM = 6371000.0;
inline constexpr double EarthRadiusKm = 6371.0;
inline constexpr double MinRadiusKm = 120.0;
inline constexpr double MaxRadiusKm = 10000.0;
inline constexpr double EarthMeanDensityKgM3 = 5513.4;
inline constexpr double EarthMassKg = 5.9722e24;
inline constexpr double EarthSurfaceGravityMps2 = 9.80665;
inline constexpr double EarthEscapeVelocityMps = 11186.0;

struct Derived {
  double radiusM = EarthRadiusM;
  double radiusKm = EarthRadiusKm;
  double meanDensityKgM3 = EarthMeanDensityKgM3;
  double massKg = EarthMassKg;
  double gravityMps2 = EarthSurfaceGravityMps2;
  double escapeVelocityMps = EarthEscapeVelocityMps;
};

inline double clampRadiusKm(double km) {
  if (!(km > 0.0) || km > 1.0e9) km = EarthRadiusKm;
  return km < MinRadiusKm ? MinRadiusKm : km > MaxRadiusKm ? MaxRadiusKm : km;
}

inline Derived deriveFromRadiusKm(double km) {
  km = clampRadiusKm(km);
  const double ratio = km / EarthRadiusKm;
  Derived out;
  out.radiusM = km * 1000.0;
  out.radiusKm = km;
  out.meanDensityKgM3 = EarthMeanDensityKgM3;
  out.massKg = EarthMassKg * ratio * ratio * ratio;
  out.gravityMps2 = EarthSurfaceGravityMps2 * ratio;
  out.escapeVelocityMps = EarthEscapeVelocityMps * ratio;
  return out;
}

inline Derived deriveFromRadiusM(double meters) { return deriveFromRadiusKm(meters * 0.001); }

inline double gravityMps2ForRadiusKm(double km) { return deriveFromRadiusKm(km).gravityMps2; }

}  // namespace worldparams
