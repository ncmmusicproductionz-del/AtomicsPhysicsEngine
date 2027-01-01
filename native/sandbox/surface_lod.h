// On-demand surface LOD, relative-to-eye vertices, horizon culling, sparse local hazards and reversed-Z depth.
// Everything on the CPU is double precision in planet space (metres from the planet centre). Only the final
// relative-to-eye vertex is cast to 32-bit float, after subtracting the double camera position.
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "adapter.h"
#include "geology.h"

namespace sandbox {

struct Vec3d {
  double x = 0, y = 0, z = 0;
};

inline Vec3d operator+(const Vec3d& a, const Vec3d& b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
inline Vec3d operator-(const Vec3d& a, const Vec3d& b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
inline Vec3d operator*(const Vec3d& a, double s) { return { a.x * s, a.y * s, a.z * s }; }
inline double dot3(const Vec3d& a, const Vec3d& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3d cross3(const Vec3d& a, const Vec3d& b) {
  return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}
inline double length3(const Vec3d& a) { return std::sqrt(dot3(a, a)); }
inline Vec3d normalize3(const Vec3d& a) {
  const double l = length3(a);
  return l > 1e-300 ? a * (1.0 / l) : Vec3d{ 0, 0, 1 };
}

// Planet centre and radius kept in double precision.
struct PlanetFrame {
  Vec3d centerM{ 0, 0, 0 };
  double radiusM = 0;
};

PlanetFrame planetFrameOf(const WorldAdapter& world);
// Planet-space point in double precision for a planet anchor (metres from the planet centre).
Vec3d anchorPointM(const WorldAdapter& world, const PlanetAnchor& anchor);
Vec3d cameraPositionM(const WorldAdapter& world, const PlanetAnchor& camera);

// Relative-to-eye: subtract the double camera position before casting to 32-bit float.
void relativeToEye(const Vec3d& cameraPosDouble, const Vec3d& worldPosDouble, float out[3]);
void relativeToEye(const double cameraPosDouble[3], const double worldPosDouble[3], float out[3]);

// Local East-North-Up frame at a surface anchor, all axes and offsets in double precision.
struct EnuFrame {
  Vec3d originM;  // planet-space origin in double
  Vec3d east, north, up;

  static EnuFrame at(const WorldAdapter& world, const PlanetAnchor& anchor);
  Vec3d toEnu(const Vec3d& planetPointM) const;
  Vec3d fromEnu(const Vec3d& offsetEnuM) const;
};

// Double-precision horizon dip: theta_h = acos(R_p / (R_p + h)). h <= 0 gives 0.
double horizonAngleRad(double radiusM, double altitudeM);
// True when the point lies beyond the horizon cap seen from the camera (angular distance > theta_h + slack).
bool cullByHorizon(const Vec3d& cameraPosM, double radiusM, const Vec3d& pointDir, double angularSlackRad = 0.0);
// Same test using an explicit camera direction and altitude.
bool horizonCullFromOrbit(double radiusM, double cameraAltitudeM, const Vec3d& cameraUpDir, const Vec3d& pointDir,
                          double angularSlackRad = 0.0);

// ---------------------------------------------------------------------------------------------------------------
// Cube-sphere surface tiles (on demand, no planet-wide grid)
// ---------------------------------------------------------------------------------------------------------------

struct SurfaceTileKey {
  int face = 0;   // 0 +X, 1 -X, 2 +Y, 3 -Y, 4 +Z, 5 -Z
  int level = 0;  // quadtree depth
  int x = 0;
  int y = 0;
  bool operator==(const SurfaceTileKey& o) const = default;
};

Vec3d cubeFaceDirection(int face, double u, double v);
Vec3d tileCenterDirection(const SurfaceTileKey& key);
double tileAngularSpanRad(const SurfaceTileKey& key);
double tileAngularRadiusRad(const SurfaceTileKey& key);
double tileSizeM(const SurfaceTileKey& key, double radiusM);
int lodLevelForSpacing(double radiusM, double desiredSpacingM);
double desiredSurfaceSpacingM(double altitudeM, double footSpacingM = 1.0, double minSpacingM = 0.5,
                              double altitudeFactor = 0.002);

struct CameraLodSettings {
  double footSpacingM = 1.0;
  double minSpacingM = 0.5;
  double altitudeSpacingFactor = 0.002;
  int maxLevel = 24;
  double verticalFovRad = 1.0;
  double aspect = 1.7777777777777777;
  std::size_t maxTiles = 512;
  double horizonSlackRad = 0.0;
  bool useViewCone = true;
};

struct SurfaceTile {
  SurfaceTileKey key;
  Vec3d centerDir;          // unit direction from planet centre
  double angularSpanRad = 0;
  double angularRadiusRad = 0;
  double sizeM = 0;
  double centerDistanceM = 0;
  double morph = 1.0;       // 0 coarse .. 1 fine, for continuous LOD morphing
  bool visible = true;
};

// Builds only the small quadtree set of tiles that overlap the horizon cap and view cone near the camera.
std::vector<SurfaceTile> selectVisibleSurfaceTiles(const WorldAdapter& world, const Vec3d& cameraPosM,
                                                    const Vec3d& forwardDir, const CameraLodSettings& settings = {});

// Continuous LOD morph weight between tile level and target level, 1 close, 0 beyond the morph band.
double lodMorphWeight(int tileLevel, int targetLevel, double centerDistanceM, double tileSizeM);
Vec3d morphPoint(const Vec3d& coarsePointM, const Vec3d& finePointM, double morph);

// ---------------------------------------------------------------------------------------------------------------
// Sparse local hazards in physical metres, replayed only where they overlap an active tile
// ---------------------------------------------------------------------------------------------------------------

inline constexpr double MaxSinkholeRadiusM = 20.0;
inline constexpr double MaxLandslideRadiusM = 2000.0;
inline constexpr double MaxLiquefactionRadiusM = 100.0;
inline constexpr double MaxVortexRingRadiusM = 1000.0;
inline constexpr double MaxSoilThicknessM = 100.0;

enum class LocalHazardKind : uint8_t { Sinkhole = 0, Landslide = 1, Liquefaction = 2, VortexRing = 3 };

struct LocalHazardFeature {
  uint64_t id = 0;
  LocalHazardKind kind = LocalHazardKind::Sinkhole;
  PlanetAnchor anchor;  // double direction + height over sea
  Vec3d positionM;      // double planet-space centre
  double radiusM = 0;   // bounded physical radius, never scaled by R_p
  double depthM = 0;    // depression depth in metres
  double heightM = 0;   // raised deposit in metres
  double ageSeconds = 0;
};

double hazardRadiusLimitM(LocalHazardKind kind);
LocalHazardFeature makeLocalHazardFeature(const WorldAdapter& world, uint64_t id, LocalHazardKind kind,
                                           const PlanetAnchor& anchor, double requestedRadiusM, double depthM = 0.0,
                                           double heightM = 0.0);

// True when the hazard footprint overlaps the tile's angular footprint.
bool featureOverlapsTile(const WorldAdapter& world, const LocalHazardFeature& feature, const SurfaceTileKey& tile);
// Height change at a planet-space point, evaluated in the hazard's local ENU frame (metres).
double featureHeightDeltaM(const WorldAdapter& world, const LocalHazardFeature& feature, const Vec3d& basePointM);

// Screen-space size and fadeout for hazards: zero when the projected size is below minPixels (orbit/sub-pixel).
double projectedDiameterPx(double diameterM, double distanceM, double verticalFovRad, double viewportHeightPx);
double hazardScreenFade(double diameterM, double distanceM, double verticalFovRad, double viewportHeightPx,
                        double minPixels = 1.0, double fadePixels = 4.0);

// ---------------------------------------------------------------------------------------------------------------
// Relative-to-eye tile mesh with edge skirts
// ---------------------------------------------------------------------------------------------------------------

struct RelativeVertex {
  float x = 0, y = 0, z = 0;
  float u = 0, v = 0;
};

struct SurfaceTileMesh {
  SurfaceTileKey key;
  std::vector<RelativeVertex> vertices;
  std::vector<uint32_t> indices;
  double skirtDepthM = 0;
  bool hasSkirt = false;
};

SurfaceTileMesh buildSurfaceTileMesh(const WorldAdapter& world, const SurfaceTileKey& key, int gridCells,
                                     const Vec3d& cameraPosDouble, const std::vector<LocalHazardFeature>& features,
                                     double skirtDepthM = 0.0);

// ---------------------------------------------------------------------------------------------------------------
// 32-bit float reversed-Z depth (near = 1, far = 0)
// ---------------------------------------------------------------------------------------------------------------

struct ReversedZRange {
  double nearM = 1.0;
  double farM = 0.0;
};

// Camera near distance starts at 1 m and grows gently with altitude; far is always 0 (infinite reversed-Z).
double cameraNearDistanceM(double altitudeM);
ReversedZRange reversedZRangeForAltitude(double altitudeM);
// Reversed 32-bit float depth: 1 at the near plane, 0 at infinity. Clamped to [0, 1] and finite.
float reversedZDepth(double distanceM, double nearM);

}  // namespace sandbox
