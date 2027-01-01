// What the program tells every shader about a frame.
#pragma once

#include <cstddef>

struct Vec3 {
  float x = 0, y = 0, z = 0;
};

// Must match Globals in shaders/common.glsl, byte by byte; what each number means is written there
struct Globals {
  // the camera: where it stands, its axes and focal lengths; the fan of the land mesh; the light. The single numbers fill up the
  // fourth place behind each vector
  Vec3 cam;
  float time;
  Vec3 right;
  float fx;
  Vec3 up;
  float fy;
  Vec3 fwd;
  float azHalf;
  Vec3 sun;
  float azMid;

  // hands, feet and tools
  float brush[4], foot[4];
  float sea[4];
  float spawn[4], spawnV[4];
  float ctl[4], aim[4];
  float tool[4], pour[4], pourV[4], holdP[4], holdQ[4];
  float paint[4], grab[4];

  // the picture: shift within a pixel, sizes, and the camera of the frame before
  float jit[4], res[4], res2[4];
  float wasR[4], wasU[4], wasF[4], wasP[4];

  // where the buffers are (Beach says what is in them)
  VkDeviceAddress U[2], S[2], F[2], DS, DW;  // water, ground, foam, both laid out for drawing
  VkDeviceAddress SKY, ST;  // sky table, state handed back
  VkDeviceAddress B[2], MT, MB;  // bodies and the map of them
  VkDeviceAddress PT, DEP, CNT;  // grains and drops, what has landed, counters
  VkDeviceAddress SKC, RK, DRW;  // sky with clouds, faces of the rocks, draw commands
  VkDeviceAddress UIV, FONT;  // panels
  VkDeviceAddress M[2], BSH, TILE, BIN;  // kinds of ground, shadows of bodies, tiles awake, what is in buckets
  VkDeviceAddress TSH, INST, TDR;  // plants
  VkDeviceAddress PLN, WOOD, OUTP, INP;  // planet, its trees, tiles on their way to the program and back
  VkDeviceAddress CLD, FX;  // clouds, effects of the picture

  float day[4], moon[4];
  VkDeviceAddress TP[2], TDEP;  // earth on top of rocks
  float opt[10][4];  // settings
  float cloudA[8][4], cloudB[8][4];  // clouds moved by hand
  float wind[4], weather[4], drift[4], bolt[4];

  VkDeviceAddress ETCH, RMAP;  // marks
  float powA[24][4], powB[24][4], powC[24][4], powN[4];  // powers at work
  float etch[4], act[4];

  VkDeviceAddress SHD;  // the ground's shadow
  float gone[4];
  VkDeviceAddress GRS, FIR;  // grass, fire
  float boom[4], lens[4];  // light of a blast, depth of field
  VkDeviceAddress GEAR, CAVE;  // things of the survival game, the cave you are in
  VkDeviceAddress TUNV, PORTAL;  // tunnel mesh (three vec4 per vertex) and portal-cell bit mask
  float tunnelLamp[4];           // local player light: local x, y, z and strength
  // sand flow model from sandbox::sandFlowParameters: A = dry friction, saturated friction, capillary friction,
  // dry bulk density (kg/m3); B = saturated bulk density (kg/m3), wetting rate, drying rate, soaked drying rate (1/s);
  // C = peak capillary cohesion (Pa), three reserves
  float sandA[4], sandB[4], sandC[4];
  // water flow model from sandbox::waterFlowParameters:
  // A = viscosity, reference viscosity, density, surface tension
  // B = ice density, ice expansion ratio, melting point, boiling point
  // C = latent heat of fusion, latent heat of vaporization, 4 C density-maximum temperature, maximum density
  // D = density-curve curvature, ambient water temperature, freezing rate, melting rate
  float waterA[4], waterB[4], waterC[4], waterD[4];
  // Celestial mechanics from sandbox::ephemeris (same order as common.glsl):
  // moonState[0] = lunar umbra coverage, penumbra coverage, h / umbra radius, umbra radius / moon radius
  // moonState[1] = solar total factor, annular factor, covered sun fraction, angular separation / moon radius
  // moonState[2] = cos phase, illuminated fraction, planet sunlit share seen from the moon, unused
  // moonState[3] = unused spare
  float moonState[4][4];
  // lava flow model from sandbox::lavaFlowParameters:
  // lavaA = viscosity, reference viscosity, density, surface tension
  // lavaB = solid density, expansion ratio, melting point, boiling point
  // lavaC = latent heat of fusion, latent heat of vaporization, reference temperature, temperature
  // lavaD = heat capacity, thermal conductivity, freezing rate, melting rate
  float lavaA[4], lavaB[4], lavaC[4], lavaD[4];
  VkDeviceAddress ROADV;       // road, bank and junction strip vertices (three vec4 each)
  VkDeviceAddress ROADG;       // road terrain-override samples and junction pads (two vec4 each, behind a 2 vec4 header)
};

static_assert(sizeof(Globals) == 2832);
static_assert(offsetof(Globals, TUNV) == offsetof(Globals, CAVE) + sizeof(VkDeviceAddress));
static_assert(offsetof(Globals, PORTAL) == offsetof(Globals, TUNV) + sizeof(VkDeviceAddress));
static_assert(offsetof(Globals, tunnelLamp) == offsetof(Globals, PORTAL) + sizeof(VkDeviceAddress));
static_assert(offsetof(Globals, tunnelLamp) + sizeof(Globals::tunnelLamp) == offsetof(Globals, sandA));
static_assert(offsetof(Globals, sandA) + sizeof(Globals::sandA) == offsetof(Globals, sandB));
static_assert(offsetof(Globals, sandB) + sizeof(Globals::sandB) == offsetof(Globals, sandC));
static_assert(offsetof(Globals, sandC) + sizeof(Globals::sandC) == offsetof(Globals, waterA));
static_assert(offsetof(Globals, waterA) + sizeof(Globals::waterA) == offsetof(Globals, waterB));
static_assert(offsetof(Globals, waterB) + sizeof(Globals::waterB) == offsetof(Globals, waterC));
static_assert(offsetof(Globals, waterC) + sizeof(Globals::waterC) == offsetof(Globals, waterD));
static_assert(offsetof(Globals, waterD) + sizeof(Globals::waterD) == offsetof(Globals, moonState));
static_assert(offsetof(Globals, moonState) + sizeof(Globals::moonState) == offsetof(Globals, lavaA));
static_assert(offsetof(Globals, lavaA) + sizeof(Globals::lavaA) == offsetof(Globals, lavaB));
static_assert(offsetof(Globals, lavaB) + sizeof(Globals::lavaB) == offsetof(Globals, lavaC));
static_assert(offsetof(Globals, lavaC) + sizeof(Globals::lavaC) == offsetof(Globals, lavaD));
static_assert(offsetof(Globals, lavaD) + sizeof(Globals::lavaD) == offsetof(Globals, ROADV));
static_assert(offsetof(Globals, ROADG) == offsetof(Globals, ROADV) + sizeof(VkDeviceAddress));
static_assert(offsetof(Globals, ROADG) + sizeof(VkDeviceAddress) == sizeof(Globals));
