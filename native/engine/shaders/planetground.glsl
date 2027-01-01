// What the planet is made of and how its sea moves. Included by common.glsl.
#define PL pc.g.PLN
const int O_HILL = 4, O_FINE = 7, O_BROAD = 11, O_DRAIN = 12, O_TUFT = 13, O_PEBBLE = 14, O_CLOUD = 15, O_RIVER = 21, O_COVE = 22,
          O_RIDGE = 23, O_WARM = 24, O_RAIN = 25, O_CREEK = 26, O_CANYON = 27;
const uint OSEED[28] = uint[](0x5f3759dfu, 0xfd6ed398u, 0x9ba64d51u, 0x39ddc70au, 0xff049b4eu, 0x27c57884u, 0x417d0da2u,
                              0x5f3759d1u, 0x5f3759d2u, 0x5f3759d3u, 0x5f3759d4u, 0x5f3759e4u, 0x5f3671f4u, 0x318de8c0u,
                              0x741c15a2u, 0x11u, 0x12u, 0x13u, 0x14u, 0x15u, 0x16u, 0x2f1b3c77u, 0x66d1a9e3u, 0x39c5e1b7u,
                              0x1e3779b1u, 0x5bd1e995u, 0x0c2f3a71u, 0x7a41d20fu);
uint gseed(int k) { return OSEED[k] ^ uint(PL.seed.x); }  // the world's seed, 0 for the default land

// The light of the sun outside the air. gone.w: whole part, how hot it is in K when it is not the one of home; the rest is the
// jump between two stars. Planck's law at red, green and blue, against the home sun of 5772 K, the strongest of the three 1
vec3 sunWhite() {
  float T = floor(pc.g.gone.w);
  vec3 c = vec3(1.0, 0.97, 0.92);
  if (T > 500.0) {
    vec3 x = exp(vec3(-23587.0, -26160.0, -30942.0) * (1.0 / T - 1.0 / 5772.0));
    c *= x / max(x.r, max(x.g, x.b));
  }
  return 20.0 * c;
}

// How much the air scatters red, green and blue light, in a metre. The first is the air of home; at other stars it is another gas or
// dust: teal, violet, rose, amber, or thin and dark
const vec3 AIRS[6] = vec3[](vec3(2.9e-5, 6.75e-5, 16.55e-5), vec3(2.6e-5, 11.0e-5, 10.0e-5), vec3(8.0e-5, 4.6e-5, 16.0e-5),
                            vec3(12.0e-5, 6.6e-5, 8.0e-5), vec3(12.0e-5, 8.2e-5, 3.6e-5), vec3(1.4e-5, 3.0e-5, 8.5e-5));
// what stands in for green in the leaves there
const vec3 LEAVES[7] = vec3[](vec3(1.0), vec3(2.10, 0.50, 0.32), vec3(1.25, 0.62, 2.00), vec3(1.80, 1.02, 0.16), vec3(0.28, 1.10, 1.35),
                              vec3(1.85, 0.74, 1.15), vec3(0.75, 0.95, 1.05));

// c: light from a surface under this sun. Only what is green changes: not sea, sand, wood or stone
vec3 otherLeaves(vec3 c) {
  int k = PL.seed.z & 255;
  if (k == 0) return c;
  vec3 w = sunWhite() * 0.05, a = c / max(w, vec3(0.05));
  float g = max(a.g, 1e-5), much = smoothstep(0.03, 0.22, (g - max(a.r, a.b)) / g) * smoothstep(0.90, 0.60, a.b / g);
  return mix(c, dot(a, vec3(0.25, 0.65, 0.10)) * LEAVES[k] * w, much);
}

// the land of another planet: metres it is raised against the sea, and what is added to its heat and rain
float landRaise() { return float((PL.seed.y << 16) >> 24); }
float landHeat() { return 0.01 * float((PL.seed.y << 8) >> 24); }
float landRain() { return 0.01 * float((PL.seed.z << 16) >> 24); }

const float OAMP[7] = float[](170.667, 85.333, 42.667, 21.333, 28.0, 10.0, 3.0);
// the survival planet (planet.h, AWILD and the others)
#define WILD (PL.ices.w == 1)
const float OWILD[7] = float[](40.0, 24.0, 12.0, 7.0, 4.0, 2.0, 0.8), WMOUNT = 0.15, WHILL = 0.20, WLAND = 14.0;

// Tectonic landforms on the survival planet (planet.h tectonicLift has the same sums): plate-boundary arcs on the
// sphere. Style 0 convergent: a trench beside a mountain belt on the overriding side; 1 divergent: a rift valley with
// raised shoulders; 2 transform: a shallow trough and low ridge. The scarp slot is the fresh offset grown by large
// earthquakes: a step across the boundary (thrust/normal) or a pressure ridge and furrow (transform). Returns the
// height change (m) and adds slope per radius.
const float SCARP_WIDTH = 0.005;
float arcBell(float x, float c, float s, out float d) {
  float q = (x - c) / s, e = exp(-q * q);
  d = -2.0 * q / s * e;
  return e;
}
float tectonicLift(vec3 dl, inout vec3 g) {
  if (PL.arcN.x <= 0 && PL.volcN.x <= 0) return 0.0;
  vec3 n = normalize(PL.N + dl), grad = vec3(0.0);
  float lift = 0.0;
  for (int k = 0; k < 16; k++) {
    if (k >= PL.arcN.x) break;
    vec4 A4 = PL.arc[4 * k], B4 = PL.arc[4 * k + 1], P4 = PL.arc[4 * k + 2], S4 = PL.arc[4 * k + 3];
    vec3 a = A4.xyz, b = B4.xyz;
    float style = A4.w, side = B4.w, amp = P4.x, width = P4.y, scarp = S4.x, scarpCentre = S4.y, scarpSpan = S4.z;
    vec3 cr = cross(a, b);
    float cl = length(cr);
    if (cl <= 1e-9) continue;
    vec3 v = cr / cl, t0 = cross(v, a);
    float L = atan(dot(b, t0), dot(b, a));
    if (L <= 1e-6) continue;
    float al = atan(dot(n, t0), dot(n, a));
    if (al <= 0.0 || al >= L) continue;
    float margin = min(0.12 * L, 0.45), wa = smoothstep(0.0, margin, al), wb = smoothstep(0.0, margin, L - al), wIn = wa * wb;
    if (wIn <= 0.0) continue;
    float across = asin(clamp(dot(n, v), -1.0, 1.0));
    float cosA = max(sqrt(max(0.0, 1.0 - dot(n, v) * dot(n, v))), 1e-3);
    vec3 acrossDir = v / cosA;
    if (width > 1e-6) {
      float u = across / width;
      float f = 0.0, df = 0.0, d1, d2, d3;
      if (style < 0.5) {
        float x = u * side;
        float ridge = arcBell(x, 0.55, 0.50, d1), foot = arcBell(x, 1.45, 0.80, d2), trench = arcBell(x, -0.40, 0.38, d3);
        f = ridge + 0.30 * foot - 0.50 * trench;
        df = (d1 + 0.30 * d2 - 0.50 * d3) * side;
      } else if (style < 1.5) {
        float au = abs(u), su = u < 0.0 ? -1.0 : 1.0;
        float rift = arcBell(u, 0.0, 0.38, d1), sh = arcBell(au, 0.95, 0.50, d2);
        f = -0.55 * rift + 0.35 * sh;
        df = -0.55 * d1 + 0.35 * d2 * su;
      } else {
        float au = abs(u), su = u < 0.0 ? -1.0 : 1.0;
        float tr = arcBell(u, 0.0, 0.28, d1), sh = arcBell(au, 0.70, 0.45, d2);
        f = -0.15 * tr + 0.10 * sh;
        df = -0.15 * d1 + 0.10 * d2 * su;
      }
      float A = amp * PL.R;
      lift += A * wIn * f;
      float tIn = clamp(al / margin, 0.0, 1.0), tOut = clamp((L - al) / margin, 0.0, 1.0);
      float dwIn = (6.0 * tIn * (1.0 - tIn) / margin) * wb - wa * (6.0 * tOut * (1.0 - tOut) / margin);
      grad += acrossDir * (A * wIn * df / width) + t0 * (A * f * dwIn);
    }
    if (scarp > 0.0) {
      float spanAng = max(scarpSpan, 1e-4) * L, off = al - scarpCentre * L;
      float fade = max(0.30 * spanAng, 0.02 * L);
      float waS = smoothstep(0.0, fade, spanAng + off), wbS = smoothstep(0.0, fade, spanAng - off), wS = waS * wbS;
      if (wS > 0.0) {
        float uS = across / SCARP_WIDTH;
        float fS = 0.0, dfS = 0.0;
        if (style < 1.5) {
          float x = uS * side, tt = clamp((x + 1.0) * 0.5, 0.0, 1.0);
          float st = tt * tt * (3.0 - 2.0 * tt) - 0.5;
          if (style < 0.5) {
            fS = st;
            dfS = 3.0 * tt * (1.0 - tt) * side;
          } else {
            fS = -st;
            dfS = -3.0 * tt * (1.0 - tt) * side;
          }
        } else {
          float d1, d2;
          float r1 = arcBell(uS, 0.9, 0.55, d1), r2 = arcBell(uS, -0.9, 0.55, d2);
          fS = 0.6 * (r1 - r2);
          dfS = 0.6 * (d1 - d2);
        }
        float AS = scarp * PL.R;
        lift += AS * wS * fS;
        float tS1 = clamp((spanAng + off) / fade, 0.0, 1.0), tS2 = clamp((spanAng - off) / fade, 0.0, 1.0);
        float dwS = (6.0 * tS1 * (1.0 - tS1) / fade) * wbS - waS * (6.0 * tS2 * (1.0 - tS2) / fade);
        grad += acrossDir * (AS * wS * dfS / SCARP_WIDTH) + t0 * (AS * fS * dwS);
      }
    }
  }
  // Volcano cones: the same shape and slope as planet.h tectonicLift (concave flanks, bowl crater, caldera basin).
  for (int k = 0; k < 12; k++) {
    if (k >= PL.volcN.x) break;
    vec4 C4 = PL.volcano[2 * k], S4 = PL.volcano[2 * k + 1];
    vec3 c = C4.xyz;
    float vr = S4.x, vh = S4.y, vcrater = S4.z, vdep = S4.w;
    if (vr <= 1e-6 || vh <= 0.0) continue;
    float ang = acos(clamp(dot(n, c), -1.0, 1.0)), u = ang / vr;
    if (u < 0.0 || u >= 1.0) continue;
    float uc = clamp(vcrater, 0.02, 0.65);
    float f = 0.0, df = 0.0;
    if (u < uc) {
      float q = u / uc, drop = min(vdep / max(vh, 1e-6), 2.5);
      f = 1.0 - drop * (1.0 - q * q);
      df = 2.0 * drop * q / uc;
    } else {
      float s = (u - uc) / (1.0 - uc), rem = max(0.0, 1.0 - s);
      f = rem * sqrt(rem);
      df = -1.5 * sqrt(rem) / (1.0 - uc);
    }
    float A = vh * PL.R;
    lift += A * f;
    vec3 toward = c - n * dot(n, c);
    float tl = length(toward);
    if (tl > 1e-9) grad -= toward * (A * df / (vr * tl));
  }
  grad -= n * dot(grad, n);
  g += grad;
  return lift;
}

uint phash(uint v) {
  v ^= v >> 16;
  v *= 0x7feb352du;
  v ^= v >> 15;
  v *= 0x846ca68bu;
  return v ^ (v >> 16);
}

// value noise on a lattice fixed in the planet: .x value -1..1, .yzw its slope per step of one radius
vec4 latNoise(ivec3 I, vec3 q, float f, uint s) {  // I: whole cells, q: the rest, f: cells per radius
  vec3 b = floor(q), u = q - b;
  ivec3 i = I + ivec3(b);
  vec3 w = u * u * u * (u * (6.0 * u - 15.0) + 10.0), dw = 30.0 * u * u * (u - 1.0) * (u - 1.0);
  uint x0 = s ^ phash(uint(i.x) + 0x9e3779b9u), x1 = s ^ phash(uint(i.x + 1) + 0x9e3779b9u), y0 = phash(uint(i.y) + 0x85ebca6bu),
       y1 = phash(uint(i.y + 1) + 0x85ebca6bu), z0 = phash(uint(i.z) + 0xc2b2ae35u), z1 = phash(uint(i.z + 1) + 0xc2b2ae35u);
  const float S = 2.0 / 4294967295.0;
  vec4 a = vec4(phash(x0 ^ y0 ^ z0), phash(x1 ^ y0 ^ z0), phash(x0 ^ y1 ^ z0), phash(x1 ^ y1 ^ z0)) * S - 1.0,
       c = vec4(phash(x0 ^ y0 ^ z1), phash(x1 ^ y0 ^ z1), phash(x0 ^ y1 ^ z1), phash(x1 ^ y1 ^ z1)) * S - 1.0;
  vec4 m = mix(a, c, w.z), dz = (c - a) * dw.z;
  vec2 r = mix(m.xz, m.yw, w.x), rz = mix(dz.xz, dz.yw, w.x), rx = (m.yw - m.xz) * dw.x;
  return vec4(mix(r.x, r.y, w.y), f * vec3(mix(rx.x, rx.y, w.y), (r.y - r.x) * dw.y, mix(rz.x, rz.y, w.y)));
}

uint planetSeedBits() { return floatBitsToUint(PL.build[14]); }
vec4 planetNoise(int k, vec3 dl) { return latNoise(PL.I[k], PL.F[k] + PL.f[k] * dl, PL.f[k], OSEED[k] ^ planetSeedBits()); }

// gullies: stripes that run down the slope, on the lattice of octave k with a point jittered in each cell. across: unit, along
// the contour. .x -1..1, .yzw its slope per radius (the weights' own slope left out, in planet.h too). planet.h gully() is the
// same
vec4 gully(int k, vec3 dl, vec3 across) {
  float f = PL.f[k];
  vec3 q = PL.F[k] + f * dl, b = floor(q), u = q - b;
  ivec3 i = PL.I[k] + ivec3(b);
  vec3 w = u * u * u * (u * (6.0 * u - 15.0) + 10.0);
  uint s = OSEED[k] ^ 0x6a09e667u ^ planetSeedBits();
  float v = 0.0;
  vec3 dv = vec3(0.0);
  for (int c = 0; c < 8; c++) {
    ivec3 o = ivec3(c & 1, (c >> 1) & 1, c >> 2);
    uint h = phash(s ^ phash(uint(i.x + o.x) + 0x9e3779b9u) ^ phash(uint(i.y + o.y) + 0x85ebca6bu) ^
                   phash(uint(i.z + o.z) + 0xc2b2ae35u));
    vec3 d = u - vec3(o) - vec3(float(h & 1023u), float((h >> 10) & 1023u), float((h >> 20) & 1023u)) / 1023.0;
    float wt = (o.x == 1 ? w.x : 1.0 - w.x) * (o.y == 1 ? w.y : 1.0 - w.y) * (o.z == 1 ? w.z : 1.0 - w.z);
    float ph = 6.2831853 * dot(d, across);
    v += wt * cos(ph);
    dv -= wt * sin(ph) * 6.2831853 * f * across;
  }
  return vec4(v, dv);
}

// an octave finer than the pixel would only flicker
float seen(int k, float foot) { return clamp(PL.R / (PL.f[k] * 3.0 * foot) - 0.6, 0.0, 1.0); }

// the step from where the chart touches to the point p of it
vec3 chartStep(vec2 p) {
  vec2 a = p / PL.R;
  float d2 = dot(a, a), s = sqrt(1.0 + d2);
  return (PL.X * a.x + PL.Z * a.y - PL.N * (d2 / (s + 1.0))) / s;
}

// far away, p is a direction and a distance along the globe from the camera
vec3 stepAt(vec2 p) {
  vec2 d = p - pc.g.cam.xz;
  float r2 = dot(d, d);
  if (r2 < 360000.0) return chartStep(p);
  float r = sqrt(r2), t = r / PL.R, h = sin(0.5 * t);
  return PL.cd + (PL.cx * d.x + PL.cz * d.y) * (sin(t) / r) - PL.cn * (2.0 * h * h);
}

// where a point of height y over p stands, seen from the camera: the globe falls away with distance
vec3 placeAt(vec2 p, float y) {
  vec2 d = p - pc.g.cam.xz;
  float r = length(d), t = r / PL.R;
  if (r < 1.0) return vec3(p.x, y, p.y);
  // High ground is wider than the chart says, but what stands near you is placed by the chart. So the widening comes on slowly: on
  // a rock that is a third higher than its chart, all of it at once tore the ground open in a ring round your feet
  float rho = PL.R + y - PL.sea, h = sin(0.5 * t),
        out_ = mix(PL.R, rho, smoothstep(1.0, min(40.0, 0.7 * PL.R), r)) * sin(t) / r;
  return pc.g.cam + vec3(d.x * out_, y - pc.g.cam.y - 2.0 * rho * h * h, d.y * out_);
}

// y: height over the sea, g: its slope per radius; m, mg: the same without the small bumps. near: how close a river is (1 at its
// banks), calm: 1 on a river's water, flow: which way it runs on the chart
// ---- waterfalls. planet.h finds their places and has the same shape
float ssmin(float a, float b, float k) {
  float h = clamp(0.5 + 0.5 * (b - a) / k, 0.0, 1.0);
  return mix(b, a, h) - k * h * (1.0 - h);
}

// metres from the middle of the stream above
float fallBend(float u, float v) { return v + 0.9 * sin(min(u, 0.0) * 0.28); }

float fallShape(float y, float u, float v, float b1, float b2, float top, float run) {
  float uu = u - 0.016 * v * v + 1.3 * b1 + 0.45 * b2, side = 1.0 - smoothstep(15.0, 40.0, length(vec2(min(u, 0.0) * 0.8, v))),
        t = clamp(uu / 2.6, 0.0, 1.0);
  float ground = max(y, top + 0.5 * b1 + 0.02 * max(-u, 0.0)),
        up = mix(y, ground, side) - 0.50 * smoothstep(2.1, 0.8, abs(fallBend(u, v))) * smoothstep(-22.0, -15.0, u) * side;
  float a = max(0.0, length(vec2(u - clamp(u, 2.5, run), v)) - 2.2), low = ssmin(y, -1.6 + 0.09 * a * a, 0.6);
  return mix(low, up, 1.0 - 0.56 * smoothstep(0.0, 0.34, t) - 0.44 * smoothstep(0.62, 1.0, t));
}

bool fallHere(vec3 dl, out int i, out vec2 uv) {
  for (i = 0; i < PL.falls.x; i++) {
    vec3 d = dl - PL.fall[3 * i].xyz;
    if (dot(d, d) * PL.R * PL.R < 2116.0) {
      uv = vec2(dot(d, PL.fall[3 * i + 1].xyz), dot(d, PL.fall[3 * i + 2].xyz)) * PL.R;
      return true;
    }
  }
  uv = vec2(1e3);
  return false;
}

// rock that neither slides nor is dug: the cliff, the bed above it and the pool. 0 to 1
float fallRock(vec2 uv, vec3 dl) {
  float uu = uv.x - 0.016 * uv.y * uv.y + 1.3 * planetNoise(9, dl).x + 0.45 * planetNoise(10, dl).x;
  return max(smoothstep(-1.3, -0.5, uu) * smoothstep(4.2, 3.0, uu) * smoothstep(31.0, 24.0, abs(uv.y)),
             max(smoothstep(2.7, 1.9, abs(fallBend(uv.x, uv.y))) * smoothstep(-18.0, -16.0, uv.x) * smoothstep(2.0, 0.5, uv.x),
                 smoothstep(5.2, 3.8, length(vec2(uv.x - clamp(uv.x, 2.5, 7.0), uv.y)))));
}

// the water on its way down: how much of it is here. x: from the spring to the foot of the cliff
float fallWater(vec2 uv) {
  float w = fallBend(uv.x, uv.y), b = uv.x < 0.0 ? 1.0 : 1.0 + 0.16 * uv.x;
  return clamp(1.0 - w * w / (1.9 * b * b), 0.0, 1.0) * smoothstep(-16.5, -15.0, uv.x) * smoothstep(4.6, 3.2, uv.x);
}

// ---- the moon (planet.h has the same sums). Plains of old lava between highlands, and bowls of every size from 6 km to a hand's
// breadth. An octave of craters is a lattice of cells: a cell may hold one bowl, its middle, size and age out of the cell's
// numbers
// LUNA: a world without sea, rivers and life, the moon and the two outer worlds. AIRLESS: the moon alone
#define LUNA (PL.falls.w >= 1)
#define AIRLESS (PL.falls.w == 1 && PL.solid.y == 0)
#define BLOCK (PL.falls.w >= 2)
// a loose rock (planet.h, Loose): 2 an asteroid, 3 a piece of the planet, 4 a piece of the moon
#define ROCKY (PL.ices.w >= 2)
#define BLOCKFN
uint blockSalt() { return uint(PL.blockOn.w); }
#include "blockland.glsl"
// radius, and how far the ground lies above it, so that nothing is ever below the level the sea would have
const float RMOON = ATOMICS_MOON_RADIUS, MOONUP = ATOMICS_MOON_UP;
// The moon you see may be the one of another star (System in planet.h): smaller, of another colour, its great craters elsewhere
float moonBig() { return PL.seed.w == 0 ? RMOON : RMOON * 0.001 * float((PL.seed.w >> 8) & 1023); }

vec3 moonTint() {
  int k = PL.seed.w & 7;
  return k == 0   ? vec3(1.0)
         : k == 1 ? vec3(1.15, 0.60, 0.36)   // rust
         : k == 2 ? vec3(1.70, 1.95, 2.20)   // ice
         : k == 3 ? vec3(1.55, 1.22, 0.42)   // sulphur
         : k == 4 ? vec3(0.42, 0.40, 0.42)   // coal
         : k == 5 ? vec3(0.52, 0.84, 0.72)   // copper salts
                  : vec3(0.86, 0.62, 0.66);  // rose
}

// the rock colour of the solid planets of the home system (solid.x: 1 Mercury, 2 Venus, 3 Mars, 4 Pluto, 5 Ceres,
// 6 Eris, 7 Haumea, 8 Makemake)
vec3 solidTint() {
  int k = PL.solid.x;
  return k == 1   ? vec3(1.12, 1.08, 1.02)   // Mercury: grey-brown rock
         : k == 2 ? vec3(1.46, 1.33, 0.78)   // Venus: cream and ochre under the clouds
         : k == 3 ? vec3(1.72, 0.82, 0.47)   // Mars: rust
         : k == 4 ? vec3(1.32, 1.21, 1.10)   // Pluto: pale tan ice
         : k == 5 ? vec3(1.02, 0.98, 0.92)   // Ceres: dark grey
         : k == 6 ? vec3(1.55, 1.58, 1.62)   // Eris: pale grey ice
         : k == 7 ? vec3(1.62, 1.66, 1.70)   // Haumea: bright ice
         : k == 8 ? vec3(1.48, 0.98, 0.72)   // Makemake: red-brown ice
                  : vec3(1.0);
}

vec3 lookTurned(vec3 v) {
  int c = PL.seed.w, k = (c >> 6) & 3;
  if (k == 1) v = v.yzx;
  else if (k == 2) v = v.zxy;
  return vec3((c & 8) != 0 ? -v.x : v.x, (c & 16) != 0 ? -v.y : v.y, (c & 32) != 0 ? -v.z : v.z);
}

// the seed of the world, also while you stand on a loose rock, where PL.seed.x has the rock's mixed in: its two halves come with
// the numbers of the belt (Game::rockNumbers)
uint landSeed(int k) {
  return PL.ices.w >= 2 ? OSEED[k] ^ (uint(PL.floors[46].x) | uint(PL.floors[46].y) << 16) : gseed(k);
}

const int CRAT[11] = int[](4, 5, 6, 15, 16, 17, 18, 19, 20, 21, 22);
const float MF[24] = float[](3.52, 9.06, 24.4, 63.4, 1.585, 3.96, 9.9, 792.5, 2641.7, 6604.0, 26417.0, 191.0, 38.0, 11321.0,
                             4403.0, 24.77, 62.2, 154.6, 386.6, 960.6, 2438.0, 6096.0, 15095.0, 13.8);
// how much lava plain, how much bright young rubble, where moonAt looked last
float eMaria = 0.0, eFresh = 0.0, eSeen = 1.0;

float bedLike(int c, int s) { return float(phash(uint(c + 1000) ^ phash(uint(s) + 77u)) >> 8) / 16777216.0; }

// smoothstep and its slope
float rise(float a, float b, float x, out float d) {
  float t = clamp((x - a) / (b - a), 0.0, 1.0);
  d = 6.0 * t * (1.0 - t) / (b - a);
  return t * t * (3.0 - 2.0 * t);
}

float eBall = RMOON;  // the radius of the ball that craters() digs into

vec4 craters(ivec3 I, vec3 q, float f, uint seed) {
  vec3 b = floor(q - 0.5), u = q - b;
  ivec3 i = I + ivec3(b);
  vec4 r = vec4(0.0);
  uint X[2] = uint[](phash(uint(i.x) + 0x9e3779b9u), phash(uint(i.x + 1) + 0x9e3779b9u)),
       Y[2] = uint[](phash(uint(i.y) + 0x85ebca6bu), phash(uint(i.y + 1) + 0x85ebca6bu)),
       Z[2] = uint[](phash(uint(i.z) + 0xc2b2ae35u), phash(uint(i.z + 1) + 0xc2b2ae35u));
  for (int c = 0; c < 8; c++) {
    uint h = phash(seed ^ X[c & 1] ^ Y[c >> 1 & 1] ^ Z[c >> 2]), g = phash(h + 0x9e3779b9u);
    if ((g & 255u) > 150u) continue;
    vec3 d = u - vec3(c & 1, c >> 1 & 1, c >> 2) - vec3(h & 1023u, h >> 10 & 1023u, h >> 20 & 1023u) / 1023.0;
    float t = float(g >> 8 & 1023u) / 1023.0, age = 0.25 + 0.75 * float(g >> 18 & 1023u) / 1023.0, rr = 0.09 + 0.22 * t * t,
          s = dot(d, d) / (rr * rr);
    if (s >= 2.56) continue;
    // a bowl, a sharp rim, rubble that thins out; in the middle of a large one a peak
    float rad = rr * eBall / f, big = smoothstep(400.0, 3000.0, rad), D = mix(0.28, 0.13, big), p, e;
    if (s < 1.0) {
      float k = 0.07 * big * exp(-28.0 * s);
      p = (D + 0.06) * s - D + k;
      e = D + 0.06 - 28.0 * k;
    } else {
      float w = (2.56 - s) / 1.56;
      p = 0.06 * w * w;
      e = -0.12 * w / 1.56;
    }
    r.x += rad * age * p;
    r.yzw += d * (rad * age * e * 2.0 / (rr * rr) * f);
    eFresh += eSeen * smoothstep(0.84, 1.0, age) * (1.0 - s / 2.56);
  }
  return r;
}

struct Earth {
  float y;
  vec3 g;
  float m;
  vec3 mg;
  float near, calm;
  vec2 flow;
  float dune;
};

// false: only the shape of the land is wanted (m, mg, climate), not its last few centimetres (y, g, eF)
bool eFine = true;
// the noise the last call of earthAt worked out, each already faded by seen(): octaves 0 to 6, then O_FINE to O_FINE + 3. What
// follows at the same place takes it from here
float eO[7] = float[](0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0), eF[4] = float[](0.0, 0.0, 0.0, 0.0), eBroad = 0.0, eTuft = 0.0;
// the great craters: where (from the moon's middle) and how wide against the moon's radius. A flat floor, a steep wall in steps,
// a peak in the middle; the first seven are young and threw bright streaks far over the land the same numbers stand in planet.h
const int GREAT = 14;
const vec4 GREATS[GREAT] =
    vec4[](vec4(0.3928031, 0.9179325, -0.0557287, 0.1640379), vec4(-0.5385133, 0.7494317, 0.3851695, 0.0473186),
           vec4(0.0903765, 0.6266818, -0.7740168, 0.0820189), vec4(0.7317730, 0.5011141, 0.4619447, 0.0347003),
           vec4(-0.9206504, 0.3454828, 0.1817815, 0.1356467), vec4(0.6076446, 0.1343485, -0.7827634, 0.0599369),
           vec4(-0.1989706, 0.1358773, 0.9705401, 0.0283912), vec4(-0.6976649, -0.1260910, -0.7052409, 0.1041009),
           vec4(0.8922973, -0.1266816, 0.4333098, 0.0394322), vec4(-0.8770683, -0.3749702, 0.3002474, 0.0694006),
           vec4(0.6032677, -0.5634746, -0.5644151, 0.1924290), vec4(0.0128231, -0.6665674, 0.7453344, 0.0441640),
           vec4(-0.5661709, -0.8124997, -0.1389057, 0.0914826), vec4(0.3675535, -0.9190331, -0.1424172, 0.0315457));
float eRay = 0.0;
vec3 eDlRock = vec3(0.0);  // where rockAt looked last

vec4 greatCraters(bool ball, vec3 a, float foot) {
  vec4 r = vec4(0.0);
  eRay = 0.0;
  int many = PL.seed.w == 0 ? GREAT : (PL.seed.w >> 18) & 15;
  float moonR = moonBig();
  for (int i = 0; i < many; i++) {
    vec4 G = vec4(lookTurned(GREATS[i].xyz), GREATS[i].w);
    vec3 v = ball ? a - G.xyz : (PL.N - G.xyz) + a;
    float s = dot(v, v) / (G.w * G.w), rad = G.w * moonR, p, e;
    if (s > 220.0) continue;
    if (s < 2.9) {
      if (s < 1.0) {
        float q = s * s * s, st = sin(q * 18.85), k = 0.055 * exp(-26.0 * s);
        p = -0.105 + 0.15 * q - 0.0055 * st + k;
        e = (0.15 - 0.0055 * 18.85 * cos(q * 18.85)) * 3.0 * s * s - 26.0 * k;
      } else {
        float w = (2.9 - s) / 1.9;
        p = 0.045 * w * w;
        e = -0.09 * w / 1.9;
      }
      r.x += rad * p;
      r.yzw += v * (rad * e * 2.0 / (G.w * G.w));
    }
    if (i < 7) {  // the streaks: thin near the rim, then in clumps, with gaps
      float q = sqrt(s), x;
      vec3 t1 = normalize(cross(G.xyz, abs(G.y) < 0.9 ? vec3(0, 1, 0) : vec3(1, 0, 0))), t2 = cross(G.xyz, t1);
      vec2 d = vec2(dot(v, t1), dot(v, t2)) / G.w;
      float an = bearing(d.y, d.x) / 6.2831853 + 0.5, some = 0.0, see = clamp(G.w * moonR * q * 0.12 / foot, 0.0, 1.0);
      for (int k = 0; k < 2; k++) {
        float n = k == 0 ? 23.0 : 61.0, u = an * n + 0.25 * (vnoise(d * 1.3 + float(i) * 9.0) - 0.5), c = floor(u),
              f = fract(u) - 0.5;
        float h = bedLike(int(mod(c, n)), i * 2 + k), far_ = 3.0 + 11.0 * h * h;
        some = max(some, (k == 0 ? 1.0 : 0.7) * smoothstep(0.5, 0.08, abs(f) * (1.0 + 0.10 * q)) *
                             smoothstep(far_, 0.5 * far_, q) * step(0.35, h));
      }
      some *= 0.35 + 0.95 * vnoise(d * 2.1 + float(i) * 31.0);
      eRay = max(eRay, max(some * see * smoothstep(0.9, 1.3, q) * smoothstep(14.5, 3.0, q),
                           0.85 * smoothstep(2.3, 1.0, q) * (0.7 + 0.5 * vnoise(d * 6.0))));
    }
  }
  return r;
}

vec4 moonNoise(bool ball, int k, vec3 a) { return ball ? latNoise(ivec3(0), a * MF[k], MF[k], landSeed(k)) : planetNoise(k, a); }

// How far a loose rock is from being a ball, in its radii, and its slope (rockShape in planet.h)
vec4 rockShape(bool ball, vec3 a, uint seed, int n) {
  vec4 y = vec4(0.18, 0.0, 0.0, 0.0);
  const float A[3] = float[](0.20, 0.085, 0.026);
  for (int k = 0; k < 3 && k < n; k++) y += A[k] * (ball ? latNoise(ivec3(0), a * MF[k], MF[k], OSEED[k] ^ seed) : planetNoise(k, a));
  return y;
}

const float ROCKTOP = 0.36;

// what a loose rock is made of. n: the place on it, tiny: the finest noise there, heat: how much of the fire that broke it is left.
// A piece of a world has a side that was its skin, and broken sides that show the layers it had inside; w of the result is the light
// of the melt in its cracks
vec4 rockColour(int kind, uint seed, vec3 n, float tiny, float heat) {
  vec3 r = vec3(phash(seed + 11u) >> 8u, phash(seed + 23u) >> 8u, phash(seed + 37u) >> 8u) / 16777216.0, q = n * 3.0 + r * 40.0,
       axis = normalize(r * 2.0 - 1.0 + 1e-3), alb;
  float big = latNoise(ivec3(0), q, 1.0, 0x71u).x, mid = latNoise(ivec3(0), q * 4.3, 1.0, 0x72u).x,
        small_ = latNoise(ivec3(0), q * 19.0, 1.0, 0x73u).x;
  if (kind >= 3) {
    float side = dot(n, axis) + 0.16 * big + 0.05 * mid, skin = smoothstep(0.10, 0.16, side), lay = side + 0.03 * mid,
          band = 0.5 + 0.5 * sin(lay * 46.0 + 2.0 * big), deep = clamp(0.5 - 0.6 * side, 0.0, 1.0);
    vec3 crust = kind == 4 ? moonTint() * mix(vec3(0.31, 0.30, 0.28), vec3(0.15, 0.145, 0.14), smoothstep(-0.2, 0.4, big))
                           : mix(vec3(0.155, 0.135, 0.095), vec3(0.075, 0.095, 0.045), smoothstep(-0.1, 0.3, mid)),
         inside = mix(mix(vec3(0.20, 0.115, 0.07), vec3(0.105, 0.085, 0.075), band), vec3(0.16, 0.155, 0.10),
                      0.6 * smoothstep(0.2, 0.6, small_));  // olivine
    alb = mix(inside, crust, skin);
    float vein = smoothstep(0.11, 0.0, abs(mid + 0.45 * small_)) * smoothstep(-0.35, 0.25, big + 0.3 * deep);
    return vec4(alb * (1.0 + 0.25 * tiny), vein * (1.0 - skin) * heat);
  }
  float what = r.x;
  if (what < 0.45) alb = mix(vec3(0.060, 0.056, 0.053), vec3(0.120, 0.105, 0.092), smoothstep(-0.3, 0.5, mid));          // coal black
  else if (what < 0.75) alb = mix(vec3(0.240, 0.195, 0.150), vec3(0.155, 0.120, 0.095), smoothstep(-0.3, 0.4, big));     // stony
  else if (what < 0.90) alb = mix(vec3(0.215, 0.205, 0.200), vec3(0.200, 0.095, 0.050), smoothstep(0.0, 0.4, mid + 0.4 * big));  // iron
  else alb = mix(vec3(0.300, 0.360, 0.420), vec3(0.090, 0.085, 0.085), smoothstep(-0.1, 0.3, mid));                         // dirty ice
  return vec4(alb * (1.0 + 0.30 * small_ + 0.25 * tiny), 0.0);
}

Earth rockAt(vec3 a, float foot) {
  Earth o;
  o.near = o.calm = o.dune = 0.0;
  o.flow = vec2(0.0);
  eFresh = eMaria = eRay = 0.0;
  for (int k = 0; k < 7; k++) eO[k] = 0.0;
  for (int k = 0; k < 4; k++) eF[k] = 0.0;
  eBall = PL.R;
  vec4 y = PL.R * rockShape(false, a, 0u, 3);
  o.m = y.x;
  o.mg = y.yzw;
  for (int c = 0; c < 8; c++) {
    int k = CRAT[c];
    float f = PL.f[k], s = clamp(PL.R / (f * 9.0 * foot) - 0.6, 0.0, 1.0);
    if (s <= 0.0) break;
    eSeen = s;
    vec3 q = a * f;
    y += craters(PL.I[k], PL.F[k] + q, f, gseed(k)) * s * (c < 2 ? 0.55 : 1.0);
    if (c < 6) {
      o.m = y.x;
      o.mg = y.yzw;
    }
  }
  const float A[4] = float[](0.30, 0.09, 0.045, 0.012);
  for (int k = 0; k < 4; k++) {
    float s = seen(O_FINE + k, foot);
    if (s <= 0.0) break;
    vec4 n = planetNoise(O_FINE + k, a);
    eF[k] = n.x * s;
    y += n * A[k] * s;
  }
  o.y = y.x;
  o.g = y.yzw;
  return o;
}

// the colour of the rock you stand on. floors[45].w: the fire left in it (Game::rockNumbers)
vec4 rockHere(float tiny) { return rockColour(PL.ices.w, uint(PL.seed.x), normalize(PL.N + eDlRock), tiny, PL.floors[45].w); }

Earth moonAt(bool ball, vec3 a, float foot) {
  // ball: a is a direction from the moon's middle, for the moon in the sky. Else a step from where the chart touches
  Earth o;
  o.near = o.calm = o.dune = 0.0;
  o.flow = vec2(0.0);
  eFresh = 0.0;
  eBall = moonBig();
  vec4 n0 = moonNoise(ball, 0, a), n1 = moonNoise(ball, 1, a), n2 = moonNoise(ball, 2, a), n3 = moonNoise(ball, 3, a);
  for (int k = 0; k < 7; k++) eO[k] = 0.0;
  eO[0] = n0.x;
  eO[6] = n3.x;
  for (int k = 0; k < 4; k++) eF[k] = 0.0;
  vec4 w = n0 * 0.50 + n1 * 0.50 + n2 * 0.34 + n3 * 0.17;
  float dm, m = rise(-0.06, 0.34, w.x, dm);
  eMaria = m;
  vec4 y = n0 * 260.0 + n1 * 130.0 + (n2 * 55.0 + n3 * 18.0) * (1.0 - 0.7 * m);
  y -= vec4(260.0 * m, 260.0 * dm * w.yzw);
  y += greatCraters(ball, a, foot);
  o.m = y.x + MOONUP;
  o.mg = y.yzw;
  for (int c = 0; c < 11; c++) {
    int k = CRAT[c];
    float f = ball ? MF[k] : PL.f[k], s = clamp(eBall / (f * 9.0 * foot) - 0.6, 0.0, 1.0);
    if (s <= 0.0) break;
    eSeen = s;
    vec3 q = a * f;
    vec3 b = floor(q);
    y += (ball ? craters(ivec3(b), q - b, f, landSeed(k)) : craters(PL.I[k], PL.F[k] + q, f, gseed(k))) * s *
         (c < 3   ? 1.0 - 0.75 * m
          : c < 5 ? 1.0 - 0.4 * m
                  : 1.0);
    if (c < 7) {
      o.m = y.x + MOONUP;
      o.mg = y.yzw;
    }
  }
  if (!ball) {
    const float A[4] = float[](0.30, 0.09, 0.045, 0.012);
    for (int k = 0; k < 4; k++) {
      float s = seen(O_FINE + k, foot);
      if (s <= 0.0) break;
      vec4 n = planetNoise(O_FINE + k, a);
      eF[k] = n.x * s;
      y += n * A[k] * s;
    }
  }
  o.y = y.x + MOONUP;
  o.g = y.yzw;
  return o;
}

// old lava is dark, bluish where it holds titanium and brown where it does not; the highlands are pale; young rubble and streaks
// are bright
vec3 moonColour(float tiny) {
  vec3 lava = mix(vec3(0.118, 0.122, 0.134), vec3(0.152, 0.136, 0.118), smoothstep(-0.35, 0.35, eO[0] + 0.5 * eO[6])),
       high = mix(vec3(0.315, 0.302, 0.280), vec3(0.265, 0.250, 0.230), smoothstep(-0.2, 0.5, eO[6])),
       tint = PL.solid.x > 0 ? solidTint() : moonTint();
  float maria = PL.solid.x == 2 ? 0.40 * eMaria : eMaria;
  return min(tint * mix(mix(high, lava, maria) * (1.0 + 0.45 * min(eFresh, 1.0)), vec3(0.46, 0.455, 0.44), 0.80 * min(eRay, 1.0)),
             vec3(0.90)) *
         (1.0 + 0.20 * tiny);
}

// moon dust does not shine like a matt ball: a full moon is as bright at its edge as in the middle, and dust is brightest with
// the sun behind you. Times the usual cosine
float dustShine(float mu0, float mu, float phase) {
  return min(1.10 / (max(mu0, 0.0) + max(mu, 0.0) + 0.04), 5.0) *
         (0.50 + 0.22 * max(phase, 0.0) + 0.38 * exp(-9.0 * (1.0 - phase)));
}

// a river or creek along the zero line of an octave of noise. Its valley cuts into land up to about 11 m high; its water is the
// sea's
void riverAt(int k, vec3 dl, float foot, float deep, float dry, float y0, inout float y, inout vec3 g, inout Earth o) {
  // dry: 1 where it has run out; y0: the land before any river
  float s = seen(k, foot);
  if (s <= 0.0 || y < -1.5 || y > 40.0) return;
  vec4 n = planetNoise(k, dl);
  float f = PL.f[k], l = max(length(n.yzw), 0.5 * f), d = abs(n.x) * PL.R / l, q = sqrt(d * d + 9.0), over = max(0.0, y - 11.0);
  float bed = -deep + 0.35 * (q - 3.0) + over * 1.1 + (1.0 - s + dry) * 30.0,
        gone = smoothstep(0.3, 2.0, y0) * s * smoothstep(0.12, 0.0, dry) * smoothstep(1.5, 0.0, over),
        c = smoothstep(8.5, 5.0, d + 2.2 * (1.1 - deep)) * gone;
  o.near = max(o.near, smoothstep(17.0, 6.0, d + 3.0 * (1.1 - deep)) * gone);
  vec3 gb = n.yzw * (sign(n.x) * 0.35 * d / q * PL.R / l) + (over > 0.0 ? 1.1 : 0.0) * g;
  float h = clamp(0.5 + 0.5 * (bed - y) / 0.8, 0.0, 1.0);
  y = mix(bed, y, h) - 0.8 * h * (1.0 - h);
  g = mix(gb, g, h);
  if (c > o.calm) {
    o.calm = c;
    vec2 t = vec2(dot(n.yzw, PL.X), dot(n.yzw, PL.Z)) / l;
    o.flow = vec2(-t.y, t.x);
  }
}

// what grows and lies in a place: desert, jungle, cherry hills, cold land, 0 to 1 each; where all are 0 there are green fields.
// planet.h clime() has the same sums
vec4 climeOf(vec3 dl) {
  float lat = abs(PL.N.y + dl.y), heat = 1.10 - 1.45 * lat + 0.95 * planetNoise(O_WARM, dl).x + landHeat(), rain = planetNoise(O_RAIN, dl).x + landRain(),
        cold = smoothstep(-0.15, -0.45, heat), hot = smoothstep(0.22, 0.46, heat), wet = smoothstep(0.02, -0.14, rain);
  if (WILD) {
    float w = (heat - 1.10 + 1.45 * lat) / 0.95, white = smoothstep(0.80, 0.90, lat + 0.06 * w);
    return vec4(0.0, 0.0, smoothstep(0.34, 0.46, w) * (1.0 - white), white);
  }
  return vec4(smoothstep(0.10, 0.26, rain + 0.12 * hot) * (1.0 - cold), wet * hot, wet * (1.0 - hot) * (1.0 - cold), cold);
}

// eIce: frozen water lies here, so deep to its floor; its top stands ICE over the sea. The others: where earthAt looked last: the
// climate, how much desert dune, how much tableland, how near the pool of an oasis
vec4 eClime = vec4(0.0);
float eRaw = 0.0;  // the height of the land before its last shape: how far from the sea it is
float eErg = 0.0, eTable = 0.0, eOasis = 0.0, eIce = 0.0;
const float ICE = 0.06;

// the swamps of the survival planet (swamp in planet.h): how much this is one
float eSwamp = 0.0;

// its broad valleys round the rivers, then its swamps: level wet ground with pools (height in planet.h)
void wetAt(vec3 dl, float foot, float gate, float raw, vec3 g, float mtn, vec4 o5, vec4 o6, inout float y, inout vec3 gy) {
  float s = seen(O_RIVER, foot), dv, ds, dr;
  if (gate > 0.0 && s > 0.0 && y > 3.2) {
    vec4 n = planetNoise(O_RIVER, dl);
    float l = max(length(n.yzw), 0.5 * PL.f[O_RIVER]), q = PL.R / l, v = 1.0 - rise(22.0, 105.0, abs(n.x) * q, dv), k = gate * s;
    gy = gy * (1.0 - 0.90 * k * v) + n.yzw * (0.90 * (y - 3.2) * k * dv * q * sign(n.x));
    y -= 0.90 * (y - 3.2) * k * v;
  }
  vec4 n = planetNoise(O_RAIN, dl);
  float a = rise(0.26, 0.40, n.x, ds), b = rise(4.0, 9.0, raw, dr);
  eSwamp = a * b * (1.0 - mtn);
  if (eSwamp <= 0.0) return;
  float to = 0.22 + 0.55 * o6.x + 0.40 * o5.x;
  gy = mix(gy, 0.55 * o6.yzw + 0.40 * o5.yzw, eSwamp) + (to - y) * (1.0 - mtn) * (ds * b * n.yzw + a * dr * g);
  y = mix(y, to, eSwamp);
}

// a sharp crest along the zero line of the noise
vec4 ridge(vec4 n) {
  float q = sqrt(n.x * n.x + 0.0025), r = 1.0 - q;
  return vec4(r * r, -2.0 * r * n.x / q * n.yzw);
}

// the ground of a outer world as the simulation sees it: level tops and sheer walls. eBlock: what it is
int eBlock = 0;

// the column a direction lies in
ivec3 blockCellOf(vec3 n) {
  vec3 a = abs(n);
  int ax = a.x >= a.y && a.x >= a.z ? 0 : a.y >= a.z ? 1 : 2;
  vec2 q = atan(vec2(n[(ax + 1) % 3], n[(ax + 2) % 3]) / a[ax]) / (PI / 4.0) + 1.0;
  return ivec3(clamp(ivec2(floor(q * 32768.0)), ivec2(0), ivec2(BLOCKN - 1)), ax * 2 + (n[ax] < 0.0 ? 1 : 0));
}

Earth blockEarth(vec3 dl) {
  ivec3 c = blockCellOf(PL.N + dl);
  BlockCol v = blockColumn(PL.falls.w, c.z, c.x, c.y, 0);
  eBlock = v.mat;
  Earth o;
  // you can stand on what floats, once you are up there
  if (v.hi > 0.0 && v.over != M_PINE && v.over != M_CHARRED && PL.alt > v.hi - 0.6) {
    v.h = v.hi;
    eBlock = v.over;
  }
  o.y = o.m = v.h;
  o.g = o.mg = vec3(0.0);
  o.near = o.calm = o.dune = 0.0;
  o.flow = vec2(0.0);
  for (int k = 0; k < 7; k++) eO[k] = 0.0;
  for (int k = 0; k < 4; k++) eF[k] = 0.0;
  return o;
}

Earth earthAt(vec3 dl, float foot) {
  eClime = vec4(0.0);
  eErg = eTable = eOasis = eIce = eSwamp = 0.0;
  if (BLOCK) return blockEarth(dl);
  if (ROCKY) {
    eDlRock = dl;
    return rockAt(dl, foot);
  }
  if (LUNA) return moonAt(false, dl, foot);
  float raw = WILD ? WLAND : landRaise(), crag = 1.0, mtn = 0.0;
  vec3 g = vec3(0.0);
  vec4 on[7];
  for (int k = 0; k < 7; k++) on[k] = vec4(0.0);
  for (int k = 0; k < 7; k++) {
    float s = seen(k, foot);
    if (s <= 0.0) break;
    on[k] = planetNoise(k, dl) * s;
    vec4 n = on[k] * (WILD ? OWILD[k] : OAMP[k]);
    raw += n.x;
    g += n.yzw;
  }
  for (int k = 0; k < 7; k++) eO[k] = on[k].x;
  vec4 f0 = vec4(0.0);
  {
    float s = seen(O_FINE, foot);
    if (s > 0.0) f0 = planetNoise(O_FINE, dl);
    eF[0] = f0.x * s;
  }
  // coves: round bays between headlands
  {
    float s = seen(O_COVE, foot);
    if (s > 0.0 && abs(raw) < 50.0) {
      vec4 n = planetNoise(O_COVE, dl);
      float q = sqrt(n.x * n.x + 0.01), c = 9.0 * s * (0.33 - q), ex = exp(-raw * raw / 300.0);
      g = g * (1.0 - c * ex * raw / 150.0) - 9.0 * s * ex * n.x / q * n.yzw;
      raw += c * ex;
    }
  }
  eRaw = raw;
  // a steeper beach face, then a level berm
  float v = raw * raw / 16.0, e = 1.2 * exp(-v);
  Earth o;
  o.y = raw * (1.0 + e);
  o.g = g * (1.0 + e * (1.0 - 2.0 * v));
  o.near = o.calm = o.dune = 0.0;
  o.flow = vec2(0.0);
  if (raw > 0.0) {
    // low plains a few metres over the sea, where water is never far, and here and there mountains
    // the last part: no step where land meets sea
    float t = tanh(o.y / 8.0), up = (raw - 90.0) / 15.0, ex = exp(min(up, 40.0)), k = 1.0 - t * t;
    o.y = 8.0 * t + 0.06 * raw + 7.5 * log(1.0 + ex) - 0.0185676 * exp(-2.0 * raw);
    o.g = o.g * k + g * (0.06 + 0.5 * ex / (1.0 + ex) + 0.0371352 * exp(-2.0 * raw));
    if (raw > 12.0) {
      vec4 w = 0.85 * on[3] + 0.35 * on[2];
      float d1, d2, k1 = rise(-0.06, 0.50, w.x, d1), k2 = rise(12.0, WILD ? 34.0 : 48.0, raw, d2), m = k1 * k2;
      if (m > 0.0) {
        // mountains
        vec4 a = ridge(planetNoise(O_RIDGE, dl)), b = ridge(on[4]), c = ridge(on[5]), d = ridge(on[6]);
        float h = 30.0 + 520.0 * a.x + 290.0 * a.x * b.x + 120.0 * b.x * c.x + 46.0 * c.x * d.x + 14.0 * d.x;
        vec3 gh = (520.0 + 290.0 * b.x) * a.yzw + (290.0 * a.x + 120.0 * c.x) * b.yzw + (120.0 * b.x + 46.0 * d.x) * c.yzw +
                  (46.0 * c.x + 14.0) * d.yzw;
        if (WILD) {
          h *= WMOUNT;
          gh *= WMOUNT;
        }
        o.y += m * h;
        o.g += m * gh + h * (d1 * k2 * w.yzw + k1 * d2 * g);
        crag = 1.0 + 3.5 * m;
        mtn = m;
      }
    }
    eClime = climeOf(dl);
    vec4 w = eClime;
    if (raw > 8.0) {
      // hills on the plain, from nothing near the coast: never below it, so no sea inland. planet.h has the same
      float less = 1.0 - 0.72 * w.x - 0.45 * w.y, d, s = rise(8.0, 28.0, raw, d) * less;
      vec4 a = on[4] + vec4(1, 0, 0, 0), b = on[5] + vec4(1, 0, 0, 0), c = on[6] + vec4(1, 0, 0, 0);
      float big = WILD ? WHILL : 1.0, h = big * (26.0 * a.x * a.x + 10.0 * b.x * b.x + 3.0 * c.x * c.x);
      o.y += s * h;
      o.g += s * big * (52.0 * a.x * a.yzw + 20.0 * b.x * b.yzw + 6.0 * c.x * c.yzw) + h * d * less * g;
    }
    if (w.x > 0.0) {
      // tablelands, the canyons that cut them, and dunes between. planet.h has the same
      float dt, dr, in_ = rise(16.0, 30.0, raw, dr);
      vec4 gt = 0.8 * on[4] + 0.5 * on[3];
      float tab = rise(-0.04, 0.14, gt.x, dt), up = 46.0 * w.x * (1.0 - mtn);
      o.y += up * in_ * tab;
      o.g += up * (gt.yzw * dt * in_ + g * dr * tab);
      eTable = w.x * tab * in_;
      if (tab > 0.0 && in_ > 0.0 && o.y > 12.0) {
        vec4 n = planetNoise(O_CANYON, dl);
        float v = n.x + 0.10 * on[5].x, q = PL.R / max(length(n.yzw), 0.5 * PL.f[O_CANYON]), d = abs(v) * q,
              p = clamp((d - 7.0 + 6.0 * on[6].x) / 36.0, 0.0, 1.0);
        if (p < 1.0) {
          // the walls go down in four steps
          const float A = 25.1327412;
          float st = p - 0.45 * sin(A * p) / A, dst = p > 0.0 ? (1.0 - 0.45 * cos(A * p)) / 36.0 : 0.0, bed = 7.0 + 0.12 * o.y,
                k = w.x * smoothstep(0.0, 0.35, tab * in_), deep = max(0.0, o.y - bed);
          o.y -= k * deep * (1.0 - st);
          o.g = o.g * (1.0 - k * (1.0 - st) * 0.88) + (n.yzw + 0.10 * on[5].yzw) * (k * deep * dst * (v < 0.0 ? -1.0 : 1.0) * q);
        }
      }
      eErg = w.x * (1.0 - mtn) * (1.0 - smoothstep(0.0, 0.5, tab * in_)) * smoothstep(5.5, 9.0, o.y);
      if (eErg > 0.0) {
        float q = sqrt(on[6].x * on[6].x + 0.006), r = 1.0 - q;
        o.y += eErg * 12.0 * r * r;
        o.g -= on[6].yzw * (eErg * 24.0 * r * on[6].x / q);
      }
    }
    {
      // worn by water: each octave of gullies runs down the land above it, so the finer ones branch off the coarser
      // rounded crests, so the slope turns smoothly and the finer octaves follow it without steps; full depth only on mountains,
      // and more here than there
      const int GK[4] = int[](6, 7, 8, 9);
      const float GA[4] = float[](16.0, 5.0, 1.6, 0.5), GWILD[4] = float[](1.6, 1.4, 0.8, 0.4);
      vec3 up = normalize(PL.N + dl);
      float amt = (0.35 + 0.65 * mtn) * (0.35 + 0.65 * smoothstep(-0.4, 0.4, planetNoise(O_BROAD, dl).x)) * (1.0 - eErg);
      for (int i = 0; i < 4; i++) {
        float s = seen(GK[i], foot);
        if (s <= 0.0) break;
        vec3 gt = o.g - up * dot(o.g, up);
        float sl = length(gt) / PL.R, st = s * amt * smoothstep(6.0, 20.0, o.y) * smoothstep(0.08, 0.35, sl);
        if (st <= 0.0) continue;
        vec4 n = gully(GK[i], dl, normalize(cross(up, gt)));
        float q = sqrt(n.x * n.x + 0.02);
        st *= WILD ? GWILD[i] : GA[i];
        o.y += st * (0.5 - q);
        o.g -= st * (n.x / q) * n.yzw;
      }
    }
    float y0 = o.y;
    vec3 g0 = o.g;
    float gate = WILD ? smoothstep(-0.16, 0.0, 0.7 * on[1].x + 0.4 * on[2].x) : smoothstep(0.27, 0.41, 0.7 * on[2].x + 0.4 * on[3].x);
    if (WILD) wetAt(dl, foot, gate, raw, g, mtn, on[5], on[6], o.y, o.g);
    float ry = o.y;
    vec3 rg = o.g;
    if (gate > 0.0) riverAt(O_RIVER, dl, foot, 1.1, 1.0 - gate, o.y, ry, rg, o);
    gate = max(w.y, w.z);
    if (gate > 0.0) riverAt(O_CREEK, dl, foot, 0.6, 1.0 - gate, ry, ry, rg, o);
    o.y = ry;
    o.g = rg;
    if (eSwamp > 0.0) {
      o.near = max(o.near, 0.75 * eSwamp);
      o.calm = max(o.calm, eSwamp);
    }
    if (raw > 6.0 && o.y < 30.0 && max(w.x, w.w) > 0.5) {
      // the hollow of an oasis: its pool is the sea's water, deep under the sand everywhere
      vec4 n = planetNoise(O_CREEK, dl) + 0.12 * on[6];
      float dn, deepest = w.w > w.x ? -3.6 : -1.3,
                k = smoothstep(0.5, 0.9, max(w.x, w.w)) * smoothstep(30.0, 20.0, o.y) * smoothstep(6.0, 18.0, raw),
                p = rise(0.30, 0.62, n.x, dn) * k;
      if (p > 0.0) {
        o.g = o.g * (1.0 - p) + n.yzw * (dn * k * (deepest - o.y));
        o.y = mix(o.y, deepest, p);
        y0 = 9.0;
        eOasis = p;
        o.calm = max(o.calm, smoothstep(0.5, -0.1, o.y) * smoothstep(0.5, 0.8, p));
      }
    }
    if (y0 < 7.2 && o.y > 1.2) {
      float s = seen(O_FINE, foot), da, db, dc, a = rise(1.2, 3.0, o.y, da), b = 1.0 - rise(5.2, 7.2, y0, db);
      vec4 m = on[3] - 0.6 * on[2];
      float c = rise(-0.30, 0.05, m.x, dc), w = a * b * c;
      // dunes: ridges with sharp crests, about 40 m apart
      if (w > 0.0) {
        vec4 n = f0;
        float q = sqrt(n.x * n.x + 0.004), r = 1.0 - q, e = s * (3.6 * r * r - 1.1);
        o.dune = w;
        o.g += e * (da * b * c * o.g - db * a * c * g0 + dc * a * b * m.yzw) - w * s * 7.2 * r * n.x / q * n.yzw;
        o.y += w * e;
      }
    }
  }
  // plate boundaries: mountains over subduction zones, trenches beside them, rift valleys and transform troughs
  if (WILD && (PL.arcN.x > 0 || PL.volcN.x > 0)) {
    vec3 gTec = vec3(0.0);
    o.y += tectonicLift(dl, gTec);
    o.g += gTec;  // tectonicLift already removed the radial part against the surface normal
  }
  int fi;
  vec2 uv;
  if (PL.falls.x > 0 && foot < 12.0 && fallHere(dl, fi, uv)) {
    float top = PL.fall[3 * fi].w, run = PL.fall[3 * fi + 1].w, b1 = planetNoise(9, dl).x,
          b2 = planetNoise(10, dl).x * seen(10, foot), y0 = o.y;
    const float E = 0.10;
    o.y = fallShape(y0, uv.x, uv.y, b1, b2, top, run);
    float dy = (fallShape(y0 + E, uv.x, uv.y, b1, b2, top, run) - o.y) / E,
          du = (fallShape(y0, uv.x + E, uv.y, b1, b2, top, run) - o.y) / E,
          dv = (fallShape(y0, uv.x, uv.y + E, b1, b2, top, run) - o.y) / E;
    o.g = o.g * dy + (PL.fall[3 * fi + 1].xyz * du + PL.fall[3 * fi + 2].xyz * dv) * PL.R;
    o.near = max(o.near, 0.35 * smoothstep(12.0, 5.0, abs(uv.y)) * step(0.0, uv.x));
  }
  o.m = o.y;
  o.mg = o.g;
  float L = smoothstep(1.0, 6.0, o.y);
  float A[4] = float[](0.60 * L, 0.03 + 0.14 * L, 0.08, 0.015 + 0.01 * L);
  eF[1] = eF[2] = eF[3] = 0.0;
  if (eFine || o.y < ICE + 3.0)
    for (int k = 0; k < 4; k++) {
      float s = seen(O_FINE + k, foot);
      if (s <= 0.0) break;
      vec4 n = k < 1 ? f0 : planetNoise(O_FINE + k, dl);
      eF[k] = n.x * s;
      n *= A[k] * s * (k < 1 ? crag : 1.0);
      o.y += n.x;
      o.g += n.yzw;
    }
  // lakes, rivers and the edge of the sea in the cold land are ice, and ice is ground: planet.h has the same
  if (o.y < ICE && raw > -22.0 + 10.0 * on[5].x) {
    if (raw <= 0.0) eClime = climeOf(dl);
    if (eClime.w + 0.10 * on[6].x > 0.6) {
      eIce = ICE - o.y;
      o.y = o.m = ICE;
      o.g = o.mg = vec3(0.0);
      o.dune = o.calm = o.near = 0.0;
    }
  }
  return o;
}

// the window is at most 8 m deep: deeper water looks the same and would only be slower to work out
void shelf(inout float y, inout vec3 g) {
  if (y < -6.0) {
    float e = exp((y + 6.0) * 0.5);
    y = -8.0 + 2.0 * e;
    g *= e;
  }
}

vec2 chartSlope(vec3 g) { return vec2(dot(g, PL.X), dot(g, PL.Z)) / PL.R; }

// high up: bare rock where it is steep, and snow, which is sand to the physics and white to the eye
const vec3 SNOWC = vec3(0.66, 0.70, 0.77);
float coldUp = -1.0;  // kept for the far land: -1 asks for where you are

// Seasons: air temperature in Celsius at a height over the sea, from the shared season fields in PL.build.
// build[16..18] spin axis, [19] sin(theta - lag), [20] sin(declination), [21] hour angle, [22] cloud cover, [23] rain.
float seasonAirTemp(float heightOverSea) {
  if (LUNA) return 10.0;
  vec3 axis = vec3(PL.build[16], PL.build[17], PL.build[18]);
  float sinLat = clamp(dot(normalize(PL.N), axis), -1.0, 1.0);
  float t = 28.0 - 42.0 * sinLat * sinLat + 16.0 * sinLat * PL.build[19];
  t -= 0.0065 * heightOverSea;
  t += 5.5 * cos(PL.build[21] - 0.6);
  t -= 3.0 * clamp(PL.build[22], 0.0, 1.0) + 2.5 * clamp(PL.build[23], 0.0, 1.0);
  return t;
}

// 0 = full winter dormancy, 1 = warm growing weather.
float seasonWarmth(float heightOverSea) { return clamp((seasonAirTemp(heightOverSea) + 2.0) / 14.0, 0.0, 1.0); }

// Snow lies where the air is at or below freezing. It drops toward sea level in winter and climbs uphill in spring.
float snowHere(float y) {
  if (LUNA) return 0.0;
  return smoothstep(1.8, -0.4, seasonAirTemp(y));
}

// soil does not stay on steep ground: bare rock from a slope of about 0.42 (23 degrees), all of it by 0.68
float cragOf(float y, float grade) { return LUNA ? 0.0 : smoothstep(0.42, 0.68, grade) * smoothstep(8.0, 22.0, y); }

// what the ground is made of, as sand, mud, gravel and moss. grade: its slope. top: the surface, deep: from half a metre down
// call it right after earthAt for the same place
// farmland (farm and cropOf in planet.h). The squares are those the trees stand on: equal angles on the faces of a cube,
// about 4.83 m
const vec2 PLOT = vec2(12.0, 16.0);
const float SQUARE = 4.83;
// squares to a quarter turn (Wood::M in planet.h), uploaded for the live world radius: 195000 at 600000 m, so a square stays
// about 4.83 m
vec2 farmCell(vec3 dl, out ivec2 whole) {
  float FARM_TURN = PL.build[3];
  int ax = PL.farmI.x;
  float s = PL.farmI.y == 1 ? -1.0 : 1.0, d0 = dl[ax] * s, n0 = PL.N[ax] * s + d0;
  vec2 q0 = PL.farm.xy, dq = (vec2(dl[(ax + 1) % 3], dl[(ax + 2) % 3]) - q0 * d0) / n0, t = dq / (1.0 + (q0 + dq) * q0),
       c = PL.farm.zw + (t - t * t * t / 3.0) * FARM_TURN;
  vec2 f = floor(c);
  whole = PL.farmI.zw + ivec2(f);
  return c - f;
}

// how much this is farmland; what grows; metres from the corner of the plot; metres to its edge; a number of the plot
struct Farm {
  float in_;
  int crop;
  vec2 at;
  float edge, seed;
};

// farming country: a few broad valleys far apart. Everywhere else the land is left alone (rural in planet.h)
float ruralOf(float broad, float local) { return WILD ? 0.0 : smoothstep(0.0, 0.12, 0.62 * broad + 0.52 * local); }

float farmIn(vec4 c, float g, float y, float grade) {
  return ruralOf(eO[3], eO[4]) * (1.0 - c.x) * (1.0 - c.y) * (1.0 - c.z) * (1.0 - c.w) * smoothstep(10.0, 13.0, y) *
         (1.0 - smoothstep(55.0, 70.0, y)) * (1.0 - smoothstep(-0.10, 0.05, g)) * (1.0 - smoothstep(0.13, 0.20, grade));
}

Farm farmOf(vec3 dl, vec4 c, float g, float y, float grade) {
  Farm f;
  f.crop = -1;
  f.at = vec2(0.0);
  f.edge = f.seed = 0.0;
  f.in_ = LUNA || y < 10.0 || y > 70.0 ? 0.0 : farmIn(c, g, y, grade);
  if (f.in_ < 0.02) {
    f.in_ = 0.0;
    return f;
  }
  ivec2 w;
  vec2 r = farmCell(dl, w);
  ivec2 P = w / ivec2(PLOT);
  uint h = phash(phash(uint(P.x) * 0x9e3779b9u) ^ phash(uint(P.y) + 0x85ebca6bu) ^ uint(2 * PL.farmI.x + PL.farmI.y)),
       k = h & 255u;
  if ((h >> 18 & 255u) < 96u) {
    f.in_ = 0.0;
    return f;
  }
  f.crop = k < 76u ? 0 : k < 112u ? 1 : k < 160u ? 2 : k < 190u ? 3 : 4;
  f.seed = float(h >> 8 & 1023u) / 1023.0;
  f.at = (vec2(w - P * ivec2(PLOT)) + r) * SQUARE;
  vec2 e = min(f.at, PLOT * SQUARE - f.at);
  f.edge = min(e.x, e.y);
  return f;
}

// the tracks of a tractor
float tramAt(Farm f) {
  float x = mod(f.at.x - 5.0, 14.5) - 7.25;
  return smoothstep(0.34, 0.20, abs(abs(x) - 0.95)) * smoothstep(1.0, 3.0, f.edge);
}

const float ROWS[5] = float[](0.18, 1.45, 0.75, 0.62, 0.36);

// what a field looks like from where its plants are no longer drawn one by one
vec3 cropAlb(Farm f, float foot) {
  float row = ROWS[max(f.crop, 0)], x = f.at.x / row, k = 0.5 + 0.5 * cos(6.2832 * x) * clamp(1.6 - foot * 3.0 / row, 0.0, 1.0),
        tone = 0.86 + 0.28 * f.seed;
  vec3 soil = vec3(0.105, 0.072, 0.047), c;
  if (f.crop == 0) c = vec3(0.335, 0.245, 0.098) * (0.92 + 0.16 * k);
  else if (f.crop == 1) c = mix(soil * 0.9 + vec3(0.02, 0.03, 0.01), vec3(0.175, 0.112, 0.290), smoothstep(0.25, 0.65, k));
  else if (f.crop == 2) c = mix(soil, vec3(0.075, 0.135, 0.032), smoothstep(0.15, 0.70, k));
  else if (f.crop == 3) c = soil * (0.62 + 0.62 * k);
  else c = vec3(0.285, 0.225, 0.120) * (0.88 + 0.24 * k);
  if (f.crop != 4) c = mix(c, soil, 0.75 * tramAt(f) * clamp(1.5 - foot, 0.0, 1.0));
  return c * tone;
}

// woods: how many of the places for a tree are taken. planet.h has the same sums and plants the trees
float woodsFrom(vec4 c, float g, float rural, float y) {
  if (WILD) {
    float wet = eSwamp;
    return smoothstep(1.6 - 1.3 * wet, 2.6 - 2.0 * wet, y) * (0.09 + 0.30 * smoothstep(-0.55, 0.05, g)) * (1.0 - 0.45 * wet) * (1.0 - 0.6 * c.w);
  }
  float m = (1.0 - c.x) * smoothstep(7.0 - 4.5 * c.y - 3.5 * c.z, 9.0 - 5.0 * c.y - 4.0 * c.z, y) *
            (1.0 - smoothstep(170.0, 250.0, y));
  float wild = (1.0 - c.y) * (1.0 - c.z);
  return m * (0.0045 * wild + 0.0112 * c.z + 0.30 * wild * smoothstep(-0.24, 0.16, g - 0.75 * rural) +
              0.195 * c.z * smoothstep(0.10, 0.46, g) + c.y * (0.16 + 0.22 * smoothstep(-0.35, 0.35, g)));
}

// right after earthAt for that place
float woodsHere(float y) { return y < (WILD ? 0.25 : 2.0) ? 0.0 : woodsFrom(eClime, eO[5] + 0.5 * eO[6], ruralOf(eO[3], eO[4]), y); }

void strataAt(vec3 dl, float foot, Earth e, float grade, out vec3 top, out vec3 deep) {
  // dust that lies like dry sand, with stones in it
  if (LUNA) {
    eBroad = 0.0;
    eTuft = -9.0;
    if (BLOCK) {  // loose snow and ash are its sand, broken ice and rock its gravel
      top = vec3(0.0, blockHard(eBlock) ? 0.9 : 0.0, 0.0);
      deep = vec3(0.0, blockHard(eBlock) ? 0.9 : 0.25, 0.0);
      return;
    }
    top = vec3(0.0, 0.05 + 0.40 * smoothstep(0.40, 0.75, grade) + 0.35 * smoothstep(0.5, 1.2, eFresh), 0.0);
    deep = vec3(0.0, 0.35, 0.0);
    return;
  }
  float y = e.y, sp = seen(O_PEBBLE, foot), pebble = sp > 0.0 ? planetNoise(O_PEBBLE, dl).x * sp : 0.0, sb = seen(O_BROAD, foot),
        broad = sb > 0.0 ? planetNoise(O_BROAD, dl).x * sb : 0.0, shingle = smoothstep(0.30, 0.79, pebble + 0.17 * broad);
  // beach and sea floor, without the noise only the land needs
  eBroad = broad;
  eTuft = -9.0;
  if (eIce > 0.0) {
    top = deep = vec3(0.0);
    return;
  }
  if (y < 1.2 && e.near <= 0.0 && !(WILD && y > 0.0 && eRaw > 3.0)) {
    top = vec3(0.0, (0.01 + 0.12 * shingle) * (1.0 - smoothstep(0.35, 0.75, eClime.w)) * smoothstep(-5.0, -0.3, y), 0.0);
    deep = vec3(0.0, (0.08 + 0.27 * shingle) * smoothstep(-12.0, -1.0, y), 0.0);
    return;
  }
  float sd = seen(O_DRAIN, foot), drain = sd > 0.0 ? planetNoise(O_DRAIN, dl).x * sd : 0.0, st = seen(O_TUFT, foot),
        tuft = st > 0.0 ? planetNoise(O_TUFT, dl).x * st : 0.0;
  eTuft = tuft;
  float land = max(smoothstep(1.7, 4.2 + 1.2 * broad, y + 0.5 * tuft), e.near),
        high = smoothstep(365.0, 430.0, y + 30.0 * broad - 110.0 * max(0.0, grade - 0.55)),
        bare = max(smoothstep(190.0, 290.0, y + 25.0 * broad), 0.83 * smoothstep(0.30, 0.55, grade));
  // whole dry, green and white regions (climeOf)
  vec4 w_ = eClime;
  float arid = w_.x, lush = max(w_.y, w_.z);
  high = max(high, smoothstep(0.50, 0.85, w_.w + 0.25 * broad + 0.2 * tuft) * smoothstep(0.8, 2.4, y) * (1.0 - bare));

  // from far off a patch is smaller than a pixel: show the share of the land it covers
  float w = 0.55 * (1.0 - seen(O_BROAD, foot));
  float bar = smoothstep(-0.05, 0.30, pebble + 0.5 * tuft + 0.2 * broad) * e.near,
        gravel = land * max(max(0.02 + 0.7 * bare, 0.85 * bar),
                            0.60 * smoothstep(0.50 - w, 0.78 + w, 0.65 * broad + 0.15 * pebble + 0.35 * drain + 0.12 * tuft));
  // scree: stones that fell off the rock above lie on the slope below it
  gravel = max(gravel, land * 0.9 * smoothstep(0.28, 0.38, grade) * smoothstep(0.62, 0.48, grade) * smoothstep(15.0, 25.0, y));
  float mud =
      (1.0 - gravel) * land *
      max(0.92 * smoothstep(0.15, 0.75, e.near + 0.25 * tuft),
          0.75 * smoothstep(0.48 - w, 0.74 + w, -0.75 * drain + 0.35 * broad + 0.10 * tuft + 0.05 * pebble - 0.30 * arid)) *
      (1.0 - 0.8 * bare);
  float moss =
      (1.0 - gravel - mud) * land * 0.94 *
      smoothstep(-0.62 - w, -0.34 + w, 0.40 * broad + 0.40 * drain + 0.16 * tuft + 0.07 * pebble - 0.85 * arid + 0.30 * lush) *
      (1.0 - bare) * smoothstep(1.4, 3.0, y);
  // dunes are sand, with beach grass here and there
  if (e.dune > 0.0) {
    float k = smoothstep(0.0, 0.25, e.dune) * (1.0 - e.near),
          marram = 0.36 * smoothstep(-0.12 - w, 0.42 + w, 0.6 * tuft + 0.5 * drain + 0.25 * broad) * smoothstep(1.8, 3.4, y);
    mud *= 1.0 - k;
    gravel *= 1.0 - k;
    moss = mix(moss, marram, k);
  }
  // no beaches on the mountains
  {
    float bareSand = max(0.0, 1.0 - gravel - mud - moss) * smoothstep(22.0, 45.0, y);
    gravel += 0.45 * bareSand;
    mud += 0.55 * bareSand;
  }
  // in the woods of the survival planet leaves and mud lie where the sand would be, and by the water stones
  if (WILD) {
    float left = max(0.0, 1.0 - gravel - mud - moss) * smoothstep(3.0, 9.0, eRaw), green = smoothstep(0.5, 1.6, y) * (1.0 - e.near);
    left *= 0.96 - 0.30 * smoothstep(0.25, 0.6, pebble);
    moss += left * green * 0.55 * smoothstep(-0.35, 0.25, drain + 0.6 * tuft);
    gravel += left * 0.30 * smoothstep(-0.1, 0.4, pebble + 0.4 * tuft);
    mud += max(0.0, left * 0.94 - left * green * 0.55 * smoothstep(-0.35, 0.25, drain + 0.6 * tuft) - left * 0.30 * smoothstep(-0.1, 0.4, pebble + 0.4 * tuft));
  }
  // bare sand and stones, green only round a pool
  if (arid > 0.0) {
    float keep = 1.0 - eErg * smoothstep(0.0, 0.4, arid);
    moss *= keep * (1.0 - 0.85 * arid);
    mud *= mix(1.0, 0.35, arid);
    gravel *= keep;
    float round_ = smoothstep(0.35, 0.60, eOasis + 0.08 * tuft) * smoothstep(0.25, 0.7, y);
    moss = mix(moss, 0.92, round_);
    mud *= 1.0 - round_;
    gravel *= 1.0 - round_;
  }
  if (lush > 0.0) {
    float leaf = lush * (1.0 - gravel) * smoothstep(1.4, 3.2, y) * (1.0 - bare);
    moss = mix(moss, max(moss, 0.80 - 0.25 * smoothstep(0.1, 0.6, -drain + 0.3 * tuft) * w_.y), leaf);
    mud = min(mud, 1.0 - gravel - moss);
  }
  {
    float white = smoothstep(0.35, 0.75, w_.w) * smoothstep(0.061, 0.5, y);
    gravel *= 1.0 - 0.95 * white * (1.0 - bare);
  }
  if (high > 0.0) {
    mud *= 1.0 - high;
    gravel *= 1.0 - high;
    moss *= 1.0 - high;
  }
  // ploughed soil, with grass under the hedges
  if (y > 10.0 && y < 70.0) {
    Farm f = farmOf(dl, w_, eO[5] + 0.5 * eO[6], e.m, grade);
    float k = f.in_ * (1.0 - e.near);
    if (k > 0.0) {
      float green = f.crop == 4 ? 0.50 : f.crop == 0 ? 0.16 : f.crop == 3 ? 0.0 : 0.06;
      k = smoothstep(0.40, 0.60, k) * smoothstep(0.5, 1.3, f.edge);
      mud = mix(mud, 0.97 - green, k);
      moss = mix(moss, green, k);
      gravel *= 1.0 - k;
    }
  }
  // under trees: moss in islands, dead leaves between them
  {
    float wood = smoothstep(0.05, 0.20, woodsHere(y)) * (1.0 - lush) * (1.0 - arid) * (1.0 - high);
    if (wood > 0.0) {
      float m = moss * mix(1.0, 0.22 + 0.78 * smoothstep(-0.10, 0.30, 0.55 * tuft + 0.45 * drain + 0.15 * broad), wood);
      mud += moss - m;
      moss = m;
    }
  }
  top = vec3(mud, gravel, moss) * 0.999;
  float soil = min(1.0, mud + moss), pg = 0.12 + 0.5 * gravel + 0.15 * shingle;
  deep = vec3(max(soil, 0.15 * land) * (1.0 - pg), pg, 0.0) * 0.999;
}

vec3 strataDepth(vec3 top, vec3 deep, float d) {
  if (d <= 0.015) return top;
  float left = top.z * (1.0 - smoothstep(0.015, 0.045, d));
  vec3 soil = vec3(top.x + top.z - left, top.y, left);
  return mix(soil, deep, smoothstep(0.25, 0.65, d));
}

float woodsAt(vec3 dl, float foot, float y) {
  if (WILD) eSwamp = smoothstep(0.26, 0.40, planetNoise(O_RAIN, dl).x);
  return y < 2.0 ? 0.0
                 : woodsFrom(climeOf(dl), planetNoise(5, dl).x * seen(5, foot) + 0.5 * planetNoise(6, dl).x * seen(6, foot),
                             ruralOf(planetNoise(3, dl).x, planetNoise(4, dl).x), y);
}

// 1: no single trees drawn at this distance, the ground has their colour instead
float treesGone(float far, float steep) {
  far *= 550.0 / pc.g.opt[4].z;
  return max(smoothstep(470.0, 550.0, far), smoothstep(290.0, 340.0, far) * smoothstep(0.60, 0.80, steep));
}

// ---- the ocean: swell from the open sea that turns towards every coast, slows, rises and breaks there
// height over the level sea, its slope and speed on the chart, how white it is
struct Sea {
  float e;
  vec2 g, v;
  float foam;
};

const float SHW[4] = float[](7.1, 5.6, 4.4, 3.1), SHA[4] = float[](0.150, 0.105, 0.070, 0.040),
            OPT[6] = float[](7.1, 5.6, 4.4, 3.5, 2.8, 2.2), OPA[6] = float[](0.17, 0.13, 0.09, 0.055, 0.035, 0.022);

Sea seaAt(vec3 dl, Earth land, float foot) {
  float y = land.m;
  vec2 slope = chartSlope(land.mg);  // of the sea floor, without its small bumps
  Sea o = Sea(0.0, vec2(0.0), vec2(0.0), 0.0);
  float d = -y;
  if (d < -0.6) return o;
  float dd = max(d, 0.05), open = smoothstep(2.0, 6.5, d), w = pc.g.sea.x * (1.0 - 0.93 * land.calm);
  if (open > 0.0) {
    const float c = 8.86;
    for (int i = 0; i < 6; i++) {
      float om = 2.0 * PI / OPT[i], s = clamp(c * OPT[i] / (foot * 4.0) - 0.5, 0.0, 1.0);
      if (s <= 0.0) break;
      // the crests are finite: a slow wave across each train makes groups of them
      float a = PL.ph[i] + PL.kR[i] * dot(PL.D[i], dl) - om * pc.t,
            A = OPA[i] * w * open * s * (0.8 + 0.4 * sin(0.21 * PL.kR[i] * dot(PL.D[(i + 2) % 6], dl) + 2.4 * float(i)));
      vec2 k = vec2(dot(PL.D[i], PL.X), dot(PL.D[i], PL.Z));
      float e = A * (sin(a) - 0.18 * cos(2.0 * a));  // sharper above than below
      o.e += e;
      o.g += A * (cos(a) + 0.36 * sin(2.0 * a)) * PL.kR[i] / PL.R * k;
      o.v += e * sqrt(G / dd) * k;
    }
  }
  if (open < 1.0) {
    // near a coast the crests follow the depth: the phase is the time a wave needs from here to the beach
    float sq = sqrt(dd / G), fine = planetNoise(O_FINE, dl).x, n = planetNoise(O_BROAD, dl).x + 0.35 * fine, gl = length(slope);
    vec2 up = gl > 1e-4 ? slope / gl : vec2(0.0);
    float A0 = (1.0 - open) * w * min(1.0, 1.15 * max(d, 0.0)), tau = 20.0 * sq;
    float sets = 0.92 + 0.24 * sin(0.135 * (pc.t + tau) + 2.0 * n), big = 0.0;
    for (int i = 0; i < 4; i++) {
      float om = 2.0 * PI / SHW[i], a = om * (pc.t + tau) + (2.4 + float(i)) * n + 1.7 * float(i), A = SHA[i] * A0 * sets,
            e = A * (sin(a) + 0.25 * sin(2.0 * a)), dphi = om * 10.0 / sqrt(G * dd);
      o.e += e;
      o.g -= A * (cos(a) + 0.5 * cos(2.0 * a)) * min(dphi * gl, 0.9) * up;
      o.v += e * sqrt(G / dd) * up;
      big += SHA[i] * sin(a - 0.5);
    }
    // the big wave (key G)
    float s = (pc.t - pc.g.sea.y + tau - 13.0) / 0.9,
          a = 0.6 * max(1.0, pc.g.opt[8].z) * exp(-s * s) * min(1.0, d) * (1.0 - open);
    if (a > 0.001) {
      o.e += a;
      o.v += a * sqrt(G / dd) * up;
    }
    float surf = smoothstep(1.7, 0.8, d) * smoothstep(-0.02, 0.10, d);
    // a breaker does not foam alike along all of its crest
    o.foam = surf * smoothstep(0.06, 0.26, big * sets * w) * (0.30 + 0.70 * smoothstep(-0.30, 0.25, fine)) + 0.55 * smoothstep(0.34, 0.08, d) * smoothstep(-0.04, 0.03, d);
  }
  // white caps
  float blow = smoothstep(8.0, 20.0, pc.g.wind.z);
  if (blow > 0.0 && open > 0.0)
    o.foam = max(o.foam, open * blow *
                             smoothstep(0.55, 1.35,
                                        o.e / (0.45 * max(w, 0.1)) + 0.75 * blow * planetNoise(O_PEBBLE, dl).x +
                                            0.45 * planetNoise(O_FINE + 2, dl).x) *
                             0.8);
  o.foam *= 1.0 - land.calm;
  o.v += 0.5 * land.calm * land.flow;  // a river flows
  return o;
}
