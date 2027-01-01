// Realistic landslides: infinite-slope Mohr-Coulomb stability, rain infiltration onto a perched water table,
// Newmark sliding-block displacement from earthquake shaking, and runout/deposition at a wet or dry angle of repose.
// Headless SI physics (m, s, Pa, kg) with no renderer, files or world edits. Regolith thickness, perched water,
// Newmark displacement and runout are normalized by the planet radius so the 120 km and 600 km test worlds stay
// geometrically and dynamically self-similar (time scales as sqrt(R/g) for shaking and conductivity as R per second).
#pragma once

#include <cstdint>

#include "adapter.h"
#include "geology.h"
#include "interior.h"

namespace sandbox {

// ---------------------------------------------------------------------------------------------------------------
// 1. Infinite-slope stability (Factor of Safety)
// ---------------------------------------------------------------------------------------------------------------

struct InfiniteSlopeInput {
  double thicknessM = 5.0;            // H: regolith thickness normal to the slope
  double waterHeightM = 0.0;          // h_w: perched water-table height inside the layer (0 .. H)
  double slopeAngleRad = 0.6;         // beta
  double bulkDensityKgM3 = 1800.0;    // rho_s
  double waterDensityKgM3 = 1000.0;   // rho_w
  double effectiveCohesionPa = 8000.0;  // C_eff including roots
  double staticFriction = 0.6;        // mu_s = tan(phi_fric)
};

struct InfiniteSlopeResult {
  double normalStressPa = 0;           // sigma_n = rho_s g H cos^2(beta)
  double drivingStressPa = 0;          // tau_drv = rho_s g H sin(beta) cos(beta)
  double porePressurePa = 0;           // P_f = rho_w g h_w cos^2(beta) (+ excess pore pressure if liquefied)
  double effectiveNormalStressPa = 0;  // max(0, sigma_n - P_f)
  double excessPorePressurePa = 0;     // delta_u = r_u * sigma_v0 added by Section 7 liquefaction
  double resistingStressPa = 0;        // tau_res = (1 - r_u) C_eff + mu_s max(0, sigma_n - P_f)
  double factorOfSafety = 0;           // FS = tau_res / max(tau_drv, 1.0)
  double criticalAccelerationMps2 = 0; // a_c = max(0, (FS - 1) g sin(beta))
  bool stable = false;                 // FS > 1.0
};

InfiniteSlopeResult evaluateInfiniteSlope(const InfiniteSlopeInput& input, double gravityMps2);

// Section 7 feedback: P_f = P_f0 + r_u * sigma_v0 and tau_res = (1 - r_u) C_eff + mu_s max(0, sigma_n - P_f).
// With r_u = 0 this is exactly evaluateInfiniteSlope. As r_u approaches 1 the Mohr-Coulomb strength collapses toward
// a small residual value, so even gentle 1-5 degree slopes can slide sideways.
InfiniteSlopeResult evaluateInfiniteSlopeLiquefied(const InfiniteSlopeInput& input, double porePressureRatio,
                                                   double referenceEffectiveVerticalStressPa,
                                                   double gravityMps2);

// ---------------------------------------------------------------------------------------------------------------
// 2. Long-lasting rain: infiltration and perched water above less-permeable bedrock
// ---------------------------------------------------------------------------------------------------------------

// I_infil = min(rainfallRateMps, saturatedConductivityMps), both clamped non-negative.
double infiltrationRateMps(double rainfallRateMps, double saturatedConductivityMps);

// One explicit step of dh_w/dt = (I_infil - K_sat sin(beta)) / max(n_eff, 0.05), with h_w clamped to [0, H].
// Non-finite or non-positive dt leaves h_w unchanged (already clamped).
double perchedWaterStep(double waterHeightM, double thicknessM, double slopeAngleRad, double rainfallRateMps,
                        double saturatedConductivityMps, double porosity, double dtSeconds);

// Relative hydraulic conductivity of a rock layer (sedimentary regolith is the reference 1.0).
double rockRelativePermeability(RockType rock);

// Depth to the first less-permeable rock layer below surface at direction, searching no deeper than maxSearchDepthM.
// Returns maxSearchDepthM when every layer in that range is at least as permeable as the surface layer.
double bedrockDepthM(const WorldAdapter& world, const D3& direction, double maxSearchDepthM);

// ---------------------------------------------------------------------------------------------------------------
// 3. Earthquake trigger: peak horizontal ground acceleration and the Newmark sliding block
// ---------------------------------------------------------------------------------------------------------------

// Peak horizontal ground acceleration from moment magnitude and hypocentral distance:
//   PGA / g = 0.02 * 10^(0.5 (M_w - 5)) * (0.05 / max(r_hyp / R, 0.005))^1.5, capped at 2 g.
// Scaling distance by R makes the source model radius-invariant.
double peakGroundAccelerationMps2(double momentMagnitude, double hypocentralDistanceM, double radiusM,
                                  double gravityMps2 = 9.80665);

struct GroundMotion {
  double peakAccelerationMps2 = 0;
  double durationSeconds = 0;
  double dominantFrequencyHz = 0;
};

// A deterministic strong-motion pulse for one earthquake. Duration scales as sqrt(R / g) so a larger planet
// shakes longer and Newmark displacement scales with R for the same dimensionless geometry and magnitude.
GroundMotion groundMotionForEarthquake(double momentMagnitude, double hypocentralDistanceM, double radiusM,
                                       double gravityMps2 = 9.80665);

// a_h(t) = peak * sin^2(pi t / duration) for 0 <= t <= duration, zero elsewhere.
double groundAccelerationMps2(const GroundMotion& motion, double timeSeconds);

struct NewmarkState {
  double displacementM = 0;  // permanent downslope displacement D_N
  double velocityMps = 0;    // sliding velocity while an exceedance lasts
};

// Integrates d2D_N/dt2 = max(0, |a_h| - a_c) over dt; when the ground acceleration does not exceed a_c the
// block stops (velocity resets to zero) and D_N stays put.
void stepNewmarkBlock(NewmarkState& state, double dtSeconds, double horizontalAccelerationMps2,
                      double criticalAccelerationMps2);

// Newmark displacement accumulated by one ground motion, integrating at dtSeconds (default subdivision when <= 0).
double newmarkDisplacementM(const GroundMotion& motion, double criticalAccelerationMps2, double dtSeconds = 0.01);

// ---------------------------------------------------------------------------------------------------------------
// 4. Runout and deposition at the angle of repose
// ---------------------------------------------------------------------------------------------------------------

// Linear angle of repose between dry rubble and a saturated mudflow as h_w / H goes from 0 to 1.
double dryWetAngleOfReposeRad(double dryAngleOfReposeRad, double wetAngleOfReposeRad, double saturation);

struct LandslideRunout {
  double angleOfReposeRad = 0;
  double runoutM = 0;              // downslope travel plus the spreading deposit wedge
  double depositThicknessM = 0;    // thickness of the deposit at its toe
  double moundCrossSectionM2 = 0;  // cross-sectional area of displaced regolith per unit slope width (H * D_N)
  bool mudflow = false;
};

// A displaced slab of thickness H and length D_N has cross-sectional area A = H * D_N. It travels D_N cos(beta)
// downslope, and its deposit spreads as a triangular wedge at angle alpha with runout sqrt(2 A / tan(alpha)) and
// toe thickness runout_spread * tan(alpha). A high h_w / H lowers alpha, lengthens runout and thins the deposit.
LandslideRunout landslideRunout(double thicknessM, double waterHeightM, double slopeAngleRad, double displacementM,
                                double dryAngleOfReposeRad, double wetAngleOfReposeRad,
                                double mudflowSaturation = 0.6);

// ---------------------------------------------------------------------------------------------------------------
// 5. Radius-normalized landslide model
// ---------------------------------------------------------------------------------------------------------------

struct LandslideParams {
  // Geometry and strength as dimensionless fractions of the radius / stress scale.
  double thicknessFraction = 5.0e-6;           // H / R
  double bulkDensityKgM3 = 1800.0;             // rho_s
  double waterDensityKgM3 = 1000.0;            // rho_w
  double baseCohesionFraction = 1.0e-7;        // C_base / (rho_s g R)
  double rootCohesionFraction = 2.0e-7;        // root contribution to C_eff / (rho_s g R)
  double staticFriction = 0.6;                 // mu_s
  double porosity = 0.25;                      // n_eff
  double saturatedConductivityFractionPerS = 1.57e-12;  // K_sat / R (~1e-5 m/s on Earth)
  double dryAngleOfReposeRad = 0.6108652381980153;      // 35 deg
  double wetAngleOfReposeRad = 0.2792526803190927;      // 16 deg
  double mudflowSaturation = 0.6;              // h_w / H at which the slide counts as a mudflow
  double maxDisplacementFraction = 0.05;       // D_N cap / R
  // Physical metre bounds: local hazards stay local on Earth-sized planets instead of growing with R_p.
  double maxThicknessM = 100.0;                // H cap in metres (soil/regolith)
  double maxDisplacementM = 30000.0;           // D_N cap in metres
  double maxRunoutM = 40000.0;                 // runout cap in metres
  bool capThicknessAtBedrock = true;           // stop the regolith layer at the first less-permeable stratum
};

struct LandslideState {
  D3 direction{};                 // unit surface direction of this slope patch
  double thicknessM = 0;          // H: regolith thickness (never exceeds bedrock where capped)
  double waterHeightM = 0;        // h_w: perched water table
  double displacementM = 0;       // cumulative Newmark displacement D_N
  double velocityMps = 0;         // sliding velocity during shaking
  double factorOfSafety = 0;
  double criticalAccelerationMps2 = 0;
  double porePressureRatio = 0;               // r_u from Section 7 liquefaction (0 = no excess pore pressure)
  double referenceEffectiveVerticalStressPa = 0;  // sigma_v0 that r_u multiplies into excess pore pressure
  double excessPorePressurePa = 0;
  double runoutM = 0;
  double depositThicknessM = 0;
  double angleOfReposeRad = 0;
  double moundCrossSectionM2 = 0;
  bool failed = false;            // FS <= 1 at some point or the block has moved
  bool sliding = false;           // currently unstable or moving
  bool mudflow = false;           // the last runout is wet enough to be a debris/mud flow
};

class LandslideModel {
 public:
  LandslideModel(const PlanetaryInterior& interior, const WorldAdapter& world, const LandslideParams& params = {});

  double radiusM() const { return radius_; }
  double gravityMps2() const { return surfaceGravity_; }
  double stressScalePa() const { return stressScale_; }
  const LandslideParams& params() const { return params_; }

  double baseCohesionPa() const;
  double rootCohesionPa() const;
  double effectiveCohesionPa(bool rooted) const;
  double saturatedConductivityMps() const;

  // Regolith thickness H = thicknessFraction * R, capped at maxThicknessM and at the first less-permeable stratum.
  double thicknessM(const D3& direction) const;
  double bedrockDepthM(const D3& direction) const;

  LandslideState makeState(const D3& direction) const;

  InfiniteSlopeResult stability(const LandslideState& state, double slopeAngleRad, bool rooted) const;

  // Recomputes FS, a_c, repose angle, runout and deposit from the current water and displacement.
  void refresh(LandslideState& state, double slopeAngleRad, bool rooted = true) const;

  // Advances infiltration for dt seconds at rainfallRateMps, then starts static sliding if FS <= 1.
  InfiniteSlopeResult stepRain(LandslideState& state, double dtSeconds, double rainfallRateMps, double slopeAngleRad,
                               bool rooted = true) const;

  // One shaking step with horizontal acceleration horizontalAccelerationMps2 for dtSeconds.
  InfiniteSlopeResult stepShaking(LandslideState& state, double dtSeconds, double horizontalAccelerationMps2,
                                  double slopeAngleRad, bool rooted = true) const;

  // Integrates one complete synthetic earthquake (Mw, hypocentral distance) into the state; returns D_N added.
  // integrationStepSeconds <= 0 uses 400 equal substeps over the motion duration.
  double applyEarthquake(LandslideState& state, double magnitudeMw, double hypocentralDistanceM, double slopeAngleRad,
                         bool rooted = true, double integrationStepSeconds = 0.0) const;

 private:
  double displacementCapM() const;

  const PlanetaryInterior* interior_ = nullptr;
  const WorldAdapter* world_ = nullptr;
  LandslideParams params_;
  double radius_ = 1.0;
  double surfaceGravity_ = 9.80665;
  double stressScale_ = 1.0;
};

}  // namespace sandbox
