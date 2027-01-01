// Section 8: cover-collapse sinkholes. A soil/regolith cover spans an underlying cavity; rainfall raises the
// cavity standing water h_cav (whose hydrostatic pressure p_buoy supports the roof from below), saturates the
// cover (raising its bulk density rho_cap and pore-fluid pressure P_f), and drains again in dry spells.
// Physical SI units (m, s, Pa, kg/m3) in bounded local metres, independent of planet radius.
#pragma once

namespace sandbox {

struct SinkholeParams {
  double coverThicknessM = 6.0;               // H_cap: roof cover thickness
  double cavityHeightM = 3.0;                 // maximum standing water depth in the cavity
  double coverDryDensityKgM3 = 1600.0;        // rho_cap when dry
  double coverSaturatedDensityKgM3 = 2000.0;  // rho_cap when fully saturated
  double coverPorosity = 0.35;                // drainable pore fraction
  double cavityCaptureFraction = 0.25;        // fraction of infiltrating rain that reaches the cavity
  double cavityDrainRatePerS = 5.0e-6;        // drainage rate of cavity standing water (1/s)
  double saturationDrainRatePerS = 2.0e-6;    // drainage rate of cover saturation (1/s)
  double waterDensityKgM3 = 1000.0;
  double gravityMps2 = 9.80665;
  double minRainMultiplier = 0.15;
  double maxRainMultiplier = 2.5;
};

struct SinkholeCoverState {
  double h_cav = 0.0;        // cavity standing water depth (m)
  double p_buoy = 0.0;       // buoyant roof support pressure rho_w g h_cav (Pa)
  double rho_cap = 0.0;      // cover bulk density (kg/m3), rises as the cover saturates
  double P_f = 0.0;          // cover pore-fluid pressure (Pa), rises with saturation
  double saturation = 0.0;   // cover saturation fraction [0, 1]
};

SinkholeCoverState makeSinkholeCoverState(const SinkholeParams& params = {});

// One step of cavity water, buoyancy, cover density and pore pressure under base rainfall and an ENSO
// precipitation multiplier. Large dt is split into sub-steps of at most 86400 s. Wet anomaly
// (rainMultiplier > 1) raises infiltration, h_cav, p_buoy, rho_cap and P_f; a dry anomaly lowers infiltration
// so h_cav drains toward 0 and p_buoy is removed.
void stepSinkholeCover(SinkholeCoverState& state, double dtSeconds, double rainfallRateMps, double rainMultiplier,
                       const SinkholeParams& params = {});

}  // namespace sandbox
