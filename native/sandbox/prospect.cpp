#include "prospect.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace sandbox {
namespace {

D3 cross3(const D3& a, const D3& b) {
  return D3{ a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}

void tangentBasis(const D3& n, D3& t1, D3& t2) {
  const D3 ref = std::fabs(n.z) < 0.9 ? D3{ 0, 0, 1 } : D3{ 1, 0, 0 };
  t1 = normalized(cross3(ref, n));
  t2 = cross3(n, t1);
}

constexpr int DensityGrid = 9;       // 9 x 9 fixed angular probes
constexpr double DensityStep = 0.004;  // radians between probes; fixed in angular space, not tied to radius

bool sameDisc(const OreDisc& a, const OreDisc& b) {
  return a.ore == b.ore && a.center.x == b.center.x && a.center.y == b.center.y && a.center.z == b.center.z &&
         a.depth == b.depth;
}

void setTier(NodeReadings& r, OreType ore, ReadingTier tier) {
  switch (ore) {
    case OreType::Copper: r.copper = tier; break;
    case OreType::Tin: r.tin = tier; break;
    case OreType::Iron: r.iron = tier; break;
    default: break;
  }
}

}  // namespace

double DensityResult::get(OreType ore) const {
  switch (ore) {
    case OreType::Copper: return copper;
    case OreType::Tin: return tin;
    case OreType::Iron: return iron;
    default: return 0.0;
  }
}

ReadingTier NodeReadings::get(OreType ore) const {
  switch (ore) {
    case OreType::Copper: return copper;
    case OreType::Tin: return tin;
    case OreType::Iron: return iron;
    default: return ReadingTier::None;
  }
}

DensityResult densitySearch(const WorldAdapter& world, const D3& n) {
  const D3 nn = normalized(n);
  D3 t1, t2;
  tangentBasis(nn, t1, t2);
  std::vector<OreDisc> seen;
  double sum[OreTypeCount] = { 0, 0, 0 };
  const int half = DensityGrid / 2;
  for (int gy = -half; gy <= half; gy++) {
    for (int gx = -half; gx <= half; gx++) {
      const double a = static_cast<double>(gx) * DensityStep;
      const double b = static_cast<double>(gy) * DensityStep;
      const D3 probe = normalized(D3{ nn.x + t1.x * a + t2.x * b, nn.y + t1.y * a + t2.y * b,
                                      nn.z + t1.z * a + t2.z * b });
      OreDisc disc;
      if (!discAtDirection(world, probe, disc)) continue;
      bool repeated = false;
      for (const OreDisc& old : seen) {
        if (sameDisc(old, disc)) {
          repeated = true;
          break;
        }
      }
      if (repeated) continue;
      seen.push_back(disc);
      const int k = disc.ore == OreType::Copper ? 0 : (disc.ore == OreType::Tin ? 1 : 2);
      sum[k] += disc.richness;
    }
  }
  DensityResult out;
  out.copper = std::clamp(sum[0] / 2.0, 0.0, 1.0);
  out.tin = std::clamp(sum[1] / 2.0, 0.0, 1.0);
  out.iron = std::clamp(sum[2] / 2.0, 0.0, 1.0);
  return out;
}

bool nodeSearch(const WorldAdapter& world, const D3& n, double depth, double searchRadiusMeters, NodeReadings& out) {
  if (!std::isfinite(searchRadiusMeters) || searchRadiusMeters < MinNodeSearchRadius ||
      searchRadiusMeters > MaxNodeSearchRadius) {
    return false;
  }
  out = NodeReadings{};
  if (!(depth > 0.0) || !std::isfinite(depth)) depth = 0.0;
  const D3 nn = normalized(n);
  OreDisc disc;
  if (!discAtDirection(world, nn, disc)) return true;
  const double d = distanceToDisc(world, nn, depth, disc);
  if (!(d <= searchRadiusMeters)) return true;
  const double q = d / searchRadiusMeters;
  ReadingTier tier = ReadingTier::Trace;
  if (q <= 0.15) {
    tier = ReadingTier::Large;
  } else if (q <= 0.35) {
    tier = ReadingTier::Medium;
  } else if (q <= 0.65) {
    tier = ReadingTier::Small;
  } else {
    tier = ReadingTier::Trace;
  }
  setTier(out, disc.ore, tier);
  return true;
}

const char* readingName(ReadingTier tier) {
  switch (tier) {
    case ReadingTier::Trace: return "trace";
    case ReadingTier::Small: return "small";
    case ReadingTier::Medium: return "medium";
    case ReadingTier::Large: return "large";
    default: return "none";
  }
}

bool prospectAt(const WorldAdapter& world, const D3& n, double depth, double searchRadiusMeters, DensityResult& density,
                NodeReadings& node) {
  if (!std::isfinite(searchRadiusMeters) || searchRadiusMeters < MinNodeSearchRadius ||
      searchRadiusMeters > MaxNodeSearchRadius) {
    return false;
  }
  NodeReadings readings;
  if (!nodeSearch(world, n, depth, searchRadiusMeters, readings)) return false;
  density = densitySearch(world, n);
  node = readings;
  return true;
}

std::string densityText(const DensityResult& density) {
  auto percent = [](double v) {
    if (!std::isfinite(v)) return 0;
    return static_cast<int>(std::lround(std::clamp(v, 0.0, 1.0) * 100.0));
  };
  char out[96];
  snprintf(out, sizeof out, "Cu %d%% Sn %d%% Fe %d%%", percent(density.copper), percent(density.tin),
           percent(density.iron));
  return std::string(out);
}

std::string nodeText(const NodeReadings& readings) {
  char out[96];
  snprintf(out, sizeof out, "Cu %s Sn %s Fe %s", readingName(readings.copper), readingName(readings.tin),
           readingName(readings.iron));
  return std::string(out);
}

}  // namespace sandbox
