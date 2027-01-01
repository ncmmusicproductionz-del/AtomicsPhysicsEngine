// What the menus are made of, worked out per pixel: smooth dark glass with a soft shadow and a lit edge, troughs let into it, keys
// that stand on it, and sand in the sun for what is chosen. ui.frag includes this file, and the start menu has the same words in
// its own shader (ui.h): build.bat makes obj\uimatter.inc of it. p: units from the upper left corner of the shape, size: how
// large it is
const int M_SLAB = 0, M_PLATE = 1, M_WELL = 2, M_KEY = 3, M_SAND = 4, M_GROOVE = 5, M_RULE = 6, M_KNOB = 7,
          M_GLOBE = 8,               // and on: one for each world, see mGlobe
          M_RING = 40, M_BAR = 41;  // a line of light round a shape; a filled bar, its seed picks the colour
const vec3 M_LIGHT = vec3(-0.42, -0.62, 0.66);

float mHash(vec2 c) {
  uvec2 q = uvec2(ivec2(c) + 32768);
  uint n = q.x * 1597334677u ^ q.y * 3812015801u;
  n = (n ^ (n >> 15)) * 2246822519u;
  n ^= n >> 13;
  return float(n >> 8) / 16777215.0;
}

float mNoise(vec2 p) {
  vec2 c = floor(p), f = p - c;
  f = f * f * (3.0 - 2.0 * f);
  return mix(mix(mHash(c), mHash(c + vec2(1, 0)), f.x), mix(mHash(c + vec2(0, 1)), mHash(c + vec2(1, 1)), f.x), f.y);
}

float mCloud(vec2 p) {
  float s = 0.0, a = 0.5;
  for (int i = 0; i < 4; i++) {
    s += a * mNoise(p);
    p = vec2(0.8 * p.x - 0.6 * p.y, 0.6 * p.x + 0.8 * p.y) * 2.03 + 17.0;
    a *= 0.5;
  }
  return s / 0.9375;
}

// how far inside a box with round corners
float mIn(vec2 p, vec2 size, float r) {
  vec2 q = abs(p - 0.5 * size) - 0.5 * size + r;
  return r - length(max(q, 0.0)) - min(max(q.x, q.y), 0.0);
}

// the wind's ripples, steep on one side
float mRipple(vec2 p) {
  float k = p.y * 0.105 + 0.030 * p.x + 1.5 * mNoise(p * vec2(0.012, 0.03)) + 0.35 * mNoise(p * 0.07), f = fract(k);
  return f < 0.68 ? smoothstep(0.0, 0.68, f) : smoothstep(1.0, 0.68, f);
}

// how much of the last pixel is glass that the picture behind may shine through (the start menu blurs it)
float mGlass = 0.0;

// how dark the shadow of a shape is at p, which falls a little downwards. far: how wide it spreads
float mShade(vec2 p, vec2 size, float r, float far) {
  float k = clamp(0.5 + 0.5 * mIn(p - vec2(0.0, 0.32 * far), size, r) / far, 0.0, 1.0);
  return k * k * (3.0 - 2.0 * k);
}

// the worlds you can go to, as small globes. which: 0 Zaluskia, 1 the homestead, 2 the large planet, 3 the moon, 4 Rime,
// 5 Ember, 6 a stone of the belt
vec4 mGlobe(int which, float heat, vec2 p, vec2 size, float dot_) {
  float R = 0.5 * size.x - 3.0;
  vec2 q = (p - 0.5 * size) / R;
  float d = length(q);
  if (which == 6) d /= 0.84 + 0.30 * (mNoise(q * 1.7 + 4.0) - 0.5) + 0.07 * mNoise(q * 6.0 + 9.0);
  float cover = clamp((1.0 - d) * R / dot_ + 0.5, 0.0, 1.0);
  vec3 air = which == 0 ? vec3(0.62, 0.72, 0.42) : which == 1 || which == 2 ? vec3(0.35, 0.66, 0.92) : which == 4 ? vec3(0.62, 0.82, 0.95)
             : which == 5 ? vec3(0.95, 0.40, 0.16) : which == 8 ? vec3(0.88, 0.76, 0.42) : which == 9 ? vec3(0.72, 0.45, 0.30) : vec3(0.0);
  if (cover <= 0.0) return vec4(air, air.x > 0.0 ? 0.42 * smoothstep(1.0 + 3.0 / R, 1.0, d) : 0.0);
  float z = sqrt(max(0.0, 1.0 - min(d, 1.0) * min(d, 1.0)));
  vec3 n = vec3(q, z);
  vec2 s = q * (1.0 + 0.55 * (1.0 - z)) * 1.9 + vec2(3.7 * float(which) + 11.0, 5.3);  // the skin, drawn together at the rim
  float land = mCloud(s * 1.15), fine = mCloud(s * 4.3 + 30.0), lit = max(dot(n, normalize(M_LIGHT)), 0.0);
  float wet = 0.0;
  vec3 c;
  if (which == 0) {
    c = mix(vec3(0.105, 0.215, 0.080), vec3(0.330, 0.390, 0.160), fine);
    c = mix(c, vec3(0.060, 0.120, 0.105), wet = smoothstep(0.47, 0.42, land));
    c = mix(c, vec3(0.470, 0.420, 0.300), smoothstep(0.62, 0.72, land));
  } else if (which == 1 || which == 2) {
    float shore = land - 0.50;
    wet = smoothstep(0.015, -0.015, shore);
    c = mix(mix(vec3(0.140, 0.340, 0.130), vec3(0.560, 0.500, 0.270), smoothstep(0.35, 0.65, fine)), vec3(0.035, 0.170, 0.330), wet);
    c = mix(c, vec3(0.100, 0.480, 0.520), wet * smoothstep(-0.075, -0.010, shore));
    c = mix(c, vec3(0.930, 0.950, 0.960), smoothstep(0.80, 0.90, abs(q.y) + 0.12 * fine));
    c = mix(c, vec3(0.960), 0.85 * smoothstep(0.53, 0.68, mCloud(s * vec2(1.6, 3.4) + 70.0)));
  } else if (which == 3 || which == 6) {
    c = which == 3 ? mix(vec3(0.470, 0.465, 0.450), vec3(0.740, 0.730, 0.700), smoothstep(0.40, 0.58, land))
                   : mix(vec3(0.250, 0.215, 0.190), vec3(0.500, 0.430, 0.360), fine);
    // craters: one in each square, dark on the side of the light and bright on the other
    for (int k = 0; k < 2; k++) {
      vec2 g = s * (k == 0 ? 1.7 : 3.9) + 7.0 * float(k), cell = floor(g);
      vec2 o = g - cell - 0.5 - 0.35 * (vec2(mHash(cell + 3.0), mHash(cell + 71.0)) - 0.5);
      float r = 0.16 + 0.17 * mHash(cell + 23.0), l = length(o) / r;
      if (l < 1.25) c *= 1.0 + (l < 1.0 ? 0.55 * dot(o / r, vec2(0.56, 0.83)) * l : 0.12);
    }
  } else if (which == 4) {
    vec2 b = floor(s * 6.0) / 6.0;  // a world of cubes
    float h = mCloud(b * 1.15);
    c = mix(vec3(0.300, 0.560, 0.720), vec3(0.900, 0.950, 0.980), smoothstep(0.40, 0.52, h));
    c = mix(c, vec3(0.130, 0.290, 0.250), step(0.60, h));
    c *= 0.92 + 0.12 * mHash(floor(s * 6.0));
  } else if (which >= 7) {
    // the solid planets of the home system: Mercury, Venus, Mars, Pluto, Ceres, Eris, Haumea, Makemake
    int k = which - 7;
    if (k == 0) c = mix(vec3(0.300, 0.285, 0.265), vec3(0.560, 0.530, 0.490), land);
    else if (k == 1) c = mix(vec3(0.680, 0.570, 0.310), vec3(0.920, 0.840, 0.600), mCloud(s * vec2(1.6, 3.0) + 5.0));
    else if (k == 2) {
      c = mix(vec3(0.400, 0.190, 0.105), vec3(0.700, 0.370, 0.200), fine);
      c = mix(c, vec3(0.860, 0.840, 0.810), smoothstep(0.78, 0.90, abs(q.y) + 0.10 * fine));
    } else if (k == 3) c = mix(vec3(0.340, 0.280, 0.240), vec3(0.720, 0.620, 0.510), land);
    else if (k == 4) c = mix(vec3(0.220, 0.210, 0.195), vec3(0.480, 0.450, 0.400), fine);
    else if (k == 5 || k == 6) c = mix(vec3(0.600, 0.640, 0.680), vec3(0.900, 0.920, 0.950), land);
    else c = mix(vec3(0.460, 0.290, 0.205), vec3(0.750, 0.520, 0.370), fine);
    if (k != 1) {  // craters on the airless worlds
      for (int j = 0; j < 2; j++) {
        vec2 g = s * (j == 0 ? 1.7 : 3.9) + 7.0 * float(j), cell = floor(g);
        vec2 o = g - cell - 0.5 - 0.35 * (vec2(mHash(cell + 3.0), mHash(cell + 71.0)) - 0.5);
        float r = 0.16 + 0.17 * mHash(cell + 23.0), l = length(o) / r;
        if (l < 1.25) c *= 1.0 + (l < 1.0 ? 0.45 * dot(o / r, vec2(0.56, 0.83)) * l : 0.10);
      }
    }
  } else {
    vec2 b = floor(s * 6.0) / 6.0;
    float h = mCloud(b * 1.35);
    c = mix(vec3(0.090, 0.070, 0.070), vec3(0.230, 0.175, 0.160), h) * (0.85 + 0.3 * mHash(floor(s * 6.0)));
    if (h < 0.44) return vec4(mix(vec3(0.98, 0.60, 0.14), vec3(0.86, 0.22, 0.05), smoothstep(0.30, 0.44, h)) * (0.45 + 0.65 * z), cover);
  }
  c *= 0.10 + 1.10 * lit;
  float glint = max(dot(n, normalize(normalize(M_LIGHT) + vec3(0.0, 0.0, 1.0))), 0.0);
  glint *= glint;
  glint *= glint;
  glint *= glint;
  c += vec3(0.75) * wet * glint * glint * glint;
  c += air * (1.0 - z) * (1.0 - z) * (0.25 + 0.75 * lit);
  if (which == 1) {  // somebody lives there
    float l = length(q - vec2(0.34, 0.36)) * R;
    c = mix(c, vec3(1.0, 0.78, 0.36), clamp(2.6 - l, 0.0, 1.0) + 0.35 * clamp(1.0 - l / 8.0, 0.0, 1.0));
  }
  return vec4(clamp(c * (1.0 + 0.15 * heat), 0.0, 1.0), cover);
}

// heat: how much the mouse, or being chosen, lights it up. dot_: units in one dot of the screen
vec4 uiMatter(int kind, float heat, vec2 p, vec2 size, float seed_, float dot_) {
  mGlass = 0.0;
  float half_ = 0.5 * min(size.x, size.y), v = clamp(p.y / size.y, 0.0, 1.0);
  if (kind == M_RING) {
    float in_ = mIn(p, size, min(15.0, half_)), line = clamp((1.0 - abs(in_ - 0.6)) / dot_ + 0.5, 0.0, 1.0),
          glow = clamp(1.0 + in_ / 15.0, 0.0, 1.0) * step(in_, 0.6);
    return vec4(mix(vec3(1.0, 0.86, 0.56), vec3(0.96, 0.72, 0.36), v), max(line, 0.34 * glow * glow * glow));
  }
  if (kind >= M_GLOBE && kind < M_RING) return mGlobe(kind - M_GLOBE, heat, p, size, dot_);
  if (kind == M_RULE) {  // a thin line that fades out at its ends
    float y = abs(p.y - 0.5 * size.y), ends = smoothstep(0.0, 60.0, min(p.x, size.x - p.x));
    return vec4(0.56, 0.70, 0.72, 0.26 * ends * clamp((0.5 - y) / dot_ + 0.5, 0.0, 1.0));
  }
  bool round_ = kind == M_KNOB || kind == M_BAR, stands = kind <= M_PLATE || kind == M_KEY || kind == M_SAND || kind == M_KNOB;
  float r = min(round_ ? half_ : kind == M_SLAB ? 18.0 : kind <= M_WELL ? 14.0 : kind == M_GROOVE ? 12.0 : 10.0, half_), in_ = mIn(p, size, r),
        cover = clamp(in_ / dot_ + 0.5, 0.0, 1.0), dark = 0.0;
  if (stands) {
    float far = kind == M_SLAB ? 44.0 : kind == M_PLATE ? 26.0 : kind == M_KNOB ? 7.0 : 9.0 + 6.0 * heat;
    dark = (kind == M_SLAB ? 0.72 : kind == M_PLATE ? 0.58 : 0.50) * mShade(p, size, r, min(far, 0.9 * half_ + 4.0));
  }
  if (cover <= 0.0) return vec4(0.0, 0.008, 0.012, dark);
  vec2 seed = vec2(seed_ * 137.0, seed_ * 59.0);
  float rim = clamp((1.05 - in_) / max(dot_, 0.6) + 0.5, 0.0, 1.0), a = 1.0;  // the outermost unit catches the light
  vec3 c;
  if (kind == M_SAND) {
    c = mix(vec3(0.995, 0.835, 0.535), vec3(0.925, 0.690, 0.370), smoothstep(0.0, 1.0, v));
    c *= 0.955 + 0.060 * mRipple(p + seed);
    c = mix(c, vec3(1.0, 0.915, 0.700), 0.60 * heat);
    c = mix(c, mix(vec3(1.0, 0.97, 0.88), vec3(0.70, 0.46, 0.20), v), 0.55 * rim);
  } else if (kind == M_KNOB) {
    c = mix(vec3(0.995, 0.985, 0.945), vec3(0.790, 0.800, 0.770), v);
    float ring = half_ - length(p - 0.5 * size);
    c = mix(c, vec3(0.957, 0.757, 0.404), heat * clamp((3.2 - ring) / dot_ + 0.5, 0.0, 1.0));
  } else if (kind == M_BAR) {
    int w = int(seed_ + 0.5);
    c = w == 0   ? vec3(0.900, 0.330, 0.290)
        : w == 1 ? vec3(0.930, 0.690, 0.300)
        : w == 2 ? vec3(0.330, 0.660, 0.920)
        : w == 3 ? vec3(0.580, 0.860, 0.960)
        : w == 4 ? vec3(0.610, 0.800, 0.420)
                 : vec3(0.957, 0.757, 0.404);
    c *= 1.12 - 0.30 * v;
    c = mix(c, vec3(1.0), 0.45 * heat);
  } else if (kind == M_KEY) {
    c = mix(vec3(0.135, 0.222, 0.250), vec3(0.092, 0.160, 0.184), smoothstep(0.0, 1.0, v));
    c = mix(c, mix(vec3(0.250, 0.400, 0.432), vec3(0.165, 0.290, 0.322), v), heat);
    c = mix(c, vec3(0.62, 0.78, 0.80), rim * mix(0.34 + 0.22 * heat, 0.07 + 0.10 * heat, v));
  } else if (kind == M_WELL || kind == M_GROOVE) {
    c = kind == M_WELL ? vec3(0.026, 0.054, 0.068) : mix(vec3(0.014, 0.032, 0.042), vec3(0.060, 0.118, 0.136), 0.55 * heat);
    c *= mix(0.45, 1.0, smoothstep(-1.0, min(12.0, half_), mIn(p - vec2(0.0, 0.25 * min(12.0, half_)), size, r)));  // its rim's shadow
    c = mix(c, vec3(0.50, 0.65, 0.68), rim * mix(0.04, 0.22 + 0.20 * heat, v));
    a = kind == M_WELL ? 0.72 : 0.90;
  } else {
    c = mix(vec3(0.066, 0.122, 0.145), vec3(0.032, 0.066, 0.083), smoothstep(0.0, 1.0, v));
    // light falls in from the upper left, over faint beds of slate
    float near_ = clamp(1.0 - length(p / vec2(760.0, 460.0)), 0.0, 1.0);
    c += vec3(0.036, 0.056, 0.060) * near_ * near_;
    if (kind == M_SLAB) c *= 0.93 + 0.14 * mCloud(p * vec2(0.0065, 0.017) + seed * 0.01);
    c += 0.010 * (mHash(floor(p / dot_)) - 0.5);  // or its long gradient shows steps
    c = mix(c, vec3(0.62, 0.78, 0.80), rim * mix(0.46, 0.08, v));
    mGlass = cover;
  }
  // the edge lies over its own shadow
  float all = cover * a + (1.0 - cover * a) * dark * (1.0 - cover);
  return vec4(mix(vec3(0.0, 0.008, 0.012), clamp(c, 0.0, 1.0), cover * a / max(all, 1e-4)), all);
}
