#version 460
#extension GL_GOOGLE_include_directive : require
// One square per power or blast that can be seen. Round things face the camera, beams and trails lie along their line, and what
// you are inside of covers the picture.
#include "common.glsl"
#include "blast.glsl"
layout(location = 0) out vec2 vQ;
layout(location = 1) out vec3 vP;
layout(location = 2) out flat int vI;

void main() {
  int i = gl_InstanceIndex, k = gl_VertexIndex;
  vec4 A = pc.g.powA[i], B = pc.g.powB[i], C = pc.g.powC[i];
  int kind = int(A.w);
  vec2 q = vec2(k == 1 || k == 2 || k == 4 ? 1.0 : -1.0, k == 2 || k == 4 || k == 5 ? 1.0 : -1.0);
  vQ = q;
  vI = i;
  if (kind == 29 && C.w > 0.5) A.xyz = pc.g.ST.d[0].xyz;  // where you look in this very picture, not in the last one
  vP = A.xyz;
  gl_Position = vec4(0, 0, 0, 1);
  if (B.z < 0.0) return;
  if (kind == 22 || kind == 23 || kind == 24) {
    vec3 a = A.xyz - pc.g.cam, b = C.xyz - pc.g.cam;
    float za = dot(a, pc.g.fwd), zb = dot(b, pc.g.fwd);
    if (za < 0.12 && zb < 0.12) return;
    if (za < 0.12) a = mix(a, b, (0.12 - za) / (zb - za));
    else if (zb < 0.12) b = mix(b, a, (0.12 - zb) / (za - zb));
    vec3 m = q.y < 0.0 ? a : b, side = normalize(cross(b - a, m) + 1e-6);
    float w = B.x * (kind == 22 ? 4.0 : kind == 23 ? 1.0 : 2.6), least = (kind == 22 && B.y < 0.5 ? 4.5 : 2.5) * length(m) / (pc.g.fy * pc.g.res.y);
    if (kind == 24 && q.y < 0.0) m += normalize(a - b) * w;
    vP = pc.g.cam + m + side * q.x * max(kind == 22 ? min(w, (B.y < 0.5 ? 0.0105 : 0.018) * length(m)) : w, least);
    vec3 e = vP - pc.g.cam;
    gl_Position = shifted(vec4(dot(e, pc.g.right) * pc.g.fx, -dot(e, pc.g.up) * pc.g.fy, cameraNear(), dot(e, pc.g.fwd)));
    return;
  }
  float R = B.x, h = kind == 1                ? 5.0 * R
                     : kind == 2              ? 3.2 * R
                     : kind >= 4 && kind <= 6 ? 1.03 * R
                     : kind == 21             ? R * (1.0 + 9.0 * B.z / B.w)
                     : kind == 26             ? R
                     : kind == 29             ? 1.15 * R + 0.02
                                              : 0.0;
  vec3 c = A.xyz + vec3(0, kind == 2 ? 2.2 * R : 0.0, 0);
  if (kind == 20 || kind == 25 || kind == 27 || kind == 28) {
    vec4 all = blastBall(A, B);
    c = all.xyz;
    h = all.w;
  }
  if (h <= 0.0) return;
  vec3 d = c - pc.g.cam;
  float l = length(d);
  if (l < 1.5 * h) {
    float w = 0.4;
    vP = pc.g.cam + pc.g.fwd + pc.g.right * q.x / pc.g.fx - pc.g.up * q.y / pc.g.fy;
    gl_Position = vec4(q * w, cameraNear(), w);
    return;
  }
  vec3 f = d / l, x = normalize(cross(f, vec3(1e-4, 1, 1e-4))), y = cross(x, f);
  float grow = 1.0 / sqrt(max(1.0 - h * h / (l * l), 0.1));
  vP = c + (x * q.x + y * q.y) * h * grow;
  vec3 e = vP - pc.g.cam;
  float z = dot(e, pc.g.fwd);
  gl_Position = shifted(vec4(dot(e, pc.g.right) * pc.g.fx, -dot(e, pc.g.up) * pc.g.fy, cameraNear(), z));
}
