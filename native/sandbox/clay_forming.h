// Continuous, non-voxel clay deposits for the sandbox.
//
// Real-world clay types are described from published deposit studies. Each type stores:
//   * formation setting (parent rock and depositional environment),
//   * typical depth of the seam top below the surface (metres),
//   * typical seam thickness (metres),
//   * readable surface indicators for field prospecting without UI markers,
//   * physical parameters for the clay-forming and Pit Kiln rules.
//
// Geometry is built from deterministic smooth noise: signed thickness fields `thickness(type, x, z)` and
// `top_y(type, x, z)` heightfields. Negative signed thickness is barren ground. There are no voxel blocks,
// bitmasks or chunk ownership in this module. Coordinates are chart-local metres; heights are metres over sea.
#pragma once

#include <cstddef>
#include <cstdint>

#include "adapter.h"

namespace sandbox::clay {

enum class ClayType : uint8_t {
  PrimaryKaolin = 0,       // residual/hydrothermal weathering over granite or feldspathic rock
  SedimentaryGreyBlue = 1, // floodplain, swamp and lakebed clays (including glacial lake varves)
  Fireclay = 2,            // refractory underclay beneath coal or peat seams
  RedAlluvial = 3,         // iron-rich alluvial/glacial drift terracotta clay
  Count = 4,
};
constexpr std::size_t ClayTypeCount = static_cast<std::size_t>(ClayType::Count);
inline constexpr ClayType AllClayTypes[ClayTypeCount] = {
  ClayType::PrimaryKaolin, ClayType::SedimentaryGreyBlue, ClayType::Fireclay, ClayType::RedAlluvial,
};

struct ColorRgb {
  double r = 0.5, g = 0.5, b = 0.5;
};

// Physical parameters that feed the clay-forming and Pit Kiln code directly.
struct ClayPhysicalParams {
  double defaultMoisture = 0.20;       // wet-basis water mass fraction at workable plastic state
  double tauYPa = 10000.0;             // plastic yield threshold (Pa)
  double shrinkageRate = 0.08;         // linear drying + firing shrinkage, fraction of original length
  double ironOxideFraction = 0.03;     // mass fraction Fe2O3 equivalent, drives red/buff fired colour
  double fluxFraction = 0.03;          // mass fraction alkalis/alkaline earths, lowers vitrification temperature
  ColorRgb unfiredColor;               // fresh, moist clay colour
  ColorRgb firedColor;                 // oxidized Pit Kiln fired colour
  double safePitKilnTempC = 1000.0;    // highest safe Pit Kiln temperature (C) without bloating/slumping
  double maxWallThicknessM = 0.05;     // thickest safe wall for hand-formed pieces in a Pit Kiln
};

struct SurfaceIndicators {
  const char* vegetation = "";   // plants that favour this soil and drainage
  const char* slope = "";        // landform/slope clue
  const char* waterTable = "";   // depth-to-water clue
  ColorRgb soilTint;             // readable earth colour before digging
};

struct ClayDepositType {
  ClayType type = ClayType::PrimaryKaolin;
  const char* id = "";
  const char* name = "";
  const char* parentRock = "";
  const char* depositionalEnvironment = "";
  const char* formationSetting = "";
  double depthMinM = 0.0;          // typical shallowest seam-top depth below surface
  double depthMaxM = 0.0;          // typical deepest seam-top depth below surface
  double seamThicknessMinM = 0.0;  // typical seam thickness range
  double seamThicknessMaxM = 0.0;
  SurfaceIndicators indicators;
  ClayPhysicalParams physical;
  const char* source = "";         // geological/ceramic reference for the ranges and parameters
};

// The four researched clay types, indexed by ClayType.
const ClayDepositType* clayTypes();
const ClayDepositType& clayTypeInfo(ClayType type);
const char* clayTypeName(ClayType type);
ColorRgb firingColorShift(ClayType type);  // firedColor - unfiredColor component-wise

// One continuous sampled deposit within a column.
struct ClayDepositSample {
  ClayType type = ClayType::PrimaryKaolin;
  bool present = false;
  double signedThicknessM = 0.0;   // continuous signed thickness; <= 0 means barren
  double thicknessM = 0.0;         // max(0, signedThicknessM)
  double topY = 0.0;               // seam top height over sea (continuous even when barren)
  double bottomY = 0.0;            // topY - thicknessM
  double depthBelowSurfaceM = 0.0; // surfaceY - topY, clamped at zero
  double clayFraction = 0.0;       // 0..1 continuous fraction of the seam that is clay, 0 when barren
  double moisture = 0.0;           // effective moisture from the physical default plus depth variation
  double tauYPa = 0.0;             // effective plastic yield threshold
};

struct ClayColumnSample {
  bool valid = false;
  double x = 0.0, z = 0.0;   // chart-local metres
  double groundY = 0.0;      // ground height over sea
  ClayDepositSample layers[ClayTypeCount];
  int presentCount = 0;
};

// A continuous deposit field bound to one chart. Every sample is deterministic from the world seed, the type
// and chart-local (x, z). The same point always gives the same geometry at any planet radius.
class ClayField {
 public:
  ClayField(const WorldAdapter& world, const ChartFrame& chart, uint64_t seed = 0);

  double groundY(double x, double z) const;
  // Continuous signed seam thickness in metres: positive inside a lens/stratum, zero at the edge, negative outside.
  double thickness(ClayType type, double x, double z) const;
  // Continuous seam-top heightfield in metres over sea.
  double top_y(ClayType type, double x, double z) const;
  ClayDepositSample sample(ClayType type, double x, double z) const;
  ClayColumnSample column(double x, double z) const;

  const ChartFrame& chart() const { return chart_; }
  uint64_t seed() const { return seed_; }

 private:
  const WorldAdapter* world_ = nullptr;
  ChartFrame chart_{};
  uint64_t seed_ = 0;
};

// Deterministic world-gen sampling at a planet anchor. Resolves the anchor's chart and local coordinates.
ClayColumnSample sampleClayColumn(const WorldAdapter& world, const PlanetAnchor& anchor, uint64_t seed = 0);
// Convenience: picks the strongest present clay seam in a column, or false when no seam is present.
bool sampleDominantClay(const WorldAdapter& world, const PlanetAnchor& anchor, ClayDepositSample& out,
                        uint64_t seed = 0);

// Readable surface clues for field prospecting (no UI markers required).
struct ClaySurfaceClues {
  bool valid = false;
  double slopeDeg = 0.0;
  double waterTableDepthM = 0.0;  // estimated depth below the surface
  double wetness = 0.0;           // 0..1
  double temperatureC = 15.0;
  ColorRgb soilTint;
  const char* vegetation = "";
  ClayType likelyType = ClayType::PrimaryKaolin;
  double confidence = 0.0;        // 0..1 relative clue match
  double scores[ClayTypeCount] = {};  // 0..1 clue score for each type
};

// Samples terrain slope, estimated water table, climate and tinted soil, then scores each clay type from
// its documented indicators. yearAngleRad uses the sandbox seasons convention (0 at March equinox).
ClaySurfaceClues sampleSurfaceClues(const WorldAdapter& world, const PlanetAnchor& anchor, double yearAngleRad = 0.0,
                                    uint64_t seed = 0);

}  // namespace sandbox::clay
