// Weather events driven by the global air-current model.
//
//   * Blizzards form in cold, snowy mountain regions, drift with the global wind, deposit continuous
//     Gaussian snow lobes on the surface and raise avalanche risk on steep slopes.
//   * Avalanches release when slope angle, snow depth and wind loading pass the risk threshold, then run
//     downslope and slow as they spend their runout.
//   * Sandstorms form in dry desert belts under strong winds, drift with the same global circulation, and
//     deposit sand downwind while lowering visibility.
//
// All event motion uses GlobalWindModel vectors. Snow and sand fields are continuous sums of smooth lobes
// in spherical angle space, with no grid cells or voxels.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "adapter.h"
#include "global_wind.h"

namespace sandbox::weather {

using Vec3 = global_wind::Vec3;
using global_wind::GlobalWindModel;
using global_wind::GlobalWindSpec;
using global_wind::WindSample;

enum class EventKind : uint8_t { None = 0, Blizzard = 1, Avalanche = 2, Sandstorm = 3 };
const char* eventKindName(EventKind kind);

struct WeatherConfig {
  GlobalWindSpec wind;
  bool autoSpawn = true;
  double mountainElevationM = 450.0;      // altitude contributing to cold/snowy mountain climate
  double snowTemperatureC = 2.0;          // below this, precipitation falls as snow
  double desertTemperatureC = 10.0;       // desert sandstorms need mild/warm ground
  double blizzardSnowRateMps = 0.0080;    // snow depth added per second at intensity 1 (metres)
  double sandDepositRateMps = 0.00080;    // sand depth added per second at intensity 1
  double snowMeltMpsPerC = 0.00012;       // melt per second per degree above freezing
  double snowDriftFraction = 0.18;        // lobe drift speed as a fraction of surface wind
  double sandDriftFraction = 0.45;
  double avalancheSlopeMinDeg = 26.0;
  double avalancheSlopeMaxDeg = 56.0;
  double avalancheRiskThreshold = 0.58;
  double avalancheCooldownS = 25.0;
  double advectionFraction = 0.62;        // weather-system speed as a fraction of surface wind
  double maxLobes = 160.0;
};

struct SiteConditions {
  bool valid = false;
  double groundY = 0.0;
  double slopeDeg = 0.0;
  Vec3 downslopePlanet{};   // tangent unit vector pointing down the local fall line
  double temperatureC = 15.0;
  double cold = 0.0;        // 0..1 snowy/cold factor
  double desert = 0.0;      // 0..1 dry desert factor
  bool snowyMountain = false;
  bool desertRegion = false;
};

// Terrain slope and climate from the world adapter, global wind axis and time of year.
SiteConditions sampleSiteConditions(const WorldAdapter& world, const PlanetAnchor& anchor, double yearAngleRad,
                                    const GlobalWindSpec& windSpec);

struct ActiveEvent {
  uint64_t id = 0;
  EventKind kind = EventKind::None;
  Vec3 center{};            // unit direction of event centre
  double radiusM = 600.0;
  double strength = 0.0;    // 0..3
  double remainingS = 0.0;
  double elapsedS = 0.0;
};

struct SnowLobe {
  Vec3 center{};            // unit direction
  double sigmaM = 120.0;    // Gaussian radius on the surface
  double peakDepthM = 0.0;  // depth at lobe centre
  double ageS = 0.0;
};

struct SandLobe {
  Vec3 center{};
  double sigmaM = 140.0;
  double peakDepthM = 0.0;
  double ageS = 0.0;
};

struct AvalancheEvent {
  uint64_t id = 0;
  Vec3 center{};            // current unit direction of the moving slab
  Vec3 start{};             // release unit direction
  Vec3 direction{};         // downslope tangent unit vector
  double slopeDeg = 35.0;
  double speedMps = 2.0;
  double runoutRemainingM = 60.0;
  double runoutTotalM = 60.0;
  double volumeM3 = 200.0;
  double ageS = 0.0;
  double remainingS = 18.0;
};

// Physical slope/snow/wind avalanche risk factor. Returns 0 outside the unstable slope window and rises
// with snow depth (above a 0.15 m slab base) and wind loading.
double avalancheRisk(double slopeDeg, double snowDepthM, double windSpeedMps);

// Saltation flux (kg / m^2 / s) from wind above the ~4 m/s sand threshold.
double sandSaltationFluxKgPerM2S(double windSpeedMps, double stormIntensity = 1.0);

class WeatherEvents {
 public:
  explicit WeatherEvents(const WeatherConfig& config = {}, uint64_t seed = 0);

  void reset(const WeatherConfig& config, uint64_t seed);
  void clearEvents();

  // Advances the global wind phase, advects active events with the wind, accumulates or melts snow and sand,
  // releases avalanches on unstable slopes and optionally spawns new events from the local climate.
  void step(const WorldAdapter& world, const PlanetAnchor& viewer, double timeSeconds, double yearAngleRad, double dt,
            const SiteConditions* overrideSite = nullptr);

  const GlobalWindModel& windModel() const { return wind_; }
  WindSample windAt(const PlanetAnchor& anchor, double timeSeconds) const;
  WindSample windAt(const Vec3& dir, double timeSeconds) const;

  // Manual spawners used by the engine visual hook and by tests. Return the event id, 0 on invalid input.
  uint64_t spawnBlizzard(const Vec3& centerDir, double radiusM, double strength, double durationS);
  uint64_t spawnSandstorm(const Vec3& centerDir, double radiusM, double strength, double durationS);
  bool triggerAvalanche(const Vec3& startDir, double slopeDeg, double snowDepthM, const Vec3& downslopePlanet,
                        double strength = 1.0);

  // Adds a smooth accumulation lobe directly (also used by gradual snowfall/deposition).
  void addSnow(const Vec3& centerDir, double sigmaM, double peakDepthM);
  void addSand(const Vec3& centerDir, double sigmaM, double peakDepthM);

  double snowDepthAt(const PlanetAnchor& anchor) const;
  double snowDepthAt(const Vec3& dir) const;
  double sandDepthAt(const PlanetAnchor& anchor) const;
  double sandDepthAt(const Vec3& dir) const;
  double eventIntensityAt(const Vec3& dir, EventKind kind) const;
  double eventIntensityAt(const PlanetAnchor& anchor, EventKind kind) const;
  double visibilityAt(const PlanetAnchor& anchor, double timeSeconds) const;
  double sandstormIntensityAt(const PlanetAnchor& anchor) const { return eventIntensityAt(anchor, EventKind::Sandstorm); }
  double blizzardIntensityAt(const PlanetAnchor& anchor) const { return eventIntensityAt(anchor, EventKind::Blizzard); }

  const std::vector<ActiveEvent>& activeEvents() const { return events_; }
  const std::vector<SnowLobe>& snowLobes() const { return snow_; }
  const std::vector<SandLobe>& sandLobes() const { return sand_; }
  const std::vector<AvalancheEvent>& avalanches() const { return avalanches_; }
  const WeatherConfig& config() const { return config_; }
  uint64_t seed() const { return seed_; }
  uint64_t avalancheCount() const { return avalancheCount_; }

 private:
  void updateWindModel(double yearAngleRad);
  void driftLobes(double dt, double timeSeconds);
  void trimLobes();

  WeatherConfig config_;
  uint64_t seed_ = 0;
  GlobalWindModel wind_;
  std::vector<ActiveEvent> events_;
  std::vector<SnowLobe> snow_;
  std::vector<SandLobe> sand_;
  std::vector<AvalancheEvent> avalanches_;
  uint64_t nextEventId_ = 1;
  uint64_t avalancheCount_ = 0;
  double autoTimerS_ = 0.0;
  double avalancheCooldownS_ = 0.0;
  double lastYearAngle_ = 1.0e30;
};

}  // namespace sandbox::weather
