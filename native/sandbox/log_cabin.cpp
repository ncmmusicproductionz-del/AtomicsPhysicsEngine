#include "log_cabin.h"

#include <algorithm>
#include <cmath>

namespace sandbox::log_cabin {
namespace {

constexpr double Pi = 3.14159265358979323846;

struct Interval {
  double a = 0.0, b = 0.0;  // wall-axis coordinates in metres
};

double positive(double v, double fallback) { return std::isfinite(v) && v > 0.0 ? v : fallback; }

// Solid intervals of one wall line after openings are removed.
std::vector<Interval> wallIntervals(const CabinSpec& s, int course, bool alongX, int wallSide) {
  const double halfSpan = 0.5 * (alongX ? s.widthM : s.depthM);
  const double overhang = std::max(0.0, s.cornerOverhangM);
  const double start = -halfSpan - overhang, end = halfSpan + overhang;
  std::vector<Interval> out;
  std::vector<Interval> gaps;
  const double rise = courseRiseFor(s);
  const double centerY = s.logRadiusM + static_cast<double>(course) * rise;
  const double r = s.logRadiusM;
  // Door: front wall (alongX, wallSide 0), centred on x = 0, from the ground to doorHeight.
  if (s.hasDoor && alongX && wallSide == 0 && centerY - r < s.doorHeightM) {
    gaps.push_back({ -0.5 * s.doorWidthM, 0.5 * s.doorWidthM });
  }
  // Window: right wall (alongZ, wallSide 0), centred on z = 0, between sill and sill + height.
  if (s.hasWindow && !alongX && wallSide == 0 && centerY + r > s.windowSillHeightM &&
      centerY - r < s.windowSillHeightM + s.windowHeightM) {
    gaps.push_back({ -0.5 * s.windowWidthM, 0.5 * s.windowWidthM });
  }
  std::sort(gaps.begin(), gaps.end(), [](const Interval& l, const Interval& r2) { return l.a < r2.a; });
  double cursor = start;
  for (const Interval& gap : gaps) {
    const double ga = std::clamp(gap.a, start, end), gb = std::clamp(gap.b, start, end);
    if (gb <= ga) continue;
    if (ga - cursor >= s.minSegmentLengthM) out.push_back({ cursor, ga });
    cursor = std::max(cursor, gb);
  }
  if (end - cursor >= s.minSegmentLengthM) out.push_back({ cursor, end });
  if (out.empty() && gaps.empty()) out.push_back({ start, end });
  return out;
}

}  // namespace

CabinSpecError validateCabinSpec(const CabinSpec& s) {
  auto fail = [](const char* why) { return CabinSpecError{ false, why }; };
  if (!(std::isfinite(s.widthM) && std::isfinite(s.depthM) && std::isfinite(s.wallHeightM) &&
        std::isfinite(s.logRadiusM) && std::isfinite(s.cornerOverhangM) && std::isfinite(s.saddleNotchDepthM)))
    return fail("cabin dimensions must be finite");
  if (s.widthM < 1.2 || s.depthM < 1.2 || s.wallHeightM < s.logRadiusM * 2.0) return fail("cabin is too small");
  if (s.widthM > 12.0 || s.depthM > 12.0 || s.wallHeightM > 8.0) return fail("cabin is too large");
  if (s.logRadiusM < 0.05 || s.logRadiusM > 0.35) return fail("log radius out of range");
  if (s.cornerOverhangM < 0.0 || s.cornerOverhangM > 1.5) return fail("corner overhang out of range");
  if (s.saddleNotchDepthM < 0.0 || s.saddleNotchDepthM >= 1.4 * s.logRadiusM) return fail("saddle notch too deep");
  if (s.minSegmentLengthM < 0.1 || s.minSegmentLengthM > 2.0) return fail("minimum segment length out of range");
  if (s.hasDoor) {
    if (s.doorWidthM < 0.5 || s.doorWidthM > s.widthM - 0.5 || s.doorHeightM < 1.2 || s.doorHeightM > s.wallHeightM)
      return fail("door does not fit the front wall");
  }
  if (s.hasWindow && (s.windowWidthM < 0.3 || s.windowWidthM > s.depthM - 0.5 || s.windowHeightM < 0.3 ||
                      s.windowSillHeightM < 0.2 || s.windowSillHeightM + s.windowHeightM > s.wallHeightM))
    return fail("window does not fit the right wall");
  return { true, "" };
}

double courseRiseFor(const CabinSpec& s) {
  const double d = 2.0 * s.logRadiusM - s.saddleNotchDepthM;
  return std::max(0.10, d);
}

CabinPlan generateCabinPlan(const CabinSpec& spec) {
  CabinPlan plan;
  plan.spec = spec;
  if (!validateCabinSpec(spec).ok) return plan;
  plan.courseRiseM = courseRiseFor(spec);
  const int courses = std::max(1, static_cast<int>(std::floor((spec.wallHeightM - spec.logRadiusM) / plan.courseRiseM)) + 1);
  plan.courses = courses;
  const double r = spec.logRadiusM;
  for (int c = 0; c < courses; c++) {
    const bool alongX = (c % 2 == 0);
    const double y = r + static_cast<double>(c) * plan.courseRiseM;
    for (int side = 0; side < 2; side++) {
      const std::vector<Interval> pieces = wallIntervals(spec, c, alongX, side);
      for (const Interval& seg : pieces) {
        const double length = seg.b - seg.a;
        if (length < spec.minSegmentLengthM) continue;
        LogPlacement p;
        p.course = c;
        p.alongX = alongX;
        p.wallSide = side;
        p.lengthM = length;
        p.radiusM = r;
        p.courseRiseM = plan.courseRiseM;
        p.yawRad = alongX ? 0.0 : Pi * 0.5;
        const double mid = 0.5 * (seg.a + seg.b);
        if (alongX) {
          p.center = { mid, y, (side == 0 ? 0.5 : -0.5) * spec.depthM };
        } else {
          p.center = { (side == 0 ? 0.5 : -0.5) * spec.widthM, y, mid };
        }
        plan.slots.push_back(p);
        plan.totalLogLengthM += length;
      }
    }
  }
  plan.wallHeightM = courses > 0 ? r + static_cast<double>(courses - 1) * plan.courseRiseM + r : 0.0;
  return plan;
}

CabinBuilder::CabinBuilder(const CabinSpec& spec) : plan_(generateCabinPlan(spec)) {
  placed_.assign(plan_.slots.size(), false);
}

bool CabinBuilder::isPlaced(int slotIndex) const {
  return slotIndex >= 0 && slotIndex < static_cast<int>(placed_.size()) && placed_[slotIndex];
}

int CabinBuilder::supportCount(int slotIndex) const {
  if (slotIndex < 0 || slotIndex >= plan_.slotCount()) return 0;
  const LogPlacement& p = plan_.slots[static_cast<std::size_t>(slotIndex)];
  if (p.course == 0) return 2;  // foundation / ground supports the first course
  int count = 0;
  for (int i = 0; i < plan_.slotCount(); i++) {
    if (!placed_[static_cast<std::size_t>(i)]) continue;
    const LogPlacement& q = plan_.slots[static_cast<std::size_t>(i)];
    if (q.course != p.course - 1 || q.alongX == p.alongX) continue;
    // Perpendicular horizontal logs cross where q's axis meets p's wall line.
    const double distAlongP = p.alongX ? std::fabs(q.center.x - p.center.x) : std::fabs(q.center.z - p.center.z);
    const double distAlongQ = p.alongX ? std::fabs(p.center.z - q.center.z) : std::fabs(p.center.x - q.center.x);
    const double halfP = 0.5 * p.lengthM - p.radiusM * 0.15;
    const double halfQ = 0.5 * q.lengthM - q.radiusM * 0.15;
    if (distAlongP <= halfP + 1e-6 && distAlongQ <= halfQ + 1e-6) count++;
  }
  return count;
}

bool CabinBuilder::overlapsPlaced(int slotIndex) const {
  if (slotIndex < 0 || slotIndex >= plan_.slotCount()) return true;
  const LogPlacement& p = plan_.slots[static_cast<std::size_t>(slotIndex)];
  for (int i = 0; i < plan_.slotCount(); i++) {
    if (i == slotIndex || !placed_[static_cast<std::size_t>(i)]) continue;
    const LogPlacement& q = plan_.slots[static_cast<std::size_t>(i)];
    if (q.course != p.course || q.alongX != p.alongX) continue;
    if (p.alongX) {
      if (std::fabs(q.center.z - p.center.z) > p.radiusM + q.radiusM + 0.01) continue;
      const double reach = 0.5 * (p.lengthM + q.lengthM) + p.radiusM + q.radiusM;
      if (std::fabs(q.center.x - p.center.x) < reach) return true;
    } else {
      if (std::fabs(q.center.x - p.center.x) > p.radiusM + q.radiusM + 0.01) continue;
      const double reach = 0.5 * (p.lengthM + q.lengthM) + p.radiusM + q.radiusM;
      if (std::fabs(q.center.z - p.center.z) < reach) return true;
    }
  }
  return false;
}

bool CabinBuilder::canPlace(int slotIndex, const char** reason) const {
  auto no = [&](const char* why) {
    if (reason) *reason = why;
    return false;
  };
  if (!plan_.valid()) return no("invalid cabin plan");
  if (slotIndex < 0 || slotIndex >= plan_.slotCount()) return no("slot out of range");
  if (placed_[static_cast<std::size_t>(slotIndex)]) return no("log already placed");
  if (overlapsPlaced(slotIndex)) return no("log overlaps another log");
  const LogPlacement& p = plan_.slots[static_cast<std::size_t>(slotIndex)];
  if (p.course > 0) {
    const int supports = supportCount(slotIndex);
    if (supports <= 0) return no("unsupported: needs crossed logs in the course below");
    const double wallSpan = p.alongX ? plan_.spec.widthM : plan_.spec.depthM;
    if (p.lengthM >= 0.5 * wallSpan && supports < 2) return no("long wall log needs two corner supports");
  }
  if (reason) *reason = "";
  return true;
}

bool CabinBuilder::place(int slotIndex, const char** reason) {
  if (!canPlace(slotIndex, reason)) return false;
  placed_[static_cast<std::size_t>(slotIndex)] = true;
  placedCount_++;
  usedLengthM_ += plan_.slots[static_cast<std::size_t>(slotIndex)].lengthM;
  if (reason) *reason = "";
  return true;
}

int CabinBuilder::nextSlot() const {
  for (int i = 0; i < plan_.slotCount(); i++) {
    if (placed_[static_cast<std::size_t>(i)]) continue;
    const char* why = nullptr;
    if (canPlace(i, &why)) return i;
  }
  return -1;
}

bool CabinBuilder::placeNext(const char** reason) {
  const int idx = nextSlot();
  if (idx < 0) {
    if (reason) *reason = complete() ? "cabin is complete" : "no supported log slot remains";
    return false;
  }
  return place(idx, reason);
}

int CabinBuilder::snapSlot(const LogPlacement& desired, double maxSnapM) const {
  if (!std::isfinite(maxSnapM) || maxSnapM <= 0.0) return -1;
  int best = -1;
  double bestD = maxSnapM;
  for (int i = 0; i < plan_.slotCount(); i++) {
    if (placed_[static_cast<std::size_t>(i)]) continue;
    const char* why = nullptr;
    if (!canPlace(i, &why)) continue;
    const LogPlacement& p = plan_.slots[static_cast<std::size_t>(i)];
    if (p.course != desired.course || p.alongX != desired.alongX) continue;
    const double dx = p.center.x - desired.center.x, dy = p.center.y - desired.center.y,
                 dz = p.center.z - desired.center.z;
    const double d = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (d < bestD) {
      bestD = d;
      best = i;
    }
  }
  return best;
}

bool CabinBuilder::placeAt(const LogPlacement& desired, double maxSnapM, const char** reason) {
  const int idx = snapSlot(desired, maxSnapM);
  if (idx < 0) {
    if (reason) *reason = "no supported slot near the cursor";
    return false;
  }
  return place(idx, reason);
}

}  // namespace sandbox::log_cabin
