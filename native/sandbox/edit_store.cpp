#include "edit_store.h"

#include <algorithm>
#include <cmath>

namespace sandbox {
namespace {

LookupKey keyOf(double radius, const PlanetAnchor& a) {
  const double s = radius / LookupStep;
  return LookupKey{ static_cast<int64_t>(std::floor(a.nx * s)), static_cast<int64_t>(std::floor(a.ny * s)),
                    static_cast<int64_t>(std::floor(a.nz * s)) };
}

int reachOf(double tolerance) {
  if (!(tolerance >= 0) || !std::isfinite(tolerance)) return -1;
  return std::max(1, static_cast<int>(std::ceil(tolerance / LookupStep)));
}

bool finiteAnchor(const PlanetAnchor& a) {
  return std::isfinite(a.nx) && std::isfinite(a.ny) && std::isfinite(a.nz) && std::isfinite(a.height) &&
         (a.nx * a.nx + a.ny * a.ny + a.nz * a.nz) > 1e-12;
}

double anchorDistance(const WorldAdapter& world, const PlanetAnchor& a, const PlanetAnchor& b) {
  const double s = world.distanceMeters(a, b), h = a.height - b.height;
  return std::sqrt(s * s + h * h);
}

PlanetAnchor midAnchor(const PlanetAnchor& a, const PlanetAnchor& b) {
  PlanetAnchor m;
  const double x = a.nx + b.nx, y = a.ny + b.ny, z = a.nz + b.nz;
  const double l = std::sqrt(x * x + y * y + z * z);
  if (l > 1e-12) {
    m.nx = x / l;
    m.ny = y / l;
    m.nz = z / l;
  } else {
    m = a;
  }
  m.height = 0.5 * (a.height + b.height);
  return m;
}

bool finiteDirectionDepth(double nx, double ny, double nz, double depth) {
  return std::isfinite(nx) && std::isfinite(ny) && std::isfinite(nz) && std::isfinite(depth) &&
         (nx * nx + ny * ny + nz * nz) > 1e-12 && depth >= 0.0;
}

bool finiteDirection(double nx, double ny, double nz) {
  return std::isfinite(nx) && std::isfinite(ny) && std::isfinite(nz) &&
         (nx * nx + ny * ny + nz * nz) > 1e-12;
}

PlanetAnchor excavationAnchor(const ExcavationRecord& e) { return PlanetAnchor{ e.nx, e.ny, e.nz, 0.0 }; }

double excavationDistance(const WorldAdapter& world, const ExcavationRecord& a, const ExcavationRecord& b) {
  const double surface = world.distanceMeters(excavationAnchor(a), excavationAnchor(b));
  const double dd = a.depth - b.depth;
  return std::sqrt(surface * surface + dd * dd);
}

double pointSegmentDistance(const double p[3], const double a[3], const double b[3]) {
  const double vx = b[0] - a[0], vy = b[1] - a[1], vz = b[2] - a[2];
  const double wx = p[0] - a[0], wy = p[1] - a[1], wz = p[2] - a[2];
  const double vv = vx * vx + vy * vy + vz * vz;
  double t = vv > 0 ? (wx * vx + wy * vy + wz * vz) / vv : 0.0;
  t = std::clamp(t, 0.0, 1.0);
  const double dx = wx - vx * t, dy = wy - vy * t, dz = wz - vz * t;
  return std::sqrt(dx * dx + dy * dy + dz * dz);
}

template <class Fn>
void forNeighbors(const LookupKey& k, int reach, Fn&& fn) {
  for (int dx = -reach; dx <= reach; dx++)
    for (int dy = -reach; dy <= reach; dy++)
      for (int dz = -reach; dz <= reach; dz++) fn(LookupKey{ k.x + dx, k.y + dy, k.z + dz });
}

}  // namespace

std::size_t LookupKeyHash::operator()(const LookupKey& k) const noexcept {
  uint64_t h = 0xcbf29ce484222325ull;
  auto mix = [&](int64_t v) {
    uint64_t z = static_cast<uint64_t>(v);
    z ^= z >> 30;
    z *= 0xbf58476d1ce4e5b9ull;
    z ^= z >> 27;
    z *= 0x94d049bb133111ebull;
    z ^= z >> 31;
    h ^= z + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
  };
  mix(k.x);
  mix(k.y);
  mix(k.z);
  return static_cast<std::size_t>(h);
}

bool EditStore::addBulk(const WorldAdapter& world, BulkEdit& edit) {
  if (!isBulk(edit.material) || !std::isfinite(edit.amount) || edit.amount <= 0 || !finiteAnchor(edit.anchor))
    return false;
  edit.body = static_cast<uint8_t>(world.body());
  if (findBulkNear(world, edit.anchor) != nullptr) return false;
  edit.id = ++nextId_;
  edit.revision = ++revision_;
  const LookupKey k = keyOf(world.radius(), edit.anchor);
  bulk_[k].push_back(edit);
  bulkKeyOf_[edit.id] = k;
  bulkCount_++;
  return true;
}

const BulkEdit* EditStore::findBulkNear(const WorldAdapter& world, const PlanetAnchor& anchor, double tolerance) const {
  const int reach = reachOf(tolerance);
  if (reach < 0 || !finiteAnchor(anchor)) return nullptr;
  const LookupKey k = keyOf(world.radius(), anchor);
  const BulkEdit* best = nullptr;
  double bestD = tolerance;
  forNeighbors(k, reach, [&](const LookupKey& nk) {
    auto it = bulk_.find(nk);
    if (it == bulk_.end()) return;
    for (const BulkEdit& r : it->second) {
      if (r.body != static_cast<uint8_t>(world.body())) continue;
      const double d = anchorDistance(world, anchor, r.anchor);
      if (d <= tolerance && (best == nullptr || d < bestD)) {
        best = &r;
        bestD = d;
      }
    }
  });
  return best;
}

const BulkEdit* EditStore::findDepositNear(const WorldAdapter& world, const PlanetAnchor& anchor,
                                           double tolerance) const {
  const int reach = reachOf(tolerance);
  if (reach < 0 || !finiteAnchor(anchor)) return nullptr;
  const LookupKey k = keyOf(world.radius(), anchor);
  const BulkEdit* best = nullptr;
  double bestD = tolerance;
  forNeighbors(k, reach, [&](const LookupKey& nk) {
    auto it = bulk_.find(nk);
    if (it == bulk_.end()) return;
    for (const BulkEdit& r : it->second) {
      if (r.kind != EditKind::Deposited || r.body != static_cast<uint8_t>(world.body())) continue;
      const double d = anchorDistance(world, anchor, r.anchor);
      if (d <= tolerance && (best == nullptr || d < bestD)) {
        best = &r;
        bestD = d;
      }
    }
  });
  return best;
}

const BulkEdit* EditStore::findDepositUnder(const WorldAdapter& world, const PlanetAnchor& anchor, double radius,
                                            bool looseOnly) const {
  const int reach = reachOf(radius);
  if (reach < 0 || !finiteAnchor(anchor)) return nullptr;
  const LookupKey k = keyOf(world.radius(), anchor);
  const uint8_t body = static_cast<uint8_t>(world.body());
  PlanetAnchor flat = anchor;
  flat.height = 0.0;
  const BulkEdit* best = nullptr;
  double bestD = 0;
  forNeighbors(k, reach, [&](const LookupKey& nk) {
    auto it = bulk_.find(nk);
    if (it == bulk_.end()) return;
    for (const BulkEdit& r : it->second) {
      if (r.kind != EditKind::Deposited || r.body != body) continue;
      if (looseOnly && !r.loose) continue;
      PlanetAnchor rf = r.anchor;
      rf.height = 0.0;
      if (world.distanceMeters(flat, rf) > radius) continue;
      const double d = anchorDistance(world, anchor, r.anchor);
      if (best == nullptr || d < bestD) {
        best = &r;
        bestD = d;
      }
    }
  });
  return best;
}

const BulkEdit* EditStore::findRemovedUnder(const WorldAdapter& world, const PlanetAnchor& anchor, double radius) const {
  const int reach = reachOf(radius);
  if (reach < 0 || !finiteAnchor(anchor)) return nullptr;
  const LookupKey k = keyOf(world.radius(), anchor);
  const uint8_t body = static_cast<uint8_t>(world.body());
  PlanetAnchor flat = anchor;
  flat.height = 0.0;
  const BulkEdit* best = nullptr;
  double bestD = 0;
  forNeighbors(k, reach, [&](const LookupKey& nk) {
    auto it = bulk_.find(nk);
    if (it == bulk_.end()) return;
    for (const BulkEdit& r : it->second) {
      if (r.kind != EditKind::Removed || r.body != body) continue;
      PlanetAnchor rf = r.anchor;
      rf.height = 0.0;
      if (world.distanceMeters(flat, rf) > radius) continue;
      const double d = anchorDistance(world, anchor, r.anchor);
      if (best == nullptr || d < bestD) {
        best = &r;
        bestD = d;
      }
    }
  });
  return best;
}

double EditStore::removedDepthNear(const WorldAdapter& world, const PlanetAnchor& anchor, double radius) const {
  if (!finiteAnchor(anchor) || !std::isfinite(radius) || !(radius >= 0.0)) return 0.0;
  const int reach = reachOf(radius);
  if (reach < 0) return 0.0;
  const LookupKey k = keyOf(world.radius(), anchor);
  PlanetAnchor flat = anchor;
  flat.height = 0.0;
  double deepest = 0.0;
  forNeighbors(k, reach, [&](const LookupKey& nk) {
    auto it = bulk_.find(nk);
    if (it == bulk_.end()) return;
    for (const BulkEdit& r : it->second) {
      if (r.kind != EditKind::Removed || r.body != static_cast<uint8_t>(world.body())) continue;
      if (world.distanceMeters(flat, r.anchor) > radius) continue;
      PlanetAnchor rf = r.anchor;
      rf.height = 0.0;
      const double surface = world.groundHeight(rf);
      if (!std::isfinite(surface)) continue;
      const double depth = surface - r.anchor.height;
      if (depth > deepest) deepest = depth;
    }
  });
  return deepest;
}

bool EditStore::removeBulk(uint64_t id) {
  auto k = bulkKeyOf_.find(id);
  if (k == bulkKeyOf_.end()) return false;
  auto bucket = bulk_.find(k->second);
  if (bucket == bulk_.end()) return false;
  auto& v = bucket->second;
  auto r = std::find_if(v.begin(), v.end(), [id](const BulkEdit& e) { return e.id == id; });
  if (r == v.end()) return false;
  v.erase(r);
  if (v.empty()) bulk_.erase(bucket);
  bulkKeyOf_.erase(k);
  bulkCount_--;
  ++revision_;
  return true;
}

std::vector<BulkEdit> EditStore::bulkRecords(const WorldAdapter& world) const {
  std::vector<BulkEdit> out;
  const uint8_t body = static_cast<uint8_t>(world.body());
  for (const auto& [key, bucket] : bulk_) {
    (void)key;
    for (const BulkEdit& r : bucket) {
      if (r.body == body) out.push_back(r);
    }
  }
  std::sort(out.begin(), out.end(), [](const BulkEdit& a, const BulkEdit& b) { return a.id < b.id; });
  return out;
}

bool EditStore::addLog(const WorldAdapter& world, LogRecord& log) {
  if (!finiteAnchor(log.a) || !finiteAnchor(log.b)) return false;
  if (!std::isfinite(log.length) || log.length <= 0 || !std::isfinite(log.radius) || log.radius <= 0) return false;
  if (!(world.distanceMeters(log.a, log.b) > 0)) return false;
  log.body = static_cast<uint8_t>(world.body());
  const PlanetAnchor mid = midAnchor(log.a, log.b);
  if (findLogNear(world, mid) != nullptr) return false;
  log.id = ++nextId_;
  log.revision = ++revision_;
  const LookupKey k = keyOf(world.radius(), mid);
  logs_[k].push_back(log);
  logKeyOf_[log.id] = k;
  logCount_++;
  return true;
}

std::vector<LogRecord> EditStore::logRecords(const WorldAdapter& world) const {
  std::vector<LogRecord> out;
  const uint8_t body = static_cast<uint8_t>(world.body());
  for (const auto& [key, bucket] : logs_) {
    (void)key;
    for (const LogRecord& r : bucket) {
      if (r.body == body) out.push_back(r);
    }
  }
  std::sort(out.begin(), out.end(), [](const LogRecord& a, const LogRecord& b) { return a.id < b.id; });
  return out;
}

double EditStore::distanceToLog(const WorldAdapter& world, const LogRecord& log, const PlanetAnchor& anchor) const {
  double q[3], a[3], b[3];
  world.planetPoint(anchor, q[0], q[1], q[2]);
  world.planetPoint(log.a, a[0], a[1], a[2]);
  world.planetPoint(log.b, b[0], b[1], b[2]);
  return pointSegmentDistance(q, a, b);
}

const LogRecord* EditStore::findLogNear(const WorldAdapter& world, const PlanetAnchor& anchor,
                                        double tolerance) const {
  const int reach = reachOf(tolerance);
  if (reach < 0 || !finiteAnchor(anchor)) return nullptr;
  const LookupKey k = keyOf(world.radius(), anchor);
  const LogRecord* best = nullptr;
  double bestD = tolerance;
  forNeighbors(k, reach, [&](const LookupKey& nk) {
    auto it = logs_.find(nk);
    if (it == logs_.end()) return;
    for (const LogRecord& r : it->second) {
      if (r.body != static_cast<uint8_t>(world.body())) continue;
      const double d = distanceToLog(world, r, anchor);
      if (d <= tolerance && (best == nullptr || d < bestD)) {
        best = &r;
        bestD = d;
      }
    }
  });
  return best;
}

bool EditStore::removeLog(uint64_t id) {
  auto k = logKeyOf_.find(id);
  if (k == logKeyOf_.end()) return false;
  auto bucket = logs_.find(k->second);
  if (bucket == logs_.end()) return false;
  auto& v = bucket->second;
  auto r = std::find_if(v.begin(), v.end(), [id](const LogRecord& e) { return e.id == id; });
  if (r == v.end()) return false;
  v.erase(r);
  if (v.empty()) logs_.erase(bucket);
  logKeyOf_.erase(k);
  logCount_--;
  ++revision_;
  return true;
}

bool EditStore::addExcavation(const WorldAdapter& world, ExcavationRecord& node) {
  if (!finiteDirectionDepth(node.nx, node.ny, node.nz, node.depth) || !std::isfinite(node.radius) ||
      !(node.radius > 0.0)) {
    return false;
  }
  node.kind = static_cast<uint8_t>(ExcavationKind::Shaft);
  node.height = 0.0;
  node.collapse = 0.0;
  node.body = static_cast<uint8_t>(world.body());
  if (findExcavationNear(world, node) != nullptr) return false;
  node.id = ++nextId_;
  node.revision = ++revision_;
  const LookupKey k = keyOf(world.radius(), excavationAnchor(node));
  excavations_[k].push_back(node);
  excavationKeyOf_[node.id] = k;
  excavationCount_++;
  return true;
}

const ExcavationRecord* EditStore::findExcavationNear(const WorldAdapter& world, const ExcavationRecord& probe,
                                                      double tolerance) const {
  const int reach = reachOf(tolerance);
  if (reach < 0 || !finiteDirectionDepth(probe.nx, probe.ny, probe.nz, probe.depth)) return nullptr;
  const LookupKey k = keyOf(world.radius(), excavationAnchor(probe));
  const ExcavationRecord* best = nullptr;
  double bestD = tolerance;
  forNeighbors(k, reach, [&](const LookupKey& nk) {
    auto it = excavations_.find(nk);
    if (it == excavations_.end()) return;
    for (const ExcavationRecord& r : it->second) {
      if (r.body != static_cast<uint8_t>(world.body())) continue;
      if (r.kind != static_cast<uint8_t>(ExcavationKind::Shaft)) continue;
      const double d = excavationDistance(world, probe, r);
      if (d <= tolerance && (best == nullptr || d < bestD)) {
        best = &r;
        bestD = d;
      }
    }
  });
  return best;
}

bool EditStore::removeExcavation(uint64_t id) {
  auto k = excavationKeyOf_.find(id);
  if (k == excavationKeyOf_.end()) return false;
  auto bucket = excavations_.find(k->second);
  if (bucket == excavations_.end()) return false;
  auto& v = bucket->second;
  auto r = std::find_if(v.begin(), v.end(), [id](const ExcavationRecord& e) { return e.id == id; });
  if (r == v.end()) return false;
  v.erase(r);
  if (v.empty()) excavations_.erase(bucket);
  excavationKeyOf_.erase(k);
  excavationCount_--;
  ++revision_;
  return true;
}

std::vector<ExcavationRecord> EditStore::excavationRecords(const WorldAdapter& world) const {
  std::vector<ExcavationRecord> out;
  const uint8_t body = static_cast<uint8_t>(world.body());
  for (const auto& [key, bucket] : excavations_) {
    (void)key;
    for (const ExcavationRecord& r : bucket) {
      if (r.body == body) out.push_back(r);
    }
  }
  std::sort(out.begin(), out.end(),
            [](const ExcavationRecord& a, const ExcavationRecord& b) { return a.id < b.id; });
  return out;
}

bool EditStore::addTunnelNode(const WorldAdapter& world, ExcavationRecord& node) {
  if (!finiteDirection(node.nx, node.ny, node.nz) || !std::isfinite(node.height) || !std::isfinite(node.radius) ||
      !(node.radius > 0.0) || !std::isfinite(node.collapse) || node.collapse < 0.0) {
    return false;
  }
  node.kind = static_cast<uint8_t>(ExcavationKind::Tunnel);
  node.body = static_cast<uint8_t>(world.body());
  const PlanetAnchor anchor{ node.nx, node.ny, node.nz, node.height };
  if (findTunnelNodeNear(world, anchor, TunnelDuplicateTolerance) != nullptr) return false;
  PlanetAnchor flat = anchor;
  flat.height = 0.0;
  const double surface = world.groundHeight(flat);
  node.depth = std::isfinite(surface) ? surface - node.height : 0.0;
  node.id = ++nextId_;
  node.revision = ++revision_;
  const LookupKey k = keyOf(world.radius(), excavationAnchor(node));
  excavations_[k].push_back(node);
  excavationKeyOf_[node.id] = k;
  excavationCount_++;
  return true;
}

const ExcavationRecord* EditStore::findTunnelNodeNear(const WorldAdapter& world, const PlanetAnchor& anchor,
                                                      double tolerance) const {
  const int reach = reachOf(tolerance);
  if (reach < 0 || !finiteAnchor(anchor)) return nullptr;
  const LookupKey k = keyOf(world.radius(), anchor);
  const ExcavationRecord* best = nullptr;
  double bestD = tolerance;
  forNeighbors(k, reach, [&](const LookupKey& nk) {
    auto it = excavations_.find(nk);
    if (it == excavations_.end()) return;
    for (const ExcavationRecord& r : it->second) {
      if (r.body != static_cast<uint8_t>(world.body())) continue;
      if (r.kind != static_cast<uint8_t>(ExcavationKind::Tunnel)) continue;
      const double d = anchorDistance(world, anchor, PlanetAnchor{ r.nx, r.ny, r.nz, r.height });
      if (d <= tolerance && (best == nullptr || d < bestD)) {
        best = &r;
        bestD = d;
      }
    }
  });
  return best;
}

const ExcavationRecord* EditStore::findTunnelNodeById(uint64_t id) const {
  auto k = excavationKeyOf_.find(id);
  if (k == excavationKeyOf_.end()) return nullptr;
  auto bucket = excavations_.find(k->second);
  if (bucket == excavations_.end()) return nullptr;
  for (const ExcavationRecord& r : bucket->second) {
    if (r.id == id && r.kind == static_cast<uint8_t>(ExcavationKind::Tunnel)) return &r;
  }
  return nullptr;
}

bool EditStore::updateTunnelNode(uint64_t id, double radius, double collapse) {
  if (!std::isfinite(radius) || !(radius > 0.0) || !std::isfinite(collapse) || collapse < 0.0) return false;
  auto k = excavationKeyOf_.find(id);
  if (k == excavationKeyOf_.end()) return false;
  auto bucket = excavations_.find(k->second);
  if (bucket == excavations_.end()) return false;
  for (ExcavationRecord& r : bucket->second) {
    if (r.id == id && r.kind == static_cast<uint8_t>(ExcavationKind::Tunnel)) {
      r.radius = radius;
      r.collapse = collapse;
      r.revision = ++revision_;
      return true;
    }
  }
  return false;
}

std::vector<ExcavationRecord> EditStore::tunnelNodes(const WorldAdapter& world) const {
  std::vector<ExcavationRecord> out;
  const uint8_t body = static_cast<uint8_t>(world.body());
  for (const auto& [key, bucket] : excavations_) {
    (void)key;
    for (const ExcavationRecord& r : bucket) {
      if (r.body == body && r.kind == static_cast<uint8_t>(ExcavationKind::Tunnel)) out.push_back(r);
    }
  }
  return out;
}

bool EditStore::addSupportBeam(const WorldAdapter& world, SupportBeam& beam) {
  if (!finiteAnchor(beam.a) || !finiteAnchor(beam.b)) return false;
  if (!std::isfinite(beam.radius) || !(beam.radius > 0.0)) return false;
  double a[3], b[3];
  world.planetPoint(beam.a, a[0], a[1], a[2]);
  world.planetPoint(beam.b, b[0], b[1], b[2]);
  const double dx = b[0] - a[0], dy = b[1] - a[1], dz = b[2] - a[2];
  if (!(dx * dx + dy * dy + dz * dz > 1e-12)) return false;
  beam.body = static_cast<uint8_t>(world.body());
  const PlanetAnchor mid = midAnchor(beam.a, beam.b);
  if (findSupportBeamNear(world, mid) != nullptr) return false;
  beam.id = ++nextId_;
  beam.revision = ++revision_;
  const LookupKey k = keyOf(world.radius(), mid);
  supports_[k].push_back(beam);
  supportKeyOf_[beam.id] = k;
  supportCount_++;
  return true;
}

double EditStore::distanceToSupportBeam(const WorldAdapter& world, const SupportBeam& beam,
                                        const PlanetAnchor& anchor) const {
  double q[3], a[3], b[3];
  world.planetPoint(anchor, q[0], q[1], q[2]);
  world.planetPoint(beam.a, a[0], a[1], a[2]);
  world.planetPoint(beam.b, b[0], b[1], b[2]);
  return pointSegmentDistance(q, a, b);
}

const SupportBeam* EditStore::findSupportBeamNear(const WorldAdapter& world, const PlanetAnchor& anchor,
                                                  double tolerance) const {
  const int reach = reachOf(tolerance);
  if (reach < 0 || !finiteAnchor(anchor)) return nullptr;
  const LookupKey k = keyOf(world.radius(), anchor);
  const SupportBeam* best = nullptr;
  double bestD = tolerance;
  forNeighbors(k, reach, [&](const LookupKey& nk) {
    auto it = supports_.find(nk);
    if (it == supports_.end()) return;
    for (const SupportBeam& r : it->second) {
      if (r.body != static_cast<uint8_t>(world.body())) continue;
      const double d = distanceToSupportBeam(world, r, anchor);
      if (d <= tolerance && (best == nullptr || d < bestD)) {
        best = &r;
        bestD = d;
      }
    }
  });
  return best;
}

bool EditStore::removeSupportBeam(uint64_t id) {
  auto k = supportKeyOf_.find(id);
  if (k == supportKeyOf_.end()) return false;
  auto bucket = supports_.find(k->second);
  if (bucket == supports_.end()) return false;
  auto& v = bucket->second;
  auto r = std::find_if(v.begin(), v.end(), [id](const SupportBeam& e) { return e.id == id; });
  if (r == v.end()) return false;
  v.erase(r);
  if (v.empty()) supports_.erase(bucket);
  supportKeyOf_.erase(k);
  supportCount_--;
  ++revision_;
  return true;
}

std::vector<SupportBeam> EditStore::supportBeams(const WorldAdapter& world) const {
  std::vector<SupportBeam> out;
  const uint8_t body = static_cast<uint8_t>(world.body());
  for (const auto& [key, bucket] : supports_) {
    (void)key;
    for (const SupportBeam& r : bucket) {
      if (r.body == body) out.push_back(r);
    }
  }
  return out;
}

}  // namespace sandbox
