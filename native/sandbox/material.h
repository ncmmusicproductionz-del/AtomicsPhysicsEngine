// Bulk materials of the sandbox: loose terrain and water. The game moves these with its existing terrain and water
// mechanics (grab, clump, pour). There are no cube blocks. Wood exists only as log segments (LogRecord in edit_store.h).
#pragma once

#include <cmath>
#include <cstdint>

namespace sandbox {

enum class Material : uint8_t {
  None = 0,
  Sand,
  Dirt,
  Gravel,
  StoneShard,  // coarse pieces, larger than gravel
  Water,
  Wood,        // carried as log segments; isBulk(Wood) is false
  CopperOre,   // ore shards: 0.0625 m3 each, from tunnel digs in copper discs
  TinOre,
  IronOre,
};

constexpr bool isBulk(Material m) {
  return m == Material::Sand || m == Material::Dirt || m == Material::Gravel || m == Material::StoneShard ||
         m == Material::Water || m == Material::CopperOre || m == Material::TinOre || m == Material::IronOre;
}

// Volume in cubic metres of one carried item. A normal bulk item is one dig scoop (0.25 m3). A loose cobblestone
// shard is one quarter of a stone dig, so grabbing and throwing a shard move the same 0.0625 m3. Ore shards move the
// same 0.0625 m3.
constexpr double BulkItemVolume = 0.25;
constexpr double ShardItemVolume = 0.0625;

constexpr double itemVolume(Material m) {
  return m == Material::StoneShard || m == Material::CopperOre || m == Material::TinOre || m == Material::IronOre
             ? ShardItemVolume
             : BulkItemVolume;
}

// Number of carried items that hold a bulk volume. The volume rounds to the nearest item; a positive volume that
// rounds to zero is one item, so a drop never vanishes.
inline uint32_t itemCountForVolume(Material m, double volume) {
  if (m == Material::None || !(volume > 0.0) || !std::isfinite(volume)) return 0;
  const double n = std::round(volume / itemVolume(m));
  return n < 1.0 ? 1u : static_cast<uint32_t>(n);
}

inline const char* materialName(Material m) {
  switch (m) {
    case Material::Sand: return "sand";
    case Material::Dirt: return "dirt";
    case Material::Gravel: return "gravel";
    case Material::StoneShard: return "stone shard";
    case Material::Water: return "water";
    case Material::Wood: return "wood";
    case Material::CopperOre: return "copper ore";
    case Material::TinOre: return "tin ore";
    case Material::IronOre: return "iron ore";
    default: return "none";
  }
}

}  // namespace sandbox
