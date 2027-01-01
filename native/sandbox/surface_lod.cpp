#include "surface_lod.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace sandbox {
namespace {

constexpr double Pi = 3.14159265358979323846;

double finiteOr(double v, double fallback) { return std::isfinite(v) ? v : fallback; }
double positiveOr(double v, double fallback) { return std::isfinite(v) && v > 0.0 ? v : fallback; }
double clamp01(double v) { return std::isfinite(v) ? std::clamp(v, 0.0, 1.0) : 0.0; }

double angularDistance(const Vec3d& a, const Vec3d& b) {
  return std::acos(std::clamp(dot3(normalize3(a), normalize3(b)), -1.0, 1.0));
}

Vec3d tileBoundaryDirection(const SurfaceTileKey& key, double fu, double fv) {
  const double n = std::ldexp(1.0, std::clamp(key.level, 0, 24));
  const double u = -1.0 + 2.0 * (static_cast<double>(key.x) + fu) / n;
  const double v = -1.0 + 2.0 * (static_cast<double>(key.y) + fv) / n;
  return cubeFaceDirection(key.face, u, v);
}

bool tileVisible(const SurfaceTileKey& key, const Vec3d& centerDir, const Vec3d& cameraPosM, double radiusM,
                 const Vec3d& forwardDir, const CameraLodSettings& settings, double& distanceOut) {
  const Vec3d centerPoint = centerDir * radiusM;
  const double distance = length3(centerPoint - cameraPosM);
  distanceOut = distance;
  const double angularRadius = tileAngularRadiusRad(key);
  const double slack = angularRadius + std::max(0.0, settings.horizonSlackRad);
  if (cullByHorizon(cameraPosM, radiusM, centerDir, slack)) return false;
  if (!settings.useViewCone) return true;
  const Vec3d toTile = centerPoint - cameraPosM;
  const double len = length3(toTile);
  if (!(len > 1e-9)) return true;
  const double fovY = std::clamp(finiteOr(settings.verticalFovRad, 1.0), 0.1, Pi - 0.1);
  const double aspect = std::clamp(finiteOr(settings.aspect, 1.7777777777777777), 0.1, 10.0);
  const double halfX = std::atan(std::tan(0.5 * fovY) * aspect);
  // Apparent radius from the camera, not surface angular radius, so low-orbit tiles near the limb stay visible.
  const double apparentRadius = std::atan2(0.75 * tileSizeM(key, radiusM), std::max(distance, 1e-6));
  const double halfCone = std::max(0.5 * fovY, halfX) + apparentRadius;
  const double cosAngle = dot3(toTile, normalize3(forwardDir)) / len;
  return cosAngle >= std::cos(std::min(halfCone, Pi - 1e-6));
}

double localHazardProfile(double q) {
  // Smooth compact falloff over the feature radius, bounded in metres.
  if (!(q >= 0.0) || q >= 1.0) return 0.0;
  const double w = 1.0 - q * q;
  return w * w;
}

}  // namespace

PlanetFrame planetFrameOf(const WorldAdapter& world) {
  PlanetFrame f;
  f.radiusM = positiveOr(world.radius(), 1.0);
  f.centerM = { 0, 0, 0 };
  return f;
}

Vec3d anchorPointM(const WorldAdapter& world, const PlanetAnchor& anchor) {
  double x = 0, y = 0, z = 0;
  world.planetPoint(anchor, x, y, z);
  return { x, y, z };
}

Vec3d cameraPositionM(const WorldAdapter& world, const PlanetAnchor& camera) {
  const double r = positiveOr(world.radius(), 1.0);
  Vec3d n = normalize3({ camera.nx, camera.ny, camera.nz });
  return n * (r + finiteOr(camera.height, 0.0));
}

void relativeToEye(const Vec3d& cameraPosDouble, const Vec3d& worldPosDouble, float out[3]) {
  const Vec3d rel = worldPosDouble - cameraPosDouble;
  out[0] = static_cast<float>(rel.x);
  out[1] = static_cast<float>(rel.y);
  out[2] = static_cast<float>(rel.z);
}

void relativeToEye(const double cameraPosDouble[3], const double worldPosDouble[3], float out[3]) {
  out[0] = static_cast<float>(worldPosDouble[0] - cameraPosDouble[0]);
  out[1] = static_cast<float>(worldPosDouble[1] - cameraPosDouble[1]);
  out[2] = static_cast<float>(worldPosDouble[2] - cameraPosDouble[2]);
}

EnuFrame EnuFrame::at(const WorldAdapter& world, const PlanetAnchor& anchor) {
  EnuFrame f;
  f.originM = anchorPointM(world, anchor);
  f.up = normalize3({ anchor.nx, anchor.ny, anchor.nz });
  const Vec3d ref = std::fabs(f.up.y) < 0.99 ? Vec3d{ 0, 1, 0 } : Vec3d{ 1, 0, 0 };
  f.east = normalize3(cross3(ref, f.up));
  f.north = normalize3(cross3(f.up, f.east));
  return f;
}

Vec3d EnuFrame::toEnu(const Vec3d& planetPointM) const {
  const Vec3d d = planetPointM - originM;
  return { dot3(d, east), dot3(d, north), dot3(d, up) };
}

Vec3d EnuFrame::fromEnu(const Vec3d& offsetEnuM) const {
  return originM + east * offsetEnuM.x + north * offsetEnuM.y + up * offsetEnuM.z;
}

double horizonAngleRad(double radiusM, double altitudeM) {
  const double r = positiveOr(radiusM, 1.0);
  const double h = std::max(0.0, finiteOr(altitudeM, 0.0));
  const double ratio = std::clamp(r / (r + h), -1.0, 1.0);
  const double theta = std::acos(ratio);
  return std::isfinite(theta) ? theta : 0.0;
}

bool cullByHorizon(const Vec3d& cameraPosM, double radiusM, const Vec3d& pointDir, double angularSlackRad) {
  const double r = positiveOr(radiusM, 1.0);
  const double camR = length3(cameraPosM);
  const double altitude = std::max(0.0, camR - r);
  const Vec3d up = camR > 1e-300 ? cameraPosM * (1.0 / camR) : Vec3d{ 0, 0, 1 };
  const double slack = std::max(0.0, finiteOr(angularSlackRad, 0.0));
  const double angle = angularDistance(up, pointDir);
  return angle > horizonAngleRad(r, altitude) + slack;
}

bool horizonCullFromOrbit(double radiusM, double cameraAltitudeM, const Vec3d& cameraUpDir, const Vec3d& pointDir,
                          double angularSlackRad) {
  const double angle = angularDistance(cameraUpDir, pointDir);
  const double slack = std::max(0.0, finiteOr(angularSlackRad, 0.0));
  return angle > horizonAngleRad(radiusM, cameraAltitudeM) + slack;
}

Vec3d cubeFaceDirection(int face, double u, double v) {
  const double q = std::clamp(u, -1.0, 1.0), w = std::clamp(v, -1.0, 1.0);
  switch (((face % 6) + 6) % 6) {
    case 0: return normalize3({ 1.0, q, w });
    case 1: return normalize3({ -1.0, q, w });
    case 2: return normalize3({ q, 1.0, w });
    case 3: return normalize3({ q, -1.0, w });
    case 4: return normalize3({ q, w, 1.0 });
    default: return normalize3({ q, w, -1.0 });
  }
}

Vec3d tileCenterDirection(const SurfaceTileKey& key) {
  const double n = std::ldexp(1.0, std::clamp(key.level, 0, 24));
  const double u = -1.0 + 2.0 * (static_cast<double>(key.x) + 0.5) / n;
  const double v = -1.0 + 2.0 * (static_cast<double>(key.y) + 0.5) / n;
  return cubeFaceDirection(key.face, u, v);
}

double tileAngularSpanRad(const SurfaceTileKey& key) {
  const double n = std::ldexp(1.0, std::clamp(key.level, 0, 24));
  return (0.5 * Pi) / n;
}

double tileAngularRadiusRad(const SurfaceTileKey& key) {
  const Vec3d center = tileCenterDirection(key);
  double radius = 0.0;
  for (int j = 0; j <= 1; j++) {
    for (int i = 0; i <= 1; i++) {
      const Vec3d corner = tileBoundaryDirection(key, static_cast<double>(i), static_cast<double>(j));
      const double angle = std::acos(std::clamp(dot3(center, corner), -1.0, 1.0));
      radius = std::max(radius, std::isfinite(angle) ? angle : 0.0);
    }
  }
  return radius;
}

double tileSizeM(const SurfaceTileKey& key, double radiusM) {
  return positiveOr(radiusM, 1.0) * tileAngularSpanRad(key);
}

int lodLevelForSpacing(double radiusM, double desiredSpacingM) {
  const double r = positiveOr(radiusM, 1.0);
  const double spacing = std::max(positiveOr(desiredSpacingM, 1.0), 1e-6);
  const double cells = (0.5 * Pi) * r / spacing;
  if (!(cells > 1.0) || !std::isfinite(cells)) return 0;
  const double level = std::ceil(std::log2(cells));
  if (!std::isfinite(level)) return 0;
  return std::clamp(static_cast<int>(level), 0, 24);
}

double desiredSurfaceSpacingM(double altitudeM, double footSpacingM, double minSpacingM, double altitudeFactor) {
  const double foot = std::max(positiveOr(footSpacingM, 1.0), 0.05);
  const double floorSpacing = std::max(positiveOr(minSpacingM, 0.5), 0.05);
  const double alt = std::max(0.0, finiteOr(altitudeM, 0.0));
  const double factor = std::max(0.0, finiteOr(altitudeFactor, 0.002));
  return std::max(floorSpacing, std::max(foot, alt * factor));
}

double lodMorphWeight(int tileLevel, int targetLevel, double centerDistanceM, double tileSizeM) {
  if (targetLevel <= tileLevel) return 1.0;
  const double size = positiveOr(tileSizeM, 1.0);
  const double d = std::max(0.0, finiteOr(centerDistanceM, 0.0)) / size;
  return clamp01(1.0 - (d - 2.0) / 8.0);
}

Vec3d morphPoint(const Vec3d& coarsePointM, const Vec3d& finePointM, double morph) {
  const double t = clamp01(morph);
  return coarsePointM * (1.0 - t) + finePointM * t;
}

std::vector<SurfaceTile> selectVisibleSurfaceTiles(const WorldAdapter& world, const Vec3d& cameraPosM,
                                                    const Vec3d& forwardDir, const CameraLodSettings& settings) {
  const PlanetFrame frame = planetFrameOf(world);
  const double R = frame.radiusM;
  const double camR = length3(cameraPosM);
  const double altitude = std::max(0.0, camR - R);
  const double spacing = desiredSurfaceSpacingM(altitude, settings.footSpacingM, settings.minSpacingM,
                                                 settings.altitudeSpacingFactor);
  const int targetLevel = std::min(std::max(0, lodLevelForSpacing(R, spacing)), std::clamp(settings.maxLevel, 0, 24));
  const Vec3d forward = normalize3(forwardDir);
  const std::size_t budget = std::max<std::size_t>(settings.maxTiles, 6);

  struct Candidate {
    SurfaceTile tile;
    double score = 0;
  };
  struct Compare {
    bool operator()(const Candidate& a, const Candidate& b) const { return a.score < b.score; }
  };
  std::priority_queue<Candidate, std::vector<Candidate>, Compare> queue;

  auto pushTile = [&](const SurfaceTileKey& key) {
    const Vec3d dir = tileCenterDirection(key);
    double distance = 0;
    if (!tileVisible(key, dir, cameraPosM, R, forward, settings, distance)) return;
    SurfaceTile t;
    t.key = key;
    t.centerDir = dir;
    t.angularSpanRad = tileAngularSpanRad(key);
    t.angularRadiusRad = tileAngularRadiusRad(key);
    t.sizeM = tileSizeM(key, R);
    t.centerDistanceM = distance;
    t.morph = lodMorphWeight(key.level, targetLevel, distance, t.sizeM);
    t.visible = true;
    // Apparent size: bigger tiles closer to the eye split first.
    const double score = t.sizeM / std::max(distance, 1.0);
    queue.push({ t, score });
  };

  for (int face = 0; face < 6; face++) pushTile({ face, 0, 0, 0 });

  std::vector<SurfaceTile> selected;
  selected.reserve(std::min<std::size_t>(budget, 4096));
  while (!queue.empty()) {
    Candidate c = queue.top();
    queue.pop();
    // Splitting one leaf adds three more leaves; keep the final leaf count within the on-demand budget.
    const bool canSplit = c.tile.key.level < targetLevel && c.tile.key.level < 24 &&
                          selected.size() + queue.size() + 4 <= budget;
    if (!canSplit) {
      selected.push_back(c.tile);
      continue;
    }
    const SurfaceTileKey k = c.tile.key;
    const int childLevel = k.level + 1;
    // Quadtree children: same face, one level deeper, four quarters.
    pushTile({ k.face, childLevel, k.x * 2, k.y * 2 });
    pushTile({ k.face, childLevel, k.x * 2 + 1, k.y * 2 });
    pushTile({ k.face, childLevel, k.x * 2, k.y * 2 + 1 });
    pushTile({ k.face, childLevel, k.x * 2 + 1, k.y * 2 + 1 });
  }
  return selected;
}

double hazardRadiusLimitM(LocalHazardKind kind) {
  switch (kind) {
    case LocalHazardKind::Sinkhole: return MaxSinkholeRadiusM;
    case LocalHazardKind::Landslide: return MaxLandslideRadiusM;
    case LocalHazardKind::Liquefaction: return MaxLiquefactionRadiusM;
    case LocalHazardKind::VortexRing: return MaxVortexRingRadiusM;
  }
  return MaxSinkholeRadiusM;
}

LocalHazardFeature makeLocalHazardFeature(const WorldAdapter& world, uint64_t id, LocalHazardKind kind,
                                           const PlanetAnchor& anchor, double requestedRadiusM, double depthM,
                                           double heightM) {
  LocalHazardFeature f;
  f.id = id;
  f.kind = kind;
  f.anchor = anchor;
  const double l = std::sqrt(anchor.nx * anchor.nx + anchor.ny * anchor.ny + anchor.nz * anchor.nz);
  if (l > 1e-300) {
    f.anchor.nx /= l;
    f.anchor.ny /= l;
    f.anchor.nz /= l;
  }
  f.radiusM = std::clamp(finiteOr(requestedRadiusM, 0.0), 0.0, hazardRadiusLimitM(kind));
  f.depthM = std::clamp(finiteOr(depthM, 0.0), 0.0, MaxSoilThicknessM * 4.0);
  f.heightM = std::clamp(finiteOr(heightM, 0.0), 0.0, MaxSoilThicknessM * 4.0);
  f.positionM = anchorPointM(world, f.anchor);
  return f;
}

bool featureOverlapsTile(const WorldAdapter& world, const LocalHazardFeature& feature, const SurfaceTileKey& tile) {
  const double R = planetFrameOf(world).radiusM;
  const Vec3d dir = tileCenterDirection(tile);
  const double angle = angularDistance(dir, { feature.anchor.nx, feature.anchor.ny, feature.anchor.nz });
  const double tileRadius = tileAngularRadiusRad(tile);
  const double featureRadius = std::max(0.0, feature.radiusM) / R;
  return angle <= tileRadius + featureRadius;
}

double featureHeightDeltaM(const WorldAdapter& world, const LocalHazardFeature& feature, const Vec3d& basePointM) {
  if (!(feature.radiusM > 0.0)) return 0.0;
  const EnuFrame frame = EnuFrame::at(world, feature.anchor);
  const Vec3d enu = frame.toEnu(basePointM);
  const double horizontal = std::hypot(enu.x, enu.y);
  const double q = horizontal / feature.radiusM;
  const double profile = localHazardProfile(q);
  if (profile <= 0.0) return 0.0;
  switch (feature.kind) {
    case LocalHazardKind::Sinkhole: return -feature.depthM * profile;
    case LocalHazardKind::Landslide: return feature.heightM * profile * 0.5;
    case LocalHazardKind::Liquefaction: return -0.1 * feature.depthM * profile;
    case LocalHazardKind::VortexRing: return 0.0;
  }
  return 0.0;
}

double projectedDiameterPx(double diameterM, double distanceM, double verticalFovRad, double viewportHeightPx) {
  const double d = std::max(positiveOr(distanceM, 1.0), 1e-6);
  const double diam = std::max(0.0, finiteOr(diameterM, 0.0));
  const double fov = std::clamp(finiteOr(verticalFovRad, 1.0), 0.01, Pi - 0.01);
  const double h = std::max(positiveOr(viewportHeightPx, 1080.0), 1.0);
  const double angle = 2.0 * std::atan(0.5 * diam / d);
  const double pixels = angle / fov * h;
  return std::isfinite(pixels) ? pixels : 0.0;
}

double hazardScreenFade(double diameterM, double distanceM, double verticalFovRad, double viewportHeightPx,
                        double minPixels, double fadePixels) {
  const double lo = std::max(0.0, finiteOr(minPixels, 1.0));
  const double hi = std::max(lo + 1e-6, finiteOr(fadePixels, 4.0));
  const double px = projectedDiameterPx(diameterM, distanceM, verticalFovRad, viewportHeightPx);
  return clamp01((px - lo) / (hi - lo));
}

SurfaceTileMesh buildSurfaceTileMesh(const WorldAdapter& world, const SurfaceTileKey& key, int gridCells,
                                     const Vec3d& cameraPosDouble, const std::vector<LocalHazardFeature>& features,
                                     double skirtDepthM) {
  SurfaceTileMesh mesh;
  mesh.key = key;
  const double R = planetFrameOf(world).radiusM;
  const int n = std::clamp(gridCells, 1, 64);
  const int side = n + 1;
  mesh.vertices.reserve(static_cast<std::size_t>(side * side + side * 4));
  mesh.indices.reserve(static_cast<std::size_t>(n * n * 6 + n * 4 * 6));

  std::vector<double> heights(static_cast<std::size_t>(side * side), 0.0);
  std::vector<Vec3d> directions(static_cast<std::size_t>(side * side));
  for (int j = 0; j < side; j++) {
    for (int i = 0; i < side; i++) {
      const double fu = static_cast<double>(i) / n;
      const double fv = static_cast<double>(j) / n;
      const Vec3d dir = tileBoundaryDirection(key, fu, fv);
      PlanetAnchor a{ dir.x, dir.y, dir.z, 0.0 };
      double height = finiteOr(world.groundHeight(a), 0.0);
      const Vec3d basePoint = dir * (R + height);
      for (const LocalHazardFeature& f : features) {
        if (!featureOverlapsTile(world, f, key)) continue;
        height += featureHeightDeltaM(world, f, basePoint);
      }
      const std::size_t idx = static_cast<std::size_t>(j * side + i);
      directions[idx] = dir;
      heights[idx] = height;
      const Vec3d point = dir * (R + height);
      float rel[3];
      relativeToEye(cameraPosDouble, point, rel);
      mesh.vertices.push_back({ rel[0], rel[1], rel[2], static_cast<float>(fu), static_cast<float>(fv) });
    }
  }
  for (int j = 0; j < n; j++) {
    for (int i = 0; i < n; i++) {
      const uint32_t a = static_cast<uint32_t>(j * side + i);
      const uint32_t b = a + 1;
      const uint32_t c = a + static_cast<uint32_t>(side);
      const uint32_t d = c + 1;
      mesh.indices.push_back(a);
      mesh.indices.push_back(c);
      mesh.indices.push_back(b);
      mesh.indices.push_back(b);
      mesh.indices.push_back(c);
      mesh.indices.push_back(d);
    }
  }

  if (skirtDepthM > 0.0 && std::isfinite(skirtDepthM)) {
    mesh.skirtDepthM = skirtDepthM;
    mesh.hasSkirt = true;
    auto addSkirt = [&](int i0, int j0, int di, int dj) {
      const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
      for (int k = 0; k < side; k++) {
        const int i = i0 + di * k, j = j0 + dj * k;
        const std::size_t idx = static_cast<std::size_t>(j * side + i);
        const Vec3d dir = directions[idx];
        const double h = heights[idx];
        const Vec3d top = dir * (R + h);
        // Push the skirt radially and down so adjacent LOD tiles never show a crack.
        const Vec3d down = dir * (R + h - skirtDepthM);
        float rel[3];
        relativeToEye(cameraPosDouble, down, rel);
        const std::size_t src = idx;
        (void)top;
        mesh.vertices.push_back({ rel[0], rel[1], rel[2], mesh.vertices[src].u, mesh.vertices[src].v });
      }
      for (int k = 0; k < n; k++) {
        const uint32_t t0 = static_cast<uint32_t>((j0 + dj * k) * side + (i0 + di * k));
        const uint32_t t1 = static_cast<uint32_t>((j0 + dj * (k + 1)) * side + (i0 + di * (k + 1)));
        const uint32_t s0 = base + static_cast<uint32_t>(k);
        const uint32_t s1 = base + static_cast<uint32_t>(k + 1);
        mesh.indices.insert(mesh.indices.end(), { t0, s0, t1, t1, s0, s1 });
      }
    };
    addSkirt(0, 0, 1, 0);
    addSkirt(n, 0, -1, 0);
    addSkirt(0, 0, 0, 1);
    addSkirt(0, n, 0, -1);
  }
  return mesh;
}

double cameraNearDistanceM(double altitudeM) {
  const double alt = std::max(0.0, finiteOr(altitudeM, 0.0));
  // Starts at 1 m on foot and rises gently: 2 m at 2 km, 201 m at 400 km.
  return std::max(1.0, 1.0 + alt * 0.0005);
}

ReversedZRange reversedZRangeForAltitude(double altitudeM) {
  return ReversedZRange{ cameraNearDistanceM(altitudeM), 0.0 };
}

float reversedZDepth(double distanceM, double nearM) {
  const double nearZ = std::max(positiveOr(nearM, 1.0), 1e-6);
  const double d = finiteOr(distanceM, nearZ);
  if (!(d > nearZ)) return 1.0f;
  if (!std::isfinite(d)) return 0.0f;
  const double z = std::clamp(nearZ / d, 0.0, 1.0);
  return static_cast<float>(z);
}

}  // namespace sandbox
