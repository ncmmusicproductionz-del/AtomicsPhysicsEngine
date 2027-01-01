// Shared by every shader: the frame's globals, the simulation grid, and the maths that defines the world.
// All data is reached through buffer addresses (no descriptor sets): the push constant holds one pointer to Globals.
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require
#include "planet_scale.glsl"

// atan(y, x), which is not defined where both are 0: NVIDIA gives 0 there, another card may give a NaN, and one NaN in the sky
// ends up in everything the sky lights
float bearing(float y, float x) { return x == 0.0 && y == 0.0 ? 0.0 : atan(y, x); }

// pow(x, y) is not defined for x < 0, not even where y is 2: NVIDIA multiplies x by itself there, a card that goes by way of
// the logarithm gives a NaN. So the shaders use these two and never pow itself
float square(float x) { return x * x; }

vec2 square(vec2 x) { return x * x; }

vec3 square(vec3 x) { return x * x; }

float raised(float x, float y) { return pow(max(x, 0.0), y); }

vec2 raised(vec2 x, vec2 y) { return pow(max(x, vec2(0.0)), y); }

vec3 raised(vec3 x, vec3 y) { return pow(max(x, vec3(0.0)), y); }

layout(buffer_reference, scalar) buffer V4 { vec4 d[]; };

layout(buffer_reference, scalar) buffer U1 { uint d[]; };

layout(buffer_reference, scalar, buffer_reference_align = 8) buffer Pairs { uvec2 d[]; };

#include "planet.glsl"

// Things of the survival game (survival.inc fills it every frame, gear.vert draws it): what stands, lies, flies or swims near
// you, and the lamps that burn. The cave you are in: see cave.glsl
struct Thing {
  vec3 at;  // like the camera's place: metres in the chart
  uint kind;
  vec4 turn;  // quaternion, x y z w
  float size, seed;
  float pose;  // how far a wing has beaten, a bow is drawn, a tail has swung
  float glow;  // 0 to 1: it burns, or is about to be placed (kinds of walls)
};

layout(buffer_reference, scalar) buffer Gear {
  uint n, lamps, inCave, spare;
  vec4 lamp[8];  // where, how bright
  vec4 cave;  // height of the water in the cave; how far the daylight at the way in is bright; are you in a house; one free
  Thing d[];
};

// per tile: its place (x, z), then for each cell its height over the sea and what it is made of
layout(buffer_reference, scalar) buffer Store {
  uint n, a, b, c;
  uint d[];
};

layout(buffer_reference, scalar) buffer Globals {
  vec3 cam;
  float time;  // camera position (m), seconds since start
  vec3 right;
  float fx;  // camera basis and focal lengths: no matrices are needed
  vec3 up;
  float fy;
  vec3 fwd;
  float azHalf;  // half angle of the mesh fan round the camera
  vec3 sun;
  float azMid;
  vec4 brush;  // mode (1 dig, 2 pile), radius, metres per second, frame seconds
  vec4 foot;  // x, z, yaw, 1 = press a footprint this frame
  vec4 sea;  // wave height factor, start time of a big wave, soaking on/off, exposure
  vec4 spawn;  // something new: position, type (0: nothing)
  vec4 spawnV;  // its velocity and size
  // 1 pick up or let go, 2 throw; place in the body list for something new; 1 = you are walking; 1 = the editor is open
  vec4 ctl;
  vec4 aim;  // where you point: the middle of the picture, or the mouse in the editor
  // the shovel in your hands: 1 = held by its handle, how full, how wet that sand is; w: stick stroke (1 start, 2 continue)
  vec4 tool;
  // sand leaving the shovel this frame: where, how many grains; their velocity, how much sand in each
  vec4 pour, pourV;
  vec4 holdP, holdQ;  // where your hands put the shovel
  // what the brush piles up, or what lies on the shovel: how much of it is dirt, gravel, moss (the rest is sand)
  vec4 paint;
  // a clump out of the ground: its place in the body list, radius, depth of the bite; seconds in a step of time
  vec4 grab;
  // this frame's shift, in pixels of the scene's picture; size of those against the window's, for detail; frame number, for
  // patterns that average out
  vec4 jit;
  vec4 res, res2;  // size of the scene's picture, size of the window's; how much to sharpen
  // the last frame's camera: its axes, and where it stood from this one; w: 1 = there was one
  vec4 wasR, wasU, wasF, wasP;
  V4 U[2];  // water: depth h, momentum hu, hw, unused
  // sand: height, wetness 0..1, thickness of solid bodies standing in the water here, how fast that grows
  V4 S[2];
  // foam: amount, first pattern drift x, z (m), unused; then, NX * NZ further on, the second drift x, z
  V4 F[2];
  // derived for drawing: (sand height, slope x, slope z, wetness), (depth, surface slope x, z, speed)
  V4 DS, DW;
  V4 SKY;  // sky radiance table, then ambient light, then sunlight at the ground
  // [0] picked point, [1] where you stand, water level, wetness, sand height, [2] body in your hands, how far away (editor), body
  // chosen in the editor, its type; [3..5] sound levels, [6] chosen body: type, mass, speed, half height, [7] editor: from the
  // grabbed point to its middle
  V4 ST;
  V4 B[2];  // rigid bodies (bodies.glsl)
  U1 MT, MB;  // body map: top height and number, bottom height
  V4 PT;  // flying particles: (position, kind), (velocity, amount)
  U1 DEP;  // water and sand that have just landed, per cell, in steps of 2^-20 m
  U1 CNT;  // [0] next particle, [1..] sums for the sound
  V4 SKC;  // sky with clouds, for reflections
  V4 RK;  // the 12 faces of every rock
  U1 DRW;  // draw commands for the bodies, four numbers each
  V4 UIV;
  U1 FONT;  // the editor's panels: corners, letters
  // what the ground is made of at its surface: dirt, gravel, moss (the rest is sand), and the height it had untouched
  V4 M[2];
  // which bodies can throw a shadow on each 0.8 m tile, one bit each (splat.comp)
  U1 BSH;
  // per 8 x 8 cells: the step up to which it is awake; then, for all tiles again, the step in which something last happened there
  U1 TILE;
  // what is in a bucket or a cup: 8 numbers per body, water, sand, dirt, gravel, moss in steps of 2^-20 m over one cell
  U1 BIN;
  // trees: the shadow they throw, the ones in view, draw commands
  U1 TSH;
  V4 INST;
  U1 TDR;
  Planet PLN;  // map 2, the planet: where its formulas start from (planet.glsl)
  // map 2: the trees round you, two places for every 4.8 m square: x, height over the sea, z, kind + size
  V4 WOOD;
  Store OUTP, INP;  // tiles of changed ground on their way to the program and back (page.comp)
  // the planet's clouds: what they let through of the sun, seen from above (CSN x CSN), then the clouds over the sky (CDW x CDH),
  // light and cover
  V4 CLD;
  // for every 2 x 2 pixels of the scene: how open the place is, rays of light, what water mirrors (upscale.comp)
  V4 FX;
  // where the sun is; w: 1 = the moon gives the light, and `sun` above is the moon. Where the other body is, the moon or from
  // there the planet; w: sine of half its width in the sky
  vec4 day, moon;
  // what lies on top of rocks, per cell: thickness, dirt, gravel, moss (cover.comp); what has just landed there: sand, dirt,
  // gravel, moss in steps of 2^-20 m
  V4 TP[2];
  U1 TDEP;
  // the Esc menu (settings.h). 0: gravity, how steep sand stands, dust, throwing strength. 1: shadow steps, their growth, contact
  // shade, its samples. 2: mirror strength, mirror steps, sun rays, their samples. 3: mist, more clouds, cloud steps, upscaler (0
  // many frames, 1 one frame, 2 plain). 4: how much farther than usual full detail goes, segments of the land mesh, trees out to
  // (m), squares along the side of the tree table. 5: grass and plants out to (m), bounce, cheap far water. 6: a blast this
  // frame: where, how strong. 7: contrast, colour, warmth, dark corners 8: the cloud pass (upscale.comp, k = 3): width, height,
  // height of the giant wave, clouds have a body. 9: how much of it shows, odd or even frame, clouds moved by hand, one is being moved now
  vec4 opt[10];
  // clouds moved by hand: from where (steps of one radius from PL.N), how wide; to where
  vec4 cloudA[8], cloudB[8];
  // the one wind of everything that moves in it: its way on the chart (x, z), metres per second, how far it has blown so far
  vec4 wind;
  // rain, how dark the clouds are, how wet the ground has got, light of a lightning flash
  vec4 weather;
  // how far the clouds have drifted over the planet; w: how many raindrops are drawn
  vec4 drift;
  vec4 bolt;  // a lightning stroke: which way (x, z), its number, how far away (0: none)
  U1 ETCH, RMAP;  // marks cut into the ground and into rocks (powers.glsl)
  vec4 powA[24], powB[24], powC[24];  // powers at work and what is seen of them (powers.glsl)
  // how many of them act, how many there are, seconds in this frame, 1 = something has been cut somewhere
  vec4 powN;
  // cutting: 1 chisel, 2 laser; how wide and how deep (m); 1 = goes on from the last frame
  vec4 etch;
  // on what you point at: 1 hammer, 2 grow, 3 shrink, 5 a floating ball; its strength or size, its place in the body list, what
  // the ball is made of
  vec4 act;
  U1 SHD;  // the ground's own shadow, one number per cell, sun visible 0..1 (shadow.comp)
  // the other body in the sky has been blown up: seconds since then (0: it is whole), a random number, light of the flash
  vec4 gone;
  // how the grass leans, four numbers per cell (grass.comp); what burns (fire.glsl)
  U1 GRS, FIR;
  // the light of the strongest blast: where, how strong. The eye as a lens: x how wide it is open (m), 0 is sharp everywhere,
  // y what it is sharp on (m), 0 is what you look at, z close-up surface detail (0 off, 1 normal, 2 high)
  vec4 boom, lens;
  // the survival game: things near you, and the cave you are in
  Gear GEAR;
  U1 CAVE;
  // the sandbox tunnels: the mesh of the current chart (three vec4 per vertex: place, normal, colour), the bit mask of
  // portal cells (one bit per heightfield cell, in ring() order), and the local player light (x, y, z, strength)
  V4 TUNV;
  U1 PORTAL;
  vec4 tunnelLamp;
  // sand flow model from sandbox::sandFlowParameters (same order as beach_globals.h):
  // sandA = dry friction, saturated friction, capillary friction, dry bulk density (kg/m3)
  // sandB = saturated bulk density (kg/m3), wetting rate, drying rate, soaked drying rate (1/s)
  // sandC = peak capillary cohesion (Pa), three reserves
  vec4 sandA, sandB, sandC;
  // water flow model from sandbox::waterFlowParameters (same order as beach_globals.h):
  // waterA = viscosity, reference viscosity, density, surface tension
  // waterB = ice density, ice expansion ratio, melting point, boiling point
  // waterC = latent heat of fusion, latent heat of vaporization, 4 C density-maximum temperature, maximum density
  // waterD = density-curve curvature, ambient water temperature, freezing rate, melting rate
  vec4 waterA, waterB, waterC, waterD;
  // celestial mechanics from sandbox::ephemeris (same order as beach_globals.h):
  // [0] lunar umbra coverage, penumbra coverage, h / umbra radius, umbra radius / moon radius
  // [1] solar total factor, annular factor, covered sun fraction, angular separation / moon radius
  // [2] cos phase, illuminated fraction, planet sunlit share seen from the moon, spare
  vec4 moonState[4];
  // lava flow model from sandbox::lavaFlowParameters (same order as beach_globals.h):
  // lavaA = viscosity, reference viscosity, density, surface tension
  // lavaB = solid density, expansion ratio, melting point, boiling point
  // lavaC = latent heat of fusion, latent heat of vaporization, reference temperature, temperature
  // lavaD = heat capacity, thermal conductivity, freezing rate, melting rate
  vec4 lavaA, lavaB, lavaC, lavaD;
  // the road and embankment strips (three vec4 per vertex: local x, height, local z, kind; normal xyz, lateral distance;
  // s, w, half width, distance to the segment end) and the terrain-override samples of the road network
  V4 ROADV, ROADG;
};

layout(push_constant, scalar) uniform PC {
  Globals g;
  uint u, s, f, k, b;
  float t, dt;
}

pc;

// Liquid water density from the two-state model near its 4 C maximum; matches the model at 1..20 C.
float waterDensityAt(float temperatureK) {
  float d = temperatureK - pc.g.waterC.z;
  return max(0.0, pc.g.waterC.w * (1.0 - pc.g.waterD.x * d * d));
}

// Flow damping and water drag scale with dynamic viscosity against the 20 C reference.
float waterViscosityRatio() { return pc.g.waterA.x / max(pc.g.waterA.y, 1e-12); }

layout(constant_id = 0) const int NZ = 768;  // cells along the shore
const int NX = NZ, NP = 65536;  // cells from sea to dunes, flying particles
const float DX = 0.05;  // cell size (m)
#define LENZ (float(NZ) * DX)
#define LEN (float(NX) * DX)
#define GRAV pc.g.opt[0].x  // what pulls things down (Esc menu); G is what the waves of the open sea were made for
const float G = 9.81, OFFSHORE = 1.6;  // gravity, water depth at the seaward edge
const float PI = 3.14159265;

// every vertex of the scene goes through here (upscale.comp)
vec4 shifted(vec4 c) {
  c.xy += pc.g.jit.xy * 2.0 / pc.g.res.xy * c.w;
  return c;
}

// where to look up noise for a pixel: another place every frame
ivec2 speckle(vec2 at) { return ivec2(at) + int(pc.g.jit.w) * ivec2(37, 113); }

const int SKW = 256, SKH = 128, SCW = 1024, SCH = 256, CSN = 256, CDW = 1536, CDH = 384;
const float CSM = 48.0;

// x runs from the open sea (0) to the dunes (LEN). z runs along the shore and repeats, so the beach has no side walls.
// (the large offset keeps the left side positive: % with a negative number is undefined in GLSL)
// On the planet the simulated window travels with you. Cell c always lives in the same place of the grid, c modulo its size, so
// when the window moves nothing has to be copied: the cells that fall out on one side are the ones that come in on the other.
int ring(ivec2 c) {
  c = (c + 1000000 * NZ) % NZ;
  return c.x + NX * c.y;
}

int idx(ivec2 c) { return ring(clamp(c, pc.g.PLN.win.xy, pc.g.PLN.win.xy + NZ - 1)); }

ivec2 cellOf(uvec2 at) { return pc.g.PLN.win.xy + ivec2(at); }  // the cell a shader thread works on

bool cellIn(ivec2 c) {
  c -= pc.g.PLN.win.xy;
  return c.x >= 0 && c.x < NX && c.y >= 0 && c.y < NZ;
}

vec2 winLo() { return vec2(pc.g.PLN.win.xy) * DX; }

bool insidePatch(vec2 p, float guard) {
  vec2 a = p - winLo();
  return (pc.g.PLN.win.z == 1) && all(greaterThanEqual(a, vec2(guard))) && all(lessThan(a, vec2(LEN, LENZ) - guard));
}

bool inWin(vec2 p) { return insidePatch(p, 0.0); }  // is there a simulated cell here?

bool inWinBy(vec2 p, float lo, float hi) { return insidePatch(p, max(lo, hi)); }

// Is this chart position in a tunnel-mouth portal cell? The mask is all zero outside tunnel mouths, so every other
// cell takes the same path as before.
bool portalAt(vec2 p) {
  if (!inWin(p)) return false;
  int r = ring(ivec2(floor(p / DX)));
  return ((pc.g.PORTAL.d[r >> 5] >> (r & 31)) & 1u) != 0u;
}

// metres to the edge of the window
float edgeOf(vec2 p) {
  vec2 a = p - winLo(), b = vec2(LEN, LENZ) - a;
  return min(min(a.x, a.y), min(b.x, b.y));
}

vec2 localDelta(vec2 d) { return d; }

// Tiles of 8 x 8 cells where nothing moves go to sleep and cost nothing: no water on them, both copies of their ground the same.
// While a tile is awake its neighbours two tiles away are too, farther than anything gets in one frame (tiles.comp). Whoever
// changes something outside that wakes the place first.
uint stepNow() { return uint(pc.t * 120.0 + 0.5); }

int tileOf(ivec2 t) {
  const int w = NX / 8, h = NZ / 8;
  return (t.x + 1000000 * w) % w + w * ((t.y + 1000000 * h) % h);
}

int tileHere(uvec2 group) { return tileOf(pc.g.PLN.win.xy / 8 + ivec2(group)); }

bool asleep(uvec2 group) { return pc.g.TILE.d[tileHere(group)] < stepNow(); }

bool asleepAt(vec2 p) {
  ivec2 t = ivec2(floor(p / (8.0 * DX)));
  return pc.g.TILE.d[tileOf(t)] < stepNow();
}

// steep mountain sides are rock under whatever lies on them: how much of the cell c is, from the slope the ground was made with
// (M.w)
float cragCell(ivec2 c, float over) {
  ivec2 x = ivec2(cellIn(c + ivec2(1, 0)) ? 1 : 0, 0), y = ivec2(0, cellIn(c + ivec2(0, 1)) ? 1 : 0);
  if (x.x == 0 || y.y == 0) return 0.0;
  float w = pc.g.M[pc.s].d[idx(c)].w;
  vec2 g = vec2(pc.g.M[pc.s].d[idx(c + x)].w - w, pc.g.M[pc.s].d[idx(c + y)].w - w) / DX;
  return smoothstep(0.60, 0.80, length(g)) * smoothstep(0.04, 0.0, over);
}

void wake(vec2 p) {
  ivec2 c = ivec2(floor(p / (8.0 * DX)));
  int w = NX / 8, h = NZ / 8;
  uint till = stepNow() + 12u;
  for (int z = -2; z <= 2; z++)
    for (int x = -2; x <= 2; x++) pc.g.TILE.d[tileOf(c + ivec2(x, z))] = till;
}

// Heights and everything that is exchanged are whole steps of 2^-20 m (about a micrometre). Sums of such numbers have no
// rounding error in a float below 8 m, so what one cell gives is exactly what the next one gets.
float whole(float x) { return round(x * 1048576.0) / 1048576.0; }

uvec3 pcg(uvec3 v) {
  v = v * 1664525u + 1013904223u;
  v.x += v.y * v.z;
  v.y += v.z * v.x;
  v.z += v.x * v.y;
  v ^= v >> 16u;
  v.x += v.y * v.z;
  v.y += v.z * v.x;
  v.z += v.x * v.y;
  return v;
}

vec3 hash3(ivec2 c, int seed) { return vec3(pcg(uvec3(c, seed)) >> 8u) / 16777216.0; }

// the first number of pcg(v) for v whose first step (times 1664525 plus 1013904223) is done already: neighbours on a lattice
// share that step
float pcgOne(uint x, uint y, uint z) {
  x += y * z;
  y += z * x;
  z += x * y;
  return float((x ^ x >> 16u) + (y ^ y >> 16u) * (z ^ z >> 16u) >> 8u) / 16777216.0;
}

float vnoise(vec2 p) {
  ivec2 i = ivec2(floor(p));
  vec2 f = p - vec2(i);
  f = f * f * (3.0 - 2.0 * f);
  uvec2 a = uvec2(i) * 1664525u + 1013904223u, b = a + 1664525u;
  const uint z = 1013904223u;
  return mix(mix(pcgOne(a.x, a.y, z), pcgOne(b.x, a.y, z), f.x), mix(pcgOne(a.x, b.y, z), pcgOne(b.x, b.y, z), f.x), f.y);
}

// Noise in space (n3 in bodies.glsl) is asked for a hundred times a pixel on mossy ground. Its eight corners are not worked out
// each time: a table made once at the start (tree.comp, k = 10) holds them for 128 x 128 x 128 cells, after which it repeats.
// One entry is all of a cell's corners, a byte each: x first, then y, then z. Blocks of 4 x 4 x 4 cells lie together, so a pixel
// finds what its neighbours have just read
const int NOISE_AT = 2097152;  // in TSH, counted in pairs of numbers

int noiseCell(ivec3 i) {
  i &= 127;
  ivec3 a = i & 3, b = i >> 2;
  return a.x | a.y << 2 | a.z << 4 | b.x << 6 | b.y << 11 | b.z << 16;
}

// The bubble pattern rides the water by remembering how far the water has drifted. Left alone, shear would smear it into
// streaks, so there are two drifts, each starting over every DRIFT seconds, half a period apart; x, y: how settled each is.
const float DRIFT = 1.7;

vec2 driftAge(float t) {
  vec2 a = fract(t / DRIFT + vec2(0.0, 0.5));
  return 1.0 - abs(2.0 * a - 1.0);
}

// ---- the land of map 1

// gusts: patches of faster and slower air that travel over the land with the wind. About 0.3 to 1.6, 0.9 on average
float gustAt(vec2 p) {
  vec2 q = p - pc.g.wind.xy * pc.g.wind.w;
  return 0.35 + 0.85 * vnoise(q / 23.0 + 40.0) + 0.35 * vnoise(q / 6.5);
}

// how far the grass at p leans over (radians, along x and z): from the solver in the window, outside it from the wind alone
vec2 grassAt(vec2 p) {
  vec2 far = pc.g.wind.xy * pc.g.wind.z * gustAt(p);
  float l = length(far);
  far *= 0.055 * l / (1.0 + 0.16 * l);
  far *= min(1.0, 1.2 / max(length(far), 0.01));
  if (!inWinBy(p, DX, DX)) return far;
  vec2 u = p / DX - 0.5;
  ivec2 c = ivec2(floor(u));
  vec2 t = u - vec2(c), a = unpackHalf2x16(pc.g.GRS.d[4 * idx(c)]), b = unpackHalf2x16(pc.g.GRS.d[4 * idx(c + ivec2(1, 0))]),
       d = unpackHalf2x16(pc.g.GRS.d[4 * idx(c + ivec2(0, 1))]), e = unpackHalf2x16(pc.g.GRS.d[4 * idx(c + 1)]);
  return mix(far, mix(mix(a, b, t.x), mix(d, e, t.x), t.y), smoothstep(0.1, 1.5, edgeOf(p)));
}

vec2 windAt(vec2 p) { return pc.g.wind.xy * pc.g.wind.z * gustAt(p); }

#include "planetground.glsl"

// Reversed-Z camera near distance: 1 m on foot and gently larger high above the ground (cameraNearDistanceM).
float cameraNear() { return max(1.0, PL.build[27]); }

float SEA() { return PL.sea; }  // height of the still sea

// made: the height this cell had at first (M.w). Ice, or the hole somebody made in it
bool iceCell(float made) { return !LUNA && PL.clime.w > 0.2 && abs(made - PL.sea - ICE) < 1e-3; }

// Bezier roads and junction pads in view-chart metres, uploaded by Game::updateRoadMesh. Header record 0 is the padded
// bounding box (min x, min z, max x, max z), record 1 starts with the record count. Every record is two vec4:
// (x, z, tangent x, tangent z) and (height - datum, half width, repose, segment code; -1 for a junction pad).
// Returns H_final: flat roadbed, smoothstep banks blended toward the closest deck height, combined over overlaps.
float roadSurface(vec2 p, float hTerrain) {
  const int n = int(pc.g.ROADG.d[1].x);
  if (n <= 0) return hTerrain;
  const vec4 bb = pc.g.ROADG.d[0];
  if (p.x < bb.x || p.x > bb.z || p.y < bb.y || p.y > bb.w) return hTerrain;
  float sumW = 0.0, sumH = 0.0, maxW = 0.0, fullW = 0.0, fullH = 0.0;
  for (int i = 0; i < n;) {
    const vec4 a0 = pc.g.ROADG.d[2 + 2 * i];
    const vec4 b0 = pc.g.ROADG.d[3 + 2 * i];
    float w = 0.0, deck = 0.0, W = b0.y, reps = b0.z;
    bool has = false, bridge = false, wall = false;
    if (b0.w <= -4.5) {
      i++;  // custom marking records (-10..-15) do not change the terrain
      continue;
    }
    if (b0.w <= -3.5) {
      // flat roadside lot pad: (centre x, z, cos yaw, sin yaw), (half length, half width, height, -4)
      const vec2 d = p - a0.xy;
      const vec2 t = a0.zw, side = vec2(-t.y, t.x);
      const vec2 l = vec2(dot(d, t), dot(d, side));
      if (abs(l.x) <= b0.x && abs(l.y) <= b0.y) {
        sumW += 1.0;
        sumH += b0.z;
        maxW = max(maxW, 1.0);
        fullW += 1.0;
        fullH += b0.z;
      }
      i++;
      continue;
    }
    if (b0.w < -2.5) {
      i++;  // pad arm records (-3) are read by their pad header
      continue;
    }
    if (b0.w < -1.5) {
      i++;  // junction polygon vertex records (-2) are read by their pad header
      continue;
    }
    if (b0.w < -0.5) {
      // junction pad: flat inside its convex polygon, smoothstep bank outside it
      const int k = int(a0.z + 0.5);
      bool inside = true;
      float d = 1e30;
      for (int e = 0; e < k; e++) {
        const vec2 A = pc.g.ROADG.d[2 + 2 * (i + 1 + e)].xy;
        const vec2 B = pc.g.ROADG.d[2 + 2 * (i + 1 + (e + 1) % k)].xy;
        const vec2 E = B - A;
        if (E.x * (p.y - A.y) - E.y * (p.x - A.x) < -1e-4) inside = false;
        const float l2 = dot(E, E);
        const float t = l2 > 1e-12 ? clamp(dot(p - A, E) / l2, 0.0, 1.0) : 0.0;
        d = min(d, distance(p, A + E * t));
      }
      w = inside ? 0.0 : d;
      W = 0.0;
      deck = b0.x;
      has = true;
      i += 1 + k;
    } else {
      // nearest sample pair of this segment only: one deck contribution per segment and junction pad
      const float code = b0.w;
      vec4 a = a0, b = b0;
      float bestD2 = 1e30, bestOver = 1e30, flag = 0.0;
      int j = i;
      while (j + 1 < n) {
        const vec4 a2 = pc.g.ROADG.d[2 + 2 * (j + 1)];
        const vec4 b2 = pc.g.ROADG.d[3 + 2 * (j + 1)];
        if (b2.w != code) break;
        const vec2 dd = a2.xy - a.xy;
        const float l2 = dot(dd, dd);
        if (l2 <= 1e-12) { a = a2; b = b2; j++; continue; }
        const float raw = dot(p - a.xy, dd) / l2;
        const float t = clamp(raw, 0.0, 1.0);
        const float over = (raw < 0.0 ? -raw : raw > 1.0 ? raw - 1.0 : 0.0) * sqrt(l2);
        const vec2 c = a.xy + dd * t;
        const vec2 n1 = vec2(-a.w, a.z), n2 = vec2(-a2.w, a2.z), nn = n1 + (n2 - n1) * t;
        const float nl = length(nn);
        const vec2 normal = nl > 1e-6 ? nn / nl : vec2(0.0, 1.0);
        const vec2 diff = p - c;
        const float d2 = dot(diff, diff);
        if (d2 < bestD2) {
          bestD2 = d2;
          bestOver = over;
          w = dot(diff, normal);
          deck = mix(b.x, b2.x, t);
          flag = mix(b.z, b2.z, t);
        }
        a = a2;
        b = b2;
        j++;
      }
      has = bestD2 < 1e30 && bestOver <= 0.5;
      if (has && flag <= -500.0) has = false;  // tunnel: the hillside surface stays intact overhead
      if (has && flag < -0.5) {  // decode the mode flag stored in the sign of repose
        bridge = flag > -50.0;
        wall = !bridge;
        reps = bridge ? -flag : -(flag + 50.0);
      }
      i = j + 1;
    }
    if (!has) continue;
    const float aw = abs(w);
    const float E = bridge ? 0.0 : wall ? 0.45 : min(reps * abs(deck - hTerrain), 80.0);
    float wt = 0.0;
    if (aw <= W) {
      wt = 1.0;
    } else if (E <= 1e-5 || aw >= W + E) {
      wt = 0.0;
    } else {
      const float u = (aw - W) / E;
      wt = 1.0 - u * u * (3.0 - 2.0 * u);
    }
    if (wt > 0.0) {
      sumW += wt;
      sumH += wt * deck;
      maxW = max(maxW, wt);
      if (wt >= 0.999) {  // inside a deck: weight by closeness so the nearest road wins
        float cw = 1.0;
        if (W > 0.5) {
          const float f = min(aw / W, 1.0);
          cw = (1.0 - f * f) * (1.0 - f * f);
        }
        fullW += cw;
        fullH += cw * deck;
      }
    }
  }
  if (fullW > 0.0) return fullH / fullW;  // a roadbed or junction interior wins over a bank
  if (sumW <= 0.0) return hTerrain;
  return hTerrain + maxW * (sumH / sumW - hTerrain);
}

// the untouched land. Sea level is SEA().
float sand0(vec2 p) {
  Earth e = earthAt(chartStep(p), DX);
  shelf(e.y, e.g);
  return roadSurface(p, e.y + PL.sea);
}

// what the untouched ground is made of, `depth` metres below its surface: dirt, gravel, moss; the rest is sand
vec3 topLay = vec3(0.0), deepLay = vec3(0.0);

void layersFor(vec2 p) {
  vec3 dl = chartStep(p);
  Earth e = earthAt(dl, DX);
  strataAt(dl, DX, e, length(chartSlope(e.mg)), topLay, deepLay);
}

// a shader that asks in several places calls layersFor once and defines an empty LAYERS (see LAND in view.glsl)
#ifndef LAYERS
#define LAYERS(p) layersFor(p);
#endif

vec3 ground0(vec2 p, float depth) {
  LAYERS(p)
  return strataDepth(topLay, deepLay, depth);
}

// the ground keeps track of what its top few centimetres are: what lands on it mixes in, what leaves it uncovers what was below
const float SKIN = 0.04;

bool isLavaPaint(vec3 m) { return m.y > 1.5; }

void gained(inout vec4 m, vec3 what, float d) { m.xyz = mix(m.xyz, what, clamp(d / SKIN, 0.0, 1.0)); }

void lost(inout vec4 m, float y, float d, vec2 p) {
  if (d > 0.0 && y < m.w - 0.002) m.xyz = mix(m.xyz, ground0(p, m.w - y), clamp(d / SKIN, 0.0, 1.0));
}

#define BLAST_R(p) (1.15 * raised(p, 0.6))  // how wide the crater of a blast of strength p is (m)

// flying particles. kinds: 1 water, 2 sand, 3 dirt, 4 gravel, 5 moss carry what their cell lost; 6 (and a fraction for the
// colour) is dust: it carries nothing and fades
float kindOf(vec3 m, float r) { return r < m.x ? 3.0 : r < m.x + m.y ? 4.0 : r < m.x + m.y + m.z ? 5.0 : 2.0; }

float dustLife(uint i) { return 1.3 + 2.2 * hash3(ivec2(int(i), 4), 8).x; }

void dust(vec3 p, vec3 v, vec3 m) {
  float many = pc.g.opt[0].z;
  if (many < 1.0 && hash3(ivec2(floor(p.xz * 900.0)), 9).y > many) return;
  for (int k = 0; k < 4; k++) {
    uint i = atomicAdd(pc.g.CNT.d[0], 1u) % uint(NP);
    if (pc.g.PT.d[2u * i].w < 0.5) {
      pc.g.PT.d[2u * i] = vec4(p, 6.0 + 0.3 * m.x + 0.6 * m.y + 0.2 * m.z);
      pc.g.PT.d[2u * i + 1u] = vec4(v, dustLife(i));
      return;
    }
  }
}

// fine spray that hangs in the air and drifts: lives like dust, but white
void mist(vec3 p, vec3 v) {
  uint i = atomicAdd(pc.g.CNT.d[0], 1u) % uint(NP);
  if (pc.g.PT.d[2u * i].w > 0.5) return;
  pc.g.PT.d[2u * i] = vec4(p, 6.95);
  pc.g.PT.d[2u * i + 1u] = vec4(v, 0.55 * dustLife(i));
}

// the swell that arrives from the open sea: long waves at the shallow-water speed sqrt(g d), periodic along the shore
float swell(vec2 p, float t, out vec2 vel) {
  const float c = sqrt(G * OFFSHORE);
  // period (s), waves along z, amplitude (m), phase
  const vec4 W[5] = vec4[](vec4(7.1, 0, 0.115, 0.0), vec4(5.6, 1, 0.085, 1.7), vec4(4.4, -1, 0.06, 4.1), vec4(3.3, 2, 0.035, 2.2),
                           vec4(2.5, -3, 0.02, 5.0));
  // sets: a few big ones, then a lull
  float e = 0.0, sets = 0.92 + 0.24 * sin(0.135 * (t - p.x / c));
  vel = vec2(0.0);
  for (int i = 0; i < 5; i++) {
    float w = 2.0 * PI / W[i].x, k = w / c, kz = W[i].y * 2.0 * PI / 38.4, kx = sqrt(max(k * k - kz * kz, 1e-4));
    float a = W[i].z * sets * pc.g.sea.x * sin(kx * p.x + kz * p.y - w * t + W[i].w);
    e += a;
    vel += a * sqrt(G / OFFSHORE) * vec2(kx, kz) / k;
  }
  // the big wave (key G)
  float s = (p.x + 7.0 - c * (t - pc.g.sea.y)) / 2.6, a = 0.55 * max(1.0, pc.g.opt[8].z) * exp(-s * s);
  e += a;
  vel.x += a * sqrt(G / OFFSHORE);
  return e;
}
