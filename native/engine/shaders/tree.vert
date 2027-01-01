#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "tree.glsl"
#include "palm.glsl"
#include "broad.glsl"
#include "bodies.glsl"
#include "fire.glsl"
#include "field.glsl"
#include "small.glsl"
// treecover.frag lays down the same depth, and tree.frag asks for exactly that one
invariant gl_Position;
// vO: how open to the sky; vL: picture, kind; vH: its random numbers, height of its foot
layout(location = 0) out vec3 vP;
layout(location = 1) out vec3 vN;
layout(location = 2) out vec2 vT;
layout(location = 3) out float vO;
layout(location = 4) out flat ivec2 vL;
layout(location = 5) out flat vec4 vH;
layout(location = 6) out float vS;
layout(location = 7) out vec4 vW;
layout(location = 8) out flat vec3 vB;
layout(location = 9) out flat float vBlend;

// a corner of square g of a tube or a sheet
vec2 cornerOf(int v, ivec2 g) {
  int q = v / 6, k = v % 6;
  return vec2(q % g.x, q / g.x) + vec2(k == 1 || k == 2 || k == 4, k == 2 || k == 4 || k == 5);
}

// palm.glsl: one corner of a palm. vL.x says which part: 0 trunk, 1 stalk, 2 a leaflet, 3 a sheet of leaflets, 4 a coconut. vS:
// how much sun its own crown lets through
void palmCorner(vec4 t, vec4 e, int kind, int detail) {
  // chopped: its place in PL.cuts. lying: the body that its crown is
  int cut = -1, lying = -1;
  if (e.x < -50.0) {
    lying = int(-99.5 - e.x);
    e.x = 0.0;
    vec4 f = bodyFire(lying, LOG);
    if (f.x > 0.0 || f.y > 0.0) vB = vec3(f.y, f.x, 1.0);
  } else if (e.x > 900.0) {
    int k = int(e.x / 1000.0) - 1;
    e.x -= 1000.0 * float(k + 1);
    vB = vec3(PL.burn[k].zy, 1.0);
    if (e.x > 9.0) {
      cut = int(e.x / 10.0) - 1;
      e.x -= 10.0 * float(cut + 1);
    }
  } else if (e.x > 9.0) {
    cut = int(e.x / 10.0) - 1;
    e.x -= 10.0 * float(cut + 1);
  }
  vec3 C = cut >= 0 ? PL.cuts[cut].yzw : vec3(0.0);
  bool stump = C.y >= 1.0;
  vW = vec4(0.0);
  Palm p = palmOf(kind, e.yzw, t.w);
  int v = gl_VertexIndex;
  float ca = cos(e.x), sa = sin(e.x);
  mat3 R = mat3(vec3(ca, 0, sa), vec3(0, 1, 0), vec3(-sa, 0, ca));
  vec3 x = vec3(0.0), n = vec3(0, 1, 0), d, m, S = pc.g.sun * R;
  vec4 turned = vec4(0, 0, 0, 1);
  vec3 mid = vec3(0.0);
  if (lying >= 0) {
    float hl;
    turned = qmul(pc.g.B[pc.b].d[lying * 5 + 1], qinv(logRest(p, 1.0, 1.0, true, mid, hl)));
    S = qrot(qinv(turned), pc.g.sun);
  }
  vP = vN = vec3(0.0);
  vT = vec2(0.0);
  vO = 1.0;
  vS = 1.0;
  vL = ivec2(0, kind);
  gl_Position = vec4(0, 0, 0, 1);
  // loose: metres this corner gives way to the wind, besides the trunk
  float W = pc.g.wind.w * 0.2,
        gust = min((gustAt(t.xz) * 0.85 + 0.15 * sin(1.3 * W + t.x * 0.31 + t.z * 0.2)) * raised(pc.g.wind.z / 5.0, 1.25), 6.0),
        loose = 0.0, rnd = 0.0, age = 0.0;
  ivec2 tg = trunkGrid(detail), rg = ribGrid(detail), ng = nutGrid(detail);
  int perLeaf = corners(rg) + leafletCorners(detail);
  vec3 top = palmAxis(p, 1.0);
  if (v < corners(tg)) {
    vec2 c = cornerOf(v, tg);
    float h = c.x / float(tg.x), a = c.y / float(tg.y) * 2.0 * PI;
    h = p.tall ? mix(h * h, h, 0.65) : h;
    h = cut >= 0 ? ringsAt(c.x / float(tg.x), -0.05, stump ? C.x : 1.0, C.x, stump ? 0.02 : 1.2 * palmThick(p, C.x) / p.H)
                 : h * 1.05 - 0.05;
    if (lying >= 0) return;
    vec3 o = palmAxis(p, h), al = normalize(palmAxis(p, h + 0.01) - palmAxis(p, h - 0.01)),
         z = normalize(cross(vec3(1, 0, 0), al)), y = cross(al, z);
    n = y * cos(a) + z * sin(a);
    float r = palmThick(p, h);
    x = o + n * r;
    vT = vec2(c.y / float(tg.y), p.H * h);
    if (cut >= 0) {
      vec3 a0 = n;
      float in_ = stump ? 0.0 : notch(p, C, h, o, al, x, n);
      vW = vec4(dot(x - o, y), dot(x - o, z), p.H * h, in_);
    }
    vO = 1.0 - 0.55 * exp(-max(0.0, p.H * (1.0 - h)) / (0.5 * p.L));
  } else if (stump) {  // the face of the cut, where the first leaves would have been
    v -= corners(tg);
    const ivec2 cg = ivec2(4, 16);
    if (v >= corners(cg) || detail == 2) return;
    vec2 c = cornerOf(v, cg) / vec2(cg);
    float a = c.y * 2.0 * PI, r = palmThick(p, C.x) * c.x;
    vec3 al = palmAlong(p, C.x), z = normalize(cross(vec3(1, 0, 0), al)), y = cross(al, z), d = y * cos(a) + z * sin(a);
    float lean = cos(a - C.z) * c.x;
    x = palmAxis(p, C.x) + d * r -
        al *
            (0.10 * r * lean + 0.035 * p.size * (hash3(ivec2(int(c.x * 4.0 + 0.5), int(c.y * 16.0 + 0.5) % 16), p.key).x - 0.35) *
                                   step(0.1, c.x) * step(c.x, 0.9));
    n = al;
    vW = vec4(cos(a) * r, sin(a) * r, p.H * C.x, 1.0);
    vT = vec2(c.y, p.H * C.x);
    vO = 1.0;
  } else if ((v -= corners(tg)) < PALM_LEAVES * perLeaf) {
    int i = v / perLeaf;
    v %= perLeaf;
    if (i >= p.green + p.dry) return;
    Leaf l = palmLeaf(p, i);
    age = l.age;
    rnd = hash3(ivec2(i, p.key), 903).x;
    if (vB.z > 0.0 && leafLeft(vB.x, 0.6, rnd) < 0.0) return;
    float stiff = age > 1.0 ? 0.4 : 1.0;
    l.lift += 0.035 * gust * stiff * sin(2.3 * W + float(i) * 1.7 + t.x);
    l.roll += 0.10 * gust * sin(1.9 * W + float(i) * 2.9);
    if (v < corners(rg)) {  // the stalk and rib: flat and broad where it holds on, thin at the tip
      vec2 c = cornerOf(v, rg);
      float u = c.x / float(rg.x), a = c.y / float(rg.y) * 2.0 * PI;
      x = leafRib(l, u, d, m);
      float th = p.size * (0.005 + 0.016 * (1.0 - u) + 0.020 * exp(-u * 14.0)), wd = th * (1.0 + 2.2 * exp(-u * 11.0));
      n = normalize(l.s * cos(a) / wd + m * sin(a) / th);
      x += l.s * (cos(a) * wd) + m * (sin(a) * th);
      vL.x = 1;
      vT = vec2(u, a);
      loose = u * u * 0.05 * l.len;
    } else {
      v -= corners(rg);
      float u, w, sd;
      vec3 wide;
      if (detail == 0) {
        int j = v / 12, q = v % 12;
        sd = (j & 1) == 0 ? 1.0 : -1.0;
        vec3 h = hash3(ivec2(j, p.key + i * 131), 904);
        u = (float(j / 2) + 0.5 + 0.5 * (h.x - 0.5)) / float(LEAFLETS);
        int k = q % 6;
        bool far = k == 1 || k == 2 || k == 4;
        w = q < 6 ? (far ? 0.42 : 0.0) : (far ? 1.0 : 0.42);
        if (age > 0.7 && h.z < 0.10 * age) w *= 0.45;
        x = leaflet(l, u, sd, w, h.y, n, wide);
        x += wide *
             ((k == 2 || k == 4 || k == 5 ? 1.0 : -1.0) * LEAFLET_HALF * p.size * leafletWide(w) * (age > 1.0 ? 0.6 : 1.0));
        n = normalize(n + (k == 2 || k == 4 || k == 5 ? 0.35 : -0.35) * wide + (h - 0.5) * 0.35);
        vL.x = 2;
        rnd = h.y;
        u = (float(j / 2) + 0.5) / float(LEAFLETS);
      } else {
        ivec2 g = sheetGrid(detail);
        sd = v < corners(g) ? 1.0 : -1.0;
        vec2 c = cornerOf(v % corners(g), g) / vec2(g);
        u = c.x;
        w = c.y;
        x = leaflet(l, u, sd, w, 0.5, n, wide);
        vL.x = 3;
      }
      vT = vec2(u, w);
      loose = (u * u * 0.05 + 0.012 * w * w) * l.len;
      x.y += 0.016 * l.len * w * w * min(gust, 3.0) * sin(6.1 * W + u * 23.0 + float(i) * 2.1 + sd);
    }
    vO = clamp(0.52 + 0.30 * smoothstep(0.1, 1.0, length(x.xz - top.xz) / p.L) + 0.35 * (x.y - top.y) / p.L, 0.15, 1.0);
    vS = palmSun(p, x, S);
  } else {
    v -= PALM_LEAVES * perLeaf;
    if (detail == 2 || vB.x > 0.5) return;
    int i = v / corners(ng);
    if (i >= p.nuts) return;
    vec3 h = hash3(ivec2(i, p.key), 905);
    vec2 c = cornerOf(v % corners(ng), ng) / vec2(ng) * vec2(PI, 2.0 * PI);
    n = vec3(sin(c.x) * cos(c.y), cos(c.x), sin(c.x) * sin(c.y));
    float az = float(i) * 2.2 + h.x, r = p.size * (0.095 + 0.03 * h.y);
    x = top + vec3(cos(az) * 0.22, -0.16 - 0.16 * h.z, sin(az) * 0.22) * p.size + n * r * vec3(1.0, 1.22 - 0.25 * n.y, 1.0);
    vL.x = 4;
    vT = c;
    rnd = h.y;
    age = fract(h.x * 5.0);
    vO = 0.45 + 0.1 * n.y;
  }
  if (vL.x == 0 || vL.x == 4) vS = stump ? 1.0 : palmSun(p, x, S);
  if (lying >= 0) {
    // it lies where its body is. What would be under the ground is laid out on top of it, as far from its stalk as before
    vec3 B = pc.g.B[pc.b].d[lying * 5].xyz, w = B + qrot(turned, x - mid);
    n = qrot(turned, n);
    vec4 g = inWin(w.xz) ? pc.g.DS.d[idx(ivec2(floor(w.xz / DX)))] : vec4(-1e9, 0, 0, 0);
    float low = g.x + 0.015 + 0.10 * rnd * p.size;
    if (w.y < low) {
      vec3 d0 = w - B;
      float l = length(d0), dy = clamp(low - B.y, -l, l), flat_ = length(d0.xz);
      d0.xz *= min(sqrt(max(l * l - dy * dy, 0.0)) / max(flat_, 0.05), 2.2);
      w = B + vec3(d0.x, dy, d0.z);
      if (inWin(w.xz)) w.y = max(pc.g.DS.d[idx(ivec2(floor(w.xz / DX)))].x + 0.015 + 0.10 * rnd * p.size, w.y);
      n = normalize(n + vec3(0, 1.2, 0) * sign(n.y + 0.01));
    }
    w.xz += pc.g.wind.xy * loose * gust * 0.5;
    vP = w;
    vN = n;
    vH = vec4(e.y, age, rnd, g.x > -1e8 ? g.x : B.y);
    vO = max(vO, 0.6);
    vec3 q = vP - pc.g.cam;
    gl_Position = shifted(vec4(dot(q, pc.g.right) * pc.g.fx, -dot(q, pc.g.up) * pc.g.fy, cameraNear(), dot(q, pc.g.fwd)));
    return;
  }
  float bend = 0.0011 * x.y * x.y * min(1.0, 9.0 / max(p.H, 1.0));
  x = R * x;
  n = R * n;
  x.xz += pc.g.wind.xy * (bend * gust * (1.0 + 0.35 * sin(2.1 * W + e.y * 6.28)) + loose * gust);
  vP = t.xyz + x;
  vec2 o = t.xz - pc.g.cam.xz;
  vP.y -= dot(o, o) / (2.0 * PL.R);
  vN = n;
  vH = vec4(e.y, age, rnd, t.y);
  vec3 q = vP - pc.g.cam;
  gl_Position = shifted(vec4(dot(q, pc.g.right) * pc.g.fx, -dot(q, pc.g.up) * pc.g.fy, cameraNear(), dot(q, pc.g.fwd)));
}

// a tree of broad.glsl: its trunk, limbs, branches and twigs as tubes, then the cards with leaves or blossoms
void broadCorner(vec4 t, vec4 e, int kind, int detail) {
  gl_Position = vec4(0, 0, 0, 1);
  vP = vN = vec3(0.0);
  vT = vec2(0.0);
  vL = ivec2(0, kind);
  vO = vS = 1.0;
  vH = vW = vec4(0.0);
  if (e.x > 900.0) {
    int k = int(e.x / 1000.0) - 1;
    e.x -= 1000.0 * float(k + 1);
    vB = vec3(PL.burn[k].zy, 1.0);
  }
  int cut = -1;
  if (e.x > 9.0) {
    cut = int(e.x / 10.0) - 1;
    e.x -= 10.0 * float(cut + 1);
  }
  Broad b = broadOf(kind, e.yzw, t.w);
  vec4 C = cutOf(cut);
  bool down = C.y >= 1.0, off = crownOff(C), up = down;  // up: this corner is on the part that fell
  float left = boleLeft(C);
  Fallen fell_;
  if (down) fell_ = fallenOf(b, C);
  float crownTop = b.mid.y + b.r.y;
  if (vB.z > 0.0) vB.z = crownTop;
  int v = gl_VertexIndex;
  float ca = cos(e.x), sa = sin(e.x), far = distance(t.xyz, pc.g.cam);
  mat3 R = mat3(vec3(ca, 0, sa), vec3(0, 1, 0), vec3(-sa, 0, ca));
  vec3 S = pc.g.sun * R, x, n;
  if (down) S = riseDir(fell_, S);
  float W = pc.g.wind.w * 0.2,
        gust = (down ? 0.15 : 1.0) * min((gustAt(t.xz) * 0.85 + 0.15 * sin(1.3 * W + t.x * 0.31)) * raised(pc.g.wind.z / 5.0, 1.25), 5.0), loose = 0.0,
        rnd = 0.5;
  int own = ownCorners(b.style, detail);
  if (v >= own && vB.x + vB.y > 0.1) return;
  if (down && v >= own) return;
  if (v >= own || b.style == 9) {
    // ice
    vL.x = 2;
    if (v < own) {  // the lip
      vec2 c = cornerOf(v, LIP) / vec2(LIP);
      float a = c.y * 2.0 * PI, w = sin(PI * c.x) + 1e-3, z = cos(PI * c.x),
            bump = 1.0 + 0.16 * sin(z * 9.0 + e.y * 9.0) + 0.08 * sin(z * 23.0 + e.z * 9.0);
      x = vec3(0.10 + 0.46 * w * cos(a) * bump, 0.02 + 0.10 * w * sin(a) * bump, 0.95 * z) * b.size;
      n = normalize(vec3(w * cos(a) / 0.46, w * sin(a) / 0.10, z / 0.95));
      vW = vec4(x, 0.10);
    } else {
      int i = (v - own) / corners(ROD);
      vec2 c = cornerOf((v - own) % corners(ROD), ROD) / vec2(ROD);
      vec3 h = hash3(ivec2(i, b.key), 991), f = hash3(ivec2(i, b.key), 992), base;
      float L, r, low = 0.0;
      if (b.style == 9) {
        float z = 1.86 * (float(i) + h.x) / float(iciclesOf(9, detail)) - 0.93;
        base = vec3(0.10 + 0.42 * sqrt(1.0 - z * z) * (0.70 + 0.30 * f.x), -0.05, z) * b.size;
        low = -3.0 * e.w * base.x;
        L = (0.22 + 0.80 * h.y * h.y) * min(-low * 1.05, 1.2 * b.size);
      } else if (b.style == 6) {
        base = stalk(b, 1 + i % 26, 0.30 + 0.66 * h.x, r);
        L = (0.16 + 0.75 * h.y * h.y) * min(b.size, 1.3);
      } else {
        int s = i % (LIMBS * SUBS);
        Bough q = subOf(b, s / SUBS, s % SUBS);
        base = boughAt(q, 0.15 + 0.8 * h.x);
        L = (0.14 + 0.60 * h.y * h.y) * min(b.size, 1.3);
      }
      float T = 50.0 + 130.0 * f.y, ph = fract(pc.g.time / T + f.z), fell = max(0.0, (ph - 0.93) * T),
            ask = pc.g.time - PL.knock.w - distance(t.xyz + R * base, PL.knock.xyz) / 60.0;
      L *= smoothstep(-0.2, 0.45, ph);
      if (PL.knock.w > 0.0 && ask > 0.0 && distance(t.xyz + R * base, PL.knock.xyz) < 10.0) {
        if (ask < 20.0) fell = max(fell, ask);
        else {
          L *= smoothstep(20.0, 70.0, ask);
          fell = 0.0;
        }
      }
      float drop = 4.905 * fell * fell;
      if (base.y - drop < low - 0.2 * L || L < 0.02) return;
      float a = c.y * 2.0 * PI, u = c.x;
      r = (0.006 + 0.026 * L) *
          (raised(max(1.0 - u, 0.0), 0.75) * (1.0 + 0.12 * sin(u * L * 190.0 + h.z * 9.0)) + 0.5 * exp(-u * 14.0));
      x = base + vec3(cos(a) * r + 0.02 * L * u * (f.x - 0.5), -u * L, sin(a) * r);
      vW = vec4(x, r);
      n = vec3(cos(a), -0.08, sin(a));
      x.y -= drop;
      rnd = h.z;
    }
    vS = b.style == 9 ? 1.0 : max(broadSun(b, x, S), 0.15);
  } else if (b.style > 5) {  // fir, bamboo, cactus
    ivec2 g0 = tubeGrid(b.style, 0, detail), g1 = tubeGrid(b.style, 1, detail);
    int tubes = tubesOf(b.style), c0 = corners(g0), c1 = corners(g1), i = v < c0 ? 0 : c1 > 0 ? 1 + (v - c0) / c1 : tubes;
    if (i < tubes) {
      ivec2 g = i == 0 ? g0 : g1;
      vec2 c = cornerOf(i == 0 ? v : (v - c0) % c1, g) / vec2(g);
      if (b.style == 8) c.x = c.x < 0.6 ? c.x * 1.45 : 0.87 + (c.x - 0.6) * 0.325;
      if (off && (i > 0 || b.style != 6)) return;
      float rim = 1.0;
      bool face = false;
      if (cut >= 0 && i == 0 && b.style == 6) {
        float at = (C.x + 0.08) / b.fork;
        if (down) cutRing(int(c.x * float(g.x) + 0.5), g.x, at, mix(at, 1.0, left), off, c.x, rim, face, up);
        else c.x = ringsAt(c.x, 0.0, 1.0, at, 1.2 * b.thick / b.fork);
        if (left <= 0.0 && up) return;
      }
      float r, r2, a = c.y * 2.0 * PI;
      vec3 o = stalk(b, i, c.x, r),
           d = normalize(stalk(b, i, c.x + 0.01, r2) - stalk(b, i, c.x - 0.01, r2) + vec3(0.0, 1e-5, 0.0)),
           z = normalize(cross(vec3(1.0, 0.0, 0.13), d)), y = cross(d, z);
      n = y * cos(a) + z * sin(a);
      if (b.style == 8) {
        float rib = cos(a * 14.0);
        r *= 1.0 + 0.085 * rib;
        n = normalize(n + (z * cos(a) - y * sin(a)) * 0.75 * sin(a * 14.0) + d * smoothstep(0.90, 1.0, c.x) * 1.5);
      }
      if (b.tall && i == 0) {  // it stands on ribs that run up the trunk
        float deep = 0.10 * exp(-c.x * 9.0) + 0.02, k = 7.0 + floor(3.0 * e.z),
              rib = cos(a * k + 5.0 * e.w) + 0.5 * cos(a * (k + 4.0) + 9.0 * e.z);
        r *= 1.0 + deep * rib;
        n = normalize(n + (z * cos(a) - y * sin(a)) * deep *
                              (k * sin(a * k + 5.0 * e.w) + 0.5 * (k + 4.0) * sin(a * (k + 4.0) + 9.0 * e.z)));
      }
      x = o + (y * cos(a) + z * sin(a)) * r * rim;
      vW = vec4(x, c.x);
      vT = c;
      if (face) {
        n = up && c.x < 0.5 * ((C.x + 0.08) / b.fork + 1.0) ? -d : d;
        x += d * 0.10 * r * (hash3(ivec2(rim > 0.0 ? int(fract(c.y) * 97.0) : 0, int(rim * 3.0)), b.key).x - 0.5);
        vT.x = 10.0 + r * rim;
      } else if (cut >= 0 && !down && i == 0 && b.style == 6 && mouth(r, b.fork * c.x - 0.08 - C.x, C, o, d, x, n) > 0.0)
        vT.x = 10.0 + length(x - o);
      loose = i > 0 && b.style != 8 ? 0.02 * c.x : 0.0;
      rnd = hash3(ivec2(i, b.key), 963).x;
      vO = b.style == 8 ? 1.0 : 0.65;
    } else {
      if (off) return;
      int k = (v - c0 - (tubes - 1) * c1) / 6, w = (v - c0 - (tubes - 1) * c1) % 6;
      if (k >= stalkCards(b.style, detail)) return;
      vec3 h = hash3(ivec2(k, b.key), 964), f = hash3(ivec2(k, b.key), 965);
      vec2 s = vec2(w == 1 || w == 2 || w == 4 ? 1.0 : -1.0, w == 2 || w == 4 || w == 5 ? 1.0 : -1.0);
      bool fir = b.style == 6;
      int i = fir ? 1 + k % 56 : k % 9;
      float r, u = fir ? 0.10 + 0.92 * sqrt(h.x) : 0.36 + 0.64 * raised(h.x, 0.7),
               grow = b.card *
                      (detail == 0   ? 1.0
                       : detail == 1 ? 1.75
                                     : 3.0) *
                      (0.75 + 0.5 * h.z);
      vec3 o = stalk(b, i, min(u, 1.0), r), d = normalize(o - stalk(b, i, min(u, 1.0) - 0.05, r) + 1e-5), y, z;
      if (vB.z > 0.0 && leafLeft(vB.x, o.y / crownTop, f.x) < 0.0) return;
      float turn = (f.x - 0.5) * 2.2;
      if (fir) {
        float sz = 0.35 + 0.65 * sqrt(1.0 - clamp(o.y / b.fork, 0.0, 1.0)) * (b.tall ? 1.25 : b.breed == 2 ? 1.5 : 1.0);
        grow *= sz;
        vec3 side = normalize(cross(d, vec3(0.0, 1.0, 0.0)) + 1e-4);
        z = normalize(d * cos(turn) + side * sin(turn) - vec3(0.0, 0.25, 0.0));
        y = normalize(cross(z, vec3(f.y - 0.5, 1.0, f.z - 0.5)));
        n = normalize(cross(y, z) * 0.7 + normalize(vec3(o.x, 0.35 * b.r.x, o.z) + 1e-4));
        if (n.y < -0.2) n = -n;
        o += z * grow * 0.6;
      } else {
        float a = f.y * 6.2832;
        vec3 q = vec3(cos(a), 0.0, sin(a));
        o += q * (0.15 + 0.45 * f.z) * b.size * (1.2 - u * 0.6) + vec3(0.0, 0.15 - 0.25 * f.x, 0.0);
        z = normalize(q * 0.75 - vec3(0.0, 0.8, 0.0));
        y = normalize(cross(z, vec3(0.2, 1.0, 0.1)));
        n = normalize(cross(y, z) + q * 0.6 + vec3(0.0, 0.4, 0.0));
      }
      if (detail == 2) {
        vec3 m = normalize(pc.g.cam - t.xyz) * R;
        y = normalize(mix(y, normalize(cross(vec3(0.0, 1.0, 0.0), m)), 0.7));
        z = normalize(mix(z, vec3(0.0, fir ? 0.6 : 1.0, 0.0), 0.5));
      }
      x = o + (y * s.x + z * s.y) * grow;
      vL.x = 1;
      vT = s;
      vW.x = h.y;
      rnd = f.x;
      loose = fir ? 0.015 : 0.05;
      x += vec3(sin(5.1 * W + f.x * 40.0), 0.7 * sin(6.3 * W + f.y * 40.0), sin(5.7 * W + f.z * 40.0)) * (fir ? 0.004 : 0.018) *
           gust;
      vO = fir ? clamp(0.25 + 0.75 * length(o.xz) / max(b.r.x * 1.3 * (1.05 - o.y / b.fork), 0.2), 0.15, 1.0) : 0.55 + 0.45 * u;
    }
    vS = b.style == 8 ? 1.0 : max(broadSun(b, x, S), 0.12);
  } else {
    int level = 0, many = 1;
    ivec2 g;
    for (; level < 4; level++) {
      many = level == 0 ? 1 : level == 1 ? LIMBS : level == 2 ? LIMBS * SUBS : TWIGN;
      g = boughGrid(level, detail);
      int c = many * corners(g);
      if (v < c) break;
      v -= c;
    }
    if (off && level > 0) return;
    if (level < 4) {
      int i = v / corners(g);
      vec2 c = cornerOf(v % corners(g), g) / vec2(g);
      float rim = 1.0;
      bool face = false;
      if (cut >= 0 && level == 0) {
        float at = (C.x + 0.10) / (b.fork + 0.10);
        if (down) cutRing(int(c.x * float(g.x) + 0.5), g.x, at, mix(at, 1.0, left), off, c.x, rim, face, up);
        else c.x = ringsAt(c.x, 0.0, 1.0, at, 1.2 * b.thick / b.fork);
        if (left <= 0.0 && up) return;
      }
      Bough q = level == 0 ? boleOf(b) : level == 1 ? limbOf(b, i) : level == 2 ? subOf(b, i / SUBS, i % SUBS) : twigOf(b, i);
      float u = c.x, a = c.y * 2.0 * PI;
      vec3 d = boughDir(q, u), z = normalize(cross(vec3(1.0, 0.0, 0.13), d)), y = cross(d, z);
      n = y * cos(a) + z * sin(a);
      float r = boughThick(q, u);
      // it spreads into roots
      if (level == 0) {
        float foot = exp(-u * q.len / (0.38 * b.size * (b.style == 3 ? 3.0 : 1.0)));
        r *= 1.0 + foot * (0.75 + (b.style == 3 ? 1.5 : 0.35) * square(0.5 + 0.5 * sin(a * 5.0 + float(b.key % 7)))) +
             0.05 * sin(a * 3.0 + u * 9.0);
      }
      vec3 o = boughAt(q, u);
      x = o + n * r * rim;
      vW = vec4(x, level < 2 ? 1.0 : 0.0);
      vT = c;
      if (face) {
        n = up && u < 0.5 * ((C.x + 0.10) / (b.fork + 0.10) + 1.0) ? -d : d;
        x += d * 0.10 * r * (hash3(ivec2(rim > 0.0 ? int(fract(c.y) * 97.0) : 0, int(rim * 3.0)), b.key).x - 0.5);
        vT.x = 10.0 + r * rim;
      } else if (cut >= 0 && !down && level == 0 && mouth(r, u * q.len - 0.10 - C.x, C, o, d, x, n) > 0.0)
        vT.x = 10.0 + length(x - o);
      loose = level < 2 ? 0.0 : 0.012 * float(level) * u * q.len;
      vO = mix(1.0, 0.45, smoothstep(b.fork * 0.7, b.mid.y, x.y));
      if (b.style < 2) vO = max(vO, 0.6);
    } else {
      int k = v / 6, w = v % 6;
      if (k >= cardsOf(b.style, detail) || b.style == 2 && (b.breed == 5 || b.breed == 6 && k % 3 > 0)) return;
      vec3 h = hash3(ivec2(k, b.key), 926), f = hash3(ivec2(k, b.key), 927);
      int tw = k % TWIGN;
      Bough q = twigOf(b, tw);
      float u = raised(h.x, 0.8) * 1.08 - 0.02, grow = b.card * cardGrow(detail) * (0.75 + 0.5 * h.z);
      vec2 s = vec2(w == 1 || w == 2 || w == 4 ? 1.0 : -1.0, w == 2 || w == 4 || w == 5 ? 1.0 : -1.0);
      vec3 o = boughAt(q, u) + (f - 0.5) * 2.0 * vec3(1.0, 0.8, 1.0) * b.card * (1.0 + 0.5 * cardGrow(detail));
      if (vB.z > 0.0 && leafLeft(vB.x, o.y / crownTop, f.x) < 0.0) return;
      vec3 out_ = normalize((o - b.mid) / (b.r * b.r) + 1e-4),
           m = normalize(out_ * 0.6 + (f.zxy - 0.5) * 1.7 + vec3(0.0, 0.35, 0.0));
      if (detail > 0) m = normalize(mix(m, normalize(pc.g.cam - t.xyz) * R, detail == 1 ? 0.35 : 0.65));
      vec3 y = normalize(cross(m, vec3(0.3, 0.2, 1.0))), z = cross(m, y);
      x = o + (y * s.x + z * s.y) * grow;
      n = normalize(out_ * 1.15 + m * sign(dot(m, out_) + 0.001) * 0.45);
      vL.x = 1;
      vT = s;
      vW.x = h.y;
      rnd = f.x;
      loose = 0.030 * b.size;
      x += vec3(sin(5.1 * W + f.x * 40.0), 0.7 * sin(6.3 * W + f.y * 40.0), sin(5.7 * W + f.z * 40.0)) * 0.010 * gust;
      float deep = length((o - b.mid) / b.r);
      vO = clamp(0.20 + 0.75 * deep * deep + 0.18 * (o.y - b.mid.y) / b.r.y, 0.12, 1.0);
    }
    vS = broadSun(b, x, S);
    if (level == 4) vS = max(vS, 0.05);
  }
  if (down && up) {
    x = fallPoint(fell_, x);
    n = fallDir(fell_, n);
    vS = max(vS, 0.25);
  }
  if (C.w > 0.0) x += vec3(cos(C.z), 0.0, sin(C.z)) * C.w * 0.0022 * x.y * sin(pc.g.time * 41.0 - 0.5 * x.y);
  float bend = (down || b.style > 7 ? 0.0 : b.style == 7 ? 0.0035 : 0.0010) * x.y * x.y * min(1.0, 7.0 / max(b.mid.y, 1.0));
  x = R * x;
  n = R * n;
  x.xz += pc.g.wind.xy *
          (bend * gust * (1.0 + 0.35 * sin(2.1 * W + e.y * 6.28)) + loose * gust * (1.0 + 0.5 * sin(3.3 * W + rnd * 20.0)));
  vP = t.xyz + x;
  // what would be under the ground is pressed flat on it
  if (down && up && inWin(vP.xz)) vP.y = max(vP.y, pc.g.DS.d[idx(ivec2(floor(vP.xz / DX)))].x + (vL.x == 0 ? 0.01 : 0.03 + 0.20 * rnd * b.size));
  vec2 o2 = t.xz - pc.g.cam.xz;
  vP.y -= dot(o2, o2) / (2.0 * PL.R);
  vN = n;
  vH = vec4(e.y, e.z, rnd, t.y);
  vec3 q2 = vP - pc.g.cam;
  gl_Position = shifted(vec4(dot(q2, pc.g.right) * pc.g.fx, -dot(q2, pc.g.up) * pc.g.fy, cameraNear(), dot(q2, pc.g.fwd)));
}

// one blade of a tuft: a strip of fixed length, bent into an arc by its own weight and by how the grass leans here (grass.comp).
// What is pressed flat bends at its foot. The blade is folded along its middle, which is what makes real grass glint on one half
// driftwood, hedges, bales, shells (field.glsl). vL.x: 0 the body of it, 1 leaves or the ends
void fieldCorner(vec4 t, vec4 e, int kind, int detail) {
  gl_Position = vec4(0, 0, 0, 1);
  vP = vN = vec3(0.0);
  vT = vec2(0.0);
  vL = ivec2(0, kind);
  vO = vS = 1.0;
  vH = vec4(fract(e.y), 0.0, 0.0, t.y);
  vW = vec4(0.0);
  int v = gl_VertexIndex;
  float ca = cos(e.x), sa = sin(e.x);
  mat3 R = mat3(vec3(ca, 0, sa), vec3(0, 1, 0), vec3(-sa, 0, ca));
  vec3 x = vec3(0.0), n = vec3(0, 1, 0);
  if (kind == 36) {
    Palm p = palmOf(36, e.yzw, t.w);
    float hl, bare;
    vec3 mid, q;
    vec4 back = qinv(logRest(p, 0.0, 1.0, false, mid, hl));
    logCorner(p, vec2(0.0, 1.0), vec3(0.0), v, detail == 0, 0, q, n, vT, bare);
    x = qrot(back, q - mid) + vec3(0.0, 0.55 * palmThick(p, 0.5), 0.0);
    n = qrot(back, n);
    vW = vec4(0.0, R[0]);
    vO = clamp(0.35 + 4.0 * x.y, 0.3, 1.0);
  } else if (kind == 37) {
    ivec2 g = hedgeCore(detail);
    const float L = 2.52;
    float W = pc.g.wind.w * 0.2, w0 = dot(t.xz, vec2(ca, sa));
    if (v < corners(g)) {
      vec2 c = cornerOf(v, g) / vec2(g);
      float a = c.y * PI, al = (c.x * 2.0 - 1.0) * L;
      vec2 q = hedgeSide(a, w0 + al) * vec2(0.80, 0.90);
      x = vec3(al, q.y * t.w, q.x * t.w);
      n = normalize(vec3(0.0, sin(a) + 0.01, cos(a)));
      vO = 0.4;
    } else {
      v -= corners(g);
      int k = v / 6, w = v % 6;
      ivec2 key = ivec2(floor(t.xz * 7.0));
      vec3 h = hash3(key, 971 + k), f = hash3(key + 5000, 971 + k);
      vec2 s = vec2(w == 1 || w == 2 || w == 4 ? 1.0 : -1.0, w == 2 || w == 4 || w == 5 ? 1.0 : -1.0);
      float a = (0.02 + 0.96 * h.y) * PI, al = (h.x * 2.0 - 1.0) * L,
            grow = 0.105 *
                   (detail == 0   ? 1.0
                    : detail == 1 ? 1.9
                                  : 3.5) *
                   (0.75 + 0.5 * h.z),
            in_ = f.x * f.x;
      vec2 q = hedgeSide(a, w0 + al) * (1.04 - 0.22 * in_);
      if (f.y > 0.985) q *= 1.12;
      vec3 o = vec3(al, q.y * t.w, q.x * t.w), out_ = normalize(vec3(0.0, 0.35 + sin(a), 1.4 * cos(a)));
      vec3 m = normalize(out_ * 0.7 + (f.zxy - 0.5) * 1.7);
      if (detail > 0) m = normalize(mix(m, normalize(pc.g.cam - t.xyz) * R, detail == 1 ? 0.35 : 0.65));
      vec3 y = normalize(cross(m, vec3(0.3, 0.2, 1.0))), z = cross(m, y);
      x = o + (y * s.x + z * s.y) * grow +
          vec3(sin(5.1 * W + f.x * 40.0), 0.7 * sin(6.3 * W + f.y * 40.0), sin(5.7 * W + f.z * 40.0)) * 0.0012 * pc.g.wind.z;
      n = normalize(out_ * 1.15 + m * sign(dot(m, out_) + 0.001) * 0.45);
      vL.x = 1;
      vT = s;
      vW.x = h.x;
      vH.z = f.z;
      vO = clamp(1.0 - 0.75 * in_, 0.2, 1.0) * mix(0.60, 1.0, smoothstep(0.0, 0.9, q.y));
      vS = 1.0 - 0.7 * in_;
    }
    x.y += e.z * x.x - 0.06;
  } else if (kind == 38) {  // it lies on its round side
    ivec2 g = baleSide(detail), c = baleEnd(detail);
    const float r = 0.66, l = 0.60;
    if (v < corners(g)) {
      vec2 u = cornerOf(v, g) / vec2(g);
      float a = u.y * 2.0 * PI, q = u.x * 2.0 - 1.0, q8 = raised(abs(q), 8.0),
            R1 = r * (1.0 - 0.05 * q8) * (1.0 + 0.02 * sin(a * 5.0 + e.y * 9.0));
      n = normalize(vec3(0.5 * q8 * sign(q), cos(a), sin(a)));
      x = vec3(q * l, R1 * cos(a), R1 * sin(a));
      vT = vec2(u.x * 1.2, a);
    } else {
      v -= corners(g);
      bool up = v >= corners(c);
      if (up) v -= corners(c);
      vec2 u = cornerOf(v, c) / vec2(c);
      float a = u.y * 2.0 * PI, R1 = r * 0.95 * u.x * (1.0 + 0.02 * sin(a * 5.0 + e.y * 9.0));
      n = vec3(up ? 1.0 : -1.0, 0, 0);
      x = vec3(n.x * (l - 0.03 * (1.0 - u.x)), R1 * cos(a), R1 * sin(a));
      vT = x.yz;
      vL.x = 1;
    }
    x *= t.w;
    x.y = max(x.y, -0.60 * t.w) + 0.60 * t.w;
    vO = clamp(0.45 + 0.8 * x.y, 0.3, 1.0);
    x.y += e.z * x.x + e.w * x.z - 0.03;
  } else {  // a scallop shell, a starfish, a tangle of weed
    vL.x = clamp(int(e.y), 0, 2);
    if (vL.x == 0) {
      vec2 c = cornerOf(v, SMALL) / vec2(SMALL);
      float a = c.x * 2.0 - 1.0, th = a * 1.05, rim = 1.0 - 0.10 * a * a, rib = cos(c.x * 44.0);
      x = vec3(sin(th) * c.y * rim, 0.36 * sin(PI * min(0.12 + 0.88 * c.y, 1.0)) * (1.0 - 0.55 * a * a) + 0.030 * rib * c.y,
               cos(th) * c.y * rim - 0.5) *
          t.w;
      n = normalize(vec3(sin(th) * 0.9 * c.y - 0.25 * sin(c.x * 44.0) * c.y, 0.7, cos(th) * (c.y - 0.45)));
      vT = c;
    } else if (vL.x == 1) {
      const ivec2 g = ivec2(30, 4);
      vec2 c = cornerOf(v, g) / vec2(g);
      float a = c.x * 2.0 * PI, arm = raised(abs(cos(a * 2.5)), 2.2), r = (0.26 + 0.74 * arm) * c.y;
      x = vec3(cos(a) * r, 0.17 * (1.0 - c.y) + 0.10 * (1.0 - c.y * c.y) * arm, sin(a) * r) * t.w;
      n = normalize(vec3(cos(a) * c.y, 0.7, sin(a) * c.y));
      vT = c;
    } else {
      const ivec2 g = ivec2(1, 12);
      int b = v / corners(g);
      vec2 c = cornerOf(v % corners(g), g);
      ivec2 key = ivec2(floor(t.xz * 60.0));
      vec3 h = hash3(key, 981 + b), f = hash3(key, 1001 + b);
      float u = c.y / 12.0, a0 = 6.2832 * h.x, turn = (f.x - 0.5) * 5.0;
      if (abs(turn) < 0.05) turn = 0.05;
      float a = a0 + turn * u;
      vec2 q = vec2(cos(a0), sin(a0)) * 0.2 * f.y + vec2(sin(a) - sin(a0), cos(a0) - cos(a)) / turn * (0.7 + 0.8 * h.y),
           wd = vec2(-sin(a), cos(a)) * (0.035 + 0.045 * h.z) * sqrt(max(1.0 - u * u, 0.0)) *
                (1.0 + 0.4 * sin(u * 40.0 + f.z * 9.0));
      float hump = sin(u * 9.0 + h.y * 6.0);
      x = (vec3(q.x, 0.05 + 0.10 * f.z * hump * hump, q.y) + vec3(wd.x, 0.02, wd.y) * (c.x * 2.0 - 1.0)) * t.w;
      n = normalize(vec3(0.4 * cos(a * 3.0), 1.0, 0.4 * sin(u * 20.0)));
      vT = vec2(c.x, u * 4.0);
    }
  }
  x = R * x;
  n = R * n;
  vP = t.xyz + x;
  if (kind == 39 && inWinBy(vP.xz, DX, DX)) vP.y = pc.g.DS.d[idx(ivec2(floor(vP.xz / DX)))].x + x.y + 0.002;
  vec2 o = vP.xz - pc.g.cam.xz;
  vP.y -= dot(o, o) / (2.0 * PL.R);
  vN = n;
  vec3 q2 = vP - pc.g.cam;
  gl_Position = shifted(vec4(dot(q2, pc.g.right) * pc.g.fx, -dot(q2, pc.g.up) * pc.g.fy, cameraNear(), dot(q2, pc.g.fwd)));
}

void blade(vec4 t, vec4 e, int kind, int detail) {
  int segs = grassSegments(detail), i = gl_VertexIndex, strand = i / (segs * 6), edge = i % 6,
      many = grassVertices(detail) / (segs * 6);
  float s = float((i / 6) % segs + (edge == 2 || edge == 4 || edge == 5 ? 1 : 0)) / float(segs),
        side = edge == 1 || edge == 2 || edge == 4 ? 1.0 : -1.0;
  ivec2 key = ivec2(floor(t.xz * 530.0));
  vec3 a = hash3(key, strand + 601), b = hash3(key, strand + 641);
  float theta = 6.283185 * a.x;
  vec2 heading = vec2(cos(theta), sin(theta)), root = 0.115 * t.w * sqrt(a.y) * heading, at = t.xz + root;
  int crop = e.y > 9.5 ? int(e.y - 9.5) + 1 : 0;
  float L = t.w * mix(crop == 1 ? 0.19 : 0.085, crop == 4 ? 0.10 : 0.265, a.z * a.z * 0.5 + 0.5 * b.y) * (crop == 5 ? 0.75 : 1.0),
        thick = mix(0.0011, 0.0027, b.z) * t.w * (detail == 0 ? 1.0 : 1.75);
  vec2 sc = scorchAt(at);
  L *= 1.0 - 0.90 * smoothstep(0.25, 1.0, sc.y);
  vec2 lean = heading * mix(0.15, 1.05, b.x * b.x) * (0.5 + L) + grassAt(at) * (0.70 + 0.55 * b.y) * clamp(L / 0.22, 0.6, 1.5);
  lean += vec2(sin(pc.g.time * 9.0 + a.y * 60.0), sin(pc.g.time * 7.7 + b.x * 60.0)) * 0.012 * pc.g.wind.z * 0.2;
  float A = length(lean);
  vec2 d = A > 1e-3 ? lean / A : heading;
  A = min(A, 1.62);
  float a0 = max(0.0, A - 0.75) * 1.05, a1 = max(A * 1.35 - a0, 0.02), f = a0 + a1 * s, down = max(f - 1.54, 0.0);
  f = min(f, 1.54);
  float out_ = (cos(a0) - cos(f)) / a1 + down / a1, up = (sin(f) - sin(a0)) / a1 + 0.004;
  vec3 along = vec3(d.x * sin(f), cos(f), d.y * sin(f)),
       wide = normalize(mix(vec3(-heading.y, 0.0, heading.x), vec3(-d.y, 0.0, d.x), smoothstep(0.2, 1.2, A)));
  wide = normalize(wide - along * dot(wide, along));
  float w = thick * min(1.0, 1.35 * raised(1.0 - s, 0.62)) * (0.75 + 0.5 * min(s * 4.0, 1.0));
  if (crop == 1) w = thick * (0.45 + 1.15 * smoothstep(0.70, 0.80, s) * smoothstep(1.02, 0.92, s));
  else if (crop == 2) w = thick * (0.40 + 1.30 * smoothstep(0.55, 0.65, s) * smoothstep(1.03, 0.85, s));
  else if (crop == 3) w *= 2.3;
  vP = vec3(at.x, t.y, at.y) + vec3(d.x * out_, up, d.y * out_) * L + wide * side * w;
  {
    vec2 m = vP.xz - pc.g.cam.xz;
    vP.y -= dot(m, m) / (2.0 * PL.R);
  }
  vN = normalize(cross(along, wide));
  if (dot(vN, pc.g.cam - vP) < 0.0) vN = -vN;
  vN = normalize(vN + wide * side * 0.55);
  vT = vec2(side, s);
  vL = ivec2(crop, kind);
  vO = min(sc.y + 0.5 * sc.x, 1.0) + (sc.x >= 1.0 ? 2.0 : 0.0);
  vH = vec4(a.z, b.z, t.w, t.y);
  vW = vec4(hash3(key, 977), hash3(key, strand + 655).x);
  vec3 v = vP - pc.g.cam;
  gl_Position = shifted(vec4(dot(v, pc.g.right) * pc.g.fx, -dot(v, pc.g.up) * pc.g.fy, cameraNear(), dot(v, pc.g.fwd)));
}

// small.glsl: one corner of a leaf, a petal or a stalk
void smallCorner(vec4 t, vec4 e, int kind, int detail) {
  int segs = smallSegments(kind, detail), i = gl_VertexIndex / (6 * segs), edge = gl_VertexIndex % 6;
  float s = float((gl_VertexIndex / 6) % segs + (edge == 2 || edge == 4 || edge == 5 ? 1 : 0)) / float(segs),
        side = edge == 1 || edge == 2 || edge == 4 ? 1.0 : -1.0, ca = cos(e.x), sa = sin(e.x);
  mat3 R = mat3(vec3(ca, 0, sa), vec3(0, 1, 0), vec3(-sa, 0, ca));
  ivec2 key = ivec2(floor(t.xz * 530.0));
  vec3 eye = normalize(vec3(pc.g.cam.x - t.x, 0.0, pc.g.cam.z - t.z) + 1e-4) * R, n, across;
  Strip l = leafOf(kind, int(e.w), i, key, eye.xz);
  vec3 y = leafPoint(l, s, side, n, across), p = R * y * t.w;
  // wind: the plant leans with slow gusts that travel over the land, and its outer parts shiver
  float up = y.y * t.w, W = pc.g.wind.w * 0.2,
        gust = min((gustAt(t.xz) * 0.85 + 0.15 * sin(1.3 * W + t.x * 0.31 + t.z * 0.2)) * raised(pc.g.wind.z / 5.0, 1.25), 3.2);
  if (kind == 22) gust *= int(e.w) == 4 ? 0.22 : 0.55;  // a lupin stands stiffly
  if (kind != 23) {
    p.xz += pc.g.wind.xy * 0.30 * up * up / (0.25 + up) * gust * (1.0 + 0.35 * sin(2.1 * W + e.y * 6.28));
    p += vec3(sin(3.1 * W + p.x * 2.3 + p.y * 1.7), 0.7 * sin(2.7 * W + p.z * 2.9 + p.x), sin(3.7 * W + p.y * 2.1 + p.z * 1.3)) *
         up * 0.05 * min(gust, 3.0);
  }
  vP = t.xyz + p;
  vec2 far = t.xz - pc.g.cam.xz;
  vP.y -= dot(far, far) / (2.0 * PL.R);
  // what lies on it or walks through it presses it down (grass.comp)
  if (kind != 23 && inWinBy(t.xz, DX, DX)) {
    vec2 d = unpackHalf2x16(pc.g.GRS.d[4 * idx(ivec2(floor((t.xz + p.xz * 0.5) / DX)))]);
    float a = length(d), k = clamp(a - 0.35, 0.0, 1.15);
    if (k > 0.0) {
      vP.xz += d / a * sin(k) * up;
      vP.y -= (1.0 - cos(k)) * up * 0.93;
    }
  }
  vN = R * normalize(n + across * side * 0.40);  // folded a little along the middle
  vT = vec2(side, s);
  vL = ivec2(l.what, kind);
  vec4 box = smallBox(kind);
  vO = clamp(0.30 + 0.70 * max(y.y / box.z, length(y.xz) / box.w), 0.0, 1.0);
  vH = vec4(e.yzw, t.y);
  vW = vec4(hash3(key, 1401 + i), side);
  vec3 v = vP - pc.g.cam;
  gl_Position = shifted(vec4(dot(v, pc.g.right) * pc.g.fx, -dot(v, pc.g.up) * pc.g.fy, cameraNear(), dot(v, pc.g.fwd)));
}

void main() {
  int m = gl_InstanceIndex / SLOTS, kind = m / 3, detail = m % 3;
  vec4 t = pc.g.INST.d[2 * gl_InstanceIndex], e = pc.g.INST.d[2 * gl_InstanceIndex + 1];
  vBlend = blendOf(t.w);
  vS = 1.0;
  vW = vec4(0.0);
  vB = vec3(0.0);
  if (palm(kind)) palmCorner(t, e, kind, detail);
  else if (broad(kind)) broadCorner(t, e, kind, detail);
  else if (laid(kind)) fieldCorner(t, e, kind, detail);
  else if (fineGrass(kind)) blade(t, e, kind, detail);
  else smallCorner(t, e, kind, detail);
}
