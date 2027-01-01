#include "liquefaction.h"

#include <algorithm>
#include <cmath>

namespace sandbox {

namespace {

double nonNegativeFinite(double v) { return std::isfinite(v) && v > 0.0 ? v : 0.0; }

double clamp01(double v) {
  if (!std::isfinite(v)) return 0.0;
  return std::clamp(v, 0.0, 1.0);
}

double validRadius(double radiusM) { return std::max(std::isfinite(radiusM) && radiusM > 0.0 ? radiusM : 1.0, 1.0); }

double validGravity(double gravityMps2) {
  return std::isfinite(gravityMps2) && gravityMps2 > 0.0 ? gravityMps2 : 9.80665;
}

double drainagePath(const LiquefactionInput& input) {
  const double explicitPath = nonNegativeFinite(input.drainagePathM);
  return explicitPath > 0.0 ? explicitPath : nonNegativeFinite(input.layerThicknessM);
}

}  // namespace

const char* liquefactionGateName(LiquefactionGate gate) {
  switch (gate) {
    case LiquefactionGate::Eligible: return "eligible";
    case LiquefactionGate::NotSaturated: return "not saturated";
    case LiquefactionGate::TooCohesiveOrDense: return "too dense or clay-rich";
    case LiquefactionGate::TooShallowOrDeep: return "outside the shallow overburden zone";
  }
  return "ineligible";
}

double magnitudeScalingFactor(double momentMagnitude, const LiquefactionParams& params) {
  const double reference =
      std::isfinite(params.msfReferenceMagnitude) && params.msfReferenceMagnitude > 0.0 ? params.msfReferenceMagnitude
                                                                                        : 7.5;
  if (!std::isfinite(momentMagnitude) || !(momentMagnitude > 0.0)) return 1.0;
  const double exponent = std::isfinite(params.msfExponent) ? params.msfExponent : 2.5;
  const double mw = std::clamp(momentMagnitude, 1.0, 10.0);
  const double msf = std::pow(reference / mw, exponent);
  return std::isfinite(msf) ? std::clamp(msf, 0.1, 4.0) : 1.0;
}

double cyclicResistanceRatio(double relativeDensity, double momentMagnitude, const LiquefactionParams& params) {
  const double dr = clamp01(relativeDensity);
  const double loose = nonNegativeFinite(params.crrVeryLoose);
  const double dense = std::max(nonNegativeFinite(params.crrDense), loose);
  return (loose + (dense - loose) * dr) * magnitudeScalingFactor(momentMagnitude, params);
}

double depthStressReductionFactor(double depthM, double radiusM) {
  const double radius = validRadius(radiusM);
  const double z = nonNegativeFinite(depthM);
  const double zEq = z * (EarthRadiusM / radius);
  if (!std::isfinite(zEq)) return 0.5;
  return std::clamp(1.0 - 0.00765 * zEq, 0.5, 1.0);
}

LiquefactionEligibility liquefactionEligibility(const LiquefactionInput& input, double radiusM,
                                                const LiquefactionParams& params) {
  const double layerThickness = nonNegativeFinite(input.layerThicknessM);
  const double waterHeight = nonNegativeFinite(input.waterHeightM);
  const double degree = clamp01(input.degreeOfSaturation);
  const double fines = clamp01(input.finesFraction);
  const double dr = clamp01(input.relativeDensity);
  const double saturationLimit = std::isfinite(params.saturationThreshold) ? params.saturationThreshold : 0.95;
  const double finesLimit = std::isfinite(params.maxFinesFraction) ? params.maxFinesFraction : 0.25;
  const double minDr = std::isfinite(params.minRelativeDensity) ? params.minRelativeDensity : 0.0;
  const double maxDr = std::isfinite(params.maxRelativeDensity) ? params.maxRelativeDensity : 0.65;
  const double minDepth = nonNegativeFinite(params.minOverburdenDepthM);
  const double maxDepth = std::max(nonNegativeFinite(params.maxOverburdenDepthM), minDepth);
  const double radius = validRadius(radiusM);
  const double depth = nonNegativeFinite(input.depthM);
  const double zEq = depth * (EarthRadiusM / radius);

  LiquefactionEligibility out;
  // Perched water covers the layer, or the sand itself is nearly saturated (S_r >= 95 %).
  out.saturated = (layerThickness > 0.0 && waterHeight >= layerThickness * (1.0 - 1.0e-9)) || degree >= saturationLimit;
  // Loose to medium granular sediment: low fines/clay and not dense.
  out.looseGranular = fines <= finesLimit * (1.0 + 1.0e-9) && dr >= minDr && dr <= maxDr + 1.0e-9;
  // The empirical liquefaction zone is the upper ~1-20 m of an Earth-sized body, mapped by z_eq.
  out.shallowOverburden =
      depth > 0.0 && std::isfinite(zEq) && zEq >= minDepth * (1.0 - 1.0e-9) && zEq <= maxDepth * (1.0 + 1.0e-9);
  out.eligible = out.saturated && out.looseGranular && out.shallowOverburden;
  if (!out.saturated)
    out.gate = LiquefactionGate::NotSaturated;
  else if (!out.looseGranular)
    out.gate = LiquefactionGate::TooCohesiveOrDense;
  else if (!out.shallowOverburden)
    out.gate = LiquefactionGate::TooShallowOrDeep;
  else
    out.gate = LiquefactionGate::Eligible;
  return out;
}

double cyclicStressRatio(const LiquefactionInput& input, double gravityMps2, double radiusM,
                         const LiquefactionParams& params) {
  const double gravity = validGravity(gravityMps2);
  const double radius = validRadius(radiusM);
  const double depth = nonNegativeFinite(input.depthM);
  const double rho = nonNegativeFinite(params.bulkDensityKgM3);
  const double sigmaV = rho * gravity * depth;
  const double poreInitial = nonNegativeFinite(input.initialPorePressurePa);
  const double sigmaV0 = std::max(sigmaV - poreInitial, 1.0);
  const double rd = depthStressReductionFactor(depth, radius);
  const double aPeak = nonNegativeFinite(input.peakHorizontalAccelerationMps2);
  return 0.65 * (aPeak / std::max(gravity, 1.0e-4)) * (sigmaV / sigmaV0) * rd;
}

LiquefactionStressResult evaluateLiquefactionStress(const LiquefactionInput& input, double gravityMps2, double radiusM,
                                                    double porePressureRatio, const LiquefactionParams& params) {
  LiquefactionStressResult out;
  const double gravity = validGravity(gravityMps2);
  const double radius = validRadius(radiusM);
  const double depth = nonNegativeFinite(input.depthM);
  const double rho = nonNegativeFinite(params.bulkDensityKgM3);
  const double sigmaV = rho * gravity * depth;
  const double poreInitial = nonNegativeFinite(input.initialPorePressurePa);
  const double sigmaV0 = std::max(sigmaV - poreInitial, 1.0);
  const double rd = depthStressReductionFactor(depth, radius);
  const double aPeak = nonNegativeFinite(input.peakHorizontalAccelerationMps2);
  const double csr = 0.65 * (aPeak / std::max(gravity, 1.0e-4)) * (sigmaV / sigmaV0) * rd;
  const double msf = magnitudeScalingFactor(input.momentMagnitude, params);
  const double crr = cyclicResistanceRatio(input.relativeDensity, input.momentMagnitude, params);
  const double fsLiq = crr / std::max(csr, 1.0e-6);
  const double ru = clamp01(porePressureRatio);
  const double excess = ru * sigmaV0;

  out.verticalStressPa = sigmaV;
  out.initialEffectiveVerticalStressPa = sigmaV0;
  out.depthReduction = rd;
  out.cyclicStressRatio = csr;
  out.cyclicResistanceRatio = crr;
  out.magnitudeScalingFactor = msf;
  out.factorOfSafetyLiq = fsLiq;
  out.excessPorePressureRatio = ru;
  out.excessPorePressurePa = excess;
  out.totalPorePressurePa = poreInitial + excess;
  out.eligibility = liquefactionEligibility(input, radius, params);
  return out;
}

double porePressureRatioStep(double porePressureRatio, double factorOfSafetyLiq, double shakeEnv,
                             double drainagePathM, double dtSeconds, const LiquefactionParams& params,
                             bool eligible) {
  const double ru = clamp01(porePressureRatio);
  if (!(dtSeconds > 0.0) || !std::isfinite(dtSeconds)) return ru;
  const double fs = std::isfinite(factorOfSafetyLiq) ? factorOfSafetyLiq : 1.0;
  const double env = clamp01(shakeEnv);
  const double rGen = nonNegativeFinite(params.generationRatePerS);
  const double cv = nonNegativeFinite(params.consolidationCoefficientM2PerS);
  const double path = nonNegativeFinite(drainagePathM);
  const double generation = eligible ? rGen * std::max(0.0, 1.0 / std::max(fs, 1.0e-3) - 0.7) * env : 0.0;
  const double drainage = (cv / std::max(path * path, 1.0e-4)) * ru;
  const double next = ru + (generation - drainage) * dtSeconds;
  if (!std::isfinite(next)) return ru;
  return clamp01(next);
}

double bearingCapacityScale(double porePressureRatio, double threshold) {
  const double ru = clamp01(porePressureRatio);
  const double limit = std::isfinite(threshold) ? std::clamp(threshold, 0.0, 1.0) : 0.8;
  if (ru <= limit) return 1.0;
  return std::max(0.0, 1.0 - ru);
}

double liquefactionVolumetricStrain(double relativeDensity, const LiquefactionParams& params) {
  const double low = nonNegativeFinite(params.minVolumetricStrain);
  const double high = std::max(nonNegativeFinite(params.maxVolumetricStrain), low);
  const double dr = clamp01(relativeDensity);
  // Very loose sand contracts most; denser sand settles less. Linear between high (D_r = 0) and low (D_r = 1).
  return high + (low - high) * dr;
}

LiquefactionModel::LiquefactionModel(const PlanetaryInterior& interior, const LiquefactionParams& params)
    : params_(params) {
  radius_ = validRadius(interior.radiusM());
  const InteriorSample surface = interior.sampleInterior(D3{ 1.0, 0.0, 0.0 }, 0.0);
  surfaceGravity_ = validGravity(surface.gravityMps2);
}

LiquefactionState LiquefactionModel::makeState(const LiquefactionInput& input) const {
  LiquefactionState state;
  state.input = input;
  state.input.depthM = nonNegativeFinite(state.input.depthM);
  const double thicknessCap = nonNegativeFinite(params_.maxLayerThicknessM);
  state.input.layerThicknessM = nonNegativeFinite(state.input.layerThicknessM);
  if (thicknessCap > 0.0) state.input.layerThicknessM = std::min(state.input.layerThicknessM, thicknessCap);
  state.input.waterHeightM = nonNegativeFinite(state.input.waterHeightM);
  if (state.input.waterHeightM > state.input.layerThicknessM && state.input.layerThicknessM > 0.0)
    state.input.waterHeightM = state.input.layerThicknessM;
  state.input.degreeOfSaturation = clamp01(state.input.degreeOfSaturation);
  state.input.relativeDensity = clamp01(state.input.relativeDensity);
  state.input.finesFraction = clamp01(state.input.finesFraction);
  state.input.initialPorePressurePa = nonNegativeFinite(state.input.initialPorePressurePa);
  state.input.drainagePathM = nonNegativeFinite(state.input.drainagePathM);
  state.input.peakHorizontalAccelerationMps2 = nonNegativeFinite(state.input.peakHorizontalAccelerationMps2);
  if (!std::isfinite(state.input.momentMagnitude)) state.input.momentMagnitude = 7.5;
  state.input.shakeEnv = clamp01(state.input.shakeEnv);
  state.porePressureRatio = 0.0;
  const LiquefactionStressResult result =
      evaluate(state, state.input.peakHorizontalAccelerationMps2, state.input.momentMagnitude, state.input.shakeEnv);
  updateOutputs(state, result);
  return state;
}

LiquefactionEligibility LiquefactionModel::eligibility(const LiquefactionState& state) const {
  return liquefactionEligibility(state.input, radius_, params_);
}

LiquefactionStressResult LiquefactionModel::evaluate(const LiquefactionState& state, double peakAccelerationMps2,
                                                     double momentMagnitude, double shakeEnv) const {
  LiquefactionInput input = state.input;
  input.peakHorizontalAccelerationMps2 = peakAccelerationMps2;
  input.momentMagnitude = momentMagnitude;
  input.shakeEnv = clamp01(shakeEnv);
  return evaluateLiquefactionStress(input, surfaceGravity_, radius_, state.porePressureRatio, params_);
}

void LiquefactionModel::updateOutputs(LiquefactionState& state, const LiquefactionStressResult& result) const {
  const double ru = clamp01(result.excessPorePressureRatio);
  state.porePressureRatio = ru;
  state.peakPorePressureRatio = std::max(nonNegativeFinite(state.peakPorePressureRatio), ru);
  state.excessPorePressurePa = result.excessPorePressurePa;
  state.totalPorePressurePa = result.totalPorePressurePa;
  state.factorOfSafetyLiq = result.factorOfSafetyLiq;
  state.cyclicStressRatio = result.cyclicStressRatio;
  state.cyclicResistanceRatio = result.cyclicResistanceRatio;
  state.eligible = result.eligibility.eligible;
  state.liquefied = state.eligible && ru >= std::clamp(params_.liquefiedRatio, 0.0, 1.0);
  const double boilRatio = std::clamp(params_.sandBoilRatio, 0.0, 1.0);
  state.sandBoil = state.eligible && state.input.lowPermeabilityCap && ru >= boilRatio;
  if (state.sandBoil) {
    const double t = boilRatio >= 1.0 ? 1.0 : std::clamp((ru - boilRatio) / (1.0 - boilRatio), 0.0, 1.0);
    state.sandBoilConeHeightM = nonNegativeFinite(params_.sandBoilHeightFraction) *
                                nonNegativeFinite(state.input.layerThicknessM) * (0.25 + 0.75 * t);
  } else {
    state.sandBoilConeHeightM = 0.0;
  }
  state.bearingCapacityFactor = bearingCapacityScale(ru, params_.bearingCapacityRatio);
}

LiquefactionStressResult LiquefactionModel::step(LiquefactionState& state, double dtSeconds,
                                                 double peakAccelerationMps2, double shakeEnv,
                                                 double momentMagnitude) const {
  const double env = clamp01(shakeEnv);
  const LiquefactionStressResult before = evaluate(state, peakAccelerationMps2, momentMagnitude, env);
  if (!(dtSeconds > 0.0) || !std::isfinite(dtSeconds)) {
    updateOutputs(state, before);
    return before;
  }
  const double oldRu = clamp01(state.porePressureRatio);
  const double path = drainagePath(state.input);
  const double newRu = porePressureRatioStep(oldRu, before.factorOfSafetyLiq, env, path, dtSeconds, params_,
                                             before.eligibility.eligible);
  // Settlement and densification happen while excess pressure drains after the shaking has stopped.
  if (env <= 1.0e-9 && newRu < oldRu) {
    const double epsVol = liquefactionVolumetricStrain(state.input.relativeDensity, params_);
    const double dStrain = epsVol * (oldRu - newRu);
    const double layer = nonNegativeFinite(state.input.layerThicknessM);
    const double dSettlement = dStrain * layer;
    if (std::isfinite(dSettlement) && dSettlement > 0.0) {
      state.settlementM += dSettlement;
      if (!std::isfinite(state.settlementM)) state.settlementM = dSettlement;
    }
    const double gain = nonNegativeFinite(params_.densificationPerStrain) * dStrain;
    state.input.relativeDensity = clamp01(state.input.relativeDensity + gain);
  }
  state.porePressureRatio = newRu;
  const LiquefactionStressResult after = evaluate(state, peakAccelerationMps2, momentMagnitude, env);
  updateOutputs(state, after);
  return after;
}

LiquefactionStressResult LiquefactionModel::applyEarthquake(LiquefactionState& state, double momentMagnitude,
                                                            double hypocentralDistanceM,
                                                            double integrationStepSeconds) const {
  const GroundMotion motion =
      groundMotionForEarthquake(momentMagnitude, hypocentralDistanceM, radius_, surfaceGravity_);
  if (!(motion.peakAccelerationMps2 > 0.0) || !(motion.durationSeconds > 0.0) ||
      !std::isfinite(motion.durationSeconds)) {
    return step(state, 0.0, 0.0, 0.0, momentMagnitude);
  }
  double stepSeconds = integrationStepSeconds;
  if (!(stepSeconds > 0.0) || !std::isfinite(stepSeconds)) stepSeconds = motion.durationSeconds / 240.0;
  constexpr int MaxSubsteps = 100000;
  const double minStep = motion.durationSeconds / static_cast<double>(MaxSubsteps);
  if (stepSeconds < minStep) stepSeconds = minStep;
  int substeps = static_cast<int>(std::ceil(motion.durationSeconds / stepSeconds));
  if (substeps < 1) substeps = 1;
  if (substeps > MaxSubsteps) substeps = MaxSubsteps;
  const double dt = motion.durationSeconds / static_cast<double>(substeps);
  LiquefactionStressResult result = evaluate(state, motion.peakAccelerationMps2, momentMagnitude, 1.0);
  for (int i = 0; i < substeps; i++)
    result = step(state, dt, motion.peakAccelerationMps2, 1.0, momentMagnitude);
  return result;
}

InfiniteSlopeResult LiquefactionModel::slopeStability(const InfiniteSlopeInput& slope,
                                                      const LiquefactionState& state) const {
  const LiquefactionStressResult result =
      evaluateLiquefactionStress(state.input, surfaceGravity_, radius_, state.porePressureRatio, params_);
  return evaluateInfiniteSlopeLiquefied(slope, state.porePressureRatio, result.initialEffectiveVerticalStressPa,
                                        surfaceGravity_);
}

}  // namespace sandbox
