#include "recipes.h"

#include <cctype>
#include <fstream>
#include <sstream>

namespace sandbox {
namespace {

std::string trim(const std::string& s) {
  std::size_t b = 0, e = s.size();
  while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) b++;
  while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) e--;
  return s.substr(b, e - b);
}

bool parseList(const std::string& text, std::vector<RecipeItem>& out, std::string& error) {
  out.clear();
  if (trim(text).empty()) {
    error = "empty item list";
    return false;
  }
  std::size_t start = 0;
  while (true) {
    const std::size_t plus = text.find('+', start);
    const std::string term = trim(plus == std::string::npos ? text.substr(start) : text.substr(start, plus - start));
    if (term.empty()) {
      error = "empty item in list";
      return false;
    }
    std::istringstream in(term);
    uint64_t count = 0;
    std::string name, extra;
    if (!(in >> count) || !(in >> name) || (in >> extra)) {
      error = "bad item '" + term + "'";
      return false;
    }
    if (count == 0 || count > MaxStack) {
      error = "item count out of range in '" + term + "'";
      return false;
    }
    Material material = Material::None;
    if (!RecipeBook::parseMaterial(name, material)) {
      error = "unknown material '" + name + "'";
      return false;
    }
    out.push_back(RecipeItem{ material, static_cast<uint32_t>(count) });
    if (plus == std::string::npos) break;
    start = plus + 1;
  }
  return true;
}

bool parseLine(const std::string& raw, Recipe& recipe, std::string& error) {
  std::string line = raw;
  const std::size_t hash = line.find('#');
  if (hash != std::string::npos) line.erase(hash);
  line = trim(line);
  if (line.empty()) return true;  // blank or comment line

  const std::size_t colon = line.find(':');
  if (colon == std::string::npos) {
    error = "missing ':' in '" + line + "'";
    return false;
  }
  recipe.id = trim(line.substr(0, colon));
  if (recipe.id.empty() || recipe.id.find_first_of(" \t") != std::string::npos) {
    error = "bad recipe id in '" + line + "'";
    return false;
  }
  const std::string rest = line.substr(colon + 1);
  const std::size_t arrow = rest.find("->");
  if (arrow == std::string::npos) {
    error = "missing '->' in '" + line + "'";
    return false;
  }
  std::string err;
  if (!parseList(rest.substr(0, arrow), recipe.inputs, err)) {
    error = err + " in '" + line + "'";
    return false;
  }
  if (!parseList(rest.substr(arrow + 2), recipe.outputs, err)) {
    error = err + " in '" + line + "'";
    return false;
  }
  return true;
}

}  // namespace

bool RecipeBook::parseMaterial(const std::string& name, Material& out) {
  if (name == "sand") { out = Material::Sand; return true; }
  if (name == "dirt") { out = Material::Dirt; return true; }
  if (name == "gravel") { out = Material::Gravel; return true; }
  if (name == "stone_shard") { out = Material::StoneShard; return true; }
  if (name == "water") { out = Material::Water; return true; }
  if (name == "wood") { out = Material::Wood; return true; }
  if (name == "copper_ore") { out = Material::CopperOre; return true; }
  if (name == "tin_ore") { out = Material::TinOre; return true; }
  if (name == "iron_ore") { out = Material::IronOre; return true; }
  return false;
}

bool RecipeBook::loadFromText(const std::string& text, std::string* error) {
  std::vector<Recipe> parsed;
  std::istringstream in(text);
  std::string line;
  int lineNo = 0;
  while (std::getline(in, line)) {
    lineNo++;
    Recipe r;
    std::string err;
    if (!parseLine(line, r, err)) {
      if (error) *error = "line " + std::to_string(lineNo) + ": " + err;
      return false;
    }
    if (r.id.empty()) continue;  // blank or comment line
    for (const Recipe& other : parsed) {
      if (other.id == r.id) {
        if (error) *error = "line " + std::to_string(lineNo) + ": duplicate recipe '" + r.id + "'";
        return false;
      }
    }
    parsed.push_back(r);
  }
  if (parsed.empty()) {
    if (error) *error = "no recipes found";
    return false;
  }
  recipes_ = std::move(parsed);
  if (error) error->clear();
  return true;
}

bool RecipeBook::loadFromFile(const std::string& path, std::string* error) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    if (error) *error = "cannot open '" + path + "'";
    return false;
  }
  std::ostringstream buf;
  buf << file.rdbuf();
  return loadFromText(buf.str(), error);
}

const Recipe* RecipeBook::find(const std::string& id) const {
  for (const Recipe& r : recipes_) {
    if (r.id == id) return &r;
  }
  return nullptr;
}

const Recipe* RecipeBook::firstCraftable(const Inventory& inventory) const {
  for (const Recipe& recipe : recipes_) {
    if (canCraft(recipe.id, inventory)) return &recipe;
  }
  return nullptr;
}

bool RecipeBook::canCraft(const std::string& id, const Inventory& inventory) const {
  const Recipe* r = find(id);
  if (!r) return false;
  Inventory tmp = inventory;
  for (const RecipeItem& item : r->inputs) {
    if (!tmp.remove(item.material, item.count)) return false;
  }
  return true;
}

CraftResult RecipeBook::craft(const std::string& id, Inventory& inventory) const {
  CraftResult result;
  const Recipe* r = find(id);
  if (!r) {
    result.error = CraftError::UnknownRecipe;
    return result;
  }
  Inventory tmp = inventory;
  for (const RecipeItem& item : r->inputs) {
    if (!tmp.remove(item.material, item.count)) {
      result.error = CraftError::MissingInputs;
      return result;
    }
  }
  for (const RecipeItem& item : r->outputs) {
    if (tmp.add(item.material, item.count) != 0) {
      result.error = CraftError::OutputFull;
      return result;
    }
  }
  inventory = tmp;
  result.ok = true;
  result.error = CraftError::None;
  return result;
}

}  // namespace sandbox
