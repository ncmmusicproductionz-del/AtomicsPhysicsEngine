// The universe beyond the home system, all of it out of one seed: galaxies, stars in cells, their planets and moons. Nothing is
// stored; ask for the same place again and the same things are there. Positions are in light years on the axes of the game's
// worlds (w in sky.frag), with home at the origin, so a star found here can be marked in the sky as it is.
// Every random number is an integer hash. The rest uses only + - * / and sqrt, which IEEE rounds one way, and its own log and
// exp, because the library's pow differs between compilers. Build with /fp:precise (MSVC) or -ffp-contract=off (GCC, Clang).
// No heap: callers bring the arrays.
#pragma once
#ifdef _MSC_VER
#pragma float_control(precise, on, push)  // the game is built with /fp:fast
#endif
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace universe {

// ---- numbers
inline uint32_t hash(uint32_t v) {  // the same as planet::hash
  v ^= v >> 16;
  v *= 0x7feb352du;
  v ^= v >> 15;
  v *= 0x846ca68bu;
  return v ^ (v >> 16);
}

inline uint32_t mix(uint32_t a, uint32_t b) { return hash(a ^ hash(b + 0x9e3779b9u)); }

// a stream of numbers from one start: each thing gets its own, so adding a number to one kind of thing moves nothing else
struct Rng {
  uint32_t s, n = 0;

  uint32_t next() { return mix(s, n++); }
  double uni() { return (next() >> 8) / 16777216.0; }  // 0 to just under 1
  double range(double a, double b) { return a + (b - a) * uni(); }
  int upto(int k) { return int(next() % uint32_t(k)); }
};

inline double dlog2(double x) {
  int e;
  double m = std::frexp(x, &e);  // exact
  if (m < 0.70710678118654752) m *= 2, e--;
  const double t = (m - 1) / (m + 1), t2 = t * t;
  const double p = t * (1 + t2 * (1.0 / 3 + t2 * (1.0 / 5 + t2 * (1.0 / 7 + t2 * (1.0 / 9 + t2 * (1.0 / 11 + t2 / 13))))));
  return e + p * 2.8853900817779268;  // 2 / ln 2
}

inline double dexp2(double x) {
  if (x < -1000) return 0;
  if (x > 1000) x = 1000;
  const double i = std::floor(x + 0.5), f = (x - i) * 0.69314718055994531;
  const double p =
      1 + f * (1 + f / 2 * (1 + f / 3 * (1 + f / 4 * (1 + f / 5 * (1 + f / 6 * (1 + f / 7 * (1 + f / 8 * (1 + f / 9))))))));
  return std::ldexp(p, int(i));
}

inline double dexp(double x) { return dexp2(x * 1.4426950408889634); }
inline double pw(double x, double y) { return dexp2(y * dlog2(x)); }  // x > 0
inline double clampd(double x, double a, double b) { return x < a ? a : x > b ? b : x; }

// ---- the colour of a hot body: Planck's law seen through the eye's three curves (Wyman, Sloan and Shirley's fit)
struct Rgb {
  float r = 1, g = 1, b = 1;
};

inline Rgb planck(double T) {
  auto lobe = [](double l, double mu, double s1, double s2) {
    const double t = (l - mu) / (l < mu ? s1 : s2);
    return dexp(-0.5 * t * t);
  };
  double X = 0, Y = 0, Z = 0;
  for (int l = 380; l <= 780; l += 10) {
    const double um = l * 1e-3, B = 1 / (um * um * um * um * um * (dexp(14387.77 / (um * T)) - 1));
    X += B * (1.056 * lobe(l, 599.8, 37.9, 31.0) + 0.362 * lobe(l, 442.0, 16.0, 26.7) - 0.065 * lobe(l, 501.1, 20.4, 26.2));
    Y += B * (0.821 * lobe(l, 568.8, 46.9, 40.5) + 0.286 * lobe(l, 530.9, 16.3, 31.1));
    Z += B * (1.217 * lobe(l, 437.0, 11.8, 36.0) + 0.681 * lobe(l, 459.0, 26.0, 13.8));
  }
  double r = 3.2406 * X - 1.5372 * Y - 0.4986 * Z, g = -0.9689 * X + 1.8758 * Y + 0.0415 * Z,
         b = 0.0557 * X - 0.2040 * Y + 1.0570 * Z;
  r = r > 0 ? r : 0, g = g > 0 ? g : 0, b = b > 0 ? b : 0;
  const double top = r > g ? (r > b ? r : b) : (g > b ? g : b);  // linear light, the strongest channel 1
  return { float(r / top), float(g / top), float(b / top) };
}

// a table made on the first call: 2000 K to 40000 K, even in the logarithm, where the colour changes evenly
inline Rgb blackBody(double T) {
  constexpr int N = 64;
  struct Table {
    Rgb c[N];
    Table() {
      for (int i = 0; i < N; i++) c[i] = planck(2000 * dexp2(i * (4.3219280948873623 / (N - 1))));  // log2(20)
    }
  };
  static const Table t;
  const double x = clampd(dlog2(clampd(T, 2000, 40000) / 2000) / 4.3219280948873623 * (N - 1), 0, N - 1.001);
  const int i = int(x);
  const float f = float(x - i);
  const Rgb a = t.c[i], b = t.c[i + 1];
  return { a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f };
}

// ---- names: syllables that can always be said aloud
inline void makeName(uint32_t seed, char* out, int cap) {
  static const char* const ON[] = { "b",  "d",  "k",  "l",  "m",  "n",  "r",  "s",  "t",  "v",  "z",  "th",
                                    "sh", "kr", "tr", "br", "dr", "vel", "h",  "g",  "p",  "f",  "",   "qu" };
  static const char* const VO[] = { "a", "e", "i", "o", "u", "a", "e", "o", "ai", "ea", "io", "au" };
  static const char* const END[] = { "", "", "", "n", "r", "s", "l", "th", "x", "m" };
  Rng r{ seed };
  char w[32];
  int n = 0;
  auto put = [&](const char* s) {
    while (*s && n < 30) w[n++] = *s++;
  };
  const int parts = 2 + (r.upto(10) < 3);
  for (int i = 0; i < parts; i++) {
    put(ON[r.upto(24)]);
    put(VO[r.upto(12)]);
    if (i == parts - 1) put(END[r.upto(10)]);
  }
  w[n] = 0;
  if (w[0] >= 'a' && w[0] <= 'z') w[0] = char(w[0] - 32);
  snprintf(out, size_t(cap), "%s", w);
}

// ---- space
struct V3 {
  double x = 0, y = 0, z = 0;

  V3 operator+(V3 b) const { return { x + b.x, y + b.y, z + b.z }; }
  V3 operator-(V3 b) const { return { x - b.x, y - b.y, z - b.z }; }
  V3 operator*(double t) const { return { x * t, y * t, z * t }; }
};

inline double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

constexpr double CELL = 8;            // ly on a side
constexpr int MAXC = 8;               // stars in one cell at most
constexpr double SUPER = 400000;      // ly: each such cube holds one galaxy or none
constexpr double SUNDIST = 26000;     // home to the middle of our galaxy
// the middle of our galaxy and the axis of its disc, as sky.frag (deep.glsl) draws the band
constexpr V3 HEART{ -0.8786, 0.4549, -0.1510 }, POLE{ 0.4685, 0.7497, -0.4674 };

struct Galaxy {
  V3 mid, pole;
  double size = 1;  // 1 = like ours
  bool is = false;
};

inline Galaxy galaxyAt(uint32_t seed, V3 p) {
  const int x = int(std::floor(p.x / SUPER + 0.5)), y = int(std::floor(p.y / SUPER + 0.5)),
            z = int(std::floor(p.z / SUPER + 0.5));
  if (!x && !y && !z) return { HEART * SUNDIST, POLE, 1.0, true };
  Rng r{ mix(mix(mix(seed ^ 0x6a09e667u, uint32_t(x)), uint32_t(y)), uint32_t(z)) };
  Galaxy g;
  if (r.uni() > 0.4) return g;
  g.is = true;
  g.size = r.range(0.3, 1.4);
  g.mid = V3{ x + r.range(-0.2, 0.2), y + r.range(-0.2, 0.2), z + r.range(-0.2, 0.2) } * SUPER;
  V3 a{ r.range(-1, 1), r.range(-1, 1), r.range(-1, 1) };
  const double l = std::sqrt(dot(a, a));
  g.pole = l > 1e-3 ? a * (1 / l) : POLE;
  return g;
}

// stars to a cubic light year: a disc that thins outwards and away from its plane, and a round bulge in the middle
inline double density(uint32_t seed, V3 p) {
  const Galaxy g = galaxyAt(seed, p);
  if (!g.is) return 0;
  const V3 d = p - g.mid;
  const double h = dot(d, g.pole), d2 = dot(d, d), flat = std::sqrt(d2 > h * h ? d2 - h * h : 0), s = g.size;
  if (flat > 60000 * s) return 0;
  return 0.004 * dexp(-(flat - SUNDIST * s) / (9000 * s) - std::fabs(h) / (900 * s)) +
         0.02 * dexp(-std::sqrt(d2) / (1800 * s));
}

// ---- stars
struct StarId {
  int32_t x = 0, y = 0, z = 0;
  int32_t i = 0;

  bool operator==(const StarId&) const = default;
  bool home() const { return !x && !y && !z && !i; }
};

struct Star {
  StarId id;
  V3 pos;                    // ly
  uint32_t seed = 0;         // everything about its system comes from this
  float T = 0;               // K
  float mass = 0, radius = 0, lum = 0;  // Suns
  Rgb rgb;                   // linear, strongest channel 1
  char cls = 'G';            // O B A F G K M
  char name[16] = {};
};

inline char classOf(double T) {
  return T >= 30000 ? 'O' : T >= 10000 ? 'B' : T >= 7500 ? 'A' : T >= 6000 ? 'F' : T >= 5200 ? 'G' : T >= 3700 ? 'K' : 'M';
}

inline void mainSequence(Star& s, double m) {
  const double L = m < 0.43 ? 0.23 * pw(m, 2.3) : m < 2 ? m * m * m * m : 1.4 * pw(m, 3.5),
               R = pw(m, m < 1 ? 0.8 : 0.57), T = 5772 * std::sqrt(std::sqrt(L / (R * R)));
  s.mass = float(m), s.lum = float(L), s.radius = float(R), s.T = float(T);
  s.cls = classOf(T);
  s.rgb = blackBody(T);
}

// how many stars a cell holds: a Poisson draw with the mean the density gives
inline int cellCount(uint32_t seed, int x, int y, int z, uint32_t& cellSeed) {
  cellSeed = mix(mix(mix(seed, uint32_t(x)), uint32_t(y)), uint32_t(z));
  const double mean =
      clampd(density(seed, { (x + 0.5) * CELL, (y + 0.5) * CELL, (z + 0.5) * CELL }) * CELL * CELL * CELL, 0, 6);
  const double u = (hash(cellSeed ^ 0x3c6ef372u) >> 8) / 16777216.0;
  double p = dexp(-mean), sum = p;
  int n = 0;
  while (u > sum && n < MAXC) {
    p *= mean / ++n;
    sum += p;
  }
  return !x && !y && !z && !n ? 1 : n;  // home is always there
}

inline void makeStar(uint32_t cellSeed, int x, int y, int z, int i, Star& s) {
  s.id = { x, y, z, i };
  s.seed = mix(cellSeed, uint32_t(i) + 1);
  Rng r{ s.seed };
  if (s.id.home()) {
    s.pos = {};
    mainSequence(s, 1.0);
    snprintf(s.name, sizeof s.name, "Home");
    return;
  }
  s.pos = { (x + r.uni()) * CELL, (y + r.uni()) * CELL, (z + r.uni()) * CELL };
  // the shares of the classes as they are near the Sun: most stars are small red ones
  static constexpr double UPTO[6] = { 0.760, 0.880, 0.956, 0.986, 0.9970, 0.99995 },
                          FROM[7] = { 0.01, 0.50, 0.85, 1.07, 1.45, 2.2, 17 },
                          TO[7] = { 0.50, 0.85, 1.07, 1.45, 2.2, 17, 40 };
  const double pick = r.uni();
  int k = 0;
  while (k < 6 && pick >= UPTO[k]) k++;
  const double u = r.uni();
  const double starMass = FROM[k] + (TO[k] - FROM[k]) * u * u;  // more of the light ones within a class
  mainSequence(s, starMass);
  // Brown dwarfs, giants and red supergiants. The cap is the renderer's 2e12 m support limit (~2,872 solar radii).
  const double roll = r.uni();
  if (starMass >= 0.01 && starMass < 0.08) {
    const double Rs = 0.08 + 0.08 * r.uni();
    const double T = 700.0 + 1600.0 * r.uni();
    s.radius = float(Rs);
    s.T = float(T);
    s.lum = float(Rs * Rs * pw(T / 5772.0, 4.0));
    s.rgb = blackBody(T);
    s.cls = classOf(T);
  } else if (starMass > 1.2 && roll < 0.08) {
    const double maxRs = 2.0e12 / 696340000.0;
    const double Rs = std::min(maxRs, std::max(120.0, pw(starMass, 1.15) * (80.0 + 700.0 * r.uni())));
    const double T = 3000.0 + 1700.0 * r.uni();
    s.radius = float(Rs);
    s.T = float(T);
    s.lum = float(Rs * Rs * pw(T / 5772.0, 4.0));
    s.rgb = blackBody(T);
    s.cls = classOf(T);
  } else if (starMass > 1.2 && roll < 0.25) {
    const double Rs = 8.0 + 80.0 * r.uni() * r.uni();
    const double T = 3600.0 + 2000.0 * r.uni();
    s.radius = float(Rs);
    s.T = float(T);
    s.lum = float(Rs * Rs * pw(T / 5772.0, 4.0));
    s.rgb = blackBody(T);
    s.cls = classOf(T);
  }
  makeName(s.seed ^ 0x510e527fu, s.name, sizeof s.name);
}

// all stars of one cell, into out[MAXC]
inline int cellStars(uint32_t seed, int x, int y, int z, Star* out) {
  uint32_t cs;
  const int n = cellCount(seed, x, y, z, cs);
  for (int i = 0; i < n; i++) makeStar(cs, x, y, z, i, out[i]);
  return n;
}

inline bool starById(uint32_t seed, StarId id, Star& out) {
  uint32_t cs;
  if (id.i < 0 || id.i >= cellCount(seed, id.x, id.y, id.z, cs)) return false;
  makeStar(cs, id.x, id.y, id.z, id.i, out);
  return true;
}

inline int cellOf(double v) { return int(std::floor(v / CELL)); }

// the star nearest a place, looking at most `reach` cells out. Shell by shell, and it stops when no further shell can be nearer
inline bool starNear(uint32_t seed, V3 p, Star& out, int reach = 6) {
  const int cx = cellOf(p.x), cy = cellOf(p.y), cz = cellOf(p.z);
  Star tmp[MAXC];
  double best = 1e300;
  for (int ring = 0; ring <= reach && !(ring > 1 && best <= (ring - 1) * CELL * (ring - 1) * CELL); ring++)
    for (int x = -ring; x <= ring; x++)
      for (int y = -ring; y <= ring; y++)
        for (int z = -ring; z <= ring; z++) {
          if (std::abs(x) != ring && std::abs(y) != ring && std::abs(z) != ring) continue;
          const int n = cellStars(seed, cx + x, cy + y, cz + z, tmp);
          for (int i = 0; i < n; i++) {
            const V3 d = tmp[i].pos - p;
            if (dot(d, d) < best) best = dot(d, d), out = tmp[i];
          }
        }
  return best < 1e300;
}

// the nearest star within an angle of the way you look (dir: unit, slope: tangent of the angle). Walks out along the ray and
// stops at the first hit, so a near one costs next to nothing
inline bool starAlong(uint32_t seed, V3 p, V3 dir, Star& out, double maxDist = 200, double slope = 0.05) {
  constexpr double STEP = 4;
  Star tmp[MAXC];
  for (double t = 0.5; t < maxDist; t += STEP) {
    const V3 m = p + dir * (t + STEP * 0.5);
    double best = 1e300;
    const int cx = cellOf(m.x), cy = cellOf(m.y), cz = cellOf(m.z);
    for (int k = 0; k < 27; k++) {  // the cells round this stretch of the ray; it takes only the stars that project into it
      const int n = cellStars(seed, cx + k % 3 - 1, cy + k / 3 % 3 - 1, cz + k / 9 - 1, tmp);
      for (int i = 0; i < n; i++) {
        const V3 d = tmp[i].pos - p;
        const double s = dot(d, dir), off2 = dot(d, d) - s * s, wide = clampd(s * slope, 0, 6);
        if (s >= t && s < t + STEP && off2 <= wide * wide && s < best) best = s, out = tmp[i];
      }
    }
    if (best < 1e300) return true;
  }
  return false;
}

// ---- the stars in the sky: the ones that stand out round you, made again only when you cross into another cell. How bright a star
// is counts for little, how near for much: else all of them would be large white ones, and the small red suns are most of a galaxy
constexpr int SKY = 512, SKYREACH = 6;  // 13 cells on a side: 52 ly round you

struct SkyStar {
  StarId id;
  V3 pos;
  Rgb rgb;
  float lum = 0;
};

struct Sky {
  SkyStar star[SKY];
  float flux[SKY] = {};  // how much each stands out, from where it was last made
  int n = 0;
  int at[3] = {};
  uint32_t seed = 0;
  bool made = false;

  // true if it was made again
  bool update(uint32_t s, V3 p) {
    const int c[3] = { cellOf(p.x), cellOf(p.y), cellOf(p.z) };
    if (made && s == seed && c[0] == at[0] && c[1] == at[1] && c[2] == at[2]) return false;
    made = true, seed = s, n = 0;
    for (int i = 0; i < 3; i++) at[i] = c[i];
    Star tmp[MAXC];
    int faintest = 0;
    for (int x = -SKYREACH; x <= SKYREACH; x++)
      for (int y = -SKYREACH; y <= SKYREACH; y++)
        for (int z = -SKYREACH; z <= SKYREACH; z++) {
          const int m = cellStars(s, c[0] + x, c[1] + y, c[2] + z, tmp);
          for (int i = 0; i < m; i++) {
            const V3 d = tmp[i].pos - p;
            const float f = float(std::pow(double(tmp[i].lum), 0.3) / (dot(d, d) + 0.01));
            int slot = n;
            if (n == SKY) {
              if (f <= flux[faintest]) continue;
              slot = faintest;
            } else n++;
            star[slot] = { tmp[i].id, tmp[i].pos, tmp[i].rgb, tmp[i].lum };
            flux[slot] = f;
            if (n == SKY) {
              faintest = 0;
              for (int k = 1; k < SKY; k++)
                if (flux[k] < flux[faintest]) faintest = k;
            }
          }
        }
    return true;
  }

  // those within the view (dir: unit, cosHalf: of the half angle), as places in star[]
  int inView(V3 p, V3 dir, double cosHalf, int* out, int cap) const {
    int k = 0;
    for (int i = 0; i < n && k < cap; i++) {
      const V3 d = star[i].pos - p;
      const double a = dot(d, dir);
      if (a > 0 && a * a >= cosHalf * cosHalf * dot(d, d)) out[k++] = i;
    }
    return k;
  }
};

// ---- planets
enum Kind { ROCK, ICE, LAVA, OCEAN, DESERT, GAS, KINDS };
inline const char* const KIND[KINDS] = { "rock", "ice", "lava", "ocean", "desert", "gas giant" };

// which of the game's ground formulas makes it (planet.h)
enum Form {
  NOLAND,  // a gas giant: only its moons can be landed on
  EARTH,   // body 0
  MOON,    // body 1, craters and lava plains
  ICEVOX,  // body 2, Rime's cubes
  LAVAVOX  // body 3, Ember's
};

// the numbers the game needs to stand you on it
struct Land {
  Form form = NOLAND;
  uint32_t seed = 1;    // planet::worldSeed; never 0, which is home
  float radius = 0;     // m in the game's scale
  float pull = 0;       // against the home planet (planet::PULL)
  float air = 0;        // density at the sea, kg/m3 (1.225 at home)
  float airHeight = 0;  // m in which it falls to 1/e
  float raise = 0;      // m the land is lifted against the sea, as WLAND is: under 0 more ocean
  float heat = 0;       // added to clime()'s heat
  float rain = 0;       // added to its rain; under 0 wetter, over 0 more desert (the sign clime() uses)
};

struct Moon {
  uint32_t seed = 1;
  float radius = 0;  // Earths
  float orbit = 0;   // planet radii
  float days = 0;    // once round
  float phase = 0;   // turns at time 0
  Kind kind = ROCK;
};

struct Planet {
  uint32_t seed = 1;
  Kind kind = ROCK;
  float au = 0, years = 0, phase = 0, incline = 0;  // orbit: radius, period, turns at time 0, slope to the plane
  float day = 0, tilt = 0;                          // hours, and the tangent of its axis
  float teq = 0, temp = 0;                          // K: from its star alone, and with its air's greenhouse
  float mass = 0, radius = 0;                       // Earths
  float gravity = 0;                                // m/s2
  float air = 0, airHeight = 0;                     // kg/m3, m
  float sea = 0;                                    // share of it under water, ice or lava
  Rgb ground, liquid, sky;
  bool ring = false;
  float ringIn = 0, ringOut = 0;  // planet radii
  int moons = 0;
  Moon moon[3];
  char name[24] = {};
  Land land;
};

inline Rgb between(Rgb a, Rgb b, double t) {
  const float f = float(t);
  return { a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f };
}

inline void makePlanet(const Star& s, int k, double au, Planet& p) {
  p = Planet{};
  p.seed = mix(s.seed, 0x1f83d9abu + uint32_t(k));
  if (!p.seed) p.seed = 1;
  Rng r{ p.seed };
  p.au = float(au);
  p.years = float(std::sqrt(au * au * au / s.mass));  // Kepler
  p.phase = float(r.uni());
  p.incline = float(r.range(-0.05, 0.05));
  p.day = float(r.range(8, 60));
  p.tilt = float(r.range(0, 0.6));
  const double teq = 278.5 * 0.915 * std::sqrt(std::sqrt(double(s.lum))) / std::sqrt(au);  // albedo 0.3
  p.teq = float(teq);
  const bool giant = teq < 180 && r.uni() < 0.55;
  const double u = r.uni();
  const double rad = giant ? 3.5 + 7.7 * u * u : 0.35 + 1.45 * u;
  p.radius = float(rad);
  p.mass = float(giant ? r.range(0.8, 4.5) * rad * rad : pw(rad, 3.7));
  p.gravity = float(9.81 * p.mass / (rad * rad));
  // does it keep air: how hard it is to leave against how hot the gas is
  const double hold = p.mass / rad / (teq / 255);
  double rho = 0;
  if (giant) rho = 1.3;
  else if (hold > 0.35 && r.uni() > 0.12) rho = clampd(1.2 * hold * r.range(0.3, 1.8), 0.02, 6);
  const double temp = teq + 33 * clampd(rho / 1.2, 0, 3);
  p.temp = float(temp);
  p.air = float(rho);
  // 8400 m at home: with the temperature, against the pull
  p.airHeight = rho > 0 ? float(clampd(8400 * (temp / 288) / (p.gravity / 9.81), 2000, 40000)) : 0.f;

  if (giant) p.kind = GAS;
  else if (temp > 750) p.kind = LAVA;
  else if (temp < 255) p.kind = rho > 0 || r.uni() < 0.5 ? ICE : ROCK;
  else if (rho <= 0.05) p.kind = ROCK;
  else if (temp > 325) p.kind = temp < 600 ? DESERT : ROCK;
  else p.kind = r.uni() < 0.7 ? OCEAN : DESERT;

  const double v = r.uni(), w = r.uni();
  switch (p.kind) {
    case ROCK:
      p.ground = between({ 0.31f, 0.30f, 0.28f }, { 0.24f, 0.14f, 0.09f }, v * v);
      break;
    case ICE:
      p.sea = float(r.range(0.3, 0.9));
      p.ground = between({ 0.80f, 0.82f, 0.86f }, { 0.62f, 0.70f, 0.80f }, v);
      p.liquid = { 0.30f, 0.48f, 0.62f };
      break;
    case LAVA:
      p.sea = float(r.range(0.15, 0.6));
      p.ground = between({ 0.06f, 0.05f, 0.05f }, { 0.16f, 0.08f, 0.05f }, v);
      p.liquid = { 1.0f, 0.28f, 0.03f };
      break;
    case OCEAN:
      p.sea = float(r.range(0.35, 0.95));
      p.ground = between({ 0.08f, 0.13f, 0.04f }, v < 0.7 ? Rgb{ 0.20f, 0.24f, 0.08f } : Rgb{ 0.24f, 0.07f, 0.12f }, w);
      p.liquid = between({ 0.01f, 0.04f, 0.09f }, { 0.02f, 0.15f, 0.14f }, v);
      break;
    case DESERT:
      p.sea = float(r.range(0, 0.08));
      p.ground = between({ 0.46f, 0.38f, 0.25f }, { 0.42f, 0.17f, 0.08f }, v);
      p.liquid = { 0.05f, 0.10f, 0.10f };
      break;
    default:
      p.ground = between({ 0.55f, 0.42f, 0.28f }, v < 0.5 ? Rgb{ 0.20f, 0.36f, 0.66f } : Rgb{ 0.72f, 0.66f, 0.52f }, w);
  }
  // the sky by day: blue scatter, redder where there is dust, paler under a red sun
  if (rho > 0) {
    Rgb air = p.kind == DESERT ? between({ 0.55f, 0.40f, 0.30f }, { 0.30f, 0.45f, 0.85f }, w)
              : p.kind == LAVA ? Rgb{ 0.75f, 0.30f, 0.14f }
                               : between({ 0.23f, 0.52f, 1.0f }, { 0.35f, 0.75f, 0.80f }, w * w);
    p.sky = { air.r * (0.5f + 0.5f * s.rgb.r), air.g * (0.5f + 0.5f * s.rgb.g), air.b * (0.5f + 0.5f * s.rgb.b) };
  } else p.sky = { 0, 0, 0 };

  if (r.uni() < (giant ? 0.45 : 0.03)) {
    p.ring = true;
    p.ringIn = float(r.range(1.3, 1.7));
    p.ringOut = p.ringIn + float(r.range(0.3, 1.2));
  }
  p.moons = giant ? 1 + r.upto(3) : rad < 0.6 ? 0 : r.upto(10) < 5 ? 0 : r.upto(10) < 8 ? 1 : 2;
  double orbit = p.ring ? p.ringOut + 1.5 : r.range(3, 6);
  for (int i = 0; i < p.moons; i++) {
    Moon& m = p.moon[i];
    m.seed = mix(p.seed, 0x5be0cd19u + uint32_t(i));
    if (!m.seed) m.seed = 1;
    m.radius = float(clampd(rad * r.range(0.05, 0.27), 0.08, 0.6));
    m.orbit = float(orbit);
    orbit *= r.range(1.5, 2.4);
    // Kepler round the planet: 27.3 days at 60 radii of one Earth mass
    const double a = m.orbit / 60.0;
    m.days = float(27.32 * std::sqrt(a * a * a * rad * rad * rad / p.mass));
    m.phase = float(r.uni());
    m.kind = teq < 200 && r.uni() < 0.6 ? ICE : ROCK;
  }

  // what the game's formulas need. Sizes are squeezed as the home planet's are: one Earth is 120 km
  Land& l = p.land;
  l.seed = p.seed;
  l.pull = p.gravity / 9.81f;
  l.air = p.air;
  l.airHeight = p.airHeight;
  l.form = p.kind == GAS                      ? NOLAND
           : p.kind == LAVA                   ? LAVAVOX
           : p.kind == ICE                    ? ICEVOX
           : p.kind == ROCK                   ? MOON
                                              : EARTH;
  // the sizes each form can take today: the Planet radius slider for EARTH, the fixed radii of the others
  l.radius = l.form == EARTH    ? float(clampd(rad * 120000, 60000, 240000))
             : l.form == MOON   ? 31700.f
             : l.form == NOLAND ? float(rad * 120000)
                                : 20000.f;
  if (l.form == EARTH) {
    l.raise = float(clampd((0.6 - p.sea) * 40, -14, 24));
    l.heat = float(clampd((temp - 288) / 40, -0.7, 0.7));
    l.rain = p.kind == DESERT ? 0.45f : float(r.range(-0.15, 0.1));
  }
}

// planets of a star, from the inside out, into out[8]. The home star has none here: the game's own worlds are its system
inline int planetsOf(const Star& s, Planet* out) {
  if (s.id.home()) return 0;
  Rng r{ s.seed ^ 0x9b05688cu };
  const int n = 1 + r.upto(8);
  // spaced by a factor, scaled with the star's light, so there is something in the warm belt of most
  double au = std::sqrt(double(s.lum)) * 0.07 * pw(8, r.uni());
  const double clear = 0.00465 * s.radius * 4;  // well outside the star itself
  if (au < clear) au = clear;
  for (int k = 0; k < n; k++) {
    makePlanet(s, k, au, out[k]);
    static const char* const NUM[8] = { "I", "II", "III", "IV", "V", "VI", "VII", "VIII" };
    snprintf(out[k].name, sizeof out[k].name, "%s %s", s.name, NUM[k]);
    au *= r.range(1.45, 2.0);
  }
  return n;
}

}  // namespace universe

#ifdef _MSC_VER
#pragma float_control(pop)
#endif
