#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
// The outer worlds, all of their ground in one pass over the picture: a ray finds the column (blockmarch.glsl), a second one asks
// whether the sun reaches it, and the surface is given its material here. Nothing of it is a picture or a mesh.
#define LAND(p)
#include "shade.glsl"
#include "blockmarch.glsl"
layout(location = 0) in vec3 vD;
layout(location = 0) out vec4 o;

struct Cube {
  vec3 alb, glow;
  float shine, rough, deep;  // mirror; how blunt; how far light goes into it (snow, ice)
  vec3 N;
};

// cracks and clouds inside ice: thin bright sheets, seen deeper down as the eye moves
float iceVeins(vec3 p) {
  float a = abs(n3(p * 0.9) - 0.5), b = abs(n3(p * 2.7 + 9.0) - 0.5);
  return smoothstep(0.05, 0.0, a) * 0.7 + smoothstep(0.035, 0.0, b) * 0.4;
}

// w: a place that belongs to the cube (m), for its grain. V: to the eye. below: how far under the top of the column (m).
// fine: how much of the grain a pixel can show
Cube cubeLook(int mat, vec3 w, vec3 N, vec3 V, float below, float tone, bool top, float foot, float crust) {
  Cube l;
  l.N = N;
  l.glow = vec3(0.0);
  l.shine = 0.0;
  l.rough = 0.6;
  l.deep = 0.0;
  float near_ = clamp(1.6 - foot * 9.0, 0.0, 1.0), tiny = clamp(1.6 - foot * 160.0, 0.0, 1.0);
  float a = near_ > 0.0 ? n3(w * 2.1) : 0.5, b = near_ > 0.0 ? n3(w * 9.0) : 0.5;
  // what lies under the skin of snow
  if (mat == M_SNOW && !top && below > 1.0) mat = below > 9.0 + 4.0 * tone ? M_GREYROCK : M_ICEBLUE;
  if (mat == M_ASH && !top && below > 1.0) mat = M_BASALT;
  if (mat == M_LAKE && !top) mat = M_ICEBLUE;
  if (mat == M_LAVA && !top) mat = M_BASALT;
  if (mat == M_GREYROCK && top) mat = M_SNOW;
  if (mat == M_SNOW) {
    float drift = 0.5 + 0.5 * a;
    l.alb = mix(vec3(0.74, 0.80, 0.90), vec3(0.90, 0.93, 0.97), drift) * (0.95 + 0.07 * tone);
    l.deep = 0.8;
    l.shine = 0.03;
    if (near_ > 0.0) l.N = normalize(N + near_ * 0.16 * (vec3(b, n3(w * 9.0 + 31.0), n3(w * 9.0 + 57.0)) - 0.5));
    // crystals that catch the sun one after another
    if (tiny > 0.0) {
      vec3 h = vec3(pcg(uvec3(ivec3(floor(w / 0.0045)) + 4000000)) >> 8u) / 16777216.0;
      float g = max(dot(normalize(h - 0.5), normalize(V + pc.g.sun)), 0.0);
      l.glow += vec3(1.0, 0.97, 0.92) * 9.0 * tiny * smoothstep(0.965, 0.995, g) * step(0.55, h.y);
    }
  } else if (mat == M_ICEBLUE || mat == M_LAKE) {
    bool lake = mat == M_LAKE;
    vec3 in_ = w - V * (lake ? 0.55 : 0.30);
    float veins = near_ > 0.0 ? iceVeins(w) * 0.55 + iceVeins(in_) * 0.45 : 0.12, cloud = near_ > 0.0 ? n3(in_ * 0.7) : 0.5;
    vec3 body = lake ? mix(vec3(0.020, 0.090, 0.130), vec3(0.075, 0.235, 0.300), cloud) : mix(vec3(0.200, 0.460, 0.640), vec3(0.470, 0.720, 0.830), 0.65 * cloud + 0.35 * tone);
    if (!lake) body = mix(body, vec3(0.120, 0.350, 0.600), smoothstep(1.0, 14.0, below) * 0.6);
    l.alb = mix(body, vec3(0.80, 0.90, 0.95), clamp(veins, 0.0, 1.0) * (lake ? 0.55 : 0.60));
    if (lake) l.alb = mix(l.alb, vec3(0.84, 0.89, 0.95), smoothstep(0.52, 0.74, n3(vec3(w.xz * 0.16, 3.0)) + 0.10 * (b - 0.5)));
    l.shine = 1.0;
    l.rough = 0.12;
    l.deep = lake ? 0.25 : 1.0;
    if (near_ > 0.0) l.N = normalize(N + near_ * (lake ? 0.015 : 0.10) * (vec3(a, n3(w * 2.1 + 17.0), b) - 0.5));
  } else if (mat == M_GREYROCK || mat == M_BASALT) {
    float bed = 0.5 + 0.5 * sin(w.y * 3.1 + 3.0 * a), dark = mat == M_BASALT ? 1.0 : 0.0;
    l.alb = mix(mix(vec3(0.150, 0.160, 0.180), vec3(0.290, 0.290, 0.300), 0.5 * bed + 0.5 * a), mix(vec3(0.030, 0.029, 0.031), vec3(0.085, 0.078, 0.076), a), dark);
    l.alb *= (0.75 + 0.5 * b) * (0.88 + 0.24 * tone);
    l.shine = 0.10;
    if (near_ > 0.0) l.N = normalize(N + near_ * 0.55 * (vec3(b, n3(w * 9.0 + 31.0), n3(w * 9.0 + 57.0)) - 0.5));
  } else if (mat == M_ASH) {
    l.alb = mix(vec3(0.085, 0.074, 0.070), vec3(0.165, 0.142, 0.130), a) * (0.85 + 0.3 * b) * (0.92 + 0.16 * tone);
    if (near_ > 0.0) l.N = normalize(N + near_ * 0.30 * (vec3(b, n3(w * 9.0 + 31.0), n3(w * 9.0 + 57.0)) - 0.5));
  } else if (mat == M_OBSIDIAN) {
    l.alb = vec3(0.012, 0.011, 0.014) * (0.8 + 0.6 * a);
    l.shine = 1.0;
    l.rough = 0.08;
    if (near_ > 0.0) l.N = normalize(N + near_ * 0.12 * (vec3(a, n3(w * 2.1 + 17.0), b) - 0.5));
  } else if (mat == M_LAVA) {
    // plates of crust that drift, and the glow between them. The drift follows the lava model: a viscous melt
    // (viscosity above the reference) creeps, while hot thin lava moves faster.
    float motion = clamp(pc.g.lavaA.y / max(pc.g.lavaA.x, 1e-6), 0.05, 1.6);
    float t = pc.g.time * 0.05 * motion;
    vec3 q = vec3(w.xz * 0.55, t);
    float e = n3(q + 0.6 * n3(q * 0.7 + 4.0)), f = n3(vec3(w.xz * 1.9 + 5.0, t * 2.0)), seam = smoothstep(0.16, 0.0, abs(e - 0.5) + 0.10 * (f - 0.5));
    float heat = clamp(0.18 + 0.95 * seam + 0.35 * smoothstep(0.55, 0.85, n3(vec3(w.xz * 0.11, t * 0.6 + 7.0))), 0.0, 1.3);
    l.alb = mix(vec3(0.035, 0.028, 0.026), vec3(0.085, 0.080, 0.076), crust);
    l.glow = vec3(14.0, 3.4, 0.45) * heat * heat * (0.85 + 0.3 * f) * (1.0 - 0.88 * crust);
  } else if (mat == M_PINE) {
    l.alb = mix(vec3(0.018, 0.040, 0.026), vec3(0.055, 0.092, 0.050), b) * (0.75 + 0.5 * tone);
    // snow on what looks up only on the cold world, not on Ember's dry pines
    if (top && PL.falls.w == 2) l.alb = mix(l.alb, vec3(0.84, 0.89, 0.95), smoothstep(0.18, 0.42, a + 0.25 * tone));
    if (near_ > 0.0) l.N = normalize(N + near_ * 0.7 * (vec3(b, n3(w * 9.0 + 31.0), n3(w * 9.0 + 57.0)) - 0.5));
  } else if (mat == M_PINEWOOD || mat == M_CHARRED) {
    float bark = 0.5 + 0.5 * sin(w.x * 40.0 + w.z * 40.0 + 6.0 * b);
    l.alb = mat == M_PINEWOOD ? mix(vec3(0.060, 0.040, 0.027), vec3(0.135, 0.095, 0.065), bark) : mix(vec3(0.012, 0.011, 0.011), vec3(0.050, 0.045, 0.042), bark);
  } else if (mat == M_GRASS) {
    // dry straw on Ember, soft and matte
    l.alb = mix(vec3(0.120, 0.095, 0.035), vec3(0.330, 0.245, 0.080), 0.55 * a + 0.45 * b) * (0.82 + 0.3 * tone);
    if (near_ > 0.0) l.N = normalize(N + near_ * 0.35 * (vec3(b, n3(w * 9.0 + 31.0), n3(w * 9.0 + 57.0)) - 0.5));
  } else if (mat == M_BURNING) {
    // organic matter that lava has touched: charred black with live orange embers
    float flick = 0.65 + 0.35 * sin(pc.g.time * 5.0 + 6.0 * b + 3.0 * a);
    float seam = smoothstep(0.22, 0.0, abs(b - 0.5));
    l.alb = mix(vec3(0.012, 0.009, 0.007), vec3(0.055, 0.030, 0.018), a);
    l.glow = vec3(9.0, 2.2, 0.20) * (0.25 + 0.95 * seam) * flick;
  } else {  // crystals with fire in them
    l.alb = vec3(0.25, 0.09, 0.03);
    l.glow = vec3(4.2, 1.0, 0.10) * (0.10 + 0.90 * smoothstep(0.35, 0.80, a)) * (0.7 + 0.3 * sin(pc.g.time * 1.3 + tone * 6.0));
    l.shine = 0.8;
    l.rough = 0.1;
  }
  return l;
}

// what the eight columns round this one take from the sky over its top, at the place q in it (0 to 1): smooth from corner to
// corner. warm: how much lava lies beside it
float crowd(int s, int k, ivec2 c, float y, vec2 q, out float warm) {
  float open[4];
  float hi[9];
  int last = (BLOCKN >> k) - 1;
  warm = 0.0;
  for (int i = 0; i < 9; i++) {
    ivec2 d = ivec2(i % 3, i / 3) - 1;
    BlockCol o = blockOpen(blockStore().d[blockAt(s, k, clamp(c + d, ivec2(0), ivec2(last)))]);
    float h = o.h;
    if (o.hi > 0.0 && o.lo < y + 2.0) h = max(h, o.hi);
    hi[i] = clamp((h - y) / (0.6 * float(1 << k)), 0.0, 1.0);
    if (i != 4 && (o.mat == M_LAVA || o.mat == M_CRYSTAL)) {
      vec2 e = max(abs(q - 0.5 - vec2(d)) - 0.5, 0.0);
      warm = max(warm, smoothstep(1.0, 0.0, length(e)));
    }
  }
  for (int i = 0; i < 4; i++) {
    int x = i & 1, z = i >> 1;
    float a = hi[(z * 2) * 3 + 1], b = hi[3 + x * 2], e = hi[(z * 2) * 3 + x * 2];
    open[i] = 1.0 - 0.26 * (a + b + max(e, a * b));
  }
  return mix(mix(open[0], open[1], q.x), mix(open[2], open[3], q.x), q.y);
}

vec3 lightOn(Cube l, vec3 V, float sun, float open, vec3 up) {
  vec3 S = pc.g.sun, sunC = sunlight(), amb = ambient();
  float ns = dot(l.N, S);
  // light that goes into snow and ice comes out again beside the shadow's edge
  packSeen(l.N, sun, 0.0);
  float lit = max(ns, 0.0) * sun, soft = l.deep * sun * 0.10 * smoothstep(-0.5, 0.4, ns);
  vec3 col = l.alb / PI * (sunC * (lit + soft) + amb * (0.62 + 0.38 * dot(l.N, up)) * open);
  // the snow all round lights what faces sideways and down
  float back = 0.5 - 0.5 * dot(l.N, up);
  col += l.alb / PI * back * open * (sunC * max(S.y, 0.0) + amb) * (PL.falls.w == 2 ? vec3(0.42, 0.47, 0.55) : vec3(0.05, 0.035, 0.03));
  if (l.shine > 0.0) {
    vec3 M = reflect(-V, l.N), H = normalize(S + V);
    float F = 0.04 + 0.96 * raised(1.0 - max(dot(l.N, V), 0.0), 5.0), p = mix(400.0, 24.0, sqrt(l.rough));
    vec3 env = mix(amb / PI * (PL.falls.w == 2 ? 0.75 : 0.15), skyR(vec3(M.x, abs(M.y), M.z)), smoothstep(-0.10, 0.12, dot(M, up)));
    col = mix(col, env * open, clamp(F * l.shine, 0.0, 0.9));
    col += sunC * sun * l.shine * F * raised(max(dot(l.N, H), 0.0), p) * (p + 8.0) / 25.0 * 0.35;
  }
  return col + l.glow * mix(1.0, sun * max(ns, 0.0), l.deep > 0.5 ? 1.0 : 0.0);
}

// height of a natural column stored at level k; if it is outside the kept window, ask the same formula as the CPU
float blockGroundHeight(int s, int face, int k, ivec2 c) {
  const ivec2 last = ivec2((BLOCKN >> k) - 1);
  c = clamp(c, ivec2(0), last);
  if (blockHas(s, k, c >> 3)) return blockOpen(blockStore().d[blockAt(s, k, c)]).h;
  const int z = 1 << k;
  return blockColumn(PL.falls.w, face, (c.x << k) + (z >> 1), (c.y << k) + (z >> 1), k).h;
}

void main() {
  vec3 d = normalize(vD);
  float t;
  float jit = hash3(speckle(gl_FragCoord.xy), 71).x;
  // the ray of the eye, then from what it meets the ray to the sun: one loop, so the driver has the long function only once
  BlockHit H, h;
  vec3 from = vec3(0.0), way = d;
  float sun = 0.0, away = 0.0, most = 60000.0;
  int steps = 420;
  [[dont_unroll]] for (int leg = 0; leg < 2; leg++) {
    h = blockMarch(from, way, away, leg == 0 ? 0.02 : 0.0, most, steps, jit);
    if (leg == 1) {
      sun = h.t < 0.0 ? 1.0 : 0.0;
      break;
    }
    if (h.t < 0.0) {  // the return matters: the helpers beside a pixel go on after a discard, with nothing in H
      discard;
      return;
    }
    H = h;
    if (pc.g.sun.y < -0.05 || dot(H.N, pc.g.sun) <= -0.3) break;
    float off = 0.004 + 0.0015 * H.t;
    from = d * H.t + (H.N - d) * off;
    way = pc.g.sun;
    away = H.t;
    most = 9000.0;
    steps = away < 300.0 ? 150 : 70;
  }
  t = H.t;
  float foot = t * 2.0 / (pc.g.fy * pc.g.res.y);
  px = foot * pc.g.jit.z;
  vec3 at = d * t, R0 = vec3(0.0, PL.R + PL.alt, 0.0), up = normalize(R0 + at), P = pc.g.cam + at, V = -d;
  int s = H.face >> 1, z = 1 << H.k;
  float r = length(R0), y = blockHigh(PL.alt, r, d.y, t);
  BlockWalls U = blockWalls(H.face * 2, vec3(0.0), d), W = blockWalls(H.face * 2 + 1, vec3(0.0), d);
  vec2 q = clamp((vec2(blockIndex(U, t), blockIndex(W, t)) + vec2(U.i0 - H.c.x * z, W.i0 - H.c.y * z)) / float(z), 0.0, 1.0);
  bool top = H.side == V_TOP, fine = H.side == V_FINE;
  float high = H.over ? H.col.hi : H.col.h, below = max(high - y, 0.0);
  int mat = H.over ? H.col.over : H.col.mat;
  // a floating piece has its own layers, a pine a trunk
  if (H.over && mat == M_PINE && !top && H.col.lo <= H.col.h && y - H.col.h < 1.3) mat = M_PINEWOOD;
  // runtime lava contact state from fire.comp: burning/charred vegetation and quenched lava crust
  vec2 emberFire = PL.falls.w == 3 && PL.fire.y > 0.5 && inWin(P.xz) ? scorchAt(P.xz) : vec2(0.0);
  if (mat == M_GRASS || mat == M_PINE || mat == M_PINEWOOD || mat == M_CHARRED || mat == M_BURNING) {
    bool wasWood = mat == M_PINE || mat == M_PINEWOOD;
    if (emberFire.x >= 1.0) mat = M_BURNING;
    else if (emberFire.y > 0.02) mat = M_CHARRED;
    else mat = wasWood ? (mat == M_PINEWOOD ? M_PINEWOOD : M_PINE) : M_GRASS;
  }
  int floor_ = int(floor(y / BLOCKH + (top ? -0.5 : 0.0)));
  float tone = blockRnd(H.c.x * 7 + floor_, H.c.y, 11 + H.k);
  // the place in metres, measured from a corner of a big square so that floats hold it
  vec3 w = vec3((vec2(H.c & ((1 << 11) - 1)) + q) * float(z) * 0.48, 0.0).xzy;
  w.y = mod(y, 512.0);
  float open = 1.0, warm = 0.0, edge = 1.0;
  bool lavaPaint = false;
  if (fine) {
    vec4 m = pc.g.M[pc.s].d[idx(H.cell)];
    float depth = max(m.w - PL.sea - y, 0.0);
    bool hard = blockHard(H.col.mat);
    top = H.N.y > 0.5;
    if (H.col.mat == M_SNOW) mat = m.y > 0.35 || depth > 1.0 ? M_ICEBLUE : M_SNOW;
    else if (H.col.mat == M_ASH) mat = m.y > 0.35 || depth > 1.0 ? M_BASALT : M_ASH;
    below = 0.0;
    tone = hash3(H.cell, 12).x;
    if (H.col.mat == M_LAVA && depth > 0.0) mat = M_LAVA;
    if (m.y > 1.5) {
      mat = M_LAVA;
      top = true;
      lavaPaint = true;
    }
    // the four cells beside it
    if (top)
      for (int i = 0; i < 4; i++) {
        ivec2 e = H.cell + (i < 2 ? ivec2(i * 2 - 1, 0) : ivec2(0, i * 2 - 5));
        if (cellIn(e)) open -= 0.13 * clamp((pc.g.DS.d[idx(e)].x - PL.sea - y) / 0.10, 0.0, 1.0);
      }
    else open = 0.85;
  } else {
    if (top) open = crowd(s, H.k, H.c, y, q, warm);
    else if (H.side == V_UNDER) open = 0.35;
    else {
      float over_ = y - max(H.beside, 0.0);
      open = 0.62 + 0.38 * smoothstep(0.0, 1.6 * float(z), over_);
      if (H.besideMat == M_LAVA) warm = exp(-0.5 * over_);
    }
    // smooth surface: no dark seams between columns
    edge = 1.0;
  }
  float crust = (mat == M_LAVA || lavaPaint) ? clamp(emberFire.y, 0.0, 1.0) : 0.0;
  if (top && inWin(P.xz)) {
    if (H.side == V_TOP && !H.over && H.k <= 4 && mat != M_LAVA && mat != M_LAKE && mat != M_GRASS && mat != M_PINE) {
      // smooth ground like the home planet: slope from the neighbouring natural columns, not from a flat step
      const int z = 1 << H.k, ax = H.face >> 1;
      const float cell = float(z) * 0.48;
      const float hL = blockGroundHeight(s, H.face, H.k, H.c - ivec2(1, 0)), hR = blockGroundHeight(s, H.face, H.k, H.c + ivec2(1, 0));
      const float hD = blockGroundHeight(s, H.face, H.k, H.c - ivec2(0, 1)), hU = blockGroundHeight(s, H.face, H.k, H.c + ivec2(0, 1));
      const int aU = (ax + 1) % 3, aV = (ax + 2) % 3;
      vec3 tU = vec3(PL.X[aU], PL.N[aU], PL.Z[aU]), tV = vec3(PL.X[aV], PL.N[aV], PL.Z[aV]);
      tU = normalize(tU - up * dot(tU, up));
      tV = normalize(tV - up * dot(tV, up));
      H.N = normalize(up - tU * ((hR - hL) / (2.0 * cell)) - tV * ((hU - hD) / (2.0 * cell)));
    } else if (fine) {
      vec4 land = bil(pc.g.DS, P.xz);
      H.N = normalize(mix(H.N, normalize(vec3(-land.y, 1.0, -land.z)), 0.88));
    }
  }
  // round the lighting of tree columns so they read as trunks and crowns, not boxes
  if (H.over && (mat == M_PINE || mat == M_PINEWOOD || mat == M_CHARRED || mat == M_BURNING)) {
    const int ax = H.face >> 1, aU = (ax + 1) % 3, aV = (ax + 2) % 3;
    const vec2 cq = q - 0.5;
    vec3 tU = vec3(PL.X[aU], PL.N[aU], PL.Z[aU]), tV = vec3(PL.X[aV], PL.N[aV], PL.Z[aV]);
    tU = normalize(tU - up * dot(tU, up));
    tV = normalize(tV - up * dot(tV, up));
    const vec3 radial = normalize(tU * cq.x + tV * cq.y + up * 1e-4);
    H.N = normalize(mix(H.N, radial, (top ? 0.35 : 0.80) * clamp(1.2 - foot, 0.0, 1.0)));
  }
  Cube l = cubeLook(mat, w, H.N, V, below, tone, top, foot, crust);
  if (mat == M_LAVA || mat == M_LAKE && top) edge = 1.0;
  l.alb *= edge;
  // what lies about throws a shadow too
  if (sun > 0.0 && t < 40.0 && inWinBy(P.xz, 0.3, 0.3)) sun *= sunVisible(P.xz + H.N.xz * 0.03, P.y + 0.03, -1);
  vec3 cut = vec3(0.0);
  if (pc.g.powN.w > 0.5 && top && t < 40.0 && inWinBy(P.xz, 0.2, 0.2)) {
    vec4 g = groundCut(P.xz);
    l.alb *= 1.0 - 0.7 * smoothstep(0.0, 0.01, g.z);
    cut = hotColour(g.w);
  }
  vec3 col = lightOn(l, V, sun, open, up) + cut + l.alb / PI * fireLit(P, H.N);
  if (warm > 0.0) col += l.alb / PI * vec3(26.0, 6.2, 0.9) * warm;
  // water brought to Ember is shown over the ground; contact with lava removes it as steam in fire.comp
  if (PL.falls.w == 3 && inWin(P.xz)) {
    vec4 dw = bil(pc.g.DW, P.xz);
    if (dw.x > 0.002) {
      vec3 nw = normalize(vec3(-dw.y, 1.0, -dw.z));
      vec3 wc = mix(vec3(0.035, 0.10, 0.13) * (sunlight() * max(pc.g.sun.y, 0.0) * 0.45 + ambient() * 0.8),
                     skyR(reflect(-V, nw)), 0.35);
      col = mix(col, wc, clamp(dw.x * 8.0, 0.0, 0.88));
    }
  }
  gl_FragDepth = cameraNear() / (t * dot(d, pc.g.fwd));
  // lakes mirror the land (upscale.comp)
  o = vec4(finish(col, P), mat == M_LAKE && top ? 0.945 : 1.0);
}
