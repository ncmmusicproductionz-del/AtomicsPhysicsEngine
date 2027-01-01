// Floating logs and tie-together rafts on the same submerged-hull physics as the boats.
//
// A single log is a closed cylindrical hull fed to sandbox::vehicle::Vessel: buoyancy, wave damping, drag,
// slamming and righting all come from the shared Vessel solver. A Raft ties several logs into one rigid hull;
// the first bundle is the first raft module, and more modules can be appended as more logs are tied on.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "adapter.h"
#include "vehicle.h"

namespace sandbox::wood_raft {

using vehicle::Vec3;
using vehicle::Vessel;
using vehicle::VesselControlInput;
using vehicle::VesselForces;
using vehicle::VesselSpec;
using vehicle::WaterQuery;

struct LogSpec {
  double radiusM = 0.18;
  double lengthM = 3.2;
  double densityKgM3 = 480.0;  // seasoned softwood; below water density so the log floats
};

double logVolumeM3(const LogSpec& log);
double logMassKg(const LogSpec& log);

// A pact of parallel logs tied side by side: the first raft module, or another module appended to the raft.
struct RaftModule {
  uint64_t id = 0;
  LogSpec log;
  int logCount = 4;        // logs across the module width
  int layers = 1;          // vertical layers of logs
  double gapM = 0.02;      // gap between log surfaces
};

// One log in raft-local coordinates (+x forward along the log axes, +y right, +z up).
struct PlacedLog {
  uint64_t id = 0;
  LogSpec spec;
  Vec3 centerLocal{};
  int module = 0;
};

// Hull for one log (closed cylinder along local +x), shared by the single-log and raft builders.
vehicle::HullSpec makeLogHull(const LogSpec& log, double waterDensityKgM3 = 1000.0);
vehicle::VesselSpec makeLogVesselSpec(const LogSpec& log, double waterDensityKgM3 = 1000.0);

// A tied raft: rigid Vessel hull composed of every log in every module.
class Raft {
 public:
  static constexpr int MaxModules = 8;
  static constexpr int MaxLogs = 64;

  void clear();
  // Starts a new raft from the first module. Each module needs at least one log and valid positive dimensions.
  bool create(const RaftModule& first);
  // Ties another module at the +x end of the raft (or at an explicit module origin x). Returns false if the
  // module is invalid or would exceed MaxModules / MaxLogs.
  bool appendModule(const RaftModule& module, double originX = kAutoPlace);
  bool appendSingleLog(const LogSpec& log, double originX = kAutoPlace);

  int moduleCount() const { return static_cast<int>(modules_.size()); }
  int logCount() const { return static_cast<int>(logs_.size()); }
  const std::vector<PlacedLog>& logs() const { return logs_; }
  const vehicle::HullSpec& hull() const { return spec_.hull; }
  const VesselSpec& spec() const { return spec_; }
  const Vessel& vessel() const { return vessel_; }
  Vessel& vessel() { return vessel_; }

  double totalMassKg() const { return spec_.hull.massKg; }
  double displacementAtWaterlineKg() const;  // full buoyancy of the hull volume at water density
  double buoyancyReserveKg() const;          // extra mass the raft can carry at the waterline
  double lengthM() const { return lengthM_; }
  double widthM() const { return widthM_; }
  double heightM() const { return heightM_; }

  // Resets the raft onto the water surface at `anchor` (COM at the sampled water height) facing `forward`.
  bool placeOnWater(const WaterQuery& water, const PlanetAnchor& anchor, const Vec3& forward, double timeSeconds = 0.0,
                    uint64_t id = 1);
  // Finds nearby open water and places the raft there.
  bool spawnNearWater(const WorldAdapter& world, const WaterQuery& water, const PlanetAnchor& nearAnchor,
                      double timeSeconds = 0.0, uint64_t id = 1);
  // Steps the raft with idle controls (no propulsion) on the shared boat hull solver.
  VesselForces step(const WaterQuery& water, double frameDt);
  VesselForces step(const WaterQuery& water, const VesselControlInput& control, double frameDt);

  static constexpr double kAutoPlace = -1.0e30;

 private:
  bool appendValid(const RaftModule& module) const;
  bool placeModule(const RaftModule& module, double originX);
  void rebuild();

  std::vector<RaftModule> modules_;
  std::vector<PlacedLog> logs_;
  VesselSpec spec_;
  Vessel vessel_;
  double lengthM_ = 0.0, widthM_ = 0.0, heightM_ = 0.0;
  double nextX_ = 0.0, minX_ = 0.0;
  uint64_t nextLogId_ = 1;
};

}  // namespace sandbox::wood_raft
