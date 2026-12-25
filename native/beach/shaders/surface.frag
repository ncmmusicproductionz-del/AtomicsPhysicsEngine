#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
// Sand and water are one surface. Where there is water, the pixel bends its own ray down to the sand and shades that,
// so refraction, depth colour and the shoreline need no extra passes and the water's edge has no seam.
//
// Every long function is asked for in one place only: the card pastes a function in wherever it is called, and this shader was
// two million instructions long when it asked wherever it wanted to know something. So the land is asked for in landFor, and the
// ground is lit in one loop: once for a pixel of dry land or of water, twice at the edge between them.
#define LAND(p)  // asked for once, in landFor
#include "shade.glsl"
// vR: the same from the camera, exact enough to take differences of
layout(location = 0) in vec2 vP;
layout(location = 1) in vec2 vR;
layout(location = 0) out vec4 o;
#include "planetfar.glsl"
#include "bodybelow.glsl"

// what a ray leaving the water meets within a few metres: a body or the beach. Alpha: hit
vec4 sceneAlong(vec3 P, vec3 R) {
  float t = 0.15, j = hash3(speckle(gl_FragCoord.xy), 21).x;
  for (int i = 0; i < 6; i++) {
    float tt = t * (1.0 + 0.6 * j);
    vec3 q = P + R * tt;
    if (!inWin(q.xz)) break;
    if (portalAt(q.xz)) continue;  // a tunnel mouth: no heightfield floor for this ray
    int c = idx(ivec2(floor(q.xz / DX)));
    if (pc.g.MT.d[c] != 0u) {  // plain colour only: ripples break the reflection up anyway
      float top, bottom, k;
      vec3 x;
      int id = bodyAt(c, top, bottom);
      Body b = getBody(pc.g.B[pc.b], id);
      if (q.y < top + 0.2 * tt && rayDrawnBody(b, P, R, k, x)) {
        vec3 N = normalize(rot(b.q) * (gauge(b, x).xyz / b.r));
        return vec4((b.type == ROCK     ? vec3(0.13, 0.12, 0.11)
                     : b.type == BALL   ? vec3(0.7, 0.45, 0.4)
                     : b.type == CLUMP  ? flatColour(clumpOf(id).xyz)
                     : b.type == BUCKET ? vec3(0.34, 0.35, 0.36)
                     : b.type == CUP    ? vec3(0.62, 0.64, 0.62)
                     : b.type == CAN    ? vec3(0.42, 0.47, 0.52)
                     : b.type == SHOVEL ? (x.x < 0.0 ? vec3(0.07, 0.11, 0.07) : vec3(0.33, 0.21, 0.11))
                                        : vec3(0.3, 0.2, 0.11)) /
                        PI * (sunlight() * max(dot(N, pc.g.sun), 0.0) + ambient() * 0.7),
                    1.0);
      }
    }
    vec4 s = pc.g.DS.d[c];
    if (q.y < s.x)
      return vec4(flatColour(pc.g.M[pc.s].d[c].xyz) * (1.0 - 0.45 * s.w) / PI * mix(1.0, treeShade(q), 0.8) *
                      (sunlight() * max(dot(normalize(vec3(-s.y, 1, -s.z)), pc.g.sun), 0.0) + ambient()),
                  1.0);
    t *= 1.8;
  }
  return vec4(0.0);
}

// a body in the way of a ray going down through the water, before t
bool bodyInWay(vec3 P, vec3 T, float t, out Body b, out int id, out float k, out vec3 x) {
  if (!inWin(P.xz)) return false;
  for (int i = 0; i <= 2; i++) {
    vec3 q = P + T * t * float(i) / 2.0;
    int c = idx(ivec2(floor(q.xz / DX)));
    if (pc.g.MT.d[c] == 0u) continue;
    float top, bottom;
    id = bodyAt(c, top, bottom);
    b = getBody(pc.g.B[pc.b], id);
    if (rayDrawnBody(b, P, T, k, x) && k < t) return true;
  }
  return false;
}

// one layer of foam bubbles: at most one half sphere per cell. n: slope, sh: shadow they throw, m: covered by a bubble
// age: each bubble grows in and pops again at its own moment while the drift frame it lives in is young or old
// how far the water has sheared the pattern: 0 none, 1 hide the bubbles
float smear;

void bubbles(vec2 q, float age, float ang, float cell, float share, float rLo, float rHi, inout vec2 n, inout float sh,
             inout float m) {
  // smaller than a pixel
  float k = clamp(2.0 - 3.2 * px / (cell * rHi * 2.0), 0.0, 1.0) * (1.0 - smear);
  if (k <= 0.0) return;
  float ca = cos(ang), sa = sin(ang);
  mat2 R = mat2(ca, sa, -sa, ca);
  vec2 g = R * q / cell;
  ivec2 i = ivec2(floor(g));
  vec3 h = hash3(i, int(ang * 977.0)), h2 = hash3(i, int(ang * 1471.0));
  if (h2.x > share) return;
  float live = smoothstep(0.0, 0.12, age - 0.35 * h2.y);
  if (live <= 0.0) return;
  float r = mix(rLo, rHi, h.z * h.z) * live;
  vec2 d = (g - vec2(i) - mix(vec2(r), vec2(1.0 - r), h.xy)) / r;
  float l = dot(d, d);
  if (l < 1.0) {
    n = mix(n, transpose(R) * d * 1.5, k);
    m = max(m, k);
  } else sh = max(sh, k * 0.5 * smoothstep(1.15, 0.6, length(d + R * pc.g.sun.xz * 0.75)));
}

float wetSand(vec2 p) {
  vec3 m = madeOf(p);
  return smoothstep(0.3, 0.0, m.y + m.z);
}

// The land at p, once for everything that follows, and the ground (s) and the water (w) there. Inside the window their heights
// are simulated, and the land only says what grows there: a table knows that (landstore.glsl). The formula itself is needed at
// the edge, near the sea, and for rock and ice
void landFor(vec2 p, float farK, out vec4 s, out vec4 w) {
  bool in_ = inWin(p);
  s = vec4(0.0);
  if (in_) s = sandAt(p);
  bool edge = !in_ || edgeOf(p) < (s.x < SEA() + 1.0 ? SEAM : 2.0);
  float up = s.x - PL.sea;
  bool cold = PL.clime.w >= 0.2 && up < 5.0, all_ = edge || farK > 0.0 || LUNA || cold, ask = all_ || up > 2.4;
  eFine = all_;
  eClime = PL.clime;  // near enough, where the land is not asked for
  [[dont_unroll]] for (int k = 0; k < 2; k++) {
    if (ask) earthHere(p);
    if (k > 0) break;
    if (!in_) s = sandAt(p);
    w = waterAt(p, s.x);
    if (!ask) break;
    if (LUNA && farK <= 0.0) footG = max(px, 26.0);  // the moon's colours are broader than its shape
    else if (!eFine && length(chartSlope(eHere.mg)) >= 0.29) eFine = true;
    else break;
    eAt = vec2(1e9);
  }
}

// the ground near a place whose land is known: outside the window it goes on as a slope
vec4 groundNear(vec2 p, vec4 s, vec2 q) { return inWin(q) ? floorAt(q) : vec4(s.x + dot(s.yz, clamp(q - p, -3.0, 3.0)), s.yzw); }

// The end q of a way through the water that begins at p. If p is in the window so is this: only there is the land known without
// asking the formula, and nobody has asked it for a place just outside
vec2 wayEnd(vec2 p, vec2 q) {
  const float e = 2.0 * DX;
  return inWinBy(p, e, e) ? clamp(q, winLo() + e, winLo() + vec2(LEN, LENZ) - e) : inWin(p) ? p : q;
}

// is x above 0 (it is never below) at any of the four pixels that are shaded together? They all get the same answer, so what
// depends on it may still take differences between them
bool anyOfFour(float x) {
  x += abs(dFdxFine(x));
  return x + abs(dFdyFine(x)) > 0.0;
}

// The ground and the water on it near enough to see what they are made of. s, w: from landFor; ax, ay: how vR changes over the
// pixel; at: the place that is seen
vec4 nearLand(vec2 p, vec4 s, vec4 w, vec2 ax, vec2 ay, out vec3 at) {
  float h = w.x;
  vec3 P = placeAt(p, s.x + h), V = normalize(pc.g.cam - P), S = pc.g.sun;
  float dist = length(pc.g.cam - P);
  cloudy = cloudLight(P);
#ifdef PACK
  packDeep = 0.0;
#endif
  // under water: the sea floor, drawn on its own, or the surface from below, in which the whole sky is squeezed into a disc
  // overhead with a mirror of the floor outside it
  if (isUnder() && (pc.k == 1u || h > 0.02)) {
    bool below = pc.k != 1u;
    vec2 rg = vec2(0.0), q = p;
    vec3 N = vec3(0, 1, 0), T = N, R = -V;
    vec4 b = vec4(s.xyz, h > 0.001 ? 1.0 : s.w);
    float t = 0.0;
    if (below) {
      vec3 H;
      ripples(p, smoothstep(0.01, 0.15, h), rg, H);
      N = normalize(vec3(w.y + rg.x * 0.6, -1.0, w.z + rg.y * 0.6));
      T = refract(-V, N, 1.333);
      R = reflect(-V, N);
      R.y = min(R.y, -0.02);
      t = min(h / -R.y, 6.0);
      q = wayEnd(p, p + R.xz * t);
      b = vec4(groundNear(p, s, q).xyz, 1.0);
      px = max(px * 2.0, 0.07);  // a wavy mirror: the fine detail in it would only flicker
    } else lookAt(p, s, V);
    vec3 col = sandLit(q, b, h, -R);
    at = vec3(p.x, s.x, p.y);
    if (!below) return vec4(col, 1.0);
    at = P;
    float c = dot(T, T) > 0.0 ? max(dot(-T, N), 0.0) : 0.0, F = dot(T, T) > 0.0 ? 0.02 + 0.98 * raised(1.0 - c, 5.0) : 1.0;
    col = col * exp(-(ABSORB + 0.1) * t) +
          vec3(0.020, 0.105, 0.125) * (sunlight() * max(S.y, 0.05) * 0.30 + ambient() * 0.45) * (1.0 - exp(-0.3 * t));
    if (F < 1.0) {
      T.y = abs(T.y);
      col = mix(skyR(T) + sunlight() * smoothstep(0.995, 0.9995, dot(T, S)) * 4.0, col, F);
    }
    float foam = inWin(p) ? smoothstep(0.2, 0.8, bil(pc.g.F[pc.f], p).x) : 0.0;
    return vec4(mix(col, sunlight() * 0.12 + ambient() * 0.2, foam * 0.7), 1.0);
  }

  // the water's edge: a rounded front on a wavy line just before the depth reaches zero. rs: metres in from that line
  // where it ends, the water's depth jumps from a film to nothing between two cells, which would draw the cells as steps: take
  // the edge from a depth smoothed over them
  float hs = h;
  vec2 dhs = w.yz - s.yz;
  if (h < 0.03 && s.w > 0.2 && inWin(p) && (edgeOf(p) > 1.6)) {
    const float e = 0.9 * DX;
    float a = bil(pc.g.DW, p + vec2(-e, -e)).x, b = bil(pc.g.DW, p + vec2(e, -e)).x, c = bil(pc.g.DW, p + vec2(-e, e)).x,
          d = bil(pc.g.DW, p + vec2(e, e)).x;
    hs = 0.25 * (a + b + c + d);
    if (hs > 0.0) dhs = vec2(b + d - a - c, c + d - a - b) / (4.0 * e);
  }
  // dry land all round: nothing of the water is asked for
  bool water = anyOfFour(max(h, hs));
  float near = smoothstep(40.0, 20.0, dist), rs = -1.0;
  vec2 dh = dhs;
  float gl = max(length(dh), 0.015);
  if (water) rs = (hs - 0.0015 - near * (0.005 * vnoise(p * 1.9 + 11.0) + 0.0015 * vnoise(p * 9.0))) / gl;
  float soft = clamp(fwidth(rs) * 0.7, 0.7 * px, 4.0 * pxLong), inside = hs > 0.0 ? smoothstep(-soft, soft, rs) : 0.0;
  vec2 outw = -dh / gl;
  // q, q2: position in the water's two drifting frames
  vec4 fm = vec4(0.0);
  vec2 q = p, q2 = p, age = driftAge(pc.t);
  if (water) {
    fm = inWin(p) ? bil(pc.g.F[pc.f], p) : vec4(seaHere(p).foam, 0.0, 0.0, 0.0);
    q2 = q = p - fm.yz;
    if (inWin(p)) {
      vec2 u = p / DX - 0.5;
      ivec2 i = ivec2(floor(u));
      vec2 t = u - vec2(i);
      V4 b = pc.g.F[pc.f];
      const int O = NX * NZ;
      q2 = p + 37.0 -
           mix(mix(b.d[O + idx(i)].xy, b.d[O + idx(i + ivec2(1, 0))].xy, t.x),
               mix(b.d[O + idx(i + ivec2(0, 1))].xy, b.d[O + idx(i + ivec2(1, 1))].xy, t.x), t.y);
    }
  }
  vec2 qx = dFdx(q), qy = dFdy(q), q2x = dFdx(q2), q2y = dFdy(q2);
  // where there is water: its surface, and the place on the sand that shows through it
  vec2 rg = vec2(0.0), sl = vec2(0.0), pb = p;
  vec3 N = vec3(0, 1, 0), T = -V;
  vec4 sb = s;
  float lip = 0.0, nv = 1.0, rough = 0.0, F = 0.0, t = h;
  if (inside > 0.0) {
    vec3 H;
    ripples(p, smoothstep(0.01, 0.15, h) * (0.7 + 0.5 * vnoise(p * 0.12 + pc.g.time * 0.05)), rg, H);
    chop(p, h, rg);
    lip = near * clamp(1.0 - rs / 0.03, 0.0, 1.0);
    sl = w.yz * mix(1.0, 0.5, smoothstep(25.0, 120.0, dist)) + rg + outw * lip * lip * 1.5;
    N = normalize(vec3(-sl.x, 1.0, -sl.y));
    nv = dot(N, V);
    if (nv < 0.02) {
      N = normalize(N + V * (0.04 - nv));
      nv = max(dot(N, V), 0.01);
    }
    rough = clamp(px * 0.9, 0.0, 0.35);
    F = 0.02 + 0.98 * raised(1.0 - nv, 5.0) / (1.0 + 5.0 * rough);
    // refraction: follow the bent view ray to the sand (a few fixed-point steps on the height field)
    T = refract(-V, N, 1.0 / 1.333);
    [[dont_unroll]] for (int i = 0; i < (inWin(p) ? 3 : 1); i++) {
      t = clamp((P.y - sb.x) / max(-T.y, 0.15), 0.0, 8.0);
      pb = wayEnd(p, p + T.xz * t);
      sb = groundNear(p, s, pb);
    }
  }
  Body bd;
  int id;
  float k;
  vec3 x;
  bool hit = inside > 0.0 && h > 0.02 && bodyInWay(P, T, t, bd, id, k, x);
  if (hit) t = k;
  sb.w = 1.0;

  // the ground: the dry one, and the one under the water. What is fine about it is asked for once and serves both
  bool sunk = inside >= 1.0;
  oneGround = sunk || inside <= 0.0 || hit;
  lookAt(sunk ? pb : p, sunk ? sb : s, V);
  vec3 dryCol = vec3(0.0), wetCol = vec3(0.0);
  int last = inside > 0.0 && !hit ? 1 : 0;
  [[dont_unroll]] for (int i = sunk ? 1 : 0; i <= last; i++) {
    vec3 c = sandLit(i == 0 ? p : pb, i == 0 ? vec4(s.xyz, h > 0.0005 ? 1.0 : s.w) : sb, i == 0 ? 0.0 : max(P.y - sb.x, 0.0), V);
    if (i == 0) dryCol = c;
    else wetCol = c;
  }
  dryCol *= 1.0 - 0.55 * near * exp(min(rs, 0.0) / 0.015) * step(0.0002, h);
  vec3 col = dryCol;

  if (inside > 0.0) {
    // silt: sand stirred up by fast shallow water
    vec3 sunC = sunlight(), amb = ambient();
    float silt = smoothstep(0.5, 2.0, w.w) * smoothstep(0.7, 0.05, h);
    vec3 scat = vec3(0.008, 0.044, 0.060) * (sunC * max(S.y, 0.0) * 0.30 + amb * 0.45) +
                vec3(0.10, 0.075, 0.045) * silt * (sunC * max(S.y, 0.0) + amb) * 0.35;
    vec3 under = (hit ? bodyBelow(bd, id, x, P + T * k, max(-T.y * k, 0.001)) : wetCol) *
                     exp(-vec3(0.46, 0.105, 0.075) * t - silt * t * 3.0) +
                 scat * (1.0 - exp(-(1.1 + silt * 4.0) * t));
#ifdef PACK
    under = hit ? bodyBelow(bd, id, x, P + T * k, 0.0) : wetCol;
    F = 0.0;
    float packFoam = 0.0;
#endif
    // light through thin crests
    under += vec3(0.03, 0.17, 0.16) * sunC * 0.06 * raised(max(dot(-V, normalize(vec3(S.x, 0.15, S.z))), 0.0), 3.0) *
             smoothstep(0.05, 0.35, s.x + h - SEA()) * smoothstep(0.15, 0.5, length(w.yz) + 0.2);
    // the face of a breaker: light that has come through it, not the sand behind
    float steep = smoothstep(0.45, 1.4, length(w.yz)) * smoothstep(0.03, 0.12, h);
#ifdef PACK
    steep = 0.0;
#endif
    under = mix(under, vec3(0.030, 0.190, 0.165) * (sunC * (0.09 + 0.10 * max(dot(-V, S), 0.0)) + amb * 0.40), 0.65 * steep);
    vec3 R = reflect(-V, N);
    R.y = abs(R.y);
    float gloss = mix(900.0, 40.0, sqrt(rough / 0.35));
    R.y = mix(R.y, max(R.y, 0.35), steep);
    vec3 mirror = skyR(R);
    if (F > 0.06 && dist < 25.0 && R.y < 0.6) {
      vec4 m = sceneAlong(P, R);
      mirror = mix(mirror, m.rgb, m.a);
    }
    col = mix(under, mirror + sunC * raised(max(dot(normalize(S + V), N), 0.0), gloss) * gloss * 0.011, F);

    if (PL.falls.x > 0 && length(s.yz) > 0.7) {
      vec3 dl = stepAt(p);
      int fi;
      vec2 uv;
      if (fallHere(dl, fi, uv)) {
        // water that falls: white threads that run down, thinner towards the sides
        float q = smoothstep(0.7, 2.2, length(s.yz)) * smoothstep(0.004, 0.05, h) *
                  smoothstep(0.5, 0.0, abs(fallBend(uv.x, uv.y)) - 1.3 - 0.16 * max(uv.x, 0.0)),
              y = P.y - PL.sea, t = pc.g.time;
        float a = vnoise(vec2(uv.y * 7.0 + 0.4 * sin(y), y * 0.9 + t * 4.2)), b2 = vnoise(vec2(uv.y * 23.0, y * 2.6 + t * 6.5)),
              c2 = vnoise(vec2(uv.y * 61.0, y * 6.0 + t * 9.0)) * clamp(1.6 - px * 60.0, 0.0, 1.0);
        float white = q * smoothstep(0.18, 0.62, 0.45 * a + 0.40 * b2 + 0.25 * c2 + 0.22 * smoothstep(0.02, 0.12, h));
        col = mix(col,
                  vec3(0.86, 0.90, 0.93) / PI *
                      (sunC * (0.30 + 0.45 * max(dot(normalize(vec3(-s.y, 1.0, -s.z)), S), 0.0)) * treeShade(P) + amb * 0.85) *
                      (0.75 + 0.35 * b2),
                  white);
      }
    }
    // foam: torn sheets, solid towards the front, made of lit bubbles
    float w1 = age.x / (age.x + age.y), front = near * exp(-max(rs, 0.0) / 0.25) * smoothstep(0.02, 0.25, fm.x), tiny = 0.0,
          foam = 0.0, much = fm.x * 1.05 + 0.5 * front;
    // tears take foam away. The finest of them do too and the grit adds at most 0.15: no need for either where none can be left
    much -= mix(vnoise(q2 * 1.3) * 0.45 + vnoise(q2 * 3.3 + 5.0) * 0.3, vnoise(q * 1.3) * 0.45 + vnoise(q * 3.3 + 5.0) * 0.3, w1);
    if (much > -0.28) {
      tiny = mix(vnoise(q2 * 9.0), vnoise(q * 9.0), w1);
      float see = clamp(2.0 - px * 250.0, 0.0, 1.0), grit = see > 0.0 ? (vnoise(q * 110.0) - 0.5) * see : 0.0;
      foam = smoothstep(-0.13, 0.2, much - tiny * 0.25 + grit * 0.3) * mix(0.45, 1.0, smoothstep(0.1, 0.8, fm.x + front));
    }
    if (foam > 0.01) {
      vec2 n = vec2(0.0);
      float sh = 0.0, m = 0.0;
      mat2 Jp = inverse(mat2(ax, ay)), J1 = mat2(qx, qy) * Jp, J2 = mat2(q2x, q2y) * Jp;
      const mat2 I = mat2(1.0);
      float s1 = smoothstep(0.5, 1.2, length(J1[0] - I[0]) + length(J1[1] - I[1])),
            s2 = smoothstep(0.5, 1.2, length(J2[0] - I[0]) + length(J2[1] - I[1]));
      smear = s1;
      bubbles(q, age.x, 0.3, 0.009, 1.0, 0.25, 0.48, n, sh, m);
      bubbles(q, age.x, 1.4, 0.030, 0.7, 0.14, 0.34, n, sh, m);
      bubbles(q, age.x, 2.7, 0.150, 0.6, 0.06, 0.13, n, sh, m);
      smear = s2;
      bubbles(q2, age.y, 0.9, 0.014, 0.8, 0.18, 0.42, n, sh, m);
      bubbles(q2, age.y, 2.0, 0.070, 0.6, 0.09, 0.21, n, sh, m);
      vec3 Nf = normalize(vec3(-w.y, 1.0, -w.z) + vec3(n.x, 0, n.y) + vec3(outw.x, 0, outw.y) * lip * lip * 2.2);
      float gap = 1.0 - 0.28 * (1.0 - m) * clamp(2.0 - px * 300.0, 0.0, 1.0),
            lump = 0.8 + 0.4 * (vnoise(p * 2.3 + 3.0) * 0.6 + tiny * 0.4);
      vec3 fc = vec3(0.82, 0.83, 0.84) / PI * gap * lump *
                (sunC * max((dot(Nf, S) + 0.35) / 1.35, 0.0) * (1.0 - sh) + amb * (0.45 + 0.55 * Nf.y) * (1.0 - 0.4 * sh));
      fc += vec3(0.80, 0.83, 0.82) / PI * steep * gap * (sunC * 0.26 + amb * 0.22);
      col = mix(col, fc, foam * 0.94);
#ifdef PACK
      packFoam = foam;
#endif
    }
#ifdef PACK  // foam lies on the water: there the pack's water is thin
    packDeep = inside > 0.5 ? max(t * (1.0 - 0.97 * packFoam), 0.004) : 0.0;
#endif
    col = mix(dryCol, col, inside);
  }
  at = P;
  // how wet the sand is, for what it mirrors (upscale.comp)
  return vec4(col, inside > 0.5     ? 0.8
                   : iceClear > 0.0 ? 1.0 - 0.07 * iceClear
                   : s.w <= 0.80 || length(s.yz) >= 0.25
                       ? 1.0
                       : 1.0 - 0.07 * smoothstep(0.80, 1.0, s.w) * smoothstep(0.25, 0.05, length(s.yz)) * wetSand(p));
}

void main() {
  vec2 p = vP, ax = dFdx(vR), ay = dFdy(vR);
#ifndef PACK
  if (portalAt(p)) discard;  // a tunnel mouth: the heightfield does not cover the entrance
#endif
  px = max(sqrt(abs(ax.x * ay.y - ax.y * ay.x)), 0.35 * max(length(ax), length(ay)));
  pxLong = max(length(ax), length(ay));
  px *= pc.g.jit.z;
  pxLong *= pc.g.jit.z;
  footG = max(px, DX);
  // from high up too: grains and pebbles are smaller than a pixel there
  float farK = smoothstep(100.0, 190.0, length(vR) / pc.g.opt[4].x);
  if (!inWin(p)) farK = max(farK, smoothstep(0.07, 0.13, px / pc.g.opt[4].x));
  if (isUnder()) farK = 0.0;
  vec4 s, w;
  landFor(p, farK, s, w);

  // the view from afar, while the formulas still hold the land and the sea at p
  vec3 farCol = vec3(0.0), farAt;
  float farIce = -1.0;
  if (farK > 0.0) {
    float cold = coldUp;
    iceClear = -1.0;
    farCol = planetFar(p, farAt);
    farIce = iceClear;
    iceClear = 0.0;
    coldUp = cold;
  }
  if (farK >= 1.0) o = vec4(farCol, 1.0);
  else {
    o = nearLand(p, s, w, ax, ay, farAt);
    if (farK > 0.0) o.rgb = mix(o.rgb, farCol, farK);
    if (farIce >= 0.0 && o.a > 0.9) o.a = farIce > 0.0 ? 1.0 - 0.07 * farIce : 1.0;
  }
  o.rgb = finish(o.rgb, farAt);
}
