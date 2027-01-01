// Planet scale, shared by the processor (planet.h) and the shaders. Change the planet radius here only.
// The active procedural planet seed is carried as a bit-cast 32-bit hash in Planet.build[14]; zero is the legacy planet.
// Plain decimal numbers are double in C++ and float in GLSL.
#ifndef ATOMICS_PLANET_SCALE
#define ATOMICS_PLANET_SCALE
// planet radius (m), its allowed range for world creation, and the radius the noise frequencies were made for
#define ATOMICS_PLANET_RADIUS 600000.0
#define ATOMICS_PLANET_MIN_RADIUS 120000.0
#define ATOMICS_PLANET_MAX_RADIUS 10000000.0
#define ATOMICS_PLANET_REF_RADIUS 120000.0
// the moon does not change
#define ATOMICS_MOON_RADIUS 31700.0
#define ATOMICS_MOON_UP 2200.0
// continents, rivers, coves and climate keep their reference cell counts, so continent size and gaps between them grow in
// proportion to the radius; all smaller features keep their size in metres through ATOMICS_DETAIL_GROWTH
#define ATOMICS_MACRO_GROWTH 1.0
// all other octaves grow by R / 120000, so their size in metres stays the same
#define ATOMICS_DETAIL_GROWTH (ATOMICS_PLANET_RADIUS / ATOMICS_PLANET_REF_RADIUS)
// chart cells per face of the planet (192 at the reference radius; 960 at 600000 m, so a chart stays about 980 m)
#define ATOMICS_CHART_SQUARES 192.0
#define ATOMICS_CHART_M (ATOMICS_CHART_SQUARES * ATOMICS_DETAIL_GROWTH)
// tree places and farm squares per quarter turn (39000 at the reference radius; 195000 at 600000 m)
#define ATOMICS_WOOD_SQUARES 39000.0
#define ATOMICS_WOOD_M (ATOMICS_WOOD_SQUARES * ATOMICS_DETAIL_GROWTH)
// salt mixed into every terrain noise octave when a catalog seed is active
#define ATOMICS_PLANET_SEED_MIX 0x9e3779b9u
#endif
