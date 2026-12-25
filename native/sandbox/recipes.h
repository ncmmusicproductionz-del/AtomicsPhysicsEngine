// Recipes for the sandbox inventory. Recipes live in native/sandbox/recipes.txt as plain text.
// No engine or graphics dependency. Crafting checks inputs and outputs first, so a failed craft changes nothing.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "inventory.h"
#include "material.h"

namespace sandbox {

struct RecipeItem {
  Material material = Material::None;
  uint32_t count = 0;
};

struct Recipe {
  std::string id;
  std::vector<RecipeItem> inputs;
  std::vector<RecipeItem> outputs;
};

enum class CraftError : uint8_t {
  None = 0,
  UnknownRecipe,
  MissingInputs,
  OutputFull,
};

struct CraftResult {
  bool ok = false;
  CraftError error = CraftError::UnknownRecipe;
};

class RecipeBook {
 public:
  // Parses recipes from text. Each line is:
  //   <recipe id>: <count> <material> [+ <count> <material> ...] -> <count> <material> [+ ...]
  // Text after '#' is a comment. Material names: sand, dirt, gravel, stone_shard, water, wood.
  // Returns false and sets error (when not null) on a bad line or duplicate id. On failure the old recipes stay.
  bool loadFromText(const std::string& text, std::string* error = nullptr);
  // Loads and parses a recipe file. Returns false and sets error (when not null) if the file cannot be read or parsed.
  bool loadFromFile(const std::string& path, std::string* error = nullptr);

  const std::vector<Recipe>& all() const { return recipes_; }
  const Recipe* find(const std::string& id) const;
  bool canCraft(const std::string& id, const Inventory& inventory) const;
  // First recipe that the inventory can craft, in recipe file order. Returns nullptr when none can be crafted. The F4
  // craft key and the HUD active recipe name both use this choice.
  const Recipe* firstCraftable(const Inventory& inventory) const;
  // Removes all inputs and adds all outputs. Returns ok = false and changes nothing if the recipe is unknown,
  // inputs are missing, or outputs do not fit in the inventory.
  CraftResult craft(const std::string& id, Inventory& inventory) const;

  // Maps a recipe material name (e.g. "stone_shard") to a Material. Returns false for an unknown name.
  static bool parseMaterial(const std::string& name, Material& out);

 private:
  std::vector<Recipe> recipes_;
};

}  // namespace sandbox
