// Dedicated sandbox binary save file, stored next to saves/planet_7_5f3759df.bin.
// The container has a header ("ASBX", version, section count) and named sections. Sections: INVT (inventory and
// selected hotbar slot), BULK (bulk edits, removed-ground depth records and loose shard piles), LOGS (placed static
// logs), EXCV (shaft excavation nodes), TUNN (tunnel nodes) and SUPP (support beams). Unknown sections are skipped on
// load, so a version 1 file without the newer sections loads with empty records. planet_7_5f3759df.bin is not touched.
#pragma once

#include <cstdint>
#include <string>

#include "adapter.h"
#include "edit_store.h"
#include "inventory.h"

namespace sandbox {

constexpr uint32_t SandboxFileVersion = 2;

struct SandboxSaveStats {
  uint32_t inventoryStacks = 0;  // non-empty inventory stacks loaded
  bool inventoryLoaded = false;  // the file had an INVT section
  uint32_t bulk = 0;             // bulk records loaded (removed ground, deposits and loose shard piles)
  uint32_t loose = 0;            // loaded bulk records that are loose shard piles
  uint32_t logs = 0;             // static log records loaded
  uint32_t shafts = 0;           // shaft excavation records loaded
  uint32_t tunnels = 0;          // tunnel nodes loaded
  uint32_t supports = 0;         // support beams loaded
};

// Writes the sandbox binary file for the world's body. The overload without inventory writes no INVT section.
// Returns false and sets error if the file cannot be written.
bool saveSandboxFile(const std::string& path, const WorldAdapter& world, const EditStore& store,
                     std::string* error = nullptr);
bool saveSandboxFile(const std::string& path, const WorldAdapter& world, const EditStore& store,
                     const Inventory& inventory, std::string* error = nullptr);

// Reads the sandbox binary file. Sections are fully checked before any record is added. Records of another body or
// duplicates already in store are skipped. If the file has an INVT section, the overload with inventory replaces the
// inventory layout and selected hotbar slot; without an INVT section the inventory is left unchanged. Returns false
// and sets error if the file is missing, is not a sandbox file, has a bad version, or has a corrupt or truncated
// section (in that case no records and no inventory changes are applied).
bool loadSandboxFile(const std::string& path, const WorldAdapter& world, EditStore& store,
                     SandboxSaveStats* stats = nullptr, std::string* error = nullptr);
bool loadSandboxFile(const std::string& path, const WorldAdapter& world, EditStore& store, Inventory& inventory,
                     SandboxSaveStats* stats = nullptr, std::string* error = nullptr);

}  // namespace sandbox
