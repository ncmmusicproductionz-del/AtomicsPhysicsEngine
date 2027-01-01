// Continuous Rayleigh + Mie atmosphere from the surface to vacuum, evaluated in double precision.
// Works with the camera inside the atmosphere and from orbit (r > R_atm); rays that miss the shell add nothing.
#pragma once

#include "surface_lod.h"

namespace sandbox {

struct AtmosphereModel {
  double radiusM = 6371000.0;
  double topAltitudeM = 100000.0;
  double rayleighScaleHeightM = 8000.0;
  double mieScaleHeightM = 1200.0;
  Vec3d rayleighScatterPerM{ 5.8e-6, 13.5e-6, 33.1e-6 };
  double mieScatterPerM = 2.1e-5;
  double mieAbsorptionPerM = 4.4e-6;
  double mieG = 0.76;
  Vec3d sunColor{ 1.0, 1.0, 1.0 };
  int steps = 32;
};

// Earth-like atmosphere at large radii; keeps the smaller 120-600 km worlds at the existing thin shell sizes.
AtmosphereModel atmosphereForRadius(double radiusM);
double atmosphereTopRadiusM(const AtmosphereModel& model);

struct RayShellInterval {
  bool hit = false;
  double tEnter = 0;
  double tExit = 0;
  double length = 0;
};

// Ray interval inside the shell of radius R + topAltitude, starting at originM along unit dir.
RayShellInterval atmosphereRayInterval(const AtmosphereModel& model, const Vec3d& originM, const Vec3d& dir);

// Distance from originM to the planet surface along dir, or a large value when the ray misses the planet.
double planetSurfaceDistanceM(const AtmosphereModel& model, const Vec3d& originM, const Vec3d& dir);

struct AtmosphereResult {
  Vec3d inScatter{ 0, 0, 0 };
  Vec3d transmittance{ 1, 1, 1 };
  double opticalDepthRayleigh = 0;
  double opticalDepthMie = 0;
  bool throughAtmosphere = false;
  bool fromVacuum = false;
};

// Ray-marched single scattering. originM and dir are planet-space double values; sunDir is unit and points to the sun.
AtmosphereResult scatterAtmosphere(const AtmosphereModel& model, const Vec3d& originM, const Vec3d& dir,
                                   const Vec3d& sunDir, double maxDistanceM = 1.0e12);

}  // namespace sandbox
