// Smoke, fire and dust as what they are: gas with a depth. Each is a formula for how thick it is at a place, and a ray adds up
// what it meets until it is used up or comes to the scene behind it, so nothing is cut off by a sheet. After shade.glsl.
layout(set = 0, binding = 1) uniform sampler2D sceneZ;  // the finished scene's depth, cameraNear() / distance ahead

// how much of the scene all of it hides, so that the shade between things and mirrors behind it do not show on it (upscale.comp)
layout(location = 1) out vec4 veil;

vec4 veiled(vec4 c) {
  veil = vec4(1.0, 0.0, 0.0, c.a);
  return c;
}

// how far the ray of this pixel goes before it meets something
float roomAlong(vec3 d) {
  float z = texelFetch(sceneZ, ivec2(gl_FragCoord.xy), 0).x;
  return z > 0.0 ? cameraNear() / (z * max(dot(d, pc.g.fwd), 0.05)) : 1e7;
}

// where a ray starts within its first step: spread evenly over neighbouring pixels and frames, so that the average is smooth
float stagger() {
  vec2 p = gl_FragCoord.xy + 5.588238 * mod(pc.g.jit.w, 64.0);
  return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

bool ball(vec3 c, float R, vec3 d, out float a, out float b) {
  vec3 q = pc.g.cam - c;
  float m = dot(q, d), h = m * m - dot(q, q) + R * R;
  a = b = 0.0;
  if (h <= 0.0) return false;
  h = sqrt(h);
  a = max(0.0, -m - h);
  b = -m + h;
  return b > 0.0;
}

// Billows, 0 to about 0.9: round heads with sharp creases between them, and smaller ones on those. flow: how far the small ones
// have moved over the large
const mat3 TURNED = mat3(0.00, 0.80, 0.60, -0.80, 0.36, -0.48, -0.60, -0.48, 0.64);

float billow(vec3 p, int n, float flow) {
  float s = 0.0, a = 0.56, all = 0.0;
  for (int k = 0; k < n; k++) {
    s += a * abs(2.0 * n3(p) - 1.0);
    all += a;
    p = TURNED * p * 2.13 + vec3(7.3, 2.9 - flow, 3.1);
    a *= 0.58;
  }
  return min(1.35 * s / all, 1.0);
}

// what gas and soot send out at this heat: red, orange, and yellow white above 1.3
vec3 glowing(float t) {
  t = max(t, 0.0);
  float q = t * t;
  return vec3(5.2 * q, 1.75 * q * t, 0.34 * q * q * t);
}

// Sunlight in smoke with this much of it (optical depth) towards the sun: some comes straight, more has bounced from soot to
// soot. mu: along the ray, towards the sun
float smokeSun(float od, float mu) {
  float ahead = 0.55 + 1.6 * raised(max(mu, 0.0), 6.0);
  return ahead * exp(-od) + 0.42 * exp(-0.28 * od);
}

// One round puff in n looks. Returns how much of it (optical depth) the ray meets; lit: how much of the sun gets there; at: how
// far away its middle is
float puffGas(vec3 c, float R, vec3 d, vec3 seed, float flow, int n, out float lit, out float at) {
  float t0, t1, od = 0.0;
  lit = at = 0.0;
  if (!ball(c, R, d, t0, t1)) return 0.0;
  t1 = min(t1, roomAlong(d));
  if (t1 <= t0) return 0.0;
  float st = (t1 - t0) / float(n), j = stagger(), mu = dot(d, pc.g.sun);
  for (int i = 0; i < n; i++) {
    float t = t0 + (float(i) + j) * st;
    vec3 q = (pc.g.cam + d * t - c) / R;
    float b = billow(q * 1.25 + seed, 3, flow), edge = 0.30 + 0.80 * b, x = smoothstep(0.0, 0.55, edge - length(q));
    if (x <= 0.0) continue;
    float w = x * st / R;
    lit += w * smokeSun(2.6 * smoothstep(0.0, 0.8, edge + 0.1 - length(q + 0.45 * pc.g.sun)), mu);
    at += w * t;
    od += w;
  }
  lit /= max(od, 1e-4);
  at /= max(od, 1e-4);
  return od;
}
