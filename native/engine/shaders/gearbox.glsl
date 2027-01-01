// A box round each thing of the survival game (pc.g.GEAR), turned and sized as it is. gear.frag looks for the thing itself in
// it. pc.k = 1: what you hold in your hands.
#include "common.glsl"
#include "horizon.glsl"
#define GEAR_BOXES
#include "gear_family.glsl"
layout(location = 0) out vec3 vP;
layout(location = 1) out flat int vI;

vec3 turnedBy(vec4 q, vec3 v) { return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v); }

void main() {
  Thing o = pc.g.GEAR.d[gl_InstanceIndex];
  int kind = int(o.kind);
  if (kindFamily(kind) != FAMILY) {
    gl_Position = vec4(0.0);
    return;
  }
  vec3 low, high;
  kindBounds(kind, o.pose, low, high);
  vec3 h = 0.5 * (high - low), mid = 0.5 * (low + high);
  vec4 q = normalize(o.turn);
  bool held = pc.k == 1u, cave = pc.g.GEAR.inCave == 1u;
  vec3 base = o.at;
  if (!held && !cave) {
    vec2 far = o.at.xz - pc.g.cam.xz;
    base.y -= dot(far, far) / (2.0 * PL.R);
  }
  // not drawn: behind you, beside the picture, under a pixel and a half, or behind a hill
  vec3 v = base + turnedBy(q, mid * o.size) - pc.g.cam;
  float r = length(h) * o.size, z = dot(v, pc.g.fwd);
  bool out_ = z < -r || abs(dot(v, pc.g.right)) * pc.g.fx - z > r * sqrt(1.0 + square(pc.g.fx)) ||
              abs(dot(v, pc.g.up)) * pc.g.fy - z > r * sqrt(1.0 + square(pc.g.fy)) ||
              r * pc.g.fy * pc.g.res.y < 1.5 * pc.g.jit.z * max(z, 0.02);
  if (!out_ && !held && !cave && dot(v, v) > 144.0)
    out_ = behindHill(o.at, high.y * o.size, length(h.xz) * o.size);
  if (out_) {
    gl_Position = vec4(0.0);
    return;
  }
  int f = gl_VertexIndex / 6, k = gl_VertexIndex % 6;
  vec2 c = vec2(k == 1 || k == 2 || k == 4, k == 2 || k == 4 || k == 5) * 2.0 - 1.0;
  if ((f & 1) == 1) c = c.yx;
  float s = (f & 1) == 1 ? 1.0 : -1.0;
  vec3 x = f < 2 ? vec3(s, c) : f < 4 ? vec3(c.y, s, c.x) : vec3(c, s);
  vP = base + turnedBy(q, (mid + x * h) * o.size);
  vI = gl_InstanceIndex;
  vec3 w = vP - pc.g.cam;
  // every face says it is as near as the nearest of the thing can be: gear.frag only ever goes farther (depth_less), so the
  // card may drop what is hidden before asking it
  float deep_ = r;
#if FAMILY != 0
  // how far the box itself reaches towards you, not the ball round it: a wall you face is thin
  deep_ = dot(abs(vec3(dot(turnedBy(q, vec3(1.0, 0.0, 0.0)), pc.g.fwd), dot(turnedBy(q, vec3(0.0, 1.0, 0.0)), pc.g.fwd),
                       dot(turnedBy(q, vec3(0.0, 0.0, 1.0)), pc.g.fwd))), h) * o.size + 0.004;
#endif
  float along = dot(w, pc.g.fwd), nearest = max(z - deep_, 0.016);
  gl_Position = shifted(vec4(dot(w, pc.g.right) * pc.g.fx, -dot(w, pc.g.up) * pc.g.fy, along * cameraNear() / nearest, along));
}
