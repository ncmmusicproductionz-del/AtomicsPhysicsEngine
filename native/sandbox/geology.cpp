#include "geology.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace sandbox {
namespace {

constexpr double Pi = 3.14159265358979323846;
constexpr double TwoPi = 2.0 * Pi;
constexpr int GridN = 128;  // cells along one cube-face axis; fixed in angular space, never scaled by radius

uint64_t mix64(uint64_t x) {
  x += 0x9e3779b97f4a7c15ull;
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
  return x ^ (x >> 31);
}

struct Rng {
  uint64_t s;
  explicit Rng(uint64_t seed) : s(mix64(seed)) {}
  uint64_t next() {
    s = mix64(s + 0x9e3779b97f4a7c15ull);
    return s;
  }
  double unit() {
    return static_cast<double>(next() >> 11) * (1.0 / 9007199254740992.0);
  }
};

uint64_t hash3(int64_t x, int64_t y, int64_t z, uint64_t seed) {
  uint64_t h = seed;
  h = mix64(h ^ static_cast<uint64_t>(x) * 0x9e3779b97f4a7c15ull);
  h = mix64(h ^ static_cast<uint64_t>(y) * 0xc2b2ae3d27d4eb4full);
  h = mix64(h ^ static_cast<uint64_t>(z) * 0x165667b19e3779f9ull);
  return h;
}

double fade(double t) { return t * t * t * (t * (t * 6.0 - 15.0) + 10.0); }

double valueNoise(const D3& p, uint64_t seed) {
  const double fx = std::floor(p.x), fy = std::floor(p.y), fz = std::floor(p.z);
  const int64_t ix = static_cast<int64_t>(fx), iy = static_cast<int64_t>(fy), iz = static_cast<int64_t>(fz);
  const double tx = fade(p.x - fx), ty = fade(p.y - fy), tz = fade(p.z - fz);
  auto corner = [&](int dx, int dy, int dz) {
    return static_cast<double>(hash3(ix + dx, iy + dy, iz + dz, seed) >> 11) * (1.0 / 9007199254740992.0);
  };
  const double c00 = corner(0, 0, 0) + (corner(1, 0, 0) - corner(0, 0, 0)) * tx;
  const double c10 = corner(0, 1, 0) + (corner(1, 1, 0) - corner(0, 1, 0)) * tx;
  const double c01 = corner(0, 0, 1) + (corner(1, 0, 1) - corner(0, 0, 1)) * tx;
  const double c11 = corner(0, 1, 1) + (corner(1, 1, 1) - corner(0, 1, 1)) * tx;
  const double c0 = c00 + (c10 - c00) * ty;
  const double c1 = c01 + (c11 - c01) * ty;
  return c0 + (c1 - c0) * tz;
}

// Smooth noise in [-1, 1] on the unit sphere direction.
double smoothBump(const D3& n, double freq, uint64_t seed, double ox, double oy, double oz) {
  const D3 p{ n.x * freq + ox, n.y * freq + oy, n.z * freq + oz };
  return 2.0 * valueNoise(p, seed) - 1.0;
}

double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }

D3 cross3(const D3& a, const D3& b) {
  return D3{ a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}

void tangentBasis(const D3& n, D3& t1, D3& t2) {
  const D3 ref = std::fabs(n.z) < 0.9 ? D3{ 0, 0, 1 } : D3{ 1, 0, 0 };
  t1 = normalized(cross3(ref, n));
  t2 = cross3(n, t1);
}

D3 dirFromFace(int face, double u, double v) {
  switch (face) {
    case 0: return normalized(D3{ 1, u, v });
    case 1: return normalized(D3{ -1, u, v });
    case 2: return normalized(D3{ u, 1, v });
    case 3: return normalized(D3{ u, -1, v });
    case 4: return normalized(D3{ u, v, 1 });
    default: return normalized(D3{ u, v, -1 });
  }
}

struct Cell {
  int face = 0, i = 0, j = 0;
};

Cell cellOf(const D3& n) {
  const double ax = std::fabs(n.x), ay = std::fabs(n.y), az = std::fabs(n.z);
  int face = 0;
  double m = 1.0, u = 0.0, v = 0.0;
  if (ax >= ay && ax >= az) {
    face = n.x >= 0 ? 0 : 1;
    m = ax;
    u = n.y / m;
    v = n.z / m;
  } else if (ay >= az) {
    face = n.y >= 0 ? 2 : 3;
    m = ay;
    u = n.x / m;
    v = n.z / m;
  } else {
    face = n.z >= 0 ? 4 : 5;
    m = az;
    u = n.x / m;
    v = n.y / m;
  }
  const int i = std::clamp(static_cast<int>(std::floor((u + 1.0) * 0.5 * GridN)), 0, GridN - 1);
  const int j = std::clamp(static_cast<int>(std::floor((v + 1.0) * 0.5 * GridN)), 0, GridN - 1);
  return Cell{ face, i, j };
}

bool makeDiscInCell(const WorldAdapter& world, const Cell& c, OreDisc& out) {
  uint64_t seed = mix64(static_cast<uint64_t>(c.face + 1) * 0x632be59bd9b4e019ull);
  seed = mix64(seed ^ static_cast<uint64_t>(c.i + 1) * 0x9e3779b97f4a7c15ull);
  seed = mix64(seed ^ static_cast<uint64_t>(c.j + 1) * 0xc2b2ae3d27d4eb4full);
  seed = mix64(seed ^ static_cast<uint64_t>(world.body() + 1) * 0x165667b19e3779f9ull);
  Rng rng(seed);
  if (rng.unit() > 0.72) return false;

  const double cellW = 2.0 / static_cast<double>(GridN);
  const double u0 = -1.0 + 2.0 * static_cast<double>(c.i) / static_cast<double>(GridN);
  const double v0 = -1.0 + 2.0 * static_cast<double>(c.j) / static_cast<double>(GridN);
  // The center stays in the middle half of the cell, so the disc never reaches a cell edge.
  const double u = u0 + cellW * (0.25 + 0.5 * rng.unit());
  const double v = v0 + cellW * (0.25 + 0.5 * rng.unit());
  const D3 center = dirFromFace(c.face, u, v);
  const double depth = 15.0 + 420.0 * rng.unit();
  const double oreRoll = rng.unit();
  const OreType ore = oreRoll < 0.34 ? OreType::Copper : (oreRoll < 0.67 ? OreType::Tin : OreType::Iron);
  const double radius = 8.0 + 28.0 * rng.unit();
  const double thickness = 1.5 + 4.0 * rng.unit();
  const double richness = 0.35 + 0.6 * rng.unit();
  const double tilt = 0.2 + 0.9 * rng.unit();
  const double phi = TwoPi * rng.unit();

  if (!hostSupports(strataAt(world, center, depth), ore)) return false;

  D3 t1, t2;
  tangentBasis(center, t1, t2);
  const double cp = std::cos(phi), sp = std::sin(phi);
  const double ct = std::cos(tilt), st = std::sin(tilt);
  const D3 tiltDir{ t1.x * cp + t2.x * sp, t1.y * cp + t2.y * sp, t1.z * cp + t2.z * sp };
  out.center = center;
  out.depth = depth;
  out.radius = radius;
  out.thickness = thickness;
  out.dipNormal = normalized(D3{ center.x * ct + tiltDir.x * st, center.y * ct + tiltDir.y * st,
                                 center.z * ct + tiltDir.z * st });
  out.ore = ore;
  out.richness = richness;
  return true;
}

// Local disc coordinates for the point (n, depth): in-plane radial distance and distance along the disc normal.
void discOffset(const WorldAdapter& world, const D3& n, double depth, const OreDisc& disc, double& radial,
                double& plane) {
  const double d = std::clamp(dot3(n, disc.center), -1.0, 1.0);
  const double angle = std::acos(d);
  const D3 diff{ n.x - disc.center.x * d, n.y - disc.center.y * d, n.z - disc.center.z * d };
  const D3 tangent = normalized(diff);
  const double lateral = world.radius() * angle;
  const double delta = depth - disc.depth;
  const D3 offset{ tangent.x * lateral - disc.center.x * delta, tangent.y * lateral - disc.center.y * delta,
                   tangent.z * lateral - disc.center.z * delta };
  plane = dot3(offset, disc.dipNormal);
  const double total2 = dot3(offset, offset);
  radial = std::sqrt(std::max(0.0, total2 - plane * plane));
}

}  // namespace

D3 normalized(const D3& v) {
  const double l = std::sqrt(dot3(v, v));
  if (!(l > 1e-18)) return D3{};
  return D3{ v.x / l, v.y / l, v.z / l };
}

double dot3(const D3& a, const D3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

bool hostSupports(RockType host, OreType ore) {
  switch (ore) {
    case OreType::Copper: return host == RockType::Metamorphic || host == RockType::Igneous;
    case OreType::Tin: return host == RockType::Igneous;
    case OreType::Iron: return host == RockType::Sedimentary || host == RockType::Metamorphic;
    default: return false;
  }
}

RockType strataAt(const WorldAdapter& world, const D3& n, double depth) {
  (void)world;
  if (!(depth > 0.0) || !std::isfinite(depth)) depth = 0.0;
  const D3 nn = normalized(n);
  const double b1 = std::clamp(34.0 + 14.0 * smoothBump(nn, 2.1, 0x51a3c91d0f2e4b77ull, 0.3, -0.2, 0.5), 18.0, 54.0);
  const double b2 =
      b1 + std::clamp(84.0 + 26.0 * smoothBump(nn, 1.7, 0x9c4e2a8b13d70f65ull, -0.4, 0.7, -0.1), 45.0, 130.0);
  const double b3 =
      b2 + std::clamp(170.0 + 45.0 * smoothBump(nn, 1.3, 0xd28b6f05a1c39e41ull, 0.8, 0.1, -0.6), 95.0, 260.0);
  if (depth < b1) return RockType::Sedimentary;
  if (depth < b2) return RockType::Metamorphic;
  if (depth < b3) return RockType::Igneous;
  return RockType::DeepBasalt;
}

bool discAtDirection(const WorldAdapter& world, const D3& n, OreDisc& out) {
  return makeDiscInCell(world, cellOf(normalized(n)), out);
}

GeologySample sampleAt(const WorldAdapter& world, const D3& n, double depth) {
  if (!(depth > 0.0) || !std::isfinite(depth)) depth = 0.0;
  const D3 nn = normalized(n);
  GeologySample sample;
  sample.rock = strataAt(world, nn, depth);
  OreDisc disc;
  if (!discAtDirection(world, nn, disc)) return sample;
  if (!hostSupports(sample.rock, disc.ore)) return sample;
  double radial = 0, plane = 0;
  discOffset(world, nn, depth, disc, radial, plane);
  if (radial > disc.radius || std::fabs(plane) > disc.thickness * 0.5) return sample;
  const double rim = std::max(radial / disc.radius, std::fabs(plane) / (disc.thickness * 0.5));
  const double t = clamp01((rim - 0.45) / 0.55);
  const double fall = 1.0 - t * t * (3.0 - 2.0 * t);
  sample.ore = disc.ore;
  sample.richness = clamp01(disc.richness * fall);
  return sample;
}

double distanceToDisc(const WorldAdapter& world, const D3& n, double depth, const OreDisc& disc) {
  if (!(depth > 0.0) || !std::isfinite(depth)) depth = 0.0;
  double radial = 0, plane = 0;
  discOffset(world, normalized(n), depth, disc, radial, plane);
  const double dr = std::max(0.0, radial - disc.radius);
  const double dp = std::max(0.0, std::fabs(plane) - disc.thickness * 0.5);
  return std::sqrt(dr * dr + dp * dp);
}

Material materialForRock(RockType rock) {
  switch (rock) {
    case RockType::Sedimentary: return Material::Sand;
    case RockType::Metamorphic: return Material::StoneShard;
    case RockType::Igneous: return Material::Gravel;
    case RockType::DeepBasalt: return Material::StoneShard;
    default: return Material::None;
  }
}

Material materialForOre(OreType ore) {
  switch (ore) {
    case OreType::Copper: return Material::CopperOre;
    case OreType::Tin: return Material::TinOre;
    case OreType::Iron: return Material::IronOre;
    default: return Material::None;
  }
}

double dugDepthAt(const WorldAdapter& world, const EditStore& store, const PlanetAnchor& anchor, double holeRadius) {
  if (!std::isfinite(holeRadius) || !(holeRadius > 0.0)) holeRadius = DigRadius;
  double depth = 0.0;
  PlanetAnchor flat = anchor;
  flat.height = 0.0;
  if (std::isfinite(anchor.height)) {
    const double surface = world.groundHeight(flat);
    if (std::isfinite(surface)) depth = surface - anchor.height;
  }
  if (!(depth > 0.0) || !std::isfinite(depth)) depth = 0.0;
  const double removed = store.removedDepthNear(world, anchor, holeRadius);
  if (removed > depth) depth = removed;
  return depth;
}

RockType groundRockAt(const WorldAdapter& world, const EditStore& store, const PlanetAnchor& anchor, double holeRadius) {
  const D3 n = normalized(d3FromAnchor(anchor));
  return strataAt(world, n, dugDepthAt(world, store, anchor, holeRadius));
}

RockType groundRockAt(const WorldAdapter& world, const PlanetAnchor& anchor) {
  const D3 n = normalized(d3FromAnchor(anchor));
  PlanetAnchor flat = anchor;
  flat.height = 0;
  double depth = 0;
  if (std::isfinite(anchor.height)) {
    const double surface = world.groundHeight(flat);
    if (std::isfinite(surface)) depth = surface - anchor.height;
  }
  if (!(depth > 0.0)) depth = 0.0;
  return strataAt(world, n, depth);
}

const char* rockName(RockType rock) {
  switch (rock) {
    case RockType::Sedimentary: return "sedimentary";
    case RockType::Metamorphic: return "metamorphic";
    case RockType::Igneous: return "igneous";
    case RockType::DeepBasalt: return "deep basalt";
    default: return "none";
  }
}

const char* oreName(OreType ore) {
  switch (ore) {
    case OreType::Copper: return "copper";
    case OreType::Tin: return "tin";
    case OreType::Iron: return "iron";
    default: return "none";
  }
}

}  // namespace sandbox
