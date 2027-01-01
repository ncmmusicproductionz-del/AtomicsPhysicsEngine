#version 460
#extension GL_GOOGLE_include_directive : require
// Roads, embankments and junction patches: three vec4 per vertex in ROADV (local chart x, height - datum, local chart z,
// kind; normal xyz, lateral distance; arc length s, lateral offset w, half width, distance to segment end), a triangle
// list built by road.h. No vertex buffers are bound.
#include "common.glsl"
layout(location = 0) out vec3 vP;
layout(location = 1) out vec3 vN;
layout(location = 2) out float vKind;
layout(location = 3) out vec4 vRoad;  // s, w, half width, distance to the nearest segment end (negative: no markings)
layout(location = 4) out float vSeg;   // segment index for asphalt lane-marking records

void main() {

  const int v = gl_VertexIndex;
  const vec4 a = pc.g.ROADV.d[3 * v];
  const vec4 b = pc.g.ROADV.d[3 * v + 1];
  const vec4 c = pc.g.ROADV.d[3 * v + 2];
  const vec3 P = placeAt(a.xz, a.y);
  const vec3 rel = P - pc.g.cam;
  vP = P;
  vN = b.xyz;
  vKind = a.w;
  vRoad = c;
  vSeg = b.w;
  gl_Position = shifted(vec4(dot(rel, pc.g.right) * pc.g.fx, -dot(rel, pc.g.up) * pc.g.fy, cameraNear(), dot(rel, pc.g.fwd)));
}
