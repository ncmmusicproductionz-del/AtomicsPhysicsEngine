// Headless ephemeris for moons and planets: Kepler orbits, phases, and eclipse shadow cones.
// All positions and times are double precision. The orbit frame is right-handed with +Y as the
// reference-plane normal; X/Z are the reference plane.
#pragma once

#include <algorithm>
#include <cmath>

namespace sandbox::ephemeris {

constexpr double PI = 3.14159265358979323846;
constexpr double DEG = PI / 180.0;

struct Vec3 {
  double x = 0, y = 0, z = 0;
};

inline Vec3 operator+(Vec3 a, Vec3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
inline Vec3 operator*(Vec3 a, double s) { return { a.x * s, a.y * s, a.z * s }; }
inline Vec3 operator/(Vec3 a, double s) { return { a.x / s, a.y / s, a.z / s }; }

inline double dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
inline double length(Vec3 a) { return std::sqrt(std::max(0.0, dot(a, a))); }
inline Vec3 unit(Vec3 a) {
  const double l = length(a);
  return l > 0 ? a / l : Vec3{};
}

// Standard two-body Kepler ellipse. Angles are radians, time is seconds.
struct KeplerOrbit {
  double semiMajorAxisM = 0;
  double eccentricity = 0;
  double inclinationRad = 0;
  double ascendingNodeRad = 0;
  double argumentOfPeriapsisRad = 0;
  double meanAnomalyAtEpochRad = 0;
  double periodS = 1;
  double nodePrecessionRadPerS = 0;
};

struct OrbitState {
  Vec3 positionM;
  Vec3 velocityMps;
  double eccentricAnomalyRad = 0;
  double trueAnomalyRad = 0;
  double meanAnomalyRad = 0;
  double radiusM = 0;
};

// Solve M = E - e sin E. Three Newton steps are enough for the moon's eccentricity.
double solveKepler(double meanAnomalyRad, double eccentricity, int steps = 3);

// Evaluate the tilted, precessing ellipse at simulation time tS.
OrbitState orbitState(const KeplerOrbit& orbit, double tS);

// Earth-like lunar defaults: e = 0.0549, i = 5.145 degrees. The default arguments are the real Moon.
KeplerOrbit moonOrbit(double semiMajorAxisM = 384400000.0, double periodS = 2360591.5,
                      double nodePrecessionRadPerS = 0.0);

// Phase of a body seen from its primary. planetToSunUnit points from primary to sun;
// planetToMoonUnit points from primary to the moon.
struct PhaseState {
  double cosPhase = 0;  // -s . m
  double illuminatedFraction = 0;  // (1 + cosPhase) / 2
  double planetSunlitFromMoon = 0;  // illuminated share of the primary seen from the moon
};
PhaseState moonPhase(Vec3 planetToSunUnit, Vec3 planetToMoonUnit);

// Lunar eclipse: the moon against the planet's anti-solar shadow cone.
struct ShadowCone {
  bool active = false;
  double distanceAlongAntiSunM = 0;
  double perpendicularOffsetM = 0;
  double penumbraRadiusM = 0;
  double umbraRadiusM = 0;
  double penumbraCoverage = 0;  // 0..1, subtle dusky shading
  double umbraCoverage = 0;     // 0..1, deep red eclipse
  double hOverUmbra = 0;
  double umbraOverMoon = 0;
};
ShadowCone lunarShadow(Vec3 moonPositionM, Vec3 sunDirUnit, double planetRadiusM, double moonRadiusM,
                       double sunRadiusM, double sunDistanceM);

// Solar eclipse from an eye on or near the planet: total vs annular vs partial.
struct SolarEclipse {
  double angularSeparationRad = 0;
  double moonAngularRadiusRad = 0;
  double sunAngularRadiusRad = 0;
  double coverage = 0;       // fraction of the sun's disc covered
  double totalFactor = 0;    // smooth 0..1, full when the moon covers the sun
  double annularFactor = 0;  // smooth 0..1, full when the moon sits inside the sun
  bool total = false;
  bool annular = false;
};
SolarEclipse solarEclipse(Vec3 eyePositionM, Vec3 moonPositionM, Vec3 sunDirUnit, double moonRadiusM,
                          double sunRadiusM, double sunDistanceM);

// Real Solar System values used by the eclipse helpers. The Moon's angular radius crosses the
// Sun's between perigee and apogee, so both total and annular eclipses are physically possible.
constexpr double kAuM = 149597870700.0;             // IAU 2012 astronomical unit
constexpr double kSunRadiusM = 6.9634e8;
constexpr double kSunDistanceM = kAuM;
constexpr double kEarthRadiusM = 6378137.0;
constexpr double kMoonRadiusM = 1737400.0;
constexpr double kMoonSemiMajorAxisM = 384400000.0;
constexpr double kMoonEccentricity = 0.0549;
constexpr double kMoonInclinationRad = 5.145 * DEG;
constexpr double kMoonSiderealPeriodS = 2360591.5;

}  // namespace sandbox::ephemeris
