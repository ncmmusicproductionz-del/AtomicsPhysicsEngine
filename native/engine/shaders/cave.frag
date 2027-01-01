#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
// The cave, in one pass over the picture: a ray walks through the box of distances cave.h fills, near the rock the box is read
// smoothly and roughened with noise, and what the rock is made of decides how it looks. Light is the daylight from the way in,
// the torches, and next to nothing else. The pool is a flat sheet with one mirrored ray.
#include "view.glsl"
layout(location = 0) in vec3 vD;
layout(location = 0) out vec4 o;

const ivec3 CN = ivec3(192, 96, 192);
const float CC = 0.25;
const vec3 CSIZE = vec3(48.0, 24.0, 48.0);

float headF(int i) { return uintBitsToFloat(pc.g.CAVE.d[i]); }

// noise from the table made once (see common.glsl)
float cn(vec3 p) {
  ivec3 i = ivec3(floor(p));
  vec3 f = p - vec3(i);
  f = f * f * (3.0 - 2.0 * f);
  uvec2 e = Pairs(pc.g.TSH).d[NOISE_AT + noiseCell(i)];
  vec4 q = mix(unpackUnorm4x8(e.x), unpackUnorm4x8(e.y), f.z);
  vec2 r = mix(q.xy, q.zw, f.y);
  return mix(r.x, r.y, f.x);
}

// ---- the box

int cellAt(ivec3 c) { return c.x + CN.x * (c.z + CN.z * c.y); }

// cell i and the one after it along x, as stored
uvec2 two(int i) {
  int shift = (i & 1) << 4;
  uint a = pc.g.CAVE.d[16 + (i >> 1)], b = pc.g.CAVE.d[16 + ((i + 1) >> 1)];
  return uvec2(a >> shift, b >> (16 - shift)) & 0xffffu;
}

float metres(uint h) { return (float(h & 255u) - 128.0) / 127.0; }

// trilinear: the walk through open air, shadows and contact shade
float vol(vec3 p) {
  vec3 q = clamp(p / CC - 0.5, vec3(0.0), vec3(CN) - 1.001);
  ivec3 i = ivec3(q);
  vec3 f = q - vec3(i);
  int at = cellAt(i);
  uvec2 a = two(at), b = two(at + CN.x * CN.z), c = two(at + CN.x), d = two(at + CN.x * CN.z + CN.x);
  return mix(mix(mix(metres(a.x), metres(a.y), f.x), mix(metres(b.x), metres(b.y), f.x), f.y),
             mix(mix(metres(c.x), metres(c.y), f.x), mix(metres(d.x), metres(d.y), f.x), f.y), f.z);
}

// quadratic B-spline over 3 x 3 x 3 cells: smooth in value and slope, so no cell can be seen. xyz: which way the air is
vec4 spline(vec3 p) {
  vec3 q = clamp(p / CC - 0.5, vec3(1.0), vec3(CN) - 2.001);
  ivec3 i = ivec3(floor(q + 0.5));
  vec3 f = q - vec3(i);
  vec3 w0 = 0.5 * square(0.5 - f), w1 = 0.75 - f * f, w2 = 0.5 * square(0.5 + f);
  vec3 g0 = f - 0.5, g1 = -2.0 * f, g2 = f + 0.5;
  float wy[3] = float[](w0.y, w1.y, w2.y), gy[3] = float[](g0.y, g1.y, g2.y);
  float wz[3] = float[](w0.z, w1.z, w2.z), gz[3] = float[](g0.z, g1.z, g2.z);
  vec4 sum = vec4(0.0);
  [[unroll]] for (int y = 0; y < 3; y++)
    [[unroll]] for (int z = 0; z < 3; z++) {
      int at = cellAt(i + ivec3(-1, y - 1, z - 1));
      uint a = pc.g.CAVE.d[16 + (at >> 1)], b = pc.g.CAVE.d[17 + (at >> 1)];
      vec3 v = (at & 1) == 0 ? vec3(metres(a), metres(a >> 16), metres(b)) : vec3(metres(a >> 16), metres(b), metres(b >> 16));
      float row = dot(v, vec3(w0.x, w1.x, w2.x)), dx = dot(v, vec3(g0.x, g1.x, g2.x));
      sum += vec4(dx * wy[y] * wz[z], row * gy[y] * wz[z], row * wy[y] * gz[z], row * wy[y] * wz[z]);
    }
  return vec4(sum.xyz / CC, sum.w);
}

// ---- the rock as it is seen

vec3 mouthAt, outDir;  // from the corner
float mouthR;
vec2 holeAt;  // the hole in the roof of the hall
const float SKYR = 1.7, SKYY = 16.0;  // how wide it is, and about where the roof of the hall is
vec3 holeDir;  // the way the light comes down through it

// how much of the light through the hole reaches p, by the way it comes
float down(vec3 p) {
  vec3 q = p + holeDir * (max(SKYY - p.y, 0.0) / holeDir.y);
  return smoothstep(SKYR * 1.35, SKYR * 0.55, length(q.xz - holeAt));
}

// roots that hang from the rock over the way in
float roots(vec3 p, float d) {
  vec3 m = p - mouthAt;
  float in_ = -dot(m, outDir), side = dot(m, vec3(outDir.z, 0.0, -outDir.x));
  if (in_ < 0.1 || in_ > 2.6 || abs(side) > 2.6 || m.y < -0.2) return d;
  vec2 q = vec2(side, in_) / 0.34;
  vec2 c = floor(q), h = vec2(cn(vec3(c * 7.31, 3.5)), cn(vec3(c * 5.17 + 40.0, 9.5)));
  // no step may carry the ray past the next place's root
  vec2 in2 = 0.5 - abs(q - c - 0.5);
  float border = min(in2.x, in2.y) * 0.34 + 0.11;  // (more than what counts as being at the rock)
  if (h.x < 0.45) return min(d, border);
  vec2 bend = vec2(cn(vec3(c * 3.0, p.y * 1.7)), cn(vec3(c * 3.0 + 17.0, p.y * 1.7))) - 0.5;
  float r = length((q - c - 0.5) * 0.34 - bend * 0.17) - (0.005 + 0.011 * h.y * h.y);
  if (r > 0.08) return min(d, min(max(r, 0.04), border));
  float len = 0.15 + 1.1 * square(h.y);
  if (vol(p + vec3(0.0, len, 0.0)) > 0.0) return min(d, border);
  return min(d, min(r * 0.8, border));
}

float rootMask = 0.0;

// 0: the ray is still in open air, reading the box trilinear and bare. Then field() reads it: 1 smooth and roughened (once, at the
// rock), 2 roughened, on a plane through that smooth reading (closing in, and for the normal)
int source = 0;
vec4 base = vec4(0.0);
vec3 baseAt = vec3(0.0);

// the bed a place lies in: the layers are thick here and thin there
float bedAt(vec3 p, float a) { return p.y * 2.9 + 2.6 * cn(vec3(p.x * 0.17, p.y * 0.2, p.z * 0.17)) + 0.16 * a + 0.30 * p.x; }

// how far the rock is, finely. xyz: the box's slope there
vec4 field(vec3 p, float t) {
  vec4 s;
  rootMask = 0.0;
  if (source == 1) {
    base = spline(p);
    baseAt = p;
    s = base;
  } else s = vec4(base.xyz, base.w + dot(base.xyz, p - baseAt));
  float d = s.w;
  float near_ = smoothstep(10.0, 5.0, t);
  if (near_ > 0.0) {
    float ground = smoothstep(0.55, 0.85, s.y / max(length(s.xyz), 1e-3));
    // lumps and hollows, sharp-edged where stone has broken
    float a = cn(p * 2.3), b = cn(p * 5.9 + 11.0);
    // three sets of planes, bent only slowly: where they cross they leave flat faces with sharp edges
    float wa = cn(p * 0.6 + 3.0);
    vec3 tri = abs(fract(vec3(dot(p, vec3(1.45, 0.40, 0.85)) + 0.6 * wa, dot(p, vec3(-0.70, 0.60, 1.40)) - 0.6 * wa,
                              dot(p, vec3(0.25, 1.85, -0.55)) + 0.4 * wa)) - 0.5) * 2.0 - 0.5;
    float lump = 0.085 * min(tri.x, min(tri.y, tri.z)) + 0.030 * max(tri.x, tri.y) + 0.026 * (b - 0.5);
    if (t < 5.0) lump += (0.012 * (cn(p * 13.0 + 5.0) - 0.5) + 0.008 * (cn(p * 31.0) - 0.5)) * smoothstep(5.0, 2.5, t);
    // beds: hard layers stand out as sharp-edged ledges, soft ones are worn back
    float bed = bedAt(p, a);
    float fr = fract(bed), hard = cn(vec3(floor(bed) * 7.31, 0.5, 0.5));
    lump += (0.085 * (0.5 - hard)) * smoothstep(0.0, 0.16, fr) * smoothstep(1.0, 0.80, fr) +
            0.034 * smoothstep(0.17, 0.0, min(fr, 1.0 - fr)) * smoothstep(0.48, 0.70, cn(p * vec3(1.4, 0.6, 1.4) + floor(bed + 0.5) * 9.0));
    // planes of fracture, across the beds
    float u = dot(p, vec3(1.15, 0.30, 0.65)) + 0.2 * a, v = dot(p, vec3(-0.45, 0.2, 1.0)) + 0.2 * a;
    float fu = abs(fract(u) - 0.5), fv = abs(fract(v) - 0.5);
    // the two sides of a break do not stand level
    lump += 0.035 * (smoothstep(0.0, 0.06, fu) - 0.5) * smoothstep(0.4, 0.6, b) + 0.006 * smoothstep(0.08, 0.0, fv);
    d += near_ * mix(lump, 0.028 * (cn(p * 6.0) - 0.5) + 0.012 * (cn(p * 17.0) - 0.5), ground);
  }
  float r = roots(p, d);
  rootMask = r < d ? 1.0 : 0.0;
  return vec4(s.xyz, r);
}

// ---- what it is made of

struct Mix {
  vec4 a, b;  // limestone, basalt, dirt, gravel; coal, iron, flint, crystal
  float moss, copper;
  vec4 marks;  // green stain, rust stain, grown flowstone, broken by the pickaxe
};

Mix matter(vec3 p) {
  vec3 q = clamp(p / CC - 0.5, vec3(0.0), vec3(CN) - 1.001);
  ivec3 i = ivec3(q);
  vec3 f = q - vec3(i);
  Mix m = Mix(vec4(0.0), vec4(0.0), 0.0, 0.0, vec4(0.0));
  int at = cellAt(i);
  [[unroll]] for (int k = 0; k < 4; k++) {
    int j = at + ((k & 1) != 0 ? CN.x * CN.z : 0) + ((k & 2) != 0 ? CN.x : 0);
    uvec2 v = two(j);
    float w = ((k & 1) != 0 ? f.y : 1.0 - f.y) * ((k & 2) != 0 ? f.z : 1.0 - f.z);
    [[unroll]] for (int n = 0; n < 2; n++) {
      uint h = (n == 0 ? v.x : v.y) >> 8;
      int id = int(h & 15u);
      float wn = w * (n == 0 ? 1.0 - f.x : f.x);
      m.a += wn * vec4(equal(ivec4(id), ivec4(0, 1, 2, 3)));
      m.b += wn * vec4(equal(ivec4(id), ivec4(4, 5, 6, 7)));
      m.moss += wn * float(id == 8);
      m.copper += wn * float(id == 9);
      m.marks += wn * vec4((uvec4(h) >> uvec4(4u, 5u, 6u, 7u)) & 1u);
    }
  }
  return m;
}

struct Look {
  vec3 alb, N, glint;
  float rough, spec, ao, metal;
};

// loose stones lying on the ground, one size. xy: slope of the one on top here, z: its height 0..1, w: its own number
vec4 pebbles(vec2 p) {
  ivec2 c = ivec2(floor(p));
  vec2 f = p - vec2(c);
  vec4 best = vec4(0.0);
  [[dont_unroll]] for (int k = 0; k < 9; k++) {
    ivec2 d = ivec2(k % 3, k / 3) - 1;
    vec3 h = hash3(c + d, 31);
    vec2 v = f - vec2(d) - 0.15 - 0.7 * h.xy;
    float turn = h.z * 6.28;
    vec2 ax = vec2(cos(turn), sin(turn));
    vec2 u = vec2(dot(v, ax), dot(v, vec2(-ax.y, ax.x)) * (1.2 + h.x * 0.6));
    float r = 0.30 + 0.42 * h.y * h.y, s = 1.0 - dot(u, u) / (r * r);
    if (s <= 0.0) continue;
    float z = sqrt(s) * r * 1.3;
    if (z > best.z) best = vec4(v / (r * max(sqrt(s), 0.45)), z, fract(h.z * 17.0 + h.x * 5.0));
  }
  return best;
}

// N: the surface of the field; w: the world's place (for grain that stays put); foot: metres a pixel covers
Look surfaceAt(vec3 p, vec3 N, vec3 V, float foot, Mix m, float root) {
  Look l;
  l.N = N;
  l.glint = vec3(0.0);
  l.spec = 0.0;
  l.metal = 0.0;
  l.ao = 1.0;
  float fine = clamp(1.6 - foot * 60.0, 0.0, 1.0), mid = clamp(1.6 - foot * 12.0, 0.0, 1.0);
  float big = cn(p * 0.55), a = cn(p * 2.1 + 0.7 * big), b = cn(p * 7.3), c = fine > 0.0 ? cn(p * 29.0) : 0.5,
        e = fine > 0.0 ? cn(p * 83.0) : 0.5;
  float up = N.y;
  // bumps: the slope of two noises, taken along the surface
  vec3 bump = vec3(0.0);
  if (mid > 0.0) {
    const float h = 0.012;
    float base = cn(p * 11.0) * 0.55 + (fine > 0.0 ? cn(p * 37.0) * 0.35 : 0.175);
    vec3 g;
    [[dont_unroll]] for (int i = 0; i < 3; i++) {
      vec3 s = i == 0 ? vec3(h, 0, 0) : i == 1 ? vec3(0, h, 0) : vec3(0, 0, h);
      float v = cn((p + s) * 11.0) * 0.55 + (fine > 0.0 ? cn((p + s) * 37.0) * 0.35 : 0.175) - base;
      g = i == 0 ? vec3(v, 0, 0) : i == 1 ? g + vec3(0, v, 0) : g + vec3(0, 0, v);
    }
    bump = (g - N * dot(g, N)) / h * 0.042 * mid;
  }

  // the four rocks of the ground and walls, mixed with ragged borders
  // (under moss and between ore there is limestone)
  vec4 rock = m.a + vec4(m.moss + m.copper + dot(m.b, vec4(1.0)), 0.0, 0.0, 0.0);
  vec4 w = max(rock + (vec4(a, big, b, cn(p * 3.7 + 19.0)) - 0.5) * 0.55 * step(vec4(0.001), rock), 0.0);
  w *= w;
  w /= max(dot(w, vec4(1.0)), 1e-4);
  // limestone: beds of pale buff, grey, ochre and dark shale, stained with rust and black
  float bed = bedAt(p, cn(p * 2.3));
  float layer = cn(vec3(floor(bed) * 7.31, 0.5, 0.5)), kin = cn(vec3(floor(bed) * 3.7 + 11.0, 2.5, 0.5));
  vec3 lime = vec3(0.0), bas = vec3(0.0);
  if (w.x > 0.01) {
    vec3 pale = kin < 0.42 ? vec3(0.40, 0.36, 0.29) : kin < 0.58 ? vec3(0.36, 0.26, 0.15) : vec3(0.27, 0.265, 0.25);
    lime = mix(vec3(0.19, 0.17, 0.14), pale, smoothstep(0.25, 0.75, a * 0.5 + layer * 0.5));
    lime = mix(lime, vec3(0.095, 0.085, 0.072), smoothstep(0.34, 0.22, layer));  // soft dark shale
    lime = mix(lime, vec3(0.34, 0.20, 0.10), smoothstep(0.55, 0.80, cn(p * vec3(1.1, 0.35, 1.1) + 7.0)) * 0.6);
    lime = mix(lime, vec3(0.075, 0.070, 0.064), smoothstep(0.58, 0.85, cn(p * vec3(1.6, 0.5, 1.6) + 31.0)) * 0.7);
    // grain, and the thin partings between one bed and the next
    lime *= 0.72 + 0.55 * b + 0.45 * (c - 0.5) + 0.25 * (e - 0.5);
    lime *= 1.0 - 0.07 * smoothstep(0.3, 0.0, abs(fract(bed * 5.0 + 0.6 * b) - 0.5)) * mid * smoothstep(0.4, 0.6, kin);
    // white veins of calcite
    lime = mix(lime, vec3(0.55, 0.52, 0.45), 0.6 * fine * smoothstep(0.016, 0.0, abs(cn(p * vec3(2.1, 1.3, 2.1) + 0.7 * a) - 0.5)) *
                                                 smoothstep(0.62, 0.75, cn(p * 0.7 + 3.0)));
    // pale crust of flowstone where water has run
    float crust = smoothstep(0.58, 0.76, cn(p * vec3(0.9, 0.22, 0.9) + 13.0));
    lime = mix(lime, vec3(0.50, 0.42, 0.29) * (0.85 + 0.3 * cn(p * vec3(9.0, 1.2, 9.0))), crust);
  }
  if (w.y > 0.01) {  // basalt: dark, broken along upright joints, full of small holes
    float joint = abs(cn(vec3(p.x * 3.1, p.y * 0.45, p.z * 3.1) + 0.6 * a) - 0.5);
    bas = mix(vec3(0.040, 0.039, 0.041), vec3(0.115, 0.100, 0.090), a) * (0.6 + 0.8 * b) * (0.45 + 0.55 * smoothstep(0.0, 0.035, joint));
    bas *= 1.0 - 0.6 * smoothstep(0.62, 0.75, e);
    bas = mix(bas, vec3(0.16, 0.085, 0.045), smoothstep(0.6, 0.8, cn(p * 1.4 + 51.0)) * 0.6);
  }
  float flat_ = smoothstep(0.55, 0.85, up);
  vec3 dirt = mix(vec3(0.060, 0.038, 0.022), vec3(0.150, 0.100, 0.058), a * 0.7 + 0.3 * b) * (0.65 + 0.7 * c + 0.3 * (e - 0.5));
  vec3 stone = mix(vec3(0.13, 0.115, 0.095), vec3(0.30, 0.26, 0.20), b);
  l.alb = lime * w.x + bas * w.y + dirt * w.z + stone * w.w;
  l.rough = dot(w, vec4(0.62, 0.50, 0.92, 0.75));
  // loose matter on whatever is flat: crumbs on dirt, stones in gravel, sand and grit caught on ledges
  float loose = max(w.z + w.w, flat_ * smoothstep(0.35, 0.65, big + 0.3 * a)) * flat_;
  if (loose > 0.01) {
    float stony = w.w * (0.35 + 0.75 * smoothstep(0.3, 0.7, cn(p * 0.8 + 29.0))) + 0.12;
    vec3 gn = vec3(0.0);
    float top = 0.0, num = 0.5;
    float see = clamp(1.7 - foot * 28.0, 0.0, 1.0), small = clamp(1.7 - foot * 90.0, 0.0, 1.0);
    [[dont_unroll]] for (int k = 0; k < 2; k++) {
      float size = k == 0 ? 0.105 : 0.032, amt = k == 0 ? see : small;
      if (amt <= 0.0) continue;
      vec4 s = pebbles(p.xz / size + float(k) * 41.3);
      float keep = step(1.0 - stony, fract(s.w * 7.0));
      s.z *= keep;
      if (s.z > top * 0.6 && s.z > 0.0) {
        top = max(top, s.z * (k == 0 ? 1.0 : 0.8));
        num = s.w;
        gn = vec3(s.x, 0.0, s.y) * amt * 1.15;
      }
    }
    vec3 peb = num < 0.45 ? vec3(0.22, 0.19, 0.145) : num < 0.7 ? vec3(0.13, 0.12, 0.105) : num < 0.9 ? vec3(0.17, 0.115, 0.072) : vec3(0.32, 0.29, 0.24);
    peb *= 0.7 + 0.6 * c + 0.3 * (e - 0.5);
    vec3 bed_ = mix(dirt, stone * 0.55, w.w) * (0.7 + 0.5 * e);
    vec3 ground = top > 0.0 ? peb * (0.55 + 0.45 * smoothstep(0.0, 0.3, top)) : bed_ * (1.0 - 0.45 * see * smoothstep(0.5, 0.2, b) * w.w);
    ground = mix(mix(bed_, stone, 0.5 * w.w), ground, see);
    l.alb = mix(l.alb, ground, loose);
    bump = mix(bump, bump * 0.6 + gn, loose);
    l.ao *= mix(1.0, 0.55 + 0.55 * smoothstep(0.0, 0.35, top), loose * see);
    l.rough = mix(l.rough, top > 0.0 ? 0.55 : 0.92, loose);
  }
  // cracks in the bare rock
  float crack = abs(cn(p * 3.3 + 0.5 * vec3(a, b, big)) - 0.5);
  float open = fine * smoothstep(0.010, 0.0, crack) * smoothstep(0.62, 0.78, cn(p * 0.9 + 77.0)) * smoothstep(0.45, 0.70, b) * (1.0 - loose);
  l.alb *= 1.0 - 0.08 * open;

  // ore
  vec4 ore = smoothstep(0.34, 0.62, m.b + (vec4(b, a, a, b) - 0.5) * 0.45 * step(0.02, m.b));
  if (ore.x > 0.0) {  // coal: black, breaking into small bright faces
    l.alb = mix(l.alb, vec3(0.010, 0.010, 0.012) * (0.5 + 1.5 * b), ore.x);
    l.rough = mix(l.rough, 0.22 + 0.4 * c, ore.x);
    bump += ore.x * fine * (vec3(cn(p * 23.0), cn(p * 23.0 + 9.0), cn(p * 23.0 + 5.0)) - 0.5) * 1.3;
  }
  if (ore.y > 0.0) {  // iron: rust, with metal in it
    float knob = cn(p * 9.5 + 3.0), shiny = smoothstep(0.54, 0.62, knob);
    l.alb = mix(l.alb, mix(vec3(0.062, 0.024, 0.012), vec3(0.150, 0.066, 0.028), b) * (0.6 + 0.8 * c), ore.y);
    l.alb = mix(l.alb, vec3(0.085, 0.072, 0.068) * (0.6 + 0.8 * e), ore.y * shiny);
    l.metal = ore.y * shiny;
    l.rough = mix(l.rough, mix(0.85, 0.52, shiny), ore.y);
    vec3 slope_ = vec3(cn(p * 9.5 + vec3(3.25, 3.0, 3.0)), cn(p * 9.5 + vec3(3.0, 3.25, 3.0)), cn(p * 9.5 + vec3(3.0, 3.0, 3.25))) - knob;
    bump -= ore.y * smoothstep(0.46, 0.58, knob) * slope_ * 4.0 * mid;
  }
  if (ore.z > 0.0) {  // flint: dark, smooth as glass, with a white rind
    float rind = smoothstep(0.85, 0.3, ore.z);
    l.alb = mix(l.alb, mix(vec3(0.075, 0.072, 0.068) * (0.5 + 1.1 * a + 0.8 * (c - 0.5)), vec3(0.42, 0.39, 0.32), rind), ore.z);
    l.rough = mix(l.rough, mix(0.16, 0.7, rind), ore.z);
    bump *= 1.0 - 0.8 * ore.z;
  }
  if (ore.w > 0.0) {  // crystal: clear points, each face its own way
    ivec3 cell = ivec3(floor(p * 17.0 + 1.6 * vec3(cn(p * 9.0), cn(p * 9.0 + 7.0), cn(p * 9.0 + 3.0))));
    vec3 h = vec3(pcg(uvec3(cell + 4096)) >> 8u) / 16777216.0;
    vec3 face = normalize(N + (h - 0.5) * 1.5);
    l.alb = mix(l.alb, mix(vec3(0.45, 0.42, 0.55), vec3(0.62, 0.66, 0.70), h.y) * (0.55 + 0.6 * h.z), ore.w);
    l.rough = mix(l.rough, 0.10, ore.w);
    bump = mix(bump, (face - N) * 1.1, ore.w);
    l.glint = face * ore.w;
    l.spec = ore.w;
  }

  // green round the copper, rust round the iron: the water carries them out of the veins
  float patchy = smoothstep(0.34, 0.66, 0.6 * cn(p * vec3(3.1, 1.2, 3.1)) + 0.4 * b);
  float run_ = smoothstep(0.32, 0.68, cn(p * vec3(9.0, 0.8, 9.0) + 5.0));
  float green = smoothstep(0.08, 0.5, m.marks.x) * patchy, rust = smoothstep(0.08, 0.6, m.marks.y) * (0.25 + 0.75 * run_);
  if (green > 0.0)
    l.alb = mix(l.alb, mix(vec3(0.025, 0.105, 0.065), vec3(0.090, 0.225, 0.140), c) * (0.6 + 0.8 * e), green * 0.88);
  if (rust > 0.0) l.alb = mix(l.alb, mix(vec3(0.085, 0.032, 0.012), vec3(0.19, 0.085, 0.028), a) * (0.6 + 0.8 * c), rust * 0.7);
  // copper: a green crust, blue where it is thickest, and the red metal where the crust has broken
  float cu = smoothstep(0.10, 0.36, m.copper + (a - 0.5) * 0.40 * step(0.02, m.copper));
  if (cu > 0.0) {
    float crust = cn(p * 12.0 + 21.0), blue = smoothstep(0.72, 0.84, cn(p * 4.3 + 47.0));
    vec3 col = mix(vec3(0.016, 0.100, 0.060), vec3(0.085, 0.250, 0.150), crust) * (0.6 + 0.8 * c);
    col = mix(col, vec3(0.022, 0.050, 0.105), blue * 0.7);
    // the crust is thin at its edge: the stone shows through it
    // broken into crumbs, the stone between them
    col = mix(l.alb, col, 0.55 + 0.43 * smoothstep(0.38, 0.55, 0.6 * cn(p * 27.0) + 0.4 * crust));
    float knob = cn(p * 11.0 + 91.0), native = smoothstep(0.60, 0.66, knob);
    col = mix(col, vec3(0.55, 0.210, 0.075) * (0.7 + 0.6 * e), native);
    vec3 slope_ = vec3(cn(p * 11.0 + vec3(91.25, 91.0, 91.0)), cn(p * 11.0 + vec3(91.0, 91.25, 91.0)), cn(p * 11.0 + vec3(91.0, 91.0, 91.25))) - knob;
    bump -= cu * smoothstep(0.53, 0.62, knob) * slope_ * 4.0 * mid;
    l.metal = max(l.metal, cu * native);
    l.rough = mix(l.rough, mix(0.66, 0.46, native), cu);
    bump += cu * mid * (vec3(cn(p * 17.0), cn(p * 17.0 + 9.0), cn(p * 17.0 + 5.0)) - 0.5) * 1.1;
    // specks of it catch any light, so that a vein is seen from across the room
    float spark = cu * native * fine * smoothstep(0.66, 0.78, cn(p * 47.0));
    if (spark > 0.0) {
      l.glint = normalize(N + (vec3(cn(p * 31.0), cn(p * 31.0 + 7.0), cn(p * 31.0 + 3.0)) - 0.5) * 1.4) * spark;
      l.spec = spark * 0.2;
    }
  }
  // grown stone: cream and honey, banded as it grew, wet and smooth, the hanging tips dripping
  float flow = smoothstep(0.3, 0.7, m.marks.z);
  if (flow > 0.0) {
    float band = cn(vec3(p.y * 9.0 + 2.0 * a, 0.5, 0.5)), ribs = cn(p * vec3(11.0, 1.1, 11.0));
    vec3 col = mix(vec3(0.33, 0.23, 0.12), vec3(0.60, 0.51, 0.35), 0.55 * band + 0.45 * ribs) * (0.8 + 0.4 * c);
    col = mix(col, vec3(0.16, 0.11, 0.07), smoothstep(0.62, 0.8, cn(p * 2.0 + 8.0)) * 0.6);
    l.alb = mix(l.alb, col, flow * 0.9);
    l.rough = mix(l.rough, 0.38, flow);
    bump = mix(bump, bump * 0.4 + (vec3(cn(p * 19.0), 0.5, cn(p * 19.0 + 5.0)) - 0.5) * vec3(0.8, 0.0, 0.8) * mid, flow);
  }
  // broken by the pickaxe: sharp facets of fresh stone, paler, with no growth and no damp
  float broke = smoothstep(0.08, 0.40, m.marks.w);
  if (broke > 0.0) {
    ivec3 cell = ivec3(floor(p * 11.0 + 1.4 * vec3(cn(p * 5.0), cn(p * 5.0 + 7.0), cn(p * 5.0 + 3.0))));
    vec3 h = vec3(pcg(uvec3(cell + 4096)) >> 8u) / 16777216.0;
    // (the lattice lies askew, and is bent only a little: straight sharp edges)
    vec3 askew = vec3(dot(p, vec3(0.80, 0.48, 0.36)), dot(p, vec3(-0.60, 0.64, 0.48)), dot(p, vec3(0.0, -0.60, 0.80)));
    ivec3 chip = ivec3(floor(askew * 24.0 + 0.5 * vec3(cn(p * 17.0), cn(p * 17.0 + 7.0), cn(p * 17.0 + 3.0))));
    vec3 k_ = vec3(pcg(uvec3(chip + 4096)) >> 8u) / 16777216.0;
    bump = mix(bump, (h - 0.5) * 0.8 * mid + (k_ - 0.5) * 1.5 * fine + bump * 0.2, broke);
    float ores = clamp(ore.x + ore.y + ore.z + ore.w + cu, 0.0, 1.0);
    // (the beds run on through it)
    vec3 fresh = mix(vec3(0.19, 0.17, 0.135), vec3(0.34, 0.31, 0.245), layer * 0.75 + h.x * 0.25) * (0.7 + 0.6 * c) * (0.7 + 0.6 * e);
    l.alb = mix(l.alb, fresh, broke * (1.0 - ores) * 0.8);
    l.alb *= 1.0 + broke * (k_.z - 0.5) * 0.75 * fine;
    l.rough = mix(l.rough, 0.95, broke * (1.0 - ores));
  }

  // moss where daylight reaches: thick on what faces up
  float under_ = down(p) * step(p.y, SKYY);
  float day = max(smoothstep(8.0, 3.0, length(p - mouthAt)), under_ * 0.95) * (1.0 - broke) * (1.0 - max(green, cu));
  float moss = day <= 0.02 ? 0.0 : smoothstep(0.58, 0.76, max(m.moss, under_) * 0.45 + day * 0.25 + 0.55 * up + 0.8 * (cn(p * 1.9 + 61.0) - 0.5) + 0.3 * (b - 0.5)) * smoothstep(0.05, 0.55, up) * smoothstep(0.02, 0.4, day);
  if (moss > 0.0) {
    float tuft = cn(p * 43.0), pad = cn(p * 14.0);
    vec3 green = mix(vec3(0.022, 0.040, 0.010), vec3(0.105, 0.135, 0.032), pad * 0.7 + tuft * 0.5 - 0.1) * (0.6 + 0.8 * e);
    green = mix(green, vec3(0.15, 0.11, 0.03), smoothstep(0.6, 0.8, cn(p * 5.0 + 90.0)) * 0.6);
    l.alb = mix(l.alb, green, moss);
    l.rough = mix(l.rough, 0.9, moss);
    bump = mix(bump, (vec3(tuft, cn(p * 43.0 + 7.0), cn(p * 43.0 + 19.0)) - 0.5) * 1.2 * fine + (vec3(pad, cn(p * 14.0 + 7.0), cn(p * 14.0 + 19.0)) - 0.5) * 0.7 * mid, moss);
  }
  if (root > 0.5) {
    l.alb = mix(vec3(0.055, 0.032, 0.018), vec3(0.16, 0.11, 0.065), cn(p * vec3(60.0, 14.0, 60.0)));
    l.rough = 0.8;
    bump *= 0.3;
  }

  l.N = normalize(N + bump);
  // water: seeps down the walls in streaks, lies on flat places, and everything near the pool is wet
  float streak = cn(p * vec3(2.6, 0.28, 2.6) + 23.0);
  float wet = smoothstep(0.56, 0.78, streak * 0.75 + 0.25 * cn(p * 0.8 + 5.0)) * (1.0 - 0.7 * flat_);
  wet = max(wet, smoothstep(0.66, 0.78, cn(p * 0.9 + 41.0)) * flat_);
  float pool = headF(11) - headF(1);
  wet = max(wet, smoothstep(pool + 0.35, pool + 0.04, p.y) * step(length(p.xz - vec2(headF(12), headF(13))), headF(14)));
  wet = max(wet, flow * (0.45 + 0.55 * smoothstep(0.0, -0.6, up)));
  // puddles where the floor is level: still water lies on it, and the stone under it looks dark
  float puddle = smoothstep(0.90, 0.97, up) * smoothstep(0.64, 0.70, cn(p * vec3(1.1, 0.4, 1.1) + 71.0) - 0.06 * (b - 0.5));
  puddle *= 1.0 - moss;
  wet = max(wet, puddle);
  wet *= (1.0 - moss * 0.7) * (1.0 - ore.w) * (1.0 - 0.85 * smoothstep(17.0, 7.0, length(p - mouthAt))) * (1.0 - broke);
  if (ore.w <= 0.0 && cu <= 0.0) l.spec = 0.0;
  l.alb *= 1.0 - 0.42 * wet * (1.0 - l.metal);
  l.alb = max(mix(vec3(dot(l.alb, vec3(0.3, 0.6, 0.1))), l.alb, 1.0 + 0.3 * wet), 0.0);
  l.rough = mix(l.rough, 0.24, wet);
  l.rough = max(l.rough, 0.45 * smoothstep(12.0, 6.0, length(p - mouthAt)) * (1.0 - ore.z));
  l.N = normalize(mix(l.N, N, wet * 0.45 * flat_));
  l.N = normalize(mix(l.N, vec3(0.0, 1.0, 0.0), puddle * wet));
  l.alb *= 1.0 - 0.35 * puddle * wet;
  l.rough = mix(l.rough, 0.07, puddle * wet);
  l.rough = mix(l.rough, max(l.rough, 0.92), broke * (1.0 - l.metal));
  l.ao *= 1.0 - 0.35 * open;
  return l;
}

// ---- light

float shade(vec3 p, vec3 L, float far, float soft, float jit) {
  float res = 1.0, s = 0.05 + 0.08 * jit;
  [[dont_unroll]] for (int i = 0; i < 12; i++) {
    float d = vol(p + L * s);
    res = min(res, clamp((d + 0.015) * soft / s, 0.0, 1.0));
    s += clamp(d, 0.18, 1.2);
    if (res < 0.02 || s > far) break;
  }
  return res * res * (3.0 - 2.0 * res);
}

float flicker(int k) {
  if (pc.g.GEAR.lamp[k].w > 2.0) return 1.0;  // the lantern burns steadily behind its glass
  float t = pc.g.time * 8.0 + float(k) * 17.3;
  return 0.84 + 0.22 * vnoise(vec2(t, float(k) * 3.0)) + 0.10 * vnoise(vec2(t * 2.9, 9.0 + float(k)));
}

const vec3 FLAME = vec3(1.0, 0.66, 0.38);

// light of one source on the surface, to the eye
vec3 lit(Look l, vec3 V, vec3 L, vec3 col) {
  vec3 H = normalize(L + V);
  float nl = max(dot(l.N, L), 0.0), nh = max(dot(l.N, H), 0.0), vh = max(dot(V, H), 0.0);
  float a = l.rough * l.rough, a2 = a * a, q = nh * nh * (a2 - 1.0) + 1.0;
  vec3 F0 = mix(vec3(0.035), l.alb * 2.0, l.metal);
  vec3 F = F0 + (1.0 - F0) * raised(1.0 - vh, 5.0);
  float nv = max(dot(l.N, V), 0.05);
  float D = a2 / max(q * q, 1e-6), vis = 0.5 / max(nl * sqrt(nv * nv * (1.0 - a2) + a2) + nv * sqrt(nl * nl * (1.0 - a2) + a2), 1e-4) / PI;
  vec3 spec = min(D * vis * F, vec3(5.0));
  vec3 c = (l.alb * (1.0 - l.metal) + spec) * col * nl;
  if (l.spec > 0.0) c += col * l.spec * 9.0 * raised(max(dot(l.glint, H) / max(length(l.glint), 1e-3), 0.0), 140.0) * (0.3 + 0.7 * nl);
  return c;
}

// daylight as the eye has it: what a white wall outside would show
vec3 dayLight() { return (ambient() * 1.3 + sunlight() * 0.22) / PI * pc.g.SKY.d[SKW * SKH].w * 2.6; }

// the way daylight comes in: along the sun where it shines in, else down from the sky
vec3 beamDir() {
  float s = smoothstep(0.1, 0.4, dot(pc.g.sun, outDir)) * smoothstep(0.02, 0.2, pc.g.sun.y);
  return normalize(mix(outDir + vec3(0.0, 0.55, 0.0), pc.g.sun + outDir * 0.3, s));
}

// how much of the shaft of light reaches p: the way back along it must go through the opening
float shaft(vec3 p, vec3 B) {
  float toPlane = dot(mouthAt - p, outDir) / max(dot(B, outDir), 0.2);
  if (toPlane < -1.0) return 1.0;
  vec3 q = p + B * toPlane - mouthAt;
  q.y *= 1.15;
  return smoothstep(mouthR * 1.15, mouthR * 0.35, length(q)) * exp(-max(toPlane, 0.0) / 9.0);
}

// what is seen through the way in
vec3 outside(vec3 d) {
  vec3 sky = skyR(normalize(vec3(d.x, max(d.y, 0.02), d.z)));
  float leaf = cn(d * 23.0 + 3.0 * cn(d * 9.0)) * 0.6 + cn(d * 71.0) * 0.4;
  float horizon = 0.10 + 0.14 * cn(d * 6.0) + 0.05 * (leaf - 0.5);
  vec3 wood = mix(vec3(0.020, 0.045, 0.012), vec3(0.16, 0.22, 0.06), smoothstep(0.3, 0.75, leaf)) / PI * (ambient() + sunlight() * 0.5);
  wood = mix(wood, sky, 0.22);
  return mix(wood, sky * 1.2, smoothstep(horizon - 0.015, horizon + 0.015, d.y));
}

void main() {
  vec3 corner = vec3(headF(0), headF(1), headF(2));
  mouthAt = vec3(headF(4), headF(5), headF(6)) - corner;
  outDir = vec3(headF(8), headF(9), headF(10));
  mouthR = headF(7);
  float hole = headF(15);
  holeAt = vec2(mod(hole, 256.0), floor(hole / 256.0)) * 0.25 + 0.12;
  holeDir = normalize(vec3(0.0, 1.0, 0.0) + pc.g.sun * 0.35 * smoothstep(0.05, 0.3, pc.g.sun.y));
  vec3 eye = pc.g.cam - corner, d = normalize(vD);
  vec3 inv = 1.0 / mix(d, vec3(1e-6), lessThan(abs(d), vec3(1e-6)));
  vec3 t0 = -eye * inv, t1 = (CSIZE - eye) * inv, lo = min(t0, t1), hi = max(t0, t1);
  float enter = max(max(lo.x, lo.y), lo.z), leave = min(min(hi.x, hi.y), hi.z);
  if (leave <= max(enter, 0.0)) {
    discard;
    return;
  }
  // from outside the box only the way in is a hole in the ground
  if (enter > 0.0 && vol(eye + d * enter) < 0.0) {
    discard;
    return;
  }
  float pix = 2.0 / (pc.g.fy * pc.g.res.y);
  float jit = hash3(speckle(gl_FragCoord.xy), 17).x;
  float night = smoothstep(0.06, -0.16, pc.g.day.y) * (1.0 - PL.dark);
  float expo = max(pc.g.SKY.d[SKW * SKH].w, 0.02);
  // light in here is counted as the eye has it; this takes it back out of the camera's exposure
  float unex = 1.0 / (expo * (4.0 - 2.2 * night));
  vec3 day = dayLight() * unex * 4.0;
  vec3 B = beamDir();
  float pool = headF(11) - corner.y;

  vec3 ro = eye, rd = d;
  float tFrom = max(enter, 0.02), travelled = 0.0;
  vec3 col = vec3(0.0), under = vec3(0.0);
  float fres = 0.0, depthT = -1.0, seenT = 40.0;
  bool water = false;

  [[dont_unroll]] for (int pass = 0; pass < 2; pass++) {
    // ---- the ray, and at what it hits three more looks beside the point for the way the surface faces
    float t = tFrom, tEnd = pass == 0 ? leave : min(leave, 22.0);
    int tap = -1, steps = pass == 0 ? 100 : 40, fineSteps = 0;
    vec3 P = vec3(0.0), n = vec3(0.0), slope = vec3(0.0);
    float e = 0.0, root = 0.0, at0 = 0.0;
    bool hit = false;
    source = 0;
    [[dont_unroll]]     for (int i = 0; i < 110; i++) {
      // open air: a small loop of its own, which the card gets through far faster
      if (source == 0 && tap < 0) {
        [[dont_unroll]] for (; i < steps; i++) {
          vec3 q = ro + rd * t;
          float d = roots(q, vol(q)), near_ = 0.0015 + 0.9 * pix * (travelled + t);
          if (d < near_ + 0.08) break;
          t += max(d * 0.95, near_);
          if (t > tEnd) break;
        }
        if (t > tEnd) break;
        source = 1;
      }
      vec3 k = vec3(0.0);
      if (tap >= 0) k = tap == 0 ? vec3(1, 0, 0) : tap == 1 ? vec3(0, 1, 0) : vec3(0, 0, 1);
      vec3 q = tap < 0 ? ro + rd * t : P + k * e;
      vec4 f = field(q, travelled + (tap < 0 ? t : length(P - ro)));
      if (tap < 0) {
        float near_ = 0.0015 + 0.9 * pix * (travelled + t);
        // at the rock: close in, forwards or back
        source = 2;
        if (abs(f.w) < near_ || ++fineSteps >= 5 || i >= steps) {
          if (f.w > 0.07 && i < steps) {  // only grazed it
            source = 0;
            t += max(f.w * 0.8, 0.08);
            fineSteps = 0;
            continue;
          }
          hit = true;
          P = q;
          at0 = f.w;
          slope = f.xyz;
          root = rootMask;
          e = max(0.004, 0.8 * pix * (travelled + t));
          tap = 0;
          continue;
        }
        t += clamp(f.w * 0.75, -0.1, 0.25);
        if (f.w > 0.2) {
          source = 0;
          fineSteps = 0;
        }
      } else {
        n += k * (f.w - at0);
        if (++tap > 2) break;
      }
    }
    float tHit = hit ? length(P - ro) : tEnd;
    if (pass == 0) {
      seenT = tHit;
      // the pool: does the ray go through its surface on the way?
      if (pool > -1e8 && rd.y < -1e-4 && ro.y > pool) {
        float tw = (pool - ro.y) / rd.y;
        vec3 w = ro + rd * tw;
        water = tw < tHit && length(w.xz - vec2(headF(12), headF(13))) < headF(14) && vol(w) > 0.0;
        if (water) seenT = tw;
      }
    }

    // ---- what is there
    vec3 c = vec3(0.0);
    if (!hit) {
      // out through the way in, or lost in the dark
      vec3 end = ro + rd * tEnd;
      if (length(end - mouthAt) < mouthR * 2.6 && vol(end) > 0.0 || end.y > 23.0 && vol(end) > 0.0) c = outside(rd) * 1.15;
      else c = vec3(0.001) * unex;
    } else {
      vec3 N = dot(n, n) > 1e-12 ? normalize(n) : normalize(slope + 1e-5);
      vec3 V = -rd;
      float far = travelled + tHit, foot = pix * far / max(abs(dot(N, V)), 0.35);
      vec3 mp = P + (vec3(cn(P * 3.1), cn(P * 3.1 + 17.0), cn(P * 3.1 + 33.0)) - 0.5) * 0.22 - N * 0.08;
      Look l = surfaceAt(P, N, V, foot, matter(mp), root);
      // how closed in the place is: the box a little way out from the surface
      float ao = 0.0;
      [[dont_unroll]] for (int k = 0; k < 3; k++) {
        float h = k == 0 ? 0.13 : k == 1 ? 0.45 : 1.1;
        ao += clamp(vol(P + N * h) / min(h, 1.0), 0.0, 1.0) / 3.0;
      }
      ao = clamp(0.15 + 0.95 * ao, 0.0, 1.0) * l.ao;

      // the two torches that give this place the most
      int best0 = -1, best1 = -1;
      float w0 = 0.0, w1 = 0.0;
      int lamps = int(min(pc.g.GEAR.lamps, 8u));
      for (int k = 0; k < lamps; k++) {
        vec3 D = pc.g.GEAR.lamp[k].xyz - corner - P;
        float r2 = dot(D, D), w = pc.g.GEAR.lamp[k].w / (r2 + 0.4) * (0.15 + max(dot(N, D) * inversesqrt(r2 + 1e-4), 0.0));
        if (w > w0) {
          w1 = w0, best1 = best0, w0 = w, best0 = k;
        } else if (w > w1) w1 = w, best1 = k;
      }
      // daylight: from the opening as a whole, and the shaft
      vec3 toMouth = mouthAt + outDir * 0.3 + vec3(0.0, 0.35, 0.0) - P;
      float md = length(toMouth);
      float beam = shaft(P, B);
      vec3 sum = vec3(0.0);
      vec3 from = P + N * 0.07;
      float roof = P.y < SKYY + 1.0 ? down(P) : 1.0;
      // shadows of the opening, the shaft, the two torches and the hole in the roof
      [[dont_unroll]] for (int s = 0; s < 5; s++) {
        vec3 L;
        vec3 light;
        float reach, soft;
        if (s == 0) {
          if (md > 20.0) continue;
          L = toMouth / md;
          reach = md - 0.6;
          soft = 4.0;
          float size = mouthR * mouthR / (md * md + mouthR * mouthR * 0.6);
          light = day * size * 2.6 * smoothstep(20.0, 12.0, md) * smoothstep(-0.2, 0.5, dot(L, outDir) + smoothstep(6.0, 1.5, md));
        } else if (s == 1) {
          if (beam < 0.04) continue;
          L = B;
          reach = md + 0.5;
          soft = 9.0;
          light = day * beam * 1.1;
        } else if (s == 4) {
          if (roof < 0.03) continue;
          L = holeDir;
          reach = clamp((SKYY + 2.0 - P.y) / holeDir.y, 0.5, 12.0);
          soft = 10.0;
          light = day * roof * 1.5;
        } else {
          int k = s == 2 ? best0 : best1;
          if (k < 0 || (s == 3 && w1 < 0.65 * w0)) continue;
          vec3 D = pc.g.GEAR.lamp[k].xyz - corner - P;
          float r2 = dot(D, D);
          L = D * inversesqrt(r2);
          reach = sqrt(r2) - 0.15;
          soft = 14.0;
          light = FLAME * unex * pc.g.GEAR.lamp[k].w * flicker(k) * 15.0 / (r2 + 1.1) * smoothstep(20.0, 12.0, sqrt(r2));
        }
        // what comes back off the rock round about: it reaches the faces turned away too, and more of it in a narrow place
        if (s != 1 && s != 4) sum += l.alb * light * (0.25 + 0.75 * ao) * (0.05 + 0.03 * (1.0 - N.y) + (s >= 2 ? 0.06 / (0.6 + reach) : 0.0));
        if (dot(l.N, L) <= 0.0 && l.spec <= 0.0) continue;
        float facing = max(dot(N, L), 0.0);
        float see = facing > 0.0 && dot(light, vec3(0.33)) * facing > 0.012 * unex ? shade(from, L, reach, soft, jit) : 0.0;
        Look as = l;
        if (s < 2 || s == 4) as.rough = max(as.rough, 0.55);
        sum += lit(as, V, L, light) * see;
      }
      // the other torches: no shadows, only the rock half way there
      for (int k = 0; k < lamps; k++) {
        if (k == best0 || (k == best1 && w1 >= 0.65 * w0)) continue;
        vec3 D = pc.g.GEAR.lamp[k].xyz - corner - P;
        float r2 = dot(D, D);
        vec3 L = D * inversesqrt(r2);
        float see = vol(P + D * 0.5) > 0.0 && vol(P + D * 0.8) > 0.0 ? 1.0 : 0.1;
        sum += lit(l, V, L, FLAME * unex * pc.g.GEAR.lamp[k].w * flicker(k) * 15.0 / (r2 + 1.1) * smoothstep(16.0, 9.0, sqrt(r2))) * see * ao;
      }
      // daylight that has bounced further in, and what little an eye in the dark still makes out
      float spill = exp(-md / 8.0);
      // (the roof gets what the lit floor sends up)
      // and what comes back off the bright patch under the hole in the roof
      vec3 patch_ = vec3(holeAt.x, 8.5, holeAt.y) - P;
      spill += 0.55 * exp(-length(patch_) / 5.0);
      vec3 amb = day * spill * (0.30 + 0.08 * N.y) + vec3(0.0042, 0.0046, 0.0055) * unex * (0.7 + 0.3 * N.y);
      sum += l.alb * amb * ao;
      // wet rock mirrors the bright opening
      if (l.rough < 0.4 && md < 20.0) {
        vec3 R = reflect(-V, l.N);
        float cosA = dot(R, toMouth / md), F = 0.03 + 0.97 * raised(1.0 - max(dot(l.N, V), 0.0), 5.0);
        float disc = mouthR / md;
        sum += day * 0.6 * F * smoothstep(1.0 - disc * disc * 0.7, 1.0 - disc * disc * 0.1, cosA) * ao;
      }
      c = sum * mix(1.0, ao, 0.45);
    }

    // ---- the pool
    if (pass == 0 && water) {
      float tw = (pool - ro.y) / rd.y;
      vec3 w = ro + rd * tw;
      float deep = hit ? max(pool - (ro.y + rd.y * tHit), 0.0) : 1.0;
      // still water, a slow swell, and rings where drops fall from the roof
      vec2 g = (vec2(cn(vec3(w.xz * 2.3, pc.g.time * 0.35)), cn(vec3(w.xz * 2.3 + 37.0, pc.g.time * 0.35))) - 0.5) * 0.018;
      [[dont_unroll]] for (int k = 0; k < 3; k++) {
        float every = 2.3 + float(k) * 0.77, age = mod(pc.g.time + float(k) * 1.3, every);
        vec3 h = hash3(ivec2(int((pc.g.time + float(k) * 1.3) / every), k), 41);
        vec2 at = vec2(headF(12), headF(13)) + (h.xy - 0.5) * headF(14) * 0.9;
        vec2 away = w.xz - at;
        float l = length(away) + 1e-4, x = l - age * 0.35;
        g += away / l * sin(x * 70.0) * exp(-square(x * 16.0)) * 0.10 * exp(-age * 1.6) / (1.0 + 4.0 * l);
      }
      vec3 Nw = normalize(vec3(g.x, 1.0, g.y));
      // through the water: the bottom, tinted by the way the light went
      float way = hit ? max(tHit - tw, 0.0) + deep : 3.0;
      vec3 clear_ = exp(-vec3(0.75, 0.24, 0.19) * way);
      under = c * clear_ + vec3(0.010, 0.038, 0.036) * (1.0 - clear_) * (day * 0.6 * exp(-length(w - mouthAt) / 9.0) + vec3(0.012) * unex);
      for (int k = 0; k < int(min(pc.g.GEAR.lamps, 8u)); k++) {
        vec3 D = pc.g.GEAR.lamp[k].xyz - corner - w;
        under += vec3(0.010, 0.040, 0.034) * (1.0 - clear_) * FLAME * unex * pc.g.GEAR.lamp[k].w / (dot(D, D) + 1.0);
      }
      fres = 0.02 + 0.98 * raised(1.0 - clamp(dot(-rd, Nw), 0.0, 1.0), 5.0);
      travelled = tw;
      ro = w + vec3(0.0, 0.01, 0.0);
      rd = reflect(rd, Nw);
      rd.y = max(rd.y, 0.01);
      rd = normalize(rd);
      tFrom = 0.02;
      vec3 ri = 1.0 / mix(rd, vec3(1e-6), lessThan(abs(rd), vec3(1e-6)));
      vec3 far_ = max(-ro * ri, (CSIZE - ro) * ri);
      leave = min(min(far_.x, far_.y), far_.z);
      // the glint of the torches on the water
      for (int k = 0; k < int(min(pc.g.GEAR.lamps, 8u)); k++) {
        vec3 D = pc.g.GEAR.lamp[k].xyz - corner - w;
        float r2 = dot(D, D);
        under += FLAME * unex * pc.g.GEAR.lamp[k].w * raised(max(dot(D * inversesqrt(r2), rd), 0.0), 2600.0) * 14.0 / (1.0 + 0.1 * r2);
      }
      continue;
    }
    col = water ? mix(under, c, fres) : c;
    break;
  }

  // ---- the air: damp, so light shows in it
  vec3 air = vec3(0.0);
  float reach = min(seenT, 18.0);
  float toM = length(mouthAt - eye);
  if (toM < 30.0) {
    float sum = 0.0, step_ = reach / 6.0;
    [[dont_unroll]] for (int i = 0; i < 6; i++) {
      vec3 p = eye + d * (float(i) + jit) * step_;
      float in_ = smoothstep(-0.8, 0.8, -dot(p - mouthAt, outDir));
      float in2 = in_ > 0.0 ? in_ * shaft(p, B) : 0.0;
      if (in2 > 0.005) sum += in2 * (0.6 + 0.8 * cn(p * 1.1 + vec3(0.0, -pc.g.time * 0.06, pc.g.time * 0.04)));
    }
    float mu = dot(d, B);
    air += day * sum * step_ * 0.020 * (0.6 + 1.2 * raised(0.5 + 0.5 * mu, 4.0));
  }
  // the shaft under the hole in the roof stands in the damp air: only the part of the ray near it is walked
  vec2 rel = holeAt - eye.xz;
  float flat2 = max(dot(d.xz, d.xz), 1e-4), near2 = dot(rel, d.xz) / flat2, miss = length(rel - d.xz * near2);
  if (miss < 4.5) {
    float half_ = sqrt((20.25 - miss * miss) / flat2), t0_ = max(near2 - half_, 0.0), t1_ = min(near2 + half_, min(seenT, 34.0));
    if (t1_ > t0_) {
      float sum = 0.0, step_ = (t1_ - t0_) / 6.0;
      [[dont_unroll]] for (int i = 0; i < 6; i++) {
        vec3 p = eye + d * (t0_ + (float(i) + jit) * step_);
        if (p.y < SKYY + 4.0) sum += down(p) * (0.5 + 1.0 * cn(p * 1.3 + vec3(0.0, -pc.g.time * 0.09, pc.g.time * 0.05)));
      }
      air += day * sum * step_ * 0.0030;
    }
  }
  // round each torch: the light the air scatters towards the eye, summed along the ray exactly
  for (int k = 0; k < int(min(pc.g.GEAR.lamps, 8u)); k++) {
    vec3 D = pc.g.GEAR.lamp[k].xyz - corner - eye;
    float b = dot(D, d), h = sqrt(max(dot(D, D) - b * b, 0.0) + 0.02);
    float all = (atan((reach - b) / h) + atan(b / h)) / h;
    air += FLAME * unex * pc.g.GEAR.lamp[k].w * flicker(k) * 0.0028 * all * exp(-h * 0.25);
  }
  float haze = exp(-reach * 0.006);
  col = col * haze + air;
  if (eye.y < pool && length(eye.xz - vec2(headF(12), headF(13))) < headF(14))
    col = col * exp(-vec3(0.55, 0.17, 0.13) * min(seenT, 8.0)) + vec3(0.002, 0.01, 0.011) * unex;

  // the eyes are not yet used to the dark: it opens up as they are
  col *= 1.0 - 0.82 * headF(3);
  gl_FragDepth = cameraNear() / max(seenT * dot(d, pc.g.fwd), 1e-4);
  o = vec4(display(col, gl_FragCoord.xy), water ? 0.945 : 1.0);
}
