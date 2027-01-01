#version 460
#extension GL_GOOGLE_include_directive : require
// One square per flying particle, turned to the camera and drawn out along its path.
#include "common.glsl"
layout(location = 0) out vec2 vQ;
layout(location = 1) out flat int vI;
layout(location = 2) out flat float vKind;
layout(location = 3) out vec3 vP;
layout(location = 4) out flat float vR;
layout(location = 5) out flat float vA;
layout(location = 6) out flat vec3 vC;

void main() {
  int i = gl_InstanceIndex, k = gl_VertexIndex;
  vec4 p = pc.g.PT.d[2 * i], v = pc.g.PT.d[2 * i + 1];
  vQ = vec2(0.0);
  vI = i;
  vKind = p.w;
  vP = p.xyz;
  vR = 0.0;
  vA = 0.0;
  vC = p.xyz;
  gl_Position = vec4(0, 0, 0, 1);
  if (p.w < 0.5) return;
  // old dust is widest and hardly to be seen any more: it cost the most of all
  if (p.w > 5.9 && v.w < 0.14 * dustLife(uint(i))) return;
  vec3 d = p.xyz - pc.g.cam, w = v.xyz;
  float h = hash3(ivec2(i, 1), 2).x, age = 1.0 - v.w / dustLife(uint(i)),
        r = p.w > 5.9   ? 0.06 + 0.42 * sqrt(clamp(age, 0.0, 1.0)) * (0.6 + 0.6 * h)
            : p.w < 1.5 ? 0.030 + 0.045 * h * h
                        : 0.018 + 0.014 * h + (p.w > 2.5 ? 0.016 * h * h : 0.0);
  if (p.w < 5.9 && fract(p.w) > 0.3 && fract(p.w) < 0.45 && v.w > 1e-3) r *= 2.4;
  vec3 f = normalize(d), along = w - f * dot(w, f);
  float l = length(along);
  along = l > 1e-3 ? along / l : pc.g.up;
  vec3 side = cross(f, along);
  vQ = vec2(k == 1 || k == 2 || k == 4 ? 1.0 : -1.0, k == 2 || k == 4 || k == 5 ? 1.0 : -1.0);
  // a puff of dust is a ball: the square has to cover it from close by, too
  float cover = p.w < 5.9 ? r : dot(d, d) > 1.44 * r * r ? r / sqrt(1.0 - r * r / dot(d, d)) : 1.9 * r;
  vP = p.xyz + side * vQ.x * cover + along * vQ.y * (cover + (p.w > 5.9 ? 0.0 : 0.006 * l));
  vR = r;
  vA = age;
  vec3 e = vP - pc.g.cam;
  gl_Position = shifted(vec4(dot(e, pc.g.right) * pc.g.fx, -dot(e, pc.g.up) * pc.g.fy, cameraNear(), dot(e, pc.g.fwd)));
}
