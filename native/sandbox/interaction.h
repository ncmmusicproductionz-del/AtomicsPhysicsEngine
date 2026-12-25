// Harvest and place bulk terrain materials and water in the headless sandbox.
// There are no cubes. Placing stores a bulk edit at the hit anchor; harvesting a placed edit returns its material.
// If no placed edit is present, harvesting untouched ground returns drops of the chosen ground material and leaves a
// removed bulk record.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "adapter.h"
#include "edit_store.h"
#include "geology.h"
#include "material.h"
#include "raycast.h"

namespace sandbox {

constexpr double PlaceRadius = 0.25;       // metres; placed bulk clump size checked against the player capsule
constexpr double HarvestTolerance = 0.05;  // metres; how near the hit a placed bulk record is found
constexpr double DigRecordSpacing = 0.25;  // metres; engine brush digs closer than this to a record add no new one
constexpr double RubbleGrabRadius = DigRadius + HarvestTolerance;  // metres; grab loose shards from over the whole hole

// A vertical capsule around the player, measured along the radial planet up direction.
struct PlayerCapsule {
  PlanetAnchor feet;      // bottom centre: unit direction + height over sea
  double radius = 0.35;   // metres
  double height = 1.8;    // metres along the planet up direction
};

struct Drop {
  Material material = Material::None;
  double amount = 0;  // cubic metres for bulk materials
};

enum class PlaceError : uint8_t {
  None = 0,
  NoHit,
  NotBulkMaterial,
  BadAmount,
  PlayerOverlap,
  Occupied,
};

struct PlaceResult {
  bool ok = false;
  PlaceError error = PlaceError::NoHit;
  BulkEdit edit;
};

struct HarvestResult {
  bool ok = false;
  bool fromGround = false;  // true: untouched ground; false: removed a placed or loose bulk record
  bool loose = false;       // true: removed a loose rubble record; the live bridge removes only its terrain pile
  std::size_t rubble = 0;   // loose shard records added when a dig cuts into a deeper stone stratum
  std::vector<BulkEdit> rubbleEdits;  // the added shard records, so the live bridge can pile them in the terrain
  PlanetAnchor at;
  std::vector<Drop> drops;
};

// True if point lies inside or within margin of the player capsule.
bool overlapsPlayer(const WorldAdapter& world, const PlayerCapsule& player, const double point[3], double margin = 0.0);

// Places bulk material at the hit ground anchor. Rejects a point in or near the player capsule (checked at the hit point
// and the adjacent point) and an occupied anchor. On success edit is stored and returned in the result.
PlaceResult placeBulk(const WorldAdapter& world, EditStore& store, const RayHit& hit, Material material, double amount,
                      const PlayerCapsule& player);

// Harvests at the hit ground anchor. A placed (deposited) bulk record near the hit is removed and returned as one drop
// of its material and amount. Loose rubble is also grabbed anywhere over the hole and returned the same way, even when
// the hit is on the raised pile in the terrain. Otherwise, if groundMaterial is bulk and groundAmount is positive, a
// removed record is kept at the new hole floor and the dig leaves an excavation record. When the new floor is a deeper
// stone stratum without ore, loose cobblestone shard records fill it (rubble) and no direct drop is given: grab the
// shards to dig further. When sampleAt reports ore at the new floor (copper, tin or iron by its host-rock rules), the
// dig gives counted ore nugget drops instead, four 0.0625 m3 nuggets for one 0.25 m3 dig. Returns ok = false if there is
// nothing to harvest.
HarvestResult harvestBulk(const WorldAdapter& world, EditStore& store, const RayHit& hit, Material groundMaterial,
                          double groundAmount = 0.25);

// Adds an excavation record for a dug hole at the hit. The node uses the hit direction, the depth below untouched
// ground (local ground height minus hit height, clamped to zero) and radius. Returns false if the hit is not valid
// or a node already lies near the same direction and depth.
bool recordDig(const WorldAdapter& world, EditStore& store, const RayHit& hit, double radius = DigRadius);

// Records one step of the engine brush dig (shovel or editor) in the bulk store. The brush lowers the ground at the
// hit by lowering metres over radius, removing lowering * pi * radius^2 cubic metres of material. The removed ground
// record in the column under the hit is moved to the new hole floor and gets the removed volume added; without one a
// new removed record is added. Older removed records at the new floor are merged into it. An excavation node is added
// at the new floor when no node lies within DigRecordSpacing of it. Returns true if the store changed.
bool brushDig(const WorldAdapter& world, EditStore& store, const RayHit& hit, double radius, double lowering,
              Material material);

}  // namespace sandbox
