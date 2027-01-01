#version 460
#extension GL_GOOGLE_include_directive : require
// A handful of drops in a little mist, or a pinch of sand.
#include "shade.glsl"
#include "gas.glsl"
layout(location = 0) in vec2 vQ;
layout(location = 1) in flat int vI;
layout(location = 2) in flat float vKind;
layout(location = 3) in vec3 vP;
layout(location = 4) in flat float vR;
layout(location = 5) in flat float vA;
layout(location = 6) in flat vec3 vC;
layout(location = 0) out vec4 o;

void main() {
  cloudy = cloudLight(vP);
  if (vKind > 5.9) {  // a puff of dust: thick where it starts, then thin and wide
    vec3 d = normalize(vP - pc.g.cam);
    float m = (vKind - 6.0), lit, at, od = puffGas(vC, vR, d, vec3(float(vI) * 3.1, float(vI) * 1.7, 0.0), 0.6 * vA, 4, lit, at),
          a = (1.0 - exp(-1.5 * od)) * smoothstep(0.0, 0.06, vA) * raised(1.0 - clamp(vA / 0.86, 0.0, 1.0), 1.4) *
              (vKind > 6.92 ? 0.65 : 0.45);
    if (a < 0.004) {
      discard;
      return;
    }
    vec3 c = m > 0.92   ? vec3(0.85)
             : m < 0.1  ? (mix(vec3(0.62, 0.50, 0.35), vec3(0.82, 0.86, 0.92),
                               max(snowHere(vP.y - PL.sea), smoothstep(0.4, 0.7, PL.clime.w))))
             : m < 0.45 ? vec3(0.36, 0.26, 0.17)
                        : vec3(0.42, 0.39, 0.35);
    if (LUNA) c = PL.falls.w == 2 ? vec3(0.80, 0.86, 0.93)
                    : PL.falls.w == 3 ? vec3(0.13, 0.115, 0.105)
                    : PL.solid.x == 2 ? vec3(0.80, 0.70, 0.45)
                    : PL.solid.x == 3 ? vec3(0.52, 0.28, 0.17)
                    : PL.solid.x > 0  ? vec3(0.40, 0.38, 0.35)
                                      : vec3(0.24);
    px = 0.5;  // the shadows of trees and hills; those of single dunes cost much and do not show in a puff
    float sun = sunVisible(vC.xz, vC.y, -1);
    px = 0.05;
    o = veiled(vec4(finish(c / PI * (sunlight() * sun * lit + ambient()), pc.g.cam + d * at), a));
    return;
  }
  float far_ = distance(vP, pc.g.cam);
  if (roomAlong((vP - pc.g.cam) / far_) < far_ - 0.01) {
    discard;
    return;
  }
  px = max(length(dFdx(vP)), length(dFdy(vP))) * pc.g.jit.z;
  bool water = vKind < 1.5;
  float n = water ? 3.5 : 3.0;
  vec2 g = (vQ + 1.0) * n;
  ivec2 c = ivec2(floor(g));
  vec3 h = hash3(c + ivec2(vI * 7, vI), 12);
  float r = water ? 0.07 + 0.22 * h.z * h.z * h.z : 0.10 + 0.15 * h.z, edge = max(px / vR * n, 0.03);
  vec2 d = fract(g) - mix(vec2(r), vec2(1.0 - r), h.xy);
  float l = length(d), q = dot(vQ, vQ),
        drop = (1.0 - smoothstep(r - edge, r + edge, l)) * step(q, 1.0) * min(1.0, (r / edge) * (r / edge));
  vec3 S = pc.g.sun, sun = sunlight(), amb = ambient(), col;
  float a = drop;
  if (water) {
    col = vec3(0.85) / PI * (sun * (0.35 + 0.3 * max(S.y, 0.0)) + amb);
    col += sun * 0.5 * smoothstep(0.35, 0.0, length(d - vec2(0.3, -0.3) * r) / r) * drop;
    a = max(drop * 0.7, exp(-3.0 * q) * 0.13 * step(q, 1.0));
  }
  // splinters of ice
  else if (vKind > 2.15 && vKind < 2.25) {
    col = mix(vec3(0.46, 0.62, 0.70), vec3(0.86, 0.93, 0.97), h.y) / PI * (sun * 0.7 + amb) + sun * 2.5 * step(0.93, h.x);
    a *= 0.85;
  } else
    col = (vKind < 2.5   ? (mix(vec3(0.60, 0.47, 0.31), SNOWC, max(snowHere(vP.y - PL.sea), smoothstep(0.4, 0.7, PL.clime.w))))
           : vKind < 3.5 ? DIRT
           : fract(vKind) > 0.55 && fract(vKind) < 0.75 ? mix(vec3(0.36, 0.25, 0.14), vec3(0.62, 0.48, 0.30), h.x)
           : vKind < 4.5                                ? mix(vec3(0.24, 0.23, 0.22), vec3(0.42, 0.38, 0.33), h.x)
                                                        : mix(DIRT, MOSS, step(0.45, h.x))) *
          (0.7 + 0.6 * h.y) / PI * (sun * 0.7 * sunVisible(vP.xz, vP.y, -1) + amb);
  if (LUNA && !water) {
    float g = dot(col, vec3(0.3, 0.6, 0.1));
    col = PL.falls.w == 2 ? vec3(1.6, 2.0, 2.4) * g
          : PL.falls.w == 3 ? vec3(0.36, 0.32, 0.30) * g
          : PL.solid.x == 2 ? vec3(0.80, 0.70, 0.45) * g
          : PL.solid.x == 3 ? vec3(0.62, 0.32, 0.18) * g
          : PL.solid.x > 0  ? vec3(0.48, 0.46, 0.42) * g
                            : vec3(g * 0.55);
  }
  // red hot
  if (!water && fract(vKind) > 0.3 && fract(vKind) < 0.45) { col += vec3(9.0, 2.4, 0.35) * (0.5 + 0.8 * h.y); }
  if (a < 0.01) {
    discard;
    return;
  }
  o = veiled(vec4(finish(col, vP), a));
}
