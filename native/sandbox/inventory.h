// Inventory of the sandbox: 36 item stacks with a 9-slot hotbar.
// Items are pieces of sandbox materials, not cube blocks. Counts are plain uint32_t values.
#pragma once

#include <array>
#include <cstdint>

#include "material.h"

namespace sandbox {

constexpr int InventorySlots = 36;
constexpr int HotbarSlots = 9;
constexpr uint32_t MaxStack = 64;

struct ItemStack {
  Material material = Material::None;
  uint32_t count = 0;
  bool empty() const { return count == 0 || material == Material::None; }
  // Cubic metres held by this stack (count times the item volume). Empty stacks hold zero.
  double volume() const { return empty() ? 0.0 : static_cast<double>(count) * itemVolume(material); }
};

class Inventory {
 public:
  Inventory() = default;

  int slotCount() const { return InventorySlots; }
  // Returns an empty stack for an index outside 0..InventorySlots-1.
  const ItemStack& stack(int slot) const;
  uint32_t count(Material material) const;
  // Raw slot array for saving. Use restore() to load a saved layout.
  const std::array<ItemStack, InventorySlots>& slots() const { return slots_; }
  // Replaces all slots and the selected hotbar slot. Returns false and changes nothing if selected is outside the
  // hotbar, a count is above MaxStack, or a non-empty stack has Material::None. Empty stacks become None with 0.
  bool restore(const std::array<ItemStack, InventorySlots>& slots, int selected);

  // Adds up to count items. Merges into existing stacks first, then fills empty slots, up to MaxStack per slot.
  // Returns the number of items that did not fit (0 means all were added). None adds nothing and returns count.
  uint32_t add(Material material, uint32_t count);

  // Removes exactly count items of the material. Returns false and changes nothing if the inventory holds less.
  bool remove(Material material, uint32_t count);

  // Splits count items from a stack into the first empty slot. count must be positive and smaller than the stack
  // count. Returns the new slot index, or -1 on failure (bad slot, bad count, or no empty slot).
  int split(int slot, uint32_t count);

  // Hotbar: slots 0..HotbarSlots-1 are the hotbar. select returns false for an index outside the hotbar.
  int selected() const { return selected_; }
  bool select(int index);
  const ItemStack& selectedStack() const { return stack(selected_); }
  // Returns an empty stack for an index outside 0..HotbarSlots-1.
  const ItemStack& hotbarStack(int index) const;

 private:
  std::array<ItemStack, InventorySlots> slots_{};
  int selected_ = 0;
};

}  // namespace sandbox
