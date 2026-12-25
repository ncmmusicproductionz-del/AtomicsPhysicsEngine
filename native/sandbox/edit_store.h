// Sparse edits kept as flat records in metric, double-precision planet coordinates.
// There are no chunks and no integer cell coordinates. Each record keeps its full double coordinates (unit direction n
// plus height over sea); records are never snapped to a grid. A fixed 0.25 m quantization step is used only to build
// the hash lookup key for duplicate detection. It is not used as a position, a stored value, or a matching tolerance.
#pragma once

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "adapter.h"
#include "material.h"

namespace sandbox {

constexpr double LookupStep = 0.25;  // metres; hash key quantum only, never stored in a record
constexpr double DuplicateTolerance = 0.02;  // metres; records closer than this are duplicates
constexpr double TunnelDuplicateTolerance = 0.001;  // metres; tunnel nodes can sit one small dig step apart

enum class EditKind : uint8_t { Removed = 0, Deposited = 1 };

// Only loose or falling logs use the 224 live physics body slots in native/beach/beach.h.
// A placed or snapped log settles into a Static record here, so building a house never uses a body slot.
enum class LogState : uint8_t { Loose = 0, Static = 1 };

// One change to bulk terrain or water at a point. The full double anchor (direction n + height over sea) is kept.
// amount is cubic metres of loose material (water: volume).
struct BulkEdit {
  uint64_t id = 0;
  uint8_t body = 0;
  PlanetAnchor anchor;
  Material material = Material::None;
  double amount = 0;
  EditKind kind = EditKind::Deposited;
  // True for loose rubble made by a dig (stone shards on a new floor). The live bridge piles it in the terrain
  // heightfield; removing the record removes only that pile and not the dug floor. Placed bulk records keep this false.
  bool loose = false;
  uint32_t revision = 0;
};

// A log segment cut from a tree. Both endpoints are planet-space anchors in double precision (unit direction n +
// height over sea), and length and radius are stored as full doubles on the same record. Loose or falling logs use
// the 224 live physics body slots in native/beach/beach.h; placed or snapped logs are Static records with no body slot.
struct LogRecord {
  uint64_t id = 0;
  uint8_t body = 0;
  PlanetAnchor a, b;
  double length = 0;
  double radius = 0;
  LogState state = LogState::Static;
  uint32_t revision = 0;
};

enum class ExcavationKind : uint8_t { Shaft = 0, Tunnel = 1 };

// One planet-anchored excavation node: a unit direction plus depth below the surface and a radius, all in full
// double precision. Underground shafts can be queried with these records without changing the surface heightfield.
// Tunnel nodes (kind == Tunnel) are the centreline nodes of a horizontal drift: height is the centreline height over
// sea in full double precision and depth is derived below the local surface. collapse is the ceiling height that
// cave-ins have opened above the bore.
struct ExcavationRecord {
  uint64_t id = 0;
  uint8_t body = 0;
  double nx = 0, ny = 0, nz = 0;
  double depth = 0;   // metres below the local surface
  double radius = 0;  // metres
  uint32_t revision = 0;
  double height = 0;    // metres over sea: tunnel node centreline height (double planet anchor)
  double collapse = 0;  // metres the tunnel roof has fallen open above the bore (cave-ins)
  uint8_t kind = 0;     // ExcavationKind; Shaft keeps the heightfield behaviour
  uint8_t ore = 0;      // OreType found at the tunnel node (0 = none)
};

// One lightweight support beam (timber set) with planet-anchored double endpoints and a radius. Wide tunnel nodes
// (radius > 1.25 m) need a beam segment within 2.0 m unless thick intact rock holds the roof.
struct SupportBeam {
  uint64_t id = 0;
  uint8_t body = 0;
  PlanetAnchor a, b;
  double radius = 0;  // metres
  uint32_t revision = 0;
};

// Hash bucket key only: anchor direction scaled to metres and quantized by LookupStep. It is not stored in a record.
struct LookupKey {
  int64_t x = 0, y = 0, z = 0;
  bool operator==(const LookupKey& o) const = default;
};

struct LookupKeyHash {
  std::size_t operator()(const LookupKey& k) const noexcept;
};

// Pointers returned by the find methods stay valid until the next change to the same store. Each change can move
// records in their bucket, so do not keep a pointer across add or remove calls.
class EditStore {
 public:
  // Adds a bulk edit. Returns false (and changes nothing) if the material is not bulk, the amount is not positive, the
  // anchor is not finite, or another bulk edit of the same body lies within DuplicateTolerance of the anchor.
  // On success, edit.id and edit.revision are set. The world adapter must match the body.
  bool addBulk(const WorldAdapter& world, BulkEdit& edit);
  const BulkEdit* findBulkNear(const WorldAdapter& world, const PlanetAnchor& anchor, double tolerance = DuplicateTolerance) const;
  // Nearest Deposited bulk record of the same body within tolerance of anchor, or nullptr. Used to grab loose rubble
  // on a dug floor before the player digs deeper.
  const BulkEdit* findDepositNear(const WorldAdapter& world, const PlanetAnchor& anchor,
                                  double tolerance = DuplicateTolerance) const;
  // Nearest Deposited bulk record of the same body whose direction lies within radius metres of anchor along the
  // surface, or nullptr. Height does not exclude a record: the live terrain piles above a stored anchor, so a hit on
  // the raised pile must still find it. The nearest full 3D distance wins. With looseOnly true, only loose rubble
  // records are considered.
  const BulkEdit* findDepositUnder(const WorldAdapter& world, const PlanetAnchor& anchor, double radius,
                                   bool looseOnly = false) const;
  // Nearest Removed bulk record of the same body whose direction lies within radius metres of anchor along the
  // surface, or nullptr. Height does not exclude a record: a brush dig finds the floor record under the hit. The
  // nearest full 3D distance wins.
  const BulkEdit* findRemovedUnder(const WorldAdapter& world, const PlanetAnchor& anchor, double radius) const;
  // Deepest removed ground below untouched ground near the direction of anchor, within radius metres along the
  // surface. Only Removed bulk records of the same body count. Returns 0 when there are none.
  double removedDepthNear(const WorldAdapter& world, const PlanetAnchor& anchor, double radius) const;
  bool removeBulk(uint64_t id);
  // All bulk records of the world's body, sorted by id (for saving).
  std::vector<BulkEdit> bulkRecords(const WorldAdapter& world) const;
  std::size_t bulkCount() const { return bulkCount_; }
  // Revision of the whole store: increases on every add, change or remove of any record. The tunnel bridge uses it
  // to skip per-frame scans, and a tunnel group is rebuilt only when a node revision in that group changed.
  uint32_t revision() const { return revision_; }

  // Adds a log record. Returns false (and changes nothing) if endpoints or sizes are not valid, or if another log of
  // the same body has a middle within DuplicateTolerance of this log's middle. On success, log.id and log.revision
  // are set. The world adapter must match the body.
  bool addLog(const WorldAdapter& world, LogRecord& log);
  double distanceToLog(const WorldAdapter& world, const LogRecord& log, const PlanetAnchor& anchor) const;
  const LogRecord* findLogNear(const WorldAdapter& world, const PlanetAnchor& anchor,
                               double tolerance = DuplicateTolerance) const;
  bool removeLog(uint64_t id);
  // All log records of the world's body, sorted by id (for saving).
  std::vector<LogRecord> logRecords(const WorldAdapter& world) const;
  std::size_t logCount() const { return logCount_; }

  // Adds an excavation node. Returns false (and changes nothing) if the direction is zero, depth or radius is not
  // finite, radius is not positive, or another node of the same body lies within DuplicateTolerance of it.
  // The probe record in findExcavationNear uses nx, ny, nz and depth; id, body and radius are ignored there.
  bool addExcavation(const WorldAdapter& world, ExcavationRecord& node);
  const ExcavationRecord* findExcavationNear(const WorldAdapter& world, const ExcavationRecord& probe,
                                             double tolerance = DuplicateTolerance) const;
  bool removeExcavation(uint64_t id);
  // All excavation records (shafts and tunnel nodes) of the world's body, sorted by id (for saving).
  std::vector<ExcavationRecord> excavationRecords(const WorldAdapter& world) const;
  std::size_t excavationCount() const { return excavationCount_; }

  // Tunnel nodes: ExcavationRecords with kind == Tunnel. height is metres over sea (double) and depth is derived below
  // the local surface. addTunnelNode returns false (and changes nothing) if direction or height is not finite, radius
  // is not positive, collapse is negative, or another tunnel node of the same body lies within
  // TunnelDuplicateTolerance of the full 3D anchor (surface distance plus height difference). On success node.id,
  // node.revision and node.depth are set. findExcavationNear only matches Shaft nodes.
  bool addTunnelNode(const WorldAdapter& world, ExcavationRecord& node);
  const ExcavationRecord* findTunnelNodeNear(const WorldAdapter& world, const PlanetAnchor& anchor,
                                             double tolerance = TunnelDuplicateTolerance) const;
  const ExcavationRecord* findTunnelNodeById(uint64_t id) const;
  bool updateTunnelNode(uint64_t id, double radius, double collapse);
  std::vector<ExcavationRecord> tunnelNodes(const WorldAdapter& world) const;

  // Support beams: planet-anchored double endpoints and a radius. addSupportBeam returns false (and changes nothing)
  // if an endpoint is not finite, both endpoints are equal, radius is not positive, or another beam of the same body
  // has a middle within DuplicateTolerance. On success beam.id and beam.revision are set.
  bool addSupportBeam(const WorldAdapter& world, SupportBeam& beam);
  double distanceToSupportBeam(const WorldAdapter& world, const SupportBeam& beam, const PlanetAnchor& anchor) const;
  const SupportBeam* findSupportBeamNear(const WorldAdapter& world, const PlanetAnchor& anchor,
                                         double tolerance = DuplicateTolerance) const;
  bool removeSupportBeam(uint64_t id);
  std::size_t supportBeamCount() const { return supportCount_; }
  std::vector<SupportBeam> supportBeams(const WorldAdapter& world) const;

 private:
  std::unordered_map<LookupKey, std::vector<BulkEdit>, LookupKeyHash> bulk_;
  std::unordered_map<LookupKey, std::vector<LogRecord>, LookupKeyHash> logs_;
  std::unordered_map<LookupKey, std::vector<ExcavationRecord>, LookupKeyHash> excavations_;
  std::unordered_map<LookupKey, std::vector<SupportBeam>, LookupKeyHash> supports_;
  std::unordered_map<uint64_t, LookupKey> bulkKeyOf_, logKeyOf_, excavationKeyOf_, supportKeyOf_;
  uint64_t nextId_ = 0;
  uint32_t revision_ = 0;
  std::size_t bulkCount_ = 0, logCount_ = 0, excavationCount_ = 0, supportCount_ = 0;
};

}  // namespace sandbox
