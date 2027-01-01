#include "vortex_rings.h"

#include <algorithm>
#include <cmath>

namespace sandbox {
namespace {

constexpr double Pi = 3.14159265358979323846;
constexpr double VaporMolecularRatio = 0.622;  // R_dry / R_vapour

D3 addVec(const D3& a, const D3& b) { return D3{ a.x + b.x, a.y + b.y, a.z + b.z }; }
D3 scaleVec(const D3& a, double s) { return D3{ a.x * s, a.y * s, a.z * s }; }
double length3(const D3& a) { return std::sqrt(dot3(a, a)); }

// A soft breeze in a fixed planet-space direction, projected on the local tangent plane.
D3 windDirectionAt(const D3& n) {
  static const D3 W = normalized(D3{ 0.37, 0.21, 0.905 });
  D3 t = addVec(W, scaleVec(n, -dot3(W, n)));
  const double l = length3(t);
  if (!(l > 1e-9)) return D3{};
  return scaleVec(t, 1.0 / l);
}

double clampFinite(double v, double lo, double hi, double fallback) {
  if (!std::isfinite(v)) return fallback;
  return std::clamp(v, lo, hi);
}

double finiteOr(double v, double fallback) { return std::isfinite(v) ? v : fallback; }

}  // namespace

double magnusTetensSaturationPa(double temperatureK) {
  const double tc = std::clamp(std::isfinite(temperatureK) ? temperatureK : 273.15, 150.0, 600.0) - 273.15;
  return 610.94 * std::exp(17.625 * tc / (tc + 243.04));
}

double saturationVaporFraction(double temperatureK, double pressurePa) {
  const double p = std::max(finiteOr(pressurePa, 101325.0), 1.0);
  const double e = std::min(magnusTetensSaturationPa(temperatureK), 0.99 * p);
  return VaporMolecularRatio * e / std::max(p - (1.0 - VaporMolecularRatio) * e, 1e-6);
}

double kelvinSaffmanSpeedMps(double circulationM2PerS, double majorRadiusM, double coreRadiusM) {
  if (!(majorRadiusM > 0.0) || !(coreRadiusM > 0.0) || !std::isfinite(circulationM2PerS)) return 0.0;
  const double ratio = std::max(8.0 * majorRadiusM / coreRadiusM, 1.3);
  return circulationM2PerS / (4.0 * Pi * majorRadiusM) * (std::log(ratio) - 0.25);
}

double ringAmbientPressurePa(double altitudeM, double radiusM, double surfacePressurePa, double scaleHeightFraction) {
  const double r = std::max(std::isfinite(radiusM) ? radiusM : 1.0, 1.0);
  const double zeta = std::max(0.0, std::isfinite(altitudeM) ? altitudeM : 0.0) / r;
  const double h = clampFinite(scaleHeightFraction, 0.01, 5.0, 0.20);
  const double surface = std::max(finiteOr(surfacePressurePa, 101325.0), 1.0);
  return std::max(surface * std::exp(-zeta / h), 1.0);
}

double ringAmbientTemperatureK(double altitudeM, double radiusM, double surfaceTemperatureK, double lapseFactor) {
  const double r = std::max(std::isfinite(radiusM) ? radiusM : 1.0, 1.0);
  const double zeta = std::max(0.0, std::isfinite(altitudeM) ? altitudeM : 0.0) / r;
  const double lapse = clampFinite(lapseFactor, 0.0, 0.95, 0.25);
  const double surface = std::max(finiteOr(surfaceTemperatureK, 288.0), 0.0);
  return std::max(surface * (1.0 - lapse * zeta), 60.0);
}

const char* vortexRingStateName(bool alive, bool brokeDown) {
  if (alive) return "rising";
  return brokeDown ? "broken down" : "faded";
}

VortexRingSystem::VortexRingSystem(const PlanetaryInterior& interior, uint64_t seed, const VortexRingParams& params)
    : interior_(&interior), params_(params), seed_(seed) {
  radius_ = std::max(finiteOr(interior.radiusM(), 1.0), 1.0);
  params_.optimalFormationNumber = clampFinite(params_.optimalFormationNumber, 1.0, 8.0, 4.0);
  params_.formationMax =
      std::max(clampFinite(params_.formationMax, 0.01, 1.0e6, 4.5), params_.optimalFormationNumber);
  params_.formationMin = clampFinite(params_.formationMin, 0.01, params_.formationMax, 0.8);
  params_.initialRadiusOfVent = clampFinite(params_.initialRadiusOfVent, 0.5, 3.0, 1.15);
  params_.initialCoreFraction = clampFinite(params_.initialCoreFraction, 0.05, 0.45, 0.20);
  params_.slugGasFraction = clampFinite(params_.slugGasFraction, 1e-5, 1.0, 0.012);
  params_.gasExitSpeedMps = std::max(clampFinite(params_.gasExitSpeedMps, 1.0, 500.0, 30.0), 1.0);
  params_.ventRadiusOfCrater = clampFinite(params_.ventRadiusOfCrater, 0.005, 1.0, 0.12);
  params_.maxViscosityPaS = std::max(finiteOr(params_.maxViscosityPaS, 2.0e4), 1.0);
  params_.entrainmentCoefficient = clampFinite(params_.entrainmentCoefficient, 0.0, 0.5, 0.02);
  params_.coreGrowthCoefficient = clampFinite(params_.coreGrowthCoefficient, 0.0, 0.5, 0.012);
  params_.breakdownSlenderness = clampFinite(params_.breakdownSlenderness, 0.1, 1.0, 0.45);
  params_.circulationFloorM2PerS = std::max(finiteOr(params_.circulationFloorM2PerS, 0.2), 0.0);
  params_.maxClimbFraction = std::max(clampFinite(params_.maxClimbFraction, 0.01, 1.0, 0.08), 0.01);
  params_.maxVentRadiusM = std::max(clampFinite(params_.maxVentRadiusM, 1.0, 1.0e6, 1000.0), 1.0);
  params_.maxStartAltitudeM = std::max(clampFinite(params_.maxStartAltitudeM, 0.0, 1.0e6, 20000.0), 0.0);
  params_.maxClimbM = std::max(clampFinite(params_.maxClimbM, 1.0, 1.0e7, 50000.0), 1.0);
  params_.maxAgeSeconds = std::max(finiteOr(params_.maxAgeSeconds, 180.0), 0.1);
  params_.atmosphereScaleHeightFraction = clampFinite(params_.atmosphereScaleHeightFraction, 0.01, 5.0, 0.20);
  params_.surfacePressurePa = std::max(finiteOr(params_.surfacePressurePa, 101325.0), 1.0);
  params_.ambientVaporFraction = clampFinite(params_.ambientVaporFraction, 0.0, 0.2, 0.009);
  params_.temperatureLapseFactor = clampFinite(params_.temperatureLapseFactor, 0.0, 0.95, 0.25);
  params_.initialTemperatureFraction = clampFinite(params_.initialTemperatureFraction, 0.05, 1.2, 0.60);
  params_.initialVaporMassFraction = clampFinite(params_.initialVaporMassFraction, 0.0, 1.0, 0.90);
  params_.gasConstantDry = std::max(finiteOr(params_.gasConstantDry, 287.0), 100.0);
  params_.gasConstantSteam = std::max(finiteOr(params_.gasConstantSteam, 461.5), 100.0);
  params_.windSpeedMps = std::max(finiteOr(params_.windSpeedMps, 3.0), 0.0);
  params_.windShearPerS = std::max(finiteOr(params_.windShearPerS, 0.01), 0.0);
  const InteriorSample s = interior.sampleInterior(D3{ 1.0, 0.0, 0.0 }, 0.0);
  surfaceTemperatureK_ = std::isfinite(s.temperatureK) && s.temperatureK > 0.0 ? s.temperatureK : 288.0;
  surfaceGravityMps2_ = std::isfinite(s.gravityMps2) && s.gravityMps2 > 0.0 ? s.gravityMps2 : 8.9;
}

double VortexRingSystem::maxClimbMeters() const {
  const double fractionCap = params_.maxClimbFraction * radius_;
  return std::min(fractionCap, params_.maxClimbM);
}

int VortexRingSystem::activeCount() const {
  int n = 0;
  for (const VortexRing& r : rings_)
    if (r.alive) n++;
  return n;
}

void VortexRingSystem::clear() {
  rings_.clear();
  spawned_ = 0;
  dissolved_ = 0;
  time_ = 0.0;
}

bool VortexRingSystem::spawnFromEruption(const VolcanoEruption& e, const VolcanoVent& vent) {
  if (static_cast<int>(rings_.size()) >= maxRings_) {
    rings_.erase(std::remove_if(rings_.begin(), rings_.end(), [](const VortexRing& r) { return !r.alive; }),
                 rings_.end());
    if (static_cast<int>(rings_.size()) >= maxRings_) return false;
  }
  if (!std::isfinite(e.center.x) || !std::isfinite(e.center.y) || !std::isfinite(e.center.z)) return false;
  // Only a clean gas pulse in low-viscosity basaltic melt forms a ring. Explosive ash blasts shatter the pulse and
  // sticky magmas do not let a slug burst cleanly.
  if (e.style != EruptionStyle::Effusive || vent.kind != VolcanoKind::Shield) return false;
  if (!std::isfinite(e.viscosityPaS) || !(e.viscosityPaS > 0.0) || e.viscosityPaS > params_.maxViscosityPaS)
    return false;
  if (!std::isfinite(e.volumeM3) || !(e.volumeM3 > 0.0) || !std::isfinite(vent.craterFrac) ||
      !(vent.craterFrac > 0.0) || !std::isfinite(vent.radiusFrac) || !(vent.radiusFrac > 0.0))
    return false;
  const D3 center = normalized(e.center);
  if (!(dot3(center, center) > 0.5)) return false;

  const double ventRadiusM = std::min(params_.ventRadiusOfCrater * vent.craterFrac * vent.radiusFrac * radius_,
                                      params_.maxVentRadiusM);
  if (!(ventRadiusM > 0.0) || !std::isfinite(ventRadiusM)) return false;
  const double diameterM = 2.0 * ventRadiusM;
  const double gasVolumeM3 = e.volumeM3 * params_.slugGasFraction;
  const double slugLengthM = gasVolumeM3 / (Pi * ventRadiusM * ventRadiusM);
  const double formationNumber = slugLengthM / diameterM;
  if (!(formationNumber >= params_.formationMin)) return false;  // too short: dissipates at once
  // Pinch-off takes the first ~4 diameters; any extra gas trails behind as an ordinary buoyant plume.
  const double ringSlugM = std::min(slugLengthM, params_.optimalFormationNumber * diameterM);
  const double plumeWake = formationNumber > params_.formationMax ? std::max(0.0, (slugLengthM - ringSlugM) / slugLengthM) : 0.0;
  const double exitSpeed = params_.gasExitSpeedMps;
  const double circulation = 0.5 * exitSpeed * ringSlugM;  // Gamma = 1/2 U0^2 dt = 1/2 U0 L_s

  VortexRing r;
  r.id = spawned_;
  r.vent = e.vent;
  r.center = center;
  r.axis = r.center;
  r.ventRadiusM = ventRadiusM;
  r.startAltitudeM = std::min(std::max(finiteOr(vent.heightFrac, 0.0), 0.0) * radius_, params_.maxStartAltitudeM);
  r.altitudeM = r.startAltitudeM;
  r.formationNumber = formationNumber;
  r.plumeWakeFraction = plumeWake;
  r.majorRadiusM = params_.initialRadiusOfVent * ventRadiusM;
  r.coreRadiusM = params_.initialCoreFraction * r.majorRadiusM;
  r.circulationM2PerS = circulation;
  r.surfaceTemperatureK = surfaceTemperatureK_;
  r.gravityMps2 = surfaceGravityMps2_;

  const double pAmb = ringAmbientPressurePa(r.altitudeM, radius_, params_.surfacePressurePa,
                                           params_.atmosphereScaleHeightFraction);
  const double tAmb = ringAmbientTemperatureK(r.altitudeM, radius_, surfaceTemperatureK_, params_.temperatureLapseFactor);
  const double rhoAmb = pAmb / (params_.gasConstantDry * tAmb);
  const double sourceTemperatureK =
      std::isfinite(e.sourceTemperatureK) && e.sourceTemperatureK > 0.0 ? e.sourceTemperatureK
                                                                        : params_.fallbackSourceTemperatureK;
  r.temperatureK = params_.initialTemperatureFraction * sourceTemperatureK;
  r.densityKgM3 = pAmb / (params_.gasConstantSteam * r.temperatureK);
  const double volume = 2.0 * Pi * Pi * r.majorRadiusM * r.coreRadiusM * r.coreRadiusM;
  r.totalMassKg = r.densityKgM3 * volume;
  r.vaporMassKg = r.totalMassKg * params_.initialVaporMassFraction;
  r.impulseKgMps = Pi * rhoAmb * circulation * r.majorRadiusM * r.majorRadiusM;
  r.cloudFraction = 0.0;

  rings_.push_back(r);
  spawned_++;
  return true;
}

void VortexRingSystem::step(double dt) {
  if (!(dt > 0.0) || !std::isfinite(dt)) return;
  time_ += dt;
  for (VortexRing& r : rings_) {
    if (!r.alive) continue;
    r.steps++;
    r.ageSeconds += dt;
    const double g = r.gravityMps2;
    const double r0 = params_.initialRadiusOfVent * r.ventRadiusM;
    const double a0 = params_.initialCoreFraction * r0;

    // Kelvins-Saffman climb on the current geometry; wind drifts the center and shear tilts the axis.
    r.climbM = std::max(0.0, r.altitudeM - r.startAltitudeM);
    const double majorOld = std::max(r.majorRadiusM, r0);
    const double coreOld = std::max(r.coreRadiusM, a0);
    const double selfSpeed = kelvinSaffmanSpeedMps(r.circulationM2PerS, majorOld, coreOld);
    const D3 windDir = windDirectionAt(r.center);
    if (params_.windShearPerS > 0.0) {
      D3 tilted = addVec(r.axis, scaleVec(windDir, params_.windShearPerS * dt));
      const double tl = length3(tilted);
      if (tl > 1e-9) r.axis = scaleVec(tilted, 1.0 / tl);
    }
    const double vertical = dot3(r.axis, r.center);
    const D3 horizontalSelf = addVec(r.axis, scaleVec(r.center, -vertical));
    D3 horizontalVel = addVec(scaleVec(horizontalSelf, selfSpeed), scaleVec(windDir, params_.windSpeedMps));
    const double vSpeed = selfSpeed * std::max(0.0, vertical);
    const double hSpeed = length3(horizontalVel);
    if (hSpeed > 1e-9) {
      const D3 hDir = scaleVec(horizontalVel, 1.0 / hSpeed);
      const double angle = std::min(hSpeed * dt / (radius_ + r.altitudeM), 0.25);
      r.center = normalized(addVec(scaleVec(r.center, std::cos(angle)), scaleVec(hDir, std::sin(angle))));
    }
    r.altitudeM += vSpeed * dt;
    if (r.altitudeM < r.startAltitudeM) r.altitudeM = r.startAltitudeM;
    r.ascentSpeedMps = vSpeed;

    // Entrainment widens the ring and its core linearly with climb distance: R(s) = R0 + alpha_e s.
    r.climbM = std::max(0.0, r.altitudeM - r.startAltitudeM);
    const double pAmb = ringAmbientPressurePa(r.altitudeM, radius_, params_.surfacePressurePa,
                                             params_.atmosphereScaleHeightFraction);
    const double tAmb = ringAmbientTemperatureK(r.altitudeM, radius_, r.surfaceTemperatureK,
                                                params_.temperatureLapseFactor);
    const double rhoAmb = pAmb / (params_.gasConstantDry * tAmb);
    const double major = r0 + params_.entrainmentCoefficient * r.climbM;
    const double core = a0 + params_.coreGrowthCoefficient * r.climbM;
    const double previousVolume = 2.0 * Pi * Pi * majorOld * coreOld * coreOld;
    const double volume = 2.0 * Pi * Pi * major * core * core;
    r.majorRadiusM = major;
    r.coreRadiusM = core;

    // Ambient air folds into the core: mass, heat and vapor mix.
    const double entrained = rhoAmb * std::max(0.0, volume - previousVolume);
    if (entrained > 0.0) {
      const double newMass = r.totalMassKg + entrained;
      r.temperatureK = (r.totalMassKg * r.temperatureK + entrained * tAmb) / newMass;
      r.vaporMassKg += entrained * params_.ambientVaporFraction;
      r.totalMassKg = newMass;
    }
    r.densityKgM3 = volume > 0.0 ? r.totalMassKg / volume : 0.0;

    // Vertical impulse carries the circulation; warm, lighter steam adds buoyancy impulse every step.
    r.impulseKgMps += (rhoAmb - r.densityKgM3) * g * volume * dt;
    r.impulseKgMps = std::max(r.impulseKgMps, 0.0);
    if (major > 0.0 && rhoAmb > 0.0) r.circulationM2PerS = r.impulseKgMps / (Pi * rhoAmb * major * major);

    // Condensation: excess vapor over the saturation fraction becomes a liquid cloud (white ring).
    const double qVapor = r.totalMassKg > 0.0 ? r.vaporMassKg / r.totalMassKg : 0.0;
    r.cloudFraction = std::clamp(qVapor - saturationVaporFraction(r.temperatureK, pAmb), 0.0, 1.0);

    const double slenderness = major > 0.0 ? core / major : 1.0;
    const bool unstable =
        slenderness >= params_.breakdownSlenderness || r.circulationM2PerS < params_.circulationFloorM2PerS;
    const bool tooHigh = r.altitudeM > r.startAltitudeM + maxClimbMeters();
    const bool expired = tooHigh || r.ageSeconds >= params_.maxAgeSeconds;
    if (unstable || expired) {
      r.alive = false;
      r.brokeDown = unstable;
      r.breakdownAltitudeM = r.altitudeM;
      dissolved_++;
    }
  }
}

}  // namespace sandbox
