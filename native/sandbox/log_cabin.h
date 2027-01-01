// Log cabin building mechanic: horizontal log courses stacked with saddle notches at the corners.
//
// Even courses run east-west (X axis), odd courses run north-south (Z axis). Each course rests on the
// crossed logs of the course below. The plan cuts door and window openings out of the wall courses, and
// the builder accepts a log only when it matches an unfilled slot, sits on real corner/support crossings
// and does not overlap another log. Everything is headless and deterministic.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace sandbox::log_cabin {

struct Point {
  double x = 0.0, y = 0.0, z = 0.0;  // cabin-local metres: +x east, +y up, +z south/front
};

struct CabinSpec {
  double widthM = 3.6;         // outer wall centreline span along X
  double depthM = 3.0;         // outer wall centreline span along Z
  double wallHeightM = 2.5;    // target top of wall logs
  double logRadiusM = 0.14;
  double cornerOverhangM = 0.30;  // log ends past each corner
  double saddleNotchDepthM = 0.05;  // vertical nesting of crossed corner logs
  double minSegmentLengthM = 0.45;  // shortest wall piece left beside an opening
  bool hasDoor = true;
  double doorWidthM = 0.90;
  double doorHeightM = 2.00;
  bool hasWindow = true;
  double windowWidthM = 0.80;
  double windowHeightM = 0.80;
  double windowSillHeightM = 1.00;
};

struct LogPlacement {
  int course = 0;                  // 0 at the foundation, increasing upward
  bool alongX = true;              // true: wall along X; false: wall along Z
  int wallSide = 0;                // alongX: 0 = front (z=+depth/2), 1 = back; alongZ: 0 = right (+x), 1 = left
  double lengthM = 0.0;
  double radiusM = 0.0;
  Point center{};                  // midpoint of the log axis
  double yawRad = 0.0;             // 0 along +X, pi/2 along +Z
  double courseRiseM = 0.0;        // vertical pitch between courses
};

struct CabinPlan {
  CabinSpec spec;
  std::vector<LogPlacement> slots;
  int courses = 0;
  double courseRiseM = 0.0;
  double wallHeightM = 0.0;
  double totalLogLengthM = 0.0;

  bool valid() const { return !slots.empty(); }
  int slotCount() const { return static_cast<int>(slots.size()); }
};

struct CabinSpecError {
  bool ok = true;
  const char* reason = "";
};

CabinSpecError validateCabinSpec(const CabinSpec& spec);
double courseRiseFor(const CabinSpec& spec);
CabinPlan generateCabinPlan(const CabinSpec& spec);

// Stateful stacking mechanic. Logs are placed one at a time into the planned slots; support and overlap
// rules reject floating, wrongly oriented or duplicate logs.
class CabinBuilder {
 public:
  explicit CabinBuilder(const CabinSpec& spec);

  const CabinSpec& spec() const { return plan_.spec; }
  const CabinPlan& plan() const { return plan_; }
  int placedCount() const { return placedCount_; }
  int remaining() const { return plan_.slotCount() - placedCount_; }
  bool complete() const { return plan_.valid() && placedCount_ == plan_.slotCount(); }
  bool isPlaced(int slotIndex) const;
  const std::vector<bool>& placedMask() const { return placed_; }
  double usedLogLengthM() const { return usedLengthM_; }

  // Checks a planned slot: valid index, not already placed, supported by the course below, no overlap.
  bool canPlace(int slotIndex, const char** reason = nullptr) const;
  bool place(int slotIndex, const char** reason = nullptr);

  // Places the first unplaced slot in course order (bottom course first, front/right before back/left).
  int nextSlot() const;
  bool placeNext(const char** reason = nullptr);

  // Free cursor placement: finds the nearest unfilled valid slot to a desired log placement and places it.
  int snapSlot(const LogPlacement& desired, double maxSnapM = 1.5) const;
  bool placeAt(const LogPlacement& desired, double maxSnapM = 1.5, const char** reason = nullptr);

  // Number of course-below logs crossed by the given slot's axis (used by the support rule and HUD).
  int supportCount(int slotIndex) const;

 private:
  bool overlapsPlaced(int slotIndex) const;

  CabinPlan plan_;
  std::vector<bool> placed_;
  int placedCount_ = 0;
  double usedLengthM_ = 0.0;
};

}  // namespace sandbox::log_cabin
