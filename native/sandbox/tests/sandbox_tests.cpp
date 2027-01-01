// Standalone console tests for the headless sandbox module (PR 1, PR 2 and PR 3).
// No engine, GPU, window or file access. Exit code 0 means all checks passed.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "adapter.h"
#include "atmosphere.h"
#include "cave_gen.h"
#include "crafting.h"
#include "horizons_reference.h"
#include "edit_store.h"
#include "enso.h"
#include "ephemeris.h"
#include "geology.h"
#include "interaction.h"
#include "interior.h"
#include "inventory.h"
#include "landslides.h"
#include "liquefaction.h"
#include "material.h"
#include "power_grid.h"
#include "prospect.h"
#include "raycast.h"
#include "recipes.h"
#include "sandbox_file.h"
#include "seasons.h"
#include "sinkhole.h"
#include "solar_system.h"
#include "star_system.h"
#include "surface_lod.h"
#include "swimming.h"
#include "tectonics.h"
#include "trees.h"
#include "tunnel.h"
#include "tunnel_mesh.h"
#include "volcanoes.h"
#include "vortex_rings.h"
#include "../../engine/sandbox_sink.h"
#include "../../engine/road.h"
#ifdef near
#undef near
#endif
#ifdef far
#undef far
#endif

namespace {

int checks = 0;
int failures = 0;

void check(bool ok, const char* what) {
  checks++;
  if (!ok) {
    failures++;
    std::printf("FAIL: %s\n", what);
  }
}

bool near(double a, double b, double eps = 1e-6) { return std::fabs(a - b) <= eps; }

sandbox::PlanetAnchor makeAnchor(double x, double y, double z, double height) {
  const double l = std::sqrt(x * x + y * y + z * z);
  return sandbox::PlanetAnchor{ x / l, y / l, z / l, height };
}

double len3(const double v[3]) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

double dot3(const double a[3], const double b[3]) {
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

void unitDir(double v[3]) {
  const double l = len3(v);
  if (l > 0) {
    v[0] /= l;
    v[1] /= l;
    v[2] /= l;
  }
}

sandbox::PlanetAnchor anchorOfPoint(const sandbox::WorldAdapter& world, const double p[3]) {
  const double r = len3(p);
  sandbox::PlanetAnchor a;
  a.nx = p[0] / r;
  a.ny = p[1] / r;
  a.nz = p[2] / r;
  a.height = r - world.radius();
  return a;
}

sandbox::PlanetAnchor offsetGround(const sandbox::WorldAdapter& world, const sandbox::PlanetAnchor& base, double dx,
                                   double dz) {
  const sandbox::ChartFrame chart = world.chartOf(base);
  const sandbox::LocalPoint local = world.toLocal(base);
  sandbox::PlanetAnchor a = world.anchorAt(chart, local.x + dx, local.z + dz, 0);
  a.height = world.groundHeight(a);
  return a;
}

// Middle anchor of a log segment (same rule as EditStore duplicate lookup).
sandbox::PlanetAnchor midAnchorOf(const sandbox::PlanetAnchor& a, const sandbox::PlanetAnchor& b) {
  sandbox::PlanetAnchor m;
  const double x = a.nx + b.nx, y = a.ny + b.ny, z = a.nz + b.nz;
  const double l = std::sqrt(x * x + y * y + z * z);
  if (l > 1e-12) {
    m.nx = x / l;
    m.ny = y / l;
    m.nz = z / l;
  }
  m.height = (a.height + b.height) * 0.5;
  return m;
}

uint32_t itemCount(const std::vector<sandbox::RecipeItem>& items, sandbox::Material material) {
  uint32_t total = 0;
  for (const sandbox::RecipeItem& item : items) {
    if (item.material == material) total += item.count;
  }
  return total;
}

// Planet adapter with a chosen radius for the geology tests. It only needs the methods the geology code uses.
class RadiusWorld : public sandbox::WorldAdapter {
 public:
  RadiusWorld(double radius, int body) : radius_(radius), body_(body) {}
  int body() const override { return body_; }
  double radius() const override { return radius_; }
  sandbox::ChartFrame chartOf(const sandbox::PlanetAnchor&) const override { return sandbox::ChartFrame{}; }
  sandbox::PlanetAnchor anchorAt(const sandbox::ChartFrame&, double, double, double) const override {
    return sandbox::PlanetAnchor{};
  }
  sandbox::LocalPoint toLocal(const sandbox::PlanetAnchor&) const override { return sandbox::LocalPoint{}; }
  void axesAt(const sandbox::PlanetAnchor&, double cx[3], double cz[3]) const override {
    cx[0] = 0;
    cx[1] = 0;
    cx[2] = 0;
    cz[0] = 0;
    cz[1] = 0;
    cz[2] = 0;
  }
  double groundHeight(const sandbox::PlanetAnchor&) const override { return 0.0; }
  void planetPoint(const sandbox::PlanetAnchor& a, double& x, double& y, double& z) const override {
    const double r = radius_ + a.height;
    x = a.nx * r;
    y = a.ny * r;
    z = a.nz * r;
  }
  double distanceMeters(const sandbox::PlanetAnchor& a, const sandbox::PlanetAnchor& b) const override {
    const double d = std::clamp(a.nx * b.nx + a.ny * b.ny + a.nz * b.nz, -1.0, 1.0);
    return radius_ * std::acos(d);
  }

 private:
  double radius_;
  int body_;
};

class CountingRadiusWorld final : public RadiusWorld {
 public:
  CountingRadiusWorld(double radius, int body) : RadiusWorld(radius, body) {}
  int body() const override {
    bodyCalls++;
    return RadiusWorld::body();
  }
  double radius() const override {
    radiusCalls++;
    return RadiusWorld::radius();
  }
  void planetPoint(const sandbox::PlanetAnchor& a, double& x, double& y, double& z) const override {
    pointCalls++;
    RadiusWorld::planetPoint(a, x, y, z);
  }
  mutable int bodyCalls = 0, radiusCalls = 0, pointCalls = 0;
};

sandbox::D3 dir3(double x, double y, double z) {
  const sandbox::D3 v = sandbox::normalized(sandbox::D3{ x, y, z });
  return v;
}

bool findDisc(const sandbox::WorldAdapter& world, sandbox::OreType want, sandbox::OreDisc& out) {
  static const double axes[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
  static const double t1s[6][3] = { { 0, 1, 0 }, { 0, 1, 0 }, { 1, 0, 0 }, { 1, 0, 0 }, { 1, 0, 0 }, { 1, 0, 0 } };
  static const double t2s[6][3] = { { 0, 0, 1 }, { 0, 0, 1 }, { 0, 0, 1 }, { 0, 0, 1 }, { 0, 1, 0 }, { 0, 1, 0 } };
  const int n = 14;
  for (int f = 0; f < 6; f++) {
    for (int iy = 0; iy < n; iy++) {
      for (int ix = 0; ix < n; ix++) {
        const double u = -0.88 + 1.76 * ix / (n - 1);
        const double v = -0.88 + 1.76 * iy / (n - 1);
        const sandbox::D3 dir = dir3(axes[f][0] + t1s[f][0] * u + t2s[f][0] * v,
                                     axes[f][1] + t1s[f][1] * u + t2s[f][1] * v,
                                     axes[f][2] + t1s[f][2] * u + t2s[f][2] * v);
        sandbox::OreDisc disc;
        if (sandbox::discAtDirection(world, dir, disc) && disc.ore == want) {
          out = disc;
          return true;
        }
      }
    }
  }
  return false;
}

bool findEmptyDirection(const sandbox::WorldAdapter& world, sandbox::D3& out) {
  static const double axes[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
  static const double t1s[6][3] = { { 0, 1, 0 }, { 0, 1, 0 }, { 1, 0, 0 }, { 1, 0, 0 }, { 1, 0, 0 }, { 1, 0, 0 } };
  static const double t2s[6][3] = { { 0, 0, 1 }, { 0, 0, 1 }, { 0, 0, 1 }, { 0, 0, 1 }, { 0, 1, 0 }, { 0, 1, 0 } };
  const int n = 14;
  for (int f = 0; f < 6; f++) {
    for (int iy = 0; iy < n; iy++) {
      for (int ix = 0; ix < n; ix++) {
        const double u = -0.88 + 1.76 * ix / (n - 1);
        const double v = -0.88 + 1.76 * iy / (n - 1);
        const sandbox::D3 dir = dir3(axes[f][0] + t1s[f][0] * u + t2s[f][0] * v,
                                     axes[f][1] + t1s[f][1] * u + t2s[f][1] * v,
                                     axes[f][2] + t1s[f][2] * u + t2s[f][2] * v);
        sandbox::OreDisc disc;
        if (!sandbox::discAtDirection(world, dir, disc)) {
          out = dir;
          return true;
        }
      }
    }
  }
  return false;
}

bool allNone(const sandbox::NodeReadings& r) {
  return r.copper == sandbox::ReadingTier::None && r.tin == sandbox::ReadingTier::None &&
         r.iron == sandbox::ReadingTier::None;
}

struct Probe {
  sandbox::PlanetAnchor origin;
  double dir[3] = {};
  sandbox::RayHit hit;
};

bool shootAt(const sandbox::WorldAdapter& world, double x, double y, double z, Probe& out) {
  sandbox::PlanetAnchor base = makeAnchor(x, y, z, 0);
  base.height = world.groundHeight(base);
  out.origin = base;
  out.origin.height = base.height + 2.5;
  double cx[3] = {}, cz[3] = {};
  world.axesAt(base, cx, cz);
  double dir[3] = { -base.nx * 0.85 + cx[0] * 0.45 + cz[0] * 0.25, -base.ny * 0.85 + cx[1] * 0.45 + cz[1] * 0.25,
                    -base.nz * 0.85 + cx[2] * 0.45 + cz[2] * 0.25 };
  unitDir(dir);
  for (int i = 0; i < 3; i++) out.dir[i] = dir[i];
  out.hit = sandbox::raycastGround(world, out.origin, out.dir, 16.0);
  return out.hit.hit;
}

Probe findGoodHit(const sandbox::WorldAdapter& world) {
  static const double probes[][3] = { { 0.9, 0.35, -0.25 },  { 0.35, 0.9, 0.2 },  { -0.5, 0.6, 0.4 }, { 0.2, -0.8, 0.5 },
                                      { 0.7, 0.2, 0.65 },   { -0.85, 0.25, 0.3 }, { 0.1, 0.55, -0.82 }, { -0.3, -0.4, -0.85 } };
  Probe best;
  bool have = false;
  double bestRadial = -2.0;
  for (const auto& p : probes) {
    Probe c;
    if (!shootAt(world, p[0], p[1], p[2], c)) continue;
    const double radial[3] = { c.hit.anchor.nx, c.hit.anchor.ny, c.hit.anchor.nz };
    const double d = dot3(c.hit.normal, radial);
    if (!have || d > bestRadial) {
      best = c;
      bestRadial = d;
      have = true;
    }
    if (d > 0.995 && c.hit.anchor.height > 0.5) break;
  }
  return best;
}

void testMaterials() {
  using sandbox::Material;
  check(sandbox::isBulk(Material::Sand), "sand is bulk material");
  check(sandbox::isBulk(Material::Dirt), "dirt is bulk material");
  check(sandbox::isBulk(Material::Gravel), "gravel is bulk material");
  check(sandbox::isBulk(Material::StoneShard), "stone shards are bulk material");
  check(sandbox::isBulk(Material::Water), "water is bulk material");
  check(sandbox::isBulk(Material::Lava), "lava is bulk material");
  check(!sandbox::isBulk(Material::Wood), "wood is not bulk material");
  check(!sandbox::isBulk(Material::None), "none is not bulk material");
  check(sandbox::LookupStep == 0.25, "hash key step is 0.25 m");
  check(sandbox::DuplicateTolerance > 0 && sandbox::DuplicateTolerance < sandbox::LookupStep,
        "duplicate tolerance is separate from the hash key step");
}

void testAdapterPlanet() {
  using namespace sandbox;
  AnalyticAdapter world(0);
  check(world.body() == 0, "planet adapter has body 0");
  check(world.radius() > 0, "planet radius comes from the world adapter");

  const PlanetAnchor probe = makeAnchor(0.9, 0.35, -0.25, 0);
  const ChartFrame chart = world.chartOf(probe);
  check(chart.id != 0, "chart id is set");
  check(near(len3(chart.N), 1.0, 1e-12), "chart N is a unit vector");

  const PlanetAnchor base = world.anchorAt(chart, 0, 0, 0);
  const LocalPoint baseLocal = world.toLocal(base);
  check(baseLocal.chartId == chart.id, "chart origin maps back to the same chart");
  check(baseLocal.body == 0, "local point reports the body");
  check(near(baseLocal.x, 0, 1e-6) && near(baseLocal.z, 0, 1e-6), "chart origin maps to x=0, z=0");
  check(near(baseLocal.y, 0, 0), "height over sea is kept");

  const PlanetAnchor off = world.anchorAt(chart, 120.0, -80.0, 12.5);
  const LocalPoint offLocal = world.toLocal(off);
  check(offLocal.chartId == chart.id, "offset point stays on the same chart");
  check(near(offLocal.x, 120.0, 1e-6) && near(offLocal.z, -80.0, 1e-6), "chart coordinates round-trip in metres");
  check(near(offLocal.y, 12.5, 0), "height over sea round-trips exactly");

  const double up[3] = { off.nx, off.ny, off.nz };
  const double step = std::hypot(120.0, -80.0) / world.radius();
  const double expectedDot = 1.0 / std::sqrt(1.0 + step * step);
  check(dot3(up, chart.N) < 1.0 && near(dot3(up, chart.N), expectedDot, 1e-12),
        "up vector turns away from the chart normal on the round planet");

  double cx[3], cz[3];
  world.axesAt(off, cx, cz);
  check(near(len3(cx), 1.0, 1e-9) && near(len3(cz), 1.0, 1e-9), "local axes have unit length");
  check(near(dot3(cx, up), 0.0, 1e-9) && near(dot3(cz, up), 0.0, 1e-9), "local axes are level at the point");
  check(near(dot3(cx, cz), 0.0, 1e-9), "local axes are square to each other");
  const double crossXZ[3] = { cx[1] * cz[2] - cx[2] * cz[1], cx[2] * cz[0] - cx[0] * cz[2],
                              cx[0] * cz[1] - cx[1] * cz[0] };
  check(near(dot3(crossXZ, up), -1.0, 1e-9), "local axes follow the planet normal");

  const double surface = world.distanceMeters(base, off);
  check(near(surface, std::hypot(120.0, -80.0), 1e-3), "surface distance matches chart metres for a short step");

  double px = 0, py = 0, pz = 0;
  world.planetPoint(off, px, py, pz);
  check(near(std::sqrt(px * px + py * py + pz * pz), world.radius() + 12.5, 1e-6),
        "planet point lies at radius plus height over sea");

  const double ground = world.groundHeight(off);
  check(std::isfinite(ground), "untouched ground height is finite");
}

void testWorldRadius() {
  using sandbox::AnalyticAdapter;
  AnalyticAdapter world(0);
  check(near(world.radius(), 600000.0, 1e-6), "600 km is the default home planet radius");
  check(sandbox::homePlanetRadius() == world.radius(), "headless home radius matches the adapter");
  check(sandbox::homePlanetSaveName() == "planet_6_600_5f3759df.bin", "default save name uses version 6 and 600 km");
  sandbox::setHomePlanetRadius(300000.0);
  check(near(world.radius(), 300000.0, 1e-6), "headless world radius sets the sandbox planet radius");
  check(sandbox::homePlanetSaveName() == "planet_6_300_5f3759df.bin", "save name follows the chosen planet radius");
  sandbox::setHomePlanetRadius(600000.0);
  check(near(world.radius(), 600000.0, 1e-6), "home radius returns to 600 km");
}

void testAdapterMoon() {
  using namespace sandbox;
  AnalyticAdapter moon(1);
  check(moon.body() == 1, "moon adapter has body 1");
  check(moon.radius() > 0, "moon radius comes from the world adapter");

  const PlanetAnchor probe = makeAnchor(0.2, 0.8, 0.55, 0);
  const ChartFrame chart = moon.chartOf(probe);
  const PlanetAnchor a = moon.anchorAt(chart, 30.0, -25.0, 7.25);
  const LocalPoint local = moon.toLocal(a);
  check(local.chartId == chart.id, "moon point stays on the same chart");
  check(local.body == 1, "moon local point reports body 1");
  check(near(local.x, 30.0, 1e-6) && near(local.z, -25.0, 1e-6), "moon chart coordinates round-trip");
  check(near(local.y, 7.25, 0), "moon height over sea round-trips exactly");

  double px = 0, py = 0, pz = 0;
  moon.planetPoint(a, px, py, pz);
  check(near(std::sqrt(px * px + py * py + pz * pz), moon.radius() + 7.25, 1e-6),
        "moon point lies at moon radius plus height");

  const double moonGround = moon.groundHeight(a);
  check(std::isfinite(moonGround), "moon untouched ground height is finite");

  // Switching back to the planet must restore the planet formulas and their radius.
  AnalyticAdapter planet(0);
  check(planet.radius() > moon.radius(), "planet radius returns after the moon and is larger");
  const PlanetAnchor back = planet.anchorAt(planet.chartOf(probe), 10.0, 20.0, 1.0);
  const LocalPoint bl = planet.toLocal(back);
  check(near(bl.x, 10.0, 1e-6) && near(bl.z, 20.0, 1e-6), "planet coordinates work after the moon");
}

void testRecordsAcrossChartChange() {
  using namespace sandbox;
  AnalyticAdapter world(0);
  const PlanetAnchor start = makeAnchor(0.9, 0.35, -0.25, 0);
  double cx[3], cz[3];
  world.axesAt(start, cx, cz);
  const ChartFrame first = world.chartOf(start);
  const double R = world.radius();
  PlanetAnchor away = start;
  ChartFrame second = first;
  bool changed = false;
  for (double d = 32.0; d <= 4096.0 && !changed; d *= 2.0) {
    double dir[3] = { start.nx + cx[0] * (d / R), start.ny + cx[1] * (d / R), start.nz + cx[2] * (d / R) };
    const double l = len3(dir);
    dir[0] /= l;
    dir[1] /= l;
    dir[2] /= l;
    away.nx = dir[0];
    away.ny = dir[1];
    away.nz = dir[2];
    away.height = world.groundHeight(away);
    second = world.chartOf(away);
    if (second.id != first.id) changed = true;
  }
  check(changed, "walking far enough reaches a second chart");
  if (!changed) return;

  EditStore store;
  BulkEdit edit;
  edit.anchor = away;
  edit.material = Material::Sand;
  edit.amount = 0.5;
  edit.kind = EditKind::Deposited;
  check(store.addBulk(world, edit), "place a record across a chart boundary");
  const LocalPoint local = world.toLocal(away);
  check(local.chartId == second.id, "record lies on the second chart");
  const PlanetAnchor back = world.anchorAt(second, local.x, local.z, local.y);
  const BulkEdit* found = store.findBulkNear(world, back, 0.001);
  check(found != nullptr && found->id == edit.id, "record survives the chart id change");
  check(found != nullptr && found->anchor.nx == away.nx && found->anchor.ny == away.ny &&
            found->anchor.nz == away.nz && found->anchor.height == away.height,
        "record keeps its full double anchor across the chart change");
  check(store.removeBulk(edit.id) && store.bulkCount() == 0, "record can be removed after the chart change");
  (void)cz;
}

void testRaycastGround() {
  using namespace sandbox;
  AnalyticAdapter world(0);
  const Probe p = findGoodHit(world);
  check(p.hit.hit, "ray hits ground on the curved planet");
  if (!p.hit.hit) return;
  check(p.hit.distance > 0 && p.hit.distance <= 16.0, "hit distance lies along the ray");

  double originPoint[3] = {};
  world.planetPoint(p.origin, originPoint[0], originPoint[1], originPoint[2]);
  const double onRay[3] = { originPoint[0] + p.dir[0] * p.hit.distance, originPoint[1] + p.dir[1] * p.hit.distance,
                            originPoint[2] + p.dir[2] * p.hit.distance };
  check(near(p.hit.point[0], onRay[0], 1e-6) && near(p.hit.point[1], onRay[1], 1e-6) &&
            near(p.hit.point[2], onRay[2], 1e-6),
        "hit point lies on the ray");
  check(near(len3(p.hit.point), world.radius() + p.hit.anchor.height, 1e-3),
        "hit point lies at radius plus ground height on the curved planet");
  const PlanetAnchor at = anchorOfPoint(world, p.hit.point);
  PlanetAnchor flat = at;
  flat.height = 0;
  check(near(p.hit.anchor.height, world.groundHeight(flat), 1e-6), "hit anchor height matches the ground height");
  const double originRadial[3] = { p.origin.nx, p.origin.ny, p.origin.nz };
  const double hitRadial[3] = { p.hit.anchor.nx, p.hit.anchor.ny, p.hit.anchor.nz };
  check(dot3(originRadial, hitRadial) < 1.0, "hit direction turns on the curved planet");

  const double upDir[3] = { p.origin.nx, p.origin.ny, p.origin.nz };
  check(!raycastGround(world, p.origin, upDir, 32.0).hit, "ray that points away from the planet misses");
}

void testRaycastNormalAndAdjacent() {
  using namespace sandbox;
  AnalyticAdapter world(0);
  const Probe p = findGoodHit(world);
  check(p.hit.hit, "ray hit for the normal check");
  if (!p.hit.hit) return;

  check(near(len3(p.hit.normal), 1.0, 1e-9), "surface normal is unit length");
  const double radial[3] = { p.hit.anchor.nx, p.hit.anchor.ny, p.hit.anchor.nz };
  check(dot3(p.hit.normal, radial) > 0.0, "surface normal points outward");

  // Expected normal from the ground slope along the local level axes: radial - slope.
  const double R = world.radius();
  double cx[3] = {}, cz[3] = {};
  world.axesAt(p.hit.anchor, cx, cz);
  const double probe = 0.25;
  auto groundAt = [&](double ax, double az) {
    double q[3] = { radial[0] + (cx[0] * ax + cz[0] * az) / R, radial[1] + (cx[1] * ax + cz[1] * az) / R,
                    radial[2] + (cx[2] * ax + cz[2] * az) / R };
    unitDir(q);
    return world.groundHeight(PlanetAnchor{ q[0], q[1], q[2], 0 });
  };
  const double sx = (groundAt(probe, 0) - groundAt(-probe, 0)) / (2 * probe);
  const double sz = (groundAt(0, probe) - groundAt(0, -probe)) / (2 * probe);
  double expected[3] = { radial[0] - cx[0] * sx - cz[0] * sz, radial[1] - cx[1] * sx - cz[1] * sz,
                         radial[2] - cx[2] * sx - cz[2] * sz };
  unitDir(expected);
  check(dot3(p.hit.normal, expected) > 1.0 - 1e-9, "normal is the radial direction plus the ground slope");
  const double k = dot3(p.hit.normal, radial);
  check(near(dot3(p.hit.normal, cx), -sx * k, 1e-9) && near(dot3(p.hit.normal, cz), -sz * k, 1e-9),
        "normal tilts against the ground slope");

  const double delta[3] = { p.hit.adjacent[0] - p.hit.point[0], p.hit.adjacent[1] - p.hit.point[1],
                            p.hit.adjacent[2] - p.hit.point[2] };
  check(near(len3(delta), AdjacentStep, 1e-9) && near(dot3(delta, p.hit.normal), AdjacentStep, 1e-9),
        "adjacent point is AdjacentStep along the normal");
  const PlanetAnchor adj = anchorOfPoint(world, p.hit.adjacent);
  PlanetAnchor adjFlat = adj;
  adjFlat.height = 0;
  check(adj.height > world.groundHeight(adjFlat) + 0.05, "adjacent point sits outside the hit surface");
}

void testHarvestGround() {
  using namespace sandbox;
  AnalyticAdapter world(0);
  const Probe p = findGoodHit(world);
  check(p.hit.hit, "ray hit for the ground harvest");
  if (!p.hit.hit) return;

  const Material mats[] = { Material::Sand, Material::Dirt, Material::Gravel, Material::StoneShard, Material::Water };
  for (Material m : mats) {
    EditStore store;
    const HarvestResult h = harvestBulk(world, store, p.hit, m, 0.25);
    check(h.ok && h.fromGround, "harvest of untouched ground succeeds");
    check(!h.drops.empty(), "harvest returns drops");
    bool matches = !h.drops.empty();
    double total = 0;
    for (const Drop& d : h.drops) {
      if (d.material != m) matches = false;
      total += d.amount;
    }
    check(matches, "harvest drops match the ground material");
    check(near(total, 0.25, 1e-9), "harvest drops keep the requested amount");
    check(store.bulkCount() == 1, "harvest leaves a removed bulk record");
  }
  {
    EditStore store;
    const HarvestResult wood = harvestBulk(world, store, p.hit, Material::Wood, 0.25);
    check(!wood.ok && wood.drops.empty(), "harvest rejects non-bulk wood as ground material");
  }
}

void testPlaceAndHarvest() {
  using namespace sandbox;
  AnalyticAdapter world(0);
  const Probe p = findGoodHit(world);
  check(p.hit.hit, "ray hit for the place and harvest checks");
  if (!p.hit.hit) return;
  EditStore store;

  const PlayerCapsule here{ p.hit.anchor, 0.35, 1.8 };
  const PlaceResult blocked = placeBulk(world, store, p.hit, Material::Sand, 0.4, here);
  check(!blocked.ok && blocked.error == PlaceError::PlayerOverlap, "placing into the player capsule is rejected");
  check(store.bulkCount() == 0, "rejected placement stores nothing");

  const PlanetAnchor away = offsetGround(world, p.hit.anchor, 4.0, 0.0);
  const PlayerCapsule elsewhere{ away, 0.35, 1.8 };
  const PlaceResult wood = placeBulk(world, store, p.hit, Material::Wood, 0.4, elsewhere);
  check(!wood.ok && wood.error == PlaceError::NotBulkMaterial, "place rejects wood as bulk material");
  const PlaceResult zero = placeBulk(world, store, p.hit, Material::Sand, 0.0, elsewhere);
  check(!zero.ok && zero.error == PlaceError::BadAmount, "place rejects a zero amount");

  const double volume = 0.4;
  const PlaceResult placed = placeBulk(world, store, p.hit, Material::Gravel, volume, elsewhere);
  check(placed.ok && placed.error == PlaceError::None, "place outside the player capsule succeeds");
  check(placed.edit.anchor.nx == p.hit.anchor.nx && placed.edit.anchor.ny == p.hit.anchor.ny &&
            placed.edit.anchor.nz == p.hit.anchor.nz && placed.edit.anchor.height == p.hit.anchor.height,
        "placed record keeps the full double ground anchor");
  check(placed.edit.material == Material::Gravel && placed.edit.amount == volume &&
            placed.edit.kind == EditKind::Deposited,
        "placed record keeps material, volume and kind");
  check(placed.edit.id != 0 && store.bulkCount() == 1, "placed record is stored");
  const BulkEdit* stored = store.findBulkNear(world, p.hit.anchor, 0.001);
  check(stored != nullptr && stored->id == placed.edit.id, "placed record is found at the hit anchor");

  const PlaceResult again = placeBulk(world, store, p.hit, Material::Sand, volume, elsewhere);
  check(!again.ok && again.error == PlaceError::Occupied, "placing again at an occupied point is rejected");
  check(store.bulkCount() == 1, "rejected occupied placement changes nothing");

  const HarvestResult back = harvestBulk(world, store, p.hit, Material::Sand, 0.1);
  check(back.ok && !back.fromGround, "harvest takes the placed bulk record");
  check(back.drops.size() == 1 && back.drops[0].material == Material::Gravel && near(back.drops[0].amount, volume, 0),
        "place and harvest round-trip returns drops that match material and amount");
  check(store.bulkCount() == 0, "harvest removes the placed record from the store");
}

void testInventoryStacks() {
  using namespace sandbox;
  Inventory inv;
  check(inv.slotCount() == InventorySlots && InventorySlots == 36, "inventory has 36 slots");
  check(inv.selected() == 0, "first hotbar slot is selected by default");
  bool allEmpty = true;
  for (int i = 0; i < inv.slotCount(); i++) allEmpty = allEmpty && inv.stack(i).empty();
  check(allEmpty, "new inventory is empty");

  check(inv.add(Material::Sand, 10) == 0, "add sand with no leftover");
  check(inv.stack(0).material == Material::Sand && inv.stack(0).count == 10, "sand goes into the first slot");
  check(inv.add(Material::Sand, 50) == 0 && inv.stack(0).count == 60, "sand merges into the existing stack");
  check(inv.add(Material::Sand, 10) == 0, "add sand past the stack limit");
  check(inv.stack(0).count == MaxStack && inv.stack(1).material == Material::Sand && inv.stack(1).count == 6,
        "stack stops at the limit and the rest starts a new stack");
  check(inv.count(Material::Sand) == 70, "count sums all sand stacks");
  check(inv.add(Material::Dirt, 3) == 0 && inv.stack(2).material == Material::Dirt && inv.stack(2).count == 3,
        "a new material does not merge with sand");
  check(inv.add(Material::None, 5) == 5, "none material is not added");
  check(inv.add(Material::Sand, 0) == 0 && inv.count(Material::Sand) == 70, "zero count adds nothing");

  Inventory limit;
  check(limit.add(Material::Gravel, MaxStack * 2 + 2) == 0, "add more than two stacks");
  check(limit.stack(0).count == MaxStack && limit.stack(1).count == MaxStack && limit.stack(2).count == 2,
        "stacks fill up to the limit in order");
  Inventory full;
  const uint32_t cap = static_cast<uint32_t>(MaxStack) * static_cast<uint32_t>(InventorySlots);
  check(full.add(Material::Dirt, cap + 5) == 5, "extra items are returned when the inventory is full");
  check(full.count(Material::Dirt) == cap, "full inventory keeps exactly the capacity");
  check(full.add(Material::Sand, 1) == 1, "no room for another material in a full inventory");

  Inventory split;
  split.add(Material::Dirt, 30);
  check(split.split(0, 10) == 1, "split puts the new stack in the first empty slot");
  check(split.stack(0).count == 20 && split.stack(1).material == Material::Dirt && split.stack(1).count == 10,
        "split keeps part in the first stack and puts the rest in the new stack");
  check(split.split(0, 0) == -1, "split with zero count is rejected");
  check(split.split(0, 20) == -1, "split of the whole stack is rejected");
  check(split.split(0, 25) == -1, "split above the stack count is rejected");
  check(split.split(3, 1) == -1, "split from an empty slot is rejected");
  check(split.split(-1, 1) == -1, "split from a bad slot is rejected");
  check(split.split(0, 5) == 2, "second split uses the next empty slot");
  check(split.count(Material::Dirt) == 30, "split keeps the total count");
  Inventory splitFull;
  splitFull.add(Material::Dirt, cap);
  check(splitFull.split(0, 1) == -1, "split fails when there is no empty slot");

  Inventory rem;
  rem.add(Material::Gravel, 80);
  check(rem.stack(0).count == MaxStack && rem.stack(1).count == 16, "gravel fills two stacks");
  check(!rem.remove(Material::Gravel, 81) && rem.count(Material::Gravel) == 80 && rem.stack(0).count == MaxStack,
        "remove of more than held is rejected and changes nothing");
  check(!rem.remove(Material::Sand, 1) && rem.count(Material::Sand) == 0, "remove of another material is rejected");
  check(rem.remove(Material::Gravel, 20) && rem.stack(0).count == 44 && rem.stack(1).count == 16,
        "remove takes items from the first stack first");
  check(rem.remove(Material::Gravel, 44) && rem.stack(0).empty() && rem.stack(1).count == 16,
        "remove empties a stack when it takes all items");
  check(rem.remove(Material::Gravel, 16) && rem.count(Material::Gravel) == 0, "remove takes items from later stacks");
  check(!rem.remove(Material::None, 1), "remove of none material is rejected");
}

void testHotbarSelection() {
  using namespace sandbox;
  Inventory inv;
  check(inv.selected() == 0 && inv.selectedStack().empty(), "hotbar starts on an empty slot 0");
  check(inv.hotbarStack(HotbarSlots - 1).empty() && inv.hotbarStack(HotbarSlots).empty(), "hotbar has 9 slots");

  inv.add(Material::Sand, MaxStack);           // slot 0
  inv.add(Material::Dirt, MaxStack);           // slot 1
  inv.add(Material::Gravel, MaxStack);         // slot 2
  inv.add(Material::StoneShard, MaxStack);     // slot 3
  inv.add(Material::Water, MaxStack);          // slot 4
  inv.add(Material::Wood, MaxStack);           // slot 5
  inv.add(Material::Sand, 1);                  // slot 6
  inv.add(Material::Dirt, 1);                  // slot 7
  inv.add(Material::Gravel, 1);                // slot 8
  inv.add(Material::StoneShard, 1);            // slot 9

  check(inv.select(0) && inv.selectedStack().material == Material::Sand, "selected stack follows slot 0");
  check(inv.select(4) && inv.selected() == 4 && inv.selectedStack().material == Material::Water,
        "selecting a hotbar slot shows its stack");
  check(inv.select(8) && inv.selectedStack().material == Material::Gravel && inv.selectedStack().count == 1,
        "last hotbar slot 8 can be selected");
  check(!inv.select(HotbarSlots) && inv.selected() == 8, "slot 9 is outside the hotbar and changes nothing");
  check(!inv.select(-1) && inv.selected() == 8, "negative hotbar index changes nothing");
  check(inv.hotbarStack(HotbarSlots).empty(), "hotbarStack rejects a slot outside the hotbar");
  check(inv.stack(InventorySlots).empty(), "stack rejects a slot outside the inventory");
}

void testRecipes() {
  using namespace sandbox;
  const Material mats[] = { Material::Sand, Material::Dirt, Material::Gravel, Material::StoneShard, Material::Water,
                            Material::Wood };

  RecipeBook book;
  std::string err;
  check(book.loadFromFile("recipes.txt", &err), "recipes.txt loads");
  if (book.all().empty()) {
    std::printf("recipe load error: %s\n", err.c_str());
    return;
  }
  check(book.find("gravel_from_stone") != nullptr, "gravel_from_stone is in recipes.txt");
  check(book.find("sand_from_gravel") != nullptr, "sand_from_gravel is in recipes.txt");
  check(book.find("dirt_mix") != nullptr, "dirt_mix is in recipes.txt");
  check(book.all().size() >= 3, "recipes.txt has the planned recipes");

  bool allValid = true;
  for (const Recipe& r : book.all()) {
    if (r.id.empty() || r.inputs.empty() || r.outputs.empty()) allValid = false;
    for (const RecipeItem& it : r.inputs) {
      if (it.material == Material::None || it.count == 0) allValid = false;
    }
    for (const RecipeItem& it : r.outputs) {
      if (it.material == Material::None || it.count == 0) allValid = false;
    }
  }
  check(allValid, "every recipe has valid inputs and outputs");

  // Every recipe in recipes.txt crafts from stocked inputs, consumes them and adds the outputs.
  for (const Recipe& r : book.all()) {
    Inventory inv;
    bool stocked = true;
    for (const RecipeItem& it : r.inputs) {
      if (inv.add(it.material, it.count * 3) != 0) stocked = false;
    }
    check(stocked, "stock the inputs for a recipe");
    uint32_t before[6] = {};
    for (int i = 0; i < 6; i++) before[i] = inv.count(mats[i]);
    const CraftResult cr = book.craft(r.id, inv);
    check(cr.ok && cr.error == CraftError::None, "recipe crafts from stocked inputs");
    bool countsOk = true;
    for (int i = 0; i < 6; i++) {
      const uint32_t expect = before[i] - itemCount(r.inputs, mats[i]) + itemCount(r.outputs, mats[i]);
      if (inv.count(mats[i]) != expect) countsOk = false;
    }
    check(countsOk, "craft consumes the inputs and adds the outputs");
  }

  // Every recipe with exact input counts leaves nothing of the inputs and adds the outputs.
  for (const Recipe& r : book.all()) {
    Inventory inv;
    for (const RecipeItem& it : r.inputs) inv.add(it.material, it.count);
    check(book.canCraft(r.id, inv), "canCraft is true with exact inputs");
    const CraftResult cr = book.craft(r.id, inv);
    check(cr.ok, "recipe crafts with exact inputs");
    bool consumed = true, made = true;
    for (const RecipeItem& it : r.inputs) {
      if (inv.count(it.material) != itemCount(r.outputs, it.material)) consumed = false;
    }
    for (const RecipeItem& it : r.outputs) {
      if (inv.count(it.material) < it.count) made = false;
    }
    check(consumed, "exact inputs are consumed");
    check(made, "outputs are added");
  }

  {
    Inventory inv;
    inv.add(Material::Dirt, 5);
    const CraftResult cr = book.craft("gravel_from_stone", inv);
    check(!cr.ok && cr.error == CraftError::MissingInputs, "craft without inputs fails cleanly");
    check(inv.count(Material::Dirt) == 5 && inv.count(Material::Gravel) == 0 && inv.count(Material::StoneShard) == 0,
          "failed craft changes nothing");
    check(!book.canCraft("gravel_from_stone", inv), "canCraft is false without inputs");
  }

  {
    Inventory inv;
    const uint32_t fill = static_cast<uint32_t>((InventorySlots - 2) * MaxStack);
    check(inv.add(Material::Sand, MaxStack) == 0 && inv.add(Material::Gravel, MaxStack) == 0 &&
              inv.add(Material::Water, fill) == 0,
          "inventory for the full-output check is ready");
    check(book.canCraft("dirt_mix", inv), "canCraft is true when the inputs exist but there is no room");
    const CraftResult cr = book.craft("dirt_mix", inv);
    check(!cr.ok && cr.error == CraftError::OutputFull, "craft fails cleanly when outputs do not fit");
    check(inv.count(Material::Sand) == MaxStack && inv.count(Material::Gravel) == MaxStack &&
              inv.count(Material::Dirt) == 0 && inv.count(Material::Water) == fill,
          "craft with no room changes nothing");
  }

  {
    Inventory inv;
    inv.add(Material::Sand, 7);
    const CraftResult cr = book.craft("no_such_recipe", inv);
    check(!cr.ok && cr.error == CraftError::UnknownRecipe, "unknown recipe fails cleanly");
    check(inv.count(Material::Sand) == 7 && inv.count(Material::Dirt) == 0, "unknown recipe changes nothing");
    check(!book.canCraft("no_such_recipe", inv), "unknown recipe cannot be crafted");
    check(!book.craft("", inv).ok, "empty recipe id fails cleanly");
    check(book.find("no_such_recipe") == nullptr, "unknown recipe is not found");
  }

  {
    RecipeBook small;
    check(small.loadFromText("# comment\r\n  mix :  1 sand + 2 dirt -> 3 gravel  # tail\r\n", &err) &&
              small.all().size() == 1 && small.all()[0].id == "mix" && small.all()[0].inputs.size() == 2 &&
              small.all()[0].outputs.size() == 1 && small.all()[0].outputs[0].material == Material::Gravel &&
              small.all()[0].outputs[0].count == 3,
          "parser handles comments, CRLF and extra spaces");
    check(!small.loadFromText("broken: 1 sand 2 gravel", &err) && !err.empty(), "parser rejects a line without '->'");
    check(!small.loadFromText("broken 1 sand -> 2 gravel", &err) && !err.empty(),
          "parser rejects a line without ':'");
    check(!small.loadFromText("bad: 1 mud -> 2 gravel", &err) && !err.empty(), "parser rejects an unknown material");
    check(!small.loadFromText("bad: 0 sand -> 2 gravel", &err) && !err.empty(), "parser rejects a zero count");
    check(!small.loadFromText("bad: 1 sand -> 0 gravel", &err) && !err.empty(), "parser rejects a zero output count");
    check(!small.loadFromText("bad: -> 2 gravel", &err) && !err.empty(), "parser rejects missing inputs");
    check(!small.loadFromText("bad: 1 sand ->", &err) && !err.empty(), "parser rejects missing outputs");
    check(!small.loadFromText("mix: 1 sand -> 2 gravel\nmix: 1 dirt -> 2 sand\n", &err) && !err.empty(),
          "parser rejects a duplicate recipe id");
    check(!small.loadFromText("# only comments\n", &err) && !err.empty(), "parser rejects a text with no recipes");
    check(small.all().size() == 1 && small.all()[0].id == "mix", "failed load keeps the old recipes");
    check(!small.loadFromFile("no_such_recipes_file.txt", &err) && !err.empty(), "missing recipe file fails cleanly");
  }
}

void testCraftingKnappingAndClay() {
  using namespace sandbox;
  ItemLedger ledger;
  check(ledger.count(Material::StoneShard) == 0 && ledger.count(CraftItem::Clay) == 0, "a new item ledger is empty");
  check(ledger.count(Material::None) == 0 && ledger.count(CraftItem::None) == 0 &&
            ledger.count(static_cast<CraftItem>(255)) == 0,
        "invalid item indices read as zero");

  ledger.add(Material::StoneShard, 5);
  check(ledger.count(Material::StoneShard) == 5, "items accumulate in the ledger");
  check(!ledger.remove(Material::StoneShard, 6) && ledger.count(Material::StoneShard) == 5,
        "removing more than held fails and leaves the ledger unchanged");
  check(ledger.remove(Material::StoneShard, 0) && ledger.remove(Material::StoneShard, 2) &&
            ledger.count(Material::StoneShard) == 3,
        "removing zero or part of a stack leaves the rest");
  ledger.add(Material::None, 4);
  ledger.add(CraftItem::None, 4);
  check(ledger.count(Material::None) == 0 && ledger.count(CraftItem::None) == 0, "adding None is ignored");

  bool craftNamesOk = CraftItemCount == 17;
  std::vector<std::string> craftNames;
  for (std::size_t i = 1; i < CraftItemCount; i++) {
    const CraftItem item = static_cast<CraftItem>(i);
    const char* name = craftItemName(item);
    if (name == nullptr || name[0] == '\0' || std::strcmp(name, "none") == 0 ||
        std::find(craftNames.begin(), craftNames.end(), name) != craftNames.end()) {
      craftNamesOk = false;
    }
    craftNames.emplace_back(name != nullptr ? name : "");
  }
  check(craftNamesOk, "every craft item has a unique non-empty name");
  check(std::strcmp(craftItemName(CraftItem::None), "none") == 0 &&
            std::strcmp(craftItemName(CraftItem::Count), "none") == 0,
        "None and Count have no craft item name");

  // Stone-shard knapping: axe, knife, shovel and prospecting pick.
  bool knapRulesOk = KnapToolCount == 4;
  std::vector<std::string> knapIds;
  for (std::size_t i = 0; i < KnapToolCount; i++) {
    const KnapTool tool = static_cast<KnapTool>(i);
    const KnappingRecipe* rule = knappingRecipe(tool);
    if (rule == nullptr || rule->tool != tool || rule->output == CraftItem::None || rule->stoneShards == 0 ||
        rule->strikes == 0 || rule->id == nullptr || rule->id[0] == '\0' || rule->what == nullptr ||
        rule->what[0] == '\0' || std::strcmp(knapToolName(tool), "none") == 0 ||
        std::find(knapIds.begin(), knapIds.end(), rule->id) != knapIds.end()) {
      knapRulesOk = false;
    }
    if (rule != nullptr) knapIds.emplace_back(rule->id != nullptr ? rule->id : "");
  }
  check(knapRulesOk, "all four knapping tools have valid unique recipes");
  check(knappingRecipe(static_cast<KnapTool>(KnapToolCount)) == nullptr &&
            std::strcmp(knapToolName(static_cast<KnapTool>(KnapToolCount)), "none") == 0,
        "unknown knapping tools are rejected");

  for (std::size_t i = 0; i < KnapToolCount; i++) {
    const KnapTool tool = static_cast<KnapTool>(i);
    const KnappingRecipe* rule = knappingRecipe(tool);
    if (rule == nullptr) continue;
    ItemLedger l;
    l.add(Material::StoneShard, rule->stoneShards + 2);
    const KnapResult res = knapStoneTool(tool, l);
    check(res.ok && res.error == KnapError::None && res.output == rule->output && res.outputCount == 1 &&
              res.shardsUsed == rule->stoneShards && res.strikes == rule->strikes,
          "knapping a tool returns its recipe output, shard cost and strikes");
    check(l.count(rule->output) == 1 && l.count(Material::StoneShard) == 2,
          "knapping consumes exactly the recipe shards and adds one tool");

    ItemLedger poor;
    poor.add(Material::StoneShard, rule->stoneShards - 1);
    const KnapResult miss = knapStoneTool(tool, poor);
    check(!miss.ok && miss.error == KnapError::MissingShards && miss.output == CraftItem::None &&
              poor.count(Material::StoneShard) == rule->stoneShards - 1 && poor.count(rule->output) == 0,
          "knapping with too few shards fails and changes nothing");
  }

  {
    ItemLedger l;
    l.add(Material::StoneShard, 99);
    const KnapResult res = knapStoneTool(static_cast<KnapTool>(KnapToolCount), l);
    check(!res.ok && res.error == KnapError::UnknownTool && l.count(Material::StoneShard) == 99,
          "knapping an unknown tool fails and changes nothing");
  }

  // Clay forming: bowl, crucible and tool/ingot molds.
  bool clayRulesOk = ClayFormCount == 4;
  std::vector<std::string> formIds;
  for (std::size_t i = 0; i < ClayFormCount; i++) {
    const ClayForm form = static_cast<ClayForm>(i);
    const ClayFormRecipe* rule = clayFormRecipe(form);
    if (rule == nullptr || rule->form != form || rule->unfired == CraftItem::None || rule->fired == CraftItem::None ||
        rule->unfired == rule->fired || rule->clay == 0 || rule->strokes == 0 || !(rule->fireSeconds > 0.0) ||
        rule->id == nullptr || rule->id[0] == '\0' || rule->what == nullptr || rule->what[0] == '\0' ||
        std::strcmp(clayFormName(form), "none") == 0 ||
        std::find(formIds.begin(), formIds.end(), rule->id) != formIds.end()) {
      clayRulesOk = false;
    }
    if (rule != nullptr) formIds.emplace_back(rule->id != nullptr ? rule->id : "");
  }
  check(clayRulesOk, "all four clay forms have valid unique recipes");
  check(clayFormRecipe(static_cast<ClayForm>(ClayFormCount)) == nullptr &&
            std::strcmp(clayFormName(static_cast<ClayForm>(ClayFormCount)), "none") == 0,
        "unknown clay forms are rejected");

  for (std::size_t i = 0; i < ClayFormCount; i++) {
    const ClayForm form = static_cast<ClayForm>(i);
    const ClayFormRecipe* rule = clayFormRecipe(form);
    if (rule == nullptr) continue;
    const uint32_t batch = 3;
    ItemLedger l;
    l.add(CraftItem::Clay, rule->clay * batch + 1);
    const ClayFormResult res = formClay(form, batch, l);
    check(res.ok && res.error == ClayFormError::None && res.unfired == rule->unfired && res.count == batch &&
              res.clayUsed == rule->clay * batch && res.strokes == rule->strokes * batch,
          "forming clay returns the unfired item, count, clay cost and strokes");
    check(l.count(rule->unfired) == batch && l.count(CraftItem::Clay) == 1,
          "clay forming consumes the recipe clay and adds the unfired batch");

    ItemLedger stocked;
    stocked.add(CraftItem::Clay, 100);
    const ClayFormResult zero = formClay(form, 0, stocked);
    const ClayFormResult tooMany = formClay(form, ClayFormMaxBatch + 1, stocked);
    check(!zero.ok && zero.error == ClayFormError::BadCount && !tooMany.ok &&
              tooMany.error == ClayFormError::BadCount && stocked.count(CraftItem::Clay) == 100,
          "clay forming rejects zero and oversized batches without consuming clay");

    ItemLedger empty;
    const ClayFormResult miss = formClay(form, 1, empty);
    check(!miss.ok && miss.error == ClayFormError::MissingClay && miss.unfired == CraftItem::None &&
              empty.count(rule->unfired) == 0 && empty.count(CraftItem::Clay) == 0,
          "forming clay without raw clay fails and changes nothing");
  }

  {
    ItemLedger l;
    l.add(CraftItem::Clay, 50);
    const ClayFormResult res = formClay(static_cast<ClayForm>(ClayFormCount), 1, l);
    check(!res.ok && res.error == ClayFormError::UnknownForm && l.count(CraftItem::Clay) == 50,
          "forming an unknown shape fails and changes nothing");
  }
}

void testPitKilnAndSmelting() {
  using namespace sandbox;

  // Pit kilns: load, light with wood, fire for the recipe duration, collect fired clay.
  {
    PitKilnState kiln;
    ItemLedger empty;
    check(empty.count(Material::Wood) == 0 && !kiln.loaded() && !kiln.firing() && !kiln.done(),
          "a new pit kiln is empty");
    check(loadPitKiln(kiln, ClayForm::Bowl, 1, empty) == PitKilnError::MissingItems,
          "loading missing unfired clay fails");
    check(lightPitKiln(kiln, empty) == PitKilnError::EmptyKiln, "lighting an empty kiln fails");
    check(collectPitKiln(kiln, empty) == PitKilnError::EmptyKiln, "collecting an empty kiln fails");

    ItemLedger stocked;
    stocked.add(CraftItem::ClayBowl, 20);
    check(loadPitKiln(kiln, static_cast<ClayForm>(ClayFormCount), 1, stocked) == PitKilnError::UnknownForm,
          "loading an unknown clay form fails");
    check(loadPitKiln(kiln, ClayForm::Bowl, 0, stocked) == PitKilnError::BadCount &&
              loadPitKiln(kiln, ClayForm::Bowl, PitKilnCapacity + 1, stocked) == PitKilnError::BadCount,
          "loading zero or too many items fails");
    check(kiln.phase == PitKilnPhase::Empty && stocked.count(CraftItem::ClayBowl) == 20,
          "failed pit-kiln loads leave the kiln and ledger unchanged");
  }

  for (std::size_t i = 0; i < ClayFormCount; i++) {
    const ClayForm form = static_cast<ClayForm>(i);
    const ClayFormRecipe* rule = clayFormRecipe(form);
    if (rule == nullptr) continue;
    const uint32_t batch = 2;
    ItemLedger l;
    l.add(rule->unfired, batch + 1);
    PitKilnState kiln;
    check(loadPitKiln(kiln, form, batch, l) == PitKilnError::None, "pit kiln loads formed clay");
    check(kiln.phase == PitKilnPhase::Loaded && kiln.loaded() && !kiln.firing() && !kiln.done() &&
              kiln.form == form && kiln.count == batch && kiln.duration == rule->fireSeconds && kiln.elapsed == 0.0,
          "a loaded pit kiln keeps the form, count and firing duration");
    check(l.count(rule->unfired) == 1 && l.count(rule->fired) == 0,
          "loading the kiln takes the unfired items from the ledger");
    check(loadPitKiln(kiln, form, 1, l) == PitKilnError::AlreadyLoaded && l.count(rule->unfired) == 1,
          "a loaded pit kiln rejects a second load");
    check(collectPitKiln(kiln, l) == PitKilnError::NotReady && l.count(rule->fired) == 0,
          "an unlit pit kiln has nothing to collect");
    check(lightPitKiln(kiln, l) == PitKilnError::MissingFuel && kiln.phase == PitKilnPhase::Loaded,
          "lighting a kiln without wood fails");
    advancePitKiln(kiln, rule->fireSeconds);
    check(kiln.phase == PitKilnPhase::Loaded && kiln.elapsed == 0.0, "an unlit pit kiln does not fire");

    const uint32_t needWood = batch * PitKilnWoodPerItem;
    if (needWood > 1) {
      l.add(Material::Wood, needWood - 1);
      check(lightPitKiln(kiln, l) == PitKilnError::MissingFuel && l.count(Material::Wood) == needWood - 1 &&
                kiln.phase == PitKilnPhase::Loaded,
            "lighting with too little wood fails and keeps the wood");
    }
    l.add(Material::Wood, needWood - l.count(Material::Wood));
    check(lightPitKiln(kiln, l) == PitKilnError::None, "lighting a loaded kiln with wood succeeds");
    check(kiln.phase == PitKilnPhase::Firing && kiln.firing() && l.count(Material::Wood) == 0,
          "a lit kiln fires and consumes its fuel wood");
    check(lightPitKiln(kiln, l) == PitKilnError::AlreadyLit, "a firing kiln cannot be lit twice");

    advancePitKiln(kiln, 0.0);
    advancePitKiln(kiln, -1.0);
    advancePitKiln(kiln, std::nan(""));
    check(kiln.phase == PitKilnPhase::Firing && kiln.elapsed == 0.0,
          "zero, negative and NaN steps do not advance the kiln");
    advancePitKiln(kiln, rule->fireSeconds * 0.5);
    check(kiln.phase == PitKilnPhase::Firing && near(kiln.elapsed, rule->fireSeconds * 0.5, 1e-12),
          "the pit kiln advances by partial time");
    check(collectPitKiln(kiln, l) == PitKilnError::NotReady && l.count(rule->fired) == 0 &&
              kiln.phase == PitKilnPhase::Firing,
          "a firing kiln has nothing to collect yet");
    advancePitKiln(kiln, rule->fireSeconds);
    check(kiln.phase == PitKilnPhase::Done && kiln.done() && kiln.loaded() && !kiln.firing() &&
              kiln.elapsed == rule->fireSeconds,
          "the pit kiln finishes at the recipe duration and clamps elapsed time");
    advancePitKiln(kiln, 5.0);
    check(kiln.phase == PitKilnPhase::Done && kiln.elapsed == rule->fireSeconds,
          "extra time does not overfire a done kiln");
    check(collectPitKiln(kiln, l) == PitKilnError::None, "a done pit kiln gives up its fired items");
    check(l.count(rule->fired) == batch && l.count(rule->unfired) == 1,
          "collecting the kiln adds the fired batch");
    check(kiln.phase == PitKilnPhase::Empty && !kiln.loaded() && kiln.count == 0 && kiln.elapsed == 0.0 &&
              kiln.duration == 0.0,
          "collecting resets the pit kiln");
    check(collectPitKiln(kiln, l) == PitKilnError::EmptyKiln, "an emptied kiln cannot be collected twice");
  }

  // Crucible / bloomery smelting and their recipe table.
  bool smeltRulesOk = SmeltRecipeCount == 3;
  std::vector<std::string> smeltIds;
  for (const SmeltRecipe& r : SmeltRules) {
    const bool oreOk = r.ore == Material::CopperOre || r.ore == Material::TinOre || r.ore == Material::IronOre;
    const bool outputOk = r.output == CraftItem::CopperBar || r.output == CraftItem::TinBar ||
                          r.output == CraftItem::IronBar;
    const bool vesselOk = (r.method == SmeltMethod::Crucible && r.vessel == CraftItem::FiredCrucible) ||
                          (r.method == SmeltMethod::Bloomery && r.vessel == CraftItem::None);
    if (!oreOk || !outputOk || !vesselOk || r.oreCount == 0 || r.fuelWood == 0 || r.outputCount == 0 ||
        !(r.seconds > 0.0) || !(r.temperatureC > 0.0) || r.id == nullptr || r.id[0] == '\0' || r.what == nullptr ||
        r.what[0] == '\0' || std::strcmp(smeltMethodName(r.method), "none") == 0 ||
        smeltRecipe(r.method, r.ore) != &r || std::find(smeltIds.begin(), smeltIds.end(), r.id) != smeltIds.end()) {
      smeltRulesOk = false;
    }
    smeltIds.emplace_back(r.id != nullptr ? r.id : "");
  }
  check(smeltRulesOk, "crucible and bloomery smelt recipes are complete and unique");
  check(smeltRecipe(SmeltMethod::Crucible, Material::IronOre) == nullptr &&
            smeltRecipe(SmeltMethod::Bloomery, Material::CopperOre) == nullptr &&
            smeltRecipe(SmeltMethod::Crucible, Material::Sand) == nullptr,
        "unsupported method/ore combinations have no smelt recipe");
  check(std::strcmp(smeltMethodName(static_cast<SmeltMethod>(SmeltMethodCount)), "none") == 0,
        "unknown smelt methods have no name");

  for (const SmeltRecipe& rule : SmeltRules) {
    ItemLedger noOre;
    noOre.add(rule.ore, rule.oreCount - 1);
    noOre.add(Material::Wood, rule.fuelWood + 1);
    if (rule.vessel != CraftItem::None) noOre.add(rule.vessel, 1);
    SmeltState badState;
    check(startSmelting(rule.method, rule.ore, noOre, badState) == SmeltError::MissingOre && !badState.active &&
              noOre.count(rule.ore) == rule.oreCount - 1 && noOre.count(Material::Wood) == rule.fuelWood + 1,
          "smelting without enough ore fails and changes nothing");

    ItemLedger noFuel;
    noFuel.add(rule.ore, rule.oreCount);
    noFuel.add(Material::Wood, rule.fuelWood - 1);
    if (rule.vessel != CraftItem::None) noFuel.add(rule.vessel, 1);
    check(startSmelting(rule.method, rule.ore, noFuel, badState) == SmeltError::MissingFuel && !badState.active &&
              noFuel.count(rule.ore) == rule.oreCount && noFuel.count(Material::Wood) == rule.fuelWood - 1,
          "smelting without enough fuel fails and changes nothing");

    ItemLedger l;
    l.add(rule.ore, rule.oreCount + 1);
    l.add(Material::Wood, rule.fuelWood + 2);
    SmeltState state;
    if (rule.vessel != CraftItem::None) {
      check(startSmelting(rule.method, rule.ore, l, state) == SmeltError::MissingVessel && !state.active &&
                l.count(rule.ore) == rule.oreCount + 1 && l.count(Material::Wood) == rule.fuelWood + 2,
            "crucible smelting without a fired crucible fails and consumes nothing");
      l.add(rule.vessel, 1);
    }
    check(startSmelting(rule.method, rule.ore, l, state) == SmeltError::None && state.active && !state.done() &&
              state.elapsed == 0.0 && state.recipe.output == rule.output && state.recipe.seconds == rule.seconds,
          "smelting starts with its recipe state");
    check(l.count(rule.ore) == 1 && l.count(Material::Wood) == 2 &&
              (rule.vessel == CraftItem::None || l.count(rule.vessel) == 1),
          "starting a smelt consumes ore and fuel and keeps the vessel");
    check(startSmelting(rule.method, rule.ore, l, state) == SmeltError::AlreadyActive &&
              l.count(rule.ore) == 1 && l.count(Material::Wood) == 2,
          "a second smelt cannot start while one is active");
    check(finishSmelting(state, l) == SmeltError::NotReady && state.active && l.count(rule.output) == 0,
          "an unheated smelt cannot finish");
    advanceSmelting(state, 0.0);
    advanceSmelting(state, -1.0);
    advanceSmelting(state, std::nan(""));
    check(state.active && state.elapsed == 0.0, "invalid smelt steps do not advance the smelt");
    advanceSmelting(state, rule.seconds * 0.5);
    check(state.active && near(state.elapsed, rule.seconds * 0.5, 1e-12) && !state.done(),
          "the smelt advances by partial time");
    check(finishSmelting(state, l) == SmeltError::NotReady && state.active && l.count(rule.output) == 0,
          "a half-heated smelt cannot finish");
    advanceSmelting(state, rule.seconds);
    check(state.active && state.done() && state.elapsed == rule.seconds,
          "smelting finishes at the recipe duration and clamps elapsed time");
    check(finishSmelting(state, l) == SmeltError::None && !state.active && state.elapsed == 0.0 &&
              l.count(rule.output) == rule.outputCount &&
              (rule.vessel == CraftItem::None || l.count(rule.vessel) == 1),
          "finishing a smelt adds its bar and keeps the fired crucible");
    check(finishSmelting(state, l) == SmeltError::NotActive && l.count(rule.output) == rule.outputCount,
          "finishing the same smelt twice fails without adding more bars");
  }

  for (const SmeltRecipe& rule : SmeltRules) {
    ItemLedger l;
    l.add(rule.ore, rule.oreCount);
    l.add(Material::Wood, rule.fuelWood);
    if (rule.vessel != CraftItem::None) l.add(rule.vessel, 1);
    check(smeltOre(rule.method, rule.ore, l) == SmeltError::None && l.count(rule.ore) == 0 &&
              l.count(Material::Wood) == 0 && l.count(rule.output) == rule.outputCount &&
              (rule.vessel == CraftItem::None || l.count(rule.vessel) == 1),
          "one-call smelting consumes exact ore and fuel, makes the bar and keeps the vessel");
  }

  {
    ItemLedger l;
    l.add(Material::IronOre, 3);
    l.add(Material::Wood, 3);
    l.add(CraftItem::FiredCrucible, 1);
    check(smeltOre(SmeltMethod::Crucible, Material::IronOre, l) == SmeltError::UnknownRecipe &&
              l.count(Material::IronOre) == 3 && l.count(Material::Wood) == 3 &&
              l.count(CraftItem::FiredCrucible) == 1 && l.count(CraftItem::IronBar) == 0,
          "smelting an unsupported ore fails and changes nothing");

    ItemLedger poor;
    poor.add(Material::CopperOre, 2);
    poor.add(Material::Wood, 1);
    check(smeltOre(SmeltMethod::Crucible, Material::CopperOre, poor) == SmeltError::MissingVessel &&
              poor.count(Material::CopperOre) == 2 && poor.count(Material::Wood) == 1 &&
              poor.count(CraftItem::CopperBar) == 0,
          "one-call crucible smelting without the vessel fails and consumes nothing");
  }

  // Smelting is driven by sensible and latent heat: copper and iron reach their real melting points only after
  // absorbing their full thermal budget.
  for (const SmeltRecipe& rule : SmeltRules) {
    if (rule.ore != Material::CopperOre && rule.ore != Material::IronOre) continue;
    ItemLedger l;
    l.add(rule.ore, rule.oreCount);
    l.add(Material::Wood, rule.fuelWood);
    if (rule.vessel != CraftItem::None) l.add(rule.vessel, 1);
    SmeltState state;
    const Substance substance = rule.ore == Material::IronOre ? Substance::Iron : Substance::Copper;
    const BulkProperties props = bulkProperties(substance, RoomTemperatureK);
    check(startSmelting(rule.method, rule.ore, l, state) == SmeltError::None && state.charge.valid() &&
              near(state.temperatureK(), RoomTemperatureK, 1e-9) && state.meltedFraction() == 0.0,
          "a smelt charge starts cold at room temperature");
    advanceSmelting(state, rule.seconds * 0.5);
    check(state.temperatureK() > RoomTemperatureK + 100.0 && state.temperatureK() < props.meltingPointK &&
              state.meltedFraction() == 0.0,
          "half the smelt time brings the charge sensible heat but no melt yet");
    advanceSmelting(state, rule.seconds * 0.5);
    check(near(state.temperatureK(), props.meltingPointK, 1.0) && state.meltedFraction() >= 1.0 &&
              state.done(),
          "the smelt completes at the lattice melting point after its latent heat plateau");
    check(near(rule.temperatureC, props.meltingPointK - 273.15, 1.0),
          "the recipe smelt temperature matches the material physics melting point");
  }
  // The survival forge uses the same 1 kg charge, 33 kW furnace and 2 W/K loss. Check its melt times stay inside
  // the existing survival test waits (copper bars within 60 s, iron bars within 90 s, glass within 60 s).
  auto forgeMeltSeconds = [](Substance substance) {
    ThermalBody body(substance, 1.0, RoomTemperatureK);
    double t = 0.0;
    while (body.meltedFraction() < 1.0 && t < 120.0) {
      body.step(RoomTemperatureK, 0.25, 2.0, 33000.0);
      t += 0.25;
    }
    return t;
  };
  const double copperMelt = forgeMeltSeconds(Substance::Copper), ironMelt = forgeMeltSeconds(Substance::Iron),
               silicaMelt = forgeMeltSeconds(Substance::Silica);
  check(copperMelt > 15.0 && copperMelt * 2.0 < 60.0 && ironMelt > copperMelt && ironMelt * 2.0 < 90.0 &&
            silicaMelt < 60.0,
        "forge thermal budgets keep copper, iron and glass smelts within the game's wait budgets");
}

void testBulkStore() {
  using namespace sandbox;
  AnalyticAdapter world(0);
  const ChartFrame chart = world.chartOf(makeAnchor(0.9, 0.35, -0.25, 0));
  EditStore store;

  BulkEdit sand;
  sand.anchor = world.anchorAt(chart, 12.5, -3.25, 2.0);
  sand.material = Material::Sand;
  sand.amount = 0.05;
  sand.kind = EditKind::Deposited;
  check(store.addBulk(world, sand), "add a sand bulk edit");
  check(sand.id != 0 && sand.revision != 0, "bulk edit gets id and revision");
  check(sand.body == 0, "bulk edit takes the adapter body");
  check(store.bulkCount() == 1, "one bulk record is stored");

  const BulkEdit* found = store.findBulkNear(world, sand.anchor);
  check(found != nullptr && found->id == sand.id, "find bulk record by its anchor");
  check(found != nullptr && found->material == Material::Sand && found->amount == 0.05, "bulk fields are stored");
  check(found != nullptr && found->anchor.height == 2.0 && found->anchor.nx == sand.anchor.nx &&
            found->anchor.ny == sand.anchor.ny && found->anchor.nz == sand.anchor.nz,
        "record keeps full double coordinates");

  BulkEdit duplicate;
  duplicate.anchor = world.anchorAt(chart, 12.5 + 0.01, -3.25, 2.0);
  duplicate.material = Material::Dirt;
  duplicate.amount = 0.01;
  check(!store.addBulk(world, duplicate), "duplicate within 2 cm is rejected");
  check(store.bulkCount() == 1, "rejected duplicate is not stored");

  // Two edits 0.10 m apart both stay. The 0.25 m hash step does not snap or merge records.
  BulkEdit other;
  other.anchor = world.anchorAt(chart, 12.5 + 0.10, -3.25, 2.0);
  other.material = Material::Gravel;
  other.amount = 0.03;
  check(store.addBulk(world, other), "edit 0.10 m away is accepted");
  check(store.bulkCount() == 2, "two close bulk records are stored");
  check(other.anchor.nx != sand.anchor.nx || other.anchor.ny != sand.anchor.ny ||
            other.anchor.nz != sand.anchor.nz,
        "close records keep different full double anchors");
  const BulkEdit* nearOther = store.findBulkNear(world, other.anchor, 0.01);
  check(nearOther != nullptr && nearOther->id == other.id, "find returns the record near the anchor");
  check(nearOther != nullptr && nearOther->anchor.nx == other.anchor.nx &&
            nearOther->anchor.ny == other.anchor.ny && nearOther->anchor.nz == other.anchor.nz &&
            nearOther->anchor.height == other.anchor.height,
        "stored record keeps full double anchor values");
  check(store.findBulkNear(world, world.anchorAt(chart, 12.5 + 0.055, -3.25, 2.0), 0.01) == nullptr,
        "no record is found in the gap between two edits");

  BulkEdit water;
  water.anchor = world.anchorAt(chart, 40.0, 10.0, 3.123456789012345);
  water.material = Material::Water;
  water.amount = 1.25;
  check(store.addBulk(world, water), "add a water edit");
  const BulkEdit* foundWater = store.findBulkNear(world, water.anchor, 0.001);
  check(foundWater != nullptr && foundWater->anchor.height == 3.123456789012345 &&
            foundWater->material == Material::Water && foundWater->amount == 1.25,
        "water record keeps exact double height and volume");

  BulkEdit stone;
  stone.anchor = world.anchorAt(chart, -30.0, 22.0, 1.5);
  stone.material = Material::StoneShard;
  stone.amount = 0.2;
  check(store.addBulk(world, stone), "stone shards use the bulk store");

  BulkEdit wood;
  wood.anchor = world.anchorAt(chart, -50.0, 22.0, 1.5);
  wood.material = Material::Wood;
  wood.amount = 1.0;
  check(!store.addBulk(world, wood), "wood is rejected by the bulk store");

  BulkEdit badAmount;
  badAmount.anchor = world.anchorAt(chart, -55.0, 22.0, 1.5);
  badAmount.material = Material::Sand;
  badAmount.amount = 0;
  check(!store.addBulk(world, badAmount), "zero amount is rejected");

  BulkEdit badAnchor;
  badAnchor.anchor = PlanetAnchor{ 0, 0, 0, 1 };
  badAnchor.material = Material::Sand;
  badAnchor.amount = 0.1;
  check(!store.addBulk(world, badAnchor), "zero anchor is rejected");
  check(store.bulkCount() == 4, "invalid edits are not stored");

  check(store.removeBulk(water.id), "remove a bulk record");
  check(store.findBulkNear(world, water.anchor, 0.001) == nullptr, "removed record is gone");
  check(!store.removeBulk(water.id), "removing the same record twice returns false");
  check(store.bulkCount() == 3, "bulk count drops after remove");

  BulkEdit again;
  again.anchor = water.anchor;
  again.material = Material::Dirt;
  again.amount = 0.01;
  check(store.addBulk(world, again), "the same place can be edited again after remove");
  check(again.id != water.id, "a new record gets a new id");
  check(store.bulkCount() == 4, "bulk count after re-adding");
}

void testLogStore() {
  using namespace sandbox;
  AnalyticAdapter world(0);
  const ChartFrame chart = world.chartOf(makeAnchor(0.9, 0.35, -0.25, 0));
  EditStore store;

  const PlanetAnchor a = world.anchorAt(chart, 10.0, 5.0, 3.3);
  const PlanetAnchor b = world.anchorAt(chart, 14.0, 5.0, 3.3);
  LogRecord log;
  log.a = a;
  log.b = b;
  log.length = 4.0;
  log.radius = 0.15;
  log.state = LogState::Static;
  check(store.addLog(world, log), "add a static log");
  check(log.id != 0 && log.revision != 0 && log.body == 0, "log gets id, revision and body");
  check(store.logCount() == 1, "one log record is stored");

  const PlanetAnchor mid = world.anchorAt(chart, 12.0, 5.0, 3.3);
  const LogRecord* found = store.findLogNear(world, mid);
  check(found != nullptr && found->id == log.id, "find log near its middle");
  check(found != nullptr && found->state == LogState::Static, "static log keeps its state");
  check(found != nullptr && found->a.height == 3.3 && found->b.height == 3.3 && found->a.nx == log.a.nx &&
            found->b.nx == log.b.nx,
        "log keeps full double endpoints");
  check(found != nullptr && found->length == 4.0 && found->radius == 0.15, "log keeps its length and radius");

  const double along = store.distanceToLog(world, log, mid);
  check(along >= 0.0 && along < 0.01, "point at log middle lies on the log");

  const PlanetAnchor beside = world.anchorAt(chart, 12.0, 6.0, 3.3);
  const double side = store.distanceToLog(world, log, beside);
  check(near(side, 1.0, 0.01), "point 1 m to the side is 1 m from the log");

  LogRecord dup = log;
  dup.id = 0;
  check(!store.addLog(world, dup), "duplicate log with the same middle is rejected");
  check(store.logCount() == 1, "rejected duplicate log is not stored");

  LogRecord loose;
  loose.a = world.anchorAt(chart, 20.0, 5.0, 3.4);
  loose.b = world.anchorAt(chart, 22.5, 5.0, 3.4);
  loose.length = 2.5;
  loose.radius = 0.12;
  loose.state = LogState::Loose;
  check(store.addLog(world, loose), "add a loose log");
  check(loose.id != 0 && loose.id != log.id, "loose log gets a new id");
  check(store.logCount() == 2, "two log records are stored");
  const LogRecord* foundLoose = store.findLogNear(world, world.anchorAt(chart, 21.25, 5.0, 3.4));
  check(foundLoose != nullptr && foundLoose->state == LogState::Loose, "loose log is found and keeps its state");

  LogRecord bad;
  bad.a = a;
  bad.b = a;
  bad.length = 1.0;
  bad.radius = 0.1;
  check(!store.addLog(world, bad), "log with equal endpoints is rejected");
  bad.a = a;
  bad.b = b;
  bad.length = 0;
  bad.radius = 0.1;
  check(!store.addLog(world, bad), "log with zero length is rejected");
  bad.length = 4.0;
  bad.radius = 0;
  check(!store.addLog(world, bad), "log with zero radius is rejected");

  check(store.removeLog(log.id), "remove a log record");
  check(store.findLogNear(world, mid) == nullptr, "removed log is gone");
  check(store.logCount() == 1, "log count drops after remove");
  check(!store.removeLog(log.id), "removing the same log twice returns false");
}

void testTreeCutSegments() {
  using namespace sandbox;
  const double pi = std::acos(-1.0);
  AnalyticAdapter world(0);
  PlanetAnchor base = makeAnchor(0.9, 0.35, -0.25, 0.0);
  base.height = world.groundHeight(base);
  Tree tree;
  tree.base = base;
  tree.height = 7.0;
  tree.baseRadius = 0.35;
  tree.topRadius = 0.10;

  check(near(treeTrunkRadius(tree, 0.0), tree.baseRadius, 1e-12) &&
            near(treeTrunkRadius(tree, tree.height * 0.5), (tree.baseRadius + tree.topRadius) * 0.5, 1e-12) &&
            near(treeTrunkRadius(tree, tree.height), tree.topRadius, 1e-12),
        "trunk radius tapers linearly from base to top");
  check(near(treeTrunkRadius(tree, -1.0), tree.baseRadius, 1e-12) &&
            near(treeTrunkRadius(tree, tree.height + 1.0), tree.topRadius, 1e-12),
        "trunk radius clamps outside the trunk");
  const double expectedTrunk =
      pi * tree.height * (tree.baseRadius * tree.baseRadius + tree.baseRadius * tree.topRadius +
                          tree.topRadius * tree.topRadius) / 3.0;
  check(near(treeTrunkVolume(tree), expectedTrunk, 1e-9), "whole trunk volume is the tapered frustum formula");
  check(near(treeTrunkVolume(tree, 0.0, 2.0) + treeTrunkVolume(tree, 2.0, tree.height), treeTrunkVolume(tree), 1e-9),
        "trunk volumes add across a horizontal split");
  check(treeTrunkVolume(tree, 3.0, 3.0) == 0.0 && treeTrunkVolume(tree, 4.0, 2.0) == 0.0,
        "empty or inverted trunk intervals have zero volume");

  EditStore store;
  const double logLen = 2.5;
  const LocalPoint baseLocal = world.toLocal(base);
  TreeCutResult cut = cutTreeToLogs(world, store, tree, 1.0, 0.0, logLen, 0.0);
  check(cut.ok && cut.error == TreeCutError::None, "cutting a tree into logs succeeds");
  check(cut.segments == 3 && cut.logs.size() == 3 && store.logCount() == 3, "a 7 m trunk cut in 2.5 m logs makes 3 segments");
  check(near(cut.trunkVolume, expectedTrunk, 1e-9) && near(cut.stumpVolume, 0.0, 1e-12) &&
            near(cut.cutVolume, expectedTrunk, 1e-9),
        "a ground-level cut fells the whole trunk volume");
  check(near(cut.logVolume, cut.cutVolume, 1e-9), "summed log volume equals the felled trunk volume");
  check(near(cut.stumpTop.height, base.height, 1e-12), "ground-level cut leaves the stump top at the base height");

  double measuredVolume = 0.0;
  bool geometryOk = true, storedOk = true, looseOk = true, uniqueIds = true, orderOk = true;
  double along = 0.0;
  const std::vector<LogRecord> stored = store.logRecords(world);
  if (stored.size() != cut.logs.size()) storedOk = false;
  for (std::size_t i = 0; i < cut.logs.size(); i++) {
    const LogRecord& l = cut.logs[i];
    const double d = world.distanceMeters(l.a, l.b);
    const bool finite = std::isfinite(l.a.nx) && std::isfinite(l.a.ny) && std::isfinite(l.a.nz) &&
                        std::isfinite(l.a.height) && std::isfinite(l.b.nx) && std::isfinite(l.b.ny) &&
                        std::isfinite(l.b.nz) && std::isfinite(l.b.height);
    if (!finite || !(l.radius > 0.0) || !(l.length > 0.0) || !near(d, l.length, 1e-6)) geometryOk = false;
    if (!(l.a.height > base.height) || l.length > logLen + 1e-9) geometryOk = false;
    if (l.state != LogState::Loose) looseOk = false;
    if (l.id == 0 || l.revision == 0) uniqueIds = false;
    if (i > 0 && l.id <= cut.logs[i - 1].id) uniqueIds = false;
    const double pieceLen = i + 1 < cut.logs.size() ? logLen : tree.height - 2.0 * logLen;
    if (!near(l.length, pieceLen, 1e-4)) geometryOk = false;
    const PlanetAnchor m = midAnchorOf(l.a, l.b);
    const LogRecord* found = store.findLogNear(world, m);
    if (found == nullptr || found->id != l.id || found->length != l.length || found->radius != l.radius ||
        found->a.nx != l.a.nx || found->b.nz != l.b.nz || found->state != LogState::Loose) {
      storedOk = false;
    }
    if (i < stored.size()) {
      const LogRecord& s = stored[i];
      if (s.id != l.id || s.radius != l.radius || s.length != l.length || s.a.nx != l.a.nx ||
          s.a.height != l.a.height || s.b.nx != l.b.nx || s.state != LogState::Loose) {
        storedOk = false;
      }
    }
    const LocalPoint la = world.toLocal(l.a);
    const LocalPoint lb = world.toLocal(l.b);
    if (!near(la.x, baseLocal.x + along, 1e-3) || !near(la.z, baseLocal.z, 1e-3) ||
        !near(lb.x, baseLocal.x + along + pieceLen, 1e-3) || !near(lb.z, baseLocal.z, 1e-3)) {
      orderOk = false;
    }
    along += pieceLen;
    measuredVolume += logSegmentVolume(l);
  }
  check(geometryOk, "every log has finite double endpoints, its measured length, a positive radius and its cut span");
  check(storedOk, "all cut logs are stored with matching geometry and Loose state");
  check(looseOk, "tree-cut logs default to Loose so falling logs can use a body slot");
  check(uniqueIds, "each cut log gets a distinct nonzero id and revision");
  check(orderOk, "log segments run in order from the stump along the fall direction");
  check(near(measuredVolume, cut.cutVolume, 1e-9), "pi * radius^2 * length over all segments conserves trunk volume");

  // Cutting above ground keeps the stump and only fells the upper trunk.
  EditStore partialStore;
  TreeCutResult partial = cutTreeToLogs(world, partialStore, tree, 0.6, -0.8, 1.0, 1.5);
  check(partial.ok && partial.error == TreeCutError::None, "cutting above the base succeeds");
  check(partial.segments == 6 && partialStore.logCount() == 6, "5.5 m of trunk cut in 1 m logs makes 6 segments");
  check(near(partial.stumpVolume, treeTrunkVolume(tree, 0.0, 1.5), 1e-9) &&
            near(partial.cutVolume, treeTrunkVolume(tree, 1.5, tree.height), 1e-9) &&
            near(partial.stumpVolume + partial.cutVolume, partial.trunkVolume, 1e-9),
        "stump and felled volumes partition the whole trunk");
  check(near(partial.logVolume, partial.cutVolume, 1e-9) && near(partial.stumpTop.height, base.height + 1.5, 1e-12),
        "an elevated cut conserves felled volume and records the stump cut plane");
  bool partialVolumes = true;
  for (const LogRecord& l : partial.logs) {
    if (!near(logSegmentVolume(l), pi * l.radius * l.radius * l.length, 1e-12)) partialVolumes = false;
    if (!near(l.length, partial.logs.back().id == l.id ? 0.5 : 1.0, 1e-4)) partialVolumes = false;
  }
  check(partial.logs.size() == 6 && near(partial.logs.back().length, 0.5, 1e-4),
        "the final short log keeps its exact remainder length");
  check(partialVolumes && near(logSegmentVolume(partial.logs.front()), pi * partial.logs.front().radius *
                                                                             partial.logs.front().radius *
                                                                             partial.logs.front().length,
                               1e-12),
        "logSegmentVolume matches pi * r^2 * length for every segment");

  // A caller can place settled logs directly as Static and move a stored log between states.
  EditStore staticStore;
  TreeCutResult settled = cutTreeToLogs(world, staticStore, tree, 1.0, 0.0, 2.5, 0.0, LogState::Static);
  bool allStatic = settled.ok && settled.segments == 3;
  for (const LogRecord& l : settled.logs) allStatic = allStatic && l.state == LogState::Static;
  check(allStatic, "requesting Static places settled logs directly in the static state");
  const uint64_t firstId = cut.logs[0].id;
  const uint32_t firstRevision = cut.logs[0].revision;
  check(store.setLogState(firstId, LogState::Static), "a Loose log can settle into a Static record");
  const LogRecord* moved = store.findLogNear(world, midAnchorOf(cut.logs[0].a, cut.logs[0].b));
  check(moved != nullptr && moved->id == firstId && moved->state == LogState::Static &&
            moved->revision > firstRevision,
        "settling a log changes its state and revision in place");
  check(!store.setLogState(firstId, static_cast<LogState>(7)) && moved != nullptr &&
            moved->state == LogState::Static,
        "an invalid log state is rejected without changing the record");
  check(!store.setLogState(0xffffffffull, LogState::Static), "setting the state of an unknown log fails");

  EditStore badStateStore;
  const TreeCutResult badStateCut =
      cutTreeToLogs(world, badStateStore, tree, 1.0, 0.0, 2.5, 0.0, static_cast<LogState>(7));
  check(!badStateCut.ok && badStateCut.error == TreeCutError::StoreRejected && badStateStore.logCount() == 0 &&
            badStateStore.logRecords(world).empty(),
        "cutting with an invalid log state is rejected without storing records");

  // Invalid inputs fail before touching the store.
  const std::size_t beforeInvalid = store.logCount();
  const TreeCutResult badHeight = cutTreeToLogs(world, store, Tree{ base, 0.0, 0.3, 0.1 }, 1.0, 0.0);
  const TreeCutResult badRadius = cutTreeToLogs(world, store, Tree{ base, 5.0, 0.2, 0.3 }, 1.0, 0.0);
  Tree nanTree = tree;
  nanTree.base.nx = std::nan("");
  check(badHeight.error == TreeCutError::InvalidTree && badRadius.error == TreeCutError::InvalidTree &&
            cutTreeToLogs(world, store, nanTree, 1.0, 0.0).error == TreeCutError::InvalidTree &&
            !badHeight.ok && !badRadius.ok,
        "invalid tree dimensions or anchors are rejected");
  check(cutTreeToLogs(world, store, tree, 0.0, 0.0).error == TreeCutError::InvalidDirection &&
            cutTreeToLogs(world, store, tree, std::nan(""), 0.0).error == TreeCutError::InvalidDirection,
        "zero or non-finite fall directions are rejected");
  check(cutTreeToLogs(world, store, tree, 1.0, 0.0, 0.0).error == TreeCutError::InvalidLogLength &&
            cutTreeToLogs(world, store, tree, 1.0, 0.0, -1.0).error == TreeCutError::InvalidLogLength &&
            cutTreeToLogs(world, store, tree, 1.0, 0.0, std::nan("")).error == TreeCutError::InvalidLogLength,
        "zero, negative or non-finite log lengths are rejected");
  check(cutTreeToLogs(world, store, tree, 1.0, 0.0, 2.5, -0.1).error == TreeCutError::CutHeightOutOfRange &&
            cutTreeToLogs(world, store, tree, 1.0, 0.0, 2.5, tree.height).error ==
                TreeCutError::CutHeightOutOfRange &&
            cutTreeToLogs(world, store, tree, 1.0, 0.0, 2.5, tree.height + 1.0).error ==
                TreeCutError::CutHeightOutOfRange,
        "a negative or too-high cut height is rejected");
  check(cutTreeToLogs(world, store, tree, 1.0, 0.0, 0.01, 0.0).error == TreeCutError::TooManySegments,
        "a cut producing more than the segment limit is rejected");
  check(store.logCount() == beforeInvalid, "invalid tree cuts add no records");

  // A late duplicate rollback removes earlier segments from the same attempt.
  EditStore referenceStore;
  const TreeCutResult reference = cutTreeToLogs(world, referenceStore, tree, 1.0, 0.0, 2.5, 0.0);
  check(reference.ok && reference.segments == 3, "reference tree cut builds segments for the rollback check");
  EditStore blockedStore;
  LogRecord blocker = reference.logs[1];
  blocker.id = 0;
  blocker.revision = 0;
  check(blockedStore.addLog(world, blocker), "a blocker log occupies the middle segment position");
  const TreeCutResult blocked = cutTreeToLogs(world, blockedStore, tree, 1.0, 0.0, 2.5, 0.0);
  check(!blocked.ok && blocked.error == TreeCutError::StoreRejected && blocked.logs.empty() &&
            blocked.segments == 0 && blocked.logVolume == 0.0,
        "a duplicate segment rejects the whole tree cut");
  check(blockedStore.logCount() == 1 && blockedStore.logRecords(world).size() == 1 &&
            blockedStore.logRecords(world)[0].id == blocker.id,
        "a rejected tree cut rolls back every segment added during the attempt");

  // Static tree logs persist through LOGS; loose ones are not saved.
  const std::string path = "sandbox_tree_logs_test.bin";
  std::string err;
  check(saveSandboxFile(path, world, staticStore, &err), "static tree logs save to the sandbox file");
  EditStore loaded;
  SandboxSaveStats stats;
  check(loadSandboxFile(path, world, loaded, &stats, &err), "static tree logs load from the sandbox file");
  const std::vector<LogRecord> loadedLogs = loaded.logRecords(world);
  bool roundTripOk = stats.logs == static_cast<uint32_t>(settled.segments) &&
                     loadedLogs.size() == settled.logs.size();
  double loadedVolume = 0.0;
  for (std::size_t i = 0; i < loadedLogs.size() && i < settled.logs.size(); i++) {
    const LogRecord& a = loadedLogs[i];
    const LogRecord& b = settled.logs[i];
    if (a.state != LogState::Static || a.length != b.length || a.radius != b.radius || a.a.nx != b.a.nx ||
        a.a.ny != b.a.ny || a.a.nz != b.a.nz || a.a.height != b.a.height || a.b.nx != b.b.nx ||
        a.b.ny != b.b.ny || a.b.nz != b.b.nz || a.b.height != b.b.height) {
      roundTripOk = false;
    }
    loadedVolume += logSegmentVolume(a);
  }
  check(roundTripOk, "loaded static logs keep their double endpoints, length, radius and Static state");
  check(near(loadedVolume, settled.logVolume, 1e-9), "loaded tree logs still conserve the felled trunk volume");

  check(staticStore.setLogState(settled.logs[1].id, LogState::Loose), "one tree log can be marked loose again");
  check(saveSandboxFile(path, world, staticStore, &err), "a store with a loose tree log saves");
  EditStore loadedStaticOnly;
  SandboxSaveStats looseStats;
  check(loadSandboxFile(path, world, loadedStaticOnly, &looseStats, &err), "the file with a loose log loads");
  check(looseStats.logs == 2 && loadedStaticOnly.logCount() == 2,
        "LOGS saves only the Static tree logs and skips loose ones");
  std::remove(path.c_str());

  // The same cut works on the moon radius with an arbitrary fall direction.
  AnalyticAdapter moon(1);
  PlanetAnchor moonBase = makeAnchor(-0.4, 0.8, 0.3, 0.0);
  moonBase.height = moon.groundHeight(moonBase);
  EditStore moonStore;
  const Tree moonTree{ moonBase, 5.0, 0.25, 0.05 };
  const TreeCutResult moonCut = cutTreeToLogs(moon, moonStore, moonTree, 0.3, -0.4, 2.0, 0.0);
  bool moonOk = moonCut.ok && moonCut.segments == 3 && moonStore.logCount() == 3 &&
                near(moonCut.logVolume, moonCut.cutVolume, 1e-9);
  for (const LogRecord& l : moonCut.logs) {
    const LogRecord* found = moonStore.findLogNear(moon, midAnchorOf(l.a, l.b));
    if (l.body != 1 || found == nullptr || found->id != l.id || !near(moon.distanceMeters(l.a, l.b), l.length, 1e-6)) {
      moonOk = false;
    }
  }
  check(moonOk, "tree cutting uses the adapter radius and body on the moon");
}

void testStrataDeterminism() {
  using namespace sandbox;
  RadiusWorld world(600000.0, 0);
  const D3 dirs[] = { dir3(0.9, 0.35, -0.25), dir3(-0.4, 0.8, 0.3), dir3(0.1, -0.7, 0.6) };
  bool deterministic = true, ordered = true;
  bool seen[4] = {};
  for (const D3& dir : dirs) {
    int prev = 0;
    for (double depth = 0; depth <= 600.0; depth += 2.0) {
      const RockType r = strataAt(world, dir, depth);
      deterministic = deterministic && r == strataAt(world, dir, depth);
      const int rank = static_cast<int>(r);
      if (rank < prev) ordered = false;
      prev = rank;
      seen[rank] = true;
    }
  }
  check(deterministic, "strata are deterministic at the same direction and depth");
  check(ordered, "strata stay in depth order and never cross");
  check(seen[0] && seen[1] && seen[2] && seen[3], "all four rock layers appear with depth");
}

void testOreHostRules() {
  using namespace sandbox;
  RadiusWorld world(600000.0, 0);
  const OreType ores[3] = { OreType::Copper, OreType::Tin, OreType::Iron };
  for (OreType ore : ores) {
    OreDisc disc;
    const bool found = findDisc(world, ore, disc);
    check(found, "an ore disc of each type is generated");
    if (!found) continue;
    const RockType host = strataAt(world, disc.center, disc.depth);
    check(hostSupports(host, disc.ore), "every generated disc sits in a compatible host rock");
    const GeologySample sample = sampleAt(world, disc.center, disc.depth);
    check(sample.ore == disc.ore, "a sample at the disc center returns its ore");
    check(sample.rock == host, "a sample at the disc center returns the host rock");
    check(sample.richness > 0.0 && sample.richness <= 1.0, "a sample at the disc center has positive richness");
    check(sampleAt(world, disc.center, disc.depth).ore == sample.ore, "sampleAt is deterministic");
  }

  bool hostOk = true;
  bool richnessOk = true;
  const D3 dirs[] = { dir3(0.9, 0.35, -0.25), dir3(-0.6, 0.2, 0.75), dir3(0.3, -0.8, -0.4) };
  for (const D3& dir : dirs) {
    for (double depth = 0; depth <= 520.0; depth += 3.0) {
      const GeologySample s = sampleAt(world, dir, depth);
      if (s.ore != OreType::None) {
        if (!hostSupports(s.rock, s.ore)) hostOk = false;
      }
      if (s.richness < 0.0 || s.richness > 1.0) richnessOk = false;
    }
  }
  check(hostOk, "no sample at any depth puts ore in an incompatible host rock");
  check(richnessOk, "sample richness stays within 0..1");
}

void testRadiusInvariance() {
  using namespace sandbox;
  RadiusWorld small(120000.0, 0), large(600000.0, 0), moon(31700.0, 1);
  const D3 dirs[] = { dir3(0.9, 0.35, -0.25), dir3(-0.4, 0.8, 0.3), dir3(0.1, -0.7, 0.6) };

  bool sameStrata = true;
  for (const D3& dir : dirs) {
    for (double depth = 0; depth <= 520.0; depth += 7.0) {
      const RockType rs = strataAt(small, dir, depth), rl = strataAt(large, dir, depth),
                      rm = strataAt(moon, dir, depth);
      if (rs != rl || rs != rm) sameStrata = false;
    }
  }
  check(sameStrata, "strata match at 120000 m, 600000 m and moon 31700 m");

  OreDisc disc;
  check(findDisc(large, OreType::Copper, disc), "a test disc is found at 600000 m");
  OreDisc ds;
  const bool hasSmall = discAtDirection(small, disc.center, ds);
  check(hasSmall && ds.ore == disc.ore && ds.depth == disc.depth && ds.radius == disc.radius &&
            ds.thickness == disc.thickness,
        "the same direction cell gives the same disc at 120000 m");

  // On the disc center direction the lateral offset is zero, so depth samples do not depend on the radius.
  bool sameSamples = true;
  for (double depth = 0; depth <= 520.0; depth += 7.0) {
    const GeologySample ss = sampleAt(small, disc.center, depth), sl = sampleAt(large, disc.center, depth);
    if (ss.rock != sl.rock || ss.ore != sl.ore || ss.richness != sl.richness) sameSamples = false;
    const RockType rs = strataAt(small, disc.center, depth), rl = strataAt(large, disc.center, depth);
    if (rs != rl) sameSamples = false;
  }
  check(sameSamples, "sampleAt matches at 120000 m and 600000 m");

  const GeologySample cs = sampleAt(small, disc.center, disc.depth);
  const GeologySample cl = sampleAt(large, disc.center, disc.depth);
  check(cs.ore == disc.ore && cl.ore == disc.ore && cs.richness == cl.richness,
        "sampleAt at the disc center matches at both planet radii");

  OreDisc dm;
  check(findDisc(moon, OreType::Copper, dm), "a test disc is found on the moon");
  const GeologySample cm = sampleAt(moon, dm.center, dm.depth);
  check(cm.ore == dm.ore && cm.richness > 0.0, "sampleAt works on the moon radius");

  const DensityResult dsm = densitySearch(small, disc.center);
  const DensityResult dlg = densitySearch(large, disc.center);
  check(near(dsm.copper, dlg.copper, 1e-12) && near(dsm.tin, dlg.tin, 1e-12) && near(dsm.iron, dlg.iron, 1e-12),
        "densitySearch matches at 120000 m and 600000 m");
  check(dsm.copper > 0.0 && dsm.copper <= 1.0, "density is positive at a copper disc center");
  const DensityResult dmu = densitySearch(moon, dm.center);
  check(dmu.copper > 0.0 && dmu.copper <= 1.0 && dmu.tin >= 0.0 && dmu.tin <= 1.0,
        "densitySearch gives a bounded copper probability at a moon disc");

  NodeReadings ns, nl;
  check(nodeSearch(small, disc.center, disc.depth, 10.0, ns), "node search works at 120000 m");
  check(nodeSearch(large, disc.center, disc.depth, 10.0, nl), "node search works at 600000 m");
  check(ns.get(disc.ore) == ReadingTier::Large && ns.get(disc.ore) == nl.get(disc.ore),
        "node search gives the same center reading at both planet radii");
}

void testDensityAndNodeSearch() {
  using namespace sandbox;
  RadiusWorld world(600000.0, 0);
  OreDisc cu;
  check(findDisc(world, OreType::Copper, cu), "a copper disc is found for prospecting");

  const DensityResult d1 = densitySearch(world, cu.center);
  const DensityResult d2 = densitySearch(world, cu.center);
  check(d1.copper == d2.copper && d1.tin == d2.tin && d1.iron == d2.iron, "densitySearch is deterministic");
  check(d1.copper > 0.0 && d1.copper <= 1.0 && d1.tin >= 0.0 && d1.tin <= 1.0 && d1.iron >= 0.0 &&
            d1.iron <= 1.0,
        "density probabilities stay within 0..1 and show copper at a copper disc");

  NodeReadings center;
  check(nodeSearch(world, cu.center, cu.depth, 10.0, center), "node search accepts a 10 m radius");
  check(center.get(cu.ore) == ReadingTier::Large, "node search at the disc center reads Large");
  check(center.get(OreType::Tin) == ReadingTier::None && center.get(OreType::Iron) == ReadingTier::None,
        "node search reports None for other ores at a single-ore disc");

  NodeReadings nearRim;
  check(nodeSearch(world, cu.center, cu.depth + 20.0, 10.0, nearRim), "node search accepts a deeper sample");
  check(static_cast<int>(nearRim.get(cu.ore)) < static_cast<int>(ReadingTier::Large),
        "node search reads lower away from the disc center");

  NodeReadings far;
  check(nodeSearch(world, cu.center, cu.depth + 40.0, 12.0, far), "node search accepts a 12 m radius");
  check(allNone(far), "node search reads None when the disc is beyond the search radius");

  D3 empty;
  check(findEmptyDirection(world, empty), "an empty direction cell is found");
  NodeReadings emptyRead;
  check(nodeSearch(world, empty, 200.0, 10.0, emptyRead), "node search works in an empty cell");
  check(allNone(emptyRead), "node search reads None in a cell with no disc");
  const DensityResult emptyDensity = densitySearch(world, empty);
  check(std::isfinite(emptyDensity.copper) && emptyDensity.copper >= 0.0 && emptyDensity.copper <= 1.0,
        "regional density is still a bounded probability in an empty cell");

  NodeReadings bad;
  check(!nodeSearch(world, cu.center, cu.depth, 5.0, bad), "node search rejects a radius below 6 m");
  check(allNone(bad), "rejected node search leaves the readings unchanged");
  check(!nodeSearch(world, cu.center, cu.depth, 13.0, bad), "node search rejects a radius above 12 m");
  check(!nodeSearch(world, cu.center, cu.depth, std::nan(""), bad), "node search rejects a non-finite radius");
}

void testSandboxHud() {
  using namespace sandbox;
  RadiusWorld world(600000.0, 0);
  OreDisc cu;
  check(findDisc(world, OreType::Copper, cu), "a copper disc is found for the HUD prospect check");
  DensityResult density;
  NodeReadings readings;
  check(prospectAt(world, cu.center, cu.depth, 10.0, density, readings), "a live prospect accepts the 10 m default radius");
  check(density.copper > 0.0 && readings.get(OreType::Copper) != ReadingTier::None,
        "a live prospect fills regional density and node readings");
  const std::string region = densityText(density);
  check(region.find("Cu ") == 0 && region.find('%') != std::string::npos && region.find("Sn ") != std::string::npos &&
            region.find("Fe ") != std::string::npos,
        "the regional HUD text shows copper, tin and iron probabilities");
  check(nodeText(readings) == "Cu large Sn none Fe none", "the node HUD text names each ore reading");
  check(densityText(DensityResult{}) == "Cu 0% Sn 0% Fe 0%", "empty density formats as zero percentages");
  check(nodeText(NodeReadings{}) == "Cu none Sn none Fe none", "empty node readings format as none");
  DensityResult lastDensity;
  lastDensity.tin = 0.25;
  NodeReadings lastReadings;
  lastReadings.tin = ReadingTier::Small;
  check(!prospectAt(world, cu.center, cu.depth, 5.0, lastDensity, lastReadings) && lastDensity.tin == 0.25 &&
            lastReadings.tin == ReadingTier::Small,
        "a live prospect rejects a radius below 6 m and leaves the last readings");
  check(!prospectAt(world, cu.center, cu.depth, 13.0, lastDensity, lastReadings),
        "a live prospect rejects a radius above 12 m");
  check(!prospectAt(world, cu.center, cu.depth, std::nan(""), lastDensity, lastReadings),
        "a live prospect rejects a non-finite radius");

  ItemStack stack;
  check(stack.volume() == 0.0, "an empty stack has zero volume");
  stack.material = Material::Sand;
  stack.count = 5;
  check(near(stack.volume(), 1.25), "a sand stack reports its volume in cubic metres");
  stack.material = Material::CopperOre;
  stack.count = 4;
  check(near(stack.volume(), 0.25), "an ore shard stack reports 0.0625 m3 per item");

  RecipeBook book;
  std::string err;
  check(book.loadFromText("a: 1 sand -> 2 gravel\nb: 1 stone_shard -> 2 gravel\nc: 2 gravel -> 3 sand\n", &err),
        "the HUD recipe book loads for firstCraftable");
  Inventory inv;
  check(book.firstCraftable(inv) == nullptr, "no active recipe shows when nothing can be crafted");
  inv.add(Material::StoneShard, 2);
  const Recipe* active = book.firstCraftable(inv);
  check(active != nullptr && active->id == "b", "the active recipe is the first one the inventory can craft");
  inv.add(Material::Sand, 1);
  active = book.firstCraftable(inv);
  check(active != nullptr && active->id == "a", "the active recipe follows file order when more than one can be crafted");
  check(book.craft("a", inv).ok, "crafting the active recipe works");
  active = book.firstCraftable(inv);
  check(active != nullptr && active->id == "b", "the active recipe updates after a craft");
}

void testExcavationStore() {
  using namespace sandbox;
  RadiusWorld world(600000.0, 0);
  EditStore store;
  const PlanetAnchor at = makeAnchor(0.9, 0.35, -0.25, 0);

  ExcavationRecord shaft;
  shaft.nx = at.nx;
  shaft.ny = at.ny;
  shaft.nz = at.nz;
  shaft.depth = 12.3456789012345;
  shaft.radius = 1.75;
  check(store.addExcavation(world, shaft), "add an excavation node");
  check(shaft.id != 0 && shaft.revision != 0 && shaft.body == 0, "excavation gets id, revision and body");
  check(store.excavationCount() == 1, "one excavation node is stored");

  ExcavationRecord probe = shaft;
  probe.id = 0;
  probe.radius = 0.0;  // ignored by find
  const ExcavationRecord* found = store.findExcavationNear(world, probe);
  check(found != nullptr && found->id == shaft.id, "find the excavation node near its direction and depth");
  check(found != nullptr && found->nx == shaft.nx && found->ny == shaft.ny && found->nz == shaft.nz &&
            found->depth == shaft.depth && found->radius == shaft.radius,
        "excavation keeps its full double direction, depth and radius");

  ExcavationRecord dup = shaft;
  dup.id = 0;
  dup.depth += 0.01;
  check(!store.addExcavation(world, dup), "a duplicate excavation within 2 cm is rejected");
  check(store.excavationCount() == 1, "rejected excavation is not stored");

  ExcavationRecord second = shaft;
  second.id = 0;
  second.depth += 2.0;
  check(store.addExcavation(world, second), "a second shaft at another depth on the same direction is stored");
  check(store.excavationCount() == 2, "two excavation nodes are stored");
  probe.depth = second.depth;
  const ExcavationRecord* foundSecond = store.findExcavationNear(world, probe);
  check(foundSecond != nullptr && foundSecond->id == second.id, "the deeper shaft is found at its own depth");
  probe.depth = shaft.depth + 1.0;
  check(store.findExcavationNear(world, probe) == nullptr, "no shaft is found between the two depths");

  ExcavationRecord bad = shaft;
  bad.id = 0;
  bad.nx = 0;
  bad.ny = 0;
  bad.nz = 0;
  check(!store.addExcavation(world, bad), "an excavation with a zero direction is rejected");
  bad = shaft;
  bad.id = 0;
  bad.radius = 0.0;
  check(!store.addExcavation(world, bad), "an excavation with zero radius is rejected");
  bad = shaft;
  bad.id = 0;
  bad.depth = -1.0;
  check(!store.addExcavation(world, bad), "an excavation with negative depth is rejected");
  check(store.excavationCount() == 2, "invalid excavation records are not stored");

  check(store.removeExcavation(shaft.id), "remove an excavation node");
  check(store.excavationCount() == 1, "excavation count drops after remove");
  probe.depth = shaft.depth;
  check(store.findExcavationNear(world, probe) == nullptr, "removed excavation is gone");
  check(!store.removeExcavation(shaft.id), "removing the same excavation twice returns false");
}

void testGeologyTerrainBridge() {
  using namespace sandbox;
  AnalyticAdapter world(0);

  check(materialForRock(RockType::Sedimentary) == Material::Sand, "sedimentary rock harvests as sand");
  check(materialForRock(RockType::Metamorphic) == Material::StoneShard, "metamorphic rock harvests as stone shards");
  check(materialForRock(RockType::Igneous) == Material::Gravel, "igneous rock harvests as gravel");
  check(materialForRock(RockType::DeepBasalt) == Material::StoneShard, "deep basalt harvests as stone shards");

  const Probe p = findGoodHit(world);
  check(p.hit.hit, "ray hit for the geology terrain bridge check");
  if (!p.hit.hit) return;
  const D3 n = normalized(d3FromAnchor(p.hit.anchor));
  PlanetAnchor flat = p.hit.anchor;
  flat.height = 0;
  const double surface = world.groundHeight(flat);
  const double depth = surface - p.hit.anchor.height > 0 ? surface - p.hit.anchor.height : 0.0;
  check(groundRockAt(world, p.hit.anchor) == strataAt(world, n, depth),
        "ground rock at a hit matches the strata at its depth below the surface");

  PlanetAnchor deep = p.hit.anchor;
  deep.height = surface - 500.0;
  check(groundRockAt(world, deep) == RockType::DeepBasalt, "ground 500 m below the surface is deep basalt");
  check(groundRockAt(world, deep) == strataAt(world, n, 500.0), "deep ground rock matches strataAt at 500 m");

  EditStore store;
  const double oneDig = 0.25 / (3.14159265358979323846 * DigRadius * DigRadius);
  const Material ground = materialForRock(groundRockAt(world, p.hit.anchor));
  const HarvestResult h = harvestBulk(world, store, p.hit, ground, 0.25);
  check(h.ok && h.fromGround, "harvest of ground rock succeeds");
  check(store.bulkCount() == 1, "harvest keeps one removed bulk record");
  check(store.excavationCount() == 1, "harvest of ground leaves one excavation record");
  const double firstDepth = dugDepthAt(world, store, p.hit.anchor, DigRadius);
  check(firstDepth >= oneDig - 1e-9, "one dig lowers the hole floor by at least one dig depth");
  check(groundRockAt(world, store, p.hit.anchor) == strataAt(world, n, firstDepth),
        "ground rock with the store counts the removed ground in the depth");
  ExcavationRecord probe;
  probe.nx = p.hit.anchor.nx;
  probe.ny = p.hit.anchor.ny;
  probe.nz = p.hit.anchor.nz;
  probe.depth = firstDepth;
  const ExcavationRecord* dug = store.findExcavationNear(world, probe);
  check(dug != nullptr, "excavation record is found at the dug direction and depth");
  check(dug != nullptr && dug->radius == DigRadius, "excavation record keeps the dig radius");
  check(dug != nullptr && dug->nx == p.hit.anchor.nx && dug->ny == p.hit.anchor.ny && dug->nz == p.hit.anchor.nz,
        "excavation record keeps the full double hit direction");
  check(!recordDig(world, store, p.hit), "a second dig at the same place does not add a duplicate excavation");
  check(store.excavationCount() == 1, "duplicate dig leaves the excavation count unchanged");

  // A second harvest at the same hit point digs below the first removed record.
  const HarvestResult again = harvestBulk(world, store, p.hit, ground, 0.25);
  check(again.ok && again.fromGround, "a second harvest at the same hit point succeeds");
  check(store.bulkCount() == 2 && store.excavationCount() == 2, "each dig adds a bulk record and an excavation");
  const double secondDepth = dugDepthAt(world, store, p.hit.anchor, DigRadius);
  check(near(secondDepth - firstDepth, oneDig, 1e-9), "a repeated dig adds one dig depth to the hole floor");
  check(secondDepth > firstDepth, "a repeated dig reaches deeper ground");
  check(groundRockAt(world, store, p.hit.anchor) == strataAt(world, n, secondDepth),
        "ground rock after a repeated dig matches strataAt at the deeper depth");
  probe.depth = secondDepth;
  const ExcavationRecord* deeper = store.findExcavationNear(world, probe);
  check(deeper != nullptr && deeper->id != dug->id, "the repeated dig leaves a deeper excavation record");
}

void testDeepStrataRubble() {
  using namespace sandbox;
  AnalyticAdapter world(0);
  const Probe p = findGoodHit(world);
  check(p.hit.hit, "ray hit for the deep strata rubble check");
  if (!p.hit.hit) return;
  const D3 n = normalized(d3FromAnchor(p.hit.anchor));
  PlanetAnchor flat = p.hit.anchor;
  flat.height = 0;
  const double surface = world.groundHeight(flat);

  // Find the first depth where the rock becomes a deeper stone stratum.
  double boundary = 0;
  for (double d = 0.0; d < 300.0; d += 0.25) {
    if (strataAt(world, n, d) != RockType::Sedimentary) {
      boundary = d;
      break;
    }
  }
  check(boundary > 0.0, "a deeper stone stratum exists below the surface");
  if (!(boundary > 0.0)) return;

  const double oneDig = 0.25 / (3.14159265358979323846 * DigRadius * DigRadius);
  RayHit deepHit = p.hit;
  deepHit.anchor.nx = n.x;
  deepHit.anchor.ny = n.y;
  deepHit.anchor.nz = n.z;
  deepHit.anchor.height = surface - (boundary - 0.25);  // one dig crosses into the stone layer
  EditStore store;
  const Material ground = materialForRock(groundRockAt(world, store, deepHit.anchor));
  const HarvestResult dig = harvestBulk(world, store, deepHit, ground, 0.25);
  check(dig.ok && dig.fromGround, "a dig into deeper strata succeeds");
  check(dig.drops.empty(), "a dig into deeper strata gives no direct drop");
  check(dig.rubble == 4, "a deep stone dig fills the new floor with four shard records");
  check(dig.rubbleEdits.size() == 4, "the deep dig returns its shard records for the live terrain pile");
  bool shardRecordsOk = dig.rubbleEdits.size() == 4;
  for (const BulkEdit& e : dig.rubbleEdits) {
    if (!e.loose || e.kind != EditKind::Deposited || e.material != Material::StoneShard || !(e.amount > 0))
      shardRecordsOk = false;
  }
  check(shardRecordsOk, "each returned rubble record is loose deposited stone shard material");
  check(store.bulkCount() == 5, "one removed record and four deposited shard records are stored");
  check(store.excavationCount() == 1, "the deep stone dig leaves an excavation record");

  const double floorDepth = dugDepthAt(world, store, deepHit.anchor, DigRadius);
  check(strataAt(world, n, floorDepth) != RockType::Sedimentary, "the new hole floor is in the deeper stratum");
  RayHit nextHit = deepHit;
  nextHit.anchor.height = surface - floorDepth;
  const BulkEdit* shard = store.findDepositNear(world, nextHit.anchor, HarvestTolerance);
  check(shard != nullptr && shard->material == Material::StoneShard && shard->loose,
        "a loose cobblestone shard sits on the new floor");

  // The live terrain piles the shards above the floor. A grab on that raised pile still finds and takes one shard
  // instead of digging deeper, and adds no excavation record.
  RayHit pileHit = nextHit;
  pileHit.anchor.height = surface - floorDepth + DigRadius;
  check(store.findDepositNear(world, pileHit.anchor, HarvestTolerance) == nullptr,
        "a raised pile hit is out of the plain tolerance for findDepositNear");
  check(store.findDepositUnder(world, pileHit.anchor, HarvestTolerance) != nullptr,
        "a raised pile hit finds a shard in the column under it");
  const HarvestResult pileGrab = harvestBulk(world, store, pileHit, ground, 0.25);
  check(pileGrab.ok && !pileGrab.fromGround && pileGrab.loose, "a grab on the raised rubble pile takes a shard");
  check(pileGrab.drops.size() == 1 && pileGrab.drops[0].material == Material::StoneShard,
        "a grab on the raised pile returns stone shard material");
  check(store.excavationCount() == 1, "a grab on the raised pile adds no excavation record");

  // Each grab removes one shard instead of digging deeper. All four must go before the next dig.
  for (int i = 0; i < 3; i++) {
    const HarvestResult grab = harvestBulk(world, store, nextHit, ground, 0.25);
    check(grab.ok && !grab.fromGround && grab.loose, "grabbing rubble takes a shard instead of digging deeper");
    check(grab.drops.size() == 1 && grab.drops[0].material == Material::StoneShard,
          "a grabbed shard returns stone shard material");
    check(store.excavationCount() == 1, "grabbing rubble adds no excavation record");
  }
  check(store.bulkCount() == 1, "only the removed ground record remains after the rubble is cleared");
  check(store.findDepositNear(world, nextHit.anchor, HarvestTolerance) == nullptr, "no shard remains on the floor");

  const HarvestResult deeper = harvestBulk(world, store, nextHit, ground, 0.25);
  check(deeper.ok && deeper.fromGround, "after clearing the rubble the player can dig further");
  check(deeper.rubble == 4 && deeper.drops.empty(), "the next deep dig fills the new floor with shards again");
  check(store.excavationCount() == 2, "the next dig adds a deeper excavation record");
  const double deeperDepth = dugDepthAt(world, store, nextHit.anchor, DigRadius);
  check(near(deeperDepth - floorDepth, oneDig, 1e-9), "the next dig goes one dig deeper");
}

void testDeepStrataOreDrops() {
  using namespace sandbox;
  constexpr double Pi = 3.14159265358979323846;
  AnalyticAdapter world(0);
  const double oneDig = 0.25 / (Pi * DigRadius * DigRadius);

  check(!hostSupports(RockType::Sedimentary, OreType::Copper) &&
            !hostSupports(RockType::Sedimentary, OreType::Tin) &&
            !hostSupports(RockType::Igneous, OreType::Iron) &&
            !hostSupports(RockType::DeepBasalt, OreType::Iron),
        "the sampleAt host-rock rules reject incompatible hosts");

  const OreType ores[] = { OreType::Copper, OreType::Tin, OreType::Iron };
  for (OreType want : ores) {
    OreDisc disc;
    const bool found = findDisc(world, want, disc);
    check(found, "an ore disc is found for the deep-strata ore drop check");
    if (!found) continue;
    const D3 n = normalized(disc.center);
    const GeologySample centreSample = sampleAt(world, n, disc.depth);
    const RockType host = strataAt(world, n, disc.depth);
    check(centreSample.ore == want && centreSample.richness > 0.0,
          "sampleAt reports the disc ore at its center");
    check(hostSupports(host, want), "the disc ore sits in a host rock that supports it");

    // Start one dig above the disc center depth so the new floor lands on the disc center.
    const PlanetAnchor flat{ n.x, n.y, n.z, 0.0 };
    const double surface = world.groundHeight(flat);
    RayHit hit;
    hit.hit = true;
    hit.anchor = flat;
    hit.anchor.height = surface - (disc.depth - oneDig);
    EditStore store;
    const Material ground = materialForRock(groundRockAt(world, hit.anchor));
    const HarvestResult dig = harvestBulk(world, store, hit, ground, 0.25);
    const double floorDepth = dugDepthAt(world, store, hit.anchor, DigRadius);
    const GeologySample floorSample = sampleAt(world, n, floorDepth);
    check(dig.ok && dig.fromGround, "a dig into ore-bearing rock succeeds");
    check(floorSample.ore == want, "the new hole floor lies inside the ore disc");
    check(dig.drops.size() == 1 && dig.drops[0].material == materialForOre(want) &&
              near(dig.drops[0].amount, 0.25, 1e-9),
          "an ore dig drops one 0.25 m3 drop of the ore material");
    check(dig.drops.size() == 1 && itemCountForVolume(dig.drops[0].material, dig.drops[0].amount) == 4,
          "one ore dig gives four counted ore nuggets");
    check(dig.rubble == 0 && dig.rubbleEdits.empty(), "an ore dig leaves no stone rubble on the floor");
    check(store.bulkCount() == 1 && store.excavationCount() == 1,
          "an ore dig keeps one removed bulk record and one excavation record");
    PlanetAnchor floorAnchor = hit.anchor;
    floorAnchor.height = surface - floorDepth;
    const BulkEdit* removed = store.findBulkNear(world, floorAnchor, 0.05);
    check(removed != nullptr && removed->kind == EditKind::Removed && removed->material == ground,
          "the removed ore-bearing ground record stays at the new hole floor");
  }

  // A deep stone dig away from every ore disc keeps the old cobblestone rubble behavior.
  D3 empty;
  const bool haveEmpty = findEmptyDirection(world, empty);
  check(haveEmpty, "a direction without an ore disc is found for the stone rubble check");
  if (haveEmpty) {
    PlanetAnchor flat{ empty.x, empty.y, empty.z, 0.0 };
    const double surface = world.groundHeight(flat);
    double boundary = 0;
    for (double d = 0.0; d < 300.0; d += 0.25) {
      if (strataAt(world, empty, d) != RockType::Sedimentary) {
        boundary = d;
        break;
      }
    }
    check(boundary > 0.0, "a deeper stone stratum exists away from every ore disc");
    if (boundary > 0.0) {
      RayHit stoneHit;
      stoneHit.hit = true;
      stoneHit.anchor = flat;
      stoneHit.anchor.height = surface - (boundary - 0.25);
      EditStore stoneStore;
      const Material ground = materialForRock(groundRockAt(world, stoneHit.anchor));
      const HarvestResult stone = harvestBulk(world, stoneStore, stoneHit, ground, 0.25);
      const double floorDepth = dugDepthAt(world, stoneStore, stoneHit.anchor, DigRadius);
      check(sampleAt(world, empty, floorDepth).ore == OreType::None,
            "sampleAt reports no ore at the non-ore stone floor");
      check(stone.ok && stone.fromGround && stone.drops.empty(), "a deep non-ore stone dig gives no direct drop");
      check(stone.rubble == 4 && stone.rubbleEdits.size() == 4,
            "a deep non-ore stone dig keeps four loose rubble shards");
      bool stoneShards = stone.rubbleEdits.size() == 4;
      for (const BulkEdit& e : stone.rubbleEdits) {
        if (!e.loose || e.kind != EditKind::Deposited || e.material != Material::StoneShard ||
            !near(e.amount, 0.0625, 1e-12)) {
          stoneShards = false;
        }
      }
      check(stoneShards, "the non-ore rubble shards are 0.0625 m3 loose stone shards");
      check(stoneStore.bulkCount() == 5 && stoneStore.excavationCount() == 1,
            "the non-ore stone dig stores one removed record, four shards and one excavation");
    }
  }
}

void testRubbleBridgeEdits() {
  using namespace sandbox;
  const float local[3] = { 12.5f, 3.0f, -7.25f };
  BulkEdit shard;
  shard.material = Material::StoneShard;
  shard.amount = 0.0625;
  shard.kind = EditKind::Deposited;
  shard.loose = true;
  const EngineEdit pile = toEngineEdit(shard, local);
  check(pile.useBrush && pile.brushMode == 2, "a loose shard record makes a terrain pile edit");
  BulkEdit lava;
  lava.material = Material::Lava;
  lava.amount = 0.25;
  lava.kind = EditKind::Deposited;
  const EngineEdit lavaPile = toEngineEdit(lava, local);
  check(lavaPile.useBrush && lavaPile.brushMode == 2 && lavaPile.paint[1] == 2.f,
        "a lava record makes a terrain pile edit with the engine lava paint channel");
  check(near(pile.radius, ShardBrushRadius, 1e-6) && near(pile.amount, 0.0625, 1e-6) && pile.paint[1] == 1.f,
        "a loose shard pile spreads, keeps its volume and paints gravel");
  check(pile.at[0] == local[0] && pile.at[1] == local[1] && pile.at[2] == local[2],
        "a shard pile edit keeps the record anchor");
  BulkEdit grab = shard;
  grab.kind = EditKind::Removed;
  const EngineEdit clear = toEngineEdit(grab, local);
  check(clear.useBrush && clear.brushMode == 1, "a loose shard grab makes a terrain dig edit");
  check(clear.radius == pile.radius && near(clear.amount, pile.amount, 1e-9),
        "a grab removes exactly the pile brush it was given");
  BulkEdit floorDig;
  floorDig.material = Material::StoneShard;
  floorDig.amount = 0.25;
  floorDig.kind = EditKind::Removed;
  const EngineEdit dug = toEngineEdit(floorDig, local, static_cast<float>(DigRadius));
  check(dug.radius == static_cast<float>(DigRadius) && near(dug.amount, 0.25, 1e-9),
        "a ground dig keeps the dig radius even in stone ground");

  const double surface = 100.0, radius = DigRadius;
  const double oneDig = 0.25 / (3.14159265358979323846 * radius * radius);
  const double oldDepth = 2.0, floorDepth = oldDepth + oneDig;
  const double floorHit = surface - oldDepth;
  const float flat = digAmountForFloor(floorHit, surface, floorDepth, radius, 0.25);
  check(near(flat, 0.25, 1e-5), "a dig at the hole floor uses one dig of volume");
  const double sideHit = surface - 1.25;
  const float side = digAmountForFloor(sideHit, surface, floorDepth, radius, 0.9);
  check(side > 0.25f, "a dig part way up the side removes extra ground");
  check(near(sideHit - side / (3.14159265358979323846 * radius * radius), surface - floorDepth, 1e-5),
        "the dig leaves the visible floor at the recorded depth");
  check(digAmountForFloor(NAN, surface, floorDepth, radius, 0.25) == 0.25f,
        "a missing hit height falls back to the plain dig amount");
}

void testRubbleVolumeRoundTrip() {
  using namespace sandbox;
  constexpr double Pi = 3.14159265358979323846;
  check(near(itemVolume(Material::StoneShard), 0.0625, 1e-12), "one cobblestone shard item holds 0.0625 m3");
  check(near(itemVolume(Material::Sand), 0.25, 1e-12) && near(itemVolume(Material::Gravel), 0.25, 1e-12) &&
            near(itemVolume(Material::Water), 0.25, 1e-12),
        "a normal bulk item still holds one 0.25 m3 scoop");
  check(itemCountForVolume(Material::StoneShard, 0.0625) == 1, "a loose shard drop gives one shard item");
  check(itemCountForVolume(Material::StoneShard, 0.25) == 4, "a full stone dig worth of shards gives four items");
  check(itemCountForVolume(Material::Sand, 0.25) == 1 && itemCountForVolume(Material::Sand, 0.0) == 0 &&
            itemCountForVolume(Material::None, 0.25) == 0,
        "normal bulk item counts are unchanged");

  AnalyticAdapter world(0);
  const Probe p = findGoodHit(world);
  check(p.hit.hit, "ray hit for the rubble volume round trip");
  if (!p.hit.hit) return;
  const D3 n = normalized(d3FromAnchor(p.hit.anchor));
  PlanetAnchor flat = p.hit.anchor;
  flat.height = 0;
  const double surface = world.groundHeight(flat);
  double boundary = 0;
  for (double d = 0.0; d < 300.0; d += 0.25) {
    if (strataAt(world, n, d) != RockType::Sedimentary) {
      boundary = d;
      break;
    }
  }
  check(boundary > 0.0, "a deeper stone stratum exists for the rubble volume check");
  if (!(boundary > 0.0)) return;

  // One deep stone dig: the loose shards it spawns total the volume of the dug hole.
  RayHit deepHit = p.hit;
  deepHit.anchor.nx = n.x;
  deepHit.anchor.ny = n.y;
  deepHit.anchor.nz = n.z;
  deepHit.anchor.height = surface - (boundary - 0.25);
  EditStore store;
  const Material ground = materialForRock(groundRockAt(world, store, deepHit.anchor));
  const double holeVolume = 0.25;
  const HarvestResult dig = harvestBulk(world, store, deepHit, ground, holeVolume);
  check(dig.ok && dig.fromGround && dig.rubble == 4, "the deep dig spawns four shards");
  double spawned = 0;
  for (const BulkEdit& shard : dig.rubbleEdits) spawned += shard.amount;
  check(near(spawned, holeVolume, 1e-9), "the spawned shard pile totals the volume of the dug hole");
  // The dig starts at the simulated hit depth; only the depth it adds is the volume this dig removed.
  const double preDepth = surface - deepHit.anchor.height;
  const double floorDepth = dugDepthAt(world, store, deepHit.anchor, DigRadius);
  check(near(Pi * DigRadius * DigRadius * (floorDepth - preDepth), holeVolume, 1e-9),
        "the hole depth gained and radius hold the same volume as the spawned pile");
  RayHit floorHit = deepHit;
  floorHit.anchor.height = surface - floorDepth;
  const BulkEdit* removed = store.findBulkNear(world, floorHit.anchor, 0.001);
  check(removed != nullptr && removed->kind == EditKind::Removed && near(removed->amount, spawned, 1e-9),
        "the removed ground record and the spawned pile keep the same volume");

  // Grab one shard and throw the item it gave back: both move 0.0625 m3, so the pile does not grow.
  const HarvestResult grab = harvestBulk(world, store, floorHit, ground, holeVolume);
  check(grab.ok && !grab.fromGround && grab.loose, "a grabbed loose shard leaves the hole floor");
  check(grab.drops.size() == 1 && grab.drops[0].material == Material::StoneShard &&
            near(grab.drops[0].amount, ShardItemVolume, 1e-12),
        "one grab returns 0.0625 m3 of stone shard");
  const uint32_t got = grab.drops.empty() ? 0 : itemCountForVolume(grab.drops[0].material, grab.drops[0].amount);
  check(got == 1, "one grabbed shard is one carried item");
  const double thrown = got * itemVolume(Material::StoneShard);
  check(near(thrown, 0.0625, 1e-12), "the shard item holds the 0.0625 m3 the grab returned");

  RayHit put = p.hit;
  put.anchor = offsetGround(world, p.hit.anchor, 4.0, 0.0);
  const PlanetAnchor away = offsetGround(world, p.hit.anchor, 8.0, 0.0);
  const PlayerCapsule elsewhere{ away, 0.35, 1.8 };
  const PlaceResult placed = placeBulk(world, store, put, Material::StoneShard, thrown, elsewhere);
  check(placed.ok && near(placed.edit.amount, 0.0625, 1e-12), "one thrown shard item places 0.0625 m3");
  const float local[3] = {};
  const EngineEdit pile = toEngineEdit(placed.edit, local);
  check(pile.useBrush && near(pile.amount, placed.edit.amount, 1e-6) && near(pile.radius, ShardBrushRadius, 1e-6),
        "the thrown shard pile uses the grabbed piece volume and shard radius");
  const HarvestResult pickUp = harvestBulk(world, store, put, ground, holeVolume);
  check(pickUp.ok && !pickUp.fromGround && !pickUp.loose && pickUp.drops.size() == 1 &&
            near(pickUp.drops[0].amount, 0.0625, 1e-12),
        "picking the thrown shard up returns the same 0.0625 m3");

  // Clear the rest of the rubble and count what the player can throw back.
  uint32_t shardItems = got;
  for (int i = 0; i < 3; i++) {
    const HarvestResult more = harvestBulk(world, store, floorHit, ground, holeVolume);
    check(more.ok && !more.fromGround && more.loose, "each grab takes one more loose shard");
    if (!more.drops.empty()) shardItems += itemCountForVolume(more.drops[0].material, more.drops[0].amount);
  }
  check(shardItems == 4 && store.bulkCount() == 1, "clearing the rubble gives four shard items");
  check(near(shardItems * itemVolume(Material::StoneShard), holeVolume, 1e-12),
        "the cleared shards can be thrown back as exactly the volume of the dug hole");
}

void testBrushDigRecords() {
  using namespace sandbox;
  constexpr double Pi = 3.14159265358979323846;
  AnalyticAdapter world(0);
  const Probe p = findGoodHit(world);
  check(p.hit.hit, "ray hit for the engine brush dig record check");
  if (!p.hit.hit) return;
  PlanetAnchor flat = p.hit.anchor;
  flat.height = 0;
  const double surface = world.groundHeight(flat);

  // Editor-like brush steps at one spot: one removed record follows the floor and keeps the summed volume.
  EditStore store;
  const double radius = DigRadius, lowering = 0.01;
  RayHit hit = p.hit;
  const double startHeight = hit.anchor.height;
  for (int i = 0; i < 6; i++) {
    check(brushDig(world, store, hit, radius, lowering, Material::Sand), "a brush dig step is recorded");
    hit.anchor.height -= lowering;  // the next frame looks at the lowered ground
  }
  check(store.bulkCount() == 1, "brush digs at one spot keep one removed record");
  const BulkEdit* rec = store.findBulkNear(world, hit.anchor, 0.05);
  check(rec != nullptr && rec->kind == EditKind::Removed && rec->material == Material::Sand,
        "the brush dig leaves a removed ground record at the new floor");
  check(near(rec ? rec->amount : 0.0, 6 * lowering * Pi * radius * radius, 1e-9),
        "the brush dig record keeps the removed volume of every step");
  check(near(rec ? rec->anchor.height : 0.0, startHeight - 6 * lowering, 1e-9),
        "the brush dig record floor follows the lowered ground");
  check(near(dugDepthAt(world, store, p.hit.anchor, DigRadius), surface - startHeight + 6 * lowering, 1e-9),
        "the brush dug depth is known from the original surface hit");
  check(store.excavationCount() == 1, "the brush dig also leaves an excavation record");

  // The later sandbox dig starts from the recorded floor, goes one dig deeper, and its brush amount is one dig.
  RayHit floorHit = hit;
  const double oneDig = 0.25 / (Pi * DigRadius * DigRadius);
  const double preDepth = dugDepthAt(world, store, floorHit.anchor, DigRadius);
  const HarvestResult dig = harvestBulk(world, store, floorHit, Material::Sand, 0.25);
  check(dig.ok && dig.fromGround, "a sandbox dig after an engine brush dig succeeds");
  const double floorDepth = dugDepthAt(world, store, floorHit.anchor, DigRadius);
  check(near(floorDepth, preDepth + oneDig, 1e-9), "the sandbox dig goes one dig below the brush-dug floor");
  check(near(digAmountForFloor(floorHit.anchor.height, surface, floorDepth, DigRadius, 0.25), 0.25, 1e-5),
        "the bridge dig amount from the brush-dug floor is one dig");
  PlanetAnchor want = floorHit.anchor;
  want.height -= oneDig;
  const BulkEdit* after = store.findBulkNear(world, want, 0.01);
  check(after != nullptr && after->kind == EditKind::Removed && near(after->anchor.height, want.height, 1e-9),
        "the sandbox dig record sits one dig below the visible brush-dug floor");

  // The brush digging through an older deeper removed record merges it instead of being blocked by the duplicate rule.
  EditStore mergeStore;
  RayHit m = p.hit;
  m.anchor.height = surface - 0.30;
  BulkEdit nearOld;
  nearOld.anchor = m.anchor;
  nearOld.anchor.height = surface - 0.31;
  nearOld.material = Material::Sand;
  nearOld.amount = 0.2;
  nearOld.kind = EditKind::Removed;
  check(mergeStore.addBulk(world, nearOld), "a floor record is stored for the merge check");
  BulkEdit deepOld;
  deepOld.anchor = m.anchor;
  deepOld.anchor.height = surface - 0.65;
  deepOld.material = Material::Sand;
  deepOld.amount = 0.7;
  deepOld.kind = EditKind::Removed;
  check(mergeStore.addBulk(world, deepOld), "an older deeper record is stored for the merge check");
  const double step = 0.33;
  check(brushDig(world, mergeStore, m, radius, step, Material::Sand), "the deep brush dig step is recorded");
  check(mergeStore.bulkCount() == 1, "the brush dig merges the older removed record it reaches");
  const BulkEdit* merged = mergeStore.findBulkNear(world, m.anchor, 0.40);
  check(merged != nullptr && near(merged->anchor.height, surface - 0.64, 1e-9),
        "the merged record holds the deepest brush-dug floor");
  check(merged != nullptr && near(merged->amount, 0.2 + 0.7 + step * Pi * radius * radius, 1e-9),
        "the merged record keeps the removed volume of all merged steps");
}

void testTunnelMaterials() {
  using namespace sandbox;
  check(isBulk(Material::CopperOre) && isBulk(Material::TinOre) && isBulk(Material::IronOre),
        "ore shards are bulk materials");
  check(near(itemVolume(Material::CopperOre), 0.0625, 1e-12) &&
            near(itemVolume(Material::TinOre), 0.0625, 1e-12) &&
            near(itemVolume(Material::IronOre), 0.0625, 1e-12),
        "ore shard items hold 0.0625 m3");
  check(near(itemVolume(Material::StoneShard), 0.0625, 1e-12),
        "cobblestone shard volume is unchanged");
  check(itemCountForVolume(Material::CopperOre, 0.25) == 4, "an ore dig of 0.25 m3 fills four ore shard items");
  check(materialForOre(OreType::Copper) == Material::CopperOre && materialForOre(OreType::Tin) == Material::TinOre &&
            materialForOre(OreType::Iron) == Material::IronOre && materialForOre(OreType::None) == Material::None,
        "ore types map to their ore shard materials");
  Material parsed = Material::None;
  check(RecipeBook::parseMaterial("copper_ore", parsed) && parsed == Material::CopperOre,
        "the recipe parser knows copper ore");
  check(RecipeBook::parseMaterial("tin_ore", parsed) && parsed == Material::TinOre,
        "the recipe parser knows tin ore");
  check(RecipeBook::parseMaterial("iron_ore", parsed) && parsed == Material::IronOre,
        "the recipe parser knows iron ore");
  check(quantizeTunnelRadius(0.4) == 1.0 && quantizeTunnelRadius(1.0) == 1.0,
        "a drift radius starts at the 1.0 m walkable minimum");
  check(quantizeTunnelRadius(1.3) == 1.25 && quantizeTunnelRadius(2.0) == 2.0 &&
            quantizeTunnelRadius(2.4) == 2.5 && quantizeTunnelRadius(9.0) == 2.5,
        "a drift radius is clamped to 1.0..2.5 m in 0.25 m steps");
  check(quantizeTunnelRadius(1.25) == 1.25 && quantizeTunnelRadius(2.5) == 2.5,
        "the 1.25 m and 2.5 m radius steps are kept exactly");
  check(near(TunnelDigVolume, 4.0 * TunnelShardVolume, 1e-12) && TunnelShards == 4,
        "one dig removes 0.25 m3 as four 0.0625 m3 shards");
  check(near(2.0 * MinTunnelRadius, 2.0, 1e-12) && MinTunnelRadius >= 1.0,
        "the 1.0 m drift radius is at least 2.0 m tall");
  Inventory inv;
  check(inv.add(Material::IronOre, 3) == 0 && inv.count(Material::IronOre) == 3,
        "ore shards fit in the inventory");
}

void testTunnelDriftStep() {
  using namespace sandbox;
  constexpr double Pi = 3.14159265358979323846;
  AnalyticAdapter world(0);
  const Probe p = findGoodHit(world);
  check(p.hit.hit, "ray hit for the drift tunnel check");
  if (!p.hit.hit) return;
  const D3 n = normalized(d3FromAnchor(p.hit.anchor));
  PlanetAnchor flat = p.hit.anchor;
  flat.height = 0;
  const double surface = world.groundHeight(flat);
  double cx[3] = {}, cz[3] = {};
  world.axesAt(p.hit.anchor, cx, cz);

  // A drift 120 m underground: one dig removes 0.25 m3 and advances 0.25 / (pi * 1^2) m.
  EditStore store;
  PlanetAnchor face{ n.x, n.y, n.z, surface - 120.0 };
  const TunnelDigResult first = mineTunnel(world, store, face, cx);
  check(first.ok && !first.widened && !first.caveIn, "a level dig starts a drift tunnel");
  check(first.radius == 1.0, "a new drift starts at the 1.0 m walkable radius");
  const double step = TunnelDigVolume / (Pi * 1.0 * 1.0);
  check(near(first.step, step, 1e-9) && first.step > 0.0794 && first.step < 0.0798,
        "a 0.25 m3 dig advances the 1.0 m drift by 0.25 / (pi r^2) m");
  check(near(first.amount, 0.25, 1e-12), "one drift dig removes 0.25 m3");
  check(store.tunnelNodes(world).size() == 1 && store.excavationCount() == 1,
        "the drift node is stored as one excavation record");
  const ExcavationRecord* node = store.findTunnelNodeById(first.nodeId);
  check(node != nullptr && node->kind == static_cast<uint8_t>(ExcavationKind::Tunnel),
        "the drift node is a tunnel node");
  check(node != nullptr && node->radius == 1.0, "the drift node keeps its 1.0 m radius");
  check(node != nullptr && near(node->height, face.height, 1e-9), "a level drift keeps the same height over sea");
  if (node == nullptr) return;
  // Copy the record before the next dig mutates the store: stored pointers only live until the next store change.
  const ExcavationRecord nodeCopy = *node;
  node = &nodeCopy;
  const D3 nd = d3FromAnchor(PlanetAnchor{ node->nx, node->ny, node->nz, 0 });
  check(near(node->depth, world.groundHeight(PlanetAnchor{ nd.x, nd.y, nd.z, 0 }) - node->height, 1e-9),
        "the drift node records its depth below the local surface");
  ExcavationRecord probe;
  probe.nx = node->nx;
  probe.ny = node->ny;
  probe.nz = node->nz;
  probe.depth = node->depth;
  check(store.findExcavationNear(world, probe) == nullptr, "the shaft lookup ignores tunnel nodes");

  // Deep stone gives four loose 0.0625 m3 shards (cobblestone, or ore inside an ore disc).
  check(first.rubble == 4 && first.rubbleEdits.size() == 4 && first.drops.empty(),
        "a deep drift dig gives four loose shards and no direct drop");
  double shardVolume = 0;
  bool shardOk = first.rubbleEdits.size() == 4;
  for (const BulkEdit& e : first.rubbleEdits) {
    shardVolume += e.amount;
    if (!near(e.amount, 0.0625, 1e-12) || !e.loose || e.kind != EditKind::Deposited || e.anchor.height > node->height ||
        !(e.material == Material::StoneShard || e.material == Material::CopperOre || e.material == Material::TinOre ||
          e.material == Material::IronOre)) {
      shardOk = false;
    }
  }
  check(near(shardVolume, 0.25, 1e-9), "the four drift shards hold the 0.25 m3 dug volume");
  check(shardOk, "the drift shards are loose 0.0625 m3 cobblestone or ore records on the tunnel floor");
  check(store.bulkCount() == 4, "the four drift shards are stored bulk records");

  // The next dig continues from the face and adds a connected node one step further along.
  const TunnelDigResult second = mineTunnel(world, store, first.face, cx);
  check(second.ok && !second.widened && !second.caveIn, "the next dig continues the drift from its face");
  check(store.tunnelNodes(world).size() == 2, "the second dig adds a connected tunnel node");
  const ExcavationRecord* node2 = store.findTunnelNodeById(second.nodeId);
  check(node2 != nullptr && near(node2->height, node->height, 1e-9),
        "connected drift nodes share one level height over sea");
  const double gap = world.distanceMeters(PlanetAnchor{ node->nx, node->ny, node->nz, 0 },
                                          PlanetAnchor{ node2 ? node2->nx : 0, node2 ? node2->ny : 0,
                                                        node2 ? node2->nz : 0, 0 });
  check(gap > 0.079 && gap < 0.081, "connected drift nodes sit one dig step apart");
  check(node2 != nullptr && node2->radius == node->radius, "the continued drift keeps the node radius");

  // A vertical aim is a vertical dig, not a drift step.
  const double up[3] = { -n.x, -n.y, -n.z };
  const TunnelDigResult rejected = mineTunnel(world, store, second.face, up);
  check(!rejected.ok && store.tunnelNodes(world).size() == 2, "a vertical aim does not change the drift");

  // The same drift step at the moon radius: the step comes from WorldAdapter::radius().
  AnalyticAdapter moon(1);
  EditStore moonStore;
  double mcx[3] = {}, mcz[3] = {};
  moon.axesAt(face, mcx, mcz);
  const TunnelDigResult moonDig = mineTunnel(moon, moonStore, face, mcx);
  check(moonDig.ok && moonDig.radius == 1.0, "a drift can be dug on the moon");
  const ExcavationRecord* moonNode = moonStore.findTunnelNodeById(moonDig.nodeId);
  check(moonNode != nullptr && moonNode->body == 1 && moon.radius() < world.radius(),
        "the moon drift node belongs to the moon body");
  check(moonNode != nullptr &&
            near(moon.distanceMeters(PlanetAnchor{ face.nx, face.ny, face.nz, 0 },
                                     PlanetAnchor{ moonNode->nx, moonNode->ny, moonNode->nz, 0 }),
                 step, 1e-6),
        "the moon drift advances one dig step at the moon radius");
}

void testTunnelWideningAndSupport() {
  using namespace sandbox;
  AnalyticAdapter world(0);
  const Probe p = findGoodHit(world);
  check(p.hit.hit, "ray hit for the wide hall check");
  if (!p.hit.hit) return;
  const D3 n = normalized(d3FromAnchor(p.hit.anchor));
  PlanetAnchor flat = p.hit.anchor;
  flat.height = 0;
  const double surface = world.groundHeight(flat);
  double cx[3] = {}, cz[3] = {};
  world.axesAt(p.hit.anchor, cx, cz);

  // A drift that starts at the surface: its bore reaches the ground.
  EditStore store;
  const PlanetAnchor face{ n.x, n.y, n.z, surface };
  const TunnelDigResult start = mineTunnel(world, store, face, cx);
  check(start.ok && start.radius == 1.0 && !start.caveIn, "a surface drift starts at 1.0 m");
  const ExcavationRecord* node = store.findTunnelNodeById(start.nodeId);
  check(node != nullptr, "the surface drift node exists");
  if (node == nullptr) return;
  const uint64_t hallId = node->id;
  const double hallHeight = node->height;
  check(isNodeSupported(world, store, hallId), "a 1.0 m drift is self-supporting in rock");

  // Widen one 0.25 m step at a time: 1.0 -> 1.25 stays safe, 1.5 m near the surface caves in.
  const TunnelDigResult w1 = widenTunnelNode(world, store, hallId);
  check(w1.ok && w1.widened && w1.radius == 1.25 && !w1.caveIn, "widening to 1.25 m stays self-supporting");
  check(store.findTunnelNodeById(hallId)->radius == 1.25, "the node keeps the wider 1.25 m radius");
  const TunnelDigResult w2 = widenTunnelNode(world, store, hallId);
  check(w2.ok && w2.widened && w2.radius == 1.5, "the next widening makes a 1.5 m hall");
  check(w2.caveIn, "an unsupported 1.5 m hall near the surface caves in");
  check(w2.rubble == 4 && w2.rubbleEdits.size() == 4 && w2.drops.empty(),
        "the cave-in spawns four loose shards on the tunnel floor");
  double caveVolume = 0;
  bool caveShardsOk = w2.rubbleEdits.size() == 4;
  for (const BulkEdit& e : w2.rubbleEdits) {
    caveVolume += e.amount;
    if (e.material != Material::StoneShard || !near(e.amount, 0.0625, 1e-12) || !e.loose ||
        e.kind != EditKind::Deposited || e.anchor.height > hallHeight) {
      caveShardsOk = false;
    }
  }
  check(near(caveVolume, 0.25, 1e-9), "the cave-in rubble conserves the 0.25 m3 dug volume");
  check(caveShardsOk, "the cave-in rubble is loose 0.0625 m3 cobblestone on the tunnel floor");
  const ExcavationRecord* after = store.findTunnelNodeById(hallId);
  check(after != nullptr && near(after->collapse, CaveInCeilingRaise, 1e-9),
        "the cave-in raises the local ceiling slightly");
  check(after != nullptr && after->radius == 1.5, "the caved-in hall keeps its 1.5 m radius");
  check(!isNodeSupported(world, store, hallId), "the wide hall stays unsupported without timber");

  // A timber post from floor to ceiling at the hall stabilizes it.
  const ExcavationRecord* hall = store.findTunnelNodeById(hallId);
  if (hall == nullptr) return;
  SupportBeam post;
  post.radius = 0.08;
  post.a = PlanetAnchor{ hall->nx, hall->ny, hall->nz, hall->height - hall->radius };
  post.b = PlanetAnchor{ hall->nx, hall->ny, hall->nz, hall->height + hall->radius + hall->collapse };
  check(store.addSupportBeam(world, post) && post.id != 0 && post.body == 0, "a timber support beam is stored");
  check(store.supportBeamCount() == 1, "one support beam is stored");
  check(isNodeSupported(world, store, hallId), "a support beam within 2.0 m stabilizes the wide hall");
  const TunnelDigResult w3 = widenTunnelNode(world, store, hallId);
  check(w3.ok && w3.widened && w3.radius == 1.75 && !w3.caveIn,
        "a supported hall widens to 1.75 m without a cave-in");
  check(w3.rubble == 4 || w3.drops.size() == 1, "a supported widening gives the normal dig product");

  // A beam farther than 2.0 m from the node does not count.
  EditStore farStore;
  const TunnelDigResult farStart = mineTunnel(world, farStore, face, cx);
  check(farStart.ok, "a second surface drift starts for the far beam check");
  widenTunnelNode(world, farStore, farStart.nodeId);                     // 1.25
  const TunnelDigResult farWide = widenTunnelNode(world, farStore, farStart.nodeId);  // 1.5, caves in
  check(farWide.caveIn && !isNodeSupported(world, farStore, farStart.nodeId),
        "the far beam check hall starts unsupported");
  const ExcavationRecord* farNode = farStore.findTunnelNodeById(farStart.nodeId);
  if (farNode == nullptr) return;
  const LocalPoint fl = world.toLocal(PlanetAnchor{ farNode->nx, farNode->ny, farNode->nz, farNode->height });
  const ChartFrame fc = world.chartOf(PlanetAnchor{ farNode->nx, farNode->ny, farNode->nz, 0 });
  SupportBeam farPost;
  farPost.radius = 0.08;
  farPost.a = world.anchorAt(fc, fl.x + 3.0, fl.z, farNode->height - farNode->radius);
  farPost.b = world.anchorAt(fc, fl.x + 3.0, fl.z, farNode->height + farNode->radius + farNode->collapse);
  check(farStore.addSupportBeam(world, farPost), "the far beam is stored");
  check(!isNodeSupported(world, farStore, farStart.nodeId), "a beam beyond 2.0 m does not support the hall");

  // Deep in solid rock the intact cover holds a 2.0 m hall without timber.
  EditStore deep;
  const PlanetAnchor deepFace{ n.x, n.y, n.z, surface - 12.0 };
  const TunnelDigResult deepStart = mineTunnel(world, deep, deepFace, cx);
  check(deepStart.ok && isNodeSupported(world, deep, deepStart.nodeId), "a 1.0 m drift deep in rock is supported");
  widenTunnelNode(world, deep, deepStart.nodeId);  // 1.25
  const TunnelDigResult deepWide = widenTunnelNode(world, deep, deepStart.nodeId);  // 1.5
  check(deepWide.ok && deepWide.radius == 1.5 && !deepWide.caveIn && isNodeSupported(world, deep, deepStart.nodeId),
        "a 1.5 m hall deep in rock is held by intact cover");
  widenTunnelNode(world, deep, deepStart.nodeId);  // 1.75
  const TunnelDigResult hall2 = widenTunnelNode(world, deep, deepStart.nodeId);  // 2.0
  check(hall2.ok && hall2.radius == 2.0 && !hall2.caveIn,
        "a 2.0 m hall deep in solid rock is stable without timber");
  check(isNodeSupported(world, deep, deepStart.nodeId), "a 2.0 m node deep in rock has intact rock separation");
  const ExcavationRecord* deepNode = deep.findTunnelNodeById(deepStart.nodeId);
  check(deepNode != nullptr && near(deepNode->height, deepFace.height, 1e-9),
        "widening keeps the tunnel node height over sea");
  widenTunnelNode(world, deep, deepStart.nodeId);  // 2.25
  widenTunnelNode(world, deep, deepStart.nodeId);  // 2.5
  const TunnelDigResult cap = widenTunnelNode(world, deep, deepStart.nodeId);
  const ExcavationRecord* capped = deep.findTunnelNodeById(deepStart.nodeId);
  check(!cap.ok && capped != nullptr && capped->radius == 2.5, "widening stops at the 2.5 m maximum");
}

void testTunnelPortalMask() {
  using namespace sandbox;
  AnalyticAdapter world(0);
  const Probe p = findGoodHit(world);
  check(p.hit.hit, "ray hit for the portal mask check");
  if (!p.hit.hit) return;
  const D3 n = normalized(d3FromAnchor(p.hit.anchor));
  PlanetAnchor flat = p.hit.anchor;
  flat.height = 0;
  const double surface = world.groundHeight(flat);
  double cx[3] = {}, cz[3] = {};
  world.axesAt(p.hit.anchor, cx, cz);

  EditStore store;
  const PlanetAnchor face{ n.x, n.y, n.z, surface };
  const TunnelDigResult mouth = mineTunnel(world, store, face, cx);
  check(mouth.ok, "a drift that starts at the surface is dug");
  if (!mouth.ok) return;
  const ExcavationRecord* node = store.findTunnelNodeById(mouth.nodeId);
  check(node != nullptr, "the portal mouth node exists");
  if (node == nullptr) return;
  const uint64_t nodeId = node->id;
  PortalMask mask;
  const std::size_t oneCells = buildPortalMask(world, store, mask);
  check(oneCells > 0 && mask.count() == oneCells, "a 1.0 m drift that meets the surface marks portal cells");
  const LocalPoint local = world.toLocal(PlanetAnchor{ node->nx, node->ny, node->nz, node->height });
  const int64_t cellX = static_cast<int64_t>(std::floor(local.x / PortalCellSize));
  const int64_t cellZ = static_cast<int64_t>(std::floor(local.z / PortalCellSize));
  check(mask.test(local.chartId, cellX, cellZ), "the doorway cell at the mouth is marked");
  check(!mask.test(local.chartId, cellX + 200, cellZ), "a cell far from the mouth is not marked");
  bool within = true;
  for (const PortalCell& c : mask.cells()) {
    const double mx = (static_cast<double>(c.x) + 0.5) * PortalCellSize;
    const double mz = (static_cast<double>(c.z) + 0.5) * PortalCellSize;
    if (c.chart != local.chartId || std::hypot(mx - local.x, mz - local.z) > node->radius + 1e-9) within = false;
  }
  check(within, "the 1.0 m portal cells stay inside the node radius");
  check(mask.trackedNodes() == 1, "the full portal build tracks the owning mouth node");

  // Widen the mouth to a 2.0 m hall: the portal opening grows with the node's own radius.
  for (int i = 0; i < 4; i++) widenTunnelNode(world, store, nodeId);  // 1.25, 1.5, 1.75, 2.0
  const ExcavationRecord* wide = store.findTunnelNodeById(nodeId);
  check(wide != nullptr && wide->radius == 2.0, "the portal mouth node widens to a 2.0 m hall");
  PortalMask wideMask;
  const std::size_t wideCells = buildPortalMask(world, store, wideMask);
  check(wideCells > oneCells, "a wider hall marks a wider portal opening");
  const PortalChange wideChange = updatePortalCellsForNode(world, store, nodeId, mask);
  check(wideChange.present && wideChange.added == wideCells - oneCells && wideChange.kept == oneCells &&
            wideChange.removed == 0,
        "refreshing a widened node adds only its new portal cells and keeps its old ones");
  bool sameCells = mask.count() == wideCells;
  for (const PortalCell& c : wideMask.cells()) {
    if (!mask.test(c.chart, c.x, c.z)) sameCells = false;
  }
  check(sameCells && mask.trackedNodes() == 1, "the incrementally updated mouth matches the full portal mask");
  const PortalChange same = updatePortalCellsForNode(world, store, nodeId, mask);
  check(same.present && same.added == 0 && same.removed == 0 && same.kept == wideCells && mask.count() == wideCells,
        "refresh of an unchanged tunnel node keeps its portal cells");
  bool wideWithin = true;
  for (const PortalCell& c : wideMask.cells()) {
    const double mx = (static_cast<double>(c.x) + 0.5) * PortalCellSize;
    const double mz = (static_cast<double>(c.z) + 0.5) * PortalCellSize;
    if (c.chart != local.chartId || std::hypot(mx - local.x, mz - local.z) > 2.0 + 1e-9) wideWithin = false;
  }
  check(wideWithin, "the 2.0 m portal cells stay inside the 2.0 m radius");

  // A player standing in the doorway is handed to the tunnel collision and falls to the hall floor.
  PortalMask fresh;
  buildPortalMask(world, store, fresh);
  TunnelPlayerState atMouth;
  atMouth.feet = PlanetAnchor{ node->nx, node->ny, node->nz,
                               world.groundHeight(PlanetAnchor{ node->nx, node->ny, node->nz, 0 }) };
  TunnelPlayerStep door;
  for (int i = 0; i < 10; i++) {
    door = stepTunnel(world, store, fresh, atMouth, 0.0, 0.0, -1.0);
    atMouth.feet = door.feet;
    if (!door.insideTunnel || door.onFloor) break;
  }
  check(door.insideTunnel, "the player at the portal is inside the tunnel space, not on the heightfield");
  const ExcavationRecord* hall = store.findTunnelNodeById(nodeId);
  check(hall != nullptr && near(door.feet.height, hall->height - hall->radius, 1e-9) && door.onFloor,
        "the player at the portal stands on the hall floor, not on the surface");

  // Removing the node clears the portal mask again.
  check(store.removeExcavation(nodeId), "the portal node can be removed");
  const PortalChange gone = updatePortalCellsForNode(world, store, nodeId, mask);
  check(!gone.present && gone.removed == wideCells && gone.added == 0 && gone.kept == 0 && mask.empty() &&
            mask.trackedNodes() == 0,
        "removing a tunnel node clears only the portal cells it owned");
  PortalMask cleared;
  check(buildPortalMask(world, store, cleared) == 0 && cleared.empty(), "removing the node clears the portal mask");

  // A drift under a dug pit opens a portal through the lowered pit floor and nowhere else.
  const PlanetAnchor pitBase = offsetGround(world, p.hit.anchor, 30.0, 0.0);
  PlanetAnchor pitFlat = pitBase;
  pitFlat.height = 0.0;
  const double pitSurface = world.groundHeight(pitFlat);
  EditStore pitStore;
  ExcavationRecord pitNode;
  pitNode.nx = pitFlat.nx;
  pitNode.ny = pitFlat.ny;
  pitNode.nz = pitFlat.nz;
  pitNode.height = pitSurface - 1.4;
  pitNode.radius = 1.0;
  pitNode.kind = static_cast<uint8_t>(ExcavationKind::Tunnel);
  check(pitStore.addTunnelNode(world, pitNode), "a drift 1.4 m under the ground is stored for the pit portal check");
  const PlanetAnchor pitAnchor{ pitNode.nx, pitNode.ny, pitNode.nz, pitNode.height };
  const LocalPoint pitLocal = world.toLocal(pitAnchor);
  const int64_t pitX = static_cast<int64_t>(std::floor(pitLocal.x / PortalCellSize));
  const int64_t pitZ = static_cast<int64_t>(std::floor(pitLocal.z / PortalCellSize));
  PortalMask pitMask;
  buildPortalMask(world, pitStore, pitMask);
  check(!pitMask.test(pitLocal.chartId, pitX, pitZ),
        "a roofed drift 1.4 m underground makes no portal cell at its centre");
  BulkEdit pitFloor;
  pitFloor.anchor = PlanetAnchor{ pitFlat.nx, pitFlat.ny, pitFlat.nz, pitSurface - 0.5 };
  pitFloor.material = Material::Sand;
  pitFloor.amount = 0.25;
  pitFloor.kind = EditKind::Removed;
  check(pitStore.addBulk(world, pitFloor), "the dug pit floor record is stored");
  const PortalChange pitChange = updatePortalCellsForNode(world, pitStore, pitNode.id, pitMask);
  check(pitChange.present && pitChange.added > 0, "refreshing one node after a ground edit adds its new portal cells");
  check(pitMask.test(pitLocal.chartId, pitX, pitZ),
        "the drift that meets the dug pit floor marks the pit doorway cell");
  check(pitMask.count() > 0 && pitMask.count() < 200, "only the pit doorway cells are marked");

  // Refreshing one portal mouth leaves the portal cells owned by another mouth unchanged.
  EditStore twoStore;
  ExcavationRecord mouthA;
  mouthA.nx = n.x;
  mouthA.ny = n.y;
  mouthA.nz = n.z;
  mouthA.height = surface;
  mouthA.radius = 1.0;
  mouthA.kind = static_cast<uint8_t>(ExcavationKind::Tunnel);
  check(twoStore.addTunnelNode(world, mouthA), "the first portal mouth node is stored");
  const PlanetAnchor bBase = offsetGround(world, p.hit.anchor, 6.0, 0.0);
  PlanetAnchor bFlat = bBase;
  bFlat.height = 0.0;
  const double surfaceB = world.groundHeight(bFlat);
  ExcavationRecord mouthB;
  mouthB.nx = bFlat.nx;
  mouthB.ny = bFlat.ny;
  mouthB.nz = bFlat.nz;
  mouthB.height = surfaceB;
  mouthB.radius = 1.0;
  mouthB.kind = static_cast<uint8_t>(ExcavationKind::Tunnel);
  check(twoStore.addTunnelNode(world, mouthB), "the second portal mouth node is stored");
  PortalMask twoMask;
  const PortalChange aSet = updatePortalCellsForNode(world, twoStore, mouthA.id, twoMask);
  check(aSet.present && aSet.added > 0 && twoMask.trackedNodes() == 1, "the first mouth adds its portal cells alone");
  const PortalChange bSet = updatePortalCellsForNode(world, twoStore, mouthB.id, twoMask);
  check(bSet.present && bSet.added > 0 && twoMask.trackedNodes() == 2 &&
            twoMask.count() == aSet.added + bSet.added,
        "the second mouth adds its own portal cells without touching the first");
  check(twoStore.removeExcavation(mouthB.id), "the second portal mouth node can be removed");
  const PortalChange bGone = updatePortalCellsForNode(world, twoStore, mouthB.id, twoMask);
  check(!bGone.present && bGone.removed == bSet.added && bGone.added == 0 && twoMask.count() == aSet.added &&
            twoMask.trackedNodes() == 1,
        "removing the second mouth clears only its cells and keeps the first mouth's cells");
  const LocalPoint aLocal = world.toLocal(PlanetAnchor{ mouthA.nx, mouthA.ny, mouthA.nz, mouthA.height });
  const int64_t aCellX = static_cast<int64_t>(std::floor(aLocal.x / PortalCellSize));
  const int64_t aCellZ = static_cast<int64_t>(std::floor(aLocal.z / PortalCellSize));
  check(twoMask.test(aLocal.chartId, aCellX, aCellZ),
        "the first mouth doorway cell is still marked after the second is removed");
}

void testTunnelCollision() {
  using namespace sandbox;
  AnalyticAdapter world(0);
  const Probe p = findGoodHit(world);
  check(p.hit.hit, "ray hit for the tunnel collision check");
  if (!p.hit.hit) return;
  const D3 n = normalized(d3FromAnchor(p.hit.anchor));
  PlanetAnchor flat = p.hit.anchor;
  flat.height = 0;
  const double surface = world.groundHeight(flat);
  double cx[3] = {}, cz[3] = {};
  world.axesAt(p.hit.anchor, cx, cz);

  EditStore store;
  const PlanetAnchor face{ n.x, n.y, n.z, surface - 10.0 };
  const TunnelDigResult dig = mineTunnel(world, store, face, cx);
  check(dig.ok, "a drift 10 m underground is dug for collision");
  if (!dig.ok) return;
  const ExcavationRecord* node = store.findTunnelNodeById(dig.nodeId);
  if (node == nullptr) {
    check(false, "the collision drift node exists");
    return;
  }
  const double floorH = node->height - node->radius;
  const double ceilH = node->height + node->radius + node->collapse;

  PortalMask portals;
  check(buildPortalMask(world, store, portals) == 0 && portals.empty(), "a drift 10 m underground makes no portal");

  TunnelPlayerState player;
  player.feet = PlanetAnchor{ node->nx, node->ny, node->nz, floorH };
  player.eyeHeight = 1.6;
  player.radius = 0.35;
  const TunnelPlayerStep step = stepTunnel(world, store, portals, player, 0.0, 0.0, -0.5);
  check(step.insideTunnel, "a player in the drift is inside the tunnel volume");
  check(step.onFloor && near(step.feet.height, floorH, 1e-9),
        "the player stands on the tunnel floor and does not return to the surface");
  check(step.feet.height < surface - 5.0, "the tunnel floor is far below the surface heightfield");
  check(step.headroom >= 1.6, "the 1.0 m drift has room for a 1.6 m eye height");
  check(near(step.eye.height - step.feet.height, 1.6, 1e-9), "the eye sits 1.6 m above the feet");

  // Side wall: a 5 m sideways move is clamped to the tube wall.
  const TunnelPlayerStep wall = stepTunnel(world, store, portals, player, 5.0, 0.0, 0.0);
  check(wall.insideTunnel && wall.hitWall, "moving sideways inside the drift hits the tunnel wall");
  const double lateral = world.distanceMeters(PlanetAnchor{ wall.feet.nx, wall.feet.ny, wall.feet.nz, 0 },
                                              PlanetAnchor{ node->nx, node->ny, node->nz, 0 });
  check(lateral <= node->radius - player.radius + 0.02, "the wall push keeps the player inside the drift bore");
  check(near(wall.feet.height, floorH, 1e-9), "the wall push keeps the player on the tunnel floor");

  // Roof: a player lifted into the ceiling is pushed down under the roof.
  TunnelPlayerState high = player;
  high.feet.height = floorH + 1.0;
  const TunnelPlayerStep roof = stepTunnel(world, store, portals, high, 0.0, 0.0, 0.0);
  check(roof.insideTunnel && roof.hitRoof, "the tunnel roof pushes the player down");
  check(roof.feet.height + player.eyeHeight <= ceilH + 1e-9, "the eye stays under the tunnel ceiling");
  check(roof.headroom >= 1.6 - 1e-9, "the 1.6 m eye still fits under the roof");

  // A player standing at the roof clamp stays inside on the next step (no fall back to the heightfield).
  TunnelPlayerState underRoof;
  underRoof.feet = roof.feet;
  underRoof.eyeHeight = 1.6;
  underRoof.radius = 0.35;
  const TunnelPlayerStep again = stepTunnel(world, store, portals, underRoof, 0.02, 0.0, 0.0);
  check(again.insideTunnel && near(again.feet.height, roof.feet.height, 1e-9),
        "the player under the roof stays in the tunnel space on the next step");

  // Outside every tunnel and portal cell the heightfield takes over again.
  const PlanetAnchor outside = offsetGround(world, p.hit.anchor, 12.0, 0.0);
  TunnelPlayerState free;
  free.feet = outside;
  const TunnelPlayerStep out = stepTunnel(world, store, portals, free, 0.1, 0.0, 0.0);
  check(!out.insideTunnel, "outside the tunnel and its portals the heightfield stays in charge");
  check(near(out.feet.height, outside.height, 1e-9), "outside the tunnel the feet height is unchanged by the tunnel");

  // A wider 2.0 m hall pushes the wall farther out than the 1.0 m drift.
  EditStore hallStore;
  const PlanetAnchor hallFace{ n.x, n.y, n.z, surface - 12.0 };
  const TunnelDigResult hallDig = mineTunnel(world, hallStore, hallFace, cx);
  check(hallDig.ok, "a drift deep in rock starts for the wide-hall collision check");
  widenTunnelNode(world, hallStore, hallDig.nodeId);  // 1.25
  widenTunnelNode(world, hallStore, hallDig.nodeId);  // 1.5
  widenTunnelNode(world, hallStore, hallDig.nodeId);  // 1.75
  const TunnelDigResult hallWide = widenTunnelNode(world, hallStore, hallDig.nodeId);  // 2.0
  check(hallWide.ok && hallWide.radius == 2.0 && !hallWide.caveIn, "the 2.0 m collision hall is built");
  const ExcavationRecord* hn = hallStore.findTunnelNodeById(hallDig.nodeId);
  if (hn != nullptr) {
    PortalMask none;
    TunnelPlayerState hp;
    hp.feet = PlanetAnchor{ hn->nx, hn->ny, hn->nz, hn->height - hn->radius };
    const TunnelPlayerStep wideWall = stepTunnel(world, hallStore, none, hp, 5.0, 0.0, 0.0);
    const double wideLateral = world.distanceMeters(PlanetAnchor{ wideWall.feet.nx, wideWall.feet.ny, wideWall.feet.nz, 0 },
                                                    PlanetAnchor{ hn->nx, hn->ny, hn->nz, 0 });
    check(wideWall.insideTunnel && wideWall.hitWall && wideLateral > 1.2 && wideLateral <= 2.0 - 0.35 + 0.02,
          "the 2.0 m hall lets the player stand farther from the axis than the 1.0 m drift");
    check(wideWall.headroom >= 3.9, "the 2.0 m hall has about 4.0 m of headroom");
  }
}

void testTunnelSaveFile() {
  using namespace sandbox;
  AnalyticAdapter world(0);
  const Probe p = findGoodHit(world);
  check(p.hit.hit, "ray hit for the tunnel save check");
  if (!p.hit.hit) return;
  const D3 n = normalized(d3FromAnchor(p.hit.anchor));
  PlanetAnchor flat = p.hit.anchor;
  flat.height = 0;
  const double surface = world.groundHeight(flat);
  double cx[3] = {}, cz[3] = {};
  world.axesAt(p.hit.anchor, cx, cz);

  EditStore store;
  const PlanetAnchor face{ n.x, n.y, n.z, surface - 12.0 };
  const TunnelDigResult dig = mineTunnel(world, store, face, cx);
  check(dig.ok, "the saved drift is dug");
  if (!dig.ok) return;
  for (int i = 0; i < 4; i++) widenTunnelNode(world, store, dig.nodeId);  // 1.25 .. 2.0
  const ExcavationRecord* found = store.findTunnelNodeById(dig.nodeId);
  check(found != nullptr && found->radius == 2.0 && found->collapse == 0.0, "the saved hall is 2.0 m wide with no cave-in");
  if (found == nullptr) return;
  const ExcavationRecord n0 = *found;  // copy: adding the second node can move the stored record
  const TunnelDigResult dig2 = mineTunnel(world, store, PlanetAnchor{ n0.nx, n0.ny, n0.nz, n0.height }, cx);
  check(dig2.ok && dig2.radius == 2.0 && store.tunnelNodes(world).size() == 2,
        "the wider hall advances with its own 2.0 m radius");
  SupportBeam post;
  post.radius = 0.08;
  post.a = PlanetAnchor{ n0.nx, n0.ny, n0.nz, n0.height - n0.radius };
  post.b = PlanetAnchor{ n0.nx, n0.ny, n0.nz, n0.height + n0.radius + n0.collapse };
  check(store.addSupportBeam(world, post), "the saved support beam is stored");
  const double endA = post.a.height, endB = post.b.height, beamRadius = post.radius;

  const std::string path = "sandbox_tunnels_test.bin";
  std::string err;
  check(saveSandboxFile(path, world, store, &err), "the sandbox file saves the tunnel nodes and support beams");
  EditStore loaded;
  SandboxSaveStats stats;
  err.clear();
  check(loadSandboxFile(path, world, loaded, &stats, &err), "the sandbox file loads");
  check(stats.tunnels == 2 && stats.supports == 1, "the TUNN and SUPP sections keep every record");
  check(loaded.tunnelNodes(world).size() == 2 && loaded.supportBeamCount() == 1,
        "the loaded store holds both tunnel nodes and the beam");
  const ExcavationRecord* r0 =
      loaded.findTunnelNodeNear(world, PlanetAnchor{ n0.nx, n0.ny, n0.nz, n0.height }, 0.001);
  check(r0 != nullptr && r0->radius == 2.0 && r0->height == n0.height && r0->nx == n0.nx && r0->ny == n0.ny &&
            r0->nz == n0.nz && r0->collapse == n0.collapse && r0->ore == n0.ore &&
            r0->kind == static_cast<uint8_t>(ExcavationKind::Tunnel),
        "a loaded tunnel node keeps its double anchor, radius, collapse and kind");
  const SupportBeam* lb =
      loaded.findSupportBeamNear(world, PlanetAnchor{ n0.nx, n0.ny, n0.nz, 0.5 * (endA + endB) }, 0.05);
  check(lb != nullptr && lb->a.height == endA && lb->b.height == endB && lb->radius == beamRadius,
        "the loaded support beam keeps its double endpoints and radius");
  check(lb != nullptr && lb->a.nx == n0.nx && lb->b.nx == n0.nx, "the loaded beam keeps its planet anchor");

  // A file without TUNN or SUPP (an older sandbox file with an unknown section) loads with zero tunnels.
  const std::string oldPath = "sandbox_tunnels_old.bin";
  bool wrote = false;
  if (std::FILE* f = std::fopen(oldPath.c_str(), "wb")) {
    const uint8_t head[12] = { 'A', 'S', 'B', 'X', 1, 0, 0, 0, 1, 0, 0, 0 };
    const uint8_t sec[12] = { 'O', 'L', 'D', 'X', 4, 0, 0, 0, 0, 0, 0, 0 };
    wrote = std::fwrite(head, 1, 12, f) == 12 && std::fwrite(sec, 1, 12, f) == 12;
    std::fclose(f);
  }
  check(wrote, "an older sandbox file without tunnel sections is written");
  EditStore oldLoaded;
  SandboxSaveStats oldStats;
  check(loadSandboxFile(oldPath, world, oldLoaded, &oldStats, &err), "a file without TUNN or SUPP loads cleanly");
  check(oldStats.tunnels == 0 && oldStats.supports == 0 && oldStats.bulk == 0 && oldStats.logs == 0 &&
            oldStats.shafts == 0 && !oldStats.inventoryLoaded && oldLoaded.tunnelNodes(world).empty() &&
            oldLoaded.supportBeamCount() == 0,
        "a file without tunnel sections has no tunnels or beams");
  check(!loadSandboxFile("sandbox_tunnels_missing.bin", world, oldLoaded, &oldStats, &err),
        "a missing sandbox file fails to load");
  std::remove(path.c_str());
  std::remove(oldPath.c_str());
}

void testSandboxSaveFile() {
  using namespace sandbox;
  AnalyticAdapter world(0);
  const Probe p = findGoodHit(world);
  check(p.hit.hit, "ray hit for the full sandbox save check");
  if (!p.hit.hit) return;
  const D3 n = normalized(d3FromAnchor(p.hit.anchor));
  PlanetAnchor flat = p.hit.anchor;
  flat.height = 0;
  const double surface = world.groundHeight(flat);

  EditStore store;
  const PlanetAnchor removedBase = offsetGround(world, p.hit.anchor, 0.0, 0.0);
  BulkEdit removed;
  removed.anchor = removedBase;
  removed.anchor.height = surface - 0.5;
  removed.material = Material::Dirt;
  removed.amount = 0.25;
  removed.kind = EditKind::Removed;
  check(store.addBulk(world, removed), "the removed-ground record is stored for the save check");
  const PlanetAnchor shardBase = offsetGround(world, p.hit.anchor, 2.0, 0.0);
  BulkEdit shards;
  shards.anchor = shardBase;
  shards.anchor.height = shardBase.height + 0.05;
  shards.material = Material::StoneShard;
  shards.amount = 0.0625;
  shards.kind = EditKind::Deposited;
  shards.loose = true;
  check(store.addBulk(world, shards), "the loose shard pile is stored for the save check");
  const PlanetAnchor depositBase = offsetGround(world, p.hit.anchor, 4.0, 1.0);
  BulkEdit deposit;
  deposit.anchor = depositBase;
  deposit.anchor.height = depositBase.height + 0.1;
  deposit.material = Material::Sand;
  deposit.amount = 0.5;
  deposit.kind = EditKind::Deposited;
  check(store.addBulk(world, deposit), "the deposited bulk record is stored for the save check");

  LogRecord log;
  log.a = offsetGround(world, p.hit.anchor, -2.0, 2.0);
  log.a.height += 0.3;
  log.b = offsetGround(world, p.hit.anchor, -1.0, 2.0);
  log.b.height += 0.3;
  log.length = world.distanceMeters(log.a, log.b);
  log.radius = 0.12;
  log.state = LogState::Static;
  check(store.addLog(world, log), "the static log is stored for the save check");

  const PlanetAnchor shaftBase = offsetGround(world, p.hit.anchor, 6.0, 0.0);
  ExcavationRecord shaft;
  shaft.nx = shaftBase.nx;
  shaft.ny = shaftBase.ny;
  shaft.nz = shaftBase.nz;
  shaft.depth = 4.0;
  shaft.radius = 0.8;
  shaft.kind = static_cast<uint8_t>(ExcavationKind::Shaft);
  check(store.addExcavation(world, shaft), "the shaft node is stored for the save check");

  ExcavationRecord tunnel;
  tunnel.nx = n.x;
  tunnel.ny = n.y;
  tunnel.nz = n.z;
  tunnel.height = surface - 6.0;
  tunnel.radius = 1.25;
  tunnel.kind = static_cast<uint8_t>(ExcavationKind::Tunnel);
  check(store.addTunnelNode(world, tunnel), "the tunnel node is stored for the save check");
  SupportBeam beam;
  beam.a = PlanetAnchor{ n.x, n.y, n.z, tunnel.height - 1.25 };
  beam.b = PlanetAnchor{ n.x, n.y, n.z, tunnel.height + 1.25 };
  beam.radius = 0.08;
  check(store.addSupportBeam(world, beam), "the support beam is stored for the save check");

  Inventory inv;
  check(inv.add(Material::Sand, 5) == 0, "the sand stack fits in the save inventory");
  check(inv.add(Material::Wood, 2) == 0, "the wood stack fits in the save inventory");
  check(inv.add(Material::CopperOre, 3) == 0, "the copper ore stack fits in the save inventory");
  check(inv.add(Material::Water, MaxStack + 12) == 0, "the water stacks fit in the save inventory");
  check(inv.select(2), "the save inventory selects hotbar slot 3");

  const std::string path = "sandbox_all_test.bin";
  std::string err;
  check(saveSandboxFile(path, world, store, inv, &err),
        "the full sandbox file saves inventory, bulk, logs and excavations");
  EditStore loaded;
  Inventory loadedInv;
  loadedInv.add(Material::Gravel, 1);
  SandboxSaveStats stats;
  check(loadSandboxFile(path, world, loaded, loadedInv, &stats, &err), "the full sandbox file loads");
  check(stats.inventoryLoaded && stats.inventoryStacks == 5, "the INVT section keeps all five inventory stacks");
  bool sameInv = loadedInv.selected() == inv.selected();
  for (int i = 0; i < InventorySlots; i++) {
    const ItemStack& a = inv.stack(i);
    const ItemStack& b = loadedInv.stack(i);
    if (a.material != b.material || a.count != b.count) sameInv = false;
  }
  check(sameInv && loadedInv.count(Material::Sand) == 5 && loadedInv.count(Material::Wood) == 2 &&
            loadedInv.count(Material::CopperOre) == 3 && loadedInv.count(Material::Water) == MaxStack + 12,
        "the loaded inventory keeps slot layout, counts, materials and hotbar slot");
  check(stats.bulk == 3 && stats.loose == 1 && stats.logs == 1 && stats.shafts == 1 && stats.tunnels == 1 &&
            stats.supports == 1,
        "the loaded file reports every saved record");
  const BulkEdit* lr = loaded.findBulkNear(world, removed.anchor, 0.01);
  check(lr != nullptr && lr->kind == EditKind::Removed && lr->material == Material::Dirt && lr->amount == 0.25 &&
            !lr->loose && lr->anchor.height == removed.anchor.height,
        "the removed-ground record keeps its double anchor, material and kind");
  const BulkEdit* ls = loaded.findBulkNear(world, shards.anchor, 0.01);
  check(ls != nullptr && ls->loose && ls->material == Material::StoneShard && ls->amount == 0.0625,
        "the loose shard pile keeps its loose flag and shard volume");
  const BulkEdit* ld = loaded.findBulkNear(world, deposit.anchor, 0.01);
  check(ld != nullptr && ld->kind == EditKind::Deposited && !ld->loose && ld->amount == 0.5 &&
            ld->material == Material::Sand,
        "the placed bulk record keeps its deposit kind and amount");
  const std::vector<LogRecord> llogs = loaded.logRecords(world);
  check(llogs.size() == 1 && llogs[0].state == LogState::Static && llogs[0].radius == 0.12 &&
            llogs[0].length == log.length && llogs[0].a.nx == log.a.nx && llogs[0].a.ny == log.a.ny &&
            llogs[0].a.nz == log.a.nz && llogs[0].a.height == log.a.height && llogs[0].b.height == log.b.height,
        "the static log keeps its double endpoints, length, radius and state");
  const ExcavationRecord probeShaft = shaft;
  const ExcavationRecord* lsh = loaded.findExcavationNear(world, probeShaft, 1e-6);
  check(lsh != nullptr && lsh->depth == 4.0 && lsh->radius == 0.8 &&
            lsh->kind == static_cast<uint8_t>(ExcavationKind::Shaft),
        "the shaft keeps its depth, radius and kind");
  const ExcavationRecord* lt =
      loaded.findTunnelNodeNear(world, PlanetAnchor{ tunnel.nx, tunnel.ny, tunnel.nz, tunnel.height }, 0.001);
  check(lt != nullptr && lt->radius == 1.25 && lt->height == tunnel.height &&
            lt->kind == static_cast<uint8_t>(ExcavationKind::Tunnel),
        "the tunnel node keeps its height over sea and radius");
  check(loaded.supportBeamCount() == 1, "the support beam is loaded with the other records");

  // A file saved without inventory has no INVT section and leaves an existing inventory unchanged.
  const std::string storeOnlyPath = "sandbox_store_only_test.bin";
  check(saveSandboxFile(storeOnlyPath, world, store, &err), "the store-only overload saves without an inventory");
  EditStore storeOnlyLoaded;
  Inventory untouched;
  untouched.add(Material::Sand, 7);
  SandboxSaveStats storeOnlyStats;
  check(loadSandboxFile(storeOnlyPath, world, storeOnlyLoaded, untouched, &storeOnlyStats, &err),
        "a file without INVT loads into an existing inventory");
  check(!storeOnlyStats.inventoryLoaded && untouched.count(Material::Sand) == 7 &&
            storeOnlyLoaded.bulkCount() == 3 && storeOnlyLoaded.logCount() == 1,
        "a file without INVT leaves the inventory unchanged and still loads other records");

  std::array<ItemStack, InventorySlots> bad{};
  bad[0] = ItemStack{ Material::Sand, MaxStack + 1 };
  check(!untouched.restore(bad, 0) && untouched.count(Material::Sand) == 7, "restore rejects a stack above MaxStack");
  bad[0] = ItemStack{ Material::None, 1 };
  check(!untouched.restore(bad, 0), "restore rejects Material::None with a count");
  bad = {};
  check(!untouched.restore(bad, HotbarSlots), "restore rejects a selected slot outside the hotbar");

  auto readFile = [](const std::string& file, std::vector<uint8_t>& out) {
    out.clear();
    FILE* f = std::fopen(file.c_str(), "rb");
    if (f == nullptr) return false;
    uint8_t buf[4096];
    std::size_t got = 0;
    while ((got = std::fread(buf, 1, sizeof buf, f)) > 0) out.insert(out.end(), buf, buf + got);
    std::fclose(f);
    return true;
  };
  auto writeFile = [](const std::string& file, const std::vector<uint8_t>& bytes) {
    FILE* f = std::fopen(file.c_str(), "wb");
    if (f == nullptr) return false;
    const bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    std::fclose(f);
    return ok;
  };
  auto put32 = [](std::vector<uint8_t>& b, uint32_t v) {
    for (int i = 0; i < 4; i++) b.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xff));
  };
  auto put64 = [](std::vector<uint8_t>& b, double v) {
    uint64_t bits = 0;
    std::memcpy(&bits, &v, 8);
    for (int i = 0; i < 8; i++) b.push_back(static_cast<uint8_t>((bits >> (8 * i)) & 0xff));
  };
  using SectionList = std::vector<std::pair<std::string, std::vector<uint8_t>>>;
  auto makeFile = [&](uint32_t version, const SectionList& secs) {
    std::vector<uint8_t> b;
    put32(b, 0x58425341u);
    put32(b, version);
    put32(b, static_cast<uint32_t>(secs.size()));
    for (const auto& s : secs) {
      for (char ch : s.first) b.push_back(static_cast<uint8_t>(ch));
      put32(b, static_cast<uint32_t>(s.second.size()));
      b.insert(b.end(), s.second.begin(), s.second.end());
    }
    return b;
  };
  auto loadFails = [&](const std::vector<uint8_t>& bytes, const std::string& file, const char* what) {
    check(writeFile(file, bytes), "a corrupt sandbox file is written for the test");
    EditStore cs;
    Inventory ci;
    ci.add(Material::Sand, 2);
    SandboxSaveStats st;
    std::string e;
    const bool ok = loadSandboxFile(file, world, cs, ci, &st, &e);
    check(!ok && !e.empty() && cs.bulkCount() == 0 && cs.logCount() == 0 && cs.excavationCount() == 0 &&
              cs.supportBeamCount() == 0 && ci.count(Material::Sand) == 2,
          what);
    std::remove(file.c_str());
  };

  std::vector<uint8_t> saved;
  check(readFile(path, saved) && saved.size() > 24, "the saved sandbox file can be read for version tests");
  std::vector<uint8_t> badVersion = saved;
  badVersion[4] = static_cast<uint8_t>(SandboxFileVersion + 1);
  badVersion[5] = badVersion[6] = badVersion[7] = 0;
  writeFile("sandbox_bad_version.bin", badVersion);
  EditStore vStore;
  Inventory vInv;
  SandboxSaveStats vStats;
  std::string vErr;
  check(!loadSandboxFile("sandbox_bad_version.bin", world, vStore, vInv, &vStats, &vErr) &&
            vErr.find("version") != std::string::npos && vStore.bulkCount() == 0,
        "a newer sandbox file version is rejected safely");
  std::remove("sandbox_bad_version.bin");
  std::vector<uint8_t> zeroVersion = saved;
  zeroVersion[4] = zeroVersion[5] = zeroVersion[6] = zeroVersion[7] = 0;
  writeFile("sandbox_zero_version.bin", zeroVersion);
  check(!loadSandboxFile("sandbox_zero_version.bin", world, vStore, vInv, &vStats, &vErr),
        "version 0 of the sandbox file is rejected");
  std::remove("sandbox_zero_version.bin");
  const SectionList noSections;
  const std::vector<uint8_t> oldEmpty = makeFile(1, noSections);
  writeFile("sandbox_v1_empty.bin", oldEmpty);
  EditStore v1Store;
  Inventory v1Inv;
  v1Inv.add(Material::Dirt, 3);
  SandboxSaveStats v1Stats;
  check(loadSandboxFile("sandbox_v1_empty.bin", world, v1Store, v1Inv, &v1Stats, &vErr) && !v1Stats.inventoryLoaded &&
            v1Stats.bulk == 0 && v1Inv.count(Material::Dirt) == 3,
        "a version 1 file without new sections loads cleanly and keeps the inventory");
  std::remove("sandbox_v1_empty.bin");

  std::vector<uint8_t> truncated = saved;
  truncated.resize(truncated.size() - 8);
  loadFails(truncated, "sandbox_truncated.bin", "a truncated sandbox file fails without changing records or inventory");
  std::vector<uint8_t> badMagic = saved;
  badMagic[0] = 'X';
  loadFails(badMagic, "sandbox_bad_magic.bin", "a wrong magic in the sandbox file fails safely");
  loadFails(std::vector<uint8_t>(8, 0), "sandbox_short_header.bin", "a short sandbox header fails safely");
  std::vector<uint8_t> overrun;
  put32(overrun, 0x58425341u);
  put32(overrun, SandboxFileVersion);
  put32(overrun, 1);
  for (char ch : std::string("BULK")) overrun.push_back(static_cast<uint8_t>(ch));
  put32(overrun, 100);
  loadFails(overrun, "sandbox_overrun.bin", "a section longer than the file fails safely");

  std::vector<uint8_t> badInv;
  put32(badInv, static_cast<uint32_t>(InventorySlots));
  put32(badInv, 0);
  for (int i = 0; i < InventorySlots; i++) {
    put32(badInv, static_cast<uint32_t>(Material::Sand));
    put32(badInv, i == 0 ? MaxStack + 1 : 0);
  }
  loadFails(makeFile(SandboxFileVersion, { { "INVT", badInv } }), "sandbox_bad_inv.bin",
            "a bad inventory record fails without changing records or inventory");

  std::vector<uint8_t> badBulk;
  put32(badBulk, 1);
  badBulk.push_back(0);
  badBulk.push_back(0);
  badBulk.push_back(0);
  badBulk.push_back(0);
  put32(badBulk, static_cast<uint32_t>(Material::Sand));
  put64(badBulk, 0.25);
  put64(badBulk, std::nan(""));
  put64(badBulk, 1.0);
  put64(badBulk, 0.0);
  put64(badBulk, 0.0);
  loadFails(makeFile(SandboxFileVersion, { { "BULK", badBulk } }), "sandbox_bad_bulk.bin",
            "a bad bulk record fails safely");

  std::vector<uint8_t> badLogs;
  put32(badLogs, 1);
  badLogs.push_back(0);
  badLogs.push_back(static_cast<uint8_t>(LogState::Loose));
  badLogs.push_back(0);
  badLogs.push_back(0);
  put64(badLogs, 0.1);
  put64(badLogs, 1.0);
  put64(badLogs, 1.0);
  put64(badLogs, 0.0);
  put64(badLogs, 0.0);
  put64(badLogs, 0.0);
  put64(badLogs, 0.0);
  put64(badLogs, 1.0);
  put64(badLogs, 0.0);
  put64(badLogs, 0.0);
  loadFails(makeFile(SandboxFileVersion, { { "LOGS", badLogs } }), "sandbox_bad_logs.bin",
            "a non-static log record fails safely");

  std::vector<uint8_t> badExcv;
  put32(badExcv, 1);
  badExcv.push_back(0);
  badExcv.push_back(0);
  badExcv.push_back(0);
  badExcv.push_back(0);
  put64(badExcv, 1.0);
  put64(badExcv, 0.0);
  put64(badExcv, 0.0);
  put64(badExcv, -1.0);
  put64(badExcv, 0.8);
  loadFails(makeFile(SandboxFileVersion, { { "EXCV", badExcv } }), "sandbox_bad_excv.bin",
            "a bad shaft record fails safely");

  std::vector<uint8_t> badTunn;
  put32(badTunn, 1);
  badTunn.push_back(0);
  badTunn.push_back(0);
  badTunn.push_back(0);
  badTunn.push_back(0);
  put64(badTunn, 1.0);
  put64(badTunn, 0.0);
  put64(badTunn, 0.0);
  put64(badTunn, 0.0);
  put64(badTunn, std::nan(""));
  put64(badTunn, 0.0);
  loadFails(makeFile(SandboxFileVersion, { { "TUNN", badTunn } }), "sandbox_bad_tunn.bin",
            "a bad tunnel record fails safely");

  std::remove(path.c_str());
  std::remove(storeOnlyPath.c_str());
}

void testTunnelMesh() {
  using namespace sandbox;
  AnalyticAdapter world(0);
  const Probe p = findGoodHit(world);
  check(p.hit.hit, "ray hit for the tunnel mesh check");
  if (!p.hit.hit) return;
  const D3 n = normalized(d3FromAnchor(p.hit.anchor));
  PlanetAnchor flat = p.hit.anchor;
  flat.height = 0;
  const double surface = world.groundHeight(flat);
  double cx[3] = {}, cz[3] = {};
  world.axesAt(p.hit.anchor, cx, cz);

  EditStore store;
  const uint32_t rev0 = store.revision();
  const PlanetAnchor face{ n.x, n.y, n.z, surface - 10.0 };
  const TunnelDigResult d0 = mineTunnel(world, store, face, cx);
  const TunnelDigResult d1 = d0.ok ? mineTunnel(world, store, d0.face, cx) : TunnelDigResult{};
  check(d0.ok && d1.ok, "a two-node drift is dug for the tunnel mesh");
  if (!(d0.ok && d1.ok)) return;
  const uint32_t revDug = store.revision();
  check(revDug > rev0, "the store revision changes when tunnel nodes are added");
  const ExcavationRecord* a = store.findTunnelNodeById(d0.nodeId);
  const ExcavationRecord* b = store.findTunnelNodeById(d1.nodeId);
  if (a == nullptr || b == nullptr) {
    check(false, "the mesh drift nodes exist");
    return;
  }
  const uint64_t chart = world.chartOf(PlanetAnchor{ a->nx, a->ny, a->nz, a->height }).id;

  const uint64_t sig0 = tunnelMeshSignature(world, store, chart);
  TunnelMesh mesh;
  buildTunnelMesh(world, store, chart, mesh);
  check(mesh.signature == sig0 && mesh.nodes == 2 && mesh.segments == 1 && !mesh.truncated,
        "two connected drift nodes build one ring segment");
  check(mesh.groups.size() == 1 && mesh.rebuiltGroups == 1 && mesh.keptGroups == 0,
        "the first build creates the one tunnel group");
  check(mesh.vertices.size() == TunnelMeshVerticesPerSegment && mesh.vertices.size() <= MaxTunnelMeshVertices,
        "the tunnel mesh stays inside its vertex budget");
  check(mesh.vertices[0].y > surface - 12.0 && mesh.vertices[0].y < surface - 8.0,
        "the mesh ring sits at the node centreline height, not at the surface heightfield");

  // Every vertex uses a node's own radius, its normal points to the centreline, and its colour matches sampleAt there.
  const LocalPoint la = world.toLocal(PlanetAnchor{ a->nx, a->ny, a->nz, a->height });
  const LocalPoint lb = world.toLocal(PlanetAnchor{ b->nx, b->ny, b->nz, b->height });
  const ChartFrame cf = world.chartOf(PlanetAnchor{ a->nx, a->ny, a->nz, a->height });
  bool inward = true, radiusOk = true, colourOk = true;
  for (const TunnelMeshVertex& v : mesh.vertices) {
    const double da = std::sqrt((v.x - la.x) * (v.x - la.x) + (v.y - a->height) * (v.y - a->height) +
                                (v.z - la.z) * (v.z - la.z));
    const double db = std::sqrt((v.x - lb.x) * (v.x - lb.x) + (v.y - b->height) * (v.y - b->height) +
                                (v.z - lb.z) * (v.z - lb.z));
    const double cx0 = da <= db ? la.x : lb.x, cy0 = da <= db ? a->height : b->height, cz0 = da <= db ? la.z : lb.z;
    const double r0 = da <= db ? a->radius : b->radius, d0r = da <= db ? da : db;
    if (!near(d0r, r0, 1e-6)) radiusOk = false;
    if (!(v.nx * (v.x - cx0) + v.ny * (v.y - cy0) + v.nz * (v.z - cz0) < 0.0f)) inward = false;
  }
  check(radiusOk, "each mesh ring uses its node's own radius");
  check(inward, "all tunnel mesh normals point inward towards the centreline");
  const TunnelMeshVertex& v0 = mesh.vertices[0];
  const PlanetAnchor va = world.anchorAt(cf, v0.x, v0.z, v0.y);
  PlanetAnchor vflat = va;
  vflat.height = 0.0;
  const double depth = std::max(0.0, world.groundHeight(vflat) - v0.y);
  const double vn = std::sqrt(va.nx * va.nx + va.ny * va.ny + va.nz * va.nz);
  float rgb[3] = {};
  tunnelColour(sampleAt(world, D3{ va.nx / vn, va.ny / vn, va.nz / vn }, depth), rgb);
  colourOk = near(v0.r, rgb[0], 1e-5) && near(v0.g, rgb[1], 1e-5) && near(v0.b, rgb[2], 1e-5);
  check(colourOk, "tunnel mesh vertex colours come from sampleAt strata and ore");

  // The draw distance check uses the node centres: inside about 80 m the tunnel is drawn, farther it is skipped.
  check(mesh.nodeCenters.size() == 2, "the mesh keeps the centre of every tunnel node for the draw range check");
  const TunnelMeshNode& cn = mesh.nodeCenters[0];
  check(tunnelMeshNear(mesh, cn.x, cn.height - 1.6, cn.z, TunnelDrawRange),
        "a tunnel node inside the 80 m draw range keeps the tunnel draw on");
  check(tunnelMeshNear(mesh, cn.x + TunnelDrawRange + cn.radius - 1.0, cn.height, cn.z, TunnelDrawRange),
        "a tunnel node just inside the 80 m draw range is drawn");
  check(!tunnelMeshNear(mesh, cn.x + TunnelDrawRange + cn.radius + 1.0, cn.height, cn.z, TunnelDrawRange),
        "no tunnel node within 80 m skips the tunnel draw");
  TunnelMesh emptyMesh;
  check(!tunnelMeshNear(emptyMesh, 0.0, 0.0, 0.0), "an empty tunnel mesh is never drawn");

  // A normal that points away from the centreline is flipped; one that already points inward is kept.
  TunnelMeshVertex flipTest;
  flipTest.x = 2.0;
  flipTest.nx = 1.0f;
  flipTest.ny = flipTest.nz = 0.0f;
  const bool flipped = flipNormalTowardCenterline(flipTest, 0.0, 0.0, 0.0);
  check(flipped && flipTest.nx == -1.0f, "a normal that points away from the centreline is flipped towards it");
  check(!flipNormalTowardCenterline(flipTest, 0.0, 0.0, 0.0) && flipTest.nx == -1.0f,
        "a normal that already points to the centreline is kept");

  // An unchanged group keeps its cached geometry: no rebuild.
  updateTunnelMesh(world, store, chart, mesh);
  check(mesh.rebuiltGroups == 0 && mesh.keptGroups == 1 && mesh.groups.size() == 1,
        "an unchanged tunnel group keeps its cached mesh and is not rebuilt");

  // Signature is stable without a change and moves when the node changes; a widening rebuilds with the wider ring.
  check(tunnelMeshSignature(world, store, chart) == sig0, "the tunnel mesh signature is stable without a node change");
  const uint32_t revBeforeWide = store.revision();
  const TunnelDigResult wide = widenTunnelNode(world, store, d0.nodeId);
  check(wide.ok, "a drift node widens for the mesh check");
  check(store.revision() > revBeforeWide, "the store revision changes when a tunnel node is widened");
  const uint64_t groupSigBefore = mesh.groups.empty() ? 0 : mesh.groups[0].signature;
  updateTunnelMesh(world, store, chart, mesh);
  check(mesh.signature != sig0 && mesh.nodes == 2 && mesh.rebuiltGroups == 1 && mesh.keptGroups == 0 && !mesh.groups.empty() &&
            mesh.groups[0].signature != groupSigBefore,
        "widening a node rebuilds just its tunnel group");
  const ExcavationRecord* aw = store.findTunnelNodeById(d0.nodeId);
  const ExcavationRecord* bw = store.findTunnelNodeById(d1.nodeId);
  bool wideRadius = aw != nullptr && bw != nullptr;
  if (aw != nullptr && bw != nullptr) {
    for (const TunnelMeshVertex& v : mesh.vertices) {
      const double dA = std::sqrt((v.x - la.x) * (v.x - la.x) + (v.y - aw->height) * (v.y - aw->height) +
                                  (v.z - la.z) * (v.z - la.z));
      const double dB = std::sqrt((v.x - lb.x) * (v.x - lb.x) + (v.y - bw->height) * (v.y - bw->height) +
                                  (v.z - lb.z) * (v.z - lb.z));
      const double want = dA <= dB ? aw->radius : bw->radius, got = dA <= dB ? dA : dB;
      if (!near(got, want, 1e-6)) wideRadius = false;
    }
  }
  check(wideRadius, "the rebuilt mesh uses each node's own new radius");
  // Two drifts far apart in the same chart form two groups; changing one rebuilds only that group.
  EditStore twoStore;
  const TunnelDigResult a0 = mineTunnel(world, twoStore, face, cx);
  const TunnelDigResult a1 = a0.ok ? mineTunnel(world, twoStore, a0.face, cx) : TunnelDigResult{};
  double bx = la.x + 1.5;
  PlanetAnchor faceB = world.anchorAt(cf, bx, la.z, surface - 10.0);
  if (world.chartOf(faceB).id != chart) {
    bx = la.x - 1.5;
    faceB = world.anchorAt(cf, bx, la.z, surface - 10.0);
  }
  const TunnelDigResult b0 = mineTunnel(world, twoStore, faceB, cx);
  const TunnelDigResult b1 = b0.ok ? mineTunnel(world, twoStore, b0.face, cx) : TunnelDigResult{};
  check(world.chartOf(faceB).id == chart && a0.ok && a1.ok && b0.ok && b1.ok,
        "two separate drifts are dug in one chart for the dirty-group check");
  if (world.chartOf(faceB).id == chart && a0.ok && a1.ok && b0.ok && b1.ok) {
    TunnelMesh two;
    updateTunnelMesh(world, twoStore, chart, two);
    check(two.groups.size() == 2 && two.rebuiltGroups == 2 && two.keptGroups == 0 && two.segments == 2 &&
              two.vertices.size() == 2 * TunnelMeshVerticesPerSegment,
          "two separate drifts form two tunnel groups");
    const uint64_t keyA = a0.nodeId < a1.nodeId ? a0.nodeId : a1.nodeId;
    const uint64_t keyB = b0.nodeId < b1.nodeId ? b0.nodeId : b1.nodeId;
    uint64_t sigA = 0, sigB = 0;
    std::vector<TunnelMeshVertex> beforeB;
    for (const TunnelMeshGroup& g : two.groups) {
      if (g.key == keyA) sigA = g.signature;
      if (g.key == keyB) {
        sigB = g.signature;
        beforeB = g.vertices;
      }
    }
    check(keyA != keyB && sigA != 0 && sigB != 0 && beforeB.size() == TunnelMeshVerticesPerSegment,
          "each tunnel group has its own key and cached geometry");
    const TunnelDigResult growA = widenTunnelNode(world, twoStore, a0.nodeId);
    updateTunnelMesh(world, twoStore, chart, two);
    uint64_t sigAAfter = 0, sigBAfter = 0;
    bool sameB = false, sameVertsB = false;
    for (const TunnelMeshGroup& g : two.groups) {
      if (g.key == keyA) sigAAfter = g.signature;
      if (g.key == keyB) {
        sigBAfter = g.signature;
        sameB = g.vertices.size() == beforeB.size();
        sameVertsB = sameB && std::equal(g.vertices.begin(), g.vertices.end(), beforeB.begin(),
                                         [](const TunnelMeshVertex& x, const TunnelMeshVertex& y) {
                                           return x.x == y.x && x.y == y.y && x.z == y.z && x.nx == y.nx && x.ny == y.ny &&
                                                  x.nz == y.nz && x.r == y.r && x.g == y.g && x.b == y.b;
                                         });
      }
    }
    check(growA.ok && two.groups.size() == 2 && two.rebuiltGroups == 1 && two.keptGroups == 1,
          "changing one drift rebuilds only its own tunnel group");
    check(sigAAfter != sigA && sigBAfter == sigB && sameVertsB,
          "the unchanged tunnel group keeps its signature and cached vertices");
    updateTunnelMesh(world, twoStore, chart, two);
    check(two.rebuiltGroups == 0 && two.keptGroups == 2, "a second update with no change rebuilds no tunnel group");
  }
  TunnelMesh none;
  buildTunnelMesh(world, store, chart + 12345, none);
  check(none.vertices.empty() && none.nodes == 0, "another chart has no tunnel mesh");
}

bool sameCaveFeature(const sandbox::CaveFeature& a, const sandbox::CaveFeature& b) {
  return a.key == b.key && a.seed == b.seed && a.type == b.type && a.n.x == b.n.x && a.n.y == b.n.y &&
         a.n.z == b.n.z && a.depth == b.depth && a.radius == b.radius && a.length == b.length &&
         a.pillarRadius == b.pillarRadius && a.hasMouth == b.hasMouth;
}

bool sameMeshVertex(const sandbox::TunnelMeshVertex& a, const sandbox::TunnelMeshVertex& b) {
  return a.x == b.x && a.y == b.y && a.z == b.z && a.nx == b.nx && a.ny == b.ny && a.nz == b.nz && a.r == b.r &&
         a.g == b.g && a.b == b.b;
}

sandbox::ExcavationRecord syntheticNaturalNode(const sandbox::WorldAdapter& world, const sandbox::ChartFrame& chart,
                                               double x, double z, double height, double depth, double radius,
                                               uint64_t sampleIndex, uint64_t featureTag = 0x1234567ull) {
  using namespace sandbox;
  ExcavationRecord r;
  r.id = CaveVirtualIdBit | ((featureTag & ((1ull << 51) - 1ull)) << 12) | (sampleIndex & 0xfffu);
  r.body = static_cast<uint8_t>(world.body());
  const PlanetAnchor a = world.anchorAt(chart, x, z, height);
  r.nx = a.nx;
  r.ny = a.ny;
  r.nz = a.nz;
  r.depth = depth;
  r.height = height;
  r.radius = radius;
  r.revision = 1;
  r.collapse = 0.0;
  r.kind = static_cast<uint8_t>(ExcavationKind::Tunnel);
  const double len = std::sqrt(a.nx * a.nx + a.ny * a.ny + a.nz * a.nz);
  r.ore = static_cast<uint8_t>(sampleAt(world, D3{a.nx / len, a.ny / len, a.nz / len}, depth).ore);
  return r;
}

bool sameCaveNode(const sandbox::ExcavationRecord& a, const sandbox::ExcavationRecord& b) {
  return a.id == b.id && a.body == b.body && a.nx == b.nx && a.ny == b.ny && a.nz == b.nz && a.depth == b.depth &&
         a.radius == b.radius && a.revision == b.revision && a.height == b.height && a.collapse == b.collapse &&
         a.kind == b.kind && a.ore == b.ore;
}

void testCaveGeneratorDescriptors() {
  using namespace sandbox;
  RadiusWorld large(600000.0, 0), small(120000.0, 0), moon0(31700.0, 0), moon1(31700.0, 1);

  bool deterministic = true, typeMatches = true, rangesOk = true, keysOk = true;
  bool seen[3] = {};
  CaveFeature probe;
  bool haveProbe = false;
  for (int j = 0; j < 5; j++) {
    for (int i = 0; i < 14; i++) {
      for (int band = 0; band < static_cast<int>(CaveDepthBands); band++) {
        const CaveFeatureKey key{ 0, 8140 + i, 8170 + j, band };
        CaveFeature f, again;
        if (!caveFeatureInCell(large, key, f)) continue;
        if (!caveFeatureInCell(large, key, again) || !sameCaveFeature(f, again)) deterministic = false;
        if (f.key != key) keysOk = false;
        if (cavePassageTypeAt(large, f.n, f.depth) != f.type) typeMatches = false;
        const int ti = static_cast<int>(f.type);
        if (ti >= 0 && ti < 3) seen[ti] = true;
        if (f.type == CavePassageType::Fissure) {
          if (f.radius < 1.0 - 1e-12 || f.radius > 1.25 + 1e-12 || f.length < 18.0 - 1e-9 || f.length > 32.0 + 1e-9)
            rangesOk = false;
        } else if (f.type == CavePassageType::Conduit) {
          if (f.radius < 1.25 - 1e-12 || f.radius > 1.80 + 1e-12 || f.length < 24.0 - 1e-9 ||
              f.length > 46.0 + 1e-9)
            rangesOk = false;
        } else {
          if (f.radius < 1.80 - 1e-12 || f.radius > 2.50 + 1e-12 || !(f.pillarRadius > 0.0) || !(f.length > 0.0))
            rangesOk = false;
        }
        if (!haveProbe) {
          probe = f;
          haveProbe = true;
          CaveFeature byDirection;
          if (!caveFeatureAt(large, f.n, f.depth, byDirection) || !sameCaveFeature(f, byDirection))
            deterministic = false;
        }
      }
    }
  }
  check(haveProbe, "the angular cave cells carry generated natural cave features");
  check(deterministic && typeMatches && keysOk, "cave features are deterministic and use the strata passage blend");
  check(seen[0] && seen[1] && seen[2], "fissures, conduits and dissolution chambers all appear");
  check(rangesOk, "each cave family uses its radius and length range and chambers keep a pillar radius");

  // A feature retained on the 31.7 km moon must also exist at 120 km and 600 km, with the same descriptor.
  bool gotMoon = false, invariant = true, moonBodyOk = false;
  CaveFeature moonFeature;
  for (int j = 8168; j <= 8216 && !gotMoon; j++) {
    for (int i = 8168; i <= 8216 && !gotMoon; i++) {
      for (int band = 0; band < static_cast<int>(CaveDepthBands) && !gotMoon; band++) {
        const CaveFeatureKey key{ 0, i, j, band };
        CaveFeature f;
        if (!caveFeatureInCell(moon0, key, f)) continue;
        gotMoon = true;
        moonFeature = f;
        CaveFeature atLarge, atSmall;
        if (!caveFeatureInCell(large, key, atLarge) || !sameCaveFeature(f, atLarge)) invariant = false;
        if (!caveFeatureInCell(small, key, atSmall) || !sameCaveFeature(f, atSmall)) invariant = false;
      }
    }
  }
  check(gotMoon, "the moon radius generates natural cave features");
  check(invariant, "a cave feature keeps its descriptor across 120 km, 600 km and moon radii");
  if (gotMoon) {
    check(moonFeature.depth >= CaveMinDepth && moonFeature.depth < CaveMaxDepth &&
              moonFeature.key.depthBand >= 0 && moonFeature.key.depthBand < static_cast<int>(CaveDepthBands),
          "a cave feature sits inside its depth band");
  }

  bool gotMoonBody = false;
  for (int j = 8168; j <= 8216 && !gotMoonBody; j++) {
    for (int i = 8168; i <= 8216 && !gotMoonBody; i++) {
      for (int band = 0; band < static_cast<int>(CaveDepthBands) && !gotMoonBody; band++) {
        CaveFeature f;
        if (caveFeatureInCell(moon1, CaveFeatureKey{ 0, i, j, band }, f)) {
          gotMoonBody = cavePassageTypeAt(moon1, f.n, f.depth) == f.type &&
                        f.radius >= 1.0 - 1e-12 && f.radius <= 2.50 + 1e-12;
          if (gotMoonBody) break;
        }
      }
    }
  }
  check(gotMoonBody, "natural caves also generate deterministically on the moon body");
}

void testCaveStreamCache() {
  using namespace sandbox;
  RadiusWorld world(600000.0, 0);
  CaveFeature chosen;
  bool found = false;
  for (int dj = 0; dj < 12 && !found; dj++) {
    for (int di = 0; di < 12 && !found; di++) {
      for (int band = 0; band < static_cast<int>(CaveDepthBands) && !found; band++) {
        CaveFeature f;
        if (!caveFeatureInCell(world, CaveFeatureKey{ 0, 8186 + di, 8186 + dj, band }, f)) continue;
        if (f.type == CavePassageType::Chamber) continue;  // its loop does not cross the anchor at radius zero
        chosen = f;
        found = true;
      }
    }
  }
  check(found, "a fissure or conduit feature is found near the test direction");
  if (!found) return;

  const PlanetAnchor viewer{ chosen.n.x, chosen.n.y, chosen.n.z, -chosen.depth };  // RadiusWorld ground is 0
  const PlanetAnchor viewerFlat{ viewer.nx, viewer.ny, viewer.nz, 0.0 };
  CaveStreamCache cache;
  cache.update(world, viewer);
  const std::vector<ExcavationRecord>& nodes = cache.nodes();
  check(!nodes.empty() && cache.stats().nodes == nodes.size() &&
            cache.stats().featuresLoaded == cache.features().size() && cache.stats().featuresLoaded > 0 &&
            cache.stats().featuresFound >= cache.stats().featuresLoaded && cache.stats().cellsProbed > 0 &&
            cache.stats().slotsTested > 0,
        "the streamed cave cache materialises only the active bubble features");
  bool chosenLoaded = false;
  for (const CaveFeature& f : cache.features())
    if (sameCaveFeature(f, chosen)) chosenLoaded = true;
  check(chosenLoaded, "the anchor feature is loaded into the cache descriptor list");

  bool inBubble = true, fieldsOk = true, idsOk = true, depthsOk = true;
  std::vector<uint64_t> ids;
  ids.reserve(nodes.size());
  for (const ExcavationRecord& n : nodes) {
    const PlanetAnchor flat{ n.nx, n.ny, n.nz, 0.0 };
    const double across = world.distanceMeters(viewerFlat, flat);
    const double dist = std::hypot(across, viewer.height - n.height);
    if (!(dist <= CaveActiveRadius + 1e-6)) inBubble = false;
    if ((n.id & CaveVirtualIdBit) == 0 || n.id == 0) idsOk = false;
    if (n.body != 0 || n.kind != static_cast<uint8_t>(ExcavationKind::Tunnel) || n.collapse != 0.0 ||
        n.radius < 1.0 - 1e-9 || n.radius > 2.50 + 1e-9)
      fieldsOk = false;
    if (!(n.depth > 0.0) || !near(n.height, -n.depth, 1e-9)) depthsOk = false;
    ids.push_back(n.id);
  }
  std::sort(ids.begin(), ids.end());
  check(std::adjacent_find(ids.begin(), ids.end()) == ids.end() && idsOk, "virtual cave node ids are set and unique");
  check(inBubble, "every cached natural cave node centre lies inside the 80 m active bubble");
  check(fieldsOk && depthsOk, "cached cave nodes are tunnel records with positive depth and family radii");

  // Nodes are sorted by virtual id, whose high bits identify a feature and low bits keep the sample order.
  // At least one complete resampled chain (the chosen anchor feature) keeps consecutive nodes inside link reach.
  std::size_t bestChain = 0;
  bool bestSequential = false, bestLinked = false;
  for (std::size_t start = 0; start < nodes.size();) {
    const uint64_t group = nodes[start].id >> 12;
    std::size_t end = start + 1;
    while (end < nodes.size() && (nodes[end].id >> 12) == group) end++;
    if (end - start > bestChain) {
      bestChain = end - start;
      bestSequential = true;
      bestLinked = true;
      for (std::size_t k = start + 1; k < end; k++) {
        if ((nodes[k].id & 0xfffu) != (nodes[k - 1].id & 0xfffu) + 1u) bestSequential = false;
        const ExcavationRecord& a = nodes[k - 1];
        const ExcavationRecord& b = nodes[k];
        const double dAcross = world.distanceMeters(PlanetAnchor{ a.nx, a.ny, a.nz, 0.0 },
                                                    PlanetAnchor{ b.nx, b.ny, b.nz, 0.0 });
        const double d3 = std::sqrt(dAcross * dAcross + (a.height - b.height) * (a.height - b.height));
        const double reach = std::max(0.30, 0.25 * (a.radius + b.radius));
        if (d3 > reach + 1e-9) bestLinked = false;
      }
    }
    start = end;
  }
  check(bestChain >= 10 && bestSequential && bestLinked,
        "consecutive resampled cave nodes stay close enough to link into tunnel chains");

  CaveStreamCache repeat;
  repeat.update(world, viewer);
  bool sameNodes = repeat.nodes().size() == nodes.size() && repeat.features().size() == cache.features().size();
  if (sameNodes) {
    for (std::size_t i = 0; i < nodes.size() && sameNodes; i++)
      if (!sameCaveNode(nodes[i], repeat.nodes()[i])) sameNodes = false;
    for (std::size_t i = 0; i < cache.features().size() && sameNodes; i++)
      if (!sameCaveFeature(cache.features()[i], repeat.features()[i])) sameNodes = false;
  }
  check(sameNodes, "streaming the same viewer twice gives identical cave nodes and features");

  CaveStreamCache tight;
  tight.update(world, viewer, 6.0);
  bool tightInside = !tight.nodes().empty() && tight.nodes().size() < nodes.size();
  for (const ExcavationRecord& n : tight.nodes()) {
    const double across = world.distanceMeters(viewerFlat, PlanetAnchor{ n.nx, n.ny, n.nz, 0.0 });
    if (!(std::hypot(across, viewer.height - n.height) <= 6.0 + 1e-6)) tightInside = false;
  }
  check(tightInside, "a smaller active radius keeps a strict in-bubble subset of the cave nodes");

  const PlanetAnchor farViewer{ -chosen.n.x, -chosen.n.y, -chosen.n.z, -chosen.depth };
  const PlanetAnchor farFlat{ farViewer.nx, farViewer.ny, farViewer.nz, 0.0 };
  cache.update(world, farViewer);
  bool farInside = true, oldGone = true;
  for (const ExcavationRecord& n : cache.nodes()) {
    const double across = world.distanceMeters(farFlat, PlanetAnchor{ n.nx, n.ny, n.nz, 0.0 });
    if (!(std::hypot(across, farViewer.height - n.height) <= CaveActiveRadius + 1e-6)) farInside = false;
    if (std::binary_search(ids.begin(), ids.end(), n.id)) oldGone = false;
  }
  check(farInside && oldGone, "moving the viewer unloads the old bubble and keeps only the new active nodes");

  cache.clear();
  check(cache.empty() && cache.nodes().empty() && cache.features().empty() && cache.stats().nodes == 0,
        "clearing the streamed cave cache drops all active nodes");

  // Natural cave nodes never enter EditStore or the sandbox save file: an empty store saves the same bytes
  // before and after streaming a non-empty cave bubble.
  EditStore store;
  const std::string pathA = "sandbox_caves_empty_a.bin", pathB = "sandbox_caves_empty_b.bin";
  std::string err;
  check(saveSandboxFile(pathA, world, store, &err), "the empty sandbox file saves before cave streaming");
  cache.update(world, viewer);
  check(!cache.empty() && store.excavationCount() == 0 && store.tunnelNodes(world).empty() && store.revision() == 0,
        "streaming natural caves never writes nodes into EditStore");
  check(saveSandboxFile(pathB, world, store, &err), "the sandbox file saves after cave streaming");
  auto bytesOf = [](const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  };
  const std::string bytesA = bytesOf(pathA), bytesB = bytesOf(pathB);
  check(!bytesA.empty() && bytesA == bytesB, "untouched natural caves add zero bytes to the sandbox save file");
  std::remove(pathA.c_str());
  std::remove(pathB.c_str());
}

void testCaveWallShapeAndOres() {
  using namespace sandbox;
  const double pi = 3.14159265358979323846;
  bool finiteOk = true, boundsOk = true;
  const RockType rocks[4] = { RockType::Sedimentary, RockType::Metamorphic, RockType::Igneous, RockType::DeepBasalt };
  for (uint64_t h = 1; h <= 8; h++) {
    for (RockType rock : rocks) {
      for (int s = 0; s < TunnelMeshSides; s++) {
        const double a = 2.0 * pi * s / TunnelMeshSides;
        const double sc = naturalCaveWallScale(rock, a, s, TunnelMeshSides, h * 0x9e3779b97f4a7c15ull);
        if (!std::isfinite(sc)) finiteOk = false;
        if (sc < 0.70 - 1e-12 || sc > 1.30 + 1e-12) boundsOk = false;
      }
    }
  }
  check(finiteOk && boundsOk, "natural cave wall modulation stays finite and bounded inside its ring band");

  // Sedimentary: vertical extremes flatten and stepped ledges jump around the ring.
  const uint64_t sh = 0x243f6a8885a308d3ull;
  const double sedTop = naturalCaveWallScale(RockType::Sedimentary, pi * 0.5, 2, 10, sh);
  const double sedSide = naturalCaveWallScale(RockType::Sedimentary, 0.0, 0, 10, sh);
  check(sedTop < sedSide - 0.03, "sedimentary cave rings flatten ceilings and floors into bedded walls");
  bool sedStep = false;
  double prevSed = naturalCaveWallScale(RockType::Sedimentary, 0.0, 0, 10, sh);
  for (int i = 1; i < 360; i++) {
    const double cur = naturalCaveWallScale(RockType::Sedimentary, 2.0 * pi * i / 360.0, i % 10, 10, sh);
    if (std::fabs(cur - prevSed) > 0.03) sedStep = true;
    prevSed = cur;
  }
  check(sedStep, "sedimentary ledges step discretely around the ring");

  // Metamorphic: tilted angular slots are symmetric under a half turn and depend on the tilt axis.
  bool metaSym = true, metaVaries = false, metaTilted = false;
  for (uint64_t h = 1; h <= 8; h++) {
    const double m0 = naturalCaveWallScale(RockType::Metamorphic, 0.0, 0, 10, h);
    const double m90 = naturalCaveWallScale(RockType::Metamorphic, pi * 0.5, 2, 10, h);
    if (std::fabs(m0 - m90) > 0.05) metaTilted = true;
    double lo = 2.0, hi = -1.0;
    for (int i = 0; i < 120; i++) {
      const double a = 2.0 * pi * i / 120.0;
      const double v = naturalCaveWallScale(RockType::Metamorphic, a, i % 10, 10, h);
      const double vHalf = naturalCaveWallScale(RockType::Metamorphic, a + pi, (i + 60) % 10, 10, h);
      if (std::fabs(v - vHalf) > 1e-9) metaSym = false;
      lo = std::min(lo, v);
      hi = std::max(hi, v);
    }
    if (hi - lo > 0.25) metaVaries = true;
  }
  check(metaSym && metaVaries && metaTilted,
        "metamorphic cave rings cut a tilted faceted slot that repeats across opposite walls");

  // Igneous and deep basalt: rough blocky walls and a domed ceiling.
  double topAvg = 0.0, bottomAvg = 0.0;
  int topN = 0, bottomN = 0;
  bool rough = true;
  for (uint64_t h = 1; h <= 48; h++) {
    double side[10];
    for (int s = 0; s < 10; s++) {
      const double a = 2.0 * pi * s / 10.0;
      const double sc = naturalCaveWallScale(RockType::Igneous, a, s, 10, h * 0x9e3779b97f4a7c15ull);
      side[s] = sc;
      if (std::sin(a) > 0.55) {
        topAvg += sc;
        topN++;
      } else if (std::sin(a) < -0.55) {
        bottomAvg += sc;
        bottomN++;
      }
    }
    if (std::fabs(side[0] - side[1]) < 0.01 && std::fabs(side[1] - side[2]) < 0.01) rough = false;
  }
  check(topN > 0 && bottomN > 0 && topAvg / topN > bottomAvg / bottomN + 0.03,
        "igneous cave rings dome the ceiling above the floor");
  check(rough, "igneous cave rings have rough blocky wall facets");
  double dbTop = 0.0, dbBottom = 0.0;
  for (uint64_t h = 1; h <= 48; h++) {
    for (int s = 0; s < 10; s++) {
      const double a = 2.0 * pi * s / 10.0;
      const double sc = naturalCaveWallScale(RockType::DeepBasalt, a, s, 10, h * 0x9e3779b97f4a7c15ull);
      if (std::sin(a) > 0.55) dbTop += sc;
      else if (std::sin(a) < -0.55) dbBottom += sc;
    }
  }
  const double topCount = 48.0 * 3.0;
  check(dbTop / topCount > dbBottom / topCount + 0.03, "deep basalt cave rings keep domed cooling-pocket walls");

  // Natural cave mesh: modulation only on natural ids, sampled ore colours on the modulated wall.
  AnalyticAdapter world(0);
  const Probe p = findGoodHit(world);
  check(p.hit.hit, "ray hit for the natural cave wall mesh check");
  if (!p.hit.hit) return;
  const D3 n = normalized(d3FromAnchor(p.hit.anchor));
  PlanetAnchor flat = p.hit.anchor;
  flat.height = 0.0;
  const double surface = world.groundHeight(flat);
  const double height = surface - 5.0;
  const PlanetAnchor anchor{ n.x, n.y, n.z, height };
  const ChartFrame chart = world.chartOf(anchor);
  const LocalPoint local = world.toLocal(anchor);
  std::vector<ExcavationRecord> extras;
  extras.push_back(syntheticNaturalNode(world, chart, local.x, local.z, height, 5.0, 1.5, 0));
  extras.push_back(syntheticNaturalNode(world, chart, local.x + 0.42, local.z, height, 5.0, 1.5, 1));
  EditStore empty;
  TunnelMesh naturalMesh;
  buildTunnelMesh(world, empty, extras, chart.id, naturalMesh);
  check(naturalMesh.nodes == 2 && naturalMesh.segments == 1 && naturalMesh.groups.size() == 1 &&
            naturalMesh.vertices.size() == TunnelMeshVerticesPerSegment,
        "two linked cache-only cave nodes build a natural cave mesh segment");
  check(naturalMesh.signature == tunnelMeshSignature(world, empty, extras, chart.id) && !naturalMesh.truncated,
        "the natural cave mesh signature covers cache-only nodes without touching the store");
  check(empty.excavationCount() == 0 && empty.tunnelNodes(world).empty() && empty.revision() == 0,
        "building a natural cave mesh writes nothing to EditStore");

  const LocalPoint la = world.toLocal(world.anchorAt(chart, local.x, local.z, height));
  const LocalPoint lb = world.toLocal(world.anchorAt(chart, local.x + 0.42, local.z, height));
  bool naturalRadiusOk = true, naturalModulated = false, naturalInward = true, naturalColourOk = true;
  for (const TunnelMeshVertex& v : naturalMesh.vertices) {
    const double da = std::sqrt((v.x - la.x) * (v.x - la.x) + (v.y - height) * (v.y - height) +
                                (v.z - la.z) * (v.z - la.z));
    const double db = std::sqrt((v.x - lb.x) * (v.x - lb.x) + (v.y - height) * (v.y - height) +
                                (v.z - lb.z) * (v.z - lb.z));
    const double r0 = da <= db ? extras[0].radius : extras[1].radius;
    const double cx0 = da <= db ? la.x : lb.x, cz0 = da <= db ? la.z : lb.z;
    const double d0 = da <= db ? da : db;
    if (!(d0 >= 0.70 * r0 - 1e-6 && d0 <= 1.30 * r0 + 1e-6)) naturalRadiusOk = false;
    if (std::fabs(d0 - r0) > 0.01) naturalModulated = true;
    if (!(v.nx * (v.x - cx0) + v.ny * (v.y - height) + v.nz * (v.z - cz0) < 0.0)) naturalInward = false;
    const PlanetAnchor va = world.anchorAt(chart, v.x, v.z, v.y);
    PlanetAnchor vflat = va;
    vflat.height = 0.0;
    const double ground = world.groundHeight(vflat);
    const double depth = std::isfinite(ground) ? std::max(0.0, ground - v.y) : 0.0;
    const double ln = std::sqrt(va.nx * va.nx + va.ny * va.ny + va.nz * va.nz);
    const D3 dir = ln > 1e-12 ? D3{ va.nx / ln, va.ny / ln, va.nz / ln } : D3{ 0, 1, 0 };
    float rgb[3] = {};
    tunnelColour(sampleAt(world, dir, depth), rgb);
    if (!near(v.r, rgb[0], 1e-5) || !near(v.g, rgb[1], 1e-5) || !near(v.b, rgb[2], 1e-5)) naturalColourOk = false;
  }
  check(naturalRadiusOk && naturalModulated, "natural cave rings modulate their radius by rock type instead of plain circles");
  check(naturalInward, "modulated natural cave normals still point toward the centreline");
  check(naturalColourOk, "modulated natural cave vertex colours come from sampleAt at the wall point");

  TunnelMesh cachedMesh = naturalMesh;
  updateTunnelMesh(world, empty, extras, chart.id, cachedMesh);
  check(cachedMesh.rebuiltGroups == 0 && cachedMesh.keptGroups == 1 && cachedMesh.groups.size() == 1 &&
            cachedMesh.vertices.size() == naturalMesh.vertices.size(),
        "an unchanged natural cave group keeps its cached mesh");
  std::vector<ExcavationRecord> changedExtras = extras;
  changedExtras[1].radius = 1.75;
  updateTunnelMesh(world, empty, changedExtras, chart.id, cachedMesh);
  check(cachedMesh.rebuiltGroups == 1 && cachedMesh.keptGroups == 0 && cachedMesh.signature != naturalMesh.signature,
        "changing a natural cave descriptor rebuilds its group without EditStore involvement");

  // Synthetic extras whose virtual bit is not set are ignored, so store nodes cannot be duplicated through the cache.
  std::vector<ExcavationRecord> fakeExtras = extras;
  fakeExtras[0].id &= ~CaveVirtualIdBit;
  fakeExtras[1].id &= ~CaveVirtualIdBit;
  TunnelMesh fakeMesh;
  buildTunnelMesh(world, empty, fakeExtras, chart.id, fakeMesh);
  check(fakeMesh.nodes == 0 && fakeMesh.vertices.empty() && fakeMesh.groups.empty(),
        "the cache overload ignores extra records that are not cache-only natural cave nodes");

  // A player tunnel pair in EditStore keeps its exact circular rings and its group is identical in a mesh that also
  // carries separate natural cave nodes in the same chart.
  EditStore playerStore;
  ExcavationRecord pa = extras[0], pb = extras[1];
  pa.id = pb.id = 0;  // addTunnelNode assigns real store ids
  pa.ore = pb.ore = 0;
  check(playerStore.addTunnelNode(world, pa) && playerStore.addTunnelNode(world, pb), "the player tunnel pair is stored");
  TunnelMesh playerMesh, playerViaOverload;
  buildTunnelMesh(world, playerStore, chart.id, playerMesh);
  std::vector<ExcavationRecord> farExtras;
  farExtras.push_back(syntheticNaturalNode(world, chart, local.x + 5.0, local.z, height, 5.0, 1.5, 0, 0x3333333ull));
  farExtras.push_back(syntheticNaturalNode(world, chart, local.x + 5.42, local.z, height, 5.0, 1.5, 1, 0x3333333ull));
  buildTunnelMesh(world, playerStore, farExtras, chart.id, playerViaOverload);
  check(playerMesh.nodes == 2 && playerMesh.segments == 1 && playerMesh.vertices.size() == TunnelMeshVerticesPerSegment,
        "the player tunnel pair builds its ordinary mesh");
  check(playerViaOverload.nodes == 4 && playerViaOverload.groups.size() == 2 &&
            playerViaOverload.segments == 2,
        "natural cave nodes in the same chart add a separate group next to the player tunnel group");
  const uint64_t playerGroupKey = playerMesh.groups.empty() ? 0 : playerMesh.groups[0].key;
  const TunnelMeshGroup* plainGroup = nullptr;
  const TunnelMeshGroup* mixedGroup = nullptr;
  for (const TunnelMeshGroup& g : playerMesh.groups)
    if (g.key == playerGroupKey) plainGroup = &g;
  for (const TunnelMeshGroup& g : playerViaOverload.groups)
    if (g.key == playerGroupKey) mixedGroup = &g;
  bool sameGroup = plainGroup != nullptr && mixedGroup != nullptr &&
                   plainGroup->vertices.size() == mixedGroup->vertices.size() &&
                   plainGroup->signature == mixedGroup->signature;
  if (sameGroup) {
    for (std::size_t i = 0; i < plainGroup->vertices.size(); i++) {
      if (!sameMeshVertex(plainGroup->vertices[i], mixedGroup->vertices[i])) sameGroup = false;
    }
  }
  check(sameGroup && playerMesh.signature != playerViaOverload.signature,
        "cached natural nodes do not alter ordinary player tunnel mesh output");
  bool plainRadius = true;
  for (const TunnelMeshVertex& v : playerMesh.vertices) {
    const double da = std::sqrt((v.x - la.x) * (v.x - la.x) + (v.y - height) * (v.y - height) +
                                (v.z - la.z) * (v.z - la.z));
    const double db = std::sqrt((v.x - lb.x) * (v.x - lb.x) + (v.y - height) * (v.y - height) +
                                (v.z - lb.z) * (v.z - lb.z));
    const double r0 = da <= db ? 1.5 : 1.5;
    const double d0 = da <= db ? da : db;
    if (!near(d0, r0, 1e-6)) plainRadius = false;
  }
  check(plainRadius, "player tunnel rings stay plain circles of their node radius");

  // An ore-bearing wall: vertices whose sampleAt lands in a disc expose the ore colour.
  OreDisc disc;
  bool foundDisc = findDisc(world, OreType::Copper, disc);
  check(foundDisc, "a copper disc is found for the exposed ore mesh check");
  if (foundDisc) {
    PlanetAnchor cuFlat{ disc.center.x, disc.center.y, disc.center.z, 0.0 };
    const double cuGround = world.groundHeight(cuFlat);
    const double cuHeight = cuGround - disc.depth;
    const PlanetAnchor cuAnchor{ disc.center.x, disc.center.y, disc.center.z, cuHeight };
    const ChartFrame cuChart = world.chartOf(cuAnchor);
    const LocalPoint cuLocal = world.toLocal(cuAnchor);
    std::vector<ExcavationRecord> cuNodes;
    cuNodes.push_back(syntheticNaturalNode(world, cuChart, cuLocal.x, cuLocal.z, cuHeight, disc.depth, 2.0, 0, 0x2222222ull));
    cuNodes.push_back(syntheticNaturalNode(world, cuChart, cuLocal.x + 0.42, cuLocal.z, cuHeight, disc.depth, 2.0, 1, 0x2222222ull));
    TunnelMesh cuMesh;
    buildTunnelMesh(world, empty, cuNodes, cuChart.id, cuMesh);
    bool cuOre = false, cuColour = true;
    for (const TunnelMeshVertex& v : cuMesh.vertices) {
      const PlanetAnchor va = world.anchorAt(cuChart, v.x, v.z, v.y);
      PlanetAnchor vflat = va;
      vflat.height = 0.0;
      const double ground = world.groundHeight(vflat);
      const double depth = std::isfinite(ground) ? std::max(0.0, ground - v.y) : 0.0;
      const double ln = std::sqrt(va.nx * va.nx + va.ny * va.ny + va.nz * va.nz);
      const D3 dir = ln > 1e-12 ? D3{ va.nx / ln, va.ny / ln, va.nz / ln } : D3{ 0, 1, 0 };
      const GeologySample sample = sampleAt(world, dir, depth);
      if (sample.ore != OreType::None && sample.richness > 0.0) cuOre = true;
      float rgb[3] = {};
      tunnelColour(sample, rgb);
      if (!near(v.r, rgb[0], 1e-5) || !near(v.g, rgb[1], 1e-5) || !near(v.b, rgb[2], 1e-5)) cuColour = false;
    }
    check(cuMesh.vertices.size() == TunnelMeshVerticesPerSegment && cuOre && cuColour,
          "natural cave walls expose ore discs through sampleAt colours at modulated vertices");
  }

  // A streamed cache's own natural nodes render through the overload, never through the store-only overload.
  CaveFeature nearFeature;
  bool gotFeature = false;
  const CaveFeatureKey baseKey = caveFeatureKeyAt(n, 5.0);
  for (int band = 0; band < 7 && !gotFeature; band++) {
    for (int dj = -6; dj <= 6 && !gotFeature; dj++) {
      for (int di = -6; di <= 6 && !gotFeature; di++) {
        CaveFeatureKey k = baseKey;
        k.i += di;
        k.j += dj;
        k.depthBand = band;
        CaveFeature f;
        if (caveFeatureInCell(world, k, f)) {
          nearFeature = f;
          gotFeature = true;
        }
      }
    }
  }
  check(gotFeature, "a natural feature is found near the good hit for the mesh stream check");
  if (gotFeature) {
    PlanetAnchor ff{ nearFeature.n.x, nearFeature.n.y, nearFeature.n.z, 0.0 };
    const double fg = world.groundHeight(ff);
    const PlanetAnchor streamViewer{ nearFeature.n.x, nearFeature.n.y, nearFeature.n.z, fg - nearFeature.depth };
    CaveStreamCache live;
    live.update(world, streamViewer);
    check(!live.empty(), "the natural feature streams into the cave cache");
    const uint64_t streamChart = world.chartOf(PlanetAnchor{ nearFeature.n.x, nearFeature.n.y, nearFeature.n.z, 0.0 }).id;
    TunnelMesh streamMesh, storeOnlyMesh;
    buildTunnelMesh(world, empty, live.nodes(), streamChart, streamMesh);
    buildTunnelMesh(world, empty, streamChart, storeOnlyMesh);
    bool streamWithin = true;
    int streamModulated = 0;
    for (const TunnelMeshVertex& v : streamMesh.vertices) {
      bool within = false, plain = false;
      for (const TunnelMeshNode& nc : streamMesh.nodeCenters) {
        const double dx = v.x - nc.x, dy = v.y - nc.height, dz = v.z - nc.z;
        const double d = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (d >= 0.70 * nc.radius - 1e-6 && d <= 1.30 * nc.radius + 1e-6) within = true;
        if (std::fabs(d - nc.radius) <= 1e-6) plain = true;
      }
      if (!within) streamWithin = false;
      if (within && !plain) streamModulated++;
    }
    check(streamWithin && streamModulated > 0,
          "streamed natural cave rings are strata-modulated rather than plain circular pipes");
    check(streamMesh.nodes > 0 && streamMesh.segments > 0 && !streamMesh.vertices.empty() &&
              streamMesh.vertices.size() <= MaxTunnelMeshVertices,
          "streamed natural cave nodes render triangles through the natural-node mesh overload");
    check(storeOnlyMesh.nodes == 0 && storeOnlyMesh.vertices.empty(),
          "the same streamed natural caves render nothing through the store-only mesh overload");
    check(streamMesh.signature == tunnelMeshSignature(world, empty, live.nodes(), streamChart) &&
              empty.excavationCount() == 0,
          "streamed natural cave mesh signatures stay outside EditStore");
  }
}

void testCaveChamberCaveIns() {
  using namespace sandbox;
  AnalyticAdapter world(0);
  const Probe p = findGoodHit(world);
  check(p.hit.hit, "ray hit for the natural cave-in check");
  if (!p.hit.hit) return;
  const D3 n = normalized(d3FromAnchor(p.hit.anchor));
  PlanetAnchor flat = p.hit.anchor;
  flat.height = 0.0;
  const double surface = world.groundHeight(flat);
  const PlanetAnchor anchor{ n.x, n.y, n.z, surface - 1.5 };
  const ChartFrame chart = world.chartOf(anchor);
  const LocalPoint local = world.toLocal(anchor);

  // A near-surface 2.0 m natural chamber has no roof cover and no beam: it caves in and is stored.
  ExcavationRecord wide = syntheticNaturalNode(world, chart, local.x, local.z, surface - 1.5, 1.5, 2.0, 0);
  EditStore store;
  check(isNaturalCaveId(wide.id), "a generated natural node id is marked cache-only");
  check(!isNaturalNodeSupported(world, store, wide), "a wide near-surface natural chamber is unsupported");
  NaturalCaveInResult in = caveInNaturalNode(world, store, wide);
  check(in.applied && in.newlyStored && !in.supported && in.widened && in.nodeId != 0 && !isNaturalCaveId(in.nodeId),
        "an unsupported wide natural chamber caves in and is adopted as a real store node");
  check(near(in.ceilingRaise, CaveInCeilingRaise, 1e-12), "the natural cave-in raises the ceiling by the existing step");
  check(in.rubble == 4 && in.rubble == TunnelShards && in.rubbleEdits.size() == 4,
        "the natural cave-in drops four loose shard records");
  double rubbleVolume = 0.0;
  bool rubbleOk = true;
  for (const BulkEdit& e : in.rubbleEdits) {
    rubbleVolume += e.amount;
    if (e.material != Material::StoneShard || !near(e.amount, TunnelShardVolume, 1e-12) || !e.loose ||
        e.kind != EditKind::Deposited || e.anchor.height > in.node.height) {
      rubbleOk = false;
    }
  }
  check(near(rubbleVolume, TunnelDigVolume, 1e-9) && rubbleOk,
        "natural cave-in rubble is 4 x 0.0625 m3 loose StoneShard on the floor, conserving 0.25 m3");
  check(store.tunnelNodes(world).size() == 1 && store.bulkCount() == 4 && store.supportBeamCount() == 0,
        "only the caved-in natural chamber and its rubble enter EditStore");
  const ExcavationRecord* stored = store.findTunnelNodeById(in.nodeId);
  check(stored != nullptr && stored->radius == 2.0 && near(stored->collapse, CaveInCeilingRaise, 1e-12) &&
            near(stored->height, anchor.height, 1e-12) && stored->kind == static_cast<uint8_t>(ExcavationKind::Tunnel),
        "the adopted tunnel record keeps its radius, height and raised collapse");
  check(near(in.node.collapse, CaveInCeilingRaise, 1e-12) && in.node.id == in.nodeId,
        "the cave-in result reports the stored record after collapse");

  // A second collapse at the same natural anchor updates that stored node instead of duplicating it. The existing
  // rubble positions are already occupied, so addBulk rejects duplicate shards and no extra volume is stacked.
  NaturalCaveInResult again = caveInNaturalNode(world, store, wide);
  check(again.applied && !again.newlyStored && again.nodeId == in.nodeId && again.rubble == 0 &&
            store.tunnelNodes(world).size() == 1 && store.bulkCount() == 4,
        "a second natural cave-in at the same anchor updates the adopted node without stacking duplicate rubble");
  const ExcavationRecord* twice = store.findTunnelNodeById(in.nodeId);
  check(twice != nullptr && near(twice->collapse, 2.0 * CaveInCeilingRaise, 1e-12),
        "repeat natural cave-ins raise the ceiling up to the existing cap");

  // A timber beam within support reach stabilizes the same chamber: no new store or rubble writes.
  SupportBeam post;
  post.radius = 0.08;
  post.a = PlanetAnchor{ anchor.nx, anchor.ny, anchor.nz, anchor.height - wide.radius };
  post.b = PlanetAnchor{ anchor.nx, anchor.ny, anchor.nz, anchor.height + wide.radius + twice->collapse };
  check(store.addSupportBeam(world, post), "a timber beam supports the natural chamber check");
  const uint32_t revBefore = store.revision();
  const std::size_t bulkBefore = store.bulkCount();
  NaturalCaveInResult held = caveInNaturalNode(world, store, *twice);
  check(!held.applied && !held.newlyStored && held.supported && held.widened &&
            store.revision() == revBefore && store.bulkCount() == bulkBefore && store.tunnelNodes(world).size() == 1,
        "a supported natural chamber does not cave in or write anything to the store");

  // A narrow natural fissure/conduit (radius <= 1.25 m) is self-supporting even near the surface.
  const PlanetAnchor bBase = offsetGround(world, p.hit.anchor, 8.0, 0.0);
  PlanetAnchor bFlat = bBase;
  bFlat.height = 0.0;
  const double surfaceB = world.groundHeight(bFlat);
  const ChartFrame chartB = world.chartOf(PlanetAnchor{ bFlat.nx, bFlat.ny, bFlat.nz, surfaceB - 1.5 });
  const LocalPoint localB = world.toLocal(PlanetAnchor{ bFlat.nx, bFlat.ny, bFlat.nz, surfaceB - 1.5 });
  ExcavationRecord narrow = syntheticNaturalNode(world, chartB, localB.x, localB.z, surfaceB - 1.5, 1.5, 1.25, 2);
  EditStore untouched;
  NaturalCaveInResult narrowResult = caveInNaturalNode(world, untouched, narrow);
  check(!narrowResult.applied && !narrowResult.newlyStored && narrowResult.supported && !narrowResult.widened &&
            untouched.excavationCount() == 0 && untouched.bulkCount() == 0 && untouched.revision() == 0,
        "a narrow natural passage is self-supporting and stays cache-only");

  // A wide chamber deep in rock is held by intact rock cover and stays cache-only.
  ExcavationRecord deep = syntheticNaturalNode(world, chartB, localB.x, localB.z, surfaceB - 20.0, 20.0, 2.5, 3);
  NaturalCaveInResult deepResult = caveInNaturalNode(world, untouched, deep);
  check(!deepResult.applied && !deepResult.newlyStored && deepResult.supported && deepResult.widened &&
            untouched.excavationCount() == 0 && untouched.bulkCount() == 0 && untouched.revision() == 0,
        "a wide natural chamber deep in rock is supported by intact cover and stays cache-only");

  // A beam within 2.0 m holds a near-surface wide chamber without storing the chamber.
  EditStore beamOnly;
  SupportBeam guard;
  guard.radius = 0.08;
  guard.a = PlanetAnchor{ bFlat.nx, bFlat.ny, bFlat.nz, surfaceB - 1.5 - 2.0 };
  guard.b = PlanetAnchor{ bFlat.nx, bFlat.ny, bFlat.nz, surfaceB - 1.5 + 2.0 };
  check(beamOnly.addSupportBeam(world, guard), "the guard beam is stored");
  const uint32_t beamRev = beamOnly.revision();
  ExcavationRecord aroundBeam = syntheticNaturalNode(world, chartB, localB.x, localB.z, surfaceB - 1.5, 1.5, 2.0, 4);
  NaturalCaveInResult guarded = caveInNaturalNode(world, beamOnly, aroundBeam);
  check(!guarded.applied && !guarded.newlyStored && guarded.supported && beamOnly.tunnelNodes(world).empty() &&
            beamOnly.bulkCount() == 0 && beamOnly.revision() == beamRev,
        "a beam-supported natural chamber is not stored and does not write rubble");
  check(isNaturalNodeSupported(world, beamOnly, aroundBeam), "isNaturalNodeSupported agrees with the beam rule");
  check(!isNaturalNodeSupported(world, untouched, aroundBeam), "isNaturalNodeSupported agrees with rock cover");

  // The saved TUNN and BULK sections carry the caved-in chamber and its four loose 0.0625 m3 shards.
  const std::string path = "sandbox_cave_in_test.bin";
  std::string err;
  check(saveSandboxFile(path, world, store, &err), "the caved-in natural chamber saves through the existing file");
  EditStore loaded;
  SandboxSaveStats stats;
  err.clear();
  check(loadSandboxFile(path, world, loaded, &stats, &err), "the caved-in natural chamber file loads");
  check(stats.tunnels == 1 && stats.bulk == 4 && loaded.tunnelNodes(world).size() == 1 && loaded.bulkCount() == 4,
        "the loaded file keeps the adopted chamber and all rubble records");
  const ExcavationRecord* loadedNode = loaded.findTunnelNodeNear(world, anchor, 0.001);
  check(loadedNode != nullptr && loadedNode->radius == 2.0 && near(loadedNode->collapse, 2.0 * CaveInCeilingRaise, 1e-12),
        "the loaded tunnel node keeps the natural chamber radius and collapse");
  bool loadedRubble = true;
  uint32_t looseCount = 0;
  for (const BulkEdit& e : loaded.bulkRecords(world)) {
    if (e.loose) {
      looseCount++;
      if (e.material != Material::StoneShard || !near(e.amount, TunnelShardVolume, 1e-12)) loadedRubble = false;
    }
  }
  check(looseCount == 4 && loadedRubble, "every loaded natural cave-in pile is a loose 0.0625 m3 StoneShard");
  std::remove(path.c_str());

  // The cache wrapper applies the same rule to a streamed node (a narrow one stays cache-only) and rejects unknown ids.
  RadiusWorld radiusWorld(600000.0, 0);
  CaveFeature any;
  bool got = false;
  for (int dj = -2; dj <= 2 && !got; dj++) {
    for (int di = -2; di <= 2 && !got; di++) {
      for (int band = 0; band < 4 && !got; band++) {
        CaveFeature f;
        if (caveFeatureInCell(radiusWorld, CaveFeatureKey{ 0, static_cast<int>(CaveFeatureKey{}.i) + 8190 + di, 8190 + dj, band }, f) &&
            f.type != CavePassageType::Chamber) {
          any = f;
          got = true;
        }
      }
    }
  }
  if (got) {
    CaveStreamCache cache;
    cache.update(radiusWorld, PlanetAnchor{ any.n.x, any.n.y, any.n.z, -any.depth });
    if (!cache.empty()) {
      const ExcavationRecord& first = cache.nodes().front();
      EditStore cacheStore;
      NaturalCaveInResult wrapper = caveInCaveNode(radiusWorld, cacheStore, cache, first.id);
      const bool narrowNode = first.radius <= SelfSupportRadius;
      check(narrowNode ? (!wrapper.applied && wrapper.supported && cacheStore.excavationCount() == 0 &&
                          cacheStore.bulkCount() == 0 && cacheStore.revision() == 0)
                       : true,
            "caveInCaveNode keeps a supported streamed node out of EditStore");
      NaturalCaveInResult missing = caveInCaveNode(radiusWorld, cacheStore, cache, 0xdeadbeefull);
      check(!missing.applied && !missing.newlyStored && cacheStore.excavationCount() == 0,
            "caveInCaveNode ignores unknown natural node ids");
    }
  }
}

void testCaveWaterPools() {
  using namespace sandbox;
  RadiusWorld world(600000.0, 0);
  const D3 dir = normalized(D3{ 0.9, 0.35, -0.25 });
  const CaveWaterRegion r1 = caveWaterRegionAt(world, dir);
  const CaveWaterRegion r1b = caveWaterRegionAt(world, dir);
  const double ground = world.groundHeight(PlanetAnchor{ dir.x, dir.y, dir.z, 0.0 });
  const double span = CaveMaxDepth - CaveMinDepth;
  const double minDepth = CaveMinDepth + span * 0.04;
  const double maxDepth = CaveMinDepth + span * CaveWaterMaxDepthRatio;
  check(r1.key == r1b.key && r1.waterHeight == r1b.waterHeight && std::isfinite(r1.waterHeight),
        "a cave water region has one deterministic waterHeight");
  check(near(r1.center.x * r1.center.x + r1.center.y * r1.center.y + r1.center.z * r1.center.z, 1.0, 1e-9),
        "the water region centre is a unit direction");
  check(r1.waterHeight <= ground - minDepth + 1e-9 && r1.waterHeight >= ground - maxDepth - 1e-9 &&
            r1.waterHeight < 0.0 && ground == 0.0,
        "perched waterHeight sits below ground and sea level inside the aquifer depth range");
  check(near(caveWaterHeightAt(world, dir), r1.waterHeight, 1e-12), "caveWaterHeightAt returns the region waterHeight");

  // Nearby directions in one angular region share its waterHeight; separate regions have independent values.
  bool sameRegionSame = true;
  int testedSame = 0;
  for (int f = 0; f < 6; f++) {
    for (int i = 0; i < 6 && testedSame < 12; i++) {
      const double u = -0.5 + 0.3 * i;
      const double v = 0.15;
      D3 center;
      switch (f) {
        case 0: center = normalized(D3{ 1.0, u, v }); break;
        case 1: center = normalized(D3{ -1.0, u, v }); break;
        case 2: center = normalized(D3{ u, 1.0, v }); break;
        case 3: center = normalized(D3{ u, -1.0, v }); break;
        case 4: center = normalized(D3{ u, v, 1.0 }); break;
        default: center = normalized(D3{ u, v, -1.0 }); break;
      }
      const double w0 = caveWaterHeightAt(world, center);
      const double w1 = caveWaterHeightAt(world, normalized(D3{ center.x * 1.00003, center.y * 1.00003, center.z * 1.00003 }));
      if (!near(w0, w1, 1e-12)) sameRegionSame = false;
      testedSame++;
    }
  }
  check(sameRegionSame, "directions inside one angular water region share the same waterHeight");

  std::vector<CaveWaterRegionKey> keys;
  std::vector<double> heights;
  bool rangeOk = true;
  for (int f = 0; f < 6; f++) {
    for (int i = 0; i < 9; i++) {
      for (int j = 0; j < 3; j++) {
        const double u = -0.7 + 0.17 * i;
        const double v = -0.4 + 0.35 * j;
        D3 d;
        switch (f) {
          case 0: d = normalized(D3{ 1.0, u, v }); break;
          case 1: d = normalized(D3{ -1.0, u, v }); break;
          case 2: d = normalized(D3{ u, 1.0, v }); break;
          case 3: d = normalized(D3{ u, -1.0, v }); break;
          case 4: d = normalized(D3{ u, v, 1.0 }); break;
          default: d = normalized(D3{ u, v, -1.0 }); break;
        }
        const CaveWaterRegion r = caveWaterRegionAt(world, d);
        if (r.waterHeight > ground - minDepth + 1e-9 || r.waterHeight < ground - maxDepth - 1e-9 || !(r.waterHeight < 0.0))
          rangeOk = false;
        if (std::find(keys.begin(), keys.end(), r.key) == keys.end()) {
          keys.push_back(r.key);
          heights.push_back(r.waterHeight);
        }
      }
    }
  }
  std::size_t distinctHeights = 0;
  for (std::size_t i = 0; i < heights.size(); i++) {
    bool first = true;
    for (std::size_t j = 0; j < i; j++)
      if (near(heights[j], heights[i], 1e-12)) first = false;
    if (first) distinctHeights++;
  }
  check(keys.size() > 4 && distinctHeights > 1 && rangeOk,
        "separate angular water regions hold independent waterHeight values without touching sea level");

  // Dry / partial / flooded states from the node floor and ceiling against the region plane.
  ExcavationRecord node;
  node.kind = static_cast<uint8_t>(ExcavationKind::Tunnel);
  node.radius = 1.5;
  node.collapse = 0.0;
  const double w = r1.waterHeight;
  node.height = w + node.radius;  // floor exactly at the water plane
  check(caveFloodState(node, w) == CaveFloodState::Dry, "a cave node whose floor is at the water table is dry");
  node.height = w + node.radius + 0.5;
  check(caveFloodState(node, w) == CaveFloodState::Dry, "a cave node above the region water table is dry");
  node.height = w;
  check(caveFloodState(node, w) == CaveFloodState::Partial,
        "a cave node whose floor dips below the water plane floods partially");
  node.height = w - node.radius - 0.5;
  check(caveFloodState(node, w) == CaveFloodState::Flooded, "a cave node wholly below the water plane is flooded");
  node.height = w - 2.0;
  node.collapse = 1.0;  // floor w-3.5, ceiling w-2+1.5+1 = w+0.5
  check(caveFloodState(node, w) == CaveFloodState::Partial,
        "a collapsed ceiling above the water plane still leaves a partially flooded cave node");
  node.height = w - node.radius - 0.5;
  node.collapse = 0.5;  // ceiling exactly at the water plane
  check(caveFloodState(node, w) == CaveFloodState::Flooded, "a ceiling at or below the water plane counts as flooded");

  // Streamed cache flood counts follow the same per-region water plane and leave the surface height untouched.
  CaveFeature deepFeature;
  bool gotDeep = false;
  for (int band = static_cast<int>(CaveDepthBands) - 1; band >= 0 && !gotDeep; band--) {
    for (int dj = -6; dj <= 6 && !gotDeep; dj++) {
      for (int di = -6; di <= 6 && !gotDeep; di++) {
        CaveFeatureKey key{ 0, 8190 + di, 8190 + dj, band };
        CaveFeature f;
        if (!caveFeatureInCell(world, key, f)) continue;
        if (f.type == CavePassageType::Chamber) continue;
        const double wh = caveWaterHeightAt(world, f.n);
        if (f.depth > -wh + 6.0) {
          deepFeature = f;
          gotDeep = true;
        }
      }
    }
  }
  check(gotDeep, "a deep natural feature below its region water table is found");
  if (gotDeep) {
    const PlanetAnchor flatViewer{ deepFeature.n.x, deepFeature.n.y, deepFeature.n.z, 0.0 };
    const double viewerGround = world.groundHeight(flatViewer);
    const PlanetAnchor viewer{ deepFeature.n.x, deepFeature.n.y, deepFeature.n.z, viewerGround - deepFeature.depth };
    const double groundBefore = world.groundHeight(flatViewer);
    CaveStreamCache cache;
    cache.update(world, viewer);
    uint32_t recomputedFlooded = 0;
    bool regionMatches = true;
    std::vector<CaveWaterRegionKey> touched;
    for (const ExcavationRecord& c : cache.nodes()) {
      const double wh = caveWaterHeightAt(world, normalized(D3{ c.nx, c.ny, c.nz }));
      if (caveFloodState(c, wh) != CaveFloodState::Dry) recomputedFlooded++;
      const CaveWaterRegionKey key = caveWaterRegionKeyAt(normalized(D3{ c.nx, c.ny, c.nz }));
      const bool whOk = wh < 0.0 && near(wh, caveWaterHeightAt(world, normalized(D3{ c.nx, c.ny, c.nz })), 1e-12);
      if (!whOk) regionMatches = false;
      if (std::find(touched.begin(), touched.end(), key) == touched.end()) touched.push_back(key);
    }
    const double groundAfter = world.groundHeight(flatViewer);
    check(regionMatches && cache.stats().floodedNodes == recomputedFlooded && cache.stats().floodedNodes > 0,
          "streamed nodes below their independent region waterHeight flood and are counted");
    check(cache.waterRegions().size() == touched.size() && cache.stats().waterRegions == cache.waterRegions().size(),
          "the cache reports one water region per distinct angular region it touched");
    bool uniqueRegions = true;
    for (std::size_t i = 0; i < cache.waterRegions().size(); i++) {
      const CaveWaterRegion& r = cache.waterRegions()[i];
      if (!std::isfinite(r.waterHeight) || !(r.waterHeight < 0.0)) uniqueRegions = false;
      for (std::size_t j = i + 1; j < cache.waterRegions().size(); j++)
        if (cache.waterRegions()[j].key == r.key) uniqueRegions = false;
    }
    check(uniqueRegions, "each reported water region carries its own finite perched waterHeight");
    check(groundBefore == groundAfter && groundAfter == 0.0,
          "cave water tables never alter the surface grid or sea level");
  }
}

void testCaveMouthPortals() {
  using namespace sandbox;
  check(caveMouthPinchRadius(1.5, 0.0) == CaveMouthMinRadius, "the mouth pinch clamps to the 0.25 m minimum at zero depth");
  check(near(caveMouthPinchRadius(1.5, 1.5), 0.75, 1e-12), "the mouth pinch scales the radius linearly under 3.0 m");
  check(caveMouthPinchRadius(1.5, 2.999) < 1.5 && caveMouthPinchRadius(1.5, 2.999) > 0.75,
        "the mouth pinch is still active just above the 3.0 m threshold");
  check(caveMouthPinchRadius(1.5, 3.0) == 1.5 && caveMouthPinchRadius(1.5, 20.0) == 1.5,
        "cave bores at or below 3.0 m depth are unpinched");
  check(caveMouthPinchRadius(0.20, 1.0) == 0.20, "the mouth pinch never enlarges or shrinks below a narrower raw radius");

  AnalyticAdapter world(0);
  const Probe p = findGoodHit(world);
  check(p.hit.hit, "ray hit for the natural cave mouth portal check");
  if (!p.hit.hit) return;
  const D3 n = normalized(d3FromAnchor(p.hit.anchor));
  PlanetAnchor flat = p.hit.anchor;
  flat.height = 0.0;
  const double surface = world.groundHeight(flat);
  double cx[3] = {}, cz[3] = {};
  world.axesAt(p.hit.anchor, cx, cz);

  // Find a shallow generated mouth feature near the test direction, deep enough inside to pass the 3.0 m pinch.
  CaveFeature mouth;
  bool found = false;
  const CaveFeatureKey baseKey = caveFeatureKeyAt(n, 1.0);
  for (int dj = -100; dj <= 100 && !found; dj++) {
    for (int di = -100; di <= 100 && !found; di++) {
      CaveFeatureKey k = baseKey;
      k.i += di;
      k.j += dj;
      k.depthBand = 0;
      CaveFeature f;
      if (!caveFeatureInCell(world, k, f)) continue;
      if (f.hasMouth && f.depth > 2.0 && f.type != CavePassageType::Chamber) {
        mouth = f;
        found = true;
      }
    }
  }
  check(found, "a shallow generated cave feature with a mouth is found");
  if (!found) return;
  check(mouth.depth > CaveMouthShallowDepth && mouth.depth < CaveMouthPinchDepth && mouth.hasMouth,
        "the generated mouth anchor sits under 3.0 m with a rising ramp");

  PlanetAnchor mFlat{ mouth.n.x, mouth.n.y, mouth.n.z, 0.0 };
  const double mGround = world.groundHeight(mFlat);
  const PlanetAnchor viewer{ mouth.n.x, mouth.n.y, mouth.n.z, mGround - mouth.depth };
  CaveStreamCache cache;
  cache.update(world, viewer);
  check(!cache.empty(), "the generated mouth feature streams into the active cave cache");
  const ExcavationRecord* mouthNode = nullptr;
  bool deepNode = false;
  bool pinchOk = true;
  uint32_t shallowNodes = 0;
  for (const ExcavationRecord& c : cache.nodes()) {
    if (c.depth < CaveMouthPinchDepth) {
      shallowNodes++;
      const double limit = std::max(CaveMouthMinRadius, 1.80 * c.depth / CaveMouthPinchDepth);
      if (c.radius > limit + 1e-9 || c.radius < CaveMouthMinRadius - 1e-9) pinchOk = false;
      if (std::fabs(c.radius - CaveMouthMinRadius) < 1e-12 && c.depth <= CaveMouthShallowDepth + 1e-6) {
        if (mouthNode == nullptr || c.depth < mouthNode->depth) mouthNode = &c;
      }
    } else {
      deepNode = true;
    }
  }
  const ExcavationRecord* shallowest = nullptr;
  for (const ExcavationRecord& c : cache.nodes()) {
    if (shallowest == nullptr || c.depth < shallowest->depth) shallowest = &c;
  }
  check(shallowest != nullptr && shallowest->radius == CaveMouthMinRadius && shallowest->depth < 0.5,
        "the shallowest natural mouth node is pinched to the 0.25 m mouth radius");
  check(shallowNodes > 0 && deepNode && pinchOk,
        "every natural cave node under 3.0 m honours the pinch rule while deeper nodes stay unpinched");
  if (shallowest == nullptr) return;
  mouthNode = shallowest;

  EditStore store;
  PortalMask caveMask, overloadMask;
  const std::size_t caveCells = buildCavePortalMask(world, store, cache, caveMask);
  const std::size_t overloadCells = buildPortalMask(world, store, cache.nodes(), overloadMask);
  check(caveCells > 0 && caveCells == overloadCells && caveCells == caveMask.count(),
        "a generated cave mouth marks portal cells through the existing PortalMask");
  bool sameCells = caveMask.count() == overloadMask.count();
  for (const PortalCell& c : caveMask.cells())
    if (!overloadMask.test(c.chart, c.x, c.z)) sameCells = false;
  check(sameCells, "both natural portal mask entry points mark identical doors");

  bool ownersShallow = true, cellsInside = true;
  std::size_t ownedNatural = 0;
  for (const ExcavationRecord& c : cache.nodes()) {
    const std::vector<PortalCell>* owned = caveMask.cellsOwnedBy(c.id);
    if (owned == nullptr) continue;
    ownedNatural += owned->size();
    if (c.depth >= CaveMouthPinchDepth || c.radius + 1e-9 < c.depth) ownersShallow = false;
    const LocalPoint nl = world.toLocal(PlanetAnchor{ c.nx, c.ny, c.nz, c.height });
    const ChartFrame nc = world.chartOf(PlanetAnchor{ c.nx, c.ny, c.nz, c.height });
    for (const PortalCell& pc : *owned) {
      if (pc.chart != nc.id) cellsInside = false;
      const double mx = (static_cast<double>(pc.x) + 0.5) * PortalCellSize;
      const double mz = (static_cast<double>(pc.z) + 0.5) * PortalCellSize;
      if (std::hypot(mx - nl.x, mz - nl.z) > c.radius + 1e-9) cellsInside = false;
    }
  }
  check(ownersShallow && caveMask.trackedNodes() > 0 && ownedNatural == caveMask.count(),
        "only shallow pinched natural cave mouth nodes own portal cells");
  check(cellsInside, "natural cave portal cells stay inside their pinched mouth radius");

  // Compare with the same shallow node widened artificially to 1.0 m: the pinch keeps the mouth opening small.
  const std::vector<PortalCell>* mouthCells = caveMask.cellsOwnedBy(mouthNode->id);
  ExcavationRecord unpinched = *mouthNode;
  unpinched.radius = 1.0;
  const std::vector<PortalCell> wideList = portalCellsForNodeList(world, store, unpinched);
  check(mouthCells != nullptr && !mouthCells->empty() && wideList.size() > mouthCells->size(),
        "the depth-under-3.0 m pinch shrinks the generated mouth doorway versus an unpinched radius");

  // Incremental natural-node update: refresh keeps cells, a non-tunnel record releases only its own cells.
  PortalMask incMask = caveMask;
  const PortalChange refresh = updatePortalCellsForNode(world, store, *mouthNode, incMask);
  check(refresh.present && refresh.added == 0 && refresh.removed == 0 && mouthCells != nullptr &&
            refresh.kept == mouthCells->size() && incMask.count() == caveMask.count(),
        "refreshing an unchanged natural mouth node keeps its portal cells");
  PortalMask releaseMask = caveMask;
  const std::size_t countBefore = releaseMask.count();
  ExcavationRecord gone = *mouthNode;
  gone.kind = static_cast<uint8_t>(ExcavationKind::Shaft);
  const PortalChange released = updatePortalCellsForNode(world, store, gone, releaseMask);
  const std::size_t ownedCount = mouthCells != nullptr ? mouthCells->size() : 0;
  check(!released.present && released.removed == ownedCount && released.added == 0 &&
            releaseMask.count() == countBefore - ownedCount && releaseMask.cellsOwnedBy(mouthNode->id) == nullptr,
        "releasing a natural mouth node clears only its own portal cells");

  // Store-only mask ignores natural caves; adding a real player mouth to the store combines both masks.
  PortalMask storeOnly;
  check(buildPortalMask(world, store, storeOnly) == 0 && storeOnly.empty(),
        "generated cave mouths never appear in the store-only portal mask");
  check(store.excavationCount() == 0 && store.revision() == 0 && store.bulkCount() == 0,
        "building cave mouth portal masks leaves EditStore untouched");
  const TunnelDigResult playerMouth = mineTunnel(world, store, PlanetAnchor{ n.x, n.y, n.z, surface }, cx);
  check(playerMouth.ok, "a real player drift mouth is stored alongside the generated cave mouths");
  PortalMask combined;
  const std::size_t combinedCells = buildPortalMask(world, store, cache.nodes(), combined);
  bool combinedHasCave = true, combinedHasStore = true;
  if (mouthCells != nullptr) {
    for (const PortalCell& c : *mouthCells)
      if (!combined.test(c.chart, c.x, c.z)) combinedHasCave = false;
  }
  const std::vector<PortalCell>* playerCells = combined.cellsOwnedBy(playerMouth.nodeId);
  if (playerCells == nullptr) combinedHasStore = false;
  check(combinedCells >= caveCells && combined.trackedNodes() >= 2 && combinedHasCave && combinedHasStore,
        "the combined portal mask keeps both generated cave mouths and store tunnel mouths");
}

sandbox::PlanetAnchor gridAnchor(double y, double z, double height = 0.0) {
  return makeAnchor(1.0, y, z, height);
}

sandbox::PlanetAnchor gridNodeAnchor(const sandbox::GridNode& node) {
  return sandbox::PlanetAnchor{ node.n.x, node.n.y, node.n.z, node.height };
}

double gridChordLength(const sandbox::WorldAdapter& world, const sandbox::PlanetAnchor& a,
                       const sandbox::PlanetAnchor& b) {
  double ax = 0, ay = 0, az = 0, bx = 0, by = 0, bz = 0;
  world.planetPoint(a, ax, ay, az);
  world.planetPoint(b, bx, by, bz);
  const double dx = ax - bx, dy = ay - by, dz = az - bz;
  return std::sqrt(dx * dx + dy * dy + dz * dz);
}

sandbox::GridNode gridNodeAt(const sandbox::PlanetAnchor& anchor, sandbox::GridNodeKind kind) {
  sandbox::GridNode node;
  node.kind = kind;
  node.n = sandbox::D3{ anchor.nx, anchor.ny, anchor.nz };
  node.height = anchor.height;
  return node;
}

double gridAreaForResistance(const sandbox::WorldAdapter& world, const sandbox::GridNode& a,
                             const sandbox::GridNode& b, sandbox::Conductor conductor, double ohms) {
  const double length = gridChordLength(world, gridNodeAnchor(a), gridNodeAnchor(b));
  return sandbox::conductorResistivityOhmMeters(conductor) * length / ohms;
}

bool addGridWireWithArea(sandbox::PowerGrid& grid, uint64_t a, uint64_t b, sandbox::Conductor conductor,
                         double area, double maxAmps, uint64_t* outId = nullptr, bool insulated = false,
                         sandbox::Polarity polarity = sandbox::Polarity::Neutral) {
  const sandbox::GridNode* na = grid.findNode(a);
  if (na == nullptr) return false;
  sandbox::GridWire wire;
  wire.body = na->body;
  wire.a = a;
  wire.b = b;
  wire.conductor = conductor;
  wire.crossSectionM2 = area;
  wire.maxCurrentAmps = maxAmps;
  wire.insulated = insulated;
  wire.polarity = polarity;
  if (!grid.addWire(wire)) return false;
  if (outId != nullptr) *outId = wire.id;
  return true;
}

void testPowerGridSeriesParallel() {
  using namespace sandbox;
  RadiusWorld world(120000.0, 0);
  std::string err;
  PowerGrid grid;

  GridNode source = gridNodeAt(gridAnchor(0.0, 0.0), GridNodeKind::VoltageSource);
  source.volts = 100.0;
  GridNode loadA = gridNodeAt(gridAnchor(0.003, 0.0), GridNodeKind::Load);
  loadA.resistanceOhms = 12.0;
  loadA.maxCurrentAmps = 1000.0;
  GridNode loadB = gridNodeAt(gridAnchor(0.003, 0.003), GridNodeKind::Load);
  loadB.resistanceOhms = 8.0;
  loadB.maxCurrentAmps = 1000.0;
  check(grid.addNode(source, &err) && grid.addNode(loadA, &err) && grid.addNode(loadB, &err),
        "power grid adds a source and two loads");
  if (source.id == 0 || loadA.id == 0 || loadB.id == 0) return;

  const double area1 = gridAreaForResistance(world, *grid.findNode(source.id), *grid.findNode(loadA.id),
                                             Conductor::Copper, 2.0);
  const double area2 = gridAreaForResistance(world, *grid.findNode(loadA.id), *grid.findNode(loadB.id),
                                             Conductor::Copper, 4.0);
  uint64_t w1 = 0, w2 = 0;
  check(addGridWireWithArea(grid, source.id, loadA.id, Conductor::Copper, area1, 1000.0, &w1) &&
            addGridWireWithArea(grid, loadA.id, loadB.id, Conductor::Copper, area2, 1000.0, &w2),
        "power grid adds wires with target resistances for a series-parallel network");
  if (w1 == 0 || w2 == 0) return;

  check(grid.ensureSolved(world, &err), "the series-parallel network solves");
  const GridNodeResult* rs = grid.nodeResult(source.id);
  const GridNodeResult* ra = grid.nodeResult(loadA.id);
  const GridNodeResult* rb = grid.nodeResult(loadB.id);
  const GridWireResult* rw1 = grid.wireResult(w1);
  const GridWireResult* rw2 = grid.wireResult(w2);
  check(rs != nullptr && ra != nullptr && rb != nullptr && rw1 != nullptr && rw2 != nullptr,
        "the series-parallel solve returns every node and wire result");
  if (rs == nullptr || ra == nullptr || rb == nullptr || rw1 == nullptr || rw2 == nullptr) return;

  check(near(rs->voltageVolts, 100.0) && near(rs->currentAmps, 12.5) && near(rs->heatWatts, 0.0),
        "an ideal source holds 100 V and delivers the total 12.5 A");
  check(near(ra->voltageVolts, 75.0) && near(ra->currentAmps, 6.25) && near(ra->heatWatts, 468.75),
        "the parallel load at A sees 75 V, draws 6.25 A and heats at 468.75 W");
  check(near(rb->voltageVolts, 50.0) && near(rb->currentAmps, 6.25) && near(rb->heatWatts, 312.5),
        "the second parallel branch sees 50 V across load B and draws 6.25 A");
  check(near(rw1->resistanceOhms, 2.0) && near(rw1->currentAmps, 12.5) && near(rw1->voltageDropVolts, 25.0) &&
            near(rw1->heatWatts, 312.5),
        "the 2 ohm series wire carries 12.5 A with a 25 V drop and 312.5 W of heat");
  check(near(rw2->resistanceOhms, 4.0) && near(rw2->currentAmps, 6.25) && near(rw2->voltageDropVolts, 25.0) &&
            near(rw2->heatWatts, 156.25),
        "the 4 ohm branch wire carries 6.25 A with a 25 V drop and 156.25 W of heat");
  check(near(rw1->currentAmps, ra->currentAmps + rw2->currentAmps, 1e-9),
        "Kirchhoff current law holds at the parallel junction A");
  check(near(rw1->heatWatts + rw2->heatWatts + ra->heatWatts + rb->heatWatts, rs->voltageVolts * rs->currentAmps,
             1e-6),
        "Joule heating of every wire and load equals the source power");

  // A non-ideal source with 1 ohm internal resistance adds to the same 8 ohm external network: 9 ohm total.
  check(grid.setSource(source.id, 100.0, 1.0, 0.0, &err) && grid.dirty() && !grid.solved(),
        "changing source internal resistance marks the grid dirty");
  check(grid.ensureSolved(world, &err), "the network with source internal resistance solves");
  rs = grid.nodeResult(source.id);
  ra = grid.nodeResult(loadA.id);
  rb = grid.nodeResult(loadB.id);
  rw1 = grid.wireResult(w1);
  rw2 = grid.wireResult(w2);
  const double totalCurrent = 100.0 / 9.0;
  double totalHeat = 0.0;
  if (rs != nullptr && ra != nullptr && rb != nullptr && rw1 != nullptr && rw2 != nullptr) {
    totalHeat = rs->heatWatts + ra->heatWatts + rb->heatWatts + rw1->heatWatts + rw2->heatWatts;
    check(near(rs->voltageVolts, 100.0 - totalCurrent) && near(rs->currentAmps, totalCurrent) &&
              near(rs->heatWatts, totalCurrent * totalCurrent),
          "the non-ideal source terminal sags to EMF - I*Rint and sheds I^2*Rint heat");
    check(near(ra->voltageVolts, 6.0 * totalCurrent, 1e-9) && near(rb->voltageVolts, 4.0 * totalCurrent, 1e-9),
          "load voltages divide across the internal resistance and external series-parallel network");
    check(near(totalHeat, 100.0 * totalCurrent, 1e-6), "all Joule heat including source internal heat balances EMF power");
  } else {
    check(false, "the non-ideal source solve returns every result");
  }
}

void testPowerGridLongWire() {
  using namespace sandbox;
  RadiusWorld world(120000.0, 0);
  std::string err;
  PowerGrid grid;

  GridNode source = gridNodeAt(gridAnchor(0.0, 0.0), GridNodeKind::VoltageSource);
  source.volts = 240.0;
  GridNode load = gridNodeAt(gridAnchor(0.01, 0.0), GridNodeKind::Load);
  load.resistanceOhms = 100.0;
  load.maxCurrentAmps = 1000.0;
  check(grid.addNode(source, &err) && grid.addNode(load, &err), "long-wire source and load nodes are added");
  if (source.id == 0 || load.id == 0) return;
  const double area = 1e-6;
  uint64_t wireId = 0;
  check(addGridWireWithArea(grid, source.id, load.id, Conductor::Copper, area, 1000.0, &wireId),
        "a thin copper long wire is added");
  if (wireId == 0) return;
  check(grid.ensureSolved(world, &err), "the long-wire divider solves");
  const GridWireResult* wr = grid.wireResult(wireId);
  const GridNodeResult* rl = grid.nodeResult(load.id);
  const GridNodeResult* rs = grid.nodeResult(source.id);
  if (wr == nullptr || rl == nullptr || rs == nullptr) {
    check(false, "the long-wire solve returns source, load and wire results");
    return;
  }
  const PlanetAnchor a = gridNodeAnchor(*grid.findNode(source.id));
  const PlanetAnchor b = gridNodeAnchor(*grid.findNode(load.id));
  const double expectedLength = gridChordLength(world, a, b);
  const double dot = std::clamp(a.nx * b.nx + a.ny * b.ny + a.nz * b.nz, -1.0, 1.0);
  const double analyticChord = 2.0 * world.radius() * std::sin(0.5 * std::acos(dot));
  const double expectedResistance = conductorResistivityOhmMeters(Conductor::Copper) * expectedLength / area;
  const double expectedCurrent = 240.0 / (expectedResistance + 100.0);
  check(near(expectedLength, analyticChord, 1e-6) && near(wr->lengthMeters, expectedLength, 1e-9),
        "wire length is the chord between the two planet points at the adapter radius");
  check(near(wr->resistanceOhms, expectedResistance, 1e-9), "wire resistance follows rho * L / area");
  check(near(wr->currentAmps, expectedCurrent, 1e-9) && near(wr->voltageDropVolts, expectedCurrent * expectedResistance, 1e-7) &&
            near(wr->heatWatts, expectedCurrent * expectedCurrent * expectedResistance, 1e-6),
        "the long wire carries the divider current and reports its drop and Joule heat");
  check(near(rl->voltageVolts, expectedCurrent * 100.0) && near(rl->currentAmps, expectedCurrent) &&
            near(rs->currentAmps, expectedCurrent),
        "the load receives the divided voltage and both source and load share the loop current");
  check(wr->voltageDropVolts > 20.0, "the long thin wire has a significant voltage drop");

  Conductor mapped = Conductor::Copper;
  check(conductorForOre(OreType::Copper, mapped) && mapped == Conductor::Copper &&
            conductorForOre(OreType::Iron, mapped) && mapped == Conductor::Iron &&
            !conductorForOre(OreType::Tin, mapped) && !conductorForOre(OreType::None, mapped),
        "geology copper and iron ores map to the two grid conductors while tin is rejected");
  check(IronResistivityOhmMeters > CopperResistivityOhmMeters,
        "iron is more resistive than copper");
}

void testPowerGridTransformer() {
  using namespace sandbox;
  RadiusWorld world(120000.0, 0);
  std::string err;
  PowerGrid grid;

  GridNode source = gridNodeAt(gridAnchor(0.0, 0.0), GridNodeKind::VoltageSource);
  source.volts = 120.0;
  GridNode load = gridNodeAt(gridAnchor(0.01, 0.01), GridNodeKind::Load);
  load.resistanceOhms = 12.0;
  load.maxCurrentAmps = 100.0;
  check(grid.addNode(source, &err) && grid.addNode(load, &err), "transformer source and load nodes are added");
  if (source.id == 0 || load.id == 0) return;
  IdealTransformer transformer;
  transformer.primary = source.id;
  transformer.secondary = load.id;
  transformer.ratio = 0.1;
  check(grid.addTransformer(transformer, &err) && transformer.id != 0, "a 0.1 step-down ideal transformer is added");
  if (transformer.id == 0) return;
  check(grid.ensureSolved(world, &err), "the transformer-coupled network solves");

  const GridNodeResult* rs = grid.nodeResult(source.id);
  const GridNodeResult* rl = grid.nodeResult(load.id);
  check(rs != nullptr && rl != nullptr, "the transformer solve returns both winding terminal results");
  if (rs != nullptr && rl != nullptr) {
    check(near(rs->voltageVolts, 120.0) && near(rl->voltageVolts, 12.0),
          "the 0.1 transformer steps the 120 V primary down to 12 V on the secondary");
    check(near(rl->currentAmps, 1.0) && near(rl->heatWatts, 12.0),
          "the 12 ohm secondary load draws 1 A and heats at 12 W");
    check(near(rs->currentAmps, 0.1), "the primary draws 0.1 A for a 10:1 step-down");
    check(near(rs->voltageVolts * rs->currentAmps, rl->voltageVolts * rl->currentAmps, 1e-9) &&
              near(rs->voltageVolts * rs->currentAmps, rl->heatWatts, 1e-9),
          "ideal transformer primary and secondary power balance");
  }

  check(grid.setTransformerRatio(transformer.id, 2.0, &err) && grid.dirty(), "changing transformer ratio dirties the grid");
  check(grid.ensureSolved(world, &err), "the step-up transformer network solves");
  rs = grid.nodeResult(source.id);
  rl = grid.nodeResult(load.id);
  if (rs != nullptr && rl != nullptr) {
    check(near(rl->voltageVolts, 240.0) && near(rl->currentAmps, 20.0) && near(rl->heatWatts, 4800.0),
          "ratio 2 steps the secondary up to 240 V and the load draws 20 A");
    check(near(rs->currentAmps, 40.0) && near(rs->voltageVolts * rs->currentAmps, rl->heatWatts, 1e-6),
          "a step-up transformer draws 40 A at 120 V for 4800 W secondary power");
  } else {
    check(false, "the step-up transformer solve returns both results");
  }

  IdealTransformer bad = transformer;
  bad.id = 0;
  bad.secondary = bad.primary;
  check(!grid.addTransformer(bad, &err), "a transformer with equal primary and secondary nodes is rejected");
  check(grid.removeTransformer(transformer.id, &err) && grid.dirty() && !grid.solved() &&
            grid.findTransformer(transformer.id) == nullptr && grid.nodeResult(load.id) == nullptr,
        "removing the transformer dirties the grid and clears its result");
  check(!grid.removeTransformer(transformer.id, &err) && !grid.removeTransformer(999999, &err),
        "removing an unknown transformer fails without changing the grid");
  check(grid.ensureSolved(world, &err) && grid.findNode(load.id) != nullptr &&
            near(grid.nodeResult(load.id)->voltageVolts, 0.0),
        "with the transformer removed the load is unreferenced and rests at zero volts");
}

void testPowerGridTopologyAndCache() {
  using namespace sandbox;
  CountingRadiusWorld world(120000.0, 0);
  std::string err;
  PowerGrid grid;

  GridNode source = gridNodeAt(gridAnchor(0.0, 0.0), GridNodeKind::VoltageSource);
  source.volts = 100.0;
  GridNode load = gridNodeAt(gridAnchor(0.002, 0.0), GridNodeKind::Load);
  load.resistanceOhms = 4.0;
  load.maxCurrentAmps = 1000.0;
  check(grid.addNode(source, &err) && grid.addNode(load, &err), "cache test source and load are added");
  if (source.id == 0 || load.id == 0) return;
  const double area = gridAreaForResistance(world, *grid.findNode(source.id), *grid.findNode(load.id),
                                             Conductor::Copper, 1.0);
  uint64_t wire = 0;
  check(addGridWireWithArea(grid, source.id, load.id, Conductor::Copper, area, 1000.0, &wire),
        "cache test adds a 1 ohm copper wire");
  if (wire == 0) return;

  world.bodyCalls = 0;
  world.radiusCalls = 0;
  world.pointCalls = 0;
  check(grid.ensureSolved(world, &err), "the cache test divider solves");
  const GridWireResult* wr = grid.wireResult(wire);
  const GridNodeResult* lr = grid.nodeResult(load.id);
  check(wr != nullptr && lr != nullptr && near(wr->resistanceOhms, 1.0) && near(wr->currentAmps, 20.0) &&
            near(lr->voltageVolts, 80.0) && near(lr->currentAmps, 20.0),
        "the 1 ohm wire drops 20 V into the 4 ohm load at 20 A");
  check(world.bodyCalls == 1 && world.radiusCalls == 1 && world.pointCalls == 2,
        "a dirty solve consults the adapter once for the body and radius and once per active node anchor");
  const int bodyCalls = world.bodyCalls, radiusCalls = world.radiusCalls, pointCalls = world.pointCalls;
  check(grid.ensureSolved(world, &err) && grid.solveCount() == 1 && world.bodyCalls == bodyCalls &&
            world.radiusCalls == radiusCalls && world.pointCalls == pointCalls,
        "a clean ensureSolved only reads the cache flags and never touches the adapter or solves again");
  check(grid.setWireRating(wire, 1000.0, &err) && grid.setWireGeometry(wire, Conductor::Copper, area, &err) &&
            grid.setWireInsulation(wire, false, Polarity::Neutral, &err) && !grid.dirty() && grid.solved() &&
            world.bodyCalls == bodyCalls && world.radiusCalls == radiusCalls && world.pointCalls == pointCalls &&
            grid.nodeResult(load.id) == lr,
        "wire setters given their stored values are clean no-ops and keep result pointers stable");
  check(!grid.setWireRating(wire, 0.0, &err) && !grid.setWireGeometry(wire, Conductor::Copper, -1.0, &err) &&
            !grid.setWireInsulation(wire, true, static_cast<Polarity>(7), &err) && !grid.dirty() && grid.solved(),
        "invalid wire setter calls fail without dirtying the solved cache");

  check(grid.setWireGeometry(wire, Conductor::Copper, area * 2.0, &err) &&
            grid.setWireInsulation(wire, true, Polarity::Positive, &err) && grid.dirty() && !grid.solved() &&
            grid.nodeResult(load.id) == nullptr && grid.wireResult(wire) == nullptr,
        "changing wire geometry and insulation dirties the grid and clears cached result pointers");
  check(grid.ensureSolved(world, &err) && world.bodyCalls == bodyCalls + 1 &&
            world.radiusCalls == radiusCalls + 1 && world.pointCalls == pointCalls + 2,
        "the wire change triggers one new dirty solve with fresh adapter queries");
  wr = grid.wireResult(wire);
  lr = grid.nodeResult(load.id);
  check(wr != nullptr && lr != nullptr && near(wr->resistanceOhms, 0.5) && near(wr->currentAmps, 100.0 / 4.5) &&
            near(lr->voltageVolts, 100.0 * 4.0 / 4.5) && grid.findWire(wire)->insulated &&
            grid.findWire(wire)->polarity == Polarity::Positive,
        "doubling the copper cross-section halves the wire resistance and stores its new insulation and polarity");
  check(grid.resetFailures() && !grid.dirty() && grid.solved() && grid.nodeResult(load.id) == lr,
        "resetFailures with nothing burned leaves the clean cache and results untouched");
  check(grid.setLoad(load.id, 4.0, 1000.0, &err) && !grid.dirty() && grid.solved(),
        "setting a load to its stored values is a clean no-op");
  check(!grid.setLoad(load.id, 0.0, 1000.0, &err) && !grid.dirty() && grid.solved(),
        "an invalid load resistance fails without dirtying the solved cache");
  check(grid.setLoad(load.id, 1.0, 1000.0, &err) && grid.dirty() && grid.ensureSolved(world, &err),
        "changing load resistance dirties and re-solves the divider");
  wr = grid.wireResult(wire);
  lr = grid.nodeResult(load.id);
  check(wr != nullptr && lr != nullptr && near(wr->currentAmps, 100.0 / 1.5) &&
            near(lr->voltageVolts, 100.0 / 1.5) && near(lr->heatWatts, (100.0 / 1.5) * (100.0 / 1.5)),
        "the 0.5 ohm wire and 1 ohm load now carry 66.667 A at 66.667 V on the load");

  const uint64_t beforeRemove = grid.solveCount();
  check(grid.removeWire(wire, &err) && grid.dirty() && !grid.solved() && grid.findWire(wire) == nullptr &&
            grid.wireResult(wire) == nullptr && grid.findNode(load.id) != nullptr &&
            grid.nodeResult(load.id) == nullptr,
        "removing the wire is a topology change that dirties the grid and drops its cached wire result");
  check(!grid.removeWire(wire, &err) && grid.findWire(wire) == nullptr,
        "removing the same wire again fails without changing the grid");
  check(grid.ensureSolved(world, &err) && grid.solveCount() == beforeRemove + 1 && !grid.dirty(),
        "the open circuit left by removing the wire re-solves cleanly");
  lr = grid.nodeResult(load.id);
  check(lr != nullptr && near(lr->voltageVolts, 0.0) && near(lr->currentAmps, 0.0) && near(lr->heatWatts, 0.0),
        "without the wire the load's net is isolated and rests at zero volts and current");
  check(grid.removeNode(load.id, &err) && grid.dirty() && grid.findNode(load.id) == nullptr &&
            !grid.removeNode(load.id, &err) && !grid.removeNode(999999, &err),
        "a free load node can be removed once and then every removal fails cleanly");
  check(grid.nodeResult(source.id) == nullptr && grid.nodeResult(load.id) == nullptr,
        "a removed node has no cached result");

  // An inconsistent ideal-transformer loop makes the linear system singular; failure must stay atomic.
  PowerGrid failing;
  GridNode fs = gridNodeAt(gridAnchor(0.0, 0.0), GridNodeKind::VoltageSource);
  fs.volts = 100.0;
  GridNode fl = gridNodeAt(gridAnchor(0.002, 0.0), GridNodeKind::Load);
  fl.resistanceOhms = 10.0;
  fl.maxCurrentAmps = 1000.0;
  check(failing.addNode(fs, &err) && failing.addNode(fl, &err), "the failing-network source and load are added");
  IdealTransformer first, conflicting;
  first.primary = fs.id;
  first.secondary = fl.id;
  first.ratio = 0.5;
  conflicting.primary = fs.id;
  conflicting.secondary = fl.id;
  conflicting.ratio = 2.0;
  check(failing.addTransformer(first, &err) && failing.addTransformer(conflicting, &err),
        "two incompatible ideal transformers couple the same two nets");
  GridNode markerA = gridNodeAt(gridAnchor(0.004, 0.0), GridNodeKind::Connector);
  GridNode markerB = gridNodeAt(gridAnchor(0.006, 0.0), GridNodeKind::Connector);
  check(failing.addNode(markerA, &err) && failing.addNode(markerB, &err), "the failing network marks two spare connectors");
  GridWire alreadyFailed;
  alreadyFailed.a = markerA.id;
  alreadyFailed.b = markerB.id;
  alreadyFailed.crossSectionM2 = 1e-6;
  alreadyFailed.maxCurrentAmps = 5.0;
  alreadyFailed.failed = true;
  check(failing.addWire(alreadyFailed, &err), "the failing network keeps a pre-failed spare wire");
  std::string failErr;
  check(!failing.ensureSolved(world, &failErr) && !failErr.empty() && !failing.solved() && failing.dirty() &&
            failing.nodeResult(fs.id) == nullptr && failing.nodeResult(fl.id) == nullptr &&
            failing.wireResult(alreadyFailed.id) == nullptr && failing.findWire(alreadyFailed.id) != nullptr &&
            failing.findWire(alreadyFailed.id)->failed && failing.findNode(fl.id) != nullptr &&
            !failing.findNode(fl.id)->failed,
        "an inconsistent transformer loop fails atomically, clears results and leaves failure flags unchanged");
}

void testPowerGridTrips() {
  using namespace sandbox;
  RadiusWorld world(120000.0, 0);
  std::string err;

  // Underrated wire burns open before the load trips; re-solving leaves the load isolated at 0 V.
  PowerGrid wireGrid;
  GridNode source = gridNodeAt(gridAnchor(0.0, 0.0), GridNodeKind::VoltageSource);
  source.volts = 100.0;
  GridNode load = gridNodeAt(gridAnchor(0.004, 0.0), GridNodeKind::Load);
  load.resistanceOhms = 1.0;
  load.maxCurrentAmps = 1000.0;
  check(wireGrid.addNode(source, &err) && wireGrid.addNode(load, &err), "overcurrent test source and load are added");
  if (source.id == 0 || load.id == 0) return;
  const double area = gridAreaForResistance(world, *wireGrid.findNode(source.id), *wireGrid.findNode(load.id),
                                            Conductor::Copper, 1.0);
  uint64_t wireId = 0;
  check(addGridWireWithArea(wireGrid, source.id, load.id, Conductor::Copper, area, 5.0, &wireId),
        "a 1 ohm wire rated for 5 A joins the 100 V source and 1 ohm load");
  if (wireId == 0) return;
  check(wireGrid.ensureSolved(world, &err), "the overcurrent wire circuit solves through its trip pass");
  const GridWire* burnedWire = wireGrid.findWire(wireId);
  check(burnedWire != nullptr && burnedWire->failed, "the 50 A wire exceeding its 5 A rating burns open");
  check(wireGrid.findNode(load.id) != nullptr && !wireGrid.findNode(load.id)->failed,
        "the 1000 A load is not marked failed by the wire trip");
  const std::vector<GridTripEvent>& wireEvents = wireGrid.tripEvents();
  check(wireEvents.size() == 1 && wireEvents[0].kind == GridTripEvent::Kind::Wire && wireEvents[0].id == wireId &&
            near(wireEvents[0].currentAmps, 50.0) && near(wireEvents[0].maxCurrentAmps, 5.0) &&
            near(wireEvents[0].heatWatts, 2500.0) && wireEvents[0].iteration == 0,
        "the wire trip event records its id, 50 A overload, 5 A rating, 2500 W heat and first-pass iteration");
  const GridWireResult* wr = wireGrid.wireResult(wireId);
  const GridNodeResult* rl = wireGrid.nodeResult(load.id);
  const GridNodeResult* rs = wireGrid.nodeResult(source.id);
  check(wr != nullptr && near(wr->currentAmps, 0.0) && near(wr->heatWatts, 0.0) && near(wr->resistanceOhms, 1.0),
        "the burned wire keeps its derived resistance but carries no current or heat");
  check(rl != nullptr && near(rl->voltageVolts, 0.0) && near(rl->currentAmps, 0.0) && near(rl->heatWatts, 0.0),
        "after the wire burns open the previously connected load is isolated at zero volts");
  check(rs != nullptr && near(rs->voltageVolts, 100.0) && near(rs->currentAmps, 0.0),
        "the source holds its EMF with zero current after the wire burns open");

  check(wireGrid.setWireRating(wireId, 100.0, &err) && wireGrid.resetFailures() && wireGrid.dirty(),
        "raising the rating and resetting failures repairs the wire and marks the grid dirty");
  check(wireGrid.findWire(wireId) != nullptr && !wireGrid.findWire(wireId)->failed, "the repaired wire is no longer failed");
  check(wireGrid.ensureSolved(world, &err), "the repaired wire circuit solves without tripping");
  wr = wireGrid.wireResult(wireId);
  rl = wireGrid.nodeResult(load.id);
  check(wr != nullptr && rl != nullptr && near(wr->currentAmps, 50.0) && near(rl->voltageVolts, 50.0) &&
            wireGrid.tripEvents().empty(),
        "the repaired 1 ohm wire carries 50 A into the 1 ohm load with no new trip events");

  // Underrated load burns open while the wire stays intact; the open load still sees terminal voltage but no current.
  PowerGrid loadGrid;
  GridNode source2 = gridNodeAt(gridAnchor(0.0, 0.0), GridNodeKind::VoltageSource);
  source2.volts = 100.0;
  GridNode load2 = gridNodeAt(gridAnchor(0.004, 0.0), GridNodeKind::Load);
  load2.resistanceOhms = 1.0;
  load2.maxCurrentAmps = 10.0;
  check(loadGrid.addNode(source2, &err) && loadGrid.addNode(load2, &err), "load-burnout source and load are added");
  if (source2.id == 0 || load2.id == 0) return;
  const double area2 = gridAreaForResistance(world, *loadGrid.findNode(source2.id), *loadGrid.findNode(load2.id),
                                             Conductor::Copper, 1.0);
  uint64_t wireId2 = 0;
  check(addGridWireWithArea(loadGrid, source2.id, load2.id, Conductor::Copper, area2, 1000.0, &wireId2),
        "a 1000 A wire joins the source and the 1 ohm load rated for only 10 A");
  if (wireId2 == 0) return;
  check(loadGrid.ensureSolved(world, &err), "the load-burnout circuit solves through its trip pass");
  const GridNode* burnedLoad = loadGrid.findNode(load2.id);
  const GridWire* intactWire = loadGrid.findWire(wireId2);
  check(burnedLoad != nullptr && burnedLoad->failed && intactWire != nullptr && !intactWire->failed,
        "the 50 A load exceeding its 10 A rating burns open while the 1000 A wire survives");
  const std::vector<GridTripEvent>& loadEvents = loadGrid.tripEvents();
  check(loadEvents.size() == 1 && loadEvents[0].kind == GridTripEvent::Kind::Load && loadEvents[0].id == load2.id &&
            near(loadEvents[0].currentAmps, 50.0) && near(loadEvents[0].maxCurrentAmps, 10.0) &&
            near(loadEvents[0].heatWatts, 2500.0) && loadEvents[0].iteration == 0,
        "the load trip event records its id, 50 A overload, 10 A rating and 2500 W heat");
  wr = loadGrid.wireResult(wireId2);
  rl = loadGrid.nodeResult(load2.id);
  check(wr != nullptr && near(wr->currentAmps, 0.0) && near(wr->heatWatts, 0.0),
        "the surviving wire carries no current once the load burns open");
  check(rl != nullptr && near(rl->voltageVolts, 100.0) && near(rl->currentAmps, 0.0) && near(rl->heatWatts, 0.0),
        "the burned-open load keeps 100 V across its terminals but draws no current or heat");
  check(loadGrid.setLoad(load2.id, 1.0, 100.0, &err) && loadGrid.resetFailures() && loadGrid.ensureSolved(world, &err),
        "the load can be re-rated, repaired and solved again");
  rl = loadGrid.nodeResult(load2.id);
  check(rl != nullptr && near(rl->voltageVolts, 50.0) && near(rl->currentAmps, 50.0) && loadGrid.tripEvents().empty(),
        "the repaired load again draws 50 A at 50 V with no trip events");
}

void testPowerGridRadiusScaling() {
  using namespace sandbox;
  RadiusWorld planet(120000.0, 0);
  RadiusWorld moon(600000.0, 0);
  std::string err;
  PowerGrid planetGrid;
  PowerGrid moonGrid;

  auto build = [&](PowerGrid& grid, const WorldAdapter& world, double fixedArea, uint64_t& sourceId,
                   uint64_t& loadId, uint64_t& wireId) {
    GridNode source = gridNodeAt(gridAnchor(0.0, 0.0), GridNodeKind::VoltageSource);
    source.volts = 100.0;
    GridNode load = gridNodeAt(gridAnchor(0.002, 0.001), GridNodeKind::Load);
    load.resistanceOhms = 10.0;
    load.maxCurrentAmps = 1000.0;
    if (!grid.addNode(source, &err) || !grid.addNode(load, &err)) return false;
    sourceId = source.id;
    loadId = load.id;
    return addGridWireWithArea(grid, sourceId, loadId, Conductor::Copper, fixedArea, 1000.0, &wireId) &&
           grid.ensureSolved(world, &err);
  };
  uint64_t ps = 0, pl = 0, pw = 0, ms = 0, ml = 0, mw = 0;
  const double fixedArea = 1e-6;
  check(build(planetGrid, planet, fixedArea, ps, pl, pw) && build(moonGrid, moon, fixedArea, ms, ml, mw),
        "the identical anchored graph solves on 120000 m and 600000 m radius worlds");
  if (pw == 0 || mw == 0) return;
  const GridWireResult* pWire = planetGrid.wireResult(pw);
  const GridWireResult* mWire = moonGrid.wireResult(mw);
  const GridNodeResult* pLoad = planetGrid.nodeResult(pl);
  const GridNodeResult* mLoad = moonGrid.nodeResult(ml);
  const GridNodeResult* pSource = planetGrid.nodeResult(ps);
  const GridNodeResult* mSource = moonGrid.nodeResult(ms);
  if (pWire == nullptr || mWire == nullptr || pLoad == nullptr || mLoad == nullptr || pSource == nullptr ||
      mSource == nullptr) {
    check(false, "the radius scaling solves return every result");
    return;
  }
  const double pExpectedLength = gridChordLength(planet, gridNodeAnchor(*planetGrid.findNode(ps)),
                                                  gridNodeAnchor(*planetGrid.findNode(pl)));
  const double mExpectedLength = gridChordLength(moon, gridNodeAnchor(*moonGrid.findNode(ms)),
                                                 gridNodeAnchor(*moonGrid.findNode(ml)));
  check(near(pWire->lengthMeters, pExpectedLength, 1e-9) && near(mWire->lengthMeters, mExpectedLength, 1e-9),
        "each wire span is read from its own WorldAdapter radius");
  check(near(mWire->lengthMeters, pWire->lengthMeters * 5.0, 1e-6) &&
            near(mWire->resistanceOhms, pWire->resistanceOhms * 5.0, 1e-6),
        "the 600000 m world makes the same 2 ohm target wire five times longer and five times more resistive");
  const double pCurrent = 100.0 / (pWire->resistanceOhms + 10.0);
  const double mCurrent = 100.0 / (mWire->resistanceOhms + 10.0);
  check(near(pWire->currentAmps, pCurrent) && near(mWire->currentAmps, mCurrent) &&
            near(pLoad->voltageVolts, pCurrent * 10.0) && near(mLoad->voltageVolts, mCurrent * 10.0) &&
            near(pSource->voltageVolts, 100.0) && near(mSource->voltageVolts, 100.0),
        "both solvers match the voltage divider for their own radius-derived wire resistance");
  check(std::fabs(mCurrent - pCurrent) > 0.1,
        "different radii give different wire resistance and current for the same stored graph definition");
}

void testPowerGridSwitchesAndCache() {
  using namespace sandbox;
  RadiusWorld world(120000.0, 0);
  std::string err;
  PowerGrid grid;

  GridNode source = gridNodeAt(gridAnchor(0.0, 0.0), GridNodeKind::VoltageSource);
  source.volts = 100.0;
  GridNode sw = gridNodeAt(gridAnchor(0.002, 0.0), GridNodeKind::Switch);
  sw.closed = true;
  GridNode load = gridNodeAt(gridAnchor(0.004, 0.0), GridNodeKind::Load);
  load.resistanceOhms = 3.0;
  load.maxCurrentAmps = 1000.0;
  check(grid.addNode(source, &err) && grid.addNode(sw, &err) && grid.addNode(load, &err),
        "switch test source, switch and load are added");
  if (source.id == 0 || sw.id == 0 || load.id == 0) return;
  const double area1 = gridAreaForResistance(world, *grid.findNode(source.id), *grid.findNode(sw.id),
                                             Conductor::Copper, 1.0);
  const double area2 = gridAreaForResistance(world, *grid.findNode(sw.id), *grid.findNode(load.id),
                                             Conductor::Copper, 2.0);
  uint64_t w1 = 0, w2 = 0;
  check(addGridWireWithArea(grid, source.id, sw.id, Conductor::Copper, area1, 1000.0, &w1) &&
            addGridWireWithArea(grid, sw.id, load.id, Conductor::Copper, area2, 1000.0, &w2),
        "two wires meet at the switch node");
  if (w1 == 0 || w2 == 0) return;

  check(grid.ensureSolved(world, &err) && grid.solved() && !grid.dirty() && grid.solveCount() == 1,
        "the closed-switch circuit solves once and becomes clean");
  const double closedCurrent = 100.0 / 6.0;
  const GridNodeResult* swResult = grid.nodeResult(sw.id);
  const GridNodeResult* loadResult = grid.nodeResult(load.id);
  const GridWireResult* w1Result = grid.wireResult(w1);
  const GridWireResult* w2Result = grid.wireResult(w2);
  check(swResult != nullptr && loadResult != nullptr && w1Result != nullptr && w2Result != nullptr &&
            near(loadResult->voltageVolts, 50.0) && near(w1Result->currentAmps, closedCurrent) &&
            near(w2Result->currentAmps, closedCurrent) && near(swResult->voltageVolts, 100.0 - closedCurrent),
        "a closed switch joins both incident wires into one net carrying 16.667 A into 50 V at the load");
  check(grid.ensureSolved(world, &err) && grid.solveCount() == 1,
        "calling ensureSolved while clean performs no second solve");
  check(grid.setSwitchClosed(sw.id, true, &err) && !grid.dirty() && grid.solveCount() == 1,
        "setting a switch to its existing closed state keeps the cache clean");
  check(!grid.setSwitchClosed(load.id, false, &err), "setSwitchClosed rejects a non-switch node");

  check(grid.setSwitchClosed(sw.id, false, &err) && grid.dirty() && !grid.solved(),
        "opening the switch marks the grid dirty and invalidates the cached result");
  check(grid.ensureSolved(world, &err) && grid.solveCount() == 2, "opening the switch triggers one re-solve");
  swResult = grid.nodeResult(sw.id);
  loadResult = grid.nodeResult(load.id);
  w1Result = grid.wireResult(w1);
  w2Result = grid.wireResult(w2);
  check(loadResult != nullptr && w1Result != nullptr && w2Result != nullptr && near(loadResult->voltageVolts, 0.0) &&
            near(loadResult->currentAmps, 0.0) && near(w1Result->currentAmps, 0.0) && near(w2Result->currentAmps, 0.0),
        "an open switch isolates each incident wire end, leaving the load de-energized with zero current");
  check(grid.setSwitchClosed(sw.id, true, &err) && grid.ensureSolved(world, &err) && grid.solveCount() == 3,
        "closing the switch again triggers a third solve");
  loadResult = grid.nodeResult(load.id);
  check(loadResult != nullptr && near(loadResult->voltageVolts, 50.0),
        "closing the switch restores the 50 V load voltage");

  // Relay is a separate remotely controlled contact with the same electrical behaviour.
  PowerGrid relayGrid;
  GridNode rSource = gridNodeAt(gridAnchor(0.0, 0.0), GridNodeKind::VoltageSource);
  rSource.volts = 100.0;
  GridNode relay = gridNodeAt(gridAnchor(0.003, 0.0), GridNodeKind::Relay);
  GridNode rLoad = gridNodeAt(gridAnchor(0.006, 0.0), GridNodeKind::Load);
  rLoad.resistanceOhms = 9.0;
  rLoad.maxCurrentAmps = 1000.0;
  check(relayGrid.addNode(rSource, &err) && relayGrid.addNode(relay, &err) && relayGrid.addNode(rLoad, &err),
        "relay test source, relay and load are added");
  if (rSource.id == 0 || relay.id == 0 || rLoad.id == 0) return;
  const double ra1 = gridAreaForResistance(world, *relayGrid.findNode(rSource.id), *relayGrid.findNode(relay.id),
                                           Conductor::Copper, 0.5);
  const double ra2 = gridAreaForResistance(world, *relayGrid.findNode(relay.id), *relayGrid.findNode(rLoad.id),
                                           Conductor::Copper, 0.5);
  uint64_t rw1 = 0, rw2 = 0;
  check(addGridWireWithArea(relayGrid, rSource.id, relay.id, Conductor::Copper, ra1, 1000.0, &rw1) &&
            addGridWireWithArea(relayGrid, relay.id, rLoad.id, Conductor::Copper, ra2, 1000.0, &rw2),
        "two wires meet at the relay node");
  check(relayGrid.ensureSolved(world, &err) && relayGrid.nodeResult(rLoad.id) != nullptr &&
            near(relayGrid.nodeResult(rLoad.id)->voltageVolts, 90.0),
        "the default-closed relay passes 100 V through 0.5 + 0.5 ohm wires to a 9 ohm load at 90 V");
  check(!relayGrid.setSwitchClosed(relay.id, false, &err), "setSwitchClosed rejects a relay node");
  check(relayGrid.setRelayClosed(relay.id, false, &err) && relayGrid.ensureSolved(world, &err) &&
            relayGrid.nodeResult(rLoad.id) != nullptr && near(relayGrid.nodeResult(rLoad.id)->voltageVolts, 0.0),
        "opening the relay by its own setter isolates the load");
  check(relayGrid.setRelayClosed(relay.id, true, &err) && relayGrid.ensureSolved(world, &err) &&
            relayGrid.nodeResult(rLoad.id) != nullptr && near(relayGrid.nodeResult(rLoad.id)->voltageVolts, 90.0),
        "closing the relay restores the 90 V load voltage");

  // A Ground node pins its whole net to 0 V, while an unreferenced component is reported at zero.
  PowerGrid groundGrid;
  GridNode gSource = gridNodeAt(gridAnchor(0.0, 0.0), GridNodeKind::VoltageSource);
  gSource.volts = 100.0;
  GridNode ground = gridNodeAt(gridAnchor(0.002, 0.0), GridNodeKind::Ground);
  check(groundGrid.addNode(gSource, &err) && groundGrid.addNode(ground, &err), "ground test nodes are added");
  if (gSource.id != 0 && ground.id != 0) {
    uint64_t gw = 0;
    const double ga = gridAreaForResistance(world, *groundGrid.findNode(gSource.id), *groundGrid.findNode(ground.id),
                                            Conductor::Copper, 1.0);
    check(addGridWireWithArea(groundGrid, gSource.id, ground.id, Conductor::Copper, ga, 1000.0, &gw) &&
              groundGrid.ensureSolved(world, &err),
          "a wire into a ground node solves as a source-to-reference resistor");
    const GridNodeResult* gs = groundGrid.nodeResult(gSource.id);
    const GridNodeResult* gr = groundGrid.nodeResult(ground.id);
    const GridWireResult* gWire = groundGrid.wireResult(gw);
    check(gs != nullptr && gr != nullptr && gWire != nullptr && near(gr->voltageVolts, 0.0) &&
              near(gWire->currentAmps, 100.0) && near(gWire->heatWatts, 10000.0) && near(gs->currentAmps, 100.0),
          "the ground node pins its net to 0 V and the 1 ohm wire carries 100 A with 10000 W of heat");
  }
  PowerGrid floatingGrid;
  GridNode c1 = gridNodeAt(gridAnchor(0.0, 0.0), GridNodeKind::Connector);
  GridNode c2 = gridNodeAt(gridAnchor(0.002, 0.0), GridNodeKind::Connector);
  if (floatingGrid.addNode(c1, &err) && floatingGrid.addNode(c2, &err)) {
    uint64_t fw = 0;
    const double fa = gridAreaForResistance(world, *floatingGrid.findNode(c1.id), *floatingGrid.findNode(c2.id),
                                            Conductor::Copper, 1.0);
    check(addGridWireWithArea(floatingGrid, c1.id, c2.id, Conductor::Copper, fa, 1000.0, &fw) &&
              floatingGrid.ensureSolved(world, &err),
          "a floating connector-and-wire component solves without a reference");
    const GridWireResult* fResult = floatingGrid.wireResult(fw);
    const GridNodeResult* cResult = floatingGrid.nodeResult(c1.id);
    check(fResult != nullptr && cResult != nullptr && near(fResult->currentAmps, 0.0) &&
              near(fResult->heatWatts, 0.0) && near(cResult->voltageVolts, 0.0),
          "a component with no source, ground or load reference is reported at zero volts and current");
  }

  // Invalid records are rejected without changing the grid.
  PowerGrid invalid;
  const std::size_t before = invalid.nodeCount();
  GridNode badNode = gridNodeAt(gridAnchor(0.0, 0.0), GridNodeKind::Load);
  badNode.resistanceOhms = 0.0;
  badNode.maxCurrentAmps = 10.0;
  check(!invalid.addNode(badNode, &err) && invalid.nodeCount() == before,
        "a load with zero resistance is rejected and changes nothing");
  GridNode badDir = gridNodeAt(gridAnchor(0.0, 0.0), GridNodeKind::Connector);
  badDir.n = D3{ 0.0, 0.0, 0.0 };
  check(!invalid.addNode(badDir, &err), "a node with a zero direction is rejected");
  GridNode ia = gridNodeAt(gridAnchor(0.0, 0.0), GridNodeKind::Connector);
  GridNode ib = gridNodeAt(gridAnchor(0.002, 0.0), GridNodeKind::Connector);
  check(invalid.addNode(ia, &err) && invalid.addNode(ib, &err), "two valid connector nodes are added for validation");
  GridWire badWire;
  badWire.a = ia.id;
  badWire.b = 999999;
  badWire.crossSectionM2 = 1e-6;
  badWire.maxCurrentAmps = 10.0;
  check(!invalid.addWire(badWire, &err), "a wire with a missing endpoint node is rejected");
  GridWire validWire;
  validWire.a = ia.id;
  validWire.b = ib.id;
  validWire.crossSectionM2 = 1e-6;
  validWire.maxCurrentAmps = 10.0;
  check(invalid.addWire(validWire, &err) && !invalid.removeNode(ia.id, &err),
        "a node still used by a wire cannot be removed");
}

void testPowerGridSaveFile() {
  using namespace sandbox;
  RadiusWorld world(120000.0, 0);
  std::string err;
  PowerGrid grid;

  GridNode source = gridNodeAt(gridAnchor(0.0, 0.0), GridNodeKind::VoltageSource);
  source.volts = 100.0;
  source.internalResistanceOhms = 0.5;
  source.maxCurrentAmps = 50.0;
  GridNode load = gridNodeAt(gridAnchor(0.001, 0.0), GridNodeKind::Load);
  load.resistanceOhms = 5.0;
  load.maxCurrentAmps = 20.0;
  GridNode sw = gridNodeAt(gridAnchor(0.002, 0.0), GridNodeKind::Switch);
  sw.closed = false;
  GridNode relay = gridNodeAt(gridAnchor(0.002, 0.001), GridNodeKind::Relay);
  relay.closed = false;
  GridNode ground = gridNodeAt(gridAnchor(0.003, 0.0), GridNodeKind::Ground);
  GridNode connector = gridNodeAt(gridAnchor(0.002, -0.001), GridNodeKind::Connector);
  check(grid.addNode(source, &err) && grid.addNode(load, &err) && grid.addNode(sw, &err) &&
            grid.addNode(relay, &err) && grid.addNode(ground, &err) && grid.addNode(connector, &err),
        "the saved power grid holds all six node kinds");
  if (source.id == 0 || load.id == 0 || sw.id == 0 || relay.id == 0 || ground.id == 0 || connector.id == 0) return;

  const double area1 = gridAreaForResistance(world, *grid.findNode(source.id), *grid.findNode(load.id),
                                             Conductor::Copper, 1.0);
  uint64_t w1 = 0, w2 = 0;
  check(addGridWireWithArea(grid, source.id, load.id, Conductor::Copper, area1, 20.0, &w1, true,
                            Polarity::Positive),
        "the saved grid gets an insulated positive copper wire");
  const double area2 = gridAreaForResistance(world, *grid.findNode(source.id), *grid.findNode(load.id),
                                             Conductor::Iron, 2.0);
  GridWire failedWire;
  failedWire.body = 0;
  failedWire.a = source.id;
  failedWire.b = load.id;
  failedWire.conductor = Conductor::Iron;
  failedWire.crossSectionM2 = area2;
  failedWire.maxCurrentAmps = 1.0;
  failedWire.insulated = true;
  failedWire.polarity = Polarity::Negative;
  failedWire.failed = true;
  check(grid.addWire(failedWire, &err) && failedWire.id != 0, "the saved grid gets a failed negative iron wire");
  w2 = failedWire.id;
  IdealTransformer transformer;
  transformer.primary = source.id;
  transformer.secondary = connector.id;
  transformer.ratio = 0.1;
  check(grid.addTransformer(transformer, &err) && transformer.id != 0, "the saved grid gets an ideal transformer");
  if (w1 == 0 || w2 == 0 || transformer.id == 0) return;
  if (!grid.ensureSolved(world, &err)) {
    check(false, "the power grid solves before saving");
    return;
  }
  const double savedLoadVoltage = grid.nodeResult(load.id)->voltageVolts;
  const double savedSourceCurrent = grid.nodeResult(source.id)->currentAmps;
  const double savedWireLength = grid.wireResult(w1)->lengthMeters;

  GridNode otherA = gridNodeAt(gridAnchor(0.0, 0.0), GridNodeKind::Connector);
  otherA.body = 1;
  GridNode otherB = gridNodeAt(gridAnchor(0.003, 0.0), GridNodeKind::Connector);
  otherB.body = 1;
  check(grid.addNode(otherA, &err) && grid.addNode(otherB, &err), "the grid gets two records for body 1");
  GridWire otherWire;
  otherWire.body = 1;
  otherWire.a = otherA.id;
  otherWire.b = otherB.id;
  otherWire.crossSectionM2 = 1e-6;
  otherWire.maxCurrentAmps = 10.0;
  check(otherA.id != 0 && otherB.id != 0 && grid.addWire(otherWire, &err),
        "the grid gets a body 1 wire that the body 0 save must omit");

  Inventory inventory;
  inventory.add(Material::CopperOre, 5);
  EditStore store;
  const std::string path = "sandbox_power_grid_test.bin";
  check(saveSandboxFile(path, world, store, inventory, grid, &err),
        "the sandbox file saves inventory, all six node kinds, wires and a transformer in GRID");
  PowerGrid loaded;
  GridNode junk = gridNodeAt(gridAnchor(0.0, 0.0), GridNodeKind::Connector);
  junk.id = 999999;
  check(loaded.addNode(junk, &err) && loaded.nodeCount() == 1, "the load target starts with an unrelated grid node");
  EditStore loadedStore;
  Inventory loadedInventory;
  SandboxSaveStats stats;
  check(loadSandboxFile(path, world, loadedStore, loadedInventory, loaded, &stats, &err),
        "the GRID section loads alongside inventory");
  check(stats.gridLoaded && stats.gridNodes == 6 && stats.gridWires == 2 && stats.gridTransformers == 1 &&
            loaded.nodeCount() == 6 && loaded.wireCount() == 2 && loaded.transformerCount() == 1 &&
            loadedInventory.count(Material::CopperOre) == 5,
        "the GRID section replaces the grid and reports every loaded record");
  check(loaded.findNode(junk.id) == nullptr, "loading GRID replaces the previous grid instead of merging it");

  const GridNode* ls = loaded.findNode(source.id);
  const GridNode* ll = loaded.findNode(load.id);
  const GridNode* lsw = loaded.findNode(sw.id);
  const GridNode* lrelay = loaded.findNode(relay.id);
  const GridNode* lgnd = loaded.findNode(ground.id);
  const GridNode* lconn = loaded.findNode(connector.id);
  check(ls != nullptr && ls->kind == GridNodeKind::VoltageSource && ls->body == 0 && ls->n.x == source.n.x &&
            ls->n.y == source.n.y && ls->n.z == source.n.z && ls->height == source.height && ls->volts == 100.0 &&
            ls->internalResistanceOhms == 0.5 && ls->maxCurrentAmps == 50.0,
        "the loaded voltage source keeps its exact anchor, EMF, internal resistance and rating");
  check(ll != nullptr && ll->kind == GridNodeKind::Load && ll->resistanceOhms == 5.0 && ll->maxCurrentAmps == 20.0 &&
            lsw != nullptr && lsw->kind == GridNodeKind::Switch && !lsw->closed && lrelay != nullptr &&
            lrelay->kind == GridNodeKind::Relay && !lrelay->closed && lgnd != nullptr &&
            lgnd->kind == GridNodeKind::Ground && lconn != nullptr && lconn->kind == GridNodeKind::Connector,
        "the loaded nodes keep their kinds, load parameters and open switch/relay contacts");

  const GridWire* lw1 = loaded.findWire(w1);
  const GridWire* lw2 = loaded.findWire(w2);
  const IdealTransformer* lt = loaded.findTransformer(transformer.id);
  check(lw1 != nullptr && lw1->a == source.id && lw1->b == load.id && lw1->conductor == Conductor::Copper &&
            lw1->crossSectionM2 == area1 && lw1->maxCurrentAmps == 20.0 && lw1->insulated &&
            lw1->polarity == Polarity::Positive && !lw1->failed,
        "the loaded copper wire keeps its endpoints, area, rating, insulation, polarity and live state");
  check(lw2 != nullptr && lw2->conductor == Conductor::Iron && lw2->crossSectionM2 == area2 && lw2->maxCurrentAmps == 1.0 &&
            lw2->insulated && lw2->polarity == Polarity::Negative && lw2->failed,
        "the loaded iron wire keeps its failed-open flag and polarity tint");
  check(lt != nullptr && lt->primary == source.id && lt->secondary == connector.id && lt->ratio == 0.1,
        "the loaded transformer keeps its endpoints and ratio");

  check(loaded.ensureSolved(world, &err), "the loaded grid solves after GRID round-trip");
  const GridNodeResult* loadedSourceResult = loaded.nodeResult(source.id);
  const GridNodeResult* loadedLoadResult = loaded.nodeResult(load.id);
  const GridWireResult* loadedWireResult = loaded.wireResult(w1);
  check(loadedSourceResult != nullptr && loadedLoadResult != nullptr && loadedWireResult != nullptr &&
            loaded.tripEvents().empty() && near(loadedLoadResult->voltageVolts, savedLoadVoltage, 1e-9) &&
            near(loadedSourceResult->currentAmps, savedSourceCurrent, 1e-9) &&
            near(loadedWireResult->lengthMeters, savedWireLength, 1e-9),
        "the loaded grid re-derives wire geometry from the adapter and reproduces the original solve");

  RadiusWorld bodyOneWorld(120000.0, 1);
  PowerGrid bodyOneGrid;
  EditStore bodyOneStore;
  SandboxSaveStats bodyOneStats;
  check(loadSandboxFile(path, bodyOneWorld, bodyOneStore, bodyOneGrid, &bodyOneStats, &err) &&
            bodyOneStats.gridLoaded && bodyOneStats.gridNodes == 0 && bodyOneStats.gridWires == 0 &&
            bodyOneStats.gridTransformers == 0 && bodyOneGrid.nodeCount() == 0 &&
            bodyOneGrid.wireCount() == 0 && bodyOneGrid.findNode(otherA.id) == nullptr &&
            bodyOneGrid.findNode(otherB.id) == nullptr && bodyOneGrid.findNode(source.id) == nullptr &&
            bodyOneGrid.ensureSolved(bodyOneWorld, &err),
        "a body 0 save omits body 1 records, so loading it for body 1 yields a valid empty grid");

  const std::string noInvPath = "sandbox_power_grid_no_inv.bin";
  check(saveSandboxFile(noInvPath, world, store, loaded, &err), "the grid-only save overload writes no inventory section");
  PowerGrid loadedNoInv;
  EditStore loadedNoInvStore;
  SandboxSaveStats noInvStats;
  check(loadSandboxFile(noInvPath, world, loadedNoInvStore, loadedNoInv, &noInvStats, &err) && noInvStats.gridLoaded &&
            !noInvStats.inventoryLoaded && loadedNoInv.nodeCount() == 6 && loadedNoInv.wireCount() == 2,
        "the grid-only load overload restores GRID and leaves inventory absent");
  Inventory untouchedInventory;
  untouchedInventory.add(Material::Sand, 7);
  PowerGrid loadedWithInv;
  check(loadSandboxFile(noInvPath, world, loadedNoInvStore, untouchedInventory, loadedWithInv, &noInvStats, &err) &&
            untouchedInventory.count(Material::Sand) == 7 && loadedWithInv.nodeCount() == 6,
        "a file without INVT leaves an existing inventory unchanged while still loading GRID");

  const std::string noGridPath = "sandbox_power_grid_no_grid.bin";
  check(saveSandboxFile(noGridPath, world, store, &err), "the original store-only overload writes no GRID section");
  PowerGrid kept;
  GridNode keptNode = gridNodeAt(gridAnchor(0.0, 0.0), GridNodeKind::Connector);
  check(kept.addNode(keptNode, &err), "an existing grid is prepared for the missing-GRID load");
  EditStore noGridStore;
  SandboxSaveStats noGridStats;
  check(loadSandboxFile(noGridPath, world, noGridStore, kept, &noGridStats, &err) && !noGridStats.gridLoaded &&
            kept.nodeCount() == 1 && kept.findNode(keptNode.id) != nullptr && kept.dirty(),
        "a file without GRID leaves an existing grid unchanged");

  auto put32 = [](std::vector<uint8_t>& b, uint32_t v) {
    for (int i = 0; i < 4; i++) b.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xff));
  };
  std::vector<uint8_t> bad;
  put32(bad, 0x58425341u);
  put32(bad, SandboxFileVersion);
  put32(bad, 1);
  for (char ch : std::string("GRID")) bad.push_back(static_cast<uint8_t>(ch));
  put32(bad, 16);
  put32(bad, 1);  // GRID format version
  put32(bad, 1);  // one node promised
  put32(bad, 0);
  put32(bad, 0);  // but no node record follows
  const std::string badPath = "sandbox_power_grid_bad.bin";
  bool wrote = false;
  if (FILE* f = std::fopen(badPath.c_str(), "wb")) {
    wrote = std::fwrite(bad.data(), 1, bad.size(), f) == bad.size();
    std::fclose(f);
  }
  check(wrote, "a truncated GRID sandbox file is written for the atomic failure check");
  PowerGrid intact;
  GridNode intactNode = gridNodeAt(gridAnchor(0.0, 0.0), GridNodeKind::Connector);
  check(intact.addNode(intactNode, &err), "an existing grid is prepared for the corrupt GRID load");
  EditStore intactStore;
  Inventory intactInventory;
  intactInventory.add(Material::Sand, 3);
  SandboxSaveStats badStats;
  const bool badLoaded = loadSandboxFile(badPath, world, intactStore, intactInventory, intact, &badStats, &err);
  check(!badLoaded && !err.empty() && intact.nodeCount() == 1 && intact.findNode(intactNode.id) != nullptr &&
            intactInventory.count(Material::Sand) == 3,
        "a corrupt GRID section fails the load without changing the grid or inventory");

  std::vector<uint8_t> zeroIdNode(76, 0);
  zeroIdNode[2] = 1;  // closed default; body 0, connector kind, pad 0
  uint64_t oneBits = 0;
  const double one = 1.0;
  std::memcpy(&oneBits, &one, sizeof oneBits);
  for (int i = 0; i < 8; i++) zeroIdNode[12 + i] = static_cast<uint8_t>((oneBits >> (8 * i)) & 0xff);
  std::vector<uint8_t> zeroIdPayload;
  put32(zeroIdPayload, 1);  // GRID format version
  put32(zeroIdPayload, 1);  // one node
  put32(zeroIdPayload, 0);
  put32(zeroIdPayload, 0);
  zeroIdPayload.insert(zeroIdPayload.end(), zeroIdNode.begin(), zeroIdNode.end());
  std::vector<uint8_t> zeroIdFile;
  put32(zeroIdFile, 0x58425341u);
  put32(zeroIdFile, SandboxFileVersion);
  put32(zeroIdFile, 1);
  for (char ch : std::string("GRID")) zeroIdFile.push_back(static_cast<uint8_t>(ch));
  put32(zeroIdFile, static_cast<uint32_t>(zeroIdPayload.size()));
  zeroIdFile.insert(zeroIdFile.end(), zeroIdPayload.begin(), zeroIdPayload.end());
  const std::string zeroIdPath = "sandbox_power_grid_zero_id.bin";
  bool zeroIdWrote = false;
  if (FILE* f = std::fopen(zeroIdPath.c_str(), "wb")) {
    zeroIdWrote = std::fwrite(zeroIdFile.data(), 1, zeroIdFile.size(), f) == zeroIdFile.size();
    std::fclose(f);
  }
  check(zeroIdWrote, "a GRID file with a zero node id is written for validation");
  PowerGrid zeroIdTarget;
  GridNode zeroIdExisting = gridNodeAt(gridAnchor(0.0, 0.0), GridNodeKind::Connector);
  check(zeroIdTarget.addNode(zeroIdExisting, &err), "an existing grid is prepared for the zero-id GRID load");
  EditStore zeroIdStore;
  SandboxSaveStats zeroIdStats;
  std::string zeroIdErr;
  check(!loadSandboxFile(zeroIdPath, world, zeroIdStore, zeroIdTarget, &zeroIdStats, &zeroIdErr) &&
            zeroIdErr.find("GRID") != std::string::npos && zeroIdTarget.nodeCount() == 1 &&
            zeroIdTarget.findNode(zeroIdExisting.id) != nullptr,
        "a GRID node record with id 0 is rejected atomically instead of being renumbered");

  std::remove(path.c_str());
  std::remove(noInvPath.c_str());
  std::remove(noGridPath.c_str());
  std::remove(badPath.c_str());
  std::remove(zeroIdPath.c_str());
}

void testMaterialPhysics() {
  using namespace sandbox;

  // Explicit lattices: geometry measured from the periodic cell vectors and basis atoms.
  const LatticeGeometry quartz = latticeGeometry(Substance::Silica);
  check(near(quartz.cellVolumeM3, 113.007e-30, 1e-32), "alpha-quartz cell volume comes from a = 4.9134 A and c = 5.4052 A");
  check(near(quartz.densityKgM3, 2648.6, 1.0), "quartz density follows from the SiO2 cell mass and volume");
  check(near(quartz.molarMassKgPerMol, 0.060083, 1e-6), "quartz molar mass is SiO2");
  check(near(quartz.bondsPerCell, 12.0, 1e-9) && near(quartz.meanCoordinationNumber, 8.0 / 3.0, 1e-9),
        "alpha-quartz has twelve Si-O bonds per cell and four-coordinate silicon");
  check(near(quartz.nearestBondLengthM, 1.6039e-10, 2e-14) && near(quartz.meanBondLengthM, 1.608e-10, 3e-13),
        "quartz Si-O bond lengths come from nearest-neighbour periodic images");
  check(quartz.hydrogenBondsPerCell == 0.0, "quartz has no hydrogen bonds");

  const LatticeGeometry ice = latticeGeometry(Substance::Water);
  check(near(ice.cellVolumeM3, 130.042e-30, 1e-32), "ice Ih cell volume comes from a = 4.5181 A and c = 7.356 A");
  check(near(ice.densityKgM3, 920.2, 1.0), "ice density is lower than liquid water from the open lattice");
  check(near(ice.molarMassKgPerMol, 0.018015, 1e-6) && near(ice.formulaUnitsPerCell, 4.0, 1e-9),
        "ice Ih cell holds four H2O molecules");
  check(near(ice.nearestBondLengthM, 0.975e-10, 2e-14) && near(ice.bondsPerCell, 8.0, 1e-9),
        "ice has two covalent O-H bonds per molecule at 0.975 A");
  check(near(ice.hydrogenBondsPerCell, 8.0, 1e-9) && near(ice.hydrogenBondsPerMolecule, 2.0, 1e-9) &&
            near(ice.hydrogenBondLengthM, 2.762e-10, 5e-13),
        "ice Ih has four-coordinate oxygen and two O...O hydrogen bonds per molecule near 2.76 A");

  const LatticeGeometry copper = latticeGeometry(Substance::Copper);
  check(near(copper.densityKgM3, 8935.0, 5.0) && near(copper.formulaUnitsPerCell, 4.0, 1e-9),
        "FCC copper has four atoms per cell and 8935 kg/m3");
  check(near(copper.nearestBondLengthM, 2.556e-10, 2e-13) && near(copper.meanCoordinationNumber, 12.0, 1e-9),
        "FCC copper is 12-coordinate with 2.556 A nearest neighbours");

  const LatticeGeometry iron = latticeGeometry(Substance::Iron);
  check(near(iron.densityKgM3, 7874.0, 5.0) && near(iron.formulaUnitsPerCell, 2.0, 1e-9),
        "BCC iron has two atoms per cell and 7874 kg/m3");
  check(near(iron.nearestBondLengthM, 2.482e-10, 2e-13) && near(iron.meanCoordinationNumber, 8.0, 1e-9),
        "BCC iron is 8-coordinate with 2.482 A nearest neighbours");

  // Material mapping.
  Substance mapped = Substance::Iron;
  check(substanceForMaterial(Material::Sand, mapped) && mapped == Substance::Silica &&
            substanceForMaterial(Material::Water, mapped) && mapped == Substance::Water &&
            substanceForMaterial(Material::CopperOre, mapped) && mapped == Substance::Copper &&
            substanceForMaterial(Material::IronOre, mapped) && mapped == Substance::Iron,
        "sand, water, copper ore and iron ore map to their lattice substances");
  mapped = Substance::Copper;
  check(!substanceForMaterial(Material::Dirt, mapped) && mapped == Substance::Copper,
        "unmapped materials leave the substance unchanged");
  check(std::string(substanceFormula(Substance::Silica)) == "SiO2" &&
            std::string(phaseName(MatterPhase::Liquid)) == "liquid",
        "substance formula and phase names are available");

  // Derived elastic, thermal and electrical properties at room temperature.
  const BulkProperties cu = bulkProperties(Substance::Copper, RoomTemperatureK);
  check(cu.phase == MatterPhase::Solid && cu.debyeTemperatureK > 320.0 && cu.debyeTemperatureK < 370.0,
        "copper elastic Debye temperature from sound speeds is near 343 K");
  check(cu.youngsModulusPa > 100e9 && cu.youngsModulusPa < 140e9 && cu.poissonRatio > 0.3 && cu.poissonRatio < 0.4 &&
            cu.soundSpeedMps > 2400.0 && cu.soundSpeedMps < 2900.0,
        "copper elastic moduli and sound speed follow from K, G and lattice density");
  check(near(cu.heatCapacityJPerKgK, 385.0, 1e-6), "copper Debye heat capacity matches the measured value at 293.15 K");
  check(cu.volumetricThermalExpansionPerK > 3e-5 && cu.volumetricThermalExpansionPerK < 6e-5 &&
            near(cu.volumetricThermalExpansionPerK / 3.0, 1.67e-5, 0.4e-5),
        "copper Gruneisen expansion gives about 1.67e-5/K linear expansion");
  check(cu.metallic && near(cu.electricalResistivityOhmM, CopperRoomResistivityOhmMeters, 1e-20) &&
            near(electricalResistivityOhmMeters(Substance::Copper, RoomTemperatureK), 1.68e-8, 1e-20),
        "copper room-temperature resistivity is 1.68e-8 ohm metres");
  check(cu.freeElectronDensityPerM3 > 8e28 && cu.freeElectronDensityPerM3 < 9e28 && cu.electronMeanFreePathM > 1e-8 &&
            cu.electronMeanFreePathM < 1e-7 && cu.fermiEnergyEv > 6.0 && cu.fermiEnergyEv < 8.0,
        "copper electron density, Fermi energy and Drude mean free path follow from the lattice and resistivity");

  const BulkProperties fe = bulkProperties(Substance::Iron, RoomTemperatureK);
  check(fe.debyeTemperatureK > 430.0 && fe.debyeTemperatureK < 500.0, "iron Debye temperature is near 470 K");
  check(fe.youngsModulusPa > 150e9 && fe.poissonRatio > 0.25 && fe.poissonRatio < 0.35,
        "iron elastic moduli follow from K, G and lattice density");
  check(fe.volumetricThermalExpansionPerK > 2.5e-5 && fe.volumetricThermalExpansionPerK < 4.5e-5,
        "iron Gruneisen expansion gives about 1.2e-5/K linear expansion");
  check(near(fe.electricalResistivityOhmM, IronRoomResistivityOhmMeters, 1e-20) &&
            near(electricalResistivityOhmMeters(Substance::Iron, RoomTemperatureK), 9.71e-8, 1e-20) &&
            fe.electricalResistivityOhmM > cu.electricalResistivityOhmM,
        "iron room-temperature resistivity is 9.71e-8 ohm metres and higher than copper");

  const BulkProperties qp = bulkProperties(Substance::Silica, RoomTemperatureK);
  check(qp.phase == MatterPhase::Solid && qp.debyeTemperatureK > 520.0 && qp.debyeTemperatureK < 620.0 &&
            qp.youngsModulusPa > 70e9 && qp.youngsModulusPa < 110e9,
        "alpha-quartz elastic Debye temperature and Young's modulus follow from the lattice");
  check(near(qp.heatCapacityJPerKgK, 740.0, 1e-6) && qp.volumetricThermalExpansionPerK > 2e-5 &&
            qp.volumetricThermalExpansionPerK < 5e-5 &&
            !std::isfinite(qp.electricalResistivityOhmM) && std::isinf(qp.viscosityPaS),
        "quartz heat capacity, expansion and non-conducting solid properties are consistent");
  check(std::isinf(electricalResistivityOhmMeters(Substance::Silica, RoomTemperatureK)) &&
            std::isinf(electricalResistivityOhmMeters(Substance::Water, RoomTemperatureK)),
        "silica and water are electrical insulators");

  // Debye heat capacity limits and temperature trends.
  const BulkProperties qCold = bulkProperties(Substance::Silica, 20.0);
  check(qCold.heatCapacityJPerKgK > 0.0 && qCold.heatCapacityJPerKgK < 0.05 * qp.heatCapacityJPerKgK,
        "Debye heat capacity falls as T^3 at low temperature");
  const BulkProperties cuHot = bulkProperties(Substance::Copper, 1000.0);
  check(cuHot.heatCapacityJPerKgK > cu.heatCapacityJPerKgK && cuHot.heatCapacityJPerKgK < 1.2 * cu.heatCapacityJPerKgK,
        "Debye heat capacity approaches the Dulong-Petit plateau");

  // Bloch-Gruneisen resistivity temperature dependence.
  const double cu300 = electricalResistivityOhmMeters(Substance::Copper, 300.0);
  const double cu400 = electricalResistivityOhmMeters(Substance::Copper, 400.0);
  const double cu100 = electricalResistivityOhmMeters(Substance::Copper, 100.0);
  check(cu400 > cu300 && cu300 > cu100 && cu100 > 0.0, "copper resistivity rises with temperature");
  check(near(cu.electricalTempCoeffPerK, 0.00392, 0.0005), "copper temperature coefficient is near 0.0039/K");
  const double cuLow = electricalResistivityOhmMeters(Substance::Copper, 10.0);
  const double cuLow2 = electricalResistivityOhmMeters(Substance::Copper, 20.0);
  check(cuLow2 / cuLow > 20.0 && cuLow2 / cuLow < 60.0, "low-temperature resistivity follows the Bloch-Gruneisen T^5 limit");
  check(std::isfinite(electricalResistivityOhmMeters(Substance::Copper, 1400.0)) &&
            std::isinf(electricalResistivityOhmMeters(Substance::Copper, 3000.0)) &&
            std::isinf(electricalResistivityOhmMeters(Substance::Copper, -5.0)),
        "liquid copper has finite resistivity and out-of-range temperatures return infinity");

  // Water density anomaly, ice expansion and liquid properties.
  const double rho0 = bulkProperties(Substance::Water, 274.15).densityKgM3;
  const double rho4 = bulkProperties(Substance::Water, 277.13).densityKgM3;
  const double rho20 = bulkProperties(Substance::Water, 293.15).densityKgM3;
  const double rho80 = bulkProperties(Substance::Water, 353.15).densityKgM3;
  check(rho4 > rho0 && rho4 > rho20 && rho0 > rho20 && rho20 > rho80 &&
            near(rho4, 1000.0, 1.0) && near(rho20, 998.2, 1.5),
        "liquid water density peaks near 4 C and falls toward boiling");
  const BulkProperties iceProps = bulkProperties(Substance::Water, 265.0);
  check(iceProps.phase == MatterPhase::Solid && iceProps.densityKgM3 > 890.0 && iceProps.densityKgM3 < 930.0 &&
            iceProps.densityKgM3 < rho0 * 0.93,
        "ice is about 9 percent less dense than liquid water at freezing");
  const BulkProperties waterProps = bulkProperties(Substance::Water, 293.15);
  check(waterProps.phase == MatterPhase::Liquid && near(waterProps.viscosityPaS, 1.002e-3, 2.5e-4) &&
            waterProps.surfaceTensionNPerM > 0.06 && waterProps.surfaceTensionNPerM < 0.09 &&
            near(waterProps.heatCapacityJPerKgK, 4182.0, 10.0),
        "liquid water viscosity, surface tension and heat capacity match reference values at 20 C");
  const BulkProperties waterHot = bulkProperties(Substance::Water, 353.15);
  check(waterHot.viscosityPaS < waterProps.viscosityPaS && waterHot.surfaceTensionNPerM < waterProps.surfaceTensionNPerM,
        "water viscosity and surface tension fall with temperature");
  check(bulkProperties(Substance::Water, 400.0).phase == MatterPhase::Gas,
        "water above the boiling point is a gas");

  // Granular sand properties from quartz grains and pore water.
  const SandProperties drySand = sandProperties(RoomTemperatureK, 0.0);
  const SandProperties dampSand = sandProperties(RoomTemperatureK, 0.5);
  const SandProperties wetSand = sandProperties(RoomTemperatureK, 1.0);
  const SandProperties frozenSand = sandProperties(265.0, 0.5);
  check(near(drySand.porosity, 0.4, 1e-9) && near(drySand.grainDensityKgM3, quartz.densityKgM3, 1e-9) &&
            drySand.bulkDensityKgM3 > 1550.0 && drySand.bulkDensityKgM3 < 1650.0,
        "dry sand bulk density follows from quartz grain density and 40 percent pore space");
  check(wetSand.bulkDensityKgM3 > drySand.bulkDensityKgM3 && wetSand.bulkDensityKgM3 > 1900.0 &&
            wetSand.bulkDensityKgM3 < 2050.0 && wetSand.waterMassPerM3 > 380.0 && wetSand.waterMassPerM3 < 420.0,
        "saturated sand adds pore water density to the quartz skeleton");
  check(near(drySand.angleOfReposeDeg, 33.0, 0.2) && dampSand.angleOfReposeDeg > drySand.angleOfReposeDeg &&
            wetSand.angleOfReposeDeg < drySand.angleOfReposeDeg &&
            drySand.cohesionPa == 0.0 && dampSand.cohesionPa > 0.0 && wetSand.cohesionPa == 0.0,
        "capillary bridges make damp sand more cohesive and steeper while dry and saturated sand have no cohesion");
  check(near(frozenSand.angleOfReposeDeg, drySand.angleOfReposeDeg, 0.2) && frozenSand.cohesionPa == 0.0,
        "frozen pore water gives no lubrication or capillary cohesion");
  check(dampSand.thermalConductivityWPerMK > drySand.thermalConductivityWPerMK &&
            wetSand.thermalConductivityWPerMK > dampSand.thermalConductivityWPerMK &&
            wetSand.heatCapacityJPerKgK > drySand.heatCapacityJPerKgK,
        "pore water raises sand thermal conductivity and heat capacity");

  // Enthalpy-based phase changes and thermal transport.
  ThermalBody iceBody(Substance::Water, 1.0, 273.15);
  check(iceBody.valid() && iceBody.phase() == MatterPhase::Solid && iceBody.meltedFraction() == 0.0 &&
            iceBody.enthalpyJ() > 0.0,
        "a water body at the melting point starts as pure solid");
  const double hBeforeMelt = iceBody.enthalpyJ();
  const double fusionJPerKg = bulkProperties(Substance::Water, 273.15).latentHeatFusionJPerKg;
  check(iceBody.addHeat(0.5 * fusionJPerKg) && near(iceBody.temperatureK(), 273.15, 1e-6) &&
            near(iceBody.meltedFraction(), 0.5, 1e-9) && near(iceBody.enthalpyJ() - hBeforeMelt, 0.5 * fusionJPerKg, 1e-6),
        "half the latent heat holds ice and water at 273.15 K with 50 percent melted");
  check(iceBody.addHeat(0.5 * fusionJPerKg + 100.0) && iceBody.temperatureK() > 273.15 &&
            iceBody.meltedFraction() == 1.0 && iceBody.phase() == MatterPhase::Liquid,
        "more heat completes melting and warms the liquid");
  const double hStart = iceBody.enthalpyJ();
  check(iceBody.addHeat(-100.0) && near(hStart - iceBody.enthalpyJ(), 100.0, 1e-6), "cooling removes exactly the added energy");
  check(!iceBody.addHeat(std::numeric_limits<double>::quiet_NaN()) && !iceBody.setTemperature(-1.0),
        "invalid heat or temperature leaves the thermal body unchanged");

  ThermalBody steamBody(Substance::Water, 1.0, 373.15);
  check(steamBody.phase() == MatterPhase::Gas && steamBody.vaporizedFraction() == 1.0,
        "water at the boiling point starts as pure gas");
  const double vaporJPerKg = bulkProperties(Substance::Water, 373.15).latentHeatVaporizationJPerKg;
  check(steamBody.addHeat(-0.25 * vaporJPerKg) && near(steamBody.temperatureK(), 373.15, 1e-6) &&
            near(steamBody.vaporizedFraction(), 0.75, 1e-9) && steamBody.phase() == MatterPhase::Gas,
        "removing a quarter of the vaporization heat condenses 25 percent at 373.15 K");

  ThermalBody copperBody(Substance::Copper, 1.0, 293.15);
  const double copperH0 = copperBody.enthalpyJ();
  check(copperBody.addHeat(1000.0) && near(copperBody.enthalpyJ() - copperH0, 1000.0, 1e-6) &&
            copperBody.temperatureK() > 293.15 && copperBody.temperatureK() < 300.0,
        "1000 J raises 1 kg of copper by about 2.6 K and conserves enthalpy");
  const double copperT0 = copperBody.temperatureK();
  check(copperBody.step(400.0, 10.0, 10.0, 0.0) && copperBody.temperatureK() > copperT0 &&
            copperBody.temperatureK() < 400.0 && copperBody.enthalpyJ() > copperH0 + 1000.0,
        "a lumped heat-conductance step warms copper toward ambient");
  const double copperH1 = copperBody.enthalpyJ();
  check(!copperBody.step(400.0, -1.0, 10.0) && copperBody.enthalpyJ() == copperH1 &&
            copperBody.step(400.0, 0.0, 10.0) && copperBody.enthalpyJ() == copperH1,
        "invalid or zero step time leaves the body unchanged");
  ThermalBody meltingCopper(Substance::Copper, 1.0, 1357.77);
  const double cuMelt = bulkProperties(Substance::Copper, 1357.77).latentHeatFusionJPerKg;
  check(meltingCopper.addHeat(0.5 * cuMelt) && near(meltingCopper.temperatureK(), 1357.77, 1e-6) &&
            near(meltingCopper.meltedFraction(), 0.5, 1e-9),
        "copper melts on its latent-heat plateau at 1084.6 C");
}

void testSandFlowPhysics() {
  using namespace sandbox;
  const SandFlowParameters sp = sandFlowParameters(RoomTemperatureK);
  bool matches = true;
  for (double s : { 0.0, 0.25, 0.5, 0.75, 1.0 }) {
    const SandProperties p = sandProperties(RoomTemperatureK, s);
    matches = matches && near(sandFrictionCoefficient(sp, s), p.frictionCoefficient, 1e-12) &&
              near(sandBulkDensityKgM3(sp, s), p.bulkDensityKgM3, 1e-9) &&
              near(sp.capillaryCohesionPa * 4.0 * s * (1.0 - s), p.cohesionPa, 1e-9);
  }
  check(matches, "sand flow friction and bulk-density curves match sandProperties at every saturation");
  check(sp.dryFrictionCoefficient > sp.saturatedFrictionCoefficient && sp.capillaryFrictionCoefficient > 0.2 &&
            sandFrictionCoefficient(sp, 0.5) > sandFrictionCoefficient(sp, 0.0) &&
            sandFrictionCoefficient(sp, 0.5) > sandFrictionCoefficient(sp, 1.0) &&
            near(std::atan(sandFrictionCoefficient(sp, 0.0)) * 180.0 / 3.14159265358979323846, 33.0, 0.5),
        "capillary water makes damp sand stronger while full saturation lubricates it");
  check(sp.dryBulkDensityKgM3 > 1550.0 && sp.dryBulkDensityKgM3 < 1650.0 &&
            sp.saturatedBulkDensityKgM3 > sp.dryBulkDensityKgM3 &&
            near(sandBulkDensityKgM3(sp, 1.0), sp.saturatedBulkDensityKgM3, 1e-9) &&
            near(sandBulkDensityKgM3(sp, 0.5), 0.5 * (sp.dryBulkDensityKgM3 + sp.saturatedBulkDensityKgM3), 1e-9),
        "sand bulk density rises linearly with pore water from the quartz lattice grain density");
  check(sp.wettingRatePerS > 0.1 && sp.wettingRatePerS < 3.0 && sp.dryingRatePerS > 0.005 &&
            sp.dryingRatePerS < 0.1 && sp.soakedDryingRatePerS > sp.dryingRatePerS &&
            sp.wettingRatePerS > sp.dryingRatePerS,
        "sand gives positive capillary soaking and Darcy drainage rates");
  const SandFlowParameters frozen = sandFlowParameters(265.0);
  check(sp.capillaryCohesionPa > 500.0 && sp.capillaryCohesionPa < 4000.0 &&
            near(sp.capillaryCohesionPa, sandProperties(RoomTemperatureK, 0.5).cohesionPa, 1e-9),
        "capillary cohesion peaks at half saturation from the water surface tension and grain size");
  check(frozen.capillaryFrictionCoefficient == 0.0 && frozen.capillaryCohesionPa == 0.0 &&
            frozen.wettingRatePerS == 0.0 && frozen.dryingRatePerS == 0.0 &&
            near(frozen.dryFrictionCoefficient, frozen.saturatedFrictionCoefficient, 1e-12) &&
            near(sandFrictionCoefficient(frozen, 0.5), frozen.dryFrictionCoefficient, 1e-12),
        "frozen pore water removes capillary cohesion and turns off soaking and drainage");

  // Headless 1D reproduction of sand.comp's conservative slope-exchange law: 64 cells of 5 cm with a heap in the
  // middle. Every edge exchange is equal and opposite, so the sand volume must never change.
  const double dx = 0.05;
  const int n = 64;
  auto runHeap = [&](double amplitude, double wetness, int steps) {
    const SandFlowParameters local = sandFlowParameters(RoomTemperatureK);
    const double stand = sandFrictionCoefficient(local, wetness);
    std::vector<double> h(n, 1.0), next(n, 1.0);
    const int centre = n / 2, halfWidth = 16;
    for (int i = 0; i < n; i++) {
      const int d = std::abs(i - centre);
      if (d < halfWidth) h[i] += amplitude * (1.0 - static_cast<double>(d) / halfWidth);
    }
    const double before = [&] {
      double sum = 0.0;
      for (double v : h) sum += v;
      return sum;
    }();
    for (int step = 0; step < steps; step++) {
      next = h;
      for (int i = 0; i < n; i++) {
        const int j = (i + 1 == n) ? 0 : i + 1;
        const double diff = h[j] - h[i];
        const double over = std::max(0.0, std::fabs(diff) - stand * dx);
        if (over == 0.0) continue;
        const double give = (diff > 0.0 ? 1.0 : -1.0) * over * 0.09;
        next[i] += give;
        next[j] -= give;
      }
      h.swap(next);
    }
    double after = 0.0, maxSlope = 0.0;
    for (int i = 0; i < n; i++) {
      after += h[i];
      const int j = (i + 1 == n) ? 0 : i + 1;
      maxSlope = std::max(maxSlope, std::fabs(h[j] - h[i]) / dx);
    }
    return std::pair<double, double>{ after - before, maxSlope };
  };
  // A 45 degree heap in dry sand relaxes until it is close to the 33 degree angle of repose, and no sand is lost.
  const std::pair<double, double> dryRelax = runHeap(0.8, 0.0, 12000);
  check(std::fabs(dryRelax.first) < 1e-9 && dryRelax.second < 0.75 && dryRelax.second > 0.4,
        "dry sand heap slumps toward its angle of repose and conserves volume");
  // A 38.7 degree heap stands in damp sand (capillary cohesion) but slumps in dry sand.
  const std::pair<double, double> dampHold = runHeap(0.6, 0.5, 4000);
  const std::pair<double, double> dryFall = runHeap(0.6, 0.0, 4000);
  check(std::fabs(dampHold.first) < 1e-9 && dampHold.second > 0.74 && dryFall.second < 0.75 &&
            dryFall.second < dampHold.second - 0.05 && std::fabs(dryFall.first) < 1e-9,
        "damp sand holds a slope steeper than dry sand can stand and both conserve volume");
  // A shallow 14 degree slope is below every angle of repose and does not move.
  const std::pair<double, double> flat = runHeap(0.2, 0.0, 1000);
  check(std::fabs(flat.first) < 1e-9 && flat.second <= 0.251, "a slope below the angle of repose stays still");
  // Wetness ODE used by sand.comp: soak under water at the derived wetting rate, drain at the derived drying rate.
  double wet = 0.0;
  wet = std::min(1.0, wet + 0.5 * sp.wettingRatePerS);
  const double soaked = wet;
  wet = std::max(0.0, wet - 10.0 * sp.soakedDryingRatePerS);
  check(soaked > 0.25 && soaked < 1.0 && wet < soaked && wet >= 0.0,
        "derived wetting and drainage rates update sand saturation without leaving 0..1");
  // Erosion shield used by sand.comp: capillary bridges make damp sand harder for moving water to stir and carry.
  auto shieldAt = [&](double s) {
    const double rho = sandBulkDensityKgM3(sp, s);
    const double cohesion = sp.capillaryCohesionPa * 4.0 * s * (1.0 - s);
    return 1.0 / (1.0 + cohesion / (rho * 9.80665 * 0.05));
  };
  check(shieldAt(0.5) < 0.5 * shieldAt(0.0) && near(shieldAt(0.0), 1.0, 1e-12) &&
            near(shieldAt(1.0), 1.0, 1e-12),
        "capillary cohesion strongly shields damp sand from water erosion but not dry or soaked sand");
}

void testWaterFlowPhysics() {
  using namespace sandbox;
  const WaterFlowParameters w1 = waterFlowParameters(274.15);
  const WaterFlowParameters w4 = waterFlowParameters(277.13);
  const WaterFlowParameters w20 = waterFlowParameters(RoomTemperatureK);
  const WaterFlowParameters w60 = waterFlowParameters(333.15);
  check(w4.phase == MatterPhase::Liquid && w4.densityKgM3 > w1.densityKgM3 && w4.densityKgM3 > w20.densityKgM3 &&
            near(w4.densityKgM3, 1000.0, 1.0),
        "liquid water density peaks near 4 C and is lower at 1 C and 20 C");
  const WaterFlowParameters curve = waterFlowParameters(RoomTemperatureK);
  check(near(waterCurveDensityKgM3(curve, 277.13), w4.densityKgM3, 0.05) &&
            near(waterCurveDensityKgM3(curve, 274.15), w1.densityKgM3, 0.2) &&
            near(waterCurveDensityKgM3(curve, 293.15), w20.densityKgM3, 0.05) &&
            waterCurveDensityKgM3(curve, 277.13) > waterCurveDensityKgM3(curve, 274.15) &&
            waterCurveDensityKgM3(curve, 277.13) > waterCurveDensityKgM3(curve, 293.15),
        "shader density curve matches the water model and has its maximum near 4 C");
  check(near(w20.viscosityPaS, 1.002e-3, 2.5e-4) && w1.viscosityPaS > 1.4 * w20.viscosityPaS &&
            w60.viscosityPaS < 0.7 * w20.viscosityPaS && w1.surfaceTensionNPerM > w20.surfaceTensionNPerM &&
            w20.surfaceTensionNPerM > w60.surfaceTensionNPerM,
        "water viscosity and surface tension rise as water cools toward freezing");
  const WaterFlowParameters ice = waterFlowParameters(265.0);
  check(ice.phase == MatterPhase::Solid && waterFlowParameters(400.0).phase == MatterPhase::Gas &&
            ice.iceDensityKgM3 > 890.0 && ice.iceDensityKgM3 < 930.0 && ice.iceExpansionRatio > 1.08 &&
            ice.iceExpansionRatio < 1.10 && near(w4.densityKgM3 / ice.iceDensityKgM3, ice.iceExpansionRatio, 1e-3),
        "ice Ih is about 9 percent less dense than liquid water and expands on freezing");
  check(ice.freezeRatePerS > 0.2 && ice.meltRatePerS == 0.0 && w20.freezeRatePerS == 0.0 &&
            w20.meltRatePerS > 0.0 && near(ice.latentHeatFusionJPerKg, 333500.0, 1500.0) &&
            near(waterFlowParameters(273.15).meltingPointK, 273.15, 1e-6) &&
            near(waterFlowParameters(273.15).boilingPointK, 373.15, 1e-6),
        "water freezes below its melting point, melts above it, and carries the model latent heat");
  // Ice floats because its density is lower: the mass ratio rho_ice / rho_water gives the submerged fraction.
  check(near(ice.iceDensityKgM3 / w4.densityKgM3, 0.92, 0.01),
        "ice Ih floats with about 8 percent of its volume above water");
  // Headless reproduction of water.comp's bottom-friction damping: cold, more viscous water slows faster.
  auto damped = [&](double temperatureK) {
    const WaterFlowParameters p = waterFlowParameters(temperatureK);
    const double ratio = p.viscosityPaS / p.referenceViscosityPaS;
    double u = 1.0;
    const double dt = 1.0 / 240.0, g = 9.80665, h = 0.05, sp = 1.0;
    for (int i = 0; i < 240; i++)
      u /= 1.0 + dt * g * 0.00035 * ratio * sp / std::pow(std::max(h, 2e-3), 4.0 / 3.0);
    return u;
  };
  const double uCold = damped(274.15), uRoom = damped(293.15), uHot = damped(333.15);
  check(uCold < uRoom && uRoom < uHot && uHot > 0.5 && uCold > 0.0,
        "viscosity-derived bottom friction damps cold water more and hot water less");
}

void testLavaPhysics() {
  using namespace sandbox;

  // Basalt is the rock substance for gravel, stone shards and lava; forsterite gives its atomic scale.
  Substance mapped = Substance::Copper;
  check(substanceForMaterial(Material::Gravel, mapped) && mapped == Substance::Basalt &&
            substanceForMaterial(Material::StoneShard, mapped) && mapped == Substance::Basalt &&
            substanceForMaterial(Material::Lava, mapped) && mapped == Substance::Basalt,
        "gravel, stone shards and lava map to basalt atomic properties");
  const LatticeGeometry basalt = latticeGeometry(Substance::Basalt);
  check(near(basalt.densityKgM3, 3052.0, 10.0) && near(basalt.molarMassKgPerMol, 0.140691, 1e-5) &&
            near(basalt.formulaUnitsPerCell, 2.0, 1e-9) && near(basalt.atomsPerCell, 14.0, 1e-9),
        "basalt lattice gives two Mg2SiO4 units per cell and about 3052 kg/m3");
  check(near(basalt.bondsPerCell, 8.0, 1e-9) && near(basalt.nearestBondLengthM, 1.60e-10, 2e-12),
        "each SiO4 tetrahedron has four Si-O bonds near 1.60 A");
  const BulkProperties basaltRoom = bulkProperties(Substance::Basalt, RoomTemperatureK);
  check(basaltRoom.phase == MatterPhase::Solid && basaltRoom.debyeTemperatureK > 300.0 &&
            basaltRoom.debyeTemperatureK < 700.0 && near(basaltRoom.heatCapacityJPerKgK, 900.0, 1e-6) &&
            std::isinf(basaltRoom.viscosityPaS),
        "solid basalt has rock-like elastic, thermal and insulating properties");

  const LavaFlowParameters lava = lavaFlowParameters(1450.0);
  const LavaFlowParameters hotter = lavaFlowParameters(1600.0);
  const LavaFlowParameters cooler = lavaFlowParameters(1400.0);
  const LavaFlowParameters solidLava = lavaFlowParameters(1200.0);
  const WaterFlowParameters water = waterFlowParameters(RoomTemperatureK);
  check(lava.phase == MatterPhase::Liquid && near(lava.temperatureK, 1450.0, 1e-9) &&
            lava.densityKgM3 > 2400.0 && lava.densityKgM3 < 2800.0,
        "lava at 1450 K is a liquid basalt melt with a rock-like density");
  check(lava.viscosityPaS > 50.0 && lava.viscosityPaS < 2000.0 && lava.viscosityPaS > 1.0e5 * water.viscosityPaS &&
            lava.surfaceTensionNPerM > 0.20 && lava.surfaceTensionNPerM < 0.40 && lava.latentHeatFusionJPerKg > 3.0e5,
        "lava is hundreds of thousands of times more viscous than water and carries basaltic latent heat");
  check(hotter.viscosityPaS < lava.viscosityPaS && lava.viscosityPaS < cooler.viscosityPaS &&
            hotter.surfaceTensionNPerM < lava.surfaceTensionNPerM,
        "hotter lava is less viscous and has lower surface tension");
  check(solidLava.phase == MatterPhase::Solid && solidLava.freezeRatePerS > 0.0 && solidLava.meltRatePerS == 0.0 &&
            lava.freezeRatePerS == 0.0 && lava.meltRatePerS > 0.0,
        "lava freezes below its solidus and melts above it");
  check(lava.solidDensityKgM3 > lava.densityKgM3 && lava.solidExpansionRatio > 0.90 &&
            lava.solidExpansionRatio < 1.0 && near(lava.referenceTemperatureK, 1473.15, 1e-9) &&
            near(lava.referenceViscosityPaS, 250.0, 0.5),
        "solid basalt is denser than its melt and the reference viscosity is anchored at 1200 C");

  // Organic contact: lava is far hotter than the ignition points of grass and wood.
  const OrganicIgnition grass = lavaOrganicContact(1450.0, OrganicFuel::Grass, 0.0);
  const OrganicIgnition wood = lavaOrganicContact(1450.0, OrganicFuel::Wood, 0.0);
  const OrganicIgnition wetGrass = lavaOrganicContact(1450.0, OrganicFuel::Grass, 1.0);
  const OrganicIgnition cold = lavaOrganicContact(500.0, OrganicFuel::Grass, 0.0);
  check(grass.ignites && wood.ignites && grass.ignitionTimeS < wood.ignitionTimeS &&
            grass.ignitionTimeS > 0.0 && grass.ignitionTimeS < 0.5 && wood.ignitionTimeS < 1.0,
        "lava ignites grass faster than wood");
  check(grass.charRatePerS > wood.charRatePerS && wetGrass.ignites &&
            wetGrass.ignitionTimeS > grass.ignitionTimeS && wetGrass.charRatePerS < grass.charRatePerS,
        "wet organic matter takes longer to catch and burns more slowly");
  check(!cold.ignites && cold.ignitionTimeS == 0.0 && !lavaOrganicContact(1450.0, OrganicFuel::None).ignites &&
            grass.heatFluxWPerM2 > 10000.0,
        "cold rock does not ignite fuel and lava throws strong radiant heat");

  // Water quenches lava: steam forms and the melt freezes to basalt crust.
  const LavaWaterContact quench = lavaWaterContact(1.0, 1450.0, 0.15, RoomTemperatureK);
  check(quench.contact && quench.steamMassKg > 0.10 && quench.steamMassKg <= 0.15 + 1e-9 &&
            quench.lavaSolidified && quench.quenchedFraction > 0.5 &&
            quench.finalLavaTemperatureK >= quench.finalWaterTemperatureK,
        "a splash of water flashes to steam and freezes most of the lava into crust");
  const LavaWaterContact flood = lavaWaterContact(1.0, 1450.0, 1.0, RoomTemperatureK);
  check(flood.contact && flood.steamMassKg > 0.0 && flood.quenchedFraction > 0.0 &&
            flood.finalLavaTemperatureK < 1450.0 && flood.finalWaterTemperatureK > RoomTemperatureK,
        "a larger water contact cools the lava and heats the water without losing energy");
  const LavaWaterContact ice = lavaWaterContact(1.0, 1450.0, 0.2, 253.0);
  check(ice.contact && ice.steamMassKg > 0.0 && ice.quenchedFraction > 0.5 && ice.lavaSolidified,
        "lava on ice melts and boils the ice and freezes into basalt");
  const LavaWaterContact coldLava = lavaWaterContact(1.0, 1200.0, 0.1, RoomTemperatureK);
  const LavaWaterContact bad = lavaWaterContact(0.0, 1450.0, 0.1, RoomTemperatureK);
  check(!coldLava.contact && !coldLava.lavaSolidified && !bad.contact,
        "solid basalt does not quench into lava and invalid contact leaves the result empty");
}

void testPowerGridTemperature() {
  using namespace sandbox;
  RadiusWorld world(120000.0, 0);
  std::string err;
  PowerGrid grid;
  GridNode source = gridNodeAt(gridAnchor(0.0, 0.0), GridNodeKind::VoltageSource);
  source.volts = 12.0;
  GridNode load = gridNodeAt(gridAnchor(0.005, 0.0), GridNodeKind::Load);
  load.resistanceOhms = 10.0;
  load.maxCurrentAmps = 100.0;
  check(grid.addNode(source, &err) && grid.addNode(load, &err), "temperature grid adds source and load");
  if (source.id == 0 || load.id == 0) return;
  uint64_t copperWire = 0, ironWire = 0;
  check(addGridWireWithArea(grid, source.id, load.id, Conductor::Copper, 1e-6, 1000.0, &copperWire) &&
            addGridWireWithArea(grid, source.id, load.id, Conductor::Iron, 1e-6, 1000.0, &ironWire),
        "temperature grid adds copper and iron wires");
  if (copperWire == 0 || ironWire == 0) return;
  check(grid.conductorTemperatureK() == RoomTemperatureK && grid.ensureSolved(world, &err),
        "grid defaults to room-temperature conductor resistivity and solves");
  const GridWireResult* cuRoom = grid.wireResult(copperWire);
  const GridWireResult* feRoom = grid.wireResult(ironWire);
  if (cuRoom == nullptr || feRoom == nullptr) {
    check(false, "room-temperature grid results are present");
    return;
  }
  const double cuRoomResistance = cuRoom->resistanceOhms;
  const double feRoomResistance = feRoom->resistanceOhms;
  const double cuRoomResistivity = cuRoom->resistivityOhmMeters;
  const double feRoomResistivity = feRoom->resistivityOhmMeters;
  const double cuWireLength = cuRoom->lengthMeters;
  const double feWireLength = feRoom->lengthMeters;
  check(near(cuRoom->resistivityOhmMeters, 1.68e-8, 1e-20) && near(feRoom->resistivityOhmMeters, 9.71e-8, 1e-20) &&
            cuRoom->conductorTemperatureK == RoomTemperatureK,
        "default grid wires use the room-temperature copper and iron resistivities");

  check(grid.setConductorTemperatureK(400.0, &err) && grid.dirty() && grid.conductorTemperatureK() == 400.0,
        "changing conductor temperature marks the grid dirty");
  check(grid.ensureSolved(world, &err), "the hot grid solves");
  const GridWireResult* cuHot = grid.wireResult(copperWire);
  const GridWireResult* feHot = grid.wireResult(ironWire);
  if (cuHot == nullptr || feHot == nullptr) {
    check(false, "hot grid results are present");
    return;
  }
  check(cuHot->conductorTemperatureK == 400.0 &&
            near(cuHot->resistivityOhmMeters, electricalResistivityOhmMeters(Substance::Copper, 400.0), 1e-20) &&
            near(feHot->resistivityOhmMeters, electricalResistivityOhmMeters(Substance::Iron, 400.0), 1e-20) &&
            cuHot->resistivityOhmMeters > cuRoomResistivity &&
            feHot->resistivityOhmMeters > feRoomResistivity,
        "grid wire resistivity follows the lattice Bloch-Gruneisen model at 400 K");
  const double expectedCuHot = electricalResistivityOhmMeters(Substance::Copper, 400.0) * cuWireLength / 1e-6;
  const double expectedFeHot = electricalResistivityOhmMeters(Substance::Iron, 400.0) * feWireLength / 1e-6;
  check(near(cuHot->resistanceOhms, expectedCuHot, 1e-9 * expectedCuHot) &&
            near(feHot->resistanceOhms, expectedFeHot, 1e-9 * expectedFeHot) &&
            cuHot->resistanceOhms > cuRoomResistance * 1.15 && feHot->resistanceOhms > feRoomResistance * 1.15,
        "hot wire resistance is rho(T) * L / A and rises above the room-temperature value");

  check(!grid.setConductorTemperatureK(0.0, &err) && !grid.setConductorTemperatureK(-10.0, &err) &&
            !grid.setConductorTemperatureK(3000.0, &err) && !grid.setConductorTemperatureK(std::numeric_limits<double>::infinity(), &err) &&
            grid.conductorTemperatureK() == 400.0,
        "invalid or above-boiling conductor temperatures are rejected without changing the grid");
  check(grid.ensureSolved(world, &err) && grid.wireResult(copperWire) != nullptr &&
            near(grid.wireResult(copperWire)->resistivityOhmMeters, electricalResistivityOhmMeters(Substance::Copper, 400.0), 1e-20),
        "a rejected temperature change leaves the solved grid and its cache consistent");
  check(grid.setConductorTemperatureK(RoomTemperatureK, &err) && grid.ensureSolved(world, &err) &&
            near(grid.wireResult(copperWire)->resistanceOhms, cuRoomResistance, 1e-9 * cuRoomResistance) &&
            near(grid.wireResult(ironWire)->resistanceOhms, feRoomResistance, 1e-9 * feRoomResistance),
        "returning to room temperature restores the original wire resistances");
}

void testPowerGridWireThermal() {
  using namespace sandbox;
  constexpr double Pi = 3.14159265358979323846;
  RadiusWorld world(120000.0, 0);
  std::string err;
  PowerGrid grid;
  GridNode source = gridNodeAt(gridAnchor(0.0, 0.0), GridNodeKind::VoltageSource);
  source.volts = 100.0;
  GridNode load = gridNodeAt(gridAnchor(0.0005, 0.0), GridNodeKind::Load);
  load.resistanceOhms = 0.02;
  load.maxCurrentAmps = 1e6;
  check(grid.addNode(source, &err) && grid.addNode(load, &err), "wire thermal grid adds source and load");
  if (source.id == 0 || load.id == 0) return;
  const double area = 2e-4;
  uint64_t copperWire = 0, ironWire = 0;
  check(addGridWireWithArea(grid, source.id, load.id, Conductor::Copper, area, 1e6, &copperWire) &&
            addGridWireWithArea(grid, source.id, load.id, Conductor::Iron, area, 1e6, &ironWire),
        "wire thermal grid adds copper and iron wires with their own geometry");
  if (copperWire == 0 || ironWire == 0) return;
  check(grid.ensureSolved(world, &err), "wire thermal grid solves before heating");
  const GridWireResult* cuRoom = grid.wireResult(copperWire);
  const GridWireResult* feRoom = grid.wireResult(ironWire);
  if (cuRoom == nullptr || feRoom == nullptr) {
    check(false, "wire thermal room results are present");
    return;
  }
  const double cuRoomResistance = cuRoom->resistanceOhms, feRoomResistance = feRoom->resistanceOhms;
  const double cuLength = cuRoom->lengthMeters, feLength = feRoom->lengthMeters;
  const double cuHeat = cuRoom->heatWatts, feHeat = feRoom->heatWatts;
  check(cuRoom->conductorTemperatureK == RoomTemperatureK && feRoom->conductorTemperatureK == RoomTemperatureK &&
            cuHeat > 0.0 && feHeat > 0.0,
        "wire thermal grid starts at room temperature with Joule heat in both wires");

  const int solvesBefore = static_cast<int>(grid.solveCount());
  check(!grid.stepWireThermal(world, -1.0, RoomTemperatureK, 8.0, &err) &&
            !grid.stepWireThermal(world, std::numeric_limits<double>::infinity(), RoomTemperatureK, 8.0, &err) &&
            !grid.stepWireThermal(world, 1.0, -1.0, 8.0, &err) &&
            !grid.stepWireThermal(world, 1.0, RoomTemperatureK, -1.0, &err) &&
            grid.solved() && !grid.dirty() && static_cast<int>(grid.solveCount()) == solvesBefore,
        "invalid wire thermal steps are rejected without changing the solved grid");
  check(grid.stepWireThermal(world, 0.0, RoomTemperatureK, 8.0, &err) && grid.solved() && !grid.dirty(),
        "a zero-duration wire thermal step is a clean no-op");

  check(grid.stepWireThermal(world, 1.0, RoomTemperatureK, 8.0, &err) && grid.dirty() && !grid.solved() &&
            grid.wireResult(copperWire) == nullptr && grid.wireResult(ironWire) == nullptr,
        "a thermal step heats the wires and dirty-marks the grid for a new resistance solve");
  double cuTemp = 0.0, feTemp = 0.0, unknownTemp = 0.0;
  const bool cuKnown = grid.wireTemperatureK(copperWire, cuTemp);
  const bool feKnown = grid.wireTemperatureK(ironWire, feTemp);
  check(cuKnown && feKnown && !grid.wireTemperatureK(999999, unknownTemp) && cuTemp > RoomTemperatureK &&
            feTemp > RoomTemperatureK,
        "each wire keeps its own temperature after the thermal step");

  ThermalBody cuBody(Substance::Copper, bulkProperties(Substance::Copper, RoomTemperatureK).densityKgM3 * area * cuLength,
                     RoomTemperatureK);
  cuBody.step(RoomTemperatureK, 1.0, 8.0 * 2.0 * std::sqrt(Pi * area) * cuLength, cuHeat);
  ThermalBody feBody(Substance::Iron, bulkProperties(Substance::Iron, RoomTemperatureK).densityKgM3 * area * feLength,
                     RoomTemperatureK);
  feBody.step(RoomTemperatureK, 1.0, 8.0 * 2.0 * std::sqrt(Pi * area) * feLength, feHeat);
  check(near(cuTemp, cuBody.temperatureK(), 1e-9) && near(feTemp, feBody.temperatureK(), 1e-9),
        "wire heating matches a ThermalBody step with lattice density, heat capacity and surface cooling");

  check(grid.ensureSolved(world, &err), "the heated wire grid solves with its new temperatures");
  const GridWireResult* cuHot = grid.wireResult(copperWire);
  const GridWireResult* feHot = grid.wireResult(ironWire);
  if (cuHot == nullptr || feHot == nullptr) {
    check(false, "heated wire results are present");
    return;
  }
  check(near(cuHot->conductorTemperatureK, cuTemp, 1e-9) && near(feHot->conductorTemperatureK, feTemp, 1e-9) &&
            cuHot->resistanceOhms > cuRoomResistance && feHot->resistanceOhms > feRoomResistance &&
            near(cuHot->resistivityOhmMeters, electricalResistivityOhmMeters(Substance::Copper, cuTemp), 1e-20) &&
            near(feHot->resistivityOhmMeters, electricalResistivityOhmMeters(Substance::Iron, feTemp), 1e-20),
        "each hot wire derives its own resistance from its temperature through the lattice resistivity model");
  check(near(cuHot->resistanceOhms, cuHot->resistivityOhmMeters * cuLength / area, 1e-9 * cuRoomResistance) &&
            near(feHot->resistanceOhms, feHot->resistivityOhmMeters * feLength / area, 1e-9 * feRoomResistance),
        "wire resistance stays rho(T) * L / A after heating");
  const double cuHotTemp = cuHot->conductorTemperatureK, feHotTemp = feHot->conductorTemperatureK;

  check(grid.setSource(source.id, 0.0, 0.0, 1e6, &err) && grid.ensureSolved(world, &err) &&
            near(grid.wireResult(copperWire)->heatWatts, 0.0, 1e-12) &&
            grid.stepWireThermal(world, 1000.0, RoomTemperatureK, 8.0, &err) && grid.ensureSolved(world, &err),
        "with no current the wires cool and re-solve");
  check(grid.wireResult(copperWire)->conductorTemperatureK < cuHotTemp &&
            grid.wireResult(ironWire)->conductorTemperatureK < feHotTemp &&
            grid.wireResult(copperWire)->conductorTemperatureK >= RoomTemperatureK,
        "Joule heating stops and every wire loses heat to the room");
  check(grid.setConductorTemperatureK(RoomTemperatureK, &err) && grid.ensureSolved(world, &err) &&
            near(grid.wireResult(copperWire)->resistanceOhms, cuRoomResistance, 1e-9 * cuRoomResistance) &&
            near(grid.wireResult(ironWire)->resistanceOhms, feRoomResistance, 1e-9 * feRoomResistance),
        "the uniform conductor temperature setter still resets all wire resistances");
}

void testPowerGridGeneratorLoop() {
  using namespace sandbox;
  RadiusWorld world(120000.0, 0);
  std::string err;
  PowerGrid grid;
  // the buildable generator in survival_power.inc: 12 V source, 0.30 ohm load, 18 m of 1 mm^2 copper
  GridNode source = gridNodeAt(gridAnchor(0.0, 0.0, 0.30), GridNodeKind::VoltageSource);
  source.volts = 12.0;
  source.internalResistanceOhms = 0.0;
  source.maxCurrentAmps = 0.0;
  GridNode load = gridNodeAt(gridAnchor(0.0, 0.0, 18.30), GridNodeKind::Load);
  load.resistanceOhms = 0.30;
  load.maxCurrentAmps = 1000.0;
  check(grid.addNode(source, &err) && grid.addNode(load, &err), "generator loop adds its source and load");
  if (source.id == 0 || load.id == 0) return;
  GridWire wire;
  wire.body = source.body;
  wire.a = source.id;
  wire.b = load.id;
  wire.conductor = Conductor::Copper;
  wire.crossSectionM2 = 1.0e-6;
  wire.maxCurrentAmps = 1000.0;
  check(grid.addWire(wire, &err), "generator loop adds its copper coil");
  if (wire.id == 0) return;
  check(grid.ensureSolved(world, &err), "generator loop solves at room temperature");
  const GridWireResult* wr = grid.wireResult(wire.id);
  const GridNodeResult* lr = grid.nodeResult(load.id);
  if (wr == nullptr || lr == nullptr) {
    check(false, "generator loop room results are present");
    return;
  }
  const double rWireRoom = conductorResistivityOhmMeters(Conductor::Copper, RoomTemperatureK) * 18.0 / 1.0e-6;
  const double full = 12.0 * 12.0 * 0.30 / ((0.30 + rWireRoom) * (0.30 + rWireRoom));
  check(near(wr->lengthMeters, 18.0, 1e-6) && near(lr->heatWatts / full, 1.0, 1e-9),
        "the generator coil is 18 m and carries the full load when cold");

  const double dt = 1.0 / 60.0;
  double outputAt30 = 0.0, tempAt30 = 0.0;
  bool loopOk = true;
  for (int i = 0; i < 30 * 60; i++) {
    if (!grid.stepWireThermal(world, dt, RoomTemperatureK, DefaultWireCoolingWPerM2K, &err) ||
        !grid.ensureSolved(world, &err)) {
      loopOk = false;
      break;
    }
    wr = grid.wireResult(wire.id);
    lr = grid.nodeResult(load.id);
    if (wr == nullptr || lr == nullptr) {
      loopOk = false;
      break;
    }
    outputAt30 = lr->heatWatts / full;
    tempAt30 = wr->conductorTemperatureK;
  }
  check(loopOk, "the generator loop steps and re-solves each tick");
  check(tempAt30 > RoomTemperatureK + 20.0 && outputAt30 < 0.92 && outputAt30 > 0.4,
        "after 30 s the hot coil raises resistance and cuts the generator output");

  check(grid.setSource(source.id, 0.0, 0.0, 0.0, &err) && grid.ensureSolved(world, &err) &&
            grid.stepWireThermal(world, 60.0, RoomTemperatureK, DefaultWireCoolingWPerM2K, &err) &&
            grid.ensureSolved(world, &err),
        "a stopped generator lets its coil cool");
  wr = grid.wireResult(wire.id);
  lr = grid.nodeResult(load.id);
  if (wr == nullptr || lr == nullptr) return;
  check(wr->conductorTemperatureK < tempAt30 && near(lr->heatWatts, 0.0, 1e-12),
        "with the source off the coil loses heat and the load gets no power");
  check(grid.setSource(source.id, 12.0, 0.0, 0.0, &err) && grid.ensureSolved(world, &err),
        "the generator can start again after cooling");
  wr = grid.wireResult(wire.id);
  lr = grid.nodeResult(load.id);
  if (wr == nullptr || lr == nullptr) return;
  check(lr->heatWatts / full > outputAt30 && wr->conductorTemperatureK < tempAt30,
        "a cooler coil gives more power than a hot one");
}

void testEphemeris() {
  using namespace sandbox::ephemeris;

  // Kepler's equation: M = E - e sin E, with three Newton steps
  for (double e : { 0.0, 0.0549, 0.12 }) {
    for (double M : { 0.0, 0.7, 2.5, 4.9 }) {
      const double E = solveKepler(M, e, 3), m = std::fmod(M, 2.0 * PI);
      check(std::fabs(E - e * std::sin(E) - m) < 1e-12, "three Kepler steps solve M = E - e sin E");
    }
  }

  // Earth-like default: perigee is 5.49% closer than the mean distance, apogee 5.49% farther
  KeplerOrbit orbit = moonOrbit(1.0e7, 1000.0);
  orbit.meanAnomalyAtEpochRad = 0.0;
  const OrbitState perigee = orbitState(orbit, 0.0), apogee = orbitState(orbit, 500.0);
  check(near(orbit.eccentricity, 0.0549, 1e-12), "the default moon eccentricity is Earth-like");
  check(near(perigee.radiusM, orbit.semiMajorAxisM * (1.0 - orbit.eccentricity), 1e-3) &&
            near(apogee.radiusM, orbit.semiMajorAxisM * (1.0 + orbit.eccentricity), 1e-3),
        "the ellipse reaches a(1-e) at perigee and a(1+e) at apogee");
  const double vPerigee = length(perigee.velocityMps), vApogee = length(apogee.velocityMps);
  check(vPerigee > vApogee * 1.10, "the moon moves faster at perigee than at apogee");

  KeplerOrbit flat = orbit;
  flat.inclinationRad = 0.0;
  flat.eccentricity = 0.0;
  flat.argumentOfPeriapsisRad = 0.0;
  flat.meanAnomalyAtEpochRad = 0.0;
  const Vec3 p0 = orbitState(flat, 0.0).positionM, p1 = orbitState(flat, 1000.0).positionM,
             p2 = orbitState(flat, 250.0).positionM;
  check(near(dot(unit(p0), unit(p1)), 1.0, 1e-12), "a circular orbit repeats after one period");
  check(near(dot(unit(p0), unit(p2)), 0.0, 1e-12), "a quarter period turns a circular orbit by 90 degrees");

  // Inclination tilts the orbit out of the reference plane
  double maxY = 0.0;
  for (int i = 0; i < 720; i++) maxY = std::max(maxY, std::fabs(orbitState(orbit, orbit.periodS * i / 720.0).positionM.y));
  const double tiltLimit = orbit.semiMajorAxisM * (1.0 + orbit.eccentricity) * std::sin(orbit.inclinationRad);
  check(maxY > 0.5 * tiltLimit && maxY <= tiltLimit + 1e-3 && near(orbit.inclinationRad, 5.145 * DEG, 1e-12),
        "the lunar orbit is tilted by 5.145 degrees");

  // Node precession turns the line of nodes over time
  KeplerOrbit precessing = flat;
  precessing.nodePrecessionRadPerS = PI / 1000.0;
  const Vec3 q0 = orbitState(precessing, 0.0).positionM, q1 = orbitState(precessing, 1000.0).positionM;
  check(near(dot(unit(q0), unit(q1)), -1.0, 1e-9),
        "node precession turns the ascending node after one period");

  // Phases: one dot product, -s . m
  const PhaseState newMoon = moonPhase({ 1, 0, 0 }, { 1, 0, 0 }),
                   fullMoon = moonPhase({ 1, 0, 0 }, { -1, 0, 0 }),
                   quarter = moonPhase({ 1, 0, 0 }, { 0, 0, 1 });
  check(near(newMoon.cosPhase, -1.0, 1e-12) && near(newMoon.illuminatedFraction, 0.0, 1e-12),
        "new moon has cos phase -1 and illuminated fraction 0");
  check(near(newMoon.planetSunlitFromMoon, 1.0, 1e-12), "the planet is fully lit as seen from a new moon");
  check(near(fullMoon.cosPhase, 1.0, 1e-12) && near(fullMoon.illuminatedFraction, 1.0, 1e-12),
        "full moon has cos phase 1 and illuminated fraction 1");
  check(near(fullMoon.planetSunlitFromMoon, 0.0, 1e-12), "the planet is dark as seen from a full moon");
  check(near(quarter.illuminatedFraction, 0.5, 1e-12), "a quarter moon is half illuminated");

  // Real astronomical values: Earth, Moon and Sun at the mean Moon distance.
  KeplerOrbit realMoon = moonOrbit();
  check(near(realMoon.semiMajorAxisM, kMoonSemiMajorAxisM, 0.0) && near(realMoon.eccentricity, kMoonEccentricity, 1e-15) &&
            near(kSunDistanceM, kAuM, 0.0),
        "default moon orbit and sunlight use real Earth-Moon-Sun scales");
  check(near(std::asin(kMoonRadiusM / kMoonSemiMajorAxisM), 0.0045198, 1e-6) &&
            near(std::asin(kSunRadiusM / kSunDistanceM), 0.0046546, 1e-6),
        "real Moon and Sun angular radii straddle each other near mean distance");

  // Lunar eclipse: Earth's anti-solar shadow cone at the real Moon distance.
  const double Rp = kEarthRadiusM, Rm = kMoonRadiusM, Rs = kSunRadiusM, Ds = kSunDistanceM, dMoon = kMoonSemiMajorAxisM;
  const Vec3 sun{ 1, 0, 0 }, moon{ -dMoon, 0, 0 };
  const ShadowCone umbra = lunarShadow(moon, sun, Rp, Rm, Rs, Ds);
  const double rPen = Rp + dMoon * (Rs + Rp) / Ds, rUmb = Rp - dMoon * (Rs - Rp) / Ds;
  check(umbra.active && near(umbra.distanceAlongAntiSunM, dMoon, 1e-6) && near(umbra.perpendicularOffsetM, 0.0, 1e-9),
        "the anti-solar shadow axis is measured from Earth");
  check(near(umbra.penumbraRadiusM, rPen, 1e-6) && near(umbra.umbraRadiusM, rUmb, 1e-6) && rUmb > Rm,
        "penumbra and umbra radii follow the real Earth-Sun cone formulas");
  check(near(umbra.umbraCoverage, 1.0, 1e-12) && near(umbra.penumbraCoverage, 1.0, 1e-12),
        "the real Moon on the shadow axis is fully inside Earth's umbra");
  const ShadowCone edge = lunarShadow({ -dMoon, rUmb + 0.5 * Rm, 0 }, sun, Rp, Rm, Rs, Ds);
  check(near(edge.umbraCoverage, 0.25, 1e-9) && edge.penumbraCoverage > 0.9,
        "umbra coverage changes smoothly across the Moon's disc");
  const ShadowCone outside = lunarShadow({ -dMoon, rPen + Rm + 1.0, 0 }, sun, Rp, Rm, Rs, Ds);
  check(outside.umbraCoverage == 0.0 && outside.penumbraCoverage == 0.0,
        "a Moon outside the penumbra receives full sunlight");
  check(!lunarShadow({ dMoon, 0, 0 }, sun, Rp, Rm, Rs, Ds).active,
        "there is no lunar eclipse on the sunward side of Earth");

  // Solar eclipse: total near lunar perigee, annular near apogee, partial off axis.
  const double dPerigee = kMoonSemiMajorAxisM * (1.0 - kMoonEccentricity);
  const double dApogee = kMoonSemiMajorAxisM * (1.0 + kMoonEccentricity);
  const SolarEclipse total = solarEclipse({ 0, 0, 0 }, { dPerigee, 0, 0 }, sun, Rm, Rs, Ds);
  check(total.total && near(total.totalFactor, 1.0, 1e-9) && near(total.coverage, 1.0, 1e-9),
        "the real Moon at perigee covers the Sun completely");
  const SolarEclipse annular = solarEclipse({ 0, 0, 0 }, { dApogee, 0, 0 }, sun, Rm, Rs, Ds);
  const double areaRatio = (std::asin(Rm / dApogee) / std::asin(Rs / Ds));
  check(annular.annular && near(annular.annularFactor, 1.0, 1e-9) &&
            near(annular.coverage, areaRatio * areaRatio, 0.01),
        "the real Moon at apogee leaves the Sun's ring of fire");
  const double dm = kMoonSemiMajorAxisM, sep = 0.5 * (std::asin(Rm / dm) + std::asin(Rs / Ds));
  const SolarEclipse partial =
      solarEclipse({ 0, 0, 0 }, { dm * std::cos(sep), dm * std::sin(sep), 0 }, sun, Rm, Rs, Ds);
  check(!partial.total && !partial.annular && partial.coverage > 0.15 && partial.coverage < 0.85,
        "an off-axis real Moon makes a partial solar eclipse");
  check(solarEclipse({ 0, 0, 0 }, { -dm, 0, 0 }, sun, Rm, Rs, Ds).coverage == 0.0,
        "there is no solar eclipse when the Moon is opposite the Sun");
}

void testSeasons() {
  using namespace sandbox::seasons;
  using namespace std::chrono;
  auto utcOf = [](int y, unsigned m, unsigned d, int h = 0, int mi = 0, int s = 0) {
    const sys_days sd = sys_days(year_month_day(year(y), month(m), day(d)));
    return duration<double>(sd.time_since_epoch()).count() + h * 3600.0 + mi * 60.0 + s;
  };

  check(near(OBLIQUITY_DEG, 23.5, 1e-12) && near(OBLIQUITY_RAD, 23.5 * DEG, 1e-6), "axial tilt is 23.5 degrees");

  // real Gregorian day, month and leap-year lengths
  const UtcCalendar epoch = utcCalendar(0.0);
  check(epoch.year == 1970 && epoch.month == 1 && epoch.day == 1 && epoch.hour == 0 && epoch.dayOfYear == 0 &&
            epoch.daysInYear == 365,
        "Unix zero is January 1 1970");
  const UtcCalendar leapDay = utcCalendar(utcOf(2024, 2, 29, 12, 34, 56));
  check(leapDay.year == 2024 && leapDay.month == 2 && leapDay.day == 29 && leapDay.hour == 12 && leapDay.minute == 34 &&
            leapDay.dayOfYear == 59 && leapDay.daysInYear == 366,
        "2024 has a leap day and 366 days");
  check(utcCalendar(utcOf(2023, 3, 1)).day == 1 && utcCalendar(utcOf(2023, 2, 28)).dayOfYear == 58,
        "a common year has 28 days in February");
  check(utcCalendar(utcOf(2000, 2, 29)).daysInYear == 366 && utcCalendar(utcOf(1900, 2, 28)).daysInYear == 365,
        "the century leap-year rule is Gregorian");
  const UtcCalendar endOfLeap = utcCalendar(utcOf(2024, 12, 31, 23, 59, 59));
  check(endOfLeap.dayOfYear == 365 && endOfLeap.daysInYear == 366, "December 31 is day 365 in a leap year");

  // equinox anchor and year angle
  check(std::fabs(yearAngle(utcOf(2026, 3, 20))) < 1e-9, "the March equinox is year angle zero");
  const double june = yearAngle(utcOf(2026, 6, 21));
  const double dec = yearAngle(utcOf(2026, 12, 21));
  check(near(june, PI / 2.0, 0.06) && near(dec, 3.0 * PI / 2.0, 0.06), "June and December solstices are a quarter and three quarters of the year");
  check(std::fabs(solarDeclination(0.0)) < 1e-12 && std::fabs(solarDeclination(PI)) < 1e-12,
        "the equinoxes have zero declination");
  check(near(solarDeclination(PI / 2.0), OBLIQUITY_RAD, 1e-9) && near(solarDeclination(3.0 * PI / 2.0), -OBLIQUITY_RAD, 1e-9),
        "the solstices have opposite declinations of 23.5 degrees");

  // local solar time and longitude
  const double noon = utcOf(2026, 3, 20, 12, 0, 0);
  check(near(localSolarHour(noon, 0.0), 12.0, 1e-12) && near(hourAngleFromUtc(noon, 0.0), 0.0, 1e-12),
        "at noon UTC the zero meridian has hour angle zero");
  check(near(localSolarHour(noon, 15.0), 13.0, 1e-12) && near(localSolarHour(noon, -30.0), 10.0, 1e-12),
        "east longitude moves local solar time forward and west moves it back");
  check(near(sunAngleFromUtc(noon, 0.0), PI / 2.0, 1e-12), "local noon puts the renderer sun angle at pi/2");
  check(near(sunAngleFromUtc(utcOf(2026, 3, 20, 0, 0, 0), 0.0), 3.0 * PI / 2.0, 1e-12),
        "local midnight puts the renderer sun angle at 3pi/2");

  double sx, sy, sz;
  sunVectorSpin(0.0, 0.0, sx, sy, sz);
  check(near(sx, 1.0, 1e-12) && near(sy, 0.0, 1e-12) && near(sz, 0.0, 1e-12), "at noon on the equator the equinox sun is overhead");
  sunVectorSpin(PI / 2.0, 0.0, sx, sy, sz);
  check(near(sx, 0.0, 1e-12) && near(sy, 1.0, 1e-12) && near(sz, 0.0, 1e-12), "a quarter turn moves the sun to the horizon");
  sunVectorSpin(0.0, OBLIQUITY_RAD, sx, sy, sz);
  check(near(sz, std::sin(OBLIQUITY_RAD), 1e-12), "the summer noon sun stands at the declination above the equator");
  const double noonElevation = std::sin(40.0 * DEG) * sz + std::cos(40.0 * DEG) * sx;
  check(near(noonElevation, std::cos(40.0 * DEG - OBLIQUITY_RAD), 1e-12),
        "noon sun height on the summer solstice matches latitude minus declination");

  // Temperature defaults in Celsius
  const double tEq = seaLevelTemperatureC(0.0, 0.0, 0.0, 0.0, 0.0);
  check(near(tEq, T_EQUATOR_C + DIURNAL_C * std::cos(-DIURNAL_LAG_RAD), 1e-9), "the equator follows the seasonal baseline");
  const double winter = seaLevelTemperatureC(std::sin(50.0 * DEG), 3.0 * PI / 2.0 + THERMAL_LAG_RAD, 0.0, 0.0, 0.0);
  const double summer = seaLevelTemperatureC(std::sin(50.0 * DEG), PI / 2.0 + THERMAL_LAG_RAD, 0.0, 0.0, 0.0);
  check(summer - winter > 20.0, "mid latitudes swing strongly between summer and winter");
  const double equatorWinter = seaLevelTemperatureC(0.0, 3.0 * PI / 2.0, 0.6, 0.0, 0.0);
  const double equatorSummer = seaLevelTemperatureC(0.0, PI / 2.0, 0.6, 0.0, 0.0);
  check(near(equatorSummer, equatorWinter, 1e-9), "the equator has little seasonal swing");

  const double base = airTemperatureAtLatitudeC(std::sin(30.0 * DEG), 0.0, PI / 2.0, 0.0);
  const double high = airTemperatureAtLatitudeC(std::sin(30.0 * DEG), 1000.0, PI / 2.0, 0.0);
  check(near(base - high, 6.5, 1e-9), "the lapse rate is 6.5 degrees Celsius per kilometre");
  const double afternoon = airTemperatureAtLatitudeC(0.0, 0.0, 0.0, DIURNAL_LAG_RAD, 0.0, 0.0);
  const double dawn = airTemperatureAtLatitudeC(0.0, 0.0, 0.0, DIURNAL_LAG_RAD + PI, 0.0, 0.0);
  check(near(afternoon - dawn, 2.0 * DIURNAL_C, 1e-9), "the daily temperature peak lags noon into the afternoon");
  const double clear = airTemperatureAtLatitudeC(std::sin(30.0 * DEG), 100.0, 0.0, 0.0, 0.0, 0.0);
  const double overcast = airTemperatureAtLatitudeC(std::sin(30.0 * DEG), 100.0, 0.0, 0.0, 1.0, 1.0);
  check(clear - overcast >= 5.0, "cloud and rain cool the air");

  const double nz = std::sin(60.0 * DEG);
  const double fromDir = airTemperatureC(0.0, std::cos(60.0 * DEG), nz, 250.0, noon, 0.4, 0.5, 0.2);
  const double direct = airTemperatureAtLatitudeC(nz, 250.0, yearAngle(noon), 0.4, 0.5, 0.2);
  check(near(fromDir, direct, 1e-12), "temperature can be evaluated from direction, height and time");
  check(near(airTemperatureAtTime(0.0, std::cos(60.0 * DEG), nz, 250.0, noon, 15.0, 0.0, 0.0),
             airTemperatureAtLatitudeC(nz, 250.0, yearAngle(noon), hourAngleFromUtc(noon, 15.0)), 1e-12),
        "longitude shifts the daily temperature wave too");
  check(near(seasonalWarmth(-2.0), 0.0, 1e-12) && near(seasonalWarmth(12.0), 1.0, 1e-12), "warmth is normalised from dormant to growing");
  check(snowFraction(SNOW_TEMP_C) > 0.4 && snowFraction(SNOW_TEMP_C) < 0.6 && snowFraction(-4.0) == 1.0 && snowFraction(4.0) == 0.0,
        "precipitation turns to snow around the freezing point");
  check(airTemperatureAtLatitudeC(std::sin(75.0 * DEG), 0.0, 3.0 * PI / 2.0, 0.0) - DIURNAL_C < FREEZE_TEMP_C,
        "high latitude winter is below freezing");
}

void testFaultBrittleFailure() {
  using namespace sandbox;
  constexpr double Pi = 3.14159265358979323846;
  constexpr double Deg = Pi / 180.0;

  // Mohr-Coulomb: tau_crit = C + mu_s * max(0, sigma_n - P_f).
  check(near(coulombCriticalShearPa(10.0e6, 0.6, 100.0e6, 20.0e6), 58.0e6, 1e-6),
        "Mohr-Coulomb critical shear is cohesion plus friction times effective normal stress");
  check(near(coulombCriticalShearPa(5.0e6, 0.85, 40.0e6, 50.0e6), 5.0e6, 1e-6),
        "pore pressure above the normal stress clamps the friction term to zero");
  check(near(coulombCriticalShearPa(0.0, 0.0, 100.0e6, 0.0), 0.0, 1e-9),
        "a frictionless cohesionless fault has no shear strength");

  // Anderson classification from the ordered principal compressive stresses.
  check(andersonFaultStyle(90.0e6, 60.0e6, 30.0e6) == FaultStyle::Normal,
        "vertical sigma_1 gives a normal fault");
  check(andersonFaultStyle(10.0e6, 60.0e6, 30.0e6) == FaultStyle::Thrust,
        "vertical sigma_3 gives a thrust fault");
  check(andersonFaultStyle(45.0e6, 60.0e6, 30.0e6) == FaultStyle::StrikeSlip,
        "vertical sigma_2 gives a strike-slip fault");
  check(andersonFaultStyle(60.0e6, 60.0e6, 30.0e6) == FaultStyle::Normal &&
            andersonFaultStyle(30.0e6, 60.0e6, 30.0e6) == FaultStyle::Thrust,
        "Anderson boundaries follow the ordered principal stresses");
  check(std::string(faultStyleName(FaultStyle::Normal)) == "normal" &&
            std::string(faultStyleName(FaultStyle::Thrust)) == "thrust" &&
            std::string(faultStyleName(FaultStyle::StrikeSlip)) == "strike-slip" &&
            std::string(faultRheologyName(FaultRheology::StickSlip)) == "stick-slip" &&
            std::string(faultRheologyName(FaultRheology::RateState)) == "rate-and-state",
        "fault style and rheology names are stable");

  const double theta = andersonThetaRadians(0.6);
  check(near(theta, 0.5 * std::atan(1.0 / 0.6), 1e-12), "theta = 0.5 atan(1/mu_s)");
  check(near(theta / Deg, 29.518, 0.01), "theta is about 30 degrees for mu_s = 0.6");
  check(near(andersonDipRadians(FaultStyle::Normal, 0.6), 90.0 * Deg - theta, 1e-12) &&
            andersonDipRadians(FaultStyle::Normal, 0.6) > 59.0 * Deg &&
            andersonDipRadians(FaultStyle::Normal, 0.6) < 61.0 * Deg,
        "normal faults dip steeply, about 60 degrees from horizontal");
  check(near(andersonDipRadians(FaultStyle::Thrust, 0.6), theta, 1e-12) &&
            andersonDipRadians(FaultStyle::Thrust, 0.6) > 29.0 * Deg &&
            andersonDipRadians(FaultStyle::Thrust, 0.6) < 31.0 * Deg,
        "thrust faults dip shallowly, about 30 degrees from horizontal");
  check(near(andersonDipRadians(FaultStyle::StrikeSlip, 0.6), 90.0 * Deg, 1e-12),
        "strike-slip faults are vertical");
  check(near(andersonThetaRadians(0.0), 0.5 * std::atan(1.0 / 1e-4), 1e-12) &&
            near(andersonThetaRadians(1e-9), 0.5 * std::atan(1.0 / 1e-4), 1e-12),
        "theta clamps tiny friction to 1e-4");
  check(andersonThetaRadians(0.85) < andersonThetaRadians(0.6), "higher friction makes theta smaller");

  // Ductile dislocation creep and the brittle-ductile cap.
  check(near(ductileShearStrengthPa(DuctileReferenceTemperatureK), DuctileReferenceStrengthPa, 1e-6),
        "ductile reference strength is 50 MPa at 450 C and 1e-15 /s");
  check(ductileShearStrengthPa(573.15) > 200.0e6 && ductileShearStrengthPa(723.15) < 200.0e6,
        "a 200 MPa crustal fault is brittle at 300 C and ductile-creeping at 450 C");
  check(ductileShearStrengthPa(1073.15) < 1.0e5, "hot rock is much weaker in ductile creep");
  check(near(ductileShearStrengthPa(723.15, 1.0e-13) / ductileShearStrengthPa(723.15, 1.0e-15),
             std::pow(100.0, 1.0 / DuctileStressExponent), 1e-9),
        "ductile strength follows the power-law strain-rate exponent 1/n");
  double loT = 573.15, hiT = 723.15;
  for (int i = 0; i < 80; i++) {
    const double mid = 0.5 * (loT + hiT);
    if (ductileShearStrengthPa(mid) > 200.0e6) {
      loT = mid;
    } else {
      hiT = mid;
    }
  }
  check(0.5 * (loT + hiT) > 573.15 + 50.0 && 0.5 * (loT + hiT) < 723.15 - 10.0,
        "the 200 MPa brittle-ductile crossover sits inside the 300-450 C band");
  check(near(brittleDuctileShearStrengthPa(200.0e6, 573.15), 200.0e6, 1e-6) &&
            near(brittleDuctileShearStrengthPa(200.0e6, 1000.0), ductileShearStrengthPa(1000.0), 1e-6),
        "tau_max is the smaller of Coulomb and ductile strength");

  check(near(effectiveNormalStressPa(100.0e6, 0.4), 60.0e6, 1e-6) &&
            near(effectiveNormalStressPa(-5.0e6, 0.4), 0.0, 1e-9) &&
            near(effectiveNormalStressPa(100.0e6, 5.0), 0.0, 1e-9),
        "effective normal stress clamps the pore pressure ratio and negative stress");

  // Depth-dependent cutoff from the interior temperature profile T(x).
  RadiusWorld world(600000.0, 0);
  PlanetaryInterior interior(world, InteriorMode::EarthAnalogue);
  check(near(interior.radiusM(), 600000.0, 1e-9), "the interior reports the 600 km test radius");
  const D3 center = dir3(0.94, 0.25, -0.2);
  double bdtDepthM = -1.0, bdtTempK = 0.0;
  bool previouslyBrittle = true, capOk = true;
  for (int k = 0; k <= 200; k++) {
    const double depthM = (0.0005 + 0.02 * (static_cast<double>(k) / 200.0)) * interior.radiusM();
    const InteriorSample s = interior.sampleInterior(center, depthM);
    const double crit = coulombCriticalShearPa(10.0e6, 0.6, s.pressurePa, 0.4 * s.pressurePa);
    const double duct = ductileShearStrengthPa(s.temperatureK);
    const double cap = brittleDuctileShearStrengthPa(crit, s.temperatureK);
    if (std::fabs(cap - std::min(crit, duct)) > 1e-6 * std::max(1.0, cap)) capOk = false;
    const bool brittle = crit <= duct;
    if (previouslyBrittle && !brittle) {
      bdtDepthM = depthM;
      bdtTempK = s.temperatureK;
    }
    previouslyBrittle = brittle;
  }
  check(capOk, "tau_max is continuous and equals min(tau_crit, tau_ductile) at every sampled depth");
  check(bdtDepthM > 0.0 && bdtDepthM < 0.02 * interior.radiusM(),
        "the crust crosses from brittle to ductile inside the top 2% of the radius");
  check(bdtTempK >= 573.15 && bdtTempK <= 723.15 + 5.0,
        "the brittle-ductile transition sits near the 300-450 C window");
  const InteriorSample deep = interior.sampleInterior(center, 0.03 * interior.radiusM());
  const double deepCrit = coulombCriticalShearPa(10.0e6, 0.6, deep.pressurePa, 0.4 * deep.pressurePa);
  check(deep.temperatureK > 1000.0 && deepCrit > ductileShearStrengthPa(deep.temperatureK),
        "hot mantle rock is capped by ductile flow, not brittle friction");
}

void testSubductionPhysics() {
  using namespace sandbox;
  constexpr double Pi = 3.14159265358979323846;
  constexpr double YearS = 365.25 * 86400.0;

  check(lithosphereThicknessM(0.0) == 0.0 && lithosphereThicknessM(-1.0e12) == 0.0,
        "zero or negative lithosphere age has no cooled thickness");
  const double age = 80.0e6 * YearS;
  const double hExpected = 2.32 * std::sqrt(1.0e-6 * age);
  check(near(lithosphereThicknessM(age), hExpected, 1e-6), "half-space cooling h = 2.32 sqrt(kappa t)");
  check(near(lithosphereThicknessM(4.0 * age), 2.0 * lithosphereThicknessM(age), 1e-3),
        "four times the age doubles the lithosphere thickness");
  check(near(lithosphereThicknessM(age, 4.0e-6), 2.0 * lithosphereThicknessM(age, 1.0e-6), 1e-3),
        "four times the diffusivity doubles the lithosphere thickness");

  // Slab pull: delta_rho = rho_m alpha delta_T; F_sp = delta_rho g h L sin(dip).
  const double deltaRho = 3300.0 * 3.0e-5 * 900.0;
  const double pull = slabPullForcePerM(3300.0, 3.0e-5, 900.0, 9.8, 1.0e5, 2.0e5, 0.5 * Pi);
  check(near(pull / (deltaRho * 9.8 * 1.0e5 * 2.0e5), 1.0, 1e-12), "slab pull follows delta_rho g h L sin(dip)");
  check(slabPullForcePerM(3300.0, 3.0e-5, 900.0, 9.8, 1.0e5, 2.0e5, 0.0) == 0.0,
        "a horizontal slab has no slab pull");
  check(slabPullForcePerM(3300.0, 3.0e-5, 900.0, 9.8, 1.0e5, 2.0e5, 0.25 * Pi) < pull,
        "slab pull grows with the dip sine");
  check(slabPullForcePerM(3300.0, 3.0e-5, 1800.0, 9.8, 1.0e5, 2.0e5, 0.5 * Pi) == 2.0 * pull,
        "slab pull is linear in the temperature contrast");
  check(slabPullForcePerM(0.0, 3.0e-5, 900.0, 9.8, 1e5, 2e5, 0.5 * Pi) == 0.0 &&
            slabPullForcePerM(3300.0, 3.0e-5, -5.0, 9.8, 1e5, 2e5, 0.5 * Pi) == 0.0,
        "a slab with no negative buoyancy has no pull");

  // Bending resistance ~ E h^3 / R_b^3 and viscous sinking speed.
  const double bend = bendingResistancePerM(70.0e9, 1.0e5, 1.0e6, 0.01);
  check(near(bend / (0.01 * 70.0e9 * std::pow(1.0e5, 3) / std::pow(1.0e6, 3)), 1.0, 1e-12),
        "bending resistance follows E h^3 / R_b^3");
  check(near(bendingResistancePerM(70.0e9, 2.0e5, 1.0e6, 0.01) / bend, 8.0, 1e-9) &&
            near(bendingResistancePerM(70.0e9, 1.0e5, 2.0e6, 0.01) / bend, 0.125, 1e-9) &&
            bendingResistancePerM(70.0e9, 0.0, 1.0e6, 0.01) == 0.0,
        "bending resistance is cubic in thickness and inverse cubic in bend radius");
  check(sinkingSpeedMps(1.0e12, 2.0e12, 1.0e21) == 0.0,
        "a slab whose pull cannot beat bending does not sink");
  check(near(sinkingSpeedMps(5.0e12, 1.0e12, 1.0e21), 4.0e-9, 1e-20) &&
            near(sinkingSpeedMps(5.0e12, 1.0e12, 1.0e21, 2.0), 2.0e-9, 1e-20),
        "sinking speed balances pull minus bending against c_d eta");
  check(near(sinkingSpeedMps(1.0e12, 0.0, 0.0) / (1.0e12 / 1.0e-6), 1.0, 1e-12),
        "slab drag denominator never drops below 1e-6 Pa s");

  RadiusWorld world(600000.0, 0);
  PlanetaryInterior interior(world, InteriorMode::EarthAnalogue);
  const D3 trench = dir3(0.2, 0.9, -0.3);

  SubductionParams oldParams;  // defaults: 80 Myr old lithosphere, 45 degree dip, 600 km world
  SubductingSlab oldSlab(interior, trench, oldParams);
  check(near(oldSlab.radiusM(), 600000.0, 1e-9), "the slab uses the interior radius");
  check(near(oldSlab.dipRadians(), 0.25 * Pi, 1e-12), "the slab dip is the requested 45 degrees");
  check(near(oldSlab.slabThicknessM(), lithosphereThicknessM(oldParams.thermalAgeSeconds), 1e-6),
        "the slab thickness comes from the thermal age");
  check(oldSlab.nodeCount() > 0 && oldSlab.slabLengthM() > 0.0, "the slab starts with tracked nodes");
  check(oldSlab.node(0).downDipM < oldSlab.node(oldSlab.nodeCount() - 1).downDipM &&
            oldSlab.node(0).depthM < oldSlab.node(oldSlab.nodeCount() - 1).depthM,
        "slab nodes run down-dip from the trench and get deeper");

  const double deepLimit = oldSlab.deepQuakeDepthLimitM();
  check(near(deepLimit / oldSlab.radiusM(), SlabDeepQuakeDepthFraction, 1e-12) &&
            near(deepLimit, SlabDeepQuakeDepthFraction * 600000.0, 1e-6),
        "the Wadati-Benioff depth limit is the 660 km Earth fraction of the planet radius");
  bool nodeOk = true, anyDeep = false, anyDeepMantle = false;
  double lastPressure = -1.0;
  for (const SlabNode& n : oldSlab.nodes()) {
    if (!near(n.normalizedDepth, n.depthM / oldSlab.radiusM(), 1e-12)) nodeOk = false;
    if (!near(n.depthM, n.downDipM * std::sin(oldSlab.dipRadians()), 1e-6)) nodeOk = false;
    if (!near(n.criticalShearPa, coulombCriticalShearPa(10.0e6, 0.6, n.pressurePa, 0.4 * n.pressurePa), 1e-6)) {
      nodeOk = false;
    }
    const double ductileSlab = ductileShearStrengthPa(n.slabTemperatureK, DuctileReferenceStrainRatePerS);
    if (!near(n.shearStrengthPa, std::min(n.criticalShearPa, ductileSlab), 1e-6)) nodeOk = false;
    const bool insideLimit = n.depthM <= deepLimit;
    if (n.brittle != (insideLimit && ductileSlab >= n.criticalShearPa)) nodeOk = false;
    if (n.surroundingBrittle !=
        (ductileShearStrengthPa(n.ambientTemperatureK, DuctileReferenceStrainRatePerS) >= n.criticalShearPa)) {
      nodeOk = false;
    }
    if (n.deepQuake != (n.brittle && !n.surroundingBrittle)) nodeOk = false;
    if (n.deepQuake) {
      anyDeep = true;
      if (n.depthM > 0.05 * oldSlab.radiusM()) anyDeepMantle = true;
      if (!n.brittle || n.surroundingBrittle || !(n.slabTemperatureK < n.ambientTemperatureK)) nodeOk = false;
      if (n.depthM > deepLimit) nodeOk = false;
    }
    if (n.depthM > 0.02 * oldSlab.radiusM() && n.pressurePa <= lastPressure) nodeOk = false;
    lastPressure = n.pressurePa;
  }
  check(nodeOk, "slab node strengths, temperatures and deep-quake flags follow the interior profile");
  check(anyDeep && anyDeepMantle,
        "the cold slab core stays brittle in ductile mantle: Wadati-Benioff deep-focus earthquakes");
  check(oldSlab.maxBrittleDepthM() > 0.5 * deepLimit && oldSlab.maxBrittleDepthM() <= deepLimit + 1e-6,
        "cold-slab seismicity reaches down to the 660 km-equivalent depth limit");
  check(oldSlab.trenchCoreTemperatureK() < interior.sampleInterior(trench, oldParams.mantleReferenceDepthFraction * 600000.0).temperatureK,
        "the slab enters the trench colder than the surrounding mantle");

  // Old oceanic lithosphere is thick, cold and heavy; young lithosphere is thin, warm and resists sinking.
  SubductionParams youngParams = oldParams;
  youngParams.thermalAgeSeconds = 2.0e6 * YearS;
  SubductingSlab youngSlab(interior, trench, youngParams);
  check(youngSlab.slabThicknessM() < 0.25 * oldSlab.slabThicknessM(), "young lithosphere is much thinner");
  const double mantleRefK =
      interior.sampleInterior(trench, oldParams.mantleReferenceDepthFraction * 600000.0).temperatureK;
  check(oldSlab.trenchCoreTemperatureK() < 0.5 * mantleRefK && youngSlab.trenchCoreTemperatureK() > 0.9 * mantleRefK &&
            oldSlab.trenchCoreTemperatureK() < youngSlab.trenchCoreTemperatureK(),
        "old slab enters cold while the young slab enters close to ambient mantle temperature");
  check(oldSlab.slabPullForcePerM() > 20.0 * youngSlab.slabPullForcePerM(), "the old dense slab pulls much harder");
  check(oldSlab.sinkingSpeedMps() > 0.0 && oldSlab.sinkingSpeedMps() > 20.0 * youngSlab.sinkingSpeedMps(),
        "old lithosphere sinks readily while young crust resists subduction");
  check(oldSlab.bendingResistancePerM() < oldSlab.slabPullForcePerM(),
        "slab pull beats bending for an old slab");

  // Stepping moves the slab down dip, feeds the trench and respects the length cap.
  const double dt = 3.0e11;  // ~9500 years, about one node spacing of advance
  const double startSink = oldSlab.sinkingSpeedMps();
  const int startNodes = oldSlab.nodeCount();
  const double frontDepthBefore = oldSlab.node(0).depthM;
  const double expectedBack = oldSlab.node(oldSlab.nodeCount() - 1).downDipM + startSink * dt;
  oldSlab.step(dt);
  check(near(oldSlab.slabLengthM(), expectedBack, 1e-2),
        "stepping the slab advances its down-dip length at the sinking speed");
  check(oldSlab.nodeCount() >= startNodes && oldSlab.node(0).depthM > frontDepthBefore,
        "stepping feeds the trench with new cold nodes ahead of the old front");
  bool ordered = true;
  for (int i = 1; i < oldSlab.nodeCount(); i++) {
    if (!(oldSlab.node(i).downDipM > oldSlab.node(i - 1).downDipM)) ordered = false;
  }
  check(ordered, "slab nodes stay ordered after stepping");
  const double lengthBefore = oldSlab.slabLengthM();
  oldSlab.step(0.0);
  oldSlab.step(-1.0e10);
  oldSlab.step(std::numeric_limits<double>::quiet_NaN());
  check(oldSlab.slabLengthM() == lengthBefore, "zero, negative or NaN slab steps are ignored");
  const SlabNode mid = oldSlab.node(oldSlab.nodeCount() / 2);
  const SlabNode found = oldSlab.stateAtDepth(mid.depthM);
  check(found.brittle == mid.brittle && near(found.downDipM, mid.downDipM, 1e-9) &&
            near(found.slabTemperatureK, mid.slabTemperatureK, 1e-9),
        "stateAtDepth returns the tracked node nearest that depth");
  const SlabNode none = oldSlab.stateAtDepth(-5.0);
  check(!none.brittle && !none.deepQuake, "stateAtDepth returns a non-brittle default outside the slab");

  // A single enormous step must not empty the slab; it re-seeds nodes at the trench.
  SubductionParams fastParams = oldParams;
  fastParams.mantleViscosityPaS = 1.0e19;
  SubductingSlab fastSlab(interior, trench, fastParams);
  fastSlab.step(1.0e14);
  ordered = true;
  for (int i = 1; i < fastSlab.nodeCount(); i++) {
    if (!(fastSlab.node(i).downDipM > fastSlab.node(i - 1).downDipM)) ordered = false;
  }
  check(fastSlab.nodeCount() > 0 && ordered &&
            fastSlab.slabLengthM() <= fastParams.maxLengthFraction * 600000.0 + 1.0,
        "one huge slab step keeps ordered nodes between the trench and the maximum length");
  fastSlab.step(1.0e10);
  check(fastSlab.nodeCount() > 0, "the slab keeps evolving after a huge step");

  // Dip clamping and the explicit-dip overload.
  SubductingSlab steep(interior, trench, 3.0);
  SubductingSlab flat(interior, trench, -1.0);
  SubductionParams gentleParams = oldParams;
  gentleParams.dipRadians = 0.5;
  SubductingSlab gentle(interior, trench, gentleParams);
  check(near(steep.dipRadians(), 0.5 * Pi, 1e-12) && flat.dipRadians() > 0.0 &&
            flat.dipRadians() < 0.01 && near(gentle.dipRadians(), 0.5, 1e-12),
        "slab dip is clamped to (0, pi/2] and the constructor dip is respected");
}

void testEarthquakeCycle() {
  using namespace sandbox;

  // Seismic moment and moment magnitude.
  check(near(seismicMomentNm(30.0e9, 2.0e6, 1.5), 9.0e16, 1.0), "seismic moment M0 = G A D");
  check(seismicMomentNm(-1.0, 1.0, 1.0) == 0.0 && seismicMomentNm(30.0e9, 0.0, 1.0) == 0.0,
        "seismic moment clamps non-physical negative or zero inputs");
  check(near(momentMagnitude(1.0e16), (2.0 / 3.0) * 16.0 - 6.07, 1e-12),
        "moment magnitude Mw = 2/3 log10(M0) - 6.07");
  check(near(momentMagnitude(0.0), -6.07, 1e-12) && near(momentMagnitude(-5.0), -6.07, 1e-12),
        "Mw floors M0 at 1 N m so log10 stays finite");

  RadiusWorld world(600000.0, 0);
  PlanetaryInterior interior(world, InteriorMode::EarthAnalogue);
  const D3 center = dir3(0.95, 0.22, -0.18);
  const double R = interior.radiusM();

  // Fault grid layout and patch properties come from normalized lengths and sampleInterior.
  FaultGridParams gp;
  gp.initialSlipDeficitFraction = 1.0e-6;
  FaultSystem fs(interior, center, gp);
  check(fs.patchCount() == 70 && fs.alongStrikePatches() == 7 && fs.downDipPatches() == 10,
        "the default fault is a 7 by 10 patch grid");
  check(near(fs.dipRadians(), andersonDipRadians(FaultStyle::Thrust, 0.6), 1e-12),
        "the thrust fault system uses the Anderson dip");
  check(near(fs.alongStrikeLengthM(), 7 * 0.025 * R, 1e-6) && near(fs.downDipWidthM(), 0.05 * R, 1e-6) &&
            near(fs.plateVelocityMps(), 2.5e-16 * R, 1e-20) &&
            near(fs.stiffnessPaPerM() * 0.025 * R, 30.0e9, 1e-2),
        "along-strike length, down-dip width, plate rate and stiffness are normalized by the radius");
  const FaultPatch& p0 = fs.patch(3, 0);
  const FaultPatch& p9 = fs.patch(3, 9);
  const InteriorSample s0 = interior.sampleInterior(p0.direction, p0.depthM);
  check(near(p0.normalStressPa, s0.pressurePa, 1e-6) && near(p0.temperatureK, s0.temperatureK, 1e-9) &&
            near(p0.gravityMps2, s0.gravityMps2, 1e-9) && near(p0.densityKgM3, s0.densityKgM3, 1e-9),
        "patch pressure, temperature, gravity and density come from sampleInterior at its depth/R");
  check(near(p0.depthM, 0.5 * (0.05 * R / 10.0) * std::sin(fs.dipRadians()), 1e-6) &&
            near(p0.normalizedDepth, p0.depthM / R, 1e-12),
        "patch depth follows the dip and down-dip offset and scales with the radius");
  check(near(p0.porePressurePa, 0.4 * p0.normalStressPa, 1e-6) &&
            near(p0.effectiveNormalStressPa, 0.6 * p0.normalStressPa, 1e-6) &&
            near(p0.shearStressPa, fs.stiffnessPaPerM() * 1.0e-6 * R, 1e-3),
        "pore pressure, effective normal stress and elastic loading stress follow the fault model");
  check(p0.normalStressPa < p9.normalStressPa && p0.temperatureK < p9.temperatureK,
        "deeper patches see higher pressure and temperature");

  bool capOk = true;
  for (const FaultPatch& p : fs.patches()) {
    if (std::fabs(p.criticalShearPa - std::min(p.coulombStrengthPa, p.ductileStrengthPa)) > 1e-6) capOk = false;
    if (p.seismogenic != (p.coulombStrengthPa <= p.ductileStrengthPa)) capOk = false;
    if (p.velocityWeakening != p.seismogenic) capOk = false;
    if (!(p.normalizedDepth > 0.0 && p.normalizedDepth < 0.03)) capOk = false;
  }
  check(capOk, "every patch uses tau_max = min(coulomb, ductile) and is velocity weakening only above the BDT");
  check(fs.seismogenicCount() == 28 && p0.seismogenic && !p9.seismogenic,
        "the thrust fault has 28 brittle patches over 4 rows and ductile patches below the BDT");

  fs.setPatchSlipDeficitFraction(2, 1, 0.002);
  check(near(fs.patch(2, 1).slipDeficitM, 0.002 * R, 1e-6) &&
            near(fs.patch(2, 1).shearStressPa, fs.stiffnessPaPerM() * 0.002 * R, 1e-3) &&
            near(fs.patch(0, 0).slipDeficitM, 1.0e-6 * R, 1e-9),
        "setPatchSlipDeficitFraction stores u = fraction * R and updates elastic stress");
  fs.setPatchSlipDeficit(2, 1, -10.0);
  check(fs.patch(2, 1).slipDeficitM == 0.0, "negative slip deficit is clamped to zero");
  check(fs.patch(-3, 99).strikeIndex == 0 && fs.patch(-3, 99).dipIndex == 9,
        "out-of-range patch indices clamp to the grid");

  // Full fault evolution: stick-slip cycles, connected clusters and moment scaling.
  FaultSystem cycle(interior, center, gp);
  const double dt = 1.0e10;
  const double dtZero = 0.0;
  cycle.step(dtZero);
  cycle.step(-dt);
  cycle.step(std::numeric_limits<double>::quiet_NaN());
  check(cycle.stepCount() == 0 && cycle.timeSeconds() == 0.0,
        "zero, negative or NaN fault steps are ignored");
  for (int s = 0; s < 1200; s++) cycle.step(dt);
  const std::vector<Earthquake>& events = cycle.earthquakes();
  check(!events.empty() && cycle.stepCount() == 1200 && near(cycle.timeSeconds(), 1200.0 * dt, 1.0),
        "stick-slip loading triggers earthquakes over thousands of years");
  check(cycle.largestMagnitude() > 6.5 && cycle.largestMagnitude() < 9.0,
        "the largest simulated earthquake has a plausible crustal moment magnitude");
  double minSeismoDepth = std::numeric_limits<double>::infinity(), maxSeismoDepth = 0.0;
  for (const FaultPatch& p : cycle.patches()) {
    if (!p.seismogenic) continue;
    minSeismoDepth = std::min(minSeismoDepth, p.depthM);
    maxSeismoDepth = std::max(maxSeismoDepth, p.depthM);
  }
  int multiPatch = 0, multiRow = 0;
  bool eventOk = true;
  for (std::size_t e = 0; e < events.size(); e++) {
    const Earthquake& q = events[e];
    if (q.id != static_cast<int>(e) + 1) eventOk = false;
    if (!(q.patchCount >= 1 && q.timeSeconds > 0.0 && q.step >= 1 && q.step <= 1200)) eventOk = false;
    if (!(q.meanSlipM > 0.0 && q.meanSlipM <= q.maxSlipM + 1e-12)) eventOk = false;
    if (!(q.areaM2 > 0.0 && q.minDepthM <= q.maxDepthM)) eventOk = false;
    if (q.minDepthM < minSeismoDepth - 1e-6 || q.maxDepthM > maxSeismoDepth + 1e-6) eventOk = false;
    if (q.centroidDepthFraction < q.minDepthM / R - 1e-9 ||
        q.centroidDepthFraction > q.maxDepthM / R + 1e-9) {
      eventOk = false;
    }
    if (!near(q.momentNm, 30.0e9 * q.areaM2 * q.meanSlipM, 1e-2)) eventOk = false;
    if (!near(q.magnitude, momentMagnitude(q.momentNm), 1e-12)) eventOk = false;
    if (q.patchCount > 1) multiPatch++;
    if (q.maxDepthM > q.minDepthM + 1.0) multiRow++;
  }
  check(eventOk, "every earthquake records connected-cluster area, slip, depth bounds and M0 = G A D");
  check(multiPatch > 0 && multiRow > 0,
        "stress transfer builds multi-patch ruptures that break across several rows of the fault");
  // Ductile patches below the BDT never rupture seismically but creep continuously.
  bool ductileCreep = false, ductileQuiet = true;
  for (const FaultPatch& p : cycle.patches()) {
    if (p.seismogenic) continue;
    if (p.slipM > 0.0) ductileCreep = true;
  }
  for (const Earthquake& q : events) {
    if (q.maxDepthM > maxSeismoDepth + 1e-6) ductileQuiet = false;
  }
  check(ductileCreep && ductileQuiet,
        "ductile patches creep aseismically and never appear in an earthquake cluster");

  // Single patch: exact slip drop and recurrence interval from the Burridge-Knopoff rules.
  FaultGridParams single;
  single.alongStrikePatches = 1;
  single.downDipPatches = 1;
  single.downDipWidthFraction = 0.015;
  single.transferFraction = 0.0;
  FaultSystem one(interior, center, single);
  const FaultPatch& sp = one.patch(0, 0);
  check(sp.seismogenic, "the single-patch test fault lies above the BDT");
  for (int s = 0; s < 400; s++) one.step(dt);
  const std::vector<Earthquake>& singleEvents = one.earthquakes();
  const double arrest = 0.2 * sp.effectiveNormalStressPa;
  const double slipDrop = (sp.criticalShearPa - arrest) / one.stiffnessPaPerM();
  const double recurrence = slipDrop / one.plateVelocityMps();
  check(singleEvents.size() == 7, "a single patch fails once per stick-slip recurrence interval");
  bool singleOk = singleEvents.size() == 7;
  for (std::size_t k = 0; k < singleEvents.size(); k++) {
    const Earthquake& q = singleEvents[k];
    if (q.patchCount != 1) singleOk = false;
    if (!near(q.meanSlipM, slipDrop, 0.02 * slipDrop + 1e-9)) singleOk = false;
    if (!near(q.areaM2, 0.025 * R * 0.015 * R, 1e-3)) singleOk = false;
    if (k > 0 && !near(q.timeSeconds - singleEvents[k - 1].timeSeconds, recurrence, dt + 1.0)) singleOk = false;
  }
  check(singleOk, "stick-slip slips by (tau_crit - tau_arr)/k and repeats every (tau_crit - tau_arr)/(k v_pl)");
  check(near(recurrence, 49.5 * dt, 0.1 * dt), "the single-patch recurrence follows k, v_pl and the stress drop");
  check(near(one.patch(0, 0).slipDeficitM + one.patch(0, 0).slipM,
             one.plateVelocityMps() * one.timeSeconds(), 1e-6),
        "stick-slip slip plus stored deficit equals the total plate displacement");
  check(one.patch(0, 0).slipDeficitM > arrest / one.stiffnessPaPerM() - 1e-6 &&
            one.patch(0, 0).slipDeficitM < sp.criticalShearPa / one.stiffnessPaPerM(),
        "after the last event the patch is reloading between the arrest and critical deficits");

  // Stress transfer: a failing patch pushes its neighbours over the edge in the same cascade.
  FaultGridParams tri;
  tri.alongStrikePatches = 3;
  tri.downDipPatches = 1;
  tri.downDipWidthFraction = 0.015;
  FaultGridParams triIsolated = tri;
  triIsolated.transferFraction = 0.0;
  FaultSystem linked(interior, center, tri);
  FaultSystem isolated(interior, center, triIsolated);
  const double uCrit = linked.patch(1, 0).criticalShearPa / linked.stiffnessPaPerM() / R;
  const double triggerDt = 1.0e9;
  for (FaultSystem* sys : { &linked, &isolated }) {
    sys->setPatchSlipDeficitFraction(0, 0, 0.99 * uCrit);
    sys->setPatchSlipDeficitFraction(1, 0, 0.999 * uCrit);
    sys->setPatchSlipDeficitFraction(2, 0, 0.99 * uCrit);
    sys->step(triggerDt);
  }
  check(linked.earthquakes().size() == 1 && linked.earthquakes()[0].patchCount == 3 &&
            linked.earthquakes()[0].step == 1,
        "transferring 25% of the stress drop triggers both neighbours into one three-patch earthquake");
  check(near(linked.earthquakes()[0].areaM2, 3.0 * linked.patch(0, 0).areaM2, 1e-3) &&
            linked.patch(0, 0).slipM > 0.0 && linked.patch(2, 0).slipM > 0.0,
        "the linked cascade ruptures the whole connected cluster and records its combined area");
  check(isolated.earthquakes().size() == 1 && isolated.earthquakes()[0].patchCount == 1 &&
            isolated.patch(0, 0).slipM == 0.0 && isolated.patch(2, 0).slipM == 0.0 &&
            isolated.patch(1, 0).slipM > 0.0,
        "with zero transfer only the patch that reached tau_crit ruptures and neighbours stay locked");
  check(linked.earthquakes()[0].magnitude > isolated.earthquakes()[0].magnitude + 0.2,
        "the three-patch cascade has a larger moment magnitude than an isolated single-patch slip");
}

void testRateStateFriction() {
  using namespace sandbox;
  RadiusWorld world(600000.0, 0);
  PlanetaryInterior interior(world, InteriorMode::EarthAnalogue);
  const D3 center = dir3(0.95, 0.22, -0.18);

  FaultGridParams base;
  base.alongStrikePatches = 1;
  base.downDipPatches = 1;
  base.downDipWidthFraction = 0.015;
  base.transferFraction = 0.0;
  base.rheology = FaultRheology::RateState;

  // Velocity-weakening brittle patch (a - b < 0): loads slowly, then snaps into repeating earthquakes.
  FaultSystem weakening(interior, center, base);
  const FaultPatch& wp = weakening.patch(0, 0);
  check(wp.seismogenic && wp.velocityWeakening && base.rateA < base.rateB,
        "the brittle rate-state patch is velocity weakening (a - b < 0)");
  check(near(wp.stateThetaS, base.criticalSlipDistanceFraction / base.rateReferenceVelocityFractionPerSecond, 1e-3),
        "state age starts at the reference value D_c / V_0");
  const double dt = 1.0e10;
  double maxAvgV = 0.0;
  for (int s = 0; s < 300; s++) {
    weakening.step(dt);
    maxAvgV = std::max(maxAvgV, weakening.patch(0, 0).slipVelocityMps);
  }
  const std::vector<Earthquake>& wEvents = weakening.earthquakes();
  check(!wEvents.empty() && wEvents.front().step > 10 && wEvents.front().meanSlipM > 1.0 &&
            maxAvgV > 5.0 * weakening.plateVelocityMps(),
        "a velocity-weakening patch loads slowly and then snaps into an earthquake");
  bool cycleOk = wEvents.size() >= 3;
  for (std::size_t k = 0; k < wEvents.size(); k++) {
    const Earthquake& q = wEvents[k];
    if (q.patchCount != 1 || q.meanSlipM < 1.0 || q.magnitude < 5.0) cycleOk = false;
    if (!near(q.momentNm, 30.0e9 * q.areaM2 * q.meanSlipM, 1e-2)) cycleOk = false;
    if (k > 0) {
      const double gap = q.timeSeconds - wEvents[k - 1].timeSeconds;
      if (gap < 0.5 * 20.0 * dt || gap > 1.5 * 20.0 * dt) cycleOk = false;
    }
  }
  check(cycleOk, "velocity-weakening friction repeats slip events on a regular recurrence interval");
  const FaultPatch& wEnd = weakening.patch(0, 0);
  check(wEnd.slipM > 100.0 && wEnd.slipM > 2.0 * wEnd.slipDeficitM && wEnd.stateThetaS > 0.0 &&
            std::isfinite(wEnd.stateThetaS) && std::isfinite(wEnd.shearStressPa) &&
            near(wEnd.shearStressPa, weakening.stiffnessPaPerM() * wEnd.slipDeficitM, 1e-2),
        "the weakening patch slips far beyond its deficit while stress, state age and deficit stay consistent");
  check(near(wEnd.slipM + wEnd.slipDeficitM, weakening.plateVelocityMps() * weakening.timeSeconds(), 1e-2),
        "rate-and-state du/dt = v_pl - v_slip conserves plate displacement");

  // Velocity-strengthening brittle patch (a = 0.018 > b = 0.015): creeps quietly at the plate rate.
  FaultGridParams strong = base;
  strong.rateA = 0.018;
  FaultSystem creeping(interior, center, strong);
  const FaultPatch& cp = creeping.patch(0, 0);
  check(cp.seismogenic && !cp.velocityWeakening && strong.rateA > strong.rateB,
        "rateA > rateB makes even a brittle patch velocity strengthening");
  double maxV = 0.0;
  for (int s = 0; s < 300; s++) {
    creeping.step(dt);
    maxV = std::max(maxV, creeping.patch(0, 0).slipVelocityMps);
  }
  const FaultPatch& cEnd = creeping.patch(0, 0);
  check(creeping.earthquakes().empty() && maxV < strong.seismicVelocityThresholdMps,
        "the velocity-strengthening patch creeps without producing any earthquake");
  check(cEnd.slipM > 0.5 * creeping.plateVelocityMps() * creeping.timeSeconds() &&
            maxV < 100.0 * creeping.plateVelocityMps(),
        "the creeping patch tracks the plate velocity and releases its deficit steadily");
  check(near(cEnd.slipM + cEnd.slipDeficitM, creeping.plateVelocityMps() * creeping.timeSeconds(), 1e-2),
        "creep plus stored deficit equals the total plate displacement");

  // Below the BDT the rate-state patch is ductile (a + boost > b) and creeps without earthquakes.
  FaultGridParams deep = base;
  deep.downDipWidthFraction = 0.07;
  FaultSystem creepingDeep(interior, center, deep);
  const FaultPatch& dp = creepingDeep.patch(0, 0);
  check(!dp.seismogenic && !dp.velocityWeakening && dp.ductileStrengthPa < dp.coulombStrengthPa,
        "below the BDT a rate-state patch is ductile and velocity strengthening");
  for (int s = 0; s < 100; s++) creepingDeep.step(dt);
  const FaultPatch& dEnd = creepingDeep.patch(0, 0);
  check(creepingDeep.earthquakes().empty() && dEnd.slipM > 0.0 &&
            near(dEnd.slipM + dEnd.slipDeficitM, creepingDeep.plateVelocityMps() * creepingDeep.timeSeconds(), 1e-2),
        "the ductile rate-state patch creeps quietly and conserves plate displacement");
}


void testTectonicsRadiusInvariance() {
  using namespace sandbox;
  RadiusWorld small(120000.0, 0), large(600000.0, 0);
  PlanetaryInterior smallInterior(small, InteriorMode::EarthAnalogue);
  PlanetaryInterior largeInterior(large, InteriorMode::EarthAnalogue);
  const D3 center = dir3(0.6, -0.5, 0.62);
  const double rS = smallInterior.radiusM(), rL = largeInterior.radiusM();

  // The Earth-analogue interior gives the same local state at the same normalized depth on both radii.
  const InteriorSample ss = smallInterior.sampleInterior(center, 0.011 * rS);
  const InteriorSample sl = largeInterior.sampleInterior(center, 0.011 * rL);
  check(near(ss.pressurePa, sl.pressurePa, 1e-6) && near(ss.temperatureK, sl.temperatureK, 1e-9) &&
            near(ss.gravityMps2, sl.gravityMps2, 1e-9) && near(ss.densityKgM3, sl.densityKgM3, 1e-9),
        "Earth-analogue interiors share pressure, temperature, gravity and density at the same depth/R");

  // Fault patches: identical normalized layout, absolute stress state, and stiffness per normalized slip.
  FaultGridParams gp;
  gp.alongStrikePatches = 5;
  gp.downDipPatches = 8;
  FaultSystem fsS(smallInterior, center, gp), fsL(largeInterior, center, gp);
  check(fsS.patchCount() == fsL.patchCount() && fsS.seismogenicCount() == fsL.seismogenicCount() &&
            fsS.seismogenicCount() > 0 && fsS.seismogenicCount() < fsS.patchCount(),
        "s120 and s600 faults have the same patch count and brittle-ductile layout");
  bool geometrySame = true, stressSame = true;
  for (int j = 0; j < gp.downDipPatches; j++) {
    for (int i = 0; i < gp.alongStrikePatches; i++) {
      const FaultPatch& a = fsS.patch(i, j);
      const FaultPatch& b = fsL.patch(i, j);
      if (std::fabs(a.normalizedDepth - b.normalizedDepth) > 1e-12) geometrySame = false;
      if (std::fabs(a.alongStrikeM / rS - b.alongStrikeM / rL) > 1e-12) geometrySame = false;
      if (std::fabs(a.areaM2 / (rS * rS) - b.areaM2 / (rL * rL)) > 1e-12) geometrySame = false;
      if (std::fabs(a.direction.x - b.direction.x) > 1e-12 || std::fabs(a.direction.y - b.direction.y) > 1e-12 ||
          std::fabs(a.direction.z - b.direction.z) > 1e-12) {
        geometrySame = false;
      }
      if (a.seismogenic != b.seismogenic || a.velocityWeakening != b.velocityWeakening) geometrySame = false;
      if (std::fabs(a.criticalShearPa - b.criticalShearPa) > 1e-6 * std::max(1.0, a.criticalShearPa)) stressSame = false;
      if (std::fabs(a.normalStressPa - b.normalStressPa) > 1e-6 * std::max(1.0, a.normalStressPa)) stressSame = false;
      if (std::fabs(a.temperatureK - b.temperatureK) > 1e-6) stressSame = false;
    }
  }
  check(geometrySame, "s120 and s600 patch depths, offsets, areas and directions are the same fractions of the radius");
  check(stressSame, "s120 and s600 patches share the same stress and temperature state, so stress ratios match");
  check(near(fsS.stiffnessPaPerM() * rS, fsL.stiffnessPaPerM() * rL, 1e-2) &&
            near(fsS.plateVelocityMps() / rS, fsL.plateVelocityMps() / rL, 1e-24) &&
            near(fsS.alongStrikeLengthM() / rS, fsL.alongStrikeLengthM() / rL, 1e-12),
        "stiffness per normalized slip, plate rate per radius and fault length fraction match across radii");

  // A single-patch fault gives the same stick-slip event sequence; slip scales with R and moment with R^3.
  FaultGridParams single;
  single.alongStrikePatches = 1;
  single.downDipPatches = 1;
  single.downDipWidthFraction = 0.015;
  single.transferFraction = 0.0;
  FaultSystem oneS(smallInterior, center, single), oneL(largeInterior, center, single);
  const double dt = 1.0e10;
  for (int s = 0; s < 400; s++) {
    oneS.step(dt);
    oneL.step(dt);
  }
  const std::vector<Earthquake>& es = oneS.earthquakes();
  const std::vector<Earthquake>& el = oneL.earthquakes();
  bool eventsSame = !es.empty() && es.size() == el.size();
  if (eventsSame) {
    for (std::size_t k = 0; k < es.size(); k++) {
      if (es[k].step != el[k].step || es[k].patchCount != el[k].patchCount) eventsSame = false;
      if (!near(el[k].areaM2 / es[k].areaM2, 25.0, 1e-6)) eventsSame = false;
      if (!near(el[k].meanSlipM / es[k].meanSlipM, 5.0, 1e-6)) eventsSame = false;
      if (!near(el[k].magnitude - es[k].magnitude, (2.0 / 3.0) * std::log10(125.0), 1e-6)) eventsSame = false;
    }
  }
  check(eventsSame,
        "s120 and s600 repeat the same stick-slip events; slip scales with R, area with R^2 and M0 with R^3");

  // Slabs: scaling thermal age and the aging timescale with R^2 keeps h/R, thermal state and brittle flags equal.
  const double ratio = rS / rL;
  SubductionParams ps, pl;
  ps.thermalAgeSeconds *= ratio * ratio;
  ps.thermalAgingScaleSeconds *= ratio * ratio;
  SubductingSlab slabS(smallInterior, center, ps), slabL(largeInterior, center, pl);
  check(slabS.nodeCount() == slabL.nodeCount() && slabS.nodeCount() > 0,
        "s120 and s600 slabs have the same number of tracked nodes");
  bool slabSame = true;
  for (int k = 0; k < slabS.nodeCount() && k < slabL.nodeCount(); k++) {
    const SlabNode& a = slabS.node(k);
    const SlabNode& b = slabL.node(k);
    if (std::fabs(a.normalizedDepth - b.normalizedDepth) > 1e-12) slabSame = false;
    if (std::fabs(a.slabTemperatureK - b.slabTemperatureK) > 1e-6) slabSame = false;
    if (a.brittle != b.brittle || a.surroundingBrittle != b.surroundingBrittle || a.deepQuake != b.deepQuake) {
      slabSame = false;
    }
    if (std::fabs(a.pressurePa - b.pressurePa) > 1e-6 * std::max(1.0, a.pressurePa)) slabSame = false;
  }
  check(slabSame, "s120 and s600 slabs share normalized geometry, thermal state and brittle/deep-quake flags");
  check(near(slabS.slabThicknessM() / rS, slabL.slabThicknessM() / rL, 1e-12),
        "thermal age scaled with R^2 gives the same lithosphere thickness fraction h/R");
  check(near(slabS.deepQuakeDepthLimitM() / rS, slabL.deepQuakeDepthLimitM() / rL, 1e-12) &&
            near(slabS.maxBrittleDepthM() / rS, slabL.maxBrittleDepthM() / rL, 1e-12) &&
            slabS.maxBrittleDepthM() > 0.0 && slabS.deepQuakeDepthLimitM() < rS &&
            slabL.deepQuakeDepthLimitM() < rL,
        "the Wadati-Benioff limit and deepest cold-slab brittle node are the same radius fraction");
  check(near(slabS.dipRadians(), slabL.dipRadians(), 1e-12) &&
            near(slabS.trenchCoreTemperatureK(), slabL.trenchCoreTemperatureK(), 1e-6),
        "s120 and s600 slabs share dip and trench core temperature when thermal age scales with R^2");
}

void testTectonicRegion() {
  using namespace sandbox;
  RadiusWorld world(3000.0, 0);
  PlanetaryInterior interior(world, InteriorMode::EarthAnalogue);
  const double R = interior.radiusM();
  const D3 center = dir3(0.3, 0.8, -0.5);
  const TectonicRegionParams params = smallWorldTectonicParams(R);
  TectonicRegion region(interior, center, params);

  check(region.faultCount() == 3 && near(region.radiusM(), R) && near(region.timeSeconds(), 0.0),
        "a small-world region starts with three faults on one clock at its own radius");
  const FaultSystem& thrust = region.fault(TectonicFeature::ThrustStickSlip);
  const FaultSystem& normal = region.fault(TectonicFeature::NormalStickSlip);
  const FaultSystem& strikeSlip = region.fault(TectonicFeature::StrikeSlipRateState);
  check(thrust.params().style == FaultStyle::Thrust && thrust.params().rheology == FaultRheology::StickSlip &&
            normal.params().style == FaultStyle::Normal && normal.params().rheology == FaultRheology::StickSlip &&
            strikeSlip.params().style == FaultStyle::StrikeSlip &&
            strikeSlip.params().rheology == FaultRheology::RateState,
        "the region carries a thrust and a normal stick-slip fault and a rate-and-state strike-slip fault");
  check(thrust.seismogenicCount() > 0 && normal.seismogenicCount() > 0 && strikeSlip.seismogenicCount() > 0,
        "all three faults have seismogenic patches on the small world");

  // Epicentres lie near the player's start: the thrust under it, the others offset along strike and dip.
  auto angleBetween = [](const D3& a, const D3& b) { return std::acos(std::clamp(dot3(a, b), -1.0, 1.0)); };
  const D3 eThrust = region.epicenterDirection(TectonicFeature::ThrustStickSlip);
  const D3 eNormal = region.epicenterDirection(TectonicFeature::NormalStickSlip);
  const D3 eStrike = region.epicenterDirection(TectonicFeature::StrikeSlipRateState);
  check(angleBetween(eThrust, center) < 0.01 && angleBetween(eNormal, center) > 0.2 &&
            angleBetween(eStrike, center) > 0.2 && angleBetween(eNormal, eStrike) > 0.2 &&
            angleBetween(eThrust, eNormal) < 1.0 && angleBetween(eThrust, eStrike) < 1.0,
        "fault epicentres lie within the region: thrust under the player, normal and strike-slip offset");

  // Initial preload: seismogenic stick-slip patches start at half their critical shear.
  bool preloaded = true;
  int loadedCount = 0;
  for (int j = 0; j < thrust.downDipPatches(); j++) {
    for (int i = 0; i < thrust.alongStrikePatches(); i++) {
      const FaultPatch& p = thrust.patch(i, j);
      if (!p.seismogenic) continue;
      loadedCount++;
      const double shear = thrust.stiffnessPaPerM() * p.slipDeficitM;
      if (!near(shear, params.initialStressFraction * p.criticalShearPa, 1e-6 * p.criticalShearPa)) preloaded = false;
    }
  }
  check(loadedCount > 0 && preloaded,
        "initialStressFraction preloads every seismogenic thrust patch to that fraction of critical shear");

  // Small-world tuning: the slab is thick relative to R, its pull beats bending, and the strike-slip plate rate
  // clears the rate-and-state velocity floor.
  const SubductingSlab& slab = region.slab();
  check(slab.slabThicknessM() > R && slab.slabThicknessM() < 3.0 * R && slab.sinkingSpeedMps() > 0.0 &&
            near(slab.slabThicknessM() / R, 2.4, 1e-6),
        "the small-world slab is 2.4 R thick and sinks under its own pull");
  check(strikeSlip.plateVelocityMps() > 1.0e-12 && thrust.plateVelocityMps() > 0.0 &&
            normal.plateVelocityMps() > 0.0,
        "every fault moves at a positive plate rate and the rate-state fault clears the 1e-12 m/s floor");
  check(region.deepQuakeNodeCount() > 0 && region.deepestBrittleDepthM() > 0.0 && region.deepestBrittleDepthM() < R,
        "the sinking slab has deep-quake nodes and a brittle core inside the planet");

  // Step the clock: the slab tip should deepen while its core stays cold, and events should arrive from the
  // faults, each tagged with its source fault's style and rheology.
  const SlabNode tip0 = slab.node(slab.nodeCount() - 1);
  const double coldGap0 = tip0.ambientTemperatureK - tip0.slabTemperatureK;
  double meanCold0 = 0.0;
  for (int k = 0; k < slab.nodeCount(); k++)
    meanCold0 += slab.node(k).ambientTemperatureK - slab.node(k).slabTemperatureK;
  meanCold0 /= slab.nodeCount();
  int perFeature[3] = {};
  int firstStep[3] = { -1, -1, -1 };
  bool eventsValid = true;
  double strongest = 0.0;
  std::size_t drained = 0;
  const int regionSteps = 4000;
  const double dt = 1.0e8;
  for (int s = 0; s < regionSteps; s++) {
    region.step(dt);
    for (const TectonicEvent& e : region.pendingEvents()) {
      const int f = int(e.feature);
      if (f < 0 || f > 2) { eventsValid = false; continue; }
      if (firstStep[f] < 0) firstStep[f] = s;
      perFeature[f]++;
      const FaultSystem& src = region.fault(f);
      if (e.style != src.params().style || e.rheology != src.params().rheology) eventsValid = false;
      if (!(e.quake.magnitude > 0.0) || !std::isfinite(e.quake.magnitude) || !(e.quake.meanSlipM > 0.0) ||
          !(e.quake.areaM2 > 0.0) || e.quake.patchCount < 1) {
        eventsValid = false;
      }
      strongest = std::max(strongest, e.quake.magnitude);
    }
    drained += region.pendingEvents().size();
    region.clearPendingEvents();
  }
  check(firstStep[0] > 0 && firstStep[1] > 0 && firstStep[2] > 0 && strongest > 0.0,
        "the first earthquake from each fault arrives within the region's early loading window");
  check(eventsValid && drained > 0 && drained == region.totalEventCount(),
        "region events are drained once, totalEventCount matches, and every quake has valid geometry and magnitude");
  check(perFeature[0] > 0 && perFeature[1] > 0 && perFeature[2] > 0,
        "thrust, normal and rate-state strike-slip faults all produce earthquakes on the small world");
  bool tagsOk = true;
  for (int f = 0; f < 3; f++) {
    const FaultSystem& src = region.fault(f);
    if (src.earthquakes().size() != std::size_t(perFeature[f])) tagsOk = false;
  }
  check(tagsOk, "drained event counts match each fault's own earthquake history");
  check(near(region.timeSeconds(), regionSteps * dt, 1e-6),
        "the region clock advances by exactly the sum of its steps");

  double meanCold1 = 0.0;
  for (int k = 0; k < slab.nodeCount(); k++)
    meanCold1 += slab.node(k).ambientTemperatureK - slab.node(k).slabTemperatureK;
  meanCold1 /= slab.nodeCount();
  const SlabNode tip1 = slab.node(slab.nodeCount() - 1);
  const double coldGap1 = tip1.ambientTemperatureK - tip1.slabTemperatureK;
  check(tip1.depthM > tip0.depthM && coldGap1 > 0.5 * coldGap0 && meanCold1 > 0.5 * meanCold0 &&
            tip1.slabTemperatureK < tip1.ambientTemperatureK - 500.0,
        "the slab tip deepens and the slab core stays far colder than the mantle around it through a session");
  check(tip1.depthM < R && tip1.slabTemperatureK < tip1.ambientTemperatureK && tip1.pressurePa > 0.0,
        "the slab core stays inside the planet and under positive pressure");

  // Bad steps do nothing; a fresh region is reproducible.
  const double tBefore = region.timeSeconds();
  region.step(0.0);
  region.step(-1.0);
  region.step(std::numeric_limits<double>::quiet_NaN());
  region.step(std::numeric_limits<double>::infinity());
  check(region.timeSeconds() == tBefore, "zero, negative and non-finite steps leave the region clock unchanged");
  TectonicRegion again(interior, center, params);
  TectonicRegion againToo(interior, center, params);
  for (int s = 0; s < 8; s++) {
    again.step(dt);
    againToo.step(dt);
  }
  check(again.pendingEvents().size() == againToo.pendingEvents().size() &&
            again.slab().nodeCount() == againToo.slab().nodeCount() &&
            near(again.slab().sinkingSpeedMps(), againToo.slab().sinkingSpeedMps(), 1e-12),
        "two regions built from the same interior and parameters evolve identically");
}

void testPlateTectonics() {
  using namespace sandbox;
  RadiusWorld world(3000.0, 0);
  PlanetaryInterior interior(world, InteriorMode::EarthAnalogue);
  const double R = interior.radiusM();

  PlateWorldParams pp;
  pp.seed = 20261227ull;
  pp.evolutionIntervalSeconds = 0.0;  // this test keeps the mosaic fixed; testPlateEvolution covers the epochs
  PlateTectonics plate(interior, pp);
  const std::vector<PlateBoundaryArc>& arcs = plate.boundaries();

  check(plate.plateCount() >= 5 && plate.plateCount() <= 7,
        "the plate count is picked from the world seed (five to seven plates)");
  check(!arcs.empty() && plate.faultCount() == int(arcs.size()) && plate.faultCount() >= 4,
        "every plate boundary edge becomes one fault, so the number of faults follows the mosaic");
  check(plate.slabCount() >= 1, "a convergent boundary exists and carries a subducting slab");

  bool arcsValid = true, stylesOk = true, slabsOk = true;
  for (int i = 0; i < plate.faultCount(); i++) {
    const PlateBoundaryArc& a = arcs[std::size_t(i)];
    const FaultSystem& f = plate.fault(i);
    if (a.plateA < 0 || a.plateB < 0 || a.plateA == a.plateB || a.faultIndex != i) arcsValid = false;
    if (!(a.lengthRad > 0.0) || !(a.lengthM > 0.0) || !near(std::sqrt(dot3(a.mid, a.mid)), 1.0, 1e-9)) arcsValid = false;
    if (!(a.plateVelocityMps > 0.0) || !std::isfinite(a.plateVelocityMps)) arcsValid = false;
    if (a.style == PlateBoundaryStyle::Convergent) {
      if (a.faultStyle != FaultStyle::Thrust || a.rheology != FaultRheology::StickSlip) stylesOk = false;
      if (a.slabIndex < 0 || a.slabIndex >= plate.slabCount() || a.subductingPlate < 0 || a.overridingPlate < 0 ||
          a.subductingPlate == a.overridingPlate || !(a.convergenceMps > 0.0)) {
        slabsOk = false;
      } else {
        const SubductingSlab& s = plate.slab(a.slabIndex);
        if (!(s.sinkingSpeedMps() > 0.0) || !(s.slabThicknessM() > R) || s.nodeCount() <= 0) slabsOk = false;
        if (plate.slabBoundary(a.slabIndex) != i) slabsOk = false;
      }
    } else if (a.style == PlateBoundaryStyle::Divergent) {
      if (a.faultStyle != FaultStyle::Normal || a.rheology != FaultRheology::StickSlip || a.slabIndex >= 0) stylesOk = false;
    } else {
      if (a.faultStyle != FaultStyle::StrikeSlip || a.rheology != FaultRheology::RateState || a.slabIndex >= 0) stylesOk = false;
      if (!(f.plateVelocityMps() > 1.0e-12)) stylesOk = false;
    }
    if (!near(f.plateVelocityMps(), a.plateVelocityMps, 1e-12 * std::max(1.0, a.plateVelocityMps))) stylesOk = false;
    if (f.params().style != a.faultStyle || f.params().rheology != a.rheology) stylesOk = false;
  }
  check(arcsValid, "every boundary arc has two plates, a unit midpoint, positive length and positive loading rate");
  check(stylesOk, "boundary motion sets the fault style and rheology: thrust, normal and rate-state strike-slip");
  check(slabsOk, "each convergent boundary has a thick sinking slab with a brittle core beneath it");

  // Kinematics: the fault loading rate is the plate relative velocity across that boundary.
  bool kinematicsOk = true;
  for (int i = 0; i < plate.faultCount(); i++) {
    const PlateBoundaryArc& a = arcs[std::size_t(i)];
    const D3 vA = plate.plateVelocityMps(a.plateA, a.mid), vB = plate.plateVelocityMps(a.plateB, a.mid);
    const D3 vRel{ vB.x - vA.x, vB.y - vA.y, vB.z - vA.z };
    const double speed = std::sqrt(dot3(vRel, vRel));
    if (!near(speed, a.relativeSpeedMps, 1e-9 * std::max(1.0, speed))) kinematicsOk = false;
    if (a.style == PlateBoundaryStyle::Convergent && !(a.convergenceMps > 0.3 * speed - 1e-18)) kinematicsOk = false;
    if (a.style == PlateBoundaryStyle::Divergent && !(-a.convergenceMps > 0.3 * speed - 1e-18)) kinematicsOk = false;
    // The overriding plate lies on the side of the arc the landform sideSign names.
    if (a.style == PlateBoundaryStyle::Convergent) {
      D3 probe{ a.mid.x + a.normal.x * 0.02 * a.sideSign, a.mid.y + a.normal.y * 0.02 * a.sideSign,
                a.mid.z + a.normal.z * 0.02 * a.sideSign };
      probe = normalized(probe);
      if (plate.plateAt(probe) != a.overridingPlate) kinematicsOk = false;
    }
  }
  check(kinematicsOk,
        "fault rates equal the relative plate velocity, convergence signs match the style, and the overriding side matches sideSign");

  // The player can stand far from every fault: the mosaic is global, not centred on anyone.
  double farthest = 0.0;
  for (int i = 0; i < 600; i++) {
    const double z = 1.0 - 2.0 * (i + 0.5) / 600.0, rr = std::sqrt(std::max(0.0, 1.0 - z * z));
    const double th = 2.399963229728653 * i;
    double angle = 0.0;
    plate.nearestFault(D3{ rr * std::cos(th), z, rr * std::sin(th) }, &angle);
    farthest = std::max(farthest, angle);
  }
  check(farthest > 0.25, "some places on the planet lie more than a quarter radian from every boundary fault");

  // Determinism and seed dependence: same seed = same world, another seed = another mosaic.
  PlateTectonics same(interior, pp), other(interior, PlateWorldParams{ pp.seed + 1 });
  bool sameWorld = same.plateCount() == plate.plateCount() && same.faultCount() == plate.faultCount() &&
                   same.slabCount() == plate.slabCount();
  if (sameWorld) {
    for (int i = 0; i < plate.faultCount(); i++) {
      if (!near(dot3(same.boundaries()[std::size_t(i)].mid, arcs[std::size_t(i)].mid), 1.0, 1e-12)) sameWorld = false;
      if (same.boundaries()[std::size_t(i)].style != arcs[std::size_t(i)].style) sameWorld = false;
      if (same.fault(i).params().style != plate.fault(i).params().style) sameWorld = false;
    }
  }
  check(sameWorld, "the same seed builds the identical plates, boundaries and faults");
  bool differs = other.plateCount() != plate.plateCount() || other.faultCount() != plate.faultCount() ||
                 (other.faultCount() > 0 && !near(dot3(other.boundaries()[0].mid, arcs[0].mid), 1.0, 1e-6));
  check(differs, "a different seed builds a different plate mosaic");

  // The count of faults and plates is not hard-coded: several seeds give different mosaics and fault counts.
  bool countVaries = false, styleVaries = false;
  const int baseFaults = plate.faultCount(), basePlates = plate.plateCount();
  for (uint64_t s = 1; s <= 12; s++) {
    PlateTectonics q(interior, PlateWorldParams{ 9000ull + s });
    if (q.faultCount() != baseFaults || q.plateCount() != basePlates) countVaries = true;
    bool con = false, div = false, trans = false;
    for (const PlateBoundaryArc& a : q.boundaries()) {
      con = con || a.style == PlateBoundaryStyle::Convergent;
      div = div || a.style == PlateBoundaryStyle::Divergent;
      trans = trans || a.style == PlateBoundaryStyle::Transform;
    }
    if (con && div && trans) styleVaries = true;
  }
  check(countVaries, "the number of plates and faults changes with the seed, so it is not fixed");
  check(styleVaries, "seeds produce convergent, divergent and transform boundaries together");

  // Geometry scales with radius: same seed on a twice-as-large world repeats the mosaic and doubles rates.
  RadiusWorld bigWorld(6000.0, 0);
  PlanetaryInterior bigInterior(bigWorld, InteriorMode::EarthAnalogue);
  PlateTectonics big(bigInterior, pp);
  bool scaled = big.plateCount() == plate.plateCount() && big.faultCount() == plate.faultCount() &&
                big.slabCount() == plate.slabCount();
  if (scaled) {
    for (int i = 0; i < plate.faultCount(); i++) {
      const PlateBoundaryArc& a = arcs[std::size_t(i)];
      const PlateBoundaryArc& b = big.boundaries()[std::size_t(i)];
      if (!near(dot3(a.mid, b.mid), 1.0, 1e-12) || a.style != b.style) scaled = false;
      if (big.fault(i).alongStrikePatches() != plate.fault(i).alongStrikePatches()) scaled = false;
      if (!near(b.plateVelocityMps / a.plateVelocityMps, 2.0, 1e-6)) scaled = false;
    }
    for (int i = 0; i < plate.slabCount(); i++)
      if (!near(big.slab(i).slabThicknessM() / plate.slab(i).slabThicknessM(), 2.0, 1e-9)) scaled = false;
  }
  check(scaled, "same seed at double radius repeats the mosaic, patch layout and doubles plate rates and slab size");

  // Interaction: one fault's stress change loads a neighbour's patch, with a bounded ceiling.
  FaultSystem probeDst(interior, arcs[0].mid);
  bool patchFound = false;
  for (int j = 0; j < probeDst.downDipPatches() && !patchFound; j++) {
    for (int i = 0; i < probeDst.alongStrikePatches() && !patchFound; i++) {
      const FaultPatch p0 = probeDst.patch(i, j);
      if (!p0.seismogenic) continue;
      patchFound = true;
      probeDst.addPatchShearStress(i, j, 1.0e5);
      const FaultPatch p1 = probeDst.patch(i, j);
      check(near(p1.shearStressPa - p0.shearStressPa, 1.0e5, 1e-3 * std::max(1.0, p0.shearStressPa)),
            "addPatchShearStress raises a patch stress by the requested amount");
      check(near(p1.shearStressPa, probeDst.stiffnessPaPerM() * p1.slipDeficitM, 1e-6 * std::max(1.0, p1.shearStressPa)),
            "the stress change is stored as a slip-deficit change");
      probeDst.addPatchShearStress(i, j, 1.0e14);
      check(probeDst.patch(i, j).shearStressPa <= 1.2 * p1.criticalShearPa * (1.0 + 1e-9),
            "external loading of a patch is capped at 1.2 times its critical shear");
      probeDst.addPatchShearStress(i, j, -1.0e14);
      check(probeDst.patch(i, j).shearStressPa >= 0.0, "external unloading never makes a patch stress negative");
    }
  }
  check(patchFound, "the second boundary fault has a seismogenic patch to load");

  // Run the geological clock: earthquakes must arrive, be drained once, and trigger stress hand-overs.
  const double dt = 1.0e8;
  const int steps = 4000;
  int eventsByStyle[3] = {};
  int faultsWithEvents = 0;
  bool evOk = true;
  double strongest = 0.0;
  std::size_t drained = 0;
  PlateTectonics clockA(interior, pp);
  std::vector<int> perFault(std::size_t(clockA.faultCount()), 0);
  for (int s = 0; s < steps; s++) {
    clockA.step(dt);
    for (const TectonicEvent& e : clockA.pendingEvents()) {
      if (e.faultIndex < 0 || e.faultIndex >= clockA.faultCount()) { evOk = false; continue; }
      const PlateBoundaryArc& a = clockA.boundaries()[std::size_t(e.faultIndex)];
      if (e.style != a.faultStyle || e.rheology != a.rheology) evOk = false;
      if (!(e.quake.magnitude > 0.0) || !std::isfinite(e.quake.magnitude) || !(e.quake.meanSlipM > 0.0) ||
          !(e.quake.areaM2 > 0.0) || e.quake.patchCount < 1) {
        evOk = false;
      }
      eventsByStyle[int(a.style)]++;
      perFault[std::size_t(e.faultIndex)]++;
      strongest = std::max(strongest, e.quake.magnitude);
    }
    drained += clockA.pendingEvents().size();
    clockA.clearPendingEvents();
  }
  for (int c : perFault) faultsWithEvents += c > 0 ? 1 : 0;
  check(evOk && drained > 0 && drained == clockA.totalEventCount(),
        "plate-world events are drained once, totalEventCount matches, and every quake is valid and tagged by its fault");
  check(faultsWithEvents >= 2 && strongest > 0.0,
        "earthquakes arrive on several boundary faults, not only one, within the early loading window");
  check(clockA.stressTransfers() > 0, "new earthquakes hand an elastic stress change to other boundary faults");
  check(near(clockA.timeSeconds(), steps * dt, 1e-6), "the plate world clock advances by the sum of its steps");

  bool slabOk = true;
  for (int i = 0; i < clockA.slabCount(); i++) {
    const SubductingSlab& s = clockA.slab(i);
    if (!(s.sinkingSpeedMps() > 0.0) || s.nodeCount() < 2) slabOk = false;
    if (s.nodeCount() > 0) {
      const SlabNode& tip = s.node(s.nodeCount() - 1);
      if (!(tip.slabTemperatureK < tip.ambientTemperatureK - 500.0) || !(tip.depthM > 0.0) || !(tip.depthM <= R)) slabOk = false;
    }
  }
  check(slabOk, "every subducting slab keeps sinking and holds a cold core far below mantle temperature through a session");

  PlateTectonics clockB(interior, pp);
  clockB.step(0.0);
  clockB.step(-5.0);
  clockB.step(std::numeric_limits<double>::quiet_NaN());
  check(clockB.timeSeconds() == 0.0, "zero, negative and non-finite steps leave the plate world clock unchanged");
  for (int s = 0; s < 300; s++) {
    clockB.step(dt);
    clockB.clearPendingEvents();
  }
  PlateTectonics clockC(interior, pp);
  for (int s = 0; s < 300; s++) {
    clockC.step(dt);
    clockC.clearPendingEvents();
  }
  bool repeat = clockB.totalEventCount() == clockC.totalEventCount() && clockB.stressTransfers() == clockC.stressTransfers() &&
                clockB.faultCount() == clockC.faultCount();
  for (int i = 0; i < clockB.slabCount() && repeat; i++)
    if (!near(clockB.slab(i).sinkingSpeedMps(), clockC.slab(i).sinkingSpeedMps(), 1e-15)) repeat = false;
  check(repeat, "two plate worlds from the same seed and interior evolve identically");
}

void testVolcanoes() {
  using namespace sandbox;
  // 1. Solidus, liquidus and melt fraction.
  const double dry3 = mantleSolidusK(3.0e9, 0.0), wet3 = mantleSolidusK(3.0e9, 0.001);
  const double liq3 = mantleLiquidusK(3.0e9, 0.0);
  check(dry3 > 1000.0 && dry3 < 1300.0, "dry mantle solidus at 3 GPa sits above the cool interior mantle (calibrated)");
  check(wet3 < dry3 - 100.0, "water lowers the mantle solidus sharply (flux melting)");
  check(mantleSolidusK(6.0e9, 0.0) > dry3 && mantleSolidusK(1.0e9, 0.0) < dry3,
        "the dry solidus rises with pressure in the upper mantle");
  check(mantleMeltFraction(dry3 - 10.0, 3.0e9, 0.0) == 0.0 && mantleMeltFraction(liq3 + 10.0, 3.0e9, 0.0) == 1.0,
        "melt fraction is 0 below the solidus and 1 above the liquidus");
  check(near(mantleMeltFraction(0.5 * (dry3 + liq3), 3.0e9, 0.0), 0.5, 1e-9),
        "melt fraction is linear in temperature between solidus and liquidus");
  check(mantleMeltFraction(1300.0, 3.0e9, 0.002) > mantleMeltFraction(1300.0, 3.0e9, 0.0),
        "water raises the melt fraction at the same temperature and pressure");

  // 2. Viscosity and gas.
  const double etaBasalt = magmaViscosityPaS(1300.0, 0.50, 0.002), etaRhyolite = magmaViscosityPaS(1150.0, 0.72, 0.02);
  check(etaBasalt >= 10.0 && etaBasalt <= 1.0e4, "basalt melt viscosity is fluid (10-10^4 Pa s)");
  check(etaRhyolite >= 1.0e5 && etaRhyolite <= 1.0e9, "rhyolite melt viscosity is sticky (10^5-10^9 Pa s)");
  check(magmaViscosityPaS(1300.0, 0.72, 0.02) > magmaViscosityPaS(1300.0, 0.50, 0.02),
        "silica raises the melt viscosity");
  check(magmaViscosityPaS(1400.0, 0.6, 0.02) < magmaViscosityPaS(1100.0, 0.6, 0.02),
        "cooler melt viscosity is higher (Arrhenius)");
  check(magmaViscosityPaS(1200.0, 0.6, 0.03) < magmaViscosityPaS(1200.0, 0.6, 0.0), "dissolved water lowers melt viscosity");
  check(near(waterSolubilityFraction(4.0e6) / waterSolubilityFraction(1.0e6), 2.0, 1e-9),
        "Henry's law solubility scales with the square root of pressure");
  const double gasBasalt = gasVolumeFraction(4.0e6, 1300.0, 0.002, 0.50, etaBasalt);
  const double gasRhyolite = gasVolumeFraction(4.0e6, 1150.0, 0.024, 0.72, etaRhyolite);
  check(gasBasalt < 0.72 && gasRhyolite > 0.72,
        "dry basalt stays below the fragmentation threshold while wet rhyolite fragments");
  check(reposeSlopeDegrees(etaBasalt) >= 3.0 && reposeSlopeDegrees(etaBasalt) <= 10.0,
        "basalt shields repose at 3-10 degrees");
  check(reposeSlopeDegrees(etaRhyolite) >= 25.0 && reposeSlopeDegrees(etaRhyolite) <= 35.0,
        "viscous cones repose at 25-35 degrees");

  // 3. The plate world's volcano system.
  RadiusWorld world(3000.0, 0);
  PlanetaryInterior interior(world, InteriorMode::EarthAnalogue);
  const double dt = 1.0e8;
  PlateWorldParams pp;
  pp.seed = 20261227ull;
  pp.evolutionIntervalSeconds = 0.0;
  PlateTectonics plate(interior, pp);
  VolcanoWorld& vw = plate.volcanoes();
  const int ventCount = vw.volcanoCount();
  int shields = 0, strats = 0, hotspots = 0, meltingVents = 0, validVents = 0;
  bool slopeOk = true, sourceOk = true;
  for (int i = 0; i < ventCount; i++) {
    const VolcanoVent& v = vw.volcano(i);
    if (v.kind == VolcanoKind::Stratovolcano) {
      strats++;
      if (!(v.slopeDegrees >= 25.0 && v.slopeDegrees <= 35.0)) slopeOk = false;
    } else {
      shields++;
      if (!(v.slopeDegrees >= 3.0 && v.slopeDegrees <= 10.0)) slopeOk = false;
    }
    if (v.hotspot) hotspots++;
    if (v.magma.melting) meltingVents++;
    const bool unit = std::fabs(std::sqrt(dot3(v.center, v.center)) - 1.0) < 1e-9;
    const bool finite = std::isfinite(v.radiusFrac) && std::isfinite(v.heightFrac) && std::isfinite(v.magma.meltFraction) &&
                        std::isfinite(v.magma.viscosityPaS) && std::isfinite(v.magma.gasFraction) &&
                        std::isfinite(v.overpressurePa) && std::isfinite(v.roofStrengthPa);
    const bool shape = v.radiusFrac > 0.01 && v.heightFrac > 0.0 && v.craterFrac > 0.0 && v.craterFrac < 0.65 &&
                       v.depressionFrac > 0.0 && v.depressionFrac <= 0.5 * v.heightFrac + 1e-9;
    const bool chamber = v.roofStrengthPa >= 0.5 * 5.0e6 && v.roofStrengthPa <= 5.0e6 + 1e-6 && v.overpressurePa > 0.0 &&
                         v.overpressurePa < v.roofStrengthPa && v.chamberRadiusFrac > 0.0 && v.roofDepthFrac > 0.0;
    if (unit && finite && shape && chamber) validVents++;
    // The source state must come from sampleInterior at the calibrated depth.
    const double depth = (v.kind == VolcanoKind::Stratovolcano ? 0.06 : 0.10) * interior.radiusM();
    const InteriorSample s = interior.sampleInterior(v.center, depth);
    if (v.kind == VolcanoKind::Stratovolcano && (v.magma.sourceTemperatureK != s.temperatureK || v.magma.sourcePressurePa != s.pressurePa))
      sourceOk = false;
    if (v.magma.melting != (v.magma.meltFraction > 0.025)) sourceOk = false;
    if (v.magma.flux != (v.kind == VolcanoKind::Stratovolcano)) sourceOk = false;
  }
  check(ventCount > 0 && shields > 0 && strats > 0 && hotspots > 0,
        "the plate world hosts shield volcanoes, stratovolcanoes and hotspots");
  check(validVents == ventCount, "every vent has a unit centre, finite state and a valid cone and chamber");
  check(slopeOk, "shield slopes stay at 3-10 degrees and stratovolcano slopes at 25-35 degrees");
  check(sourceOk && meltingVents > 0, "vent magma comes from sampleInterior and melts above the percolation threshold");
  check(shields > 0 && strats > 0 &&
            [&] {
              for (int i = 0; i < ventCount; i++) {
                const VolcanoVent& v = vw.volcano(i);
                if (v.kind == VolcanoKind::Stratovolcano && v.magma.silicaFraction <= 0.58) return false;
                if (v.kind == VolcanoKind::Shield && v.magma.gasFraction >= 0.72) return false;
              }
              return true;
            }(),
        "arc vents are wet, silica-rich and gas-rich while shield vents are dry basalt");

  // 4. Run the world: chambers fill, dikes open, eruptions change the cones, calderas collapse.
  const int steps = 3000;
  int effusive = 0, explosive = 0, calderas = 0, shieldEruptions = 0, stratEruptions = 0;
  int eventsOk = 0, eventsBad = 0;
  double maxColumn = 0.0, maxVol = 0.0, maxRate = 0.0;
  bool activeOk = true;
  for (int s = 0; s < steps; s++) {
    plate.step(dt);
    for (const VolcanoEruption& e : vw.pendingEruptions()) {
      const bool explosiveEvent = e.style == EruptionStyle::Explosive;
      if (explosiveEvent)
        explosive++;
      else
        effusive++;
      if (e.kind == VolcanoKind::Shield)
        shieldEruptions++;
      else
        stratEruptions++;
      if (e.caldera) calderas++;
      const bool ok = std::isfinite(e.volumeM3) && e.volumeM3 > 0.0 && e.center.x == vw.volcano(e.vent).center.x &&
                      e.overpressureAfterPa < e.overpressureBeforePa && e.intensity >= 0.0 && e.intensity <= 1.0 &&
                      (explosiveEvent ? (e.ashColumnHeightM > 0.0 && e.gasFraction >= 0.72)
                                      : (e.ashColumnHeightM == 0.0 && e.gasFraction < 0.72)) &&
                      (!e.caldera || e.calderaDropM > 0.0) && e.meltFraction > 0.0;
      if (ok)
        eventsOk++;
      else
        eventsBad++;
      maxColumn = std::max(maxColumn, e.ashColumnHeightM);
      maxVol = std::max(maxVol, e.volumeM3);
    }
    vw.clearPendingEruptions();
    for (int i = 0; i < vw.volcanoCount(); i++) {
      const VolcanoVent& v = vw.volcano(i);
      if (!(v.magma.meltFraction >= 0.0 && v.magma.meltFraction <= 1.0) || !std::isfinite(v.overpressurePa) ||
          v.radiusFrac > 0.12 + 1e-9 || v.heightFrac > 0.06 + 1e-9 || v.overpressurePa > 2.0 * v.roofStrengthPa + 1.0)
        activeOk = false;
      maxRate = std::max(maxRate, v.eruptionCount > 0 ? double(v.eruptionCount) : 0.0);
    }
  }
  int grewVents = 0, calderaVents = 0, reachedCap = 0;
  for (int i = 0; i < ventCount; i++) {
    const VolcanoVent& v = vw.volcano(i);
    if (v.eruptionCount > 0) grewVents++;
    if (v.calderaCount > 0) calderaVents++;
    if (v.radiusFrac >= 0.12 - 1e-9 || v.heightFrac >= 0.06 - 1e-9) reachedCap++;
  }
  check(effusive > 0 && shieldEruptions > 0, "fluid basalt vents erupt effusively and build lava flows");
  check(explosive > 0 && stratEruptions > 0, "sticky gas-rich vents erupt explosively with ash columns");
  check(eventsBad == 0 && eventsOk == effusive + explosive,
        "every eruption drains chamber overpressure, scales to the magma and matches its style");
  check(activeOk, "chambers stay finite and cones stay inside their size caps over long play");
  check(calderas > 0 && calderaVents > 0 && maxColumn > 0.0 && maxVol > 0.0,
        "a large explosive drain collapses a caldera and sinks the summit");
  check(grewVents > 0, "eruptions change the ground: cones grow, spread or collapse");
  check(vw.totalEruptions() == effusive + explosive && vw.effusiveCount() == effusive &&
            vw.explosiveCount() == explosive && vw.calderaCount() == calderas,
        "eruption counters match the queued events");
  check(vw.totalSteps() == steps && vw.timeSeconds() > 0.0, "the volcano clock advances with the geological clock");
  (void)maxRate;

  // 5. Determinism: the same seed and steps give the same vents, chambers and eruptions.
  {
    VolcanoParams vp;
    VolcanoWorld a(interior, 0xabcdef123ull, vp), b(interior, 0xabcdef123ull, vp);
    a.placeVents(plate.boundaries());
    b.placeVents(plate.boundaries());
    for (int s = 0; s < 800; s++) {
      a.step(dt, plate.boundaries());
      b.step(dt, plate.boundaries());
      a.clearPendingEruptions();
      b.clearPendingEruptions();
    }
    bool same = a.volcanoCount() == b.volcanoCount() && a.totalEruptions() == b.totalEruptions() &&
                a.calderaCount() == b.calderaCount() && a.timeSeconds() == b.timeSeconds();
    for (int i = 0; i < a.volcanoCount() && same; i++) {
      const VolcanoVent& va = a.volcano(i);
      const VolcanoVent& vb = b.volcano(i);
      if (va.center.x != vb.center.x || va.center.y != vb.center.y || va.center.z != vb.center.z ||
          va.heightFrac != vb.heightFrac || va.radiusFrac != vb.radiusFrac || va.overpressurePa != vb.overpressurePa ||
          va.eruptionCount != vb.eruptionCount)
        same = false;
    }
    check(same, "two volcano worlds with the same seed evolve identically");
  }

  // 6. Radius invariance (same seed, same normalized geometry and time step scaled with R): vent layout, slopes,
  // magma state, normalized cone shapes and eruption styles stay the same, while volumes scale with R^3.
  {
    RadiusWorld worldA(120000.0, 0), worldB(600000.0, 0);
    PlanetaryInterior intA(worldA, InteriorMode::EarthAnalogue), intB(worldB, InteriorMode::EarthAnalogue);
    VolcanoParams vp;
    VolcanoWorld a(intA, 20261227ull ^ 0x3c6ef372fe94f82bull, vp), b(intB, 20261227ull ^ 0x3c6ef372fe94f82bull, vp);
    a.placeVents(plate.boundaries());
    b.placeVents(plate.boundaries());
    // Pressure grows as 1/R at a fixed step, so the scaled step grows with R to keep the normalized time.
    const double dtA = 1.0e8 * (120000.0 / 3000.0), dtB = dtA * (600000.0 / 120000.0);
    bool sameLayout = a.volcanoCount() == b.volcanoCount() && a.volcanoCount() > 0;
    for (int i = 0; i < a.volcanoCount() && sameLayout; i++) {
      const VolcanoVent& va = a.volcano(i);
      const VolcanoVent& vb = b.volcano(i);
      if (va.kind != vb.kind || std::acos(std::clamp(dot3(va.center, vb.center), -1.0, 1.0)) > 1e-12 ||
          std::fabs(va.radiusFrac - vb.radiusFrac) > 1e-9 ||
          std::fabs(va.heightFrac - vb.heightFrac) > 1e-9 || std::fabs(va.slopeDegrees - vb.slopeDegrees) > 1e-9 ||
          std::fabs(va.magma.meltFraction - vb.magma.meltFraction) > 1e-9 ||
          std::fabs(va.magma.silicaFraction - vb.magma.silicaFraction) > 1e-9 ||
          std::fabs(va.magma.gasFraction - vb.magma.gasFraction) > 1e-9 ||
          std::fabs(va.roofStrengthPa / va.overpressurePa - vb.roofStrengthPa / vb.overpressurePa) > 1e-9)
        sameLayout = false;
    }
    int aEff = 0, aExp = 0, bEff = 0, bExp = 0, aCal = 0, bCal = 0;
    double aVol = 0.0, bVol = 0.0;
    const int invSteps = 600;
    for (int s = 0; s < invSteps; s++) {
      a.step(dtA, plate.boundaries());
      b.step(dtB, plate.boundaries());
      for (const VolcanoEruption& e : a.pendingEruptions()) {
        aVol += e.volumeM3;
        if (e.style == EruptionStyle::Explosive)
          aExp++;
        else
          aEff++;
        if (e.caldera) aCal++;
      }
      for (const VolcanoEruption& e : b.pendingEruptions()) {
        bVol += e.volumeM3;
        if (e.style == EruptionStyle::Explosive)
          bExp++;
        else
          bEff++;
        if (e.caldera) bCal++;
      }
      a.clearPendingEruptions();
      b.clearPendingEruptions();
    }
    bool sameRun = aEff == bEff && aExp == bExp && aCal == bCal && a.totalEruptions() == b.totalEruptions() &&
                   a.volcanoCount() == b.volcanoCount();
    for (int i = 0; i < a.volcanoCount() && sameRun; i++) {
      const VolcanoVent& va = a.volcano(i);
      const VolcanoVent& vb = b.volcano(i);
      if (std::fabs(va.heightFrac - vb.heightFrac) > 1e-6 || std::fabs(va.radiusFrac - vb.radiusFrac) > 1e-6 ||
          std::fabs(va.craterFrac - vb.craterFrac) > 1e-6 || std::fabs(va.depressionFrac - vb.depressionFrac) > 1e-6 ||
          std::fabs(va.overpressurePa / va.roofStrengthPa - vb.overpressurePa / vb.roofStrengthPa) > 1e-5)
        sameRun = false;
    }
    const bool volumeScales = aVol > 0.0 && std::fabs(bVol / aVol / 125.0 - 1.0) < 1e-4;
    check(sameLayout, "radius scaling: vent layout, slopes and magma state are the same on 120 km and 600 km worlds");
    check(sameRun, "radius scaling: normalized cones and eruption times match at the same scaled time step");
    check(volumeScales, "radius scaling: erupted volumes grow with R^3 while cone shapes stay the same");
  }
}

void testVortexRings() {
  using namespace sandbox;
  const double Pi = 3.14159265358979323846;
  auto relNear = [](double a, double b, double tol) {
    return std::fabs(a - b) <= tol * std::max({ 1e-300, std::fabs(a), std::fabs(b) });
  };

  // 1. Magnus-Tetens saturation, Kelvin-Saffman speed, ambient profile helpers and state names.
  const double e20 = magnusTetensSaturationPa(293.15);
  check(e20 > 2300.0 && e20 < 2380.0, "Magnus-Tetens gives about 2.34 kPa saturation vapor pressure at 20 C");
  check(magnusTetensSaturationPa(303.15) > e20 && magnusTetensSaturationPa(283.15) < e20,
        "saturation vapor pressure rises with temperature");
  check(std::isfinite(magnusTetensSaturationPa(-1000.0)) && std::isfinite(magnusTetensSaturationPa(5000.0)),
        "Magnus-Tetens returns finite pressure at extreme temperatures");
  const double q20 = saturationVaporFraction(293.15, 101325.0);
  check(q20 > 0.0135 && q20 < 0.0155, "saturation vapor mass fraction at 20 C and sea-level pressure is about 0.0145");
  check(saturationVaporFraction(293.15, 50000.0) > q20, "saturation vapor fraction rises as ambient pressure falls");
  const double qHot = saturationVaporFraction(600.0, 101325.0);
  check(qHot > 0.9 && qHot < 1.0, "hot saturation vapor fraction stays below one after clamping e_s to 0.99 P");

  const double ks = kelvinSaffmanSpeedMps(10.0, 2.0, 0.4);
  check(near(ks, 10.0 / (4.0 * Pi * 2.0) * (std::log(8.0 * 2.0 / 0.4) - 0.25), 1e-12),
        "Kelvin-Saffman speed follows Gamma / (4 pi R) * (ln(8R/a) - 1/4)");
  check(kelvinSaffmanSpeedMps(10.0, 2.0, 2.0) >= 0.0 && kelvinSaffmanSpeedMps(0.0, 0.0, 0.0) == 0.0 &&
            kelvinSaffmanSpeedMps(std::nan(""), 2.0, 0.4) == 0.0,
        "Kelvin-Saffman is nonnegative for thick rings and zero for degenerate or invalid geometry");

  check(near(ringAmbientPressurePa(0.0, 3000.0, 101325.0, 0.2), 101325.0, 1e-9),
        "ambient pressure at the surface is the surface pressure");
  check(near(ringAmbientPressurePa(600.0, 3000.0, 101325.0, 0.2), 101325.0 * std::exp(-1.0), 1e-6),
        "ambient pressure falls exponentially with one scale height per 0.2 R");
  check(near(ringAmbientPressurePa(0.01 * 120000.0, 120000.0, 101325.0, 0.2),
             ringAmbientPressurePa(0.01 * 600000.0, 600000.0, 101325.0, 0.2), 1e-7),
        "ambient pressure matches at the same altitude fraction on 120 km and 600 km worlds");
  check(near(ringAmbientTemperatureK(0.0, 3000.0, 290.0, 0.25), 290.0, 1e-12),
        "ambient temperature at the surface is the surface temperature");
  check(near(ringAmbientTemperatureK(0.4 * 3000.0, 3000.0, 290.0, 0.25), 290.0 * (1.0 - 0.1), 1e-12),
        "ambient temperature follows the normalized lapse rate");
  check(ringAmbientTemperatureK(1000.0 * 3000.0, 3000.0, 290.0, 0.5) == 60.0,
        "ambient temperature is floored at 60 K");

  check(std::strcmp(vortexRingStateName(true, false), "rising") == 0 &&
            std::strcmp(vortexRingStateName(false, true), "broken down") == 0 &&
            std::strcmp(vortexRingStateName(false, false), "faded") == 0,
        "vortex ring state names cover rising, broken down and faded");

  // 2. Formation-number gating and initial ring state on the 3 km test world.
  RadiusWorld world(3000.0, 0);
  PlanetaryInterior interior(world, InteriorMode::EarthAnalogue);
  const double R = interior.radiusM();
  VortexRingParams vp;
  VolcanoVent vent;
  vent.kind = VolcanoKind::Shield;
  vent.radiusFrac = 0.06;
  vent.craterFrac = 0.10;
  vent.heightFrac = 0.01;
  vent.center = normalized(D3{ 0.3, 0.5, 0.8 });
  const double rv = vp.ventRadiusOfCrater * vent.craterFrac * vent.radiusFrac * R;
  const double D = 2.0 * rv;
  auto volumeForFn = [&](const VortexRingParams& p, double radius, const VolcanoVent& v, double fn) {
    const double ventRadius = p.ventRadiusOfCrater * v.craterFrac * v.radiusFrac * radius;
    return fn * 2.0 * ventRadius * Pi * ventRadius * ventRadius / p.slugGasFraction;
  };
  auto makeEruption = [&](double fn, const VortexRingParams& p, double radius, const VolcanoVent& v) {
    VolcanoEruption e;
    e.vent = 0;
    e.kind = VolcanoKind::Shield;
    e.style = EruptionStyle::Effusive;
    e.center = v.center;
    e.volumeM3 = volumeForFn(p, radius, v, fn);
    e.viscosityPaS = 100.0;
    e.sourceTemperatureK = 1300.0;
    e.gasFraction = 0.1;
    e.intensity = 0.5;
    return e;
  };

  {
    VortexRingSystem rings(interior, 1234, vp);
    const VolcanoEruption good = makeEruption(4.0, vp, R, vent);
    check(!rings.spawnFromEruption(makeEruption(0.5, vp, R, vent), vent),
          "a slug below the minimum formation number dissipates without a ring");
    VolcanoEruption bad = good;
    bad.style = EruptionStyle::Explosive;
    check(!rings.spawnFromEruption(bad, vent), "an explosive ash eruption does not spawn a vortex ring");
    VolcanoVent strat = vent;
    strat.kind = VolcanoKind::Stratovolcano;
    check(!rings.spawnFromEruption(good, strat), "a stratovolcano vent does not spawn a basaltic vortex ring");
    bad = good;
    bad.viscosityPaS = vp.maxViscosityPaS * 2.0;
    check(!rings.spawnFromEruption(bad, vent), "sticky magma above the viscosity cap rejects a ring");
    bad = good;
    bad.viscosityPaS = 0.0;
    check(!rings.spawnFromEruption(bad, vent), "zero viscosity rejects an invalid eruption");
    bad = good;
    bad.volumeM3 = -1.0;
    check(!rings.spawnFromEruption(bad, vent), "a nonpositive eruption volume rejects a ring");
    bad = good;
    bad.center = D3{ 0.0, 0.0, 0.0 };
    check(!rings.spawnFromEruption(bad, vent), "an eruption with no direction rejects a ring");
    VolcanoVent badVent = vent;
    badVent.craterFrac = 0.0;
    check(!rings.spawnFromEruption(good, badVent), "a zero crater fraction rejects a ring");
    check(rings.ringCount() == 0 && rings.activeCount() == 0 && rings.totalSpawned() == 0 && rings.totalDissolved() == 0,
          "rejected eruptions leave the vortex-ring system empty");

    check(rings.spawnFromEruption(good, vent), "a clean effusive shield pulse at formation number 4 spawns a ring");
    check(rings.ringCount() == 1 && rings.activeCount() == 1 && rings.totalSpawned() == 1 &&
              rings.totalDissolved() == 0,
          "spawning records one active ring and increments the spawn counter");
    const VortexRing& r0 = rings.ring(0);
    const double pStart = ringAmbientPressurePa(r0.startAltitudeM, R, vp.surfacePressurePa,
                                                 vp.atmosphereScaleHeightFraction);
    const double rhoStart = pStart / (vp.gasConstantDry * ringAmbientTemperatureK(
                                                           r0.startAltitudeM, R, r0.surfaceTemperatureK,
                                                           vp.temperatureLapseFactor));
    const double expectedCirculation = 0.5 * vp.gasExitSpeedMps * vp.optimalFormationNumber * D;
    const double expectedVolume = 2.0 * Pi * Pi * r0.majorRadiusM * r0.coreRadiusM * r0.coreRadiusM;
    const double expectedTemperature = vp.initialTemperatureFraction * 1300.0;
    const double expectedDensity = pStart / (vp.gasConstantSteam * expectedTemperature);
    check(near(r0.ventRadiusM, rv, 1e-12) && near(r0.startAltitudeM, vent.heightFrac * R, 1e-9) &&
              near(r0.altitudeM, r0.startAltitudeM, 1e-12) && r0.climbM == 0.0,
          "the vent radius and rim altitude scale with the crater and planet radius");
    check(near(r0.formationNumber, 4.0, 1e-12) && r0.plumeWakeFraction == 0.0,
          "the ring records its formation number and no plume wake below the cap");
    check(near(r0.majorRadiusM, vp.initialRadiusOfVent * rv, 1e-12) &&
              near(r0.coreRadiusM, vp.initialCoreFraction * r0.majorRadiusM, 1e-12),
          "initial ring major radius and core radius follow the roll-up fractions of the vent");
    check(near(r0.circulationM2PerS, expectedCirculation, 1e-9),
          "initial circulation is one half exit speed times the optimal ring slug length");
    check(near(r0.temperatureK, expectedTemperature, 1e-9) && near(r0.densityKgM3, expectedDensity, 1e-12) &&
              near(r0.totalMassKg, expectedDensity * expectedVolume, 1e-9) &&
              near(r0.vaporMassKg, r0.totalMassKg * vp.initialVaporMassFraction, 1e-9),
          "the fresh ring carries the steam density, mass, vapor share and source temperature");
    check(near(r0.impulseKgMps, Pi * rhoStart * expectedCirculation * r0.majorRadiusM * r0.majorRadiusM, 1e-6),
          "initial impulse follows pi * rho_amb * Gamma * R^2");
    check(near(dot3(r0.center, vent.center), 1.0, 1e-12) && near(dot3(r0.axis, r0.center), 1.0, 1e-12) &&
              r0.cloudFraction == 0.0 && r0.alive && !r0.brokeDown && r0.steps == 0 && r0.ageSeconds == 0.0,
          "a new ring starts transparent and upright above its vent");
  }

  {
    VortexRingSystem plume(interior, 7, vp);
    check(plume.spawnFromEruption(makeEruption(10.0, vp, R, vent), vent) && plume.ringCount() == 1,
          "a long gas slug still spawns a capped ring");
    const VortexRing& longRing = plume.ring(0);
    check(near(longRing.formationNumber, 10.0, 1e-9) &&
              near(longRing.circulationM2PerS,
                   0.5 * vp.gasExitSpeedMps * vp.optimalFormationNumber * D, 1e-9) &&
              near(longRing.plumeWakeFraction, (10.0 - vp.optimalFormationNumber) / 10.0, 1e-9),
          "a long slug caps the ring slug at the optimal formation number and leaves the rest as plume wake");
    VortexRingSystem mid(interior, 8, vp);
    mid.spawnFromEruption(makeEruption(2.0, vp, R, vent), vent);
    check(near(mid.ring(0).formationNumber, 2.0, 1e-9) &&
              near(mid.ring(0).circulationM2PerS, 0.5 * vp.gasExitSpeedMps * 2.0 * D, 1e-9) &&
              mid.ring(0).plumeWakeFraction == 0.0,
          "a slug between the minimum and optimal formation numbers forms a full uncapped ring");
  }

  {
    VortexRingParams nanParams;
    nanParams.optimalFormationNumber = std::numeric_limits<double>::quiet_NaN();
    nanParams.formationMax = std::numeric_limits<double>::quiet_NaN();
    nanParams.formationMin = std::numeric_limits<double>::quiet_NaN();
    nanParams.maxViscosityPaS = std::numeric_limits<double>::quiet_NaN();
    nanParams.windSpeedMps = std::numeric_limits<double>::quiet_NaN();
    nanParams.windShearPerS = std::numeric_limits<double>::quiet_NaN();
    nanParams.maxAgeSeconds = std::numeric_limits<double>::quiet_NaN();
    nanParams.surfacePressurePa = std::numeric_limits<double>::quiet_NaN();
    nanParams.circulationFloorM2PerS = std::numeric_limits<double>::quiet_NaN();
    VortexRingSystem clamped(interior, 5, nanParams);
    const VortexRingParams& c = clamped.params();
    check(c.optimalFormationNumber == 4.0 && c.formationMax == 4.5 && c.formationMin == 0.8 &&
              c.maxViscosityPaS == 2.0e4 && c.windSpeedMps == 3.0 && c.windShearPerS == 0.01 &&
              c.maxAgeSeconds == 180.0 && c.surfacePressurePa == 101325.0 &&
              c.circulationFloorM2PerS == 0.2,
          "NaN vortex parameters are replaced with finite physical defaults");
    check(clamped.spawnFromEruption(makeEruption(4.0, c, R, vent), vent),
          "a world with sanitized parameters still spawns rings");
  }

  // 3. A short-lived world fills to the ring capacity and recycles broken rings on the next spawn.
  {
    VortexRingParams shortLife = vp;
    shortLife.maxAgeSeconds = 0.1;
    shortLife.windSpeedMps = 0.0;
    shortLife.windShearPerS = 0.0;
    VortexRingSystem cap(interior, 9, shortLife);
    const VolcanoEruption er = makeEruption(4.0, shortLife, R, vent);
    int made = 0;
    for (int i = 0; i < 40; i++)
      if (cap.spawnFromEruption(er, vent)) made++;
    check(made == 32 && cap.ringCount() == 32 && cap.activeCount() == 32,
          "the vortex-ring system caps simultaneous rings at 32");
    cap.step(0.2);
    check(cap.activeCount() == 0 && cap.totalDissolved() == 32 && cap.totalSpawned() == 32,
          "every ring expires once its maximum age passes");
    check(cap.spawnFromEruption(er, vent) && cap.ringCount() == 1 && cap.activeCount() == 1 &&
              cap.totalSpawned() == 33,
          "dead rings are pruned so the ring buffer can spawn again");
  }

  // 4. Step physics: Kelvin-Saffman climb, entrainment mass and heat mixing, buoyant impulse, condensation.
  {
    VortexRingParams calm = vp;
    calm.windSpeedMps = 0.0;
    calm.windShearPerS = 0.0;
    VortexRingSystem steady(interior, 42, calm);
    steady.spawnFromEruption(makeEruption(4.0, calm, R, vent), vent);
    const VortexRing initial = steady.ring(0);
    const double dt = 0.5;
    const double selfSpeed = kelvinSaffmanSpeedMps(initial.circulationM2PerS, initial.majorRadiusM,
                                                   initial.coreRadiusM);
    steady.step(dt);
    const VortexRing& after = steady.ring(0);
    check(near(after.altitudeM, initial.altitudeM + selfSpeed * dt, 1e-9) && after.altitudeM > initial.altitudeM &&
              near(after.ascentSpeedMps, selfSpeed, 1e-9),
          "a ring climbs by its Kelvin-Saffman self speed");
    check(near(after.climbM, after.altitudeM - after.startAltitudeM, 1e-12) &&
              near(after.majorRadiusM, initial.majorRadiusM + calm.entrainmentCoefficient * after.climbM, 1e-12) &&
              near(after.coreRadiusM, initial.coreRadiusM + calm.coreGrowthCoefficient * after.climbM, 1e-12),
          "climb distance drives linear major-radius and core-radius entrainment");
    const double pNow = ringAmbientPressurePa(after.altitudeM, R, calm.surfacePressurePa,
                                             calm.atmosphereScaleHeightFraction);
    const double tNow = ringAmbientTemperatureK(after.altitudeM, R, after.surfaceTemperatureK,
                                                calm.temperatureLapseFactor);
    const double rhoNow = pNow / (calm.gasConstantDry * tNow);
    const double volume0 = 2.0 * Pi * Pi * initial.majorRadiusM * initial.coreRadiusM * initial.coreRadiusM;
    const double volume = 2.0 * Pi * Pi * after.majorRadiusM * after.coreRadiusM * after.coreRadiusM;
    const double entrained = rhoNow * std::max(0.0, volume - volume0);
    check(after.totalMassKg > initial.totalMassKg && near(after.totalMassKg, initial.totalMassKg + entrained, 1e-9) &&
              near(after.vaporMassKg, initial.vaporMassKg + entrained * calm.ambientVaporFraction, 1e-9) &&
              near(after.densityKgM3, after.totalMassKg / volume, 1e-9),
          "entrained ambient air adds mass and vapor to the torus volume");
    check(near(after.temperatureK,
               (initial.totalMassKg * initial.temperatureK + entrained * tNow) / after.totalMassKg, 1e-9) &&
              after.temperatureK < initial.temperatureK,
          "entrained cool air mixes heat into the ring temperature");
    const double expectedImpulse = std::max(
        0.0, initial.impulseKgMps + (rhoNow - after.densityKgM3) * after.gravityMps2 * volume * dt);
    check(after.impulseKgMps > initial.impulseKgMps && near(after.impulseKgMps, expectedImpulse, 1e-6),
          "warm steam buoyancy adds vertical impulse to the ring");
    check(near(after.circulationM2PerS,
               after.impulseKgMps / (Pi * rhoNow * after.majorRadiusM * after.majorRadiusM), 1e-9),
          "circulation follows impulse divided by pi * rho_amb * R^2");
    const double qVapor = after.vaporMassKg / after.totalMassKg;
    check(near(after.cloudFraction,
               std::clamp(qVapor - saturationVaporFraction(after.temperatureK, pNow), 0.0, 1.0), 1e-12),
          "cloud fraction is the excess vapor over saturation at the local pressure");

    double maxCloud = 0.0;
    bool widened = false, cooled = false;
    for (int i = 0; i < 120 && steady.ring(0).alive; i++) {
      steady.step(0.5);
      const VortexRing& r = steady.ring(0);
      maxCloud = std::max(maxCloud, r.cloudFraction);
      if (r.majorRadiusM > initial.majorRadiusM * 1.2) widened = true;
      if (r.temperatureK < initial.temperatureK) cooled = true;
    }
    const VortexRing& dead = steady.ring(0);
    check(maxCloud > 0.0 && maxCloud <= 1.0, "cooling steam condenses into a white cloud inside the ring");
    check(widened && cooled && !dead.alive && dead.brokeDown && steady.activeCount() == 0 &&
              steady.totalDissolved() == 1 && near(dead.breakdownAltitudeM, dead.altitudeM, 1e-12) &&
              std::strcmp(vortexRingStateName(dead.alive, dead.brokeDown), "broken down") == 0,
          "the ring widens and cools as it rises, then breaks down and records its altitude");
  }

  // 5. Wind drift and shear tilt versus a calm world.
  {
    VortexRingParams calm = vp;
    calm.windSpeedMps = 0.0;
    calm.windShearPerS = 0.0;
    VortexRingSystem still(interior, 77, calm), windy(interior, 77, vp);
    still.spawnFromEruption(makeEruption(4.0, calm, R, vent), vent);
    windy.spawnFromEruption(makeEruption(4.0, vp, R, vent), vent);
    for (int i = 0; i < 40; i++) {
      still.step(0.5);
      windy.step(0.5);
    }
    const VortexRing& rs = still.ring(0);
    const VortexRing& rw = windy.ring(0);
    check(near(dot3(rs.center, vent.center), 1.0, 1e-12) && near(dot3(rs.axis, rs.center), 1.0, 1e-12),
          "a ring in still air rises straight above its vent");
    check(dot3(rw.center, vent.center) < 1.0 - 1e-8 &&
              std::fabs(std::sqrt(dot3(rw.center, rw.center)) - 1.0) < 1e-9,
          "wind drifts the ring centre across the tangent plane");
    check(dot3(rw.axis, rw.center) < 0.999 && std::fabs(std::sqrt(dot3(rw.axis, rw.axis)) - 1.0) < 1e-9,
          "vertical wind shear tilts the ring propagation axis");
  }

  // 6. Invalid time steps do not advance the rings; clear resets the world.
  {
    VortexRingParams calm = vp;
    calm.windSpeedMps = 0.0;
    calm.windShearPerS = 0.0;
    VortexRingSystem guard(interior, 5, calm);
    guard.spawnFromEruption(makeEruption(4.0, calm, R, vent), vent);
    guard.step(0.25);
    const VortexRing before = guard.ring(0);
    const double tBefore = guard.timeSeconds();
    guard.step(0.0);
    guard.step(-0.5);
    guard.step(std::nan(""));
    guard.step(std::numeric_limits<double>::infinity());
    const VortexRing& after = guard.ring(0);
    check(guard.timeSeconds() == tBefore && after.steps == before.steps && after.ageSeconds == before.ageSeconds &&
              after.altitudeM == before.altitudeM && after.majorRadiusM == before.majorRadiusM &&
              after.circulationM2PerS == before.circulationM2PerS &&
              after.temperatureK == before.temperatureK,
          "zero, negative, NaN and infinite steps do not advance the vortex rings");
    guard.clear();
    check(guard.ringCount() == 0 && guard.activeCount() == 0 && guard.totalSpawned() == 0 &&
              guard.totalDissolved() == 0 && guard.timeSeconds() == 0.0,
          "clear removes the rings and resets the vortex-ring counters");
  }

  // 7. Breakdown paths: core slenderness, circulation floor, maximum age and maximum climb.
  {
    VortexRingParams calm = vp;
    calm.windSpeedMps = 0.0;
    calm.windShearPerS = 0.0;

    VortexRingParams slender = calm;
    slender.breakdownSlenderness = 0.21;
    slender.entrainmentCoefficient = 0.0;
    slender.coreGrowthCoefficient = 0.5;
    VortexRingSystem slenderWorld(interior, 11, slender);
    slenderWorld.spawnFromEruption(makeEruption(4.0, slender, R, vent), vent);
    slenderWorld.step(0.5);
    const VortexRing& rs = slenderWorld.ring(0);
    check(!rs.alive && rs.brokeDown && rs.coreRadiusM / rs.majorRadiusM >= slender.breakdownSlenderness &&
              near(rs.breakdownAltitudeM, rs.altitudeM, 1e-12) && slenderWorld.totalDissolved() == 1,
          "a core that grows past the slenderness limit breaks the ring down");

    VortexRingParams floorP = calm;
    floorP.breakdownSlenderness = 1.0;
    floorP.circulationFloorM2PerS = 1.0e6;
    VortexRingSystem floorWorld(interior, 12, floorP);
    floorWorld.spawnFromEruption(makeEruption(4.0, floorP, R, vent), vent);
    floorWorld.step(0.1);
    const VortexRing& rf = floorWorld.ring(0);
    check(!rf.alive && rf.brokeDown && rf.circulationM2PerS < floorP.circulationFloorM2PerS,
          "circulation below the noise floor breaks the ring down");

    VortexRingParams ageP = calm;
    ageP.maxAgeSeconds = 1.0;
    ageP.breakdownSlenderness = 1.0;
    ageP.circulationFloorM2PerS = 0.0;
    VortexRingSystem ageWorld(interior, 13, ageP);
    ageWorld.spawnFromEruption(makeEruption(4.0, ageP, R, vent), vent);
    ageWorld.step(0.6);
    check(ageWorld.ring(0).alive && ageWorld.activeCount() == 1, "a ring stays alive before its maximum age");
    ageWorld.step(0.6);
    const VortexRing& ra = ageWorld.ring(0);
    check(!ra.alive && !ra.brokeDown && near(ra.ageSeconds, 1.2, 1e-12) && ageWorld.totalDissolved() == 1 &&
              std::strcmp(vortexRingStateName(ra.alive, ra.brokeDown), "faded") == 0,
          "a ring past its maximum age dissolves quietly as faded");
    const int deadSteps = ra.steps;
    ageWorld.step(1.0);
    check(ageWorld.ring(0).steps == deadSteps && ageWorld.totalDissolved() == 1,
          "dead rings are skipped by later steps");

    VortexRingParams highP = calm;
    highP.maxAgeSeconds = 1000.0;
    highP.maxClimbFraction = 0.01;
    highP.breakdownSlenderness = 1.0;
    highP.circulationFloorM2PerS = 0.0;
    VortexRingSystem highWorld(interior, 14, highP);
    highWorld.spawnFromEruption(makeEruption(4.0, highP, R, vent), vent);
    const double limit = highWorld.ring(0).startAltitudeM + highP.maxClimbFraction * R;
    for (int i = 0; i < 200 && highWorld.ring(0).alive; i++) highWorld.step(0.5);
    const VortexRing& rh = highWorld.ring(0);
    check(!rh.alive && !rh.brokeDown && rh.altitudeM > limit && rh.altitudeM < limit + 50.0 &&
              rh.coreRadiusM / rh.majorRadiusM < highP.breakdownSlenderness && highWorld.totalDissolved() == 1,
          "a ring fades once it climbs past its maximum climb fraction of the radius");
  }

  // 8. Determinism: two vortex-ring systems with the same seed and spawns step identically.
  {
    VortexRingParams detP = vp;
    VortexRingSystem a(interior, 20261228ull, detP), b(interior, 20261228ull, detP);
    for (int k = 0; k < 3; k++) {
      VolcanoVent v = vent;
      v.center = normalized(D3{ 1.0, 0.1 * k, -0.2 * k });
      const VolcanoEruption e = makeEruption(4.0 + k, detP, R, v);
      a.spawnFromEruption(e, v);
      b.spawnFromEruption(e, v);
    }
    for (int s = 0; s < 60; s++) {
      a.step(0.25);
      b.step(0.25);
    }
    bool same = a.ringCount() == b.ringCount() && a.totalSpawned() == b.totalSpawned() &&
                a.totalDissolved() == b.totalDissolved() && a.timeSeconds() == b.timeSeconds();
    for (int i = 0; i < a.ringCount() && same; i++) {
      const VortexRing& ra = a.ring(i);
      const VortexRing& rb = b.ring(i);
      if (ra.alive != rb.alive || ra.brokeDown != rb.brokeDown || ra.steps != rb.steps ||
          ra.altitudeM != rb.altitudeM || ra.majorRadiusM != rb.majorRadiusM || ra.coreRadiusM != rb.coreRadiusM ||
          ra.circulationM2PerS != rb.circulationM2PerS || ra.impulseKgMps != rb.impulseKgMps ||
          ra.totalMassKg != rb.totalMassKg || ra.temperatureK != rb.temperatureK ||
          ra.cloudFraction != rb.cloudFraction || ra.center.x != rb.center.x || ra.center.y != rb.center.y ||
          ra.center.z != rb.center.z || ra.axis.x != rb.axis.x || ra.axis.y != rb.axis.y ||
          ra.axis.z != rb.axis.z)
        same = false;
    }
    check(same, "two vortex-ring systems with the same seed and spawns step identically");
  }

  // 9. Radius invariance: 120 km and 600 km worlds spawn proportional rings and keep the same scaled evolution.
  {
    RadiusWorld worldS(120000.0, 0), worldL(600000.0, 0);
    PlanetaryInterior intS(worldS, InteriorMode::EarthAnalogue), intL(worldL, InteriorMode::EarthAnalogue);
    const double rS = intS.radiusM(), rL = intL.radiusM();
    const double ratio = rL / rS;
    VortexRingParams p = vp;
    VortexRingSystem s(intS, 42, p), l(intL, 42, p);
    const double volS = volumeForFn(p, rS, vent, 4.0), volL = volumeForFn(p, rL, vent, 4.0);
    check(near(volL / volS, ratio * ratio * ratio, 1e-9),
          "vent volume scales with R^3 on 120 km and 600 km worlds");
    check(s.spawnFromEruption(makeEruption(4.0, p, rS, vent), vent) &&
              l.spawnFromEruption(makeEruption(4.0, p, rL, vent), vent),
          "the same formation-number pulse spawns rings on both worlds");
    const VortexRing& rs = s.ring(0);
    const VortexRing& rl = l.ring(0);
    check(near(rl.ventRadiusM / rs.ventRadiusM, ratio, 1e-9) &&
              near(rl.startAltitudeM / rs.startAltitudeM, ratio, 1e-9) &&
              near(rl.majorRadiusM / rs.majorRadiusM, ratio, 1e-9) &&
              near(rl.coreRadiusM / rs.coreRadiusM, ratio, 1e-9) &&
              near(rl.coreRadiusM / rl.majorRadiusM, rs.coreRadiusM / rs.majorRadiusM, 1e-12),
          "ring vent, rim altitude, major radius and core radius stay proportional to R");
    check(near(rl.circulationM2PerS / rs.circulationM2PerS, ratio, 1e-9) &&
              near(rl.impulseKgMps / rs.impulseKgMps, ratio * ratio * ratio, 1e-9) &&
              near(rl.totalMassKg / rs.totalMassKg, ratio * ratio * ratio, 1e-9),
          "circulation scales with R while impulse and mass scale with R^3");
    check(near(rl.formationNumber, rs.formationNumber, 1e-12) &&
              near(rl.plumeWakeFraction, rs.plumeWakeFraction, 1e-12) &&
              near(rl.densityKgM3, rs.densityKgM3, 1e-12) && near(rl.temperatureK, rs.temperatureK, 1e-12) &&
              near(rl.surfaceTemperatureK, rs.surfaceTemperatureK, 1e-12) &&
              near(rl.gravityMps2, rs.gravityMps2, 1e-12),
          "formation number, density, temperature and surface gravity match across radii");
    const double pAtAltS = ringAmbientPressurePa(0.05 * rS, rS, p.surfacePressurePa, p.atmosphereScaleHeightFraction);
    const double pAtAltL = ringAmbientPressurePa(0.05 * rL, rL, p.surfacePressurePa, p.atmosphereScaleHeightFraction);
    check(near(pAtAltS, pAtAltL, 1e-7),
          "ambient pressure matches at the same altitude fraction on both radii");

    // A neutrally buoyant ring removes gravity from the comparison; with the time step scaled by R the
    // Kelvin-Saffman climb, entrainment, wind drift and condensation stay self-similar.
    VortexRingParams sim = p;
    sim.windShearPerS = 0.0;
    sim.windSpeedMps = 3.0;
    sim.atmosphereScaleHeightFraction = 5.0;
    VortexRingSystem simS(intS, 99, sim), simL(intL, 99, sim);
    const double neutralSourceT =
        (sim.gasConstantDry / sim.gasConstantSteam) *
        ringAmbientTemperatureK(vent.heightFrac * rS, rS, simS.surfaceTemperatureK(),
                                sim.temperatureLapseFactor) /
        sim.initialTemperatureFraction;
    VolcanoEruption eS = makeEruption(4.0, sim, rS, vent);
    VolcanoEruption eL = makeEruption(4.0, sim, rL, vent);
    eS.sourceTemperatureK = neutralSourceT;
    eL.sourceTemperatureK = neutralSourceT;
    check(simS.spawnFromEruption(eS, vent) && simL.spawnFromEruption(eL, vent),
          "neutral steam rings spawn on both radii");
    for (int i = 0; i < 20; i++) {
      simS.step(0.5);
      simL.step(0.5 * ratio);
    }
    const VortexRing& a = simS.ring(0);
    const VortexRing& b = simL.ring(0);
    check(a.alive && b.alive && relNear(a.altitudeM / rS, b.altitudeM / rL, 1e-4) &&
              relNear(a.climbM / rS, b.climbM / rL, 1e-4) &&
              relNear(a.majorRadiusM / rS, b.majorRadiusM / rL, 1e-4) &&
              relNear(a.coreRadiusM / rS, b.coreRadiusM / rL, 1e-4) &&
              relNear(a.circulationM2PerS / rS, b.circulationM2PerS / rL, 1e-3) &&
              relNear(a.impulseKgMps / (rS * rS * rS), b.impulseKgMps / (rL * rL * rL), 1e-3) &&
              relNear(a.totalMassKg / (rS * rS * rS), b.totalMassKg / (rL * rL * rL), 1e-3) &&
              relNear(a.densityKgM3, b.densityKgM3, 1e-4) && relNear(a.temperatureK, b.temperatureK, 1e-4) &&
              relNear(a.ascentSpeedMps, b.ascentSpeedMps, 1e-3) &&
              near(a.cloudFraction, b.cloudFraction, 1e-4) &&
              near(dot3(a.center, b.center), 1.0, 1e-9),
          "at time steps scaled with R, neutrally buoyant rings stay self-similar: climb, entrainment, "
          "impulse, wind drift and condensation all scale with the radius");
  }
}

void testLandslides() {
  using namespace sandbox;
  constexpr double Pi = 3.14159265358979323846;
  constexpr double Deg = Pi / 180.0;

  // 1. Infinite-slope factor of safety from Mohr-Coulomb strength.
  InfiniteSlopeInput in;
  in.thicknessM = 4.0;
  in.slopeAngleRad = 30.0 * Deg;
  in.bulkDensityKgM3 = 1800.0;
  in.waterDensityKgM3 = 1000.0;
  in.waterHeightM = 1.5;
  in.effectiveCohesionPa = 8000.0;
  in.staticFriction = 0.6;
  const double g = 9.81;
  const InfiniteSlopeResult res = evaluateInfiniteSlope(in, g);
  const double c30 = std::cos(30.0 * Deg), s30 = std::sin(30.0 * Deg);
  const double sigma = 1800.0 * g * 4.0 * c30 * c30;
  const double tau = 1800.0 * g * 4.0 * s30 * c30;
  const double pore = 1000.0 * g * 1.5 * c30 * c30;
  const double strength = 8000.0 + 0.6 * std::max(0.0, sigma - pore);
  const double fs = strength / std::max(tau, 1.0);
  check(near(res.normalStressPa, sigma, 1e-9) && near(res.drivingStressPa, tau, 1e-9) &&
            near(res.porePressurePa, pore, 1e-9) && near(res.resistingStressPa, strength, 1e-9) &&
            near(res.factorOfSafety, fs, 1e-9),
        "infinite-slope normal stress, driving stress, pore pressure, strength and FS follow the formula");
  check(res.stable && res.factorOfSafety > 1.0 &&
            near(res.criticalAccelerationMps2, (fs - 1.0) * g * s30, 1e-12),
        "FS > 1 is stable and gives a_c = (FS - 1) g sin(beta)");

  InfiniteSlopeInput wet = in;
  wet.waterHeightM = 4.0;
  const InfiniteSlopeResult wetRes = evaluateInfiniteSlope(wet, g);
  check(wetRes.factorOfSafety < res.factorOfSafety && wetRes.porePressurePa > res.porePressurePa,
        "a higher perched water table raises pore pressure and lowers FS");
  InfiniteSlopeInput wetOver = wet;
  wetOver.waterHeightM = 50.0;
  check(near(evaluateInfiniteSlope(wetOver, g).factorOfSafety, wetRes.factorOfSafety, 1e-12),
        "water height is clamped to the regolith thickness H");
  InfiniteSlopeInput stronger = in;
  stronger.effectiveCohesionPa = 14000.0;
  stronger.staticFriction = 0.75;
  check(evaluateInfiniteSlope(stronger, g).factorOfSafety > res.factorOfSafety,
        "more cohesion or friction raises FS");
  InfiniteSlopeInput weak = wet;
  weak.effectiveCohesionPa = 0.0;
  const InfiniteSlopeResult weakRes = evaluateInfiniteSlope(weak, g);
  check(weakRes.factorOfSafety < 1.0 && !weakRes.stable && weakRes.criticalAccelerationMps2 == 0.0,
        "FS <= 1 is unstable, starts sliding and needs no critical acceleration");

  InfiniteSlopeInput flat = in;
  flat.slopeAngleRad = 0.0;
  flat.waterHeightM = 0.0;
  flat.staticFriction = 0.0;
  flat.effectiveCohesionPa = 500.0;
  const InfiniteSlopeResult flatRes = evaluateInfiniteSlope(flat, g);
  check(flatRes.drivingStressPa == 0.0 && near(flatRes.factorOfSafety, 500.0, 1e-12),
        "level ground divides by max(tau_drv, 1.0) and stays stable through cohesion");
  InfiniteSlopeInput invalid = in;
  invalid.thicknessM = -4.0;
  invalid.slopeAngleRad = std::numeric_limits<double>::quiet_NaN();
  invalid.effectiveCohesionPa = std::numeric_limits<double>::infinity();
  invalid.staticFriction = -1.0;
  const InfiniteSlopeResult invalidRes = evaluateInfiniteSlope(invalid, std::numeric_limits<double>::quiet_NaN());
  check(std::isfinite(invalidRes.factorOfSafety) && invalidRes.factorOfSafety == 0.0 && !invalidRes.stable,
        "invalid slope inputs are sanitized to finite zeros");

  // 2. Rain infiltration and perched water.
  check(near(infiltrationRateMps(2.0e-5, 1.0e-5), 1.0e-5, 1e-15) &&
            near(infiltrationRateMps(4.0e-6, 1.0e-5), 4.0e-6, 1e-15) &&
            infiltrationRateMps(-1.0, 1.0e-5) == 0.0 && infiltrationRateMps(1.0e-5, -2.0) == 0.0,
        "infiltration is capped at min(rainfall, K_sat) and stays non-negative");
  {
    const double h0 = 0.5, H = 3.0, beta = 30.0 * Deg, rain = 2.0e-5, ksat = 1.0e-5, n = 0.25, dt = 3600.0;
    const double expectedRate = (std::min(rain, ksat) - ksat * std::sin(beta)) / n;
    const double h1 = perchedWaterStep(h0, H, beta, rain, ksat, n, dt);
    check(near(h1, std::clamp(h0 + expectedRate * dt, 0.0, H), 1e-12),
          "perched water follows dh_w/dt = (I_infil - K_sat sin(beta)) / max(n_eff, 0.05)");
    check(near(perchedWaterStep(h0, H, beta, 1.0e9, ksat, n, 10.0),
               perchedWaterStep(h0, H, beta, ksat, ksat, n, 10.0), 1e-15),
          "heavy rain cannot infiltrate faster than K_sat");
    check(perchedWaterStep(1.0, H, beta, 0.0, ksat, n, 3600.0) < 1.0,
          "with no rain perched water drains laterally downslope");
    check(near(perchedWaterStep(2.9, H, beta, ksat, ksat, n, 1.0e9), H, 1e-12) &&
              perchedWaterStep(0.1, H, beta, 0.0, ksat, n, 1.0e9) == 0.0,
          "perched water is clamped to [0, H]");
    check(near(perchedWaterStep(h0, H, beta, ksat, ksat, 0.0, 10.0),
               perchedWaterStep(h0, H, beta, ksat, ksat, 0.05, 10.0), 1e-15),
          "drainable porosity has a floor of 0.05");
    check(perchedWaterStep(1.0, H, beta, rain, ksat, n, 0.0) == 1.0 &&
              perchedWaterStep(1.0, H, beta, rain, ksat, n, std::numeric_limits<double>::quiet_NaN()) == 1.0,
          "non-positive or non-finite rain time leaves perched water unchanged");
  }
  check(rockRelativePermeability(RockType::Sedimentary) > rockRelativePermeability(RockType::Metamorphic) &&
            rockRelativePermeability(RockType::Metamorphic) > rockRelativePermeability(RockType::Igneous) &&
            rockRelativePermeability(RockType::Igneous) > rockRelativePermeability(RockType::DeepBasalt),
        "sedimentary regolith is more permeable than metamorphic, igneous and deep basalt bedrock");

  // 3. Peak ground acceleration from Mw and hypocentral distance, and the Newmark block.
  const double rSmall = 120000.0, rLarge = 600000.0;
  const double gStd = 9.80665;
  const double pga6 = peakGroundAccelerationMps2(6.0, 0.05 * rSmall, rSmall, gStd);
  const double pga6Large = peakGroundAccelerationMps2(6.0, 0.05 * rLarge, rLarge, gStd);
  check(near(pga6, pga6Large, 1e-12) && pga6 > 0.0,
        "PGA for the same magnitude and r_hyp / R is the same on 120 km and 600 km worlds");
  check(peakGroundAccelerationMps2(7.0, 0.05 * rSmall, rSmall, gStd) > pga6 &&
            peakGroundAccelerationMps2(6.0, 0.20 * rSmall, rSmall, gStd) < pga6,
        "PGA grows with magnitude and decays with distance");
  check(peakGroundAccelerationMps2(std::numeric_limits<double>::quiet_NaN(), 1000.0, rSmall, gStd) == 0.0 &&
            std::isfinite(peakGroundAccelerationMps2(9.0, 0.0, rSmall, gStd)) &&
            peakGroundAccelerationMps2(9.0, 0.0, rSmall, gStd) <= 2.0 * gStd + 1e-9,
        "PGA sanitizes invalid magnitudes and caps extreme near-field shaking at 2 g");
  const GroundMotion motion = groundMotionForEarthquake(6.0, 0.05 * rSmall, rSmall, gStd);
  const GroundMotion motionLarge = groundMotionForEarthquake(6.0, 0.05 * rLarge, rLarge, gStd);
  check(near(motion.peakAccelerationMps2, pga6, 1e-12) &&
            near(motionLarge.peakAccelerationMps2, pga6, 1e-12) && motion.durationSeconds > 0.0 &&
            motionLarge.durationSeconds > motion.durationSeconds &&
            near(motionLarge.durationSeconds / motion.durationSeconds, std::sqrt(5.0), 1e-9),
        "ground motion carries the PGA and its duration scales as sqrt(R / g)");
  check(groundAccelerationMps2(motion, 0.0) == 0.0 &&
            groundAccelerationMps2(motion, motion.durationSeconds) == 0.0 &&
            near(groundAccelerationMps2(motion, 0.5 * motion.durationSeconds), motion.peakAccelerationMps2, 1e-12),
        "ground acceleration is a zero-ended pulse that reaches its peak at mid-duration");

  NewmarkState block;
  stepNewmarkBlock(block, 1.0, 5.0, 2.0);
  check(near(block.displacementM, 1.5, 1e-12) && near(block.velocityMps, 3.0, 1e-12),
        "Newmark integrates d2D/dt2 = max(0, |a_h| - a_c) when shaking exceeds a_c");
  stepNewmarkBlock(block, 1.0, 5.0, 2.0);
  check(near(block.displacementM, 6.0, 1e-12) && near(block.velocityMps, 6.0, 1e-12),
        "continuing exceedance keeps accelerating the sliding block");
  NewmarkState quiet;
  stepNewmarkBlock(quiet, 1.0, 1.5, 2.0);
  check(quiet.displacementM == 0.0 && quiet.velocityMps == 0.0,
        "shaking below the critical acceleration leaves the slope undisturbed");
  NewmarkState reverse;
  stepNewmarkBlock(reverse, 0.5, -5.0, 2.0);
  check(near(reverse.displacementM, 0.375, 1e-12) && near(reverse.velocityMps, 1.5, 1e-12),
        "Newmark uses the absolute value of horizontal ground acceleration");
  stepNewmarkBlock(reverse, 0.5, 0.0, 2.0);
  check(reverse.velocityMps == 0.0 && near(reverse.displacementM, 0.375, 1e-12),
        "an exceedance ending brings the block to rest without losing permanent displacement");
  GroundMotion pulse;
  pulse.peakAccelerationMps2 = 6.0;
  pulse.durationSeconds = 4.0;
  const double dn = newmarkDisplacementM(pulse, 2.0, 0.01);
  GroundMotion pulseHigher = pulse;
  pulseHigher.peakAccelerationMps2 = 7.0;
  check(dn > 0.0 && newmarkDisplacementM(pulseHigher, 2.0, 0.01) > dn &&
            newmarkDisplacementM(pulse, 7.0, 0.01) == 0.0 &&
            std::fabs(newmarkDisplacementM(pulse, 2.0, 0.001) - dn) <= 0.02 * dn,
        "Newmark displacement grows with peak acceleration, vanishes below a_c and converges with dt");

  // 4. Combined rain + quake hazard: a soaked slope (FS ~ 1.05) fails under a tiny tremor that a dry slope (FS ~ 1.8)
  // ignores.
  {
    const double beta = 24.0 * Deg;
    const double H = 4.0, rho = 1800.0, mu = 0.6;
    const double sinB = std::sin(beta), cosB = std::cos(beta);
    const double cohesion = (1.8 - mu / std::tan(beta)) * rho * g * H * sinB * cosB;
    InfiniteSlopeInput dryIn = in;
    dryIn.slopeAngleRad = beta;
    dryIn.thicknessM = H;
    dryIn.bulkDensityKgM3 = rho;
    dryIn.waterHeightM = 0.0;
    dryIn.effectiveCohesionPa = cohesion;
    dryIn.staticFriction = mu;
    const InfiniteSlopeResult dry = evaluateInfiniteSlope(dryIn, g);
    InfiniteSlopeInput soaked = dryIn;
    soaked.waterHeightM = H;
    const InfiniteSlopeResult soak = evaluateInfiniteSlope(soaked, g);
    check(near(dry.factorOfSafety, 1.8, 0.01) && near(soak.factorOfSafety, 1.05, 0.01),
          "the combined-hazard setup gives a dry FS near 1.8 and a soaked FS near 1.05");
    GroundMotion tremor;
    tremor.peakAccelerationMps2 = 0.03 * g;
    tremor.durationSeconds = 3.0;
    check(tremor.peakAccelerationMps2 > soak.criticalAccelerationMps2 &&
              tremor.peakAccelerationMps2 < dry.criticalAccelerationMps2,
          "a tiny tremor exceeds the soaked slope's a_c but stays below the dry slope's a_c");
    const double movedSoaked = newmarkDisplacementM(tremor, soak.criticalAccelerationMps2, 0.005);
    const double movedDry = newmarkDisplacementM(tremor, dry.criticalAccelerationMps2, 0.005);
    check(movedSoaked > 1e-3 && movedDry == 0.0,
          "the soaked slope releases a large landslide under the tremor while the dry slope barely moves");

    RadiusWorld small(3000.0, 0);
    PlanetaryInterior smallInterior(small, InteriorMode::EarthAnalogue);
    LandslideParams cp;
    cp.thicknessFraction = 1.0e-4;
    const double kDry = (1.8 - mu / std::tan(beta)) * sinB * cosB;  // C / (rho g H) for dry FS 1.8
    cp.baseCohesionFraction = 0.5 * kDry * cp.thicknessFraction;
    cp.rootCohesionFraction = 0.5 * kDry * cp.thicknessFraction;
    LandslideModel lm(smallInterior, small, cp);
    const D3 dir = dir3(0.3, 0.8, -0.5);
    LandslideState dryState = lm.makeState(dir), wetState = lm.makeState(dir);
    lm.refresh(dryState, beta, true);
    wetState.waterHeightM = wetState.thicknessM;
    lm.refresh(wetState, beta, true);
    check(near(dryState.factorOfSafety, 1.8, 0.01) && near(wetState.factorOfSafety, 1.05, 0.01),
          "the landslide model reproduces the dry and soaked factors of safety from radius-scaled cohesion");
    const double wetMoved = lm.applyEarthquake(wetState, 6.0, 0.05 * lm.radiusM(), beta, true);
    const double dryMoved = lm.applyEarthquake(dryState, 6.0, 0.05 * lm.radiusM(), beta, true);
    check(wetMoved > 0.0 && wetState.failed && wetState.runoutM > 0.0 && wetState.depositThicknessM > 0.0 &&
              wetState.mudflow && dryMoved == 0.0 && !dryState.failed,
          "model applyEarthquake slides the soaked slope as a mudflow and leaves the dry slope untouched");
  }

  // 5. Angle of repose, runout and deposition.
  {
    const double dryRep = 35.0 * Deg, wetRep = 16.0 * Deg;
    check(near(dryWetAngleOfReposeRad(dryRep, wetRep, 0.0), dryRep, 1e-12) &&
              near(dryWetAngleOfReposeRad(dryRep, wetRep, 1.0), wetRep, 1e-12) &&
              near(dryWetAngleOfReposeRad(dryRep, wetRep, 0.5), 0.5 * (dryRep + wetRep), 1e-12),
          "angle of repose interpolates from dry rubble to wet mudflow with h_w / H");
    const LandslideRunout dryRun = landslideRunout(4.0, 0.0, 30.0 * Deg, 1.0, dryRep, wetRep);
    const LandslideRunout wetRun = landslideRunout(4.0, 4.0, 30.0 * Deg, 1.0, dryRep, wetRep);
    check(!dryRun.mudflow && wetRun.mudflow && wetRun.angleOfReposeRad < dryRun.angleOfReposeRad,
          "a saturated slide has a lower repose angle and counts as a mudflow");
    check(wetRun.runoutM > dryRun.runoutM && wetRun.depositThicknessM < dryRun.depositThicknessM &&
              near(dryRun.moundCrossSectionM2, 4.0, 1e-12),
          "a wetter slide runs farther and spreads into a thinner deposit for the same displaced volume");
    const double expectedSpread = std::sqrt(2.0 * 4.0 * 1.0 / std::tan(dryRep));
    check(near(dryRun.runoutM, std::cos(30.0 * Deg) + expectedSpread, 1e-9) &&
              near(dryRun.depositThicknessM, expectedSpread * std::tan(dryRep), 1e-9),
          "runout is downslope travel plus the triangular deposit wedge at the angle of repose");
    const LandslideRunout half = landslideRunout(4.0, 2.0, 30.0 * Deg, 1.0, dryRep, wetRep);
    const LandslideRunout still = landslideRunout(4.0, 0.0, 30.0 * Deg, 0.0, dryRep, wetRep);
    check(half.angleOfReposeRad > wetRun.angleOfReposeRad && half.angleOfReposeRad < dryRun.angleOfReposeRad &&
              still.runoutM == 0.0 && still.depositThicknessM == 0.0,
          "partial saturation sits between the dry and wet repose angles and no displacement makes no deposit");
  }

  // 6. Geology strata boundary acts as less-permeable bedrock.
  {
    RadiusWorld world(600000.0, 0);
    PlanetaryInterior interior(world, InteriorMode::EarthAnalogue);
    LandslideParams bp;
    bp.thicknessFraction = 1.0e-4;  // 60 m, deeper than the sedimentary layer
    LandslideModel capped(interior, world, bp);
    const D3 dir = dir3(0.3, -0.7, 0.5);
    const double bed = bedrockDepthM(world, dir, 60.0);
    check(bed > 5.0 && bed < 60.0 && near(capped.bedrockDepthM(dir), bed, 1e-9) &&
              capped.thicknessM(dir) <= bed + 1e-9 && capped.thicknessM(dir) < 60.0,
          "regolith thickness stops at the first less-permeable geology stratum");
    check(near(bedrockDepthM(world, dir, 0.5), 0.5, 1e-12),
          "bedrockDepthM returns the search depth when only permeable regolith is present");
    bp.capThicknessAtBedrock = false;
    LandslideModel uncapped(interior, world, bp);
    check(near(uncapped.thicknessM(dir), 60.0, 1e-9),
          "bedrock capping can be disabled for a pure regolith column");
    LandslideState state = capped.makeState(dir);
    state.waterHeightM = 1000.0;
    capped.refresh(state, 25.0 * Deg, true);
    check(near(state.waterHeightM, state.thicknessM, 1e-12) && state.thicknessM < 60.0,
          "perched water clamps to the bedrock-limited regolith thickness");
  }

  // 7. Tree roots add cohesion; logging the hillside makes it fail much sooner; long rain triggers a slide.
  {
    RadiusWorld world(120000.0, 0);
    PlanetaryInterior interior(world, InteriorMode::EarthAnalogue);
    LandslideParams rp;
    rp.thicknessFraction = 1.0e-5;
    rp.saturatedConductivityFractionPerS = 1.0e-11;
    rp.maxDisplacementFraction = 0.0005;
    const double beta = 24.0 * Deg;
    const double sinB = std::sin(beta), cosB = std::cos(beta);
    const double kRooted = (1.8 - 0.6 / std::tan(beta)) * sinB * cosB;  // C / (rho g H) for dry FS 1.8
    rp.baseCohesionFraction = 0.44 * kRooted * rp.thicknessFraction;
    rp.rootCohesionFraction = 0.56 * kRooted * rp.thicknessFraction;
    LandslideModel model(interior, world, rp);
    const D3 dir = dir3(-0.2, 0.9, 0.3);
    LandslideState rooted = model.makeState(dir), logged = model.makeState(dir);
    model.refresh(rooted, beta, true);
    model.refresh(logged, beta, false);
    check(model.effectiveCohesionPa(true) > model.effectiveCohesionPa(false) &&
              near(model.effectiveCohesionPa(true) - model.effectiveCohesionPa(false), model.rootCohesionPa(), 1e-9) &&
              rooted.factorOfSafety > logged.factorOfSafety && near(rooted.factorOfSafety, 1.8, 0.02),
          "roots add cohesion, raising FS; logging removes root cohesion and lowers FS");
    int loggedFail = -1, rootedFail = -1;
    for (int i = 0; i < 60; i++) {
      model.stepRain(rooted, 36000.0, 1.0e9, beta, true);
      model.stepRain(logged, 36000.0, 1.0e9, beta, false);
      if (loggedFail < 0 && logged.factorOfSafety <= 1.0) loggedFail = i;
      if (rootedFail < 0 && rooted.factorOfSafety <= 1.0) rootedFail = i;
    }
    check(loggedFail >= 0 && (rootedFail < 0 || rootedFail > loggedFail) &&
              logged.failed && logged.displacementM > 0.0 && logged.runoutM > 0.0 && rooted.factorOfSafety > 1.0,
          "multi-day rain makes the logged slope fail and slide first while the rooted slope stays above FS 1");

    LandslideParams weaker = rp;
    const double kWeak = (1.65 - 0.6 / std::tan(beta)) * sinB * cosB;  // full saturation falls below FS 1
    weaker.baseCohesionFraction = 0.44 * kWeak * weaker.thicknessFraction;
    weaker.rootCohesionFraction = 0.56 * kWeak * weaker.thicknessFraction;
    LandslideModel rainModel(interior, world, weaker);
    LandslideState rainState = rainModel.makeState(dir);
    int stepsToFail = -1;
    for (int i = 0; i < 60 && stepsToFail < 0; i++) {
      rainModel.stepRain(rainState, 36000.0, 1.0e9, beta, true);
      if (rainState.factorOfSafety <= 1.0) stepsToFail = i;
    }
    for (int i = 0; i < 3; i++) rainModel.stepRain(rainState, 60.0, 1.0e9, beta, true);
    check(stepsToFail >= 0 && rainState.failed && rainState.displacementM > 0.0 && rainState.runoutM > 0.0 &&
              rainState.mudflow,
          "long-lasting rain alone brings a weak rooted slope past FS 1 and starts a mudflow");
  }

  // 8. Determinism, shaking step and invalid inputs.
  {
    RadiusWorld world(120000.0, 0);
    PlanetaryInterior interior(world, InteriorMode::EarthAnalogue);
    LandslideParams p;
    p.thicknessFraction = 1.0e-5;
    p.baseCohesionFraction = 1.0e-7;
    p.rootCohesionFraction = 1.0e-7;
    p.maxDisplacementFraction = 0.01;
    LandslideModel a(interior, world, p), b(interior, world, p);
    const D3 dir = dir3(0.4, 0.3, -0.86);
    const double beta = 30.0 * Deg;
    LandslideState sa = a.makeState(dir), sb = b.makeState(dir);
    for (int i = 0; i < 10; i++) {
      a.stepRain(sa, 600.0, 5.0e-6, beta, true);
      b.stepRain(sb, 600.0, 5.0e-6, beta, true);
    }
    check(sa.waterHeightM == sb.waterHeightM && sa.factorOfSafety == sb.factorOfSafety,
          "two landslide models with the same parameters evolve identically in rain");
    const double da = a.applyEarthquake(sa, 7.0, 0.08 * a.radiusM(), beta, true);
    const double db = b.applyEarthquake(sb, 7.0, 0.08 * b.radiusM(), beta, true);
    check(da > 0.0 && da == db && sa.displacementM == sb.displacementM && sa.runoutM == sb.runoutM,
          "applyEarthquake is deterministic and reports the added Newmark displacement");
    LandslideState bad = a.makeState(dir);
    a.applyEarthquake(bad, std::numeric_limits<double>::quiet_NaN(), 1000.0, beta, true);
    a.applyEarthquake(bad, 6.0, std::numeric_limits<double>::quiet_NaN(), beta, true);
    a.stepShaking(bad, 0.0, 100.0, beta, true);
    a.stepShaking(bad, 1.0, std::numeric_limits<double>::quiet_NaN(), beta, true);
    check(bad.displacementM == 0.0 && std::isfinite(bad.factorOfSafety) && bad.waterHeightM == 0.0,
          "invalid earthquake and shaking inputs leave the state finite and unmoved");
    bad.waterHeightM = bad.thicknessM;
    a.refresh(bad, beta, true);
    const double ac = bad.criticalAccelerationMps2;
    a.stepShaking(bad, 1.0, ac + 2.0, beta, true);
    check(ac >= 0.0 && bad.displacementM > 0.0 && bad.failed && bad.runoutM > 0.0 && bad.mudflow,
          "stepShaking above critical acceleration moves the saturated slope and forms a mudflow deposit");
  }

  // 9. Radius invariance: 120 km and 600 km worlds keep normalized geometry, water, displacement and runout.
  {
    RadiusWorld worldS(120000.0, 0), worldL(600000.0, 0);
    PlanetaryInterior intS(worldS, InteriorMode::EarthAnalogue), intL(worldL, InteriorMode::EarthAnalogue);
    const double rS = intS.radiusM(), rL = intL.radiusM();
    const double ratio = rL / rS;
    LandslideParams p;
    p.thicknessFraction = 1.0e-5;
    p.saturatedConductivityFractionPerS = 1.0e-11;
    const double beta = 24.0 * Deg;
    const double sinB = std::sin(beta), cosB = std::cos(beta);
    const double kRooted = (1.8 - 0.6 / std::tan(beta)) * sinB * cosB;
    p.baseCohesionFraction = 0.44 * kRooted * p.thicknessFraction;
    p.rootCohesionFraction = 0.56 * kRooted * p.thicknessFraction;
    LandslideModel s(intS, worldS, p), l(intL, worldL, p);
    const D3 dir = dir3(0.4, 0.3, -0.86);
    LandslideState ss = s.makeState(dir), ls = l.makeState(dir);
    check(near(ls.thicknessM / ss.thicknessM, ratio, 1e-9) &&
              near(l.stressScalePa() / s.stressScalePa(), ratio, 1e-9) &&
              near(l.effectiveCohesionPa(true) / s.effectiveCohesionPa(true), ratio, 1e-9) &&
              near(l.saturatedConductivityMps() / s.saturatedConductivityMps(), ratio, 1e-9) &&
              near(l.gravityMps2(), s.gravityMps2(), 1e-12),
          "regolith thickness, stress scale, cohesion and conductivity scale linearly with R while gravity matches");
    s.refresh(ss, beta, true);
    l.refresh(ls, beta, true);
    check(near(ss.factorOfSafety, ls.factorOfSafety, 1e-9) && near(ss.factorOfSafety, 1.8, 0.02),
          "the same dimensionless parameters give the same dry factor of safety on both worlds");

    // Rain rate scales with R (like conductivity), so the same time steps build the same h_w / H.
    const double rainS = 3.0e-6, rainL = rainS * ratio;
    for (int i = 0; i < 10; i++) {
      s.stepRain(ss, 1800.0, rainS, beta, true);
      l.stepRain(ls, 1800.0, rainL, beta, true);
    }
    check(ss.waterHeightM > 0.0 && ss.waterHeightM < ss.thicknessM &&
              near(ls.waterHeightM / ss.waterHeightM, ratio, 1e-9) &&
              near(ls.waterHeightM / ls.thicknessM, ss.waterHeightM / ss.thicknessM, 1e-12) &&
              near(ls.factorOfSafety, ss.factorOfSafety, 1e-9),
          "scaled rain builds the same perched water fraction and FS on both radii");
    const double movedS = s.applyEarthquake(ss, 8.0, 0.05 * rS, beta, true);
    const double movedL = l.applyEarthquake(ls, 8.0, 0.05 * rL, beta, true);
    check(movedS > 0.0 && movedL > 0.0 && near(ls.displacementM / ss.displacementM, ratio, 1e-4) &&
              near(ls.runoutM / ss.runoutM, ratio, 1e-4) &&
              near(ls.depositThicknessM / ss.depositThicknessM, ratio, 1e-4) &&
              near(ls.angleOfReposeRad, ss.angleOfReposeRad, 1e-9) &&
              near(ls.factorOfSafety, ss.factorOfSafety, 1e-9) && ls.mudflow == ss.mudflow,
          "s120 and s600 keep runout, deposit thickness and displacement proportional to R under the same Mw");
  }
}

void testLiquefaction() {
  using namespace sandbox;
  constexpr double Pi = 3.14159265358979323846;
  constexpr double Deg = Pi / 180.0;

  // 1. Seed-Idriss curves: MSF, CRR and the radius-invariant depth reduction factor.
  LiquefactionParams p;
  const double msf6 = magnitudeScalingFactor(6.0, p);
  const double msf75 = magnitudeScalingFactor(7.5, p);
  const double msf85 = magnitudeScalingFactor(8.5, p);
  check(near(msf75, 1.0, 1e-12) && msf6 > 1.0 && msf85 < 1.0 && near(msf6, std::pow(7.5 / 6.0, 2.5), 1e-12),
        "MSF is 1 at Mw 7.5, above 1 for short Mw < 7.5 quakes and below 1 for long Mw > 7.5 quakes");
  check(near(cyclicResistanceRatio(0.0, 7.5, p), 0.08, 1e-12) &&
            near(cyclicResistanceRatio(1.0, 7.5, p), 0.35, 1e-12) &&
            cyclicResistanceRatio(0.5, 7.5, p) > cyclicResistanceRatio(0.2, 7.5, p) &&
            near(cyclicResistanceRatio(0.4, 8.0, p),
                 (0.08 + 0.27 * 0.4) * magnitudeScalingFactor(8.0, p), 1e-12),
        "CRR scales from 0.08 (very loose) to 0.35 (dense) with D_r and is multiplied by MSF");
  {
    const double rS = 120000.0, rL = 600000.0;
    const double zS = 10.0 * rS / EarthRadiusM, zL = 10.0 * rL / EarthRadiusM;
    const double rd = std::clamp(1.0 - 0.00765 * 10.0, 0.5, 1.0);
    check(near(depthStressReductionFactor(zS, rS), rd, 1e-12) &&
              near(depthStressReductionFactor(zL, rL), rd, 1e-12) &&
              near(depthStressReductionFactor(zS, rS), depthStressReductionFactor(zL, rL), 1e-15),
          "z_eq = z (R_earth / R_p) keeps r_d radius-invariant on 120 km and 600 km worlds");
    const double deep = 100.0 * rS / EarthRadiusM;
    check(depthStressReductionFactor(deep, rS) == 0.5 && depthStressReductionFactor(0.0, rS) == 1.0 &&
              depthStressReductionFactor(-3.0, rS) == 1.0,
          "depth reduction r_d is clamped to [0.5, 1.0] and negative depth is sanitized");
  }

  // 2. CSR, FS_liq and pore-pressure total follow the simplified Seed-Idriss equations.
  RadiusWorld worldS(120000.0, 0), worldL(600000.0, 0);
  PlanetaryInterior intS(worldS, InteriorMode::EarthAnalogue), intL(worldL, InteriorMode::EarthAnalogue);
  LiquefactionModel modelS(intS, p), modelL(intL, p);
  const double gS = modelS.gravityMps2();
  const double rS = modelS.radiusM(), rL = modelL.radiusM();
  LiquefactionInput in;
  in.depthM = 5.0 * rS / EarthRadiusM;
  in.layerThicknessM = 10.0 * rS / EarthRadiusM;
  in.waterHeightM = in.layerThicknessM;
  in.relativeDensity = 0.4;
  in.finesFraction = 0.05;
  in.initialPorePressurePa = 0.25 * p.bulkDensityKgM3 * gS * in.depthM;  // 25 % of total vertical stress
  in.peakHorizontalAccelerationMps2 = 3.2;
  in.momentMagnitude = 7.0;
  in.shakeEnv = 1.0;
  {
    const double sigmaV = p.bulkDensityKgM3 * gS * in.depthM;
    const double sigmaV0 = std::max(sigmaV - in.initialPorePressurePa, 1.0);
    const double rd = depthStressReductionFactor(in.depthM, rS);
    const double csr = 0.65 * (in.peakHorizontalAccelerationMps2 / gS) * (sigmaV / sigmaV0) * rd;
    const double crr = cyclicResistanceRatio(in.relativeDensity, in.momentMagnitude, p);
    const double ru = 0.6;
    const LiquefactionStressResult sr = evaluateLiquefactionStress(in, gS, rS, ru, p);
    check(near(sr.verticalStressPa, sigmaV, 1e-9) &&
              near(sr.initialEffectiveVerticalStressPa, sigmaV0, 1e-9) &&
              near(sr.cyclicStressRatio, csr, 1e-12) && near(sr.cyclicResistanceRatio, crr, 1e-12) &&
              near(sr.factorOfSafetyLiq, crr / std::max(csr, 1e-6), 1e-12) &&
              near(sr.excessPorePressurePa, ru * sigmaV0, 1e-9) &&
              near(sr.totalPorePressurePa, in.initialPorePressurePa + ru * sigmaV0, 1e-9),
          "sigma_v, sigma_v0, r_d, CSR, CRR, FS_liq and P_f = P_f0 + r_u sigma_v0 follow the formulas");
    check(sr.eligibility.eligible && sr.eligibility.saturated && sr.eligibility.looseGranular &&
              sr.eligibility.shallowOverburden,
          "a saturated, loose, shallow sand layer passes all three liquefaction gates");
    check(near(cyclicStressRatio(in, gS, rS, p), csr, 1e-12), "standalone CSR matches the stress result");
  }

  // 3. Eligibility gates: saturation, loose granular sediment, and shallow overburden.
  {
    LiquefactionInput dry = in;
    dry.waterHeightM = 0.0;
    dry.degreeOfSaturation = 0.40;
    const LiquefactionEligibility eDry = liquefactionEligibility(dry, rS, p);
    check(!eDry.eligible && !eDry.saturated && eDry.gate == LiquefactionGate::NotSaturated &&
              std::strcmp(liquefactionGateName(eDry.gate), "not saturated") == 0,
          "dry or unsaturated sand is rejected at the saturation gate and settles instead");
    LiquefactionInput srOnly = in;
    srOnly.waterHeightM = 0.0;
    srOnly.degreeOfSaturation = 0.96;
    check(liquefactionEligibility(srOnly, rS, p).eligible,
          "degree of saturation S_r >= 0.95 satisfies the saturation gate without h_w covering the layer");
    LiquefactionInput dense = in;
    dense.relativeDensity = 0.85;
    const LiquefactionEligibility eDense = liquefactionEligibility(dense, rS, p);
    check(!eDense.eligible && eDense.saturated && !eDense.looseGranular &&
              eDense.gate == LiquefactionGate::TooCohesiveOrDense,
          "dense sand is rejected at the loose granular gate");
    LiquefactionInput clay = in;
    clay.finesFraction = 0.45;
    check(!liquefactionEligibility(clay, rS, p).eligible, "clay-rich sediment is rejected at the loose granular gate");
    LiquefactionInput deep = in;
    deep.depthM = 25.0 * rS / EarthRadiusM;
    LiquefactionInput shallow = in;
    shallow.depthM = 0.4 * rS / EarthRadiusM;
    const LiquefactionEligibility eDeep = liquefactionEligibility(deep, rS, p);
    const LiquefactionEligibility eShallow = liquefactionEligibility(shallow, rS, p);
    check(!eDeep.eligible && eDeep.gate == LiquefactionGate::TooShallowOrDeep && !eShallow.eligible &&
              eShallow.gate == LiquefactionGate::TooShallowOrDeep,
          "overburden outside the radius-scaled upper 1-20 m zone is rejected");
  }

  // 4. Pore-pressure buildup and drainage ODE.
  {
    LiquefactionParams noDrain = p;
    noDrain.consolidationCoefficientM2PerS = 0.0;
    const double fsLow = 0.5;  // 1/FS - 0.7 = 1.3
    const double dt = 10.0;
    const double expected = p.generationRatePerS * (1.0 / fsLow - 0.7) * dt;
    check(near(porePressureRatioStep(0.0, fsLow, 1.0, 10.0, dt, noDrain, true), expected, 1e-12) &&
              porePressureRatioStep(0.0, fsLow, 1.0, 10.0, dt, noDrain, false) == 0.0,
          "dr_u/dt generation term follows r_gen max(0, 1/FS_liq - 0.7) shake_env and respects eligibility");
    const double drain = p.consolidationCoefficientM2PerS / 4.0;  // H_drain = 2 m
    const double decayed = porePressureRatioStep(0.8, fsLow, 0.0, 2.0, 5.0, p, true);
    check(near(decayed, 0.8 - drain * 0.8 * 5.0, 1e-12) &&
              porePressureRatioStep(0.8, fsLow, 1.0, 4.0, 5.0, p, true) >
                  porePressureRatioStep(0.8, fsLow, 1.0, 2.0, 5.0, p, true),
          "with shake_env 0 the drainage term decays r_u and a thicker drainage path drains more slowly");
    check(porePressureRatioStep(0.9, 0.1, 1.0, 5.0, 1.0e9, p, true) == 1.0 &&
              porePressureRatioStep(0.1, 10.0, 0.0, 5.0, 1.0e9, p, true) == 0.0 &&
              porePressureRatioStep(0.4, 0.5, 1.0, 5.0, 0.0, p, true) == 0.4 &&
              porePressureRatioStep(0.4, 0.5, 1.0, 5.0, std::numeric_limits<double>::quiet_NaN(), p, true) == 0.4,
          "r_u is clamped to [0, 1] and non-positive or non-finite time leaves it unchanged");
  }

  // 5. Feedback into Section 1 / Section 6 Mohr-Coulomb: tau_res = (1 - r_u) C_eff + mu_s sigma_eff.
  {
    InfiniteSlopeInput slope;
    slope.thicknessM = 5.0;
    slope.waterHeightM = 2.0;
    slope.slopeAngleRad = 3.0 * Deg;
    slope.bulkDensityKgM3 = 1800.0;
    slope.waterDensityKgM3 = 1000.0;
    slope.effectiveCohesionPa = 9000.0;
    slope.staticFriction = 0.6;
    const double g = 9.80665;
    const InfiniteSlopeResult base = evaluateInfiniteSlope(slope, g);
    const InfiniteSlopeResult zeroRu = evaluateInfiniteSlopeLiquefied(slope, 0.0, 50000.0, g);
    check(near(zeroRu.factorOfSafety, base.factorOfSafety, 1e-12) &&
              near(zeroRu.resistingStressPa, base.resistingStressPa, 1e-9) &&
              zeroRu.excessPorePressurePa == 0.0,
          "with r_u = 0 the liquefied slope result is exactly the Section 6 infinite-slope result");
    const double ru = 0.7, sigmaV0 = 45000.0;
    const InfiniteSlopeResult sr = evaluateInfiniteSlopeLiquefied(slope, ru, sigmaV0, g);
    const double pf = base.porePressurePa + ru * sigmaV0;
    const double sigmaEff = std::max(0.0, base.normalStressPa - pf);
    const double tauRes = (1.0 - ru) * slope.effectiveCohesionPa + slope.staticFriction * sigmaEff;
    check(near(sr.porePressurePa, pf, 1e-9) && near(sr.effectiveNormalStressPa, sigmaEff, 1e-9) &&
              near(sr.excessPorePressurePa, ru * sigmaV0, 1e-9) &&
              near(sr.resistingStressPa, tauRes, 1e-9) &&
              near(sr.factorOfSafety, tauRes / std::max(base.drivingStressPa, 1.0), 1e-12) &&
              sr.factorOfSafety < base.factorOfSafety,
          "P_f = P_f0 + r_u sigma_v0 drives tau_res = (1 - r_u) C_eff + mu_s sigma_eff and lowers FS");
    const InfiniteSlopeResult gentle = evaluateInfiniteSlopeLiquefied(slope, 1.0, 1.0e9, g);
    check(gentle.effectiveNormalStressPa == 0.0 && near(gentle.resistingStressPa, 0.0, 1e-12) &&
              gentle.factorOfSafety <= 1.0 && !gentle.stable,
          "at r_u -> 1 on a 3 degree slope effective stress vanishes and the slope slides sideways");

    // The same r_u enters LandslideModel's stability, refresh and sliding state.
    LandslideParams lp;
    lp.thicknessFraction = 1.0e-5;
    lp.saturatedConductivityFractionPerS = 1.0e-11;
    lp.capThicknessAtBedrock = false;
    const double beta = 24.0 * Deg;
    const double sinB = std::sin(beta), cosB = std::cos(beta);
    const double kRooted = (1.8 - 0.6 / std::tan(beta)) * sinB * cosB;
    lp.baseCohesionFraction = 0.44 * kRooted * lp.thicknessFraction;
    lp.rootCohesionFraction = 0.56 * kRooted * lp.thicknessFraction;
    LandslideModel slideModel(intS, worldS, lp);
    LandslideState ls = slideModel.makeState(dir3(0.3, 0.4, -0.86));
    slideModel.refresh(ls, beta, true);
    const double dryFs = ls.factorOfSafety;
    ls.porePressureRatio = 0.85;
    ls.referenceEffectiveVerticalStressPa = 1.0e9;
    slideModel.refresh(ls, beta, true);
    check(dryFs > 1.0 && ls.excessPorePressurePa > 0.0 && ls.factorOfSafety < dryFs && ls.failed &&
              ls.factorOfSafety <= 1.0,
          "LandslideModel feeds the liquefaction pore-pressure ratio into stability and marks the slope failed");
    ls.porePressureRatio = 0.0;
    ls.referenceEffectiveVerticalStressPa = 0.0;
    slideModel.refresh(ls, beta, true);
    check(near(ls.factorOfSafety, dryFs, 1e-12) && ls.excessPorePressurePa == 0.0,
          "removing r_u restores the dry Section 6 factor of safety");
  }

  // 6. Model state: sand boils, bearing capacity, post-shake settlement and densification.
  {
    RadiusWorld earth(6371000.0, 0);
    PlanetaryInterior earthInterior(earth, InteriorMode::EarthAnalogue);
    LiquefactionParams mp;
    mp.generationRatePerS = 0.05;
    mp.consolidationCoefficientM2PerS = 1.0e-4;
    LiquefactionModel model(earthInterior, mp);
    LiquefactionInput layer;
    layer.depthM = 5.0;
    layer.layerThicknessM = 10.0;
    layer.waterHeightM = 10.0;
    layer.degreeOfSaturation = 1.0;
    layer.relativeDensity = 0.4;
    layer.finesFraction = 0.05;
    layer.initialPorePressurePa = 5000.0;
    layer.drainagePathM = 10.0;
    layer.lowPermeabilityCap = true;
    LiquefactionState st = model.makeState(layer);
    check(st.eligible && st.porePressureRatio == 0.0 && st.settlementM == 0.0 && st.bearingCapacityFactor == 1.0,
          "a fresh eligible layer starts with no excess pore pressure, settlement or bearing loss");
    // Strong shaking builds r_u past the sand-boil threshold (a_peak = 4 m/s^2 gives FS_liq < 1).
    for (int i = 0; i < 60; i++) model.step(st, 1.0, 4.0 * model.gravityMps2() / 9.80665, 1.0, 6.5);
    check(st.porePressureRatio > 0.85 && st.factorOfSafetyLiq < 1.0 && st.liquefied && st.sandBoil &&
              st.sandBoilConeHeightM > 0.0 && st.bearingCapacityFactor < 0.2 &&
              st.settlementM == 0.0,
          "strong shaking builds r_u, triggers a sand boil under a low-permeability cap and cuts bearing capacity");
    check(near(st.bearingCapacityFactor, 1.0 - st.porePressureRatio, 1e-12) &&
              bearingCapacityScale(0.75, 0.8) == 1.0 && near(bearingCapacityScale(0.9, 0.8), 0.1, 1e-12) &&
              bearingCapacityScale(1.0, 0.8) == 0.0,
          "bearing capacity is unchanged up to r_u = 0.8 and scales as (1 - r_u) above it");
    LiquefactionState noCap = st;
    noCap.input.lowPermeabilityCap = false;
    model.step(noCap, 0.0, 0.0, 1.0, 6.5);
    check(!noCap.sandBoil && noCap.sandBoilConeHeightM == 0.0 && st.sandBoil,
          "a sand boil needs both r_u >= 0.85 and a thin low-permeability cap above the sand");

    // Fast drainage after shaking stops: settlement and densification.
    LiquefactionParams drainParams = mp;
    drainParams.consolidationCoefficientM2PerS = 1.0;
    LiquefactionModel drainModel(earthInterior, drainParams);
    LiquefactionState d = drainModel.makeState(layer);
    d.porePressureRatio = 1.0;
    d.peakPorePressureRatio = 1.0;
    d.input.relativeDensity = 0.4;
    drainModel.step(d, 1.0, 0.0, 1.0, 6.5);
    check(d.settlementM == 0.0, "no post-shake settlement occurs while shaking is still active");
    d.porePressureRatio = 1.0;
    d.input.relativeDensity = 0.4;
    d.settlementM = 0.0;
    const double epsVol = liquefactionVolumetricStrain(0.4, drainParams);
    drainModel.step(d, 1000.0, 0.0, 0.0, 6.5);
    check(d.porePressureRatio == 0.0 && near(d.settlementM, epsVol * layer.layerThicknessM, 1e-12) &&
              d.input.relativeDensity > 0.4 && near(d.input.relativeDensity, 0.4 + epsVol, 1e-12) &&
              epsVol >= drainParams.minVolumetricStrain && epsVol <= drainParams.maxVolumetricStrain,
          "draining r_u after shaking settles by eps_vol H_layer and raises D_r slightly");
    check(liquefactionVolumetricStrain(0.0, mp) > liquefactionVolumetricStrain(1.0, mp) &&
              near(liquefactionVolumetricStrain(0.0, mp), mp.maxVolumetricStrain, 1e-12) &&
              near(liquefactionVolumetricStrain(1.0, mp), mp.minVolumetricStrain, 1e-12),
          "post-shake volumetric strain runs from 0.5 % for dense sand to 3 % for very loose sand");
  }

  // 7. Earthquake integration: strong shaking liquefies loose saturated sand but not dry sand.
  {
    LiquefactionParams ep;
    ep.generationRatePerS = 5.0;
    ep.consolidationCoefficientM2PerS = 0.0;
    LiquefactionModel eqS(intS, ep);
    LiquefactionInput wet;
    wet.depthM = 5.0 * rS / EarthRadiusM;
    wet.layerThicknessM = 10.0 * rS / EarthRadiusM;
    wet.waterHeightM = wet.layerThicknessM;
    wet.relativeDensity = 0.4;
    wet.finesFraction = 0.05;
    wet.lowPermeabilityCap = true;
    LiquefactionInput dry = wet;
    dry.waterHeightM = 0.0;
    dry.degreeOfSaturation = 0.4;
    LiquefactionState ws = eqS.makeState(wet), ds = eqS.makeState(dry);
    const LiquefactionStressResult wr = eqS.applyEarthquake(ws, 7.5, 0.03 * rS);
    eqS.applyEarthquake(ds, 7.5, 0.03 * rS);
    check(ws.porePressureRatio > 0.0 && ws.eligible && std::isfinite(wr.factorOfSafetyLiq) &&
              ds.porePressureRatio == 0.0,
          "a strong shallow earthquake builds excess pore pressure in saturated loose sand but not dry sand");
    LiquefactionState ws2 = eqS.makeState(wet);
    LiquefactionState ds2 = eqS.makeState(dry);
    const LiquefactionStressResult wr2 = eqS.applyEarthquake(ws2, 7.5, 0.03 * rS);
    eqS.applyEarthquake(ds2, 7.5, 0.03 * rS);
    check(ws.porePressureRatio == ws2.porePressureRatio && wr.factorOfSafetyLiq == wr2.factorOfSafetyLiq &&
              ds.porePressureRatio == ds2.porePressureRatio,
          "liquefaction earthquake integration is deterministic");
  }

  // 8. Radius invariance on s120 and s600: same CSR, CRR, FS_liq, r_u; settlements scale with R.
  {
    LiquefactionInput a, b;
    a.depthM = 5.0 * rS / EarthRadiusM;
    a.layerThicknessM = 10.0 * rS / EarthRadiusM;
    a.waterHeightM = a.layerThicknessM;
    a.relativeDensity = 0.4;
    a.finesFraction = 0.05;
    a.peakHorizontalAccelerationMps2 = 2.5;
    a.momentMagnitude = 7.0;
    a.lowPermeabilityCap = true;
    b = a;
    b.depthM = 5.0 * rL / EarthRadiusM;
    b.layerThicknessM = 10.0 * rL / EarthRadiusM;
    b.waterHeightM = b.layerThicknessM;
    const LiquefactionStressResult sra = evaluateLiquefactionStress(a, gS, rS, 0.5, p);
    const LiquefactionStressResult srb = evaluateLiquefactionStress(b, modelL.gravityMps2(), rL, 0.5, p);
    check(sra.eligibility.eligible && srb.eligibility.eligible &&
              near(sra.depthReduction, srb.depthReduction, 1e-12) &&
              near(sra.cyclicStressRatio, srb.cyclicStressRatio, 1e-12) &&
              near(sra.cyclicResistanceRatio, srb.cyclicResistanceRatio, 1e-12) &&
              near(sra.factorOfSafetyLiq, srb.factorOfSafetyLiq, 1e-12),
          "s120 and s600 give the same CSR, CRR and FS_liq for radius-scaled depth and layer thickness");
    check(near(srb.verticalStressPa / sra.verticalStressPa, rL / rS, 1e-9),
          "total vertical stress scales with the radius-scaled overburden depth");

    LiquefactionParams rp = p;
    rp.consolidationCoefficientM2PerS = 1.0e6;  // drains fully in one step on both worlds
    LiquefactionModel ma(intS, rp), mb(intL, rp);
    LiquefactionState sa = ma.makeState(a), sb = mb.makeState(b);
    sa.porePressureRatio = 1.0;
    sb.porePressureRatio = 1.0;
    ma.step(sa, 1000.0, 0.0, 0.0, 7.0);
    mb.step(sb, 1000.0, 0.0, 0.0, 7.0);
    check(sa.porePressureRatio == 0.0 && sb.porePressureRatio == 0.0 &&
              near(sb.settlementM / sa.settlementM, rL / rS, 1e-9) &&
              near(sb.settlementM / b.layerThicknessM, sa.settlementM / a.layerThicknessM, 1e-12) &&
              near(sb.input.relativeDensity, sa.input.relativeDensity, 1e-12),
          "post-liquefaction settlement is proportional to R while strain and densification match");
  }

  // 9. Invalid inputs are sanitized to finite state.
  {
    LiquefactionInput bad = in;
    bad.depthM = std::numeric_limits<double>::quiet_NaN();
    bad.layerThicknessM = std::numeric_limits<double>::infinity();
    bad.waterHeightM = -100.0;
    bad.degreeOfSaturation = std::numeric_limits<double>::quiet_NaN();
    bad.relativeDensity = 9.0;
    bad.finesFraction = -2.0;
    bad.initialPorePressurePa = std::numeric_limits<double>::quiet_NaN();
    bad.drainagePathM = std::numeric_limits<double>::quiet_NaN();
    bad.peakHorizontalAccelerationMps2 = std::numeric_limits<double>::infinity();
    bad.momentMagnitude = std::numeric_limits<double>::quiet_NaN();
    LiquefactionState st = modelS.makeState(bad);
    modelS.step(st, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN(),
                std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN());
    check(std::isfinite(st.porePressureRatio) && std::isfinite(st.factorOfSafetyLiq) &&
              std::isfinite(st.settlementM) && std::isfinite(st.totalPorePressurePa) &&
              st.input.waterHeightM >= 0.0 && st.input.relativeDensity <= 1.0,
          "NaN, infinite and negative liquefaction inputs stay finite and clamped");
  }
}

void testPlateEvolution() {
  using namespace sandbox;
  RadiusWorld world(3000.0, 0);
  PlanetaryInterior interior(world, InteriorMode::EarthAnalogue);
  const double R = interior.radiusM();
  PlateWorldParams pp;
  pp.seed = 20261227ull;
  pp.evolutionIntervalSeconds = 2.0e10;  // 200 steps: many epochs inside the test window
  pp.momentScaleJ = 1.0e14;
  pp.splitMomentJ = 5.0e14;
  pp.maxPlates = 9;
  pp.scarpMinMagnitude = 3.0;

  PlateTectonics a(interior, pp);
  const int plates0 = a.plateCount(), faults0 = a.faultCount();
  std::vector<D3> seeds0, omega0;
  std::vector<D3> mids0;
  for (int i = 0; i < plates0; i++) {
    seeds0.push_back(a.plateSeed(i));
    omega0.push_back(a.plateOmega(i));
  }
  for (const PlateBoundaryArc& q : a.boundaries()) mids0.push_back(q.mid);

  const double dt = 1.0e8;
  const int steps = 3000;
  int events = 0, scarpEvents = 0, maxPlatesSeen = plates0;
  bool valid = true, movedBoundary = false, omegaChanged = false;
  double strongest = 0.0, maxScarp = 0.0;
  for (int s = 0; s < steps; s++) {
    a.step(dt);
    if (a.plateCount() > maxPlatesSeen) maxPlatesSeen = a.plateCount();
    for (const TectonicEvent& e : a.pendingEvents()) {
      events++;
      if (!(std::sqrt(dot3(e.epicenter, e.epicenter)) > 0.99)) valid = false;
      if (!(e.quake.magnitude > 0.0) || !std::isfinite(e.quake.magnitude)) valid = false;
      if (e.quake.alongStrikeExtentFraction < 0.0 || e.quake.alongStrikeExtentFraction > 1.0001) valid = false;
      if (e.quake.magnitude >= pp.scarpMinMagnitude && e.quake.meanSlipM > 0.0) scarpEvents++;
      strongest = std::max(strongest, e.quake.magnitude);
    }
    a.clearPendingEvents();
    for (const PlateBoundaryArc& q : a.boundaries()) maxScarp = std::max(maxScarp, q.scarpOffsetM);
    for (int i = 0; i < a.plateCount() && i < plates0; i++) {
      if (std::sqrt(dot3(a.plateSeed(i), a.plateSeed(i))) < 0.5) valid = false;
      const D3 d = a.plateOmega(i);
      const D3 d0 = omega0[std::size_t(i)];
      if (std::fabs(d.x - d0.x) + std::fabs(d.y - d0.y) + std::fabs(d.z - d0.z) > 1.0e-17) omegaChanged = true;
      if (!near(dot3(a.plateSeed(i), seeds0[std::size_t(i)]), 1.0, 1.0e-3)) movedBoundary = true;
    }
    for (const PlateBoundaryArc& q : a.boundaries()) {
      if (!(std::abs(std::sqrt(dot3(q.mid, q.mid)) - 1.0) < 1e-9)) valid = false;
      for (const D3& m0 : mids0)
        if (!near(dot3(q.mid, m0), 1.0, 1.0e-4)) movedBoundary = true;
      if (!(q.scarpOffsetM >= 0.0) || q.scarpOffsetM > pp.scarpCapFraction * R * (1.0 + 1e-9)) valid = false;
      if (q.scarpCentre < 0.0 || q.scarpCentre > 1.0 || !(q.scarpSpan > 0.0)) valid = false;
    }
    for (int i = 0; i < a.faultCount(); i++) {
      if (a.fault(i).params().style != a.boundaries()[std::size_t(i)].faultStyle) valid = false;
      if (a.boundaries()[std::size_t(i)].faultIndex != i) valid = false;
    }
  }
  check(valid, "the evolving plate world stays valid: unit seeds and midpoints, consistent fault styles and bounded scarps");
  check(a.epochs() >= 10, "the plate epoch clock advances with geological time");
  check(omegaChanged && movedBoundary, "plate rotation vectors change and plate cell outlines move over epochs");
  check(a.faultsBorn() + a.faultsRetired() > 0 || a.plateSplits() > 0 || a.plateMerges() > 0,
        "boundaries evolve: faults are born or retired, or plates split or merge");
  check(a.plateSplits() > 0 && maxPlatesSeen > plates0,
        "an active plate splits and a new plate outline emerges");
  check(events > 0 && strongest > 0.0 && scarpEvents > 0 && maxScarp > 0.05,
        "large earthquakes grow fresh scarps on their boundary faults");
  check(a.faultCount() > 0 && a.faultCount() <= 16 && a.plateCount() >= 3 && a.plateCount() <= pp.maxPlates,
        "plate and fault counts stay within their limits after many epochs");

  // Same seed and same steps: the whole evolution repeats exactly.
  PlateTectonics b(interior, pp);
  for (int s = 0; s < 600; s++) {
    b.step(dt);
    b.clearPendingEvents();
  }
  PlateTectonics c(interior, pp);
  for (int s = 0; s < 600; s++) {
    c.step(dt);
    c.clearPendingEvents();
  }
  bool repeat = b.epochs() == c.epochs() && b.plateCount() == c.plateCount() && b.faultCount() == c.faultCount() &&
                b.faultsBorn() == c.faultsBorn() && b.faultsRetired() == c.faultsRetired() &&
                b.plateSplits() == c.plateSplits() && b.plateMerges() == c.plateMerges() &&
                b.totalEventCount() == c.totalEventCount();
  for (int i = 0; i < b.plateCount() && repeat; i++)
    if (!near(dot3(b.plateSeed(i), c.plateSeed(i)), 1.0, 1e-12)) repeat = false;
  for (int i = 0; i < b.faultCount() && repeat; i++)
    if (!near(dot3(b.boundaries()[std::size_t(i)].mid, c.boundaries()[std::size_t(i)].mid), 1.0, 1e-12)) repeat = false;
  check(repeat, "two plate worlds with the same seed evolve identically epoch after epoch");

  // Evolution off: the mosaic never changes.
  PlateWorldParams fixed = pp;
  fixed.evolutionIntervalSeconds = 0.0;
  PlateTectonics f(interior, fixed);
  for (int s = 0; s < 1000; s++) {
    f.step(dt);
    f.clearPendingEvents();
  }
  bool still = f.epochs() == 0 && f.plateCount() == plates0 && f.faultCount() == faults0 && f.faultsBorn() == 0 &&
                f.faultsRetired() == 0 && near(dot3(f.plateSeed(0), seeds0[0]), 1.0, 1e-12);
  check(still, "with evolution interval 0 the plate mosaic and fault layout stay fixed");
}

void testEarthScalePlanet() {
  using namespace sandbox;
  constexpr double Pi = 3.14159265358979323846;
  const double radii[3] = { 120000.0, 600000.0, 6371000.0 };
  RadiusWorld worlds[3] = { RadiusWorld(radii[0], 0), RadiusWorld(radii[1], 0), RadiusWorld(radii[2], 0) };
  PlanetaryInterior interiors[3] = { PlanetaryInterior(worlds[0], InteriorMode::EarthAnalogue),
                                     PlanetaryInterior(worlds[1], InteriorMode::EarthAnalogue),
                                     PlanetaryInterior(worlds[2], InteriorMode::EarthAnalogue) };
  const D3 direction = dir3(0.52, -0.31, 0.79);

  // 1. Interior scaling on s120, s600 and Earth: normalized depth, finite state and dimensionless groups.
  bool allFinite = true, xInvariant = true;
  for (int r = 0; r < 3; r++) {
    const double R = interiors[r].radiusM();
    for (int k = 0; k <= 20; k++) {
      const double x = static_cast<double>(k) / 20.0;
      const InteriorSample s = interiors[r].sampleInterior(direction, R * (1.0 - x));
      if (!std::isfinite(s.densityKgM3) || !std::isfinite(s.pressurePa) || !std::isfinite(s.gravityMps2) ||
          !std::isfinite(s.temperatureK) || !std::isfinite(s.meltFraction) || !std::isfinite(s.radiusM) ||
          !std::isfinite(s.normalizedRadius)) {
        allFinite = false;
      }
      if (std::fabs(s.normalizedRadius - x) > 1e-12 || std::fabs(s.radiusM / R - x) > 1e-12) xInvariant = false;
    }
  }
  check(allFinite, "s120, s600 and Earth-radius interiors stay finite at every normalized depth");
  check(xInvariant, "x = depth / R_p and radiusM / R_p are invariant on s120, s600 and Earth");
  const InteriorSample mid[3] = { interiors[0].sampleInterior(direction, 0.55 * interiors[0].radiusM()),
                                  interiors[1].sampleInterior(direction, 0.55 * interiors[1].radiusM()),
                                  interiors[2].sampleInterior(direction, 0.55 * interiors[2].radiusM()) };
  bool localInvariant = true, groupInvariant = true;
  for (int r = 1; r < 3; r++) {
    if (!near(mid[r].pressurePa, mid[0].pressurePa, 1e-6) || !near(mid[r].temperatureK, mid[0].temperatureK, 1e-9) ||
        !near(mid[r].gravityMps2, mid[0].gravityMps2, 1e-9) || !near(mid[r].densityKgM3, mid[0].densityKgM3, 1e-9))
      localInvariant = false;
    const double solverR0 = radii[0] * interiors[0].earthAnalogueScale();
    const double solverRr = radii[r] * interiors[r].earthAnalogueScale();
    const double group0 = mid[0].pressurePa / (mid[0].densityKgM3 * mid[0].gravityMps2 * solverR0);
    const double groupr = mid[r].pressurePa / (mid[r].densityKgM3 * mid[r].gravityMps2 * solverRr);
    if (!std::isfinite(groupr) || !near(groupr, group0, 1e-12)) groupInvariant = false;
  }
  check(localInvariant, "Earth-analogue interior state matches at the same x on s120, s600 and Earth");
  check(groupInvariant, "P / (rho g R) stays invariant across the three radii on the interior solver scale");
  PlanetaryInterior earthPhysical(worlds[2], InteriorMode::Physical);
  bool physicalFinite = true;
  for (int k = 0; k <= 20; k++) {
    const double x = static_cast<double>(k) / 20.0;
    const InteriorSample s = earthPhysical.sampleInterior(direction, earthPhysical.radiusM() * (1.0 - x));
    if (!std::isfinite(s.pressurePa) || !std::isfinite(s.gravityMps2) || !std::isfinite(s.densityKgM3) ||
        !std::isfinite(s.temperatureK) || s.pressurePa < 0.0 || s.densityKgM3 < 0.0)
      physicalFinite = false;
  }
  check(physicalFinite, "Physical interior at Earth radius has no NaN, inf or overflow");

  // 2. Double-precision horizon culling from orbit.
  const double R = radii[2];
  const double orbitAltitude = 400000.0;
  const double thetaExpected = std::acos(R / (R + orbitAltitude));
  const double theta = horizonAngleRad(R, orbitAltitude);
  check(std::isfinite(theta) && near(theta, thetaExpected, 1e-12) &&
            horizonAngleRad(R, 0.0) == 0.0 && horizonAngleRad(R, -50.0) == 0.0,
        "horizon dip theta_h = acos(R_p / (R_p + h)) is double precision and finite");
  const Vec3d orbitCam{ 0.0, 0.0, R + orbitAltitude };
  const Vec3d up{ 0.0, 0.0, 1.0 };
  const Vec3d nearSide{ std::sin(theta - 0.02), 0.0, std::cos(theta - 0.02) };
  const Vec3d farSide{ std::sin(theta + 0.02), 0.0, std::cos(theta + 0.02) };
  const Vec3d backSide{ 0.0, 0.0, -1.0 };
  check(!cullByHorizon(orbitCam, R, up) && !cullByHorizon(orbitCam, R, nearSide) &&
            cullByHorizon(orbitCam, R, farSide) && cullByHorizon(orbitCam, R, backSide),
        "double horizon culling keeps the near cap and rejects tiles beyond the limb from orbit");
  check(!horizonCullFromOrbit(R, orbitAltitude, up, nearSide) &&
            horizonCullFromOrbit(R, orbitAltitude, up, farSide),
        "orbit horizon helper uses the same limb angle");

  // 3. On-demand surface tiles: fine near the foot, coarse in orbit, no back-side tiles.
  CameraLodSettings groundSettings;
  groundSettings.maxTiles = 384;
  groundSettings.useViewCone = false;
  const Vec3d groundCam{ 0.0, 0.0, R + 1.7 };
  const std::vector<SurfaceTile> groundTiles =
      selectVisibleSurfaceTiles(worlds[2], groundCam, { 1.0, 0.0, 0.0 }, groundSettings);
  double finestSize = 1.0e30;
  int finestLevel = 0;
  bool onDemandOk = !groundTiles.empty() && groundTiles.size() <= groundSettings.maxTiles;
  for (const SurfaceTile& t : groundTiles) {
    if (t.sizeM < finestSize) finestSize = t.sizeM;
    finestLevel = std::max(finestLevel, t.key.level);
    if (cullByHorizon(groundCam, R, t.centerDir, t.angularRadiusRad + 1e-9)) onDemandOk = false;
    if (!std::isfinite(t.sizeM) || !(t.morph >= 0.0 && t.morph <= 1.0)) onDemandOk = false;
  }
  check(onDemandOk && finestLevel >= 12 && finestSize < 100.0,
        "ground tiles refine on demand near the camera with a small on-demand budget");
  CameraLodSettings orbitSettings;
  orbitSettings.maxTiles = 64;
  const std::vector<SurfaceTile> orbitTiles =
      selectVisibleSurfaceTiles(worlds[2], orbitCam, { 0.0, 0.0, -1.0 }, orbitSettings);
  bool orbitOk = !orbitTiles.empty() && orbitTiles.size() <= orbitSettings.maxTiles;
  int orbitFinest = 0;
  for (const SurfaceTile& t : orbitTiles) {
    orbitFinest = std::max(orbitFinest, t.key.level);
    if (cullByHorizon(orbitCam, R, t.centerDir, t.angularRadiusRad + 1e-9)) orbitOk = false;
    if (dot3(t.centerDir, up) <= 0.0) orbitOk = false;
  }
  double orbitCoarsestSize = 1.0e30;
  for (const SurfaceTile& t : orbitTiles) orbitCoarsestSize = std::min(orbitCoarsestSize, t.sizeM);
  check(orbitOk && orbitFinest < finestLevel && orbitCoarsestSize > finestSize,
        "orbit tiles stay coarse and horizon-culled while ground tiles refine on demand");
  check(near(lodMorphWeight(4, 8, 10.0, 10.0), 1.0, 1e-12) &&
            lodMorphWeight(4, 8, 1000.0, 10.0) == 0.0,
        "continuous LOD morph weight is 1 near and 0 beyond the morph band");
  const Vec3d morphMid = morphPoint({ 0, 0, 0 }, { 10, 0, 0 }, 0.5);
  check(near(morphMid.x, 5.0, 1e-12), "LOD morph blends a coarse and a fine point continuously");

  // 4. Relative-to-eye subtracts in double before the 32-bit float cast; ENU hazard math round-trips.
  const Vec3d camD{ R + 0.123456, 0.0, 0.0 };
  const Vec3d worldD{ camD.x + 0.123456, camD.y + 2.0, camD.z - 3.0 };
  float rel[3];
  relativeToEye(camD, worldD, rel);
  const float rawX = static_cast<float>(worldD.x);
  const float rawCamX = static_cast<float>(camD.x);
  check(near(rel[0], 0.123456f, 1e-4) && near(rel[1], 2.0, 1e-4) && near(rel[2], -3.0, 1e-4) &&
            std::fabs((worldD.x - camD.x) - rel[0]) < 1e-4 &&
            std::fabs(std::fabs(rawX - rawCamX) - 0.123456f) > 0.1f,
        "relative-to-eye keeps sub-metre precision at Earth radius after the float cast");
  const PlanetAnchor hazardAnchor{ 0.0, 0.0, 1.0, 12.0 };
  const EnuFrame enu = EnuFrame::at(worlds[2], hazardAnchor);
  const Vec3d localEnu{ 15.0, -8.0, 4.0 };
  const Vec3d roundTrip = enu.toEnu(enu.fromEnu(localEnu));
  check(near(roundTrip.x, 15.0, 1e-8) && near(roundTrip.y, -8.0, 1e-8) && near(roundTrip.z, 4.0, 1e-8) &&
            near(dot3(enu.east, enu.north), 0.0, 1e-12) && near(dot3(enu.up, enu.east), 0.0, 1e-12),
        "local hazard math runs in a double East-North-Up frame");

  // 5. Sparse local hazards stay in physical metres, overlap only active tiles and fade to zero when sub-pixel.
  LocalHazardFeature sink = makeLocalHazardFeature(worlds[2], 1, LocalHazardKind::Sinkhole, hazardAnchor, 5000.0, 15.0);
  check(sink.radiusM == MaxSinkholeRadiusM && sink.radiusM <= 20.0 && sink.depthM == 15.0,
        "a 20 m sinkhole cap prevents local hazards from inflating with the planet radius");
  const SurfaceTileKey centerTile{ 4, 18, (1 << 17), (1 << 17) };
  check(featureOverlapsTile(worlds[2], sink, centerTile), "a sinkhole overlaps the tile that contains it");
  const SurfaceTileKey farTile{ 5, 18, (1 << 17), (1 << 17) };
  check(!featureOverlapsTile(worlds[2], sink, farTile), "a sinkhole does not overlap a tile on the far side of Earth");
  const Vec3d sinkPoint = enu.originM;
  const double deltaCenter = featureHeightDeltaM(worlds[2], sink, sinkPoint);
  const double deltaFar = featureHeightDeltaM(worlds[2], sink, enu.fromEnu({ 500.0, 0.0, 0.0 }));
  check(near(deltaCenter, -15.0, 1e-9) && deltaFar == 0.0,
        "sinkhole height is evaluated locally in ENU and bounded to its 20 m radius");
  SurfaceTileMesh tileMesh = buildSurfaceTileMesh(worlds[2], centerTile, 8, groundCam, { sink }, 0.5);
  check(tileMesh.hasSkirt && tileMesh.skirtDepthM == 0.5 &&
            tileMesh.vertices.size() == static_cast<std::size_t>(9 * 9 + 9 * 4) && !tileMesh.indices.empty(),
        "tile mesh adds edge skirts to hide LOD cracks and stores relative-to-eye float vertices");
  bool meshFinite = true;
  for (const RelativeVertex& v : tileMesh.vertices)
    if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) meshFinite = false;
  check(meshFinite, "all relative-to-eye tile vertices are finite floats");
  const double nearFade = hazardScreenFade(40.0, 100.0, 1.0, 1080.0);
  const double orbitFade = hazardScreenFade(40.0, orbitAltitude, 1.0, 1080.0);
  check(nearFade > 0.99 && orbitFade == 0.0 &&
            projectedDiameterPx(40.0, orbitAltitude, 1.0, 1080.0) < 1.0,
        "sub-pixel hazards fade out to zero from orbit");

  // 6. Reversed-Z depth (near = 1, far = 0) with altitude-scaled near distance.
  const ReversedZRange z0 = reversedZRangeForAltitude(0.0);
  const ReversedZRange zAlt = reversedZRangeForAltitude(orbitAltitude);
  check(z0.nearM == 1.0 && z0.farM == 0.0 && zAlt.nearM > 1.0 && std::isfinite(zAlt.nearM) && zAlt.farM == 0.0 &&
            cameraNearDistanceM(0.0) == 1.0 && cameraNearDistanceM(orbitAltitude) > cameraNearDistanceM(1000.0),
        "reversed-Z uses near = 1 and far = 0 with a gently altitude-scaled near distance");
  const float dNear = reversedZDepth(1.0, 1.0);
  const float dMid = reversedZDepth(10.0, 1.0);
  const float dFar = reversedZDepth(1.0e9, 1.0);
  check(dNear == 1.0f && dMid == 0.1f && dFar >= 0.0f && dFar < 1e-6f &&
            std::isfinite(reversedZDepth(std::numeric_limits<double>::infinity(), 1.0)),
        "reversed-Z 32-bit float depth is 1 at near, 0 at infinity and always finite");

  // 7. Rayleigh + Mie scattering continues from the surface to vacuum.
  const AtmosphereModel earthAir = atmosphereForRadius(R);
  check(near(earthAir.topAltitudeM, 100000.0, 1e-6) &&
            atmosphereTopRadiusM(earthAir) > R && earthAir.rayleighScaleHeightM == 8000.0 &&
            earthAir.mieScaleHeightM == 1200.0,
        "Earth atmosphere uses a 100 km top with 8 km Rayleigh and 1.2 km Mie scale heights");
  const AtmosphereModel smallAir = atmosphereForRadius(600000.0);
  check(near(smallAir.topAltitudeM, 12000.0, 1e-6) && near(smallAir.rayleighScaleHeightM, 1600.0, 1e-6),
        "small 600 km worlds keep their thin atmosphere shell");
  const Vec3d surfaceOrigin{ 0.0, 0.0, R };
  const Vec3d upDir{ 0.0, 0.0, 1.0 };
  const AtmosphereResult surfaceAir = scatterAtmosphere(earthAir, surfaceOrigin, upDir, upDir);
  check(surfaceAir.throughAtmosphere && !surfaceAir.fromVacuum && surfaceAir.opticalDepthRayleigh > 0.0 &&
            surfaceAir.inScatter.z > surfaceAir.inScatter.x && surfaceAir.inScatter.x >= 0.0 &&
            surfaceAir.transmittance.x > 0.0 && surfaceAir.transmittance.x <= 1.0 &&
            std::isfinite(surfaceAir.inScatter.x) && std::isfinite(surfaceAir.inScatter.z),
        "atmospheric scattering from the surface is finite, blue-weighted and attenuates through the shell");
  const Vec3d vacuumOrigin{ 0.0, 0.0, R + orbitAltitude };
  const AtmosphereResult outToSpace = scatterAtmosphere(earthAir, vacuumOrigin, upDir, upDir);
  check(outToSpace.fromVacuum && !outToSpace.throughAtmosphere && outToSpace.transmittance.x == 1.0 &&
            outToSpace.inScatter.x == 0.0 && outToSpace.inScatter.z == 0.0,
        "a ray from vacuum away from the planet adds no atmosphere");
  const Vec3d downDir{ 0.0, 0.0, -1.0 };
  const AtmosphereResult downFromOrbit = scatterAtmosphere(earthAir, vacuumOrigin, downDir, downDir);
  check(downFromOrbit.fromVacuum && downFromOrbit.throughAtmosphere &&
            std::isfinite(downFromOrbit.inScatter.x) && std::isfinite(downFromOrbit.inScatter.z) &&
            downFromOrbit.transmittance.x <= 1.0 && downFromOrbit.transmittance.x > 0.0 &&
            near(planetSurfaceDistanceM(earthAir, vacuumOrigin, downDir), orbitAltitude, 1.0),
        "a ray from vacuum into the atmosphere integrates the same Rayleigh + Mie shell");

  // 8. Meter-bounded local hazards at Earth radius (soil, landslides, liquefaction, vortex rings).
  PlanetaryInterior earthInterior(worlds[2], InteriorMode::EarthAnalogue);
  LandslideParams lp;
  LandslideModel slide(earthInterior, worlds[2], lp);
  LandslideState ls = slide.makeState(direction);
  check(ls.thicknessM > 0.0 && ls.thicknessM <= MaxSoilThicknessM && ls.thicknessM <= lp.maxThicknessM,
        "soil thickness H stays capped at 100 m at Earth radius");
  slide.refresh(ls, 0.5, true);
  const double moved = slide.applyEarthquake(ls, 9.0, 0.05 * R, 0.5, true);
  check(std::isfinite(moved) && ls.displacementM <= lp.maxDisplacementM + 1e-9 &&
            ls.runoutM <= lp.maxRunoutM + 1e-9 && std::isfinite(ls.runoutM) && std::isfinite(ls.depositThicknessM),
        "landslide displacement and runout stay within physical metre caps on Earth");
  LiquefactionParams liqP;
  LiquefactionModel liq(earthInterior, liqP);
  LiquefactionInput liqIn;
  liqIn.depthM = 10.0;
  liqIn.layerThicknessM = 100000.0;
  liqIn.waterHeightM = 100000.0;
  liqIn.relativeDensity = 0.4;
  liqIn.finesFraction = 0.05;
  LiquefactionState liqState = liq.makeState(liqIn);
  check(liqState.input.layerThicknessM <= liqP.maxLayerThicknessM &&
            liqState.input.waterHeightM <= liqP.maxLayerThicknessM && liq.eligibility(liqState).eligible &&
            std::isfinite(liqState.factorOfSafetyLiq),
        "liquefaction layer thickness is capped in metres and the 1-20 m zone stays physical at Earth radius");
  VortexRingParams ringP;
  VortexRingSystem rings(earthInterior, 7, ringP);
  VolcanoVent vent;
  vent.kind = VolcanoKind::Shield;
  vent.radiusFrac = 0.06;
  vent.craterFrac = 0.10;
  vent.heightFrac = 0.01;
  vent.center = direction;
  const double ventR = ringP.ventRadiusOfCrater * vent.craterFrac * vent.radiusFrac * R;
  VolcanoEruption eruption;
  eruption.vent = 0;
  eruption.kind = VolcanoKind::Shield;
  eruption.style = EruptionStyle::Effusive;
  eruption.center = direction;
  eruption.volumeM3 = 4.0 * 2.0 * ventR * Pi * ventR * ventR / ringP.slugGasFraction;
  eruption.viscosityPaS = 100.0;
  eruption.sourceTemperatureK = 1300.0;
  eruption.gasFraction = 0.1;
  check(rings.spawnFromEruption(eruption, vent),
        "the same formation-number pulse still spawns a ring on Earth");
  if (rings.ringCount() > 0) {
    const VortexRing& ring = rings.ring(0);
    check(ring.ventRadiusM <= ringP.maxVentRadiusM && ring.majorRadiusM <= ringP.initialRadiusOfVent * ringP.maxVentRadiusM + 1e-9 &&
              ring.startAltitudeM <= ringP.maxStartAltitudeM && rings.maxClimbMeters() <= ringP.maxClimbM,
          "vortex ring vent, radius, rim height and climb stay in physical metres on Earth");
  } else {
    check(false, "vortex ring spawns for the Earth meter-bounded check");
  }
}

void testSwimming() {
  using namespace sandbox;
  constexpr double Pi = 3.14159265358979323846;
  const SwimParams sp;
  // 1. smooth submergence, buoyancy along the local planet normal and anisotropic limb drag
  check(segmentSubmergence(-0.05, 0.05) == 0.0 && segmentSubmergence(0.05, 0.05) == 1.0 &&
            near(segmentSubmergence(0.0, 0.05), 0.5, 1e-12),
        "limb submergence is smooth from 0 to 1 across the waterline");
  check(segmentSubmergence(1.0, 0.0) == 1.0 && segmentSubmergence(-1.0, 0.0) == 0.0,
        "a zero-radius capsule still switches at the surface without dividing by zero");
  const D3 up = normalized(D3{ 1, 2, 3 });
  const D3 fb = limbBuoyancyN(1000, 3.7, 0.01, 0.5, up);
  check(near(dot3(fb, up), 18.5, 1e-9) && near(dot3(fb, normalized(D3{ 2, -1, 0 })), 0.0, 1e-9),
        "buoyancy is rho g V submergence along the local up normal");
  check(dot3(limbBuoyancyN(1000, 3.7, 0.01, 0.0, up), up) == 0.0, "a dry limb has no buoyancy");
  const D3 blade = normalized(D3{ 0, 1, 0 });
  const D3 broad = anisotropicDragForceN(D3{ 0, 2, 0 }, blade, 1000, 1.0, 0.01, 1.25, 0.2);
  const D3 edge = anisotropicDragForceN(D3{ 2, 0, 0 }, blade, 1000, 1.0, 0.01, 1.25, 0.2);
  check(near(broad.y, -25.0, 1e-9) && near(broad.x, 0.0, 1e-12), "broadside drag opposes the blade-normal velocity");
  check(near(edge.x, -4.0, 1e-9) && near(edge.y, 0.0, 1e-12), "edge-on drag is much smaller than broadside drag");
  check(std::fabs(broad.y) > 5.0 * std::fabs(edge.x), "a cupped hand pushes water far harder than its edge");
  const D3 half = anisotropicDragForceN(D3{ 0, 2, 0 }, blade, 1000, 0.5, 0.01, 1.25, 0.2);
  check(near(half.y, -12.5, 1e-9), "partial submergence scales drag smoothly");

  // 2. one stroke phase drives four strokes
  check(swimStrokeFor(0.05, 0.0, sp) == SwimStroke::Treading && swimStrokeFor(0.30, 0.0, sp) == SwimStroke::Breaststroke &&
            swimStrokeFor(0.80, 0.0, sp) == SwimStroke::Crawl,
        "speedCmd picks treading, breaststroke or front crawl");
  check(swimStrokeFor(0.05, 0.50, sp) == SwimStroke::Dive &&
            swimStrokeFor(0.80, sp.diveHeadDepthM + 0.01, sp) == SwimStroke::Dive,
        "a submerged head switches any speed to the underwater dive");
  check(swimArmPhaseOffset(SwimStroke::Treading, false) == 0.0 && near(swimArmPhaseOffset(SwimStroke::Treading, true), Pi, 1e-12),
        "treading arms scull in opposite phase");
  check(swimArmPhaseOffset(SwimStroke::Breaststroke, false) == 0.0 && swimArmPhaseOffset(SwimStroke::Breaststroke, true) == 0.0 &&
            swimArmPhaseOffset(SwimStroke::Dive, false) == 0.0 && swimArmPhaseOffset(SwimStroke::Dive, true) == 0.0,
        "breaststroke and dive pull with both arms together");
  check(swimArmPhaseOffset(SwimStroke::Crawl, false) == 0.0 && near(swimArmPhaseOffset(SwimStroke::Crawl, true), Pi, 1e-12),
        "front crawl arms alternate by half a cycle");
  double phi = 0.0;
  for (int i = 0; i < 100; i++) phi = advanceSwimPhase(phi, 1.25, 0.1);
  check(phi >= 0.0 && phi < 2.0 * Pi && near(phi, std::fmod(2.0 * Pi * 12.5, 2.0 * Pi), 1e-9),
        "stroke phase advances and wraps to [0, 2 pi)");
  double maxCrawlRoll = 0.0, maxTreadRoll = 0.0, maxDiveRoll = 0.0;
  for (int i = 0; i < 360; i++) {
    const double a = i * Pi / 180.0;
    maxCrawlRoll = std::max(maxCrawlRoll, std::fabs(swimTorsoRollRad(SwimStroke::Crawl, a, sp)));
    maxTreadRoll = std::max(maxTreadRoll, std::fabs(swimTorsoRollRad(SwimStroke::Treading, a, sp)));
    maxDiveRoll = std::max(maxDiveRoll, std::fabs(swimTorsoRollRad(SwimStroke::Dive, a, sp)));
  }
  check(near(maxCrawlRoll, sp.crawlRollRad, 1e-6) && maxCrawlRoll > 0.4 && maxTreadRoll < 0.05 && maxDiveRoll == 0.0,
        "torso rolls about 25-30 degrees in front crawl, stays upright in tread and dive");
  check(std::fabs(swimSpineWaveRad(1.0, 0) - swimSpineWaveRad(1.0, 1)) > 1e-3 &&
            near(swimSpineWaveRad(1.0, 0), 0.05 * std::sin(1.0), 1e-12),
        "the spine wave is delayed from pelvis to head");
  double crawlMax = 0.0, crawlMin = 1.0, breastMax = 0.0;
  for (int i = 0; i < 360; i++) {
    const double a = i * Pi / 180.0;
    const double c = swimStrokeSurge(SwimStroke::Crawl, a), b = swimStrokeSurge(SwimStroke::Breaststroke, a);
    crawlMax = std::max(crawlMax, c);
    crawlMin = std::min(crawlMin, c);
    breastMax = std::max(breastMax, b);
    check(c >= 0.0 && c <= 1.0 && b >= 0.0 && b <= 1.0, "stroke surge stays in [0, 1]");
  }
  check(crawlMax > 0.95 && crawlMin > 0.15 && breastMax > 0.95, "pull pulses rise above the glide around the cycle");
  check(swimEyeTargetM(SwimStroke::Treading, sp) > swimEyeTargetM(SwimStroke::Crawl, sp) &&
            swimEyeTargetM(SwimStroke::Crawl, sp) > swimEyeTargetM(SwimStroke::Dive, sp),
        "eye height goes from upright treading to low crawl to deep dive");
  check(std::fabs(swimStrokeBobM(SwimStroke::Crawl, 0.0)) <= 0.036 && std::fabs(swimStrokeBobM(SwimStroke::Treading, 0.0)) < 0.02,
        "stroke bob stays small and smooth");

  // 3. breath stamina and drowning
  SwimBreathState st;
  for (int i = 0; i < 1000; i++) stepSwimBreath(st, sp, 0.01, 0.5, 0.5);
  const double expectBreath = 1.0 - 10.0 / sp.breathHoldSeconds * (1.0 + sp.exertionBreathFactor * 0.5);
  check(near(st.breath, expectBreath, 0.002) && st.stamina < 1.0 && st.stamina > 0.8,
        "ten seconds under water at steady effort use the expected breath and some stamina");
  SwimBreathState calm, hard;
  for (int i = 0; i < 1000; i++) {
    stepSwimBreath(calm, sp, 0.01, 0.5, 0.2);
    stepSwimBreath(hard, sp, 0.01, 0.5, 1.3);
  }
  check(hard.breath < calm.breath && hard.stamina < calm.stamina, "hard swimming uses breath and stamina faster than calm swimming");
  SwimBreathState rec;
  rec.breath = 0.3;
  rec.stamina = 0.3;
  for (int i = 0; i < 600; i++) stepSwimBreath(rec, sp, 0.01, -0.2, 0.0);
  check(near(rec.breath, 1.0, 1e-6) && near(rec.stamina, 1.0, 1e-6), "at the surface with rest, breath and stamina refill");
  SwimBreathState dr;
  dr.breath = 0.005;
  const SwimBreathResult rr = stepSwimBreath(dr, sp, 1.0, 0.5, 1.0);
  check(dr.breath == 0.0 && rr.outOfBreath && near(rr.drowningDamage, sp.drowningDamagePerS, 1e-9),
        "an empty breath under water drowns and deals health damage");
  const SwimBreathResult rs = stepSwimBreath(dr, sp, 1.0, -0.1, 0.0);
  check(!rs.outOfBreath && rs.drowningDamage == 0.0 && dr.breath > 0.0, "breathing air clears drowning and refills the lungs");
  SwimBreathState ex;
  ex.stamina = 0.0;
  const SwimBreathResult re = stepSwimBreath(ex, sp, 0.001, -0.1, 0.0);
  check(near(re.speedFactor, sp.lowStaminaSpeedFactor, 1e-3), "exhausted stamina cuts swim speed to the low-stamina floor");
}

}  // namespace

void testStarSystemsAndVacuum() {
  using namespace sandbox::astro;
  check(AU == 149597870700.0, "SI astronomical unit is exact");
  check(LY == 9.4607304725808e15 && PC == 3.0856775814913673e16, "SI light-year and parsec constants");
  check(G == 6.67430e-11 && C == 299792458.0 && SIGMA_SB == 5.670374419e-8, "exact G, c and Stefan-Boltzmann constants");

  const auto orbit = [](double a, double e, double M0) {
    OrbitElements o;
    o.semiMajorAxisM = a;
    o.eccentricity = e;
    o.meanAnomalyAtEpochRad = M0;
    return o;
  };
  // 1. Compact M-dwarf system.
  {
    StarSystem s;
    s.name = "M dwarf";
    const double M = 0.20 * SOLAR_MASS_KG, R = 0.25 * SOLAR_RADIUS_M, T = 3200.0;
    const int star = s.addStar("M dwarf", M, R, T);
    const double a = 0.05 * AU, Mp = 3.0e24;
    const int planet = s.addPlanet(star, "b", Mp, 4.0e6, orbit(a, 0.05, 0.4), 0.3, 150000.0);
    const double L = stefanBoltzmannLuminosityW(R, T);
    check(near(s.luminosityW(star), L, L * 1e-12) && L > 0.0 && std::isfinite(L), "M dwarf luminosity from Stefan-Boltzmann");
    const double n = meanMotionRadS(M, Mp, a);
    check(near(n, std::sqrt(G * (M + Mp) / (a * a * a)), n * 1e-12), "Kepler mean motion uses both masses");
    const double P = keplerPeriodS(M, Mp, a);
    check(near(P, 2.0 * PI / n, 1e-6), "Kepler period is 2*pi/n");
    const double t2 = P;
    const Vec3d r0 = s.positionM(planet, 0.0), r1 = s.positionM(planet, t2);
    check(vlen(vsub(r1, r0)) < 2.0e5 && std::isfinite(r1.x), "M dwarf planet returns after one period");
    const double hill = hillRadiusM(a, 0.05, Mp, M);
    check(hill > 0.0 && near(s.hillRadiusM(planet), hill, hill * 1e-12), "Hill radius matches a*(1-e)*cbrt(M/(3Mp))");
    check(s.sanitizeOrbits() == false && s.orbitsValid(), "a safely spaced M-dwarf planet passes orbit validation");
    const int moon = s.addMoon(planet, "moon", 4.0e22, 1.0e6, orbit(5.0e7, 0.0, 0.0));
    const int ring = s.addRing(planet, "ring", 5.0e6, 8.0e6);
    const double roche = s.rocheLimitM(planet, moon);
    check(s.sanitizeOrbits() && s.orbitsValid(), "moons and rings inside the Roche limit are moved outside");
    check(s.bodies[moon].orbit.semiMajorAxisM > roche, "sanitized moon orbit is beyond the Roche limit");
    check(s.bodies[ring].orbit.semiMajorAxisM > s.bodies[planet].radiusM, "sanitized ring is outside the planet");
  }

  // 2. Solar analogue.
  {
    StarSystem s;
    const double M = SOLAR_MASS_KG, R = SOLAR_RADIUS_M, T = 5772.0;
    const int sun = s.addStar("Sun", M, R, T);
    const double L = stefanBoltzmannLuminosityW(R, T);
    check(near(L, 3.828e26, 2.0e24), "Solar analogue luminosity is about 3.83e26 W");
    const double a = AU, Me = 5.972e24;
    const double P = keplerPeriodS(M, Me, a) / 86400.0;
    check(P > 365.0 && P < 366.0, "Earth-like orbit has a one-year period");
    const int earth = s.addPlanet(sun, "Earth", Me, 6.378137e6, orbit(a, 0.016709, 0.0), 0.3, 120000.0);
    const double d1 = vlen(vsub(s.positionM(earth, 0.0), s.positionM(sun, 0.0)));
    const double f1 = s.apparentState(sun, s.positionM(earth, 0.0), 0.0).apparentFluxWm2;
    const double f2 = s.apparentState(sun, vmul(s.positionM(sun, 0.0), 1.0) + Vec3d{ 2.0 * d1, 0, 0 }, 0.0).apparentFluxWm2;
    check(near(f1, f2 * 4.0, f2 * 4.0 * 1e-9), "inverse-square stellar flux falls by four at twice the distance");
    check(near(f1, L / (4.0 * PI * d1 * d1), (L / (4.0 * PI * d1 * d1)) * 1e-12), "stellar flux is L/(4*pi*d^2)");
    const double delay = s.apparentState(sun, Vec3d{ AU, 0, 0 }, 0.0).lightDelayS;
    check(near(delay, AU / C, 1e-6), "one AU of sunlight is delayed by exactly AU/c");
    check(delay / 60.0 > 8.31 && delay / 60.0 < 8.33, "one AU light delay is about 8.32 minutes");
    check(near(lightTravelTimeS(AU), AU / C, 0.0), "lightTravelTimeS uses exact c");
    const double fsum = s.totalStarFluxWm2(Vec3d{ 0, 0, 0 }, 0.0);
    check(near(fsum, s.apparentState(sun, Vec3d{ 0, 0, 0 }, 0.0).apparentFluxWm2, 1e-9), "total star flux includes the star");
    const MediumSample vac = s.mediumAt(Vec3d{ 2.0 * AU, 0, 0 }, 0.0);
    check(!vac.inAtmosphere && vac.rayleigh == 0.0 && vac.mie == 0.0 && vac.extinctionTau == 0.0 &&
              vac.distanceFog == 0.0 && vac.dragDensity == 0.0 && vac.soundSpeedMps == 0.0,
          "vacuum has zero scattering, fog, extinction, drag and sound");
    const MediumSample dust = s.mediumAt(Vec3d{ 2.0 * AU, 0, 0 }, 0.0, 0.35);
    check(near(dust.extinctionTau, 0.35, 1e-15) && dust.rayleigh == 0.0 && dust.dragDensity == 0.0,
          "vacuum extinction is only explicit dust tau");
  }

  // 3. Wide red supergiant / binary system, including a 2e12 m radius star.
  {
    StarSystem s;
    const double R = 2.0e12, R2 = 1.5e12;
    const int a = s.addStar("Supergiant", 20.0 * SOLAR_MASS_KG, R, 3500.0);
    const int b = s.addStar("Companion", 10.0 * SOLAR_MASS_KG, R2, 4200.0);
    const double sep = 50.0 * AU;
    check(s.addBinaryStar(a, b, orbit(sep, 0.2, 0.0)) == 0, "binary pair added");
    check(s.orbitsValid(), "supergiant binary separation clears both stars and the Roche limit");
    check(s.bodies[a].radiusM >= 2.0e12 && s.luminosityW(a) > 0.0 && std::isfinite(s.luminosityW(a)),
          "supergiant radius at least 2e12 m is supported");
    const double Lb = stefanBoltzmannLuminosityW(R2, 4200.0);
    check(near(s.luminosityW(b), Lb, Lb * 1e-12), "companion luminosity uses its own radius and temperature");
    const double pb = keplerPeriodS(20.0 * SOLAR_MASS_KG, 10.0 * SOLAR_MASS_KG, sep);
    const double bary = vlen(s.barycentreM(0.0));
    check(bary < 1.0 && std::isfinite(bary), "barycentric binary positions balance at the centre of mass");
    const Vec3d a0 = s.positionM(a, 0.0), b0 = s.positionM(b, 0.0);
    const Vec3d a1 = s.positionM(a, pb), b1 = s.positionM(b, pb);
    check(vlen(vsub(a1, a0)) < 5.0e5 && vlen(vsub(b1, b0)) < 5.0e5, "binary pair returns after its Kepler period");
    check(near(vlen(vsub(b0, a0)), sep * (1.0 - 0.2), 1.0), "binary separation follows its eccentric orbit");
    const Vec3d observer{ 120.0 * AU, 0, 0 };
    const std::vector<Eclipse> ec = s.eclipses(observer, 0.0);
    bool found = false;
    for (const Eclipse& e : ec)
      if (e.star == a && e.occluder == b && e.coverage > 0.0 && e.umbra >= 0.0 && e.penumbra >= 0.0 &&
          std::isfinite(e.coverage))
        found = true;
    check(found, "binary eclipse geometry gives a finite occlusion for the first star");
  }

  // 4. Four light-year background star: exact retarded delay and no distance cutoff.
  {
    StarSystem s;
    s.addStar("Sun", SOLAR_MASS_KG, SOLAR_RADIUS_M, 5772.0);
    const Vec3d p{ 4.24 * LY, 0, 0 };
    BackgroundStar bg{ p, stefanBoltzmannLuminosityW(SOLAR_RADIUS_M, 5772.0), SOLAR_RADIUS_M, 5772.0 };
    const auto states = s.apparentStates(Vec3d{ 0, 0, 0 }, 0.0, { bg });
    const BodyState& far = states.back();
    check(near(far.lightDelayS, 4.24 * YEAR_S, 4.24 * 365.25 * 86400.0 * 1e-9), "4.24 ly light delay is about 4.24 years");
    check(far.lightDelayS > 4.0 * YEAR_S && far.lightDelayS < 4.5 * YEAR_S, "4.24 ly delay is in years");
    const double expectedFlux = bg.luminosityW / (4.0 * PI * vlen(vsub(p, Vec3d{ 0, 0, 0 })) * vlen(vsub(p, Vec3d{ 0, 0, 0 })));
    check(near(far.apparentFluxWm2, expectedFlux, expectedFlux * 1e-12) && far.apparentFluxWm2 > 0.0,
          "background star flux has no cutoff and is inverse-square");
    const double total = s.totalStarFluxWm2(Vec3d{ AU, 0, 0 }, 0.0, { bg });
    check(total > far.apparentFluxWm2 && std::isfinite(total), "total flux sums background and local stars");
    const Rgb cool = blackbodyRgb(3000.0), hot = blackbodyRgb(12000.0);
    check(cool.r > cool.b && hot.b > hot.r && cool.r >= 0.99 && hot.b >= 0.99, "blackbody chromaticity follows temperature");
    check(far.angularRadiusRad > 0.0 && far.angularRadiusRad < 1e-6, "geometric angular radius uses asin(R/d)");
    const double theta = std::asin(std::clamp(SOLAR_RADIUS_M / (4.24 * LY), 0.0, 1.0));
    check(near(far.angularRadiusRad, theta, 1e-15), "resolved angular radius matches asin(R/d)");
  }

  // 5. Interstellar cell + local double offsets keep nearby differences exact.
  {
    InterstellarCoord a;
    a.cellX = 268000;  // about 4.24 ly with one-AU cells
    a.cellY = 126000;
    a.cellZ = -63000;
    a.localOffsetM = { 1234.5, 7.25, 0.125 };
    InterstellarCoord b = a;
    b.localOffsetM.x += 1.0;
    const Vec3d rel = interstellarRelativeM(b, a);
    check(near(rel.x, 1.0, 1e-12), "interstellar local offsets keep metre differences");
    check(std::fabs(a.localOffsetM.x) < INTERSTELLAR_CELL_M && std::isfinite(a.localOffsetM.x), "interstellar local offset stays in its cell");
    const InterstellarCoord c = interstellarFromPosition(interstellarBarycentric(a));
    check(c.cellX == a.cellX && vlen(interstellarRelativeM(c, a)) < 32.0,
          "interstellar coordinate keeps its cell and local offset");
  }
}

void testRoadLaneRules() {
  const planet::Chart chart = planet::Chart::of(planet::D3{ 0, 1, 0 });
  auto addStraight = [](road::RoadNetwork& net, int a, int b) {
    const road::V2 p0 = net.nodes[size_t(a)].p, p1 = net.nodes[size_t(b)].p;
    return net.addSegment(a, b, p0 + (p1 - p0) * (1.0 / 3.0), p0 + (p1 - p0) * (2.0 / 3.0), 3.5, 0.10, 1.5, -1);
  };

  // turn classification and mask bits
  check(road::classifyTurn({ 1, 0 }, { 1, 0 }) == road::kTurnStraight, "turn classification: straight");
  check(road::classifyTurn({ 1, 0 }, { 0, 1 }) == road::kTurnLeft, "turn classification: left");
  check(road::classifyTurn({ 1, 0 }, { 0, -1 }) == road::kTurnRight, "turn classification: right");
  check(road::classifyTurn({ 1, 0 }, { -1, 0 }) == road::kTurnUturn, "turn classification: U-turn");

  // T junction: auto masks follow the available arms and keep U-turns off at non-terminal nodes
  road::RoadNetwork t;
  t.chart = chart;
  const int west = t.addNode({ -20, 0 }, 0.0);
  const int mid = t.addNode({ 0, 0 }, 0.0);
  const int east = t.addNode({ 20, 0 }, 0.0);
  const int north = t.addNode({ 0, 20 }, 0.0);
  const int segW = addStraight(t, west, mid);
  const int segE = addStraight(t, mid, east);
  const int segN = addStraight(t, mid, north);
  t.build();
  check(t.segs[size_t(segW)].lanes.size() == 2 && t.segs[size_t(segW)].lanes[0].dir == 1 &&
            t.segs[size_t(segW)].lanes[1].dir == -1 &&
            near(t.segs[size_t(segW)].lanes[0].w, -1.75) && near(t.segs[size_t(segW)].lanes[1].w, 1.75),
        "existing two-lane layout and offsets are preserved");
  check(t.laneTurns(mid, segW, 0) == (road::kTurnLeft | road::kTurnStraight),
        "T junction west approach auto allows left and straight, not U-turn");
  check(t.laneTurns(mid, segE, 1) == (road::kTurnStraight | road::kTurnRight),
        "T junction east approach auto allows straight and right");
  check(t.laneTurns(mid, segN, 1) == (road::kTurnLeft | road::kTurnRight),
        "T junction north approach auto allows left and right");
  check(t.feasibleTurns(mid, segW, 0) == (road::kTurnLeft | road::kTurnStraight | road::kTurnUturn),
        "feasible turns include the available U-turn geometry");

  // explicit lane rules intersect feasible geometry and respect the node U-turn policy
  check(t.setLaneRule(mid, segW, 0, road::kTurnLeft | road::kTurnRight), "explicit lane rule accepted");
  check(t.laneRuleMask(mid, segW, 0) == (road::kTurnLeft | road::kTurnRight), "explicit rule mask stored");
  check(t.laneTurns(mid, segW, 0) == road::kTurnLeft, "explicit rule intersects the feasible turns");
  check(!t.setLaneRule(mid, segW, 1, road::kTurnLeft), "lane rule rejects a lane that leaves the node");
  t.setLaneRule(mid, segW, 0, road::kTurnUturn);
  check(t.laneTurns(mid, segW, 0) == road::kTurnUturn, "explicit U-turn rule works on an auto node");
  t.setNodeUturn(mid, road::kUturnBan);
  check(t.laneTurns(mid, segW, 0) == 0, "Uturn ban filters an explicit U-turn rule");
  t.setNodeUturn(mid, road::kUturnAuto);
  check(t.laneTurns(mid, segW, 0) == road::kTurnUturn, "explicit U-turn returns when the ban is lifted");
  t.clearLaneRule(mid, segW, 0);
  check(t.laneRuleMask(mid, segW, 0) == 0, "clearing a lane rule restores automatic mode");
  t.setNodeUturn(mid, road::kUturnAllow);
  check(t.laneTurns(mid, segW, 0) == (road::kTurnLeft | road::kTurnStraight | road::kTurnUturn),
        "Uturn allow adds U-turn to an automatic lane");
  t.setNodeUturn(mid, road::kUturnBan);
  check(t.laneTurns(mid, segW, 0) == (road::kTurnLeft | road::kTurnStraight),
        "Uturn ban removes U-turn from an automatic lane");
  t.setNodeUturn(mid, road::kUturnAuto);

  // terminal lanes keep the dead-end U-turn under auto, and arrows follow the same masks
  road::RoadNetwork dead;
  dead.chart = chart;
  const int da = dead.addNode({ 0, 0 }, 0.0);
  const int db = dead.addNode({ 20, 0 }, 0.0);
  const int deadSeg = addStraight(dead, da, db);
  dead.build();
  check(dead.feasibleTurns(db, deadSeg, 0) == road::kTurnUturn, "terminal node has only U-turn geometry");
  check(dead.laneTurns(db, deadSeg, 0) == road::kTurnUturn, "terminal lane keeps U-turn under auto");
  dead.setNodeUturn(db, road::kUturnBan);
  check(dead.laneTurns(db, deadSeg, 0) == 0, "terminal lane has no turns when U-turns are banned");
  std::vector<road::GpuSample> bannedArrows;
  dead.appendLaneMarkRecords(bannedArrows);
  int bannedArrowCount = 0;
  for (size_t i = 0; i < bannedArrows.size(); i++)
    if (std::lround(bannedArrows[i].code) == -16) bannedArrowCount++;
  check(bannedArrowCount == 1, "a lane with zero allowed turns emits no arrow");
  dead.setNodeUturn(db, road::kUturnAuto);

  // procedural arrow records: pair layout, owner, placement, direction, mask and width
  std::vector<road::GpuSample> recs;
  t.appendLaneMarkRecords(recs);
  int arrows = 0, filterArrows = 0;
  bool arrowTerminatorsOK = true, arrowOwnersOK = true, foundForward = false, foundBackward = false;
  for (size_t i = 0; i + 1 < recs.size(); i++) {
    if (std::lround(recs[i].code) != -16) continue;
    const road::GpuSample& h = recs[i];
    const road::GpuSample& e = recs[i + 1];
    if (std::lround(e.code) != -17) arrowTerminatorsOK = false;
    arrows++;
    const int owner = int(std::llround(e.w));
    if (owner < 100000 || owner >= 100000 + int(t.segs.size())) arrowOwnersOK = false;
    if (owner == 100000 + segW) {
      filterArrows++;
      if (h.z > 0.5f && std::fabs(h.y - (-1.75f)) < 1e-3f) {
        foundForward = true;
        check(near(h.x, t.segs[size_t(segW)].length - road::kLaneArrowEnd, 1e-3),
              "forward lane arrow sits near the arrival node");
        check(near(h.h, road::kLaneArrowLen * 0.5, 1e-6), "arrow half length recorded");
        check(std::llround(h.w) == (road::kTurnLeft | road::kTurnStraight), "arrow mask matches the lane rule");
        check(near(h.W, 3.5, 1e-6), "arrow lane width is road width over lane count");
      }
      if (h.z < -0.5f && std::fabs(h.y - 1.75f) < 1e-3f) {
        foundBackward = true;
        check(near(h.x, road::kLaneArrowEnd, 1e-3), "backward lane arrow sits near the other end");
        check(std::llround(h.w) == road::kTurnUturn, "terminal lane arrow shows its automatic U-turn");
      }
    }
  }
  check(arrowTerminatorsOK && arrowOwnersOK, "arrow records are valid -16/-17 pairs with segment owners");
  check(arrows == 6, "T junction emits one arrow per incoming lane");
  check(filterArrows == 2 && foundForward && foundBackward, "segment arrows carry their direction and placement");

  road::RoadNetwork shortNet;
  shortNet.chart = chart;
  const int sa = shortNet.addNode({ 0, 0 }, 0.0);
  const int sb = shortNet.addNode({ 6, 0 }, 0.0);
  (void)addStraight(shortNet, sa, sb);
  shortNet.build();
  std::vector<road::GpuSample> shortRecs;
  shortNet.appendLaneMarkRecords(shortRecs);
  bool anyShortArrow = false;
  for (const road::GpuSample& r : shortRecs)
    if (std::lround(r.code) == -16) anyShortArrow = true;
  check(!anyShortArrow, "short segments skip lane arrows");

  // split remaps far-node rules to the new right half while near-node rules stay on the left half
  road::RoadNetwork sp;
  sp.chart = chart;
  const int spa = sp.addNode({ 0, 0 }, 0.0);
  const int spb = sp.addNode({ 20, 0 }, 0.0);
  const int sps = addStraight(sp, spa, spb);
  sp.build();
  check(sp.setLaneRule(spb, sps, 0, road::kTurnUturn), "set far-node lane rule");
  check(sp.setLaneRule(spa, sps, 1, road::kTurnUturn), "set near-node lane rule");
  const int spm = sp.splitSegment(sps, 0.5);
  check(spm >= 0 && sp.segs.size() == 2, "split creates the right half");
  sp.build();
  check(sp.laneRuleMask(spb, sps + 1, 0) == road::kTurnUturn, "split moves the far-node rule to the right half");
  check(sp.laneRuleMask(spa, sps, 1) == road::kTurnUturn, "split keeps the near-node rule on the left half");
  check(sp.laneTurns(spb, sps + 1, 0) == road::kTurnUturn && sp.laneTurns(spa, sps, 1) == road::kTurnUturn,
        "rules remain effective after a split");

  // reversing mirrors lanes and keeps rules because physical travel and the arrival node stay the same
  road::RoadNetwork rv;
  rv.chart = chart;
  const int rva = rv.addNode({ 0, 0 }, 0.0);
  const int rvb = rv.addNode({ 20, 0 }, 0.0);
  const int rvs = addStraight(rv, rva, rvb);
  rv.build();
  check(rv.setLaneRule(rvb, rvs, 0, road::kTurnUturn), "set rule before reverse");
  check(rv.reverseSegment(rvs), "reverse segment succeeds");
  check(rv.laneArrivesAt(rvs, 0, rvb) && rv.laneRuleMask(rvb, rvs, 0) == road::kTurnUturn &&
            rv.laneTurns(rvb, rvs, 0) == road::kTurnUturn,
        "reversing a segment preserves its lane rule");
  check(near(rv.segs[size_t(rvs)].lanes[0].w, 1.75) && rv.segs[size_t(rvs)].lanes[0].dir == -1 &&
            near(rv.segs[size_t(rvs)].lanes[1].w, -1.75) && rv.segs[size_t(rvs)].lanes[1].dir == 1,
        "reversing mirrors lane offsets and directions");

  // delete drops rules on the deleted segment and remaps surviving segments and nodes
  road::RoadNetwork dl;
  dl.chart = chart;
  const int dla = dl.addNode({ 0, 0 }, 0.0);
  const int dlb = dl.addNode({ 20, 0 }, 0.0);
  const int dlc = dl.addNode({ 40, 0 }, 0.0);
  const int dls0 = addStraight(dl, dla, dlb);
  const int dls1 = addStraight(dl, dlb, dlc);
  dl.build();
  check(dl.setLaneRule(dlb, dls0, 0, road::kTurnStraight), "set rule on the segment to be deleted");
  check(dl.setLaneRule(dlb, dls1, 1, road::kTurnUturn), "set rule on the surviving segment near node");
  check(dl.setLaneRule(dlc, dls1, 0, road::kTurnUturn), "set rule on the surviving segment far node");
  dl.build();
  check(dl.laneRules.size() == 3, "all three lane rules are retained");
  check(dl.deleteSegment(dls0), "delete first segment succeeds");
  check(dl.segs.size() == 1 && dl.nodes.size() == 2, "delete cleans up the orphan node");
  check(dl.laneRules.size() == 2, "delete drops the removed segment's rule");
  check(dl.laneRuleMask(0, 0, 1) == road::kTurnUturn && dl.laneRuleMask(1, 0, 0) == road::kTurnUturn,
        "surviving rules are remapped to the new segment and node ids");
  check(dl.laneTurns(0, 0, 1) == road::kTurnUturn && dl.laneTurns(1, 0, 0) == road::kTurnUturn,
        "remapped rules remain effective");

  // changing road type to a layout where the rule's lane no longer arrives at its node prunes the rule
  road::RoadNetwork pr;
  pr.chart = chart;
  const int pra = pr.addNode({ 0, 0 }, 0.0);
  const int prb = pr.addNode({ 20, 0 }, 0.0);
  const int prs = addStraight(pr, pra, prb);
  pr.build();
  check(pr.setLaneRule(pra, prs, 1, road::kTurnUturn), "set rule on a backward lane");
  check(pr.setSegmentType(prs, 1), "change segment to a one-way layout");
  check(pr.laneRules.empty() && pr.laneRuleMask(pra, prs, 1) == 0, "build prunes rules whose lane no longer arrives at the node");

  // layout signature covers node policy, topology and sorted rule entries
  road::RoadNetwork sig = t;
  sig.clearLaneRules();
  sig.setNodeUturn(mid, road::kUturnAuto);
  const uint64_t sigBase = road::laneLayoutSignature(sig);
  sig.setNodeUturn(mid, road::kUturnAllow);
  const uint64_t sigPolicy = road::laneLayoutSignature(sig);
  check(sigPolicy != sigBase, "lane signature includes node U-turn policy");
  sig.setNodeUturn(mid, road::kUturnAuto);
  check(road::laneLayoutSignature(sig) == sigBase, "restoring node U-turn policy restores the signature");
  sig.setLaneRule(mid, segW, 0, road::kTurnLeft);
  const uint64_t sigRule = road::laneLayoutSignature(sig);
  check(sigRule != sigBase, "lane signature includes explicit lane rules");
  sig.clearLaneRule(mid, segW, 0);
  check(road::laneLayoutSignature(sig) == sigBase, "clearing a lane rule restores the signature");
  sig.addNode({ 40, 0 }, 0.0);
  check(road::laneLayoutSignature(sig) != sigBase, "lane signature includes node topology");
  road::RoadNetwork o1 = t, o2 = t;
  o1.clearLaneRules();
  o2.clearLaneRules();
  o1.setLaneRule(mid, segW, 0, road::kTurnLeft);
  o1.setLaneRule(mid, segE, 1, road::kTurnStraight);
  o2.setLaneRule(mid, segE, 1, road::kTurnStraight);
  o2.setLaneRule(mid, segW, 0, road::kTurnLeft);
  check(road::laneLayoutSignature(o1) == road::laneLayoutSignature(o2),
        "lane signature is independent of rule insertion order");
}

void testSolarSystemPhotometry() {
  using namespace sandbox::solar;
  const double t2026 = (2461042.0 - 2451545.0) * DAY;  // 2026-01-01 12:00 TDB
  const double tObs = 0.0;
  SolarSystem sys;

  // Same check asserts heliocentric (x, y, z) and apparent V from Earth at retarded emission time.
  struct PublishedV {
    const char* name;
    double vJ2000;
    double v2026;
  };
  static const PublishedV published[] = {
      { "Mercury", -0.735, -0.602 }, { "Venus", -4.066, -3.911 }, { "Mars", 1.078, 1.142 },
      { "Jupiter", -2.521, -2.671 }, { "Saturn", 0.104, 1.067 }, { "Uranus", 5.950, 5.664 },
      { "Neptune", 7.855, 7.768 },
  };
  for (const horizons_ref::HelioRef& r : horizons_ref::kPlanets) {
    if (std::strcmp(r.name, "Earth") == 0) continue;
    const int bi = bodyIndex(r.name);
    if (bi < 0) { check(false, "photometry reference planet exists in the model"); continue; }
    const Body b = static_cast<Body>(bi);
    for (int epoch = 0; epoch < 2; ++epoch) {
      const double t = epoch == 0 ? tObs : t2026;
      const double* refPos = epoch == 0 ? r.j2000Au : r.y2026Au;
      const BodyState s = sys.state(b, t);
      const Vec3d calc = s.heliocentricM / AU;
      const double posErr = length(calc - Vec3d{ refPos[0], refPos[1], refPos[2] });
      const Photometry p = apparentPhotometryFromEarth(b, t, true);
      double refV = 0.0;
      for (const PublishedV& v : published)
        if (std::strcmp(v.name, r.name) == 0) refV = epoch == 0 ? v.vJ2000 : v.v2026;
      check(posErr < 0.03 && p.valid && std::fabs(p.vMag - refV) < 0.35,
            "planet heliocentric xyz and retarded apparent V match Astronomical Almanac/Horizons reference");
      check(p.secondsEmit < t && p.retardedLightTimeS > 0.0 &&
                std::fabs((t - p.secondsEmit) - p.retardedLightTimeS) < 1.0,
            "planet apparent V uses retarded emission time t_obs - delta/c");
      check(p.phaseAngleRad >= 0.0 && p.phaseAngleRad <= PI &&
                near(p.distanceFactorMag, 5.0 * std::log10(std::max(p.heliocentricDistanceAu, 1e-12) *
                                                           std::max(p.observerDistanceAu, 1e-12)),
                     1e-9),
            "apparent V uses positive phase angle and +5 log10(r * delta) distance scaling");
    }
  }
  for (const PublishedV& v : published) {
    const Body b = static_cast<Body>(bodyIndex(v.name));
    const Photometry geo = apparentPhotometryFromEarth(b, t2026, false);
    const Photometry ret = apparentPhotometryFromEarth(b, t2026, true);
    check(geo.secondsEmit == t2026 && ret.secondsEmit < t2026 && ret.retardedLightTimeS > 0.0,
          "retarded photometry advances target state while geometric photometry stays at observation time");
  }

  // Every individually tracked planet and major moon has its own empirical curve object.
  for (int i = 1; i < BODY_COUNT; ++i) {
    const Body b = static_cast<Body>(i);
    const PhaseCurveParameters pc = phaseCurveParameters(b);
    check(pc.model[0] != 0 && std::isfinite(pc.v10) && pc.geometricAlbedo > 0.0,
          "every tracked ephemeris body has a named empirical/H-G phase curve and albedo");
    if (b != Body::Earth) {
      const Photometry p = apparentPhotometryFromEarth(b, tObs, true);
      check(p.valid && std::isfinite(p.vMag),
            "every tracked ephemeris body has a finite apparent V from Earth");
    }
  }
  check(std::string(phaseCurveParameters(Body::Mercury).model).find("Mallama") != std::string::npos &&
            std::string(phaseCurveParameters(Body::Saturn).model).find("Mallama") != std::string::npos &&
            std::string(phaseCurveParameters(Body::Uranus).model).find("Mallama") != std::string::npos &&
            std::string(phaseCurveParameters(Body::Neptune).model).find("Mallama") != std::string::npos,
        "planets use the Astronomical Almanac Mallama & Hilton empirical phase curves");
  {
    const Body moons[] = { Body::Moon, Body::Phobos, Body::Deimos, Body::Io, Body::Europa, Body::Ganymede,
                           Body::Callisto, Body::Mimas, Body::Enceladus, Body::Tethys, Body::Dione, Body::Rhea,
                           Body::Titan, Body::Iapetus, Body::Miranda, Body::Ariel, Body::Umbriel, Body::Titania,
                           Body::Oberon, Body::Triton, Body::Charon };
    bool distinct = true;
    for (std::size_t i = 0; i < sizeof(moons) / sizeof(moons[0]); ++i) {
      const PhaseCurveParameters a = phaseCurveParameters(moons[i]);
      check(std::string(a.model).find("empirical phase curve") != std::string::npos && std::isfinite(a.v10),
            "major moon carries its own empirical V(1,0) phase curve");
      for (std::size_t j = i + 1; j < sizeof(moons) / sizeof(moons[0]); ++j) {
        const PhaseCurveParameters b = phaseCurveParameters(moons[j]);
        if (std::string(a.model) == std::string(b.model) && a.linearMagPerDeg == b.linearMagPerDeg &&
            a.quadraticMagPerDeg2 == b.quadraticMagPerDeg2 && a.oppositionSurgeMag == b.oppositionSurgeMag)
          distinct = false;
      }
    }
    check(distinct, "major moons have distinct empirical phase-curve parameters, not one generic Lambert curve");
    const double Dkm = 2.0 * elements(Body::Enceladus).radiusM / 1000.0;
    const double expectedV10 = 15.618 - 5.0 * std::log10(Dkm) - 2.5 * std::log10(elements(Body::Enceladus).albedo);
    check(near(phaseCurveParameters(Body::Enceladus).v10, expectedV10, 1e-9),
          "major moon V(1,0) is tied to diameter and geometric albedo");
  }

  // Body-specific effects: Mars longitude/season, Uranus sub-latitudes, Neptune secular drift.
  {
    const Photometry mars0 = apparentPhotometryFromEarth(Body::Mars, 0.0, true);
    const Photometry mars1 = apparentPhotometryFromEarth(Body::Mars, t2026, true);
    check(mars0.valid && mars1.valid && std::fabs(mars0.effectiveLongitudeRad - mars1.effectiveLongitudeRad) > 0.01 &&
              std::fabs(mars0.marsSeasonLdeg - mars1.marsSeasonLdeg) > 1.0,
          "Mars sub-Earth/sub-solar longitude and orbital season Ls change between epochs");
    check(mars0.marsSeasonLdeg >= 0.0 && mars0.marsSeasonLdeg < 360.0 &&
              mars0.subEarthLongitudeRad >= 0.0 && mars0.subEarthLongitudeRad < 2.0 * PI,
          "Mars longitudes and season stay wrapped in physical ranges");
    check(apparentVMagnitudeFromEarth(Body::Mars, 0.0, true) == mars0.vMag,
          "Mars magnitude includes rotation and seasonal correction tables");

    const Photometry ur0 = apparentPhotometryFromEarth(Body::Uranus, 0.0, true);
    const Photometry ur1 = apparentPhotometryFromEarth(Body::Uranus, t2026, true);
    check(ur0.valid && ur1.valid && std::fabs(ur0.subEarthLatitudeRad - ur1.subEarthLatitudeRad) > 0.01 &&
              std::fabs(ur0.subSolarLatitudeRad - ur1.subSolarLatitudeRad) > 0.05,
          "Uranus sub-Earth and sub-solar planetographic latitudes change with its 97.77 degree tilt");
    const Photometry n1985 = apparentPhotometryFromEarth(Body::Neptune, (1985.0 - 2000.0) * YEAR, false);
    const Photometry n2005 = apparentPhotometryFromEarth(Body::Neptune, (2005.0 - 2000.0) * YEAR, false);
    check(n1985.valid && n2005.valid && (n1985.absoluteMagnitudeH == -7.00),
          "Neptune carries the post-2000 secular magnitude baseline in its H-G/phase split");
    const double intrinsic85 = n1985.vMag - n1985.distanceFactorMag;
    const double intrinsic05 = n2005.vMag - n2005.distanceFactorMag;
    check(intrinsic05 < intrinsic85 - 0.02,
          "Neptune brightens secularly between 1985 and 2005 due to long-term cloud activity");
  }

  // Saturn oblate globe, main rings from the NASA fact sheet, |sin B| scaling and ice opposition surge.
  {
    check(near(elements(Body::Saturn).radiusM, 60268000.0, 0.0) &&
              near(elements(Body::Saturn).polarRadiusM, 54364000.0, 0.0),
          "Saturn globe separates 60,268 km equatorial radius from 54,364 km polar radius");
    const auto& zones = saturnRingZones();
    check(zones.size() == 4 && near(zones[0].innerRadiusKm, 74658.0, 0.0) &&
              near(zones[0].outerRadiusKm, 91975.0, 0.0) && near(zones[1].innerRadiusKm, 91975.0, 0.0) &&
              near(zones[1].outerRadiusKm, 117507.0, 0.0) && near(zones[2].innerRadiusKm, 117507.0, 0.0) &&
              near(zones[2].outerRadiusKm, 122340.0, 0.0) && near(zones[3].innerRadiusKm, 122340.0, 0.0) &&
              near(zones[3].outerRadiusKm, 136780.0, 0.0),
          "Saturn ring zones match NASA C, B, Cassini Division and A ring radii");
    check(zones[1].opticalDepthMin <= 0.4 && zones[1].opticalDepthMax >= 2.5,
          "Saturn B ring optical depth covers 0.4-2.5");
    const double alpha = 5.0 * DEG;
    const double openFlux = saturnRingFluxRatio(alpha, 27.0 * DEG);
    const double edgeOnFlux = saturnRingFluxRatio(alpha, 1.0 * DEG);
    check(saturnRingFluxRatio(alpha, 0.0) == 0.0 && openFlux > edgeOnFlux && edgeOnFlux > 0.0 &&
              near(saturnRingFluxRatio(alpha, -27.0 * DEG), openFlux, 1e-12),
          "Saturn ring contrast scales with |sin B| and vanishes at ring-plane crossing");
    const double crossingDim = 2.5 * std::log10(1.0 + openFlux);
    check(crossingDim > 0.5, "Saturn dims noticeably when rings are edge-on");
    check(saturnIceOppositionSurge(0.0) > saturnIceOppositionSurge(5.0 * DEG) &&
              saturnRingFluxRatio(0.0, 27.0 * DEG) > saturnRingFluxRatio(5.0 * DEG, 27.0 * DEG),
          "Saturn icy ring particles show opposition surge near alpha = 0");
    const Photometry sat0 = apparentPhotometryFromEarth(Body::Saturn, 0.0, true);
    const Photometry sat1 = apparentPhotometryFromEarth(Body::Saturn, t2026, true);
    for (const Photometry* sp : { &sat0, &sat1 }) {
      const Photometry& s = *sp;
      check(s.valid && s.ringFluxRatio > 0.0 && s.ringBoostMag > 0.0 && s.globeVMag > 0.0 &&
                near(s.ringBoostMag, 2.5 * std::log10(1.0 + s.ringFluxRatio), 1e-12),
            "Saturn apparent V separates oblate globe brightness from positive ring brightening");
      check(near(s.ringOpenness, std::fabs(std::sin(s.ringTiltRad)), 1e-12), "Saturn ring openness is |sin B|");
    }
    check(sat0.ringOpenness > 0.25 && sat1.ringOpenness < 0.05 && sat0.ringFluxRatio > 4.0 * sat1.ringFluxRatio,
          "Saturn dims strongly toward the 2025-2026 ring-plane crossing because ring flux scales with |sin B|");
  }

  // Shared two-parameter (H, G) law for statistically sampled belt populations, with taxonomy-derived p_V/H.
  {
    check(near(absoluteMagnitudeHFromDiameter(1000.0, 0.1),
               15.618 - 5.0 * std::log10(1000.0) - 2.5 * std::log10(0.1), 1e-12),
          "H is derived from diameter and p_V with the exact required equation");
    check(near(hgPhaseFunctionMag(0.0, 0.15), 0.0, 1e-12) &&
              hgPhaseFunctionMag(90.0 * DEG, 0.15) > 0.0 &&
              hgPhaseFunctionMag(90.0 * DEG, 0.15) != hgPhaseFunctionMag(90.0 * DEG, 0.30),
          "H,G phase function is zero at opposition, dims with phase angle and respects slope G");
    check(near(hgApparentVMag(10.0, 0.15, 2.0, 2.0, 30.0 * DEG) -
                   hgApparentVMag(10.0, 0.15, 1.0, 1.0, 30.0 * DEG),
               5.0 * std::log10(4.0), 1e-12),
          "H,G apparent V uses +5 log10(r * delta); flipping distance scaling fails immediately");
    bool anyC = false, anyS = false, anyM = false, anyIcy = false;
    for (int pi = 0; pi < BELT_POPULATION_COUNT; ++pi) {
      const BeltPopulation pop = static_cast<BeltPopulation>(pi);
      for (int j = 0; j < 24; ++j) {
        const BeltBodySample s = sampleBeltBody(pop, static_cast<std::uint64_t>(j), 0.0);
        const double Dkm = 2.0 * s.radiusM / 1000.0;
        check(near(s.absoluteMagnitudeH, absoluteMagnitudeHFromDiameter(Dkm, s.albedo), 1e-12) &&
                  s.slopeG == 0.15,
              "sampled belt rock derives H once from D_km and p_V with default G = 0.15");
        const int tax = static_cast<int>(s.taxonomy);
        bool rangeOk = false;
        if (tax == 0) { rangeOk = s.albedo >= 0.03 && s.albedo <= 0.12; anyC = true; }
        if (tax == 1) { rangeOk = s.albedo >= 0.12 && s.albedo <= 0.30; anyS = true; }
        if (tax == 2) { rangeOk = s.albedo >= 0.10 && s.albedo <= 0.28; anyM = true; }
        if (tax == 3) { rangeOk = s.albedo >= 0.05 && s.albedo <= 0.60; anyIcy = true; }
        check(rangeOk, "belt taxonomy C/S/M/IcyTNO draws geometric albedo from its group range");
        const bool tnoPop = pi >= static_cast<int>(BeltPopulation::KuiperCold);
        if (tnoPop) check(s.taxonomy == TaxonomyClass::IcyTNO, "Kuiper/trans-Neptunian populations are icy TNOs");
        const BeltPhotometry bp = beltBodyPhotometry(s, sys.state(Body::Earth, 0.0).heliocentricM, 0.0, true);
        check(bp.valid && bp.secondsEmit < 0.0 && bp.phaseAngleRad >= 0.0 && bp.phaseAngleRad <= PI &&
                  near(bp.vMag, hgApparentVMag(s.absoluteMagnitudeH, s.slopeG, bp.heliocentricDistanceAu,
                                                bp.observerDistanceAu, bp.phaseAngleRad),
                       1e-9),
              "sampled belt body apparent V uses the shared H,G law with retarded emission time");
      }
    }
    check(anyC && anyS && anyM && anyIcy, "belt samples include C, S, M and icy TNO taxonomic classes");
    const BeltBodySample main = sampleBeltBody(BeltPopulation::MainMiddle, 7, 0.0);
    const BeltPhotometry bpMain = beltBodyPhotometry(main, sys.state(Body::Earth, 0.0).heliocentricM, 0.0, true);
    check(bpMain.valid && bpMain.observerDistanceAu > 0.5 && bpMain.observerDistanceAu < 5.0,
          "main-belt sample lies at a realistic Earth distance");
    const BeltSkyGlow glow = beltSkyGlow(sys.state(Body::Earth, 0.0).heliocentricM, 0.0);
    check(glow.totalFlux > 0.0 && glow.mainBeltFlux > 0.0 && glow.kuiperFlux > 0.0 &&
              std::isfinite(glow.surfaceBrightnessMagArcsec2),
          "unresolved asteroid and Kuiper populations accumulate integrated flux into one sky glow");
    check(glow.surfaceBrightnessMagArcsec2 > 18.0 && glow.surfaceBrightnessMagArcsec2 < 45.0 &&
              glow.shaderIntensity > 0.0 && glow.shaderIntensity < 0.1,
          "integrated belt glow is faint diffuse surface brightness, not millions of bright stars");
    const BeltSkyGlow glow2 = beltSkyGlow(sys.state(Body::Earth, 0.0).heliocentricM, 0.0);
    check(near(glow.totalFlux, glow2.totalFlux, 1e-12) &&
              near(glow.surfaceBrightnessMagArcsec2, glow2.surfaceBrightnessMagArcsec2, 1e-12),
          "belt sky glow integration is deterministic");
  }
}

void testEnso() {
  using namespace sandbox;

  // ---- Basin eligibility gate ----------------------------------------------------------------
  {
    const EnsoEligibility airless = ensoEligibility(0.80, 0.0, EnsoEarthOmegaRotRadPerS);
    check(airless.has_ocean && !airless.has_air && airless.fast_rot && !airless.enso_on,
          "ENSO gate rejects an airless ocean world (P_surf < 0.1 bar)");
    const EnsoEligibility dry = ensoEligibility(0.19, 101325.0, EnsoEarthOmegaRotRadPerS);
    check(!dry.has_ocean && dry.has_air && dry.fast_rot && !dry.enso_on,
          "ENSO gate rejects a basin with f_ocean_eq below 0.20");
    const EnsoEligibility locked = ensoEligibility(0.80, 101325.0, 1.999e-5);
    check(locked.has_ocean && locked.has_air && !locked.fast_rot && !locked.enso_on,
          "ENSO gate rejects a tidally locked ultra-slow rotator");
    const EnsoEligibility edge = ensoEligibility(0.20, 1.0e4, 2.0e-5);
    check(edge.has_ocean && edge.has_air && edge.fast_rot && edge.enso_on,
          "ENSO gate accepts exactly f_ocean_eq=0.20, P_surf=1e4 Pa and |omega_rot|=2e-5 rad/s");
    const EnsoEligibility nanGate = ensoEligibility(std::numeric_limits<double>::quiet_NaN(), -1.0,
                                                    std::numeric_limits<double>::quiet_NaN());
    check(!nanGate.enso_on, "ENSO gate treats non-finite or negative basin inputs as ineligible");

    EnsoParams offParams;
    offParams.f_ocean_eq = 0.10;
    EnsoModel offModel(offParams, 42);
    EnsoState offState = offModel.makeState();
    offState.T_E = 2.5;
    offState.h_W = 40.0;
    offState.xi_wind = 1.0e-8;
    offModel.step(offState, 120.0 * 86400.0, 1.0);
    check(!offModel.active() && offState.T_E == 0.0 && offState.h_W == 0.0 && offState.h_norm == 0.0 &&
              offState.xi_wind == 0.0 && offState.phase == EnsoPhase::Neutral,
          "ineligible basin clamps T_E, h_W and xi_wind to zero and stays Neutral");
  }

  // ---- Reference oscillator, seasonal lock, clamps and regimes --------------------------------
  {
    EnsoParams p;
    EnsoModel earth(p, 7);
    check(earth.active() && near(earth.H_therm(), 150.0),
          "Earth-like defaults pass the basin gate and keep H_therm at 150 physical metres");
    check(near(earth.bjerknesRate(p.phi_peak), p.R_0 * (1.0 + p.c_s), 1e-20) &&
              near(earth.bjerknesRate(p.phi_peak + seasons::PI), p.R_0 * (1.0 - p.c_s), 1e-20) &&
              earth.bjerknesRate(p.phi_peak) > earth.bjerknesRate(p.phi_peak + 0.5 * seasons::PI),
          "Bjerknes growth peaks at phi_peak (late boreal autumn/winter) and is seasonally modulated");
    EnsoParams shallow = p;
    shallow.H_therm = 10.0;
    EnsoParams deep = p;
    deep.H_therm = 1000.0;
    EnsoModel shallowModel(shallow, 1), deepModel(deep, 1);
    check(near(shallowModel.H_therm(), 50.0) && near(deepModel.H_therm(), 300.0),
          "H_therm is clamped to [50, 300] m");
    EnsoParams big = p;
    big.H_therm = 300.0;
    EnsoModel clampModel(big, 2);
    EnsoState clamped = clampModel.makeState();
    clamped.T_E = 12.0;
    clamped.h_W = 500.0;
    clampModel.step(clamped, 0.0, 0.0);
    check(near(clamped.T_E, 5.0, 1e-12) && clamped.h_W <= 150.0 + 1e-12 && clamped.h_W >= -150.0 - 1e-12 &&
              near(clamped.h_norm, clamped.h_W / 300.0, 1e-15) && std::fabs(clamped.h_norm) <= 0.5 + 1e-12,
          "T_E clamps to +/-5 K, h_W clamps to +/-0.5 H_therm and h_norm = h_W/H_therm");
    clampModel.step(clamped, 86400.0, 0.0);
    check(std::isfinite(clamped.T_E) && std::fabs(clamped.T_E) <= 5.0 + 1e-12 &&
              std::fabs(clamped.h_W) <= 150.0 + 1e-12 && std::fabs(clamped.h_norm) <= 0.5 + 1e-12,
          "a stepped oscillator stays inside the T_E and h_W safety clamps");
    check(ensoPhaseForT(0.5) == EnsoPhase::ElNino && ensoPhaseForT(-0.5) == EnsoPhase::LaNina &&
              ensoPhaseForT(0.499) == EnsoPhase::Neutral && ensoPhaseForT(-0.499) == EnsoPhase::Neutral,
          "regime thresholds: +0.5 K El Nino, -0.5 K La Nina, open interval Neutral");
    EnsoState neutralState = clampModel.makeState();
    clampModel.step(neutralState, 86400.0, 0.0);
    check(neutralState.phase == EnsoPhase::Neutral && neutralState.T_E == 0.0 && neutralState.h_W == 0.0,
          "zero initial anomaly remains Neutral and finite");
  }

  // ---- Seeded Ornstein-Uhlenbeck wind forcing ------------------------------------------------
  {
    EnsoParams p;
    EnsoModel a(p, 12345), b(p, 12345), c(p, 12346);
    EnsoState sa = a.makeState(), sb = b.makeState(), sc = c.makeState();
    for (int day = 0; day < 60; day++) {
      a.step(sa, 86400.0, 0.0);
      b.step(sb, 86400.0, 0.0);
      c.step(sc, 86400.0, 0.0);
    }
    check(near(sa.xi_wind, sb.xi_wind, 0.0) && near(sa.T_E, sb.T_E, 0.0) && near(sa.h_W, sb.h_W, 0.0),
          "same world seed gives the same OU wind forcing and oscillator trajectory");
    check(sa.xi_wind != sc.xi_wind || sa.T_E != sc.T_E || sa.h_W != sc.h_W,
          "a different world seed gives an independent stochastic trajectory");
    check(std::isfinite(sa.xi_wind) && std::fabs(sa.xi_wind) > 0.0,
          "stochastic wind forcing is non-zero and finite");

    EnsoParams decay = p;
    decay.sigma_wind = 0.0;
    decay.tau_wind = 2.0e6;
    EnsoModel decayModel(decay, 1);
    EnsoState ds = decayModel.makeState();
    ds.xi_wind = 1.0e-8;
    decayModel.step(ds, 4.0e6, 0.0);
    check(near(ds.xi_wind, 1.0e-8 * std::exp(-2.0), 1e-18),
          "OU wind decays as exp(-dt/tau_wind) without noise over large dt");
    EnsoParams noTau = p;
    noTau.tau_wind = 0.0;
    EnsoModel noTauModel(noTau, 5);
    EnsoState ns = noTauModel.makeState();
    noTauModel.step(ns, 30.0 * 86400.0, 0.0);
    check(std::isfinite(ns.xi_wind) && std::isfinite(ns.T_E) && std::fabs(ns.T_E) <= 5.0,
          "tau_wind is clamped to at least 1 s and does not divide by zero");
  }

  // ---- Irregular 2-7 yr cycles with both phases ----------------------------------------------
  {
    EnsoParams p;
    EnsoModel model(p, 2026);
    EnsoState state = model.makeState();
    const double dt = 5.0 * 86400.0;
    const int steps = int(140.0 * 365.25 * 86400.0 / dt);
    std::vector<double> series;
    series.reserve(size_t(steps));
    double minT = 0.0, maxT = 0.0;
    bool boundsOk = true, phaseOk = true;
    for (int k = 0; k < steps; k++) {
      model.step(state, dt, 0.0);
      series.push_back(state.T_E);
      minT = std::min(minT, state.T_E);
      maxT = std::max(maxT, state.T_E);
      if (!std::isfinite(state.T_E) || !std::isfinite(state.h_W) || std::fabs(state.T_E) > p.T_E_max + 1e-12 ||
          std::fabs(state.h_W) > 0.5 * 150.0 + 1e-12 || state.phase != ensoPhaseForT(state.T_E))
        boundsOk = false;
      if (state.phase != ensoPhaseForT(state.T_E)) phaseOk = false;
    }
    // 9-sample (~45 day) running mean removes wind-burst chatter; onset uses a 0.3 K hysteresis.
    std::vector<double> smooth(series.size(), 0.0);
    for (size_t i = 0; i < series.size(); i++) {
      const size_t a = i >= 4 ? i - 4 : 0, b = std::min(series.size(), i + 5);
      double sum = 0.0;
      for (size_t j = a; j < b; j++) sum += series[j];
      smooth[i] = sum / double(b - a);
    }
    int regime = 0;  // 0 neutral/free, 1 El Nino, -1 La Nina
    std::vector<double> ninoOnsets, ninaOnsets;
    for (size_t i = 0; i < smooth.size(); i++) {
      const double tYears = double(i) * dt / EnsoEarthYearSeconds;
      if (regime == 0) {
        if (smooth[i] >= 0.5) { ninoOnsets.push_back(tYears); regime = 1; }
        else if (smooth[i] <= -0.5) { ninaOnsets.push_back(tYears); regime = -1; }
      } else if (regime == 1 && smooth[i] <= 0.3) regime = 0;
      else if (regime == -1 && smooth[i] >= -0.3) regime = 0;
    }
    check(boundsOk && phaseOk && minT < -0.5 && maxT > 0.5,
          "multi-decade ENSO run stays bounded/finite, reaches both El Nino and La Nina and labels regimes");
    check(ninoOnsets.size() >= 4 && ninaOnsets.size() >= 4,
          "both El Nino and La Nina recur repeatedly over a 140 yr run");
    std::vector<double> gaps;
    for (const std::vector<double>* v : { &ninoOnsets, &ninaOnsets }) {
      for (size_t i = 1; i < v->size(); i++) {
        const double gap = (*v)[i] - (*v)[i - 1];
        if (gap > 0.5) gaps.push_back(gap);
      }
    }
    int in2to7 = 0;
    double gapMin = 1e9, gapMax = 0.0, gapSum = 0.0;
    for (double g : gaps) {
      if (g >= 2.0 && g <= 7.0) in2to7++;
      gapMin = std::min(gapMin, g);
      gapMax = std::max(gapMax, g);
      gapSum += g;
    }
    const double meanGap = gaps.empty() ? 0.0 : gapSum / double(gaps.size());
    double variance = 0.0;
    for (double g : gaps) variance += (g - meanGap) * (g - meanGap);
    const double cv = gaps.empty() || meanGap <= 0.0 ? 0.0 : std::sqrt(variance / double(gaps.size())) / meanGap;
    check(gaps.size() >= 6 && in2to7 >= 3 && gapMax - gapMin > 1.0 && cv > 0.20,
          "return intervals are irregular and include 2-7 yr cycles");
    check(meanGap >= 1.5 && meanGap <= 8.0,
          "mean return interval lies in the 2-7 yr ENSO band (with short failed onsets averaged in)");
  }

  // ---- Dipole and rainfall multiplier ---------------------------------------------------------
  {
    EnsoParams p;
    EnsoModel model(p, 1);
    const double lat0 = 0.0;
    const double eastLon = (p.basinLonDeg + 90.0) * seasons::DEG;
    const double westLon = (p.basinLonDeg - 90.0) * seasons::DEG;
    const double dEast = model.dipole(lat0, eastLon);
    const double dWest = model.dipole(lat0, westLon);
    check(near(dEast, 1.0, 1e-9) && near(dWest, -1.0, 1e-9),
          "D_enso is +1 on the warmed eastern equatorial basin and -1 on the cooled western side");
    bool dipoleBounds = true, teleSign = true;
    for (int i = 0; i <= 30; i++) {
      for (int j = 0; j <= 72; j++) {
        const double lat = -0.5 * seasons::PI + seasons::PI * double(i) / 30.0;
        const double lon = 2.0 * seasons::PI * double(j) / 72.0;
        const double d = model.dipole(lat, lon);
        if (!std::isfinite(d) || d < -1.0 - 1e-12 || d > 1.0 + 1e-12) dipoleBounds = false;
      }
    }
    const double midLat = 0.75;
    check(model.dipole(midLat, eastLon) > 0.0 && model.dipole(-midLat, eastLon) > 0.0 &&
              model.dipole(midLat, westLon) < 0.0 && model.dipole(-midLat, westLon) < 0.0,
          "teleconnection bands retain wet sign on the warmed side and drought sign on the cooled side");
    check(dipoleBounds && teleSign, "D_enso stays within [-1, +1] over all latitudes and longitudes");
    check(near(model.rainMultiplier(2.0, 1.0), 1.0 + p.k_rain * 2.0, 1e-15) &&
              near(model.rainMultiplier(-2.0, 1.0), 1.0 - p.k_rain * 2.0, 1e-15) &&
              near(model.rainMultiplier(20.0, 1.0), 2.5, 0.0) &&
              near(model.rainMultiplier(20.0, -1.0), 0.15, 0.0),
          "rain_mult = clamp(1 + k_rain D_enso T_E, 0.15, 2.5)");
    EnsoState warm = model.makeState();
    warm.T_E = 2.0;
    check(model.localRainMultiplier(warm, lat0, eastLon) > 1.0 &&
              model.localRainMultiplier(warm, lat0, westLon) < 1.0,
          "warm eastern side gives wet multiplier and western side dry multiplier");
    EnsoState cold = model.makeState();
    cold.T_E = -2.0;
    EnsoModel flipped(p, 1);
    check(flipped.localRainMultiplier(cold, lat0, eastLon) < 1.0 &&
              flipped.localRainMultiplier(cold, lat0, westLon) > 1.0,
          "La Nina flips the rainfall dipole");
  }

  // ---- Section 6: wet infiltration and perched water, dry lower infiltration -----------------
  {
    EnsoParams p;
    EnsoModel model(p, 1);
    const double baseRain = 3.0e-6;   // m/s, below K_sat; dry rainfall falls below slope drainage
    const double ksat = 2.0e-5;
    const double wetMult = model.rainMultiplier(2.0, 1.0);
    const double dryMult = model.rainMultiplier(2.0, -1.0);
    const double iWet = infiltrationRateMps(ensoRainRateMps(baseRain, wetMult), ksat);
    const double iNeutral = infiltrationRateMps(ensoRainRateMps(baseRain, 1.0), ksat);
    const double iDry = infiltrationRateMps(ensoRainRateMps(baseRain, dryMult), ksat);
    check(iWet > iNeutral && iNeutral > iDry, "wet anomaly raises I_infil and dry anomaly lowers it");
    // Gentle slope and low K_sat sin(beta) so infiltration raises perched water above drainage.
    const double wetH = perchedWaterStep(0.0, 5.0, 0.1, ensoRainRateMps(baseRain, wetMult), ksat, 0.25, 1000.0);
    const double neutralH = perchedWaterStep(0.0, 5.0, 0.1, ensoRainRateMps(baseRain, 1.0), ksat, 0.25, 1000.0);
    const double dryH = perchedWaterStep(0.0, 5.0, 0.1, ensoRainRateMps(baseRain, dryMult), ksat, 0.25, 1000.0);
    check(wetH > neutralH && neutralH > dryH && wetH <= 5.0 && dryH >= 0.0,
          "wet anomaly raises Section 6 perched water h_w above neutral and dry drainage");
    // Direct salinity/deficit check for the low-rainfall branch: wet rain can detach from zero.
    const double startH = 0.25;
    const double wetNext = perchedWaterStep(startH, 5.0, 0.1, ensoRainRateMps(baseRain, wetMult), ksat, 0.25, 1000.0);
    const double dryNext = perchedWaterStep(startH, 5.0, 0.1, ensoRainRateMps(baseRain, dryMult), ksat, 0.25, 1000.0);
    check(wetNext > startH && dryNext < startH, "wet anomaly fills perched water while dry anomaly drains it");
  }

  // ---- Section 7: wet anomaly keeps shallow layers saturated (S_r >= 0.95) -------------------
  {
    EnsoParams p;
    EnsoModel model(p, 1);
    LiquefactionInput input;
    input.depthM = 5.0;
    input.layerThicknessM = 10.0;
    input.waterHeightM = 0.0;
    input.degreeOfSaturation = 0.20;
    input.relativeDensity = 0.40;
    input.finesFraction = 0.05;
    input.drainagePathM = 10.0;
    const double wetSat = ensoDegreeOfSaturation(input.degreeOfSaturation, 2.0, model.dipole(0.0, (p.basinLonDeg + 90.0) * seasons::DEG));
    const double drySat = ensoDegreeOfSaturation(input.degreeOfSaturation, -2.0, model.dipole(0.0, (p.basinLonDeg + 90.0) * seasons::DEG));
    check(wetSat >= 0.95 && drySat == 0.20, "wet anomaly floors S_r at 0.95; dry anomaly leaves base saturation");
    LiquefactionInput wetInput = input;
    wetInput.degreeOfSaturation = wetSat;
    LiquefactionInput dryInput = input;
    dryInput.degreeOfSaturation = drySat;
    const LiquefactionEligibility wetGate = liquefactionEligibility(wetInput, EnsoEarthRadiusM);
    const LiquefactionEligibility dryGate = liquefactionEligibility(dryInput, EnsoEarthRadiusM);
    check(wetGate.saturated && wetGate.eligible, "wet ENSO anomaly makes shallow loose sand eligible for liquefaction");
    check(!dryGate.saturated && !dryGate.eligible && dryGate.gate == LiquefactionGate::NotSaturated,
          "dry ENSO anomaly does not satisfy the Section 7 saturation gate");
  }

  // ---- Section 8: cover-collapse sinkhole density, pore pressure, cavity drainage -------------
  {
    EnsoParams p;
    EnsoModel model(p, 1);
    SinkholeParams sp;
    SinkholeCoverState wet = makeSinkholeCoverState(sp), neutral = makeSinkholeCoverState(sp), dry = makeSinkholeCoverState(sp);
    const double baseRain = 2.0e-6;  // m/s
    const double lat0 = 0.0;
    const double eastLon = (p.basinLonDeg + 90.0) * seasons::DEG;
    const double dWarm = model.dipole(lat0, eastLon);
    ensoStepSinkhole(wet, 5.0 * 86400.0, baseRain, 2.0, dWarm, p, sp);
    ensoStepSinkhole(neutral, 5.0 * 86400.0, baseRain, 0.0, dWarm, p, sp);
    ensoStepSinkhole(dry, 5.0 * 86400.0, baseRain, 2.0, -dWarm, p, sp);  // D*T < 0
    check(wet.h_cav > neutral.h_cav && neutral.h_cav > dry.h_cav,
          "wet anomaly raises cavity standing water h_cav; dry anomaly lowers it");
    check(wet.rho_cap > neutral.rho_cap && wet.P_f > neutral.P_f &&
              wet.p_buoy > neutral.p_buoy && dry.rho_cap < neutral.rho_cap,
          "wet anomaly increases rho_cap, P_f and buoyant support in Section 8 cover");
    check(near(wet.p_buoy, sp.waterDensityKgM3 * sp.gravityMps2 * wet.h_cav, 1e-9) &&
              wet.h_cav <= sp.cavityHeightM + 1e-12 && wet.saturation >= 0.0 && wet.saturation <= 1.0,
          "p_buoy = rho_w g h_cav and tank/cavity bounds hold");
    check(wet.rho_cap >= sp.coverDryDensityKgM3 && wet.rho_cap <= sp.coverSaturatedDensityKgM3 &&
              wet.P_f <= sp.waterDensityKgM3 * sp.gravityMps2 * sp.coverThicknessM + 1e-9,
          "cover density and pore pressure stay within dry/saturated bounds");

    // Dry anomaly with no rain drains cavity water toward zero and removes buoyant roof support.
    SinkholeCoverState drained = wet;
    stepSinkholeCover(drained, 90.0 * 86400.0, 0.0, model.rainMultiplier(-2.0, dWarm), sp);
    check(drained.h_cav < 0.01 * wet.h_cav && drained.p_buoy < 0.01 * wet.p_buoy &&
              drained.rho_cap < wet.rho_cap && drained.P_f < wet.P_f,
          "dry anomaly drains h_cav toward 0, removing p_buoy support and lowering cover density/pore pressure");
    SinkholeCoverState extreme = makeSinkholeCoverState(sp);
    stepSinkholeCover(extreme, 20.0 * 365.0 * 86400.0, 1.0e-4, 2.5, sp);
    check(std::isfinite(extreme.h_cav) && extreme.h_cav <= sp.cavityHeightM + 1e-12 &&
              std::isfinite(extreme.p_buoy) && std::isfinite(extreme.P_f),
          "sinkhole sub-stepping stays finite and clamped under extreme rain and fast-forward");
  }

  // ---- Time-warp and radius invariance --------------------------------------------------------
  {
    EnsoParams p;
    const double phi0 = 0.70;
    EnsoModel bigModel(p, 17), dailyModel(p, 17);
    EnsoState bigState = bigModel.makeState(), dailyState = dailyModel.makeState();
    const double oneYear = 365.0 * 86400.0;
    bigModel.step(bigState, oneYear, phi0);
    for (int d = 0; d < 365; d++)
      dailyModel.step(dailyState, 86400.0, d == 0 ? phi0 : dailyState.phi_season);
    check(near(bigState.T_E, dailyState.T_E, 1e-10) && near(bigState.h_W, dailyState.h_W, 1e-10) &&
              near(bigState.xi_wind, dailyState.xi_wind, 1e-18) && near(bigState.h_norm, dailyState.h_norm, 1e-12),
          "one large fast-forward step matches daily sub-steps (internal dt <= 86400 s)");

    EnsoParams stiff = p;
    stiff.e_nl = 1.0e-3;  // very stiff cubic term; sub-stepping must keep it finite and bounded
    EnsoModel stiffModel(stiff, 99);
    EnsoState huge = stiffModel.makeState();
    huge.T_E = stiff.T_E_max;
    huge.h_W = -0.5 * stiff.H_therm;
    stiffModel.step(huge, 25.0 * 365.0 * 86400.0, 2.0);
    check(std::isfinite(huge.T_E) && std::isfinite(huge.h_W) && std::isfinite(huge.xi_wind) &&
              std::fabs(huge.T_E) <= stiff.T_E_max + 1e-12 &&
              std::fabs(huge.h_W) <= 0.5 * 150.0 + 1e-12,
          "cubic nonlinear damping cannot overshoot or produce NaN during orbital fast-forward");

    EnsoModel m120(p, 77, 120000.0), m600(p, 77, 600000.0), mEarth(p, 77, 6371000.0);
    EnsoState s120 = m120.makeState(), s600 = m600.makeState(), sEarth = mEarth.makeState();
    const double twoYears = 2.0 * 365.0 * 86400.0;
    m120.step(s120, twoYears, 0.3);
    m600.step(s600, twoYears, 0.3);
    mEarth.step(sEarth, twoYears, 0.3);
    check(near(s120.T_E, s600.T_E, 0.0) && near(s600.T_E, sEarth.T_E, 0.0) &&
              near(s120.h_W, sEarth.h_W, 0.0) && near(s120.h_norm, sEarth.h_norm, 0.0) &&
              near(m120.H_therm(), 150.0) && near(m600.H_therm(), 150.0) && near(mEarth.H_therm(), 150.0),
          "ENSO phase/amplitude and H_therm (physical metres) are identical for s120, s600 and Earth radii");
  }
}

int main() {
  testMaterials();
  testAdapterPlanet();
  testWorldRadius();
  testSeasons();
  testAdapterMoon();
  testRecordsAcrossChartChange();
  testRaycastGround();
  testRaycastNormalAndAdjacent();
  testHarvestGround();
  testPlaceAndHarvest();
  testInventoryStacks();
  testHotbarSelection();
  testRecipes();
  testCraftingKnappingAndClay();
  testPitKilnAndSmelting();
  testBulkStore();
  testLogStore();
  testTreeCutSegments();
  testStrataDeterminism();
  testOreHostRules();
  testRadiusInvariance();
  testDensityAndNodeSearch();
  testSandboxHud();
  testExcavationStore();
  testGeologyTerrainBridge();
  testDeepStrataRubble();
  testDeepStrataOreDrops();
  testRubbleBridgeEdits();
  testRubbleVolumeRoundTrip();
  testBrushDigRecords();
  testTunnelMaterials();
  testTunnelDriftStep();
  testTunnelWideningAndSupport();
  testTunnelPortalMask();
  testTunnelCollision();
  testTunnelSaveFile();
  testSandboxSaveFile();
  testTunnelMesh();
  testCaveGeneratorDescriptors();
  testCaveStreamCache();
  testCaveWallShapeAndOres();
  testCaveChamberCaveIns();
  testCaveWaterPools();
  testCaveMouthPortals();
  testPowerGridSeriesParallel();
  testPowerGridLongWire();
  testPowerGridTransformer();
  testPowerGridTrips();
  testPowerGridRadiusScaling();
  testPowerGridSwitchesAndCache();
  testPowerGridTopologyAndCache();
  testPowerGridSaveFile();
  testMaterialPhysics();
  testSandFlowPhysics();
  testWaterFlowPhysics();
  testLavaPhysics();
  testPowerGridTemperature();
  testPowerGridWireThermal();
  testPowerGridGeneratorLoop();
  testEphemeris();
  testFaultBrittleFailure();
  testSubductionPhysics();
  testEarthquakeCycle();
  testRateStateFriction();
  testTectonicsRadiusInvariance();
  testTectonicRegion();
  testPlateTectonics();
  testPlateEvolution();
  testVolcanoes();
  testVortexRings();
  testLandslides();
  testLiquefaction();
  testEarthScalePlanet();
  testSwimming();
  testRoadLaneRules();
  testStarSystemsAndVacuum();
  testSolarSystemPhotometry();
  testEnso();
  std::printf("sandbox tests: %d checks, %d failures\n", checks, failures);
  return failures == 0 ? 0 : 1;
}
