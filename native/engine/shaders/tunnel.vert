#version 460
#extension GL_GOOGLE_include_directive : require
// Tunnel walls: three vec4 per vertex in TUNV (place in local chart metres and height over the sea, inward normal,
// rock/ore colour). The mesh is a triangle list built by the sandbox bridge; no vertex buffers are bound.
#include "common.glsl"
layout(location = 0) out vec3 vCol;
layout(location = 1) out vec3 vPos;
layout(location = 2) out vec3 vN;
layout(location = 3) out float vW;

void main() {
  int i = gl_VertexIndex * 3;
  vec4 p = pc.g.TUNV.d[i];
  vec4 n = pc.g.TUNV.d[i + 1];
  vec4 c = pc.g.TUNV.d[i + 2];
  vec3 v = placeAt(p.xz, p.y) - pc.g.cam;
  vPos = p.xyz;
  vN = n.xyz;
  vCol = c.rgb;
  vW = dot(v, pc.g.fwd);
  gl_Position = shifted(vec4(dot(v, pc.g.right) * pc.g.fx, -dot(v, pc.g.up) * pc.g.fy, cameraNear(), vW));
}
