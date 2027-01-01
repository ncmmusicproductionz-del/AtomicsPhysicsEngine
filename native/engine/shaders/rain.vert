#version 460
#extension GL_GOOGLE_include_directive : require
// Rain and snow: every drop has its place in a box that repeats round the camera and falls on for ever; nothing is stored. Every
// fourth instance is the little crown a drop throws up where it lands instead.
#include "view.glsl"
// vKind 0: streak, 1: flake, 2: crown
layout(location = 0) out vec2 vQ;
layout(location = 1) out flat int vKind;
layout(location = 2) out flat float vA;

void main() {
  int i = gl_InstanceIndex, k = gl_VertexIndex;
  vQ = vec2(k == 1 || k == 2 || k == 4 ? 1.0 : -1.0, k == 2 || k == 4 || k == 5 ? 1.0 : -1.0);
  vKind = 0;
  vA = 0.0;
  gl_Position = vec4(0, 0, 0, 1);
  vec3 h = hash3(ivec2(i, 3), 401), h2 = hash3(ivec2(i, 5), 402);
  float rain = pc.g.weather.x, cold = BLOCK ? 1.0 : LUNA ? 0.0 : smoothstep(1.5, -0.5, seasonAirTemp(PL.alt));
  if (h2.z > rain) return;
  vec3 p, along, side, f;
  float wide, half_, pxl = 2.0 / (pc.g.fy * pc.g.res.y);
  vec2 blow = pc.g.wind.xy;
  if ((i & 3) == 3) {
    if (h2.x < cold) return;
    float T = 0.16, n = pc.g.time / T + h.z * 7.0, age = fract(n);
    vec3 r = hash3(ivec2(i, int(floor(n)) % 65536), 403);
    float a = 6.2832 * r.x, d = 0.5 + 10.0 * r.y;
    vec2 q = pc.g.cam.xz + d * vec2(sin(a), cos(a));
    if (!inWin(q)) return;
    float y = bil(pc.g.DS, q).x + max(bil(pc.g.DW, q).x, 0.0);
    p = vec3(q.x, y + 0.012, q.y) - pc.g.cam;
    along = vec3(0, 1, 0);
    side = normalize(cross(along, p));
    wide = 0.005 + 0.016 * age;
    half_ = 0.005 + 0.011 * sin(3.14 * age);
    vKind = 2;
    vA = (1.0 - age) * 0.5 * smoothstep(8.0, 3.0, d) * min(1.0, wide / (1.2 * d * pxl));
  } else {
    bool flake = h2.x < cold;
    float fall = flake ? 1.3 + 0.5 * h2.y : 7.0 + 2.5 * h2.y, carry = flake ? 1.0 : 0.85;
    vec3 B = flake ? vec3(18.0, 12.0, 18.0) : vec3(26.0, 16.0, 26.0);
    vec3 gone = vec3(blow.x * pc.g.wind.w * carry, -fall * pc.g.time, blow.y * pc.g.wind.w * carry);
    if (flake) gone.xz += 0.35 * vec2(sin(pc.g.time * 1.7 + h.x * 40.0), cos(pc.g.time * 1.3 + h.z * 40.0));
    p = (fract(h + (gone - pc.g.cam) / B) - 0.5) * B;
    float d = length(p);
    if (d < 0.35) return;
    vec3 v = vec3(blow.x * pc.g.wind.z * carry, -fall, blow.y * pc.g.wind.z * carry);
    f = p / d;
    float fade = smoothstep(0.35, 1.2, d) * smoothstep(0.5 * B.x, 0.35 * B.x, d);
    if (flake) {
      along = pc.g.up;
      side = pc.g.right;
      wide = half_ = max(0.006 + 0.005 * h2.y, 0.7 * d * pxl);
      vA = fade * 0.85 * min(1.0, 0.008 / (0.7 * d * pxl));
      vKind = 1;
    } else {
      along = normalize(v - f * dot(v, f) + vec3(0, 1e-4, 0));
      side = cross(f, along);
      half_ = 0.5 * length(v - f * dot(v, f)) * 0.028 + 0.01;
      float least = 0.55 * d * pxl;
      wide = max(0.0014, least);
      vA = fade * 0.50 * min(1.0, 0.0022 / least);
    }
  }
  vec3 e = p + side * vQ.x * wide + along * vQ.y * half_;
  gl_Position = shifted(vec4(dot(e, pc.g.right) * pc.g.fx, -dot(e, pc.g.up) * pc.g.fy, cameraNear(), dot(e, pc.g.fwd)));
}
