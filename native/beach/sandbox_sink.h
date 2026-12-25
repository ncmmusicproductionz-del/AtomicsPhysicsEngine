// The live engine sink for sandbox edits: turns a sandbox bulk record into the engine's terrain brush and paint
// values, or a log record into a body spawn (the 224 body slots of Beach).
// No cube blocks: bulk ground uses the existing brush path (interact.comp k = 1) and wakes tiles as usual.
#pragma once

#include <cmath>
#include <cstdint>

#include "../sandbox/edit_store.h"
#include "../sandbox/material.h"

namespace sandbox {

constexpr float BulkBrushRadius = 0.35f;   // metres; matches sandbox::DigRadius for a dug hole and bulk piles
constexpr float ShardBrushRadius = 0.45f;  // metres; spreads a stone shard pile so it sits down inside the hole

// One edit for the live engine, ready for Globals::brush, Globals::paint and the spawn slot.
struct EngineEdit {
  bool useBrush = false;  // apply as a terrain brush edit this frame
  int brushMode = 0;      // 1 = dig, 2 = pile (Globals::brush[0])
  float radius = 0.35f;   // metres (Globals::brush[1])
  float amount = 0.25f;   // cubic metres moved this frame
  float paint[4] = {};    // dirt, gravel, moss, water (Globals::paint)

  bool spawn = false;     // spawn a body this frame (224 slots in Beach)
  int bodyType = 0;       // engine body type: 1 = rock, 11 = log (shaders/bodies.glsl)
  float bodySize = 0.0f;  // metres
  float at[3] = {};       // local chart x, height over sea relative to the datum, z
  float vel[3] = {};      // metres per second
};

// Maps a sandbox material to the engine's ground paint values. The engine ground paint has dirt, gravel and moss;
// anything unpainted is sand. Returns false for a material that is not bulk ground.
inline bool paintFor(Material material, float paint[4]) {
  paint[0] = paint[1] = paint[2] = paint[3] = 0;
  switch (material) {
    case Material::Sand:
      return true;  // all zero: the rest is sand
    case Material::Dirt:
      paint[0] = 1;
      return true;
    case Material::Gravel:
      paint[1] = 1;
      return true;
    case Material::StoneShard:
    case Material::CopperOre:
    case Material::TinOre:
    case Material::IronOre:
      paint[1] = 1;  // the engine ground has no shard paint: use coarse gravel
      return true;
    case Material::Water:
      paint[3] = 1;  // pouring water
      return true;
    default:
      return false;
  }
}

// Brush radius for a bulk edit. A stone shard pile is wider than a dug hole so the player can see the rubble inside
// the hole. A ground dig passes its radius explicitly so the hole depth matches the sandbox record.
inline bool isShardMaterial(Material material) {
  return material == Material::StoneShard || material == Material::CopperOre || material == Material::TinOre ||
         material == Material::IronOre;
}

inline float brushRadiusFor(Material material) {
  return isShardMaterial(material) ? ShardBrushRadius : BulkBrushRadius;
}

// Brush amount that lowers the ground at a dig hit from hitHeight to the floor the sandbox recorded (floorDepth metres
// below the untouched surface). A hit on the flat hole floor gives the one-dig amount; a hit part way up the side digs
// the extra part, so the visible floor matches the record. Returns fallback when an input is not finite.
inline float digAmountForFloor(double hitHeight, double surface, double floorDepth, double radius, double fallback) {
  if (!std::isfinite(hitHeight) || !std::isfinite(surface) || !std::isfinite(floorDepth) || !(radius > 0.0) ||
      !std::isfinite(radius))
    return static_cast<float>(fallback);
  const double lower = hitHeight - (surface - floorDepth);
  if (!(lower > 0.0)) return 0.0f;
  return static_cast<float>(lower * 3.14159265358979323846 * radius * radius);
}

// Converts a bulk edit record to a brush edit at the local chart point. Deposited edits pile; removed edits dig.
// radius <= 0 picks the default radius for the material.
inline EngineEdit toEngineEdit(const BulkEdit& edit, const float local[3], float radius = 0.0f) {
  EngineEdit e;
  if (!paintFor(edit.material, e.paint)) return e;
  e.useBrush = true;
  e.brushMode = edit.kind == EditKind::Removed ? 1 : 2;
  e.radius = radius > 0.0f ? radius : brushRadiusFor(edit.material);
  e.amount = edit.amount > 0 ? static_cast<float>(edit.amount) : 0.25f;
  e.at[0] = local[0];
  e.at[1] = local[1];
  e.at[2] = local[2];
  return e;
}

// Converts a sandbox log record to a spawned engine log body (type 11) at the local chart point.
inline EngineEdit logToEngineEdit(const LogRecord& log, const float local[3]) {
  EngineEdit e;
  e.spawn = true;
  e.bodyType = 11;  // LOG in shaders/bodies.glsl
  e.bodySize = log.radius > 0 ? static_cast<float>(log.radius) : 0.15f;
  e.at[0] = local[0];
  e.at[1] = local[1] + e.bodySize + 0.05f;
  e.at[2] = local[2];
  return e;
}

}  // namespace sandbox
