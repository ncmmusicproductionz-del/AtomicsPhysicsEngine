#include "tunnel_mesh.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace sandbox {
namespace {

constexpr double Pi = 3.14159265358979323846;

struct NodeLocal {
  ExcavationRecord rec;
  ChartFrame chart;
  double x = 0, z = 0;  // local chart metres
  double h = 0;         // centreline height over the sea
  std::vector<int> link;
};

double linkReach(const ExcavationRecord& a, const ExcavationRecord& b) {
  // Consecutive drift nodes are one small dig step apart (a few centimetres). Parallel drifts of radius 1 m are a metre
  // or more apart and must not be joined. The reach stays far below a node radius.
  const double ra = a.radius > 0.0 ? a.radius : 0.0, rb = b.radius > 0.0 ? b.radius : 0.0;
  return std::max(0.30, 0.25 * (ra + rb));
}

void mix64(uint64_t& h, uint64_t v) {
  h ^= v;
  h *= 1099511628211ull;
}

void mixDouble(uint64_t& h, double v) {
  uint64_t b = 0;
  std::memcpy(&b, &v, sizeof b);
  mix64(h, b);
}

// Tunnel nodes of the world's body that sit on chartId, in store order.
std::vector<ExcavationRecord> chartNodes(const WorldAdapter& world, const EditStore& store, uint64_t chartId) {
  std::vector<ExcavationRecord> out;
  for (const ExcavationRecord& n : store.tunnelNodes(world)) {
    if (n.kind != static_cast<uint8_t>(ExcavationKind::Tunnel)) continue;
    if (!(n.radius > 0.0) || !std::isfinite(n.radius) || !std::isfinite(n.height) || !std::isfinite(n.collapse)) continue;
    const PlanetAnchor a{ n.nx, n.ny, n.nz, n.height };
    if (world.chartOf(a).id != chartId) continue;
    out.push_back(n);
  }
  return out;
}

// One connected group of node indices (a drift, hall or chamber) with its stable key (smallest node id).
struct GroupPlan {
  uint64_t key = 0;
  uint64_t signature = 0;
  std::vector<int> nodes;  // indices into the chart node list, sorted by node id
};

uint64_t chartSignature(uint64_t chartId, const std::vector<ExcavationRecord>& recs) {
  uint64_t h = 1469598103934665603ull;
  mix64(h, chartId);
  mix64(h, recs.size());
  for (const ExcavationRecord& n : recs) {
    mix64(h, n.id);
    mix64(h, n.revision);
    mix64(h, static_cast<uint64_t>(n.kind));
    mix64(h, static_cast<uint64_t>(n.ore));
    mixDouble(h, n.nx);
    mixDouble(h, n.ny);
    mixDouble(h, n.nz);
    mixDouble(h, n.height);
    mixDouble(h, n.radius);
    mixDouble(h, n.collapse);
  }
  return h;
}

uint64_t groupSignature(uint64_t chartId, const std::vector<NodeLocal>& nodes, const std::vector<int>& members) {
  uint64_t h = 1469598103934665603ull;
  mix64(h, chartId);
  mix64(h, members.size());
  for (int i : members) {
    const ExcavationRecord& n = nodes[static_cast<std::size_t>(i)].rec;
    mix64(h, n.id);
    mix64(h, n.revision);
    mix64(h, static_cast<uint64_t>(n.kind));
    mix64(h, static_cast<uint64_t>(n.ore));
    mixDouble(h, n.nx);
    mixDouble(h, n.ny);
    mixDouble(h, n.nz);
    mixDouble(h, n.height);
    mixDouble(h, n.radius);
    mixDouble(h, n.collapse);
  }
  return h;
}

// Builds the ring mesh of one group only. Every ring uses its node's own radius and height; normals start outward and
// are flipped towards the node centreline; colours come from sampleAt at each vertex's direction and depth.
void buildGroupGeometry(const WorldAdapter& world, uint64_t chartId, const std::vector<NodeLocal>& nodes,
                        const GroupPlan& plan, TunnelMeshGroup& out) {
  out.vertices.clear();
  out.signature = plan.signature;
  out.nodes = static_cast<uint32_t>(plan.nodes.size());
  out.segments = 0;
  out.truncated = false;

  // Local index in the group for each chart node, -1 when the node is in another group.
  std::vector<int> localIndex(nodes.size(), -1);
  for (std::size_t k = 0; k < plan.nodes.size(); k++) localIndex[static_cast<std::size_t>(plan.nodes[k])] = static_cast<int>(k);

  std::vector<std::vector<TunnelMeshVertex>> rings(plan.nodes.size(), std::vector<TunnelMeshVertex>(TunnelMeshSides));
  for (std::size_t k = 0; k < plan.nodes.size(); k++) {
    const NodeLocal& nl = nodes[static_cast<std::size_t>(plan.nodes[k])];
    // Neighbours inside this group only.
    std::vector<int> link;
    for (int j : nl.link) {
      if (localIndex[static_cast<std::size_t>(j)] >= 0) link.push_back(j);
    }
    if (link.empty()) continue;

    double tx = 0, ty = 0, tz = 0;
    if (link.size() == 1) {
      const NodeLocal& o = nodes[static_cast<std::size_t>(link[0])];
      tx = o.x - nl.x;
      ty = o.h - nl.h;
      tz = o.z - nl.z;
    } else {
      const NodeLocal& a = nodes[static_cast<std::size_t>(link[0])];
      const NodeLocal& b = nodes[static_cast<std::size_t>(link[1])];
      tx = b.x - a.x;
      ty = b.h - a.h;
      tz = b.z - a.z;
    }
    double tl = std::sqrt(tx * tx + ty * ty + tz * tz);
    if (!(tl > 1e-12)) {
      const PlanetAnchor a{ nl.rec.nx, nl.rec.ny, nl.rec.nz, nl.rec.height };
      double cx[3] = {}, cz[3] = {};
      world.axesAt(a, cx, cz);
      // level tangent at this place, as a chart-local direction
      const LocalPoint l0 = world.toLocal(a);
      const PlanetAnchor p1 = world.anchorAt(nl.chart, l0.x + 1.0, l0.z, nl.rec.height);
      const LocalPoint l1 = world.toLocal(p1);
      tx = l1.x - l0.x;
      ty = 0;
      tz = l1.z - l0.z;
      tl = std::sqrt(tx * tx + tz * tz);
      if (!(tl > 1e-12)) {
        tx = cx[0];
        ty = 0;
        tz = cz[0];
        tl = std::sqrt(tx * tx + tz * tz);
      }
    }
    tx /= tl;
    ty /= tl;
    tz /= tl;
    // side = up x tangent (horizontal), up2 = tangent x side; both unit and perpendicular to tangent
    double sx = -tz, sy = 0.0, sz = tx;
    double sl = std::sqrt(sx * sx + sz * sz);
    if (!(sl > 1e-9)) {
      sx = 1, sy = 0, sz = 0;
      sl = 1;
    }
    sx /= sl;
    sy /= sl;
    sz /= sl;
    double ux = ty * sz - tz * sy, uy = tz * sx - tx * sz, uz = tx * sy - ty * sx;
    double ul = std::sqrt(ux * ux + uy * uy + uz * uz);
    if (!(ul > 1e-9)) {
      ux = 0, uy = 1, uz = 0;
      ul = 1;
    }
    ux /= ul;
    uy /= ul;
    uz /= ul;
    const double R = nl.rec.radius;
    for (int s = 0; s < TunnelMeshSides; s++) {
      const double a = 2.0 * Pi * static_cast<double>(s) / static_cast<double>(TunnelMeshSides);
      const double ca = std::cos(a), sa = std::sin(a);
      const double ox = sx * ca + ux * sa, oy = sy * ca + uy * sa, oz = sz * ca + uz * sa;
      TunnelMeshVertex& v = rings[k][static_cast<std::size_t>(s)];
      v.x = nl.x + ox * R;
      v.y = nl.h + oy * R;
      v.z = nl.z + oz * R;
      // Start with the radial (outward) normal, then flip it towards the node centreline.
      v.nx = static_cast<float>(ox);
      v.ny = static_cast<float>(oy);
      v.nz = static_cast<float>(oz);
      flipNormalTowardCenterline(v, nl.x, nl.h, nl.z);
      const PlanetAnchor vertexAnchor = world.anchorAt(nl.chart, v.x, v.z, v.y);
      PlanetAnchor flat = vertexAnchor;
      flat.height = 0.0;
      const double ground = world.groundHeight(flat);
      const double depth = std::isfinite(ground) ? std::max(0.0, ground - v.y) : 0.0;
      const double ln = std::sqrt(vertexAnchor.nx * vertexAnchor.nx + vertexAnchor.ny * vertexAnchor.ny +
                                  vertexAnchor.nz * vertexAnchor.nz);
      const D3 dir = ln > 1e-12 ? D3{ vertexAnchor.nx / ln, vertexAnchor.ny / ln, vertexAnchor.nz / ln } : D3{ 0, 1, 0 };
      const GeologySample sample = sampleAt(world, dir, depth);
      float rgb[3] = {};
      tunnelColour(sample, rgb);
      v.r = rgb[0];
      v.g = rgb[1];
      v.b = rgb[2];
    }
  }

  // Quads between linked nodes of this group, each pair once. The vertex budget caps the group geometry.
  (void)chartId;
  for (std::size_t k = 0; k < plan.nodes.size(); k++) {
    const NodeLocal& a = nodes[static_cast<std::size_t>(plan.nodes[k])];
    for (int j : a.link) {
      if (localIndex[static_cast<std::size_t>(j)] < 0) continue;  // other group
      const int kj = localIndex[static_cast<std::size_t>(j)];
      if (kj <= static_cast<int>(k)) continue;  // pair once (group nodes are processed in a fixed order)
      if (out.vertices.size() + TunnelMeshVerticesPerSegment > MaxTunnelMeshVertices) {
        out.truncated = true;
        return;
      }
      const std::vector<TunnelMeshVertex>& ra = rings[k];
      const std::vector<TunnelMeshVertex>& rb = rings[static_cast<std::size_t>(kj)];
      for (int s = 0; s < TunnelMeshSides; s++) {
        const int s2 = (s + 1) % TunnelMeshSides;
        const TunnelMeshVertex& a0 = ra[static_cast<std::size_t>(s)];
        const TunnelMeshVertex& a1 = ra[static_cast<std::size_t>(s2)];
        const TunnelMeshVertex& b0 = rb[static_cast<std::size_t>(s)];
        const TunnelMeshVertex& b1 = rb[static_cast<std::size_t>(s2)];
        out.vertices.push_back(a0);
        out.vertices.push_back(b0);
        out.vertices.push_back(b1);
        out.vertices.push_back(a0);
        out.vertices.push_back(b1);
        out.vertices.push_back(a1);
      }
      out.segments++;
    }
  }
}

}  // namespace

bool flipNormalTowardCenterline(TunnelMeshVertex& v, double cx, double cy, double cz) {
  const double dx = v.x - cx, dy = v.y - cy, dz = v.z - cz;
  const double dot = v.nx * dx + v.ny * dy + v.nz * dz;
  if (dot < 0.0) return false;  // already points to the centreline
  v.nx = -v.nx;
  v.ny = -v.ny;
  v.nz = -v.nz;
  return true;
}

void tunnelColour(const GeologySample& sample, float rgb[3]) {
  float r = 0.62f, g = 0.53f, b = 0.40f;  // sedimentary: sandstone
  switch (sample.rock) {
    case RockType::Sedimentary: r = 0.62f, g = 0.53f, b = 0.40f; break;
    case RockType::Metamorphic: r = 0.42f, g = 0.44f, b = 0.47f; break;
    case RockType::Igneous: r = 0.52f, g = 0.50f, b = 0.48f; break;
    case RockType::DeepBasalt: r = 0.20f, g = 0.20f, b = 0.22f; break;
  }
  float or_ = 0, og = 0, ob = 0;
  bool ore = false;
  switch (sample.ore) {
    case OreType::Copper: or_ = 0.74f, og = 0.43f, ob = 0.22f, ore = true; break;
    case OreType::Tin: or_ = 0.69f, og = 0.71f, ob = 0.73f, ore = true; break;
    case OreType::Iron: or_ = 0.62f, og = 0.35f, ob = 0.26f, ore = true; break;
    case OreType::None: break;
  }
  const float k = ore ? float(std::clamp(sample.richness, 0.0, 1.0) * 0.85) : 0.0f;
  rgb[0] = r + (or_ - r) * k;
  rgb[1] = g + (og - g) * k;
  rgb[2] = b + (ob - b) * k;
}

uint64_t tunnelMeshSignature(const WorldAdapter& world, const EditStore& store, uint64_t chartId) {
  return chartSignature(chartId, chartNodes(world, store, chartId));
}

void updateTunnelMesh(const WorldAdapter& world, const EditStore& store, uint64_t chartId, TunnelMesh& out) {
  if (out.chart != chartId) {
    out.groups.clear();
    out.vertices.clear();
    out.signature = 0;
    out.chart = chartId;
  }
  out.chart = chartId;
  out.vertices.clear();
  out.segments = 0;
  out.rebuiltGroups = 0;
  out.keptGroups = 0;
  out.truncated = false;
  out.nodeCenters.clear();
  const std::vector<ExcavationRecord> recs = chartNodes(world, store, chartId);
  out.signature = chartSignature(chartId, recs);  // one chart pass per update, not one per frame

  std::vector<NodeLocal> nodes;
  nodes.reserve(recs.size());
  for (const ExcavationRecord& n : recs) {
    NodeLocal nl;
    nl.rec = n;
    nl.chart = world.chartOf(PlanetAnchor{ n.nx, n.ny, n.nz, n.height });
    const LocalPoint l = world.toLocal(PlanetAnchor{ n.nx, n.ny, n.nz, n.height });
    nl.x = l.x;
    nl.z = l.z;
    nl.h = n.height;
    nodes.push_back(nl);
  }
  out.nodes = static_cast<uint32_t>(nodes.size());
  if (nodes.empty()) {
    out.groups.clear();
    return;
  }

  // Link consecutive drift nodes of the same chart.
  for (std::size_t i = 0; i < nodes.size(); i++) {
    for (std::size_t j = i + 1; j < nodes.size(); j++) {
      const double dx = nodes[j].x - nodes[i].x, dz = nodes[j].z - nodes[i].z, dh = nodes[j].h - nodes[i].h;
      const double d = std::sqrt(dx * dx + dz * dz + dh * dh);
      if (d <= linkReach(nodes[i].rec, nodes[j].rec)) {
        nodes[i].link.push_back(static_cast<int>(j));
        nodes[j].link.push_back(static_cast<int>(i));
      }
    }
  }

  // Connected groups (components of the link graph); each gets its smallest node id as key.
  std::vector<int> seen(nodes.size(), 0);
  std::vector<GroupPlan> plans;
  std::vector<int> stack;
  for (std::size_t i = 0; i < nodes.size(); i++) {
    if (seen[i]) continue;
    GroupPlan plan;
    stack.clear();
    stack.push_back(static_cast<int>(i));
    seen[i] = 1;
    plan.key = nodes[i].rec.id;
    while (!stack.empty()) {
      const int at = stack.back();
      stack.pop_back();
      plan.nodes.push_back(at);
      const uint64_t id = nodes[static_cast<std::size_t>(at)].rec.id;
      if (id < plan.key) plan.key = id;
      for (int nb : nodes[static_cast<std::size_t>(at)].link) {
        if (!seen[static_cast<std::size_t>(nb)]) {
          seen[static_cast<std::size_t>(nb)] = 1;
          stack.push_back(nb);
        }
      }
    }
    std::sort(plan.nodes.begin(), plan.nodes.end(),
              [&](int a, int b) { return nodes[static_cast<std::size_t>(a)].rec.id < nodes[static_cast<std::size_t>(b)].rec.id; });
    plan.signature = groupSignature(chartId, nodes, plan.nodes);
    plans.push_back(std::move(plan));
  }
  std::sort(plans.begin(), plans.end(), [](const GroupPlan& a, const GroupPlan& b) { return a.key < b.key; });

  // Node centres for the draw distance check, each tagged with its group.
  std::vector<uint64_t> nodeGroup(nodes.size(), 0);
  for (const GroupPlan& plan : plans)
    for (int idx : plan.nodes) nodeGroup[static_cast<std::size_t>(idx)] = plan.key;
  out.nodeCenters.reserve(nodes.size());
  for (std::size_t i = 0; i < nodes.size(); i++) {
    TunnelMeshNode nc;
    nc.x = nodes[i].x;
    nc.z = nodes[i].z;
    nc.height = nodes[i].h;
    nc.radius = nodes[i].rec.radius;
    nc.group = nodeGroup[i];
    out.nodeCenters.push_back(nc);
  }

  // Reuse the cached geometry of every group whose key and signature did not change; rebuild only changed groups.
  const std::vector<TunnelMeshGroup> old = std::move(out.groups);
  out.groups.clear();
  out.groups.reserve(plans.size());
  for (const GroupPlan& plan : plans) {
    auto cached = std::find_if(old.begin(), old.end(), [&](const TunnelMeshGroup& g) { return g.key == plan.key; });
    if (cached != old.end() && cached->signature == plan.signature && cached->nodes == plan.nodes.size()) {
      out.groups.push_back(*cached);
      out.keptGroups++;
      continue;
    }
    TunnelMeshGroup group;
    group.key = plan.key;
    buildGroupGeometry(world, chartId, nodes, plan, group);
    out.groups.push_back(std::move(group));
    out.rebuiltGroups++;
  }

  // Combine the cached group geometry into one triangle list inside the vertex budget.
  for (const TunnelMeshGroup& group : out.groups) {
    if (group.truncated) out.truncated = true;
    std::size_t take = group.vertices.size();
    const std::size_t room = out.vertices.size() < MaxTunnelMeshVertices ? MaxTunnelMeshVertices - out.vertices.size() : 0;
    if (take > room) {
      take = room - room % 3;  // whole triangles only
      out.truncated = true;
    }
    out.vertices.insert(out.vertices.end(), group.vertices.begin(), group.vertices.begin() + static_cast<std::ptrdiff_t>(take));
    out.segments += static_cast<uint32_t>(take / TunnelMeshVerticesPerSegment);
  }
}

void buildTunnelMesh(const WorldAdapter& world, const EditStore& store, uint64_t chartId, TunnelMesh& out) {
  out.groups.clear();
  out.vertices.clear();
  out.nodeCenters.clear();
  out.signature = 0;
  out.chart = ~0ull;  // force the cache to start empty
  updateTunnelMesh(world, store, chartId, out);
}

bool tunnelMeshNear(const TunnelMesh& mesh, double camX, double camY, double camZ, double range) {
  if (!(range >= 0.0) || !std::isfinite(range)) return false;
  if (!std::isfinite(camX) || !std::isfinite(camY) || !std::isfinite(camZ)) return false;
  for (const TunnelMeshNode& n : mesh.nodeCenters) {
    const double dx = camX - n.x, dy = camY - n.height, dz = camZ - n.z;
    const double distance = std::sqrt(dx * dx + dy * dy + dz * dz) - (n.radius > 0.0 ? n.radius : 0.0);
    if (distance <= range) return true;
  }
  return false;
}

}  // namespace sandbox
