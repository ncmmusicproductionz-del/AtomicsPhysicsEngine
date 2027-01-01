#version 460
#extension GL_GOOGLE_include_directive : require
// Roads and their embankments: asphalt on the level roadbed, packed earth or grass on the banks, lit like the rest of the
// land. Lane markings are worked out per pixel from the (s, w) vertex attributes, with no extra geometry: solid edge
// lines, dashed centreline, lane-turn arrows from the road rules and crosswalk bars at each junction approach. Junction
// pads carry their per-node marking rule (turn guide arcs, stop bars and a hatched box) in the ROADG pad record, drawn
// here per pixel as well.
#define LAND(p)
#include "shade.glsl"
layout(location = 0) in vec3 vP;
layout(location = 1) in vec3 vN;
layout(location = 2) in float vKind;
layout(location = 3) in vec4 vRoad;
layout(location = 4) in float vSeg;
layout(location = 0) out vec4 o;

// lane arrow glyphs in the (s, w) frame: p is (along travel, left of travel) from the glyph centre
float arrowLine(vec2 p, vec2 a, vec2 b, float halfW, float aa) {
  const vec2 e = b - a;
  const float l2 = max(dot(e, e), 1e-8);
  const float h = clamp(dot(p - a, e) / l2, 0.0, 1.0);
  return 1.0 - smoothstep(halfW - aa, halfW + aa, length(p - (a + e * h)));
}

float arrowTriangle(vec2 p, vec2 a, vec2 b, vec2 c, float aa) {
  const float d0 = ((b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x)) / max(length(b - a), 1e-5);
  const float d1 = ((c.x - b.x) * (p.y - b.y) - (c.y - b.y) * (p.x - b.x)) / max(length(c - b), 1e-5);
  const float d2 = ((a.x - c.x) * (p.y - c.y) - (a.y - c.y) * (p.x - c.x)) / max(length(a - c), 1e-5);
  return smoothstep(-aa, aa, min(d0, min(d1, d2)));
}

float arrowHead(vec2 p, vec2 base, vec2 dir, float halfWid, float len, float aa) {
  const vec2 side = vec2(-dir.y, dir.x);
  return arrowTriangle(p, base + side * halfWid, base - side * halfWid, base + dir * len, aa);
}

// action: 0 left, 1 straight, 2 right, 3 U-turn
float arrowGlyph(vec2 p, float halfLen, float halfH, int action, float aa) {
  const float sw = clamp(halfH * 0.14, 0.035, 0.085);
  const float headHalf = halfH * 0.48;
  const float headLen = clamp(halfH * 0.78, 0.40, 0.78);
  if (action == 1) {  // straight
    const vec2 base = vec2(halfLen - headLen, 0.0);
    float a = arrowLine(p, vec2(-halfLen + 0.08, 0.0), base + vec2(0.04, 0.0), sw, aa);
    return max(a, arrowHead(p, base, vec2(1.0, 0.0), headHalf, headLen, aa));
  }
  if (action == 0 || action == 2) {  // left (+y) or mirrored right (-y)
    const vec2 q = vec2(p.x, action == 0 ? p.y : -p.y);
    const float tipY = halfH * 0.92;
    const float baseY = tipY - headLen;
    const float stemY = -halfH * 0.55;
    const float uB = halfLen - headHalf - 0.10;
    const float uA = max(-halfLen + 0.30, uB - clamp(halfLen * 0.45, 0.35, 0.72));
    const vec2 base = vec2(uB, baseY);
    const vec2 A = vec2(uA, stemY), C = vec2(uB, stemY);
    float a = arrowLine(q, vec2(-halfLen + 0.08, stemY), A, sw, aa);
    vec2 prev = A;
    for (int i = 1; i <= 8; i++) {
      const float t = float(i) / 8.0, u = 1.0 - t;
      const vec2 pt = u * u * A + 2.0 * u * t * C + t * t * base;
      a = max(a, arrowLine(q, prev, pt, sw, aa));
      prev = pt;
    }
    return max(a, arrowHead(q, base, vec2(0.0, 1.0), headHalf, headLen, aa));
  }
  // U-turn: loop around the right side and come back with the head pointing backwards
  const float r = halfH * 0.42;
  const float uC = halfLen - r - 0.18;
  const float uBase = uC - 0.35;
  float a = arrowLine(p, vec2(-halfLen + 0.08, -r), vec2(uC, -r), sw, aa);
  vec2 prev = vec2(uC, -r);
  for (int i = 1; i <= 12; i++) {
    const float th = -0.5 * PI + PI * float(i) / 12.0;
    const vec2 pt = vec2(uC + r * cos(th), r * sin(th));
    a = max(a, arrowLine(p, prev, pt, sw, aa));
    prev = pt;
  }
  a = max(a, arrowLine(p, vec2(uC, r), vec2(uBase, r), sw, aa));
  return max(a, arrowHead(p, vec2(uBase, r), vec2(-1.0, 0.0), headHalf, headLen, aa));
}

// Shared marking-tool renderer for records -10/-11 (lines), -12/-13 (crosswalks), -14/-15 (fillers) and -16/-17 (lane
// arrows). Junction pads pass pad-local coordinates and the pad index as owner; asphalt passes (s, w) segment coordinates
// and 100000 + segment index.
void paintMarkingRecords(vec2 q, int owner, float fade, float grain, inout vec3 paint, inout float paintA) {
  const int ms = int(pc.g.ROADG.d[1].y + 0.5), mc = int(pc.g.ROADG.d[1].z + 0.5);
  for (int k = ms; k < ms + mc;) {
    const vec4 A = pc.g.ROADG.d[2 + 2 * k];
    const vec4 B = pc.g.ROADG.d[3 + 2 * k];
    const int code = int(B.w - 0.5);
    if (code == -10) {  // a line is record -10 (A, B) followed by record -11 (C)
      const vec4 C = pc.g.ROADG.d[2 + 2 * (k + 1)];
      if (int(C.w + 0.5) == owner) {
        const uint c1 = uint(B.x + 0.5), c2 = uint(C.x + 0.5);
        const vec3 col1 = vec3(float((c1 >> 16) & 255u), float((c1 >> 8) & 255u), float(c1 & 255u)) / 255.0;
        const vec3 col2 = vec3(float((c2 >> 16) & 255u), float((c2 >> 8) & 255u), float(c2 & 255u)) / 255.0;
        const vec2 e = A.zw - A.xy;
        const float l2 = max(dot(e, e), 1e-8), len = sqrt(l2);
        const vec2 dir = e / len, nrm = vec2(-dir.y, dir.x);
        const float u = dot(q - A.xy, dir), v = dot(q - A.xy, nrm);
        const float within = step(0.0, u) * step(u, len);
        const int style = int(B.z + 0.5);
        const bool dashed = style == 1 || style == 3;
        const float dashA = (C.y + C.z) > 1e-4 ? step(fract(u / (C.y + C.z)), C.y / (C.y + C.z)) : 1.0;
        const float w = B.y;
        if (style == 0 || style == 1) {
          float a = (1.0 - smoothstep(w * 0.5, w * 0.5 + 0.025, abs(v))) * within * (dashed ? dashA : 1.0) * fade;
          if (a > paintA) { paint = col1; paintA = a; }
        } else {
          const float off = w * 1.8 + 0.05;
          const float a1 = (1.0 - smoothstep(w * 0.5, w * 0.5 + 0.025, abs(v - off))) * within * (dashed ? dashA : 1.0) * fade;
          const float a2 = (1.0 - smoothstep(w * 0.5, w * 0.5 + 0.025, abs(v + off))) * within * (dashed ? dashA : 1.0) * fade;
          if (a1 > paintA) { paint = col1; paintA = a1; }
          if (a2 > paintA) { paint = col2; paintA = a2; }
        }
      }
      k += 2;
    } else if (code == -12) {  // crosswalk A (B) followed by crosswalk B (-13, C)
      const vec4 C = pc.g.ROADG.d[2 + 2 * (k + 1)];
      if (int(C.w + 0.5) == owner) {
        const uint c1 = uint(B.x + 0.5), c2 = uint(C.x + 0.5);
        const vec3 col1 = vec3(float((c1 >> 16) & 255u), float((c1 >> 8) & 255u), float(c1 & 255u)) / 255.0;
        const vec3 col2 = vec3(float((c2 >> 16) & 255u), float((c2 >> 8) & 255u), float(c2 & 255u)) / 255.0;
        const vec2 e = A.zw - A.xy;
        const float l2 = max(dot(e, e), 1e-8), len = sqrt(l2);
        const vec2 dir = e / len, nrm = vec2(-dir.y, dir.x);
        const float u = dot(q - A.xy, dir), v = dot(q - A.xy, nrm);
        const float withinU = step(0.0, u) * step(u, len), withinV = 1.0 - smoothstep(B.y * 0.5, B.y * 0.5 + 0.03, abs(v));
        const int style = int(B.z + 0.5);
        float a = 0.0;
        vec3 col = col1;
        if (style == 0 || style == 1) {
          const float bar = step(fract(u / 0.9), 0.5);
          a = bar * withinU * withinV;
          if (style == 1 && fract(u / 0.9) < 0.25) col = col2;
        } else if (style == 2) {
          const float rail = 1.0 - smoothstep(0.06, 0.09, abs(abs(v) - B.y * 0.35));
          a = rail * withinU;
        } else {
          const float border = 1.0 - smoothstep(0.06, 0.09, abs(abs(v) - B.y * 0.45));
          const float rung = step(fract(u / 0.7), 0.45);
          a = max(border, rung * withinU * withinV);
        }
        a *= fade;
        if (a > paintA) { paint = col; paintA = a; }
      }
      k += 2;
    } else if (code == -14) {  // filler header, followed by vertex records (-15)
      const int cnt = int(A.z + 0.5);
      if (int(A.w + 0.5) == owner && cnt >= 3) {
        bool inside = false;
        for (int e = 0, f = cnt - 1; e < cnt; f = e++) {
          const vec2 P = pc.g.ROADG.d[2 + 2 * (k + 1 + e)].xy;
          const vec2 Q = pc.g.ROADG.d[2 + 2 * (k + 1 + f)].xy;
          if (((P.y > q.y) != (Q.y > q.y)) && (q.x < (Q.x - P.x) * (q.y - P.y) / (Q.y - P.y) + P.x)) inside = !inside;
        }
        if (inside) {
          const uint c = uint(A.y + 0.5);
          const vec3 col = vec3(float((c >> 16) & 255u), float((c >> 8) & 255u), float(c & 255u)) / 255.0;
          const int style = int(A.x + 0.5);
          float a = 1.0;
          if (style == 0) a = step(fract((q.y + abs(q.x) * 0.6) / 0.9), 0.45);
          else if (style == 1) a = step(fract((q.x + q.y) / 0.8), 0.5);
          else if (style == 2) a = max(step(fract(q.x / 0.8), 0.12), step(fract(q.y / 0.8), 0.12));
          else if (style == 3) a = 1.0;
          else if (style == 4) a = 0.75 * (0.75 + 0.25 * step(fract((q.x + q.y) / 0.25), 0.5));
          else a = 0.85 + 0.15 * grain;
          a *= fade;
          if (a > paintA) { paint = col; paintA = a; }
        }
      }
      k += 1 + max(cnt, 0);
    } else if (code == -16) {  // lane arrow header (A, B) followed by terminator (-17, C); owner in C.w
      const vec4 C = pc.g.ROADG.d[2 + 2 * (k + 1)];
      const vec4 D = pc.g.ROADG.d[3 + 2 * (k + 1)];
      if (int(C.w + 0.5) == owner && int(D.w - 0.5) == -17) {
        const int mask = int(A.w + 0.5);
        const int dir = A.z >= 0.0 ? 1 : -1;
        const vec2 d = q - A.xy;
        const vec2 p = vec2(d.x * float(dir), d.y * float(dir));
        const float halfLen = B.x, laneW = B.y;
        int n = 0;
        for (int a = 0; a < 4; a++) if ((mask & (1 << a)) != 0) n++;
        if (n > 0) {
          const float slotW = laneW / float(n);
          const float halfH = min(0.95, slotW * 0.42);
          const float aa = max(px * 0.75, 0.006);
          float alpha = 0.0;
          int slot = 0;
          for (int a = 0; a < 4; a++) {
            if ((mask & (1 << a)) == 0) continue;
            const float cy = (0.5 * float(n - 1) - float(slot)) * slotW;
            alpha = max(alpha, arrowGlyph(vec2(p.x, p.y - cy), halfLen, halfH, a, aa));
            slot++;
          }
          alpha *= fade;
          if (alpha > paintA) { paint = vec3(0.78, 0.78, 0.74); paintA = alpha; }
        }
      }
      k += 2;
    } else {
      k++;
    }
  }
}

// turn guide arc across the middle of a pad from P0 to P2 (quadratic Bezier with its control point at the node)
float guideArc(vec2 q, vec2 P0, vec2 P2) {
  float best = 1e9;
  vec2 prev = P0;
  for (int k = 1; k <= 12; k++) {
    const float tt = float(k) / 12.0, uu = 1.0 - tt;
    const vec2 pt = uu * uu * P0 + tt * tt * P2;
    const vec2 e = pt - prev;
    const float l2 = max(dot(e, e), 1e-9);
    const float h = clamp(dot(q - prev, e) / l2, 0.0, 1.0);
    best = min(best, distance(q, prev + e * h));
    prev = pt;
  }
  return 0.85 * (1.0 - smoothstep(0.07, 0.13, best));
}

void main() {
  px = max(length(dFdx(vP)), length(dFdy(vP))) * pc.g.jit.z;
  vec3 V = normalize(pc.g.cam - vP), N = normalize(vN);
  if (dot(N, V) < 0.0) N = -N;
  float grain = n3(vP * 2.7), fine = n3(vP * 23.0);
  if (vKind > 21.5) {
    // vehicle spawner window drawn in the road pass: 22 panel, 23 border, 24 tile, 25 selected tile,
    // 26 icon light, 27 icon dark, 28 idle accent
    vec3 col = vKind < 22.5 ? vec3(0.035, 0.075, 0.095)
             : vKind < 23.5 ? vec3(0.20, 0.44, 0.50)
             : vKind < 24.5 ? vec3(0.10, 0.22, 0.27)
             : vKind < 25.5 ? vec3(0.957, 0.757, 0.404)
             : vKind < 26.5 ? vec3(0.93, 0.96, 0.94)
             : vKind < 27.5 ? vec3(0.03, 0.06, 0.07)
             : vec3(0.40, 0.58, 0.63);
    o = vec4(col, 1.0);
    return;
  }
  if (vKind > 12.5) {
    // spawn models: 13 boat hull, 14 kayak hull, 15 jet ski hull, 16 dark trim/riders/wheels, 17 wood/paddle, 18 cabin,
    // 19 car paint, 20 truck body, 21 bicycle frame
    vec3 col = vKind < 13.5 ? vec3(0.80, 0.82, 0.85)
             : vKind < 14.5 ? vec3(0.95, 0.47, 0.08)
             : vKind < 15.5 ? vec3(0.08, 0.56, 0.78)
             : vKind < 16.5 ? vec3(0.10, 0.12, 0.15)
             : vKind < 17.5 ? vec3(0.60, 0.39, 0.18)
             : vKind < 18.5 ? vec3(0.88, 0.84, 0.72)
             : vKind < 19.5 ? vec3(0.72, 0.11, 0.09)
             : vKind < 20.5 ? vec3(0.16, 0.32, 0.58)
             : vKind < 21.5 ? vec3(0.86, 0.58, 0.10)
             : vec3(0.66, 0.49, 0.34);
    packLit(N, 1.0);
    o = vec4(finish(col, vP), 1.0);
    return;
  }
  if (vKind > 8.5) {
    // live road tool preview: 9 pending geometry (amber), 10 snap marker (cyan), 11 delete target (red), 12 upgrade target (green)
    vec3 col = vKind < 9.5 ? vec3(1.0, 0.72, 0.12)
             : vKind < 10.5 ? vec3(0.15, 0.85, 1.0)
             : vKind < 11.5 ? vec3(1.0, 0.22, 0.18)
             : vec3(0.25, 0.95, 0.35);
    packLit(N, 1.0);
    o = vec4(finish(col, vP), 1.0);
    return;
  }
  vec3 alb;
  if (vKind < 0.5) alb = mix(vec3(0.082, 0.084, 0.088), vec3(0.125, 0.127, 0.130), 0.7 * grain + 0.3 * fine);
  else if (vKind < 1.5) alb = mix(vec3(0.230, 0.190, 0.130), vec3(0.170, 0.240, 0.105), 0.55 * grain + 0.45 * fine);
  else if (vKind < 3.5) alb = mix(vec3(0.42, 0.41, 0.38), vec3(0.55, 0.54, 0.50), 0.6 * grain + 0.4 * fine);  // retaining wall
  else if (vKind < 4.5) alb = mix(vec3(0.36, 0.35, 0.33), vec3(0.47, 0.46, 0.43), 0.7 * grain + 0.3 * fine);  // pier concrete
  else if (vKind < 5.5) alb = mix(vec3(0.16, 0.16, 0.15), vec3(0.24, 0.23, 0.21), 0.7 * grain + 0.3 * fine);  // tunnel lining
  else if (vKind < 6.5) alb = mix(vec3(0.42, 0.45, 0.47), vec3(0.58, 0.61, 0.63), grain);  // guardrail steel
  else if (vKind < 7.5) alb = mix(vec3(0.24, 0.21, 0.17), vec3(0.33, 0.29, 0.23), 0.6 * grain + 0.4 * fine);  // roadside lot gravel
  else alb = mix(vec3(0.45, 0.09, 0.07), vec3(0.65, 0.18, 0.12), grain);  // traffic car paint
  if (vKind < 0.5 && vRoad.w >= 0.0) {
    const float s = vRoad.x, w = vRoad.y, W = vRoad.z, edgeDist = vRoad.w;
    const float aw = abs(w);
    // crosswalk bars near either end of a segment, hidden outside the junction approach
    const float zone = 1.0 - smoothstep(2.2, 2.4, edgeDist);
    const float bars = step(0.35, edgeDist) * zone * step(fract((w + W) / 0.9), 0.5);
    // solid edge lines, faded out through the crosswalk
    const float edge = (1.0 - zone) * (1.0 - smoothstep(0.055, 0.075, abs(aw - (W - 0.22))));
    // lane boundaries and centre lines come from marking-tool line records owned by this segment (s, w coordinates)
    vec3 paint = vec3(0.0);
    float paintA = 0.0;
    paintMarkingRecords(vec2(s, w), 100000 + int(vSeg + 0.5), 1.0 - zone, grain, paint, paintA);
    const float wear = 0.82 + 0.18 * grain;
    alb = mix(alb, vec3(0.70, 0.70, 0.67) * wear, bars);
    alb = mix(alb, vec3(0.78, 0.78, 0.74) * wear, edge);
    alb = mix(alb, paint * wear, clamp(paintA, 0.0, 1.0));
  } else if (vKind < 0.5 && vRoad.w < -1.5) {
    // junction pad: vRoad = (local pad x, local pad z, pad header record index, -2). The pad record holds the node's
    // marking rule; arm records follow the polygon vertices. Everything is drawn procedurally here.
    const int hdr = int(vRoad.z + 0.5);
    const vec4 h0 = pc.g.ROADG.d[2 + 2 * hdr];
    const vec4 h1 = pc.g.ROADG.d[3 + 2 * hdr];
    const int polyN = int(h0.z + 0.5);
    const int packed = int(h0.w + 0.5);
    const int marks = packed & 255;
    const int armN = (packed >> 8) & 255;
    const float laneW = h1.y;
    const vec2 q = vRoad.xy;
    float white = 0.0, yellow = 0.0;
    // arm records: (outward dir x, z, half width, -3), (distance to pad edge, leaving lanes, approaching lanes, -3)
    // Lanes keep right: approaching lanes sit on the +side of the outward arm direction, leaving lanes on -side.
    const int arm0 = hdr + 1 + polyN;
    for (int a = 0; a < armN; a++) {
      const vec4 A = pc.g.ROADG.d[2 + 2 * (arm0 + a)];
      const vec4 B = pc.g.ROADG.d[3 + 2 * (arm0 + a)];
      const vec2 dir = normalize(A.xy);
      const vec2 side = vec2(-dir.y, dir.x);
      const float u = dot(q, dir), t = dot(q, side);
      const int leaveA = int(B.y + 0.5), appA = int(B.z + 0.5);
      const float hwA = A.z, lwA = 2.0 * hwA / float(max(leaveA + appA, 1));
      if ((marks & 2) != 0 && appA > 0) {
        // stop bar across the approaching lanes only, near where the pad ends on that side of the arm
        const float su = max(B.x - 0.9, 0.0);
        const float bar = 1.0 - smoothstep(0.10, 0.17, abs(u - su));
        const float inner = hwA - float(appA) * lwA;
        const float band = smoothstep(inner - 0.04, inner + 0.04, t) * (1.0 - smoothstep(hwA - 0.04, hwA + 0.04, t));
        white = max(white, bar * band);
      }
      if ((marks & 1) != 0) {
        // turn guide arcs between this arm and every later arm: approaching lanes connect to leaving lanes
        for (int b = a + 1; b < armN; b++) {
          const vec4 C = pc.g.ROADG.d[2 + 2 * (arm0 + b)];
          const vec4 D = pc.g.ROADG.d[3 + 2 * (arm0 + b)];
          const vec2 dirB = normalize(C.xy), sideB = vec2(-dirB.y, dirB.x);
          const int leaveB = int(D.y + 0.5), appB = int(D.z + 0.5);
          const float hwB = C.z, lwB = 2.0 * hwB / float(max(leaveB + appB, 1));
          const int maxK = max(appA, appB);
          for (int k = 0; k < maxK; k++) {
            if (k < appA && leaveB > 0) {  // arm A approaching -> arm B leaving
              const int j = min(k, leaveB - 1);
              const vec2 P0 = dir * (B.x * 0.55) + side * (hwA - (float(k) + 0.5) * lwA);
              const vec2 P2 = dirB * (D.x * 0.55) + sideB * (-(hwB - (float(j) + 0.5) * lwB));
              yellow = max(yellow, guideArc(q, P0, P2));
            }
            if (k < appB && leaveA > 0) {  // arm B approaching -> arm A leaving
              const int j = min(k, leaveA - 1);
              const vec2 P0 = dirB * (D.x * 0.55) + sideB * (hwB - (float(k) + 0.5) * lwB);
              const vec2 P2 = dir * (B.x * 0.55) + side * (-(hwA - (float(j) + 0.5) * lwA));
              yellow = max(yellow, guideArc(q, P0, P2));
            }
          }
        }
      }
    }
    if ((marks & 4) != 0) {
      // hatched box in the middle of the junction
      const float box = max(laneW * 1.15, 1.0), boxD = max(abs(q.x), abs(q.y));
      const float border = 1.0 - smoothstep(0.10, 0.16, abs(boxD - box));
      const float inner = 1.0 - smoothstep(box - 0.22, box - 0.14, boxD);
      const float stripes = step(fract((q.x + q.y) / 0.85), 0.30);
      yellow = max(yellow, max(border, 0.9 * inner * stripes));
    }
    const float wear = 0.82 + 0.18 * grain;
    alb = mix(alb, vec3(0.78, 0.78, 0.74) * wear, clamp(white, 0.0, 1.0));
    alb = mix(alb, vec3(0.80, 0.66, 0.20) * wear, clamp(yellow, 0.0, 1.0));
    // editable marking graph records appended after the terrain samples: lines, crosswalks and pattern fillers
    const int padIndex = (packed >> 16) & 65535;
    vec3 paint = vec3(0.0);
    float paintA = 0.0;
    paintMarkingRecords(q, padIndex, 1.0, grain, paint, paintA);
    alb = mix(alb, paint * wear, clamp(paintA, 0.0, 1.0));
  }
  float sun = max(dot(N, pc.g.sun), 0.0);
  if (sun > 0.0) sun *= sunVisible(vP.xz, vP.y, -1);
  packLit(N, sun);
  cloudy = cloudLight(vP);
  o = vec4(finish(alb / PI * (sunlight() * sun + ambient() * (0.6 + 0.4 * N.y)), vP), 1.0);
}
