// Soil liquefaction: Seed-Idriss cyclic stress/resistance, excess pore-pressure buildup and drainage, and the
// feedback of the pore-pressure ratio r_u into the Section 6 infinite-slope Mohr-Coulomb equation. It also tracks
// free surface effects: sand boils, post-shake settlement with densification, and bearing capacity for sinking
// props. Everything is SI (m, s, Pa, kg) and headless; no renderer, files or world edits.
//
// Overburden depth is scaled by the planet radius (z_eq = z * R_earth / R_p) so the empirical r_d curve and the
// shallow 1-20 m liquefaction zone behave alike on the 120 km and 600 km test planets. Stress, strength and r_u are
// dimensionless/Pa, so the same scaled profile gives the same CSR, CRR and FS_liq on both worlds.
#pragma once

#include <cstdint>

#include "adapter.h"
#include "interior.h"
#include "landslides.h"

namespace sandbox {

inline constexpr double EarthRadiusM = 6371000.0;

struct LiquefactionParams {
  double bulkDensityKgM3 = 1800.0;          // rho_s
  double waterDensityKgM3 = 1000.0;         // rho_w
  double staticFriction = 0.6;              // mu_s
  double maxFinesFraction = 0.25;           // low fines/clay content gate (fraction by mass)
  double minRelativeDensity = 0.0;          // very loose sand is still loose; dense sand is rejected by max
  double maxRelativeDensity = 0.65;         // loose-to-medium granular sediment, dense > 0.65
  double saturationThreshold = 0.95;        // S_r gate; h_w covering the layer also satisfies saturation
  double minOverburdenDepthM = 1.0;         // shallow-zone bounds in Earth-equivalent metres (z_eq)
  double maxOverburdenDepthM = 20.0;
  double maxLayerThicknessM = 50.0;          // local liquefiable layer thickness cap in physical metres
  double crrVeryLoose = 0.08;               // CRR at D_r = 0 for M_w = 7.5
  double crrDense = 0.35;                   // CRR at D_r = 1 for M_w = 7.5
  double msfReferenceMagnitude = 7.5;       // MSF = 1 at M_w 7.5
  double msfExponent = 2.5;                 // MSF = (M_ref / M_w)^exponent (>1 short, <1 long quakes)
  double generationRatePerS = 0.02;         // r_gen: buildup speed per second of strong shaking
  double consolidationCoefficientM2PerS = 1.0e-3;  // c_v for sand/silt (1e-4 .. 1e-2)
  double sandBoilRatio = 0.85;              // r_u at which pressurized water vents under a low-permeability cap
  double bearingCapacityRatio = 0.80;       // r_u above which bearing capacity drops as (1 - r_u)
  double minVolumetricStrain = 0.005;       // post-shake settlement, fraction of the liquefied layer thickness
  double maxVolumetricStrain = 0.03;
  double densificationPerStrain = 1.0;      // D_r gain per unit of volumetric strain
  double sandBoilHeightFraction = 0.02;     // cone height as a fraction of layer thickness at r_u = 1
  double liquefiedRatio = 0.80;             // r_u at or above which the soil counts as liquefied
};

enum class LiquefactionGate : uint8_t { Eligible = 0, NotSaturated, TooCohesiveOrDense, TooShallowOrDeep };

const char* liquefactionGateName(LiquefactionGate gate);

struct LiquefactionEligibility {
  bool saturated = false;
  bool looseGranular = false;
  bool shallowOverburden = false;
  bool eligible = false;
  LiquefactionGate gate = LiquefactionGate::NotSaturated;
};

struct LiquefactionInput {
  double depthM = 5.0;                      // z: depth below surface in metres (actual planet metres)
  double layerThicknessM = 10.0;            // H_layer: liquefiable layer thickness
  double waterHeightM = 0.0;                // h_w: perched water height inside the layer
  double degreeOfSaturation = 1.0;          // S_r
  double relativeDensity = 0.4;             // D_r
  double finesFraction = 0.05;              // fines + clay fraction by mass (0..1)
  double initialPorePressurePa = 0.0;       // P_f0
  double drainagePathM = 0.0;               // H_drain; <= 0 uses layerThicknessM
  double peakHorizontalAccelerationMps2 = 0.0;  // a_peak
  double momentMagnitude = 7.5;             // M_w for MSF
  double shakeEnv = 1.0;                    // 1 during active shaking, 0 after it stops
  bool lowPermeabilityCap = false;          // thin impermeable cap above the sand, needed for sand boils
};

struct LiquefactionStressResult {
  double verticalStressPa = 0;              // sigma_v = rho_s g z
  double initialEffectiveVerticalStressPa = 0;  // sigma_v0 = max(sigma_v - P_f0, 1)
  double depthReduction = 1.0;              // r_d = clamp(1 - 0.00765 z_eq, 0.5, 1)
  double cyclicStressRatio = 0;             // CSR = 0.65 (a_peak/g) (sigma_v/sigma_v0) r_d
  double cyclicResistanceRatio = 0;         // CRR(D_r) * MSF
  double magnitudeScalingFactor = 1.0;
  double factorOfSafetyLiq = 0;             // FS_liq = CRR / max(CSR, 1e-6)
  double excessPorePressureRatio = 0;       // current r_u
  double excessPorePressurePa = 0;          // delta_u = r_u * sigma_v0
  double totalPorePressurePa = 0;           // P_f0 + delta_u
  LiquefactionEligibility eligibility;
};

// CRR(D_r, M_w) = (crrVeryLoose + (crrDense - crrVeryLoose) D_r) * MSF, D_r clamped to [0, 1].
double magnitudeScalingFactor(double momentMagnitude, const LiquefactionParams& params = {});
double cyclicResistanceRatio(double relativeDensity, double momentMagnitude, const LiquefactionParams& params = {});

// r_d = clamp(1.0 - 0.00765 * z_eq, 0.5, 1.0), z_eq = z * R_earth / R_p, R_p = max(radiusM, 1).
double depthStressReductionFactor(double depthM, double radiusM);

LiquefactionEligibility liquefactionEligibility(const LiquefactionInput& input, double radiusM,
                                                const LiquefactionParams& params = {});
double cyclicStressRatio(const LiquefactionInput& input, double gravityMps2, double radiusM,
                         const LiquefactionParams& params = {});
LiquefactionStressResult evaluateLiquefactionStress(const LiquefactionInput& input, double gravityMps2, double radiusM,
                                                    double porePressureRatio = 0.0,
                                                    const LiquefactionParams& params = {});

// One explicit step of
//   dr_u/dt = r_gen max(0, 1/max(FS_liq, 1e-3) - 0.7) shake_env - (c_v / max(H_drain^2, 1e-4)) r_u
// with r_u clamped to [0, 1]. When eligible is false there is no generation, only drainage.
double porePressureRatioStep(double porePressureRatio, double factorOfSafetyLiq, double shakeEnv,
                             double drainagePathM, double dtSeconds, const LiquefactionParams& params = {},
                             bool eligible = true);

// Bearing capacity scale: while r_u > threshold it falls as (1 - r_u), otherwise it is 1.
double bearingCapacityScale(double porePressureRatio, double threshold = 0.8);

// Post-shake volumetric strain between minVolumetricStrain (dense) and maxVolumetricStrain (very loose).
double liquefactionVolumetricStrain(double relativeDensity, const LiquefactionParams& params = {});

struct LiquefactionState {
  LiquefactionInput input;
  double porePressureRatio = 0.0;           // r_u = delta_u / sigma_v0, clamped [0, 1]
  double peakPorePressureRatio = 0.0;
  double excessPorePressurePa = 0.0;
  double totalPorePressurePa = 0.0;
  double factorOfSafetyLiq = 0.0;
  double cyclicStressRatio = 0.0;
  double cyclicResistanceRatio = 0.0;
  double settlementM = 0.0;                 // settlement accumulated while draining after shaking
  double bearingCapacityFactor = 1.0;       // (1 - r_u) while r_u > bearingCapacityRatio, else 1
  bool eligible = false;
  bool liquefied = false;                   // r_u >= liquefaction threshold
  bool sandBoil = false;                    // r_u >= sandBoilRatio under low-permeability cap
  double sandBoilConeHeightM = 0.0;
};

class LiquefactionModel {
 public:
  LiquefactionModel(const PlanetaryInterior& interior, const LiquefactionParams& params = {});

  double radiusM() const { return radius_; }
  double gravityMps2() const { return surfaceGravity_; }
  const LiquefactionParams& params() const { return params_; }

  LiquefactionState makeState(const LiquefactionInput& input) const;

  LiquefactionEligibility eligibility(const LiquefactionState& state) const;
  LiquefactionStressResult evaluate(const LiquefactionState& state, double peakAccelerationMps2,
                                    double momentMagnitude, double shakeEnv = 1.0) const;

  //Advances r_u, drainage, settlement/densification, sand boils and bearing capacity by dtSeconds; returns the
  // state's stress result after the step.
  LiquefactionStressResult step(LiquefactionState& state, double dtSeconds, double peakAccelerationMps2,
                                double shakeEnv, double momentMagnitude = 7.5) const;

  // Integrates the synthetic Section 6 strong-motion pulse for one earthquake (Mw, r_hyp) with shake_env = 1.
  // Pressure drains in later step(..., shakeEnv = 0) calls, where settlement and densification accrue.
  LiquefactionStressResult applyEarthquake(LiquefactionState& state, double momentMagnitude,
                                           double hypocentralDistanceM, double integrationStepSeconds = 0.0) const;

  // Feeds P_f = P_f0 + r_u * sigma_v0 and tau_res = (1 - r_u) C_eff + mu_s sigma_eff into Section 6's infinite
  // slope. Uses the layer's own initial effective vertical stress at its depth.
  InfiniteSlopeResult slopeStability(const InfiniteSlopeInput& slope, const LiquefactionState& state) const;

 private:
  void updateOutputs(LiquefactionState& state, const LiquefactionStressResult& result) const;

  double radius_ = 1.0;
  double surfaceGravity_ = 9.80665;
  LiquefactionParams params_;
};

}  // namespace sandbox
