#include "inventory.h"

namespace sandbox {
namespace {

const ItemStack kEmptyStack{};

}  // namespace

const ItemStack& Inventory::stack(int slot) const {
  if (slot < 0 || slot >= InventorySlots) return kEmptyStack;
  return slots_[static_cast<std::size_t>(slot)];
}

uint32_t Inventory::count(Material material) const {
  if (material == Material::None) return 0;
  uint64_t total = 0;
  for (const ItemStack& s : slots_) {
    if (s.material == material && s.count > 0) total += s.count;
  }
  return total > UINT32_MAX ? UINT32_MAX : static_cast<uint32_t>(total);
}

bool Inventory::restore(const std::array<ItemStack, InventorySlots>& slots, int selected) {
  if (selected < 0 || selected >= HotbarSlots) return false;
  std::array<ItemStack, InventorySlots> next{};
  for (int i = 0; i < InventorySlots; i++) {
    const ItemStack& s = slots[static_cast<std::size_t>(i)];
    if (s.count > MaxStack) return false;
    if (s.count > 0 && s.material == Material::None) return false;
    if (s.count > 0) next[static_cast<std::size_t>(i)] = s;
  }
  slots_ = next;
  selected_ = selected;
  return true;
}

uint32_t Inventory::add(Material material, uint32_t count) {
  if (material == Material::None || count == 0) return count;
  uint32_t left = count;
  // First fill existing stacks of this material.
  for (ItemStack& s : slots_) {
    if (left == 0) break;
    if (s.material != material || s.count >= MaxStack) continue;
    const uint32_t room = MaxStack - s.count;
    const uint32_t put = left < room ? left : room;
    s.count += put;
    left -= put;
  }
  // Then put new stacks into empty slots.
  for (ItemStack& s : slots_) {
    if (left == 0) break;
    if (!s.empty()) continue;
    const uint32_t put = left < MaxStack ? left : MaxStack;
    s.material = material;
    s.count = put;
    left -= put;
  }
  return left;
}

bool Inventory::remove(Material material, uint32_t count) {
  if (material == Material::None) return false;
  if (count == 0) return true;
  if (this->count(material) < count) return false;
  uint32_t left = count;
  for (ItemStack& s : slots_) {
    if (left == 0) break;
    if (s.material != material || s.count == 0) continue;
    const uint32_t take = left < s.count ? left : s.count;
    s.count -= take;
    left -= take;
    if (s.count == 0) s = ItemStack{};
  }
  return left == 0;
}

int Inventory::split(int slot, uint32_t count) {
  if (slot < 0 || slot >= InventorySlots) return -1;
  ItemStack& from = slots_[static_cast<std::size_t>(slot)];
  if (from.empty() || count == 0 || count >= from.count) return -1;
  int dest = -1;
  for (int i = 0; i < InventorySlots; i++) {
    if (slots_[static_cast<std::size_t>(i)].empty()) {
      dest = i;
      break;
    }
  }
  if (dest < 0) return -1;
  from.count -= count;
  ItemStack& to = slots_[static_cast<std::size_t>(dest)];
  to.material = from.material;
  to.count = count;
  return dest;
}

bool Inventory::select(int index) {
  if (index < 0 || index >= HotbarSlots) return false;
  selected_ = index;
  return true;
}

const ItemStack& Inventory::hotbarStack(int index) const {
  if (index < 0 || index >= HotbarSlots) return kEmptyStack;
  return slots_[static_cast<std::size_t>(index)];
}

}  // namespace sandbox
