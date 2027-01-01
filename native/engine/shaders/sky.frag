#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
#include "shade.glsl"
#include "blockball.glsl"
layout(location = 0) in vec3 vD;
layout(location = 0) out vec4 o;

// the other body: a ball in the sky with the same ground as when you stand on it. wide: sine of half its width
vec3 toWorld(vec3 v) { return PL.cx * v.x + PL.cn * v.y + PL.cz * v.z; }

// the air of the planet in the sky against the one of home
vec3 farAir() { return AIRS[(PL.seed.z >> 16) & 255] / AIRS[0]; }

// n: the place on it, as a direction from its middle; S: the sun and d: the way you look, t: how far, in widths of the ball, all
// in its own frame
// which: the body it is
vec3 bodyLook(int which, vec3 n, vec3 S, vec3 d, float t, float angle) {
  float facing = max(-dot(n, d), 0.12), mu = dot(n, S);
  vec3 w = normalize(toWorld(n)), Sw = toWorld(S);
  if (which >= 2) {
    vec3 alb, N, glow;
    blockBall(which, w, Sw, t * angle * BLOCKR / facing, alb, N, glow);
    float day = smoothstep(-0.15, 0.12, mu), haze = raised(1.0 - facing, 2.5);
    vec3 air = which == 2 ? vec3(0.55, 0.85, 1.25) : vec3(1.10, 0.42, 0.16);
    return mix(alb / PI * (19.0 * max(dot(N, Sw), 0.0) * smoothstep(-0.05, 0.05, mu) + 1.0 * day) + glow, air * 1.8 * day, 0.08 + 0.72 * haze);
  }
  if (which == 1) {  // the moon: Lommel-Seeliger regolith, a ghost of planetshine at new moon, and red umbra shade
    Earth e = moonAt(true, w, t * angle * moonBig() / facing);
    vec3 g = e.g / moonBig();
    g -= w * dot(w, g);
    vec3 N = normalize(w - g), Vw = -toWorld(d), alb = moonColour(0.0) / PI;
    float k = pc.g.moonState[2].y, planetLit = pc.g.moonState[2].z;
    float mu0 = dot(N, Sw), home = max(dot(N, Vw), 0.0), sun = max(mu0, 0.0),
          phase = clamp(dot(Sw, Vw), -1.0, 1.0);
    // Lommel-Seeliger keeps dusty rock bright toward the limb; blend it with Lambert for crater relief
    float lommel = min(1.10 * sun / (sun + home + 0.04), 5.0);
    float regolith = mix(sun, lommel, 0.80) * (0.50 + 0.22 * max(phase, 0.0) + 0.38 * exp(-9.0 * (1.0 - phase)));
    vec3 sunlit = alb * vec3(20.0, 19.4, 18.4) * regolith * smoothstep(-0.03, 0.02, mu);
    sunlit *= sunWhite() / vec3(20.0, 19.4, 18.4);  // under another star
    // New moon: only a faint planetshine bounce, weighted by the sunlit fraction of the planet seen from the moon
    float ghost = (1.0 - k) * (1.0 - k) * planetLit;
    vec3 earthshine = alb * vec3(0.42, 0.58, 0.86) * (0.012 + 0.020 * ghost) * (0.35 + 0.65 * home) * (0.35 + 0.65 * k);
    vec3 col = sunlit + earthshine + alb * 0.02;
    float umb = pc.g.moonState[0].x, pen = pc.g.moonState[0].y;
    if (umb + pen > 0.001) {
      float edge = clamp(pc.g.moonState[0].z, 0.0, 1.5), limb = 1.0 - clamp(abs(dot(N, Vw)), 0.0, 1.0);
      vec3 copper = mix(vec3(0.22, 0.025, 0.006), vec3(0.60, 0.14, 0.030), smoothstep(0.45, 1.0, edge));
      float deep = smoothstep(0.0, 1.0, umb);
      vec3 red = alb * copper * (14.0 * (0.55 + 0.45 * limb));
      col = mix(col, red + col * 0.06, deep * 0.94);
      col *= 1.0 - 0.55 * pen * (1.0 - deep);
    }
    return col * mix(0.45, 1.0, PL.dark);
  }
  // the planet: land, sea, snow and clouds out of the same noise as its ground
  // the live planet frequencies, uploaded from the same scaled table as planet.h
  const float F[7] = float[](PL.build[4], PL.build[5], PL.build[6], PL.build[7], PL.build[8], PL.build[9], PL.build[10]),
              A[7] = float[](170.667, 85.333, 42.667, 21.333, 28.0, 10.0, 3.0);
  float foot = t * angle / facing, y = landRaise(), o[7];
  for (int k = 0; k < 7; k++) {
    float s = clamp(1.0 / (F[k] * 3.0 * foot) - 0.6, 0.0, 1.0);
    o[k] = s > 0.0 ? latNoise(ivec3(0), w * F[k], F[k], landSeed(k)).x * s : 0.0;
    y += A[k] * o[k];
  }
  float high = smoothstep(-0.06, 0.50, 0.85 * o[3] + 0.35 * o[2]) * smoothstep(12.0, 60.0, y),
        cold = smoothstep(0.80, 0.95, abs(w.y) + 0.10 * o[3] - 0.69 * landHeat());
  int leaf = (PL.seed.z >> 24) & 7;
  vec3 green = leaf == 0 ? vec3(0.075, 0.125, 0.040) : 0.104 * LEAVES[leaf];
  vec3 land = mix(mix(vec3(0.46, 0.38, 0.25), green, smoothstep(2.0, 14.0, y) * (1.0 - 0.85 * smoothstep(0.10, 0.40, landRain()))), vec3(0.22, 0.20, 0.17), high);
  land = mix(land, vec3(0.80), smoothstep(0.55, 0.85, high));
  vec3 sea = mix(vec3(0.010, 0.040, 0.085), vec3(0.030, 0.150, 0.170), smoothstep(-18.0, 0.0, y)),
       alb = mix(sea, land, smoothstep(-1.0, 1.0, y));
  alb = mix(alb, vec3(0.80), cold);
  const float CF[3] = float[](PL.build[11], PL.build[12], PL.build[13]);
  vec3 c = w + pc.g.drift.xyz;
  float n0 = 0.5 + 0.42 * latNoise(ivec3(0), c * CF[0], CF[0], OSEED[15]).x +
             0.36 * latNoise(ivec3(0), c * CF[1], CF[1], OSEED[16]).x * clamp(1.0 / (3.0 * CF[1] * foot) - 0.6, 0.0, 1.0) +
             0.187 * latNoise(ivec3(0), c * CF[2], CF[2], OSEED[17]).x * clamp(1.0 / (3.0 * CF[2] * foot) - 0.6, 0.0, 1.0);
  alb = mix(alb, vec3(0.78), 0.9 * smoothstep(0.55, 0.85, n0 + 0.35 * pc.g.opt[3].y));
  float day = smoothstep(-0.12, 0.15, mu);
  vec3 sun = 0.95 * sunWhite() * vec3(1.0, 0.93 - 0.35 * (1.0 - smoothstep(0.0, 0.35, mu)), 0.85 - 0.6 * (1.0 - smoothstep(0.0, 0.35, mu))) *
             max(mu, 0.0),
       H = normalize(S - d);
  float glint = raised(max(dot(n, H), 0.0), 90.0) * smoothstep(0.0, -2.0, y) * (1.0 - smoothstep(0.55, 0.85, n0));
  vec3 col = alb / PI * (sun + 1.2 * day) + vec3(1.0, 0.85, 0.65) * 2.5 * glint * day;
  float haze = raised(1.0 - facing, 2.5);
  return mix(col, farAir() * vec3(0.30, 0.62, 1.35) * 2.2 * day, 0.12 + 0.75 * haze);
}

vec3 ballLook(vec3 n, vec3 S, vec3 d, float t, float angle) { return bodyLook(LUNA && PL.ices.w != 3 ? 0 : 1, n, S, d, t, angle); }

#include "doom.glsl"
#include "deep.glsl"

// Body-fixed spherical frame from the chart-space surface normal, spin axis and spin phase.
void solarOrientation(vec3 n, vec3 axis, float spin, out vec3 q, out float lat, out float lon) {
  vec3 a = length(axis) > 0.1 ? normalize(axis) : vec3(0.0, 1.0, 0.0);
  vec3 ref = abs(a.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
  vec3 e1 = normalize(cross(ref, a)), e2 = cross(a, e1);
  float x = dot(n, e1), y = dot(n, a), z = dot(n, e2), c = cos(spin), s = sin(spin);
  q = vec3(x * c - z * s, y, x * s + z * c);
  lat = asin(clamp(q.y, -1.0, 1.0));
  lon = atan(q.z, q.x);
}

// Per-body surface, cloud deck and atmospheric parameters. style: 11 Mercury, 12 Venus, 13 Mars, 14 Jupiter,
// 15 Saturn, 16 Uranus, 17 Neptune, 18 Pluto, 19 rocky dwarf, 20 icy dwarf, 21 Moon, 22 Io, 23 Europa,
// 24 Ganymede/Callisto, 25 Titan, 26 Enceladus, 27 generic moon.
void solarSurface(int style, vec3 q, float lat, float lon, inout vec3 alb, out vec3 atmo,
                  out float atmoStrength, out float atmoWidth) {
  atmo = vec3(0.0);
  atmoStrength = 0.0;
  atmoWidth = 0.0;
  if (style == 11) {
    // Mercury: heavily cratered grey regolith with bright rims and faint ray systems.
    float mott = n3(q * 3.5 + vec3(3.0, 1.0, 6.0)), fine = n3(q * 13.0 + vec3(7.0, 2.0, 1.0));
    float cr = n3(q * 27.0 + vec3(11.0, 5.0, 8.0));
    alb *= 0.72 + 0.48 * mott;
    float rim = smoothstep(0.60, 0.73, cr) * (1.0 - smoothstep(0.78, 0.90, cr));
    alb = mix(alb, min(alb * 1.35 + 0.05, vec3(1.0)), 0.55 * rim);
    alb *= 0.93 + 0.12 * fine;
    alb = mix(alb, vec3(0.56, 0.53, 0.50), 0.20 * smoothstep(0.62, 0.84, mott));
  } else if (style == 12) {
    // Venus: a thick, opaque sulphuric-acid cloud deck with swirling zonal bands and a deep atmosphere shell.
    float sw = n3(q * vec3(2.4, 6.0, 2.4) + vec3(1.3, 4.0, 7.0)) - 0.5;
    float band = 0.5 + 0.5 * sin(lat * 13.0 + 2.0 * sw + 1.3 * sin(lon * 2.0));
    float cloud = n3(q * vec3(5.0, 9.0, 5.0) + vec3(4.0, 1.0, 9.0));
    float fine = n3(q * vec3(11.0, 17.0, 11.0) + vec3(2.0, 6.0, 3.0));
    vec3 deep = vec3(0.60, 0.45, 0.25), light = vec3(0.88, 0.79, 0.54), pale = vec3(0.96, 0.90, 0.70);
    alb = mix(deep, light, smoothstep(0.26, 0.76, 0.55 * band + 0.45 * cloud));
    alb = mix(alb, pale, 0.32 * smoothstep(0.60, 0.86, cloud * 0.65 + fine * 0.35));
    alb *= 0.92 + 0.14 * fine;
    atmo = vec3(0.96, 0.82, 0.50);
    atmoStrength = 1.0;
    atmoWidth = 0.12;
  } else if (style == 13) {
    // Mars: rust-coloured plains, dark basaltic albedo features, dusty basins, canyon streak and polar caps.
    float broad = n3(q * 2.2 + vec3(5.0, 1.0, 2.0));
    float dark = n3(q * 3.1 + vec3(1.0, 2.0, 3.0));
    vec3 base = mix(vec3(0.60, 0.28, 0.15), vec3(0.78, 0.47, 0.27), smoothstep(0.25, 0.78, broad));
    float belt = smoothstep(0.48, 0.68, dark + 0.18 * sin(lat * 5.0 + lon * 1.5));
    base = mix(base, vec3(0.26, 0.12, 0.08), 0.70 * belt);
    float dust = smoothstep(0.58, 0.82, n3(q * 7.0 + vec3(9.0, 4.0, 1.0)));
    base = mix(base, vec3(0.82, 0.57, 0.35), 0.32 * dust);
    float canyon = smoothstep(0.16, 0.0, abs(lat + 0.04)) * smoothstep(0.40, 0.80, n3(q * vec3(10.0, 30.0, 10.0) + vec3(4.0)));
    base = mix(base, vec3(0.24, 0.10, 0.06), 0.42 * canyon);
    float cap = smoothstep(0.78, 0.87, abs(q.y) + 0.07 * (n3(q * 7.0 + vec3(2.0, 8.0, 5.0)) - 0.5));
    base = mix(base, vec3(0.90, 0.88, 0.84), 0.88 * cap);
    base *= 0.84 + 0.30 * n3(q * vec3(14.0, 10.0, 14.0) + vec3(7.0));
    alb = base;
    atmo = vec3(0.56, 0.68, 0.94);
    atmoStrength = 0.34;
    atmoWidth = 0.035;
  } else if (style == 14) {
    // Jupiter: turbulent cream/rust belts, finer zonal bands, the Great Red Spot, ovals and polar hoods.
    float turb = n3(q * vec3(2.5, 7.0, 2.5) + vec3(2.0, 5.0, 1.0)) - 0.5;
    float b = lat + 0.08 * turb + 0.025 * sin(lon * 3.0 + lat * 8.0);
    float bands = 0.5 + 0.5 * sin(b * 23.0 + 0.7 * sin(lon * 2.0) + 1.4 * turb);
    float fine = 0.5 + 0.5 * sin(b * 51.0 + 1.8 * (n3(q * 9.0 + vec3(3.0)) - 0.5));
    vec3 cream = vec3(0.88, 0.80, 0.64), rust = vec3(0.55, 0.32, 0.20), tan = vec3(0.73, 0.49, 0.30);
    alb = mix(cream, rust, smoothstep(0.34, 0.74, bands));
    alb = mix(alb, tan, 0.34 * smoothstep(0.42, 0.82, fine));
    alb *= 0.86 + 0.24 * (n3(q * vec3(4.0, 16.0, 4.0) + vec3(6.0)) - 0.5);
    float dlon = atan(sin(lon - 1.15), cos(lon - 1.15));
    vec2 sp = vec2(dlon * cos(lat) / 0.52, (lat + 0.32) / 0.19);
    float sd = length(sp), spot = smoothstep(1.0, 0.62, sd);
    float swirl = 0.5 + 0.5 * sin(atan(sp.y, sp.x) * 2.0 + sd * 6.0);
    alb = mix(alb, mix(vec3(0.54, 0.19, 0.11), vec3(0.80, 0.35, 0.20), swirl), 0.88 * spot);
    float oval = smoothstep(0.74, 0.90, n3(q * vec3(9.0, 20.0, 9.0) + vec3(4.0, 2.0, 8.0)));
    alb = mix(alb, vec3(0.94, 0.92, 0.84), 0.35 * oval * smoothstep(0.08, 0.35, abs(lat)));
    alb = mix(alb, vec3(0.48, 0.42, 0.38), 0.45 * smoothstep(0.78, 0.95, abs(lat) + 0.04 * turb));
    atmo = vec3(0.86, 0.73, 0.54);
    atmoStrength = 0.58;
    atmoWidth = 0.045;
  } else if (style == 15) {
    // Saturn: soft gold bands, subtle storms and a bluish-grey polar hood, plus its ring system in solarBodies.
    float turb = n3(q * vec3(2.2, 6.0, 2.2) + vec3(5.0, 2.0, 8.0)) - 0.5;
    float b = lat + 0.06 * turb;
    float bands = 0.5 + 0.5 * sin(b * 19.0 + 0.9 * sin(lon * 2.0) + 1.2 * turb);
    float fine = 0.5 + 0.5 * sin(b * 45.0 + 1.7 * (n3(q * 9.0 + vec3(7.0)) - 0.5));
    vec3 pale = vec3(0.92, 0.83, 0.62), gold = vec3(0.78, 0.62, 0.38), tan = vec3(0.84, 0.70, 0.46);
    alb = mix(pale, tan, smoothstep(0.28, 0.66, bands));
    alb = mix(alb, gold, 0.35 * smoothstep(0.43, 0.82, fine));
    alb *= 0.90 + 0.18 * (n3(q * vec3(4.0, 14.0, 4.0) + vec3(8.0)) - 0.5);
    alb = mix(alb, vec3(0.48, 0.52, 0.50), 0.36 * smoothstep(0.76, 0.94, abs(lat) + 0.04 * turb));
    atmo = vec3(0.92, 0.80, 0.56);
    atmoStrength = 0.46;
    atmoWidth = 0.04;
  } else if (style == 16) {
    // Uranus: pale cyan methane haze, faint zonal banding and a brighter polar hood.
    float turb = n3(q * vec3(2.0, 5.0, 2.0) + vec3(7.0, 3.0, 1.0)) - 0.5;
    float bands = 0.5 + 0.5 * sin(lat * 10.0 + 0.6 * sin(lon * 2.0) + 0.8 * turb);
    vec3 c1 = vec3(0.52, 0.80, 0.85), c2 = vec3(0.66, 0.90, 0.93), c3 = vec3(0.40, 0.68, 0.77);
    alb = mix(c1, c2, 0.55 * bands);
    alb = mix(alb, c3, 0.28 * smoothstep(0.52, 0.82, n3(q * 3.0 + vec3(2.0, 4.0, 6.0))));
    alb = mix(alb, vec3(0.80, 0.94, 0.95), 0.34 * smoothstep(0.58, 0.80, abs(lat)));
    atmo = vec3(0.56, 0.86, 0.94);
    atmoStrength = 0.52;
    atmoWidth = 0.045;
  } else if (style == 17) {
    // Neptune: deep azure bands, the Great Dark Spot and high white methane cirrus streaks.
    float turb = n3(q * vec3(2.5, 6.0, 2.5) + vec3(3.0, 7.0, 5.0)) - 0.5;
    float b = lat + 0.05 * turb;
    float bands = 0.5 + 0.5 * sin(b * 15.0 + 1.1 * (n3(q * 4.0 + vec3(5.0)) - 0.5));
    vec3 c1 = vec3(0.16, 0.32, 0.72), c2 = vec3(0.28, 0.48, 0.85), c3 = vec3(0.11, 0.22, 0.58);
    alb = mix(c1, c2, 0.70 * bands);
    alb = mix(alb, c3, 0.40 * smoothstep(0.45, 0.76, n3(q * vec3(3.0, 7.0, 3.0) + vec3(9.0))));
    float dlon = atan(sin(lon - 1.6), cos(lon - 1.6));
    float sd = length(vec2(dlon * cos(lat) / 0.44, (lat + 0.32) / 0.18));
    alb = mix(alb, vec3(0.045, 0.09, 0.28), 0.82 * smoothstep(1.0, 0.55, sd));
    float streak = smoothstep(0.54, 0.72, n3(q * vec3(10.0, 28.0, 10.0) + vec3(3.0))) * smoothstep(0.14, 0.40, abs(lat));
    alb = mix(alb, vec3(0.86, 0.93, 1.0), 0.55 * streak);
    atmo = vec3(0.32, 0.52, 0.96);
    atmoStrength = 0.64;
    atmoWidth = 0.045;
  } else if (style == 18) {
    // Pluto: tan tholin terrain, dark equatorial belt, bright Tombaugh Regio heart and blue nitrogen haze.
    float mott = n3(q * 3.0 + vec3(6.0, 2.0, 4.0));
    alb = mix(vec3(0.46, 0.34, 0.27), vec3(0.78, 0.65, 0.50), smoothstep(0.22, 0.80, mott));
    float belt = smoothstep(0.36, 0.74, n3(q * vec3(4.0, 5.0, 4.0) + vec3(10.0))) * smoothstep(0.72, 0.20, abs(lat + 0.04));
    alb = mix(alb, vec3(0.20, 0.13, 0.10), 0.68 * belt);
    vec3 heart = normalize(vec3(-0.35, 0.22, 0.90));
    float spot = smoothstep(0.58, 0.22, acos(clamp(dot(q, heart), -1.0, 1.0)));
    alb = mix(alb, vec3(0.90, 0.84, 0.74), 0.82 * spot);
    alb *= 0.84 + 0.28 * n3(q * 9.0 + vec3(2.0, 5.0, 1.0));
    atmo = vec3(0.42, 0.56, 0.86);
    atmoStrength = 0.38;
    atmoWidth = 0.05;
  } else if (style == 20) {
    // Icy dwarf planets: bright frost plains cut by darker patchy seams.
    alb = mix(alb, vec3(0.88, 0.88, 0.86), 0.36 * smoothstep(0.42, 0.78, n3(q * 3.0 + vec3(4.0))));
    float crack = smoothstep(0.10, 0.0, abs(n3(q * 7.0 + vec3(2.0)) - 0.5));
    alb = mix(alb, vec3(0.42, 0.38, 0.36), 0.38 * crack);
    alb *= 0.84 + 0.28 * n3(q * 18.0 + vec3(9.0));
    atmo = vec3(0.60, 0.72, 0.92);
    atmoStrength = 0.08;
    atmoWidth = 0.02;
  } else if (style == 19 || style == 21 || style == 27) {
    // Rocky small bodies and moons: cratered, mottled regolith with bright rims.
    float grain = n3(q * 4.0 + vec3(1.0, 2.0, 3.0)), fine = n3(q * 14.0 + vec3(7.0, 1.0, 4.0));
    float pit = n3(q * 28.0 + vec3(11.0, 5.0, 8.0));
    alb *= 0.72 + 0.52 * grain;
    alb = mix(alb, alb * 0.55, 0.35 * smoothstep(0.55, 0.78, grain));
    float rim = smoothstep(0.60, 0.72, pit) * (1.0 - smoothstep(0.78, 0.90, pit));
    alb = mix(alb, min(alb * 1.35 + 0.06, vec3(1.0)), 0.55 * rim);
    alb *= 0.94 + 0.10 * fine;
  } else if (style == 22) {
    // Io: sulphur yellows, orange flows, dark volcanic centres and pale frost.
    float n = n3(q * 4.0 + vec3(2.0, 5.0, 1.0)), m = n3(q * 11.0 + vec3(7.0, 3.0, 9.0));
    alb = mix(vec3(0.80, 0.68, 0.25), vec3(0.92, 0.82, 0.40), 0.55 + 0.45 * sin(lat * 18.0 + n * 7.0));
    alb = mix(alb, vec3(0.42, 0.16, 0.08), 0.55 * smoothstep(0.58, 0.80, n));
    alb = mix(alb, vec3(0.95, 0.88, 0.55), 0.35 * smoothstep(0.65, 0.85, m));
    atmo = vec3(0.90, 0.50, 0.20);
    atmoStrength = 0.08;
    atmoWidth = 0.02;
  } else if (style == 23) {
    // Europa: pale ice crossed by reddish lineae and bluish fractures.
    float ice = n3(q * 3.0 + vec3(1.0, 4.0, 2.0));
    alb = mix(vec3(0.80, 0.78, 0.72), vec3(0.92, 0.90, 0.86), ice);
    float line = smoothstep(0.06, 0.0, abs(n3(q * 5.0 + vec3(4.0, 2.0, 7.0)) - 0.5));
    float line2 = smoothstep(0.05, 0.0, abs(n3(q * 9.0 + vec3(8.0, 3.0, 1.0)) - 0.5));
    alb = mix(alb, vec3(0.50, 0.34, 0.24), 0.55 * line);
    alb = mix(alb, vec3(0.38, 0.44, 0.55), 0.35 * line2);
    alb *= 0.90 + 0.16 * n3(q * 20.0 + vec3(5.0));
    atmo = vec3(0.60, 0.72, 0.90);
    atmoStrength = 0.06;
    atmoWidth = 0.02;
  } else if (style == 24) {
    // Ganymede and Callisto: dark cratered crusts with brighter grooved terrain.
    float g = n3(q * 3.0 + vec3(5.0, 1.0, 8.0)), f = n3(q * 10.0 + vec3(2.0, 6.0, 4.0));
    float grooved = 0.5 + 0.5 * sin(lat * 34.0 + 5.0 * g);
    alb *= 0.70 + 0.52 * g;
    alb = mix(alb, vec3(0.70, 0.66, 0.58), 0.42 * smoothstep(0.55, 0.78, g) * grooved);
    alb = mix(alb, alb * 0.46, 0.32 * smoothstep(0.58, 0.84, f));
  } else if (style == 25) {
    // Titan: a thick orange organic haze shell over a hidden surface.
    float haze = n3(q * vec3(3.0, 5.0, 3.0) + vec3(4.0, 1.0, 7.0)) - 0.5;
    alb = mix(vec3(0.88, 0.64, 0.30), vec3(0.62, 0.38, 0.15), 0.45 + 0.25 * haze + 0.18 * sin(lat * 8.0));
    alb *= 0.90 + 0.20 * n3(q * 8.0 + vec3(5.0));
    atmo = vec3(0.95, 0.66, 0.28);
    atmoStrength = 1.15;
    atmoWidth = 0.11;
  } else if (style == 26) {
    // Enceladus: brilliant ice cut by blue tiger-stripe fractures with a faint plume haze.
    alb = mix(vec3(0.86, 0.88, 0.90), vec3(0.96, 0.97, 0.98), n3(q * 4.0 + vec3(3.0, 2.0, 6.0)));
    float crack = smoothstep(0.05, 0.0, abs(n3(q * 8.0 + vec3(6.0, 1.0, 4.0)) - 0.5));
    alb = mix(alb, vec3(0.50, 0.72, 0.90), 0.45 * crack);
    atmo = vec3(0.62, 0.78, 0.98);
    atmoStrength = 0.22;
    atmoWidth = 0.04;
  } else {
    // Default old-style rocky look for any unlisted body.
    float grain = n3(q * 4.0 + vec3(1.0, 2.0, 3.0));
    alb *= 0.72 + 0.52 * grain;
  }
}

// Ring disc in Saturn's or Uranus's equatorial plane. p is measured in body radii, axis is the spin axis in the
// chart frame; the planet's shadow darkens the part of the ring behind it.
bool solarRing(int style, vec3 d, vec3 dir, float width, vec3 axis, vec3 sun, float flux, out vec3 ringCol,
               out float ringAlpha, out float tPlane) {
  ringCol = vec3(0.0);
  ringAlpha = 0.0;
  tPlane = 0.0;
  if (style != 15 && style != 16) return false;
  vec3 a = length(axis) > 0.1 ? normalize(axis) : vec3(0.0, 1.0, 0.0);
  float denom = dot(d, a);
  if (abs(denom) < 1.0e-5) return false;
  vec3 center = dir / width;
  float tp = dot(center, a) / denom;
  if (!(tp > 0.0)) return false;
  vec3 p = d * tp - center;
  float r = length(p);
  float inner = style == 15 ? 1.22 : 1.78, outer = style == 15 ? 2.32 : 2.08;
  if (r < inner || r > outer) return false;
  float density = 0.0;
  vec3 col = vec3(0.0);
  if (style == 15) {
    float cRing = smoothstep(1.20, 1.28, r) * (1.0 - smoothstep(1.50, 1.56, r));
    float bRing = smoothstep(1.50, 1.58, r) * (1.0 - smoothstep(1.92, 1.97, r));
    float cassini = smoothstep(1.92, 1.96, r) * (1.0 - smoothstep(2.02, 2.06, r));
    float aRing = smoothstep(2.02, 2.08, r) * (1.0 - smoothstep(2.25, 2.30, r));
    float encke = smoothstep(2.19, 2.20, r) * (1.0 - smoothstep(2.21, 2.22, r));
    density = (0.22 * cRing + 0.95 * bRing + 0.08 * cassini + 0.72 * aRing) * (1.0 - 0.75 * encke);
    float grain = vnoise(vec2(r * 40.0, 3.0));
    col = mix(vec3(0.62, 0.54, 0.42), vec3(0.92, 0.84, 0.66), 0.55 + 0.45 * bRing) * (0.82 + 0.36 * grain);
  } else {
    float epsilon = smoothstep(1.80, 1.84, r) * (1.0 - smoothstep(1.98, 2.02, r));
    density = 0.28 * epsilon;
    col = vec3(0.55, 0.65, 0.72);
  }
  if (density <= 0.002) return false;
  float sunAlong = dot(p, sun);
  if (sunAlong < 0.0 && length(p - sun * sunAlong) < 1.0) density *= 0.16;
  float sunElev = abs(dot(a, sun));
  float lit = 0.35 + 0.65 * sqrt(max(sunElev, 0.0));
  ringCol = col * sunWhite() * flux * (14.0 * lit * (0.42 + 0.58 * density));
  ringAlpha = clamp(density * 0.90, 0.0, 0.95);
  tPlane = tp;
  return true;
}

// Star-system bodies: camera-relative directions already converted to float on the processor. Each resolved body
// gets body-fixed surface/cloud detail, lighting and an atmospheric shell; below 1.5 pixels it switches smoothly
// to an energy-conserving PSF point so distant stars and planets never vanish between pixels.
vec4 solarBodies(vec3 d, float angle) {
  vec4 best = vec4(0.0);
  int n = PL.solarCount.x;
  for (int i = 0; i < n; i++) {
    vec4 a = PL.solar[4 * i], col = PL.solar[4 * i + 1], sunv = PL.solar[4 * i + 2], extra = PL.solar[4 * i + 3];
    vec3 dir = a.xyz;
    float width = a.w;
    if (width <= 0.0 || dot(d, dir) <= 0.0) continue;
    int kind = int(col.a + 0.5);
    float reachMul = kind == 15 ? 2.45 : (kind == 16 ? 2.15 : (kind >= 12 ? 1.6 : 1.0));
    float away = length(cross(d, dir));
    if (away > width * reachMul + 2.0 * angle) continue;
    float D = 1.0 / width, b = dot(d, dir) * D, q = max(1.0 - away * away * D * D, 0.0), t = b - sqrt(q);
    float flux = max(sunv.w, 0.0), mu0 = max(dot(sunv.xyz, -dir), 0.0);
    float pixels = width / max(angle, 1e-7);
    float psf = 1.0 - smoothstep(0.5, 1.5, pixels);
    float r = max(width, angle * 0.65);
    float g = exp(-away * away / max(r * r, 1e-12)) / max(3.14159265 * r * r, 1e-12);
    float solid = 3.14159265 * width * width;
    float pointEnergy = g * solid;  // integrates to the resolved disc's flux
    vec3 discBase = col.rgb * sunWhite() * flux;
    vec3 pointColor = (kind == 3 ? discBase * (18.0 * mu0 + 0.02) : discBase * (0.25 + 0.75 * mu0) * 3.0) * pointEnergy;
    float pointAlpha = clamp(pointEnergy * (kind == 3 ? 1.0 : 0.25 + flux * 2.0), 0.0, 1.0);
    if (kind == 4 && psf >= 0.5) {
      // Statistical belt sample: a sub-pixel point standing for an aggregate of unresolved bodies. Keep the
      // physical radius for resolved close approaches, but from afar render only a faint dust/albedo point.
      vec3 dust = col.rgb * (0.35 + 0.65 * mu0) * (0.035 + 0.10 * min(flux, 1.0));
      float dustAlpha = clamp(0.08 + 0.18 * min(flux, 1.0), 0.0, 0.45);
      if (dustAlpha > best.a) best = vec4(dust, dustAlpha);
      continue;
    }
    if (psf >= 0.999) {
      if (pointAlpha > best.a) best = vec4(pointColor, pointAlpha);
      continue;
    }
    bool discHit = away <= width + angle;
    vec3 axis = extra.xyz;
    float spin = extra.w;
    vec3 disc = vec3(0.0), atmo = vec3(0.0);
    float atmoStrength = 0.0, atmoWidth = 0.0;
    if (discHit) {
      vec3 nrm = normalize(d * t - dir * D);
      vec3 bq;
      float lat, lon;
      solarOrientation(nrm, axis, spin, bq, lat, lon);
      vec3 alb = col.rgb;
      solarSurface(kind, bq, lat, lon, alb, atmo, atmoStrength, atmoWidth);
      float mu = dot(nrm, sunv.xyz);
      float day = smoothstep(-0.07, 0.06, mu);
      float facing = max(-dot(nrm, d), 0.0);
      float limb = sqrt(max(1.0 - facing * facing, 0.0));
      float sunTerm = max(mu, 0.0) * smoothstep(-0.035, 0.05, mu);
      disc = alb * sunWhite() * (0.025 * day + 14.0 * flux * sunTerm);
      disc *= 0.78 + 0.22 * limb;
      if (atmoStrength > 0.0) {
        float rim = pow(1.0 - facing, 2.6);
        disc += atmo * sunWhite() * flux * (0.015 + 9.0 * pow(max(mu, 0.0), 0.7)) * rim * atmoStrength * 0.55;
      }
    }
    float edge = smoothstep(width + angle, width - angle, away);
    vec3 finalCol = vec3(0.0);
    float finalAlpha = 0.0;
    bool any = false;
    if (discHit) {
      finalCol = disc;
      finalAlpha = edge;
      any = true;
    }
    if (kind == 15 || kind == 16) {
      vec3 ringCol;
      float ringAlpha, tPlane;
      if (solarRing(kind, d, dir, width, axis, sunv.xyz, flux, ringCol, ringAlpha, tPlane)) {
        if (!discHit) {
          finalCol = ringCol;
          finalAlpha = ringAlpha;
          any = true;
        } else if (tPlane < t) {
          finalCol = mix(finalCol, ringCol, ringAlpha);
        }
      }
    }
    if (atmoStrength > 0.0 && !discHit) {
      float over = max(away - width, 0.0) / max(width, 1.0e-6);
      float band = exp(-over / max(atmoWidth * 0.42, 0.012));
      vec3 sideDir = normalize(d - dir * dot(d, dir));
      vec3 sunPerp = sunv.xyz - dir * dot(sunv.xyz, dir);
      float sp = length(sunPerp);
      float sideLit = sp > 1.0e-4 ? dot(sideDir, sunPerp / sp) : 1.0;
      float lit = 0.18 + 0.82 * smoothstep(-0.65, 0.45, sideLit);
      float back = smoothstep(0.15, -0.45, dot(dir, sunv.xyz));
      lit *= 1.0 + 0.75 * back;
      vec3 halo = atmo * sunWhite() * flux * (lit * band * (0.45 + 1.35 * atmoStrength));
      float ha = clamp(band * atmoStrength * 0.42, 0.0, 0.82);
      if (ha > 0.002 && (!any || ha > finalAlpha)) {
        finalCol = halo;
        finalAlpha = ha;
        any = true;
      }
    }
    if (any && finalAlpha > best.a) best = vec4(finalCol, finalAlpha);
  }
  return best;
}

// Integrated unresolved asteroid/Kuiper-belt flux, packed by the processor into the two unused solar slots:
// slot 126 = ecliptic normal in view space + shader intensity, slot 127 = observer-to-Sun direction + mag/arcsec^2.
vec3 solarBeltGlow(vec3 d) {
  vec4 band = PL.solar[504];
  if (band.w <= 0.0 || dot(band.xyz, band.xyz) < 0.25) return vec3(0.0);
  float z = dot(d, normalize(band.xyz));
  float broad = exp(-z * z / (2.0 * 0.20 * 0.20));
  float narrow = exp(-z * z / (2.0 * 0.08 * 0.08));
  vec4 sd = PL.solar[508];
  float sunward = 0.35 + 0.65 * pow(max(dot(d, normalize(sd.xyz)), 0.0), 3.0);
  return vec3(0.86, 0.80, 0.68) * band.w * (0.65 * narrow + 0.35 * broad) * sunward;
}

vec4 otherBall(int which, vec3 d, vec3 M, float wide) {
  float angle = 2.0 / (pc.g.fy * pc.g.res.y), away = length(cross(d, M));
  if (dot(d, M) <= 0.0 || away > wide + 2.0 * angle) return vec4(0.0);
  float D = 1.0 / wide, b = dot(d, M) * D, q = max(1.0 - away * away * D * D, 0.0), t = b - sqrt(q),
        edge = smoothstep(wide + angle, wide - angle, away);
  return vec4(bodyLook(which, normalize(d * t - M * D), pc.g.day.xyz, d, t, angle), edge);
}

vec3 blueRim(vec3 d, vec3 M, float wide) {
  float over = length(cross(d, M)) / wide - 1.0;
  if (over < 0.0 || dot(d, M) < 0.0) return vec3(0.0);
  vec3 side = normalize(d - M * dot(d, M));
  return farAir() * vec3(0.25, 0.55, 1.30) * 1.6 * exp(-over * 22.0) * smoothstep(-0.5, 0.4, dot(side, pc.g.day.xyz));
}

// Solar eclipse: a soft white-gold corona for a total eclipse, or a thin ring of fire for an annular one
vec3 solarCorona(vec3 d, vec3 M, float wide, float total, float annular) {
  if (dot(d, M) <= 0.0 || total + annular <= 0.0) return vec3(0.0);
  float away = length(cross(d, M)), px = 2.0 / (pc.g.fy * pc.g.res.y);
  vec3 u = normalize(cross(M, abs(M.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0))), v = cross(M, u);
  float a = bearing(dot(d, v), dot(d, u)), rays = 0.55 + 0.30 * sin(a * 11.0 + pc.g.time * 0.03) + 0.15 * sin(a * 23.0 - 1.7);
  vec3 col = vec3(0.0);
  if (total > 0.0) {
    float x = max(away - wide, 0.0), r = x / max(0.42 * wide, 1e-4);
    col += vec3(1.0, 0.88, 0.68) * total *
           (2.6 * exp(-x / (0.11 * wide + px)) + 0.9 * exp(-x / (0.55 * wide + px))) * (0.75 + 0.25 * rays);
    col += vec3(1.0, 0.93, 0.80) * total * 0.75 * exp(-r * r) * smoothstep(wide, wide + px, away);
  }
  if (annular > 0.0) {
    float x = (away - wide) / max(0.035 * wide + px * 0.75, 1e-4);
    col += vec3(1.0, 0.86, 0.58) * annular * (18.0 * exp(-x * x) + 2.0 * exp(-max(away - wide, 0.0) / (0.25 * wide)));
  }
  return col;
}

// a stroke of lightning: a line from the clouds to the ground that turns at random at every size, with branches, and the light it
// throws on the clouds
float bent(float y, float seed) {
  float r = 0.0, a = 1.0, f = 3.0;
  for (int i = 0; i < 6; i++) {
    float q = y * f + 7.3 * seed, k = floor(q);
    r += a * (mix(hash3(ivec2(int(k), int(seed) * 8 + i), 91).x, hash3(ivec2(int(k) + 1, int(seed) * 8 + i), 91).x, q - k) - 0.5);
    a *= 0.52;
    f *= 2.1;
  }
  return r;
}

vec3 lightning(vec3 d, float cloud) {
  float flash = pc.g.weather.w, away = pc.g.bolt.w;
  if (flash <= 0.002 || away <= 0.0) return vec3(0.0);
  vec2 f = normalize(pc.g.bolt.xy);
  float ahead = dot(d.xz, f);
  vec3 glow = vec3(0.65, 0.75, 1.0) * flash * cloud * 0.9 * exp(-2.5 * (1.0 - ahead)) * 0.7;
  if (ahead < 0.2) return glow;
  float x = dot(d.xz, vec2(-f.y, f.x)) / ahead * away, y = d.y / ahead * away + PL.alt, top = 1550.0, h = y / top;
  if (h < -0.05 || h > 1.0) return glow;
  float seed = pc.g.bolt.z, thin = 1.6 + away * 1.2 / (pc.g.fy * pc.g.res.y), sum = 0.0;
  float at = 420.0 * (bent(h, seed) - bent(1.0, seed)), l = abs(x - at);
  sum += thin / (l + 0.25 * thin) * smoothstep(60.0 * thin, 0.0, l);
  for (int i = 1; i < 5; i++) {
    vec3 r = hash3(ivec2(i, int(seed)), 93);
    float h0 = 0.35 + 0.55 * r.x, len = 0.15 + 0.25 * r.y, u = (h0 - h) / len;
    if (u < 0.0 || u > 1.0) continue;
    float b = 420.0 * (bent(h0, seed) - bent(1.0, seed)) + (r.z < 0.5 ? -1.0 : 1.0) * u * len * 900.0 +
              160.0 * (bent(h, seed + float(i) * 13.0) - bent(h0, seed + float(i) * 13.0)),
          k = abs(x - b);
    sum += 0.45 * (1.0 - u) * thin / (k + 0.25 * thin) * smoothstep(40.0 * thin, 0.0, k);
  }
  return glow + vec3(0.75, 0.82, 1.0) * min(flash * 1.6, 2.0) * sum * 2.2;
}

// Stable per-star hash from the star's 3D cell, so twinkle stays locked to the sky sphere as the camera turns.
float hash31(vec3 p) {
  p = fract(p * 0.1031);
  p += dot(p, p.yzx + 33.33);
  return fract((p.x + p.y) * p.z);
}

float starTwinkle(vec3 cellId, float time, float minBright) {
  float seed = hash31(cellId), phase = seed * 6.2831853, speed = mix(1.5, 4.5, fract(seed * 17.3));
  float wave = 0.65 * sin(time * speed + phase) + 0.35 * sin(time * (speed * 2.31) + phase * 1.7);
  float unit = pow(wave * 0.5 + 0.5, 2.0);
  return mix(minBright, 1.0, unit);
}

void main() {
  vec3 d = normalize(vD);
  if (isUnder()) {
    px = 1.0;
    o = vec4(finish(vec3(0.0), pc.g.cam + d * 60.0), 1.0);
    return;
  }
  {
    float lit, m = dot(d, pc.g.day.xyz);
    vec4 k = cloudsSeen(d, 1e7, lit);
    vec3 T, c = airAlong(d, 1e7, 14, T);
    float open = 1.0 - k.a;
    vec3 w = PL.cx * d.x + PL.cn * d.y + PL.cz * d.z, g = w * 260.0;
    ivec3 i = ivec3(floor(g));
    vec3 h = hash3(i.xy, i.z + 4000), f = fract(g) - 0.5 - (h.yzx - 0.5) * 0.5;
    float space = AIRLESS ? 1.0 : (WILD ? smoothstep(1500.0, 6000.0, PL.alt) : smoothstep(8000.0, 50000.0, PL.alt));
    if (h.x > mix(0.988, 0.965, space))
      c += (1.0 + 7.0 * space) * T * vec3(0.9 + 0.2 * h.y, 1.0, 1.1 - 0.2 * h.y) * 0.9 * raised(h.z, 3.0) *
           smoothstep(0.22, 0.05, length(f)) * smoothstep(0.35, 0.0, dot(c, vec3(0.4))) *
           starTwinkle(vec3(i), pc.g.time, 0.30);
    {
      // only where it is dark enough to be seen
      float see = smoothstep(0.30, 0.02, dot(c, vec3(0.4))) * open * dot(T, vec3(0.3333));
      if (see > 0.01) c += T * (deepSky(w, see) * (0.55 + 0.75 * space) + beltGlow(w) * see * mix(0.22, 1.0, space) + solarBeltGlow(d) * see);
    }
    c += sunWhite() * T * (smoothstep(0.99996, 0.99999, m) * 40.0 + 0.02 * raised(max(m, 0.0), 900.0)) * open;
    vec3 M = pc.g.moon.xyz;
    float mm = dot(d, M), wide = pc.g.moon.w;
    {
      vec3 glow = vec3(0.0);
      bool broken = pc.g.gone.x > 0.0;
      vec4 b = broken ? brokenBall(d, M, wide, glow) : vec4(0.0);
      if (b.a > 0.0) c = mix(c, (AIRLESS || PL.alt > 12000.0 ? vec3(0.0) : airAlong(d, 1e7, 8, T)) + T * b.rgb, b.a);
      if (LUNA && PL.ices.w != 3 && !broken) c += blueRim(d, M, wide);
      if (broken) c += T * glow + vec3(1.0, 0.9, 0.75) * pc.g.gone.z * (0.25 + 1.2 * raised(max(mm, 0.0), 6.0));
    }
    // the moon or the planet, and the other worlds
    [[dont_unroll]] for (int i = pc.g.gone.x > 0.0 ? 1 : 0; i < 3; i++) {
      vec4 q = i == 0 ? vec4(M, wide) : PL.worlds[i - 1];
      if (dot(d, q.xyz) <= 0.0) continue;
      vec4 b = otherBall(i == 0 ? (LUNA && PL.ices.w != 3 ? 0 : 1) : PL.blockOn[i], d, q.xyz, q.w);
      if (b.a > 0.0) c = mix(c, (AIRLESS || PL.alt > 12000.0 ? vec3(0.0) : airAlong(d, 1e7, 8, T)) + T * b.rgb, b.a);
    }
    {
      vec4 b = solarBodies(d, 2.0 / (pc.g.fy * pc.g.res.y));
      if (b.a > 0.0) c = mix(c, (AIRLESS || PL.alt > 12000.0 ? vec3(0.0) : airAlong(d, 1e7, 8, T)) + T * b.rgb, b.a);
    }
    float solarCov = pc.g.moonState[1].z, solarTotal = pc.g.moonState[1].x, solarAnnular = pc.g.moonState[1].y;
    if (solarCov > 0.0001) {
      c *= 1.0 - 0.50 * solarCov * (1.0 - 0.70 * solarAnnular);
      vec3 twilight = mix(vec3(0.020, 0.028, 0.075), vec3(0.060, 0.045, 0.070),
                          smoothstep(-0.2, 0.8, dot(d, pc.g.day.xyz)));
      c = mix(c, twilight + c * 0.07, solarTotal * 0.92);
      c += solarCorona(d, M, wide, solarTotal, solarAnnular);
    }
    if (PL.propN.w > 0) {
      vec4 r = looseRocks(d, 2.0 / (pc.g.fy * pc.g.res.y));
      if (r.a > 0.0) c = mix(c, (AIRLESS || PL.alt > 12000.0 ? vec3(0.0) : airAlong(d, 1e7, 8, T)) + T * r.rgb, r.a);
    }
    if (PL.falls.w == 2) {
      // northern lights over Rime: curtains that wander, green below and violet above
      float night = smoothstep(0.05, -0.12, pc.g.day.y) * smoothstep(0.02, 0.22, d.y) * smoothstep(9000.0, 5000.0, PL.alt);
      if (night > 0.0) {
        vec2 q = d.xz / (d.y + 0.12);
        float s = pc.g.time * 0.03, sum = 0.0, hue = 0.0;
        for (int i = 0; i < 3; i++) {
          vec2 u = q * (0.55 + 0.25 * float(i)) + vec2(3.0 * float(i), s);
          float bend_ = 1.6 * vnoise(u * 0.8 + s) + 0.6 * vnoise(u * 2.3 - s), l = abs(fract(u.x * 0.45 + 0.35 * bend_) - 0.5),
                rays_ = 0.55 + 0.45 * vnoise(vec2(u.x * 14.0 + bend_ * 9.0, u.y * 0.6 + 4.0 * s)), a = smoothstep(0.16, 0.0, l) * rays_;
          sum += a * smoothstep(0.35, 0.65, vnoise(u * 0.5 + 9.0));
          hue += a * l * 6.0;
        }
        c += night * T * sum * mix(vec3(0.05, 0.62, 0.28), vec3(0.34, 0.12, 0.52), clamp(hue + 0.5 * d.y, 0.0, 1.0)) * 0.75;
      }
    }
    c += (LUNA ? 0.0 : 1.0) * T * vec3(0.5, 0.6, 0.8) * 0.10 * raised(max(mm, 0.0), 700.0) * (pc.g.gone.x > 0.0 ? 0.0 : 1.0) *
         smoothstep(0.1, -0.1, pc.g.day.y);
    c = c * (1.0 - k.a) + k.rgb;
    vec4 fog = mist(d, 1e7);
    c += lightning(d, k.a) * (1.0 - 0.6 * fog.a);
    fog.a *= 1.0 - 0.5 * min(pc.g.weather.w, 1.0);
    o = vec4(display(mix(c, fog.rgb, fog.a), gl_FragCoord.xy), 1.0);
    return;
  }
}
