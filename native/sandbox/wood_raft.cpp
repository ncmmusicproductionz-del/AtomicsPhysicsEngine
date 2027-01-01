#include "wood_raft.h"

#include <algorithm>
#include <cmath>

namespace sandbox::wood_raft {
namespace {

constexpr double Pi = 3.14159265358979323846;
constexpr int HullSides = 10;

bool validLog(const LogSpec& log) {
  return std::isfinite(log.radiusM) && std::isfinite(log.lengthM) && std::isfinite(log.densityKgM3) &&
         log.radiusM >= 0.03 && log.radiusM <= 0.45 && log.lengthM >= 0.8 && log.lengthM <= 12.0 &&
         log.densityKgM3 > 80.0 && log.densityKgM3 < 990.0;
}

void addLogGeometry(vehicle::HullSpec& hull, const LogSpec& log, const Vec3& center) {
  const int sides = HullSides;
  const double r = log.radiusM, halfLen = 0.5 * log.lengthM;
  const uint32_t base = static_cast<uint32_t>(hull.verticesLocal.size());
  // Two rings: -x end and +x end.
  for (int end = 0; end < 2; end++) {
    const double x = (end == 0 ? -halfLen : halfLen) + center.x;
    for (int j = 0; j < sides; j++) {
      const double a = 2.0 * Pi * static_cast<double>(j) / static_cast<double>(sides);
      hull.verticesLocal.push_back({ x, center.y + r * std::cos(a), center.z + r * std::sin(a) });
    }
  }
  const uint32_t capNeg = static_cast<uint32_t>(hull.verticesLocal.size());
  hull.verticesLocal.push_back({ -halfLen + center.x, center.y, center.z });
  const uint32_t capPos = static_cast<uint32_t>(hull.verticesLocal.size());
  hull.verticesLocal.push_back({ halfLen + center.x, center.y, center.z });
  for (int j = 0; j < sides; j++) {
    const uint32_t j0 = base + static_cast<uint32_t>(j);
    const uint32_t j1 = base + static_cast<uint32_t>((j + 1) % sides);
    const uint32_t k0 = j0 + static_cast<uint32_t>(sides);
    const uint32_t k1 = j1 + static_cast<uint32_t>(sides);
    // Side quads: outward radial normal (tangent x axial = radial outward).
    hull.triangles.push_back({ j0, j1, k1 });
    hull.triangles.push_back({ j0, k1, k0 });
    // End caps: +x faces +x, -x faces -x.
    hull.triangles.push_back({ capPos, k0, k1 });
    hull.triangles.push_back({ capNeg, j1, j0 });
  }
}

}  // namespace

double logVolumeM3(const LogSpec& log) {
  if (!validLog(log)) return 0.0;
  return Pi * log.radiusM * log.radiusM * log.lengthM;
}

double logMassKg(const LogSpec& log) {
  return logVolumeM3(log) * log.densityKgM3;
}

vehicle::HullSpec makeLogHull(const LogSpec& log, double waterDensityKgM3) {
  vehicle::HullSpec hull;
  if (!validLog(log)) return hull;
  const double mass = logMassKg(log);
  const double r = log.radiusM, L = log.lengthM;
  const double rho = std::isfinite(waterDensityKgM3) && waterDensityKgM3 > 0.0 ? waterDensityKgM3 : 1000.0;
  hull.massKg = mass;
  // Solid cylinder about its centre: Ix along axis = m r^2 / 2; Iy/Iz across = m (3 r^2 + L^2) / 12.
  hull.Ixx = 0.5 * mass * r * r;
  hull.Iyy = mass * (3.0 * r * r + L * L) / 12.0;
  hull.Izz = hull.Iyy;
  hull.comLocal = { 0.0, 0.0, 0.0 };
  addLogGeometry(hull, log, { 0.0, 0.0, 0.0 });
  hull.waterDensityKgM3 = rho;
  hull.pressureDragCd = 0.95;
  hull.suctionDragCd = 0.15;
  hull.skinDragCd = 0.035;
  hull.planingLiftCl = 0.0;  // no planing for a log
  hull.slammingCoeff = 0.25;
  hull.hullSpeedMps = 0.0;
  hull.waveMakingCdA = 0.0;
  hull.forwardDragCdA = 0.03;
  hull.sideDragCdA = 0.30;
  hull.linearWaterDamping = std::max(14.0, mass * 0.08);
  hull.angularWaterDamping = std::max(24.0, hull.Iyy * 0.18);
  hull.sleepDelay = 1.2;
  hull.sleepSpeed = 0.06;
  hull.sleepAngularSpeed = 0.08;
  return hull;
}

vehicle::VesselSpec makeLogVesselSpec(const LogSpec& log, double waterDensityKgM3) {
  VesselSpec spec;
  spec.type = vehicle::VesselType::Boat;  // boat hull class, but no propulsion: a log only drifts and floats
  spec.hull = makeLogHull(log, waterDensityKgM3);
  spec.boat.maxPropThrustN = 0.0;
  spec.boat.propWashSpeedMps = 0.0;
  spec.boat.rudderAreaM2 = 0.0;
  return spec;
}

void Raft::clear() {
  modules_.clear();
  logs_.clear();
  spec_ = VesselSpec{};
  vessel_ = Vessel{};
  lengthM_ = widthM_ = heightM_ = 0.0;
  nextX_ = minX_ = 0.0;
  nextLogId_ = 1;
}

bool Raft::appendValid(const RaftModule& module) const {
  if (static_cast<int>(modules_.size()) >= MaxModules) return false;
  if (!validLog(module.log)) return false;
  if (module.logCount < 1 || module.logCount > 16) return false;
  if (module.layers < 1 || module.layers > 4) return false;
  if (!std::isfinite(module.gapM) || module.gapM < -0.01 || module.gapM > 0.5) return false;
  if (logCount() + module.logCount * module.layers > MaxLogs) return false;
  return true;
}

bool Raft::create(const RaftModule& first) {
  if (!appendValid(first)) return false;
  clear();
  return placeModule(first, 0.0);
}

bool Raft::appendModule(const RaftModule& module, double originX) {
  if (modules_.empty()) return create(module);
  if (!appendValid(module)) return false;
  const double autoX = nextX_ + 0.5 * module.log.lengthM + 0.03;
  const double x = originX == kAutoPlace ? autoX : originX;
  if (!std::isfinite(x)) return false;
  return placeModule(module, x);
}

bool Raft::appendSingleLog(const LogSpec& log, double originX) {
  RaftModule module;
  module.id = modules_.empty() ? 1 : modules_.back().id + 1;
  module.log = log;
  module.logCount = 1;
  module.layers = 1;
  return appendModule(module, originX);
}

bool Raft::placeModule(const RaftModule& module, double originX) {
  const int moduleIndex = moduleCount();
  const double diameter = 2.0 * module.log.radiusM;
  const double spacing = diameter + module.gapM;
  const double r = module.log.radiusM;
  const double halfLen = 0.5 * module.log.lengthM;
  // Keep the raft centred vertically on the first module's mid-height; later layers stack symmetrically.
  RaftModule placed = module;
  if (placed.id == 0) placed.id = modules_.empty() ? 1 : modules_.back().id + 1;
  for (int layer = 0; layer < module.layers; layer++) {
    for (int i = 0; i < module.logCount; i++) {
      const double cy = (static_cast<double>(i) - 0.5 * static_cast<double>(module.logCount - 1)) * spacing;
      const double cz = (static_cast<double>(layer) - 0.5 * static_cast<double>(module.layers - 1)) * spacing;
      PlacedLog pl;
      pl.id = nextLogId_++;
      pl.spec = module.log;
      pl.centerLocal = { originX, cy, cz };
      pl.module = moduleIndex;
      logs_.push_back(pl);
    }
  }
  modules_.push_back(placed);
  if (moduleCount() == 1) {
    minX_ = originX - halfLen;
    nextX_ = originX + halfLen;
  } else {
    minX_ = std::min(minX_, originX - halfLen);
    nextX_ = std::max(nextX_, originX + halfLen);
  }
  (void)r;
  rebuild();
  return true;
}

void Raft::rebuild() {
  vehicle::HullSpec hull;
  double totalMass = 0.0;
  Vec3 weighted{};
  hull.waterDensityKgM3 = 1000.0;  // fresh water default; lakes and rivers
  double minX = 1e30, maxX = -1e30, minY = 1e30, maxY = -1e30, minZ = 1e30, maxZ = -1e30;
  for (const PlacedLog& pl : logs_) {
    const double m = logMassKg(pl.spec);
    if (!(m > 0.0)) continue;
    addLogGeometry(hull, pl.spec, pl.centerLocal);
    totalMass += m;
    weighted = weighted + pl.centerLocal * m;
    const double r = pl.spec.radiusM, h = 0.5 * pl.spec.lengthM;
    minX = std::min(minX, pl.centerLocal.x - h);
    maxX = std::max(maxX, pl.centerLocal.x + h);
    minY = std::min(minY, pl.centerLocal.y - r);
    maxY = std::max(maxY, pl.centerLocal.y + r);
    minZ = std::min(minZ, pl.centerLocal.z - r);
    maxZ = std::max(maxZ, pl.centerLocal.z + r);
  }
  if (!(totalMass > 0.0)) return;
  const Vec3 com = weighted / totalMass;
  hull.comLocal = com;
  // Approximate diagonal inertia of the tied bundle about the raft COM.
  double Ixx = 0.0, Iyy = 0.0, Izz = 0.0;
  for (const PlacedLog& pl : logs_) {
    const double m = logMassKg(pl.spec);
    const double r = pl.spec.radiusM, L = pl.spec.lengthM;
    const Vec3 d = pl.centerLocal - com;
    Ixx += 0.5 * m * r * r + m * (d.y * d.y + d.z * d.z);
    Iyy += m * (3.0 * r * r + L * L) / 12.0 + m * (d.x * d.x + d.z * d.z);
    Izz += m * (3.0 * r * r + L * L) / 12.0 + m * (d.x * d.x + d.y * d.y);
  }
  // Lashings/rope: a small extra mass at the COM, no volume.
  const double lashingMass = 1.2 * static_cast<double>(std::max(0, moduleCount() - 1)) +
                             0.35 * static_cast<double>(logCount());
  hull.massKg = totalMass + lashingMass;
  hull.Ixx = std::max(1.0, Ixx);
  hull.Iyy = std::max(1.0, Iyy);
  hull.Izz = std::max(1.0, Izz);
  hull.pressureDragCd = 1.0;
  hull.suctionDragCd = 0.15;
  hull.skinDragCd = 0.04;
  hull.planingLiftCl = 0.0;  // a raft does not plane
  hull.slammingCoeff = 0.30;
  hull.hullSpeedMps = 0.0;
  hull.waveMakingCdA = 0.0;
  hull.forwardDragCdA = 0.04;
  hull.sideDragCdA = 0.55;
  hull.linearWaterDamping = std::max(24.0, hull.massKg * 0.07);
  hull.angularWaterDamping = std::max(40.0, hull.Iyy * 0.15);
  hull.sleepDelay = 1.4;
  hull.sleepSpeed = 0.05;
  hull.sleepAngularSpeed = 0.06;

  spec_ = VesselSpec{};
  spec_.type = vehicle::VesselType::Boat;
  spec_.hull = hull;
  spec_.boat.maxPropThrustN = 0.0;  // no motor: a raft drifts, poles or is towed by another craft
  spec_.boat.propWashSpeedMps = 0.0;
  spec_.boat.rudderAreaM2 = 0.0;
  vessel_.setSpec(spec_);
  lengthM_ = maxX - minX;
  widthM_ = maxY - minY;
  heightM_ = maxZ - minZ;
}

double Raft::displacementAtWaterlineKg() const {
  // Buoyancy equals the mass of displaced water; logs are the only closed volume.
  double volume = 0.0;
  for (const PlacedLog& pl : logs_) volume += logVolumeM3(pl.spec);
  return volume * spec_.hull.waterDensityKgM3;
}

double Raft::buoyancyReserveKg() const { return std::max(0.0, displacementAtWaterlineKg() - totalMassKg()); }

bool Raft::placeOnWater(const WaterQuery& water, const PlanetAnchor& anchor, const Vec3& forward, double timeSeconds,
                        uint64_t id) {
  if (logs_.empty() || spec_.hull.verticesLocal.empty()) return false;
  const Vec3 n = vehicle::normalized(Vec3{ anchor.nx, anchor.ny, anchor.nz });
  PlanetAnchor at = anchor;
  PlanetAnchor sampleAnchor{ n.x, n.y, n.z, 0.0 };
  vehicle::WaterSample ws;
  if (!water.sampleWater(sampleAnchor, timeSeconds, ws) || !ws.valid) return false;
  at.nx = n.x;
  at.ny = n.y;
  at.nz = n.z;
  at.height = ws.height + spec_.hull.comLocal.z;
  const Vec3 fwd = vehicle::lengthOf(forward) > 1e-9 ? forward : Vec3{ 0, 0, 1 };
  vessel_.setSpec(spec_);
  vessel_.reset(at, vehicle::orientationFromUpForward(n, fwd), id, 0);
  return true;
}

bool Raft::spawnNearWater(const WorldAdapter& world, const WaterQuery& water, const PlanetAnchor& nearAnchor,
                          double timeSeconds, uint64_t id) {
  PlanetAnchor found{};
  if (!vehicle::findOpenWater(world, water, nearAnchor, found, timeSeconds)) return false;
  double ax[3] = {}, az[3] = {};
  world.axesAt(found, ax, az);
  return placeOnWater(water, found, Vec3{ ax[0], ax[1], ax[2] }, timeSeconds, id);
}

VesselForces Raft::step(const WaterQuery& water, double frameDt) {
  return vessel_.step(VesselControlInput{}, water, frameDt);
}

VesselForces Raft::step(const WaterQuery& water, const VesselControlInput& control, double frameDt) {
  return vessel_.step(control, water, frameDt);
}

}  // namespace sandbox::wood_raft
