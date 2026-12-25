#include "tunnel.h"

#include <algorithm>
#include <cmath>

namespace sandbox {
namespace {

constexpr double Pi = 3.14159265358979323846;
constexpr double RubbleRing = 0.025;  // metres; loose shards sit on a small ring around the node floor centre
constexpr double RubbleLift = 0.025;  // metres; loose shards rest just above the tunnel floor

bool finiteAnchor(const PlanetAnchor& a) {
  return std::isfinite(a.nx) && std::isfinite(a.ny) && std::isfinite(a.nz) && std::isfinite(a.height) &&
         (a.nx * a.nx + a.ny * a.ny + a.nz * a.nz) > 1e-12;
}

bool unit3(double v[3]) {
  if (!std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2])) return false;
  const double l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
  if (!(l > 1e-12) || !std::isfinite(l)) return false;
  v[0] /= l;
  v[1] /= l;
  v[2] /= l;
  return true;
}

// Anchor at the node floor, offset on a small ring around the node direction.
PlanetAnchor floorShardAnchor(const WorldAdapter& world, const ExcavationRecord& node, int index) {
  const PlanetAnchor floor{ node.nx, node.ny, node.nz, node.height - node.radius + RubbleLift };
  const double angle = 2.0 * Pi * static_cast<double>(index) / static_cast<double>(TunnelShards);
  const double ox = std::cos(angle) * RubbleRing, oz = std::sin(angle) * RubbleRing;
  const PlanetAnchor at{ node.nx, node.ny, node.nz, 0.0 };
  PlanetAnchor out = world.anchorAt(world.chartOf(at), world.toLocal(at).x + ox, world.toLocal(at).z + oz, floor.height);
  if (!finiteAnchor(out)) out = floor;
  return out;
}

// Places count loose shard records of volume / count cubic metres each on the tunnel floor of node.
std::size_t addTunnelRubble(const WorldAdapter& world, EditStore& store, const ExcavationRecord& node, double volume,
                            Material material, std::vector<BulkEdit>& out) {
  if (!isBulk(material) || !std::isfinite(volume) || volume <= 0.0) return 0;
  std::size_t placed = 0;
  for (int i = 0; i < TunnelShards; i++) {
    BulkEdit shard;
    shard.anchor = floorShardAnchor(world, node, i);
    shard.material = material;
    shard.amount = volume / static_cast<double>(TunnelShards);
    shard.kind = EditKind::Deposited;
    shard.loose = true;
    if (store.addBulk(world, shard)) {
      placed++;
      out.push_back(shard);
    }
  }
  return placed;
}

// Rock at the node: deeper stone or ore gives 4 loose shards of 0.0625 m3 (cobblestone, or ore shards in an ore disc);
// loose sedimentary ground without ore gives one drop of its ground material.
void fillNormalDig(const WorldAdapter& world, EditStore& store, const ExcavationRecord& node, TunnelDigResult& r) {
  const D3 n{ node.nx, node.ny, node.nz };
  const double depth = node.depth > 0.0 ? node.depth : 0.0;
  const GeologySample sample = sampleAt(world, n, depth);
  if (sample.ore != OreType::None || sample.rock != RockType::Sedimentary) {
    const Material m = sample.ore != OreType::None ? materialForOre(sample.ore) : Material::StoneShard;
    r.rubble = addTunnelRubble(world, store, node, r.amount, m, r.rubbleEdits);
    if (r.rubble == 0) r.drops.push_back(Drop{ m, r.amount });
  } else {
    r.drops.push_back(Drop{ materialForRock(sample.rock), r.amount });
  }
}

// Cave-in: 4 loose 0.0625 m3 StoneShard shards on the floor (the 0.25 m3 dug volume), and the ceiling rises slightly.
void triggerCaveIn(const WorldAdapter& world, EditStore& store, ExcavationRecord node, TunnelDigResult& r) {
  const double room = MaxCaveInCeiling - node.collapse;
  const double raise = room > CaveInCeilingRaise ? CaveInCeilingRaise : (room > 0.0 ? room : 0.0);
  if (raise > 0.0) {
    node.collapse += raise;
    store.updateTunnelNode(node.id, node.radius, node.collapse);
  }
  r.caveIn = true;
  r.ceilingRaise = raise;
  r.drops.clear();
  r.rubbleEdits.clear();
  r.rubble = addTunnelRubble(world, store, node, r.amount, Material::StoneShard, r.rubbleEdits);
}

struct NearestNode {
  bool found = false;
  ExcavationRecord node;
};

// Nearest tunnel node by full 3D anchor distance (surface distance plus height difference) whose sphere contains the
// point, or lies within margin of it.
NearestNode nearestTunnelNode(const WorldAdapter& world, const EditStore& store, const PlanetAnchor& point,
                              double margin) {
  NearestNode out;
  if (!finiteAnchor(point)) return out;
  PlanetAnchor flat = point;
  flat.height = 0.0;
  double bestGap = 0.0;
  for (const ExcavationRecord& n : store.tunnelNodes(world)) {
    if (!(n.radius > 0.0) || !std::isfinite(n.radius) || !std::isfinite(n.height)) continue;
    const double across = world.distanceMeters(flat, PlanetAnchor{ n.nx, n.ny, n.nz, 0.0 });
    const double dh = point.height - n.height;
    const double d = std::sqrt(across * across + dh * dh);
    const double gap = d - n.radius;
    if (gap > margin) continue;
    if (!out.found || gap < bestGap) {
      out.found = true;
      out.node = n;
      bestGap = gap;
    }
  }
  return out;
}

// Nearest tunnel node whose sphere contains any part of the vertical player capsule from the feet up to the eye.
NearestNode capsuleNode(const WorldAdapter& world, const EditStore& store, const PlanetAnchor& feet, double eye) {
  NearestNode out;
  if (!finiteAnchor(feet) || !std::isfinite(eye) || eye < 0.0) return out;
  PlanetAnchor flat = feet;
  flat.height = 0.0;
  const double low = feet.height, high = feet.height + eye;
  double bestGap = 0.0;
  for (const ExcavationRecord& n : store.tunnelNodes(world)) {
    if (!(n.radius > 0.0) || !std::isfinite(n.radius) || !std::isfinite(n.height)) continue;
    const double across = world.distanceMeters(flat, PlanetAnchor{ n.nx, n.ny, n.nz, 0.0 });
    double dy = 0.0;
    if (high < n.height) dy = n.height - high;
    else if (low > n.height) dy = low - n.height;
    const double d = std::sqrt(across * across + dy * dy);
    const double gap = d - n.radius;
    if (gap > 0.0) continue;
    if (!out.found || gap < bestGap) {
      out.found = true;
      out.node = n;
      bestGap = gap;
    }
  }
  return out;
}

}  // namespace

double quantizeTunnelRadius(double radius) {
  if (!std::isfinite(radius)) return MinTunnelRadius;
  if (radius < MinTunnelRadius) radius = MinTunnelRadius;
  if (radius > MaxTunnelRadius) radius = MaxTunnelRadius;
  const double steps = std::round((radius - MinTunnelRadius) / TunnelRadiusStep);
  double r = MinTunnelRadius + steps * TunnelRadiusStep;
  if (r < MinTunnelRadius) r = MinTunnelRadius;
  if (r > MaxTunnelRadius) r = MaxTunnelRadius;
  return r;
}

void PortalMask::clear() {
  cells_.clear();
  owners_.clear();
  refs_.clear();
}

void PortalMask::set(uint64_t chart, int64_t x, int64_t z) {
  const PortalCell c{ chart, x, z };
  auto it = std::lower_bound(cells_.begin(), cells_.end(), c);
  if (it == cells_.end() || !(*it == c)) cells_.insert(it, c);
}

bool PortalMask::test(uint64_t chart, int64_t x, int64_t z) const {
  const PortalCell c{ chart, x, z };
  return std::binary_search(cells_.begin(), cells_.end(), c);
}

bool PortalMask::erase(uint64_t chart, int64_t x, int64_t z) {
  const PortalCell c{ chart, x, z };
  auto it = std::lower_bound(cells_.begin(), cells_.end(), c);
  if (it == cells_.end() || !(*it == c)) return false;
  cells_.erase(it);
  refs_.erase(c);
  for (auto oit = owners_.begin(); oit != owners_.end();) {
    std::vector<PortalCell>& owned = oit->second;
    owned.erase(std::remove(owned.begin(), owned.end(), c), owned.end());
    if (owned.empty()) oit = owners_.erase(oit);
    else ++oit;
  }
  return true;
}

const std::vector<PortalCell>* PortalMask::cellsOwnedBy(uint64_t nodeId) const {
  auto it = owners_.find(nodeId);
  return it == owners_.end() ? nullptr : &it->second;
}

PortalChange PortalMask::replaceNodeCells(uint64_t nodeId, const std::vector<PortalCell>& cells) {
  PortalChange out;
  std::vector<PortalCell> next = cells;
  std::sort(next.begin(), next.end());
  next.erase(std::unique(next.begin(), next.end(), [](const PortalCell& a, const PortalCell& b) {
    return a.chart == b.chart && a.x == b.x && a.z == b.z;
  }), next.end());
  out.cells = next.size();
  static const std::vector<PortalCell> noCells;
  auto ownerIt = owners_.find(nodeId);
  const std::vector<PortalCell>& prev = ownerIt == owners_.end() ? noCells : ownerIt->second;
  // Release the old cells of this node that are no longer in its list.
  for (const PortalCell& c : prev) {
    if (std::binary_search(next.begin(), next.end(), c)) continue;
    auto r = refs_.find(c);
    if (r == refs_.end()) continue;
    if (--r->second == 0) {
      refs_.erase(r);
      auto it = std::lower_bound(cells_.begin(), cells_.end(), c);
      if (it != cells_.end() && *it == c) cells_.erase(it);
      out.removed++;
    }
  }
  // Add the new cells of this node; cells still marked by another node keep their mark.
  for (const PortalCell& c : next) {
    if (std::binary_search(prev.begin(), prev.end(), c)) {
      out.kept++;
      continue;
    }
    uint32_t& ref = refs_[c];
    if (ref++ == 0) {
      auto it = std::lower_bound(cells_.begin(), cells_.end(), c);
      if (it == cells_.end() || !(*it == c)) cells_.insert(it, c);
      out.added++;
    }
  }
  if (next.empty()) {
    if (ownerIt != owners_.end()) owners_.erase(ownerIt);
  } else {
    owners_[nodeId] = std::move(next);
  }
  return out;
}

std::vector<PortalCell> portalCellsForNodeList(const WorldAdapter& world, const EditStore& store,
                                               const ExcavationRecord& node) {
  std::vector<PortalCell> out;
  if (node.kind != static_cast<uint8_t>(ExcavationKind::Tunnel)) return out;
  if (!(node.radius > 0.0) || !std::isfinite(node.radius) || !std::isfinite(node.height) ||
      !std::isfinite(node.collapse)) {
    return out;
  }
  if (node.body != static_cast<uint8_t>(world.body())) return out;
  const PlanetAnchor centre{ node.nx, node.ny, node.nz, node.height };
  if (!finiteAnchor(centre)) return out;
  const ChartFrame chart = world.chartOf(centre);
  const LocalPoint local = world.toLocal(centre);
  const double R = node.radius;
  PlanetAnchor flat = centre;
  flat.height = 0.0;
  const double centreGround = world.groundHeight(flat);
  const double topMost = node.height + R + node.collapse;
  if (std::isfinite(centreGround) && topMost < centreGround - R) return out;  // roof is deeper than one radius below ground
  const double dx = PortalCellSize;
  const int64_t x0 = static_cast<int64_t>(std::floor((local.x - R) / dx - 0.5));
  const int64_t x1 = static_cast<int64_t>(std::floor((local.x + R) / dx - 0.5));
  const int64_t z0 = static_cast<int64_t>(std::floor((local.z - R) / dx - 0.5));
  const int64_t z1 = static_cast<int64_t>(std::floor((local.z + R) / dx - 0.5));
  for (int64_t cz = z0; cz <= z1; cz++) {
    for (int64_t cx = x0; cx <= x1; cx++) {
      const double mx = (static_cast<double>(cx) + 0.5) * dx;
      const double mz = (static_cast<double>(cz) + 0.5) * dx;
      const double lateral = std::hypot(mx - local.x, mz - local.z);
      if (lateral > R) continue;
      const double half2 = R * R - lateral * lateral;
      const double top = node.height + (half2 > 0.0 ? std::sqrt(half2) : 0.0) + node.collapse;
      const PlanetAnchor cellDir = world.anchorAt(chart, mx, mz, 0.0);
      const double ground = world.groundHeight(cellDir);
      if (!std::isfinite(ground)) continue;
      double effective = ground;
      const PlanetAnchor probe{ cellDir.nx, cellDir.ny, cellDir.nz, ground };
      const BulkEdit* removed = store.findRemovedUnder(world, probe, DigRadius);
      if (removed != nullptr && removed->anchor.height < effective) effective = removed->anchor.height;
      if (top >= effective - 1e-9) out.push_back(PortalCell{ chart.id, cx, cz });
    }
  }
  return out;
}

std::size_t portalCellsForNode(const WorldAdapter& world, const EditStore& store, const ExcavationRecord& node,
                               PortalMask& mask) {
  return mask.replaceNodeCells(node.id, portalCellsForNodeList(world, store, node)).added;
}

std::size_t buildPortalMask(const WorldAdapter& world, const EditStore& store, PortalMask& mask) {
  mask.clear();
  for (const ExcavationRecord& node : store.tunnelNodes(world)) portalCellsForNode(world, store, node, mask);
  return mask.count();
}

PortalChange updatePortalCellsForNode(const WorldAdapter& world, const EditStore& store, uint64_t nodeId,
                                      PortalMask& mask) {
  std::vector<PortalCell> cells;
  bool present = false;
  const ExcavationRecord* node = store.findTunnelNodeById(nodeId);
  if (node != nullptr && node->kind == static_cast<uint8_t>(ExcavationKind::Tunnel) &&
      node->body == static_cast<uint8_t>(world.body())) {
    cells = portalCellsForNodeList(world, store, *node);
    present = true;
  }
  PortalChange out = mask.replaceNodeCells(nodeId, cells);
  out.present = present;
  return out;
}

bool isNodeSupported(const WorldAdapter& world, const EditStore& store, uint64_t nodeId) {
  const ExcavationRecord* node = store.findTunnelNodeById(nodeId);
  if (node == nullptr) return false;
  if (!std::isfinite(node->radius) || node->radius <= SelfSupportRadius) return true;
  const PlanetAnchor at{ node->nx, node->ny, node->nz, node->height };
  if (store.findSupportBeamNear(world, at, SupportReach) != nullptr) return true;
  PlanetAnchor flat = at;
  flat.height = 0.0;
  const double surface = world.groundHeight(flat);
  if (!std::isfinite(surface)) return false;
  const double cover = surface - (node->height + node->radius + node->collapse);
  return cover >= node->radius;
}

TunnelDigResult mineTunnel(const WorldAdapter& world, EditStore& store, const PlanetAnchor& face,
                           const double heading[3], uint64_t widenNodeId) {
  if (widenNodeId != 0) return widenTunnelNode(world, store, widenNodeId);
  TunnelDigResult r;
  if (heading == nullptr || !finiteAnchor(face)) return r;
  double hd[3] = { heading[0], heading[1], heading[2] };
  if (!unit3(hd)) return r;
  double up[3] = { face.nx, face.ny, face.nz };
  if (!unit3(up)) return r;
  const double vertical = hd[0] * up[0] + hd[1] * up[1] + hd[2] * up[2];
  if (std::fabs(vertical) > MaxTunnelAimSlope) return r;  // too steep: that is a vertical dig, not a drift
  double h[3] = { hd[0] - up[0] * vertical, hd[1] - up[1] * vertical, hd[2] - up[2] * vertical };
  if (!unit3(h)) return r;
  const double R = world.radius();
  if (!(R > 0.0) || !std::isfinite(R)) return r;

  double startHeight = face.height;
  double radius = MinTunnelRadius;
  double base[3] = { face.nx, face.ny, face.nz };
  const ExcavationRecord* existing = store.findTunnelNodeNear(world, face, TunnelDuplicateTolerance);
  if (existing != nullptr) {
    startHeight = existing->height;
    radius = existing->radius;
    base[0] = existing->nx;
    base[1] = existing->ny;
    base[2] = existing->nz;
  }
  radius = quantizeTunnelRadius(radius);
  const double step = TunnelDigVolume / (Pi * radius * radius);
  if (!(step > 0.0) || !std::isfinite(step)) return r;
  double n[3] = { base[0] + h[0] * (step / R), base[1] + h[1] * (step / R), base[2] + h[2] * (step / R) };
  if (!unit3(n)) return r;

  ExcavationRecord node;
  node.nx = n[0];
  node.ny = n[1];
  node.nz = n[2];
  node.kind = static_cast<uint8_t>(ExcavationKind::Tunnel);
  node.height = startHeight;
  node.radius = radius;
  node.collapse = 0.0;
  {
    const PlanetAnchor flat{ n[0], n[1], n[2], 0.0 };
    const double surface = world.groundHeight(flat);
    const double depth = std::isfinite(surface) ? surface - startHeight : 0.0;
    const GeologySample sample = sampleAt(world, D3{ n[0], n[1], n[2] }, depth > 0.0 ? depth : 0.0);
    node.ore = static_cast<uint8_t>(sample.ore);
  }
  if (!store.addTunnelNode(world, node)) return r;
  const ExcavationRecord saved = node;
  r.ok = true;
  r.widened = false;
  r.nodeId = saved.id;
  r.radius = saved.radius;
  r.step = step;
  r.amount = TunnelDigVolume;
  r.face = PlanetAnchor{ saved.nx, saved.ny, saved.nz, saved.height };
  if (saved.radius > SelfSupportRadius && !isNodeSupported(world, store, saved.id)) {
    triggerCaveIn(world, store, saved, r);
  } else {
    fillNormalDig(world, store, saved, r);
  }
  return r;
}

TunnelDigResult widenTunnelNode(const WorldAdapter& world, EditStore& store, uint64_t nodeId) {
  TunnelDigResult r;
  const ExcavationRecord* found = store.findTunnelNodeById(nodeId);
  if (found == nullptr) return r;
  ExcavationRecord node = *found;
  if (!(node.radius < MaxTunnelRadius - 1e-9)) return r;
  const double grew = quantizeTunnelRadius(node.radius + TunnelRadiusStep);
  if (!(grew > node.radius + 1e-9)) return r;
  if (!store.updateTunnelNode(nodeId, grew, node.collapse)) return r;
  node.radius = grew;
  r.ok = true;
  r.widened = true;
  r.nodeId = nodeId;
  r.radius = grew;
  r.step = 0.0;
  r.amount = TunnelDigVolume;
  r.face = PlanetAnchor{ node.nx, node.ny, node.nz, node.height };
  if (grew > SelfSupportRadius && !isNodeSupported(world, store, nodeId)) {
    triggerCaveIn(world, store, node, r);
  } else {
    fillNormalDig(world, store, node, r);
  }
  return r;
}

TunnelSpace tunnelAt(const WorldAdapter& world, const EditStore& store, const PlanetAnchor& point, double margin) {
  TunnelSpace s;
  if (!finiteAnchor(point) || !std::isfinite(margin)) return s;
  const NearestNode near = nearestTunnelNode(world, store, point, margin);
  if (!near.found) return s;
  s.inside = true;
  s.nodeId = near.node.id;
  s.anchor = PlanetAnchor{ near.node.nx, near.node.ny, near.node.nz, near.node.height };
  s.radius = near.node.radius;
  s.floorHeight = near.node.height - near.node.radius;
  s.ceilingHeight = near.node.height + near.node.radius + near.node.collapse;
  PlanetAnchor flat = point;
  flat.height = 0.0;
  const double surface = world.groundHeight(flat);
  s.depthBelowSurface = std::isfinite(surface) ? surface - point.height : 0.0;
  return s;
}

TunnelPlayerStep stepTunnel(const WorldAdapter& world, const EditStore& store, const PortalMask& portals,
                            const TunnelPlayerState& player, double wishX, double wishZ, double fall) {
  TunnelPlayerStep out;
  if (!finiteAnchor(player.feet) || !std::isfinite(wishX) || !std::isfinite(wishZ) || !std::isfinite(fall)) return out;
  const double eye = std::isfinite(player.eyeHeight) && player.eyeHeight > 0.0 ? player.eyeHeight : 1.6;
  const double cap = std::isfinite(player.radius) && player.radius > 0.0 ? player.radius : 0.35;
  const PlanetAnchor start = player.feet;
  out.feet = start;
  out.eye = start;
  out.eye.height = start.height + eye;
  const ChartFrame chart = world.chartOf(start);
  const LocalPoint local = world.toLocal(start);
  PlanetAnchor moved = world.anchorAt(chart, local.x + wishX, local.z + wishZ, start.height);
  if (!finiteAnchor(moved)) return out;

  auto midPoint = [&](const PlanetAnchor& feet) {
    PlanetAnchor m = feet;
    m.height += eye * 0.5;
    return m;
  };
  auto inPortal = [&](const PlanetAnchor& p) {
    const LocalPoint l = world.toLocal(p);
    const int64_t cx = static_cast<int64_t>(std::floor(l.x / PortalCellSize));
    const int64_t cz = static_cast<int64_t>(std::floor(l.z / PortalCellSize));
    return portals.test(l.chartId, cx, cz);
  };
  const NearestNode cur = capsuleNode(world, store, start, eye);
  const NearestNode nxt = capsuleNode(world, store, moved, eye);
  const bool inNow = cur.found || inPortal(start);
  const bool inNext = nxt.found || inPortal(moved);
  if (!inNow && !inNext) {
    out.insideTunnel = false;
    out.feet = moved;
    out.feet.height += fall;
    out.eye = out.feet;
    out.eye.height += eye;
    return out;
  }

  NearestNode use = nxt.found ? nxt : cur;
  if (!use.found) use = nearestTunnelNode(world, store, midPoint(moved), 4.0);
  if (!use.found) use = nearestTunnelNode(world, store, midPoint(start), 4.0);
  if (!use.found) {
    // In a portal cell with no node near: keep the height and let the tunnel state bypass the heightfield.
    out.insideTunnel = true;
    out.feet = moved;
    out.feet.height += fall;
    out.eye = out.feet;
    out.eye.height += eye;
    return out;
  }

  const ExcavationRecord& node = use.node;
  const PlanetAnchor axis{ node.nx, node.ny, node.nz, node.height };
  const double allow = std::max(0.0, node.radius - cap);
  const double lateral =
      world.distanceMeters(PlanetAnchor{ moved.nx, moved.ny, moved.nz, 0.0 },
                           PlanetAnchor{ node.nx, node.ny, node.nz, 0.0 });
  if (lateral > allow) {
    out.hitWall = true;
    const LocalPoint axisLocal = world.toLocal(axis);
    if (axisLocal.chartId == local.chartId) {
      const double lx = local.x + wishX, lz = local.z + wishZ;
      double vx = axisLocal.x - lx, vz = axisLocal.z - lz;
      const double vl = std::hypot(vx, vz);
      if (vl > 1e-12) {
        const double k = std::min(1.0, (lateral - allow) / vl);
        const PlanetAnchor pulled = world.anchorAt(chart, lx + vx * k, lz + vz * k, start.height);
        if (finiteAnchor(pulled)) moved = pulled;
      }
    }
  }

  const double floorH = node.height - node.radius;
  const double ceilH = node.height + node.radius + node.collapse;
  double feetH = start.height + fall;
  out.onFloor = false;
  out.hitRoof = false;
  if (feetH <= floorH + 1e-9) {
    feetH = floorH;
    out.onFloor = true;
  }
  if (feetH + eye > ceilH) {
    feetH = ceilH - eye;
    out.hitRoof = true;
  }
  if (feetH < floorH) {
    feetH = floorH;
    out.onFloor = true;
  }
  moved.height = feetH;
  out.insideTunnel = true;
  out.nodeId = node.id;
  out.feet = moved;
  out.eye = moved;
  out.eye.height = feetH + eye;
  out.headroom = ceilH - feetH;
  return out;
}

}  // namespace sandbox
