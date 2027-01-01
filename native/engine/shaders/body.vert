#version 460
#extension GL_GOOGLE_include_directive : require
// The loose bodies. Nothing here reads a stored mesh. Balls, rocks and clumps are a cube of squares blown up onto the shape by
// its gauge (bodies.glsl); made things are walked over surface by surface (things.glsl); logs are grown (tree.glsl). body.comp
// decides which bodies are seen and with how many corners, and tells this shader by where gl_VertexIndex starts. One instance is
// one body, at its image nearest to the camera.
#include "common.glsl"
#include "bodies.glsl"
#include "things.glsl"
#include "tree.glsl"
#include "palm.glsl"
#include "icecrack.glsl"
layout(location = 0) out vec3 vX;  // the place on the body, in half sizes
layout(location = 1) out vec3 vP;  // the same in the world
layout(location = 2) out flat int vI;  // which body
layout(location = 3) out vec3 vN;  // normal in the body's own frame
// a made thing: its part and a number that goes with it. A bin: 2 and how wet, for what is in it. A log: round and along
layout(location = 4) out vec2 vT;
// 0 the plain shape, 1 a made thing, 2 sand on the shovel, 3 a rock, 4 a clump, 5 what is in a bucket or cup, 6 a log
layout(location = 5) out flat int vM;

void project() {
  vec3 v = vP - pc.g.cam;
  gl_Position = shifted(vec4(dot(v, pc.g.right) * pc.g.fx, -dot(v, pc.g.up) * pc.g.fy, cameraNear(), dot(v, pc.g.fwd)));
}

// corner n of a cube with K x K squares on each face, as a direction. The angles between them are even
vec3 cubeCorner(int n, int K) {
  int face = n / (K * K * 6), q = n % (K * K * 6) / 6;
  vec2 g = tan(((vec2(q % K, q / K) + cornerOf(n % 6)) / float(K) * 2.0 - 1.0) * PI / 4.0);
  vec3 d = face < 2 ? vec3(1, g) : face < 4 ? vec3(g.y, 1, g.x) : vec3(g, 1);
  return normalize((face & 1) == 1 ? -d : d);
}

void sidewaysOf(vec3 d, out vec3 a, out vec3 z) {
  a = normalize(cross(d, abs(d.y) < 0.9 ? vec3(0, 1, 0) : vec3(1, 0, 0)));
  z = cross(d, a);
}

// ---- rocks
vec3 rockPoint(Body b, vec3 d, float size) {
  vec3 v = d / gauge(b, d).w * b.r;
  int sawn = slicesOf(b.id);
  if (sawn != 0) {  // no skin on a cut face
    float on = onSlice(b.id, sawn, v / b.r);
    return v + normalize(v) * crag(v + sliceFrom(b.id), pc.g.RK.d[b.id * 12].w, b.seed) * smoothstep(0.995, 0.93, on);
  }
  return v + normalize(v) * crag(v, size, b.seed);
}

// The corners of the net that come to lie near the edge of a cut are moved onto it: else the edge is a saw. K: how fine the net is
vec3 ontoEdge(Body b, vec3 d, int K) {
  int sawn = slicesOf(b.id);
  if (sawn == 0) return d;
  float cell = 0.85 * 1.5708 / float(K);
  for (int k = 0; k < 12; k++) {
    if ((sawn >> k & 1) == 0) continue;
    vec3 F = pc.g.RK.d[b.id * 12 + k].xyz, e = d;
    for (int i = 0; i < 4; i++) {
      // the uncut stone's own measure, as in gauge()
      float s = 1e-30;
      vec3 g = vec3(0.0);
      for (int j = 0; j < 12; j++) {
        if ((sawn >> j & 1) == 1) continue;
        vec3 n = pc.g.RK.d[b.id * 12 + j].xyz;
        float t = max(dot(e, n), 0.0), t2 = t * t, t7 = t2 * t2 * t2 * t;
        s += t7 * t;
        g += t7 * n;
      }
      float f = sqrt(sqrt(sqrt(s)));
      g *= f / s;
      for (int j = 0; j < 12; j++)  // or another cut lies further out here: then this one ends at that
        if ((sawn >> j & 1) == 1 && j != k) {
          vec3 n = pc.g.RK.d[b.id * 12 + j].xyz;
          float t = dot(e, n);
          if (t > f) {
            f = t;
            g = n;
          }
        }
      float off = dot(e, F) - f;
      vec3 G = F - g;
      if (i == 0 && (abs(off) > cell * length(G) || dot(e, F) <= 0.0)) break;
      e = normalize(e - G * (off / max(dot(G, G), 1e-6)));
      if (i == 3) return e;
    }
  }
  return d;
}

void rock(Body b, vec3 d, int K, vec4 shape) {
  vM = 3;
  vN = normalize(shape.xyz / b.r);
  if (iceBody(b.id)) return;
  float size = raised(b.r.x * b.r.y * b.r.z, 1.0 / 3.0);
  if (K >= 4) d = ontoEdge(b, d, K);
  vec3 v = rockPoint(b, d, size);
  vX = v / b.r;
  if (K < 4) return;
  float e = 0.8 / float(K);
  vec3 a, z;
  sidewaysOf(d, a, z);
  vec3 n = cross(rockPoint(b, normalize(d + e * z), size) - v, rockPoint(b, normalize(d + e * a), size) - v);
  vN = normalize(dot(n, d) < 0.0 ? -n : n);
}

// ---- clumps of earth and balls of water
vec3 clumpPoint(Body b, vec4 is, vec3 d, float mean) {
  // clods stand out from the surface by their own size, however far it is pulled
  float c = clod(d, d * b.r / mean, b.seed, is), w = neck(d.y, b.r.y / b.r.x, is, b.seed);
  if (is.w > 0.5) {
    vec3 v = d * c;
    v.xz *= w;
    return v * b.r;
  }
  vec3 v = d * b.r;
  v.xz *= w;
  return v + normalize(d / b.r) * (c - 1.0) * b.r.x * min(w, 1.2);
}

void clump(Body b, vec3 d, int more) {
  vec4 is = clumpOf(b.id);
  float mean = raised(b.r.x * b.r.y * b.r.z, 1.0 / 3.0);
  vM = 4;
  if (more >= 0) {  // a drop or a crumb that goes round it
    int m = more / 576;
    d = cubeCorner(more % 576, 4);
    vec4 o = moonOf(m, b.seed, is.w > 0.5, 1.0);
    float e = is.w > 0.5 ? 1.0 + 0.10 * sin(5.0 * pc.g.time + 3.0 * d.y + float(m)) : 0.65 + 0.7 * n3(d * 1.6 + float(m) * 7.0);
    vX = o.xyz + d * e * o.w * mean / b.r;
    vN = d;
    return;
  }
  const float e = 0.035;
  vec3 a, z, v = clumpPoint(b, is, d, mean);
  sidewaysOf(d, a, z);
  vec3 n = cross(clumpPoint(b, is, normalize(d + e * z), mean) - v, clumpPoint(b, is, normalize(d + e * a), mean) - v);
  vX = v / b.r;
  vN = normalize(dot(n, d / b.r) < 0.0 ? -n : n);
}

// ---- what lies on and in things
vec3 heap(vec2 g) {  // sand on the shovel's blade, in the shovel's frame
  vec2 q = g * 2.0 - 1.0;
  float s = max(0.0, (1.0 - q.x * q.x) * (1.0 - q.y * q.y));
  return vec3(-0.66 + 0.265 * q.x,
              -0.8 + 2.6 * pc.g.tool.y * raised(s, 0.6) * (0.82 + 0.30 * vnoise(g * 5.0) + 0.22 * vnoise(g * 17.0 + 3.0)),
              0.80 * q.y * (0.85 + 0.15 * q.x));
}

void bladeSand(Body b, int v) {
  int q = v / 6;
  vec2 g = (vec2(q % 24, q / 24) + cornerOf(v % 6)) / 24.0;
  const vec2 e = vec2(0.03, 0.0);
  vX = heap(g);
  vT = g;
  vM = 2;
  vN = normalize(cross((heap(g + e.yx) - heap(g - e.yx)) * b.r, (heap(g + e.xy) - heap(g - e.xy)) * b.r));
}

void binContents(Body b, int v) {
  // water or earth in a bucket or cup: a disc that stays level while the bucket tilts
  vec4 f = pc.g.RK.d[b.id * 12 + 1];
  if (f.x < 0.004) return;
  int q = v / 6;
  vec2 c = cornerOf(v % 6);
  vec3 up = vec3(0, 1, 0) * rot(b.q);
  float wet = pc.g.RK.d[b.id * 12].w, rho = (float(q / 48) + c.y) / 8.0, an = (float(q % 48) + c.x) / 48.0 * 2.0 * PI,
        level = 0.06 + 0.94 * min(f.x, 1.0), wide = binDrawn(b.type, level) * 0.985, solid = smoothstep(0.75, 0.35, wet);
  vec2 d = vec2(cos(an), sin(an)) * rho * wide,
       tilt = up.y > 0.1 ? -up.xz / up.y * b.r.x / b.r.y * mix(1.0, 0.55, solid) : vec2(0.0);
  float y = 2.0 * level - 1.0 + dot(tilt, d) +
            solid * (0.13 * (1.0 - rho * rho) * min(1.0, f.x * 4.0) + 0.05 * (vnoise(d * 7.0 + float(b.id)) - 0.5)) +
            (1.0 - solid) * 0.012 * sin(9.0 * d.x + 7.0 * pc.g.time) * min(1.0, length(b.v) * 2.0);
  y = clamp(y, -0.93, 1.16);
  if (y < 0.98) d *= min(1.0, binDrawn(b.type, clamp(y * 0.5 + 0.5, 0.0, 1.0)) / wide * 0.995);
  vX = vec3(d.x, y, d.y);
  vN = normalize(vec3(-tilt.x, 1.0, -tilt.y) + solid * vec3(d.x, 0.0, d.y) * 0.22);
  vT = vec2(2.0, wet);
  vM = 5;
}

void thing(Body b, int v, bool near) {
  int own = thingCorners(b, near);
  if (v >= own) {
    if (b.type == SHOVEL) bladeSand(b, v - own);
    else binContents(b, v - own);
    return;
  }
  Corner c = thingCorner(b, v, near);
  vX = c.x;
  vN = c.n;
  vT = c.t;
  vM = 1;
}

// ---- sand heaped on rocks and crates lifts their upper side
vec4 onTop(vec2 p) {
  vec2 q = p / DX - 0.5;
  ivec2 i = ivec2(floor(q));
  vec2 t = q - vec2(i);
  V4 b = pc.g.TP[0];
  return mix(mix(b.d[idx(i)], b.d[idx(i + ivec2(1, 0))], t.x), mix(b.d[idx(i + ivec2(0, 1))], b.d[idx(i + ivec2(1, 1))], t.x),
             t.y);
}

void raiseBySand(Body b, float middle) {
  float up = b.type == ROCK ? (rot(b.q) * vN).y : vP.y > middle ? 1.0 : 0.0, top, bottom;
  vec4 t = onTop(vP.xz);
  if (t.x <= 0.0) return;
  if (bodyAt(idx(ivec2(floor(vP.xz / DX))), top, bottom) == b.id || up > 0.5) vP.y += min(t.x, 0.6) * smoothstep(0.0, 0.5, up);
}

// a piece of a palm's trunk: the same skin as on the standing palm (palm.glsl), and two ends. vM 6; vN is longer where the wood
// is bare
void log_(Body b, int id) {
  vec4 k0 = pc.g.RK.d[id * 12], cut = pc.g.RK.d[id * 12 + 4];
  Palm p = palmFrom(pc.g.RK.d[id * 12 + 1]);
  vec3 mid, x, n;
  float hl, bare = 0.0;
  vec4 q0 = logRest(p, k0.y, k0.z, false, mid, hl), Q = qmul(b.q, qinv(q0));
  int v = gl_VertexIndex - 7000000;
  bool close = v < 500000;
  if (!close) v -= 500000;
  vM = 6;
  logCorner(p, k0.yz, cut.xyz, v, close, id, x, n, vT, bare);
  vX = qrot(qinv(q0), x - mid) / b.r;
  vN = qrot(qinv(q0), n) * (1.0 + bare);
  vP = drawPosition(b) + qrot(Q, x - mid);
  project();
}

void main() {
  Body b = getBody(pc.g.B[pc.b], gl_InstanceIndex);
  vI = b.id;
  vX = vP = vN = vec3(0.0);
  vT = vec2(0.0);
  vM = 0;
  gl_Position = vec4(0, 0, 0, 1);
  if (b.type == 0) return;
  if (b.type == LOG) {
    log_(b, b.id);
    return;
  }
  vec3 middle = drawPosition(b);
  if (gl_VertexIndex >= THING_CORNERS) {
    bool near = gl_VertexIndex < THING_CORNERS_FAR;
    thing(b, gl_VertexIndex - (near ? THING_CORNERS : THING_CORNERS_FAR), near);
    if (vM == 0) return;
  } else {
    int K = gl_VertexIndex / 100000, n = gl_VertexIndex % 100000, more = n - K * K * 36;
    vec3 d = cubeCorner(n % (K * K * 36), K);
    vec4 shape = gauge(b, d);
    vX = d / shape.w;
    if (b.type == ROCK) rock(b, d, K, shape);
    else if (b.type == CLUMP) clump(b, d, more);
  }
  // a stretched one hangs through
  vP = middle + rot(b.q) * (vX * b.r);
  if (b.type == CLUMP) vP += pc.g.RK.d[b.id * 12 + 2].xyz * (1.0 - vX.y * vX.y);
  if (isShelf(b.type) && b.id < NB && inWin(vP.xz)) raiseBySand(b, middle.y);
  project();
}
