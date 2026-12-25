// Deterministic geology for the headless sandbox: rock strata and tilted ore discs.
// All inputs are unit direction plus depth in metres below the local surface. No planet-space point in metres is
// used as a noise input, so the same (direction, depth) gives the same rock and ore at any planet radius.
#pragma once

#include <cstdint>

#include "adapter.h"
#include "edit_store.h"
#include "material.h"

namespace sandbox {

constexpr double DigRadius = 0.35;  // metres; radius of a dug hole record

// Unit direction from the globe middle.
struct D3 {
  double x = 0, y = 0, z = 0;
};

inline D3 d3FromAnchor(const PlanetAnchor& a) { return D3{ a.nx, a.ny, a.nz }; }

D3 normalized(const D3& v);
double dot3(const D3& a, const D3& b);

enum class RockType : uint8_t { Sedimentary = 0, Metamorphic = 1, Igneous = 2, DeepBasalt = 3 };

enum class OreType : uint8_t { None = 0, Copper = 1, Tin = 2, Iron = 3 };
constexpr int OreTypeCount = 3;
inline constexpr OreType OreTypes[OreTypeCount] = { OreType::Copper, OreType::Tin, OreType::Iron };

// One sample of the rock at (direction, depth below surface). richness is 0..1; it is 0 when ore is None.
struct GeologySample {
  RockType rock = RockType::Sedimentary;
  OreType ore = OreType::None;
  double richness = 0;
};

// A tilted disc deposit. center is a unit direction and a depth below the local surface (metres). radius and thickness
// are in metres. dipNormal is a unit vector in planet space at the disc center. richness is the core richness, 0..1.
struct OreDisc {
  D3 center;
  double depth = 0;
  double radius = 0;
  double thickness = 0;
  D3 dipNormal;
  OreType ore = OreType::None;
  double richness = 0;
};

// Rock layer at (n, depth). Layers are ordered by depth and their boundaries move smoothly with n.
RockType strataAt(const WorldAdapter& world, const D3& n, double depth);

// True when the host rock can carry this ore.
bool hostSupports(RockType host, OreType ore);

// Returns the valid disc in the direction cell that holds n, if there is one. The cell grid is fixed on the unit
// sphere (not tied to the planet radius), and each disc stays inside the middle part of its cell.
bool discAtDirection(const WorldAdapter& world, const D3& n, OreDisc& out);

// Host rock plus ore and richness at (n, depth). Ore is present only inside a disc and only in a compatible host rock.
GeologySample sampleAt(const WorldAdapter& world, const D3& n, double depth);

// Shortest distance in metres from the point (n, depth) to the solid disc. Zero means inside or on the disc.
double distanceToDisc(const WorldAdapter& world, const D3& n, double depth, const OreDisc& disc);

// Bulk ground material that matches a rock type.
Material materialForRock(RockType rock);

// Bulk shard material that matches an ore type (None gives Material::None).
Material materialForOre(OreType ore);

// Depth in metres below untouched ground at an anchor. It is the larger of the height drop from untouched ground
// and the deepest removed ground record in the column within holeRadius metres, so repeated digs at one spot keep
// going deeper even when the hit anchor does not move.
double dugDepthAt(const WorldAdapter& world, const EditStore& store, const PlanetAnchor& anchor,
                  double holeRadius = DigRadius);

// Rock type of the ground at an anchor, with removed ground records from store counted in the depth. The bottom of
// a dug hole reaches deeper strata.
RockType groundRockAt(const WorldAdapter& world, const EditStore& store, const PlanetAnchor& anchor,
                      double holeRadius = DigRadius);

// Rock type of the ground at an anchor, without a store. The depth below untouched ground is the local ground
// height minus the anchor height, clamped to zero.
RockType groundRockAt(const WorldAdapter& world, const PlanetAnchor& anchor);

const char* rockName(RockType rock);
const char* oreName(OreType ore);

}  // namespace sandbox
