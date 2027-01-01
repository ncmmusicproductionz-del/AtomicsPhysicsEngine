#include "atmosphere.h"

#include <algorithm>
#include <cmath>

namespace sandbox {
namespace {

constexpr double Pi = 3.14159265358979323846;

double finiteOr(double v, double fallback) { return std::isfinite(v) ? v : fallback; }
double positiveOr(double v, double fallback) { return std::isfinite(v) && v > 0.0 ? v : fallback; }

Vec3d expVec(const Vec3d& v) { return { std::exp(v.x), std::exp(v.y), std::exp(v.z) }; }
Vec3d mulVec(const Vec3d& a, const Vec3d& b) { return { a.x * b.x, a.y * b.y, a.z * b.z }; }
Vec3d addVec(const Vec3d& a, const Vec3d& b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }

// Ray-sphere interval. From outside, tEnter is the near root and tExit the far root; from inside, tEnter is 0.
RayShellInterval raySphereShell(double sphereRadius, const Vec3d& origin, const Vec3d& dir) {
  RayShellInterval out;
  const double r = std::max(sphereRadius, 1e-6);
  const double b = dot3(origin, dir);
  const double c = dot3(origin, origin) - r * r;
  const double disc = b * b - c;
  if (!(disc >= 0.0)) return out;
  const double q = std::sqrt(disc);
  if (c <= 0.0) {
    out.hit = true;
    out.tEnter = 0.0;
    out.tExit = -b + q;
    out.length = std::max(0.0, out.tExit);
    return out;
  }
  if (b >= 0.0) return out;
  const double t0 = -b - q;
  const double t1 = -b + q;
  if (t1 <= 0.0) return out;
  out.hit = true;
  out.tEnter = std::max(0.0, t0);
  out.tExit = t1;
  out.length = std::max(0.0, out.tExit - out.tEnter);
  return out;
}

double rayleighPhase(double mu) { return (3.0 / (16.0 * Pi)) * (1.0 + mu * mu); }

double miePhase(double mu, double g) {
  const double g2 = g * g;
  const double denom = std::max(1.0 + g2 - 2.0 * g * mu, 1e-6);
  return (3.0 / (8.0 * Pi)) * (1.0 - g2) * (1.0 + mu * mu) / ((2.0 + g2) * std::pow(denom, 1.5));
}

}  // namespace

AtmosphereModel atmosphereForRadius(double radiusM) {
  const double r = positiveOr(radiusM, 6371000.0);
  AtmosphereModel m;
  m.radiusM = r;
  // 600 km world: 12 km top, 1.6 km and 240 m scale heights (the existing look).
  // Earth: 100 km top, 8 km Rayleigh and 1.2 km Mie scale heights.
  m.topAltitudeM = std::clamp(0.02 * r, 12000.0, 100000.0);
  m.rayleighScaleHeightM = std::clamp((1600.0 / 600000.0) * r, 1600.0, 8000.0);
  m.mieScaleHeightM = std::clamp(0.0004 * r, 240.0, 1200.0);
  return m;
}

double atmosphereTopRadiusM(const AtmosphereModel& model) {
  return positiveOr(model.radiusM, 6371000.0) + std::max(0.0, finiteOr(model.topAltitudeM, 0.0));
}

RayShellInterval atmosphereRayInterval(const AtmosphereModel& model, const Vec3d& originM, const Vec3d& dir) {
  const double rTop = atmosphereTopRadiusM(model);
  const double rPlanet = positiveOr(model.radiusM, 6371000.0);
  RayShellInterval shell = raySphereShell(rTop, originM, dir);
  if (!shell.hit) return shell;
  if (dot3(originM, originM) > rPlanet * rPlanet) {
    const RayShellInterval ground = raySphereShell(rPlanet, originM, dir);
    if (ground.hit && ground.tEnter < shell.tExit) {
      shell.tExit = ground.tEnter;
      shell.length = std::max(0.0, shell.tExit - shell.tEnter);
    }
  }
  return shell;
}

double planetSurfaceDistanceM(const AtmosphereModel& model, const Vec3d& originM, const Vec3d& dir) {
  const double r = positiveOr(model.radiusM, 6371000.0);
  if (dot3(originM, originM) <= r * r) return 0.0;
  const RayShellInterval hit = raySphereShell(r, originM, dir);
  return hit.hit ? hit.tEnter : 1.0e30;
}

AtmosphereResult scatterAtmosphere(const AtmosphereModel& model, const Vec3d& originM, const Vec3d& dir,
                                   const Vec3d& sunDir, double maxDistanceM) {
  AtmosphereResult out;
  const double R = positiveOr(model.radiusM, 6371000.0);
  const double rTop = atmosphereTopRadiusM(model);
  const double hr = std::max(positiveOr(model.rayleighScaleHeightM, 8000.0), 1.0);
  const double hm = std::max(positiveOr(model.mieScaleHeightM, 1200.0), 1.0);
  const double mieScatter = std::max(0.0, finiteOr(model.mieScatterPerM, 2.1e-5));
  const double mieAbsorb = std::max(0.0, finiteOr(model.mieAbsorptionPerM, 4.4e-6));
  const Vec3d betaR{ std::max(0.0, finiteOr(model.rayleighScatterPerM.x, 5.8e-6)),
                     std::max(0.0, finiteOr(model.rayleighScatterPerM.y, 13.5e-6)),
                     std::max(0.0, finiteOr(model.rayleighScatterPerM.z, 33.1e-6)) };
  const Vec3d betaM{ mieScatter + mieAbsorb, mieScatter + mieAbsorb, mieScatter + mieAbsorb };
  const Vec3d sun = model.sunColor;
  const Vec3d D = normalize3(dir);
  const Vec3d S = normalize3(sunDir);
  const double originR = length3(originM);
  out.fromVacuum = originR > rTop;

  const RayShellInterval interval = atmosphereRayInterval(model, originM, D);
  const double maxDist = positiveOr(maxDistanceM, 1.0e12);
  if (!interval.hit || interval.length <= 0.0) return out;

  const int steps = std::clamp(model.steps, 1, 256);
  const double t0 = interval.tEnter;
  const double t1 = std::min(interval.tExit, maxDist);
  const double L = t1 - t0;
  if (!(L > 0.0)) return out;
  out.throughAtmosphere = true;

  const double dt = L / static_cast<double>(steps);
  Vec3d transmittance{ 1, 1, 1 };
  Vec3d sum{ 0, 0, 0 };
  double tauR = 0.0, tauM = 0.0;
  const double mu = dot3(D, S);
  const double pr = rayleighPhase(mu);
  const double pm = miePhase(mu, std::clamp(finiteOr(model.mieG, 0.76), -0.999, 0.999));

  for (int i = 0; i < steps; i++) {
    const double t = t0 + (static_cast<double>(i) + 0.5) * dt;
    const Vec3d p = originM + D * t;
    const double radius = std::max(length3(p), 1e-6);
    const double h = std::max(0.0, radius - R);
    const double densityR = std::exp(-h / hr);
    const double densityM = std::exp(-h / hm);
    const Vec3d ext{ betaR.x * densityR + betaM.x * densityM, betaR.y * densityR + betaM.y * densityM,
                     betaR.z * densityR + betaM.z * densityM };
    const Vec3d stepTau = ext * dt;
    tauR += densityR * dt;
    tauM += densityM * dt;

    // Sun transmittance from this sample to the top of the atmosphere; planet shadow blocks the sun.
    const double sunB = dot3(p, S);
    Vec3d sunThrough{ 0, 0, 0 };
    if (!(sunB < 0.0 && dot3(p, p) - sunB * sunB < R * R)) {
      const double muSun = std::max(0.0, dot3(S, normalize3(p)));
      const double airMass = 1.0 / (muSun + 0.092 * std::exp(-8.0 * muSun));
      const double sunTauR = densityR * hr * airMass;
      const double sunTauM = densityM * hm * airMass;
      sunThrough = expVec(Vec3d{ -(betaR.x * sunTauR + betaM.x * sunTauM), -(betaR.y * sunTauR + betaM.y * sunTauM),
                                  -(betaR.z * sunTauR + betaM.z * sunTauM) });
    }

    const Vec3d scatterR{ betaR.x * densityR * pr, betaR.y * densityR * pr, betaR.z * densityR * pr };
    const Vec3d scatterM = Vec3d{ 1, 1, 1 } * (mieScatter * densityM * pm);
    const Vec3d light = (scatterR + scatterM) * dt;
    sum = addVec(sum, mulVec(mulVec(sun, sunThrough), mulVec(light, transmittance)));
    transmittance = mulVec(transmittance, expVec(stepTau * -1.0));
  }

  out.inScatter = sum;
  out.transmittance = transmittance;
  out.opticalDepthRayleigh = tauR;
  out.opticalDepthMie = tauM;
  return out;
}

}  // namespace sandbox
