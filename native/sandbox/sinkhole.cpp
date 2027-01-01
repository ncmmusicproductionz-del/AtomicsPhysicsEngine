#include "sinkhole.h"

#include <algorithm>
#include <cmath>

namespace sandbox {

namespace {
double finiteOr(double value, double fallback) { return std::isfinite(value) ? value : fallback; }
double nonNegativeFinite(double value) { return std::max(0.0, finiteOr(value, 0.0)); }
double clamp01(double value) { return std::clamp(finiteOr(value, 0.0), 0.0, 1.0); }
}  // namespace

SinkholeCoverState makeSinkholeCoverState(const SinkholeParams& params) {
  SinkholeCoverState state;
  state.rho_cap = nonNegativeFinite(params.coverDryDensityKgM3);
  return state;
}

void stepSinkholeCover(SinkholeCoverState& state, double dtSeconds, double rainfallRateMps, double rainMultiplier,
                       const SinkholeParams& params) {
  const double H = std::max(nonNegativeFinite(params.coverThicknessM), 1.0e-3);
  const double maxCavity = std::max(nonNegativeFinite(params.cavityHeightM), 0.0);
  const double porosity = std::clamp(finiteOr(params.coverPorosity, 0.35), 0.05, 0.95);
  const double dryDensity = nonNegativeFinite(params.coverDryDensityKgM3);
  const double satDensity = std::max(dryDensity, nonNegativeFinite(params.coverSaturatedDensityKgM3));
  const double capture = clamp01(finiteOr(params.cavityCaptureFraction, 0.25));
  const double cavityDrain = nonNegativeFinite(params.cavityDrainRatePerS);
  const double satDrain = nonNegativeFinite(params.saturationDrainRatePerS);
  const double rhoW = nonNegativeFinite(params.waterDensityKgM3);
  const double g = std::max(nonNegativeFinite(params.gravityMps2), 1.0e-6);
  const double lo = std::max(0.0, finiteOr(params.minRainMultiplier, 0.15));
  const double hi = std::max(lo, finiteOr(params.maxRainMultiplier, 2.5));
  const double mult = std::clamp(finiteOr(rainMultiplier, 1.0), lo, hi);
  const double baseRain = nonNegativeFinite(rainfallRateMps);
  const double infiltration = baseRain * mult;

  double hCav = std::clamp(nonNegativeFinite(state.h_cav), 0.0, maxCavity);
  double saturation = clamp01(state.saturation);
  state.rho_cap = dryDensity;
  state.P_f = 0.0;
  state.p_buoy = 0.0;

  if (dtSeconds > 0.0 && std::isfinite(dtSeconds)) {
    const double substepsD = std::ceil(dtSeconds / 86400.0);
    const long long substeps = std::max<long long>(1, static_cast<long long>(substepsD));
    const double h = dtSeconds / static_cast<double>(substeps);
    const double capacity = H * porosity;
    for (long long i = 0; i < substeps; i++) {
      const double cavityRate = infiltration * capture - cavityDrain * hCav;
      hCav = std::clamp(hCav + cavityRate * h, 0.0, maxCavity);
      const double recharge = (infiltration / std::max(capacity, 1.0e-6)) * (1.0 - saturation);
      const double drain = satDrain * saturation;
      saturation = clamp01(saturation + (recharge - drain) * h);
      if (!std::isfinite(hCav)) hCav = 0.0;
      if (!std::isfinite(saturation)) saturation = 0.0;
    }
  }

  state.h_cav = hCav;
  state.saturation = saturation;
  state.p_buoy = rhoW * g * hCav;
  state.rho_cap = dryDensity + (satDensity - dryDensity) * saturation;
  state.P_f = rhoW * g * H * saturation;
}

}  // namespace sandbox
