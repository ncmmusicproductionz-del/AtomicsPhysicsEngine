#include "ephemeris.h"

#include <algorithm>
#include <cmath>

namespace sandbox::ephemeris {

namespace {
double wrapTwoPi(double x) {
  const double t = std::fmod(x, 2.0 * PI);
  return t < 0.0 ? t + 2.0 * PI : t;
}

double clamp01(double x) { return std::clamp(x, 0.0, 1.0); }

// Area of overlap of two circles with radii r1, r2 and centre distance d.
double circleOverlapArea(double r1, double r2, double d) {
  if (r1 <= 0.0 || r2 <= 0.0) return 0.0;
  if (d >= r1 + r2) return 0.0;
  if (d <= std::fabs(r1 - r2)) return PI * std::min(r1, r2) * std::min(r1, r2);
  const double a1 = std::acos(std::clamp((d * d + r1 * r1 - r2 * r2) / (2.0 * d * r1), -1.0, 1.0));
  const double a2 = std::acos(std::clamp((d * d + r2 * r2 - r1 * r1) / (2.0 * d * r2), -1.0, 1.0));
  const double t = std::sqrt(std::max(0.0, (-d + r1 + r2) * (d + r1 - r2) * (d - r1 + r2) * (d + r1 + r2)));
  return r1 * r1 * a1 + r2 * r2 * a2 - 0.5 * t;
}
}  // namespace

double solveKepler(double meanAnomalyRad, double eccentricity, int steps) {
  const double e = std::clamp(eccentricity, 0.0, 0.95);
  const double m = wrapTwoPi(meanAnomalyRad);
  double E = e < 0.8 ? m : PI;
  for (int i = 0; i < std::max(1, steps); i++) {
    const double f = E - e * std::sin(E) - m;
    const double fp = 1.0 - e * std::cos(E);
    if (std::fabs(fp) < 1e-12) break;
    E -= f / fp;
  }
  return E;
}

OrbitState orbitState(const KeplerOrbit& orbit, double tS) {
  OrbitState out;
  const double a = orbit.semiMajorAxisM;
  const double e = std::clamp(orbit.eccentricity, 0.0, 0.95);
  const double period = std::fabs(orbit.periodS) > 1e-9 ? orbit.periodS : 1.0;
  out.meanAnomalyRad = wrapTwoPi(orbit.meanAnomalyAtEpochRad + 2.0 * PI * tS / period);
  out.eccentricAnomalyRad = solveKepler(out.meanAnomalyRad, e, 3);
  const double E = out.eccentricAnomalyRad;
  const double cosE = std::cos(E), sinE = std::sin(E);
  const double root = std::sqrt(std::max(0.0, 1.0 - e * e));
  out.trueAnomalyRad = std::atan2(root * sinE, cosE - e);
  out.radiusM = a * (1.0 - e * cosE);
  const double u = orbit.argumentOfPeriapsisRad + out.trueAnomalyRad;
  const double Omega = orbit.ascendingNodeRad + orbit.nodePrecessionRadPerS * tS;
  const double cO = std::cos(Omega), sO = std::sin(Omega);
  const double cU = std::cos(u), sU = std::sin(u);
  const double ci = std::cos(orbit.inclinationRad), si = std::sin(orbit.inclinationRad);

  // Ascending node and the perpendicular in-plane axis (reference-plane normal +Y).
  const Vec3 node{ cO, 0.0, -sO };
  const Vec3 side{ -sO, 0.0, -cO };
  const Vec3 q = side * ci + Vec3{ 0.0, 1.0, 0.0 } * si;
  out.positionM = (node * cU + q * sU) * out.radiusM;

  // Velocity from the two-dimensional position derivatives in the orbital frame.
  const double n = 2.0 * PI / period;
  const double Edot = n / (1.0 - e * cosE);
  const double nuDot = root * Edot / (1.0 - e * cosE);
  const double rDot = a * e * sinE * Edot;
  out.velocityMps = (node * (cU * rDot - sU * out.radiusM * nuDot) + q * (sU * rDot + cU * out.radiusM * nuDot));
  return out;
}

KeplerOrbit moonOrbit(double semiMajorAxisM, double periodS, double nodePrecessionRadPerS) {
  KeplerOrbit o;
  o.semiMajorAxisM = semiMajorAxisM;
  o.eccentricity = kMoonEccentricity;
  o.inclinationRad = kMoonInclinationRad;
  o.periodS = periodS;
  o.nodePrecessionRadPerS = nodePrecessionRadPerS;
  return o;
}

PhaseState moonPhase(Vec3 planetToSunUnit, Vec3 planetToMoonUnit) {
  const Vec3 s = unit(planetToSunUnit), m = unit(planetToMoonUnit);
  PhaseState out;
  out.cosPhase = std::clamp(-dot(s, m), -1.0, 1.0);
  out.illuminatedFraction = 0.5 * (1.0 + out.cosPhase);
  out.planetSunlitFromMoon = 0.5 * (1.0 + std::clamp(dot(s, m), -1.0, 1.0));
  return out;
}

ShadowCone lunarShadow(Vec3 moonPositionM, Vec3 sunDirUnit, double planetRadiusM, double moonRadiusM,
                       double sunRadiusM, double sunDistanceM) {
  ShadowCone out;
  const Vec3 s = unit(sunDirUnit);
  const double d = -dot(moonPositionM, s);
  if (d <= 0.0 || planetRadiusM <= 0.0 || sunDistanceM <= 0.0) return out;
  const double slopeU = (sunRadiusM - planetRadiusM) / sunDistanceM;
  const double slopeP = (sunRadiusM + planetRadiusM) / sunDistanceM;
  out.active = true;
  out.distanceAlongAntiSunM = d;
  out.perpendicularOffsetM = length(moonPositionM + s * d);
  out.umbraRadiusM = planetRadiusM - d * slopeU;
  out.penumbraRadiusM = planetRadiusM + d * slopeP;
  const double h = out.perpendicularOffsetM;
  const double rm = std::max(moonRadiusM, 1e-9);
  out.penumbraCoverage = clamp01((out.penumbraRadiusM + rm - h) / (2.0 * rm));
  out.umbraCoverage = out.umbraRadiusM > 0.0 ? clamp01((out.umbraRadiusM + rm - h) / (2.0 * rm)) : 0.0;
  out.hOverUmbra = h / std::max(out.umbraRadiusM, 1.0);
  out.umbraOverMoon = out.umbraRadiusM / rm;
  return out;
}

SolarEclipse solarEclipse(Vec3 eyePositionM, Vec3 moonPositionM, Vec3 sunDirUnit, double moonRadiusM,
                          double sunRadiusM, double sunDistanceM) {
  SolarEclipse out;
  const Vec3 sun = unit(sunDirUnit);
  const Vec3 toMoon = moonPositionM - eyePositionM;
  const Vec3 toSun = sun * (sunDistanceM - dot(eyePositionM, sun));
  const double dm = length(toMoon), ds = length(toSun);
  if (dm <= moonRadiusM || ds <= sunRadiusM) return out;
  out.moonAngularRadiusRad = std::asin(std::clamp(moonRadiusM / dm, -1.0, 1.0));
  out.sunAngularRadiusRad = std::asin(std::clamp(sunRadiusM / ds, -1.0, 1.0));
  out.angularSeparationRad = std::acos(std::clamp(dot(unit(toMoon), unit(toSun)), -1.0, 1.0));

  const double am = out.moonAngularRadiusRad, as = out.sunAngularRadiusRad, sep = out.angularSeparationRad;
  if (am <= 0.0 || as <= 0.0 || sep >= am + as) return out;

  const double coverArea = circleOverlapArea(am, as, sep);
  out.coverage = clamp01(coverArea / (PI * as * as));
  out.total = am >= as && sep < am - as;
  out.annular = as > am && sep < as - am;
  const double edge = std::max(1e-6, 0.02 * as);
  if (am > as) out.totalFactor = clamp01((am - as - sep) / edge);
  if (as > am) out.annularFactor = clamp01((as - am - sep) / edge);
  return out;
}

}  // namespace sandbox::ephemeris
