#version 460
#extension GL_GOOGLE_include_directive : require
// Rock strata and ore veins inside a tunnel, lit by one local player light at the eye and a small ambient term.
#include "common.glsl"
layout(location = 0) in vec3 vCol;
layout(location = 1) in vec3 vPos;
layout(location = 2) in vec3 vN;
layout(location = 3) in float vW;
layout(location = 0) out vec4 o;

void main() {
  vec3 N = normalize(vN);
  vec3 toLamp = pc.g.tunnelLamp.xyz - vPos;
  float d = length(toLamp);
  vec3 L = d > 1e-4 ? toLamp / d : vec3(0.0, 1.0, 0.0);
  float att = clamp(1.0 - d / 7.0, 0.0, 1.0);
  att *= att;
  float diff = max(dot(N, L), 0.0);
  float up = 0.5 + 0.5 * N.y;
  float k = att * pc.g.tunnelLamp.w;
  vec3 col = vCol * (0.16 + 0.10 * up + k * (1.35 * diff + 0.25 * up));
  o = vec4(col, 1.0);
  gl_FragDepth = clamp(cameraNear() / max(vW, 1e-4), 0.0, 1.0);
}
