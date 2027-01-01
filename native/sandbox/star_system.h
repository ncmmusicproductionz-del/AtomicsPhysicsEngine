// Generic SI star-system model: real masses, radii, luminosities, barycentric binary orbits,
// patched-conic Hill/Roche limits, retarded light, per-star eclipse geometry and vacuum optics.
// All positions and times are double precision. No arbitrary distance cutoff or body-radius cap.
#pragma once

#include "solar_system.h"

#include <cstdint>
#include <string>
#include <vector>

namespace sandbox::astro {

using solar::Vec3d;
inline constexpr double PI = 3.14159265358979323846;
inline constexpr double DEG = PI / 180.0;

// Exact constants used by the model.
inline constexpr double AU = 149597870700.0;             // IAU 2012
inline constexpr double LY = 9.4607304725808e15;        // light-year, metres
inline constexpr double PC = 3.0856775814913673e16;      // parsec, metres
inline constexpr double G = 6.67430e-11;                 // m^3 / (kg s^2)
inline constexpr double C = 299792458.0;                 // vacuum speed of light, m/s
inline constexpr double SIGMA_SB = 5.670374419e-8;       // W / (m^2 K^4)
inline constexpr double SOLAR_RADIUS_M = 696340000.0;
inline constexpr double SOLAR_MASS_KG = 1.98847e30;
inline constexpr double YEAR_S = 365.25 * 86400.0;
// Interstellar cells are one AU wide, so localOffsetM always has sub-millimetre double precision.
inline constexpr double INTERSTELLAR_CELL_M = AU;

inline Vec3d vadd(Vec3d a, Vec3d b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
inline Vec3d vsub(Vec3d a, Vec3d b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
inline Vec3d vmul(Vec3d a, double s) { return { a.x * s, a.y * s, a.z * s }; }
inline Vec3d vdiv(Vec3d a, double s) { return { a.x / s, a.y / s, a.z / s }; }
inline double vdot(Vec3d a, Vec3d b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline double vlen(Vec3d a) { return std::sqrt(vdot(a, a)); }
inline Vec3d vunit(Vec3d a) {
  const double l = vlen(a);
  return l > 0.0 ? vdiv(a, l) : Vec3d{};
}

struct OrbitElements {
  double semiMajorAxisM = 0.0;
  double eccentricity = 0.0;
  double inclinationRad = 0.0;
  double longitudeAscendingNodeRad = 0.0;
  double argumentOfPeriapsisRad = 0.0;
  double meanAnomalyAtEpochRad = 0.0;
};

struct OrbitSolution {
  Vec3d relativeM;
  Vec3d velocityMps;
  double meanAnomalyRad = 0.0;
  double eccentricAnomalyRad = 0.0;
  double trueAnomalyRad = 0.0;
  double radiusM = 0.0;
};

// Physical laws shared by all systems.
double meanMotionRadS(double parentMassKg, double bodyMassKg, double semiMajorAxisM);
double keplerPeriodS(double parentMassKg, double bodyMassKg, double semiMajorAxisM);
double stefanBoltzmannLuminosityW(double radiusM, double effectiveTemperatureK);
double hillRadiusM(double semiMajorAxisM, double eccentricity, double bodyMassKg, double parentMassKg);
double rocheLimitM(double primaryRadiusM, double primaryMassKg, double satelliteRadiusM, double satelliteMassKg);
double lightTravelTimeS(double distanceM);
OrbitSolution keplerOrbit(const OrbitElements& orbit, double muM3S2, double secondsSinceEpoch);

struct Rgb {
  double r = 1.0, g = 1.0, b = 1.0;
};
// Blackbody chromaticity from Planck's law, normalized to the strongest channel.
Rgb blackbodyRgb(double effectiveTemperatureK);

// (int64 cell, double localOffsetM) coordinate pair. It avoids storing a multi-light-year
// absolute position in one double and keeps the active-system frame exact.
struct InterstellarCoord {
  int64_t cellX = 0, cellY = 0, cellZ = 0;
  Vec3d localOffsetM;
};
InterstellarCoord interstellarFromPosition(Vec3d barycentricM);
Vec3d interstellarBarycentric(const InterstellarCoord& coord);
Vec3d interstellarRelativeM(const InterstellarCoord& a, const InterstellarCoord& b);

enum class Kind : int { Star = 0, Planet = 1, Moon = 2, Ring = 3 };

struct BodySpec {
  std::string name;
  Kind kind = Kind::Planet;
  int parent = -1;  // -1: system barycentre, except binary-pair stars
  double massKg = 0.0;
  double radiusM = 0.0;
  double teffK = 0.0;
  double luminosityW = 0.0;
  double albedo = 0.3;
  double atmosphereTopM = 0.0;  // exosphere top above the surface; 0 = airless
  double ringOuterM = 0.0;      // rings only
  OrbitElements orbit;
};

struct BinaryPair {
  int first = -1, second = -1;
  OrbitElements orbit;  // relative orbit of second around first
};

struct BodyState {
  int index = -1;
  Kind kind = Kind::Star;
  Vec3d barycentricM;       // true position at observation time
  Vec3d emittedPositionM;   // retarded position used for apparent direction
  Vec3d velocityMps;
  Vec3d apparentDirection;  // unit vector from observer to retarded position
  double distanceM = 0.0;
  double lightDelayS = 0.0;
  double emissionTimeS = 0.0;
  double massKg = 0.0;
  double radiusM = 0.0;
  double teffK = 0.0;
  double luminosityW = 0.0;
  double albedo = 0.3;
  double angularRadiusRad = 0.0;
  double apparentFluxWm2 = 0.0;
  Rgb color;
  bool valid = false;
};

struct Eclipse {
  int star = -1;
  int occluder = -1;
  double umbra = 0.0;       // 0..1: complete photospheric obscuration
  double penumbra = 0.0;    // 0..1: partial obscuration over the star disc
  double coverage = 0.0;    // 0..1: fraction of the star disc covered
};

struct MediumSample {
  bool inAtmosphere = false;
  double rayleigh = 0.0;
  double mie = 0.0;
  double extinctionTau = 0.0;  // explicit dust/nebula only in vacuum
  double distanceFog = 0.0;
  double dragDensity = 0.0;    // kg/m^3
  double soundSpeedMps = 0.0;
};

struct BackgroundStar {
  Vec3d barycentricM;
  double luminosityW = 0.0;
  double radiusM = 0.0;
  double teffK = 0.0;
};

class StarSystem {
 public:
  std::string name;
  std::vector<BodySpec> bodies;
  std::vector<BinaryPair> binaries;

  int addStar(const std::string& bodyName, double massKg, double radiusM, double teffK, int parent = -1,
              const OrbitElements& orbit = {});
  int addBinaryStar(int first, int second, const OrbitElements& relativeOrbit);
  int addPlanet(int parentStar, const std::string& bodyName, double massKg, double radiusM, const OrbitElements& orbit,
                double albedo = 0.3, double atmosphereTopM = 0.0);
  int addMoon(int parent, const std::string& bodyName, double massKg, double radiusM, const OrbitElements& orbit);
  int addRing(int parent, const std::string& bodyName, double innerM, double outerM);

  double totalMassKg() const;
  double luminosityW(int index) const;
  Vec3d positionM(int index, double secondsSinceEpoch) const;
  Vec3d velocityMps(int index, double secondsSinceEpoch) const;
  Vec3d barycentreM(double secondsSinceEpoch) const;
  double hillRadiusM(int index) const;
  double rocheLimitM(int primary, int satellite) const;

  // Enforce that every planet, moon and ring is outside its host star and Roche limit.
  // Returns true when an orbit was adjusted.
  bool sanitizeOrbits();
  bool orbitsValid() const;

  std::vector<BodyState> states(double secondsSinceEpoch) const;
  BodyState apparentState(int index, Vec3d observerBarycentricM, double tObsS) const;
  std::vector<BodyState> apparentStates(Vec3d observerBarycentricM, double tObsS,
                                        const std::vector<BackgroundStar>& background = {}) const;

  // Direct light from every star in this system and the supplied background stars. No distance cutoff.
  double totalStarFluxWm2(Vec3d observerBarycentricM, double tObsS, const std::vector<BackgroundStar>& background = {}) const;

  // Per-star independent umbra/penumbra geometry from double sphere-ray angular discs.
  std::vector<Eclipse> eclipses(Vec3d observerBarycentricM, double tObsS) const;

  // Vacuum outside exospheres: zero scattering, fog, extinction, drag and sound.
  // In vacuum only explicit dust/nebula tauDust >= 0 contributes extinction.
  MediumSample mediumAt(Vec3d observerBarycentricM, double tObsS, double tauDust = 0.0) const;

 private:
  Vec3d positionRecursive(int index, double secondsSinceEpoch, int depth) const;
  Vec3d velocityRecursive(int index, double secondsSinceEpoch, int depth) const;
  int binaryPartner(int index, int* pairIndex = nullptr) const;
};

}  // namespace sandbox::astro
