#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
// The props (props.glsl): a ray walks to the nearest matter of the formula, and what it meets is coloured by what it is made of.
#define LAND(p)  // nothing here asks what grows
#include "shade.glsl"
#include "props.glsl"
layout(location = 0) in vec3 vP;
layout(location = 1) in flat int vI;
layout(location = 0) out vec4 o;

// stones laid in rows: how deep the joint is here, and a number for the stone
float courses(vec2 u, vec2 size, out float id) {
  float row = floor(u.y / size.y);
  u.x += 0.5 * size.x * mod(row, 2.0) + 0.3 * size.x * hash3(ivec2(int(row), 7), 971).x;
  vec2 c = floor(u / size), f = (u / size - c) * size, e = min(f, size - f);
  id = hash3(ivec2(c), 972).x;
  return smoothstep(0.0, 0.018, min(e.x, e.y) - 0.006);
}

void main() {
  Prop is = propOf(vI);
  vec3 D = normalize(vP - pc.g.cam), b = propBox(is.what);
  vec2 far2 = is.at.xz - pc.g.cam.xz;
  vec3 base = is.at - vec3(0.0, dot(far2, far2) / (2.0 * PL.R), 0.0), c = propIn(is, pc.g.cam - base), d = propIn(is, D);
  // through the box: from where it goes in to where it comes out
  vec3 lo = (vec3(-b.x, -0.8, -b.z) - c) / d, hi = (b - c) / d, a0 = min(lo, hi), a1 = max(lo, hi);
  float t = max(max(a0.x, max(a0.y, a0.z)), 0.02), end = min(a1.x, min(a1.y, a1.z));
  // the box has two faces on this ray, one is enough
  bool outer = distance(vP, pc.g.cam) < 0.5 * (t + end),
       within = all(lessThan(abs(c - vec3(0.0, 0.5 * b.y - 0.4, 0.0)), vec3(b.x, 0.5 * b.y + 0.4, b.z)));
  if (outer && !within) {
    discard;
    return;
  }
  float pixel = pc.g.jit.z / (pc.g.fy * pc.g.res.y * 0.5), dist = 1.0;
  [[dont_unroll]] for (int i = 0; i < 110 && t < end; i++) {
    dist = propTo(is.what, c + d * t, is.t);
    if (dist < 0.0006 + 0.5 * pixel * t) break;
    t += dist * 0.92;
  }
  if (t >= end || dist > 0.01 + 2.0 * pixel * t) {
    discard;
    return;
  }
  vec3 x = c + d * t, n = vec3(0.0), S = propIn(is, pc.g.sun);
  int made = propPart;
  px = pixel * t;
  float e = max(0.0012, 0.6 * px);
  [[dont_unroll]] for (int k = 0; k < 4; k++) {
    vec3 h = vec3(k == 0 || k == 3 ? 1.0 : -1.0, k == 1 || k == 3 ? 1.0 : -1.0, k == 2 || k == 3 ? 1.0 : -1.0);
    n += h * propTo(is.what, x + e * h, is.t);
  }
  n = normalize(n);

  // ---- light: the thing's own shadow, softer the farther what throws it, and how open the place is
  float sun = max(dot(n, S), 0.0), open = 1.0;
  if (sun > 0.0) {
    float s = 0.02 + 2.0 * px, w = 1.0;
    [[dont_unroll]] for (int i = 0; i < 48 && s < 14.0 && w > 0.01; i++) {
      float q = propTo(is.what, x + n * (0.008 + px) + S * s, is.t);
      w = min(w, 0.5 + 26.0 * q / s);
      s += clamp(q, 0.02, 1.5);
    }
    w = clamp(w, 0.0, 1.0);
    sun *= w * w * (3.0 - 2.0 * w);
  }
  [[dont_unroll]] for (int i = 1; i <= 4; i++) {
    float s = 0.05 * float(i * i);
    open -= 0.42 * max(s - propTo(is.what, x + n * s, is.t), 0.0) / s / float(i);
  }
  open = clamp(open, 0.15, 1.0) * (0.55 + 0.45 * smoothstep(0.0, 0.7, x.y));

  // ---- what it is made of. u: round it and up, for whatever is laid in rows
  float r = max(length(x.xz), 0.3), id, joint = 1.0, bump = 0.0, gloss = 0.03, fine = clamp(1.6 - px / 0.006, 0.0, 1.0);
  vec2 u = is.what == IGLOO ? vec2(bearing(x.z, x.x) * 1.7, asin(clamp(x.y / 1.85, -1.0, 1.0)) * 1.7)
                            : vec2(bearing(x.z, x.x) * r, x.y);
  if (is.what == IGLOO && x.x > 1.45) u = vec2(bearing(x.y, x.z) * 0.9, x.x);
  vec3 w = x + 3.0 * float(is.what) + is.yaw, alb, glow = vec3(0.0);
  float cloud = n3(w * 1.7), grain = n3(w * 38.0), damp = smoothstep(0.7, 0.0, x.y + 0.5 * cloud);
  if (made == GRANITE) {
    if (is.what == WELL || is.what == MILL || is.what == LIGHTHOUSE) joint = courses(u, vec2(0.34, 0.21), id);
    alb = mix(vec3(0.150, 0.145, 0.138), vec3(0.265, 0.258, 0.245), 0.6 * cloud + 0.4 * grain) * (0.88 + 0.24 * n3(w * 7.0));
    alb = mix(alb, vec3(0.44, 0.42, 0.40), 0.5 * step(0.74, n3(w * 160.0)) * fine);
    bump = 0.6 * grain + 0.4 * n3(w * 9.0);
    // lichen, and moss where it stays wet
    alb = mix(alb, vec3(0.235, 0.250, 0.170), 0.65 * smoothstep(0.62, 0.74, n3(w * 5.3)));
    alb = mix(alb, vec3(0.060, 0.090, 0.024) * (0.7 + 0.6 * grain),
              (1.0 - PL.clime.x) * smoothstep(0.55, 0.85, 0.5 * n.y + 0.6 * n3(w * 3.1) + 0.45 * damp));
  } else if (made == LACQUER) {
    alb = mix(vec3(0.430, 0.052, 0.022), vec3(0.560, 0.095, 0.035), cloud);
    float worn = smoothstep(0.66, 0.78, 0.7 * n3(w * vec3(9.0, 2.2, 9.0)) + 0.3 * grain + 0.12 * damp);
    alb = mix(alb, vec3(0.190, 0.140, 0.105), 0.8 * worn);
    gloss = 0.30 * (1.0 - worn);
  } else if (made == PLANK || made == TARRED) {
    vec3 q = is.what == BOAT || is.what == LANTERN ? w.yxz : w;  // along the boards
    float line = n3(q * vec3(46.0, 1.8, 46.0)), wide = n3(q * vec3(11.0, 0.7, 11.0));
    alb = made == PLANK ? mix(vec3(0.130, 0.098, 0.070), vec3(0.300, 0.255, 0.205), 0.55 * line + 0.45 * wide)
                        : mix(vec3(0.028, 0.024, 0.021), vec3(0.075, 0.064, 0.054), 0.6 * line + 0.4 * wide);
    if (is.what == BOAT && made == PLANK && x.y > 0.22) {  // blue paint that comes off
      float left = smoothstep(0.35, 0.50, 0.55 * n3(q * vec3(6.0, 1.4, 6.0) + 9.0) + 0.45 * line);
      alb = mix(alb, vec3(0.055, 0.180, 0.250), 0.85 * left);
    }
    bump = line;
  } else if (made == THATCH) {
    float straw = n3(w * vec3(60.0, 7.0, 60.0)), row = fract(x.y * 3.2 + 0.25 * n3(w * 4.0));
    alb = mix(vec3(0.125, 0.092, 0.052), vec3(0.330, 0.262, 0.155), 0.7 * straw + 0.3 * cloud) *
          (0.62 + 0.38 * smoothstep(0.0, 0.25, row));
    bump = straw;
  } else if (made == PLASTER || made == BANDED) {
    alb = mix(vec3(0.560, 0.545, 0.510), vec3(0.690, 0.675, 0.640), cloud);
    if (made == BANDED && fract(x.y / 5.2 + 0.12) > 0.5) alb = mix(vec3(0.440, 0.050, 0.034), vec3(0.520, 0.085, 0.055), cloud);
    float rain = smoothstep(0.52, 0.80, n3(vec3(u.x * 5.0, x.y * 0.5, 3.0)));
    alb *= 1.0 - 0.30 * rain - 0.25 * damp;
    joint = mix(1.0, courses(u, vec2(0.52, 0.30), id), 0.35);
    alb *= 0.93 + 0.12 * id;
    bump = 0.5 * grain;
  } else if (made == SNOWBLOCK) {
    joint = courses(u, vec2(0.62, 0.36), id);
    alb = SNOWC * (0.90 + 0.12 * id) * (0.96 + 0.08 * grain);
    joint = mix(joint, 1.0, 0.35);
    bump = 0.7 * n3(w * 14.0);
    glow = vec3(0.10, 0.19, 0.27) * (1.0 - joint);
  } else if (made == MARBLE) {
    float vein = smoothstep(0.10, 0.0, abs(n3(w * 1.9 + 0.8 * n3(w * 5.0)) - 0.5));
    alb = mix(vec3(0.520, 0.450, 0.350), vec3(0.690, 0.620, 0.505), cloud) * (1.0 - 0.18 * vein) * (0.9 + 0.2 * n3(w * 23.0));
    float pit = smoothstep(0.66, 0.78, n3(w * 31.0));
    alb *= 1.0 - 0.35 * pit * fine;
    bump = 0.5 * grain - 0.7 * pit;
    alb = mix(alb, vec3(0.42, 0.29, 0.17), 0.5 * damp);  // sand lies at its foot
  } else if (made == SAIL) {
    float weave = 0.5 + 0.5 * sin(x.y * 210.0);
    alb = mix(vec3(0.520, 0.470, 0.390), vec3(0.660, 0.615, 0.530), cloud) * (0.94 + 0.06 * weave * fine);
  } else if (made == FLAME) {
    alb = vec3(0.6);
    glow = vec3(5.0, 2.3, 0.65) * (0.8 + 0.2 * sin(pc.g.time * 11.0 + 5.0 * sin(pc.g.time * 3.7)));
  } else if (made == POOL) {
    alb = vec3(0.012, 0.024, 0.024);
    gloss = 1.0;
  } else {  // the lamp room of a lighthouse: it turns on when the sun is low
    alb = vec3(0.05, 0.07, 0.08);
    gloss = 0.9;
    float on = smoothstep(0.10, -0.04, pc.g.day.y), beam = raised(0.5 + 0.5 * cos(bearing(x.z, x.x) - pc.g.time * 0.9), 24.0);
    glow = vec3(6.0, 4.6, 2.6) * on * (0.25 + 1.8 * beam);
  }
  alb *= mix(0.45, 1.0, joint);
  // snow on what looks up, in the cold land
  if (made != SNOWBLOCK && made != FLAME && made != GLASS)
    alb = mix(alb, SNOWC, smoothstep(0.35, 0.75, n.y + 0.4 * (cloud - 0.5)) * snowHere(is.at.y - PL.sea));
  if (LUNA) alb = vec3(dot(alb, vec3(0.3, 0.6, 0.1)));
  float wet = pc.g.weather.z;
  alb *= 1.0 - 0.35 * wet * (made == SNOWBLOCK ? 0.0 : 1.0);
  gloss = max(gloss, 0.45 * wet);
  if (bump != 0.0 && fine > 0.0) {
    vec3 X = dFdx(x), Y = dFdy(x), q1 = cross(Y, n), q2 = cross(n, X);
    float det = dot(X, q1);
    vec3 g = (q1 * dFdx(bump) + q2 * dFdy(bump)) * sign(det) / max(abs(det), 1e-9) * 0.004;
    n = normalize(n - fine * g * min(1.0, 0.7 / max(length(g), 1e-4)));
  }

  vec3 P = base + propOut(is, x), N = propOut(is, n), H = normalize(pc.g.sun - D), R = reflect(D, N);
  cloudy = cloudLight(P);
  vec2 lit = landLight(P.xz);
  packLit(N, sun * lit.x);
  vec3 sunC = sunlight() * sun * lit.x, amb = ambient() * lit.y,
       ground = flatColour(vec3(0.2, 0.0, 0.5)) * (sunlight() * max(pc.g.sun.y, 0.0) * 0.5 * lit.x + amb) * 0.5 *
                max(0.0, 0.5 - 0.5 * N.y);
  vec3 col = alb / PI * (sunC + amb * open * (0.62 + 0.38 * N.y) + ground * open) + alb / PI * fireLit(P, N) + glow;
  if (made == SAIL) col += alb / PI * sunlight() * lit.x * 0.45 * max(-dot(n, S), 0.0);  // light through the cloth
  float rim = 0.04 + 0.96 * raised(1.0 - max(dot(N, -D), 0.0), 5.0);
  col += gloss * (rim * open * skyR(vec3(R.x, abs(R.y), R.z)) * 0.7 + sunC * 0.5 * raised(max(dot(N, H), 0.0), 70.0));
  o = vec4(finish(col, P), 1.0);
  gl_FragDepth = clamp(cameraNear() / max(t * dot(D, pc.g.fwd), 1e-4), 0.0, 1.0);
}
