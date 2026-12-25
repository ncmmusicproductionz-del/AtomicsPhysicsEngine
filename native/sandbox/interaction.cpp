#include "interaction.h"

#include <algorithm>
#include <cmath>

namespace sandbox {
namespace {

constexpr double Pi = 3.14159265358979323846;
constexpr int RubblePieces = 4;       // loose shards that fill the new floor of a deep stone dig
constexpr double RubbleRing = 0.025;  // metres; lateral offset of each shard from the hole floor center
constexpr double RubbleLift = 0.025;  // metres; shards rest just above the hole floor

bool finite3(const double v[3]) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); }

bool finiteAnchor(const PlanetAnchor& a) {
  return std::isfinite(a.nx) && std::isfinite(a.ny) && std::isfinite(a.nz) && std::isfinite(a.height) &&
         (a.nx * a.nx + a.ny * a.ny + a.nz * a.nz) > 1e-12;
}

bool unit3(double v[3]) {
  const double l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
  if (!(l > 1e-12) || !std::isfinite(l)) return false;
  v[0] /= l;
  v[1] /= l;
  v[2] /= l;
  return true;
}

double pointSegmentDistance(const double p[3], const double a[3], const double b[3]) {
  const double vx = b[0] - a[0], vy = b[1] - a[1], vz = b[2] - a[2];
  const double wx = p[0] - a[0], wy = p[1] - a[1], wz = p[2] - a[2];
  const double vv = vx * vx + vy * vy + vz * vz;
  double t = vv > 0 ? (wx * vx + wy * vy + wz * vz) / vv : 0.0;
  t = t < 0 ? 0 : t > 1 ? 1 : t;
  const double dx = wx - vx * t, dy = wy - vy * t, dz = wz - vz * t;
  return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// One shard anchor on a small ring around the hole floor center, lifted just above the floor.
PlanetAnchor shardAnchor(const WorldAdapter& world, const PlanetAnchor& floor, double angle) {
  double cx[3] = {}, cz[3] = {};
  world.axesAt(floor, cx, cz);
  const double step = RubbleRing / world.radius();
  const double tx = std::cos(angle) * step, tz = std::sin(angle) * step;
  const double nx = floor.nx + cx[0] * tx + cz[0] * tz;
  const double ny = floor.ny + cx[1] * tx + cz[1] * tz;
  const double nz = floor.nz + cx[2] * tx + cz[2] * tz;
  const double l = std::sqrt(nx * nx + ny * ny + nz * nz);
  PlanetAnchor a = floor;
  if (l > 1e-12) {
    a.nx = nx / l;
    a.ny = ny / l;
    a.nz = nz / l;
  }
  a.height = floor.height + RubbleLift;
  return a;
}

// Fills the new floor with loose cobblestone shard records. Each record is inside HarvestTolerance of the floor center
// and separated from the removed record and from the other shards, so a grab takes one shard at a time. The added
// records are also copied to out so the live bridge can pile them into the terrain heightfield.
std::size_t addRubble(const WorldAdapter& world, EditStore& store, const PlanetAnchor& floor, double volume,
                      std::vector<BulkEdit>& out, Material material = Material::StoneShard) {
  std::size_t placed = 0;
  for (int i = 0; i < RubblePieces; i++) {
    BulkEdit shard;
    shard.anchor = shardAnchor(world, floor, 2.0 * Pi * static_cast<double>(i) / static_cast<double>(RubblePieces));
    shard.material = material;
    shard.amount = volume / static_cast<double>(RubblePieces);
    shard.kind = EditKind::Deposited;
    shard.loose = true;
    if (store.addBulk(world, shard)) {
      placed++;
      out.push_back(shard);
    }
  }
  return placed;
}

}  // namespace

bool overlapsPlayer(const WorldAdapter& world, const PlayerCapsule& player, const double point[3], double margin) {
  if (!finite3(point)) return false;
  const double radius = player.radius > 0 ? player.radius : 0;
  const double height = player.height > 0 ? player.height : 0;
  const double extra = margin > 0 ? margin : 0;

  double base[3] = {};
  world.planetPoint(player.feet, base[0], base[1], base[2]);
  double up[3] = { player.feet.nx, player.feet.ny, player.feet.nz };
  if (!unit3(up)) return false;
  const double top[3] = { base[0] + up[0] * height, base[1] + up[1] * height, base[2] + up[2] * height };
  return pointSegmentDistance(point, base, top) <= radius + extra;
}

PlaceResult placeBulk(const WorldAdapter& world, EditStore& store, const RayHit& hit, Material material, double amount,
                      const PlayerCapsule& player) {
  PlaceResult r;
  if (!hit.hit || !finiteAnchor(hit.anchor) || !finite3(hit.point) || !finite3(hit.adjacent)) {
    r.error = PlaceError::NoHit;
    return r;
  }
  if (!isBulk(material)) {
    r.error = PlaceError::NotBulkMaterial;
    return r;
  }
  if (!(amount > 0) || !std::isfinite(amount)) {
    r.error = PlaceError::BadAmount;
    return r;
  }
  if (overlapsPlayer(world, player, hit.point, PlaceRadius) ||
      overlapsPlayer(world, player, hit.adjacent, PlaceRadius)) {
    r.error = PlaceError::PlayerOverlap;
    return r;
  }
  if (store.findBulkNear(world, hit.anchor, DuplicateTolerance) != nullptr) {
    r.error = PlaceError::Occupied;
    return r;
  }

  BulkEdit edit;
  edit.anchor = hit.anchor;
  edit.material = material;
  edit.amount = amount;
  edit.kind = EditKind::Deposited;
  if (!store.addBulk(world, edit)) {
    r.error = PlaceError::Occupied;
    return r;
  }
  r.ok = true;
  r.error = PlaceError::None;
  r.edit = edit;
  return r;
}

HarvestResult harvestBulk(const WorldAdapter& world, EditStore& store, const RayHit& hit, Material groundMaterial,
                          double groundAmount) {
  HarvestResult r;
  if (!hit.hit || !finiteAnchor(hit.anchor)) return r;
  r.at = hit.anchor;

  // Placed bulk records near the hit are grabbed first. The live terrain piles a record above its stored anchor, so a
  // hit on the raised pile looks in the column under it. Loose rubble is grabbed anywhere over the hole. Both block
  // the dig until removed.
  const BulkEdit* found = store.findDepositNear(world, hit.anchor, HarvestTolerance);
  if (found == nullptr) found = store.findDepositUnder(world, hit.anchor, HarvestTolerance);
  if (found == nullptr) found = store.findDepositUnder(world, hit.anchor, RubbleGrabRadius, true);
  if (found != nullptr) {
    const BulkEdit edit = *found;
    if (!store.removeBulk(edit.id)) return r;
    r.ok = true;
    r.fromGround = false;
    r.loose = edit.loose;
    r.at = edit.anchor;
    r.drops.push_back(Drop{ edit.material, edit.amount });
    return r;
  }

  if (!isBulk(groundMaterial) || !(groundAmount > 0) || !std::isfinite(groundAmount)) return r;
  // One dig lowers the hole floor by the removed volume over the hole cross-section. The removed record sits at the
  // new floor, so a second dig at the same hit point is below the first record and reaches deeper strata.
  const double oneDig = groundAmount / (Pi * DigRadius * DigRadius);
  const double existing = dugDepthAt(world, store, hit.anchor, DigRadius);
  PlanetAnchor flat = hit.anchor;
  flat.height = 0.0;
  const double surface = world.groundHeight(flat);
  BulkEdit removed;
  removed.anchor = hit.anchor;
  if (std::isfinite(surface)) removed.anchor.height = surface - (existing + oneDig);
  removed.material = groundMaterial;
  removed.amount = groundAmount;
  removed.kind = EditKind::Removed;
  if (!store.addBulk(world, removed)) return r;
  recordDig(world, store, hit);
  r.ok = true;
  r.fromGround = true;
  // Read the geology at the new floor: the strata and the ore discs use the same sampleAt host-rock rules as tunnels.
  const D3 dir = normalized(d3FromAnchor(hit.anchor));
  const double floorDepth = dugDepthAt(world, store, hit.anchor, DigRadius);
  const GeologySample sample = sampleAt(world, dir, floorDepth);
  if (sample.ore != OreType::None) {
    // Ore-bearing rock gives counted ore nuggets: each nugget holds 0.0625 m3, so one 0.25 m3 dig gives four.
    r.drops.push_back(Drop{ materialForOre(sample.ore), groundAmount });
  } else if (sample.rock != RockType::Sedimentary) {
    // The dig cut into deeper stone without ore: loose cobblestone shards fill the new floor. The player grabs them to
    // clear the path, and they are the byproduct of the dig. No direct drop is given.
    r.rubble = addRubble(world, store, removed.anchor, groundAmount, r.rubbleEdits);
  }
  if (r.rubble == 0 && r.drops.empty()) r.drops.push_back(Drop{ groundMaterial, groundAmount });
  return r;
}

bool recordDig(const WorldAdapter& world, EditStore& store, const RayHit& hit, double radius) {
  if (!hit.hit || !finiteAnchor(hit.anchor)) return false;
  if (!std::isfinite(radius) || !(radius > 0.0)) radius = DigRadius;
  ExcavationRecord node;
  node.nx = hit.anchor.nx;
  node.ny = hit.anchor.ny;
  node.nz = hit.anchor.nz;
  node.depth = dugDepthAt(world, store, hit.anchor, radius);
  node.radius = radius;
  return store.addExcavation(world, node);
}

bool brushDig(const WorldAdapter& world, EditStore& store, const RayHit& hit, double radius, double lowering,
              Material material) {
  constexpr double Pi = 3.14159265358979323846;
  if (!hit.hit || !finiteAnchor(hit.anchor) || !isBulk(material)) return false;
  if (!std::isfinite(radius) || !(radius > 0.0) || !std::isfinite(lowering) || !(lowering > 0.0)) return false;
  const double volume = lowering * Pi * radius * radius;
  if (!std::isfinite(volume) || !(volume > 0.0)) return false;

  // The engine brush lowers the ground at the hit by lowering metres this step. Keep a removed ground record at the
  // new hole floor, so a later sandbox dig finds the same depth as the visible terrain. An existing removed record in
  // the column under the hit is moved down from its own floor; a new one starts at the hit.
  const BulkEdit* old = store.findRemovedUnder(world, hit.anchor, std::max(DigRecordSpacing, radius));
  PlanetAnchor floor = hit.anchor;
  if (old != nullptr && old->anchor.height < floor.height) floor.height = old->anchor.height;
  floor.height -= lowering;
  if (!finiteAnchor(floor)) return false;

  std::vector<BulkEdit> saved;
  double amount = volume;
  if (old != nullptr) {
    saved.push_back(*old);
    amount += old->amount;
    store.removeBulk(old->id);
  }
  // Merge removed records that sit at the new floor, so an older record never blocks the new floor record. If a
  // placed record sits there, put everything back and leave the store unchanged.
  while (const BulkEdit* near = store.findBulkNear(world, floor, DuplicateTolerance)) {
    if (near->kind != EditKind::Removed) break;
    const BulkEdit copy = *near;
    store.removeBulk(copy.id);
    saved.push_back(copy);
    amount += copy.amount;
  }
  BulkEdit edit;
  edit.anchor = floor;
  edit.material = material;
  edit.amount = amount;
  edit.kind = EditKind::Removed;
  if (!store.addBulk(world, edit)) {
    for (std::size_t i = saved.size(); i-- > 0;) {
      BulkEdit back = saved[i];
      store.addBulk(world, back);
    }
    return false;
  }
  // One excavation node at the new floor, spaced like the sandbox dig records.
  RayHit floorHit = hit;
  floorHit.anchor = floor;
  ExcavationRecord probe;
  probe.nx = floor.nx;
  probe.ny = floor.ny;
  probe.nz = floor.nz;
  probe.depth = dugDepthAt(world, store, floor, radius);
  if (store.findExcavationNear(world, probe, DigRecordSpacing) == nullptr) recordDig(world, store, floorHit, radius);
  return true;
}

}  // namespace sandbox
