#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
// A outer world from so high up that no cube can be told from the next.
#define LAND(p)
#include "shade.glsl"
#include "blockball.glsl"
layout(location = 0) in vec3 vD;
layout(location = 0) out vec4 o;

// from high up
vec3 globe(vec3 d, out float t) {
  float R0 = PL.R + PL.alt, Rm = PL.R + 70.0, b = d.y * R0, q = b * b - (R0 - Rm) * (R0 + Rm);
  t = -1.0;
  if (b >= 0.0 || q <= 0.0) return vec3(0.0);
  t = -b - sqrt(q);
  vec3 up = normalize(vec3(0.0, R0, 0.0) + d * t), alb, N, glow;
  float foot = t * 2.0 / (pc.g.fy * pc.g.res.y) / max(-dot(d, up), 0.15), mu = dot(up, pc.g.day.xyz);
  blockBall(PL.falls.w, PL.cx * up.x + PL.cn * up.y + PL.cz * up.z, vec3(0.0), foot, alb, N, glow);
  N = vec3(dot(N, PL.cx), dot(N, PL.cn), dot(N, PL.cz));
  packSeen(N, 1.0, 0.0);
  return alb / PI * (litSun(mu) * max(dot(N, pc.g.day.xyz), 0.0) + litAmb(mu)) + glow;
}

void main() {
  vec3 d = normalize(vD);
  float t;
  vec3 c = globe(d, t);
  if (t < 0.0) {
    discard;
    return;
  }
  px = 10.0;
  gl_FragDepth = cameraNear() / (t * dot(d, pc.g.fwd));
  o = vec4(finish(c, pc.g.cam + d * t), 1.0);
}
