#include "landslides.h"

#include <algorithm>
#include <cmath>

#include "tectonics.h"

namespace sandbox {

namespace {

constexpr double Pi = 3.14159265358979323846;

double nonNegativeFinite(double v) { return std::isfinite(v) && v > 0.0 ? v : 0.0; }

double clampAngle(double a) {
  if (!std::isfinite(a)) return 0.0;
  return std::clamp(a, 0.0, 0.5 * Pi);
}

double clampReposeAngle(double a, double fallback) {
  if (!std::isfinite(a)) a = fallback;
  return std::clamp(a, 0.02, 0.5 * Pi - 0.02);
}

}  // namespace

// ---------------------------------------------------------------------------------------------------------------
// 1. Infinite-slope stability
// ---------------------------------------------------------------------------------------------------------------

InfiniteSlopeResult evaluateInfiniteSlope(const InfiniteSlopeInput& input, double gravityMps2) {
  const double thickness = nonNegativeFinite(input.thicknessM);
  const double water = std::clamp(nonNegativeFinite(input.waterHeightM), 0.0, thickness);
  const double beta = clampAngle(input.slopeAngleRad);
  const double gravity = nonNegativeFinite(gravityMps2);
  const double rhoS = nonNegativeFinite(input.bulkDensityKgM3);
  const double rhoW = nonNegativeFinite(input.waterDensityKgM3);
  const double cohesion = nonNegativeFinite(input.effectiveCohesionPa);
  const double friction = nonNegativeFinite(input.staticFriction);
  const double c = std::cos(beta);
  const double s = std::sin(beta);
  const double weightStress = rhoS * gravity * thickness;

  InfiniteSlopeResult out;
  out.normalStressPa = weightStress * c * c;
  out.drivingStressPa = weightStress * s * c;
  out.porePressurePa = rhoW * gravity * water * c * c;
  out.effectiveNormalStressPa = std::max(0.0, out.normalStressPa - out.porePressurePa);
  out.resistingStressPa = coulombCriticalShearPa(cohesion, friction, out.normalStressPa, out.porePressurePa);
  out.factorOfSafety = out.resistingStressPa / std::max(out.drivingStressPa, 1.0);
  out.stable = out.factorOfSafety > 1.0;
  out.criticalAccelerationMps2 = std::max(0.0, (out.factorOfSafety - 1.0) * gravity * s);
  return out;
}

InfiniteSlopeResult evaluateInfiniteSlopeLiquefied(const InfiniteSlopeInput& input, double porePressureRatio,
                                                   double referenceEffectiveVerticalStressPa,
                                                   double gravityMps2) {
  const double thickness = nonNegativeFinite(input.thicknessM);
  const double water = std::clamp(nonNegativeFinite(input.waterHeightM), 0.0, thickness);
  const double beta = clampAngle(input.slopeAngleRad);
  const double gravity = nonNegativeFinite(gravityMps2);
  const double rhoS = nonNegativeFinite(input.bulkDensityKgM3);
  const double rhoW = nonNegativeFinite(input.waterDensityKgM3);
  const double cohesion = nonNegativeFinite(input.effectiveCohesionPa);
  const double friction = nonNegativeFinite(input.staticFriction);
  const double ru = std::isfinite(porePressureRatio) ? std::clamp(porePressureRatio, 0.0, 1.0) : 0.0;
  const double sigmaV0 = nonNegativeFinite(referenceEffectiveVerticalStressPa);
  const double c = std::cos(beta);
  const double s = std::sin(beta);
  const double weightStress = rhoS * gravity * thickness;

  InfiniteSlopeResult out;
  out.normalStressPa = weightStress * c * c;
  out.drivingStressPa = weightStress * s * c;
  const double perched = rhoW * gravity * water * c * c;
  out.excessPorePressurePa = ru * sigmaV0;
  out.porePressurePa = perched + out.excessPorePressurePa;
  out.effectiveNormalStressPa = std::max(0.0, out.normalStressPa - out.porePressurePa);
  // Section 7: tau_res = (1 - r_u) C_eff + mu_s max(0, sigma_n - P_f).
  out.resistingStressPa = (1.0 - ru) * cohesion + friction * out.effectiveNormalStressPa;
  out.factorOfSafety = out.resistingStressPa / std::max(out.drivingStressPa, 1.0);
  out.stable = out.factorOfSafety > 1.0;
  out.criticalAccelerationMps2 = std::max(0.0, (out.factorOfSafety - 1.0) * gravity * s);
  return out;
}

// ---------------------------------------------------------------------------------------------------------------
// 2. Infiltration, perched water and bedrock
// ---------------------------------------------------------------------------------------------------------------

double infiltrationRateMps(double rainfallRateMps, double saturatedConductivityMps) {
  return std::min(nonNegativeFinite(rainfallRateMps), nonNegativeFinite(saturatedConductivityMps));
}

double perchedWaterStep(double waterHeightM, double thicknessM, double slopeAngleRad, double rainfallRateMps,
                        double saturatedConductivityMps, double porosity, double dtSeconds) {
  const double thickness = nonNegativeFinite(thicknessM);
  const double water = std::clamp(nonNegativeFinite(waterHeightM), 0.0, thickness);
  if (!(dtSeconds > 0.0) || !std::isfinite(dtSeconds)) return water;
  const double beta = clampAngle(slopeAngleRad);
  const double conductivity = nonNegativeFinite(saturatedConductivityMps);
  const double infiltration = infiltrationRateMps(rainfallRateMps, conductivity);
  const double drainablePorosity = std::max(std::isfinite(porosity) ? porosity : 0.0, 0.05);
  const double rate = (infiltration - conductivity * std::sin(beta)) / drainablePorosity;
  const double next = water + rate * dtSeconds;
  if (!std::isfinite(next)) return rate > 0.0 ? thickness : 0.0;
  return std::clamp(next, 0.0, thickness);
}

double rockRelativePermeability(RockType rock) {
  switch (rock) {
    case RockType::Sedimentary: return 1.0;
    case RockType::Metamorphic: return 0.15;
    case RockType::Igneous: return 0.04;
    case RockType::DeepBasalt: return 0.01;
    default: return 1.0;
  }
}

double bedrockDepthM(const WorldAdapter& world, const D3& direction, double maxSearchDepthM) {
  if (!(maxSearchDepthM > 0.0) || !std::isfinite(maxSearchDepthM)) return 0.0;
  const D3 n = normalized(direction);
  const RockType surface = strataAt(world, n, 0.0);
  const double surfacePermeability = rockRelativePermeability(surface);
  if (rockRelativePermeability(strataAt(world, n, maxSearchDepthM)) >= surfacePermeability * (1.0 - 1.0e-9)) {
    return maxSearchDepthM;
  }
  // Rock strata are monotonic in depth (geology.h), so a bisection finds the first less-permeable boundary.
  double lo = 0.0, hi = maxSearchDepthM;
  for (int i = 0; i < 48; i++) {
    const double mid = 0.5 * (lo + hi);
    if (rockRelativePermeability(strataAt(world, n, mid)) >= surfacePermeability * (1.0 - 1.0e-9)) {
      lo = mid;
    } else {
      hi = mid;
    }
  }
  return hi;
}

// ---------------------------------------------------------------------------------------------------------------
// 3. Peak ground acceleration and Newmark sliding block
// ---------------------------------------------------------------------------------------------------------------

double peakGroundAccelerationMps2(double momentMagnitude, double hypocentralDistanceM, double radiusM,
                                  double gravityMps2) {
  if (!std::isfinite(momentMagnitude) || !std::isfinite(hypocentralDistanceM)) return 0.0;
  const double radius = std::max(std::isfinite(radiusM) ? radiusM : 1.0, 1.0);
  const double gravity = (std::isfinite(gravityMps2) && gravityMps2 > 0.0) ? gravityMps2 : 9.80665;
  const double mw = std::clamp(momentMagnitude, -2.0, 10.0);
  const double distanceFraction = std::max(nonNegativeFinite(hypocentralDistanceM) / radius, 0.005);
  const double pgaG = std::clamp(0.02 * std::pow(10.0, 0.5 * (mw - 5.0)) *
                                     std::pow(0.05 / distanceFraction, 1.5),
                                 0.0, 2.0);
  return gravity * pgaG;
}

GroundMotion groundMotionForEarthquake(double momentMagnitude, double hypocentralDistanceM, double radiusM,
                                       double gravityMps2) {
  GroundMotion motion;
  const double radius = std::max(std::isfinite(radiusM) ? radiusM : 1.0, 1.0);
  const double gravity = (std::isfinite(gravityMps2) && gravityMps2 > 0.0) ? gravityMps2 : 9.80665;
  motion.peakAccelerationMps2 = peakGroundAccelerationMps2(momentMagnitude, hypocentralDistanceM, radius, gravity);
  if (!(motion.peakAccelerationMps2 > 0.0) || !std::isfinite(motion.peakAccelerationMps2)) return GroundMotion{};
  const double mw = std::clamp(std::isfinite(momentMagnitude) ? momentMagnitude : 0.0, -2.0, 10.0);
  const double dimensionlessDuration = std::clamp(0.0012 * std::pow(10.0, 0.3 * (mw - 4.0)), 0.0002, 0.5);
  motion.durationSeconds = dimensionlessDuration * std::sqrt(radius / gravity);
  motion.dominantFrequencyHz = 1.0 / std::max(motion.durationSeconds, 1.0e-6);
  return motion;
}

double groundAccelerationMps2(const GroundMotion& motion, double timeSeconds) {
  if (!(motion.durationSeconds > 0.0) || !std::isfinite(motion.durationSeconds) ||
      !std::isfinite(motion.peakAccelerationMps2) || !std::isfinite(timeSeconds)) {
    return 0.0;
  }
  if (timeSeconds <= 0.0 || timeSeconds >= motion.durationSeconds) return 0.0;
  const double s = std::sin(Pi * timeSeconds / motion.durationSeconds);
  return motion.peakAccelerationMps2 * s * s;
}

void stepNewmarkBlock(NewmarkState& state, double dtSeconds, double horizontalAccelerationMps2,
                      double criticalAccelerationMps2) {
  if (!(dtSeconds > 0.0) || !std::isfinite(dtSeconds)) return;
  if (!std::isfinite(state.displacementM) || state.displacementM < 0.0) state.displacementM = 0.0;
  if (!std::isfinite(state.velocityMps) || state.velocityMps < 0.0) state.velocityMps = 0.0;
  const double critical = (std::isfinite(criticalAccelerationMps2) && criticalAccelerationMps2 > 0.0)
                              ? criticalAccelerationMps2
                              : 0.0;
  const double accel = std::isfinite(horizontalAccelerationMps2)
                           ? std::max(0.0, std::fabs(horizontalAccelerationMps2) - critical)
                           : 0.0;
  if (!(accel > 0.0)) {
    state.velocityMps = 0.0;
    return;
  }
  state.displacementM += state.velocityMps * dtSeconds + 0.5 * accel * dtSeconds * dtSeconds;
  state.velocityMps += accel * dtSeconds;
  if (!std::isfinite(state.displacementM)) state.displacementM = 0.0;
  if (!std::isfinite(state.velocityMps)) state.velocityMps = 0.0;
}

namespace {

void integrateGroundMotion(NewmarkState& state, const GroundMotion& motion, double criticalAccelerationMps2,
                           double requestedStepSeconds) {
  if (!(motion.durationSeconds > 0.0) || !std::isfinite(motion.durationSeconds)) return;
  double stepSeconds = requestedStepSeconds;
  if (!(stepSeconds > 0.0) || !std::isfinite(stepSeconds)) stepSeconds = motion.durationSeconds / 400.0;
  constexpr int MaxSubsteps = 200000;
  const double minimumStep = motion.durationSeconds / static_cast<double>(MaxSubsteps);
  if (stepSeconds < minimumStep) stepSeconds = minimumStep;
  int substeps = static_cast<int>(std::ceil(motion.durationSeconds / stepSeconds));
  if (substeps < 1) substeps = 1;
  if (substeps > MaxSubsteps) substeps = MaxSubsteps;
  const double step = motion.durationSeconds / static_cast<double>(substeps);
  for (int i = 0; i < substeps; i++) {
    const double t = (static_cast<double>(i) + 0.5) * step;
    stepNewmarkBlock(state, step, groundAccelerationMps2(motion, t), criticalAccelerationMps2);
  }
}

}  // namespace

double newmarkDisplacementM(const GroundMotion& motion, double criticalAccelerationMps2, double dtSeconds) {
  NewmarkState state;
  integrateGroundMotion(state, motion, criticalAccelerationMps2, dtSeconds);
  return state.displacementM;
}

// ---------------------------------------------------------------------------------------------------------------
// 4. Angle of repose, runout and deposition
// ---------------------------------------------------------------------------------------------------------------

double dryWetAngleOfReposeRad(double dryAngleOfReposeRad, double wetAngleOfReposeRad, double saturation) {
  const double dry = clampReposeAngle(dryAngleOfReposeRad, 0.61);
  const double wet = clampReposeAngle(wetAngleOfReposeRad, 0.28);
  const double s = std::isfinite(saturation) ? std::clamp(saturation, 0.0, 1.0) : 0.0;
  return dry + (wet - dry) * s;
}

LandslideRunout landslideRunout(double thicknessM, double waterHeightM, double slopeAngleRad, double displacementM,
                                double dryAngleOfReposeRad, double wetAngleOfReposeRad,
                                double mudflowSaturation) {
  LandslideRunout out;
  const double thickness = nonNegativeFinite(thicknessM);
  const double water = std::clamp(nonNegativeFinite(waterHeightM), 0.0, thickness);
  const double saturation = thickness > 0.0 ? water / thickness : 0.0;
  out.angleOfReposeRad = dryWetAngleOfReposeRad(dryAngleOfReposeRad, wetAngleOfReposeRad, saturation);
  const double threshold = std::isfinite(mudflowSaturation) ? std::clamp(mudflowSaturation, 0.0, 1.0) : 0.6;
  out.mudflow = saturation >= threshold;
  const double displacement = nonNegativeFinite(displacementM);
  if (!(displacement > 0.0) || !(thickness > 0.0)) return out;
  const double beta = clampAngle(slopeAngleRad);
  const double area = thickness * displacement;
  const double travel = displacement * std::cos(beta);
  const double tanRepose = std::max(std::tan(out.angleOfReposeRad), 0.02);
  const double spread = std::sqrt(2.0 * area / tanRepose);
  out.moundCrossSectionM2 = area;
  out.runoutM = travel + spread;
  out.depositThicknessM = spread * tanRepose;
  return out;
}

// ---------------------------------------------------------------------------------------------------------------
// 5. Radius-normalized landslide model
// ---------------------------------------------------------------------------------------------------------------

LandslideModel::LandslideModel(const PlanetaryInterior& interior, const WorldAdapter& world,
                               const LandslideParams& params)
    : interior_(&interior), world_(&world), params_(params) {
  const double r = interior.radiusM();
  radius_ = std::max((std::isfinite(r) && r > 0.0) ? r : 1.0, 1.0);
  const InteriorSample surface = interior.sampleInterior(D3{ 1.0, 0.0, 0.0 }, 0.0);
  surfaceGravity_ = (std::isfinite(surface.gravityMps2) && surface.gravityMps2 > 0.0) ? surface.gravityMps2 : 9.80665;
  stressScale_ = std::max(nonNegativeFinite(params_.bulkDensityKgM3) * surfaceGravity_ * radius_, 1.0);
}

double LandslideModel::baseCohesionPa() const {
  return nonNegativeFinite(params_.baseCohesionFraction) * stressScale_;
}

double LandslideModel::rootCohesionPa() const {
  return nonNegativeFinite(params_.rootCohesionFraction) * stressScale_;
}

double LandslideModel::effectiveCohesionPa(bool rooted) const {
  return baseCohesionPa() + (rooted ? rootCohesionPa() : 0.0);
}

double LandslideModel::saturatedConductivityMps() const {
  return nonNegativeFinite(params_.saturatedConductivityFractionPerS) * radius_;
}

double LandslideModel::displacementCapM() const {
  const double fractionCap = nonNegativeFinite(params_.maxDisplacementFraction) * radius_;
  const double physicalCap = nonNegativeFinite(params_.maxDisplacementM);
  if (fractionCap > 0.0 && physicalCap > 0.0) return std::min(fractionCap, physicalCap);
  return fractionCap > 0.0 ? fractionCap : physicalCap;
}

double LandslideModel::bedrockDepthM(const D3& direction) const {
  const double physicalCap = nonNegativeFinite(params_.maxThicknessM);
  const double fraction = nonNegativeFinite(params_.thicknessFraction) * radius_;
  const double configured = physicalCap > 0.0 ? std::min(fraction, physicalCap) : fraction;
  if (!world_ || !(configured > 0.0)) return configured;
  return sandbox::bedrockDepthM(*world_, direction, configured);
}

double LandslideModel::thicknessM(const D3& direction) const {
  const double physicalCap = nonNegativeFinite(params_.maxThicknessM);
  const double fraction = nonNegativeFinite(params_.thicknessFraction) * radius_;
  const double configured = physicalCap > 0.0 ? std::min(fraction, physicalCap) : fraction;
  if (!params_.capThicknessAtBedrock || !world_ || !(configured > 0.0)) return configured;
  const double bedrock = sandbox::bedrockDepthM(*world_, direction, configured);
  if (std::isfinite(bedrock) && bedrock > 0.0 && bedrock < configured) return bedrock;
  return configured;
}

LandslideState LandslideModel::makeState(const D3& direction) const {
  LandslideState state;
  state.direction = normalized(direction);
  if (!(dot3(state.direction, state.direction) > 0.5)) state.direction = D3{ 1.0, 0.0, 0.0 };
  state.thicknessM = thicknessM(state.direction);
  return state;
}

InfiniteSlopeResult LandslideModel::stability(const LandslideState& state, double slopeAngleRad, bool rooted) const {
  InfiniteSlopeInput input;
  input.thicknessM = state.thicknessM > 0.0 ? state.thicknessM : thicknessM(state.direction);
  input.waterHeightM = state.waterHeightM;
  input.slopeAngleRad = slopeAngleRad;
  input.bulkDensityKgM3 = nonNegativeFinite(params_.bulkDensityKgM3);
  input.waterDensityKgM3 = nonNegativeFinite(params_.waterDensityKgM3);
  input.effectiveCohesionPa = effectiveCohesionPa(rooted);
  input.staticFriction = nonNegativeFinite(params_.staticFriction);
  return evaluateInfiniteSlopeLiquefied(input, state.porePressureRatio, state.referenceEffectiveVerticalStressPa,
                                        surfaceGravity_);
}

void LandslideModel::refresh(LandslideState& state, double slopeAngleRad, bool rooted) const {
  if (!(state.thicknessM > 0.0)) state.thicknessM = thicknessM(state.direction);
  if (!std::isfinite(state.thicknessM) || state.thicknessM < 0.0) state.thicknessM = 0.0;
  if (!std::isfinite(state.waterHeightM) || state.waterHeightM < 0.0) state.waterHeightM = 0.0;
  state.waterHeightM = std::clamp(state.waterHeightM, 0.0, state.thicknessM);
  if (!std::isfinite(state.displacementM) || state.displacementM < 0.0) state.displacementM = 0.0;
  const InfiniteSlopeResult result = stability(state, slopeAngleRad, rooted);
  state.factorOfSafety = result.factorOfSafety;
  state.criticalAccelerationMps2 = result.criticalAccelerationMps2;
  state.excessPorePressurePa = result.excessPorePressurePa;
  const LandslideRunout runout =
      landslideRunout(state.thicknessM, state.waterHeightM, slopeAngleRad, state.displacementM,
                      params_.dryAngleOfReposeRad, params_.wetAngleOfReposeRad, params_.mudflowSaturation);
  state.angleOfReposeRad = runout.angleOfReposeRad;
  const double runoutCap = nonNegativeFinite(params_.maxRunoutM);
  state.runoutM = runoutCap > 0.0 ? std::min(runout.runoutM, runoutCap) : runout.runoutM;
  state.depositThicknessM = runoutCap > 0.0 ? std::min(runout.depositThicknessM, runoutCap) : runout.depositThicknessM;
  state.moundCrossSectionM2 = runout.moundCrossSectionM2;
  state.mudflow = runout.mudflow;
  if (state.factorOfSafety <= 1.0 || state.displacementM > 0.0) state.failed = true;
  state.sliding = state.factorOfSafety <= 1.0 || state.velocityMps > 0.0;
}

InfiniteSlopeResult LandslideModel::stepRain(LandslideState& state, double dtSeconds, double rainfallRateMps,
                                             double slopeAngleRad, bool rooted) const {
  if (!(state.thicknessM > 0.0)) state.thicknessM = thicknessM(state.direction);
  if (!std::isfinite(state.thicknessM) || state.thicknessM < 0.0) state.thicknessM = 0.0;
  state.waterHeightM = perchedWaterStep(state.waterHeightM, state.thicknessM, slopeAngleRad, rainfallRateMps,
                                        saturatedConductivityMps(), params_.porosity, dtSeconds);
  const InfiniteSlopeResult result = stability(state, slopeAngleRad, rooted);
  if (result.factorOfSafety <= 1.0 && std::isfinite(dtSeconds) && dtSeconds > 0.0) {
    const double beta = clampAngle(slopeAngleRad);
    const double excess = std::max(0.0, 1.0 - result.factorOfSafety);
    const double accel = excess * surfaceGravity_ * std::sin(beta);
    const double slideDt = std::min(dtSeconds, 1.0);
    const double cap = nonNegativeFinite(params_.maxDisplacementFraction) * radius_;
    if (accel > 0.0) {
      if (!std::isfinite(state.velocityMps) || state.velocityMps < 0.0) state.velocityMps = 0.0;
      state.displacementM += state.velocityMps * slideDt + 0.5 * accel * slideDt * slideDt;
      state.velocityMps += accel * slideDt;
      if (!std::isfinite(state.displacementM) || state.displacementM < 0.0) state.displacementM = 0.0;
      if (cap > 0.0 && state.displacementM >= cap) {
        state.displacementM = cap;
        state.velocityMps = 0.0;
      }
    } else {
      state.velocityMps = 0.0;
    }
  } else {
    state.velocityMps = 0.0;
  }
  refresh(state, slopeAngleRad, rooted);
  return result;
}

InfiniteSlopeResult LandslideModel::stepShaking(LandslideState& state, double dtSeconds,
                                                double horizontalAccelerationMps2, double slopeAngleRad,
                                                bool rooted) const {
  if (!(state.thicknessM > 0.0)) state.thicknessM = thicknessM(state.direction);
  const InfiniteSlopeResult result = stability(state, slopeAngleRad, rooted);
  if (!(dtSeconds > 0.0) || !std::isfinite(dtSeconds)) {
    refresh(state, slopeAngleRad, rooted);
    return result;
  }
  NewmarkState block{ state.displacementM, state.velocityMps };
  stepNewmarkBlock(block, dtSeconds, horizontalAccelerationMps2, result.criticalAccelerationMps2);
  const double cap = displacementCapM();
  if (cap > 0.0 && block.displacementM >= cap) {
    block.displacementM = cap;
    block.velocityMps = 0.0;
  }
  const bool moved = block.displacementM > state.displacementM;
  state.displacementM = block.displacementM;
  state.velocityMps = block.velocityMps;
  if (moved) state.failed = true;
  refresh(state, slopeAngleRad, rooted);
  return result;
}

double LandslideModel::applyEarthquake(LandslideState& state, double magnitudeMw, double hypocentralDistanceM,
                                       double slopeAngleRad, bool rooted, double integrationStepSeconds) const {
  if (!(state.thicknessM > 0.0)) state.thicknessM = thicknessM(state.direction);
  const GroundMotion motion =
      groundMotionForEarthquake(magnitudeMw, hypocentralDistanceM, radius_, surfaceGravity_);
  const InfiniteSlopeResult result = stability(state, slopeAngleRad, rooted);
  if (!(motion.peakAccelerationMps2 > 0.0) || !(motion.durationSeconds > 0.0) ||
      !std::isfinite(motion.durationSeconds)) {
    refresh(state, slopeAngleRad, rooted);
    return 0.0;
  }
  NewmarkState block{ state.displacementM, state.velocityMps };
  integrateGroundMotion(block, motion, result.criticalAccelerationMps2, integrationStepSeconds);
  const double cap = displacementCapM();
  if (!std::isfinite(block.displacementM) || block.displacementM < state.displacementM) {
    block.displacementM = state.displacementM;
  }
  if (cap > 0.0 && block.displacementM >= cap) block.displacementM = cap;
  const double added = block.displacementM - state.displacementM;
  state.displacementM = block.displacementM;
  state.velocityMps = 0.0;  // the sliding block comes to rest as shaking ends
  if (added > 0.0) state.failed = true;
  refresh(state, slopeAngleRad, rooted);
  return added;
}

}  // namespace sandbox
