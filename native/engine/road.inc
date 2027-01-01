// Bezier road network near the start (road.h): the 127.4 m S-curve from the first test, split at its midpoint through a
// shared node, plus a branch that joins at that node to make a T junction. Segments pin their ends to the shared node
// elevation, so the deck stays continuous across the junction. Part of struct Game (game.h).

namespace {
struct RoadEditState {
  bool on = false, prevL = false, prevR = false, prevWheelDown = false;
  bool segMode = false, hasPending = false, dragging = false, changed = false;
  bool ruleMode = false;
  int node = -1, selectedMark = -1, dragEndpoint = 0;
  int ruleNode = -1, ruleSeg = -1, ruleLane = -1;
  road::MarkPoint pending;
  std::vector<road::MarkPoint> fillerPts;
  int lineStyle = 0, crossStyle = 0, fillStyle = 1;
};
RoadEditState gRoadEdit;

struct RoadBuildState {
  int mode = road::kPlaceFreeform;
  int clicks = 0;
  int roadType = 0;  // index into road::roadTypes(), selected with T
  road::V2 pts[3];
  double h[4] = { 0, 0, 0, 0 };
  int nodes[3] = { -1, -1, -1 };
  double elev = 0, elevStep = 3;
  road::SnapSettings snap;
};
RoadBuildState gRoadBuild;

// live preview lines and markers, drawn as extra road strip vertices (view chart coordinates, absolute heights)
struct RoadPreviewLine {
  std::vector<road::V2> pts;
  std::vector<double> hs;
  int kind = 9;
};
struct RoadPreviewMarker {
  road::V2 p;
  double h = 0, ground = 0;
};
struct RoadPreviewState {
  bool active = false;
  std::vector<RoadPreviewLine> lines;
  std::vector<RoadPreviewMarker> markers;
  uint64_t sig = 0;
};
RoadPreviewState gRoadPreview;

const char* roadModeName(int mode) {
  switch (mode) {
    case road::kPlaceStraight: return "straight";
    case road::kPlaceCurved: return "curved";
    case road::kPlaceGrid: return "grid";
    case road::kUpgradeRoad: return "upgrade";
    case road::kDeleteRoad: return "delete";
    default: return "freeform";
  }
}

const char* snapLabel(const road::SnapResult& r) {
  if (r.onNode) return "node";
  if (r.onSegment) return "segment";
  if (r.onGuideline) return "guideline";
  if (r.onAngle) return "angle";
  if (r.onGrid) return "grid";
  return "free";
}

road::LaneGraph gRoadLaneGraph;
road::TrafficWorld gRoadTraffic;
bool gRoadTrafficOn = false;
uint64_t gRoadTrafficSig = 0;

namespace sv = sandbox::vehicle;

struct VesselDemoState {
  bool on = false, saved = false;
  bool savedFly = false;
  Vec3 savedEye{}, savedVel{};
  float savedYaw = 0, savedPitch = 0, savedRoll = 0;
  sv::VesselDemo demo;
};
VesselDemoState gVesselDemo;

struct SpawnedVehicle {
  int kind = 0;  // 0 boat, 1 kayak, 2 jet ski, 3 car, 4 truck, 5 bicycle
  sv::Vessel vessel;
  double x = 0.0, z = 0.0, heading = 0.0, speed = 0.0;
  float y = 0.0f;
};
std::vector<SpawnedVehicle> gSpawns;

struct VesselSpawnState {
  bool show = false, prevDown = false;
  int last = 0, want = -1;
  double spawnCooldown = 0.0;
  int active = -1;
};
VesselSpawnState gVesselSpawn;

struct VesselPanelLayout {
  float panelX = 0, panelY = 0, panelW = 0, panelH = 0, gridX = 0, gridY = 0, tileW = 152.f, tileH = 92.f, gap = 8.f;
};

VesselPanelLayout vesselPanelLayout(float W, float H) {
  VesselPanelLayout l;
  const int cols = 3;
  l.panelW = cols * l.tileW + (cols + 1) * l.gap + 24.f;
  l.panelH = 38.f + 2 * (l.tileH + l.gap) + 18.f;
  l.panelX = (W - l.panelW) * 0.5f;
  l.panelY = std::max(18.f, (H - l.panelH) * 0.38f);
  l.gridX = l.panelX + l.gap + 12.f;
  l.gridY = l.panelY + 38.f;
  return l;
}

int vesselPanelTileAt(float mx, float my, float W, float H) {
  const VesselPanelLayout l = vesselPanelLayout(W, H);
  for (int i = 0; i < 6; i++) {
    const int col = i % 3, row = i / 3;
    const float x = l.gridX + col * (l.tileW + l.gap), y = l.gridY + row * (l.tileH + l.gap);
    if (mx >= x && my >= y && mx < x + l.tileW && my < y + l.tileH) return i;
  }
  return -1;
}

void pollVesselSpawnWindow() {
  if (!gVesselSpawn.show || !gVesselDemo.on) {
    gVesselSpawn.prevDown = false;
    return;
  }
  if (!testing && in.look) capture(false);  // the window needs a visible cursor
  bool down = false;
#ifdef _WIN32
  down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
#else
  down = in.left;
#endif
  if (down && !gVesselSpawn.prevDown) {
    int cx = 0, cy = 0;
    platform::cursorInWindow(hwnd, cx, cy);
    const float scale = std::max(0.1f, ui.scale);
    const float mx = float(cx - ctx.boxX) / scale, my = float(cy - ctx.boxY) / scale;
    const float W = float(std::max(1, ui.wide())), H = float(std::max(1, ui.tall()));
    const int tile = vesselPanelTileAt(mx, my, W, H);
    if (tile >= 0) {
      gVesselSpawn.last = tile;
      gVesselSpawn.want = tile;
    }
  }
  gVesselSpawn.prevDown = down;
}

void drawVehicleIcon(int kind, float x, float y, float w, float h, UI::Col c) {
  const float t = std::max(2.f, h * 0.05f);
  if (kind == 1) {  // kayak: long thin hull and a paddle line
    ui.rect(x + w * 0.10f, y + h * 0.42f, w * 0.80f, h * 0.16f, c, 1.f);
    ui.rect(x + w * 0.44f, y + h * 0.14f, w * 0.08f, h * 0.68f, c, 1.f);
    ui.rect(x + w * 0.20f, y + h * 0.10f, w * 0.08f, h * 0.22f, c, 1.f);
    ui.rect(x + w * 0.72f, y + h * 0.62f, w * 0.08f, h * 0.22f, c, 1.f);
    return;
  }
  if (kind == 2) {  // jet ski: low wedge with handlebars
    ui.rect(x + w * 0.08f, y + h * 0.46f, w * 0.84f, h * 0.22f, c, 1.f);
    ui.rect(x + w * 0.18f, y + h * 0.30f, w * 0.34f, h * 0.18f, c, 1.f);
    ui.rect(x + w * 0.66f, y + h * 0.22f, w * 0.05f, h * 0.30f, c, 1.f);
    ui.rect(x + w * 0.58f, y + h * 0.18f, w * 0.22f, h * 0.06f, c, 1.f);
    return;
  }
  if (kind == 0) {  // boat: hull, cabin and mast
    ui.rect(x + w * 0.05f, y + h * 0.55f, w * 0.90f, h * 0.20f, c, 1.f);
    ui.rect(x + w * 0.28f, y + h * 0.30f, w * 0.34f, h * 0.25f, c, 1.f);
    ui.rect(x + w * 0.44f, y + h * 0.05f, w * 0.04f, h * 0.28f, c, 1.f);
    return;
  }
  if (kind == 4) {  // bicycle: two wheel rings and frame bars
    ui.matter(x + w * 0.10f, y + h * 0.24f, h * 0.52f, h * 0.52f, UI::RING, 0.f, 1.f, 4);
    ui.matter(x + w * 0.58f, y + h * 0.24f, h * 0.52f, h * 0.52f, UI::RING, 0.f, 1.f, 5);
    ui.rect(x + w * 0.22f, y + h * 0.44f, w * 0.08f, t, c, 1.f);
    ui.rect(x + w * 0.42f, y + h * 0.26f, t, h * 0.30f, c, 1.f);
    ui.rect(x + w * 0.62f, y + h * 0.44f, w * 0.08f, t, c, 1.f);
    return;
  }
  const bool truck = kind == 3;
  const float bodyH = truck ? h * 0.28f : h * 0.22f;
  ui.rect(x + w * 0.08f, y + h * 0.50f - bodyH * 0.5f, w * 0.84f, bodyH, c, 1.f);
  if (truck) {
    ui.rect(x + w * 0.08f, y + h * 0.22f, w * 0.42f, h * 0.24f, c, 1.f);
    ui.rect(x + w * 0.58f, y + h * 0.28f, w * 0.28f, h * 0.18f, c, 1.f);
  } else {
    ui.rect(x + w * 0.30f, y + h * 0.24f, w * 0.38f, h * 0.22f, c, 1.f);
    ui.rect(x + w * 0.18f, y + h * 0.30f, w * 0.14f, h * 0.16f, c, 1.f);
  }
  ui.matter(x + w * 0.16f, y + h * 0.62f, h * 0.26f, h * 0.26f, UI::BEAD, 0.f, 1.f, 6);
  ui.matter(x + w * 0.64f, y + h * 0.62f, h * 0.26f, h * 0.26f, UI::BEAD, 0.f, 1.f, 7);
}

const char* vesselDemoName(int index) {
  switch (index) {
    case 1: return "kayak";
    case 2: return "jet ski";
    case 3: return "car";
    case 4: return "truck";
    case 5: return "bicycle";
    default: return "boat";
  }
}

// One WorldWaterQuery for the engine demo and HUD: combines the user's wave setting with the live wind
// speed and any nearby storm vortex (the existing TORNADO power stands in for a hurricane).
void fillVesselWater(Game& game, const sandbox::AnalyticAdapter& world, sv::WorldWaterQuery& water) {
  const double globalWind = weatherWindSpeedAt(game, game.under());
  water.setWindMps(std::max(double(game.windy()), globalWind));
  water.clearStorm();
  if (game.fx.empty() || !game.beach.live()) return;
  double best = 1e30;
  const Vec3 eye = game.eye;
  for (const Game::Effect& e : game.fx) {
    if (e.kind != Game::TORNADO || e.age < 0.f || e.life <= 0.f) continue;
    const double dx = double(e.p.x) - double(eye.x);
    const double dy = double(e.p.y) - double(eye.y);
    const double dz = double(e.p.z) - double(eye.z);
    const double d = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (d >= best) continue;
    best = d;
    const double radius = std::max(180.0, double(e.R) * 55.0);
    const double life = std::clamp(double(e.life) / 25.0, 0.25, 1.0);
    water.setStorm(sv::Vec3{ e.p.x, e.p.y, e.p.z }, radius, std::clamp(double(e.S) / 17.0 * 2.2, 0.5, 3.0) * life);
  }
}

double vesselSeaScale(const Game& game) {
  // The frame shader reads game.waves for sea height; add the wind and nearby storm scale on top of
  // the user's Settings::WAVES value. The formula mirrors WorldWaterQuery::sampleWater.
  const double wind = std::max(0.0, std::isfinite(double(game.windy())) ? double(game.windy()) : 0.0);
  double windFactor = wind > 0.5 ? 1.0 + 0.030 * wind + 0.0045 * wind * wind : 1.0;
  double stormFactor = 1.0;
  if (game.beach.live() && !game.fx.empty()) {
    double best = 1e30;
    const Vec3 eye = game.eye;
    for (const Game::Effect& e : game.fx) {
      if (e.kind != Game::TORNADO || e.age < 0.f || e.life <= 0.f) continue;
      const double dx = double(e.p.x) - double(eye.x);
      const double dy = double(e.p.y) - double(eye.y);
      const double dz = double(e.p.z) - double(eye.z);
      const double d = std::sqrt(dx * dx + dy * dy + dz * dz);
      if (d >= best) continue;
      best = d;
      const double radius = std::max(180.0, double(e.R) * 55.0);
      const double life = std::clamp(double(e.life) / 25.0, 0.25, 1.0);
      const double strength = std::clamp(double(e.S) / 17.0 * 2.2, 0.5, 3.0) * life;
      const double q = d / radius;
      const double eyeK = 0.45 + 0.55 * std::clamp((q - 0.04) / 0.24, 0.0, 1.0);
      const double fall = 1.0 - std::clamp((q - 0.30) / 0.70, 0.0, 1.0);
      stormFactor = std::max(stormFactor, 1.0 + strength * eyeK * fall);
    }
  }
  return windFactor * stormFactor;
}

void applyVesselSeaState(Game& game) {
  // Keep the user's setting in Settings::WAVES and scale only this frame's rendered wave height.
  // The base wave setting was copied into game.waves by Game::give(); use the current value normalized
  // against the setting so repeated frames do not compound the scale.
  const double base = std::max(0.05, double(set_[Settings::WAVES]));
  game.waves = float(base * vesselSeaScale(game));
}

bool startRoadTraffic(const road::RoadNetwork& net, double camX, double camZ) {
  gRoadTraffic.clear();
  if (!gRoadTraffic.build(net, 0.5, true)) return false;
  gRoadTraffic.setCamera(camX, camZ);
  const int ecount = int(gRoadTraffic.graph.edges.size());
  if (ecount <= 0) return false;
  for (int k = 0; k < 2; k++) {
    const int startEdge = (k * 2) % ecount;
    gRoadTraffic.spawn(startEdge, -1, road::trafficProfile(road::kVehicleCar, uint32_t(17 + k * 13), 0.5), -1.0, 7.0);
  }
  return !gRoadTraffic.agents.empty();
}
uint64_t gRoadPortalSig = 0;

// closest perimeter anchor of a node arm to p, within limit metres; the anchor rides the pad edge and stays dynamic
bool markAnchorAtNode(const road::RoadNetwork& net, int node, road::V2 p, road::MarkPoint& out, double limit = 2.6) {
  if (node < 0 || node >= int(net.nodes.size())) return false;
  const std::vector<road::PadArm> arms = net.nodeArms(node);
  if (arms.empty()) return false;
  double best = limit;
  bool found = false;
  for (size_t ai = 0; ai < arms.size(); ai++) {
    const road::PadArm& arm = arms[ai];
    const double reach = arm.exitDist > 0 ? arm.exitDist : arm.halfWidth;
    const road::V2 left = road::perpLeft(arm.dir);
    const road::V2 base = net.nodes[size_t(node)].p + arm.dir * reach;
    const double lat = std::clamp(road::dot2(p - base, left), -arm.halfWidth, arm.halfWidth);
    const double d = road::len2(p - (base + left * lat));
    if (d < best) {
      best = d;
      found = true;
      out = road::MarkPoint();
      out.target = node;
      out.segment = false;
      out.approach = int(ai);
      out.lateralW = lat;
      out.splitShift = 0;
    }
  }
  return found;
}

// closest segment anchor to p, clamped across the roadbed; used by Ctrl+L segment marking mode
bool markAnchorAtSegment(const road::RoadNetwork& net, road::V2 p, road::MarkPoint& out, double limit = 3.0) {
  double best = limit;
  bool found = false;
  for (size_t si = 0; si < net.segs.size(); si++) {
    const road::RoadSegment& sg = net.segs[si];
    if (sg.sample.size() < 2) continue;
    const road::Query q = sg.nearest(p.x, p.z);
    if (!q.inside || q.over > 0.5) continue;
    const double d = std::max(0.0, std::fabs(q.w) - sg.halfWidth);
    if (d < best) {
      best = d;
      found = true;
      out = road::MarkPoint();
      out.target = int(si);
      out.segment = true;
      out.splitShift = q.s;
      out.lateralW = std::clamp(q.w, -sg.halfWidth, sg.halfWidth);
    }
  }
  return found;
}

bool nearestNodeTo(const road::RoadNetwork& net, road::V2 p, int& node, double limit = 30.0) {
  double best = limit;
  bool found = false;
  for (size_t i = 0; i < net.nodes.size(); i++) {
    const double d = road::len2(p - net.nodes[i].p);
    if (d < best) {
      best = d;
      node = int(i);
      found = true;
    }
  }
  return found;
}

const char* uturnPolicyName(road::UturnPolicy p) {
  return p == road::kUturnAllow ? "allow" : p == road::kUturnBan ? "ban" : "auto";
}

std::string turnMaskName(uint32_t mask) {
  if (!mask) return "none";
  std::string s;
  auto add = [&](uint32_t bit, const char* name) {
    if ((mask & bit) == 0) return;
    if (!s.empty()) s += "+";
    s += name;
  };
  add(road::kTurnLeft, "left");
  add(road::kTurnStraight, "straight");
  add(road::kTurnRight, "right");
  add(road::kTurnUturn, "U-turn");
  return s;
}

// nearest incoming-lane arrow anchor to p across the whole network, so clicking another junction switches selection
bool pickRuleLane(const road::RoadNetwork& net, road::V2 p, int& node, int& seg, int& lane, double limit = 3.0) {
  double best = limit;
  bool found = false;
  for (size_t si = 0; si < net.segs.size(); si++) {
    const road::RoadSegment& sg = net.segs[si];
    if (sg.sample.size() < 2) continue;
    for (size_t li = 0; li < sg.lanes.size(); li++) {
      const int nd = sg.lanes[li].dir > 0 ? sg.node1 : sg.node0;
      if (nd < 0 || nd >= int(net.nodes.size())) continue;
      road::V2 ap;
      if (!net.laneArrowPoint(nd, int(si), int(li), ap)) continue;
      const double d = road::len2(p - ap);
      if (d < best) {
        best = d;
        found = true;
        node = nd;
        seg = int(si);
        lane = int(li);
      }
    }
  }
  return found;
}

const char* lineStyleName(int s) {
  static const char* names[] = { "solid", "dashed", "double solid", "double dashed" };
  return names[((s % 4) + 4) % 4];
}

const char* crossStyleName(int s) {
  static const char* names[] = { "zebra", "double zebra", "parallel solid", "ladder" };
  return names[((s % 4) + 4) % 4];
}

const char* fillStyleName(int s) {
  static const char* names[] = { "chevron", "stripes", "grid", "solid", "pavement", "grass" };
  return names[((s % 6) + 6) % 6];
}

// Visible vessel models use the road strip mesh: kinds 13 boat hull, 14 kayak hull, 15 jet ski hull, 16 dark trim/riders,
// 17 wood/paddle/skin and 18 cabin. Each vessel's hull triangles and simple deck boxes are transformed from body space.
void appendVesselDemoModels(const planet::Chart& view, double datum, std::vector<road::Vertex>& out) {
  if (gSpawns.empty()) return;
  const double radius = planet::R;
  auto vertexAt = [&](const sv::Vec3& world, const sv::Vec3& normal, float kind) {
    const sv::Vec3 dir = sv::normalized(world);
    const planet::D3 dirD{ dir.x, dir.y, dir.z };
    double vx = 0.0, vz = 0.0;
    view.at(dirD, vx, vz);
    planet::D3 cx, cz;
    view.axes(dirD, cx, cz);
    road::Vertex o;
    o.x = float(vx);
    o.y = float(sv::lengthOf(world) - radius - datum);
    o.z = float(vz);
    o.kind = kind;
    o.nx = float(normal.x * cx.x + normal.y * cx.y + normal.z * cx.z);
    o.ny = float(normal.x * dir.x + normal.y * dir.y + normal.z * dir.z);
    o.nz = float(normal.x * cz.x + normal.y * cz.y + normal.z * cz.z);
    o.edgeDist = -1.f;
    return o;
  };
  for (const SpawnedVehicle& sp : gSpawns) {
    if (sp.kind > 2) continue;
    const sv::Vessel& vessel = sp.vessel;
    const sv::VesselSpec& spec = vessel.spec();
    if (spec.hull.verticesLocal.empty() || spec.hull.triangles.empty()) continue;
    const sv::VesselState& st = vessel.state();
    const sv::Vec3 up = sv::normalized(sv::Vec3{ st.anchor.nx, st.anchor.ny, st.anchor.nz });
    const sv::Vec3 comPos = up * (radius + st.anchor.height);
    const sv::Quat q = sv::normalized(st.orientation);
    const sv::Vec3 comLocal = vessel.comLocal();
    auto localToWorld = [&](const sv::Vec3& local) {
      return comPos + sv::rotate(q, local - comLocal);
    };
    auto addTri = [&](const sv::Vec3& la, const sv::Vec3& lb, const sv::Vec3& lc, float kind) {
      const sv::Vec3 a = localToWorld(la), b = localToWorld(lb), c = localToWorld(lc);
      sv::Vec3 n = sv::cross(b - a, c - a);
      const double l = sv::lengthOf(n);
      if (!(l > 1e-12)) return;
      n = n / l;
      out.push_back(vertexAt(a, n, kind));
      out.push_back(vertexAt(b, n, kind));
      out.push_back(vertexAt(c, n, kind));
    };
    const float hullKind = spec.type == sv::VesselType::Boat ? 13.f
                         : spec.type == sv::VesselType::Kayak ? 14.f : 15.f;
    for (const sv::HullTriangle& tri : spec.hull.triangles) {
      if (tri.a >= spec.hull.verticesLocal.size() || tri.b >= spec.hull.verticesLocal.size() ||
          tri.c >= spec.hull.verticesLocal.size()) continue;
      addTri(spec.hull.verticesLocal[tri.a], spec.hull.verticesLocal[tri.b], spec.hull.verticesLocal[tri.c], hullKind);
    }
    auto addBox = [&](const sv::Vec3& c, double hx, double hy, double hz, float kind) {
      const sv::Vec3 p[8] = {
        { c.x - hx, c.y - hy, c.z - hz }, { c.x + hx, c.y - hy, c.z - hz },
        { c.x - hx, c.y + hy, c.z - hz }, { c.x + hx, c.y + hy, c.z - hz },
        { c.x - hx, c.y - hy, c.z + hz }, { c.x + hx, c.y - hy, c.z + hz },
        { c.x - hx, c.y + hy, c.z + hz }, { c.x + hx, c.y + hy, c.z + hz },
      };
      auto face = [&](int a, int b, int cc, int d) {
        addTri(p[a], p[b], p[cc], kind);
        addTri(p[a], p[cc], p[d], kind);
      };
      face(0, 2, 3, 1);
      face(4, 5, 7, 6);
      face(0, 4, 6, 2);
      face(1, 3, 7, 5);
      face(0, 1, 5, 4);
      face(2, 6, 7, 3);
    };
    if (spec.type == sv::VesselType::Boat) {
      addBox({ -0.45, 0.0, 0.62 }, 0.62, 0.52, 0.24, 18.f);  // cabin
      addBox({ 0.30, 0.0, 0.52 }, 0.04, 0.42, 0.15, 16.f);   // windscreen
      addBox({ -2.12, 0.0, -0.08 }, 0.16, 0.14, 0.30, 16.f); // outboard motor
    } else if (spec.type == sv::VesselType::Kayak) {
      addBox({ -0.15, 0.0, 0.48 }, 0.18, 0.22, 0.26, 16.f);  // paddler torso
      addBox({ -0.12, 0.0, 0.86 }, 0.12, 0.12, 0.12, 17.f);  // head
      addBox({ 0.05, 0.0, 0.68 }, 0.025, 0.85, 0.025, 17.f); // paddle shaft
      addBox({ 0.05, 0.91, 0.68 }, 0.07, 0.12, 0.16, 17.f);
      addBox({ 0.05, -0.91, 0.68 }, 0.07, 0.12, 0.16, 17.f);
    } else {
      addBox({ -0.25, 0.0, 0.31 }, 0.42, 0.22, 0.08, 16.f);  // seat
      addBox({ 0.30, 0.0, 0.45 }, 0.06, 0.08, 0.22, 16.f);   // handle post
      addBox({ 0.30, 0.0, 0.68 }, 0.04, 0.36, 0.04, 16.f);   // handlebars
      addBox({ -0.30, 0.0, 0.60 }, 0.18, 0.22, 0.26, 16.f);  // rider torso
      addBox({ -0.24, 0.0, 0.97 }, 0.12, 0.12, 0.12, 17.f);  // rider head
    }
  }
}

void appendSpawnedLandModels(const planet::Chart& view, double datum, std::vector<road::Vertex>& out) {
  (void)view;
  for (const SpawnedVehicle& sp : gSpawns) {
    if (sp.kind < 3) continue;
    const double cy = std::cos(sp.heading), sy = std::sin(sp.heading);
    auto addBox = [&](double lx, double ly, double lz, double hx, double hy, double hz, float kind) {
      const double rx = cy, rz = -sy, fx = sy, fz = cy;
      auto world = [&](double x, double y, double z) {
        return sv::Vec3{ float(sp.x + rx * x + fx * z), float(sp.y + y), float(sp.z + rz * x + fz * z) };
      };
      const sv::Vec3 p[8] = {
        world(lx - hx, ly - hy, lz - hz), world(lx + hx, ly - hy, lz - hz),
        world(lx - hx, ly + hy, lz - hz), world(lx + hx, ly + hy, lz - hz),
        world(lx - hx, ly - hy, lz + hz), world(lx + hx, ly - hy, lz + hz),
        world(lx - hx, ly + hy, lz + hz), world(lx + hx, ly + hy, lz + hz),
      };
      auto tri = [&](const sv::Vec3& a, const sv::Vec3& b, const sv::Vec3& c) {
        sv::Vec3 n = sv::cross(b - a, c - a);
        const double l = sv::lengthOf(n);
        if (!(l > 1e-12)) return;
        n = n / l;
        auto put = [&](const sv::Vec3& q) {
          road::Vertex o;
          o.x = float(q.x); o.y = float(q.y); o.z = float(q.z); o.kind = kind;
          o.nx = float(n.x); o.ny = float(n.y); o.nz = float(n.z); o.edgeDist = -1.f;
          out.push_back(o);
        };
        put(a); put(b); put(c);
      };
      auto face = [&](int a, int b, int c, int d) { tri(p[a], p[b], p[c]); tri(p[a], p[c], p[d]); };
      face(0, 2, 3, 1);
      face(4, 5, 7, 6);
      face(0, 4, 6, 2);
      face(1, 3, 7, 5);
      face(0, 1, 5, 4);
      face(2, 6, 7, 3);
    };
    if (sp.kind == 3) {  // car
      addBox(0.0, 0.62, 0.0, 0.92, 0.34, 1.95, 19.f);
      addBox(0.0, 1.06, -0.15, 0.72, 0.27, 0.98, 16.f);
      for (int ix = -1; ix <= 1; ix += 2)
        for (int iz = -1; iz <= 1; iz += 2)
          addBox(ix * 0.88, 0.34, iz * 1.20, 0.14, 0.30, 0.32, 16.f);
    } else if (sp.kind == 4) {  // truck
      addBox(0.0, 1.15, 1.38, 1.05, 0.78, 1.05, 20.f);
      addBox(0.0, 0.95, -0.82, 1.12, 0.52, 1.72, 20.f);
      addBox(0.0, 1.55, -0.82, 1.05, 0.12, 1.62, 16.f);
      for (int ix = -1; ix <= 1; ix += 2)
        for (int iz = -1; iz <= 1; iz += 2)
          addBox(ix * 0.96, 0.42, iz * 1.45, 0.17, 0.38, 0.42, 16.f);
    } else {  // bicycle
      addBox(0.0, 0.72, 0.0, 0.06, 0.06, 0.62, 21.f);
      addBox(0.0, 0.98, 0.22, 0.05, 0.26, 0.05, 21.f);
      addBox(0.0, 0.98, -0.42, 0.05, 0.28, 0.05, 21.f);
      addBox(0.0, 1.24, 0.22, 0.26, 0.045, 0.045, 16.f);
      addBox(0.0, 1.22, -0.42, 0.18, 0.05, 0.12, 16.f);
      addBox(0.0, 0.36, 0.65, 0.055, 0.34, 0.34, 16.f);
      addBox(0.0, 0.36, -0.65, 0.055, 0.34, 0.34, 16.f);
    }
  }
}

// Screen-space vehicle window drawn through the road shader, just past the camera near plane.
void appendVesselSpawnPanel(const Game& game, std::vector<road::Vertex>& out) {
  if (!gVesselSpawn.show || !gVesselDemo.on) return;
  const Vec3 f = game.fwd(), r = game.right();
  const Vec3 u{ r.y * f.z - r.z * f.y, r.z * f.x - r.x * f.z, r.x * f.y - r.y * f.x };
  const float w = float(std::max(1, ui.wide())), h = float(std::max(1, ui.tall()));
  const float aspect = w / h;
  const float tanV = game.tan_();
  const VesselPanelLayout lay = vesselPanelLayout(w, h);
  auto at = [&](float sx, float sy, float depth) {
    const float nx = 2.f * sx / w - 1.f, ny = 2.f * sy / h - 1.f;
    const float ox = nx * depth * tanV * aspect, oy = -ny * depth * tanV;
    return sv::Vec3{ float(game.eye.x + f.x * depth + r.x * ox + u.x * oy),
                     float(game.eye.y + f.y * depth + r.y * ox + u.y * oy),
                     float(game.eye.z + f.z * depth + r.z * ox + u.z * oy) };
  };
  auto put = [&](const sv::Vec3& q, float kind) {
    road::Vertex v;
    v.x = q.x; v.y = q.y; v.z = q.z; v.kind = kind;
    v.nx = -f.x; v.ny = -f.y; v.nz = -f.z; v.edgeDist = -1.f;
    out.push_back(v);
  };
  auto quad = [&](float x, float y, float qw, float qh, float kind, float depth) {
    if (qw <= 0.f || qh <= 0.f) return;
    const sv::Vec3 a = at(x, y, depth), b = at(x + qw, y, depth);
    const sv::Vec3 c = at(x + qw, y + qh, depth), d = at(x, y + qh, depth);
    put(a, kind); put(b, kind); put(c, kind);
    put(a, kind); put(c, kind); put(d, kind);
  };
  // outer border and dark slab
  quad(lay.panelX - 3.f, lay.panelY - 3.f, lay.panelW + 6.f, lay.panelH + 6.f, 23.f, 1.32f);
  quad(lay.panelX, lay.panelY, lay.panelW, lay.panelH, 22.f, 1.31f);
  for (int i = 0; i < 6; i++) {
    const int col = i % 3, row = i / 3;
    const float x = lay.gridX + col * (lay.tileW + lay.gap), y = lay.gridY + row * (lay.tileH + lay.gap);
    const bool sel = i == gVesselSpawn.last;
    quad(x - 1.f, y - 1.f, lay.tileW + 2.f, lay.tileH + 2.f, sel ? 23.f : 27.f, 1.29f);
    quad(x, y, lay.tileW, lay.tileH, sel ? 25.f : 24.f, 1.28f);
    const float ix = x + 18.f, iy = y + 12.f, iw = lay.tileW - 36.f, ih = 44.f;
    const float ck = sel ? 27.f : 26.f;
    auto R = [&](float px, float py, float pw, float ph) { quad(ix + px, iy + py, pw, ph, ck, 1.27f); };
    if (i == 0) {  // boat
      R(4.f, 24.f, 108.f, 9.f);
      R(34.f, 12.f, 38.f, 12.f);
      R(52.f, 2.f, 4.f, 10.f);
    } else if (i == 1) {  // kayak
      R(12.f, 20.f, 92.f, 7.f);
      R(54.f, 5.f, 5.f, 34.f);
      R(24.f, 5.f, 11.f, 8.f);
      R(78.f, 30.f, 11.f, 8.f);
    } else if (i == 2) {  // jet ski
      R(10.f, 22.f, 96.f, 9.f);
      R(22.f, 14.f, 38.f, 8.f);
      R(76.f, 11.f, 4.f, 14.f);
      R(66.f, 8.f, 24.f, 3.f);
    } else if (i == 3) {  // car
      R(10.f, 23.f, 96.f, 10.f);
      R(34.f, 11.f, 42.f, 12.f);
      R(16.f, 31.f, 18.f, 9.f);
      R(80.f, 31.f, 18.f, 9.f);
    } else if (i == 4) {  // truck
      R(8.f, 25.f, 100.f, 10.f);
      R(8.f, 11.f, 50.f, 14.f);
      R(66.f, 15.f, 36.f, 10.f);
      R(14.f, 33.f, 16.f, 9.f);
      R(82.f, 33.f, 16.f, 9.f);
    } else {  // bicycle
      auto wheel = [&](float wx) {
        R(wx, 12.f, 3.f, 24.f);
        R(wx + 21.f, 12.f, 3.f, 24.f);
        R(wx, 12.f, 24.f, 3.f);
        R(wx, 33.f, 24.f, 3.f);
      };
      wheel(20.f);
      wheel(72.f);
      R(32.f, 24.f, 52.f, 3.f);
      R(46.f, 10.f, 3.f, 17.f);
      R(55.f, 14.f, 18.f, 3.f);
      R(34.f, 24.f, 3.f, 13.f);
    }
  }
}
}  // namespace

void Game::makeRoads() {
  road::clear();
  roadChart = 0;
  if (planet::body != 0 || planet::columnWorld() || planet::foreign) return;
  const planet::D3 n = under();
  double sx, sz;
  W.chart.at(n, sx, sz);
  planet::D3 cx, cz;
  W.chart.axes(n, cx, cz);
  const planet::D3 f = cx * std::sin(yaw) + cz * std::cos(yaw);
  double fx = planet::dot(f, W.chart.X), fz = planet::dot(f, W.chart.Z);
  const double fl = std::hypot(fx, fz);
  if (fl > 1e-9) {
    fx /= fl;
    fz /= fl;
  }
  const double px = fz, pz = -fx;  // to the side of the way you face
  auto at = [&](double ahead, double side) { return road::V2{ sx + fx * ahead + px * side, sz + fz * ahead + pz * side }; };
  road::RoadNetwork& net = road::network();
  net.chart = W.chart;
  net.body = planet::body;
  // the original S-curve control points; De Casteljau at t = 0.5 keeps the exact shape through the shared midpoint node
  const road::V2 s0 = at(8, -62), s1 = at(30, -20), s2 = at(-14, 20), s3 = at(8, 62);
  const road::V2 mid = s0 * 0.125 + s1 * 0.375 + s2 * 0.375 + s3 * 0.125;
  const road::V2 l1 = (s0 + s1) * 0.5, l2 = (s0 + s1 * 2 + s2) * 0.25;
  const road::V2 r1 = (s1 + s2 * 2 + s3) * 0.25, r2 = (s2 + s3) * 0.5;
  const int n0 = net.addNode(s0), n1 = net.addNode(mid), n2 = net.addNode(s3), n3 = net.addNode(at(56, 0));
  // the T junction gets all three procedural markings; per-node rules are optional (see RoadNetwork::setMarking)
  net.setMarking(n1, road::kMarkTurnArcs | road::kMarkStopBars | road::kMarkHatch);
  net.addSegment(n0, n1, l1, l2, 3.5, 0.10, 1.5, 0);   // S-curve, left half, two-lane
  net.addSegment(n1, n2, r1, r2, 3.5, 0.10, 1.5, 0);   // S-curve, right half
  net.addSegment(n1, n3, at(20, 4), at(42, -4), 3.5, 0.10, 1.5, 0);  // branch, T junction at the midpoint
  net.build();
  updateRoadMesh();
}

void Game::updateRoadMesh() {
  if (!beach.ROADVstage.b) return;  // before Beach::init: planetFrame() calls this on the first frame
  road::RoadNetwork& net = road::network();
  std::vector<road::Vertex> v;
  road::buildMesh(W.chart, W.datum, v);
  // marking editor anchor dots on the selected pad or segment; lane-rule mode shows cyan approach lanes and the
  // selected lane in green (vertex kinds 6, 10 and 12)
  if (gRoadEdit.on) {
    auto dot = [&](double x, double z, float kind, double hs) {
      double y = net.finalLocal(x, z, true);
      double vx = x, vz = z;
      if (net.chart.id != W.chart.id) W.chart.at(net.chart.dir(x, z), vx, vz);
      const float fy = float(y - W.datum + 0.08), fhs = float(hs);
      road::Vertex a, b, c, d;
      a.kind = b.kind = c.kind = d.kind = kind;
      a.nx = b.nx = c.nx = d.nx = 0.f;
      a.ny = b.ny = c.ny = d.ny = 1.f;
      a.nz = b.nz = c.nz = d.nz = 0.f;
      a.edgeDist = b.edgeDist = c.edgeDist = d.edgeDist = -1.f;
      a.x = float(vx) - fhs; a.y = fy; a.z = float(vz) - fhs;
      b.x = float(vx) + fhs; b.y = fy; b.z = float(vz) - fhs;
      c.x = float(vx) - fhs; c.y = fy; c.z = float(vz) + fhs;
      d.x = float(vx) + fhs; d.y = fy; d.z = float(vz) + fhs;
      v.push_back(a); v.push_back(b); v.push_back(c);
      v.push_back(b); v.push_back(d); v.push_back(c);
    };
    if (gRoadEdit.ruleMode) {
      for (size_t si = 0; si < net.segs.size(); si++) {
        const road::RoadSegment& sg = net.segs[si];
        if (sg.sample.size() < 2) continue;
        for (size_t li = 0; li < sg.lanes.size(); li++) {
          const int nd = sg.lanes[li].dir > 0 ? sg.node1 : sg.node0;
          if (nd < 0 || nd >= int(net.nodes.size())) continue;
          road::V2 p;
          if (!net.laneArrowPoint(nd, int(si), int(li), p)) continue;
          const bool selected = nd == gRoadEdit.ruleNode && int(si) == gRoadEdit.ruleSeg &&
                                int(li) == gRoadEdit.ruleLane;
          dot(p.x, p.z, selected ? 12.f : 10.f, selected ? 0.32 : 0.20);
        }
      }
    } else if (gRoadEdit.segMode) {
      for (size_t si = 0; si < net.segs.size(); si++) {
        const road::RoadSegment& sg = net.segs[si];
        for (int k = 0; k <= 4; k++) {
          const double s = sg.length * k / 4.0;
          for (int side = -1; side <= 1; side += 2) {
            road::V2 p;
            road::MarkPoint mp;
            mp.target = int(si); mp.segment = true; mp.splitShift = s; mp.lateralW = side * sg.halfWidth * 0.85;
            if (net.resolveAnchor(mp, p)) dot(p.x, p.z, 6.f, 0.16);
          }
        }
      }
    } else if (gRoadEdit.node >= 0) {
      const std::vector<road::PadArm> arms = net.nodeArms(gRoadEdit.node);
      for (size_t ai = 0; ai < arms.size(); ai++) {
        for (int k = -1; k <= 1; k++) {
          road::V2 p;
          road::MarkPoint mp;
          mp.target = gRoadEdit.node; mp.approach = int(ai); mp.lateralW = k * arms[ai].halfWidth;
          if (net.resolveAnchor(mp, p)) dot(p.x, p.z, 6.f, 0.16);
        }
      }
    }
  }
  // driveable traffic boxes: simple painted bodies at the live traffic car poses
  if (gRoadTrafficOn) {
    for (const road::TrafficAgent& car : gRoadTraffic.agents) {
      if (!car.active || car.finished) continue;
      const double fx = std::cos(car.yaw), fz = std::sin(car.yaw), lx = -fz, lz = fx;
      const double bot = car.y + 0.16, top = bot + 1.25;
      const double hb = 2.0, ht = 0.82;
      auto corner = [&](double f, double t, double h) {
        const double x = car.x + fx * f + lx * t, z = car.z + fz * f + lz * t;
        double vx = x, vz = z;
        if (net.chart.id != W.chart.id) W.chart.at(net.chart.dir(x, z), vx, vz);
        road::Vertex o;
        o.x = float(vx); o.y = float(h - W.datum); o.z = float(vz);
        o.kind = 8.f; o.nx = 0.f; o.ny = 1.f; o.nz = 0.f; o.edgeDist = -1.f;
        return o;
      };
      const road::Vertex b0 = corner(-hb, -ht, bot), b1 = corner(hb, -ht, bot), b2 = corner(-hb, ht, bot), b3 = corner(hb, ht, bot);
      const road::Vertex t0 = corner(-hb, -ht, top), t1 = corner(hb, -ht, top), t2 = corner(-hb, ht, top), t3 = corner(hb, ht, top);
      auto q = [&](const road::Vertex& a, const road::Vertex& b, const road::Vertex& c, const road::Vertex& d) {
        v.push_back(a); v.push_back(b); v.push_back(c);
        v.push_back(b); v.push_back(d); v.push_back(c);
      };
      q(b0, b1, t0, t1);
      q(b2, b3, t2, t3);
      q(b0, b2, t0, t2);
      q(b1, b3, t1, t3);
      q(t0, t1, t2, t3);
    }
  }
  // live road tool preview: pending road geometry lines and the snapped point marker
  if (gRoadPreview.active) {
    auto pv = [&](double x, double h, double z, float kind) {
      road::Vertex o;
      o.x = float(x); o.y = float(h - W.datum); o.z = float(z);
      o.kind = kind; o.nx = 0.f; o.ny = 1.f; o.nz = 0.f; o.edgeDist = -1.f;
      return o;
    };
    for (const RoadPreviewLine& ln : gRoadPreview.lines) {
      for (size_t i = 0; i + 1 < ln.pts.size() && i + 1 < ln.hs.size(); i++) {
        const road::V2 a = ln.pts[i], b = ln.pts[i + 1];
        const double dx = b.x - a.x, dz = b.z - a.z;
        const double l = std::hypot(dx, dz);
        if (l < 1e-4) continue;
        const double px = -dz / l * 0.16, pz = dx / l * 0.16;
        const double ha = ln.hs[i] + 0.18, hb = ln.hs[i + 1] + 0.18;
        const road::Vertex aL = pv(a.x + px, ha, a.z + pz, float(ln.kind));
        const road::Vertex aR = pv(a.x - px, ha, a.z - pz, float(ln.kind));
        const road::Vertex bL = pv(b.x + px, hb, b.z + pz, float(ln.kind));
        const road::Vertex bR = pv(b.x - px, hb, b.z - pz, float(ln.kind));
        v.push_back(aR); v.push_back(bR); v.push_back(aL);
        v.push_back(bR); v.push_back(bL); v.push_back(aL);
      }
    }
    for (const RoadPreviewMarker& m : gRoadPreview.markers) {
      const float kind = 10.f;
      auto square = [&](road::V2 p, double y, float hs) {
        const road::Vertex a = pv(p.x - hs, y, p.z - hs, kind), b = pv(p.x + hs, y, p.z - hs, kind);
        const road::Vertex c = pv(p.x - hs, y, p.z + hs, kind), d = pv(p.x + hs, y, p.z + hs, kind);
        v.push_back(a); v.push_back(b); v.push_back(c);
        v.push_back(b); v.push_back(d); v.push_back(c);
      };
      const double ground = m.ground, deck = m.h;
      const double top = deck > ground + 0.4 ? deck : ground;
      if (deck > ground + 0.4) {
        // vertical stem from the ground to the elevated deck point
        const double y0 = ground + 0.12, y1 = deck + 0.05;
        const float sw = 0.07f;
        for (int axis = 0; axis < 2; axis++) {
          const double ox = axis == 0 ? sw : 0.0, oz = axis == 0 ? 0.0 : sw;
          const road::Vertex p0 = pv(m.p.x - ox, y0, m.p.z - oz, kind), p1 = pv(m.p.x + ox, y0, m.p.z + oz, kind);
          const road::Vertex p2 = pv(m.p.x - ox, y1, m.p.z - oz, kind), p3 = pv(m.p.x + ox, y1, m.p.z + oz, kind);
          v.push_back(p0); v.push_back(p1); v.push_back(p2);
          v.push_back(p1); v.push_back(p3); v.push_back(p2);
          v.push_back(p2); v.push_back(p1); v.push_back(p0);
          v.push_back(p2); v.push_back(p3); v.push_back(p1);
        }
        square(m.p, ground + 0.24, 0.20f);
      }
      square(m.p, top + 0.26, 0.34f);
    }
  }
  appendVesselDemoModels(W.chart, W.datum, v);
  appendSpawnedLandModels(W.chart, W.datum, v);
  appendVesselSpawnPanel(*this, v);
  double bb[4] = { 0, 0, 0, 0 };
  std::vector<road::GpuSample> gs = net.gpuSamples(W.chart, W.datum, bb);
  const std::vector<road::GpuSample> marks = net.gpuMarks(W.chart, W.datum);
  const uint32_t markStart = uint32_t(gs.size());
  gs.insert(gs.end(), marks.begin(), marks.end());
  beach.setRoads(v, gs, bb[0], bb[1], bb[2], bb[3], markStart, uint32_t(marks.size()));
  // when the road tunnel mouths change, let the engine upload the portal mask again on the next frame
  uint64_t portalSig = 1469598103934665603ull;
  if (net.chart.id == W.chart.id) {
    for (size_t si = 0; si < net.segs.size(); si++) {
      const road::RoadSegment& sg = net.segs[si];
      const int n = int(sg.sample.size());
      for (int i = 0; i < n; i++) {
        const road::Sample& sm = sg.sample[size_t(i)];
        if (sm.mode != road::kSurfaceTunnel) continue;
        portalSig = (portalSig ^ (uint64_t(si) * 1315423911ull + uint64_t(i))) * 1099511628211ull;
      }
    }
  }
  if (portalSig != gRoadPortalSig) {
    gRoadPortalSig = portalSig;
    sandboxPortalWin[1] = ~0ull;
  }
  roadChart = W.chart.id;
}

// CPU raycast onto H_final in the view chart: march the look ray and bisect the first crossing of the road/terrain surface
bool Game::roadRaycast(double& outX, double& outZ, float maxDist) const {
  if (!beach.live() || planet::body != 0 || planet::columnWorld() || planet::foreign) return false;
  const planet::D3 up = W.chart.dir(eye.x, eye.z);
  planet::D3 cx, cz;
  W.chart.axes(up, cx, cz);
  const Vec3 f = fwd();
  const double dx = cx.x * f.x + up.x * f.y + cz.x * f.z;
  const double dy = cx.y * f.x + up.y * f.y + cz.y * f.z;
  const double dz = cx.z * f.x + up.z * f.y + cz.z * f.z;
  const double ox = eye.x, oy = eye.y + W.datum, oz = eye.z;
  auto surface = [&](double x, double z) {
    const planet::D3 n = W.chart.dir(x, z);
    return road::height(n, planet::height(n));
  };
  auto above = [&](double t) { return oy + dy * t - surface(ox + dx * t, oz + dz * t); };
  const double step = 0.35;
  double tPrev = 0, fPrev = above(0);
  if (fPrev <= 0) {
    outX = ox;
    outZ = oz;
    return true;
  }
  for (double t = step; t <= double(maxDist) + 1e-9; t += step) {
    const double ft = above(t);
    if (ft <= 0) {
      double a = tPrev, b = t;
      for (int i = 0; i < 18; i++) {
        const double m = 0.5 * (a + b);
        if (above(m) > 0) a = m;
        else b = m;
      }
      outX = ox + dx * b;
      outZ = oz + dz * b;
      return true;
    }
    tPrev = t;
    fPrev = ft;
  }
  (void)fPrev;
  return false;
}

// live preview of the active road tool: snapped aim point, snap type, elevation and pending geometry
void Game::updateRoadPreview() {
  road::RoadNetwork& net = road::network();
  std::vector<RoadPreviewLine> lines;
  std::vector<RoadPreviewMarker> markers;
  char info[200] = {};
  bool active = false;
  double rx = 0, rz = 0;
  const bool aimed = roadRaycast(rx, rz);
  const road::V2 raw{ rx, rz };
  const road::SnapSettings& snap = gRoadBuild.snap;
  const double elev = gRoadBuild.elev;
  const int mode = gRoadBuild.mode;
  const road::RoadType& selType = road::roadTypeAt(gRoadBuild.roadType);
  char typeLabel[64] = {};
  snprintf(typeLabel, sizeof typeLabel, "%s %d+%d", selType.name, selType.forward, selType.backward);
  auto terrainOf = [&](road::V2 p) { return planet::height(net.chart.dir(p.x, p.z)); };
  auto pointH = [&](const road::SnapResult& r) {
    if (r.onNode && r.node >= 0 && r.node < int(net.nodes.size())) return net.nodes[size_t(r.node)].h;
    if (r.onSegment) return net.finalLocal(r.p.x, r.p.z, true);
    return terrainOf(r.p) + elev;
  };
  auto addMarker = [&](road::V2 p, double h) {
    RoadPreviewMarker m;
    m.p = p;
    m.h = h;
    m.ground = terrainOf(p);
    markers.push_back(m);
  };
  auto addLine = [&](std::vector<road::V2> pts, std::vector<double> hs, int kind = 9) {
    if (pts.size() < 2 || pts.size() != hs.size()) return;
    RoadPreviewLine l;
    l.pts = std::move(pts);
    l.hs = std::move(hs);
    l.kind = kind;
    lines.push_back(std::move(l));
  };
  auto addWidth = [&](const std::vector<road::V2>& pts, const std::vector<double>& hs, double hw, int kind) {
    if (!(hw > 0.01) || pts.size() < 2) return;
    std::vector<road::V2> L, R;
    L.reserve(pts.size());
    R.reserve(pts.size());
    for (size_t i = 0; i < pts.size(); i++) {
      const road::V2 a = pts[i == 0 ? 0 : i - 1], b = pts[i + 1 < pts.size() ? i + 1 : pts.size() - 1];
      road::V2 d = b - a;
      const double l = road::len2(d);
      d = l > 1e-9 ? d * (1 / l) : road::V2{ 1, 0 };
      const road::V2 n = road::perpLeft(d);
      L.push_back(pts[i] + n * hw);
      R.push_back(pts[i] - n * hw);
    }
    addLine(std::move(L), hs, kind);
    addLine(std::move(R), hs, kind);
  };
  auto addSeg = [&](road::V2 a, double ha, road::V2 b, double hb, int kind = 9, double hw = 0) {
    const std::vector<road::V2> pts{ a, b };
    const std::vector<double> hs{ ha, hb };
    addLine(pts, hs, kind);
    addWidth(pts, hs, hw, kind);
  };
  auto addCurve = [&](road::V2 p0, road::V2 p1, road::V2 p2, road::V2 p3, double h0, double h1, int kind = 9,
                      double hw = 0) {
    std::vector<road::V2> pts;
    std::vector<double> hs;
    const int N = 28;
    for (int i = 0; i <= N; i++) {
      const double t = double(i) / N, u = 1.0 - t;
      const road::V2 pt = p0 * (u * u * u) + p1 * (3 * u * u * t) + p2 * (3 * u * t * t) + p3 * (t * t * t);
      pts.push_back(pt);
      hs.push_back(h0 + (h1 - h0) * t);
    }
    double len = 0;
    for (size_t i = 0; i + 1 < pts.size(); i++) len += road::len2(pts[i + 1] - pts[i]);
    addLine(pts, hs, kind);
    addWidth(pts, hs, hw, kind);
    return len;
  };

  if (!aimed) {
    snprintf(info, sizeof info, "Road preview: aim at the ground within reach.");
  } else if (mode == road::kUpgradeRoad || mode == road::kDeleteRoad) {
    active = true;
    const int hit = net.segmentAt(raw, 2.5);
    road::SnapSettings ts = snap;
    ts.nodes = false; ts.segments = true; ts.angles = false; ts.guidelines = false; ts.grid = false;
    const road::SnapResult r = hit >= 0 ? net.snapQuery(raw, ts) : net.snapQuery(raw, snap, nullptr);
    const double h = pointH(r);
    addMarker(r.p, h);
    if (hit >= 0) {
      const road::RoadSegment& sg = net.segs[size_t(hit)];
      const int n = int(sg.sample.size());
      const int step = std::max(1, n / 20);
      const int kind = mode == road::kUpgradeRoad ? 12 : 11;
      std::vector<road::V2> lp, rp;
      std::vector<double> lh, rh;
      for (int i = 0; i < n; i += step) {
        const road::Sample& sm = sg.sample[size_t(i)];
        const double off = sg.halfWidth + 0.45;
        lp.push_back({ sm.x + sm.nx * off, sm.z + sm.nz * off }); lh.push_back(sm.h);
        rp.push_back({ sm.x - sm.nx * off, sm.z - sm.nz * off }); rh.push_back(sm.h);
      }
      if (n > 1 && (n - 1) % step != 0) {
        const road::Sample& sm = sg.sample[size_t(n - 1)];
        const double off = sg.halfWidth + 0.45;
        lp.push_back({ sm.x + sm.nx * off, sm.z + sm.nz * off }); lh.push_back(sm.h);
        rp.push_back({ sm.x - sm.nx * off, sm.z - sm.nz * off }); rh.push_back(sm.h);
      }
      addLine(lp, lh, kind);
      addLine(rp, rh, kind);
      if (mode == road::kUpgradeRoad) {
        const int count = road::roadTypeCount();
        const int nextType = (sg.type + 1 + count) % count;
        const road::RoadType& nt = road::roadTypeAt(nextType);
        snprintf(info, sizeof info, "upgrade | seg %d -> %s %d+%d (%.1f m) | snap: %s | point %.1f, %.1f | elevation %.1f m (%+.1f)",
                 hit, nt.name, nt.forward, nt.backward, nt.halfWidth * 2.0, snapLabel(r), r.p.x, r.p.z, h, elev);
      } else {
        snprintf(info, sizeof info, "delete | segment %d length %.1f m | snap: %s | point %.1f, %.1f | elevation %.1f m (%+.1f)",
                 hit, sg.length, snapLabel(r), r.p.x, r.p.z, h, elev);
      }
    } else {
      snprintf(info, sizeof info, "%s | aim at a road segment | snap: %s | point %.1f, %.1f | elevation %.1f m (%+.1f)",
               roadModeName(mode), snapLabel(r), r.p.x, r.p.z, h, elev);
    }
  } else if (mode == road::kPlaceFreeform || mode == road::kPlaceStraight) {
    active = true;
    if (gRoadBuild.clicks == 0) {
      const road::SnapResult r = net.snapQuery(raw, snap, nullptr);
      const double h = pointH(r);
      addMarker(r.p, h);
      snprintf(info, sizeof info, "%s %s | snap: %s | point %.1f, %.1f | elevation %.1f m (%+.1f offset) | click start",
               roadModeName(mode), typeLabel, snapLabel(r), r.p.x, r.p.z, h, elev);
    } else {
      const road::SnapResult r = net.snapQuery(raw, snap, &gRoadBuild.pts[0]);
      const double h1 = pointH(r);
      const road::V2 p0 = gRoadBuild.pts[0], p3 = r.p;
      const double h0 = gRoadBuild.h[0];
      const double dl = road::len2(p3 - p0);
      double len = 0;
      if (dl >= 1.0) {
        road::V2 p1, p2;
        if (mode == road::kPlaceStraight) {
          p1 = p0 + (p3 - p0) * (1.0 / 3.0);
          p2 = p0 + (p3 - p0) * (2.0 / 3.0);
        } else {
          const road::V2 dir = (p3 - p0) * (1 / dl);
          const road::V2 t0 = gRoadBuild.nodes[0] >= 0 ? net.nodeTangent(gRoadBuild.nodes[0], p3) : dir;
          const road::V2 t1 = r.onNode && r.node >= 0 ? net.nodeTangent(r.node, p0) : dir * -1.0;
          const double handle = std::clamp(dl * 0.36, 1.0, 60.0);
          p1 = p0 + t0 * handle;
          p2 = p3 + t1 * handle;
        }
        len = addCurve(p0, p1, p2, p3, h0, h1, 9, selType.halfWidth);
      }
      addMarker(p0, h0);
      addMarker(p3, h1);
      snprintf(info, sizeof info, "%s %s | snap: %s | point %.1f, %.1f | elevation %.1f m (%+.1f offset) | %s",
               roadModeName(mode), typeLabel, snapLabel(r), r.p.x, r.p.z, h1, elev,
               dl < 1.0 ? "same node: pick another end" : "click end");
      if (dl >= 1.0) {
        snprintf(info, sizeof info, "%s %s | snap: %s | point %.1f, %.1f | elevation %.1f m (%+.1f offset) | length %.1f m | click end",
                 roadModeName(mode), typeLabel, snapLabel(r), r.p.x, r.p.z, h1, elev, len);
      }
    }
  } else if (mode == road::kPlaceCurved) {
    active = true;
    if (gRoadBuild.clicks == 0) {
      const road::SnapResult r = net.snapQuery(raw, snap, nullptr);
      const double h = pointH(r);
      addMarker(r.p, h);
      snprintf(info, sizeof info, "curved %s | snap: %s | point %.1f, %.1f | elevation %.1f m (%+.1f offset) | click start",
               typeLabel, snapLabel(r), r.p.x, r.p.z, h, elev);
    } else if (gRoadBuild.clicks == 1) {
      const road::SnapResult r = net.snapQuery(raw, snap, &gRoadBuild.pts[0], false);
      const road::V2 p0 = gRoadBuild.pts[0];
      const double h0 = gRoadBuild.h[0], hb = terrainOf(r.p) + elev;
      const double len = road::len2(r.p - p0);
      addSeg(p0, h0, r.p, hb, 9, selType.halfWidth);
      addMarker(p0, h0);
      addMarker(r.p, hb);
      snprintf(info, sizeof info, "curved %s | snap: %s | point %.1f, %.1f | elevation %.1f m (%+.1f offset) | bend %.1f m | click bend",
               typeLabel, snapLabel(r), r.p.x, r.p.z, hb, elev, len);
    } else {
      const road::SnapResult r = net.snapQuery(raw, snap, &gRoadBuild.pts[0]);
      const road::V2 p0 = gRoadBuild.pts[0], bend = gRoadBuild.pts[1], p3 = r.p;
      const double h0 = gRoadBuild.h[0], h1 = pointH(r), hb = terrainOf(bend) + elev;
      const double dl = road::len2(p3 - p0);
      double len = 0;
      if (dl >= 1.0) {
        const road::V2 p1 = p0 + (bend - p0) * (2.0 / 3.0);
        const road::V2 p2 = p3 + (bend - p3) * (2.0 / 3.0);
        len = addCurve(p0, p1, p2, p3, h0, h1, 9, selType.halfWidth);
      }
      addMarker(p0, h0);
      addMarker(bend, hb);
      addMarker(p3, h1);
      snprintf(info, sizeof info, "curved %s | snap: %s | point %.1f, %.1f | elevation %.1f m (%+.1f offset) | curve %.1f m | click end",
               typeLabel, snapLabel(r), r.p.x, r.p.z, h1, elev, len);
    }
  } else if (mode == road::kPlaceGrid) {
    active = true;
    if (gRoadBuild.clicks == 0) {
      const road::SnapResult r = net.snapQuery(raw, snap, nullptr);
      const double h = pointH(r);
      addMarker(r.p, h);
      snprintf(info, sizeof info, "grid %s | snap: %s | point %.1f, %.1f | elevation %.1f m (%+.1f offset) | click corner",
               typeLabel, snapLabel(r), r.p.x, r.p.z, h, elev);
    } else if (gRoadBuild.clicks == 1) {
      const road::SnapResult r = net.snapQuery(raw, snap, &gRoadBuild.pts[0], false);
      const road::V2 a = gRoadBuild.pts[0];
      const double h0 = gRoadBuild.h[0], hb = terrainOf(r.p) + elev;
      const double w = road::len2(r.p - a);
      addSeg(a, h0, r.p, hb, 9, selType.halfWidth);
      addMarker(a, h0);
      addMarker(r.p, hb);
      snprintf(info, sizeof info, "grid %s | snap: %s | point %.1f, %.1f | elevation %.1f m (%+.1f offset) | width %.1f m | click width",
               typeLabel, snapLabel(r), r.p.x, r.p.z, hb, elev, w);
    } else {
      const road::SnapResult r = net.snapQuery(raw, snap, &gRoadBuild.pts[0], false);
      const road::V2 a = gRoadBuild.pts[0], b = gRoadBuild.pts[1];
      const road::V2 w = b - a;
      const double wl = road::len2(w);
      const double h0 = gRoadBuild.h[0], h1 = gRoadBuild.h[1];
      const double hn = terrainOf(r.p) + elev;
      if (wl < 2.0) {
        addMarker(r.p, hn);
        snprintf(info, sizeof info, "grid | snap: %s | point %.1f, %.1f | elevation %.1f m (%+.1f offset) | width too short",
                 snapLabel(r), r.p.x, r.p.z, hn, elev);
      } else {
        const road::V2 dirW = w * (1 / wl);
        const road::V2 n = road::perpLeft(dirW);
        const double side = road::dot2(r.p - a, n) >= 0 ? 1.0 : -1.0;
        double L = std::fabs(road::dot2(r.p - a, n));
        if (snap.grid && snap.gridSpacing > 0.01) L = std::max(2.0, std::round(L / snap.gridSpacing) * snap.gridSpacing);
        const road::V2 c2 = b + n * (side * L), c3 = a + n * (side * L);
        const double h2 = terrainOf(c2) + elev, h3 = terrainOf(c3) + elev;
        addSeg(a, h0, b, h1, 9, selType.halfWidth);
        addSeg(b, h1, c2, h2, 9, selType.halfWidth);
        addSeg(c2, h2, c3, h3, 9, selType.halfWidth);
        addSeg(c3, h3, a, h0, 9, selType.halfWidth);
        addMarker(a, h0);
        addMarker(b, h1);
        addMarker(r.p, hn);
        snprintf(info, sizeof info, "grid %s | snap: %s | point %.1f, %.1f | elevation %.1f m (%+.1f offset) | block %.1f x %.1f m | click length",
                 typeLabel, snapLabel(r), r.p.x, r.p.z, hn, elev, wl, L);
      }
    }
  }

  // hash the preview so the road mesh rebuilds only when it changes
  uint64_t sig = 1469598103934665603ull;
  auto mix = [&](int64_t v) { sig = (sig ^ uint64_t(v)) * 1099511628211ull; };
  mix(mode); mix(gRoadBuild.clicks); mix(active ? 1 : 0); mix(gRoadBuild.roadType);
  mix(int64_t(std::llround(elev * 1000)));
  mix((snap.nodes ? 1 : 0) | (snap.segments ? 2 : 0) | (snap.angles ? 4 : 0) | (snap.grid ? 8 : 0) | (snap.guidelines ? 16 : 0));
  for (const RoadPreviewLine& l : lines) {
    mix(l.kind); mix(int64_t(l.pts.size()));
    for (size_t i = 0; i < l.pts.size(); i++) {
      mix(int64_t(std::llround(l.pts[i].x * 1000)));
      mix(int64_t(std::llround(l.pts[i].z * 1000)));
      if (i < l.hs.size()) mix(int64_t(std::llround(l.hs[i] * 1000)));
    }
  }
  for (const RoadPreviewMarker& m : markers) {
    mix(int64_t(std::llround(m.p.x * 1000)));
    mix(int64_t(std::llround(m.p.z * 1000)));
    mix(int64_t(std::llround(m.h * 1000)));
    mix(int64_t(std::llround(m.ground * 1000)));
  }
  for (const char* p = info; *p; p++) mix(uint8_t(*p));
  if (sig == gRoadPreview.sig) return;
  gRoadPreview.sig = sig;
  gRoadPreview.active = active;
  gRoadPreview.lines.swap(lines);
  gRoadPreview.markers.swap(markers);
  snprintf(roadToolInfo, sizeof roadToolInfo, "%s", info);
  updateRoadMesh();
}

// road placement and edit tool (F6) and the marking editor (F8). In road mode keys 1-6 select freeform, straight, curved,
// grid, upgrade and delete, T cycles the road type, PageUp/PageDown change the elevation offset, [ and ] change the elevation
// step, G/H/J toggle grid, angle and guideline snapping, LMB applies the tool, RMB clears the pending points, F7 cycles
// junction markings.
// In marking mode LMB makes a line, Shift+LMB a crosswalk, Alt+LMB adds filler points (Alt+RMB closes them), Ctrl+drag
// moves an anchor, Ctrl+L switches to segment anchors, Ctrl+Space cycles overlapping marks, the wheel cycles styles,
// Ctrl+Alt+LMB copies or applies a template, and RMB cancels the pending shape.

void Game::roadTool(float dt) {
  weatherEventsOn(*this, dt);
  const bool canVessel = !plays() && !menuOpen && !editing && !dive.on && planet::body == 0 &&
                         !planet::columnWorld() && !planet::foreign && beach.live();
  if (canVessel) applyVesselSeaState(*this);
  else waves = set_[Settings::WAVES];
  if (in.hit[VK_F11]) {
    in.hit[VK_F11] = false;
    if (gVesselDemo.on) {
      if (gVesselSpawn.show && gSpawns.empty()) {
        gVesselSpawn.show = false;
        gVesselDemo.on = false;
        gVesselSpawn.active = -1;
        gRoadPreview.active = false;
        roadToolInfo[0] = 0;
        if (gVesselDemo.saved) {
          eye = gVesselDemo.savedEye;
          vel = gVesselDemo.savedVel;
          yaw = gVesselDemo.savedYaw;
          pitch = gVesselDemo.savedPitch;
          roll = gVesselDemo.savedRoll;
          fly = gVesselDemo.savedFly;
          gVesselDemo.saved = false;
        }
        if (!testing && !menuOpen && !editing) capture(true);
        updateRoadMesh();
      } else {
        gVesselSpawn.show = !gVesselSpawn.show;
        if (!testing) capture(!gVesselSpawn.show);
        gVesselSpawn.prevDown = false;
      }
    } else if (!canVessel) {
      tell("Vehicle spawner needs the home sandbox on the sea.", 3.f);
    } else {
      if (!gVesselDemo.saved) {
        gVesselDemo.saved = true;
        gVesselDemo.savedEye = eye;
        gVesselDemo.savedVel = vel;
        gVesselDemo.savedYaw = yaw;
        gVesselDemo.savedPitch = pitch;
        gVesselDemo.savedRoll = roll;
        gVesselDemo.savedFly = fly;
      }
      gVesselDemo.on = true;
      gVesselSpawn.show = true;
      gVesselSpawn.prevDown = false;
      gVesselSpawn.spawnCooldown = 0.0;
      if (!testing) capture(false);
      roadToolOn = false;
      gRoadEdit.on = false;
      gRoadEdit.ruleMode = false;
      gRoadEdit.node = -1;
      gRoadPreview.active = false;
      gRoadPreview.lines.clear();
      gRoadPreview.markers.clear();
      gRoadPreview.sig = 0;
      gRoadTrafficOn = false;
      gRoadTraffic.clear();
      updateRoadMesh();
      tell("Click a vehicle icon to spawn it. F11 hides this window.", 4.f);
    }
  }
  if (gVesselDemo.on) {
    if (!canVessel) {
      gVesselSpawn.show = false;
      gVesselSpawn.prevDown = false;
      gVesselDemo.on = false;
      gVesselSpawn.active = -1;
      gSpawns.clear();
      if (gVesselDemo.saved) {
        eye = gVesselDemo.savedEye;
        vel = gVesselDemo.savedVel;
        yaw = gVesselDemo.savedYaw;
        pitch = gVesselDemo.savedPitch;
        roll = gVesselDemo.savedRoll;
        fly = gVesselDemo.savedFly;
        gVesselDemo.saved = false;
      }
      if (!testing && !menuOpen && !editing) capture(true);
      roadToolInfo[0] = 0;
      updateRoadMesh();
      return;
    }
    pollVesselSpawnWindow();
    gVesselSpawn.spawnCooldown -= double(dt);
    if (gVesselSpawn.want >= 0 && gVesselSpawn.spawnCooldown <= 0.0) {
      const int want = gVesselSpawn.want;
      gVesselSpawn.want = -1;
      bool made = false;
      if (want >= 0 && want <= 2) {
        sandbox::AnalyticAdapter world(0);
        sv::WorldWaterQuery water(world, waves, 0.0);
        fillVesselWater(*this, world, water);
        const planet::D3 n = under();
        sandbox::PlanetAnchor found{};
        if (sv::findOpenWater(world, water, sandbox::PlanetAnchor{ n.x, n.y, n.z, 0.0 }, found)) {
          sv::WaterSample ws;
          if (water.sampleWater(found, 0.0, ws) && ws.valid) {
            double axA[3] = {}, azA[3] = {};
            world.axesAt(found, axA, azA);
            const sv::Vec3 dir = sv::normalized(sv::Vec3{ found.nx, found.ny, found.nz });
            const sv::Vec3 forward = sv::normalized(sv::Vec3{ axA[0], axA[1], axA[2] });
            const sv::VesselSpec spec = want == 0 ? sv::makeBoatSpec()
                                          : want == 1 ? sv::makeKayakSpec() : sv::makeJetSkiSpec();
            SpawnedVehicle sp;
            sp.kind = want;
            sp.vessel.setSpec(spec);
            const double hullOrigin = spec.type == sv::VesselType::JetSki ? 0.05 : 0.0;
            const double anchorHeight = ws.height + hullOrigin + spec.hull.comLocal.z;
            sp.vessel.reset({ found.nx, found.ny, found.nz, anchorHeight },
                            sv::orientationFromUpForward(dir, forward), uint64_t(1000 + gSpawns.size()), 0);
            gSpawns.push_back(std::move(sp));
            made = true;
          }
        }
        if (!made) tell("No open water near here. Move closer to the sea.", 3.f);
      } else if (want >= 3 && want <= 5) {
        SpawnedVehicle sp;
        sp.kind = want;
        sp.x = double(eye.x) + std::sin(yaw) * 4.0;
        sp.z = double(eye.z) + std::cos(yaw) * 4.0;
        sp.y = groundAt(float(sp.x), float(sp.z));
        sp.heading = double(yaw);
        gSpawns.push_back(std::move(sp));
        made = true;
      }
      if (made) {
        gVesselSpawn.active = int(gSpawns.size()) - 1;
        gVesselSpawn.last = want;
        gVesselSpawn.spawnCooldown = 0.35;
        updateRoadMesh();
      }
    }
    if (gSpawns.empty()) {
      roadToolInfo[0] = 0;
      in.key['W'] = in.key['S'] = in.key['A'] = in.key['D'] = false;
      in.key[VK_UP] = in.key[VK_DOWN] = in.key[VK_LEFT] = in.key[VK_RIGHT] = false;
      in.left = in.right = false;
      in.dx = in.dy = 0;
      updateRoadMesh();
      return;
    }
    const int active = std::clamp(gVesselSpawn.active, 0, int(gSpawns.size()) - 1);
    gVesselSpawn.active = active;
    sv::VesselControlInput control;
    if (in.key['W'] || in.key[VK_UP]) control.throttle = 1.0;
    if (in.key['S'] || in.key[VK_DOWN]) control.brake = 1.0;
    if (in.key['A'] || in.key[VK_LEFT]) control.steer += 1.0;
    if (in.key['D'] || in.key[VK_RIGHT]) control.steer -= 1.0;
    control.steer = std::clamp(control.steer, -1.0, 1.0);
    sandbox::AnalyticAdapter world(0);
    sv::WorldWaterQuery water(world, waves, 0.0);
    fillVesselWater(*this, world, water);
    for (int i = 0; i < int(gSpawns.size()); i++) {
      SpawnedVehicle& sp = gSpawns[size_t(i)];
      if (sp.kind <= 2) {
        sv::VesselControlInput in = i == active ? control : sv::VesselControlInput{};
        if (i == active && sp.kind == 1) in.strokeActive = in.throttle > 0.5;
        sp.vessel.step(in, water, double(dt));
      } else if (i == active) {
        const bool truck = sp.kind == 4, bike = sp.kind == 5;
        const double maxSpeed = truck ? 8.0 : bike ? 4.5 : 14.0;
        const double accel = truck ? 4.0 : bike ? 3.0 : 7.0;
        if (control.throttle > 0.0) sp.speed += accel * double(dt);
        else if (control.brake > 0.0) sp.speed -= accel * 1.5 * double(dt);
        else sp.speed *= std::max(0.0, 1.0 - 1.2 * double(dt));
        sp.speed = std::clamp(sp.speed, -maxSpeed * 0.35, maxSpeed);
        if (std::fabs(sp.speed) > 0.01) {
          sp.heading += control.steer * (bike ? 1.8 : 1.0) * double(dt) *
                        std::min(1.0, std::fabs(sp.speed) / 3.0) * (sp.speed >= 0.0 ? 1.0 : -1.0);
          sp.x += std::sin(sp.heading) * sp.speed * double(dt);
          sp.z += std::cos(sp.heading) * sp.speed * double(dt);
          sp.y = groundAt(float(sp.x), float(sp.z));
        }
      }
    }
    SpawnedVehicle& av = gSpawns[size_t(active)];
    if (av.kind >= 3) {
      const double fx = std::sin(av.heading), fz = std::cos(av.heading);
      const float dist = av.kind == 4 ? 9.0f : av.kind == 5 ? 5.0f : 7.0f;
      const float high = av.kind == 4 ? 4.2f : av.kind == 5 ? 2.2f : 3.0f;
      eye = { float(av.x - fx * dist), av.y + high, float(av.z - fz * dist) };
      yaw = float(av.heading);
      pitch = -0.22f;
      snprintf(roadToolInfo, sizeof roadToolInfo, "%s | W/S drive A/D steer F11 vehicle window | %.0f km/h",
               vesselDemoName(av.kind), std::fabs(av.speed) * 3.6);
    } else {
      const sv::Vessel& vessel = av.vessel;
      const sv::VesselState& vs = vessel.state();
      const sv::VesselSpec& as = vessel.spec();
      const sv::Vec3 up = sv::normalized(sv::Vec3{ vs.anchor.nx, vs.anchor.ny, vs.anchor.nz });
      const sv::Vec3 comPos = up * (planet::R + vs.anchor.height);
      const sv::Quat q = sv::normalized(vs.orientation);
      const sv::Vec3 forward = sv::rotate(q, sv::Vec3{ 1, 0, 0 });
      const double dist = as.type == sv::VesselType::Boat ? 7.5 : as.type == sv::VesselType::Kayak ? 5.2 : 4.6;
      const double high = as.type == sv::VesselType::Boat ? 3.0 : as.type == sv::VesselType::Kayak ? 2.0 : 1.8;
      const sv::Vec3 camWorld = comPos - forward * dist + up * high;
      const sv::Vec3 camDir = sv::normalized(camWorld);
      const planet::D3 camD{ camDir.x, camDir.y, camDir.z };
      double vx = 0.0, vz = 0.0;
      W.chart.at(camD, vx, vz);
      eye = { float(vx), float(sv::lengthOf(camWorld) - planet::R - W.datum), float(vz) };
      const planet::D3 upD{ up.x, up.y, up.z }, fwD{ forward.x, forward.y, forward.z };
      planet::D3 ax, az;
      W.chart.axes(upD, ax, az);
      yaw = float(std::atan2(fwD.x * ax.x + fwD.y * ax.y + fwD.z * ax.z,
                             fwD.x * az.x + fwD.y * az.y + fwD.z * az.z));
      pitch = -0.30f;
      const double knots = sv::lengthOf(vs.velocityLocal) * 1.943844;
      snprintf(roadToolInfo, sizeof roadToolInfo, "%s | W/S throttle/brake  A/D steer  F11 vehicle window | %.1f kn",
               vesselDemoName(av.kind), knots);
    }
    roll = 0.f;
    fly = true;
    airborne = false;
    inSpace = false;
    vel = {};
    updateRoadMesh();
    in.key['W'] = in.key['S'] = in.key['A'] = in.key['D'] = false;
    in.key[VK_UP] = in.key[VK_DOWN] = in.key[VK_LEFT] = in.key[VK_RIGHT] = false;
    in.left = in.right = false;
    in.wheel = 0;
    in.dx = in.dy = 0;
    in.hit[VK_F6] = in.hit[VK_F7] = in.hit[VK_F8] = in.hit[VK_F10] = false;
    in.hit['F'] = in.hit[VK_SPACE] = false;
    return;
  }
  (void)dt;
  if (in.hit[VK_F6]) {
    in.hit[VK_F6] = false;
    if (plays() || editing || menuOpen || planet::body != 0 || planet::columnWorld() || planet::foreign || !beach.live()) {
      roadToolOn = false;
      gRoadEdit.on = false;
      gRoadEdit.ruleMode = false;
      gRoadEdit.ruleNode = gRoadEdit.ruleSeg = gRoadEdit.ruleLane = -1;
      gRoadBuild.clicks = 0;
      gRoadPreview.active = false;
      gRoadPreview.lines.clear();
      gRoadPreview.markers.clear();
      gRoadPreview.sig = 0;
      roadToolInfo[0] = 0;
      updateRoadMesh();
      tell("Road tool works on the home sandbox planet, on the ground.", 3.f);
    } else {
      roadToolOn = !roadToolOn;
      roadHasStart = false;
      gRoadEdit.on = false;
      gRoadEdit.ruleMode = false;
      gRoadEdit.ruleNode = gRoadEdit.ruleSeg = gRoadEdit.ruleLane = -1;
      gRoadBuild.clicks = 0;
      gRoadBuild.mode = road::kPlaceFreeform;
      gRoadBuild.roadType = 0;
      gRoadBuild.elev = 0;
      gRoadBuild.elevStep = 3;
      gRoadPreview.active = false;
      gRoadPreview.lines.clear();
      gRoadPreview.markers.clear();
      gRoadPreview.sig = 0;
      roadToolInfo[0] = 0;
      updateRoadMesh();
      roadToolPrevL = in.left;
      roadToolPrevR = in.right;
      tell(roadToolOn ? "Road tool on: 1 freeform, 2 straight, 3 curved, 4 grid, 5 upgrade, 6 delete; T road type; PgUp/PgDn elevation; [ ] step; G grid snap, H angle snap, J guideline snap; RMB clears; F7 markings; F8 marking editor; F6 exits."
                      : "Road tool off.",
           6.f);
    }
  }
  if (!roadToolOn) {
    roadToolPrevL = in.left;
    roadToolPrevR = in.right;
    return;
  }
  if (in.hit[VK_F8]) {
    in.hit[VK_F8] = false;
    if (plays() || editing || menuOpen || planet::body != 0 || planet::columnWorld() || planet::foreign || !beach.live()) {
      tell("The marking editor needs the home sandbox planet.", 3.f);
    } else {
      gRoadEdit.on = !gRoadEdit.on;
      gRoadBuild.clicks = 0;
      gRoadBuild.nodes[0] = gRoadBuild.nodes[1] = gRoadBuild.nodes[2] = -1;
      gRoadPreview.active = false;
      gRoadPreview.lines.clear();
      gRoadPreview.markers.clear();
      gRoadPreview.sig = 0;
      roadToolInfo[0] = 0;
      roadHasStart = false;
      gRoadEdit.hasPending = false;
      gRoadEdit.dragging = false;
      gRoadEdit.fillerPts.clear();
      gRoadEdit.prevL = in.left;
      gRoadEdit.prevR = in.right;
      gRoadEdit.segMode = false;
      gRoadEdit.ruleMode = false;
      gRoadEdit.ruleNode = gRoadEdit.ruleSeg = gRoadEdit.ruleLane = -1;
      if (gRoadEdit.on) {
        double x = 0, z = 0;
        road::RoadNetwork& net = road::network();
        if (roadRaycast(x, z)) {
          int node = -1;
          if (nearestNodeTo(net, road::V2{ x, z }, node)) gRoadEdit.node = node;
          else gRoadEdit.node = net.nodes.empty() ? -1 : 0;
        } else if (!net.nodes.empty()) {
          gRoadEdit.node = 0;
        }
        tell("Marking editor: LMB line, Shift+LMB crosswalk, Alt+LMB filler, Ctrl+L segment, wheel style, R lane rules, RMB cancel, F8 exits.",
             5.f);
      } else {
        tell("Marking editor off.", 2.5f);
      }
      updateRoadMesh();
    }
  }
  if (!gRoadEdit.on) {
    if (in.hit[VK_F7]) {
      in.hit[VK_F7] = false;
      static const uint32_t cycle[] = {
        road::kMarkAll, road::kMarkStopBars | road::kMarkTurnArcs, road::kMarkStopBars | road::kMarkHatch,
        road::kMarkTurnArcs | road::kMarkHatch, road::kMarkStopBars, road::kMarkTurnArcs, road::kMarkHatch, road::kMarkNone,
      };
      constexpr int n = int(sizeof cycle / sizeof cycle[0]);
      int k = 0;
      for (int i = 0; i < n; i++)
        if (cycle[i] == roadMarkPreset) k = (i + 1) % n;
      roadMarkPreset = cycle[k];
      char t[140];
      snprintf(t, sizeof t, "Road tool markings: %s%s%s", roadMarkPreset & road::kMarkTurnArcs ? "turn arcs " : "",
               roadMarkPreset & road::kMarkStopBars ? "stop bars " : "", roadMarkPreset & road::kMarkHatch ? "hatch box" : "");
      tell(roadMarkPreset ? t : "Road tool markings: none", 2.5f);
    }
    if (plays() || editing || menuOpen || planet::body != 0 || planet::columnWorld() || planet::foreign || !beach.live()) {
      if (gRoadPreview.active || roadToolInfo[0]) {
        gRoadPreview.active = false;
        gRoadPreview.lines.clear();
        gRoadPreview.markers.clear();
        gRoadPreview.sig = 0;
        roadToolInfo[0] = 0;
        updateRoadMesh();
      }
      roadToolPrevL = in.left;
      roadToolPrevR = in.right;
      in.left = in.right = false;
      return;
    }
    road::RoadNetwork& net = road::network();
    const bool shift = in.key[VK_SHIFT] != 0;
    // mode selection
    for (int k = 0; k < 6; k++) {
      const char ch = char('1' + k);
      if (in.hit[ch]) {
        in.hit[ch] = false;
        gRoadBuild.mode = k;
        gRoadBuild.clicks = 0;
        gRoadBuild.nodes[0] = gRoadBuild.nodes[1] = gRoadBuild.nodes[2] = -1;
        roadHasStart = false;
        if (k == road::kPlaceGrid && !gRoadBuild.snap.grid) gRoadBuild.snap.grid = true;
        char t[160];
        snprintf(t, sizeof t, "Road tool mode: %s. %s", roadModeName(k),
                 k == road::kUpgradeRoad ? "LMB cycles road type, Shift+LMB reverses." :
                 k == road::kDeleteRoad ? "LMB deletes a segment, Shift+LMB deletes all segments at a node." :
                 k == road::kPlaceCurved ? "LMB start, bend, end." :
                 k == road::kPlaceGrid ? "LMB corner, width, length." :
                 k == road::kPlaceStraight ? "LMB start and end; straight line." : "LMB start and end; follows node tangents.");
        tell(t, 4.f);
      }
    }
    // road type: cycles the lane layouts used for new segments and the preview outline
    if (in.hit['T']) {
      in.hit['T'] = false;
      gRoadBuild.roadType = (gRoadBuild.roadType + 1) % road::roadTypeCount();
      const road::RoadType& rt = road::roadTypeAt(gRoadBuild.roadType);
      char t[140];
      snprintf(t, sizeof t, "Road type: %s (%d+%d lanes, %.1f m wide).", rt.name, rt.forward, rt.backward,
               rt.halfWidth * 2.0);
      tell(t, 2.5f);
    }
    // elevation offset and step
    if (in.hit[VK_PRIOR]) {
      in.hit[VK_PRIOR] = false;
      gRoadBuild.elev = std::clamp(gRoadBuild.elev + gRoadBuild.elevStep, -30.0, 60.0);
      char t[100];
      snprintf(t, sizeof t, "Road elevation offset: %+.1f m (step %.1f m).", gRoadBuild.elev, gRoadBuild.elevStep);
      tell(t, 2.5f);
    }
    if (in.hit[VK_NEXT]) {
      in.hit[VK_NEXT] = false;
      gRoadBuild.elev = std::clamp(gRoadBuild.elev - gRoadBuild.elevStep, -30.0, 60.0);
      char t[100];
      snprintf(t, sizeof t, "Road elevation offset: %+.1f m (step %.1f m).", gRoadBuild.elev, gRoadBuild.elevStep);
      tell(t, 2.5f);
    }
    auto cycleStep = [&](int dir) {
      static const double steps[] = { 1.0, 3.0, 6.0, 12.0 };
      int idx = 1;
      for (int i = 0; i < 4; i++)
        if (std::fabs(steps[i] - gRoadBuild.elevStep) < 0.01) idx = i;
      idx = (idx + dir + 4) % 4;
      gRoadBuild.elevStep = steps[idx];
      char t[100];
      snprintf(t, sizeof t, "Road elevation step: %.1f m.", gRoadBuild.elevStep);
      tell(t, 2.0f);
    };
    if (in.hit[VK_OEM_4]) {
      in.hit[VK_OEM_4] = false;
      cycleStep(-1);
    }
    if (in.hit[VK_OEM_6]) {
      in.hit[VK_OEM_6] = false;
      cycleStep(1);
    }
    // snapping toggles
    if (in.hit['G']) {
      in.hit['G'] = false;
      gRoadBuild.snap.grid = !gRoadBuild.snap.grid;
      tell(gRoadBuild.snap.grid ? "Snap: grid on (8 m)." : "Snap: grid off.", 2.f);
    }
    if (in.hit['H']) {
      in.hit['H'] = false;
      gRoadBuild.snap.angles = !gRoadBuild.snap.angles;
      tell(gRoadBuild.snap.angles ? "Snap: angles on (15 deg)." : "Snap: angles off.", 2.f);
    }
    if (in.hit['J']) {
      in.hit['J'] = false;
      gRoadBuild.snap.guidelines = !gRoadBuild.snap.guidelines;
      tell(gRoadBuild.snap.guidelines ? "Snap: guidelines on." : "Snap: guidelines off.", 2.f);
    }
    const bool pressL = in.left && !roadToolPrevL, pressR = in.right && !roadToolPrevR;
    roadToolPrevL = in.left;
    roadToolPrevR = in.right;
    if (pressR) {
      gRoadBuild.clicks = 0;
      gRoadBuild.nodes[0] = gRoadBuild.nodes[1] = gRoadBuild.nodes[2] = -1;
      roadHasStart = false;
      tell("Road tool: pending points cleared.", 2.f);
    }
    auto heightFor = [&](const road::SnapResult& r) {
      if (r.onNode && r.node >= 0 && r.node < int(net.nodes.size())) return net.nodes[size_t(r.node)].h;
      return planet::height(net.chart.dir(r.p.x, r.p.z)) + gRoadBuild.elev;
    };
    auto resetPending = [&]() {
      gRoadBuild.clicks = 0;
      gRoadBuild.nodes[0] = gRoadBuild.nodes[1] = gRoadBuild.nodes[2] = -1;
      roadHasStart = false;
    };
    if (pressL) {
      double x = 0, z = 0;
      if (!roadRaycast(x, z)) {
        tell("Road tool: aim at the ground within reach.", 2.5f);
      } else {
        const road::V2 raw{ x, z };
        const int mode = gRoadBuild.mode;
        if (mode == road::kUpgradeRoad) {
          const int hitSeg = net.segmentAt(raw, 2.5);
          if (hitSeg < 0) {
            tell("Upgrade: aim at a road segment.", 2.5f);
          } else if (shift) {
            net.reverseSegment(hitSeg);
            updateRoadMesh();
            char t[100];
            snprintf(t, sizeof t, "Upgrade: segment %d reversed.", hitSeg);
            tell(t, 2.5f);
          } else {
            const int count = road::roadTypeCount();
            const int curType = net.segs[size_t(hitSeg)].type;
            const int nextType = (curType + 1 + count) % count;
            net.setSegmentType(hitSeg, nextType);
            updateRoadMesh();
            const road::RoadType& rt = road::roadTypeAt(nextType);
            char t[140];
            snprintf(t, sizeof t, "Upgrade: segment %d -> %s (%d+%d lanes, %.1f m).", hitSeg, rt.name, rt.forward,
                     rt.backward, rt.halfWidth * 2.0);
            tell(t, 2.5f);
          }
        } else if (mode == road::kDeleteRoad) {
          int removed = 0;
          if (shift) {
            removed = net.deleteSegmentsAtNode(raw, 5.0);
            if (removed <= 0) tell("Delete: aim near a road node.", 2.5f);
            else {
              gRoadEdit.node = -1;
              updateRoadMesh();
              char t[100];
              snprintf(t, sizeof t, "Delete: removed %d segment(s) at node.", removed);
              tell(t, 2.5f);
            }
          } else {
            const int hitSeg = net.segmentAt(raw, 2.5);
            if (hitSeg < 0) {
              tell("Delete: aim at a road segment.", 2.5f);
            } else {
              net.deleteSegment(hitSeg);
              gRoadEdit.node = -1;
              updateRoadMesh();
              char t[100];
              snprintf(t, sizeof t, "Delete: segment %d removed (%d nodes, %d segments).", hitSeg, int(net.nodes.size()), int(net.segs.size()));
              tell(t, 2.5f);
            }
          }
        } else if (mode == road::kPlaceFreeform || mode == road::kPlaceStraight) {
          if (gRoadBuild.clicks == 0) {
            const road::SnapResult r = net.snapQuery(raw, gRoadBuild.snap, nullptr);
            gRoadBuild.pts[0] = r.p;
            gRoadBuild.h[0] = heightFor(r);
            gRoadBuild.nodes[0] = r.node;
            gRoadBuild.clicks = 1;
            roadHasStart = true;
            roadStartX = r.p.x;
            roadStartZ = r.p.z;
            char t[140];
            snprintf(t, sizeof t, "Road %s: start set (%s snap, elev %+.1f m). Aim and click end.", roadModeName(mode), snapLabel(r), gRoadBuild.elev);
            tell(t, 2.5f);
          } else {
            const road::SnapResult r = net.snapQuery(raw, gRoadBuild.snap, &gRoadBuild.pts[0]);
            const double h1 = heightFor(r);
            const int id = net.placeSegment(gRoadBuild.pts[0], r.p, 3.5, 0.10, 1.5, roadMarkPreset, gRoadBuild.h[0], h1,
                                           &gRoadBuild.snap, mode == road::kPlaceStraight, gRoadBuild.roadType);
            if (id < 0) {
              tell("Road tool: both clicks hit the same node. Pick another end.", 3.f);
              resetPending();
            } else {
              updateRoadMesh();  // rebuilds the strip mesh and ROADG samples into their staging buffers
              resetPending();
              char t[140];
              snprintf(t, sizeof t, "Road %s: segment %d added (%s snap, %d nodes, %d segments).", roadModeName(mode), id, snapLabel(r),
                       int(net.nodes.size()), int(net.segs.size()));
              tell(t, 2.5f);
            }
          }
        } else if (mode == road::kPlaceCurved) {
          if (gRoadBuild.clicks == 0) {
            const road::SnapResult r = net.snapQuery(raw, gRoadBuild.snap, nullptr);
            gRoadBuild.pts[0] = r.p;
            gRoadBuild.h[0] = heightFor(r);
            gRoadBuild.nodes[0] = r.node;
            gRoadBuild.clicks = 1;
            roadHasStart = true;
            roadStartX = r.p.x;
            roadStartZ = r.p.z;
            char t[140];
            snprintf(t, sizeof t, "Road curved: start set (%s snap, elev %+.1f m). Click bend.", snapLabel(r), gRoadBuild.elev);
            tell(t, 2.5f);
          } else if (gRoadBuild.clicks == 1) {
            const road::SnapResult r = net.snapQuery(raw, gRoadBuild.snap, &gRoadBuild.pts[0], false);
            gRoadBuild.pts[1] = r.p;
            gRoadBuild.clicks = 2;
            char t[100];
            snprintf(t, sizeof t, "Road curved: bend set (%s snap). Click end.", snapLabel(r));
            tell(t, 2.5f);
          } else {
            const road::SnapResult r = net.snapQuery(raw, gRoadBuild.snap, &gRoadBuild.pts[0]);
            const double h1 = heightFor(r);
            const int id = net.placeCurved(gRoadBuild.pts[0], gRoadBuild.pts[1], r.p, 3.5, 0.10, 1.5, roadMarkPreset,
                                           gRoadBuild.h[0], h1, &gRoadBuild.snap, gRoadBuild.roadType);
            if (id < 0) {
              tell("Road curved: could not place the curve. Pick another end.", 3.f);
              resetPending();
            } else {
              updateRoadMesh();
              resetPending();
              char t[140];
              snprintf(t, sizeof t, "Road curved: segment %d added (%s snap, %d nodes, %d segments).", id, snapLabel(r),
                       int(net.nodes.size()), int(net.segs.size()));
              tell(t, 2.5f);
            }
          }
        } else if (mode == road::kPlaceGrid) {
          if (gRoadBuild.clicks == 0) {
            const road::SnapResult r = net.snapQuery(raw, gRoadBuild.snap, nullptr);
            gRoadBuild.pts[0] = r.p;
            gRoadBuild.h[0] = heightFor(r);
            gRoadBuild.nodes[0] = r.node;
            gRoadBuild.clicks = 1;
            roadHasStart = true;
            roadStartX = r.p.x;
            roadStartZ = r.p.z;
            char t[140];
            snprintf(t, sizeof t, "Road grid: corner set (%s snap, elev %+.1f m). Click width.", snapLabel(r), gRoadBuild.elev);
            tell(t, 2.5f);
          } else if (gRoadBuild.clicks == 1) {
            const road::SnapResult r = net.snapQuery(raw, gRoadBuild.snap, &gRoadBuild.pts[0], false);
            gRoadBuild.pts[1] = r.p;
            gRoadBuild.h[1] = planet::height(net.chart.dir(r.p.x, r.p.z)) + gRoadBuild.elev;
            gRoadBuild.clicks = 2;
            char t[100];
            snprintf(t, sizeof t, "Road grid: width set (%s snap). Click length side.", snapLabel(r));
            tell(t, 2.5f);
          } else {
            const road::SnapResult r = net.snapQuery(raw, gRoadBuild.snap, &gRoadBuild.pts[0], false);
            const road::V2 a = gRoadBuild.pts[0], b = gRoadBuild.pts[1];
            const road::V2 w = b - a;
            const double wl = road::len2(w);
            if (wl < 2.0) {
              tell("Road grid: width is too short. Pick another width.", 3.f);
              resetPending();
            } else {
              const road::V2 dirW = w * (1 / wl);
              const road::V2 n = road::perpLeft(dirW);
              const double side = road::dot2(r.p - a, n) >= 0 ? 1.0 : -1.0;
              double L = std::fabs(road::dot2(r.p - a, n));
              if (gRoadBuild.snap.grid && gRoadBuild.snap.gridSpacing > 0.01)
                L = std::max(2.0, std::round(L / gRoadBuild.snap.gridSpacing) * gRoadBuild.snap.gridSpacing);
              const road::V2 c2 = b + n * (side * L), c3 = a + n * (side * L);
              gRoadBuild.h[2] = planet::height(net.chart.dir(c2.x, c2.z)) + gRoadBuild.elev;
              gRoadBuild.h[3] = planet::height(net.chart.dir(c3.x, c3.z)) + gRoadBuild.elev;
              const int added = net.placeGrid(a, b, r.p, gRoadBuild.h, 3.5, 0.10, 1.5, roadMarkPreset, &gRoadBuild.snap,
                                              gRoadBuild.roadType);
              if (added < 0) {
                tell("Road grid: could not place the block. Pick another length.", 3.f);
                resetPending();
              } else {
                updateRoadMesh();
                resetPending();
                char t[140];
                snprintf(t, sizeof t, "Road grid: block added (%d segments, %d nodes, %d segments total).", added, int(net.nodes.size()),
                         int(net.segs.size()));
                tell(t, 2.5f);
              }
            }
          }
        }
      }
    }
    updateRoadPreview();
    in.left = in.right = false;
    return;
  }

  // ---- marking editor ----
  if (plays() || editing || menuOpen || planet::body != 0 || planet::columnWorld() || planet::foreign || !beach.live()) {
    in.left = in.right = false;
    gRoadEdit.prevL = in.left;
    gRoadEdit.prevR = in.right;
    return;
  }
  road::RoadNetwork& net = road::network();
  const bool ctrl = in.key[VK_CONTROL] != 0, shift = in.key[VK_SHIFT] != 0, alt = in.key[VK_MENU] != 0;
  const bool pressL = in.left && !gRoadEdit.prevL, pressR = in.right && !gRoadEdit.prevR;
  const bool releaseL = !in.left && gRoadEdit.prevL;
  gRoadEdit.prevL = in.left;
  gRoadEdit.prevR = in.right;
  double mx = 0, mz = 0;
  const bool aimed = roadRaycast(mx, mz);
  const road::V2 mp{ mx, mz };

  // R toggles lane-rule mode; rule edits are visual/rule-only and never touch the traffic simulation
  if (in.hit['R']) {
    in.hit['R'] = false;
    gRoadEdit.ruleMode = !gRoadEdit.ruleMode;
    gRoadEdit.hasPending = false;
    gRoadEdit.dragging = false;
    gRoadEdit.fillerPts.clear();
    if (gRoadEdit.ruleMode) {
      tell("Lane rules: LMB select approach lane; 1 left, 2 straight, 3 right, 4 U-turn, 0 auto, U node U-turn, R exits.", 5.f);
    } else {
      gRoadEdit.ruleNode = gRoadEdit.ruleSeg = gRoadEdit.ruleLane = -1;
      tell("Marking editor: lane rules off.", 2.5f);
    }
    updateRoadMesh();
  }
  if (gRoadEdit.ruleMode) {
    const bool ruleValid = net.laneArrivesAt(gRoadEdit.ruleSeg, gRoadEdit.ruleLane, gRoadEdit.ruleNode);
    if (in.hit['U']) {
      in.hit['U'] = false;
      if (!ruleValid) {
        tell("Lane rules: select an approach lane first (LMB).", 2.5f);
      } else {
        const road::UturnPolicy cur = net.nodeUturn(gRoadEdit.ruleNode);
        const road::UturnPolicy next = cur == road::kUturnAuto ? road::kUturnAllow
                                       : cur == road::kUturnAllow ? road::kUturnBan : road::kUturnAuto;
        net.setNodeUturn(gRoadEdit.ruleNode, next);
        updateRoadMesh();
        char t[140];
        snprintf(t, sizeof t, "Node %d U-turn policy: %s.", gRoadEdit.ruleNode, uturnPolicyName(next));
        tell(t, 3.f);
      }
    }
    static const uint32_t keyTurns[4] = { road::kTurnLeft, road::kTurnStraight, road::kTurnRight, road::kTurnUturn };
    for (int k = 0; k < 4; k++) {
      const char ch = char('1' + k);
      if (!in.hit[ch]) continue;
      in.hit[ch] = false;
      if (!ruleValid) {
        tell("Lane rules: select an approach lane first (LMB).", 2.5f);
        continue;
      }
      const int node = gRoadEdit.ruleNode, seg = gRoadEdit.ruleSeg, lane = gRoadEdit.ruleLane;
      const uint32_t feasible = net.feasibleTurns(node, seg, lane);
      const uint32_t stored = net.laneRuleMask(node, seg, lane);
      const uint32_t current = net.laneTurns(node, seg, lane);
      const uint32_t bit = keyTurns[k];
      const uint32_t next = (current & bit) ? (current & ~bit) : (current | bit);
      if (next == 0) {
        tell("Lane rule rejected: lane needs at least one turn (0 resets to auto).", 3.f);
        continue;
      }
      if (net.nodeUturn(node) == road::kUturnBan && (next & road::kTurnUturn) != 0 && (current & road::kTurnUturn) == 0) {
        tell("Lane rule rejected: U-turns are banned at this node (U cycles policy).", 3.f);
        continue;
      }
      if ((next & ~feasible) != 0) {
        tell("Lane rule rejected: that turn is not possible from this approach.", 3.f);
        continue;
      }
      net.setLaneRule(node, seg, lane, next);
      updateRoadMesh();
      char t[140];
      if (next == stored)
        snprintf(t, sizeof t, "Lane %d/%d node %d: %s.", seg, lane, node, turnMaskName(next).c_str());
      else
        snprintf(t, sizeof t, "Lane %d/%d node %d turns: %s.", seg, lane, node, turnMaskName(net.laneTurns(node, seg, lane)).c_str());
      tell(t, 2.5f);
    }
    if (in.hit['0']) {
      in.hit['0'] = false;
      if (!ruleValid) {
        tell("Lane rules: select an approach lane first (LMB).", 2.5f);
      } else {
        net.clearLaneRule(gRoadEdit.ruleNode, gRoadEdit.ruleSeg, gRoadEdit.ruleLane);
        updateRoadMesh();
        char t[140];
        snprintf(t, sizeof t, "Lane %d/%d node %d: auto (%s).", gRoadEdit.ruleSeg, gRoadEdit.ruleLane, gRoadEdit.ruleNode,
                 turnMaskName(net.laneTurns(gRoadEdit.ruleNode, gRoadEdit.ruleSeg, gRoadEdit.ruleLane)).c_str());
        tell(t, 2.5f);
      }
    }
    if (pressL) {
      if (!aimed) {
        tell("Lane rules: aim at a lane anchor on the road.", 2.5f);
      } else {
        int node = -1, seg = -1, lane = -1;
        if (!pickRuleLane(net, mp, node, seg, lane)) {
          tell("Lane rules: click a highlighted approach lane anchor.", 2.5f);
        } else {
          gRoadEdit.ruleNode = node;
          gRoadEdit.ruleSeg = seg;
          gRoadEdit.ruleLane = lane;
          gRoadEdit.node = node;
          updateRoadMesh();
          const uint32_t stored = net.laneRuleMask(node, seg, lane);
          const uint32_t eff = net.laneTurns(node, seg, lane);
          const road::UturnPolicy pol = net.nodeUturn(node);
          char t[140];
          if (stored != 0)
            snprintf(t, sizeof t, "Lane %d/%d node %d: %s -> %s | U-turn %s.", seg, lane, node,
                     turnMaskName(stored).c_str(), turnMaskName(eff).c_str(), uturnPolicyName(pol));
          else
            snprintf(t, sizeof t, "Lane %d/%d node %d: auto (%s) | U-turn %s.", seg, lane, node,
                     turnMaskName(eff).c_str(), uturnPolicyName(pol));
          tell(t, 3.5f);
        }
      }
    }
    in.left = in.right = false;  // lane-rule mode consumes its clicks and wheel
    in.wheel = 0;
    return;
  }

  if (ctrl && in.hit['L']) {
    in.hit['L'] = false;
    gRoadEdit.segMode = !gRoadEdit.segMode;
    gRoadEdit.hasPending = false;
    gRoadEdit.fillerPts.clear();
    tell(gRoadEdit.segMode ? "Marking editor: segment mode." : "Marking editor: junction node mode.", 2.5f);
    updateRoadMesh();
  }
  if (ctrl && in.hit[VK_SPACE]) {
    in.hit[VK_SPACE] = false;
    int count = 0;
    for (size_t i = 0; i < net.markLines.size(); i++) {
      if (!net.markLines[i].a.segment && net.markLines[i].a.target == gRoadEdit.node) count++;
    }
    if (count > 0) {
      gRoadEdit.selectedMark = (gRoadEdit.selectedMark + 1) % int(net.markLines.size());
      tell("Marking editor: selected overlapping marking.", 2.f);
    } else {
      tell("Marking editor: no markings to cycle.", 2.f);
    }
  }
  const float wheel = in.wheel;
  if (alt) in.wheel = 0;  // filler style wheel is consumed below before the sandbox sees it
  if (std::fabs(wheel) > 0.01f && aimed) {
    const int dir = wheel > 0 ? 1 : -1;
    if (alt) {
      gRoadEdit.fillStyle = ((gRoadEdit.fillStyle + dir) % 6 + 6) % 6;
      tell((std::string("Marking fill style: ") + fillStyleName(gRoadEdit.fillStyle)).c_str(), 2.f);
    } else if (shift) {
      gRoadEdit.crossStyle = ((gRoadEdit.crossStyle + dir) % 4 + 4) % 4;
      tell((std::string("Crosswalk style: ") + crossStyleName(gRoadEdit.crossStyle)).c_str(), 2.f);
    } else if (gRoadEdit.selectedMark >= 0 && gRoadEdit.selectedMark < int(net.markLines.size())) {
      road::MarkLine& l = net.markLines[size_t(gRoadEdit.selectedMark)];
      l.style = ((l.style + dir) % 4 + 4) % 4;
      updateRoadMesh();
      tell((std::string("Selected line style: ") + lineStyleName(l.style)).c_str(), 2.f);
    } else {
      gRoadEdit.lineStyle = ((gRoadEdit.lineStyle + dir) % 4 + 4) % 4;
      tell((std::string("Line style: ") + lineStyleName(gRoadEdit.lineStyle)).c_str(), 2.f);
    }
    in.wheel = 0;
  }

  // pick an anchor dot under the pointer
  road::MarkPoint anchor;
  bool haveAnchor = false;
  if (aimed) {
    if (gRoadEdit.segMode) {
      haveAnchor = markAnchorAtSegment(net, mp, anchor);
    } else {
      if (gRoadEdit.node >= 0) haveAnchor = markAnchorAtNode(net, gRoadEdit.node, mp, anchor);
      if (!haveAnchor) {  // clicking another junction switches the edited node
        int bestNode = -1;
        road::MarkPoint cand;
        double bestD = 4.0;
        for (size_t ni = 0; ni < net.nodes.size(); ni++) {
          if (std::fabs(int(ni) - gRoadEdit.node) > 0) {
            road::MarkPoint trial;
            double dist = 1e9;
            if (markAnchorAtNode(net, int(ni), mp, trial, 4.0)) {
              road::V2 ap;
              if (net.resolveAnchor(trial, ap)) dist = road::len2(mp - ap);
            }
            if (dist < bestD) {
              bestD = dist;
              bestNode = int(ni);
              cand = trial;
            }
          }
        }
        if (bestNode >= 0) {
          gRoadEdit.node = bestNode;
          anchor = cand;
          haveAnchor = true;
          updateRoadMesh();
        }
      }
    }
  }

  // Ctrl+Alt+LMB: save a template from the current node or apply the clipboard template
  if (pressL && ctrl && alt) {
    bool hasClip = false;
    for (const road::MarkTemplate& t : net.templates)
      if (t.name == "clipboard") hasClip = true;
    if (!hasClip) {
      if (!gRoadEdit.segMode && gRoadEdit.node >= 0 && net.saveTemplate(gRoadEdit.node, "clipboard")) {
        tell("Marking editor: junction markings copied to the clipboard template.", 2.5f);
      } else {
        tell("Marking editor: no junction lines to copy.", 2.5f);
      }
    } else if (!gRoadEdit.segMode && gRoadEdit.node >= 0 && net.applyTemplate("clipboard", gRoadEdit.node, shift ? 1 : 0, false)) {
      updateRoadMesh();
      tell("Marking editor: clipboard template applied (dynamic anchors).", 2.5f);
    }
    in.left = false;
  } else if (ctrl && pressL && gRoadEdit.hasPending) {
    gRoadEdit.dragging = true;
    gRoadEdit.changed = false;
  } else if (ctrl && pressL) {  // drag the nearest endpoint of the selected marking line
    int bestLine = -1, bestEnd = 0;
    double bestD = 3.0;
    if (gRoadEdit.selectedMark >= 0 && gRoadEdit.selectedMark < int(net.markLines.size())) {
      const road::MarkLine& l = net.markLines[size_t(gRoadEdit.selectedMark)];
      road::V2 pa, pb;
      if (net.resolveAnchor(l.a, pa) && net.resolveAnchor(l.b, pb)) {
        const double da = road::len2(mp - pa), db = road::len2(mp - pb);
        if (std::min(da, db) < bestD) {
          bestD = std::min(da, db);
          bestLine = gRoadEdit.selectedMark;
          bestEnd = da <= db ? 0 : 1;
        }
      }
    }
    if (bestLine < 0) {
      for (size_t i = 0; i < net.markLines.size(); i++) {
        const road::MarkLine& l = net.markLines[i];
        if (l.a.segment || l.a.target != gRoadEdit.node || l.b.segment || l.b.target != gRoadEdit.node) continue;
        road::V2 pa, pb;
        if (!net.resolveAnchor(l.a, pa) || !net.resolveAnchor(l.b, pb)) continue;
        const double da = road::len2(mp - pa), db = road::len2(mp - pb);
        if (std::min(da, db) < bestD) {
          bestD = std::min(da, db);
          bestLine = int(i);
          bestEnd = da <= db ? 0 : 1;
        }
      }
    }
    if (bestLine >= 0) {
      gRoadEdit.selectedMark = bestLine;
      gRoadEdit.dragEndpoint = bestEnd;
      gRoadEdit.dragging = true;
      gRoadEdit.changed = false;
    } else {
      tell("Marking editor: Ctrl+drag started on an anchor or line end.", 2.2f);
    }
  }
  if (ctrl && gRoadEdit.dragging && in.left) {
    const double ds = in.dx * 0.04, dw = -in.dy * 0.04;
    if (std::fabs(ds) > 1e-6 || std::fabs(dw) > 1e-6) {
      if (gRoadEdit.hasPending) {
        gRoadEdit.pending.splitShift += ds;
        gRoadEdit.pending.lateralW += dw;
      } else if (gRoadEdit.selectedMark >= 0 && gRoadEdit.selectedMark < int(net.markLines.size())) {
        road::MarkLine& l = net.markLines[size_t(gRoadEdit.selectedMark)];
        road::MarkPoint& end = gRoadEdit.dragEndpoint == 0 ? l.a : l.b;
        end.splitShift += ds;
        end.lateralW += dw;
      }
      gRoadEdit.changed = true;
    }
  }
  if (releaseL && gRoadEdit.dragging) {
    gRoadEdit.dragging = false;
    if (gRoadEdit.changed) {
      updateRoadMesh();
      tell("Marking editor: anchor moved.", 2.f);
    }
    gRoadEdit.changed = false;
  }

  // RMB closes a filler with Alt, else cancels the pending shape
  if (pressR) {
    if (alt && gRoadEdit.fillerPts.size() >= 3) {
      net.addFiller(gRoadEdit.fillerPts, gRoadEdit.fillStyle, 0xE0C030);
      gRoadEdit.fillerPts.clear();
      updateRoadMesh();
      tell("Marking editor: pattern filler added.", 2.5f);
    } else {
      gRoadEdit.hasPending = false;
      gRoadEdit.fillerPts.clear();
      tell("Marking editor: pending marking cancelled.", 2.f);
    }
  } else if (pressL && !ctrl) {
    if (!haveAnchor) {
      tell(gRoadEdit.segMode ? "Marking editor: aim near a road segment." : "Marking editor: aim at a highlighted anchor dot on a junction arm.", 2.5f);
    } else if (alt) {
      gRoadEdit.fillerPts.push_back(anchor);
      char t[100];
      snprintf(t, sizeof t, "Marking editor: filler point %d added; Alt+RMB closes it.", int(gRoadEdit.fillerPts.size()));
      tell(t, 2.2f);
    } else if (shift) {
      if (!gRoadEdit.hasPending) {
        gRoadEdit.pending = anchor;
        gRoadEdit.hasPending = true;
        tell("Marking editor: crosswalk start set; Shift+LMB picks the other end.", 2.2f);
      } else {
        net.addCrosswalk(gRoadEdit.pending, anchor, gRoadEdit.crossStyle, 0xE8E8DC, 0xD0D0C8, 2.4f);
        gRoadEdit.hasPending = false;
        updateRoadMesh();
        tell("Marking editor: crosswalk added.", 2.5f);
      }
    } else {
      if (!gRoadEdit.hasPending) {
        gRoadEdit.pending = anchor;
        gRoadEdit.hasPending = true;
        tell("Marking editor: line start set; LMB picks the other end.", 2.2f);
      } else {
        net.addLine(gRoadEdit.pending, anchor, gRoadEdit.lineStyle, 0xE8E8DC, 0.14f, 1.5f, 1.5f, 0xE8E8DC);
        gRoadEdit.hasPending = false;
        updateRoadMesh();
        tell("Marking editor: line added.", 2.5f);
      }
    }
  }
  in.left = in.right = false;  // the editor consumes its clicks and wheel
  in.wheel = 0;
}

// autonomous traffic (F10): a lane graph of the road network, two cars that follow lanes through junctions, stop at
// crosswalk bars and respawn at the next edge when their route ends
void Game::roadTraffic(float dt) {
  if (gVesselDemo.on) return;
  if (in.hit[VK_F10]) {
    in.hit[VK_F10] = false;
    if (plays() || editing || menuOpen || planet::body != 0 || planet::columnWorld() || planet::foreign || !beach.live()) {
      gRoadTrafficOn = false;
      gRoadTraffic.clear();
    } else {
      gRoadTrafficOn = !gRoadTrafficOn;
      if (gRoadTrafficOn) {
        road::RoadNetwork& net = road::network();
        if (!startRoadTraffic(net, eye.x, eye.z)) {
          gRoadTrafficOn = false;
          tell("Road traffic needs at least one road segment.", 2.5f);
        } else {
          gRoadTrafficSig = road::laneLayoutSignature(net);
          updateRoadMesh();
          tell("Road traffic on: cars follow lanes and stop at crosswalk bars. F10 exits.", 3.f);
        }
      } else {
        gRoadTraffic.clear();
        updateRoadMesh();
        tell("Road traffic off.", 2.5f);
      }
    }
  }
  if (!gRoadTrafficOn) return;
  road::RoadNetwork& net = road::network();
  if (net.segs.empty()) {
    gRoadTrafficOn = false;
    gRoadTraffic.clear();
    return;
  }
  const uint64_t laneSig = road::laneLayoutSignature(net);
  if (laneSig != gRoadTrafficSig) {
    gRoadTrafficSig = laneSig;
    if (!startRoadTraffic(net, eye.x, eye.z)) {
      gRoadTrafficOn = false;
      gRoadTraffic.clear();
      return;
    }
  }
  gRoadTraffic.setCamera(eye.x, eye.z);
  gRoadTraffic.step(dt);
  bool anyLive = false;
  for (const road::TrafficAgent& a : gRoadTraffic.agents)
    if (a.active && !a.finished) anyLive = true;
  if (!anyLive) startRoadTraffic(net, eye.x, eye.z);
  updateRoadMesh();  // keep the traffic boxes and their road surface current
}
