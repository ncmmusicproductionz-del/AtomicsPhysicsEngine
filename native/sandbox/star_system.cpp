#include "star_system.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace sandbox::astro {
namespace {

inline double wrapTwoPi(double x) {
  const double t = std::fmod(x, 2.0 * PI);
  return t < 0.0 ? t + 2.0 * PI : t;
}

inline Vec3d rotateOrbit(Vec3d v, double omega, double inclination, double node) {
  const double cw = std::cos(omega), sw = std::sin(omega);
  const double x1 = v.x * cw - v.y * sw, y1 = v.x * sw + v.y * cw, z1 = v.z;
  const double ci = std::cos(inclination), si = std::sin(inclination);
  const double x2 = x1, y2 = y1 * ci - z1 * si, z2 = y1 * si + z1 * ci;
  const double cO = std::cos(node), sO = std::sin(node);
  return { x2 * cO - y2 * sO, x2 * sO + y2 * cO, z2 };
}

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

double meanMotionRadS(double parentMassKg, double bodyMassKg, double semiMajorAxisM) {
  if (!(parentMassKg + bodyMassKg > 0.0) || !(semiMajorAxisM > 0.0)) return 0.0;
  return std::sqrt(G * (parentMassKg + bodyMassKg) / (semiMajorAxisM * semiMajorAxisM * semiMajorAxisM));
}

double keplerPeriodS(double parentMassKg, double bodyMassKg, double semiMajorAxisM) {
  const double n = meanMotionRadS(parentMassKg, bodyMassKg, semiMajorAxisM);
  return n > 0.0 ? 2.0 * PI / n : 0.0;
}

double stefanBoltzmannLuminosityW(double radiusM, double effectiveTemperatureK) {
  if (!(radiusM > 0.0) || !(effectiveTemperatureK > 0.0)) return 0.0;
  const double r2 = radiusM * radiusM;
  const double t = effectiveTemperatureK;
  const double t2 = t * t;
  return 4.0 * PI * r2 * SIGMA_SB * t2 * t2;
}

double hillRadiusM(double semiMajorAxisM, double eccentricity, double bodyMassKg, double parentMassKg) {
  if (!(semiMajorAxisM > 0.0) || !(bodyMassKg > 0.0) || !(parentMassKg > 0.0)) return 0.0;
  const double q = semiMajorAxisM * (1.0 - std::clamp(eccentricity, 0.0, 0.999999));
  return q * std::cbrt(bodyMassKg / (3.0 * parentMassKg));
}

double rocheLimitM(double primaryRadiusM, double primaryMassKg, double satelliteRadiusM, double satelliteMassKg) {
  if (!(primaryRadiusM > 0.0) || !(primaryMassKg > 0.0) || !(satelliteRadiusM > 0.0) || !(satelliteMassKg > 0.0))
    return 0.0;
  return 2.44 * satelliteRadiusM * std::cbrt(primaryMassKg / satelliteMassKg);
}

namespace {
double ringRocheLimitM(double primaryRadiusM, double primaryMassKg) {
  if (!(primaryRadiusM > 0.0) || !(primaryMassKg > 0.0)) return 0.0;
  const double volume = 4.0 / 3.0 * PI * primaryRadiusM * primaryRadiusM * primaryRadiusM;
  const double density = primaryMassKg / std::max(volume, 1e-300);
  return 2.44 * primaryRadiusM * std::cbrt(density / 1000.0);
}
}  // namespace

double lightTravelTimeS(double distanceM) { return distanceM > 0.0 ? distanceM / C : 0.0; }

OrbitSolution keplerOrbit(const OrbitElements& orbit, double muM3S2, double secondsSinceEpoch) {
  OrbitSolution out;
  const double a = orbit.semiMajorAxisM;
  const double e = std::clamp(orbit.eccentricity, 0.0, 0.95);
  if (!(a > 0.0) || !(muM3S2 > 0.0)) return out;
  const double n = std::sqrt(muM3S2 / (a * a * a));
  out.meanAnomalyRad = wrapTwoPi(orbit.meanAnomalyAtEpochRad + n * secondsSinceEpoch);
  double E = e < 0.8 ? out.meanAnomalyRad : PI;
  for (int i = 0; i < 6; ++i) {
    const double f = E - e * std::sin(E) - out.meanAnomalyRad;
    const double fp = 1.0 - e * std::cos(E);
    if (std::fabs(fp) < 1e-14) break;
    E -= f / fp;
  }
  out.eccentricAnomalyRad = E;
  const double cosE = std::cos(E), sinE = std::sin(E);
  const double sqrt1me2 = std::sqrt(std::max(0.0, 1.0 - e * e));
  out.radiusM = a * (1.0 - e * cosE);
  out.trueAnomalyRad = std::atan2(sqrt1me2 * sinE, cosE - e);
  const Vec3d orb{ a * (cosE - e), a * sqrt1me2 * sinE, 0.0 };
  out.relativeM = rotateOrbit(orb, orbit.argumentOfPeriapsisRad, orbit.inclinationRad, orbit.longitudeAscendingNodeRad);
  const double Edot = n / (1.0 - e * cosE);
  const Vec3d velOrb{ -a * sinE * Edot, a * sqrt1me2 * cosE * Edot, 0.0 };
  out.velocityMps = rotateOrbit(velOrb, orbit.argumentOfPeriapsisRad, orbit.inclinationRad, orbit.longitudeAscendingNodeRad);
  return out;
}

Rgb blackbodyRgb(double effectiveTemperatureK) {
  const double T = std::max(effectiveTemperatureK, 1.0);
  auto radiance = [&](double nm) {
    const double lambda = nm * 1e-9;
    const double x = 6.62607015e-34 * C / (lambda * 1.380649e-23 * T);
    const double de = std::expm1(std::min(x, 700.0));
    if (!(de > 0.0) || !std::isfinite(de)) return 0.0;
    const double l5 = lambda * lambda * lambda * lambda * lambda;
    return 1.0 / (l5 * de);
  };
  Rgb out{ radiance(650.0), radiance(550.0), radiance(450.0) };
  const double m = std::max(out.r, std::max(out.g, out.b));
  if (m > 0.0 && std::isfinite(m)) {
    out.r /= m;
    out.g /= m;
    out.b /= m;
  } else {
    out = { 1.0, 1.0, 1.0 };
  }
  return out;
}

InterstellarCoord interstellarFromPosition(Vec3d barycentricM) {
  InterstellarCoord out;
  const double cx = std::floor(barycentricM.x / INTERSTELLAR_CELL_M);
  const double cy = std::floor(barycentricM.y / INTERSTELLAR_CELL_M);
  const double cz = std::floor(barycentricM.z / INTERSTELLAR_CELL_M);
  out.cellX = static_cast<int64_t>(cx);
  out.cellY = static_cast<int64_t>(cy);
  out.cellZ = static_cast<int64_t>(cz);
  out.localOffsetM = { barycentricM.x - cx * INTERSTELLAR_CELL_M, barycentricM.y - cy * INTERSTELLAR_CELL_M,
                       barycentricM.z - cz * INTERSTELLAR_CELL_M };
  return out;
}

Vec3d interstellarBarycentric(const InterstellarCoord& coord) {
  return { static_cast<double>(coord.cellX) * INTERSTELLAR_CELL_M + coord.localOffsetM.x,
           static_cast<double>(coord.cellY) * INTERSTELLAR_CELL_M + coord.localOffsetM.y,
           static_cast<double>(coord.cellZ) * INTERSTELLAR_CELL_M + coord.localOffsetM.z };
}

Vec3d interstellarRelativeM(const InterstellarCoord& a, const InterstellarCoord& b) {
  return { static_cast<double>(a.cellX - b.cellX) * INTERSTELLAR_CELL_M + (a.localOffsetM.x - b.localOffsetM.x),
           static_cast<double>(a.cellY - b.cellY) * INTERSTELLAR_CELL_M + (a.localOffsetM.y - b.localOffsetM.y),
           static_cast<double>(a.cellZ - b.cellZ) * INTERSTELLAR_CELL_M + (a.localOffsetM.z - b.localOffsetM.z) };
}

int StarSystem::addStar(const std::string& bodyName, double massKg, double radiusM, double teffK, int parent,
                        const OrbitElements& orbit) {
  if (!(massKg > 0.0) || !(radiusM > 0.0) || !(teffK > 0.0) || !std::isfinite(massKg) || !std::isfinite(radiusM) ||
      !std::isfinite(teffK))
    return -1;
  BodySpec b;
  b.name = bodyName;
  b.kind = Kind::Star;
  b.parent = parent;
  b.massKg = massKg;
  b.radiusM = radiusM;
  b.teffK = teffK;
  b.luminosityW = stefanBoltzmannLuminosityW(radiusM, teffK);
  b.albedo = 0.0;
  b.orbit = orbit;
  bodies.push_back(b);
  return static_cast<int>(bodies.size()) - 1;
}

int StarSystem::addBinaryStar(int first, int second, const OrbitElements& relativeOrbit) {
  if (first < 0 || second < 0 || first >= static_cast<int>(bodies.size()) || second >= static_cast<int>(bodies.size()))
    return -1;
  if (first == second) return -1;
  binaries.push_back({ first, second, relativeOrbit });
  return static_cast<int>(binaries.size()) - 1;
}

int StarSystem::addPlanet(int parentStar, const std::string& bodyName, double massKg, double radiusM,
                         const OrbitElements& orbit, double albedo, double atmosphereTopM) {
  if (parentStar < 0 || parentStar >= static_cast<int>(bodies.size()) || !(massKg > 0.0) || !(radiusM > 0.0) ||
      !std::isfinite(massKg) || !std::isfinite(radiusM))
    return -1;
  BodySpec b;
  b.name = bodyName;
  b.kind = Kind::Planet;
  b.parent = parentStar;
  b.massKg = massKg;
  b.radiusM = radiusM;
  b.albedo = albedo;
  b.atmosphereTopM = atmosphereTopM;
  b.orbit = orbit;
  bodies.push_back(b);
  return static_cast<int>(bodies.size()) - 1;
}

int StarSystem::addMoon(int parent, const std::string& bodyName, double massKg, double radiusM, const OrbitElements& orbit) {
  if (parent < 0 || parent >= static_cast<int>(bodies.size()) || !(massKg > 0.0) || !(radiusM > 0.0) ||
      !std::isfinite(massKg) || !std::isfinite(radiusM))
    return -1;
  BodySpec b;
  b.name = bodyName;
  b.kind = Kind::Moon;
  b.parent = parent;
  b.massKg = massKg;
  b.radiusM = radiusM;
  b.albedo = 0.25;
  b.orbit = orbit;
  bodies.push_back(b);
  return static_cast<int>(bodies.size()) - 1;
}

int StarSystem::addRing(int parent, const std::string& bodyName, double innerM, double outerM) {
  if (parent < 0 || parent >= static_cast<int>(bodies.size()) || !(innerM > 0.0) || !(outerM > innerM) ||
      !std::isfinite(innerM) || !std::isfinite(outerM))
    return -1;
  BodySpec b;
  b.name = bodyName;
  b.kind = Kind::Ring;
  b.parent = parent;
  b.radiusM = std::max(0.0, outerM);
  b.ringOuterM = std::max(innerM, outerM);
  b.orbit.semiMajorAxisM = innerM;
  bodies.push_back(b);
  return static_cast<int>(bodies.size()) - 1;
}

double StarSystem::totalMassKg() const {
  double m = 0.0;
  for (const BodySpec& b : bodies)
    if (b.kind != Kind::Ring) m += std::max(0.0, b.massKg);
  return m;
}

double StarSystem::luminosityW(int index) const {
  if (index < 0 || index >= static_cast<int>(bodies.size())) return 0.0;
  const BodySpec& b = bodies[static_cast<std::size_t>(index)];
  if (b.kind != Kind::Star) return 0.0;
  return b.luminosityW > 0.0 ? b.luminosityW : stefanBoltzmannLuminosityW(b.radiusM, b.teffK);
}

int StarSystem::binaryPartner(int index, int* pairIndex) const {
  for (int p = 0; p < static_cast<int>(binaries.size()); ++p) {
    const BinaryPair& bp = binaries[static_cast<std::size_t>(p)];
    if (bp.first == index) {
      if (pairIndex) *pairIndex = p;
      return bp.second;
    }
    if (bp.second == index) {
      if (pairIndex) *pairIndex = p;
      return bp.first;
    }
  }
  if (pairIndex) *pairIndex = -1;
  return -1;
}

Vec3d StarSystem::positionRecursive(int index, double t, int depth) const {
  if (index < 0 || index >= static_cast<int>(bodies.size()) || depth > 32) return {};
  const BodySpec& b = bodies[static_cast<std::size_t>(index)];
  int pairIndex = -1;
  const int partner = binaryPartner(index, &pairIndex);
  if (partner >= 0 && pairIndex >= 0) {
    const BinaryPair& pair = binaries[static_cast<std::size_t>(pairIndex)];
    const BodySpec& a = bodies[static_cast<std::size_t>(pair.first)];
    const BodySpec& c = bodies[static_cast<std::size_t>(pair.second)];
    const double mt = std::max(1e-300, a.massKg + c.massKg);
    const OrbitSolution rel = keplerOrbit(pair.orbit, G * mt, t);
    const double factor = index == pair.first ? -c.massKg / mt : a.massKg / mt;
    return vmul(rel.relativeM, factor);
  }
  if (b.parent >= 0) {
    const BodySpec& p = bodies[static_cast<std::size_t>(b.parent)];
    const double mu = G * (std::max(0.0, p.massKg) + std::max(0.0, b.massKg));
    return vadd(positionRecursive(b.parent, t, depth + 1), keplerOrbit(b.orbit, mu, t).relativeM);
  }
  if (b.orbit.semiMajorAxisM > 0.0) {
    const double mt = std::max(1e-300, totalMassKg());
    return keplerOrbit(b.orbit, G * mt, t).relativeM;
  }
  return {};
}

Vec3d StarSystem::velocityMps(int index, double t) const { return velocityRecursive(index, t, 0); }

Vec3d StarSystem::velocityRecursive(int index, double t, int depth) const {
  if (index < 0 || index >= static_cast<int>(bodies.size()) || depth > 32) return {};
  const BodySpec& b = bodies[static_cast<std::size_t>(index)];
  int pairIndex = -1;
  const int partner = binaryPartner(index, &pairIndex);
  if (partner >= 0 && pairIndex >= 0) {
    const BinaryPair& pair = binaries[static_cast<std::size_t>(pairIndex)];
    const BodySpec& a = bodies[static_cast<std::size_t>(pair.first)];
    const BodySpec& c = bodies[static_cast<std::size_t>(pair.second)];
    const double mt = std::max(1e-300, a.massKg + c.massKg);
    const OrbitSolution rel = keplerOrbit(pair.orbit, G * mt, t);
    return vmul(rel.velocityMps, index == pair.first ? -c.massKg / mt : a.massKg / mt);
  }
  if (b.parent >= 0) {
    const BodySpec& p = bodies[static_cast<std::size_t>(b.parent)];
    const double mu = G * (std::max(0.0, p.massKg) + std::max(0.0, b.massKg));
    return vadd(velocityRecursive(b.parent, t, depth + 1), keplerOrbit(b.orbit, mu, t).velocityMps);
  }
  if (b.orbit.semiMajorAxisM > 0.0) {
    const double mt = std::max(1e-300, totalMassKg());
    return keplerOrbit(b.orbit, G * mt, t).velocityMps;
  }
  return {};
}

Vec3d StarSystem::positionM(int index, double t) const { return positionRecursive(index, t, 0); }

Vec3d StarSystem::barycentreM(double t) const {
  double m = 0.0;
  Vec3d sum{};
  for (int i = 0; i < static_cast<int>(bodies.size()); ++i) {
    const BodySpec& b = bodies[static_cast<std::size_t>(i)];
    if (b.kind == Kind::Ring) continue;
    const double w = std::max(0.0, b.massKg);
    m += w;
    sum = vadd(sum, vmul(positionM(i, t), w));
  }
  return m > 0.0 ? vdiv(sum, m) : Vec3d{};
}

double StarSystem::hillRadiusM(int index) const {
  if (index < 0 || index >= static_cast<int>(bodies.size())) return 0.0;
  const BodySpec& b = bodies[static_cast<std::size_t>(index)];
  if (b.parent < 0) return 0.0;
  const BodySpec& p = bodies[static_cast<std::size_t>(b.parent)];
  const double a = b.kind == Kind::Ring ? b.ringOuterM : b.orbit.semiMajorAxisM;
  return astro::hillRadiusM(a, b.orbit.eccentricity, b.massKg, p.massKg);
}

double StarSystem::rocheLimitM(int primary, int satellite) const {
  if (primary < 0 || satellite < 0 || primary >= static_cast<int>(bodies.size()) || satellite >= static_cast<int>(bodies.size()))
    return 0.0;
  const BodySpec& p = bodies[static_cast<std::size_t>(primary)];
  const BodySpec& s = bodies[static_cast<std::size_t>(satellite)];
  return astro::rocheLimitM(p.radiusM, p.massKg, s.radiusM, s.massKg);
}

bool StarSystem::sanitizeOrbits() {
  bool changed = false;
  for (int p = 0; p < static_cast<int>(binaries.size()); ++p) {
    BinaryPair& pair = binaries[static_cast<std::size_t>(p)];
    if (pair.first < 0 || pair.second < 0 || pair.first >= static_cast<int>(bodies.size()) ||
        pair.second >= static_cast<int>(bodies.size()))
      continue;
    const BodySpec& a = bodies[static_cast<std::size_t>(pair.first)];
    const BodySpec& b = bodies[static_cast<std::size_t>(pair.second)];
    const double roche = std::max(astro::rocheLimitM(a.radiusM, a.massKg, b.radiusM, b.massKg),
                                 astro::rocheLimitM(b.radiusM, b.massKg, a.radiusM, a.massKg));
    const double minimum = std::max({ a.radiusM + b.radiusM, roche * 1.05 });
    if (pair.orbit.semiMajorAxisM < minimum) {
      pair.orbit.semiMajorAxisM = minimum;
      changed = true;
    }
  }
  for (int i = 0; i < static_cast<int>(bodies.size()); ++i) {
    BodySpec& b = bodies[static_cast<std::size_t>(i)];
    if (b.kind == Kind::Star || b.parent < 0 || b.parent >= static_cast<int>(bodies.size())) continue;
    const BodySpec& p = bodies[static_cast<std::size_t>(b.parent)];
    if (b.kind == Kind::Ring) {
      const double roche = ringRocheLimitM(p.radiusM, p.massKg);
      const double minInner = std::max(p.radiusM * 1.2, roche * 1.05);
      if (b.orbit.semiMajorAxisM < minInner) {
        b.orbit.semiMajorAxisM = minInner;
        changed = true;
      }
      if (b.ringOuterM <= b.orbit.semiMajorAxisM) {
        b.ringOuterM = b.orbit.semiMajorAxisM * 1.2;
        b.radiusM = b.ringOuterM;
        changed = true;
      }
      continue;
    }
    const double roche = astro::rocheLimitM(p.radiusM, p.massKg, b.radiusM, b.massKg);
    double minimum = std::max(p.radiusM * 1.05, roche * 1.05);
    if (p.kind == Kind::Star) minimum = std::max(minimum, p.radiusM + b.radiusM);
    if (b.orbit.semiMajorAxisM < minimum) {
      b.orbit.semiMajorAxisM = minimum;
      changed = true;
    }
    if (b.parent >= 0 && p.kind != Kind::Star) {
      const double hill = hillRadiusM(b.parent);
      const double maximum = 0.5 * hill;
      if (maximum > minimum && b.orbit.semiMajorAxisM > maximum) {
        b.orbit.semiMajorAxisM = maximum;
        changed = true;
      }
    }
  }
  return changed;
}

bool StarSystem::orbitsValid() const {
  for (int p = 0; p < static_cast<int>(binaries.size()); ++p) {
    const BinaryPair& pair = binaries[static_cast<std::size_t>(p)];
    if (pair.first < 0 || pair.second < 0 || pair.first >= static_cast<int>(bodies.size()) ||
        pair.second >= static_cast<int>(bodies.size()))
      continue;
    const BodySpec& a = bodies[static_cast<std::size_t>(pair.first)];
    const BodySpec& b = bodies[static_cast<std::size_t>(pair.second)];
    const double roche = std::max(astro::rocheLimitM(a.radiusM, a.massKg, b.radiusM, b.massKg),
                                 astro::rocheLimitM(b.radiusM, b.massKg, a.radiusM, a.massKg));
    if (!(pair.orbit.semiMajorAxisM > std::max(a.radiusM + b.radiusM, roche))) return false;
  }
  for (int i = 0; i < static_cast<int>(bodies.size()); ++i) {
    const BodySpec& b = bodies[static_cast<std::size_t>(i)];
    if (b.kind == Kind::Star || b.parent < 0 || b.parent >= static_cast<int>(bodies.size())) continue;
    const BodySpec& p = bodies[static_cast<std::size_t>(b.parent)];
    if (b.kind == Kind::Ring) {
      const double roche = ringRocheLimitM(p.radiusM, p.massKg);
      if (!(b.orbit.semiMajorAxisM > p.radiusM) || !(b.ringOuterM > b.orbit.semiMajorAxisM)) return false;
      if (!(b.orbit.semiMajorAxisM > roche)) return false;
      continue;
    }
    const double roche = astro::rocheLimitM(p.radiusM, p.massKg, b.radiusM, b.massKg);
    if (!(b.orbit.semiMajorAxisM > p.radiusM) || !(b.orbit.semiMajorAxisM > roche)) return false;
  }
  return true;
}

std::vector<BodyState> StarSystem::states(double tS) const {
  std::vector<BodyState> out;
  out.reserve(bodies.size());
  for (int i = 0; i < static_cast<int>(bodies.size()); ++i) {
    const BodySpec& b = bodies[static_cast<std::size_t>(i)];
    BodyState s;
    s.index = i;
    s.kind = b.kind;
    s.barycentricM = positionM(i, tS);
    s.emittedPositionM = s.barycentricM;
    s.velocityMps = velocityMps(i, tS);
    s.massKg = b.massKg;
    s.radiusM = b.radiusM;
    s.teffK = b.teffK;
    s.luminosityW = luminosityW(i);
    s.albedo = b.albedo;
    s.color = b.kind == Kind::Star ? blackbodyRgb(b.teffK) : Rgb{ 1.0, 1.0, 1.0 };
    s.emissionTimeS = tS;
    s.valid = true;
    out.push_back(s);
  }
  return out;
}

BodyState StarSystem::apparentState(int index, Vec3d observerBarycentricM, double tObsS) const {
  BodyState s;
  if (index < 0 || index >= static_cast<int>(bodies.size())) return s;
  const BodySpec& b = bodies[static_cast<std::size_t>(index)];
  s.index = index;
  s.kind = b.kind;
  s.barycentricM = positionM(index, tObsS);
  s.velocityMps = velocityMps(index, tObsS);
  s.massKg = b.massKg;
  s.radiusM = b.radiusM;
  s.teffK = b.teffK;
  s.luminosityW = luminosityW(index);
  s.albedo = b.albedo;
  s.color = b.kind == Kind::Star ? blackbodyRgb(b.teffK) : Rgb{ 1.0, 1.0, 1.0 };

  // Retarded emission time: solve d = |r_body(t_obs - d / c) - r_obs| by fixed-point iteration.
  double tEmit = tObsS;
  Vec3d emitted = s.barycentricM;
  double d = vlen(vsub(emitted, observerBarycentricM));
  for (int iter = 0; iter < 8; ++iter) {
    tEmit = tObsS - d / C;
    emitted = positionM(index, tEmit);
    const double next = vlen(vsub(emitted, observerBarycentricM));
    const double err = std::fabs(next - d);
    d = next;
    if (err <= 1e-4) break;
  }
  if (!(d > 0.0) || !std::isfinite(d)) d = 0.0;
  s.emittedPositionM = emitted;
  s.emissionTimeS = tEmit;
  s.lightDelayS = d / C;
  s.distanceM = d;
  s.apparentDirection = d > 0.0 ? vdiv(vsub(emitted, observerBarycentricM), d) : Vec3d{};
  if (d > 0.0) {
    s.angularRadiusRad = std::asin(std::clamp(s.radiusM / d, 0.0, 1.0));
    s.apparentFluxWm2 = s.luminosityW / (4.0 * PI * d * d);
  }
  s.valid = true;
  return s;
}

std::vector<BodyState> StarSystem::apparentStates(Vec3d observerBarycentricM, double tObsS,
                                                  const std::vector<BackgroundStar>& background) const {
  std::vector<BodyState> out;
  out.reserve(bodies.size() + background.size());
  for (int i = 0; i < static_cast<int>(bodies.size()); ++i) out.push_back(apparentState(i, observerBarycentricM, tObsS));
  for (const BackgroundStar& bg : background) {
    BodyState s;
    s.kind = Kind::Star;
    s.barycentricM = bg.barycentricM;
    s.emittedPositionM = bg.barycentricM;
    const double d = vlen(vsub(bg.barycentricM, observerBarycentricM));
    s.distanceM = d;
    s.lightDelayS = lightTravelTimeS(d);
    s.emissionTimeS = tObsS - s.lightDelayS;
    s.radiusM = bg.radiusM;
    s.teffK = bg.teffK;
    s.luminosityW = bg.luminosityW;
    s.apparentDirection = d > 0.0 ? vdiv(vsub(bg.barycentricM, observerBarycentricM), d) : Vec3d{};
    if (d > 0.0) {
      s.angularRadiusRad = std::asin(std::clamp(s.radiusM / d, 0.0, 1.0));
      s.apparentFluxWm2 = bg.luminosityW / (4.0 * PI * d * d);
    }
    s.color = blackbodyRgb(bg.teffK);
    s.valid = true;
    out.push_back(s);
  }
  return out;
}

double StarSystem::totalStarFluxWm2(Vec3d observerBarycentricM, double tObsS,
                                    const std::vector<BackgroundStar>& background) const {
  double total = 0.0;
  const auto list = apparentStates(observerBarycentricM, tObsS, background);
  for (const BodyState& s : list)
    if (s.kind == Kind::Star && s.valid && std::isfinite(s.apparentFluxWm2)) total += s.apparentFluxWm2;
  return total;
}

std::vector<Eclipse> StarSystem::eclipses(Vec3d observerBarycentricM, double tObsS) const {
  std::vector<Eclipse> out;
  const int n = static_cast<int>(bodies.size());
  for (int i = 0; i < n; ++i) {
    if (bodies[static_cast<std::size_t>(i)].kind != Kind::Star) continue;
    const BodyState star = apparentState(i, observerBarycentricM, tObsS);
    if (!(star.distanceM > 0.0)) continue;
    const double rs = std::asin(std::clamp(star.radiusM / star.distanceM, 0.0, 1.0));
    if (!(rs > 0.0)) continue;
    for (int j = 0; j < n; ++j) {
      if (j == i) continue;
      const Kind k = bodies[static_cast<std::size_t>(j)].kind;
      if (k == Kind::Ring) continue;
      const BodyState occ = apparentState(j, observerBarycentricM, tObsS);
      if (!(occ.distanceM > 0.0) || occ.distanceM >= star.distanceM) continue;
      const double ro = std::asin(std::clamp(occ.radiusM / occ.distanceM, 0.0, 1.0));
      if (!(ro > 0.0)) continue;
      const double sep = std::acos(std::clamp(vdot(star.apparentDirection, occ.apparentDirection), -1.0, 1.0));
      if (sep >= rs + ro) continue;
      const double cover = circleOverlapArea(rs, ro, sep) / (PI * rs * rs);
      Eclipse e;
      e.star = i;
      e.occluder = j;
      e.coverage = std::clamp(cover, 0.0, 1.0);
      e.umbra = (ro >= rs && sep <= ro - rs) ? 1.0 : 0.0;
      e.penumbra = e.coverage;
      if (e.coverage > 1e-12) out.push_back(e);
    }
  }
  return out;
}

MediumSample StarSystem::mediumAt(Vec3d observerBarycentricM, double tObsS, double tauDust) const {
  MediumSample out;
  // Explicit dust or nebula extinction is the only extinction allowed in vacuum.
  const double dust = std::isfinite(tauDust) && tauDust > 0.0 ? tauDust : 0.0;
  bool inAtmo = false;
  double density = 0.0;
  for (int i = 0; i < static_cast<int>(bodies.size()); ++i) {
    const BodySpec& b = bodies[static_cast<std::size_t>(i)];
    if (b.atmosphereTopM <= 0.0 || b.kind == Kind::Star || b.kind == Kind::Ring) continue;
    const double r = vlen(vsub(observerBarycentricM, positionM(i, tObsS)));
    const double top = b.radiusM + b.atmosphereTopM;
    if (r <= top) {
      inAtmo = true;
      const double h = std::max(1000.0, b.atmosphereTopM * 0.15);
      density = std::max(density, std::exp(-std::max(0.0, r - b.radiusM) / h));
    }
  }
  out.inAtmosphere = inAtmo;
  if (!inAtmo) {
    // Empty space: no Rayleigh/Mie, fog, aerodynamic drag or sound. Dust is explicit only.
    out.rayleigh = out.mie = out.distanceFog = out.dragDensity = out.soundSpeedMps = 0.0;
    out.extinctionTau = dust;
    return out;
  }
  out.rayleigh = 1.0e-5 * density;
  out.mie = 2.0e-6 * density;
  out.distanceFog = 1.0 - std::exp(-std::max(0.0, dust + 1.0e-5 * density));
  out.extinctionTau = dust + 1.0e-5 * density;
  out.dragDensity = 1.225 * density;
  out.soundSpeedMps = 340.0 * std::sqrt(std::max(0.0, density));
  return out;
}

}  // namespace sandbox::astro
