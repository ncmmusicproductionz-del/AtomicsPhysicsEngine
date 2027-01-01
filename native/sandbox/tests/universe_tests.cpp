// CTest target for the deterministic procedural planet catalog.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

#include "universe.h"

namespace {

int failures = 0;
int checks = 0;

void check(bool ok, const char* what) {
  ++checks;
  if (!ok) {
    ++failures;
    std::printf("FAIL: %s\n", what);
  }
}

bool finite(float v) { return std::isfinite(v); }
bool finite(double v) { return std::isfinite(v); }

bool validSpec(const sandbox::universe::PlanetSpec& s) {
  if (s.planetSeed == 0) return false;
  if (!(finite(s.radius) && s.radius >= 120000.0 && s.radius <= 1200000.0)) return false;
  if (!(finite(s.surfaceGravity) && s.surfaceGravity > 0.0f)) return false;
  if (!(finite(s.seaLevel) && finite(s.axialTiltRad) && finite(s.temperatureK) && s.temperatureK > 0.0f)) return false;
  const auto& a = s.atmosphere;
  if (!(finite(a.oxygen) && finite(a.nitrogen) && finite(a.co2) && finite(a.exotic))) return false;
  if (!(a.oxygen >= 0.0f && a.nitrogen >= 0.0f && a.co2 >= 0.0f && a.exotic >= 0.0f)) return false;
  const float gasSum = a.oxygen + a.nitrogen + a.co2 + a.exotic;
  if (std::fabs(gasSum - 1.0f) > 1e-4f) return false;
  if (!(finite(a.scatterR) && finite(a.scatterG) && finite(a.scatterB))) return false;
  const auto& p = s.palette;
  if (!(finite(p.rockR) && finite(p.rockG) && finite(p.rockB) && finite(p.foliageR) && finite(p.foliageG) && finite(p.foliageB)))
    return false;
  if (!(finite(p.water) && finite(p.ice) && p.water >= 0.0f && p.water <= 1.0f && p.ice >= 0.0f && p.ice <= 1.0f)) return false;
  if (!(finite(s.strata.sedimentary) && finite(s.strata.metamorphic) && finite(s.strata.igneous) &&
        finite(s.strata.deepBasalt)))
    return false;
  if (!(s.strata.sedimentary > 0.0 && s.strata.sedimentary < s.strata.metamorphic &&
        s.strata.metamorphic < s.strata.igneous && s.strata.igneous < s.strata.deepBasalt))
    return false;
  if (!(finite(s.ore.copper) && finite(s.ore.tin) && finite(s.ore.iron) && s.ore.copper >= 0.0f && s.ore.copper <= 1.0f &&
        s.ore.tin >= 0.0f && s.ore.tin <= 1.0f && s.ore.iron >= 0.0f && s.ore.iron <= 1.0f))
    return false;
  return true;
}

}  // namespace

int main() {
  using namespace sandbox::universe;
  const uint64_t galaxy = 0x8f3c2d91a4b6c7e1ull;
  const SectorCoord sector{ -7, 12, 3 };

  // a) identical inputs produce bit-exact outputs
  const PlanetSpec a = makePlanetSpec(galaxy, sector, 0);
  const PlanetSpec b = makePlanetSpec(galaxy, sector, 0);
  // Compare fields instead of bytes: struct padding is unspecified and differs across compilers.
  check(samePlanetSpec(a, b), "repeated calls are bit-exact");
  const PlanetSpec c = makePlanetSpec(galaxy, sector, 0);
  check(samePlanetSpec(a, c) && a.planetSeed == c.planetSeed, "a third call is identical");
  check(planetSeedFor(galaxy, sector, 0) == planetSeedFor(galaxy, sector, 0), "seed hash is stable");

  // b) distinct identities produce distinct seeds and bounded fields
  const PlanetSpec d = makePlanetSpec(galaxy, sector, 1);
  const PlanetSpec e = makePlanetSpec(galaxy, SectorCoord{ -6, 12, 3 }, 0);
  const PlanetSpec f = makePlanetSpec(galaxy + 1, sector, 0);
  check(a.planetSeed != d.planetSeed, "body index changes the planet seed");
  check(a.planetSeed != e.planetSeed, "sector coordinates change the planet seed");
  check(a.planetSeed != f.planetSeed, "galaxy seed changes the planet seed");
  check(a.planetSeed == b.planetSeed, "same identity repeats the seed");
  check(validSpec(a) && validSpec(b) && validSpec(c) && validSpec(d) && validSpec(e) && validSpec(f),
        "all catalog fields are finite and bounded");

  // c) querying specs creates zero files under saves/ until an explicit edit occurs
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() / ("atomics_universe_test_" + seedHex(galaxy));
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
  std::filesystem::create_directories(root / "saves", ec);
  for (uint32_t body = 0; body < 8; ++body)
    for (int x = -2; x <= 2; ++x) (void)makePlanetSpec(galaxy, SectorCoord{ x, 0, 0 }, body);
  std::size_t count = 0;
  for (std::filesystem::directory_iterator it(root / "saves", ec), end; !ec && it != end; it.increment(ec)) ++count;
  check(count == 0, "catalog queries leave saves/ empty");
  check(seedHex(0x1234ull) == "0000000000001234", "seed hex is lowercase 16 digits");
  check(saveName(0xabcdefull) == "world_0000000000abcdef.bin", "save name uses the hex seed");
  const std::string p = savePath((root / "saves").string(), 0xabcdefull);
  check(p.find("world_0000000000abcdef.bin") != std::string::npos, "save path keeps the hex name");
  check(!std::filesystem::exists(p), "constructing save path does not create a file");
  std::filesystem::remove_all(root, ec);

  std::printf("universe tests: %d checks, %d failures\n", checks, failures);
  return failures == 0 ? 0 : 1;
}
