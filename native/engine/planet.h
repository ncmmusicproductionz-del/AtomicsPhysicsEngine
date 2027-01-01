// The planet for the processor: where you are on it in double precision, the same ground formulas as shaders/planetground.glsl
// (change both), the window of simulated ground that follows you, and the ground you changed, which is kept in a file.
#pragma once
#include "../platform/platform.h"
#include <cstring>
#include <string>
#include <set>

#include "shaders/planet_scale.glsl"

namespace planet {
struct D3 {
  double x = 0, y = 0, z = 0;

  D3 operator+(D3 b) const { return { x + b.x, y + b.y, z + b.z }; }

  D3 operator-(D3 b) const { return { x - b.x, y - b.y, z - b.z }; }

  D3 operator*(double t) const { return { x * t, y * t, z * t }; }
};

inline double dot(D3 a, D3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

inline D3 cross(D3 a, D3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }

inline D3 unit(D3 a) { return a * (1 / std::sqrt(dot(a, a))); }

inline double step(double a, double b, double x) {
  double t = std::clamp((x - a) / (b - a), 0.0, 1.0);
  return t * t * (3 - 2 * t);
}

// Two bodies share these formulas: the planet (body 0) and its moon (body 1). R and FREQ belong to the one you are at; toBody()
// changes it MOONUP: moonAt in planetground.glsl. MOONWAY: metres between the two middles, set so the moon has the real
// Moon's mean angular radius of 1,737,400 / 384,400,000 rad at the home world. MOONG: pull of the moon against the planet's
constexpr double RPLANET = ATOMICS_PLANET_RADIUS, RMOON = ATOMICS_MOON_RADIUS, MOONUP = ATOMICS_MOON_UP,
                 MOONWAY = RMOON * (384400000.0 / 1737400.0), MOONG = 1.62 / 9.81;
constexpr double MIN_PLANET_RADIUS = ATOMICS_PLANET_MIN_RADIUS, MAX_PLANET_RADIUS = ATOMICS_PLANET_MAX_RADIUS;
// The home radius can be chosen before a new sandbox world is made; the moon and outer worlds never change.
inline double worldRadius = RPLANET;
// 0 keeps the legacy single-planet seed and exact noise. A nonzero seed selects a catalog planet.
inline uint64_t worldSeed = 0;
inline uint32_t worldSeedBits = 0;
inline void setWorldSeed(uint64_t seed) {
  worldSeed = seed;
  uint64_t z = seed + 0x9e3779b97f4a7c15ull;
  z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
  z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
  z ^= z >> 31;
  worldSeedBits = seed == 0 ? 0u : uint32_t(z ^ (z >> 32));
}
inline float worldSeedFloatBits() {
  float f = 0.0f;
  const uint32_t b = worldSeedBits;
  std::memcpy(&f, &b, 4);
  return f;
}
inline double R = RPLANET;
inline int body = 0;
// all there are: the planet, its moon, the two outer worlds Rime and Ember (shaders/blockland.glsl), the loose rock you are at,
// body ROCK: an asteroid, or a piece of a world that was blown up, and the solid planets and dwarf planets of the home system:
// Mercury, Venus, Mars, Pluto, Ceres, Eris, Haumea and Makemake. All of them can be landed on and dug. Their ground is the
// lunar formula (moonHeight) with its own seed and look; VENUS and MARS carry air.
constexpr int ROCK = 4, SOLID_FIRST = 5, MERCURY = 5, VENUS = 6, MARS = 7, PLUTO = 8, CERES = 9, ERIS = 10, HAUMEA = 11,
              MAKEMAKE = 12, BODIES = 13;
inline double RB[BODIES] = { RPLANET, RMOON, 20000, 20000, 4000, 360000, 570000, 319000, 112000, 44500, 110000, 77000, 67000 };
constexpr double PULL[BODIES] = { 1, MOONG, 0.55, 0.70, 0, 0.38, 0.90, 0.38, 0.07, 0.035, 0.08, 0.05, 0.05 };
constexpr const char* NAME[BODIES] = { "planet", "moon", "Rime", "Ember", "rock", "Mercury", "Venus", "Mars",
                                        "Pluto", "Ceres", "Eris",  "Haumea", "Makemake" };

inline bool columnWorld() { return body == 2 || body == 3; }
// a solid planet or dwarf planet of the home system (not the moon, the outer worlds or a loose rock)
inline bool isSolid(int b) { return b >= SOLID_FIRST && b < BODIES; }
// does it hold an atmosphere? The moon, rocks and dwarf planets do not; Venus and Mars do
inline bool hasAir(int b) { return b == 0 || b == 2 || b == 3 || b == VENUS || b == MARS; }

// A loose rock. of: 0 or 1 a piece of the planet or the moon, -1 an asteroid. Its ground is the moon's formulas with other numbers
// (moonHeight), so the small ones are lumps and the craters keep their shape
struct Loose {
  int of = -1;
  uint32_t seed = 0;  // under 2^23, for it travels to the card as a float
  double R = 4000;
  double x = 0, y = 0, z = 0;  // its middle, from that of the planet
};

inline Loose rock;

// how hard a body pulls, against the planet. A rock's own pull falls with its size, as it does for any ball of one density
inline uint32_t foreign = 0;  // worldSeed while you are at a planet of another star (stars.inc)
inline double pull0 = 1;  // of the large planet, when it is one of another star (stars.inc)

// What hangs round the planet, and what its land is like. As it stands here: at home. Every other star has its own (systemOf)
struct System {
  double moon = 1, way = MOONWAY;           // radius of the moon against the one of home; metres from planet to moon
  double toSun = -0.26, side = 0.94, up = 0.25;  // where in the sky it stands (Game::moonWay)
  int32_t look = 0;                         // its colour and great craters, for moonAt in planetground.glsl
  int small_ = 3;                           // which of the two worlds of cubes are there, a bit each
  uint32_t cubes = 0;                       // mixed into every number their land is made of
  D3 at[BODIES - 2] = { { -0.62, 0.40, -0.55 }, { 0.70, 0.34, -0.48 }, { 0.72, 0.42, 0.55 }, { -0.35, 0.55, 0.76 },
                        { 0.10, 0.28, -0.95 }, { -0.78, 0.32, 0.54 }, { 0.45, -0.72, 0.52 }, { -0.52, -0.58, -0.63 },
                        { 0.88, -0.22, -0.42 }, { -0.18, 0.88, -0.44 } };  // where they are, on the axes of the place you start at
  double far_[BODIES - 2] = { 3.0e6, 3.8e6, 5.2e6, 6.4e6, 7.6e6, 8.8e6, 10.0e6, 11.2e6, 12.4e6, 13.6e6 };
  D3 belt{ 0.2498, 0.9294, 0.2718 };        // across the plane of the belt
  double in_ = 1.12e6, out_ = 1.48e6, thick = 60000, share = 0.42, big = 5000;  // its edges, half its height, how full it is
  int stone = 0;                            // most of its rocks: 1 coal black, 2 stony, 3 iron, 4 dirty ice; 0 any
  double bright = 1;
  int raise = 0, heat = 0, rain = 0;        // the land against the sea (m), the climate in hundredths (clime)
};

inline System sys;

// is this body there at all
inline bool has(int b) {
  if (b < 0 || b >= BODIES) return false;
  if (b >= SOLID_FIRST) return !foreign;  // the solid planets belong to the home system only
  return b != 2 && b != 3 || (sys.small_ >> (b - 2) & 1);
}

inline double pullOf(int b);

// The survival game is played on a planet of its own: body 0 with these numbers instead (survive()). Its ground is made by the
// same formulas, so sand, soil, gravel, water and plants are the same, only hills, rivers and climates lie closer together
constexpr double RWILD = 3000;
inline bool wild = false;
inline bool restless = false;  // the survival planet whose plates move (survival_tectonics.inc); the usual one stays as it is

inline double pullOf(int b) {
  return b == ROCK ? std::max(MOONG * rock.R / RMOON, 0.035) : b == 0 && !wild ? pull0 : b == 1 ? MOONG * sys.moon : PULL[b];
}

// the body the sky is made for: the moon seen from the planet, the planet from everywhere else
inline int partner() { return body == 0 || body == ROCK && rock.of == 0 ? 1 : 0; }

// how high you are, for the land that floats over Rime and Ember
inline double above = 0;
// the land of the outer worlds: one file for the shaders and for here
namespace block {
using uint = uint32_t;
using std::abs, std::floor, std::max, std::min, std::pow, std::sqrt, std::tan;

inline float max(double a, double b) { return float(a > b ? a : b); }

inline float min(double a, double b) { return float(a < b ? a : b); }

inline float clamp(double x, double a, double b) { return float(x < a ? a : x > b ? b : x); }

inline float mix(double a, double b, double t) { return float(a + (b - a) * t); }

inline float smoothstep(double a, double b, double x) {
  const float t = clamp((x - a) / (b - a), 0, 1);
  return t * t * (3 - 2 * t);
}

#pragma warning(push)
#pragma warning(disable : 4244 4305)
#define BLOCKFN inline
inline uint blockSalt() { return sys.cubes; }

#include "shaders/blockland.glsl"
#undef BLOCKFN
#pragma warning(pop)
}  // namespace block

// where a direction lies on the faces of the cube: which face, which smallest column
struct Column {
  int face, i, j;

  static Column of(D3 n) {
    const double a[3] = { std::fabs(n.x), std::fabs(n.y), std::fabs(n.z) }, v[3] = { n.x, n.y, n.z };
    const int ax = a[0] >= a[1] && a[0] >= a[2] ? 0 : a[1] >= a[2] ? 1 : 2;
    auto bin = [&](double q) {
      return std::clamp((int)std::floor((std::atan(q / a[ax]) / (3.14159265358979323846 / 4) + 1) * block::BLOCKN / 2), 0, block::BLOCKN - 1);
    };
    return { ax * 2 + (v[ax] < 0), bin(v[(ax + 1) % 3]), bin(v[(ax + 2) % 3]) };
  }

  block::BlockCol land(int level = 0) const { return block::blockColumn(body, face, i, j, level); }
};

constexpr int OCT = 28, CELLS = 768;
constexpr double DX = 0.05, PI = 3.14159265358979323846;
// how often each octave of noise repeats in one radius at ATOMICS_PLANET_REF_RADIUS. 0-6 hills, 7-10 bumps of 40 to 1.2 m,
// 11-14 materials, 15-20 clouds, 21 rivers, 22 coves, 23 mountain ridges, 24 warmth, 25 rain, 26 creeks and oases, 27 canyons
constexpr double FPLANET_BASE[OCT] = { 3,     6,  12, 24,  118, 257, 598,  3000, 10000, 25000, 100000, 720, 144, 42857,
                                  16667, 14, 80, 161, 327, 660, 1330, 150,  330,   52,    13,     17,  410, 88 };
// The planet grows: continents, rivers, coves and climate (0-3, 21, 22, 24, 25) keep their reference cell counts so their sizes
// and gaps scale in proportion to the radius, and all other octaves scale by R / 120000, so mountains, hills, bumps and clouds
// keep their size in metres.
// planetground.glsl and sky.frag use the same frequencies.
constexpr bool macroOctave(int k) { return k <= 3 || k == 21 || k == 22 || k == 24 || k == 25; }
inline double octaveScale(int k, double radius) {
  return macroOctave(k) ? ATOMICS_MACRO_GROWTH : radius / ATOMICS_PLANET_REF_RADIUS;
}
inline std::array<double, OCT> scaledOctaves(const double (&base)[OCT], double radius) {
  std::array<double, OCT> a{};
  for (int k = 0; k < OCT; k++) a[k] = base[k] * octaveScale(k, radius);
  return a;
}
// The live home planet frequencies; setWorldRadius() rebuilds them. Continents and gaps scale with the radius,
// while hills, bumps and clouds keep their size in metres.
inline std::array<double, OCT> FPLANET = scaledOctaves(FPLANET_BASE, RPLANET);
// the same for the survival planet, chosen so that whatever is measured in metres keeps its size
constexpr double FWILD[OCT] = { 2,     4,    8,     16,   27,   55,   125, 75,   250, 625, 2500, 18, 10, 1071.4,
                                416.7, 0.35, 2.0, 4.025, 8.175, 16.5, 33.25, 4.3, 9,   4,   1.9,  2.6, 11, 10 };
// how high its octaves 0-6 are, its mountains and hills against those of the planet, its gullies; how much more land than sea (m).
// OWILD, WMOUNT ... in planetground.glsl
constexpr double AWILD[7] = { 40, 24, 12, 7, 4, 2, 0.8 }, WMOUNT = 0.15, WHILL = 0.20, GWILD[4] = { 1.6, 1.4, 0.8, 0.4 }, WLAND = 14;
// the same for the moon (MF in planetground.glsl): 0-3 hills, 4-6 and 15-22 craters, 7-14 as many metres apart as on the planet.
// The moon does not grow
inline constexpr double FMOON[OCT] = { 3.52, 9.06,  24.4, 63.4,  1.585, 3.96,  9.9,  792.5, 2641.7, 6604, 26417, 191, 38,  11321,
                                4403, 24.77, 62.2, 154.6, 386.6, 960.6, 2438, 6096,  15095,  13.8, 13,    17,  410, 88 };
inline const double* FREQ = FPLANET.data();
constexpr uint32_t SEED[OCT] = { 0x5f3759dfu, 0xfd6ed398u, 0x9ba64d51u, 0x39ddc70au, 0xff049b4eu, 0x27c57884u, 0x417d0da2u,
                                 0x5f3759d1u, 0x5f3759d2u, 0x5f3759d3u, 0x5f3759d4u, 0x5f3759e4u, 0x5f3671f4u, 0x318de8c0u,
                                 0x741c15a2u, 0x11u,       0x12u,       0x13u,       0x14u,       0x15u,       0x16u,
                                 0x2f1b3c77u, 0x66d1a9e3u, 0x39c5e1b7u, 0x1e3779b1u, 0x5bd1e995u, 0x0c2f3a71u, 0x7a41d20fu };
// an optional world seed for Survival, XORed into every octave on both the processor and the card. 0 is the default world.
inline uint32_t groundSeed() { return worldSeedBits; }
inline uint32_t seedOf(int k) { return SEED[k] ^ groundSeed(); }

inline uint32_t hash(uint32_t v) {
  v ^= v >> 16;
  v *= 0x7feb352du;
  v ^= v >> 15;
  v *= 0x846ca68bu;
  return v ^ (v >> 16);
}

// what is round the planet of another star, out of its number. R0: its radius. Everything keeps clear of everything else: the
// belt starts beyond where you come out of a jump (2.6 radii), and no moon is so near that you fall under it at once (nextBody)
inline System systemOf(uint32_t seed, double R0) {
  auto part = [&](uint32_t k) { return (hash(seed ^ hash(k + 0x510e527fu)) >> 8) / 16777216.0; };
  System s;
  s.moon = std::round(400 + 600 * part(0)) / 1000;
  if (part(1) < 0.5) {  // a ring close to the planet, the moon far outside
    s.in_ = std::max(2.9 * R0, 330000.0) + 110000 * part(2);
    s.out_ = s.in_ + 130000 + 190000 * part(3);
    s.way = s.out_ + 260000 + 500000 * part(4);
  } else {  // a moon that hangs low and large, the belt beyond it
    s.moon = std::round(700 + 300 * part(0)) / 1000;
    s.way = std::max(R0 + 650000, 2.6 * R0 + 480000) + 90000 * part(4);
    s.in_ = s.way + 160000 + 150000 * part(2);
    s.out_ = s.in_ + 170000 + 260000 * part(3);
  }
  s.toSun = -0.10 - 0.45 * part(5);
  s.side = part(6) < 0.5 ? -0.94 : 0.94;
  s.up = 0.20 + 0.45 * part(7);
  const uint32_t h = hash(seed ^ 0x3c6ef372u);
  s.look = int32_t(h % 7 | (h >> 8 & 7) << 3 | (h >> 12) % 3 << 6 | uint32_t(std::lround(s.moon * 1000)) << 8 | (5 + (h >> 20) % 10) << 18);
  s.small_ = int(hash(seed ^ 0xa54ff53au) >> 7 & 3);
  s.cubes = hash(seed ^ 0x9b05688cu) | 1;
  const double a = 6.2832 * part(8), b = a + 1.3 + 3.6 * part(9);
  s.at[0] = { 0.85 * std::cos(a), 0.15 + 0.5 * part(10), 0.85 * std::sin(a) };
  s.at[1] = { 0.85 * std::cos(b), 0.15 + 0.5 * part(11), 0.85 * std::sin(b) };
  s.far_[0] = 2.8e6 + 0.4e6 * part(12);
  s.far_[1] = 3.7e6 + 0.7e6 * part(13);
  const double y = 0.35 + 0.63 * part(14), q = std::sqrt(1 - y * y), c = 6.2832 * part(15);
  s.belt = { q * std::cos(c), y, q * std::sin(c) };
  s.thick = 25000 + 60000 * part(16);
  s.share = 0.25 + 0.40 * part(17);
  s.big = 3000 + 5000 * part(18);
  s.stone = 1 + int(hash(seed ^ 0x1f83d9abu) & 3);
  s.bright = 1.6 + 5.0 * part(19) * part(19);
  return s;
}

// from now on the planet is the one of another star, or home (0) again
inline void toSystem(uint32_t seed, double R0) {
  foreign = seed;
  sys = seed ? systemOf(seed, R0) : System{};
  RB[1] = RMOON * sys.moon;
  if (!seed) pull0 = 1;
}

inline double noise(int k, D3 n, D3* slope = nullptr) {
  const uint32_t seedK = SEED[k] ^ worldSeedBits;
  const D3 v = n * FREQ[k];
  const int x = (int)std::floor(v.x), y = (int)std::floor(v.y), z = (int)std::floor(v.z);
  const double u[3] = { v.x - x, v.y - y, v.z - z };
  double w[3], r = 0;
  for (int i = 0; i < 3; i++) w[i] = u[i] * u[i] * u[i] * (u[i] * (6 * u[i] - 15) + 10);
  double dw[3], gx = 0, gy = 0, gz = 0;
  for (int i = 0; i < 3; i++) dw[i] = 30 * u[i] * u[i] * (u[i] - 1) * (u[i] - 1);
  for (int c = 0; c < 8; c++) {
    const int a = c & 1, b = c >> 1 & 1, d = c >> 2;
    const uint32_t h = hash(seedK ^ hash(uint32_t(x + a) + 0x9e3779b9u) ^ hash(uint32_t(y + b) + 0x85ebca6bu) ^
                            hash(uint32_t(z + d) + 0xc2b2ae35u));
    const double v = h * (2.0 / 4294967295.0) - 1, A = a ? w[0] : 1 - w[0], B = b ? w[1] : 1 - w[1], D = d ? w[2] : 1 - w[2];
    r += v * A * B * D;
    gx += v * (a ? dw[0] : -dw[0]) * B * D;
    gy += v * A * (b ? dw[1] : -dw[1]) * D;
    gz += v * A * B * (d ? dw[2] : -dw[2]);
  }
  if (slope) *slope = D3{ gx, gy, gz } * FREQ[k];
  return r;
}

// gullies: stripes that run down the slope, on the lattice of octave k (gully in shaders/planetground.glsl, the same sums)
inline double gully(int k, D3 n, D3 across, D3* slope) {
  const D3 v = n * FREQ[k];
  const int x = (int)std::floor(v.x), y = (int)std::floor(v.y), z = (int)std::floor(v.z);
  const double u[3] = { v.x - x, v.y - y, v.z - z };
  double w[3];
  for (int i = 0; i < 3; i++) w[i] = u[i] * u[i] * u[i] * (u[i] * (6 * u[i] - 15) + 10);
  const uint32_t s = SEED[k] ^ 0x6a09e667u ^ worldSeedBits;
  double r = 0;
  D3 dv;
  constexpr double TAU = 6.283185307179586;
  for (int c = 0; c < 8; c++) {
    const int a = c & 1, b = c >> 1 & 1, d = c >> 2;
    const uint32_t h =
        hash(s ^ hash(uint32_t(x + a) + 0x9e3779b9u) ^ hash(uint32_t(y + b) + 0x85ebca6bu) ^ hash(uint32_t(z + d) + 0xc2b2ae35u));
    const D3 q{ u[0] - a - (h & 1023) / 1023.0, u[1] - b - (h >> 10 & 1023) / 1023.0, u[2] - d - (h >> 20 & 1023) / 1023.0 };
    const double wt = (a ? w[0] : 1 - w[0]) * (b ? w[1] : 1 - w[1]) * (d ? w[2] : 1 - w[2]), ph = TAU * dot(q, across);
    r += wt * std::cos(ph);
    dv = dv - across * (wt * std::sin(ph) * TAU * FREQ[k]);
  }
  if (slope) *slope = dv;
  return r;
}

// A waterfall: where a stream runs over a bluff into a river. n: the lip, f: the way the water falls, r: to its right, top:
// height of the bluff, run: metres from the lip to the middle of the river. At most one on each local map, found by findFall().
// `falls` are the ones near you
struct Fall {
  D3 n, f, r;
  double top = 0, run = 0;
  bool is = false;
};

inline std::vector<Fall> falls;

inline double smin(double a, double b, double k) {
  const double h = std::clamp(0.5 + 0.5 * (b - a) / k, 0.0, 1.0);
  return b + (a - b) * h - k * h * (1 - h);
}

// the ground round a waterfall (fallShape in planetground.glsl). u: metres down the stream from the lip, v: across, b1, b2: two
// octaves of bumps
inline double fallShape(double y, double u, double v, double b1, double b2, double top, double run) {
  const double uu = u - 0.016 * v * v + 1.3 * b1 + 0.45 * b2, side = 1 - step(15, 40, std::hypot(std::min(u, 0.0) * 0.8, v)),
               t = std::clamp(uu / 2.6, 0.0, 1.0);
  const double w = v + 0.9 * std::sin(std::min(u, 0.0) * 0.28), ground = std::max(y, top + 0.5 * b1 + 0.02 * std::max(-u, 0.0)),
               up = y + (ground - y) * side - 0.50 * step(2.1, 0.8, std::fabs(w)) * step(-22, -15, u) * side;
  const double a = std::hypot(u - std::clamp(u, 2.5, run), v),
               low = smin(y, -1.6 + 0.09 * std::max(0.0, a - 2.2) * std::max(0.0, a - 2.2), 0.6),
               prof = 1 - 0.56 * step(0, 0.34, t) - 0.44 * step(0.62, 1, t);
  return low + (up - low) * prof;
}

inline bool fallLocal(const Fall& q, D3 n, double& u, double& v) {
  const D3 d = n - q.n;
  if (dot(d, d) > (46 / R) * (46 / R)) return false;
  u = dot(d, q.f) * R;
  v = dot(d, q.r) * R;
  return true;
}

// rivers run in some regions only
inline double riverGate(D3 n) {
  return wild ? step(-0.16, 0.0, 0.7 * noise(1, n) + 0.4 * noise(2, n)) : step(0.27, 0.41, 0.7 * noise(2, n) + 0.4 * noise(3, n));
}

// the swamps of the survival planet: level wet ground with pools (swampOf in planetground.glsl)
inline double swamp(D3 n, double raw) { return wild ? step(0.26, 0.40, noise(25, n)) * step(4, 9, raw) : 0; }

// the moon's ground (moonAt and craters in planetground.glsl)
inline double craters(int k, D3 n) {
  const D3 v = n * FREQ[k];
  const double b[3] = { std::floor(v.x - 0.5), std::floor(v.y - 0.5), std::floor(v.z - 0.5) },
               u[3] = { v.x - b[0], v.y - b[1], v.z - b[2] };
  double r = 0;
  const int i[3] = { (int)b[0], (int)b[1], (int)b[2] };
  for (int c = 0; c < 8; c++) {
    const int o[3] = { c & 1, c >> 1 & 1, c >> 2 };
    const uint32_t h = hash(seedOf(k) ^ hash(uint32_t(i[0] + o[0]) + 0x9e3779b9u) ^ hash(uint32_t(i[1] + o[1]) + 0x85ebca6bu) ^
                            hash(uint32_t(i[2] + o[2]) + 0xc2b2ae35u)),
                   g = hash(h + 0x9e3779b9u);
    if ((g & 255) > 150) continue;
    const double d[3] = { u[0] - o[0] - (h & 1023) / 1023.0, u[1] - o[1] - (h >> 10 & 1023) / 1023.0,
                          u[2] - o[2] - (h >> 20 & 1023) / 1023.0 },
                 t = (g >> 8 & 1023) / 1023.0, age = 0.25 + 0.75 * (g >> 18 & 1023) / 1023.0, rr = 0.09 + 0.22 * t * t,
                 s = (d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) / (rr * rr);
    if (s >= 2.56) continue;
    const double rad = rr * (isSolid(body) ? RMOON : R) / FREQ[k], big = step(400, 3000, rad),
                 D = 0.28 + (0.13 - 0.28) * big, w = (2.56 - s) / 1.56;
    r += rad * age * (s < 1 ? (D + 0.06) * s - D + 0.07 * big * std::exp(-28 * s) : 0.06 * w * w);
  }
  return r;
}

// the same numbers stand in planetground.glsl
constexpr double GREATS[14][4] = {
  { 0.3928031, 0.9179325, -0.0557287, 0.1640379 },   { -0.5385133, 0.7494317, 0.3851695, 0.0473186 },
  { 0.0903765, 0.6266818, -0.7740168, 0.0820189 },   { 0.7317730, 0.5011141, 0.4619447, 0.0347003 },
  { -0.9206504, 0.3454828, 0.1817815, 0.1356467 },   { 0.6076446, 0.1343485, -0.7827634, 0.0599369 },
  { -0.1989706, 0.1358773, 0.9705401, 0.0283912 },   { -0.6976649, -0.1260910, -0.7052409, 0.1041009 },
  { 0.8922973, -0.1266816, 0.4333098, 0.0394322 },   { -0.8770683, -0.3749702, 0.3002474, 0.0694006 },
  { 0.6032677, -0.5634746, -0.5644151, 0.1924290 },  { 0.0128231, -0.6665674, 0.7453344, 0.0441640 },
  { -0.5661709, -0.8124997, -0.1389057, 0.0914826 }, { 0.3675535, -0.9190331, -0.1424172, 0.0315457 }
};

// another moon has fewer of them, and they lie elsewhere (sys.look)
inline D3 lookTurned(D3 v) {
  const int c = sys.look, k = c >> 6 & 3;
  if (k == 1) v = { v.y, v.z, v.x };
  else if (k == 2) v = { v.z, v.x, v.y };
  return { c & 8 ? -v.x : v.x, c & 16 ? -v.y : v.y, c & 32 ? -v.z : v.z };
}

inline double greatCraters(D3 n) {
  double r = 0;
  const int many = sys.look ? sys.look >> 18 & 15 : 14;
  const double scale = RB[1];
  for (int i = 0; i < many; i++) {
    const double* G = GREATS[i];
    const D3 v = n - lookTurned({ G[0], G[1], G[2] });
    const double s = dot(v, v) / (G[3] * G[3]), rad = G[3] * scale;
    if (s >= 2.9) continue;
    if (s < 1) {
      const double q = s * s * s;
      r += rad * (-0.105 + 0.15 * q - 0.0055 * std::sin(q * 18.85) + 0.055 * std::exp(-26 * s));
    } else {
      const double w = (2.9 - s) / 1.9;
      r += rad * 0.045 * w * w;
    }
  }
  return r;
}

// How far a loose rock is from being a ball, in its radii: 0 to ROCKTOP. Three octaves, the same three as in planetground.glsl
constexpr double ROCKTOP = 0.36;
inline double rockShape(D3 n) { return 0.18 + 0.20 * noise(0, n) + 0.085 * noise(1, n) + 0.026 * noise(2, n); }

inline double rockHeight(D3 n, bool broad) {
  static constexpr int C[8] = { 4, 5, 6, 15, 16, 17, 18, 19 };
  double y = R * rockShape(n);
  for (int c = 0; c < (broad ? 6 : 8); c++) y += (c < 2 ? 0.55 : 1) * craters(C[c], n);
  if (!broad) {
    const double A[4] = { 0.30, 0.09, 0.045, 0.012 };
    for (int k = 0; k < 4; k++) y += A[k] * noise(7 + k, n);
  }
  return y;
}

inline double moonHeight(D3 n, bool broad) {
  if (body == ROCK) return rockHeight(n, broad);
  static constexpr int C[11] = { 4, 5, 6, 15, 16, 17, 18, 19, 20, 21, 22 };
  const double a = noise(0, n), b = noise(1, n), n2 = noise(2, n), n3 = noise(3, n),
               m = step(-0.06, 0.34, 0.50 * a + 0.50 * b + 0.34 * n2 + 0.17 * n3);
  double y = 260 * a + 130 * b + (55 * n2 + 18 * n3) * (1 - 0.7 * m) - 260 * m + greatCraters(n);
  for (int c = 0; c < (broad ? 7 : 11); c++) y += craters(C[c], n) * (c < 3 ? 1 - 0.75 * m : c < 5 ? 1 - 0.4 * m : 1);
  if (!broad) {
    const double A[4] = { 0.30, 0.09, 0.045, 0.012 };
    for (int k = 0; k < 4; k++) y += A[k] * noise(7 + k, n);
  }
  return y + MOONUP;
}

// 1 in the pool of an oasis, less up its banks: round hollows, one now and then in the lattice of octave 26 (oasisAt in
// planetground.glsl)
inline double oasis(D3 n) {
  const double v = noise(26, n) + 0.12 * noise(6, n);
  return step(0.30, 0.62, v);
}

// What grows and lies in a place, worked out from how far north or south it is and from two broad patterns, warmth and rain
// (climeAt in planetground.glsl, the same sums). Each 0 to 1; where all are 0 there are green fields
struct Clime {
  double desert = 0, jungle = 0, blossom = 0, cold = 0;
};

inline Clime clime(D3 n) {
  if (body) return {};
  if (wild) {
    Clime c;
    c.cold = step(0.80, 0.90, std::fabs(n.y) + 0.06 * noise(24, n));
    c.blossom = step(0.34, 0.46, noise(24, n)) * (1 - c.cold);
    return c;
  }
  const double lat = std::fabs(n.y), heat = 1.10 - 1.45 * lat + 0.95 * noise(24, n) + 0.01 * sys.heat, rain = noise(25, n) + 0.01 * sys.rain;
  Clime c;
  c.cold = step(-0.15, -0.45, heat);
  const double hot = step(0.22, 0.46, heat);
  c.desert = step(0.10, 0.26, rain + 0.12 * hot) * (1 - c.cold);
  const double wet = step(0.02, -0.14, rain);
  c.jungle = wet * hot;
  c.blossom = wet * (1 - hot) * (1 - c.cold);
  return c;
}

// how far the top of the ice stands over the sea. Frozen water is ground to everything: you walk on it (earthAt)
constexpr double ICE = 0.06;

// Tectonic landforms on the survival planet (survival_tectonics.inc fills these from the sandbox plate model). Each
// arc is a plate boundary on the unit sphere: start and end directions, style 0 convergent / 1 divergent / 2
// transform, height and width as fractions of R, and the side (+1/-1) of the overriding plate for convergent arcs.
// scarp, scarpCentre and scarpSpan are the fresh ground offset grown by large earthquakes on this boundary (a
// thrust/normal scarp or a transform pressure ridge and furrow), localised along the arc. planetground.glsl has the
// same function (tectonicLift).
constexpr int ARCS = 16;
constexpr double TECTONIC_SCARP_WIDTH = 0.005;  // scarp transition half-width / R
struct TectonicArc {
  D3 a, b;
  double style = 0, amp = 0, width = 0, side = 1;
  double scarp = 0, scarpCentre = 0.5, scarpSpan = 0.15;
};
inline int tectonicArcCount = 0;
inline TectonicArc tectonicArcs[ARCS];
// Volcanoes of the survival planet (survival_tectonics.inc fills these from the sandbox volcano module): centre
// direction, kind (0 shield, 1 stratovolcano), cone radius / R, height / R, crater radius / cone radius, summit
// depression depth / R. planetground.glsl has the same shape function.
constexpr int VOLCANOES = 12;
struct Volcano {
  D3 c;
  double kind = 0, radius = 0, height = 0, crater = 0.1, depression = 0;
};
inline Volcano volcanoes[VOLCANOES];
inline int volcanoCount = 0;
inline double tectonicLift(D3 n, D3& og) {
  if (!wild || (tectonicArcCount <= 0 && volcanoCount <= 0)) return 0.0;
  double lift = 0.0;
  D3 grad;
  auto bell = [](double x, double c, double s, double& d) {
    const double q = (x - c) / s, e = std::exp(-q * q);
    d = -2.0 * q / s * e;
    return e;
  };
  for (int k = 0; k < tectonicArcCount && k < ARCS; k++) {
    const TectonicArc& t = tectonicArcs[k];
    const D3 cr = cross(t.a, t.b);
    const double cl = std::sqrt(dot(cr, cr));
    if (!(cl > 1e-9)) continue;
    const D3 v = cr * (1.0 / cl), t0 = cross(v, t.a);
    const double L = std::atan2(dot(t.b, t0), dot(t.b, t.a));
    if (!(L > 1e-6)) continue;
    const double al = std::atan2(dot(n, t0), dot(n, t.a));
    if (!(al > 0.0) || !(al < L)) continue;
    const double margin = std::min(0.12 * L, 0.45), wa = step(0.0, margin, al), wb = step(0.0, margin, L - al), wIn = wa * wb;
    if (!(wIn > 0.0)) continue;
    const double across = std::asin(std::clamp(dot(n, v), -1.0, 1.0));
    const double cosA = std::max(std::sqrt(std::max(0.0, 1.0 - dot(n, v) * dot(n, v))), 1e-3);
    const D3 acrossDir = v * (1.0 / cosA);
    if (t.width > 1e-6) {
      const double u = across / t.width;
      double f = 0.0, df = 0.0, d1, d2, d3;
      if (t.style < 0.5) {
        const double x = u * t.side;
        const double ridge = bell(x, 0.55, 0.50, d1), foot = bell(x, 1.45, 0.80, d2), trench = bell(x, -0.40, 0.38, d3);
        f = ridge + 0.30 * foot - 0.50 * trench;
        df = (d1 + 0.30 * d2 - 0.50 * d3) * t.side;
      } else if (t.style < 1.5) {
        const double au = std::fabs(u), su = u < 0.0 ? -1.0 : 1.0;
        const double rift = bell(u, 0.0, 0.38, d1), sh = bell(au, 0.95, 0.50, d2);
        f = -0.55 * rift + 0.35 * sh;
        df = -0.55 * d1 + 0.35 * d2 * su;
      } else {
        const double au = std::fabs(u), su = u < 0.0 ? -1.0 : 1.0;
        const double tr = bell(u, 0.0, 0.28, d1), sh = bell(au, 0.70, 0.45, d2);
        f = -0.15 * tr + 0.10 * sh;
        df = -0.15 * d1 + 0.10 * d2 * su;
      }
      const double A = t.amp * R;
      lift += A * wIn * f;
      const double tIn = std::clamp(al / margin, 0.0, 1.0), tOut = std::clamp((L - al) / margin, 0.0, 1.0);
      const double dwIn = (6.0 * tIn * (1.0 - tIn) / margin) * wb - wa * (6.0 * tOut * (1.0 - tOut) / margin);
      grad = grad + acrossDir * (A * wIn * df / t.width) + t0 * (A * f * dwIn);
    }
    // Fresh scarp from large earthquakes: a step across the boundary (thrust/normal) or a pressure ridge and furrow
    // (transform), localised around scarpCentre along the arc.
    if (t.scarp > 0.0) {
      const double spanAng = std::max(t.scarpSpan, 1e-4) * L, off = al - t.scarpCentre * L;
      const double fade = std::max(0.30 * spanAng, 0.02 * L);
      const double waS = step(0.0, fade, spanAng + off), wbS = step(0.0, fade, spanAng - off), wS = waS * wbS;
      if (wS > 0.0) {
        const double uS = across / TECTONIC_SCARP_WIDTH;
        double fS = 0.0, dfS = 0.0;
        if (t.style < 1.5) {
          const double x = uS * t.side, tt = std::clamp((x + 1.0) * 0.5, 0.0, 1.0);
          const double st = tt * tt * (3.0 - 2.0 * tt) - 0.5;
          if (t.style < 0.5) {
            fS = st;
            dfS = 3.0 * tt * (1.0 - tt) * t.side;
          } else {
            fS = -st;
            dfS = -3.0 * tt * (1.0 - tt) * t.side;
          }
        } else {
          double d1, d2;
          const double r1 = bell(uS, 0.9, 0.55, d1), r2 = bell(uS, -0.9, 0.55, d2);
          fS = 0.6 * (r1 - r2);
          dfS = 0.6 * (d1 - d2);
        }
        const double AS = t.scarp * R;
        lift += AS * wS * fS;
        const double tS1 = std::clamp((spanAng + off) / fade, 0.0, 1.0), tS2 = std::clamp((spanAng - off) / fade, 0.0, 1.0);
        const double dwS = (6.0 * tS1 * (1.0 - tS1) / fade) * wbS - waS * (6.0 * tS2 * (1.0 - tS2) / fade);
        grad = grad + acrossDir * (AS * wS * dfS / TECTONIC_SCARP_WIDTH) + t0 * (AS * fS * dwS);
      }
    }
  }
  // Volcano cones: concave flanks from the angle of repose, a bowl crater at the summit and, after a caldera
  // collapse, a deep circular basin. planetground.glsl volcanoLift sums the same shape.
  for (int k = 0; k < volcanoCount && k < VOLCANOES; k++) {
    const Volcano& v = volcanoes[k];
    if (!(v.radius > 1e-6) || !(v.height > 0.0)) continue;
    const double ang = std::acos(std::clamp(dot(n, v.c), -1.0, 1.0)), u = ang / v.radius;
    if (!(u >= 0.0) || u >= 1.0) continue;
    const double uc = std::clamp(v.crater, 0.02, 0.65);
    double f = 0.0, df = 0.0;
    if (u < uc) {
      const double q = u / uc, drop = std::min(v.depression / std::max(v.height, 1e-6), 2.5);
      f = 1.0 - drop * (1.0 - q * q);
      df = 2.0 * drop * q / uc;
    } else {
      const double s = (u - uc) / (1.0 - uc), rem = std::max(0.0, 1.0 - s);
      f = rem * std::sqrt(rem);
      df = -1.5 * std::sqrt(rem) / (1.0 - uc);
    }
    const double A = v.height * R;
    lift += A * f;
    D3 toward = v.c - n * dot(n, v.c);
    const double tl = std::sqrt(dot(toward, toward));
    if (tl > 1e-9) grad = grad - toward * (A * df / (v.radius * tl));
  }
  grad = grad - n * dot(grad, n);
  og = og + grad;
  return lift;
}

// height of the untouched ground over the sea (m). broad: without the small bumps. bare: without waterfalls
inline double height(D3 n, bool broad = false, bool bare = false) {
  if (columnWorld()) {
    const block::BlockCol v = Column::of(n).land();
    return v.hi > 0 && v.over != block::M_PINE && v.over != block::M_CHARRED && v.over != block::M_GRASS &&
                   v.over != block::M_BURNING && above > v.hi - 0.6 ? v.hi : v.h;
  }
  if (body) return moonHeight(n, broad);
  double erg = 0;
  // g: slope of raw, og: of y, per radius, as o.g in earthAt; only the gullies use them
  constexpr double APLANET[7] = { 170.667, 85.333, 42.667, 21.333, 28, 10, 3 };
  const double* A = wild ? AWILD : APLANET;
  double raw = wild ? WLAND : sys.raise, o[7];
  D3 go[7], g;
  for (int k = 0; k < 7; k++) {
    raw += A[k] * (o[k] = noise(k, n, &go[k]));
    g = g + go[k] * A[k];
  }
  double high = 0;
  // coves
  {
    D3 gc;
    const double c = noise(22, n, &gc), q = std::sqrt(c * c + 0.01), cv = 9 * (0.33 - q), ex = std::exp(-raw * raw / 300);
    g = g * (1 - cv * ex * raw / 150) - gc * (9 * ex * c / q);
    raw += cv * ex;
  }
  const double v16 = raw * raw / 16, e = 1.2 * std::exp(-v16);
  double y = raw * (1 + e);
  D3 og = g * (1 + e * (1 - 2 * v16));
  double y0 = y;
  if (raw > 0) {
    // the last part: no step where land meets sea
    {
      const double t = std::tanh(y / 8), ex = std::exp(std::min((raw - 90) / 15, 40.0)), k = 1 - t * t;
      y = 8 * t + 0.06 * raw + 7.5 * std::log(1 + ex) - 0.0185676 * std::exp(-2 * raw);
      og = og * k + g * (0.06 + 0.5 * ex / (1 + ex) + 0.0371352 * std::exp(-2 * raw));
    }
    auto rise = [](double a, double b, double x, double& d) {
      const double t = std::clamp((x - a) / (b - a), 0.0, 1.0);
      d = 6 * t * (1 - t) / (b - a);
      return t * t * (3 - 2 * t);
    };
    if (raw > 12) {
      const double w = 0.85 * o[3] + 0.35 * o[2];
      const D3 wg = go[3] * 0.85 + go[2] * 0.35;
      double d1, d2;
      const double k1 = rise(-0.06, 0.50, w, d1), k2 = rise(12, wild ? 34 : 48, raw, d2), m = k1 * k2;
      if (m > 0) {
        // mountains
        auto ridge = [](double v, D3 gv, D3& gr) {
          const double q = std::sqrt(v * v + 0.0025), r = 1 - q;
          gr = gv * (-2 * r * v / q);
          return r * r;
        };
        D3 g23, ga, gb, gc, gd;
        const double n23 = noise(23, n, &g23);
        const double a = ridge(n23, g23, ga), b = ridge(o[4], go[4], gb), c = ridge(o[5], go[5], gc), d = ridge(o[6], go[6], gd),
                     big = wild ? WMOUNT : 1, h = big * (30 + 520 * a + 290 * a * b + 120 * b * c + 46 * c * d + 14 * d);
        y += m * h;
        og = og + (ga * (520 + 290 * b) + gb * (290 * a + 120 * c) + gc * (120 * b + 46 * d) + gd * (46 * c + 14)) * (m * big) +
             (wg * (d1 * k2) + g * (k1 * d2)) * h;
        high = m;
      }
    }
    const Clime w = clime(n);
    // hills on the plain (earthAt)
    if (raw > 8) {
      double ds;
      const double less = 1 - 0.72 * w.desert - 0.45 * w.jungle, s = rise(8, 28, raw, ds) * less, a = o[4] + 1, b = o[5] + 1,
                   c = o[6] + 1, big = wild ? WHILL : 1, h = big * (26 * a * a + 10 * b * b + 3 * c * c);
      y += s * h;
      og = og + (go[4] * (52 * a) + go[5] * (20 * b) + go[6] * (6 * c)) * (s * big) + g * (h * ds * less);
    }
    if (w.desert > 0) {  // tablelands, the canyons that cut them, and dunes between (earthAt)
      double dt, dr;
      D3 gt = go[4] * 0.8 + go[3] * 0.5;
      const double in_ = rise(16, 30, raw, dr), tab = rise(-0.04, 0.14, 0.8 * o[4] + 0.5 * o[3], dt),
                   up = 46 * w.desert * (1 - high);
      y += up * in_ * tab;
      og = og + (gt * (dt * in_) + g * (dr * tab)) * up;
      if (tab > 0 && in_ > 0 && y > 12) {
        D3 gc;
        const double v = noise(27, n, &gc) + 0.10 * o[5], l0 = std::max(std::sqrt(dot(gc, gc)), 0.5 * FREQ[27]),
                     d = std::fabs(v) * R / l0, p = std::clamp((d - 7 + 6 * o[6]) / 36, 0.0, 1.0);
        if (p < 1) {
          const double TAU = 6.283185307179586, st = p - 0.45 * std::sin(TAU * 4 * p) / (TAU * 4),
                       dst = (1 - 0.45 * std::cos(TAU * 4 * p)) * (p > 0 ? 1 / 36.0 : 0), bed = 7 + 0.12 * y,
                       k = w.desert * step(0, 0.35, tab * in_), deep = std::max(0.0, y - bed);
          y -= k * deep * (1 - st);
          og = og * (1 - k * (1 - st) * 0.88) + (gc + go[5] * 0.10) * (k * deep * dst * (v < 0 ? -1 : 1) * R / l0);
        }
      }
      erg = w.desert * (1 - high) * (1 - step(0, 0.5, tab * in_)) * step(5.5, 9, y);
      if (erg > 0) {
        const double q = std::sqrt(o[6] * o[6] + 0.006), r = 1 - q;
        y += erg * 12 * r * r;
        og = og - go[6] * (erg * 24 * r * o[6] / q);
      }
    }
    // gullies (earthAt)
    {
      constexpr int GK[4] = { 6, 7, 8, 9 };
      constexpr double GPLANET[4] = { 16.0, 5.0, 1.6, 0.5 };
      const double* GA = wild ? GWILD : GPLANET;
      const double amt = (0.35 + 0.65 * high) * (0.35 + 0.65 * step(-0.4, 0.4, noise(11, n))) * (1 - erg);
      for (int i = 0; i < 4; i++) {
        const D3 gt = og - n * dot(og, n);
        const double sl = std::sqrt(dot(gt, gt)) / R, st = amt * step(6, 20, y) * step(0.08, 0.35, sl);
        if (st <= 0) continue;
        D3 gv;
        const double v = gully(GK[i], n, unit(cross(n, gt)), &gv), q = std::sqrt(v * v + 0.02);
        y += st * GA[i] * (0.5 - q);
        og = og - gv * (st * GA[i] * v / q);
      }
    }
    y0 = y;
    if (wild) {  // wetAt: broad valleys round the rivers, and swamps
      const double gate = riverGate(n);
      if (gate > 0 && y > 3.2) {
        D3 g;
        const double v = noise(21, n, &g), l = std::max(std::sqrt(dot(g, g)), 0.5 * FREQ[21]), d = std::fabs(v) * R / l;
        y += (3.2 + 0.10 * (y - 3.2) - y) * gate * step(105, 22, d);
      }
      const double s = swamp(n, raw) * (1 - high);
      y += (0.22 + 0.55 * o[6] + 0.40 * o[5] - y) * s;
    }
    for (int i = 0; i < 2; i++) {  // riverAt: rivers, then the creeks of wet land
      const double gate = i ? std::max(w.jungle, w.blossom) : riverGate(n);
      if (y < -1.5 || y > 40 || gate <= 0) continue;
      D3 g;
      const int k = i ? 26 : 21;
      const double v = noise(k, n, &g), l = std::max(std::sqrt(dot(g, g)), 0.5 * FREQ[k]), d = std::fabs(v) * R / l,
                   over = std::max(0.0, y - 11),
                   bed = -(i ? 0.6 : 1.1) + 0.35 * (std::sqrt(d * d + 9) - 3) + over * 1.1 + 30 * (1 - gate),
                   h = std::clamp(0.5 + 0.5 * (bed - y) / 0.8, 0.0, 1.0);
      y = bed + (y - bed) * h - 0.8 * h * (1 - h);
    }
  }
  // earthAt
  if (raw > 6 && y < 30) {
    const Clime cw = clime(n);
    const double de = std::max(cw.desert, cw.cold);
    if (de > 0.5) {
      const double p = oasis(n) * step(0.5, 0.9, de) * step(30, 20, y) * step(6, 18, raw);
      if (p > 0) {
        y += ((cw.cold > cw.desert ? -3.6 : -1.3) - y) * p;
        y0 = 9;
      }
    }
  }
  // dunes
  if (raw > 0 && y0 < 7.2 && y > 1.2) {
    const double w = step(1.2, 3.0, y) * (1 - step(5.2, 7.2, y0)) * step(-0.30, 0.05, noise(3, n) - 0.6 * noise(2, n));
    if (w > 0) {
      const double q = noise(7, n), r = 1 - std::sqrt(q * q + 0.004);
      y += w * (3.6 * r * r - 1.1);
    }
  }
  // plate boundaries: mountains over subduction zones, trenches beside them, rift valleys and transform troughs
  y += tectonicLift(n, og);
  if (!bare)
    for (const Fall& q : falls) {
      double u, v;
      if (fallLocal(q, n, u, v)) {
        y = fallShape(y, u, v, noise(9, n), noise(10, n), q.top, q.run);
        break;
      }
    }
  // lakes, rivers and the edge of the sea in the cold land (earthAt)
  auto frozen = [&](double h) { return h < ICE && raw > -22 + 10 * o[5] && clime(n).cold + 0.10 * o[6] > 0.6 ? ICE : h; };
  if (broad) return frozen(y);
  const double L = step(1, 6, y), B[4] = { 0.60 * L, 0.03 + 0.14 * L, 0.08, 0.015 + 0.01 * L };
  const double crag = 1 + 3.5 * high;
  for (int k = 0; k < 4; k++) y += B[k] * (k < 1 ? crag : 1) * noise(7 + k, n);
  return frozen(y);
}

// chart squares across one face of the cube: 960 on the planet at 600000 m, so a chart stays about 980 m; 51 on the moon;
// 8 on the 3000 m survival planet; 32 on the outer worlds
constexpr int CHART_M_MOON = 51;
inline int chartSquares() {
  const int home = (int)(ATOMICS_CHART_SQUARES * (worldRadius / ATOMICS_PLANET_REF_RADIUS) + 0.5);
  return wild && !body ? 8
         : body == 0   ? home
         : body == 1   ? (int)std::lround(CHART_M_MOON * sys.moon)
         : body == ROCK ? (int)std::clamp(R / 375, 6.0, 24.0)
         : isSolid(body) ? (int)std::clamp(std::lround(CHART_M_MOON * R / RMOON), 12L, 960L)
                        : 32;
}

// how far from the middle of a chart you can go before it turns over (m): about twice its half width, 950 m at the reference planet
inline double chartSwitch() { return R * 1.935 * std::tan(PI / (4 * chartSquares())); }

// A flat chart that touches the globe. The globe is cut into about 1.2 km squares on the faces of a cube, and each has one chart,
// always the same, so ground that was dug is found again cell for cell.
struct Chart {
  D3 X, N, Z;
  uint64_t id = 0;

  static Chart of(D3 n) {
    // squares of about 980 m on both
    const double a[3] = { std::fabs(n.x), std::fabs(n.y), std::fabs(n.z) };
    const int ax = a[0] >= a[1] && a[0] >= a[2] ? 0 : a[1] >= a[2] ? 1 : 2;
    const double v[3] = { n.x, n.y, n.z }, m = a[ax];
    const int face = ax * 2 + (v[ax] < 0);
    const int M = chartSquares();
    auto bin = [&](double q) { return std::clamp((int)std::floor((std::atan(q) / (PI / 4) * 0.5 + 0.5) * M), 0, M - 1); };
    const int i = bin(v[(ax + 1) % 3] / m), j = bin(v[(ax + 2) % 3] / m);
    double c[3];
    c[ax] = v[ax] < 0 ? -1 : 1;
    c[(ax + 1) % 3] = std::tan(((i + 0.5) / M * 2 - 1) * PI / 4);
    c[(ax + 2) % 3] = std::tan(((j + 0.5) / M * 2 - 1) * PI / 4);
    Chart k;
    k.N = unit({ c[0], c[1], c[2] });
    const D3 h = std::fabs(k.N.x) < 0.75 ? D3{ 1, 0, 0 } : D3{ 0, 0, 1 };
    k.X = unit(h - k.N * dot(h, k.N));
    k.Z = cross(k.X, k.N);
    k.id = uint64_t(face) << 32 | uint64_t(i) << 16 | uint64_t(j) | 1ull << 40 | uint64_t(body & 127) << 41 |
           (body == ROCK ? uint64_t(hash(rock.seed)) << 48 : 0);
    return k;
  }

  D3 dir(double x, double z) const { return unit(N + X * (x / R) + Z * (z / R)); }

  void at(D3 n, double& x, double& z) const {
    const double q = R / dot(n, N);
    x = dot(n, X) * q;
    z = dot(n, Z) * q;
  }

  // the chart's axes, level where n is
  void axes(D3 n, D3& cx, D3& cz) const {
    cx = unit(X - n * dot(X, n));
    cz = cross(cx, n);
  }
};

// must match Planet in shaders/planet.glsl
struct Gpu {
  float X[3], R_, N[3], sea, Z[3], alt, cx[3], y0, cn[3], dark, cz[3], turn, cd[3], shift;
  int32_t win[4], old[4];
  float ring[4], spot[4], from[4];
  // clime: what grows where you are (Clime). knock: the last blast, where and when
  int32_t I[28][3];
  float F[28][3], f[28], D[6][3], kR[6], ph[6];
  int32_t shNow[4], shNext[4];
  float fall[4][12];
  int32_t falls[4];
  float cuts[64][4], clime[4], burn[64][4], fire[4], ice[32][4];
  int32_t ices[4];
  float knock[4], farm[4];
  int32_t farmI[4];
  float props[12][4];
  int32_t propN[4];
  // the outer worlds (shaders/blockmarch.glsl)
  float blockN[12][4], blockT[12][4];
  int32_t blockI[6][4], blockNow[24][4], blockOn[4];
  float worlds[2][4];
  float floors[48][4];  // survival: what stands on the ground there, x, -, z, how far nothing grows; propN[2] of them
  // runtime planet scale: radius, macro growth, detail growth, farm turn; then the seven planet octaves and three cloud octaves;
  // then seasons: spin axis xyz, sin(theta - lag), sin(declination), hour angle, cloud cover, rain;
  // then atmosphere top, Rayleigh scale height, Mie scale height, and reversed-Z near distance
  float build[28];
  // tectonic landforms of the survival planet (tectonicArcs): 16 arcs, four vec4 each (start+style, end+side,
  // height+width, scarp offset+centre+span), and how many are used
  float arc[64][4];
  int32_t arcN[4];
  // volcanoes of the survival planet (volcanoes): 12 vents, two vec4 each (centre+kind, radius+height+crater+depression)
  float volcano[24][4];
  int32_t volcN[4];
  int32_t seed[4];  // world seed, 0 for the default land; XORed into the noise seeds on both sides
  // Solar System sky bodies as camera-relative float directions in the current chart frame (four vec4 each):
  // (direction xyz, sine of angular radius), (albedo rgb, appearance style), (Sun direction xyz, relative flux),
  // (spin axis xyz in chart axes, spin phase).
  int32_t solarCount[4];
  float solar[512][4];
  // solid planets of the home system: x appearance style (0 none, 1 Mercury .. 8 Makemake), y air kind (0 none, 1 Venus dense,
  // 2 Mars thin), z and w spare
  int32_t solid[4];
};

static_assert(sizeof(Gpu) == 7 * 16 + 5 * 16 + 28 * 28 + 6 * 20 + 32 + 208 + 1024 + 32 + 1040 + 528 + 32 + 208 + 384 + 96 + 384 + 16 + 32 + 768 + 112 +
                              64 * 16 + 16 + 24 * 16 + 16 + 16 + 16 + 8192 + 16);

// The trunk of a palm, the same numbers as in shaders/palm.glsl: enough to know how much wood is left beside a notch and what it
// has to carry
struct Palm {
  float H, lean, size, curve;
  bool tall;
  int leaves, nuts;

  static float part(float v) { return v - std::floor(v); }

  Palm(int kind, float y, float size_) : size(size_), tall(kind == 24) {
    const float h[3] = { part(y * 91.7f), part(y * 37.3f), part(y * 53.9f) };
    curve = h[2];
    if (tall) {
      H = size * (5.6f + 3.8f * h[0]);
      lean = size * (0.3f + 2.9f * h[1] * h[1]);
      leaves = 19 + int(h[1] * 5) + 1 + int(part(h[0] * 7) * 4);
      nuts = int(part(h[2] * 11) * 9);
    } else {
      H = size * (0.45f + 1.5f * h[0]);
      lean = size * 0.35f * h[1];
      leaves = 12 + int(h[1] * 4) + int(part(h[0] * 7) * 3);
      nuts = 0;
    }
  }

  // how far it stands out to its side (local x) at height t
  float out(float t) const { return lean * (t * t * (1.6f - 0.6f * t) * (1 - curve) + (2 * t - t * t) * curve); }

  float thick(float t) const {
    const float s = std::max(H * t, 0.f) / size;
    return size * ((tall ? 0.105f : 0.085f) + 0.045f * (1 - t) + (tall ? 0.13f : 0.07f) * std::exp(-s / 0.34f) +
                   0.035f * (float)step(0.35, 0.02, H * (1 - t) / size));
  }

  // the pressure in the wood that is left beside a notch `deep` (share of the thickness) with its mouth at `angle`, from the
  // weight over it (Pa)
  float load(float t, float deep, float angle, float g0 = 9.81f) const {
    const float r = thick(t), left = std::max(0.02f, 1 - deep) * 2 * r,
                wide = 2 * r * std::min(1.f, 2 * std::sqrt(std::max(0.02f, deep * (1 - deep)))), back = r * deep,
                x0 = out(t) - back * std::cos(angle), z0 = -back * std::sin(angle);
    float mx = 0, mz = 0;
    const int n = 12;
    for (int i = 0; i <= n; i++) {
      const float u = t + (1 - t) * (i < n ? (i + 0.5f) / n : 1), kg = i < n
                                                                           ? 720 * 3.1416f * thick(u) * thick(u) * H * (1 - t) / n
                                                                           : size * size * size * (5.5f * leaves + 1.6f * nuts);
      mx += kg * g0 * (out(u) - x0);
      mz += kg * g0 * -z0;
    }
    return std::hypot(mx, mz) * 6 / (std::max(wide, 0.3f * r) * left * left);
  }
};

// The trunk of a tree of shaders/broad.glsl: broadOf there has the same numbers
struct Bole {
  float fork = 0, limb = 0, thick = 0, top = 0, r = 0;  // where the crown starts, its limbs, radius of the trunk, whole height, how far the crown reaches
  bool tall = false, tubes = false;
  float lean[2] = {};  // how a trunk that is no tube leans and bends: boleOf() in shaders/broad.glsl

  Bole(int kind, int breed, float y, float size) {
    auto part = [](float v) { return v - std::floor(v); };
    const float hy = part(y * 37.3f), hz = part(y * 53.9f);
    tall = kind == 32 && size > 1.7f;
    if (tall) size = 0.85f + 0.7f * (size - 2), breed = 1;
    const float a = size * (0.88f + 0.24f * hy);
    float lift = 0.8f;
    switch (kind) {
      case 26: fork = 1.5f + 0.5f * hz, limb = 3.2f, thick = 0.19f, lift = 0.62f; break;
      case 27: fork = 1.6f + 0.7f * hz, limb = 2.8f, thick = 0.14f; break;
      case 28:
        fork = 2.4f + 0.9f * hz, limb = 3.9f, thick = 0.25f;
        if (breed == 1) fork = 2.0f + 0.6f * hz, limb = 3.7f, thick = 0.31f;
        else if (breed == 2) fork = 9 + 2 * hz, limb = 2.3f, thick = 0.21f;
        else if (breed == 3) fork = 2.7f + hz, limb = 3.9f, thick = 0.20f;
        else if (breed == 4) fork = 3 + hz;
        else if (breed == 6) fork = 5.2f + 1.4f * hz, limb = 2.9f, thick = 1.15f;
        else if (breed == 7) fork = 1.1f + 0.5f * hz, limb = 2.5f;
        break;
      case 29: fork = 7.5f + 2.5f * hz, limb = 4.6f, thick = 0.36f, lift = 0.52f; break;
      case 30: fork = 3.6f + 1.2f * hz, limb = 2.5f, thick = 0.12f, lift = 1.0f; break;
      case 32: fork = tall ? 44 + 18 * hz : 8.5f + 4.5f * hz, thick = tall ? 1.12f : 0.17f; break;
      case 33: fork = 7 + 2.6f * hz, thick = 0.55f; break;
      default: fork = 2.6f + 2.6f * hz, thick = 0.22f; break;
    }
    fork *= a, limb *= a, thick *= a;
    tubes = kind >= 32;
    if (tubes) limb = 0.2f * fork, top = fork, r = tall ? 0.12f * fork : 0.16f * fork;
    else top = fork + limb * (0.75f * std::sin(lift) + 0.5f), r = 0.8f * limb;
    if (tubes) return;
    const float hx = std::min(part(y * 91.7f), 0.999f) + (float)breed,
                wild = kind == 28 && breed == 7                   ? 0.9f
                       : kind == 28 && (breed == 2 || breed == 6) ? 0.06f
                       : kind < 28                                ? 0.75f
                       : kind == 30                               ? 0.12f
                                                                  : 0.30f;
    uint32_t v[3] = { 1, uint32_t(int(hx * 65521.f) + 7 * int(hz * 8191.f)), 921 };  // pcg() in shaders/common.glsl
    for (auto& x : v) x = x * 1664525u + 1013904223u;
    v[0] += v[1] * v[2], v[1] += v[2] * v[0], v[2] += v[0] * v[1];
    for (auto& x : v) x ^= x >> 16;
    v[0] += v[1] * v[2], v[1] += v[2] * v[0];
    for (int i = 0; i < 2; i++) lean[i] = (float(v[i] >> 8) / 16777216.f - 0.5f) * wild;
  }

  // how far the middle of the trunk is from over its foot, in the frame of the tree
  void bent(float y, float& x, float& z) const {
    if (tubes) {
      x = 0.02f * fork * std::sin(3 * std::clamp((y + 0.08f) / fork, 0.f, 1.f)), z = 0;
      return;
    }
    const float len = fork + 0.10f, u = std::clamp((y + 0.10f) / len, 0.f, 1.f), k = len * u * (1 - 0.65f * u);
    x = k * lean[0], z = k * lean[1];
  }

  float at(float y) const { return thick * (tubes ? std::max(0.f, 1.02f - y / fork) : 1.1f - 0.3f * std::min(1.f, y / fork)); }
};

// a notch: height (0 to 1 up a palm, metres up another tree), depth as a share of the thickness (1: felled; for what is more see
// shaders/broad.glsl), which side
struct Cut {
  float at = 0, deep = 0, side = 0;
};

// a tree that burns or has burnt: how hard, how much of it, how far up the flames are; place: in the table of trees, -1: not near
struct Burn {
  float heat = 0, done = 0, up = 0;
  bool lit = false, fell = false;
  int kind = 28, place = -1;
  float y = 0, size = 1;
  D3 n{};
};

// The trees. Each stands in a square of 4.8 m of a grid on the faces of a cube, so it belongs to the globe and not to a chart.
// Those round you are kept in a ring of 256 x 256 squares; moving on, only new squares are worked out, the nearest first, a few
// hundred a frame. Farmland on gentle ground between the coast and the hills, where no woods stand (farmIn, farmOf in
// planetground.glsl): plots of 12 by 16 tree places, a crop on each
constexpr int PLOTX = 12, PLOTZ = 16;

// farming country: a few broad valleys far apart (ruralOf in planetground.glsl)
inline double rural(D3 n) { return wild ? 0 : step(0.0, 0.12, 0.62 * noise(3, n) + 0.52 * noise(4, n)); }

// a plot left to grass and trees
inline bool fallow(int i, int j, int face) {
  const uint32_t h = hash(hash(uint32_t(i / PLOTX) * 0x9e3779b9u) ^ hash(uint32_t(j / PLOTZ) + 0x85ebca6bu) ^ uint32_t(face));
  return (h >> 18 & 255) < 96;
}

inline double farm(D3 n, double y) {
  const Clime c = clime(n);
  const double m = (1 - c.desert) * (1 - c.jungle) * (1 - c.blossom) * (1 - c.cold) * step(10, 13, y) * (1 - step(55, 70, y));
  const double r = m <= 0 ? 0 : rural(n);
  return r <= 0 ? 0 : m * r * (1 - step(-0.10, 0.05, noise(5, n) + 0.5 * noise(6, n)));
}

// old groves of redwoods, in the mild climate only
inline double grove(D3 n) {
  const Clime c = clime(n);
  const double mild = (1 - c.desert) * (1 - c.jungle) * (1 - c.blossom) * (1 - step(0.2, 0.5, c.cold));
  const D3 m{ n.z, n.x, n.y };
  return mild <= 0 ? 0 : mild * step(-0.04, 0.08, noise(4, m) + 0.45 * noise(6, m));
}

inline double grade(D3 n) {
  const D3 h = std::fabs(n.x) < 0.75 ? D3{ 1, 0, 0 } : D3{ 0, 0, 1 }, x = unit(h - n * dot(h, n)), z = cross(x, n);
  const double e = 3 / R;
  return std::hypot(height(unit(n + x * e), true) - height(unit(n - x * e), true),
                    height(unit(n + z * e), true) - height(unit(n - z * e), true)) /
         6;
}

// wheat, lavender, young green rows, ploughed, stubble with bales
inline int cropOf(int i, int j, int face) {
  const uint32_t h = hash(hash(uint32_t(i / PLOTX) * 0x9e3779b9u) ^ hash(uint32_t(j / PLOTZ) + 0x85ebca6bu) ^ uint32_t(face)) &
                     255;
  return h < 76 ? 0 : h < 112 ? 1 : h < 160 ? 2 : h < 190 ? 3 : 4;
}

inline bool (*cleared)(D3) = nullptr;  // the survival game: does something of it stand there? (survival.h)

struct Wood {
  // cuts: palms somebody chopped, by face and square, so they stay as they are. placed: which tree stands at each place of the
  // table. now: hand the table over at once
  static inline int M = (int)(ATOMICS_WOOD_SQUARES * (RPLANET / ATOMICS_PLANET_REF_RADIUS) + 0.5);  // 195000 at 600000 m: a tree square stays about 4.8 m; 976 on the survival planet
  int SIDE = 256;
  double reach = 590;

  struct Tree {
    int face = -1, i = 0, j = 0, kind = -1, breed = 0;  // breed: breedOf in shaders/tree.glsl; redwoods are known by their size
    D3 n;
    float y = 0, size = 1;
    float along[3] = {};
  };

  std::vector<Tree> t;
  std::vector<std::pair<int, int>> order;
  std::map<std::array<int, 3>, Cut> cuts;
  std::set<std::array<int, 3>> gone;  // not there: a house stands in its place (homestead.inc)
  mutable std::map<std::array<int, 3>, Burn> burns;
  mutable std::vector<int> placed;
  mutable float list[64][4] = {};
  bool now = false;
  int at[3] = { -1, 0, 0 };
  size_t next = 0;
  bool dirty = true;
  mutable bool tall = false;  // redwoods stand near

  // What people left on the planet (shaders/props.glsl draws it): at most one in each square of 52 by 52 tree places, 250 m.
  // what: the numbers of props.glsl, -1: nothing here
  static constexpr int LOT = 52;
  static inline int LOTS = M / LOT;

  struct Site {
    int what = -1;
    D3 n;
    float y = 0, turn = 0;
  };

  mutable std::map<std::array<int, 3>, Site> sites;

  static D3 onFace(int face, double a, double b) {  // a, b: tree places along the face
    const int ax = face >> 1;
    double c[3];
    c[ax] = face & 1 ? -1 : 1;
    c[(ax + 1) % 3] = std::tan((a / M * 2 - 1) * PI / 4);
    c[(ax + 2) % 3] = std::tan((b / M * 2 - 1) * PI / 4);
    return unit({ c[0], c[1], c[2] });
  }

  static Site choose(int face, int i, int j) {
    enum { TORII, LANTERN, BOAT, WELL, MILL, DOLMEN, RUIN, IGLOO, LIGHTHOUSE };

    auto rnd = [&](uint32_t s) {
      return hash(hash(uint32_t(i) * 0x9e3779b9u + s * 77 + 5) ^ hash(uint32_t(j) + 0x85ebca6bu * uint32_t(face + 11)) ^
                  SEED[0]) /
             4294967296.0;
    };
    Site o;
    if (wild || rnd(1) > 0.62) return o;
    bool sea = false;
    for (int k = 0; k < 9; k++) {  // a few places are tried until one suits something
      const D3 n = onFace(face, (i + 0.12 + 0.76 * rnd(10 + k)) * LOT, (j + 0.12 + 0.76 * rnd(30 + k)) * LOT);
      const double y = height(n, true);
      if (y < 0) sea = true;
      if (y < 1.1 || y > 240) continue;
      const Clime c = clime(n);
      const double steep = grade(n), q = rnd(50 + k);
      int what = -1;
      if (y < 2.3) {
        if (c.cold < 0.3 && steep < 0.16) what = BOAT;
      } else if (steep > 0.16) continue;
      else if (c.cold > 0.6) what = steep < 0.08 ? IGLOO : -1;
      else if (sea && y > 2.8 && y < 24 && q < 0.35) what = steep < 0.09 ? LIGHTHOUSE : -1;
      else if (c.blossom > 0.4) what = q < 0.45 ? TORII : LANTERN;
      else if (c.desert > 0.6) what = steep < 0.07 && y > 3.5 && q < 0.8 ? RUIN : -1;
      else if (c.jungle > 0.4) what = steep < 0.07 && q < 0.5 ? RUIN : DOLMEN;
      else if (y > 5 && y < 90 && steep < 0.07 && density(n, y) < 0.05 && grove(n) < 0.05)
        what = q < 0.35 ? MILL : q < 0.7 ? WELL : DOLMEN;
      else if (y > 6) what = DOLMEN;
      if (what < 0 || oasis(n) > 0.2 && c.desert > 0.5) continue;
      o.what = what;
      o.n = n;
      o.y = (float)height(n) - 0.03f;
      o.turn = float(0.999 * rnd(70));
      break;
    }
    return o;
  }

  const Site& site(int face, int i, int j) const {
    auto it = sites.find({ face, i, j });
    if (it == sites.end()) {
      if (sites.size() > 4000) sites.clear();
      it = sites.emplace(std::array<int, 3>{ face, i, j }, choose(face, i, j)).first;
    }
    return it->second;
  }

  // does something stand so close to this tree place that nothing may grow there?
  bool taken(int face, int i, int j, D3 n) const {
    if (i < 0 || j < 0 || i >= M || j >= M || body) return false;
    if (wild) return cleared && cleared(n);
    static const float CLEAR[9] = { 6, 3.5f, 3.5f, 5, 11, 6, 9, 7, 7 };
    const Site& s = site(face, i / LOT, j / LOT);
    if (s.what < 0) return false;
    const D3 d = n - s.n;
    return std::sqrt(dot(d, d)) * R < CLEAR[s.what];
  }

  // the nearest of them, for the GPU
  void near12(const Chart& c, D3 n, float to[12][4], int32_t& count) const {
    struct One {
      double far_;
      const Site* s;
    };

    std::vector<One> all;
    const double v[3] = { n.x, n.y, n.z }, most = std::max({ std::fabs(n.x), std::fabs(n.y), std::fabs(n.z) });
    int fresh = 0;
    for (int face = 0; face < 6; face++) {
      const int ax = face >> 1;
      const double w = face & 1 ? -v[ax] : v[ax];
      if (w < 0.97 * most) continue;
      auto cell = [&](double q) { return (int)std::floor((std::atan(q / w) / (PI / 4) * 0.5 + 0.5) * LOTS); };
      const int ci = cell(v[(ax + 1) % 3]), cj = cell(v[(ax + 2) % 3]);
      for (int ring = 0; ring <= 4; ring++)
        for (int b = -ring; b <= ring; b++)
          for (int a = -ring; a <= ring; a++) {
            if (std::max(std::abs(a), std::abs(b)) != ring) continue;
            const int i = ci + a, j = cj + b;
            if (i < 0 || j < 0 || i >= LOTS || j >= LOTS) continue;
            if (!sites.count({ face, i, j }) && ++fresh > 6) continue;  // a few new squares a frame
            const Site& s = site(face, i, j);
            if (s.what < 0) continue;
            const D3 d = s.n - n;
            all.push_back({ dot(d, d), &s });
          }
    }
    std::sort(all.begin(), all.end(), [](const One& a, const One& b) { return a.far_ < b.far_; });
    count = (int32_t)std::min<size_t>(all.size(), 12);
    for (int k = 0; k < count; k++) {
      double x, z;
      c.at(all[k].s->n, x, z);
      to[k][0] = (float)x;
      to[k][1] = all[k].s->y;
      to[k][2] = (float)z;
      to[k][3] = float(all[k].s->what) + all[k].s->turn;
    }
  }

  static double density(D3 n, double y) {  // woodsAt in shaders/planetground.glsl
    const Clime c = clime(n);
    if (wild) {
      const double g = noise(5, n) + 0.5 * noise(6, n), wet = swamp(n, 99);
      return step(1.6 - 1.3 * wet, 2.6 - 2.0 * wet, y) * (0.09 + 0.30 * step(-0.55, 0.05, g)) * (1 - 0.45 * wet) * (1 - 0.6 * c.cold);
    }
    const double m = (1 - c.desert) * step(7.0 - 4.5 * c.jungle - 3.5 * c.blossom, 9.0 - 5.0 * c.jungle - 4.0 * c.blossom, y) *
                     (1 - step(170, 250, y));
    if (m <= 0) return 0;
    const double g = noise(5, n) + 0.5 * noise(6, n), wild = (1 - c.jungle) * (1 - c.blossom);
    return m * (0.0045 * wild + 0.0112 * c.blossom + 0.30 * wild * step(-0.24, 0.16, g - 0.75 * rural(n)) +
                0.195 * c.blossom * step(0.10, 0.46, g) + c.jungle * (0.16 + 0.22 * step(-0.35, 0.35, g)));
  }

  // how far trees are wanted
  void to(double m) {
    const double r = m > 560 ? m + 40 : 590;
    const int side = r > 590 ? 512 : 256;
    if (r == reach && side == SIDE) return;
    reach = r;
    SIDE = side;
    t.clear();
    order.clear();
    at[0] = -1;
    next = 0;
    dirty = true;
  }

  void update(D3 n, int budget) {
    if (t.empty()) {
      t.resize(SIDE * SIDE);
      const int q = std::min(SIDE / 2 - 6, int(reach / 4.8) + 1);
      for (int z = -q; z <= q; z++)
        for (int x = -q; x <= q; x++)
          if (x * x + z * z <= q * q) order.push_back({ x, z });
      std::sort(order.begin(), order.end(),
                [](auto a, auto b) { return a.first * a.first + a.second * a.second < b.first * b.first + b.second * b.second; });
    }
    const double a[3] = { std::fabs(n.x), std::fabs(n.y), std::fabs(n.z) }, v[3] = { n.x, n.y, n.z };
    const int ax = a[0] >= a[1] && a[0] >= a[2] ? 0 : a[1] >= a[2] ? 1 : 2, face = ax * 2 + (v[ax] < 0);
    auto cell = [&](double q) { return (int)std::floor((std::atan(q) / (PI / 4) * 0.5 + 0.5) * M); };
    const int ci = cell(v[(ax + 1) % 3] / a[ax]), cj = cell(v[(ax + 2) % 3] / a[ax]);
    if (at[0] != face || std::abs(at[1] - ci) > 2 || std::abs(at[2] - cj) > 2) {
      at[0] = face;
      at[1] = ci;
      at[2] = cj;
      next = 0;
    }
    for (; next < order.size() && budget > 0; next++) {
      const int i = at[1] + order[next].first, j = at[2] + order[next].second;
      Tree& k = t[(i & (SIDE - 1)) + SIDE * (j & (SIDE - 1))];
      if (k.face == face && k.i == i && k.j == j) continue;
      if (k.kind >= 0) dirty = true;
      k = {};
      k.face = face;
      k.i = i;
      k.j = j;
      auto rnd = [&](uint32_t s) {
        return hash(hash(uint32_t(i) * 0x9e3779b9u + s) ^ hash(uint32_t(j) + 0x85ebca6bu * uint32_t(face + 1)) ^ SEED[0]) /
               4294967296.0;
      };
      const double pick = rnd(1);
      auto at_ = [&](double a, double b) {
        double c[3];
        c[ax] = face & 1 ? -1 : 1;
        c[(ax + 1) % 3] = std::tan((a / M * 2 - 1) * PI / 4);
        c[(ax + 2) % 3] = std::tan((b / M * 2 - 1) * PI / 4);
        return unit({ c[0], c[1], c[2] });
      };
      auto lay = [&](D3 d) {
        d = unit(d);
        k.along[0] = (float)d.x;
        k.along[1] = (float)d.y;
        k.along[2] = (float)d.z;
      };
      const bool ei = i % PLOTX == 0, ej = j % PLOTZ == 0;
      if (ei || ej) {
        // the edge of a plot: a hedge, with a gap somewhere to get in, and now and then a tree on the corner
        const D3 n = ei ? at_(i, j + 0.5) : at_(i + 0.5, j);
        if (noise(5, n) + 0.5 * noise(6, n) < 0.0 && !taken(face, i, j, n)) {
          budget--;
          const double y = height(n, true);
          if (y > 11 && y < 64 && farm(n, y) > 0.5 && grade(n) < 0.16) {
            const uint32_t e = hash(uint32_t(i / PLOTX) * 73856093u ^ uint32_t(j / PLOTZ) * 19349663u ^ (ei ? 1u : 0u));
            if (ei && ej && rnd(11) < 0.40) {
              k.n = n;
              k.y = (float)height(n);
              k.kind = 28;
              k.size = float(0.85 + 0.3 * rnd(4));
              dirty = true;
              continue;
            }
            if ((ei ? j % PLOTZ : i % PLOTX) == int(3 + e % 7)) continue;
            k.n = n;
            k.y = (float)height(n);
            k.kind = 37;
            k.size = float(0.90 + 0.22 * rnd(4));
            lay(ei ? at_(i, j + 1) - at_(i, j) : at_(i + 1, j) - at_(i, j));
            dirty = true;
            continue;
          }
        }
      }
      if (pick > 0.48) continue;
      double c[3];
      c[ax] = face & 1 ? -1 : 1;
      c[(ax + 1) % 3] = std::tan(((i + 0.5 + (rnd(2) - 0.5) * 0.72) / M * 2 - 1) * PI / 4);
      c[(ax + 2) % 3] = std::tan(((j + 0.5 + (rnd(3) - 0.5) * 0.72) / M * 2 - 1) * PI / 4);
      k.n = unit({ c[0], c[1], c[2] });
      if (taken(face, i, j, k.n)) continue;
      budget--;
      const double y = height(k.n, true);
      const Clime cl = clime(k.n);
      if (pick > 0.34 && y > 0.45 && y < 2.1 && cl.cold < 0.5) {
        const double some = step(-0.35, 0.45, noise(6, k.n) + 0.8 * noise(4, k.n));
        if (pick > 0.48 - 0.14 * (0.12 + 0.88 * some) * (y > 1.5 ? 0.5 : 1)) {
          // driftwood, along the line the sea reaches
          // palms in groves behind the beach
          const D3 h = std::fabs(k.n.x) < 0.75 ? D3{ 1, 0, 0 } : D3{ 0, 0, 1 }, x = unit(h - k.n * dot(h, k.n)),
                   z = cross(x, k.n);
          const double e = 2 / R, gx = height(unit(k.n + x * e), true) - height(unit(k.n - x * e), true),
                       gz = height(unit(k.n + z * e), true) - height(unit(k.n - z * e), true), l = std::hypot(gx, gz) + 1e-9;
          if (l / 4 < 0.35) {
            const double a = (rnd(5) - 0.5) * 0.9, c = std::cos(a), s = std::sin(a);
            const D3 along = x * (-gz / l) + z * (gx / l), up = x * (gx / l) + z * (gz / l);
            lay((along * c + up * s) * (rnd(6) < 0.5 ? -1.0 : 1.0));
            k.y = (float)height(k.n);
            k.size = float(0.60 + 0.75 * rnd(4) * rnd(4));
            k.kind = 36;
            dirty = true;
          }
        }
        continue;
      }
      if (y > (cl.desert > 0.5 ? 0.45 : 1.9) && y < 5.5 + 3.5 * cl.desert && std::fabs(k.n.y) < 0.85 && cl.cold < 0.5 &&
          pick < 0.034 * step(-0.05, 0.30, noise(6, k.n) + 0.6 * noise(5, k.n)) +
                     0.30 * step(0.6, 0.95, cl.desert) * step(0.10, 0.5, oasis(k.n)) + 0.10 * cl.jungle) {
        bool way = false;
        for (const Fall& q : falls) {
          double u, v;
          if (fallLocal(q, k.n, u, v) && u > -3.5) way = true;
        }
        if (!way) {
          k.y = (float)height(k.n);
          k.size = float(0.80 + 0.40 * rnd(4));
          k.kind = rnd(5) < 0.72 ? 24 : 25;
          dirty = true;
        }
        continue;
      }
      // cactus and scrub
      if (cl.desert > 0.8 && y > 6 && y < 120 && pick < 0.013 && oasis(k.n) < 0.05) {
        k.y = (float)height(k.n);
        k.size = float(0.80 + 0.40 * rnd(4));
        k.kind = pick < 0.005 ? 34 : pick < 0.0066 ? 28 : 31;
        k.breed = k.kind == 28 ? (pick < 0.0060 ? 3 : 6) : 0;
        dirty = true;
        continue;
      }
      if (y > 10 && y < 70 && !fallow(i, j, face)) {
        const double f = farm(k.n, y);
        if (f > 0.3) {
          if (f > 0.5 && pick < 0.020 && cropOf(i, j, face) == 4 && i % PLOTX > 1 && j % PLOTZ > 1 && i % PLOTX < PLOTX - 1 &&
              j % PLOTZ < PLOTZ - 1 && grade(k.n) < 0.13) {
            k.y = (float)height(k.n);
            k.kind = 38;
            k.size = float(0.95 + 0.12 * rnd(4));
            const double a = rnd(5) * 2 * PI;
            lay(unit(at_(i + 1, j) - at_(i, j)) * std::cos(a) + unit(at_(i, j + 1) - at_(i, j)) * std::sin(a));
            dirty = true;
          }
          continue;
        }
      }
      if (y < (wild ? 0.25 : 2.0) || y > 250 || pick > density(k.n, y)) continue;
      bool wet = low(k.n, y);
      {
        bool way = false;
        for (const Fall& q : falls) {
          double u, v;
          if (!fallLocal(q, k.n, u, v)) continue;
          if (std::fabs(v) < 5 || u > -3.5) way = true;
          else if (std::fabs(v) < 16) wet = true;
        }
        if (way) continue;
      }
      k.y = (float)height(k.n);
      k.size = float(0.78 + 0.42 * rnd(4));
      const double r = rnd(5), cold = std::max(cl.cold, step(12, 40, y + 14 * noise(4, k.n)));
      dirty = true;
      {
        // trees stand with their own kind: fir on one slope, birch along another, oak between them, and all of them mixed where
        // stands meet. Old wood is tall, its edge low and bushy
        const D3 m{ k.n.y, k.n.z, k.n.x };
        const double s = noise(5, m) + 0.6 * noise(6, m), deep = step(0.02, 0.28, density(k.n, y)),
                     fir = std::max(0.90 * step(0.12, 0.36, s), 0.75 * cold), birch = 0.06 + 0.72 * step(0.10, 0.34, -s),
                     q = rnd(7);
        k.kind = q < 0.10 + 0.22 * (1 - deep) ? 31 : r < fir ? 32 : rnd(8) < birch ? 30 : 28;
        if (cl.desert > 0.12 && k.kind != 31 && rnd(14) < 0.75) k.kind = 28;  // the dry edge of the wood: acacias
        wet = wet && k.kind != 31 && cl.desert < 0.12 && cl.cold < 0.6 && cl.jungle < 0.4 && cl.blossom < 0.4 && rnd(15) < 0.6;
        if (wet) k.kind = 28;
        if (k.kind != 31) k.size = float((0.66 + 0.60 * rnd(4)) * (0.86 + 0.34 * deep));
      }
      // tall palms and broad trees over thick bushes
      if (cl.jungle > 0.4) {
        const double q = rnd(8);
        k.kind = q < 0.30 ? 24 : q < 0.42 ? 25 : q < 0.60 ? 29 : q < 0.74 ? 28 : q < 0.80 ? 33 : 31;
        k.size *= 1.12f;
      }
      // cherry trees and maples (tree.frag gives them their colours) between pines
      else if (cl.blossom > 0.4) {
        const double q = rnd(8);
        k.kind = q < 0.52 ? 26 : q < 0.68 ? 27 : q < 0.84 ? 32 : 31;
        if (noise(6, k.n) + 0.4 * noise(5, k.n) < -0.28) k.kind = 33;
      }
      // redwoods far apart, young ones and bushes between them, and room for ferns (woodAt in tree.glsl knows them by their size)
      else if (y > 8 && y < 130 && rnd(9) < grove(k.n)) {
        const double q = rnd(8);
        if (q > 0.46) {
          k.kind = -1;
          continue;
        }
        k.kind = q < 0.36 ? 32 : 31;
        k.size = float(q < 0.24 ? 2.0 + 0.45 * rnd(4) : 0.55 + 0.35 * rnd(4));
      }
      if (k.size < 1.7f) k.breed = wet && k.kind == 28 ? 1 : breed(k.kind, k.n, y, cl, rnd(12), rnd(13));
    }
  }

  // low ground where the water stands: willows, as along the streams
  static bool low(D3 n, double y) { return y < 13 && noise(5, { n.z, n.x, n.y }) > 0.05; }

  // Which breed of its kind grows here. Breeds stand together like kinds do: s and p change over some hundred metres. q, r:
  // random
  static int breed(int kind, D3 n, double y, const Clime& c, double q, double r) {
    const D3 m{ n.z, n.x, n.y };
    const double s = noise(5, m) + 0.6 * noise(6, m), p = noise(4, m) + 0.4 * noise(6, m);
    const bool warm = c.desert > 0.12;
    switch (kind) {
      case 26: return r < 0.10 ? 1 : s > 0.22 && q < 0.8 ? 2 : s < -0.25 && q < 0.8 ? 1 : 0;
      case 27: return q < step(0.0, 0.3, p) * 0.9 + 0.08 ? 1 : 0;
      case 28:
        if (r < 0.025) return 5;
        if (warm) return q < 0.70 ? 3 : q < 0.80 ? 6 : 7;
        if (c.jungle > 0.4) return 0;
        if (s > 0.20) return q < 0.75 ? 4 : 0;
        return s < -0.20 && q < 0.55 ? 2 : 0;
      case 30: return s > 0.05 && q < 0.85 ? 1 : 0;
      case 32:
        if (warm) return q < 0.7 ? 3 : 2;
        if (c.blossom > 0.4) return q < 0.7 ? 2 : 0;
        if (c.cold > 0.6) return 0;
        return p > 0.10 ? (q < 0.8 ? 2 : 0) : p < -0.22 ? (q < 0.75 ? 4 : 0) : 0;
    }
    return 0;
  }

  // for the GPU: sorted into squares of the chart you are on
  void table(const Chart& c, D3 n, float* to) const {
    placed.assign((size_t)SIDE * SIDE * 2, -1);
    memset(list, 0, sizeof list);
    int cutN = 0;
    for (auto& [w, b] : burns) b.place = -1;
    memset(to, 0, (size_t)SIDE * SIDE * 32);
    tall = false;
    for (const Tree& k : t) {
      if (k.kind < 0 || !gone.empty() && gone.count({ k.face, k.i, k.j })) continue;
      tall |= k.kind == 32 && k.size > 1.7f;
      const D3 d = k.n - n;
      if (dot(d, d) > (reach / R) * (reach / R)) continue;
      double x, z;
      c.at(k.n, x, z);
      float* p = to + 8 * (((int)std::floor(x / 4.8) & (SIDE - 1)) + SIDE * ((int)std::floor(z / 4.8) & (SIDE - 1)));
      if (p[3] > 0.5f) {
        p += 4;
        if (p[3] > 0.5f) continue;
      }
      p[0] = (float)x;
      p[1] = k.y;
      p[2] = (float)z;
      p[3] = 100 * k.breed + k.kind + 1 + (k.size - 0.5f) * 0.5f;
      if (k.kind >= 36) {
        double x1, z1;
        c.at(unit(k.n + D3{ k.along[0], k.along[1], k.along[2] } * (1 / R)), x1, z1);
        const double turn = std::atan2(z1 - z, x1 - x) / (2 * PI);
        p[3] = float(k.kind + 1 + (std::floor((turn - std::floor(turn)) * 255.99) + std::clamp(k.size - 0.5, 0.02, 0.97)) / 256);
        if (k.kind == 36 && cuts.count({ k.face, k.i, k.j })) p[3] += 40;
      }
      const int place = int(p - to) / 4;
      placed[place] = int(&k - t.data());
      if (!burns.empty()) {
        auto it = burns.find({ k.face, k.i, k.j });
        if (it != burns.end()) {
          Burn& b = it->second;
          b.place = place;
          b.kind = k.kind;
          b.y = k.y;
          b.size = k.size;
          b.n = k.n;
        }
      }
      if (k.kind >= 24 && k.kind < 35 && k.kind != 31 && !cuts.empty()) {
        auto it = cuts.find({ k.face, k.i, k.j });
        if (it != cuts.end()) {
          p[3] += 40;
          if (cutN < 64) {
            float* q = list[cutN++];
            q[0] = float(place + 1);
            q[1] = it->second.at;
            q[2] = it->second.deep;
            q[3] = it->second.side;
          }
        }
      }
    }
  }
};

// the waterfall of a local map, if it has a place for one: high ground beside a river, well inside the map
inline Fall findFall(const Chart& c) {
  Fall best;
  double score = 0;
  for (uint32_t i = 0; i < 48; i++) {
    const double hx = hash(uint32_t(c.id) * 31 + i * 977 + 5) / 4294967296.0 - 0.5,
                 hz = hash(uint32_t(c.id >> 16) * 57 + i * 1013 + 11) / 4294967296.0 - 0.5;
    D3 n = c.dir(hx * 960, hz * 960);
    D3 g;
    double l = 1;
    const D3 from = n;
    for (int k = 0; k < 5; k++) {
      const double v = noise(21, n, &g);
      g = g - n * dot(g, n);
      l = std::sqrt(dot(g, g));
      if (l < 0.4 * FREQ[21]) break;
      n = unit(n - g * (v / (l * l)));
    }
    if (l < 0.4 * FREQ[21] || std::fabs(noise(21, n, &g)) * R / l > 1) continue;
    const D3 d = n - from;
    if (std::sqrt(dot(d, d)) * R > 420 || riverGate(n) < 0.97 || height(n, true, true) > -0.6 || Chart::of(n).id != c.id)
      continue;
    const D3 across = unit(g - n * dot(g, n));
    for (int s = -1; s <= 1; s += 2) {
      const D3 a = across * double(s), lip = unit(n + a * (15 / R));
      const double h1 = height(unit(n + a * (28 / R)), true, true), h2 = height(unit(n + a * (48 / R)), true, true);
      if (h1 < 4.2 || h1 > 11 || h2 < 4) continue;
      const double q = 10 + h1 + 0.3 * std::min(h2, 12.0);
      if (q > score) {
        score = q;
        best.is = true;
        best.n = lip;
        best.f = unit(a * -1.0 + lip * dot(a, lip));
        best.r = cross(best.f, lip);
        best.top = std::clamp(h1 + 2.2, 7.0, 12.5);
        best.run = 15;
      }
    }
  }
  if (!best.is && hash(uint32_t(c.id) * 7 + uint32_t(c.id >> 16)) % 4 == 0)
    for (uint32_t i = 0; i < 16 && !best.is; i++) {
      // a bluff on the coast
      const double hx = hash(uint32_t(c.id) * 37 + i * 977 + 3) / 4294967296.0 - 0.5,
                   hz = hash(uint32_t(c.id >> 16) * 59 + i * 1013 + 7) / 4294967296.0 - 0.5;
      D3 n = c.dir(hx * 900, hz * 900), a;
      double h = 0, l = 0;
      for (int k = 0; k < 8; k++) {
        const D3 x = c.X, z = c.Z;
        h = height(n, true, true);
        const double gx = (height(unit(n + x * (2 / R)), true, true) - h) / 2,
                     gz = (height(unit(n + z * (2 / R)), true, true) - h) / 2;
        l = std::hypot(gx, gz);
        if (l < 0.004) break;
        a = x * (gx / l) + z * (gz / l);
        if (std::fabs(h) < 0.1) break;
        n = unit(n - a * (std::clamp(h / l, -60.0, 60.0) / R));
      }
      if (l < 0.03 || std::fabs(h) > 0.3 || Chart::of(n).id != c.id) continue;
      const double h1 = height(unit(n + a * (30 / R)), true, true), sea = height(unit(n - a * (25 / R)), true, true);
      if (h1 < 1.8 || h1 > 9 || sea > -1.0) continue;
      best.is = true;
      best.n = unit(n + a * (12 / R));
      best.f = unit(a * -1.0 + best.n * dot(a, best.n));
      best.r = cross(best.f, best.n);
      best.top = std::clamp(h1 + 4.0, 7.0, 10.5);
      best.run = 16;
    }
  return best;
}

// Set the home planet radius for a new sandbox world (metres). Headless tests and the future world-creation slider use this;
// the moon and outer worlds keep their radii.
inline void setWorldRadius(double meters) {
  if (!std::isfinite(meters)) return;
  meters = std::clamp(meters, MIN_PLANET_RADIUS, MAX_PLANET_RADIUS);
  if (std::fabs(meters - worldRadius) < 0.5) return;
  worldRadius = meters;
  FPLANET = scaledOctaves(FPLANET_BASE, worldRadius);
  if (wild) return;
  RB[0] = worldRadius;
  Wood::M = (int)(ATOMICS_WOOD_SQUARES * (worldRadius / ATOMICS_PLANET_REF_RADIUS) + 0.5);
  Wood::LOTS = Wood::M / Wood::LOT;
  if (body == 0) {
    R = RB[0];
    FREQ = FPLANET.data();
    falls.clear();
  }
}

// a save name that matches the home radius and the land version
inline std::wstring saveFile() {
  return L"planet_6_" + std::to_wstring((int)(worldRadius / 1000.0 + 0.5)) + L"_5f3759df.bin";
}

// go over to the other body's numbers. Where you are has to be worked out anew afterwards
inline uint32_t rockBits = 0;  // what the rock you stand on has mixed into worldSeedBits

// the seed of a typed world and of a planet of another star: it goes into the land as it is
inline uint32_t landSeed(uint32_t s) {
  worldSeed = worldSeedBits = s;
  rockBits = 0;
  return s;
}

inline void toBody(int b) {
  worldSeedBits ^= rockBits;
  const uint32_t nextBits = b == ROCK ? rock.seed : isSolid(b) ? hash(uint32_t(b) * 0x9e3779b9u + 0x51ed270bu) : 0;
  worldSeedBits ^= rockBits = nextBits;
  body = b;
  R = RB[b];
  if (b == ROCK) {
    // the lumps and craters go with its size, the bumps under your feet stay as wide as they are on the moon
    static double f[OCT];
    for (int k = 0; k < OCT; k++) f[k] = FMOON[k] * (k >= 7 && k <= 14 ? rock.R / RMOON : 1);
    RB[ROCK] = R = rock.R;
    FREQ = f;
  } else if (b == 1 && sys.moon != 1) {
    static double f[OCT];
    for (int k = 0; k < OCT; k++) f[k] = FMOON[k] * (k >= 7 && k <= 14 ? sys.moon : 1);
    FREQ = f;
  } else FREQ = b ? FMOON : wild ? FWILD : FPLANET.data();
  falls.clear();
}

// from now on body 0 is the survival planet. What was worked out before is worthless
inline void survive() {
  wild = true;
  RB[0] = RWILD;
  Wood::M = 976;
  Wood::LOTS = Wood::M / Wood::LOT;
  toBody(0);
}

// and back to the large one
inline void thrive() {
  wild = false;
  RB[0] = worldRadius;
  FPLANET = scaledOctaves(FPLANET_BASE, worldRadius);
  Wood::M = (int)(ATOMICS_WOOD_SQUARES * (worldRadius / ATOMICS_PLANET_REF_RADIUS) + 0.5);
  Wood::LOTS = Wood::M / Wood::LOT;
  toBody(0);
}

using Tile = std::array<uint32_t, 128>;  // 8 x 8 cells: height over the sea, materials

struct Key {
  uint64_t chart;
  int32_t x, z;

  bool operator==(const Key& o) const { return chart == o.chart && x == o.x && z == o.z; }
};

struct KeyHash {
  size_t operator()(const Key& k) const {
    uint64_t h = k.chart * 0x9E3779B97F4A7C15ull ^ (uint64_t(uint32_t(k.x)) << 32 | uint32_t(k.z));
    h ^= h >> 29;
    h *= 0xBF58476D1CE4E5B9ull;
    return size_t(h ^ h >> 32);
  }
};

struct World {
  // sun0: where the sun stands over the globe. drift: how far the wind has carried the clouds, in radii
  Chart chart;
  double datum = 0;
  int win[2] = {};
  bool on = false;
  D3 drift;
  D3 sun0{ 0, 1, 0 };
  // Calendar clock: one UTC Unix timestamp in double seconds, plus the saved clock behavior.
  double simUtcSeconds = 0;
  double timeScale = 1.0;
  bool syncDateWithSystem = false, syncDateOnly = false;
  bool clockLoaded = false;
  double savedUtcSeconds = 0;
  double savedTimeScale = 1.0;
  bool savedSyncDate = false, savedSyncOnly = false;

  bool clockDirty() const {
    return simUtcSeconds != savedUtcSeconds || timeScale != savedTimeScale || syncDateWithSystem != savedSyncDate ||
           syncDateOnly != savedSyncOnly;
  }
  void clockSaved() {
    savedUtcSeconds = simUtcSeconds;
    savedTimeScale = timeScale;
    savedSyncDate = syncDateWithSystem;
    savedSyncOnly = syncDateOnly;
  }
  // ground that is not as nature made it. Tiles inside the window have their truth on the GPU
  std::unordered_map<Key, Tile, KeyHash> kept;
  Wood wood;
  platform::Path file;
  bool dirty = false;
  double wavePhase[6] = {};
  D3 waveDir[6];

  World() {
    const double a[6] = { 0.4, 1.3, 2.5, 3.9, 5.1, 0.9 }, y[6] = { 0.25, -0.5, 0.55, -0.2, 0.7, -0.75 };
    for (int i = 0; i < 6; i++) {
      const double c = std::sqrt(1 - y[i] * y[i]);
      waveDir[i] = { c * std::cos(a[i]), y[i], c * std::sin(a[i]) };
    }
  }

  // the waterfalls of this local map and the ones beside it, the nearest first
  std::unordered_map<uint64_t, Fall> known;
  D3 fallsAt{ 9, 9, 9 };

  bool lookForFalls(D3 n) {
    if (body || wild) return false;
    const D3 m = n - fallsAt;
    if (dot(m, m) < (60 / R) * (60 / R)) return false;
    fallsAt = n;
    const D3 h = std::fabs(n.x) < 0.75 ? D3{ 1, 0, 0 } : D3{ 0, 0, 1 }, x = unit(h - n * dot(h, n)), z = cross(x, n);
    std::vector<Fall> all;
    std::vector<uint64_t> ids;
    for (int i = -1; i <= 1; i++)
      for (int j = -1; j <= 1; j++) {
        const Chart c = Chart::of(unit(n + x * (i * 1000 / R) + z * (j * 1000 / R)));
        if (std::find(ids.begin(), ids.end(), c.id) != ids.end()) continue;
        ids.push_back(c.id);
        auto it = known.find(c.id);
        if (it == known.end()) it = known.emplace(c.id, findFall(c)).first;
        if (it->second.is) all.push_back(it->second);
      }
    std::sort(all.begin(), all.end(), [&](const Fall& a, const Fall& b) {
      const D3 p = a.n - n, q = b.n - n;
      return dot(p, p) < dot(q, q);
    });
    if (all.size() > 4) all.resize(4);
    falls = all;
    return true;
  }

  // Where the card keeps columns of the outer worlds: for each of the three faces turned to you eight levels, each a square of
  // 512 x 512 columns round you, the next twice as wide. blockNew: which of them have moved and need columns
  uint32_t blockNew = 0;
  bool blockOld = true;  // nothing on the card is right
  int blockDone[24][3] = {};  // what the card holds: first column, face

  // how far away (m) a level is good enough, for a camera beside it (LEVELTO in blockmarch.glsl)
  static double levelTo(int k) { return 76.0 * (1 << k); }

  void fillBlock(Gpu& g, D3 n, D3 cx, D3 cz, double alt) {
    static constexpr double Q = PI / 4;
    blockNew = 0;
    g.blockOn[0] = columnWorld();
    if (!columnWorld()) return;
    const D3 p = n * (R + alt), e[3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
    const double v[3] = { n.x, n.y, n.z };
    for (int f = 0; f < 6; f++) {
      const int ax = f >> 1;
      const D3 w = e[ax] * (f & 1 ? -1.0 : 1.0);
      for (int c = 0; c < 2; c++) {
        const D3 u = e[(ax + 1 + c) % 3];
        // the wall between columns that lies near you: its normal, and across it. Every other is a turn away from it
        const double a = std::clamp(std::atan2(dot(p, u), dot(p, w)), -Q, Q);
        const int i = std::clamp((int)std::floor((a / Q + 1) * block::BLOCKN / 2 / 512 + 0.5) * 512, 0, block::BLOCKN);
        const double q = (i / (block::BLOCKN / 2.0) - 1) * Q;
        const D3 N = u * std::cos(q) - w * std::sin(q), T = u * std::sin(q) + w * std::cos(q);
        const double nn[4] = { dot(N, cx), dot(N, n), dot(N, cz), dot(N, p) }, tt[4] = { dot(T, cx), dot(T, n), dot(T, cz), dot(T, p) };
        for (int k = 0; k < 4; k++) {
          g.blockN[f * 2 + c][k] = (float)nn[k];
          g.blockT[f * 2 + c][k] = (float)tt[k];
        }
        g.blockI[f][c] = i;
      }
    }
    if (blockOld)
      for (auto& d : blockDone) d[0] = d[1] = d[2] = -100000;
    blockOld = false;
    for (int s = 0; s < 3; s++) {
      const int f = s * 2 + (v[s] < 0);
      g.blockI[s][2] = f;
      const D3 w = e[s] * (f & 1 ? -1.0 : 1.0);
      for (int k = 0; k < 8; k++) {
        int32_t* o = g.blockNow[s * 8 + k];
        const bool use = levelTo(k) * 1.2 > alt - block::BLOCKTOP;
        int lo[2];
        for (int c = 0; c < 2; c++) {
          const double a = std::clamp(std::atan2(dot(p, e[(s + 1 + c) % 3]), dot(p, w)), -Q, Q), i = (a / Q + 1) * (block::BLOCKN / 2) / (1 << k);
          lo[c] = std::clamp((int)std::floor(i / 8 + 0.5) * 8 - 256, 0, (block::BLOCKN >> k) - 512);
        }
        const int* d = blockDone[s * 8 + k];
        const bool same = use && d[2] == f;
        o[2] = same ? d[0] : -100000;
        o[3] = same ? d[1] : -100000;
        if (!use) {
          o[0] = o[1] = -100000;
          continue;
        }
        o[0] = lo[0];
        o[1] = lo[1];
        if (o[0] != o[2] || o[1] != o[3]) blockNew |= 1u << (s * 8 + k);
      }
    }
  }

  // the card has been told to fill what was new
  void blockFilled(const Gpu& g) {
    for (int k = 0; k < 24; k++)
      if (blockNew >> k & 1) {
        blockDone[k][0] = g.blockNow[k][0];
        blockDone[k][1] = g.blockNow[k][1];
        blockDone[k][2] = g.blockI[k >> 3][2];
      }
    blockNew = 0;
  }

  void fill(Gpu& g, double x, double z, double alt, double azHalf) {
    auto put = [](float* to, D3 v) {
      to[0] = (float)v.x;
      to[1] = (float)v.y;
      to[2] = (float)v.z;
    };
    const D3 n = chart.dir(x, z);
    D3 cx, cz;
    chart.axes(n, cx, cz);
    put(g.X, chart.X);
    put(g.N, chart.N);
    put(g.Z, chart.Z);
    put(g.cx, cx);
    put(g.cn, n);
    put(g.cz, cz);
    put(g.cd, n - chart.N);
    fillBlock(g, n, cx, cz, alt);
    g.R_ = (float)R;
    // runtime scale for the planet ball seen from the moon and the farm grid
    g.build[0] = (float)worldRadius;
    g.build[1] = (float)ATOMICS_MACRO_GROWTH;
    g.build[2] = (float)(worldRadius / ATOMICS_PLANET_REF_RADIUS);
    g.build[3] = (float)(Wood::M * 0.63661977);
    for (int k = 0; k < 7; k++) g.build[4 + k] = (float)FPLANET[k];
    for (int k = 0; k < 3; k++) g.build[11 + k] = (float)FPLANET[15 + k];
    for (int k = 14; k < 28; k++) g.build[k] = 0.0f;
    g.build[27] = 1.0f;
    const int arcCount = wild && !body ? std::min(tectonicArcCount, ARCS) : 0;
    g.arcN[0] = arcCount;
    g.arcN[1] = g.arcN[2] = g.arcN[3] = 0;
    for (int k = 0; k < ARCS * 4; k++)
      for (int c = 0; c < 4; c++) g.arc[k][c] = 0.0f;
    for (int k = 0; k < arcCount; k++) {
      const TectonicArc& a = tectonicArcs[k];
      float* base = g.arc[4 * k];
      base[0] = (float)a.a.x;
      base[1] = (float)a.a.y;
      base[2] = (float)a.a.z;
      base[3] = (float)a.style;
      base[4] = (float)a.b.x;
      base[5] = (float)a.b.y;
      base[6] = (float)a.b.z;
      base[7] = (float)a.side;
      base[8] = (float)a.amp;
      base[9] = (float)a.width;
      base[10] = 0.0f;
      base[11] = 0.0f;
      base[12] = (float)a.scarp;
      base[13] = (float)a.scarpCentre;
      base[14] = (float)a.scarpSpan;
      base[15] = 0.0f;
    }
    const int volCount = wild && !body ? std::min(volcanoCount, VOLCANOES) : 0;
    g.volcN[0] = volCount;
    g.volcN[1] = g.volcN[2] = g.volcN[3] = 0;
    for (int k = 0; k < VOLCANOES * 2; k++)
      for (int c = 0; c < 4; c++) g.volcano[k][c] = 0.0f;
    for (int k = 0; k < volCount; k++) {
      const Volcano& v = volcanoes[k];
      float* base = g.volcano[2 * k];
      base[0] = (float)v.c.x;
      base[1] = (float)v.c.y;
      base[2] = (float)v.c.z;
      base[3] = (float)v.kind;
      base[4] = (float)v.radius;
      base[5] = (float)v.height;
      base[6] = (float)v.crater;
      base[7] = (float)v.depression;
    }
    g.sea = (float)-datum;
    g.alt = (float)alt;
    g.y0 = -(float)std::sqrt(std::max(0.0, 1 - std::pow(R / (R + std::max(alt, 0.0)), 2)));
    g.dark = (float)step(2500, 16000, alt);
    g.falls[0] = alt < 4000 ? (int32_t)falls.size() : 0;
    g.falls[1] = 0;
    g.falls[2] = height(n, true) > 18;
    g.falls[3] = body == ROCK ? 1 : isSolid(body) ? 1 : body;
    g.ices[3] = body == ROCK ? 3 + rock.of : wild && !body;
    g.solid[0] = isSolid(body) ? body - SOLID_FIRST + 1 : 0;
    g.solid[1] = body == VENUS ? 1 : body == MARS ? 2 : 0;
    g.solid[2] = g.solid[3] = 0;
    for (size_t i = 0; i < falls.size(); i++) {
      const Fall& q = falls[i];
      const D3 d = q.n - chart.N, e = q.n - n;
      float* p = g.fall[i];
      put(p, d);
      p[3] = (float)q.top;
      put(p + 4, q.f);
      p[7] = (float)q.run;
      put(p + 8, q.r);
      p[11] = float(std::sqrt(dot(e, e)) * R);
      if (i == 0 && p[11] < 75) g.falls[1] = 1;
    }
    // farmCell in planetground.glsl
    {
      const double a[3] = { std::fabs(chart.N.x), std::fabs(chart.N.y), std::fabs(chart.N.z) },
                   v[3] = { chart.N.x, chart.N.y, chart.N.z };
      const int ax = a[0] >= a[1] && a[0] >= a[2] ? 0 : a[1] >= a[2] ? 1 : 2;
      g.farmI[0] = ax;
      g.farmI[1] = v[ax] < 0;
      for (int k = 0; k < 2; k++) {
        const double q = v[(ax + 1 + k) % 3] / a[ax], s = (std::atan(q) / (PI / 4) * 0.5 + 0.5) * Wood::M;
        g.farm[k] = (float)q;
        g.farm[2 + k] = float(s - std::floor(s));
        g.farmI[2 + k] = (int)std::floor(s);
      }
    }
    {
      const Clime c = columnWorld() ? Clime{} : clime(n);
      g.clime[0] = (float)c.desert;
      g.clime[1] = (float)c.jungle;
      g.clime[2] = (float)c.blossom;
      g.clime[3] = (float)c.cold;
    }
    for (int k = 0; k < OCT; k++) {
      const D3 drift = !body && k >= 15 && k < 21 ? this->drift : D3{};
      const D3 v = (chart.N + drift) * FREQ[k];
      const double b[3] = { std::floor(v.x), std::floor(v.y), std::floor(v.z) };
      for (int i = 0; i < 3; i++) g.I[k][i] = (int32_t)b[i];
      g.F[k][0] = float(v.x - b[0]);
      g.F[k][1] = float(v.y - b[1]);
      g.F[k][2] = float(v.z - b[2]);
      g.f[k] = (float)FREQ[k];
    }
    g.seed[0] = (int32_t)groundSeed();
    // shaders/planet.glsl says what is where in them
    g.seed[1] = g.seed[2] = g.seed[3] = g.blockOn[3] = 0;
    if (foreign && foreign == worldSeed && !wild) {
      const int32_t air = int32_t(hash(foreign ^ 0x6a09e667u) % 6), leaves = int32_t(hash(foreign ^ 0xbb67ae85u) % 7);
      g.seed[1] = (body ? 0 : air) | (sys.raise & 255) << 8 | (sys.heat & 255) << 16;
      g.seed[2] = (body ? 0 : leaves) | (sys.rain & 255) << 8 | air << 16 | leaves << 24;
      g.seed[3] = sys.look;
      g.blockOn[3] = (int32_t)sys.cubes;
    } else if (isSolid(body)) {
      // Venus and Mars have air tinted by their gas and dust; the others are airless
      const int32_t air = body == VENUS ? 4 : body == MARS ? 3 : 0;
      g.seed[1] = air;
      g.seed[2] = air << 16;
      g.seed[3] = 0;
    }
    static const double T[6] = { 7.1, 5.6, 4.4, 3.5, 2.8, 2.2 };
    for (int i = 0; i < 6; i++) {
      const double k = 2 * PI / (T[i] * 8.86) * R;
      put(g.D[i], waveDir[i]);
      g.kR[i] = (float)k;
      g.ph[i] = (float)std::fmod(k * dot(waveDir[i], chart.N) + 1.7 * i, 2 * PI);
    }
    // rings: 5 cm apart under your feet, then even on screen to the farthest hill that can stick out over the horizon
    const double over = std::max(0.0, alt - std::max(0.0, height(n, true))), top = std::max(alt, 0.0) + 2,
                 far_ = std::min(R * (std::acos(R / (R + top)) + std::acos(R / (R + (body == 1 ? 3400 : body == ROCK ? ROCKTOP * R : wild ? 160 : 1100)))), R * 3.0),
                 A = std::clamp(10 * std::max(1.0, over / 4), 10.0, far_ * 0.2),
                 near_ = std::log(std::min(far_ * 0.6, std::max(6 * A, 60.0)) / A) / 90;
    g.ring[0] = (float)A;
    g.ring[1] = (float)near_;
    g.ring[2] = float((std::log(far_ / A) - near_ * 90) / 70);
    g.ring[3] = (float)(1 + 1.4 * step(150, 2500, over));
    (void)azHalf;
  }

  // file: "AVP2", seed, how many, then per tile its chart, place and cells. Then, since 2026-12-19, "CUTS", how many, and the
  // chopped palms, then "BURN", how many, and the burnt trees: an older program does not read on
  void load(const platform::Path& f) {
    file = f;
    clockLoaded = false;
    FILE* h = platform::fopen(f, "rb");
    if (!h) return;
    uint32_t head[3] = {};
    bool good = fread(head, 4, 3, h) == 3 && head[0] == 0x32505641 && head[1] == SEED[0] && head[2] < 4000000;
    for (uint32_t i = 0; good && i < head[2]; i++) {
      Key k{};
      Tile t;
      good = fread(&k.chart, 8, 1, h) == 1 && fread(&k.x, 4, 2, h) == 2 && fread(t.data(), 4, 128, h) == 128;
      if (good) {
        for (int c = 0; c < 64 && good; c++) {
          float y;
          memcpy(&y, &t[2 * c], 4);
          good = std::isfinite(y) && std::fabs(y) < 4000;
        }
        if (good) kept[k] = t;
      }
    }
    uint32_t more[2] = {};
    if (good && fread(more, 4, 2, h) == 2 && more[0] == 0x53545543 && more[1] < 1000000)
      for (uint32_t i = 0; i < more[1]; i++) {
        int32_t w[3];
        Cut c;
        if (fread(w, 4, 3, h) != 3 || fread(&c, sizeof c, 1, h) != 1) break;
        if (std::isfinite(c.at) && std::isfinite(c.deep) && std::isfinite(c.side) && c.at >= 0 && c.at <= 1 && c.deep >= 0 &&
            c.deep <= 1)
          wood.cuts[{ w[0], w[1], w[2] }] = c;
      }
    if (good && fread(more, 4, 2, h) == 2 && more[0] == 0x4E525542 && more[1] < 1000000)
      for (uint32_t i = 0; i < more[1]; i++) {
        int32_t w[3];
        float d;
        if (fread(w, 4, 3, h) != 3 || fread(&d, 4, 1, h) != 1) break;
        if (d >= 0 && d <= 1) {
          Burn b;
          b.done = d;
          b.up = 1;
          b.fell = d > 0.85f;
          wood.burns[{ w[0], w[1], w[2] }] = b;
        }
      }
    // clock chunk: one UTC timestamp in double seconds, time scale and sync flags
    if (good && fread(more, 4, 2, h) == 2 && more[0] == 0x4B4C4343 && more[1] == 1) {
      double utc = 0, ts = 1;
      uint32_t flags = 0;
      if (fread(&utc, 8, 1, h) == 1 && fread(&ts, 8, 1, h) == 1 && fread(&flags, 4, 1, h) == 1 && std::isfinite(utc) &&
          std::isfinite(ts) && ts >= 0.0 && ts <= 100.0) {
        simUtcSeconds = utc;
        timeScale = ts;
        syncDateWithSystem = (flags & 1u) != 0;
        syncDateOnly = (flags & 2u) != 0;
        clockLoaded = true;
        clockSaved();
      }
    }
    fclose(h);
  }

  bool save() {  // beside the old one first, so a power cut cannot lose both
    if ((!dirty && !clockDirty()) || file.empty()) return true;
    const platform::Path t = platform::withSuffix(file, ".new");
    FILE* h = platform::fopen(t, "wb");
    if (!h) return false;
    const uint32_t head[3] = { 0x32505641, SEED[0], (uint32_t)kept.size() };
    bool good = fwrite(head, 4, 3, h) == 3;
    for (auto& [k, v] : kept)
      good = good && fwrite(&k.chart, 8, 1, h) == 1 && fwrite(&k.x, 4, 2, h) == 2 && fwrite(v.data(), 4, 128, h) == 128;
    const uint32_t more[2] = { 0x53545543, (uint32_t)wood.cuts.size() };
    good = good && fwrite(more, 4, 2, h) == 2;
    for (auto& [w, c] : wood.cuts) good = good && fwrite(w.data(), 4, 3, h) == 3 && fwrite(&c, sizeof c, 1, h) == 1;
    const uint32_t burnt[2] = { 0x4E525542, (uint32_t)wood.burns.size() };
    good = good && fwrite(burnt, 4, 2, h) == 2;
    for (auto& [w, b] : wood.burns) good = good && fwrite(w.data(), 4, 3, h) == 3 && fwrite(&b.done, 4, 1, h) == 1;
    const uint32_t clk[2] = { 0x4B4C4343, 1 };
    const uint32_t flags = (syncDateWithSystem ? 1u : 0u) | (syncDateOnly ? 2u : 0u);
    good = good && fwrite(clk, 4, 2, h) == 2 && fwrite(&simUtcSeconds, 8, 1, h) == 1 && fwrite(&timeScale, 8, 1, h) == 1 &&
           fwrite(&flags, 4, 1, h) == 1;
    good = fclose(h) == 0 && good;
    if (good) good = platform::replaceFile(t, file);
    if (good) {
      dirty = false;
      clockSaved();
    }
    return good;
  }
};

// the first stretch of coast the old flight mode found its beach on, searched again with this ground: level enough to walk, steep
// enough to surf
inline D3 landing(D3& uphill) {
  const D3 s = unit({ .69, .65, .32 });
  D3 t{ .65, -.12, -.92 };
  t = unit(t - s * dot(t, s));
  auto at = [&](double a) { return s * std::cos(a) + t * std::sin(a); };
  D3 best = s;
  double score = -1e9;
  for (double a = -1.2; a < 1.2; a += 0.0005) {
    if ((height(at(a), true) > 0) == (height(at(a + 0.0005), true) > 0)) continue;
    double lo = a, hi = a + 0.0005;
    const bool up = height(at(lo), true) > 0;
    for (int i = 0; i < 40; i++) {
      const double m = 0.5 * (lo + hi);
      ((height(at(m), true) > 0) == up ? lo : hi) = m;
    }
    const D3 n = at(lo), x = unit(cross(n, t)), z = cross(x, n);
    auto h = [&](double dx, double dz) { return height(unit(n + x * (dx / R) + z * (dz / R)), true); };
    const double gx = (h(2, 0) - h(-2, 0)) / 4, gz = (h(0, 2) - h(0, -2)) / 4, g = std::hypot(gx, gz);
    if (g < 1e-4) continue;
    const double ux = gx / g, uz = gz / g;
    const double in_ = h(ux * 60, uz * 60), out = h(-ux * 80, -uz * 80),
                 q = -std::fabs(g - 0.10) * 40 - std::fabs(in_ - 6) * 0.15 - std::max(0.0, out + 5) * 0.8 - (in_ < 2.5 ? 5 : 0);
    if (q > score) {
      score = q;
      best = n;
      uphill = x * ux + z * uz;
    }
  }
  return best;
}
}  // namespace planet
