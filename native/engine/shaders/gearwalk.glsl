// The things of the survival game: a ray walks to the nearest matter of the formula, and what it meets is coloured by what it is
// made of. The formulas are long and the card pastes a copy wherever one is asked for, so one loop asks for everything: first
// the way to the thing, then its slope, its own shadow and how open the place is. FAMILY says whose formulas (gear_family.glsl).
#define LAND(p)  // nothing here asks what grows
#include "shade.glsl"
#include "props.glsl"
#define GEAR_PART_KNOWN  // the loop's last question is at the place that is coloured
#include "gear_family.glsl"
layout(location = 0) in vec3 vP;
layout(location = 1) in flat int vI;
layout(location = 0) out vec4 o;
layout(depth_less) out float gl_FragDepth;  // see gear.vert

#ifdef GEAR_SHADE
// animals are long formulas: their own shadow is broad, and their distances are good enough for longer steps
const int SHADOW_STEPS = 6, NEAR_STEPS = 56;
const float STRIDE = 0.94;
#else
const int SHADOW_STEPS = 8, NEAR_STEPS = 40;
const float STRIDE = 0.98;
#endif
const int WALK = 0, SLOPE = 1, SHADOW = 2, OPEN = 3, AGAIN = 4, DONE = 5;

void main() {
  Thing is = pc.g.GEAR.d[vI];
  int kind = int(is.kind);
  bool held = pc.k == 1u, cave = pc.g.GEAR.inCave == 1u;
  // a wall not yet built: seen through, green where it may stand, red where it may not
  bool ghost = is.glow < 0.0;
  if (ghost && hash3(speckle(gl_FragCoord.xy), 9).x > 0.42) {
    discard;
    return;
  }
  // The laser went through it: up to two planes n * x = d in its own axes, kept in one of the last places of the list. 1: only
  // what lies below the plane is left, 2: a slit. How long the quaternion is says which place
  vec4 cutA = vec4(0.0), cutB = vec4(0.0);
  float cutHow = 0.0, cutHow2 = 0.0, cutHot = 0.0, slot = length(is.turn);
  if (slot > 1.5) {
    Thing c = pc.g.GEAR.d[639 - int(slot - 1.5)];
    cutA = vec4(c.at, c.size);
    cutB = c.turn;
    cutHow = c.seed;
    cutHow2 = c.pose;
    cutHot = c.glow;
  }
  bool centred = kindCentred(kind);
  kindBegin(kind, is.glow);
  mat3 R = rot(normalize(is.turn));
  vec3 base = is.at;
  if (!held && !cave) {
    vec2 far = is.at.xz - pc.g.cam.xz;
    base.y -= dot(far, far) / (2.0 * PL.R);
  }
  // the ray in the thing's own frame and size (a vector before a matrix turns it back)
  vec3 D = normalize(vP - pc.g.cam), c = (pc.g.cam - base) * R / is.size, d = D * R, S = pc.g.sun * R;
  d = mix(d, vec3(1e-5), lessThan(abs(d), vec3(1e-5)));
  vec3 low, high;
  kindBounds(kind, is.pose, low, high);
  vec3 h = 0.5 * (high - low);
  vec3 lo = (low - c) / d, hi = (high - c) / d, a0 = min(lo, hi), a1 = max(lo, hi);
  float t = max(max(a0.x, max(a0.y, a0.z)), 0.02 / is.size), end = min(a1.x, min(a1.y, a1.z));
  // the box has two faces on this ray, one is enough
  bool outer = distance(vP, pc.g.cam) < 0.5 * (t + end) * is.size,
       within = all(lessThan(abs(c - 0.5 * (low + high)), h));
  if (end <= t || outer && !within) {
    discard;
    return;
  }
  float pixel = pc.g.jit.z / (pc.g.fy * pc.g.res.y * 0.5);
  float away = distance(base, pc.g.cam);
  bool near_ = away < 25.0, shady = away < 14.0 && !kindThin(kind), flat_ = away > 60.0;
  // thin stems in a wide box: fewer steps, and a stem may be taken for hit from a pixel off
  int steps = !near_ ? 32 : away > 12.0 && !kindThin(kind) ? 48 : kindThin(kind) ? 48 : NEAR_STEPS;
  float thin = kindThin(kind) ? 1.1 : 0.5;
  // the way into a cave is large and often fills the picture: the walk, the shadow and the openness do without its finest
  // grain (which the normal and the colour still show)
  bool mouth = false;
#if FAMILY == 0
  mouth = kind == LIFE_MOUTH;
  if (mouth) thin = 1.0, steps = near_ ? min(steps, 56) : 48;
#endif
  float reach = min(1.0, 2.0 * length(h));  // how far round a place its openness is asked

  int phase = WALK, k = 0;
  vec3 x = vec3(0.0), n = vec3(0.0);
  float sun = 0.0, open = 1.0, shade = 1.0, s = 0.0, e = 0.0;
  bool hit = false;
  [[dont_unroll]] for (int i = 0; i < 80 && phase != DONE; i++) {
    vec3 q = x;
    vec3 way = vec3(0.0);
    if (phase == WALK) q = c + d * t;
    else if (phase == SLOPE) {
      way = vec3(k == 0 || k == 3 ? 1.0 : -1.0, k == 1 || k == 3 ? 1.0 : -1.0, k >= 2 ? 1.0 : -1.0);
      q = x + e * way;
    } else if (phase == SHADOW) q = x + n * (0.003 + px) + S * s;
    else if (phase == OPEN) q = x + n * (0.03 * reach * float(k * k));
    px = pixel * t;
    if (mouth && (phase == WALK || phase == SHADOW || phase == OPEN)) px = max(px, 0.012);
#if FAMILY == 0
    // well under the ground beside the passage: the land is in front of whatever is there
    if (mouth && phase == WALK && q.y < -0.7 - clamp(is.pose, 0.0, 0.8) * q.z && d.y < 0.0 && (abs(q.x) > 3.6 || q.z > 4.3)) {
      phase = DONE;
      continue;
    }
    // so far down the passage it is black: there is no need to find the wall
    if (mouth && phase == WALK && q.z < -3.8 && abs(q.x) < 3.0 && q.y < 3.0 && mouthHole(q, is.seed, mouthForm(is.seed), is.pose) < -0.1) {
      phase = DONE;
      continue;
    }
#endif
    float far = kindDist(kind, q, is.seed, is.pose);
    if (cutHow > 0.5) {
      float w = dot(q, cutA.xyz) - cutA.w;
      far = max(far, cutHow < 1.5 ? w : max(0.011, 0.8 * px) - abs(w));
      if (cutHow2 > 0.5) {
        w = dot(q, cutB.xyz) - cutB.w;
        far = max(far, cutHow2 < 1.5 ? w : max(0.011, 0.8 * px) - abs(w));
      }
    }
    if (phase == WALK) {
      // (the outcrop's formula slows down within 0.1 of parts it has not looked at: a pixel wider than that, seen from far off,
      // must not take one of them for rock, or its whole box shows as a dark square on the land)
      bool close = far < 0.0002 + thin * (mouth ? min(px, 0.05) : px);
      // a step that went into the outcrop is taken back, else a thin fold is met from inside and looks like a black slit
      bool deep_ = mouth && far < -px && k < steps - 1;
      k++;
      if ((!close || deep_) && k < steps) {
        t += far * (mouth ? (deep_ ? 0.7 : 1.0) : STRIDE);  // (the outcrop's formula says less than it could)
        if (t >= end) phase = DONE;
      } else {
        // (out of steps along the outcrop: what is so near is taken for met, never seen through)
        if (close || far < (mouth ? 0.10 : 0.002 + 2.0 * px)) {
          hit = true;
          x = q;
          e = max(0.0004, 0.6 * px);
          phase = SLOPE;
          k = 0;
        } else {
          phase = DONE;
        }
      }
    } else if (phase == SLOPE) {
      n += way * far;
      k++;
      if (k == 4) {
        n = normalize(n + vec3(0.0, 1e-9, 0.0));
        sun = max(dot(n, S), 0.0);
        k = 0;
        s = 0.004 + 2.0 * px;
        phase = !near_ || ghost ? AGAIN : shady && !cave && sun > 0.0 ? SHADOW : OPEN;
        if (phase == OPEN) k = 1;
      }
    } else if (phase == SHADOW) {
      shade = min(shade, 0.5 + 26.0 * far / s);
      s += clamp(far, mouth ? 0.18 : 0.012 * reach, 0.8);
      k++;
      if (k >= (mouth ? 5 : SHADOW_STEPS) || shade <= 0.01 || s > 4.0 * reach) {
        shade = clamp(shade, 0.0, 1.0);
        sun *= shade * shade * (3.0 - 2.0 * shade);
        phase = OPEN;
        k = 1;
      }
    } else if (phase == OPEN) {
      float a = 0.03 * reach * float(k * k);
      open -= (k == 1 ? 0.45 : 0.40) * max(a - far, 0.0) / a;
      k++;
      if (k > 2) phase = AGAIN;
    } else {
      phase = DONE;  // AGAIN: the part and the place on it are those of x once more
    }
  }
  // the way into a cave goes into the hill: the ground behind the opening may not be drawn over what is seen through it
  float shown = t;
#if FAMILY == 0
  if (kind == LIFE_MOUTH) {
    float opening = mouthPortal(c, d, hit ? t : end, is.seed, is.pose);
    if (hit) shown = opening;
    else if (opening < end - 0.01) {  // nothing was met in the dark
      gl_FragDepth = clamp(cameraNear() / max(opening * is.size * dot(D, pc.g.fwd), 1e-4), 0.0, 1.0);
      o = vec4(display(vec3(0.0006), gl_FragCoord.xy), 1.0);
      return;
    }
  }
#endif
#ifdef GEAR_SHADE
  // a soft dark patch on the ground under an animal; speckled, which the averaging over frames smooths
  if (!hit && !held && !flat_ && d.y < 0.0) {
    float tg = (0.008 - c.y) / d.y;
    vec3 on = c + d * tg;
    if (tg > 0.0 && all(greaterThanEqual(on.xz, low.xz)) && all(lessThanEqual(on.xz, high.xz)) &&
        hash3(speckle(gl_FragCoord.xy), 11).x < kindShade(kind, on, is.pose)) {
      gl_FragDepth = clamp(cameraNear() / max(tg * is.size * dot(D, pc.g.fwd), 1e-4), 0.0, 1.0);
      o = vec4(finish(vec3(0.004), base + R * (on * is.size)), 1.0);
      return;
    }
  }
#endif
  if (!hit) {
    discard;
    return;
  }
  int made = gearPart;
  px = pixel * t;
  vec3 V = -d;
  // flames have no skin: thinner where you look along them
  if (kindFlame(made) && hash3(speckle(gl_FragCoord.xy), 7).x > 1.6 * abs(dot(n, V)) + 0.05) {
    discard;
    return;
  }
#ifdef PACK
  // a pack does not blend the grains of one picture with those of the last: clear glass, else it looks like snow
  const float DIRT = 0.0, MIRROR = 0.25;
#else
  const float DIRT = 0.16, MIRROR = 0.84;
#endif
#if FAMILY == 4
  // a pane is mostly not there: a little dirt, and what it mirrors where you look along it
  if (made == MT_GLASS && !ghost &&
      hash3(speckle(gl_FragCoord.xy), 13).x > DIRT + MIRROR * raised(1.0 - min(abs(dot(n, V)), 1.0), 3.0)) {
    discard;
    return;
  }
#endif
  vec3 P = base + R * (x * is.size);
  if (hit) shown = min(shown, t);
  gl_FragDepth = clamp(cameraNear() / max(shown * is.size * dot(D, pc.g.fwd), 1e-4), 0.0, 1.0);
  if (ghost) {
    vec3 tint = is.glow > -1.5 ? vec3(0.10, 0.75, 0.22) : vec3(0.85, 0.10, 0.06);
    o = vec4(display(tint * (0.25 + 0.55 * abs(dot(n, V))), gl_FragCoord.xy), held ? 0.5 : 1.0);
    return;
  }
  GearLook g = GearLook(vec3(0.0), 0.85, 0.0, 0.0, 0.0, vec3(0.0), vec3(0.0));
  [[dont_unroll]] for (int j = flat_ ? 1 : 0; j < 1; j++) {
    g = kindLook(kind, x, n, is.seed, px, is.pose);
  }
  if (flat_) g.alb = kindFlat(made, kind, is.seed);
  kindGlow(kind, is.glow, g);
  if (cutHow > 0.5) {  // charred along the cut, and it glows until it has cooled
    float w = abs(dot(x, cutA.xyz) - cutA.w);
    if (cutHow2 > 0.5) w = min(w, abs(dot(x, cutB.xyz) - cutB.w));
    float wide = max(0.012, px);
    g.alb *= mix(0.22, 1.0, smoothstep(wide, wide + 0.05, w));
    g.glow += hotColour(cutHot * smoothstep(3.0 * wide, wide, w));
  }
  if (near_) n = normalize(n + g.bump);
  open = clamp(open, 0.15, 1.0);
  if (!centred) open *= 0.55 + 0.45 * smoothstep(0.0, 0.5 * reach, x.y);

  // ---- light
  vec3 N = R * n, E = -D, sunC = vec3(0.0), amb = vec3(0.004), ground = vec3(0.0), lamps = vec3(0.0);
  px *= is.size;
  if (!cave) {
    cloudy = cloudLight(P);
    vec2 lit = landLight(P.xz);
    packLit(N, sun * lit.x);
    sunC = sunlight() * sun * lit.x;
    amb = ambient() * lit.y;
    ground = flatColour(vec3(0.2, 0.0, 0.5)) * (sunlight() * max(pc.g.sun.y, 0.0) * 0.5 * lit.x + amb) * 0.5 *
             max(0.0, 0.5 - 0.5 * N.y);
    lamps = fireLit(P, N);
  }
  vec3 shine = vec3(0.0);
  // (in a cave the eye is wide open: what stands there takes the torches as the rock round it does)
  float wide_ = cave && !held ? 3.5 : 1.0;
  float smooth_ = square(1.0 - g.rough), power = 4.0 + 220.0 * smooth_ * smooth_;
  int burning = int(min(pc.g.GEAR.lamps, 8u));
  [[dont_unroll]] for (int i = 0; i < burning; i++) {
    vec4 lamp = pc.g.GEAR.lamp[i];
    vec3 L = lamp.xyz - P;
    float r2 = dot(L, L);
    L /= sqrt(max(r2, 1e-6));
    vec3 light = vec3(3.2, 1.75, 0.75) * wide_ * lamp.w / (0.35 + r2);
    lamps += light * (0.12 + 0.88 * max(dot(N, L), 0.0));
    shine += light * max(dot(N, L), 0.0) * raised(max(dot(N, normalize(L + E)), 0.0), power);
  }
#ifdef PACK
  // a pack has its own colour for the light of lamps and wants only how strong it is, on its scale, which falls evenly with the
  // way from the lamp. What glows is lit in full and keeps its colour
  if (lamps.x > 0.0) packFire = max(packFire, clamp(0.89 + 0.08 * log2(lamps.x), 0.0, 1.0));
  lamps = shine = vec3(0.0);
  // in a house its roof keeps off the sun, and a little of the sky
  packSun *= 1.0 - pc.g.GEAR.cave.z;
  packSky = 1.0 - 0.12 * pc.g.GEAR.cave.z;
  float hot = max(g.glow.x, max(g.glow.y, g.glow.z));
  packFire = max(packFire, smoothstep(0.05, 0.8, hot));
  g.glow /= max(hot, 1.0);
  g.alb *= 1.0 - smoothstep(0.05, 0.8, hot);
#endif
  shine += sunC * raised(max(dot(N, normalize(pc.g.sun + E)), 0.0), power);
  vec3 F = mix(vec3(0.04), g.alb, g.metal);
  vec3 col = g.alb * (1.0 - 0.7 * g.metal) / PI * (sunC + amb * open * (0.62 + 0.38 * N.y) + ground * open + lamps) + g.glow;
  col += F * shine * smooth_ * (power + 8.0) / (8.0 * PI) * 0.6;
  if (!cave) {
    float rim = raised(1.0 - max(dot(N, E), 0.0), 5.0);
    vec3 B = reflect(D, N);
    // metal mirrors the dark earth below as well as the sky above: without that it looks like paint
    vec3 seen = mix(skyR(vec3(B.x, abs(B.y), B.z)), amb * vec3(0.30, 0.25, 0.16), g.metal * smoothstep(0.15, -0.35, B.y));
    col += (F + (1.0 - F) * rim) * smooth_ * open * seen * 0.7;
  } else col += F * g.metal * smooth_ * open * lamps * 0.5;  // underground the lamps are all there is to mirror
  o = vec4(cave ? display(col, gl_FragCoord.xy) : finish(col, P), held ? 0.5 : 1.0);
}
