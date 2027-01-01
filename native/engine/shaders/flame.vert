#version 460
#extension GL_GOOGLE_include_directive : require
// One flame, spark or puff of smoke from the list of fire.comp: a sheet that faces you. Flames stand on what burns and lean with
// the wind.
#include "common.glsl"
#include "bodies.glsl"
#include "fire.glsl"
// vA: kind (0 flame, 1 spark, 2 smoke), its number, age, strength
layout(location = 0) out vec2 vQ;
layout(location = 1) out vec3 vP;
layout(location = 2) out flat vec4 vA;
layout(location = 3) out flat vec4 vC;  // a puff of smoke: its middle and how wide it is

float at(int i) { return uintBitsToFloat(pc.g.FIR.d[i]); }

void main() {
  int k = gl_VertexIndex, a = FIRE_L + 8 * (gl_InstanceIndex + int(pc.k) * FLAMES);
  vec2 q = vec2(k == 1 || k == 2 || k == 4 ? 1.0 : -1.0, k == 2 || k == 4 || k == 5 ? 1.0 : 0.0);
  vec3 p = vec3(at(a), at(a + 1), at(a + 2));
  float size = at(a + 3), seed = at(a + 4), wide = at(a + 5), t = pc.g.time;
  vec2 wind = windAt(p.xz);
  vec3 x;
  gl_Position = vec4(0, 0, 0, 1);
  vP = p;
  vA = vC = vec4(0.0);
  vQ = q;
  if (pc.k == 1u) {  // smoke: rises, slows, spreads and goes with the wind
    float T = 4.0 + 3.0 * seed, ph = fract(t / T + seed * 7.3), age = ph * T, R = size * (0.45 + 2.2 * ph);
    vec3 c = p + vec3(0.0, (1.5 * age - 0.10 * age * age) * (0.7 + 0.5 * size), 0.0);
    c.xz += wind * 0.16 * age * (0.5 + 0.5 * ph) +
            0.25 * size * vec2(sin(age * 1.7 + seed * 40.0), cos(age * 1.3 + seed * 70.0)) * ph;
    q.y = q.y * 2.0 - 1.0;
    vQ = q;
    // the square covers the ball, also from close by
    vec3 to = c - pc.g.cam;
    float l = length(to), wide_ = l > 1.2 * R ? R / sqrt(1.0 - R * R / (l * l)) : 1.9 * R;
    vec3 side = normalize(cross(to, pc.g.up) + 1e-5), over = cross(side, to / max(l, 1e-3));
    x = c + (side * q.x + over * q.y) * wide_;
    vC = vec4(c, R);
    vA = vec4(2.0, seed + floor(t / T + seed * 7.3) * 0.37, ph, wide);
  } else if (wide < 0.0) {  // a spark that rides the hot air
    float T = 1.1 + fract(seed * 1.7), n = floor(t / T + seed), ph = fract(t / T + seed),
          s = fract(sin(n * 12.9 + seed) * 43758.5);
    vec3 c = p + vec3(0.0, size * (1.6 * ph - 0.5 * ph * ph) * (0.6 + s), 0.0);
    c.xz += wind * 0.12 * ph * ph + 0.22 * ph * vec2(sin(ph * 9.0 + seed + s * 20.0), cos(ph * 7.0 + seed * 2.0 + s * 30.0));
    float R = max(-wide * (1.0 - 0.6 * ph), 0.7 * distance(c, pc.g.cam) / (pc.g.fy * pc.g.res.y));
    q.y = q.y * 2.0 - 1.0;
    vQ = q;
    x = c + (pc.g.right * q.x + pc.g.up * q.y) * R;
    vA = vec4(1.0, s, ph, 1.0);
  } else {
    // it licks up, tears off and starts again
    float T = 0.45 + 0.35 * fract(seed * 3.1) + 0.25 * size, n = floor(t / T + seed), ph = fract(t / T + seed),
          s = fract(sin(n * 78.2 + seed) * 43758.5), grow = sqrt(sin(3.1416 * clamp(0.12 + 0.88 * ph, 0.0, 1.0)));
    size *= (0.55 + 0.75 * s) * grow;
    vec3 to = normalize(pc.g.cam - p), up = normalize(vec3(wind.x * 0.07, 1.0, wind.y * 0.07) + 0.45 * pc.g.up * abs(to.y)),
         side = normalize(cross(up, to) + 1e-5);
    p += vec3(0.0, 0.30 * ph * ph * size, 0.0) + to * 0.05;
    x = p + side * q.x * size * wide * 1.35 + up * (q.y * 1.12 - 0.08) * size;
    vA = vec4(0.0, seed + s * 13.0, ph, size);
  }
  vP = x;
  vec3 e = x - pc.g.cam;
  gl_Position = shifted(vec4(dot(e, pc.g.right) * pc.g.fx, -dot(e, pc.g.up) * pc.g.fy, cameraNear(), dot(e, pc.g.fwd)));
}
