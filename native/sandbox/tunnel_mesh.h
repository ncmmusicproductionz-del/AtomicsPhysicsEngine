// Tunnel render mesh for the headless sandbox and the live engine bridge.
// Each tunnel node (ExcavationRecord with kind == Tunnel) becomes a ring of ten sides whose vertices use that node's own
// radius, at its own centreline height. Connected nodes (a drift or hall) form one group and are joined by quads; every
// vertex carries an inward normal (flipped towards the centreline) and the rock or ore colour from sampleAt at its
// direction and depth.
// Groups are cached: updateTunnelMesh rebuilds only the groups whose nodes changed (node added, widened, collapsed or
// removed) and keeps the cached geometry of every unchanged group. Never runs per frame.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "adapter.h"
#include "edit_store.h"
#include "geology.h"

namespace sandbox {

constexpr int TunnelMeshSides = 10;                    // sides of each ring
constexpr std::size_t MaxTunnelMeshVertices = 32768;   // vertex budget for one chart mesh (non-indexed triangle list)
constexpr double TunnelDrawRange = 80.0;               // metres; no tunnel node this near the camera means no tunnel draw
constexpr std::size_t TunnelMeshVerticesPerSegment = TunnelMeshSides * 2 * 3;

// One triangle-list vertex: local chart x and z in metres, y in metres over the sea (double precision), inward normal
// and rock/ore colour (0..1).
struct TunnelMeshVertex {
  double x = 0, y = 0, z = 0;
  float nx = 0, ny = 0, nz = 0;
  float r = 0, g = 0, b = 0;
};

// Flips a vertex normal towards a point on the segment centreline when it points away from it
// (dot(normal, vertex - centre) >= 0). Returns true when the normal was flipped.
bool flipNormalTowardCenterline(TunnelMeshVertex& v, double cx, double cy, double cz);

// One connected tunnel group (a drift, hall or chamber in one chart) with its cached triangle-list geometry.
struct TunnelMeshGroup {
  uint64_t key = 0;        // smallest node id in the group (stable while the group grows at its far end)
  uint64_t signature = 0;  // changes when a node of this group is added, modified or removed
  uint32_t nodes = 0;
  uint32_t segments = 0;
  bool truncated = false;
  std::vector<TunnelMeshVertex> vertices;  // cached group geometry, three vertices per triangle
};

// Centre of one tunnel node in local chart coordinates, kept for the draw distance check (no mesh rebuild needed).
struct TunnelMeshNode {
  double x = 0, z = 0;  // local chart metres
  double height = 0;    // centreline height over the sea
  double radius = 0;
  uint64_t group = 0;   // key of the group the node belongs to
};

struct TunnelMesh {
  std::vector<TunnelMeshGroup> groups;       // per-group cache, sorted by key
  std::vector<TunnelMeshVertex> vertices;    // combined triangle list ready to draw
  std::vector<TunnelMeshNode> nodeCenters;   // every tunnel node of the chart, for the draw distance check
  uint64_t signature = 0;                    // changes when any tunnel node of the chart changes
  uint64_t chart = 0;
  uint32_t nodes = 0;                        // tunnel nodes in this chart
  uint32_t segments = 0;                     // connected node pairs in the combined vertices
  uint32_t rebuiltGroups = 0;                // groups whose geometry was rebuilt by the last update
  uint32_t keptGroups = 0;                   // groups whose cached geometry was reused by the last update
  bool truncated = false;                    // vertex budget was reached; the rest of the drifts is not in this mesh
};

// Rock and ore colour for a geology sample: rock base colour mixed with the ore colour by richness.
void tunnelColour(const GeologySample& sample, float rgb[3]);

// Signature of the tunnel nodes of one chart (id, revision, radius, collapse, height and direction). A different
// signature means the mesh and the portal mask must be rebuilt. It does not depend on the player's position.
uint64_t tunnelMeshSignature(const WorldAdapter& world, const EditStore& store, uint64_t chartId);

// Updates the mesh of chartId and rebuilds only the groups whose nodes or links changed since the last call (node
// revisions from the store). Groups that did not change keep their cached vertices. The combined vertices never exceed
// MaxTunnelMeshVertices. Rings use each node's own radius and height; normals are flipped toward the node centreline.
// Changing chartId clears the cache.
void updateTunnelMesh(const WorldAdapter& world, const EditStore& store, uint64_t chartId, TunnelMesh& out);

// True when at least one tunnel node is within range of the camera point (local chart x and z in metres, height over
// the sea). The distance is measured to the node's sphere: distance to the centre minus its radius. An empty chart
// returns false, so the tunnel draw is skipped when no tunnel node is within about 80 m.
bool tunnelMeshNear(const TunnelMesh& mesh, double camX, double camY, double camZ, double range = TunnelDrawRange);

// Full rebuild from an empty group cache (same result as a first updateTunnelMesh call). Rings use each node's own
// radius and height; normals point inward towards the node centreline. Nodes without a connected neighbour in the same
// chart add no triangles.
void buildTunnelMesh(const WorldAdapter& world, const EditStore& store, uint64_t chartId, TunnelMesh& out);

}  // namespace sandbox
