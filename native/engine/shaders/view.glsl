// Reading the world for drawing: inside the window from the simulation, outside it from the formulas.
#include "common.glsl"
#ifdef PACK
#include "pack.glsl"
#else
#define packSeen(N, sun, kind)
#define packLit(N, sun)
#endif

vec4 bil(V4 b, vec2 p) {
  vec2 q = p / DX - 0.5;
  ivec2 i = ivec2(floor(q));
  vec2 t = q - vec2(i);
  return mix(mix(b.d[idx(i)], b.d[idx(i + ivec2(1, 0))], t.x), mix(b.d[idx(i + ivec2(0, 1))], b.d[idx(i + ivec2(1, 1))], t.x),
             t.y);
}

// The formulas of the planet are long, and the card has no real function calls: wherever one is asked for, all of it is pasted
// in, and the driver has to work through every copy. So a shader that asks in many places asks once at its beginning (earthHere)
// and says so by an empty LAND before it includes this file. What follows then takes the answer that is there
#ifndef LAND
#define LAND(p) earthHere(p);
#endif

// the simulated ground at p, or at the edge of the window next to it: for whoever knows p to be inside. sandAt can do without a
// window, but has the formulas in it
vec4 floorAt(vec2 p) { return bil(pc.g.DS, clamp(p, winLo() + DX, winLo() + vec2(LEN, LENZ) - DX)); }

#include "landstore.glsl"
// the planet's formulas at one place, worked out once however often they are asked for
// footG: how fine it has to be (m)
float footG = DX;
vec2 eAt = vec2(1e9), wAt = vec2(1e9);
vec3 eDl = vec3(0.0, 1.0, 0.0);
Earth eHere = Earth(0.0, vec3(0.0), 0.0, vec3(0.0), 0.0, 0.0, vec2(0.0), 0.0);
Sea wHere;

void earthHere(vec2 p) {
  if (p == eAt) return;
  eAt = p;
  eDl = stepAt(p);
  if (!eFine && storedEarth(p, eHere)) return;
  eHere = earthAt(eDl, footG);
}

Sea seaHere(vec2 p) {
  if (p == wAt) return wHere;
  wAt = p;
  LAND(p)
  wHere = seaAt(eDl, eHere, footG);
  return wHere;
}

vec4 sandAt(vec2 p) {  // height, slope x, slope z, wetness
  if (inWin(p)) return bil(pc.g.DS, p);
  {
    LAND(p)
    float y = eHere.y;
    vec3 g = eHere.g;
    shelf(y, g);
    return vec4(roadSurface(p, y + PL.sea), chartSlope(g), y < 0.0 ? 1.0 : 0.65 * smoothstep(0.45, 0.05, y));
  }
}

// Near its edge the window's sea turns into the formula's, over this many metres. Both follow the same swell, but the one breaks
// where it likes: a short way from one to the other shows as a cut through every breaker
const float SEAM = 6.0;

vec4 waterAt(vec2 p, float b) {  // depth, surface slope x, slope z, speed
  {
    float in_ = inWin(p) ? smoothstep(0.0, b < SEA() + 1.0 ? SEAM : 1.5, edgeOf(p)) : 0.0;
    vec4 o = vec4(0.0);
    if (in_ < 1.0) {
      Sea s = seaHere(p);
      float h = b < SEA() ? max(0.0, SEA() + s.e - b) : 0.0;
      o = h > 0.0 ? vec4(h, s.g, length(s.v)) : vec4(0.0);
      int fi;
      vec2 uv;
      if (h <= 0.0 && PL.falls.x > 0 && fallHere(eDl, fi, uv)) {
        float q = fallWater(uv);
        if (q > 0.0) o = vec4(0.10 * q, chartSlope(eHere.g), 4.0);
      }
      if (in_ <= 0.0) return o;
    }
    vec4 w = bil(pc.g.DW, p);
    return in_ >= 1.0 ? w : mix(o, w, in_);
  }
}

vec3 dome(V4 T, int W, int H, vec3 d) {  // a table over the sky: direction round, square root of height up
  float v = sqrt(clamp((d.y - PL.y0) / (1.0 - PL.y0), 0.0, 1.0)) * float(H - 1), a = bearing(d.z, d.x) / (2.0 * PI);
  a = (a < 0.0 ? a + 1.0 : a) * float(W) - 0.5;
  int y = min(int(v), H - 2), x = int(floor(a));
  float fy = v - float(y), fx = a - float(x);
  int x0 = (x + W) % W, x1 = (x + 1) % W;
  return mix(mix(T.d[x0 + W * y].rgb, T.d[x1 + W * y].rgb, fx), mix(T.d[x0 + W * (y + 1)].rgb, T.d[x1 + W * (y + 1)].rgb, fx),
             fy);
}

vec3 skyAt(vec3 d) { return dome(pc.g.SKY, SKW, SKH, d); }

// with clouds, from a table made once a frame: for reflections
#ifdef PACK
vec3 skyR(vec3 d) { return vec3(0.35); }
#else
vec3 skyR(vec3 d) { return dome(pc.g.SKC, SCW, SCH, d); }
#endif

// without lightning, for what is kept over several frames. A total solar eclipse leaves only dusk light.
vec3 ambient0() { return pc.g.SKY.d[SKW * SKH].rgb * (1.0 - 0.68 * pc.g.moonState[1].x); }

#ifdef PACK
vec3 ambient() { return vec3(PI); }
#else
vec3 ambient() { return ambient0() + vec3(0.80, 0.95, 1.30) * 0.8 * pc.g.weather.w + vec3(1.0, 0.82, 0.62) * pc.g.gone.z; }
#endif

float cloudy = 1.0;  // what the clouds let through of it at the place being drawn

#ifdef PACK
vec3 sunlight() { return vec3(0.0); }
#else
vec3 sunlight() {
  float eclipse = 1.0 - 0.96 * pc.g.moonState[1].x;
  eclipse *= 1.0 - 0.50 * pc.g.moonState[1].z * (1.0 - pc.g.moonState[1].x);
  return pc.g.SKY.d[SKW * SKH + 1].rgb * cloudy * eclipse;
}
#endif

// ---- the planet's air: a thin shell, worked out along each ray. The same sums make the sky, the haze over a far coast and the
// blue rim seen from space, so one always runs into the other.
// Zaluskia is only 3 km in radius: from high up its air has to be a thin rim, or there would be no space round it
#define THIN (WILD ? mix(1.0, 0.16, smoothstep(250.0, 3200.0, PL.alt)) : 1.0)
// Runtime air shell: 12 km / 1.6 km / 240 m on the 600 km world, growing to 100 km / 8 km / 1.2 km on Earth.
float airTopM() { return PL.build[24]; }
float airHR() { return PL.build[25] * THIN; }
float airHM() { return PL.build[26] * THIN; }
#define MIE (PL.falls.w == 3 ? 9.0e-5 : PL.solid.y == 1 ? 9.0e-5 : PL.solid.y == 2 ? 3.2e-5 : 3.0e-5)
// Rime's air is thin and cold, Ember's is full of red dust, which swallows blue light. Venus has dense pale yellow haze;
// Mars has thin dusty air that swallows blue and lets the ground look red.
#define RAY (PL.falls.w == 3 ? vec3(12.5e-5, 5.6e-5, 2.6e-5) : PL.falls.w == 2 ? vec3(2.4e-5, 6.0e-5, 13.0e-5) : PL.solid.y == 1 ? vec3(15.0e-5, 14.0e-5, 9.0e-5) : PL.solid.y == 2 ? vec3(9.8e-5, 6.0e-5, 3.4e-5) : AIRS[PL.seed.y & 255])
#define AIREXT (PL.falls.w == 3 ? vec3(6.0e-5, 8.5e-5, 13.0e-5) : PL.solid.y == 1 ? vec3(6.0e-5, 7.0e-5, 11.0e-5) : PL.solid.y == 2 ? vec3(6.5e-5, 7.5e-5, 9.5e-5) : RAY)

// how much longer the way through the air is than straight up
float airMass(float mu) { return 1.0 / (max(mu, 0.0) + 0.092 * exp(-8.0 * max(mu, 0.0))); }

vec3 sunThrough(float h, float mu) {
  vec2 r = exp(-max(h, 0.0) / vec2(airHR(), airHM())) * vec2(airHR(), airHM()) * airMass(mu);
  return exp(-AIREXT * r.x - vec3(MIE * 1.1 * r.y)) * smoothstep(-0.10, 0.02, mu);
}

vec3 airAlongFrom(float alt, vec3 S, vec3 D, float dist, int n, out vec3 T) {
  // light the air adds on the way to dist; T: how much comes through
  float Rp = PL.R, o = Rp + alt, b = D.y * o, t0 = 0.0, top = airTopM(),
        c = (alt - top) * (2.0 * Rp + alt + top), q = b * b - c;
  T = vec3(1.0);
  if (q <= 0.0) return vec3(0.0);
  q = sqrt(q);
  if (c > 0.0) {
    t0 = -b - q;
    if (t0 < 0.0) return vec3(0.0);
  }
  float t1 = min(dist, -b + q), L = t1 - t0;
  if (L <= 0.0) return vec3(0.0);
  float m = dot(D, S), g = 0.76, pr = 3.0 / (16.0 * PI) * (1.0 + m * m),
        pm = 3.0 / (8.0 * PI) * (1.0 - g * g) * (1.0 + m * m) / ((2.0 + g * g) * raised(1.0 + g * g - 2.0 * g * m, 1.5));
  vec3 sum = vec3(0.0);
  bool fromTop = alt > 3000.0 && dist < -b + q;
  for (int i = 0; i < n; i++) {
    float x = (float(i) + 0.5) / float(n), t = fromTop ? t0 + L * (1.0 - (1.0 - x) * (1.0 - x)) : t0 + L * x,
          dt = fromTop ? L * 2.0 * (1.0 - x) / float(n) : L / float(n);
    vec3 P = vec3(0.0, o, 0.0) + D * t;
    float l = length(P), h = l - Rp, mu = dot(P, S) / l;
    vec2 rho = exp(-max(h, 0.0) / vec2(airHR(), airHM())) * dt;
    vec3 ext = AIREXT * rho.x + vec3(MIE * 1.1 * rho.y), Ts = sunThrough(h, mu), T1 = exp(-ext), mid = T * exp(-0.5 * ext);
    sum += mid * (Ts * (RAY * rho.x * pr + vec3(MIE * rho.y * pm)) +
                  raised(Ts, vec3(0.45)) * smoothstep(-0.12, 0.10, mu) * RAY * rho.x * 0.045);
    T *= T1;
  }
  return sunWhite() / vec3(1.0, 0.97, 0.92) * sum;
}

vec3 airAlong(vec3 D, float dist, int n, out vec3 T) {
  if (dist < 4.0 || AIRLESS) {
    T = vec3(1.0);
    return vec3(0.0);
  }
  vec3 c = airAlongFrom(PL.alt, pc.g.day.xyz, D, dist, n, T);
  float night = smoothstep(0.06, -0.16, pc.g.day.y) * (1.0 - PL.dark);
  // air lit by stars and moon
  if (night > 0.0)
    c += vec3(0.012, 0.021, 0.042) * night * (0.75 + 0.8 * pc.g.day.w) * (1.0 - exp(-dist * 0.00025)) *
         (0.75 + 0.6 * raised(1.0 - clamp(D.y, 0.0, 1.0), 3.0));
  return c;
}

// daylight and sunlight on level ground where the sun stands at height mu, from a table made once (sky.comp, k = 3)
vec3 litTab(int at, float mu) {
  float x = clamp((mu + 0.3) / 1.3, 0.0, 1.0) * 31.0;
  int i = min(int(x), 30);
  return mix(pc.g.SKY.d[at + i].rgb, pc.g.SKY.d[at + i + 1].rgb, x - float(i));
}

// light that has come through thick cloud has lost its colour
vec3 grey(vec3 c) { return mix(c, vec3(dot(c, vec3(0.30, 0.59, 0.11))) * vec3(0.95, 1.0, 1.07), 0.85 * pc.g.weather.y); }

vec3 litAmb(float mu) {
  if (AIRLESS) return vec3(0.30, 0.33, 0.38) + 1.9 * max(mu, 0.0);
  vec3 a = litTab(SKW * SKH + 2, mu);
  // the table knows a clear sky only: fair-weather clouds hide a fifth of the blue and send down white sunlight instead
  a = 0.82 * a + 0.14 * litTab(SKW * SKH + 34, mu) * max(mu, 0.0) * (1.0 - pc.g.weather.y);
  // the moon: light of the planet and of the ground round about
  return grey(a) * (1.0 + 0.30 * pc.g.weather.y);
}

vec3 litSun(float mu) { return AIRLESS ? sunWhite() * smoothstep(-0.02, 0.01, mu) : litTab(SKW * SKH + 34, mu); }

// fair-weather clouds in a shell 1.8 km up, the same ones from below and from space
const float CLOUDY = 1800.0;

// clouds moved by hand: what is seen at dl belongs to the place this returns; less: how much thinner, so that a moved cloud ends
// before its neighbours begin
vec3 cloudFrom(vec3 dl, out float less) {
  less = 0.0;
  int n = int(pc.g.opt[9].z);
  for (int i = n - 1; i >= 0; i--) {
    vec3 b = dl - pc.g.cloudB[i].xyz;
    float r = pc.g.cloudA[i].w, l = length(b) * PL.R / r;
    if (l < 1.0) {
      less = 1.6 * smoothstep(0.55, 1.0, l);
      return pc.g.cloudA[i].xyz + b;
    }
  }
  for (int i = 0; i < n; i++)
    less = max(less, 1.6 * smoothstep(1.0, 0.55, length(dl - pc.g.cloudA[i].xyz) * PL.R / pc.g.cloudA[i].w));
  return dl;
}

vec4 cloudOver(vec3 D, float dist, out float lit) {
  lit = 1.0;
  if (LUNA) return vec4(0.0);
  float Rc = PL.R + CLOUDY, b = D.y * (PL.R + PL.alt), c = (PL.alt - CLOUDY) * (2.0 * PL.R + PL.alt + CLOUDY), q = b * b - c;
  if (q <= 0.0) return vec4(0.0);
  q = sqrt(q);
  float t = c < 0.0 ? (b > 0.0 ? -c / (b + q) : q - b) : c / (q - b);
  if (c >= 0.0 && b >= 0.0 || t <= 0.0 || t > dist) return vec4(0.0);
  vec3 l = vec3(D.x * t, PL.alt - CLOUDY + D.y * t, D.z * t) / Rc, up = vec3(l.x, 1.0 + l.y, l.z),
       dl = PL.cd + PL.cx * l.x + PL.cn * l.y + PL.cz * l.z;
  float cosT = abs(dot(up, D)), foot = max(t * 0.0012 / max(cosT, 0.08), 1.0);
  float less;
  dl = cloudFrom(dl, less);
  vec3 sunW = PL.cx * pc.g.day.x + PL.cn * pc.g.day.y + PL.cz * pc.g.day.z;
  float n = 0.5 - less, a = 0.36, slope = 0.0, wide = planetNoise(O_CLOUD, dl).x;
  for (int i = 1; i < 6; i++) {
    float s = seen(O_CLOUD + i, foot);
    if (s <= 0.0) break;
    vec4 v = planetNoise(O_CLOUD + i, dl) * (a * s);
    n += v.x;
    slope += dot(v.yzw, sunW);
    a *= 0.52;
  }
  float cover = smoothstep(0.58, 0.84, n + 0.42 * wide + 0.35 * pc.g.opt[3].y) * smoothstep(0.02, 0.14, cosT),
        mu = dot(up, pc.g.day.xyz);
  lit = clamp(0.80 - slope * 0.0011, 0.35, 1.15);
  if (cover <= 0.0) return vec4(0.0);
  vec3 col = litSun(mu) * 0.22 * lit * (0.55 + 0.45 * smoothstep(0.0, 0.5, mu)) + litAmb(mu) * 0.20, T,
       air = airAlong(D, t, 4, T);
  return vec4(col * T + air, cover * 0.88);
}

// the same clouds with a body, for looking at them from below: worked out a sixteenth of the sky at a time (sky.comp, k = 5)
float cloudField(vec3 dl, int from, int to) {
  float n = from == 1 ? 0.5 : 0.0, a = 0.36;
  for (int i = 1; i < to; i++) {
    if (i >= from) n += planetNoise(O_CLOUD + i, dl).x * a;
    a *= 0.52;
  }
  return n;
}

vec4 cloudDome(vec3 d) {
  if (d.y < PL.y0) return vec4(0.0);
  float v = sqrt(clamp((d.y - PL.y0) / (1.0 - PL.y0), 0.0, 1.0)) * float(CDH - 1), a = bearing(d.z, d.x) / (2.0 * PI);
  a = (a < 0.0 ? a + 1.0 : a) * float(CDW) - 0.5;
  int y = min(int(v), CDH - 2), x = int(floor(a)), O = CSN * CSN;
  float fy = v - float(y), fx = a - float(x);
  // a smooth curve through 4 x 4 places: a place is several pixels wide, and between two of them alone its corners show
  float gx = 1.0 - fx, gy = 1.0 - fy;
  vec4 wx = vec4(gx * gx * gx, 4.0 - 6.0 * fx * fx + 3.0 * fx * fx * fx, 4.0 - 6.0 * gx * gx + 3.0 * gx * gx * gx, fx * fx * fx) / 6.0,
       wy = vec4(gy * gy * gy, 4.0 - 6.0 * fy * fy + 3.0 * fy * fy * fy, 4.0 - 6.0 * gy * gy + 3.0 * gy * gy * gy, fy * fy * fy) / 6.0,
       c = vec4(0.0);
  for (int j = 0; j < 4; j++) {
    int row = O + CDW * clamp(y + j - 1, 0, CDH - 1);
    for (int i = 0; i < 4; i++) c += wx[i] * wy[j] * pc.g.CLD.d[row + (x + i - 1 + CDW) % CDW];
  }
  if (c.a < 0.01) return c;
  // the wisps are finer than those places: they come from the formula, for every pixel
  float up = d.y * (PL.R + PL.alt), under = (CLOUDY - PL.alt) * (2.0 * PL.R + PL.alt + CLOUDY), t = under / (up + sqrt(up * up + under)),
        foot = max(t * 0.0009 / max(d.y, 0.10), 1.0), less, n = 0.0, k = 0.62;
  vec3 l = vec3(d.x * t, PL.alt - CLOUDY + d.y * t, d.z * t) / (PL.R + CLOUDY), dl = cloudFrom(PL.cd + PL.cx * l.x + PL.cn * l.y + PL.cz * l.z, less);
  for (int i = 4; i < 8; i++) {
    int q = i < 6 ? O_CLOUD + i : O_FINE + i - 6;
    float s = seen(q, foot);
    if (s <= 0.0) break;
    n += k * s * (0.30 - abs(planetNoise(q, dl).x));
    k *= 0.80;
  }
  float cover = clamp(c.a + 3.4 * c.a * (1.0 - c.a) * n, 0.0, 1.0);
  return vec4(c.rgb * (cover / c.a) * (1.0 + 0.30 * n), cover);
}

vec4 clouds(vec3 D, float dist, out float lit) {  // light already times cover
  if (LUNA) {
    lit = 1.0;
    return vec4(0.0);
  }
  float flat_ = pc.g.opt[8].w > 0.5 ? smoothstep(700.0, 1200.0, PL.alt) : 1.0;
  vec4 c = vec4(0.0);
  lit = 1.0;
  if (flat_ > 0.0) {
    c = cloudOver(D, dist, lit);
    c.rgb *= c.a;
  }
  if (flat_ < 1.0) c = mix(dist > 1e6 ? cloudDome(D) : vec4(0.0), c, flat_);
  return c;
}

// what the eye itself sees: while the cloud pass is at work (near the clouds) the pictures of them below give way to it
vec4 cloudsSeen(vec3 D, float dist, out float lit) {
  if (LUNA) {
    lit = 1.0;
    return vec4(0.0);
  }
  if (pc.g.opt[9].x <= 0.0) return clouds(D, dist, lit);
  lit = 1.0;
  if (PL.alt < 720.0) return dist > 1e6 ? cloudDome(D) * smoothstep(700.0, 560.0, PL.alt) : vec4(0.0);
  float k = smoothstep(10000.0, 13000.0, PL.alt);
  if (k <= 0.0) return vec4(0.0);
  vec4 c = cloudOver(D, dist, lit);
  c.rgb *= c.a;
  return c * k;
}

// how much of the sun or moon the clouds leave at P. Near you from a map made every frame, far away from the formula
vec2 cloudMid() { return (floor((pc.g.cam.xz + pc.g.sun.xz / max(pc.g.sun.y, 0.2) * CLOUDY) / CSM) - float(CSN / 2)) * CSM; }

float cloudThrough(vec3 dl) {
  float less;
  dl = cloudFrom(dl, less);
  float wide = planetNoise(O_CLOUD, dl).x;
  return 1.0 - (0.78 + 0.18 * pc.g.weather.y) *
                   smoothstep(0.56, 0.86, cloudField(dl, 1, 5) - less + 0.42 * wide + 0.35 * pc.g.opt[3].y);
}

float cloudLight(vec3 P) {
  if (PL.alt > 9e5 || LUNA) return 1.0;
  vec2 q = P.xz + pc.g.sun.xz / max(pc.g.sun.y, 0.2) * max(CLOUDY - (P.y - PL.sea), 0.0), c = (q - cloudMid()) / CSM - 0.5;
  ivec2 i = ivec2(floor(c));
  vec2 t = c - vec2(i);
  if (any(lessThan(i, ivec2(0))) || any(greaterThan(i, ivec2(CSN - 2)))) return cloudThrough(stepAt(q));
  int k = i.x + CSN * i.y;
  V4 b = pc.g.CLD;
  return mix(mix(b.d[k].x, b.d[k + 1].x, t.x), mix(b.d[k + CSN].x, b.d[k + CSN + 1].x, t.x), t.y);
}

// mist that lies low over water and hollows, thickest while the sun is low. It thins out upwards, so the way through it has a
// formula
vec4 mistLow(vec3 D, float dist) {
  const float H = 16.0;
  float alt = max(PL.alt, 0.0);
  if (alt > 600.0) return vec4(0.0);
  float S = pc.g.day.y, k = mix(0.00012, 0.0011, smoothstep(0.50, 0.06, S)), L = min(dist, 2500.0), e = (D.y + (dist < 1e6 ? 0.5 * L / PL.R : 0.0)) / H,
        way = abs(e * L) < 1e-3 ? L : (1.0 - exp(-clamp(e * L, -40.0, 40.0))) / e,
        a = 1.0 - exp(-k * pc.g.opt[3].x * exp(-alt / H) * way);
  if (dist > 1e6) {  // the ground falls away under a ray that goes on into the sky: a bell of haze over the lowest place it comes to
    float half_ = sqrt(1.5708 * PL.R * H), low = alt - 0.5 * PL.R * D.y * D.y, x = -D.y * sqrt(PL.R / (2.0 * H));
    way = D.y < 0.0 ? half_ * (1.0 + x * 1.1 / sqrt(1.0 + 1.21 * x * x)) * exp(-(low - alt) / H) : min(way, half_);
    a = 1.0 - exp(-k * pc.g.opt[3].x * exp(-max(alt, 0.0) / H) * min(way, 2500.0 * exp(alt / H)));
  }
  float m = dot(D, pc.g.sun), g = 0.70, ph = (1.0 - g * g) / raised(1.0 + g * g - 2.0 * g * m, 1.5) / (4.0 * PI);
  return vec4(ambient() / PI * 1.05 + pc.g.SKY.d[SKW * SKH + 1].rgb * (0.03 + 0.55 * ph), min(a, 0.85));
}

// and rain, which hides what is far away, up to the clouds it falls from
vec4 mist(vec3 D, float dist) {
  if (AIRLESS) return vec4(0.0);
  vec4 m = mistLow(D, dist);
  float rain = pc.g.weather.x;
  if (rain <= 0.0) return m;
  float L = min(dist, 7000.0);
  if (D.y > 0.01) L = min(L, max(1500.0 - PL.alt, 0.0) / D.y);
  float a = 1.0 - exp(-0.00075 * rain * L), all = 1.0 - (1.0 - a) * (1.0 - m.a);
  if (all < 1e-4) return m;
  return vec4((m.rgb * m.a * (1.0 - a) + grey(ambient()) / PI * 0.68 * a) / all, all);
}

vec3 skyFull(vec3 d) {
  float lit;
  {
    vec4 k = clouds(d, 1e7, lit);
    return skyAt(d) * (1.0 - k.a) + k.rgb;
  }
}

// light to screen, as film takes it: dark places keep their detail and bright ones pale towards white instead of burning out.
// This is AgX (Troy Sobotka), with Benjamin Wrensch's polynomial for its curve (MIT), and more contrast and colour than its plain
// look
vec3 film(vec3 c) {
  const mat3 A = mat3(0.842479062253094, 0.0423282422610123, 0.0423756549057051, 0.0784335999999992, 0.878468636469772, 0.0784336,
                      0.0792237451477643, 0.0791661274605434, 0.879142973793104);
  const mat3 B = mat3(1.19687900512017, -0.0528968517574562, -0.0529716355144438, -0.0980208811401368, 1.15190312990417,
                      -0.0980434501171241, -0.0990297440797205, -0.0989611768448433, 1.15107367264116);
  float night = smoothstep(0.06, -0.16, pc.g.day.y) * (1.0 - PL.dark);  // after dark the picture stays dark
  vec3 x = clamp((log2(max(A * max(c, 0.0) * (4.0 - 2.2 * night), vec3(1e-10))) + 12.47393) / 16.5, 0.0, 1.0), x2 = x * x,
       x4 = x2 * x2;
  vec3 v = raised(max(15.5 * x4 * x2 - 40.14 * x4 * x + 31.96 * x4 - 6.868 * x2 * x + 0.4298 * x2 + 0.1191 * x - 0.00232, 0.0),
                  vec3(1.6));
  float l = dot(v, vec3(0.2126, 0.7152, 0.0722));
  return clamp(B * (l + 1.4 * (v - l)), 0.0, 1.0);
}

// sunlit ground lights what leans towards it: n, how far a surface faces up; sun, the sunlight on level ground
vec3 bounceOn(float n, vec3 sun, vec3 amb) { return LUNA ? vec3(0.0) : vec3(0.22, 0.20, 0.14) * (0.5 - 0.5 * n) * (sun + amb); }

vec3 display(vec3 c, vec2 at) {
  c *= abs(pc.g.sea.w) * pc.g.SKY.d[SKW * SKH].w;
  c = film(c);
  // the last term hides colour steps
  vec4 q = pc.g.opt[7];
  c = mix(vec3(dot(c, vec3(0.3, 0.59, 0.11))), c, q.y) * vec3(1.0 + 0.13 * q.z, 1.0 + 0.02 * q.z, 1.0 - 0.16 * q.z);
  c = clamp((c - 0.45) * q.x + 0.45, 0.0, 1.0);
  vec2 e = at / pc.g.res.xy - 0.5;
  c *= 1.0 - q.w * smoothstep(0.12, 0.62, dot(e, e) * 1.3);
  return c + (hash3(speckle(at), 5) - 0.5) / 255.0;
}
