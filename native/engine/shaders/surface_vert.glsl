// The only geometry in the scene: a fan of rings round the camera, spaced so triangles stay about equal on screen, from
// under your feet to the horizon. Each vertex reads the top surface (sand, or the water on it). No cracks, no LOD seams.
#extension GL_EXT_control_flow_attributes : require
#define LAND(p)  // height() asks
#include "view.glsl"
layout(location = 0) out vec2 vP;
layout(location = 1) out vec2 vR;
#include "rings.glsl"

void main() {
  int ring = ringOf(gl_InstanceIndex + (gl_VertexIndex & 1)), sg = segOf(gl_VertexIndex >> 1, ring);
  float a = pc.g.azMid + pc.g.azHalf * (2.0 * float(sg) / float(SEG) - 1.0), r = radius(ring);
  footG = max(DX, 0.6 * max(radius(ring + 1) - r, r * 2.0 * pc.g.azHalf / float(SEG)));
  vec2 p = pc.g.cam.xz + r * vec2(sin(a), cos(a));
  float y = pc.k == 0u ? uintBitsToFloat(pc.g.TSH.d[2097152 + sg + (SEG + 1) * ring])
                       : heightOver(p, vec2(sin(a), cos(a)), r, radius(ring + 1) - r);
  vR = r * vec2(sin(a), cos(a));
#ifdef COARSE  // open water a few metres away: one colour for two pixels side by side. Its ripples never show it, and water is
               // the dearest thing to draw
  float wet = inWin(p) ? bil(pc.g.DS, p).x : -1.0;
  gl_PrimitiveShadingRateEXT =
      pc.g.opt[5].w > 0.5 && r > 2.5 && r < 90.0 && y - wet > 0.06 && pc.k == 0u ? gl_ShadingRateFlag2HorizontalPixelsEXT : 0;
#endif
  vec3 v = placeAt(p, y) - pc.g.cam;
  vP = p;
  if (pc.k == 0u && r < 2.0 && portalAt(p)) {  // a tunnel mouth: the surface collapses here and leaves the entrance open
    gl_Position = vec4(0.0);
    return;
  }
  // reversed depth (near = 1 m, far = 0), no far plane
  gl_Position = shifted(vec4(dot(v, pc.g.right) * pc.g.fx, -dot(v, pc.g.up) * pc.g.fy, cameraNear(), dot(v, pc.g.fwd)));
}
