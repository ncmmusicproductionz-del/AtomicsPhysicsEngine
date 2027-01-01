#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
// A box round each of the props near you. prop.frag looks for the prop itself in it.
#include "common.glsl"
#include "props.glsl"
#include "horizon.glsl"
layout(location = 0) out vec3 vP;
layout(location = 1) out flat int vI;

void main() {
  Prop o = propOf(gl_InstanceIndex);
  vec3 b = propBox(o.what);
  if (behindHill(o.at, b.y, length(b.xz))) {  // the land hides it
    gl_Position = vec4(0.0);
    return;
  }
  int f = gl_VertexIndex / 6, k = gl_VertexIndex % 6;
  vec2 c = vec2(k == 1 || k == 2 || k == 4, k == 2 || k == 4 || k == 5) * 2.0 - 1.0;
  if ((f & 1) == 1) c = c.yx;
  float s = (f & 1) == 1 ? 1.0 : -1.0;
  vec3 x = f < 2 ? vec3(s, c) : f < 4 ? vec3(c.y, s, c.x) : vec3(c, s);
  x = vec3(x.x * b.x, x.y > 0.0 ? b.y : -0.8, x.z * b.z);
  vP = o.at + propOut(o, x);
  vec2 far = o.at.xz - pc.g.cam.xz;
  vP.y -= dot(far, far) / (2.0 * PL.R);
  vI = gl_InstanceIndex;
  vec3 v = vP - pc.g.cam;
  gl_Position = shifted(vec4(dot(v, pc.g.right) * pc.g.fx, -dot(v, pc.g.up) * pc.g.fy, cameraNear(), dot(v, pc.g.fwd)));
}
