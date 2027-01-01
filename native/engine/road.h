// Bezier roads on the planet: a 2D plan-view cubic Bezier flattened into arc-length samples for lateral offsets, and one
// grade-limited elevation profile h(s) shared by every cross-section, so a road across a slope stays level sideways.
// A RoadNetwork joins segments at shared RoadNode elevations and fills the corners between them with flat junction pads.
// H_final is used by contact checks (Game::groundAt, moving.inc, sandbox adapter), by the strip mesh (road.vert/road.frag)
// and by the planet terrain shader (common.glsl reads the arc-length samples from ROADG). The raw planet formulas in
// planet::height() stay untouched: roads sit on top of them. No Vulkan or window dependency, so the sandbox can include this.
// The vehicle model builds on wheelTest: four vertical wheel raycasts onto H_final feed a spring-damper suspension at each
// corner (heave, pitch and roll), with throttle, brake and bicycle steering, and a pure-pursuit driver that follows a route.
#pragma once
#include "planet.h"
#include "../sandbox/vehicle.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace road {
struct V2 {  // metres in the local (east, north) tangent plane of the road's chart: x along Chart::X, z along Chart::Z
  double x = 0, z = 0;
};

inline V2 operator+(V2 a, V2 b) { return { a.x + b.x, a.z + b.z }; }

inline V2 operator-(V2 a, V2 b) { return { a.x - b.x, a.z - b.z }; }

inline V2 operator*(V2 a, double t) { return { a.x * t, a.z * t }; }

inline double dot2(V2 a, V2 b) { return a.x * b.x + a.z * b.z; }

inline double cross2(V2 a, V2 b) { return a.x * b.z - a.z * b.x; }

inline double len2(V2 a) { return std::sqrt(dot2(a, a)); }

inline V2 perpLeft(V2 t) { return { -t.z, t.x }; }  // rotateLeft(tangent)

inline double smooth01(double u) { return u * u * (3 - 2 * u); }

// optional junction markings drawn per pixel in road.frag from the pad record; no extra geometry
enum Marking : uint32_t {
  kMarkNone = 0,
  kMarkTurnArcs = 1u << 0,  // turn guide arcs between incoming and outgoing lane offsets
  kMarkStopBars = 1u << 1,  // stop bar across each arm at the pad edge
  kMarkHatch = 1u << 2,     // hatched yellow box in the middle of the junction
  kMarkAll = kMarkTurnArcs | kMarkStopBars | kMarkHatch,
};

// surface mode of a road sample: fill cuts/fills the terrain, a bridge keeps the terrain untouched and adds piers, a tunnel
// leaves the hillside surface intact and adds an inward arch shell
enum SurfaceMode : uint8_t { kSurfaceFill = 0, kSurfaceBridge = 1, kSurfaceTunnel = 2 };

// one traffic lane of a road segment: signed lateral offset (+left of node0 -> node1) and travel direction
// (+1 travels node0 -> node1, -1 travels node1 -> node0). Forward lanes keep right (negative w), backward lanes keep right
// on the opposite side (positive w), so a two-lane road is {-1.75, +1} and {+1.75, -1}.
struct Lane {
  double w = 0;
  int dir = 1;
};

// per-incoming-lane turn permissions: a bitmask of allowed movements at the approach node. Rules drive both the
// procedural lane arrows drawn on the asphalt and the future lane connectors; 0 means automatic.
enum TurnAction : uint32_t {
  kTurnLeft = 1u << 0,
  kTurnStraight = 1u << 1,
  kTurnRight = 1u << 2,
  kTurnUturn = 1u << 3,
  kTurnAll = kTurnLeft | kTurnStraight | kTurnRight | kTurnUturn,
  kTurnNonUturn = kTurnLeft | kTurnStraight | kTurnRight,
};

// per-node U-turn policy: auto keeps U-turns only at terminal nodes (or where only U-turn geometry exists),
// allow adds U-turns wherever the opposite lane is available, ban forbids them even when a lane rule asks for one.
enum UturnPolicy : uint8_t { kUturnAuto = 0, kUturnAllow = 1, kUturnBan = 2 };

// one explicit lane rule, keyed by an incoming lane (the lane whose arrival node is node)
struct LaneRule {
  int node = -1, seg = -1, lane = -1;
  uint32_t turns = 0;  // TurnAction bits; 0 is never stored (it means automatic)
};

inline uint32_t classifyTurn(V2 tin, V2 tout) {
  const double dp = dot2(tin, tout), cr = cross2(tin, tout);
  if (dp < -0.7) return kTurnUturn;    // sharper than about 135 degrees
  if (dp > 0.7) return kTurnStraight;  // within about 45 degrees of straight ahead
  return cr > 0 ? kTurnLeft : kTurnRight;  // +left normal in the (x, z) chart plane
}

// lane arrow geometry in the (s, w) frame: length, approach offset from the segment end and minimum segment length
inline constexpr double kLaneArrowLen = 3.2;
inline constexpr double kLaneArrowEnd = 5.2;
inline constexpr double kLaneArrowMinSeg = 8.0;

// a road type is a lane layout: overall carriageway width plus how many lanes run each way. Asymmetric and one-way layouts
// have zero lanes in one direction or unequal counts. The offsets are spread evenly across the carriageway.
struct RoadType {
  const char* name = "";
  double halfWidth = 3.5;
  int forward = 1, backward = 1;
};

inline const std::vector<RoadType>& roadTypes() {
  static const std::vector<RoadType> types = {
    { "Two-lane", 3.5, 1, 1 },
    { "One-way 2", 3.5, 2, 0 },
    { "2+1", 5.25, 2, 1 },
    { "Four-lane", 7.0, 2, 2 },
    { "One-way 3", 5.25, 3, 0 },
    { "3+1", 7.0, 3, 1 },
  };
  return types;
}

inline int roadTypeCount() { return int(roadTypes().size()); }

inline const RoadType& roadTypeAt(int index) {
  const auto& t = roadTypes();
  return t[size_t(std::clamp(index, 0, int(t.size()) - 1))];
}

// road class template for traffic: lane width, shoulder, speed limit, allowed vehicle classes and lane rules
enum TrafficVehicleClass : uint32_t { kVehicleCar = 1u << 0, kVehicleTruck = 1u << 1, kVehicleBus = 1u << 2 };
constexpr uint32_t kVehicleAll = kVehicleCar | kVehicleTruck | kVehicleBus;

struct RoadClassDef {
  const char* name = "";
  double laneWidth = 3.5, shoulder = 0.5, speedLimit = 14.0;  // metres and m/s
  bool overtake = true, uTurn = true;
  uint32_t allowedVehicles = kVehicleAll;
  int forward = 1, backward = 1;
};

inline RoadClassDef roadClassDefAt(int typeIndex) {
  switch (std::clamp(typeIndex, 0, 5)) {
    case 0: return { "Two-lane", 3.5, 0.5, 13.9, true, true, kVehicleAll, 1, 1 };
    case 1: return { "One-way 2", 3.5, 0.5, 16.7, true, false, kVehicleAll, 2, 0 };
    case 2: return { "2+1", 3.5, 0.75, 19.4, true, true, kVehicleAll, 2, 1 };
    case 3: return { "Four-lane", 3.5, 0.75, 27.8, true, true, kVehicleAll, 2, 2 };
    case 4: return { "One-way 3", 3.5, 0.75, 19.4, true, false, kVehicleAll, 3, 0 };
    default: return { "3+1", 3.5, 0.75, 27.8, true, true, kVehicleAll, 3, 1 };
  }
}

// road placement tools and snapping options
enum RoadPlacementMode : int { kPlaceFreeform = 0, kPlaceStraight = 1, kPlaceCurved = 2, kPlaceGrid = 3, kUpgradeRoad = 4, kDeleteRoad = 5 };

struct SnapSettings {
  bool nodes = true, segments = true, angles = true, grid = false, guidelines = true;
  double nodeRadius = 5.0, segmentRadius = 2.5;
  double angleStepDeg = 15.0, angleToleranceDeg = 6.0;
  double guidelineToleranceDeg = 8.0, guidelineReach = 18.0;
  double gridSpacing = 8.0;
};

struct SnapResult {
  V2 p;
  int node = -1, seg = -1;
  double t = 0, s = 0;
  bool onNode = false, onSegment = false, onAngle = false, onGrid = false, onGuideline = false;
};

// procedural junction marking styles drawn per pixel in road.frag
enum MarkLineStyle : int { kLineSolid = 0, kLineDashed = 1, kLineDoubleSolid = 2, kLineDoubleDashed = 3 };
enum MarkCrossStyle : int { kCrossZebra = 0, kCrossDoubleZebra = 1, kCrossParallel = 2, kCrossLadder = 3 };
enum MarkFillStyle : int { kFillChevron = 0, kFillStripes = 1, kFillGrid = 2, kFillSolid = 3, kFillPavement = 4, kFillGrass = 5 };

// a dynamic marking anchor: nodeOrSegmentId, approach arm index, lateral offset across the arm and shift along the arm.
// It stores no frozen world position, so it follows a moved node, a widened road or a split segment.
struct MarkPoint {
  int target = -1;          // node ID (segment == false) or segment ID (segment == true)
  bool segment = false;
  int approach = 0;         // pad arm index for node anchors
  double lateralW = 0;      // metres to the left of the arm direction (node) or left of travel (segment)
  double splitShift = 0;    // metres outward from the node (node) or arc length along the segment (segment)
};

struct MarkLine {
  MarkPoint a, b;
  int style = kLineSolid;
  uint32_t color = 0xE8E8DC, color2 = 0xE8E8DC;
  float width = 0.14f, dash = 1.5f, gap = 1.5f;
};

struct MarkCrosswalk {
  MarkPoint a, b;
  int style = kCrossZebra;
  uint32_t color = 0xE8E8DC, color2 = 0xD0D0C8;
  float width = 2.4f;
};

struct MarkFiller {
  std::vector<MarkPoint> outline;
  int style = kFillStripes;
  uint32_t color = 0xE0C030;
};

// one saved template line in normalized pad coordinates (x, z divided by radius), with rotation and mirror applied later
struct TplLine {
  float ax = 0, az = 0, bx = 0, bz = 0;
  int style = kLineSolid;
  uint32_t color = 0xE8E8DC, color2 = 0xE8E8DC;
  float width = 0.14f, dash = 1.5f, gap = 1.5f;
};

struct MarkTemplate {
  std::string name;
  float radius = 1;
  std::vector<TplLine> lines;
};

// one arc-length sample of the centreline: plan position, arc length, unit left normal, centreline height over the sea, and
// the approximate embankment toe widths on the left (+normal) and right (-normal) sides (used for bounds and mesh columns)
struct Sample {
  double x = 0, z = 0, s = 0;
  double nx = 0, nz = 1;
  double h = 0;
  double el = 0, er = 0;
  double terrain = 0;      // raw terrain height under the centreline
  uint8_t mode = kSurfaceFill;
  uint8_t wall = 0;        // cut deep enough for a retaining wall
  uint8_t rail = 0;        // high fill or bridge with a guardrail
};

// a query point in the road's local plane: arc length, signed lateral offset (+ is left) and profile height
struct Query {
  bool inside = false;
  double s = 0, w = 0, h = 0;
  double over = 0;  // metres past a segment end along the tangent (0 inside the polyline span)
  int mode = kSurfaceFill;
  int wall = 0, rail = 0;
  double terrain = 0;
};

// a connection point shared by one or more segments; h is the common deck elevation so meeting roads never make a step
struct RoadNode {
  V2 p;
  double h = 0;
  double radius = 0;
  std::vector<V2> patch;  // convex junction patch at h, in chart-local metres
  uint32_t marks = kMarkAll;  // per-node marking rule (Marking bits); 0 draws none
  double laneOffset = 0;       // +-w lane offset for guide arcs; 0 uses half the road half width
  UturnPolicy uturn = kUturnAuto;  // U-turn policy for lanes arriving at this node
};

// one cubic Bezier P0..P3 with its own half-width, sample array and the node IDs its two ends are pinned to
struct RoadSegment {
  static constexpr int kLut = 512;         // steps of t in the arc-length lookup table
  static constexpr double kSpacing = 1.0;  // metres between arc-length samples
  static constexpr int kMinSeg = 2, kMaxSeg = 1024;
  static constexpr double kSmooth = 12.0;  // metres, half width of the moving average over raw terrain
  static constexpr double kMaxToe = 80.0;  // metres, longest embankment toe that is followed
  static constexpr double kBridgeRise = 8.0;    // fill higher than this over raw terrain becomes a bridge
  static constexpr double kBridgeWater = 2.0;   // clearance over below-sea-level terrain
  static constexpr double kTunnelDepth = 6.0;   // overburden deeper than this becomes a tunnel
  static constexpr double kWallCut = 1.0;       // cut deeper than this gets a retaining wall
  static constexpr double kWallRun = 0.45;      // narrow run used by a retaining wall instead of a wide slope
  static constexpr double kFillRail = 2.0;      // high fill above terrain that gets a guardrail
  static constexpr double kPierSpacing = 20.0;
  static constexpr double kLotSpacing = 18.0, kLotDepth = 6.0, kLotHalf = 5.0, kShoulder = 1.5;

  V2 ctrl[4];  // P0, P1, P2, P3 in the chart's local plane
  int node0 = -1, node1 = -1;
  int type = 0;            // index into roadTypes(), -1 for a custom width/layout
  std::vector<Lane> lanes; // real lane array: offsets and directions, regenerated from the type
  double halfWidth = 3.5;
  double maxGrade = 0.10;  // |dh/ds| limit (10 percent)
  double repose = 1.5;     // m: horizontal run per metre of embankment height (1.5 : 1)
  double length = 0, ds = 1;
  double flatStart = 0, flatEnd = 0;  // metres of flat approach at each shared node
  std::vector<double> lut;  // cumulative arc length at kLut + 1 values of t
  std::vector<Sample> sample;
  struct BridgePier { V2 p; double top = 0, bottom = 0; };
  struct Lot { V2 c; double yaw = 0, halfLen = 5, halfWid = 3, h = 0; int side = 1; };
  std::vector<BridgePier> piers;
  std::vector<Lot> lots;
  double minX = 0, maxX = 0, minZ = 0, maxZ = 0;

  V2 at(double t) const {
    const double u = 1 - t;
    return ctrl[0] * (u * u * u) + ctrl[1] * (3 * u * u * t) + ctrl[2] * (3 * u * t * t) + ctrl[3] * (t * t * t);
  }

  // parameter t of arc length s through the lookup table
  double tOfS(double s) const {
    if (lut.size() < 2 || !(length > 0)) return 0;
    s = std::clamp(s, 0.0, length);
    auto it = std::lower_bound(lut.begin(), lut.end(), s);
    const int i = int(it - lut.begin());
    if (i <= 0) return 0;
    if (i >= int(lut.size())) return 1;
    const double s0 = lut[i - 1], s1 = lut[i], f = s1 > s0 ? (s - s0) / (s1 - s0) : 0;
    return ((i - 1) + f) / double(kLut);
  }

  // flatten the plan curve into arc-length samples with unit left normals (rotateLeft(tangent) = (-tz, tx))
  void flatten() {
    sample.clear();
    lut.assign(kLut + 1, 0.0);
    length = 0;
    V2 prev = at(0);
    for (int i = 1; i <= kLut; i++) {
      const V2 p = at(i / double(kLut));
      lut[i] = lut[i - 1] + len2(p - prev);
      prev = p;
    }
    length = lut[kLut];
    minX = maxX = minZ = maxZ = 0;
    if (!(length > 1e-4)) return;
    const int n = std::clamp(int(std::ceil(length / kSpacing)), kMinSeg, kMaxSeg);
    ds = length / n;
    sample.resize(size_t(n + 1));
    for (int i = 0; i <= n; i++) {
      const double s = i * ds;
      const V2 p = at(tOfS(s));
      sample[size_t(i)].x = p.x;
      sample[size_t(i)].z = p.z;
      sample[size_t(i)].s = s;
    }
    auto pos = [&](int k) { return V2{ sample[size_t(k)].x, sample[size_t(k)].z }; };
    for (int i = 0; i <= n; i++) {
      const V2 d = i == 0 ? pos(1) - pos(0) : i == n ? pos(n) - pos(n - 1) : pos(i + 1) - pos(i - 1);
      const double l = len2(d);
      const double tx = l > 1e-12 ? d.x / l : 1, tz = l > 1e-12 ? d.z / l : 0;
      sample[size_t(i)].nx = -tz;
      sample[size_t(i)].nz = tx;
    }
  }

  // build h(s): raw terrain, moving average, endpoints pinned to the shared node heights, the forward/backward
  // |dh/ds| <= maxGrade clamp (with smoothing passes so grade crests are not sharp kinks), and flat junction approaches
  void buildProfile(const planet::Chart& chart, double hStart, double hEnd, double flat0, double flat1) {
    flatten();
    const int n = int(sample.size()) - 1;
    if (n < kMinSeg) return;
    // raw terrain under each sample, then a moving average
    std::vector<double> h(size_t(n + 1));
    for (int i = 0; i <= n; i++) {
      Sample& q = sample[size_t(i)];
      q.terrain = planet::height(chart.dir(q.x, q.z));
      h[size_t(i)] = q.terrain;
    }
    const int w = std::max(1, int(std::llround(kSmooth / ds)));
    std::vector<double> tmp(size_t(n + 1));
    for (int pass = 0; pass < 2; pass++) {
      for (int i = 0; i <= n; i++) {
        double sum = 0;
        int cnt = 0;
        for (int k = std::max(0, i - w); k <= std::min(n, i + w); k++) {
          sum += h[size_t(k)];
          cnt++;
        }
        tmp[size_t(i)] = sum / cnt;
      }
      h.swap(tmp);
      h[0] = hStart;
      h[size_t(n)] = hEnd;
    }
    // clamp the longitudinal grade |dh/ds| <= maxGrade, with both endpoints pinned to their shared node elevation. A
    // steeper natural rise is cut into the hill; a steeper fall stays raised as an embankment over the gully. A short
    // smoothing pass between clamps rounds the grade crests without letting any slope pass the limit.
    double g = maxGrade;
    g = std::max(g, (std::fabs(hEnd - hStart) / length) * 1.0001 + 1e-12);
    const double step = g * ds;
    auto clampPass = [&]() {
      h[0] = hStart;
      h[size_t(n)] = hEnd;
      for (int pass = 0; pass < 16; pass++) {
        for (int i = 1; i < n; i++) h[size_t(i)] = std::clamp(h[size_t(i)], h[size_t(i - 1)] - step, h[size_t(i - 1)] + step);
        for (int i = n - 1; i > 0; i--) h[size_t(i)] = std::clamp(h[size_t(i)], h[size_t(i + 1)] - step, h[size_t(i + 1)] + step);
      }
    };
    clampPass();
    for (int it = 0; it < 12; it++) {
      for (int i = 1; i < n; i++) tmp[size_t(i)] = 0.25 * h[size_t(i - 1)] + 0.5 * h[size_t(i)] + 0.25 * h[size_t(i + 1)];
      for (int i = 1; i < n; i++) h[size_t(i)] = tmp[size_t(i)];
      clampPass();
    }
    // hold the junction approach flat for the computed flat lengths, rounded up to the sample grid so every roadbed point
    // under the junction pad stays at the node height and the pad meets the road with no step
    const int j0 = std::clamp(int(std::ceil((flat0 - 1e-9) / ds)), 0, n);
    const int j1 = std::clamp(int(std::ceil((flat1 - 1e-9) / ds)), 0, n);
    for (int i = 0; i <= j0; i++) h[size_t(i)] = hStart;
    for (int i = n - j1; i <= n; i++) h[size_t(i)] = hEnd;
    clampPass();
    // classify fill, bridge and tunnel from the profile height against the raw terrain, and mark retaining walls and rails
    for (int i = 0; i <= n; i++) {
      Sample& q = sample[size_t(i)];
      q.h = h[size_t(i)];
      const double d = q.h - q.terrain;
      if (d > kBridgeRise || (q.terrain < -0.5 && q.h > q.terrain + kBridgeWater))
        q.mode = kSurfaceBridge;
      else if (-d > kTunnelDepth)
        q.mode = kSurfaceTunnel;
      else
        q.mode = kSurfaceFill;
      q.wall = q.mode == kSurfaceFill && -d > kWallCut;
      q.rail = q.mode == kSurfaceBridge || (q.mode == kSurfaceFill && d > kFillRail);
    }
    // approximate embankment toe widths for bounds and mesh columns: E = m * |h(s) - H_terrain| at the toe. Bridges and
    // tunnels do not disturb the terrain, and a retaining wall holds the cut inside a narrow strip.
    for (int i = 0; i <= n; i++) {
      Sample& q = sample[size_t(i)];
      if (q.mode != kSurfaceFill) {
        q.el = q.er = 0;
        continue;
      }
      if (q.wall) {
        q.el = q.er = kWallRun;
        continue;
      }
      for (int side = -1; side <= 1; side += 2) {
        double E = 0;
        for (int k = 0; k < 6; k++) {
          const double qx = q.x + q.nx * side * (halfWidth + E), qz = q.z + q.nz * side * (halfWidth + E);
          E = std::clamp(repose * std::fabs(q.h - planet::height(chart.dir(qx, qz))), 0.0, kMaxToe);
        }
        (side > 0 ? q.el : q.er) = E;
      }
    }
    // bridge piers every kPierSpacing, and flat roadside lot pads every kLotSpacing outside the shoulder
    piers.clear();
    lots.clear();
    double nextPier = std::min(kPierSpacing * 0.5, length * 0.5);
    double nextLot = 6.0;
    for (int i = 0; i <= n; i++) {
      const Sample& q = sample[size_t(i)];
      if (q.mode == kSurfaceBridge && q.s >= nextPier && q.s > 4.0 && q.s < length - 4.0) {
        if (q.terrain < q.h - 0.2) piers.push_back({ { q.x, q.z }, q.h, q.terrain });
        while (nextPier <= q.s) nextPier += kPierSpacing;
      }
      if (q.mode == kSurfaceFill && q.s >= nextLot && q.s > 6.0 && q.s <= length - 6.0) {
        const double tx = q.nz, tz = -q.nx, yaw = std::atan2(tz, tx);
        for (int side = -1; side <= 1; side += 2) {
          const double off = side * (halfWidth + kShoulder + kLotDepth * 0.5);
          Lot lot;
          lot.c = { q.x + q.nx * off, q.z + q.nz * off };
          lot.yaw = yaw;
          lot.halfLen = kLotHalf;
          lot.halfWid = kLotDepth * 0.5;
          lot.h = q.h;
          lot.side = side;
          lots.push_back(lot);
        }
        while (nextLot <= q.s) nextLot += kLotSpacing;
      }
    }
    // bounds padded by the largest possible toe, so a point inside the bounds can still be on a bank
    minX = maxX = sample[0].x;
    minZ = maxZ = sample[0].z;
    for (const Sample& q : sample) {
      minX = std::min(minX, q.x);
      maxX = std::max(maxX, q.x);
      minZ = std::min(minZ, q.z);
      maxZ = std::max(maxZ, q.z);
    }
    const double pad = halfWidth + kMaxToe;
    minX -= pad;
    maxX += pad;
    minZ -= pad;
    maxZ += pad;
  }

  // closest point on the arc-length polyline: arc length s and signed lateral offset w
  Query nearest(double qx, double qz) const {
    Query best;
    if (sample.size() < 2 || qx < minX || qx > maxX || qz < minZ || qz > maxZ) return best;
    double bestD = 1e300, bt = 0, bx = 0, bz = 0, bestOver = 1e300;
    int bi = 0;
    for (int i = 0; i + 1 < int(sample.size()); i++) {
      const Sample& a = sample[size_t(i)];
      const Sample& b = sample[size_t(i + 1)];
      const double dx = b.x - a.x, dz = b.z - a.z, l2 = dx * dx + dz * dz;
      if (l2 <= 1e-18) continue;
      const double raw = ((qx - a.x) * dx + (qz - a.z) * dz) / l2;
      const double t = std::clamp(raw, 0.0, 1.0);
      const double over = (raw < 0 ? -raw : raw > 1 ? raw - 1 : 0) * std::sqrt(l2);
      const double cx = a.x + dx * t, cz = a.z + dz * t, d2 = (qx - cx) * (qx - cx) + (qz - cz) * (qz - cz);
      if (d2 < bestD) {
        bestD = d2;
        bi = i;
        bt = t;
        bx = cx;
        bz = cz;
        bestOver = over;
      }
    }
    if (bestD >= 1e299) return best;
    const Sample& a = sample[size_t(bi)];
    const Sample& b = sample[size_t(bi + 1)];
    double nx = a.nx + (b.nx - a.nx) * bt, nz = a.nz + (b.nz - a.nz) * bt;
    const double nl = std::sqrt(nx * nx + nz * nz);
    if (nl > 1e-12) {
      nx /= nl;
      nz /= nl;
    } else {
      nx = a.nx;
      nz = a.nz;
    }
    best.inside = true;
    best.s = (bi + bt) * ds;
    best.w = (qx - bx) * nx + (qz - bz) * nz;
    best.h = a.h + (b.h - a.h) * bt;
    best.over = bestOver;
    const Sample& ns = bt < 0.5 ? a : b;
    best.mode = ns.mode;
    best.wall = ns.wall;
    best.rail = ns.rail;
    best.terrain = a.terrain + (b.terrain - a.terrain) * bt;
    return best;
  }

  // deck height and influence weight at a query, for the network's combined H_final: weight 1 inside the roadbed, then
  // 1 - smoothstep(u) across the bank with u = (|w| - W) / E and E = repose * |h(s) - H_terrain(Q)|
  void influence(const Query& q, double hTerrain, double& weight, double& deck) const {
    const double a = std::fabs(q.w);
    double E = std::min(repose * std::fabs(q.h - hTerrain), kMaxToe);
    if (q.mode == kSurfaceBridge || q.mode == kSurfaceTunnel) E = 0;  // no earth bank in the air or inside the hill
    else if (q.wall) E = kWallRun;
    deck = q.h;
    if (q.over > 0.5) {  // a short cap at the ends fills corners; beyond that the segment stops
      weight = 0;
      return;
    }
    if (a <= halfWidth) {
      weight = 1;
      return;
    }
    if (E <= 1e-5 || a >= halfWidth + E) {
      weight = 0;
      return;
    }
    weight = 1.0 - smooth01((a - halfWidth) / E);
  }
};

// road class template of a segment: named road types use their class, custom widths derive one from the lane layout
inline RoadClassDef roadClassForSegment(const RoadSegment& sg) {
  if (sg.type >= 0) return roadClassDefAt(sg.type);
  RoadClassDef c;
  c.name = "Custom";
  c.forward = c.backward = 0;
  for (const Lane& l : sg.lanes) (l.dir >= 0 ? c.forward : c.backward)++;
  const int total = std::max(1, int(sg.lanes.size()));
  c.laneWidth = 2.0 * sg.halfWidth / double(total);
  c.shoulder = 0.25;
  c.speedLimit = c.laneWidth >= 3.25 ? 16.7 : 13.9;
  c.overtake = total > 1;
  c.uTurn = c.forward > 0 && c.backward > 0;
  c.allowedVehicles = c.laneWidth >= 2.75 ? kVehicleAll : kVehicleCar;
  return c;
}

// rebuild a segment's real lane array from its road type, spreading lanes evenly across the carriageway
inline void rebuildLanesFromType(RoadSegment& s) {
  s.lanes.clear();
  const RoadType& t = roadTypeAt(s.type);
  const int total = t.forward + t.backward;
  if (total <= 0) return;
  s.halfWidth = t.halfWidth;
  const double lw = 2.0 * s.halfWidth / double(total);
  // forward lanes keep right (negative w), backward lanes keep right on the opposite side (positive w)
  for (int k = 0; k < t.forward; k++) s.lanes.push_back({ -s.halfWidth + (k + 0.5) * lw, 1 });
  for (int k = 0; k < t.backward; k++) s.lanes.push_back({ s.halfWidth - (k + 0.5) * lw, -1 });
}

inline void scaleLanes(RoadSegment& s, double newHalfWidth) {
  const double old = s.halfWidth;
  if (!(old > 1e-9)) return;
  const double f = newHalfWidth / old;
  for (Lane& l : s.lanes) l.w *= f;
  s.halfWidth = newHalfWidth;
}

struct PadArm {  // one road arm that leaves a junction pad, for stop bars and turn guide arcs
  V2 dir;               // unit direction from the node out along the arm
  double halfWidth = 0, exitDist = 0;  // road half width, distance to where the pad polygon ends along dir
  int leaving = 0, approaching = 0;    // real lanes travelling outward along the arm and toward the node
};

struct Pad {  // flat junction patch polygon at height h, banks outside
  V2 c;
  std::vector<V2> poly;  // convex hull, CCW in the chart plane
  double h = 0, repose = 1.5;
  uint32_t marks = 0;  // Marking bits for this junction
  double laneOffset = 1.75;
  std::vector<PadArm> arms;  // the segments that meet here
};

// one strip vertex, three vec4 for the shader: local chart x, height - datum, local chart z, kind (0 road, 1 bank);
// normal xyz, lateral distance from the centreline; arc length s, signed lateral offset w (+ left), half width, distance
// to the nearest segment end (negative on banks and junction patches, where no lane markings are drawn)
struct Vertex {
  float x = 0, y = 0, z = 0, kind = 0;
  float nx = 0, ny = 1, nz = 0, side = 0;
  float s = 0, w = 0, halfWidth = 0, edgeDist = -1;
};

static_assert(sizeof(Vertex) == 48);

// one terrain-override record for ROADG, two vec4: view-chart x, z, tangent x, z; height - datum, half width, repose,
// segment code (-1 for a junction pad)
struct GpuSample {
  float x = 0, y = 0, z = 0, w = 0;
  float h = 0, W = 0, repose = 0, code = 0;
};

static_assert(sizeof(GpuSample) == 32);

inline std::vector<V2> convexHull(std::vector<V2> pts) {
  std::sort(pts.begin(), pts.end(), [](V2 a, V2 b) { return a.x < b.x || (a.x == b.x && a.z < b.z); });
  std::vector<V2> u;
  for (const V2& p : pts) {
    if (u.empty() || std::fabs(p.x - u.back().x) > 1e-9 || std::fabs(p.z - u.back().z) > 1e-9) u.push_back(p);
  }
  if (u.size() < 3) return u;
  std::vector<V2> h;
  auto cross = [](V2 o, V2 a, V2 b) { return cross2(a - o, b - o); };
  for (const V2& p : u) {
    while (h.size() >= 2 && cross(h[h.size() - 2], h.back(), p) <= 1e-9) h.pop_back();
    h.push_back(p);
  }
  const size_t lower = h.size();
  for (size_t i = u.size() - 1; i-- > 0;) {
    while (h.size() > lower && cross(h[h.size() - 2], h.back(), u[i]) <= 1e-9) h.pop_back();
    h.push_back(u[i]);
  }
  if (!h.empty()) h.pop_back();
  return h;
}

// distance along a ray from p (inside the polygon) to where it leaves the convex polygon; 0 when it misses
inline double rayExitDistance(V2 p, V2 dir, const std::vector<V2>& poly) {
  double best = 1e300;
  for (size_t i = 0; i < poly.size(); i++) {
    const V2 A = poly[i], E = poly[(i + 1) % poly.size()] - A;
    const double den = cross2(dir, E);
    if (std::fabs(den) < 1e-12) continue;
    const double t = cross2(A - p, E) / den, u = cross2(A - p, dir) / den;
    if (t > 1e-9 && u >= -1e-9 && u <= 1.0 + 1e-9) best = std::min(best, t);
  }
  return best < 1e299 ? best : 0.0;
}

// Euclidean distance to a convex polygon (0 inside); hull vertices are CCW
inline double polygonDistance(const std::vector<V2>& poly, V2 p, bool& inside) {
  double best = 1e300;
  inside = true;
  for (size_t i = 0; i < poly.size(); i++) {
    const V2 A = poly[i], E = poly[(i + 1) % poly.size()] - A;
    if (cross2(E, p - A) < -1e-9) inside = false;
    const double l2 = dot2(E, E), t = l2 > 1e-18 ? std::clamp(dot2(p - A, E) / l2, 0.0, 1.0) : 0.0;
    best = std::min(best, len2(p - (A + E * t)));
  }
  return inside ? 0.0 : best;
}

// the connected road network of the current body/chart
struct RoadNetwork {
  planet::Chart chart;
  int body = 0;
  std::vector<RoadNode> nodes;
  std::vector<RoadSegment> segs;
  std::vector<Pad> pads;
  std::vector<MarkLine> markLines;
  std::vector<MarkCrosswalk> markCrosswalks;
  std::vector<MarkFiller> markFillers;
  std::vector<MarkTemplate> templates;
  std::vector<LaneRule> laneRules;
  double minX = 0, maxX = 0, minZ = 0, maxZ = 0;

  int addNode(V2 p, double h = 1e300, uint32_t marks = kMarkAll, double laneOffset = 0,
              UturnPolicy uturn = kUturnAuto) {
    RoadNode nd;
    nd.p = p;
    nd.h = h > 1e200 ? planet::height(chart.dir(p.x, p.z)) : h;
    nd.marks = marks;
    nd.laneOffset = laneOffset;
    nd.uturn = uturn;
    nodes.push_back(nd);
    return int(nodes.size()) - 1;
  }

  // P0 and P3 are the node positions; p1 and p2 are the two free Bezier handles. roadType >= 0 selects a named road type
  // (its widths and real lane array); roadType < 0 derives a two-way layout from halfWidth.
  int addSegment(int n0, int n1, V2 p1, V2 p2, double halfWidth = 3.5, double maxGrade = 0.10, double repose = 1.5,
                 int roadType = -1) {
    RoadSegment s;
    s.node0 = n0;
    s.node1 = n1;
    s.ctrl[0] = nodes[size_t(n0)].p;
    s.ctrl[1] = p1;
    s.ctrl[2] = p2;
    s.ctrl[3] = nodes[size_t(n1)].p;
    s.maxGrade = maxGrade;
    s.repose = repose;
    if (roadType >= 0 && roadType < roadTypeCount()) {
      s.type = roadType;
      rebuildLanesFromType(s);
    } else {
      s.type = -1;  // custom width
      s.halfWidth = halfWidth;
      // right-hand two-lane fallback: forward lane right of centre, backward lane left of centre
      s.lanes.push_back({ -halfWidth * 0.5, 1 });
      s.lanes.push_back({ halfWidth * 0.5, -1 });
    }
    segs.push_back(std::move(s));
    return int(segs.size()) - 1;
  }

  // change a segment's road type and real lane layout, then rebuild pads, profiles and render samples
  bool setSegmentType(int segIndex, int roadType) {
    if (segIndex < 0 || segIndex >= int(segs.size())) return false;
    RoadSegment& s = segs[size_t(segIndex)];
    s.type = std::clamp(roadType, 0, roadTypeCount() - 1);
    rebuildLanesFromType(s);
    build();
    return true;
  }

  // record index of a pad header in gpuSamples(): all segment samples come first, then each pad header, polygon and arms
  size_t gpuPadHeaderIndex(size_t pad) const {
    size_t idx = 0;
    for (const RoadSegment& s : segs)
      if (s.sample.size() >= 2) idx += s.sample.size();
    for (size_t i = 0; i < pad && i < pads.size(); i++) idx += 1 + pads[i].poly.size() + pads[i].arms.size();
    return idx;
  }

  // per-node marking rule; marks 0 turns the procedural markings off
  void setMarking(int node, uint32_t marks, double laneOffset = 0) {
    if (node < 0 || node >= int(nodes.size())) return;
    nodes[size_t(node)].marks = marks;
    nodes[size_t(node)].laneOffset = std::max(0.0, laneOffset);
  }

  // ---- lane turn rules: per incoming lane masks and per node U-turn policy ----

  // a lane of seg arrives at node (its directional end) or leaves it (its directional start)
  bool laneArrivesAt(int seg, int lane, int node) const {
    if (seg < 0 || seg >= int(segs.size()) || node < 0 || node >= int(nodes.size())) return false;
    const RoadSegment& sg = segs[size_t(seg)];
    if (lane < 0 || lane >= int(sg.lanes.size())) return false;
    return (sg.lanes[size_t(lane)].dir > 0 ? sg.node1 : sg.node0) == node;
  }

  bool laneLeavesAt(int seg, int lane, int node) const {
    if (seg < 0 || seg >= int(segs.size()) || node < 0 || node >= int(nodes.size())) return false;
    const RoadSegment& sg = segs[size_t(seg)];
    if (lane < 0 || lane >= int(sg.lanes.size())) return false;
    return (sg.lanes[size_t(lane)].dir > 0 ? sg.node0 : sg.node1) == node;
  }

  // explicit mask stored for this incoming lane, or 0 when the lane is automatic
  uint32_t laneRuleMask(int node, int seg, int lane) const {
    for (const LaneRule& r : laneRules)
      if (r.node == node && r.seg == seg && r.lane == lane) return r.turns & kTurnAll;
    return 0;
  }

  // set or clear (turns = 0) the explicit turn mask of an incoming lane; false for an unknown or non-arriving lane
  bool setLaneRule(int node, int seg, int lane, uint32_t turns) {
    if (!laneArrivesAt(seg, lane, node)) return false;
    turns &= kTurnAll;
    for (auto it = laneRules.begin(); it != laneRules.end(); ++it) {
      if (it->node != node || it->seg != seg || it->lane != lane) continue;
      if (turns == 0) {
        laneRules.erase(it);
        return true;
      }
      it->turns = turns;
      return true;
    }
    if (turns != 0) laneRules.push_back({ node, seg, lane, turns });
    return true;
  }

  void clearLaneRule(int node, int seg, int lane) { setLaneRule(node, seg, lane, 0); }

  void clearLaneRules() { laneRules.clear(); }

  UturnPolicy nodeUturn(int node) const {
    return node >= 0 && node < int(nodes.size()) ? nodes[size_t(node)].uturn : kUturnAuto;
  }

  bool setNodeUturn(int node, UturnPolicy policy) {
    if (node < 0 || node >= int(nodes.size())) return false;
    nodes[size_t(node)].uturn = policy;
    return true;
  }

  // drop rules whose node, segment, lane or travel direction no longer exists
  void pruneLaneRules() {
    laneRules.erase(std::remove_if(laneRules.begin(), laneRules.end(),
                                   [&](const LaneRule& r) {
                                     return (r.turns & kTurnAll) == 0 || !laneArrivesAt(r.seg, r.lane, r.node);
                                   }),
                    laneRules.end());
  }

  // travel tangent of a lane at its directional arrival node (arriving = true) or departure node (false)
  bool laneTravelDir(int seg, int lane, bool arriving, V2& out) const {
    if (seg < 0 || seg >= int(segs.size())) return false;
    const RoadSegment& sg = segs[size_t(seg)];
    const int n = int(sg.sample.size());
    if (n < 2 || lane < 0 || lane >= int(sg.lanes.size())) return false;
    const int dir = sg.lanes[size_t(lane)].dir;
    V2 d;
    if (arriving)
      d = dir > 0 ? V2{ sg.sample[size_t(n - 1)].x - sg.sample[size_t(n - 2)].x,
                        sg.sample[size_t(n - 1)].z - sg.sample[size_t(n - 2)].z }
                  : V2{ sg.sample[0].x - sg.sample[1].x, sg.sample[0].z - sg.sample[1].z };
    else
      d = dir > 0 ? V2{ sg.sample[1].x - sg.sample[0].x, sg.sample[1].z - sg.sample[0].z }
                  : V2{ sg.sample[size_t(n - 2)].x - sg.sample[size_t(n - 1)].x,
                        sg.sample[size_t(n - 2)].z - sg.sample[size_t(n - 1)].z };
    const double l = len2(d);
    if (!(l > 1e-12)) return false;
    out = d * (1 / l);
    return true;
  }

  // every turn action physically available to this incoming lane at node, including U-turns when the opposite
  // lane exists on the same segment or another arm bends back
  uint32_t feasibleTurns(int node, int seg, int lane) const {
    if (!laneArrivesAt(seg, lane, node)) return 0;
    V2 tin;
    if (!laneTravelDir(seg, lane, true, tin)) return 0;
    uint32_t mask = 0;
    for (size_t si = 0; si < segs.size(); si++) {
      if (int(si) == seg) continue;
      const RoadSegment& sg = segs[si];
      for (int lb = 0; lb < int(sg.lanes.size()); lb++) {
        if (!laneLeavesAt(int(si), lb, node)) continue;
        V2 tout;
        if (!laneTravelDir(int(si), lb, false, tout)) continue;
        mask |= classifyTurn(tin, tout);
      }
    }
    for (int lb = 0; lb < int(segs[size_t(seg)].lanes.size()); lb++) {
      if (lb == lane || !laneLeavesAt(seg, lb, node)) continue;
      V2 tout;
      if (laneTravelDir(seg, lb, false, tout) && dot2(tin, tout) < 0) mask |= kTurnUturn;
    }
    return mask;
  }

  // effective turn mask for an incoming lane: explicit rules intersect the available geometry (and U-turn ban);
  // automatic lanes follow the node U-turn policy and keep the existing dead-end U-turn gate
  uint32_t laneTurns(int node, int seg, int lane) const {
    const uint32_t feasible = feasibleTurns(node, seg, lane);
    if (feasible == 0) return 0;
    const uint32_t stored = laneRuleMask(node, seg, lane);
    const UturnPolicy policy = nodeUturn(node);
    if (stored != 0) {
      uint32_t mask = stored & feasible;
      if (policy == kUturnBan) mask &= ~kTurnUturn;
      return mask;
    }
    const uint32_t nonU = feasible & kTurnNonUturn;
    if (policy == kUturnAllow) return feasible;
    if (policy == kUturnBan) return nonU;
    return nonU != 0 ? nonU : (feasible & kTurnUturn);
  }

  // plan point at the centre of an incoming lane's arrow anchor (or the segment midpoint on short segments)
  bool laneArrowPoint(int node, int seg, int lane, V2& out) const {
    if (!laneArrivesAt(seg, lane, node)) return false;
    const RoadSegment& sg = segs[size_t(seg)];
    if (sg.sample.size() < 2) return false;
    const Lane& ln = sg.lanes[size_t(lane)];
    double s = ln.dir > 0 ? sg.length - kLaneArrowEnd : kLaneArrowEnd;
    if (sg.length < kLaneArrowMinSeg) s = sg.length * 0.5;
    const double fi = std::clamp(s / sg.ds, 0.0, double(sg.sample.size() - 1));
    const int i = std::min(int(fi), int(sg.sample.size()) - 2);
    const double f = fi - i;
    const Sample& a = sg.sample[size_t(i)];
    const Sample& b = sg.sample[size_t(i + 1)];
    double nx = a.nx + (b.nx - a.nx) * f, nz = a.nz + (b.nz - a.nz) * f;
    const double nl = std::hypot(nx, nz);
    if (nl > 1e-12) { nx /= nl; nz /= nl; }
    out = { a.x + (b.x - a.x) * f + nx * ln.w, a.z + (b.z - a.z) * f + nz * ln.w };
    return true;
  }

  // pad arms of a node in the same order as the GPU arm records (pads keep their arms; a straight node derives them)
  std::vector<PadArm> nodeArms(int node) const {
    std::vector<PadArm> out;
    if (node < 0 || node >= int(nodes.size())) return out;
    const V2 np = nodes[size_t(node)].p;
    for (const Pad& pd : pads)
      if (len2(pd.c - np) < 1e-6 && !pd.arms.empty()) return pd.arms;
    for (const RoadSegment& s : segs) {
      const int n = int(s.sample.size());
      if (n < 2) continue;
      bool atNode = false, atEnd = false;
      if (s.node0 == node) atNode = true;
      else if (s.node1 == node) { atNode = true; atEnd = true; }
      if (!atNode) continue;
      const V2 d = atEnd ? V2{ s.sample[size_t(n - 1)].x - s.sample[size_t(n - 2)].x,
                               s.sample[size_t(n - 1)].z - s.sample[size_t(n - 2)].z }
                         : V2{ s.sample[0].x - s.sample[1].x, s.sample[0].z - s.sample[1].z };
      const double l = len2(d);
      PadArm arm;
      arm.dir = l > 1e-12 ? d * (1 / l) : V2{ 1, 0 };
      arm.halfWidth = s.halfWidth;
      arm.exitDist = s.halfWidth;
      out.push_back(arm);
    }
    return out;
  }

  // anchor position in the chart plane: node anchors ride the pad perimeter (arm exit distance plus splitShift, lateralW
  // to the left of the arm); segment anchors ride the segment centreline at arc length splitShift, offset left by lateralW
  bool resolveAnchor(const MarkPoint& mp, V2& out) const {
    if (!mp.segment) {
      if (mp.target < 0 || mp.target >= int(nodes.size())) return false;
      const std::vector<PadArm> arms = nodeArms(mp.target);
      if (arms.empty()) return false;
      const int ai = ((mp.approach % int(arms.size())) + int(arms.size())) % int(arms.size());
      const PadArm& arm = arms[size_t(ai)];
      const V2 left = perpLeft(arm.dir);
      const double reach = arm.exitDist > 0 ? arm.exitDist : arm.halfWidth;
      out = nodes[size_t(mp.target)].p + arm.dir * (reach + mp.splitShift) + left * mp.lateralW;
      return true;
    }
    if (mp.target < 0 || mp.target >= int(segs.size())) return false;
    const RoadSegment& sg = segs[size_t(mp.target)];
    if (sg.sample.size() < 2) return false;
    const double s = std::clamp(mp.splitShift, 0.0, sg.length);
    const double fi = std::clamp(s / sg.ds, 0.0, double(sg.sample.size() - 1));
    const int i = std::min(int(fi), int(sg.sample.size()) - 2);
    const double f = fi - i;
    const Sample& a = sg.sample[size_t(i)];
    const Sample& b = sg.sample[size_t(i + 1)];
    double nx = a.nx + (b.nx - a.nx) * f, nz = a.nz + (b.nz - a.nz) * f;
    const double nl = std::hypot(nx, nz);
    if (nl > 1e-12) { nx /= nl; nz /= nl; }
    out = { a.x + (b.x - a.x) * f + nx * mp.lateralW, a.z + (b.z - a.z) * f + nz * mp.lateralW };
    return true;
  }

  // virtual point splitting: one anchor becomes two anchors shifted apart by spread along the arm and across it
  void splitPoint(const MarkPoint& src, MarkPoint& a, MarkPoint& b, double spread = 0.12) const {
    a = src;
    b = src;
    a.splitShift -= spread;
    b.splitShift += spread;
  }

  int addLine(MarkPoint a, MarkPoint b, int style = kLineSolid, uint32_t color = 0xE8E8DC, float width = 0.14f,
              float dash = 1.5f, float gap = 1.5f, uint32_t color2 = 0xE8E8DC) {
    MarkLine l;
    l.a = a; l.b = b; l.style = style; l.color = color; l.color2 = color2; l.width = width; l.dash = dash; l.gap = gap;
    markLines.push_back(l);
    return int(markLines.size()) - 1;
  }

  int addCrosswalk(MarkPoint a, MarkPoint b, int style = kCrossZebra, uint32_t color = 0xE8E8DC,
                   uint32_t color2 = 0xD0D0C8, float width = 2.4f) {
    MarkCrosswalk c;
    c.a = a; c.b = b; c.style = style; c.color = color; c.color2 = color2; c.width = width;
    markCrosswalks.push_back(c);
    return int(markCrosswalks.size()) - 1;
  }

  int addFiller(const std::vector<MarkPoint>& outline, int style = kFillStripes, uint32_t color = 0xE0C030) {
    MarkFiller f;
    f.outline = outline; f.style = style; f.color = color;
    markFillers.push_back(std::move(f));
    return int(markFillers.size()) - 1;
  }

  // template capture: normalized line endpoints relative to the node centre and a radius, so rotation and mirror work
  bool saveTemplate(int node, const std::string& name) {
    if (node < 0 || node >= int(nodes.size())) return false;
    const V2 np = nodes[size_t(node)].p;
    double radius = 8.0;
    for (const Pad& pd : pads)
      if (len2(pd.c - np) < 1e-6) radius = std::max(radius, nodes[size_t(node)].radius);
    MarkTemplate tpl;
    tpl.name = name;
    tpl.radius = float(radius);
    for (const MarkLine& l : markLines) {
      if (l.a.segment || l.b.segment || l.a.target != node || l.b.target != node) continue;
      V2 a, b;
      if (!resolveAnchor(l.a, a) || !resolveAnchor(l.b, b)) continue;
      TplLine tl;
      tl.ax = float((a.x - np.x) / radius); tl.az = float((a.z - np.z) / radius);
      tl.bx = float((b.x - np.x) / radius); tl.bz = float((b.z - np.z) / radius);
      tl.style = l.style; tl.color = l.color; tl.color2 = l.color2;
      tl.width = l.width; tl.dash = l.dash; tl.gap = l.gap;
      tpl.lines.push_back(tl);
    }
    if (tpl.lines.empty()) return false;
    for (MarkTemplate& t : templates)
      if (t.name == name) { t = tpl; return true; }
    templates.push_back(std::move(tpl));
    return true;
  }

  // stamp a saved template on a node with quarter-turn rotation steps and an optional mirror; anchors stay dynamic
  bool applyTemplate(const std::string& name, int node, int rotation = 0, bool mirror = false) {
    if (node < 0 || node >= int(nodes.size())) return false;
    const MarkTemplate* tpl = nullptr;
    for (const MarkTemplate& t : templates)
      if (t.name == name) { tpl = &t; break; }
    if (tpl == nullptr) return false;
    const V2 np = nodes[size_t(node)].p;
    auto anchorAt = [&](float nx, float nz) {
      V2 p{ nx, nz };
      if (mirror) p.x = -p.x;
      for (int k = 0; k < ((rotation % 4) + 4) % 4; k++) p = { -p.z, p.x };
      p = { p.x * tpl->radius, p.z * tpl->radius };
      const V2 world = np + p;
      const std::vector<PadArm> arms = nodeArms(node);
      MarkPoint mp;
      mp.target = node;
      if (!arms.empty()) {
        int best = 0;
        double bestDot = -1e300;
        for (size_t i = 0; i < arms.size(); i++) {
          const double dp = dot2(world - np, arms[i].dir);
          if (dp > bestDot) { bestDot = dp; best = int(i); }
        }
        const PadArm& arm = arms[size_t(best)];
        const V2 rel = world - np;
        const double reach = arm.exitDist > 0 ? arm.exitDist : arm.halfWidth;
        mp.approach = best;
        mp.splitShift = dot2(rel, arm.dir) - reach;
        mp.lateralW = dot2(rel, perpLeft(arm.dir));
      } else {
        mp.target = -1;
      }
      return mp;
    };
    for (const TplLine& tl : tpl->lines) {
      const MarkPoint a = anchorAt(tl.ax, tl.az), b = anchorAt(tl.bx, tl.bz);
      if (a.target < 0 || b.target < 0) continue;
      addLine(a, b, tl.style, tl.color, tl.width, tl.dash, tl.gap, tl.color2);
    }
    return true;
  }

  // unit direction that leaves a node along its road, closest to the direction of toward; a node with no road points at toward
  V2 nodeTangent(int node, V2 toward) const {
    if (node < 0 || node >= int(nodes.size())) return { 0, 0 };
    const RoadNode& nd = nodes[size_t(node)];
    V2 want = toward - nd.p;
    const double wl = len2(want);
    if (wl > 1e-12) want = want * (1 / wl);
    V2 best{ 0, 0 };
    double bestDot = -1e300;
    for (const RoadSegment& s : segs) {
      const int n = int(s.sample.size());
      if (n < 2) continue;
      for (int end = 0; end < 2; end++) {
        if ((end == 0 ? s.node0 : s.node1) != node) continue;
        V2 d = end == 0 ? V2{ s.sample[1].x - s.sample[0].x, s.sample[1].z - s.sample[0].z }
                        : V2{ s.sample[size_t(n - 2)].x - s.sample[size_t(n - 1)].x,
                              s.sample[size_t(n - 2)].z - s.sample[size_t(n - 1)].z };
        const double l = len2(d);
        if (l <= 1e-12) continue;
        d = d * (1 / l);
        // the handle leaves the node in the continuation direction of the existing road (opposite its outward ray)
        const double dp = -dot2(d, want);
        if (dp > bestDot) {
          bestDot = dp;
          best = d * -1;
        }
      }
    }
    return bestDot > -1e299 ? best : want;
  }

  // split segs[segIndex] at curve parameter t with De Casteljau: the original curve stays exact, a new shared node is made
  // at the split point, and the segment becomes its two halves. Returns the new node ID, or -1.
  int splitSegment(int segIndex, double t, uint32_t marks = kMarkAll) {
    if (segIndex < 0 || segIndex >= int(segs.size())) return -1;
    t = std::clamp(t, 1e-4, 1.0 - 1e-4);
    const RoadSegment orig = segs[size_t(segIndex)];
    if (orig.sample.size() < 2) return -1;
    const V2 p0 = orig.ctrl[0], p1 = orig.ctrl[1], p2 = orig.ctrl[2], p3 = orig.ctrl[3];
    const V2 q0 = p0 + (p1 - p0) * t, q1 = p1 + (p2 - p1) * t, q2 = p2 + (p3 - p2) * t;
    const V2 r0 = q0 + (q1 - q0) * t, r1 = q1 + (q2 - q1) * t;
    const V2 m = r0 + (r1 - r0) * t;
    const Query at = orig.nearest(m.x, m.z);
    const double h = at.inside ? at.h : planet::height(chart.dir(m.x, m.z));
    const int mid = addNode(m, h, marks, 0);
    RoadSegment left = orig, right = orig;
    left.ctrl[0] = p0; left.ctrl[1] = q0; left.ctrl[2] = r0; left.ctrl[3] = m;
    left.node0 = orig.node0; left.node1 = mid;
    right.ctrl[0] = m; right.ctrl[1] = r1; right.ctrl[2] = q2; right.ctrl[3] = p3;
    right.node0 = mid; right.node1 = orig.node1;
    for (RoadSegment* s : { &left, &right }) {
      s->lut.clear(); s->sample.clear(); s->length = 0; s->flatStart = s->flatEnd = 0;
    }
    segs[size_t(segIndex)] = left;
    segs.push_back(right);
    const int rightId = int(segs.size()) - 1;
    // rules for lanes arriving at the old far node now approach on the new right half; near-node rules stay left
    for (LaneRule& r : laneRules) {
      if (r.seg == segIndex && r.node == orig.node1) r.seg = rightId;
    }
    const double leftLen = at.inside ? at.s : orig.length * t;
    auto moveAnchor = [&](MarkPoint& mp) {
      if (!mp.segment || mp.target != segIndex) return;
      if (mp.splitShift > leftLen) {
        mp.target = rightId;
        mp.splitShift -= leftLen;
      }
    };
    for (MarkLine& l : markLines) { moveAnchor(l.a); moveAnchor(l.b); }
    for (MarkCrosswalk& c : markCrosswalks) { moveAnchor(c.a); moveAnchor(c.b); }
    for (MarkFiller& f : markFillers) for (MarkPoint& mp : f.outline) moveAnchor(mp);
    return mid;
  }

  // node a click at p attaches to: an existing node within nodeSnap, else a segment split at its nearest point when p lies on
  // or near the roadbed (segSnap metres beyond the half width), else a new node at p with the given height (auto terrain
  // when h is left at 1e300)
  int snapPoint(V2 p, uint32_t marks = kMarkAll, double nodeSnap = 5.0, double segSnap = 1.5, double h = 1e300) {
    int bestNode = -1;
    double bestD = nodeSnap;
    if (nodeSnap > 0)
      for (size_t i = 0; i < nodes.size(); i++) {
        const double d = len2(p - nodes[i].p);
        if (d < bestD) {
          bestD = d;
          bestNode = int(i);
        }
      }
    if (bestNode >= 0) return bestNode;
    int bestSeg = -1;
    double bestLateral = 1e300, bestT = 0;
    if (segSnap > 0)
      for (size_t i = 0; i < segs.size(); i++) {
        const RoadSegment& s = segs[i];
        if (s.sample.size() < 2) continue;
        const Query q = s.nearest(p.x, p.z);
        if (!q.inside || q.over > 0.5) continue;
        const double lateral = std::fabs(q.w);
        if (lateral > s.halfWidth + segSnap) continue;
        if (lateral < bestLateral) {
          bestLateral = lateral;
          bestSeg = int(i);
          bestT = s.tOfS(q.s);
        }
      }
    if (bestSeg >= 0) return splitSegment(bestSeg, bestT, marks);
    return addNode(p, h, marks, 0);
  }

  // snapping query: node, then segment centreline, then guideline/angle direction from an optional start point, then grid
  SnapResult snapQuery(V2 p, const SnapSettings& st, const V2* start = nullptr, bool allowLinks = true) const {
    SnapResult r;
    r.p = p;
    if (allowLinks && st.nodes) {
      double best = st.nodeRadius;
      for (size_t i = 0; i < nodes.size(); i++) {
        const double d = len2(p - nodes[i].p);
        if (d < best) {
          best = d;
          r.node = int(i);
          r.onNode = true;
        }
      }
      if (r.onNode) {
        r.p = nodes[size_t(r.node)].p;
        return r;
      }
    }
    if (allowLinks && st.segments) {
      double best = st.segmentRadius;
      int bestSeg = -1;
      double bestS = 0, bestT = 0;
      for (size_t i = 0; i < segs.size(); i++) {
        const RoadSegment& sg = segs[i];
        if (sg.sample.size() < 2) continue;
        const Query q = sg.nearest(p.x, p.z);
        if (!q.inside || q.over > 0.5) continue;
        const double d = std::max(0.0, std::fabs(q.w) - sg.halfWidth);
        if (d < best) {
          best = d;
          bestSeg = int(i);
          bestS = q.s;
          bestT = sg.tOfS(q.s);
        }
      }
      if (bestSeg >= 0) {
        const RoadSegment& sg = segs[size_t(bestSeg)];
        const double fi = std::clamp(bestS / sg.ds, 0.0, double(sg.sample.size() - 1));
        const int i = std::min(int(fi), int(sg.sample.size()) - 2);
        const double f = fi - i;
        const Sample& a = sg.sample[size_t(i)];
        const Sample& b = sg.sample[size_t(i + 1)];
        r.p = { a.x + (b.x - a.x) * f, a.z + (b.z - a.z) * f };
        r.seg = bestSeg;
        r.s = bestS;
        r.t = bestT;
        r.onSegment = true;
        return r;
      }
    }
    if (start != nullptr) {
      const V2 v = p - *start;
      const double vl = len2(v);
      if (vl > 1e-6) {
        double bestAng = 1e300;
        V2 bestDir{ 0, 0 };
        bool found = false;
        bool asGuideline = false;
        if (st.guidelines) {
          // guideline directions from segments that touch or pass near the start point
          for (const RoadSegment& sg : segs) {
            const int n = int(sg.sample.size());
            if (n < 2) continue;
            for (int end = 0; end < 2; end++) {
              const Sample& sm = sg.sample[size_t(end == 0 ? 0 : n - 1)];
              if (std::hypot(sm.x - start->x, sm.z - start->z) > st.guidelineReach) continue;
              const Sample& in = sg.sample[size_t(end == 0 ? 1 : n - 2)];
              V2 d{ sm.x - in.x, sm.z - in.z };
              const double dl = len2(d);
              if (dl <= 1e-12) continue;
              d = d * (1 / dl);
              const double dp = dot2(v, d);
              const double px = start->x + d.x * dp, pz = start->z + d.z * dp;
              const double dvx = p.x - px, dvz = p.z - pz;
              const double off = std::hypot(dvx, dvz);
              const double ang = std::atan2(off, std::fabs(dp));
              if (ang <= st.guidelineToleranceDeg * 3.14159265358979323846 / 180.0 && ang < bestAng) {
                bestAng = ang;
                bestDir = { px, pz };
                found = true;
                asGuideline = true;
              }
            }
          }
        }
        if (st.angles && st.angleStepDeg > 0.01) {
          const double a = std::atan2(v.z, v.x);
          const double step = st.angleStepDeg * 3.14159265358979323846 / 180.0;
          const double snapped = std::round(a / step) * step;
          double diff = std::fabs(a - snapped);
          if (diff > 3.14159265358979323846) diff = 2 * 3.14159265358979323846 - diff;
          if (diff <= st.angleToleranceDeg * 3.14159265358979323846 / 180.0 && diff < bestAng) {
            bestAng = diff;
            bestDir = { start->x + std::cos(snapped) * vl, start->z + std::sin(snapped) * vl };
            found = true;
            asGuideline = false;
          }
        }
        if (found) {
          r.p = bestDir;
          r.onGuideline = asGuideline;
          r.onAngle = !asGuideline;
          return r;
        }
      }
    }
    if (st.grid && st.gridSpacing > 0.01) {
      const V2 g{ std::round(p.x / st.gridSpacing) * st.gridSpacing, std::round(p.z / st.gridSpacing) * st.gridSpacing };
      if (len2(g - p) > 1e-9) {
        r.p = g;
        r.onGrid = true;
      }
    }
    return r;
  }

  // nearest segment to a plan point, for upgrade and delete tools
  int segmentAt(V2 p, double extra = 2.0, Query* out = nullptr) const {
    int bestSeg = -1;
    double best = 1e300;
    Query bestQ;
    for (size_t i = 0; i < segs.size(); i++) {
      const RoadSegment& sg = segs[i];
      if (sg.sample.size() < 2) continue;
      const Query q = sg.nearest(p.x, p.z);
      if (!q.inside || q.over > 1.0) continue;
      const double d = std::max(0.0, std::fabs(q.w) - sg.halfWidth);
      if (d <= extra && d < best) {
        best = d;
        bestSeg = int(i);
        bestQ = q;
      }
    }
    if (bestSeg >= 0 && out != nullptr) *out = bestQ;
    return bestSeg;
  }

  // two-click road placement: attach or create both ends, derive P1 and P2 from the node tangents (or keep straight),
  // add the segment, and rebuild the junction pads and profiles. Returns the new segment ID, or -1.
  int placeSegment(V2 a, V2 b, double halfWidth = 3.5, double maxGrade = 0.10, double repose = 1.5,
                   uint32_t junctionMarks = kMarkAll, double h0 = 1e300, double h1 = 1e300,
                   const SnapSettings* snaps = nullptr, bool straight = false, int roadType = -1) {
    const int type = std::clamp(roadType, 0, roadTypeCount() - 1);
    const double w = roadType >= 0 ? roadTypeAt(type).halfWidth : halfWidth;
    const double nodeSnap = snaps ? (snaps->nodes ? snaps->nodeRadius : 0.0) : 5.0;
    const double segSnap = snaps ? (snaps->segments ? snaps->segmentRadius : 1.5) : 1.5;
    const size_t segBefore = segs.size();
    const int n0 = snapPoint(a, junctionMarks, nodeSnap, segSnap, h0);
    if (segs.size() != segBefore) build();  // a split must be flattened before the second click can snap to its halves
    const int n1 = snapPoint(b, junctionMarks, nodeSnap, segSnap, h1);
    if (n0 < 0 || n1 < 0 || n0 == n1) return -1;
    const V2 p0 = nodes[size_t(n0)].p, p1 = nodes[size_t(n1)].p;
    const double len = len2(p1 - p0);
    if (len < 1.0) return -1;
    int id = -1;
    if (straight) {
      id = addSegment(n0, n1, p0 + (p1 - p0) * (1.0 / 3.0), p0 + (p1 - p0) * (2.0 / 3.0), w, maxGrade, repose,
                      roadType >= 0 ? type : -1);
    } else {
      const V2 t0 = nodeTangent(n0, p1), t1 = nodeTangent(n1, p0);
      const double handle = std::clamp(len * 0.36, 1.0, 60.0);
      id = addSegment(n0, n1, p0 + t0 * handle, p1 + t1 * handle, w, maxGrade, repose, roadType >= 0 ? type : -1);
    }
    build();
    return id;
  }

  // three-click curved placement: a = start, bend = tangent control point, b = end. The quadratic curve
  // a -> bend -> b is converted exactly to a cubic Bezier.
  int placeCurved(V2 a, V2 bend, V2 b, double halfWidth = 3.5, double maxGrade = 0.10, double repose = 1.5,
                  uint32_t junctionMarks = kMarkAll, double h0 = 1e300, double h1 = 1e300,
                  const SnapSettings* snaps = nullptr, int roadType = -1) {
    const int type = std::clamp(roadType, 0, roadTypeCount() - 1);
    const double w = roadType >= 0 ? roadTypeAt(type).halfWidth : halfWidth;
    const double nodeSnap = snaps ? (snaps->nodes ? snaps->nodeRadius : 0.0) : 5.0;
    const double segSnap = snaps ? (snaps->segments ? snaps->segmentRadius : 1.5) : 1.5;
    const size_t segBefore = segs.size();
    const int n0 = snapPoint(a, junctionMarks, nodeSnap, segSnap, h0);
    if (segs.size() != segBefore) build();
    const int n1 = snapPoint(b, junctionMarks, nodeSnap, segSnap, h1);
    if (n0 < 0 || n1 < 0 || n0 == n1) return -1;
    const V2 p0 = nodes[size_t(n0)].p, p3 = nodes[size_t(n1)].p;
    if (len2(p3 - p0) < 1.0) return -1;
    const V2 p1 = p0 + (bend - p0) * (2.0 / 3.0);
    const V2 p2 = p3 + (bend - p3) * (2.0 / 3.0);
    const int id = addSegment(n0, n1, p1, p2, w, maxGrade, repose, roadType >= 0 ? type : -1);
    build();
    return id;
  }

  // three-click grid placement: a = corner, b = width corner, c = point on the length side. Builds a rectangular block
  // of four straight segments. h[0..3] are the four corner heights (p0, p1, p2, p3). Returns the segment count added.
  int placeGrid(V2 a, V2 b, V2 c, const double h[4], double halfWidth = 3.5, double maxGrade = 0.10,
                double repose = 1.5, uint32_t junctionMarks = kMarkAll, const SnapSettings* snaps = nullptr,
                int roadType = -1) {
    const int type = std::clamp(roadType, 0, roadTypeCount() - 1);
    const double roadW = roadType >= 0 ? roadTypeAt(type).halfWidth : halfWidth;
    const V2 w = b - a;
    const double wl = len2(w);
    if (wl < 2.0) return -1;
    const V2 dirW = w * (1 / wl);
    const V2 n = perpLeft(dirW);
    const double side = dot2(c - a, n) >= 0 ? 1.0 : -1.0;
    double L = std::fabs(dot2(c - a, n));
    if (snaps && snaps->grid && snaps->gridSpacing > 0.01) L = std::max(2.0, std::round(L / snaps->gridSpacing) * snaps->gridSpacing);
    if (L < 2.0) return -1;
    const V2 p0 = a, p1 = b, p2 = b + n * (side * L), p3 = a + n * (side * L);
    const double nodeSnap = snaps ? (snaps->nodes ? snaps->nodeRadius : 0.0) : 5.0;
    const double segSnap = snaps ? (snaps->segments ? snaps->segmentRadius : 1.5) : 1.5;
    const int n0 = snapPoint(p0, junctionMarks, nodeSnap, segSnap, h[0]);
    const int n1 = snapPoint(p1, junctionMarks, nodeSnap, segSnap, h[1]);
    const int n2 = snapPoint(p2, junctionMarks, nodeSnap, segSnap, h[2]);
    const int n3 = snapPoint(p3, junctionMarks, nodeSnap, segSnap, h[3]);
    if (n0 < 0 || n1 < 0 || n2 < 0 || n3 < 0) return -1;
    auto straightSeg = [&](int na, int nb) {
      const V2 q0 = nodes[size_t(na)].p, q1 = nodes[size_t(nb)].p;
      if (len2(q1 - q0) < 1.0) return -1;
      return addSegment(na, nb, q0 + (q1 - q0) * (1.0 / 3.0), q0 + (q1 - q0) * (2.0 / 3.0), roadW, maxGrade, repose,
                        roadType >= 0 ? type : -1);
    };
    int added = 0;
    const int ids[4] = { straightSeg(n0, n1), straightSeg(n1, n2), straightSeg(n2, n3), straightSeg(n3, n0) };
    for (int id : ids) added += id >= 0 ? 1 : 0;
    build();
    return added == 4 ? 4 : -1;
  }

  // upgrade: change a segment width, keeping the lane count and scaling lane offsets with the roadbed
  bool upgradeSegment(int segIndex, double newHalfWidth) {
    if (segIndex < 0 || segIndex >= int(segs.size())) return false;
    RoadSegment& s = segs[size_t(segIndex)];
    const double w = std::clamp(newHalfWidth, 2.5, 8.0);
    if (s.type >= 0 && std::fabs(roadTypeAt(s.type).halfWidth - w) > 1e-6) s.type = -1;  // custom width now
    scaleLanes(s, w);
    build();
    return true;
  }

  // reverse a segment direction and mirror its segment-anchored markings so they stay on the same side
  bool reverseSegment(int segIndex) {
    if (segIndex < 0 || segIndex >= int(segs.size())) return false;
    RoadSegment& s = segs[size_t(segIndex)];
    if (s.sample.size() < 2) return false;
    std::swap(s.node0, s.node1);
    std::swap(s.ctrl[0], s.ctrl[3]);
    std::swap(s.ctrl[1], s.ctrl[2]);
    for (Lane& l : s.lanes) { l.w = -l.w; l.dir = -l.dir; }  // reverse travel direction and mirror the lane offset
    const double len = s.length;
    auto mirror = [&](MarkPoint& mp) {
      if (!mp.segment || mp.target != segIndex) return;
      mp.splitShift = std::max(0.0, len - mp.splitShift);
      mp.lateralW = -mp.lateralW;
    };
    for (MarkLine& l : markLines) { mirror(l.a); mirror(l.b); }
    for (MarkCrosswalk& c : markCrosswalks) { mirror(c.a); mirror(c.b); }
    for (MarkFiller& f : markFillers) for (MarkPoint& mp : f.outline) mirror(mp);
    build();
    return true;
  }

  // delete a segment and clean up orphan nodes, marking references and template-free data; returns true on success
  bool deleteSegment(int segIndex) {
    if (segIndex < 0 || segIndex >= int(segs.size())) return false;
    const int oldNode0 = segs[size_t(segIndex)].node0, oldNode1 = segs[size_t(segIndex)].node1;
    const size_t oldNodeCount = nodes.size();
    segs.erase(segs.begin() + segIndex);
    std::vector<int> remap(oldNodeCount, -1);
    std::vector<char> used(oldNodeCount, 0);
    for (const RoadSegment& s : segs) {
      if (s.node0 >= 0 && s.node0 < int(oldNodeCount)) used[size_t(s.node0)] = 1;
      if (s.node1 >= 0 && s.node1 < int(oldNodeCount)) used[size_t(s.node1)] = 1;
    }
    int next = 0;
    for (size_t i = 0; i < oldNodeCount; i++) {
      if (used[i]) remap[i] = next++;
      else if (int(i) == oldNode0 || int(i) == oldNode1) remap[i] = -1;
      else remap[i] = next++;  // keep unrelated isolated nodes
    }
    for (RoadSegment& s : segs) {
      if (s.node0 >= 0 && s.node0 < int(oldNodeCount)) s.node0 = remap[size_t(s.node0)];
      if (s.node1 >= 0 && s.node1 < int(oldNodeCount)) s.node1 = remap[size_t(s.node1)];
    }
    std::vector<RoadNode> newNodes;
    newNodes.reserve(oldNodeCount);
    for (size_t i = 0; i < oldNodeCount; i++) {
      const bool removed = (int(i) == oldNode0 || int(i) == oldNode1) && !used[i];
      if (!removed) newNodes.push_back(nodes[i]);
    }
    nodes.swap(newNodes);
    auto fixPoint = [&](MarkPoint& mp) {
      if (mp.target < 0) return;
      if (mp.segment) {
        if (mp.target == segIndex) { mp.target = -1; return; }
        if (mp.target > segIndex) mp.target--;
      } else {
        if (mp.target < int(oldNodeCount)) {
          const int m = remap[size_t(mp.target)];
          if (m < 0) mp.target = -1;
          else mp.target = m;
        }
      }
    };
    auto validPoint = [&](const MarkPoint& mp) { return mp.target >= 0; };
    for (MarkLine& l : markLines) { fixPoint(l.a); fixPoint(l.b); }
    markLines.erase(std::remove_if(markLines.begin(), markLines.end(),
                                   [&](const MarkLine& l) { return !validPoint(l.a) || !validPoint(l.b); }),
                    markLines.end());
    for (MarkCrosswalk& c : markCrosswalks) { fixPoint(c.a); fixPoint(c.b); }
    markCrosswalks.erase(std::remove_if(markCrosswalks.begin(), markCrosswalks.end(),
                                        [&](const MarkCrosswalk& c) { return !validPoint(c.a) || !validPoint(c.b); }),
                         markCrosswalks.end());
    for (MarkFiller& f : markFillers) {
      for (MarkPoint& mp : f.outline) fixPoint(mp);
      f.outline.erase(std::remove_if(f.outline.begin(), f.outline.end(), [&](const MarkPoint& mp) { return !validPoint(mp); }),
                      f.outline.end());
    }
    markFillers.erase(std::remove_if(markFillers.begin(), markFillers.end(),
                                     [](const MarkFiller& f) { return f.outline.size() < 3; }),
                      markFillers.end());
    std::vector<LaneRule> keptRules;
    keptRules.reserve(laneRules.size());
    for (const LaneRule& r : laneRules) {
      if (r.seg == segIndex) continue;
      LaneRule nr = r;
      if (nr.seg > segIndex) nr.seg--;
      if (nr.node >= 0 && nr.node < int(oldNodeCount)) {
        nr.node = remap[size_t(nr.node)];
        if (nr.node < 0) continue;
      }
      keptRules.push_back(nr);
    }
    laneRules.swap(keptRules);
    build();
    return true;
  }

  bool deleteSegmentAt(V2 p, double extra = 2.0) {
    const int id = segmentAt(p, extra);
    return id >= 0 && deleteSegment(id);
  }

  // delete every segment attached to the nearest node within radius; returns the number removed
  int deleteSegmentsAtNode(V2 p, double radius = 4.0) {
    int node = -1;
    double best = radius;
    for (size_t i = 0; i < nodes.size(); i++) {
      const double d = len2(p - nodes[i].p);
      if (d < best) { best = d; node = int(i); }
    }
    if (node < 0) return 0;
    int removed = 0;
    for (;;) {
      int hit = -1;
      for (size_t i = 0; i < segs.size(); i++)
        if (segs[i].node0 == node || segs[i].node1 == node) { hit = int(i); break; }
      if (hit < 0) break;
      // node may be remapped after each delete, so find the nearest node again by position
      const V2 np = nodes[size_t(node)].p;
      if (!deleteSegment(hit)) break;
      removed++;
      node = -1;
      best = radius;
      for (size_t i = 0; i < nodes.size(); i++) {
        const double d = len2(np - nodes[i].p);
        if (d < best) { best = d; node = int(i); }
      }
      if (node < 0) break;
    }
    return removed;
  }

  // flatten the plan curves first, build the flat junction patches from the convex hull of the left and right +-W edge
  // points of every segment that enters a node, then build every segment profile (pinned to the shared node heights and
  // held flat across its junction patch), and finally the junction pads
  void build() {
    pruneLaneRules();
    for (RoadSegment& s : segs) s.flatten();
    for (RoadNode& nd : nodes) {
      nd.patch.clear();
      nd.radius = 0;
    }
    struct Inc {
      int seg;
      bool atEnd;
      double w, repose;
      V2 outward;  // unit direction from the node out along this segment
    };
    auto outwardAt = [](const RoadSegment& sg, bool atEnd) {
      const int n = int(sg.sample.size());
      V2 d = atEnd ? V2{ sg.sample[size_t(n - 2)].x - sg.sample[size_t(n - 1)].x,
                         sg.sample[size_t(n - 2)].z - sg.sample[size_t(n - 1)].z }
                   : V2{ sg.sample[1].x - sg.sample[0].x, sg.sample[1].z - sg.sample[0].z };
      const double l = len2(d);
      return l > 1e-12 ? d * (1 / l) : V2{ 1, 0 };
    };
    std::vector<std::vector<Inc>> inc(nodes.size());
    for (size_t si = 0; si < segs.size(); si++) {
      const RoadSegment& sg = segs[si];
      if (sg.sample.size() < 2) continue;
      if (sg.node0 >= 0 && sg.node0 < int(nodes.size()))
        inc[size_t(sg.node0)].push_back({ int(si), false, sg.halfWidth, sg.repose, outwardAt(sg, false) });
      if (sg.node1 >= 0 && sg.node1 < int(nodes.size()))
        inc[size_t(sg.node1)].push_back({ int(si), true, sg.halfWidth, sg.repose, outwardAt(sg, true) });
    }
    for (size_t ni = 0; ni < nodes.size(); ni++) {
      RoadNode& nd = nodes[ni];
      std::vector<V2> edgePts;
      for (const Inc& in : inc[ni]) {
        const RoadSegment& sg = segs[size_t(in.seg)];
        const int n = int(sg.sample.size());
        V2 dir = in.atEnd
                     ? V2{ sg.sample[size_t(n - 1)].x - sg.sample[size_t(n - 2)].x,
                           sg.sample[size_t(n - 1)].z - sg.sample[size_t(n - 2)].z }
                     : V2{ sg.sample[0].x - sg.sample[1].x, sg.sample[0].z - sg.sample[1].z };
        const double dl = len2(dir);
        if (dl <= 1e-12) continue;
        dir = dir * (1 / dl);
        const V2 nl = perpLeft(dir);
        edgePts.push_back(nd.p + nl * in.w);
        edgePts.push_back(nd.p - nl * in.w);
      }
      if (inc[ni].size() < 2 || edgePts.size() < 3) continue;
      std::vector<V2> hull = convexHull(edgePts);
      if (hull.size() < 3) continue;
      double area = 0;
      for (size_t i = 0; i < hull.size(); i++) area += cross2(hull[i] - nd.p, hull[(i + 1) % hull.size()] - nd.p);
      area = std::fabs(area) * 0.5;
      if (area < 0.25) continue;  // straight-through node: the two road strips already meet
      double r = 0;
      for (const V2& v : hull) r = std::max(r, len2(v - nd.p));
      nd.patch = hull;
      nd.radius = r;
    }
    pads.clear();
    for (size_t ni = 0; ni < nodes.size(); ni++) {
      const RoadNode& nd = nodes[ni];
      if (nd.patch.size() < 3) continue;
      double maxRepose = 1.5;
      for (const Inc& in : inc[ni]) maxRepose = std::max(maxRepose, in.repose);
      Pad pd;
      pd.c = nd.p;
      pd.poly = nd.patch;
      pd.h = nd.h;
      pd.repose = maxRepose;
      pd.marks = nd.marks;
      double avgW = 0;
      for (const Inc& in : inc[ni]) {
        avgW += in.w;
        PadArm arm;
        arm.dir = in.outward;
        arm.halfWidth = in.w;
        arm.exitDist = rayExitDistance(nd.p, arm.dir, nd.patch);
        const RoadSegment& sg = segs[size_t(in.seg)];
        if (!sg.lanes.empty()) {
          for (const Lane& ln : sg.lanes) {
            const bool leaves = (ln.dir > 0) != in.atEnd;
            (leaves ? arm.leaving : arm.approaching)++;
          }
        } else {
          arm.leaving = arm.approaching = 1;
        }
        pd.arms.push_back(arm);
      }
      if (!inc[ni].empty()) avgW /= double(inc[ni].size());
      pd.laneOffset = nd.laneOffset > 0 ? nd.laneOffset : std::max(0.5, avgW * 0.5);
      pads.push_back(std::move(pd));
    }
    // farthest distance from the node where the junction pad still covers the segment's roadbed (|w| <= W): the deck is
    // held flat for that length, so pad and roadbed meet at the node height at every lateral offset, with no step. The pad
    // is convex, so the farthest point is either on a hull vertex inside the roadbed or on one of the two roadbed edges.
    auto flatReach = [](const RoadNode& nd, V2 dir, double W) {
      const V2 left = perpLeft(dir);
      double best = std::max(rayExitDistance(nd.p + left * W, dir, nd.patch), rayExitDistance(nd.p - left * W, dir, nd.patch));
      for (const V2& v : nd.patch) {
        const V2 d = v - nd.p;
        const double along = dot2(d, dir);
        if (along > 0 && std::fabs(dot2(d, left)) <= W + 1e-9) best = std::max(best, along);
      }
      return std::max(0.0, best);
    };
    for (size_t si = 0; si < segs.size(); si++) {
      RoadSegment& s = segs[si];
      const int n = int(s.sample.size());
      if (n < 2) continue;
      const double hStart = s.node0 >= 0 ? nodes[size_t(s.node0)].h : planet::height(chart.dir(s.sample[0].x, s.sample[0].z));
      const double hEnd = s.node1 >= 0 ? nodes[size_t(s.node1)].h : planet::height(chart.dir(s.sample[size_t(n - 1)].x, s.sample[size_t(n - 1)].z));
      double flat0 = 0, flat1 = 0;
      if (s.node0 >= 0 && nodes[size_t(s.node0)].patch.size() >= 3) {
        V2 dir{ s.sample[1].x - s.sample[0].x, s.sample[1].z - s.sample[0].z };
        const double dl = len2(dir);
        if (dl > 1e-12) flat0 = flatReach(nodes[size_t(s.node0)], dir * (1 / dl), s.halfWidth);
      }
      if (s.node1 >= 0 && nodes[size_t(s.node1)].patch.size() >= 3) {
        V2 dir{ s.sample[size_t(n - 2)].x - s.sample[size_t(n - 1)].x, s.sample[size_t(n - 2)].z - s.sample[size_t(n - 1)].z };
        const double dl = len2(dir);
        if (dl > 1e-12) flat1 = flatReach(nodes[size_t(s.node1)], dir * (1 / dl), s.halfWidth);
      }
      s.flatStart = flat0;
      s.flatEnd = flat1;
      s.buildProfile(chart, hStart, hEnd, flat0, flat1);
    }
    if (segs.empty()) {
      minX = maxX = minZ = maxZ = 0;
      return;
    }
    minX = minZ = 1e300;
    maxX = maxZ = -1e300;
    for (const RoadSegment& s : segs) {
      minX = std::min(minX, s.minX);
      maxX = std::max(maxX, s.maxX);
      minZ = std::min(minZ, s.minZ);
      maxZ = std::max(maxZ, s.maxZ);
    }
    for (const Pad& pd : pads) {
      double r = 0;
      for (const V2& v : pd.poly) r = std::max(r, len2(v - pd.c));
      const double padv = r + RoadSegment::kMaxToe;
      minX = std::min(minX, pd.c.x - padv);
      maxX = std::max(maxX, pd.c.x + padv);
      minZ = std::min(minZ, pd.c.z - padv);
      maxZ = std::max(maxZ, pd.c.z + padv);
    }
  }

  // combined H_final at a local plan point, given the raw terrain height there. Every segment and junction pad that
  // touches Q gives a deck height and an influence weight; overlapping deck heights blend in proportion to the weights,
  // and the strongest weight decides how far the point moves from the terrain toward that blended deck
  double heightLocal(double qx, double qz, double hTerrain, bool* onRoad = nullptr, bool includeTunnels = false) const {
    double sumW = 0, sumWH = 0, maxW = 0, fullW = 0, fullH = 0;
    auto add = [&](double wt, double deck, double close = 1) {
      if (!(wt > 0)) return;
      sumW += wt;
      sumWH += wt * deck;
      maxW = std::max(maxW, wt);
      if (wt >= 0.999 && close > 0) {  // inside a deck: weight by closeness so the nearest road wins
        fullW += close;
        fullH += close * deck;
      }
    };
    if (qx >= minX && qx <= maxX && qz >= minZ && qz <= maxZ) {
      for (const RoadSegment& sg : segs) {
        const Query q = sg.nearest(qx, qz);
        if (!q.inside) continue;
        if (q.mode == kSurfaceTunnel && !includeTunnels) continue;  // keep the hillside intact over a tunnel
        double wt = 0, deck = 0;
        sg.influence(q, hTerrain, wt, deck);
        const double f = std::min(std::fabs(q.w) / std::max(sg.halfWidth, 1e-9), 1.0), cw = (1 - f * f) * (1 - f * f);
        add(wt, deck, cw);
        if (q.rail && q.over <= 0.5) {  // a raised guardrail curb at the roadbed edge gives bodies a physical barrier
          const double aw = std::fabs(q.w);
          if (aw > sg.halfWidth - 0.05 && aw < sg.halfWidth + 0.22) add(1.0, q.h + 0.75, 0.5);
        }
      }
      for (const Pad& pd : pads) {
        bool inside = false;
        const double d = polygonDistance(pd.poly, V2{ qx, qz }, inside);
        const double E = std::min(pd.repose * std::fabs(pd.h - hTerrain), RoadSegment::kMaxToe);
        double wt = 0;
        if (inside)
          wt = 1;
        else if (E > 1e-5 && d < E)
          wt = 1.0 - smooth01(d / E);
        add(wt, pd.h);
      }
      for (const RoadSegment& sg : segs) {
        for (const RoadSegment::Lot& lot : sg.lots) {
          const double dx = qx - lot.c.x, dz = qz - lot.c.z;
          const double cs = std::cos(lot.yaw), sn = std::sin(lot.yaw);
          const double lx = dx * cs + dz * sn, lz = -dx * sn + dz * cs;
          if (std::fabs(lx) <= lot.halfLen && std::fabs(lz) <= lot.halfWid) add(1.0, lot.h, 0.5);
        }
      }
    }
    if (onRoad) *onRoad = maxW > 0;
    if (fullW > 0) return fullH / fullW;  // a roadbed or junction interior always wins over a bank
    if (!(sumW > 0)) return hTerrain;
    return hTerrain + maxW * (sumWH / sumW - hTerrain);
  }

  double finalLocal(double qx, double qz, bool includeTunnels = false) const {
    const double ht = planet::height(chart.dir(qx, qz));
    return heightLocal(qx, qz, ht, nullptr, includeTunnels);
  }

  // terrain-shader samples in the view chart's metres (or the same chart's local metres), heights relative to datum
  std::vector<GpuSample> gpuSamples(const planet::Chart& view, double datum, double bb[4]) const {
    std::vector<GpuSample> out;
    bb[0] = bb[1] = 1e30;
    bb[2] = bb[3] = -1e30;
    auto toView = [&](double x, double z, double& vx, double& vz) {
      if (chart.id == view.id) {
        vx = x;
        vz = z;
      } else {
        view.at(chart.dir(x, z), vx, vz);
      }
    };
    auto grow = [&](double x, double z, double pad) {
      bb[0] = std::min(bb[0], x - pad);
      bb[1] = std::min(bb[1], z - pad);
      bb[2] = std::max(bb[2], x + pad);
      bb[3] = std::max(bb[3], z + pad);
    };
    for (size_t si = 0; si < segs.size(); si++) {
      const RoadSegment& sg = segs[si];
      const int n = int(sg.sample.size());
      if (n < 2) continue;
      std::vector<double> vx(static_cast<size_t>(n)), vz(static_cast<size_t>(n));
      for (int i = 0; i < n; i++) toView(sg.sample[size_t(i)].x, sg.sample[size_t(i)].z, vx[size_t(i)], vz[size_t(i)]);
      const double pad = sg.halfWidth + RoadSegment::kMaxToe;
      for (int i = 0; i < n; i++) {
        double tx = 0, tz = 0;
        if (chart.id == view.id) {  // left normal (-tz, tx) => tangent (nz, -nx)
          tx = sg.sample[size_t(i)].nz;
          tz = -sg.sample[size_t(i)].nx;
        } else {
          const int a = std::max(0, i - 1), b = std::min(n - 1, i + 1);
          const double dx = vx[size_t(b)] - vx[size_t(a)], dz = vz[size_t(b)] - vz[size_t(a)], l = std::hypot(dx, dz);
          tx = l > 1e-12 ? dx / l : 1;
          tz = l > 1e-12 ? dz / l : 0;
        }
        GpuSample gs;
        gs.x = float(vx[size_t(i)]);
        gs.y = float(vz[size_t(i)]);
        gs.z = float(tx);
        gs.w = float(tz);
        const Sample& sm = sg.sample[size_t(i)];
        gs.h = float(sm.h - datum);
        gs.W = float(sg.halfWidth);
        const float rr = float(sg.repose);
        // mode flag in the sign of repose: bridge -repose, wall -(50+repose), tunnel -(500+repose)
        gs.repose = sm.mode == kSurfaceTunnel ? -(500.f + rr) : sm.mode == kSurfaceBridge ? -rr : sm.wall ? -(50.f + rr) : rr;
        gs.code = float(si);
        out.push_back(gs);
        grow(vx[size_t(i)], vz[size_t(i)], pad);
      }
    }
    for (size_t pi = 0; pi < pads.size(); pi++) {
      const Pad& pd = pads[pi];
      double vx = 0, vz = 0;
      toView(pd.c.x, pd.c.z, vx, vz);
      // header: (cx, cz, vertex count, marks | arm count << 8), (height - datum, lane offset, repose, -1). The marking
      // bits and arms let road.frag draw turn guides, stop bars and the hatched box without extra geometry.
      GpuSample gs;
      gs.x = float(vx);
      gs.y = float(vz);
      gs.z = float(pd.poly.size());
      gs.w = float((pd.marks & 0xFFu) | ((uint32_t(pd.arms.size()) & 0xFFu) << 8) | ((uint32_t(pi) & 0xFFFFu) << 16));
      gs.h = float(pd.h - datum);
      gs.W = float(pd.laneOffset);
      gs.repose = float(pd.repose);
      gs.code = -1;
      out.push_back(gs);
      double r = 0;
      for (const V2& v : pd.poly) {  // polygon vertices: (x, z, 0, 0), (0, 0, 0, -2)
        double px = 0, pz = 0;
        toView(v.x, v.z, px, pz);
        GpuSample vg;
        vg.x = float(px);
        vg.y = float(pz);
        vg.code = -2;
        out.push_back(vg);
        r = std::max(r, len2(v - pd.c));
      }
      // arm records: (outward dir x, z, half width, -3), (distance to pad edge, leaving lanes, approaching lanes, -3)
      for (const PadArm& arm : pd.arms) {
        double dx = arm.dir.x, dz = arm.dir.z;
        if (chart.id != view.id) {
          double ox = 0, oz = 0, px = 0, pz = 0;
          toView(pd.c.x, pd.c.z, ox, oz);
          toView(pd.c.x + dx, pd.c.z + dz, px, pz);
          dx = px - ox;
          dz = pz - oz;
          const double l = std::hypot(dx, dz);
          if (l > 1e-12) {
            dx /= l;
            dz /= l;
          }
        }
        GpuSample ag;
        ag.x = float(dx);
        ag.y = float(dz);
        ag.z = float(arm.halfWidth);
        ag.w = -3.f;
        ag.h = float(arm.exitDist);
        ag.W = float(arm.leaving);
        ag.repose = float(arm.approaching);
        ag.code = -3;
        out.push_back(ag);
      }
      grow(vx, vz, r + RoadSegment::kMaxToe);
    }
    // flat roadside lot pads: (centre x, z, cos yaw, sin yaw), (half length, half width, height - datum, -4)
    for (const RoadSegment& sg : segs) {
      for (const RoadSegment::Lot& lot : sg.lots) {
        double vx = 0, vz = 0, ex = 0, ez = 0;
        toView(lot.c.x, lot.c.z, vx, vz);
        toView(lot.c.x + std::cos(lot.yaw), lot.c.z + std::sin(lot.yaw), ex, ez);
        double cs = ex - vx, sn = ez - vz;
        const double l = std::hypot(cs, sn);
        if (l > 1e-12) { cs /= l; sn /= l; }
        GpuSample lg;
        lg.x = float(vx);
        lg.y = float(vz);
        lg.z = float(cs);
        lg.w = float(sn);
        lg.h = float(lot.halfLen);
        lg.W = float(lot.halfWid);
        lg.repose = float(lot.h - datum);
        lg.code = -4.f;
        out.push_back(lg);
        grow(vx, vz, std::max(lot.halfLen, lot.halfWid));
      }
    }
    if (out.empty()) bb[0] = bb[1] = bb[2] = bb[3] = 0;
    return out;
  }

  // custom marking records for ROADG, appended after the terrain samples. All coordinates are relative to the pad centre,
  // like the vRoad pad coordinates in road.frag. Codes: -10 line A, -11 line B, -12 crosswalk A, -13 crosswalk B,
  // -14 filler header, -15 filler vertex, -16 lane arrow header, -17 lane arrow terminator. The owner sits in the record
  // so only the owning pad or segment draws it.
  std::vector<GpuSample> gpuMarks(const planet::Chart& view, double datum) const {
    (void)datum;
    std::vector<GpuSample> out;
    auto toView = [&](double x, double z, double& vx, double& vz) {
      if (chart.id == view.id) { vx = x; vz = z; }
      else view.at(chart.dir(x, z), vx, vz);
    };
    for (size_t pi = 0; pi < pads.size(); pi++) {
      const Pad& pd = pads[pi];
      int node = -1;
      for (size_t ni = 0; ni < nodes.size(); ni++)
        if (len2(nodes[ni].p - pd.c) < 1e-6) { node = int(ni); break; }
      if (node < 0) continue;
      double cx = 0, cz = 0;
      toView(pd.c.x, pd.c.z, cx, cz);
      const float padIndex = float(pi);
      auto localPoint = [&](const MarkPoint& mp, V2& local, bool& ok) {
        V2 v;
        ok = false;
        if (mp.segment || mp.target != node || !resolveAnchor(mp, v)) return;
        double vx = 0, vz = 0;
        toView(v.x, v.z, vx, vz);
        local = { vx - cx, vz - cz };
        ok = true;
      };
      for (const MarkLine& l : markLines) {
        V2 a, b;
        bool oa = false, ob = false;
        localPoint(l.a, a, oa);
        localPoint(l.b, b, ob);
        if (!oa || !ob) continue;
        GpuSample r;
        r.x = float(a.x); r.y = float(a.z); r.z = float(b.x); r.w = float(b.z);
        r.h = float(l.color & 0xFFFFFFu); r.W = l.width; r.repose = float(l.style); r.code = -10.f;
        out.push_back(r);
        GpuSample s;
        s.x = float(l.color2 & 0xFFFFFFu); s.y = l.dash; s.z = l.gap; s.w = padIndex;
        s.code = -11.f;
        out.push_back(s);
      }
      for (const MarkCrosswalk& c : markCrosswalks) {
        V2 a, b;
        bool oa = false, ob = false;
        localPoint(c.a, a, oa);
        localPoint(c.b, b, ob);
        if (!oa || !ob) continue;
        GpuSample r;
        r.x = float(a.x); r.y = float(a.z); r.z = float(b.x); r.w = float(b.z);
        r.h = float(c.color & 0xFFFFFFu); r.W = c.width; r.repose = float(c.style); r.code = -12.f;
        out.push_back(r);
        GpuSample s;
        s.x = float(c.color2 & 0xFFFFFFu); s.w = padIndex; s.code = -13.f;
        out.push_back(s);
      }
      for (const MarkFiller& f : markFillers) {
        if (f.outline.size() < 3) continue;
        std::vector<V2> pts;
        bool owner = true;
        for (const MarkPoint& mp : f.outline) {
          V2 v;
          bool ok = false;
          localPoint(mp, v, ok);
          if (!ok) { owner = false; break; }
          pts.push_back(v);
        }
        if (!owner) continue;
        GpuSample h;
        h.x = float(f.style); h.y = float(f.color & 0xFFFFFFu); h.z = float(pts.size()); h.w = padIndex;
        h.code = -14.f;
        out.push_back(h);
        for (const V2& v : pts) {
          GpuSample vg;
          vg.x = float(v.x); vg.y = float(v.z); vg.code = -15.f;
          out.push_back(vg);
        }
      }
    }
    // asphalt lane markings (road type lane boundaries and segment-anchored user lines) reuse the marking line records
    appendLaneMarkRecords(out);
    return out;
  }

  // portal mask cells at tunnel mouths: narrow rectangles around the first and last tunnel sample of every tunnel run,
  // in this network chart's cell coordinates for the given cell size. Returns false when the road has no tunnel mouths.
  bool tunnelMouthCells(double cellSize, std::vector<std::pair<int64_t, int64_t>>& out) const {
    out.clear();
    if (!(cellSize > 0)) return false;
    for (const RoadSegment& sg : segs) {
      const int n = int(sg.sample.size());
      if (n < 2) continue;
      for (int i = 0; i < n; i++) {
        const Sample& sm = sg.sample[size_t(i)];
        if (sm.mode != kSurfaceTunnel) continue;
        const bool start = i == 0 || sg.sample[size_t(i - 1)].mode != kSurfaceTunnel;
        const bool end = i + 1 == n || sg.sample[size_t(i + 1)].mode != kSurfaceTunnel;
        if (!start && !end) continue;
        const double tx = sm.nz, tz = -sm.nx;  // tangent
        const double halfW = sg.halfWidth + 0.35, halfL = 0.75;
        for (double a = -halfL; a <= halfL + 1e-9; a += cellSize) {
          for (double w = -halfW; w <= halfW + 1e-9; w += cellSize) {
            const double x = sm.x + tx * a + sm.nx * w, z = sm.z + tz * a + sm.nz * w;
            out.emplace_back(int64_t(std::floor(x / cellSize)), int64_t(std::floor(z / cellSize)));
          }
        }
      }
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return !out.empty();
  }

  // append asphalt marking-tool records in (s, w) segment coordinates, owned by 100000 + segment index. Lane
  // boundaries from the road type plus any F8 segment-anchored lines, crosswalks, fillers and procedural lane-turn
  // arrows reuse the pad renderer. Each arrow is a -16/-17 pair: A = (s, w, dir, turn mask), B = (half length, lane width,
  // 0, -16), followed by the owner in the terminator A.w and -17 in B.code.
  void appendLaneMarkRecords(std::vector<GpuSample>& out) const {
    auto emitLine = [&](int seg, double s0, double w0, double s1, double w1, int style, uint32_t c1, uint32_t c2,
                        float width, float dash, float gap) {
      // record -10: A = (s0, w0, s1, w1), B = (color1, width, style, code); record -11: C = (color2, dash, gap, owner)
      GpuSample r;
      r.x = float(s0); r.y = float(w0); r.z = float(s1); r.w = float(w1);
      r.h = float(c1 & 0xFFFFFFu); r.W = width; r.repose = float(style); r.code = -10.f;
      out.push_back(r);
      GpuSample st;
      st.x = float(c2 & 0xFFFFFFu); st.y = dash; st.z = gap; st.w = float(100000 + seg);
      st.code = -11.f;
      out.push_back(st);
    };
    for (size_t si = 0; si < segs.size(); si++) {
      const RoadSegment& sg = segs[si];
      const int owner = 100000 + int(si);
      auto clampS = [&](double s) { return std::clamp(s, 0.0, sg.length); };
      if (sg.lanes.size() >= 2 && sg.length > 6.0) {
        std::vector<Lane> sorted = sg.lanes;
        std::sort(sorted.begin(), sorted.end(), [](const Lane& a, const Lane& b) { return a.w < b.w; });
        double lastBoundary = -1e300;
        for (size_t k = 0; k + 1 < sorted.size(); k++) {
          const double wb = 0.5 * (sorted[k].w + sorted[k + 1].w);
          if (std::fabs(wb - lastBoundary) < 0.05) continue;
          lastBoundary = wb;
          const bool opposing = sorted[k].dir != sorted[k + 1].dir;
          if (opposing)
            emitLine(int(si), 2.4, wb, sg.length - 2.4, wb, kLineDoubleSolid, 0xE0C030, 0xE0C030, 0.14f, 1.5f, 1.5f);
          else
            emitLine(int(si), 2.4, wb, sg.length - 2.4, wb, kLineDashed, 0xE8E8DC, 0xE8E8DC, 0.14f, 3.0f, 4.5f);
        }
      }
      // marking editor shapes placed with segment anchors render on the asphalt in the same (s, w) frame
      for (const MarkLine& l : markLines) {
        if (!l.a.segment || !l.b.segment || l.a.target != int(si) || l.b.target != int(si)) continue;
        emitLine(int(si), clampS(l.a.splitShift), l.a.lateralW, clampS(l.b.splitShift), l.b.lateralW, l.style, l.color,
                 l.color2, l.width, l.dash, l.gap);
      }
      for (const MarkCrosswalk& c : markCrosswalks) {
        if (!c.a.segment || !c.b.segment || c.a.target != int(si) || c.b.target != int(si)) continue;
        GpuSample r;
        r.x = float(clampS(c.a.splitShift)); r.y = float(c.a.lateralW); r.z = float(clampS(c.b.splitShift));
        r.w = float(c.b.lateralW);
        r.h = float(c.color & 0xFFFFFFu); r.W = c.width; r.repose = float(c.style); r.code = -12.f;
        out.push_back(r);
        GpuSample st;
        st.x = float(c.color2 & 0xFFFFFFu); st.w = float(owner); st.code = -13.f;
        out.push_back(st);
      }
      for (const MarkFiller& f : markFillers) {
        if (f.outline.size() < 3) continue;
        bool own = true;
        for (const MarkPoint& mp : f.outline)
          if (!mp.segment || mp.target != int(si)) { own = false; break; }
        if (!own) continue;
        GpuSample h;
        h.x = float(f.style); h.y = float(f.color & 0xFFFFFFu); h.z = float(f.outline.size()); h.w = float(owner);
        h.code = -14.f;
        out.push_back(h);
        for (const MarkPoint& mp : f.outline) {
          GpuSample vg;
          vg.x = float(clampS(mp.splitShift)); vg.y = float(mp.lateralW); vg.code = -15.f;
          out.push_back(vg);
        }
      }
      // procedural lane-turn arrows: one glyph set per arriving lane, driven by the same rule mask as laneTurns()
      if (sg.length >= kLaneArrowMinSeg && !sg.lanes.empty()) {
        const double laneWidth = 2.0 * sg.halfWidth / double(sg.lanes.size());
        for (int li = 0; li < int(sg.lanes.size()); li++) {
          const Lane& ln = sg.lanes[size_t(li)];
          const int node = ln.dir > 0 ? sg.node1 : sg.node0;
          if (node < 0 || node >= int(nodes.size())) continue;
          const uint32_t turns = laneTurns(node, int(si), li);
          if (turns == 0) continue;
          const double s = ln.dir > 0 ? sg.length - kLaneArrowEnd : kLaneArrowEnd;
          GpuSample h;
          h.x = float(s); h.y = float(ln.w); h.z = float(ln.dir > 0 ? 1 : -1); h.w = float(turns & kTurnAll);
          h.h = float(kLaneArrowLen * 0.5); h.W = float(laneWidth); h.repose = 0.f; h.code = -16.f;
          out.push_back(h);
          GpuSample e;
          e.x = e.y = e.z = 0.f; e.w = float(owner);
          e.h = e.W = e.repose = 0.f; e.code = -17.f;
          out.push_back(e);
        }
      }
    }
  }
};

// deterministic hash of the lane layout (counts, directions and offsets), used to invalidate the traffic lane graph
inline uint64_t laneLayoutSignature(const RoadNetwork& net) {
  uint64_t h = 1469598103934665603ull;
  auto mix = [&](uint64_t v) { h = (h ^ v) * 1099511628211ull; };
  mix(net.nodes.size());
  for (const RoadNode& nd : net.nodes) mix(uint64_t(nd.uturn));
  mix(net.segs.size());
  for (const RoadSegment& sg : net.segs) {
    mix(uint64_t(sg.node0 + 7));
    mix(uint64_t(sg.node1 + 7));
    mix(uint64_t(sg.type + 7));
    mix(uint64_t(std::llround(sg.halfWidth * 1000.0)));
    mix(sg.lanes.size());
    for (const Lane& l : sg.lanes) {
      mix(uint64_t(l.dir + 3));
      mix(uint64_t(std::llround(l.w * 1000.0)));
    }
  }
  std::vector<const LaneRule*> rules;
  rules.reserve(net.laneRules.size());
  for (const LaneRule& r : net.laneRules) rules.push_back(&r);
  std::sort(rules.begin(), rules.end(), [](const LaneRule* a, const LaneRule* b) {
    if (a->node != b->node) return a->node < b->node;
    if (a->seg != b->seg) return a->seg < b->seg;
    if (a->lane != b->lane) return a->lane < b->lane;
    return a->turns < b->turns;
  });
  mix(rules.size());
  for (const LaneRule* r : rules) {
    mix(uint64_t(r->node + 7));
    mix(uint64_t(r->seg + 7));
    mix(uint64_t(r->lane + 7));
    mix(uint64_t(r->turns));
  }
  return h;
}

// ---- the network of the world (shared by the engine and the sandbox adapter: inline statics, like planet.h) ----
inline RoadNetwork& network() {
  static RoadNetwork net;
  return net;
}

inline void clear() { network() = RoadNetwork(); }

// H_final for a planet direction: terrainH is the raw planet::height() there. Returns terrainH when no road touches Q.
// onRoad: true when Q is inside a roadbed, a junction pad or an embankment.
inline double height(const planet::D3& n, double terrainH, bool* onRoad = nullptr) {
  const RoadNetwork& net = network();
  if (onRoad) *onRoad = false;
  if (planet::foreign || net.body != planet::body || net.segs.empty()) return terrainH;
  const double d = planet::dot(n, net.chart.N);
  if (!(d > 0.2)) return terrainH;
  const double q = planet::R / d, x = planet::dot(n, net.chart.X) * q, z = planet::dot(n, net.chart.Z) * q;
  if (x < net.minX || x > net.maxX || z < net.minZ || z > net.maxZ) return terrainH;
  return net.heightLocal(x, z, terrainH, onRoad);
}

// Triangle-list mesh for the card. Each segment cross-section has 11 vertices from the left toe across the level roadbed
// to the right toe; heights come from the same combined H_final as the CPU contacts, with the terrain shader applying the
// same override. Junction patches are flat fans at their shared node height. datum: height over the sea minus what the
// chart's camera height uses (same as tunnel.inc).
inline void buildMesh(const planet::Chart& view, double datum, std::vector<Vertex>& out) {
  out.clear();
  RoadNetwork& net = network();
  if (planet::foreign || net.body != planet::body || net.segs.empty()) return;
  if (planet::dot(net.chart.N, view.N) < 0.75) return;
  constexpr int COLS = 11;
  constexpr double kLift = 0.03;  // the road surface sits just above the displaced terrain triangles
  auto toView = [&](double x, double z, double& vx, double& vz) {
    if (net.chart.id == view.id) {
      vx = x;
      vz = z;
    } else {
      view.at(net.chart.dir(x, z), vx, vz);
    }
  };
  auto tri = [&](const Vertex& a, const Vertex& b, const Vertex& c) {
    out.push_back(a);
    out.push_back(b);
    out.push_back(c);
  };
  auto quad = [&](const Vertex& a, const Vertex& b, const Vertex& c, const Vertex& d) {
    tri(a, b, c);
    tri(b, d, c);
  };
  auto simple = [&](double x, double z, double y, float kind, float nx, float ny, float nz) {
    Vertex v;
    double vx = 0, vz = 0;
    toView(x, z, vx, vz);
    v.x = float(vx);
    v.y = float(y - datum);
    v.z = float(vz);
    v.kind = kind;
    v.nx = nx;
    v.ny = ny;
    v.nz = nz;
    v.edgeDist = -1.f;
    return v;
  };
  for (size_t segIndex = 0; segIndex < net.segs.size(); segIndex++) {
    const RoadSegment& r = net.segs[segIndex];
    const int n = int(r.sample.size());
    if (n < 2) continue;
    std::vector<Vertex> grid(size_t(n) * COLS);
    for (int i = 0; i < n; i++) {
      const Sample& sm = r.sample[size_t(i)];
      for (int c = 0; c < COLS; c++) {
        double w = 0, E = 0;
        if (c <= 4) {
          E = sm.el;
          w = -r.halfWidth - E * (4 - c) / 4.0;
        } else if (c == 5) {
          w = 0;
        } else {
          E = sm.er;
          w = r.halfWidth + E * (c - 6) / 4.0;
        }
        const double qx = sm.x + sm.nx * w, qz = sm.z + sm.nz * w;
        const planet::D3 nDir = net.chart.dir(qx, qz);
        const double ht = planet::height(nDir);
        const double y = net.heightLocal(qx, qz, ht, nullptr, true);
        const double dd = 0.35;
        const double gx = (net.finalLocal(qx + dd, qz, true) - net.finalLocal(qx - dd, qz, true)) / (2 * dd);
        const double gz = (net.finalLocal(qx, qz + dd, true) - net.finalLocal(qx, qz - dd, true)) / (2 * dd);
        const double nl = std::sqrt(gx * gx + 1 + gz * gz);
        double vx = 0, vz = 0;
        toView(qx, qz, vx, vz);
        const double a = std::fabs(w);
        const float kind = a <= r.halfWidth + 1e-9 ? 0.f : sm.wall ? 3.f : 1.f;
        Vertex& v = grid[size_t(i) * COLS + c];
        v.x = float(vx);
        v.y = float(y - datum + kLift);
        v.z = float(vz);
        v.kind = kind;
        v.nx = float(-gx / nl);
        v.ny = float(1 / nl);
        v.nz = float(-gz / nl);
        v.side = float(segIndex);  // segment index for asphalt lane-marking records (road.frag reads it as vSeg)
        v.s = float(sm.s);
        v.w = float(w);
        v.halfWidth = float(r.halfWidth);
        v.edgeDist = kind < 0.5f ? float(std::min(sm.s, r.length - sm.s)) : -1.f;
      }
    }
    for (int i = 0; i + 1 < n; i++)
      for (int c = 0; c + 1 < COLS; c++) {
        const Vertex& a = grid[size_t(i) * COLS + c];
        const Vertex& b = grid[size_t(i) * COLS + c + 1];
        const Vertex& d = grid[size_t(i + 1) * COLS + c];
        const Vertex& e = grid[size_t(i + 1) * COLS + c + 1];
        out.push_back(a);
        out.push_back(b);
        out.push_back(d);
        out.push_back(b);
        out.push_back(e);
        out.push_back(d);
      }
    // bridge piers: square concrete columns straight down to the raw terrain
    for (const RoadSegment::BridgePier& pier : r.piers) {
      const double bot = pier.bottom - 0.4, top = pier.top - 0.05, hx = 0.65, hz = 0.65;
      const double cs[4][2] = { { -hx, -hz }, { hx, -hz }, { hx, hz }, { -hx, hz } };
      for (int k = 0; k < 4; k++) {
        const int k2 = (k + 1) & 3;
        const double x0 = pier.p.x + cs[k][0], z0 = pier.p.z + cs[k][1];
        const double x1 = pier.p.x + cs[k2][0], z1 = pier.p.z + cs[k2][1];
        const double ex = x1 - x0, ez = z1 - z0, el = std::max(1e-6, std::hypot(ex, ez));
        const float nx = float(ez / el), nz = float(-ex / el);
        const Vertex a = simple(x0, z0, bot, 4.f, nx, 0.f, nz);
        const Vertex b = simple(x1, z1, bot, 4.f, nx, 0.f, nz);
        const Vertex c = simple(x0, z0, top, 4.f, nx, 0.f, nz);
        const Vertex d = simple(x1, z1, top, 4.f, nx, 0.f, nz);
        quad(a, b, c, d);
      }
    }
    // guardrails on high fills and bridges: a steel rail strip at each roadbed edge, plus posts every few samples
    for (int i = 0; i + 1 < n; i++) {
      const Sample& s0 = r.sample[size_t(i)];
      const Sample& s1 = r.sample[size_t(i + 1)];
      if (!(s0.rail && s1.rail)) continue;
      for (int side = -1; side <= 1; side += 2) {
        const double off = side * (r.halfWidth + 0.12);
        const double x0 = s0.x + s0.nx * off, z0 = s0.z + s0.nz * off;
        const double x1 = s1.x + s1.nx * off, z1 = s1.z + s1.nz * off;
        const float nx = float(side * s0.nx), nz = float(side * s0.nz);
        quad(simple(x0, z0, s0.h + 0.42, 6.f, nx, 0.f, nz), simple(x1, z1, s1.h + 0.42, 6.f, nx, 0.f, nz),
             simple(x0, z0, s0.h + 0.80, 6.f, nx, 0.f, nz), simple(x1, z1, s1.h + 0.80, 6.f, nx, 0.f, nz));
      }
      if (i % 4 == 0) {
        for (int side = -1; side <= 1; side += 2) {
          const double off = side * (r.halfWidth + 0.12), ph = 0.08;
          const double px = s0.x + s0.nx * off, pz = s0.z + s0.nz * off;
          const double ax = s0.nz, az = -s0.nx;  // tangent
          const Vertex a = simple(px - ax * ph, pz - az * ph, s0.h, 6.f, float(s0.nx), 0.f, float(s0.nz));
          const Vertex b = simple(px + ax * ph, pz + az * ph, s0.h, 6.f, float(s0.nx), 0.f, float(s0.nz));
          const Vertex c = simple(px - ax * ph, pz - az * ph, s0.h + 0.85, 6.f, float(s0.nx), 0.f, float(s0.nz));
          const Vertex d = simple(px + ax * ph, pz + az * ph, s0.h + 0.85, 6.f, float(s0.nx), 0.f, float(s0.nz));
          quad(a, b, c, d);
        }
      }
    }
    // tunnel lining: an inward-facing arched shell around the deck, only over contiguous tunnel samples
    constexpr int ARCH = 7;
    for (int i = 0; i + 1 < n; i++) {
      const Sample& s0 = r.sample[size_t(i)];
      const Sample& s1 = r.sample[size_t(i + 1)];
      if (s0.mode != kSurfaceTunnel || s1.mode != kSurfaceTunnel) continue;
      const double rad = r.halfWidth + 0.35;
      for (int k = 0; k + 1 < ARCH; k++) {
        const double t0 = 3.14159265358979323846 * k / (ARCH - 1), t1 = 3.14159265358979323846 * (k + 1) / (ARCH - 1);
        const double w0 = rad * std::cos(t0), y0 = s0.h + rad * 0.9 * std::sin(t0);
        const double w1 = rad * std::cos(t1), y1 = s0.h + rad * 0.9 * std::sin(t1);
        const double w2 = rad * std::cos(t0), y2 = s1.h + rad * 0.9 * std::sin(t0);
        const double w3 = rad * std::cos(t1), y3 = s1.h + rad * 0.9 * std::sin(t1);
        const float nx0 = float(-std::cos(t0) * s0.nx), nz0 = float(-std::cos(t0) * s0.nz);
        const float nx1 = float(-std::cos(t1) * s0.nx), nz1 = float(-std::cos(t1) * s0.nz);
        const Vertex a = simple(s0.x + s0.nx * w0, s0.z + s0.nz * w0, y0, 5.f, nx0, float(-std::sin(t0)), nz0);
        const Vertex b = simple(s0.x + s0.nx * w1, s0.z + s0.nz * w1, y1, 5.f, nx1, float(-std::sin(t1)), nz1);
        const Vertex c = simple(s1.x + s1.nx * w2, s1.z + s1.nz * w2, y2, 5.f, nx0, float(-std::sin(t0)), nz0);
        const Vertex d = simple(s1.x + s1.nx * w3, s1.z + s1.nz * w3, y3, 5.f, nx1, float(-std::sin(t1)), nz1);
        quad(a, b, c, d);
      }
    }
    // flat roadside lots: gravel pads flush with the road profile
    for (const RoadSegment::Lot& lot : r.lots) {
      const double cs = std::cos(lot.yaw), sn = std::sin(lot.yaw);
      const double ax = lot.halfLen, az = lot.halfWid, y = lot.h + kLift;
      const Vertex v0 = simple(lot.c.x - cs * ax - sn * az, lot.c.z - sn * ax + cs * az, y, 7.f, 0, 1, 0);
      const Vertex v1 = simple(lot.c.x + cs * ax - sn * az, lot.c.z + sn * ax + cs * az, y, 7.f, 0, 1, 0);
      const Vertex v2 = simple(lot.c.x - cs * ax + sn * az, lot.c.z - sn * ax - cs * az, y, 7.f, 0, 1, 0);
      const Vertex v3 = simple(lot.c.x + cs * ax + sn * az, lot.c.z + sn * ax - cs * az, y, 7.f, 0, 1, 0);
      quad(v0, v1, v2, v3);
    }
  }
  // flat junction patches: fans at the shared node elevation. vRoad holds local pad coordinates (x, z), the pad header
  // record index and -2, so road.frag draws the node's marking rule procedurally from the pad record.
  for (size_t pi = 0; pi < net.pads.size(); pi++) {
    const Pad& pd = net.pads[pi];
    if (pd.poly.size() < 3) continue;
    double cx = 0, cz = 0;
    toView(pd.c.x, pd.c.z, cx, cz);
    const float y = float(pd.h - datum + kLift), hdr = float(net.gpuPadHeaderIndex(pi));
    Vertex center;
    center.x = float(cx);
    center.y = y;
    center.z = float(cz);
    center.kind = 0;
    center.nx = 0;
    center.ny = 1;
    center.nz = 0;
    center.s = 0;
    center.w = 0;
    center.halfWidth = hdr;
    center.edgeDist = -2;
    for (size_t k = 0; k < pd.poly.size(); k++) {
      const V2& p0 = pd.poly[k];
      const V2& p1 = pd.poly[(k + 1) % pd.poly.size()];
      double x0 = 0, z0 = 0, x1 = 0, z1 = 0;
      toView(p0.x, p0.z, x0, z0);
      toView(p1.x, p1.z, x1, z1);
      Vertex a = center, b = center, c = center;
      a.x = float(x0);
      a.z = float(z0);
      a.s = float(x0 - cx);
      a.w = float(z0 - cz);
      b.x = float(x1);
      b.z = float(z1);
      b.s = float(x1 - cx);
      b.w = float(z1 - cz);
      out.push_back(a);
      out.push_back(b);
      out.push_back(c);
    }
  }
}

// ---- 4-raycast wheel test body (CPU): drives the selected segment path and probes the four wheels vertically ----
struct WheelTestResult {
  bool ok = false;
  int steps = 0;
  double length = 0;
  double maxRoll = 0, maxPitch = 0, maxGrade = 0, maxGradeStep = 0;
  double rollAt = 0, gradeStepAt = 0;
};

inline WheelTestResult wheelTest(const RoadNetwork& net, const std::vector<int>& path, double wheelbase = 2.6,
                                 double track = 1.6, double step = 0.15) {
  WheelTestResult res;
  std::vector<const RoadSegment*> order;
  for (int id : path)
    if (id >= 0 && id < int(net.segs.size())) order.push_back(&net.segs[size_t(id)]);
  if (order.empty()) return res;
  double total = 0;
  for (const RoadSegment* s : order) total += s->length;
  res.length = total;
  auto pointAt = [&](double dist, double& x, double& z, double& tx, double& tz, double& nx, double& nz) {
    double rem = std::clamp(dist, 0.0, total);
    const RoadSegment* s = order.back();
    for (size_t i = 0; i < order.size(); i++) {
      if (rem <= order[i]->length || i + 1 == order.size()) {
        s = order[i];
        break;
      }
      rem -= order[i]->length;
    }
    rem = std::clamp(rem, 0.0, s->length);
    const int n = int(s->sample.size());
    const double fi = std::clamp(rem / s->ds, 0.0, double(n - 1));
    const int i = std::min(int(fi), n - 2);
    const double f = fi - i;
    const Sample& a = s->sample[size_t(i)];
    const Sample& b = s->sample[size_t(i + 1)];
    x = a.x + (b.x - a.x) * f;
    z = a.z + (b.z - a.z) * f;
    nx = a.nx + (b.nx - a.nx) * f;
    nz = a.nz + (b.nz - a.nz) * f;
    const double nl = std::hypot(nx, nz);
    if (nl > 1e-12) {
      nx /= nl;
      nz /= nl;
    }
    tx = nz;
    tz = -nx;
  };
  auto probe = [&](double px, double pz) { return net.finalLocal(px, pz, true); };
  double prevGrade = 0;
  bool havePrev = false;
  res.ok = true;
  const double start = wheelbase * 0.5, end = total - wheelbase * 0.5;
  for (double d = start; d <= end + 1e-9; d += step) {
    double cx = 0, cz = 0, tx = 0, tz = 0, nx = 0, nz = 0;
    pointAt(d, cx, cz, tx, tz, nx, nz);
    const double hb = wheelbase * 0.5, ht = track * 0.5;
    const double hFL = probe(cx + tx * hb + nx * ht, cz + tz * hb + nz * ht);
    const double hFR = probe(cx + tx * hb - nx * ht, cz + tz * hb - nz * ht);
    const double hRL = probe(cx - tx * hb + nx * ht, cz - tz * hb + nz * ht);
    const double hRR = probe(cx - tx * hb - nx * ht, cz - tz * hb - nz * ht);
    const double left = 0.5 * (hFL + hRL), right = 0.5 * (hFR + hRR);
    const double front = 0.5 * (hFL + hFR), rear = 0.5 * (hRL + hRR);
    const double roll = std::atan2(left - right, track);
    const double pitch = std::atan2(front - rear, wheelbase);
    const double grade = (front - rear) / wheelbase;
    res.steps++;
    if (std::fabs(roll) > res.maxRoll) {
      res.maxRoll = std::fabs(roll);
      res.rollAt = d;
    }
    res.maxPitch = std::max(res.maxPitch, std::fabs(pitch));
    res.maxGrade = std::max(res.maxGrade, std::fabs(grade));
    if (havePrev && std::fabs(grade - prevGrade) / step > res.maxGradeStep) {
      res.maxGradeStep = std::fabs(grade - prevGrade) / step;
      res.gradeStepAt = d;
    }
    prevGrade = grade;
    havePrev = true;
  }
  res.ok = res.steps > 10 && res.maxRoll < 0.03 && res.maxPitch <= 0.102 && res.maxGrade <= 0.102 &&
           res.maxGradeStep <= 0.12;
  return res;
}

// ---- drivable vehicle: the four wheel raycasts of wheelTest now act through a spring-damper suspension at each corner ----

constexpr double kGravity = 9.81;
constexpr double kEndStop = 4.0;  // metres before the route end where the driver brings the car to rest

// one step of driver input: throttle and brake in 0..1, steer in -1 (right) .. +1 (left)
struct VehicleInput {
  double throttle = 0, brake = 0, steer = 0;
};

// Wheel order FL, FR, RL, RR. The body has a centre height y, pitch (nose up +) and roll (left side up +) in the chart's
// local frame. Each wheel probes H_final vertically at its plan corner: the probe distance against the rest length gives
// the spring compression, its rate gives the damper force, and the four wheel forces drive heave, pitch and roll. Body
// attitude also reacts to forward acceleration (squat and dive) and to sideways acceleration in a bend.
struct Vehicle {
  double wheelbase = 2.6, track = 1.6, cgHeight = 0.55;
  double mass = 1200, springK = 17000, springC = 1500;
  double restLen = 0.62;                  // body corner height over the ground with the spring uncompressed
  double maxComp = 0.30, maxDroop = 0.08;  // bump stop and wheel droop limits, from rest
  double bumpK = 170000, bumpC = 6000;
  double maxAccel = 6.0, brakeDecel = 9.0, dragK = 0.0012, rollRes = 0.12;
  double maxSteer = 0.50;  // rad at the front wheels, reduced with speed

  double x = 0, z = 0, yaw = 0;  // plan position and heading (forward = cos yaw, sin yaw)
  double s = 0, v = 0;           // route arc length (set by the driver) and forward speed
  double y = 0, yVel = 0, pitch = 0, pitchVel = 0, roll = 0, rollVel = 0;
  double comp[4] = {}, compVel[4] = {}, ground[4] = {};  // compression (negative in droop), rate, probed ground height
  bool contact[4] = {};
  double accel = 0, yawRate = 0, latAccel = 0, grade = 0;

  // steering lock that stays comfortable at speed: full lock at rest, less as the car goes faster
  double steerLimit() const { return maxSteer / (1.0 + 0.006 * v * v); }

  void offsets(double dx[4], double dz[4]) const {
    const double hb = wheelbase * 0.5, ht = track * 0.5;
    dx[0] = hb; dx[1] = hb; dx[2] = -hb; dx[3] = -hb;
    dz[0] = ht; dz[1] = -ht; dz[2] = ht; dz[3] = -ht;
  }

  // plan positions of the four wheel contact points
  void corners(double px[4], double pz[4]) const {
    const double fx = std::cos(yaw), fz = std::sin(yaw), lx = -fz, lz = fx;
    double dx[4], dz[4];
    offsets(dx, dz);
    for (int i = 0; i < 4; i++) {
      px[i] = x + fx * dx[i] + lx * dz[i];
      pz[i] = z + fz * dx[i] + lz * dz[i];
    }
  }

  // put the car on the ground at (px, pz) facing heading: the body lies parallel to the four probed wheel points at sag
  void place(const RoadNetwork& net, double px, double pz, double heading, double speed = 0) {
    x = px;
    z = pz;
    yaw = heading;
    v = speed;
    yVel = pitchVel = rollVel = 0;
    double wx[4], wz[4];
    corners(wx, wz);
    for (int i = 0; i < 4; i++) ground[i] = net.finalLocal(wx[i], wz[i], true);
    const double front = ground[0] + ground[1], rear = ground[2] + ground[3], left = ground[0] + ground[2],
                 right = ground[1] + ground[3];
    grade = (front - rear) / (2 * wheelbase);
    pitch = std::atan2(front - rear, 2 * wheelbase);
    roll = std::atan2(left - right, 2 * track);
    const double sag = mass * kGravity / (4 * springK);
    y = 0.25 * (ground[0] + ground[1] + ground[2] + ground[3]) + restLen - sag;
    for (int i = 0; i < 4; i++) {
      comp[i] = sag;
      compVel[i] = 0;
      contact[i] = true;
    }
    accel = yawRate = latAccel = 0;
  }

  // advance by dt, split into small steps so the springs and dampers stay stable
  void step(const RoadNetwork& net, double dt, const VehicleInput& in) {
    if (!(dt > 0)) return;
    const int n = std::max(1, int(std::ceil(dt * 240.0)));
    const double h = dt / n;
    for (int k = 0; k < n; k++) substep(net, h, in);
  }

  void substep(const RoadNetwork& net, double h, const VehicleInput& in) {
    const double thr = std::clamp(in.throttle, 0.0, 1.0), brk = std::clamp(in.brake, 0.0, 1.0);
    const double steerIn = std::clamp(in.steer, -1.0, 1.0);
    double dx[4], dz[4], wx[4], wz[4];
    offsets(dx, dz);
    corners(wx, wz);
    // raycast each wheel onto H_final, then compression = rest length minus body corner height over that ground
    double force[4];
    for (int i = 0; i < 4; i++) {
      const double prev = comp[i];
      ground[i] = net.finalLocal(wx[i], wz[i], true);
      comp[i] = restLen - (y + pitch * dx[i] + roll * dz[i] - ground[i]);
      compVel[i] = (comp[i] - prev) / h;
      double f = 0;
      contact[i] = comp[i] > -maxDroop;  // beyond droop the wheel hangs free
      if (contact[i]) {
        f = springK * comp[i] + springC * compVel[i];  // in tension the spring pulls the body back down
        if (comp[i] > maxComp) f += bumpK * (comp[i] - maxComp) + bumpC * compVel[i];
      }
      force[i] = f;
    }
    // speed along the heading: throttle, brake, drag and the grade under the wheels
    grade = ((ground[0] + ground[1]) - (ground[2] + ground[3])) / (2 * wheelbase);
    double aDrive = thr * maxAccel - kGravity * grade / std::sqrt(1.0 + grade * grade) - dragK * v * std::fabs(v);
    if (v > 1e-6) aDrive -= rollRes;
    double vNew = v + aDrive * h;
    if (vNew < 0) vNew = 0;
    if (brk > 0) vNew = std::max(0.0, vNew - brk * brakeDecel * h);
    accel = (vNew - v) / h;
    v = vNew;
    // bicycle steering: yaw rate = v * tan(steer) / wheelbase, with less lock at speed
    const double delta = steerIn * steerLimit();
    yawRate = v * std::tan(delta) / wheelbase;
    latAccel = v * yawRate;
    const double mid = yaw + 0.5 * yawRate * h;
    x += v * std::cos(mid) * h;
    z += v * std::sin(mid) * h;
    yaw += yawRate * h;
    // heave, pitch and roll from the four wheel forces, plus squat/dive and body lean in a bend
    const double fFront = 0.5 * (force[0] + force[1]), fRear = 0.5 * (force[2] + force[3]);
    const double fLeft = 0.5 * (force[0] + force[2]), fRight = 0.5 * (force[1] + force[3]);
    const double sumF = force[0] + force[1] + force[2] + force[3];
    const double ip = mass * (wheelbase * wheelbase + 4 * cgHeight * cgHeight) / 12.0;
    const double ir = mass * (track * track + 4 * cgHeight * cgHeight) / 12.0;
    yVel += (sumF / mass - kGravity) * h;
    pitchVel += ((fFront - fRear) * wheelbase + mass * accel * cgHeight) / ip * h;
    rollVel += ((fLeft - fRight) * track + mass * latAccel * cgHeight) / ir * h;
    y += yVel * h;
    pitch = std::clamp(pitch + pitchVel * h, -0.6, 0.6);
    roll = std::clamp(roll + rollVel * h, -0.6, 0.6);
  }
};

// a drive path through the network: segment IDs in travel order, each driven from node0 to node1
struct Route {
  const RoadNetwork* net = nullptr;
  std::vector<const RoadSegment*> seg;
  std::vector<double> cum;  // distance from the route start to the start of each segment; cum.back() is the route length
  double length = 0;

  bool build(const RoadNetwork& n, const std::vector<int>& path) {
    net = &n;
    seg.clear();
    cum.assign(1, 0.0);
    length = 0;
    for (int id : path)
      if (id >= 0 && id < int(n.segs.size()) && n.segs[id].sample.size() >= 2) seg.push_back(&n.segs[id]);
    for (const RoadSegment* s : seg) {
      length += s->length;
      cum.push_back(length);
    }
    return !seg.empty();
  }

  // segment index that owns route distance dist; exact segment boundaries stay on the earlier segment
  size_t indexAt(double dist) const {
    size_t k = 0;
    dist = std::clamp(dist, 0.0, length);
    while (k + 1 < seg.size() && dist > cum[k + 1]) k++;
    return k;
  }

  // point, unit tangent and left normal at route distance dist (clamped to the route ends)
  void pointAt(double dist, double& x, double& z, double& tx, double& tz, double& nx, double& nz) const {
    x = z = tx = tz = nx = nz = 0;
    if (seg.empty()) return;
    const size_t k = indexAt(dist);
    const RoadSegment* s = seg[k];
    const double rem = std::clamp(std::clamp(dist, 0.0, length) - cum[k], 0.0, s->length);
    const int n = int(s->sample.size());
    const double fi = std::clamp(rem / s->ds, 0.0, double(n - 1));
    const int i = std::min(int(fi), n - 2);
    const double f = fi - i;
    const Sample& a = s->sample[size_t(i)];
    const Sample& b = s->sample[size_t(i + 1)];
    x = a.x + (b.x - a.x) * f;
    z = a.z + (b.z - a.z) * f;
    nx = a.nx + (b.nx - a.nx) * f;
    nz = a.nz + (b.nz - a.nz) * f;
    const double nl = std::hypot(nx, nz);
    if (nl > 1e-12) {
      nx /= nl;
      nz /= nl;
    }
    tx = nz;
    tz = -nx;
  }

  // nearest centreline point of the route to (qx, qz): returns the route distance, outDist is the plan distance there
  double nearest(double qx, double qz, double& outDist) const {
    double bestD2 = 1e300, bestS = 0;
    for (size_t k = 0; k < seg.size(); k++) {
      const Query q = seg[k]->nearest(qx, qz);
      if (!q.inside) continue;
      double px = 0, pz = 0, tx = 0, tz = 0, nx = 0, nz = 0;
      pointAt(cum[k] + q.s, px, pz, tx, tz, nx, nz);
      const double d2 = (qx - px) * (qx - px) + (qz - pz) * (qz - pz);
      if (d2 < bestD2) {
        bestD2 = d2;
        bestS = std::clamp(cum[k] + q.s, 0.0, length);
      }
    }
    outDist = bestD2 < 1e299 ? std::sqrt(bestD2) : 1e300;
    return bestS;
  }
};

// pure-pursuit driver: steers toward a point ahead on the route, slows for bends, starts gently and stops at the route end
inline VehicleInput followRoute(const Route& route, Vehicle& car, double cruise = 10.0) {
  VehicleInput in;
  if (route.seg.empty()) return in;
  double offset = 0;
  car.s = route.nearest(car.x, car.z, offset);
  const double look = std::clamp(3.0 + 0.5 * car.v, 3.5, 12.0);  // metres ahead of the car on the route
  double x = 0, z = 0, tx = 0, tz = 0, nx = 0, nz = 0;
  route.pointAt(car.s + look, x, z, tx, tz, nx, nz);
  const double fx = std::cos(car.yaw), fz = std::sin(car.yaw), lx = -fz, lz = fx;
  const double dx = x - car.x, dz = z - car.z;
  const double ahead = dx * fx + dz * fz, left = dx * lx + dz * lz;
  // pure-pursuit curvature kappa = 2 * left / distance^2, so the steering angle is atan(wheelbase * kappa)
  const double dist2 = std::max(1e-6, ahead * ahead + left * left);
  const double steerAngle = std::atan2(2.0 * car.wheelbase * left, dist2);
  const double steerLimit = car.steerLimit();
  in.steer = std::clamp(steerAngle / std::max(1e-6, steerLimit), -1.0, 1.0);
  // planned speed: cruise, limited by the bends ahead and by the stop at the route end
  const double latComfort = 3.2;    // m/s^2 sideways in a bend
  const double brakeComfort = 3.5;  // m/s^2 to slow for a bend or the stop
  double vTarget = cruise;
  // the scan starts a little behind the car, so a bend still limits the speed until the car has driven through it
  for (double d = -3.0; d <= 45.0; d += 3.0) {
    double ax = 0, az = 0, atx = 0, atz = 0, anx = 0, anz = 0, bx = 0, bz = 0, btx = 0, btz = 0, bnx = 0, bnz = 0;
    route.pointAt(car.s + d, ax, az, atx, atz, anx, anz);
    route.pointAt(car.s + d + 4.0, bx, bz, btx, btz, bnx, bnz);
    const double turn = std::fabs(std::atan2(atx * btz - atz * btx, atx * btx + atz * btz));
    if (turn > 1e-4) {  // the tangent turned this much over 4 m: radius = 4 / turn
      const double vBend = std::sqrt(latComfort * 4.0 / turn);
      vTarget = std::min(vTarget, std::sqrt(vBend * vBend + 2.0 * brakeComfort * std::max(0.0, d - 1.0)));
    }
  }
  // while the car is still turning hard, hold the speed to what that steering angle can corner at comfortably
  const double steerNow = std::fabs(in.steer) * steerLimit;
  if (steerNow > 1e-3) vTarget = std::min(vTarget, std::sqrt(latComfort * car.wheelbase / std::tan(steerNow)));
  const double remaining = std::max(0.0, route.length - car.s - kEndStop);
  vTarget = std::min(vTarget, std::sqrt(2.0 * brakeComfort * remaining));
  if (vTarget < 0.05 && car.v < 0.4) {
    in.throttle = 0;
    in.brake = 1;
  } else if (car.v < vTarget - 0.15) {
    in.throttle = std::clamp(0.15 + (vTarget - car.v) * 0.35, 0.0, 1.0);
  } else if (car.v > vTarget + 0.1) {
    in.brake = std::clamp((car.v - vTarget) * 0.8, 0.0, 1.0);
  } else {
    in.throttle = 0.12;
  }
  return in;
}

// ---- lane graph and autonomous vehicles: one signed lane offset per directed segment edge, smooth connectors across the
// junction pad, and a pure-pursuit driver that uses the same four-raycast wheel model as followRoute ----
// junction rules: connectors are tagged yield, stop, signal or merge; a node control applies one rule to every arm
enum ConnectorRule : uint32_t {
  kConnectorNone = 0,
  kConnectorYield = 1u << 0,
  kConnectorStop = 1u << 1,
  kConnectorSignal = 1u << 2,
  kConnectorMerge = 1u << 3,
};

struct NodeControl {
  int node = -1;
  uint32_t rule = kConnectorNone;  // kConnectorStop, kConnectorYield or kConnectorSignal
  double cycle = 30.0, green = 15.0, offset = 0.0;  // signal timing in seconds
};

struct LaneEdge {
  int seg = -1;
  bool forward = true;
  double w = 0;  // signed lateral offset in the segment's own (+left) frame
  uint32_t allowedVehicles = kVehicleAll;
  double speedLimit = 14.0;  // m/s for this lane's road class
  double laneWidth = 3.5;
  int laneIndex = 0;  // 0 is the rightmost lane in the travel direction
  bool ramp = false;
};

struct LaneConnector {
  int fromEdge = -1, toEdge = -1, node = -1;
  std::vector<V2> pts;
  double length = 0;
  uint32_t rule = kConnectorNone;  // kConnectorYield, kConnectorStop, kConnectorSignal, kConnectorMerge
  double speedLimit = 14.0;
};

struct LaneGraph {
  bool rightHand = true;
  std::vector<LaneEdge> edges;
  std::vector<LaneConnector> connectors;
  std::vector<NodeControl> controls;

  void setNodeControl(int node, uint32_t rule, double cycle = 30.0, double green = 15.0, double offset = 0.0) {
    for (NodeControl& c : controls) {
      if (c.node != node) continue;
      c.rule = rule;
      c.cycle = std::max(1.0, cycle);
      c.green = std::clamp(green, 0.0, c.cycle);
      c.offset = offset;
      return;
    }
    NodeControl c;
    c.node = node;
    c.rule = rule;
    c.cycle = std::max(1.0, cycle);
    c.green = std::clamp(green, 0.0, c.cycle);
    c.offset = offset;
    controls.push_back(c);
  }

  const NodeControl* nodeControl(int node) const {
    for (const NodeControl& c : controls)
      if (c.node == node) return &c;
    return nullptr;
  }

  bool build(const RoadNetwork& net, double laneFrac = 0.5, bool rh = true) {
    rightHand = rh;
    edges.clear();
    connectors.clear();
    for (size_t i = 0; i < net.segs.size(); i++) {
      const RoadSegment& sg = net.segs[i];
      if (sg.sample.size() < 2) continue;
      if (!sg.lanes.empty()) {
        // real lane arrays: every lane becomes a directed edge at its own signed lateral offset
        for (const Lane& ln : sg.lanes) edges.push_back({ int(i), ln.dir >= 0, rh ? ln.w : -ln.w });
        continue;
      }
      const double w = std::max(0.5, sg.halfWidth * laneFrac);
      // legacy fallback (no lane array): right-hand traffic keeps right: forward lane on -left, backward on +left
      edges.push_back({ int(i), true, rh ? -w : w });
      edges.push_back({ int(i), false, rh ? w : -w });
    }
    // lane metadata: class speed limit, allowed vehicle classes, width and rank from the right edge of travel
    for (size_t i = 0; i < edges.size(); i++) {
      LaneEdge& e = edges[i];
      const RoadSegment& sg = net.segs[size_t(e.seg)];
      const RoadClassDef cd = roadClassForSegment(sg);
      e.allowedVehicles = cd.allowedVehicles;
      e.speedLimit = cd.speedLimit;
      e.laneWidth = cd.laneWidth;
      const double myRight = e.forward ? -e.w : e.w;  // larger means nearer the right edge of travel
      int rank = 0;
      for (const LaneEdge& o : edges) {
        if (o.seg != e.seg || o.forward != e.forward) continue;
        const double oRight = o.forward ? -o.w : o.w;
        if (oRight > myRight + 1e-9) rank++;
      }
      e.laneIndex = rank;
    }
    auto nodeAt = [&](const LaneEdge& e) { const RoadSegment& sg = net.segs[size_t(e.seg)]; return e.forward ? sg.node1 : sg.node0; };
    auto startNode = [&](const LaneEdge& e) { const RoadSegment& sg = net.segs[size_t(e.seg)]; return e.forward ? sg.node0 : sg.node1; };
    auto travelDir = [&](const LaneEdge& e, bool atEnd) {
      const RoadSegment& sg = net.segs[size_t(e.seg)];
      const int n = int(sg.sample.size());
      V2 d = atEnd ? V2{ sg.sample[size_t(n - 1)].x - sg.sample[size_t(n - 2)].x,
                         sg.sample[size_t(n - 1)].z - sg.sample[size_t(n - 2)].z }
                   : V2{ sg.sample[1].x - sg.sample[0].x, sg.sample[1].z - sg.sample[0].z };
      const double l = len2(d);
      if (l > 1e-12) d = d * (1 / l);
      if (!e.forward) d = d * -1;
      return d;
    };
    auto edgeEndPoint = [&](const LaneEdge& e) {
      const RoadSegment& sg = net.segs[size_t(e.seg)];
      const Sample& sm = e.forward ? sg.sample.back() : sg.sample.front();
      return V2{ sm.x + sm.nx * e.w, sm.z + sm.nz * e.w };
    };
    auto edgeStartPoint = [&](const LaneEdge& e) {
      const RoadSegment& sg = net.segs[size_t(e.seg)];
      const Sample& sm = e.forward ? sg.sample.front() : sg.sample.back();
      return V2{ sm.x + sm.nx * e.w, sm.z + sm.nz * e.w };
    };
    for (size_t fi = 0; fi < edges.size(); fi++) {
      for (size_t ti = 0; ti < edges.size(); ti++) {
        const LaneEdge& a = edges[fi];
        const LaneEdge& b = edges[ti];
        if (nodeAt(a) != startNode(b) || nodeAt(a) < 0) continue;
        const int node = nodeAt(a);
        if (a.seg == b.seg) {  // U-turn only when the node has no other outgoing edge
          bool other = false;
          for (const LaneEdge& e : edges)
            if (startNode(e) == node && e.seg != a.seg) other = true;
          if (other) continue;
        }
        const V2 p0 = edgeEndPoint(a), p3 = edgeStartPoint(b);
        const V2 t0 = travelDir(a, true), t3 = travelDir(b, false);
        const double d = len2(p3 - p0);
        LaneConnector c;
        c.fromEdge = int(fi);
        c.toEdge = int(ti);
        c.node = node;
        c.speedLimit = std::min(a.speedLimit, b.speedLimit);
        if (const NodeControl* ctl = nodeControl(node))
          c.rule |= ctl->rule & (kConnectorYield | kConnectorStop | kConnectorSignal);
        const double turn = cross2(t0, t3);
        if (turn > 0.2 && !(c.rule & kConnectorSignal)) c.rule |= kConnectorYield;  // left turn crosses oncoming flow
        if (a.seg == b.seg) c.rule |= kConnectorYield;  // U-turn
        int fromCount = 0, toCount = 0;
        for (const LaneEdge& e : edges) {
          if (e.seg == a.seg && e.forward == a.forward) fromCount++;
          if (e.seg == b.seg && e.forward == b.forward) toCount++;
        }
        if (toCount < fromCount) c.rule |= kConnectorMerge;  // lane drop or ramp taper
        if (d < 0.05) {
          // coincident lane endpoints (straight continuation or same-offset lane change): keep the lane-level link
          c.pts = { p0, p3 };
          c.length = d;
          connectors.push_back(std::move(c));
          continue;
        }
        const V2 p1 = p0 + t0 * (d / 3.0), p2 = p3 - t3 * (d / 3.0);
        constexpr int STEPS = 10;
        V2 prev = p0;
        c.pts.push_back(p0);
        for (int k = 1; k <= STEPS; k++) {
          const double t = k / double(STEPS), u = 1 - t;
          const V2 p = p0 * (u * u * u) + p1 * (3 * u * u * t) + p2 * (3 * u * t * t) + p3 * (t * t * t);
          c.length += len2(p - prev);
          prev = p;
          c.pts.push_back(p);
        }
        connectors.push_back(std::move(c));
      }
    }
    return !edges.empty();
  }
};

struct LaneSample {
  double x = 0, z = 0, y = 0, tx = 1, tz = 0;
};

// a sampled lane path through edges and connectors, with cumulative length and the arc distance of every junction stop bar
struct LanePath {
  std::vector<LaneSample> samples;
  std::vector<double> cum;
  std::vector<double> stops;
  std::vector<int> edgeOrder;
  double length = 0;
  bool stopAtEnd = true;

  bool empty() const { return samples.size() < 2; }

  bool build(const RoadNetwork& net, const LaneGraph& graph, int startEdge, int maxEdges = 4, int turnBias = 0) {
    samples.clear();
    cum.clear();
    stops.clear();
    edgeOrder.clear();
    length = 0;
    if (startEdge < 0 || startEdge >= int(graph.edges.size()) || maxEdges <= 0) return false;
    auto append = [&](const LaneSample& p) {
      if (!samples.empty()) {
        const LaneSample& q = samples.back();
        length += std::hypot(p.x - q.x, p.z - q.z);
      }
      samples.push_back(p);
      cum.push_back(length);
    };
    auto edgePose = [&](const LaneEdge& e, double dist, LaneSample& out) {
      const RoadSegment& sg = net.segs[size_t(e.seg)];
      const double s = e.forward ? dist : sg.length - dist;
      const double fi = std::clamp(s / sg.ds, 0.0, double(sg.sample.size() - 1));
      const int i = std::min(int(fi), int(sg.sample.size()) - 2);
      const double f = fi - i;
      const Sample& a = sg.sample[size_t(i)];
      const Sample& b = sg.sample[size_t(i + 1)];
      double nx = a.nx + (b.nx - a.nx) * f, nz = a.nz + (b.nz - a.nz) * f;
      const double nl = std::hypot(nx, nz);
      if (nl > 1e-12) { nx /= nl; nz /= nl; }
      double tx = nz, tz = -nx;
      if (!e.forward) { tx = -tx; tz = -tz; }
      const double fx = a.nx + (b.nx - a.nx) * f, fz = a.nz + (b.nz - a.nz) * f;
      out.x = a.x + (b.x - a.x) * f + fx * e.w;
      out.z = a.z + (b.z - a.z) * f + fz * e.w;
      out.y = a.h + (b.h - a.h) * f;
      out.tx = tx;
      out.tz = tz;
    };
    auto startPoint = [&](int edge) {
      const LaneEdge& e = graph.edges[size_t(edge)];
      const RoadSegment& sg = net.segs[size_t(e.seg)];
      const Sample& sm = e.forward ? sg.sample.front() : sg.sample.back();
      return V2{ sm.x + sm.nx * e.w, sm.z + sm.nz * e.w };
    };
    auto endPoint = [&](int edge) {
      const LaneEdge& e = graph.edges[size_t(edge)];
      const RoadSegment& sg = net.segs[size_t(e.seg)];
      const Sample& sm = e.forward ? sg.sample.back() : sg.sample.front();
      return V2{ sm.x + sm.nx * e.w, sm.z + sm.nz * e.w };
    };
    auto endNode = [&](int edge) {
      const LaneEdge& e = graph.edges[size_t(edge)];
      return e.forward ? net.segs[size_t(e.seg)].node1 : net.segs[size_t(e.seg)].node0;
    };
    auto startNode = [&](int edge) {
      const LaneEdge& e = graph.edges[size_t(edge)];
      return e.forward ? net.segs[size_t(e.seg)].node0 : net.segs[size_t(e.seg)].node1;
    };
    auto dirAt = [&](int edge, bool atEnd) {
      const LaneEdge& e = graph.edges[size_t(edge)];
      const RoadSegment& sg = net.segs[size_t(e.seg)];
      const int n = int(sg.sample.size());
      V2 d = atEnd ? V2{ sg.sample[size_t(n - 1)].x - sg.sample[size_t(n - 2)].x,
                         sg.sample[size_t(n - 1)].z - sg.sample[size_t(n - 2)].z }
                   : V2{ sg.sample[1].x - sg.sample[0].x, sg.sample[1].z - sg.sample[0].z };
      const double l = len2(d);
      if (l > 1e-12) d = d * (1 / l);
      if (!e.forward) d = d * -1;
      return d;
    };
    int cur = startEdge;
    for (int step = 0; step < maxEdges; step++) {
      const LaneEdge& e = graph.edges[size_t(cur)];
      const RoadSegment& sg = net.segs[size_t(e.seg)];
      edgeOrder.push_back(cur);
      const int n = std::max(2, int(std::ceil(sg.length / 1.0)));
      for (int k = 0; k <= n; k++) {
        if (step > 0 && k == 0) continue;  // the connector already ends at this edge start
        LaneSample p;
        edgePose(e, sg.length * k / double(n), p);
        append(p);
      }
      // stop bar near the end of this segment (before the junction pad)
      stops.push_back(std::max(0.0, length - 2.0));
      const int node = endNode(cur);
      if (node < 0) break;
      // choose the next outgoing edge
      int best = -1;
      double bestScore = -1e300;
      const V2 tin = dirAt(cur, true);
      for (int cand = 0; cand < int(graph.edges.size()); cand++) {
        if (startNode(cand) != node) continue;
        if (cand == cur) continue;
        if (graph.edges[size_t(cand)].seg == e.seg) continue;
        const V2 tout = dirAt(cand, false);
        const double dp = dot2(tin, tout), cr = cross2(tin, tout);
        // lane-level preference: keep right through straight/right turns and take the inner lane on a left turn
        const LaneEdge& ce = graph.edges[size_t(cand)];
        const double rightness = ce.forward ? -ce.w : ce.w;  // positive = further right in this travel direction
        const double laneBias = cr > 0.25 ? -0.03 : 0.03;
        const double score = dp - double(turnBias) * 0.6 * cr + laneBias * rightness;
        if (score > bestScore) { bestScore = score; best = cand; }
      }
      if (best < 0) break;
      // smooth connector across the pad
      const LaneConnector* conn = nullptr;
      for (const LaneConnector& c : graph.connectors)
        if (c.fromEdge == cur && c.toEdge == best) { conn = &c; break; }
      if (conn != nullptr) {
        const LaneSample& prev = samples.back();
        const double y0 = prev.y, y1 = net.nodes[size_t(node)].h;
        for (size_t k = 1; k < conn->pts.size(); k++) {
          LaneSample p;
          p.x = conn->pts[k].x;
          p.z = conn->pts[k].z;
          p.y = y0 + (y1 - y0) * (double(k) / double(conn->pts.size() - 1));
          p.tx = conn->pts[k].x - conn->pts[k - 1].x;
          p.tz = conn->pts[k].z - conn->pts[k - 1].z;
          const double l = std::hypot(p.tx, p.tz);
          if (l > 1e-12) { p.tx /= l; p.tz /= l; }
          append(p);
        }
      } else {
        // straight patch across the node when the connector is missing
        const V2 p0 = endPoint(cur), p3 = startPoint(best);
        LaneSample p;
        p.x = p3.x; p.z = p3.z; p.y = net.nodes[size_t(node)].h;
        p.tx = tin.x; p.tz = tin.z;
        append(p);
        (void)p0;
      }
      cur = best;
    }
    // the last edge stops before the path end; drop its stop bar there because the end stop already covers it
    while (!stops.empty() && length - stops.back() < kEndStop + 2.5) stops.pop_back();
    return samples.size() >= 2;
  }

  void pointAt(double dist, double& x, double& z, double& tx, double& tz, double& nx, double& nz) const {
    x = z = tx = tz = nx = nz = 0;
    if (samples.size() < 2) return;
    dist = std::clamp(dist, 0.0, length);
    auto it = std::lower_bound(cum.begin(), cum.end(), dist);
    size_t i = size_t(it - cum.begin());
    if (i == 0) i = 0;
    else if (i >= cum.size()) i = cum.size() - 1;
    const size_t j = std::min(i, samples.size() - 2);
    const double seg = std::max(1e-9, cum[j + 1] - cum[j]);
    const double f = std::clamp((dist - cum[j]) / seg, 0.0, 1.0);
    const LaneSample& a = samples[j];
    const LaneSample& b = samples[j + 1];
    x = a.x + (b.x - a.x) * f;
    z = a.z + (b.z - a.z) * f;
    tx = a.tx + (b.tx - a.tx) * f;
    tz = a.tz + (b.tz - a.tz) * f;
    const double l = std::hypot(tx, tz);
    if (l > 1e-12) { tx /= l; tz /= l; }
    nx = -tz;
    nz = tx;
  }

  double nearest(double qx, double qz, double& outDist) const {
    double best = 1e300, bestS = 0;
    for (size_t i = 0; i + 1 < samples.size(); i++) {
      const LaneSample& a = samples[i];
      const LaneSample& b = samples[i + 1];
      const double dx = b.x - a.x, dz = b.z - a.z, l2 = dx * dx + dz * dz;
      const double t = l2 > 1e-12 ? std::clamp(((qx - a.x) * dx + (qz - a.z) * dz) / l2, 0.0, 1.0) : 0.0;
      const double px = a.x + dx * t, pz = a.z + dz * t;
      const double d2 = (qx - px) * (qx - px) + (qz - pz) * (qz - pz);
      if (d2 < best) {
        best = d2;
        bestS = cum[i] + (cum[i + 1] - cum[i]) * t;
      }
    }
    outDist = best < 1e299 ? std::sqrt(best) : 1e300;
    return bestS;
  }
};

// Tier 1 traffic lane follower: advances a headless sandbox vehicle kinematically along a LanePath on the planet
// surface. The lane pose is built in double planet coordinates and stepKinematicAlongLane owns arc length and anchor.
struct RoadVehicleQuery final : sandbox::vehicle::VehicleSurfaceQuery {
  double planetRadius() const override { return planet::R; }
  bool castRay(const sandbox::PlanetAnchor&, const sandbox::vehicle::Vec3&, double,
               sandbox::vehicle::SurfaceHit&) const override {
    return false;
  }
};

struct Tier1LaneFollower {
  const RoadNetwork* net = nullptr;
  LanePath path;
  sandbox::vehicle::Vehicle car;
  RoadVehicleQuery query;
  double s = 0.0;
  double speed = 0.0;
  bool active = false;

  static sandbox::vehicle::LanePose samplePose(double sMeters, void* userData) {
    const Tier1LaneFollower& self = *static_cast<const Tier1LaneFollower*>(userData);
    sandbox::vehicle::LanePose pose;
    if (self.net == nullptr || self.path.empty()) return pose;
    double x = 0, z = 0, tx = 1, tz = 0, nx = 0, nz = 1;
    self.path.pointAt(sMeters, x, z, tx, tz, nx, nz);
    const planet::Chart& chart = self.net->chart;
    const planet::D3 dir = chart.dir(x, z);
    const double h = self.net->finalLocal(x, z, true);
    const double r = planet::R + h;
    pose.pointPlanetM = { dir.x * r, dir.y * r, dir.z * r };
    const planet::D3 tangent = chart.X * tx + chart.Z * tz;
    pose.tangentPlanet = { tangent.x, tangent.y, tangent.z };
    pose.upPlanet = { dir.x, dir.y, dir.z };
    return pose;
  }

  bool bind(const RoadNetwork& roadNet, const LanePath& lanePath, double startS, double speedMps, uint64_t id = 0,
            int body = 0) {
    net = &roadNet;
    path = lanePath;
    active = !path.empty();
    if (!active) return false;
    s = std::clamp(std::isfinite(startS) ? startS : 0.0, 0.0, path.length);
    speed = std::isfinite(speedMps) ? speedMps : 0.0;
    car.reset(sandbox::PlanetAnchor{ 0, 0, 1, 0 }, sandbox::vehicle::Quat{}, id, body);
    sandbox::vehicle::stepKinematicAlongLane(car, query, s, 0.0, 1.0, &Tier1LaneFollower::samplePose, this);
    return true;
  }

  double step(double dt) {
    if (!active || !(dt > 0.0) || !std::isfinite(dt)) return s;
    double callDt = dt;
    const double remaining = std::max(0.0, path.length - s);
    if (std::fabs(speed) * dt > remaining) {
      callDt = std::fabs(speed) > 1e-12 ? remaining / std::fabs(speed) : 0.0;
    }
    if (!(callDt > 0.0)) {
      sandbox::vehicle::stepKinematicAlongLane(car, query, s, 0.0, 1.0, &Tier1LaneFollower::samplePose, this);
      s = std::min(s, path.length);
      return s;
    }
    sandbox::vehicle::stepKinematicAlongLane(car, query, s, speed, callDt, &Tier1LaneFollower::samplePose, this);
    if (s >= path.length - 1e-9) {
      s = path.length;
      speed = 0.0;
      sandbox::vehicle::stepKinematicAlongLane(car, query, s, 0.0, 1.0, &Tier1LaneFollower::samplePose, this);
    }
    return s;
  }
};

// lane driver state: current path distance, next stop bar and remaining stop time
struct LaneDriver {
  double s = 0, wait = 0;
  std::size_t stopIndex = 0;
  bool holding = false;
};

inline VehicleInput driveLane(const LanePath& path, Vehicle& car, LaneDriver& d, double dt, double cruise = 8.0,
                              bool stopBars = true) {
  VehicleInput in;
  if (path.empty()) return in;
  double offset = 0;
  d.s = path.nearest(car.x, car.z, offset);
  if (stopBars && d.stopIndex < path.stops.size()) {
    const double stopAt = path.stops[d.stopIndex];
    if (!d.holding && d.s >= stopAt - 1.5 && d.s <= stopAt + 1.0 && car.v < 0.4) {
      d.holding = true;
      d.wait = 0;
    }
    if (d.holding) {
      d.wait += dt;
      if (d.wait >= 1.2) {
        d.holding = false;
        d.stopIndex++;
      }
    }
  }
  const double look = std::clamp(3.0 + 0.5 * car.v, 3.5, 12.0);
  double x = 0, z = 0, tx = 0, tz = 0, nx = 0, nz = 0;
  path.pointAt(d.s + look, x, z, tx, tz, nx, nz);
  const double fx = std::cos(car.yaw), fz = std::sin(car.yaw), lx = -fz, lz = fx;
  const double dx = x - car.x, dz = z - car.z;
  const double ahead = dx * fx + dz * fz, left = dx * lx + dz * lz;
  const double dist2 = std::max(1e-6, ahead * ahead + left * left);
  const double steerAngle = std::atan2(2.0 * car.wheelbase * left, dist2);
  in.steer = std::clamp(steerAngle / std::max(1e-6, car.steerLimit()), -1.0, 1.0);
  if (d.holding) {
    in.throttle = 0;
    in.brake = 1;
    return in;
  }
  const double latComfort = 3.0, brakeComfort = 3.5;
  double vTarget = cruise;
  for (double dd = -2.0; dd <= 35.0; dd += 3.0) {
    double ax = 0, az = 0, atx = 0, atz = 0, anx = 0, anz = 0, bx = 0, bz = 0, btx = 0, btz = 0, bnx = 0, bnz = 0;
    path.pointAt(d.s + dd, ax, az, atx, atz, anx, anz);
    path.pointAt(d.s + dd + 4.0, bx, bz, btx, btz, bnx, bnz);
    const double turn = std::fabs(std::atan2(atx * btz - atz * btx, atx * btx + atz * btz));
    if (turn > 1e-4) {
      const double vBend = std::sqrt(latComfort * 4.0 / turn);
      vTarget = std::min(vTarget, std::sqrt(vBend * vBend + 2.0 * brakeComfort * std::max(0.0, dd - 1.0)));
    }
  }
  if (stopBars && d.stopIndex < path.stops.size()) {
    const double remStop = path.stops[d.stopIndex] - d.s - 0.3;
    if (remStop > -0.8) vTarget = std::min(vTarget, std::sqrt(2.0 * brakeComfort * std::max(0.0, remStop)));
  }
  const double remaining = std::max(0.0, path.length - d.s - kEndStop);
  vTarget = std::min(vTarget, std::sqrt(2.0 * brakeComfort * remaining));
  const double steerNow = std::fabs(in.steer) * car.steerLimit();
  if (steerNow > 1e-3) vTarget = std::min(vTarget, std::sqrt(latComfort * car.wheelbase / std::tan(steerNow)));
  if (vTarget < 0.05 && car.v < 0.4) {
    in.throttle = 0;
    in.brake = 1;
  } else if (car.v < vTarget - 0.15) {
    in.throttle = std::clamp(0.15 + (vTarget - car.v) * 0.35, 0.0, 1.0);
  } else if (car.v > vTarget + 0.1) {
    in.brake = std::clamp((car.v - vTarget) * 0.8, 0.0, 1.0);
  } else {
    in.throttle = 0.12;
  }
  return in;
}

struct TrafficCar {
  Vehicle car;
  LanePath path;
  LaneDriver driver;
  double cruise = 8.0;
  bool stopBars = true;
  bool active = false;
};

inline bool spawnLaneCar(const RoadNetwork& net, const LaneGraph& graph, int startEdge, TrafficCar& tc,
                         double cruise = 8.0, int maxEdges = 4, int turnBias = 0, bool stopBars = true) {
  tc.cruise = cruise;
  tc.stopBars = stopBars;
  tc.driver = LaneDriver();
  tc.active = tc.path.build(net, graph, startEdge, maxEdges, turnBias);
  if (!tc.active) return false;
  double x = 0, z = 0, tx = 0, tz = 0, nx = 0, nz = 0;
  const double startS = std::min(3.5, std::max(0.0, tc.path.length * 0.25));
  tc.path.pointAt(startS, x, z, tx, tz, nx, nz);
  tc.driver.s = startS;
  tc.car.place(net, x, z, std::atan2(tz, tx), 0.0);
  return true;
}

inline void stepLaneCar(const RoadNetwork& net, TrafficCar& tc, double dt) {
  if (!tc.active || tc.path.empty() || !(dt > 0)) return;
  const VehicleInput in = driveLane(tc.path, tc.car, tc.driver, dt, tc.cruise, tc.stopBars);
  tc.car.step(net, dt, in);
}

struct LaneTestResult {
  bool ok = false, finished = false, stoppedAtBar = false;
  double time = 0, reached = 0, maxOffset = 0, stopSpeed = 0, maxSpeed = 0;
  int frames = 0, edges = 0;
};

inline LaneTestResult laneTest(const RoadNetwork& net, const LaneGraph& graph, int startEdge, double cruise = 8.0,
                               int maxEdges = 4, int turnBias = 0, bool stopBars = true) {
  LaneTestResult res;
  TrafficCar tc;
  if (!spawnLaneCar(net, graph, startEdge, tc, cruise, maxEdges, turnBias, stopBars)) return res;
  res.edges = int(tc.path.edgeOrder.size());
  const double dt = 1.0 / 60.0;
  while (res.time < 140.0) {
    stepLaneCar(net, tc, dt);
    res.time += dt;
    res.frames++;
    double off = 0;
    const double s = tc.path.nearest(tc.car.x, tc.car.z, off);
    res.maxOffset = std::max(res.maxOffset, off);
    res.maxSpeed = std::max(res.maxSpeed, tc.car.v);
    if (stopBars) {
      for (double st : tc.path.stops) {
        if (std::fabs(s - st) < 1.2 && tc.car.v < 0.2) res.stoppedAtBar = true;
      }
      if (tc.driver.stopIndex >= tc.path.stops.size() && tc.path.length - s < kEndStop + 1.5 && tc.car.v < 0.1) break;
    } else if (tc.path.length - s < kEndStop + 1.0 && tc.car.v < 0.1) {
      break;
    }
  }
  res.reached = tc.driver.s;
  res.stopSpeed = tc.car.v;
  res.finished = tc.driver.s >= tc.path.length - kEndStop - 3.0 && tc.car.v < 0.25;
  res.ok = res.finished && res.maxOffset < 1.0 && res.maxSpeed <= cruise + 3.0 && (!stopBars || res.stoppedAtBar);
  return res;
}

// ---- driven test: the car follows the route through followRoute and reports how the suspension, crests and junctions went ----
struct VehicleTestResult {
  bool ok = false, finished = false;
  double length = 0, time = 0, reached = 0, stopSpeed = 0, maxSpeed = 0;
  int frames = 0;
  double airTime = 0, minComp = 0, maxComp = 0, maxCompVel = 0, maxOffset = 0;
  double maxPitch = 0, maxRoll = 0, maxPitchRate = 0, maxRollRate = 0, maxPitchErr = 0;
  double maxLatAccel = 0, maxHeaveAccel = 0;
  double crestS = 0, crestDrop = 0, crestPitch = 0, crestHeave = 0, crestComp = 0;
  double junctionS = 0, junctionTurn = 0, junctionRoll = 0, junctionOffset = 0, junctionPitchErr = 0, junctionHeave = 0,
         junctionAir = 0, stepGap = 0;
};

inline VehicleTestResult vehicleTest(const RoadNetwork& net, const std::vector<int>& path, double cruise = 10.0,
                                     double wheelbase = 2.6, double track = 1.6) {
  VehicleTestResult res;
  Route route;
  if (!route.build(net, path)) return res;
  res.length = route.length;
  Vehicle car;
  car.wheelbase = wheelbase;
  car.track = track;
  const double startS = 3.5;
  double sx = 0, sz = 0, stx = 0, stz = 0, snx = 0, snz = 0;
  route.pointAt(startS, sx, sz, stx, stz, snx, snz);
  car.place(net, sx, sz, std::atan2(stz, stx));
  car.s = startS;
  auto heightAt = [&](double d) {
    double x = 0, z = 0, tx = 0, tz = 0, nx = 0, nz = 0;
    route.pointAt(d, x, z, tx, tz, nx, nz);
    return net.finalLocal(x, z, true);
  };
  // sharpest grade crest: the largest drop of the road grade from before a point to after it
  double bestDrop = 0;
  for (double d = 6.0; d <= route.length - 6.0; d += 0.5) {
    const double gBefore = (heightAt(d - 0.75) - heightAt(d - 1.75));
    const double gAfter = (heightAt(d + 1.75) - heightAt(d + 0.75));
    if (gBefore - gAfter > bestDrop) {
      bestDrop = gBefore - gAfter;
      res.crestS = d;
    }
  }
  res.crestDrop = bestDrop;
  // junction with the largest heading change between consecutive route segments
  double bestTurn = 0;
  for (size_t k = 1; k < route.seg.size(); k++) {
    const double js = route.cum[k];
    double ax = 0, az = 0, atx = 0, atz = 0, anx = 0, anz = 0, bx = 0, bz = 0, btx = 0, btz = 0, bnx = 0, bnz = 0;
    route.pointAt(js - 0.5, ax, az, atx, atz, anx, anz);
    route.pointAt(js + 0.5, bx, bz, btx, btz, bnx, bnz);
    const double turn = std::fabs(std::atan2(atx * btz - atz * btx, atx * btx + atz * btz));
    if (turn > bestTurn) {
      bestTurn = turn;
      res.junctionS = js;
      res.junctionTurn = turn;
    }
    res.stepGap = std::max(res.stepGap, std::fabs(route.seg[k - 1]->sample.back().h - route.seg[k]->sample.front().h));
  }
  const double dt = 1.0 / 60.0;
  double prevYVel = car.yVel, time = 0;
  while (time < 120.0) {
    if (route.length - car.s < kEndStop + 1.0 && car.v < 0.05) break;
    const VehicleInput in = followRoute(route, car, cruise);
    car.step(net, dt, in);
    time += dt;
    res.frames++;
    double offset = 0;
    car.s = route.nearest(car.x, car.z, offset);
    const double heaveAccel = std::fabs(car.yVel - prevYVel) / dt;
    prevYVel = car.yVel;
    const double roadPitch =
        std::atan2((car.ground[0] + car.ground[1]) - (car.ground[2] + car.ground[3]), 2 * car.wheelbase);
    const double pitchErr = std::fabs(car.pitch - roadPitch);
    const bool air = !car.contact[0] || !car.contact[1] || !car.contact[2] || !car.contact[3];
    if (air) res.airTime += dt;
    res.maxSpeed = std::max(res.maxSpeed, car.v);
    res.maxOffset = std::max(res.maxOffset, offset);
    res.maxPitch = std::max(res.maxPitch, std::fabs(car.pitch));
    res.maxRoll = std::max(res.maxRoll, std::fabs(car.roll));
    res.maxPitchRate = std::max(res.maxPitchRate, std::fabs(car.pitchVel));
    res.maxRollRate = std::max(res.maxRollRate, std::fabs(car.rollVel));
    res.maxPitchErr = std::max(res.maxPitchErr, pitchErr);
    res.maxLatAccel = std::max(res.maxLatAccel, std::fabs(car.latAccel));
    res.maxHeaveAccel = std::max(res.maxHeaveAccel, heaveAccel);
    for (int i = 0; i < 4; i++) {
      res.minComp = std::min(res.minComp, car.comp[i]);
      res.maxComp = std::max(res.maxComp, car.comp[i]);
      res.maxCompVel = std::max(res.maxCompVel, std::fabs(car.compVel[i]));
      if (res.crestS > 0 && std::fabs(car.s - res.crestS) <= 8.0) res.crestComp = std::max(res.crestComp, car.comp[i]);
    }
    if (res.crestS > 0 && std::fabs(car.s - res.crestS) <= 8.0) {
      res.crestPitch = std::max(res.crestPitch, pitchErr);
      res.crestHeave = std::max(res.crestHeave, heaveAccel);
    }
    if (res.junctionS > 0 && car.s >= res.junctionS - 8.0 && car.s <= res.junctionS + 12.0) {
      res.junctionRoll = std::max(res.junctionRoll, std::fabs(car.roll));
      res.junctionOffset = std::max(res.junctionOffset, offset);
      res.junctionPitchErr = std::max(res.junctionPitchErr, pitchErr);
      res.junctionHeave = std::max(res.junctionHeave, heaveAccel);
      if (air) res.junctionAir += dt;
    }
  }
  res.time = time;
  res.reached = car.s;
  res.stopSpeed = car.v;
  res.finished = car.s >= route.length - kEndStop - 1.0 && car.v < 0.1;
  res.ok = res.finished && res.airTime == 0 && res.minComp > -car.maxDroop + 1e-4 && res.maxComp < car.maxComp + 0.02 &&
           res.maxCompVel < 2.0 && res.maxRoll < 0.10 && res.maxPitch < 0.20 && res.maxPitchErr < 0.08 &&
           res.maxPitchRate < 1.2 && res.maxRollRate < 1.2 && res.maxOffset < 3.0 && res.maxHeaveAccel < 10.0 &&
           res.stepGap < 1e-6 && res.junctionAir == 0 && res.junctionRoll < 0.10 && res.junctionOffset < 3.0 &&
           (res.crestS <= 0 || (res.crestPitch < 0.08 && res.crestHeave < 10.0));
  return res;
}

// ---- traffic model: coarse routes, lane-level driving, IDM/MOBIL, junction reservations and simulation tiers ----
// The model works on the existing RoadNetwork. A coarse A* route over nodes and segment lengths is planned once and
// cached. A lane route then selects a real lane per segment, using early turn anticipation. Vehicles move in lane
// coordinates (edge, s, lateralW, speed), so no world-space closest-point query is needed every tick.
enum TrafficTier : int { kTierFull = 0, kTierRail = 1, kTierFlow = 2 };

struct VehicleProfile {
  uint32_t vehicleClass = kVehicleCar;  // one of the kVehicle* bit values
  double length = 4.4, width = 1.8, height = 1.5, wheelbase = 2.7;
  double maxSpeed = 45.0;                // m/s
  double maxAccel = 2.8, comfortBrake = 3.0, maxBrake = 6.5;  // m/s^2
  double maxLatAccel = 4.0;              // m/s^2 sideways in a bend
  double minGap = 2.0;                   // m standstill gap
};

inline VehicleProfile trafficVehicleProfile(uint32_t vehicleClass) {
  VehicleProfile p;
  p.vehicleClass = vehicleClass;
  if (vehicleClass & kVehicleTruck) {
    p.length = 9.5; p.width = 2.5; p.height = 3.2; p.wheelbase = 5.5;
    p.maxSpeed = 25.0; p.maxAccel = 1.2; p.comfortBrake = 2.2; p.maxBrake = 4.5;
    p.maxLatAccel = 2.0; p.minGap = 3.0;
  } else if (vehicleClass & kVehicleBus) {
    p.length = 11.5; p.width = 2.55; p.height = 3.1; p.wheelbase = 6.2;
    p.maxSpeed = 27.0; p.maxAccel = 1.3; p.comfortBrake = 2.4; p.maxBrake = 4.8;
    p.maxLatAccel = 2.2; p.minGap = 3.0;
  }
  return p;
}

struct DriverProfile {
  double skill = 0.8;          // 0..1: corner speed and braking margin
  double reaction = 0.9;       // s: latency added to the desired headway
  double familiarity = 0.8;    // 0..1: early lane-change distance, 20 m to 40 m
  double aggressiveness = 0.5; // 0..1: sets headway and speed jitter
  double desiredSpeedFactor = 1.0;  // +-10 percent around the road limit
  double timeHeadway = 1.4;    // s, 1.1 s to 1.8 s
  double politeness = 0.35;    // 0.2 to 0.5
  double minGap = 2.0;         // m standstill gap
};

// deterministic driver traits from a seed: skill, reaction, route familiarity, aggression, headway and speed jitter
inline DriverProfile trafficDriverProfile(uint32_t seed, double baseAggression = 0.5) {
  DriverProfile d;
  uint32_t h = seed * 2654435761u + 12345u;
  auto u01 = [&]() {
    h ^= h << 13; h ^= h >> 17; h ^= h << 5;
    return double(h & 0xFFFFu) / 65535.0;
  };
  d.skill = std::clamp(0.55 + 0.45 * u01(), 0.0, 1.0);
  d.reaction = std::clamp(0.65 + (1.0 - d.skill) * 0.65 + 0.15 * u01(), 0.5, 1.6);
  d.familiarity = std::clamp(0.5 + 0.5 * u01(), 0.0, 1.0);
  d.aggressiveness = std::clamp(baseAggression + (u01() - 0.5) * 0.4, 0.0, 1.0);
  d.desiredSpeedFactor = 0.9 + 0.2 * u01();
  d.timeHeadway = std::clamp(1.8 - d.aggressiveness * 0.7 + (u01() - 0.5) * 0.1, 1.1, 1.8);
  d.politeness = std::clamp(0.2 + 0.3 * u01(), 0.2, 0.5);
  d.minGap = 1.8 + 0.6 * u01();
  return d;
}

struct TrafficProfile {
  VehicleProfile vehicle;
  DriverProfile driver;
};

inline TrafficProfile trafficProfile(uint32_t vehicleClass, uint32_t seed, double baseAggression = 0.5) {
  TrafficProfile p;
  p.vehicle = trafficVehicleProfile(vehicleClass);
  p.driver = trafficDriverProfile(seed, baseAggression);
  return p;
}

struct TrafficWeather {
  double grip = 1.0;         // 1 dry, 0.7 wet or icy; scales braking and cornering
  double speedFactor = 1.0;  // 1 clear, lower in poor weather
};

struct TrafficHazard {
  int seg = -1;
  double s0 = 0, s1 = 0;  // metres along the segment in node0 -> node1 order
  bool blocked = false;   // true closes the segment and forces a reroute
  double speedFactor = 0.35;
};

struct TrafficReservation {
  int connector = -1, agent = -1;
  double entry = 0, exit = 0;  // time interval in seconds
};

struct TrafficFlow {
  int edge = -1;
  int count = 0;
  double meanSpeed = 0, headway = 0;
};

// lane graph helpers
inline int trafficEdgeStartNode(const RoadNetwork& net, const LaneGraph& g, int edge) {
  if (edge < 0 || edge >= int(g.edges.size())) return -1;
  const LaneEdge& e = g.edges[size_t(edge)];
  const RoadSegment& sg = net.segs[size_t(e.seg)];
  return e.forward ? sg.node0 : sg.node1;
}

inline int trafficEdgeEndNode(const RoadNetwork& net, const LaneGraph& g, int edge) {
  if (edge < 0 || edge >= int(g.edges.size())) return -1;
  const LaneEdge& e = g.edges[size_t(edge)];
  const RoadSegment& sg = net.segs[size_t(e.seg)];
  return e.forward ? sg.node1 : sg.node0;
}

inline int trafficEdgeCountOn(const LaneGraph& g, int seg, bool forward) {
  int n = 0;
  for (const LaneEdge& e : g.edges)
    if (e.seg == seg && e.forward == forward) n++;
  return n;
}

inline int trafficEdgeAtRank(const LaneGraph& g, int seg, bool forward, int rank, uint32_t allowed = kVehicleAll) {
  int best = -1, bestDist = 1 << 30;
  for (int i = 0; i < int(g.edges.size()); i++) {
    const LaneEdge& e = g.edges[size_t(i)];
    if (e.seg != seg || e.forward != forward || !(e.allowedVehicles & allowed)) continue;
    const int d = std::abs(e.laneIndex - rank);
    if (d < bestDist) { bestDist = d; best = i; }
  }
  return best;
}

inline int trafficAdjacentEdge(const LaneGraph& g, int edge, int side, uint32_t allowed = kVehicleAll) {
  if (edge < 0 || edge >= int(g.edges.size())) return -1;
  const LaneEdge& e = g.edges[size_t(edge)];
  return trafficEdgeAtRank(g, e.seg, e.forward, e.laneIndex + side, allowed);
}

inline int trafficFindConnector(const LaneGraph& g, int fromEdge, int toEdge) {
  for (int i = 0; i < int(g.connectors.size()); i++)
    if (g.connectors[size_t(i)].fromEdge == fromEdge && g.connectors[size_t(i)].toEdge == toEdge) return i;
  return -1;
}

inline V2 trafficSegStartDir(const RoadSegment& sg, bool forward) {
  const int n = int(sg.sample.size());
  if (n < 2) return { 1, 0 };
  V2 d{ sg.sample[1].x - sg.sample[0].x, sg.sample[1].z - sg.sample[0].z };
  if (!forward) d = d * -1.0;
  const double l = len2(d);
  return l > 1e-12 ? d * (1.0 / l) : V2{ 1, 0 };
}

inline V2 trafficSegEndDir(const RoadSegment& sg, bool forward) {
  const int n = int(sg.sample.size());
  if (n < 2) return { 1, 0 };
  V2 d{ sg.sample[size_t(n - 1)].x - sg.sample[size_t(n - 2)].x,
        sg.sample[size_t(n - 1)].z - sg.sample[size_t(n - 2)].z };
  if (!forward) d = d * -1.0;
  const double l = len2(d);
  return l > 1e-12 ? d * (1.0 / l) : V2{ 1, 0 };
}

struct TrafficPose {
  double x = 0, z = 0, y = 0, tx = 1, tz = 0, nx = 0, nz = 1;
};

inline void trafficEdgePose(const RoadNetwork& net, const LaneGraph& g, int edge, double s, double lateralW,
                            TrafficPose& out) {
  out = TrafficPose();
  if (edge < 0 || edge >= int(g.edges.size())) return;
  const LaneEdge& e = g.edges[size_t(edge)];
  const RoadSegment& sg = net.segs[size_t(e.seg)];
  if (sg.sample.size() < 2) return;
  const double dist = std::clamp(e.forward ? s : sg.length - s, 0.0, sg.length);
  const double fi = std::clamp(dist / sg.ds, 0.0, double(sg.sample.size() - 1));
  const int i = std::min(int(fi), int(sg.sample.size()) - 2);
  const double f = fi - i;
  const Sample& a = sg.sample[size_t(i)];
  const Sample& b = sg.sample[size_t(i + 1)];
  double nx = a.nx + (b.nx - a.nx) * f, nz = a.nz + (b.nz - a.nz) * f;
  const double nl = std::hypot(nx, nz);
  if (nl > 1e-12) { nx /= nl; nz /= nl; }
  double tx = nz, tz = -nx;
  if (!e.forward) { tx = -tx; tz = -tz; }
  out.x = a.x + (b.x - a.x) * f + nx * lateralW;
  out.z = a.z + (b.z - a.z) * f + nz * lateralW;
  out.y = a.h + (b.h - a.h) * f;
  out.tx = tx; out.tz = tz; out.nx = nx; out.nz = nz;
}

inline void trafficConnectorPose(const RoadNetwork& net, const LaneConnector& c, double s, TrafficPose& out) {
  out = TrafficPose();
  if (c.pts.size() < 2) return;
  s = std::clamp(s, 0.0, std::max(1e-6, c.length));
  double acc = 0;
  for (size_t i = 0; i + 1 < c.pts.size(); i++) {
    const V2 a = c.pts[i], b = c.pts[i + 1];
    const double l = len2(b - a);
    if (l < 1e-12) continue;
    if (i + 2 == c.pts.size() || s <= acc + l) {
      const double f = std::clamp((s - acc) / l, 0.0, 1.0);
      out.x = a.x + (b.x - a.x) * f;
      out.z = a.z + (b.z - a.z) * f;
      out.tx = (b.x - a.x) / l;
      out.tz = (b.z - a.z) / l;
      out.nx = -out.tz; out.nz = out.tx;
      out.y = (c.node >= 0 && c.node < int(net.nodes.size())) ? net.nodes[size_t(c.node)].h : 0;
      return;
    }
    acc += l;
  }
}

inline double trafficEdgeCurvature(const RoadNetwork& net, const LaneGraph& g, int edge, double s) {
  if (edge < 0 || edge >= int(g.edges.size())) return 0;
  const RoadSegment& sg = net.segs[size_t(g.edges[size_t(edge)].seg)];
  const double d = 1.5;
  const double a = std::clamp(s - d, 0.0, sg.length), b = std::clamp(s + d, 0.0, sg.length);
  if (b - a < 0.5) return 0;
  TrafficPose pa, pb;
  trafficEdgePose(net, g, edge, a, g.edges[size_t(edge)].w, pa);
  trafficEdgePose(net, g, edge, b, g.edges[size_t(edge)].w, pb);
  const double turn = std::atan2(pa.tx * pb.tz - pa.tz * pb.tx, pa.tx * pb.tx + pa.tz * pb.tz);
  return std::fabs(turn) / std::max(0.5, b - a);
}

inline double trafficConnectorCurvature(const RoadNetwork& net, const LaneConnector& c, double s) {
  if (c.length < 1e-3 || c.pts.size() < 3) return 0;
  const double d = 1.5;
  TrafficPose pa, pb;
  trafficConnectorPose(net, c, std::clamp(s - d, 0.0, c.length), pa);
  trafficConnectorPose(net, c, std::clamp(s + d, 0.0, c.length), pb);
  const double turn = std::atan2(pa.tx * pb.tz - pa.tz * pb.tx, pa.tx * pb.tx + pa.tz * pb.tz);
  return std::fabs(turn) / std::max(0.5, 2.0 * d);
}

// two connector curves cross when any pair of segments crosses strictly inside both
inline bool trafficSegmentCross(V2 a, V2 b, V2 c, V2 d) {
  const double d1 = cross2(b - a, c - a), d2 = cross2(b - a, d - a);
  const double d3 = cross2(d - c, a - c), d4 = cross2(d - c, b - c);
  return ((d1 > 1e-9 && d2 < -1e-9) || (d1 < -1e-9 && d2 > 1e-9)) &&
         ((d3 > 1e-9 && d4 < -1e-9) || (d3 < -1e-9 && d4 > 1e-9));
}

inline bool trafficConnectorsCross(const LaneConnector& a, const LaneConnector& b) {
  if (a.node != b.node || a.pts.size() < 2 || b.pts.size() < 2) return false;
  if (a.fromEdge == b.fromEdge || a.toEdge == b.toEdge) return false;
  for (size_t i = 0; i + 1 < a.pts.size(); i++)
    for (size_t j = 0; j + 1 < b.pts.size(); j++)
      if (trafficSegmentCross(a.pts[i], a.pts[i + 1], b.pts[j], b.pts[j + 1])) return true;
  return false;
}

// two green phases per cycle: east-west approaches then north-south approaches
inline bool trafficSignalGreen(const LaneGraph& g, int node, const V2& travelDir, double time) {
  const NodeControl* c = g.nodeControl(node);
  if (!c || !(c->rule & kConnectorSignal)) return true;
  const double cycle = std::max(1.0, c->cycle), half = cycle * 0.5;
  double phase = std::fmod(time + c->offset, cycle);
  if (phase < 0) phase += cycle;
  const double green = std::clamp(c->green, 0.0, half);
  const bool eastWest = std::fabs(travelDir.x) >= std::fabs(travelDir.z);
  if (eastWest) return phase < green;
  return phase >= half && phase < half + green;
}

// IDM: free-road acceleration minus the interaction with the leader ahead
inline double trafficIdmAccel(double v, double v0, double gap, double dv, const VehicleProfile& veh,
                       const DriverProfile& drv, double grip) {
  v0 = std::max(0.1, v0);
  const double g = std::clamp(grip, 0.2, 1.5);
  const double aMax = std::max(0.1, veh.maxAccel * (0.65 + 0.35 * g));
  const double bComf = std::max(0.2, veh.comfortBrake * g * (0.8 + 0.2 * drv.skill));
  const double T = drv.timeHeadway + drv.reaction * 0.15;
  const double s0 = std::max(0.5, drv.minGap + veh.minGap * 0.25 + v * drv.reaction * 0.15);
  const double freeTerm = 1.0 - std::pow(v / v0, 4.0);
  double inter = 0.0;
  if (gap < 1e8) {
    const double sStar = s0 + v * T + v * dv / (2.0 * std::sqrt(aMax * bComf) + 1e-9);
    const double gg = std::max(0.15, gap);
    inter = (sStar / gg) * (sStar / gg);
  }
  return std::clamp(aMax * (freeTerm - inter), -veh.maxBrake * g, aMax);
}

// coarse macro route: A* over nodes with segment lengths as cost, cached by (start, goal, vehicle class, closures)
struct TrafficCoarseRoute {
  std::vector<int> segs;
  std::vector<char> forward;
  std::vector<int> nodes;
  double length = 0;
  bool valid = false;
};

struct TrafficRouteCache {
  struct Entry { uint64_t key = 0; TrafficCoarseRoute route; };
  std::vector<Entry> entries;
  const TrafficCoarseRoute* find(uint64_t key) const {
    for (const Entry& e : entries)
      if (e.key == key) return &e.route;
    return nullptr;
  }
  void store(uint64_t key, const TrafficCoarseRoute& route) {
    if (entries.size() >= 64) entries.erase(entries.begin());
    entries.push_back({ key, route });
  }
  void clear() { entries.clear(); }
};

inline bool planTrafficRoute(const RoadNetwork& net, int startNode, int goalNode, uint32_t vehicleMask,
                             TrafficCoarseRoute& out, TrafficRouteCache* cache = nullptr,
                             const std::vector<char>* blocked = nullptr) {
  out = TrafficCoarseRoute();
  const int nNodes = int(net.nodes.size());
  if (startNode < 0 || startNode >= nNodes || goalNode < 0 || goalNode >= nNodes) return false;
  uint64_t key = (uint64_t(uint32_t(startNode)) << 40) ^ (uint64_t(uint32_t(goalNode)) << 16) ^ uint64_t(vehicleMask);
  if (blocked) {
    for (size_t i = 0; i < blocked->size(); i++)
      if ((*blocked)[i]) key = (key ^ (uint64_t(i + 1) * 1099511628211ull)) * 1099511628211ull;
  }
  if (cache && !blocked) {
    if (const TrafficCoarseRoute* hit = cache->find(key)) { out = *hit; return out.valid; }
  }
  if (startNode == goalNode) {
    out.valid = true;
    out.nodes.push_back(startNode);
    if (cache) cache->store(key, out);
    return true;
  }
  struct Arc { int to = -1, seg = -1; bool forward = true; double len = 0; };
  std::vector<std::vector<Arc>> outArcs;
  outArcs.resize(size_t(nNodes));
  for (int si = 0; si < int(net.segs.size()); si++) {
    if (blocked && si < int(blocked->size()) && (*blocked)[size_t(si)]) continue;
    const RoadSegment& sg = net.segs[size_t(si)];
    if (sg.sample.size() < 2 || sg.node0 < 0 || sg.node1 < 0) continue;
    const RoadClassDef cd = roadClassForSegment(sg);
    if (!(cd.allowedVehicles & vehicleMask)) continue;
    auto hasLane = [&](int dir) {
      if (sg.lanes.empty()) return true;
      for (const Lane& ln : sg.lanes)
        if ((ln.dir >= 0 ? 1 : -1) == dir) return true;
      return false;
    };
    if (hasLane(1)) outArcs[size_t(sg.node0)].push_back({ sg.node1, si, true, sg.length });
    if (hasLane(-1)) outArcs[size_t(sg.node1)].push_back({ sg.node0, si, false, sg.length });
  }
  const double INF = 1e300;
  std::vector<double> dist(size_t(nNodes), INF), score(size_t(nNodes), INF);
  std::vector<int> prevNode(size_t(nNodes), -1), prevSeg(size_t(nNodes), -1);
  std::vector<char> prevForward(size_t(nNodes), 0), closed(size_t(nNodes), 0);
  auto heuristic = [&](int i) { return len2(net.nodes[size_t(i)].p - net.nodes[size_t(goalNode)].p); };
  dist[size_t(startNode)] = 0;
  score[size_t(startNode)] = heuristic(startNode);
  bool found = false;
  for (int it = 0; it < nNodes; it++) {
    int u = -1;
    double best = INF;
    for (int i = 0; i < nNodes; i++)
      if (!closed[size_t(i)] && score[size_t(i)] < best) { best = score[size_t(i)]; u = i; }
    if (u < 0) break;
    if (u == goalNode) { found = true; break; }
    closed[size_t(u)] = 1;
    for (const Arc& a : outArcs[size_t(u)]) {
      if (closed[size_t(a.to)]) continue;
      const double nd = dist[size_t(u)] + a.len;
      if (nd + 1e-9 < dist[size_t(a.to)]) {
        dist[size_t(a.to)] = nd;
        score[size_t(a.to)] = nd + heuristic(a.to);
        prevNode[size_t(a.to)] = u;
        prevSeg[size_t(a.to)] = a.seg;
        prevForward[size_t(a.to)] = a.forward ? 1 : 0;
      }
    }
  }
  if (!found) return false;
  std::vector<int> revNodes, revSegs;
  std::vector<char> revForward;
  int cur = goalNode;
  revNodes.push_back(cur);
  while (cur != startNode && prevNode[size_t(cur)] >= 0) {
    revSegs.push_back(prevSeg[size_t(cur)]);
    revForward.push_back(prevForward[size_t(cur)]);
    cur = prevNode[size_t(cur)];
    revNodes.push_back(cur);
  }
  if (cur != startNode) return false;
  std::reverse(revNodes.begin(), revNodes.end());
  std::reverse(revSegs.begin(), revSegs.end());
  std::reverse(revForward.begin(), revForward.end());
  out.nodes = revNodes;
  out.segs = revSegs;
  out.forward = revForward;
  for (size_t k = 0; k < out.segs.size(); k++) out.length += net.segs[size_t(out.segs[k])].length;
  out.valid = true;
  if (cache) cache->store(key, out);
  return true;
}

// fine lane route: choose one real lane per coarse segment, with a rightmost lane for turns and endpoint continuity
struct TrafficLaneRoute {
  std::vector<int> edges;       // lane edge for each coarse segment
  std::vector<int> connectors;  // connector between edge k and edge k + 1
  double length = 0;
  bool valid = false;
};

inline bool buildTrafficLaneRoute(const RoadNetwork& net, const LaneGraph& graph, const TrafficCoarseRoute& coarse,
                                  uint32_t vehicleMask, TrafficLaneRoute& out, int firstEdge = -1) {
  out = TrafficLaneRoute();
  if (!coarse.valid || coarse.segs.size() != coarse.forward.size() || coarse.segs.empty()) return false;
  int prevEdge = -1;
  for (size_t k = 0; k < coarse.segs.size(); k++) {
    const int seg = coarse.segs[k];
    const bool forward = coarse.forward[k] != 0;
    if (seg < 0 || seg >= int(net.segs.size())) return false;
    int maxRank = 0;
    bool any = false;
    for (const LaneEdge& e : graph.edges) {
      if (e.seg != seg || e.forward != forward || !(e.allowedVehicles & vehicleMask)) continue;
      maxRank = std::max(maxRank, e.laneIndex);
      any = true;
    }
    if (!any) return false;
    int desiredRank = 0;
    if (k + 1 < coarse.segs.size()) {
      const RoadSegment& cur = net.segs[size_t(seg)];
      const RoadSegment& nxt = net.segs[size_t(coarse.segs[k + 1])];
      const V2 tin = trafficSegEndDir(cur, forward), tout = trafficSegStartDir(nxt, coarse.forward[k + 1] != 0);
      const double cr = cross2(tin, tout), dp = dot2(tin, tout);
      desiredRank = (cr > 0.25 && dp > -0.6) ? maxRank : 0;
    }
    int chosen = -1, bestScore = 1 << 30;
    if (k == 0 && firstEdge >= 0 && firstEdge < int(graph.edges.size())) {
      const LaneEdge& fe = graph.edges[size_t(firstEdge)];
      if (fe.seg == seg && fe.forward == forward && (fe.allowedVehicles & vehicleMask)) chosen = firstEdge;
    }
    if (chosen < 0) {
      for (int ei = 0; ei < int(graph.edges.size()); ei++) {
        const LaneEdge& e = graph.edges[size_t(ei)];
        if (e.seg != seg || e.forward != forward || !(e.allowedVehicles & vehicleMask)) continue;
        if (k > 0 && prevEdge >= 0 && trafficFindConnector(graph, prevEdge, ei) < 0) continue;
        const int score = std::abs(e.laneIndex - desiredRank) * 4 + (k > 0 && desiredRank == 0 ? e.laneIndex : 0);
        if (score < bestScore) { bestScore = score; chosen = ei; }
      }
    }
    if (chosen < 0) return false;
    if (prevEdge >= 0) {
      const int ci = trafficFindConnector(graph, prevEdge, chosen);
      if (ci < 0) return false;
      out.connectors.push_back(ci);
    }
    out.edges.push_back(chosen);
    out.length += net.segs[size_t(seg)].length;
    prevEdge = chosen;
  }
  out.valid = true;
  return true;
}

struct TrafficGap {
  int agent = -1;  // agent id, -1 when the lane is clear
  double gap = 1e9, dv = 0;  // bumper gap in metres and closing speed (me minus other)
};

struct TrafficAgent {
  int id = -1;
  bool active = false, finished = false;
  TrafficProfile profile;
  TrafficCoarseRoute route;
  TrafficLaneRoute laneRoute;
  int routeIndex = 0;  // current coarse segment index
  int edge = -1, fromEdge = -1;  // current lane edge and source lane during a lane change
  double s = 0, w = 0;  // metres along the current segment and current lateral offset
  double speed = 0, accel = 0, desiredSpeed = 0;
  bool changing = false;
  double wFrom = 0, wTo = 0, changeT = 0, changeDuration = 3.2, changeCooldown = 0;
  int connector = -1;  // active junction connector, -1 while on a segment
  double connS = 0;
  double stopTimer = 0;
  int reservedConnector = -1;
  double reservedEntry = 0, reservedExit = 0;
  double rerouteCooldown = 0;
  TrafficTier tier = kTierFull;
  double distance = 0;
  bool forcedFull = false;
  double x = 0, z = 0, y = 0, yaw = 0;
  double waitTime = 0, travelTime = 0;
  int laneChanges = 0, reroutes = 0;
  int goalNode = -1;
  Tier1LaneFollower railFollower;  // Tier 1 rail pose, advanced by stepKinematicAlongLane
  int railBoundEdge = -2, railBoundConnector = -2, railBoundRoute = -2;
};

// Complete headless traffic world over a RoadNetwork. It owns the lane graph, agents, junction reservations, flow macro
// counts per edge, weather, hazards and the camera bubble for the three simulation tiers.
struct TrafficWorld {
  const RoadNetwork* net = nullptr;
  LaneGraph graph;
  std::vector<TrafficAgent> agents;
  std::vector<TrafficReservation> reservations;
  std::vector<TrafficFlow> flow;
  std::vector<uint8_t> conflicts;  // connector conflict matrix
  std::vector<TrafficHazard> hazards;
  TrafficWeather weather;
  TrafficRouteCache cache;
  double time = 0, railAcc = 0, flowAcc = 0;
  int nextId = 1;
  double bubbleFull = 120, bubbleRail = 800, bubbleExit = 900;
  double railRate = 20, flowRate = 1.5;
  bool hasCamera = false;
  double cameraX = 0, cameraZ = 0;
  int flowGoalNode = -1;

  void clear() {
    net = nullptr;
    agents.clear(); reservations.clear(); flow.clear(); conflicts.clear(); hazards.clear();
    graph.edges.clear(); graph.connectors.clear(); graph.controls.clear();
    cache.clear();
    time = railAcc = flowAcc = 0;
    nextId = 1;
    hasCamera = false; cameraX = cameraZ = 0;
    flowGoalNode = -1;
  }

  void setCamera(double x, double z) {
    hasCamera = true;
    cameraX = x; cameraZ = z;
  }

  void clearCamera() { hasCamera = false; }

  bool build(const RoadNetwork& n, double laneFrac = 0.5, bool rh = true) {
    net = &n;
    agents.clear(); reservations.clear(); flow.clear(); conflicts.clear(); cache.clear();
    if (!graph.build(n, laneFrac, rh)) return false;
    flow.resize(graph.edges.size());
    for (size_t i = 0; i < graph.edges.size(); i++) {
      flow[i].edge = int(i);
      flow[i].meanSpeed = graph.edges[i].speedLimit * weather.speedFactor;
    }
    const int C = int(graph.connectors.size());
    conflicts.assign(size_t(C) * size_t(C), 0);
    for (int i = 0; i < C; i++)
      for (int j = i + 1; j < C; j++)
        if (trafficConnectorsCross(graph.connectors[size_t(i)], graph.connectors[size_t(j)])) {
          conflicts[size_t(i) * size_t(C) + size_t(j)] = 1;
          conflicts[size_t(j) * size_t(C) + size_t(i)] = 1;
        }
    return true;
  }

  void seedFlow(int edge, int count, double meanSpeed = 0.0) {
    if (edge < 0 || edge >= int(flow.size())) return;
    flow[size_t(edge)].count = std::max(0, count);
    flow[size_t(edge)].meanSpeed = meanSpeed > 0 ? meanSpeed : graph.edges[size_t(edge)].speedLimit * weather.speedFactor;
  }

  void addHazard(const TrafficHazard& h) {
    if (h.seg < 0 || h.seg >= int(net ? net->segs.size() : 0)) return;
    hazards.push_back(h);
  }

  void clearHazards() { hazards.clear(); }

  std::vector<char> blockedVector() const {
    std::vector<char> blocked;
    if (!net) return blocked;
    blocked.assign(net->segs.size(), 0);
    for (const TrafficHazard& h : hazards)
      if (h.blocked && h.seg >= 0 && h.seg < int(blocked.size())) blocked[size_t(h.seg)] = 1;
    return blocked;
  }

  double edgeLength(int edge) const {
    if (!net || edge < 0 || edge >= int(graph.edges.size())) return 0;
    return net->segs[size_t(graph.edges[size_t(edge)].seg)].length;
  }

  void updatePose(TrafficAgent& a) const {
    if (!net) return;
    TrafficPose p;
    if (a.connector >= 0 && a.connector < int(graph.connectors.size()))
      trafficConnectorPose(*net, graph.connectors[size_t(a.connector)], a.connS, p);
    else
      trafficEdgePose(*net, graph, a.edge, a.s, a.w, p);
    a.x = p.x; a.z = p.z; a.y = p.y;
    a.yaw = std::atan2(p.tz, p.tx);
  }

  bool buildRailPath(const TrafficAgent& a, LanePath& path) const {
    path = LanePath();
    if (!net) return false;
    if (a.connector >= 0) {
      if (a.connector >= int(graph.connectors.size())) return false;
      const LaneConnector& c = graph.connectors[size_t(a.connector)];
      if (c.pts.size() < 2) return false;
      double length = 0.0;
      for (size_t i = 0; i < c.pts.size(); i++) {
        LaneSample s;
        s.x = c.pts[i].x;
        s.z = c.pts[i].z;
        if (i > 0) length += std::hypot(c.pts[i].x - c.pts[i - 1].x, c.pts[i].z - c.pts[i - 1].z);
        const size_t j = i + 1 < c.pts.size() ? i + 1 : i, k = i + 1 < c.pts.size() ? i : i - 1;
        double dx = c.pts[j].x - c.pts[k].x, dz = c.pts[j].z - c.pts[k].z, l = std::hypot(dx, dz);
        if (l > 1e-12) { dx /= l; dz /= l; } else { dx = 1.0; dz = 0.0; }
        s.tx = dx;
        s.tz = dz;
        s.y = (c.node >= 0 && c.node < int(net->nodes.size())) ? net->nodes[size_t(c.node)].h : 0.0;
        path.samples.push_back(s);
        path.cum.push_back(length);
      }
      path.length = length;
      path.stopAtEnd = false;
      return !path.empty();
    }
    if (a.edge < 0 || a.edge >= int(graph.edges.size())) return false;
    return path.build(*net, graph, a.edge, 1, 0);
  }

  bool advanceRailFollower(TrafficAgent& a, double dt, double targetS) {
    if (!net || !(dt > 0.0)) return false;
    if (!a.railFollower.active || a.railBoundEdge != a.edge || a.railBoundConnector != a.connector ||
        a.railBoundRoute != a.routeIndex) {
      LanePath path;
      if (!buildRailPath(a, path)) return false;
      const double start = a.connector >= 0 ? a.connS : a.s;
      if (!a.railFollower.bind(*net, path, start, 0.0, uint64_t(a.id), 0)) return false;
      a.railBoundEdge = a.edge;
      a.railBoundConnector = a.connector;
      a.railBoundRoute = a.routeIndex;
    }
    const double start = a.connector >= 0 ? a.connS : a.s;
    const double pathLen = a.railFollower.path.length;
    a.railFollower.s = std::clamp(start, 0.0, pathLen);
    const double ds = std::max(0.0, std::min(targetS, pathLen) - a.railFollower.s);
    a.railFollower.speed = ds / dt;
    a.railFollower.step(dt);
    return true;
  }

  void updateRailPose(TrafficAgent& a) const {
    if (!net || !a.railFollower.active || a.railFollower.path.empty()) {
      updatePose(a);
      return;
    }
    const sandbox::PlanetAnchor& an = a.railFollower.car.state().anchor;
    const planet::D3 dir = planet::unit({ an.nx, an.ny, an.nz });
    double lx = 0, lz = 0;
    net->chart.at(dir, lx, lz);
    double x = 0, z = 0, tx = 1, tz = 0, nx = 0, nz = 1;
    a.railFollower.path.pointAt(a.railFollower.s, x, z, tx, tz, nx, nz);
    a.x = lx;
    a.z = lz;
    a.y = an.height;
    a.yaw = std::atan2(tz, tx);
  }

  const TrafficAgent* findAgent(int id) const {
    for (const TrafficAgent& a : agents)
      if (a.active && a.id == id) return &a;
    return nullptr;
  }

  // free-road speed limit for a lane position: road class, weather, driver speed jitter, curve cornering cap and hazards
  double v0For(const TrafficAgent& a, int edge, double s, double speed) const {
    (void)speed;
    if (!net || edge < 0 || edge >= int(graph.edges.size())) return 1.0;
    const LaneEdge& e = graph.edges[size_t(edge)];
    const RoadSegment& sg = net->segs[size_t(e.seg)];
    double v0 = std::min({ a.profile.vehicle.maxSpeed, e.speedLimit * weather.speedFactor,
                           a.profile.vehicle.maxSpeed * a.profile.driver.desiredSpeedFactor });
    v0 = std::max(1.0, v0);
    const double grip = std::clamp(weather.grip, 0.2, 1.5);
    const double aLat = a.profile.vehicle.maxLatAccel * (0.75 + 0.25 * a.profile.driver.skill) * grip;
    const double bComf = std::max(0.3, a.profile.vehicle.comfortBrake * grip * (0.8 + 0.2 * a.profile.driver.skill));
    for (const TrafficHazard& h : hazards) {
      if (h.seg != e.seg) continue;
      if (!h.blocked && s >= h.s0 - 30.0 && s <= h.s1 + 10.0)
        v0 = std::min(v0, e.speedLimit * weather.speedFactor * std::clamp(h.speedFactor, 0.1, 1.0));
    }
    for (double dd = -2.0; dd <= 40.0; dd += 3.0) {
      const double q = s + dd;
      if (q < 0 || q > sg.length) continue;
      const double kappa = trafficEdgeCurvature(*net, graph, edge, q);
      if (kappa > 1e-4) {
        const double vc = std::sqrt(aLat / std::max(kappa, 1e-6));
        const double cap = std::sqrt(vc * vc + 2.0 * bComf * std::max(0.0, dd - 1.0));
        v0 = std::min(v0, cap);
      }
    }
    const double kNow = trafficEdgeCurvature(*net, graph, edge, s);
    if (kNow > 1e-4) v0 = std::min(v0, std::sqrt(aLat / kNow));
    return std::max(0.5, v0);
  }

  double connectorSpeed(const TrafficAgent& a, int ci, double s) const {
    if (!net || ci < 0 || ci >= int(graph.connectors.size())) return 1.0;
    const LaneConnector& c = graph.connectors[size_t(ci)];
    double v0 = std::min({ a.profile.vehicle.maxSpeed, c.speedLimit * weather.speedFactor,
                           a.profile.vehicle.maxSpeed * a.profile.driver.desiredSpeedFactor });
    const double grip = std::clamp(weather.grip, 0.2, 1.5);
    const double aLat = a.profile.vehicle.maxLatAccel * (0.75 + 0.25 * a.profile.driver.skill) * grip;
    const double kappa = trafficConnectorCurvature(*net, c, s);
    if (kappa > 1e-4) v0 = std::min(v0, std::sqrt(aLat / kappa));
    return std::max(0.8, v0);
  }

  // nearest leader or follower registered on a lane edge; a car mid-change is registered on both lanes
  TrafficGap scanEdgeGap(int edge, double refS, const TrafficAgent& me, double offset, bool ahead) const {
    TrafficGap best;
    if (!net || edge < 0 || edge >= int(graph.edges.size())) return best;
    const double myLen = me.profile.vehicle.length;
    for (const TrafficAgent& o : agents) {
      if (!o.active || o.id == me.id) continue;
      if (o.edge != edge && o.fromEdge != edge) continue;
      const double otherS = o.s;
      if (ahead) {
        if (otherS <= refS + 0.05) continue;
        const double gap = offset + otherS - refS - 0.5 * (myLen + o.profile.vehicle.length);
        if (gap < best.gap) {
          best.agent = o.id; best.gap = gap; best.dv = me.speed - o.speed;
        }
      } else {
        if (otherS >= refS - 0.05) continue;
        const double gap = refS - otherS - 0.5 * (myLen + o.profile.vehicle.length);
        if (gap < best.gap) {
          best.agent = o.id; best.gap = gap; best.dv = o.speed - me.speed;
        }
      }
    }
    return best;
  }

  TrafficGap leaderFor(const TrafficAgent& a) const {
    TrafficGap best;
    if (!net || !a.active) return best;
    if (a.connector >= 0) {
      const LaneConnector& c = graph.connectors[size_t(a.connector)];
      for (const TrafficAgent& o : agents) {
        if (!o.active || o.id == a.id || o.connector != a.connector) continue;
        if (o.connS <= a.connS + 0.05) continue;
        const double gap = o.connS - a.connS - 0.5 * (a.profile.vehicle.length + o.profile.vehicle.length);
        if (gap < best.gap) {
          best.agent = o.id; best.gap = gap; best.dv = a.speed - o.speed;
        }
      }
      (void)c;
      return best;
    }
    if (a.edge < 0 || a.edge >= int(graph.edges.size())) return best;
    best = scanEdgeGap(a.edge, a.s, a, 0.0, true);
    if (a.routeIndex + 1 < int(a.laneRoute.edges.size())) {
      const int nextEdge = a.laneRoute.edges[size_t(a.routeIndex + 1)];
      const int ci = trafficFindConnector(graph, a.edge, nextEdge);
      const double clen = ci >= 0 ? graph.connectors[size_t(ci)].length : 0.0;
      const double offset = std::max(0.0, edgeLength(a.edge) - a.s) + clen;
      const TrafficGap ng = scanEdgeGap(nextEdge, 0.0, a, offset, true);
      if (ng.agent >= 0 && ng.gap < best.gap) best = ng;
    }
    return best;
  }

  void releaseReservation(TrafficAgent& a) {
    if (a.reservedConnector < 0) return;
    for (size_t i = 0; i < reservations.size();) {
      if (reservations[i].agent == a.id && reservations[i].connector == a.reservedConnector)
        reservations.erase(reservations.begin() + ptrdiff_t(i));
      else
        i++;
    }
    a.reservedConnector = -1;
    a.reservedEntry = a.reservedExit = 0;
  }

  // reserve a time slot on the next connector; conflicts are checked against intersecting connectors at the same node
  bool tryReserve(TrafficAgent& a, int connIdx, double distLine) {
    if (connIdx < 0 || connIdx >= int(graph.connectors.size())) return false;
    if (a.reservedConnector == connIdx) return true;
    const LaneConnector& c = graph.connectors[size_t(connIdx)];
    const uint32_t rule = c.rule;
    if ((rule & kConnectorStop) && a.stopTimer < 1.2) return false;
    if (rule & kConnectorSignal) {
      if (a.edge < 0 || a.edge >= int(graph.edges.size())) return false;
      const LaneEdge& e = graph.edges[size_t(a.edge)];
      const V2 dir = trafficSegEndDir(net->segs[size_t(e.seg)], e.forward);
      if (!trafficSignalGreen(graph, c.node, dir, time)) return false;
    }
    const double v = std::max(a.speed, 4.0);
    const double entry = time + std::max(0.0, distLine) / v + 0.3;
    const double exit = entry + std::max(c.length, 1.0) / v + 0.8;
    const int C = int(graph.connectors.size());
    for (const TrafficReservation& r : reservations) {
      if (r.agent == a.id || r.connector < 0 || r.connector >= C) continue;
      const bool conflict = r.connector == connIdx || conflicts[size_t(connIdx) * size_t(C) + size_t(r.connector)] != 0;
      if (!conflict) continue;
      if (entry < r.exit - 0.05 && exit > r.entry + 0.05) return false;
    }
    releaseReservation(a);
    TrafficReservation nr;
    nr.connector = connIdx; nr.agent = a.id; nr.entry = entry; nr.exit = exit;
    reservations.push_back(nr);
    a.reservedConnector = connIdx;
    a.reservedEntry = entry; a.reservedExit = exit;
    return true;
  }

  // rebuild the remaining macro and lane route when a later segment becomes blocked
  void maybeReroute(TrafficAgent& a) {
    if (!net || a.rerouteCooldown > 0 || a.routeIndex + 1 >= int(a.route.segs.size())) return;
    bool blockedAhead = false;
    for (size_t k = size_t(a.routeIndex + 1); k < a.route.segs.size(); k++)
      for (const TrafficHazard& h : hazards)
        if (h.blocked && h.seg == a.route.segs[k]) blockedAhead = true;
    if (!blockedAhead) return;
    const int curEdge = a.edge;
    const int curSeg = graph.edges[size_t(curEdge)].seg;
    const bool curForward = graph.edges[size_t(curEdge)].forward;
    const int endNode = trafficEdgeEndNode(*net, graph, curEdge);
    if (endNode < 0) return;
    std::vector<char> blocked = blockedVector();
    TrafficCoarseRoute rest;
    const uint32_t mask = a.profile.vehicle.vehicleClass;
    const bool ok = a.goalNode >= 0 &&
                    planTrafficRoute(*net, endNode, a.goalNode, mask, rest, &cache, &blocked) &&
                    !rest.segs.empty();
    TrafficCoarseRoute combined;
    combined.valid = true;
    combined.segs.push_back(curSeg);
    combined.forward.push_back(curForward ? 1 : 0);
    combined.length = net->segs[size_t(curSeg)].length;
    combined.nodes.push_back(trafficEdgeStartNode(*net, graph, curEdge));
    combined.nodes.push_back(endNode);
    if (ok) {
      for (size_t k = 0; k < rest.segs.size(); k++) {
        combined.segs.push_back(rest.segs[k]);
        combined.forward.push_back(rest.forward[k]);
        combined.length += net->segs[size_t(rest.segs[k])].length;
      }
      for (size_t k = 1; k < rest.nodes.size(); k++) combined.nodes.push_back(rest.nodes[k]);
    }
    TrafficLaneRoute lr;
    if (buildTrafficLaneRoute(*net, graph, combined, mask, lr, curEdge)) {
      releaseReservation(a);
      a.route = combined;
      a.laneRoute = lr;
      a.routeIndex = 0;
      a.stopTimer = 0;
      a.rerouteCooldown = 2.0;
      a.reroutes++;
    }
  }

  // MOBIL lane change with a safety gate, early turn anticipation and truck/bus outer-lane rules
  void maybeLaneChange(TrafficAgent& a, double dt) {
    (void)dt;
    if (!net || a.changing || a.changeCooldown > 0 || a.edge < 0 || a.edge >= int(graph.edges.size())) return;
    if (a.connector >= 0) return;
    const int edge = a.edge;
    const LaneEdge& cur = graph.edges[size_t(edge)];
    const RoadSegment& sg = net->segs[size_t(cur.seg)];
    const uint32_t mask = a.profile.vehicle.vehicleClass;
    const RoadClassDef cd = roadClassForSegment(sg);
    int maxRank = 0;
    for (const LaneEdge& e : graph.edges)
      if (e.seg == cur.seg && e.forward == cur.forward && (e.allowedVehicles & mask))
        maxRank = std::max(maxRank, e.laneIndex);
    const int rank = cur.laneIndex;
    int desiredRank = rank;
    bool turnForced = false;
    const double distToEnd = std::max(0.0, sg.length - a.s);
    bool laneDrop = false;
    if (a.routeIndex + 1 < int(a.route.segs.size()) && a.routeIndex + 1 < int(a.laneRoute.edges.size())) {
      const int nextSeg = a.route.segs[size_t(a.routeIndex + 1)];
      const bool nextForward = a.route.forward[size_t(a.routeIndex + 1)] != 0;
      int nextMaxRank = 0;
      bool nextHasLane = false;
      for (const LaneEdge& e : graph.edges) {
        if (e.seg != nextSeg || e.forward != nextForward || !(e.allowedVehicles & mask)) continue;
        nextMaxRank = std::max(nextMaxRank, e.laneIndex);
        nextHasLane = true;
      }
      // lane drop or ramp taper: merge 150 m to 250 m before the taper end
      if (nextHasLane && rank > nextMaxRank && distToEnd <= 150.0 + 100.0 * a.profile.driver.familiarity) {
        desiredRank = nextMaxRank;
        turnForced = true;
        laneDrop = true;
      }
      const double anticipation = 18.0 + 22.0 * a.profile.driver.familiarity;  // 20 m to 40 m early
      if (!laneDrop && distToEnd <= anticipation) {
        const RoadSegment& nxt = net->segs[size_t(nextSeg)];
        const V2 tin = trafficSegEndDir(sg, cur.forward);
        const V2 tout = trafficSegStartDir(nxt, nextForward);
        const double cr = cross2(tin, tout), dp = dot2(tin, tout);
        if (cr > 0.25 && dp > -0.6) { desiredRank = maxRank; turnForced = true; }
        else if (cr < -0.25 && dp > -0.6) { desiredRank = 0; turnForced = true; }
      }
    }
    const bool heavy = (mask & (kVehicleTruck | kVehicleBus)) != 0;
    const TrafficGap lead = leaderFor(a);
    const double v0 = v0For(a, edge, a.s, a.speed);
    const TrafficAgent* leadA = lead.agent >= 0 ? findAgent(lead.agent) : nullptr;
    bool wantsOvertake = leadA != nullptr && lead.gap < 30.0 && leadA->speed < v0 - 1.0 && cd.overtake;
    if (wantsOvertake && rank + 1 > maxRank) wantsOvertake = false;
    if (wantsOvertake) {
      if (desiredRank == rank) desiredRank = std::min(maxRank, rank + 1);
    }
    if (heavy && !wantsOvertake && !turnForced && rank > 0) desiredRank = 0;  // return to the outer lane
    if (heavy && wantsOvertake && !turnForced && desiredRank == rank && rank == 0) desiredRank = std::min(maxRank, 1);
    if (heavy && !wantsOvertake && !turnForced && desiredRank > 0) desiredRank = 0;
    if (desiredRank == rank || desiredRank < 0 || desiredRank > maxRank) return;
    if (wantsOvertake && desiredRank < rank) return;  // overtake on the left only
    const int stepRank = desiredRank > rank ? rank + 1 : rank - 1;
    const int cand = trafficEdgeAtRank(graph, cur.seg, cur.forward, stepRank, mask);
    if (cand < 0 || cand == edge) return;
    if (!(graph.edges[size_t(cand)].allowedVehicles & mask)) return;
    if (!cd.overtake && !turnForced && desiredRank > rank) return;
    const double grip = std::clamp(weather.grip, 0.2, 1.5);
    const VehicleProfile& veh = a.profile.vehicle;
    const DriverProfile& drv = a.profile.driver;
    const TrafficGap oldLead = lead;
    const double oldAccel = trafficIdmAccel(a.speed, v0, oldLead.gap, oldLead.dv, veh, drv, grip);
    const TrafficGap newLead = scanEdgeGap(cand, a.s, a, 0.0, true);
    const double newV0 = v0For(a, cand, a.s, a.speed);
    const double newAccel = trafficIdmAccel(a.speed, newV0, newLead.gap, newLead.dv, veh, drv, grip);
    const TrafficGap newFollower = scanEdgeGap(cand, a.s, a, 0.0, false);
    double followerGain = 0.0;
    if (newFollower.agent >= 0) {
      const TrafficAgent* f = findAgent(newFollower.agent);
      if (f) {
        const double fV0 = v0For(*f, cand, f->s, f->speed);
        const double fNew = trafficIdmAccel(f->speed, fV0, newFollower.gap, newFollower.dv, f->profile.vehicle, f->profile.driver, grip);
        if (fNew < -4.0) return;  // safety gate: no hard braking for the new follower
        const TrafficGap oldFollower = scanEdgeGap(edge, a.s, a, 0.0, false);
        const TrafficAgent* of = oldFollower.agent >= 0 ? findAgent(oldFollower.agent) : nullptr;
        double fOld = 0.0;
        if (of) {
          const double ofV0 = v0For(*of, edge, of->s, of->speed);
          fOld = trafficIdmAccel(of->speed, ofV0, oldFollower.gap, oldFollower.dv, of->profile.vehicle, of->profile.driver, grip);
        }
        followerGain = fNew - fOld;
      }
    }
    const double gain = newAccel - oldAccel + drv.politeness * followerGain;
    const double threshold = turnForced ? -0.15 : 0.08;
    if (gain < threshold) return;  // no ping-pong between lanes
    a.changing = true;
    a.fromEdge = edge;
    a.edge = cand;
    a.wFrom = a.w;
    a.wTo = graph.edges[size_t(cand)].w;
    a.changeT = 0;
    a.changeDuration = std::clamp(2.5 + 1.5 * (1.0 - drv.skill) * 0.6 + 0.7 * drv.familiarity, 2.5, 4.0);
    a.changeCooldown = 4.5;
    a.laneChanges++;
    a.laneRoute.edges[size_t(a.routeIndex)] = cand;
  }

  void stepAgent(TrafficAgent& a, double dt) {
    if (!net || !a.active || a.finished || !(dt > 0) || a.edge < 0 || a.edge >= int(graph.edges.size())) return;
    a.travelTime += dt;
    a.changeCooldown = std::max(0.0, a.changeCooldown - dt);
    a.rerouteCooldown = std::max(0.0, a.rerouteCooldown - dt);
    const double grip = std::clamp(weather.grip, 0.2, 1.5);
    const VehicleProfile& veh = a.profile.vehicle;
    const DriverProfile& drv = a.profile.driver;

    // inside a junction connector: follow the connector curve and advance to the next lane at the exit
    if (a.connector >= 0) {
      const LaneConnector& c = graph.connectors[size_t(a.connector)];
      const double len = std::max(0.01, c.length);
      TrafficGap lead;
      for (const TrafficAgent& o : agents) {
        if (!o.active || o.id == a.id || o.connector != a.connector || o.connS <= a.connS + 0.05) continue;
        const double gap = o.connS - a.connS - 0.5 * (veh.length + o.profile.vehicle.length);
        if (gap < lead.gap) { lead.agent = o.id; lead.gap = gap; lead.dv = a.speed - o.speed; }
      }
      const double v0 = connectorSpeed(a, a.connector, a.connS);
      double acc = trafficIdmAccel(a.speed, v0, lead.gap, lead.dv, veh, drv, grip);
      double nv = std::clamp(a.speed + acc * dt, 0.0, std::max(v0 + 4.0, 1.0));
      double ds = 0.5 * (a.speed + nv) * dt;
      double ns = a.connS + ds;
      if (lead.agent >= 0) {
        const double maxAdvance = std::max(0.0, lead.gap - 0.2);
        if (ds > maxAdvance) {
          ns = a.connS + maxAdvance;
          nv = std::min(nv, std::max(0.0, a.speed - veh.maxBrake * grip * dt));
        }
      }
      a.accel = (nv - a.speed) / std::max(dt, 1e-4);
      a.speed = nv;
      const double nextConnS = std::clamp(ns, 0.0, len);
      if (a.tier == kTierRail && advanceRailFollower(a, dt, nextConnS)) a.connS = a.railFollower.s;
      else a.connS = nextConnS;
      if (a.speed < 0.05) a.waitTime += dt;
      if (a.connS >= len - 1e-4) {
        releaseReservation(a);
        const int nextIdx = a.routeIndex + 1;
        if (nextIdx < int(a.laneRoute.edges.size())) {
          a.routeIndex = nextIdx;
          a.edge = a.laneRoute.edges[size_t(nextIdx)];
          a.s = 0.0;
          a.w = graph.edges[size_t(a.edge)].w;
          a.connector = -1; a.connS = 0.0;
          a.fromEdge = -1; a.changing = false;
          a.stopTimer = 0.0;
        } else {
          a.connector = -1; a.connS = 0.0;
          a.finished = true; a.speed = 0.0;
        }
      }
      if (a.tier == kTierRail && a.connector >= 0) updateRailPose(a);
      else updatePose(a);
      return;
    }

    // smooth lateral lane transition while registered on the source and target lanes
    if (a.changing) {
      a.changeT += dt;
      const double f = std::clamp(a.changeT / std::max(0.1, a.changeDuration), 0.0, 1.0);
      a.w = a.wFrom + (a.wTo - a.wFrom) * smooth01(f);
      if (a.changeT >= a.changeDuration) {
        a.changing = false;
        a.fromEdge = -1;
        a.w = a.wTo;
      }
    }

    maybeReroute(a);
    maybeLaneChange(a, dt);

    const LaneEdge& e = graph.edges[size_t(a.edge)];
    const RoadSegment& sg = net->segs[size_t(e.seg)];
    const double segLen = std::max(0.01, sg.length);
    int nextEdge = -1, connIdx = -1;
    if (a.routeIndex + 1 < int(a.laneRoute.edges.size())) {
      nextEdge = a.laneRoute.edges[size_t(a.routeIndex + 1)];
      connIdx = trafficFindConnector(graph, a.edge, nextEdge);
      if (connIdx < 0) nextEdge = -1;
    }
    const bool hasNext = nextEdge >= 0 && connIdx >= 0;
    const double stopLine = std::max(0.0, segLen - 2.0);
    const double distLine = std::max(0.0, stopLine - a.s);
    bool allowedToEnter = false;
    uint32_t rule = kConnectorNone;
    if (hasNext) {
      rule = graph.connectors[size_t(connIdx)].rule;
      if ((rule & kConnectorStop) && distLine < 1.3 && a.speed < 0.6) a.stopTimer += dt;
      else if (distLine > 2.8) a.stopTimer = 0.0;
      allowedToEnter = tryReserve(a, connIdx, distLine);
    }

    double stopDist = 1e9;
    if (hasNext && !allowedToEnter) stopDist = distLine;
    else if (!hasNext) stopDist = std::max(0.0, segLen - 2.0 - a.s);
    for (const TrafficHazard& h : hazards) {
      if (h.seg != e.seg || !h.blocked) continue;
      const double d = std::max(0.0, h.s0 - 2.0 - a.s);
      stopDist = std::min(stopDist, d);
    }

    double v0 = v0For(a, a.edge, a.s, a.speed);
    const double bComf = std::max(0.3, veh.comfortBrake * grip * (0.8 + 0.2 * drv.skill));
    if (stopDist < 1e8) {
      const double cap = std::sqrt(2.0 * bComf * std::max(0.0, stopDist));
      v0 = std::min(v0, stopDist < 0.25 ? 0.0 : cap);
    }
    a.desiredSpeed = v0;
    const TrafficGap lead = leaderFor(a);
    double acc = trafficIdmAccel(a.speed, v0, lead.gap, lead.dv, veh, drv, grip);
    if (stopDist < 1e8) {
      const double vCap = std::sqrt(2.0 * bComf * std::max(0.0, stopDist));
      if (a.speed > vCap + 0.05) {
        const double aStop = -(a.speed * a.speed - vCap * vCap) / (2.0 * std::max(stopDist, 0.1));
        acc = std::min(acc, aStop);
      }
      if (stopDist <= 0.15 && a.speed < 1.0) acc = std::min(acc, -veh.maxBrake * grip);
    }
    acc = std::clamp(acc, -veh.maxBrake * grip, veh.maxAccel * (0.65 + 0.35 * grip));
    double nv = std::clamp(a.speed + acc * dt, 0.0, std::max(veh.maxSpeed, 0.0));
    if (nv < 0.02 && acc < 0.0 && (stopDist < 0.5 || lead.gap < 0.5)) nv = 0.0;
    const double ds = 0.5 * (a.speed + nv) * dt;
    double ns = a.s + ds;
    if (lead.agent >= 0) {
      const double maxAdvance = std::max(0.0, lead.gap - 0.2);
      if (ns - a.s > maxAdvance) {
        ns = a.s + maxAdvance;
        nv = std::min(nv, std::max(0.0, a.speed - veh.maxBrake * grip * dt));
      }
    }
    if (stopDist < 1e8) {
      const double maxS = a.s + std::max(0.0, stopDist);
      if (ns > maxS) { ns = maxS; nv = 0.0; }
      if (stopDist <= 0.05) nv = 0.0;
    }
    a.accel = (nv - a.speed) / std::max(dt, 1e-4);
    a.speed = nv;
    const double nextS = std::clamp(ns, 0.0, segLen);
    if (a.tier == kTierRail && advanceRailFollower(a, dt, nextS)) a.s = a.railFollower.s;
    else a.s = nextS;
    if (a.speed < 0.05) a.waitTime += dt;

    if (hasNext && a.s >= segLen - 0.06) {
      if (a.reservedConnector != connIdx) {
        a.s = std::max(0.0, segLen - 0.06);
        a.speed = 0.0;
      } else {
        a.connector = connIdx;
        a.connS = 0.0;
        a.w = graph.edges[size_t(a.edge)].w;
        a.fromEdge = -1;
        a.changing = false;
      }
    } else if (!hasNext && a.s >= segLen - 2.05 && a.speed < 0.15) {
      a.finished = true;
      a.speed = 0.0;
    }
    if (a.tier == kTierRail && a.connector < 0 && a.railBoundEdge == a.edge && a.railBoundConnector == -1)
      updateRailPose(a);
    else
      updatePose(a);
  }

  double edgeDistanceToCamera(int edge) const {
    if (!net || edge < 0 || edge >= int(graph.edges.size())) return 1e300;
    const RoadSegment& sg = net->segs[size_t(graph.edges[size_t(edge)].seg)];
    if (sg.sample.empty()) return 1e300;
    const LaneEdge& e = graph.edges[size_t(edge)];
    double best = 1e300;
    const int stride = std::max(1, int(sg.sample.size()) / 12);
    for (size_t i = 0; i < sg.sample.size(); i += size_t(stride)) {
      const Sample& sm = sg.sample[i];
      const double x = sm.x + sm.nx * e.w, z = sm.z + sm.nz * e.w;
      best = std::min(best, std::hypot(x - cameraX, z - cameraZ));
    }
    const Sample& last = e.forward ? sg.sample.back() : sg.sample.front();
    best = std::min(best, std::hypot(last.x + last.nx * e.w - cameraX, last.z + last.nz * e.w - cameraZ));
    return best;
  }

  void recycleAgent(TrafficAgent& a) {
    releaseReservation(a);
    if (a.edge >= 0 && a.edge < int(flow.size())) {
      TrafficFlow& fl = flow[size_t(a.edge)];
      fl.count++;
      if (fl.meanSpeed <= 0) fl.meanSpeed = a.speed;
      else fl.meanSpeed = 0.85 * fl.meanSpeed + 0.15 * a.speed;
    }
    a.active = false;
  }

  void updateTiers() {
    for (TrafficAgent& a : agents) {
      if (!a.active) continue;
      if (!hasCamera) {
        a.tier = kTierFull;
        a.distance = 0;
        continue;
      }
      a.distance = std::hypot(a.x - cameraX, a.z - cameraZ);
      if (a.distance > bubbleExit) { recycleAgent(a); continue; }
      a.tier = (a.distance <= bubbleFull || a.forcedFull) ? kTierFull : kTierRail;
    }
  }

  void spawnFromFlow(int flowIndex) {
    if (!net || flowIndex < 0 || flowIndex >= int(flow.size())) return;
    TrafficFlow& fl = flow[size_t(flowIndex)];
    if (fl.count <= 0 || fl.edge < 0 || fl.edge >= int(graph.edges.size())) return;
    const LaneEdge& e = graph.edges[size_t(fl.edge)];
    const RoadSegment& sg = net->segs[size_t(e.seg)];
    if (sg.length < 8.0) return;
    const double spacing = 4.4 + std::max(4.0, fl.meanSpeed * 1.5);  // length + max(4 m, speed * 1.5 s)
    const int maxCars = std::max(1, int(sg.length / spacing));
    const int n = std::min(fl.count, maxCars);
    for (int k = 0; k < n; k++) {
      const double pos = spacing * (k + 0.5);
      if (pos > sg.length - 3.0) break;
      bool occupied = false;
      for (const TrafficAgent& o : agents)
        if (o.active && (o.edge == fl.edge || o.fromEdge == fl.edge) && std::fabs(o.s - pos) < spacing * 0.8) occupied = true;
      if (occupied) continue;
      int goal = flowGoalNode;
      if (goal < 0) {
        int startNode = trafficEdgeStartNode(*net, graph, fl.edge);
        if (startNode >= 0) {
          double best = -1;
          for (int ni = 0; ni < int(net->nodes.size()); ni++) {
            const double d = len2(net->nodes[size_t(ni)].p - net->nodes[size_t(startNode)].p);
            if (d > best) { best = d; goal = ni; }
          }
          if (goal == startNode) goal = -1;
        }
      }
      const TrafficProfile prof = trafficProfile(kVehicleCar, uint32_t(fl.edge * 131 + k * 17 + nextId * 7), 0.5);
      const double sp = fl.meanSpeed > 0 ? std::min(fl.meanSpeed, graph.edges[size_t(fl.edge)].speedLimit * weather.speedFactor) : -1.0;
      if (spawn(fl.edge, goal, prof, pos, sp) >= 0) fl.count--;
    }
  }

  void updateFlow() {
    for (size_t i = 0; i < flow.size(); i++) {
      TrafficFlow& fl = flow[i];
      if (fl.edge < 0 || fl.edge >= int(graph.edges.size())) continue;
      if (fl.meanSpeed <= 0) fl.meanSpeed = graph.edges[size_t(fl.edge)].speedLimit * weather.speedFactor;
      fl.headway = fl.count > 0 ? net->segs[size_t(graph.edges[size_t(fl.edge)].seg)].length / double(fl.count) : 0.0;
      if (hasCamera && fl.count > 0 && edgeDistanceToCamera(fl.edge) <= bubbleRail) spawnFromFlow(int(i));
    }
  }

  // spawn a vehicle on a lane edge with an optional goal node; the route is planned once and cached
  int spawn(int startEdge, int goalNode, const TrafficProfile& profile, double startS = -1.0, double speed = -1.0) {
    if (!net || startEdge < 0 || startEdge >= int(graph.edges.size())) return -1;
    const LaneEdge& fe = graph.edges[size_t(startEdge)];
    const RoadSegment& sg = net->segs[size_t(fe.seg)];
    if (sg.sample.size() < 2 || sg.length < 1.0) return -1;
    const uint32_t mask = profile.vehicle.vehicleClass;
    if (!(fe.allowedVehicles & mask)) return -1;
    TrafficCoarseRoute route;
    route.valid = true;
    route.segs.push_back(fe.seg);
    route.forward.push_back(fe.forward ? 1 : 0);
    route.length = sg.length;
    route.nodes.push_back(trafficEdgeStartNode(*net, graph, startEdge));
    const int endNode = trafficEdgeEndNode(*net, graph, startEdge);
    route.nodes.push_back(endNode);
    if (goalNode >= 0 && endNode >= 0 && goalNode != endNode) {
      std::vector<char> blocked = blockedVector();
      bool anyBlocked = false;
      for (char c : blocked) if (c) anyBlocked = true;
      TrafficCoarseRoute rest;
      if (planTrafficRoute(*net, endNode, goalNode, mask, rest, &cache, anyBlocked ? &blocked : nullptr) &&
          !rest.segs.empty()) {
        for (size_t k = 0; k < rest.segs.size(); k++) {
          route.segs.push_back(rest.segs[k]);
          route.forward.push_back(rest.forward[k]);
          route.length += net->segs[size_t(rest.segs[k])].length;
        }
        for (size_t k = 1; k < rest.nodes.size(); k++) route.nodes.push_back(rest.nodes[k]);
      }
    }
    TrafficLaneRoute lr;
    if (!buildTrafficLaneRoute(*net, graph, route, mask, lr, startEdge)) return -1;
    TrafficAgent a;
    a.id = nextId++;
    a.active = true;
    a.profile = profile;
    a.route = route;
    a.laneRoute = lr;
    a.routeIndex = 0;
    a.edge = lr.edges[0];
    a.w = graph.edges[size_t(a.edge)].w;
    a.goalNode = goalNode;
    a.s = startS >= 0 ? std::clamp(startS, 0.0, std::max(0.0, sg.length - 2.2)) : std::min(3.0, std::max(0.0, sg.length * 0.2));
    a.speed = speed >= 0 ? std::max(0.0, speed) : std::min(8.0, graph.edges[size_t(startEdge)].speedLimit * weather.speedFactor * 0.5);
    updatePose(a);
    if (hasCamera) {
      a.distance = std::hypot(a.x - cameraX, a.z - cameraZ);
      a.tier = a.distance <= bubbleFull ? kTierFull : kTierRail;
    }
    agents.push_back(a);
    return a.id;
  }

  void promote(int agentId) {
    for (TrafficAgent& a : agents)
      if (a.active && a.id == agentId) { a.forcedFull = true; a.tier = kTierFull; return; }
  }

  // advance the simulation: full tier every step, rail tier at railRate, flow tier at flowRate
  void step(double dt) {
    if (!net || !(dt > 0)) return;
    time += dt;
    updateTiers();
    railAcc += dt;
    const double railPeriod = railRate > 0 ? 1.0 / railRate : 1.0;
    const bool doRail = railAcc >= railPeriod;
    const double railDt = std::min(railAcc, 0.25);
    if (doRail) railAcc = std::fmod(railAcc, railPeriod);
    flowAcc += dt;
    const double flowPeriod = flowRate > 0 ? 1.0 / flowRate : 1.0;
    const bool doFlow = flowAcc >= flowPeriod;
    if (doFlow) flowAcc = std::fmod(flowAcc, flowPeriod);
    for (TrafficAgent& a : agents) {
      if (!a.active || a.finished) continue;
      if (a.tier == kTierFull) {
        double rem = dt;
        while (rem > 1e-9) {
          const double h = std::min(rem, 0.05);
          stepAgent(a, h);
          if (!a.active || a.finished) break;
          rem -= h;
        }
      } else if (a.tier == kTierRail && doRail) {
        double rem = railDt;
        while (rem > 1e-9) {
          const double h = std::min(rem, 0.05);
          stepAgent(a, h);
          if (!a.active || a.finished) break;
          rem -= h;
        }
      }
    }
    if (doFlow) {
      updateFlow();
      // newly spawned agents from flow order for the next step
      for (TrafficAgent& a : agents)
        if (a.active && !a.finished && a.tier == kTierRail) { /* stepped on the next rail tick */ }
    }
  }
};

}  // namespace road
