// Space flight speed curve and response. Close to a body the speed keeps the old gentle growth
// (0.8 m/s for each metre of clearance, at least 100 m/s). Farther out it rises faster with no
// upper cap, so a trip between worlds stays short even at real astronomical distances. The last
// term levels out to a bounded slope, which the quicker braking in spaceMove can follow without
// overshooting the surface of the next body.
// No namespace and no standard headers: the engine includes .inc files inside its own namespace.
#ifndef ATOMICS_SPACE_FLIGHT_H
#define ATOMICS_SPACE_FLIGHT_H

inline double spaceFlightSpeedMps(double clearanceM, double multiplier = 1.0) {
  const double c = clearanceM > 50.0 ? clearanceM : 50.0;
  const double local = 0.8 * c + 2.0 * c * c / (c + 400000.0);
  return (local > 100.0 ? local : 100.0) * multiplier;
}

// Accelerating uses the old gentle response; braking (speed above the target for this clearance)
// is quicker and scales with the wheel/Shift multiplier so the falling target is followed smoothly.
inline double spaceFlightResponseRate(double currentSpeedMps, double targetSpeedMps, double multiplier = 1.0) {
  if (currentSpeedMps <= targetSpeedMps) return 3.5;
  const double boosted = 14.0 * multiplier;
  return boosted > 3.5 ? boosted : 3.5;
}
#endif
