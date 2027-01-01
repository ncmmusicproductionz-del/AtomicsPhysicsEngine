// The boundary between the headless sandbox and the planet world.
// All positions are metric and double precision. Nothing here uses chunks or integer cell coordinates.
// The planet radius is always read from the world (radius()), never hardcoded here: the body (0 planet, 1 moon)
// selects it, and every distance, planet point and lookup key uses that value.
#pragma once

#include <cstdint>
#include <string>

namespace sandbox {

// Headless home-planet radius for world creation (metres); the future start-menu slider uses the same engine setter.
double homePlanetRadius();
void setHomePlanetRadius(double meters);
std::string homePlanetSaveName();

// A point in planet space: unit direction from the globe middle and height over the sea (metres).
struct PlanetAnchor {
  double nx = 0, ny = 0, nz = 0;
  double height = 0;
};

// A flat chart that touches the globe (the same idea as planet::Chart in native/beach/planet.h).
struct ChartFrame {
  uint64_t id = 0;
  double N[3] = {}, X[3] = {}, Z[3] = {};
};

// A position on the local chart: x and z in metres on the tangent chart, y in metres over the sea.
struct LocalPoint {
  uint64_t chartId = 0;
  int body = 0;
  double x = 0, z = 0, y = 0;
};

// The interface the sandbox uses to ask about the round world.
// AnalyticAdapter uses the real planet formulas from native/beach/planet.h in PR 1. A live engine adapter comes later.
// Note: AnalyticAdapter changes the planet:: globals in planet.h, so it is not thread-safe.
class WorldAdapter {
 public:
  virtual ~WorldAdapter() = default;

  virtual int body() const = 0;                  // 0 planet, 1 moon
  virtual double radius() const = 0;             // metres
  // 0 means the legacy default planet seed; a nonzero seed selects a catalog planet.
  virtual uint64_t planetSeed() const { return 0; }
  virtual ChartFrame chartOf(const PlanetAnchor& a) const = 0;
  virtual PlanetAnchor anchorAt(const ChartFrame& chart, double x, double z, double height) const = 0;
  virtual LocalPoint toLocal(const PlanetAnchor& a) const = 0;
  virtual void axesAt(const PlanetAnchor& a, double cx[3], double cz[3]) const = 0;  // level axes, unit length
  virtual double groundHeight(const PlanetAnchor& a) const = 0;                       // untouched ground over the sea
  // Local surface gravity in m/s^2 toward the planet middle. Default implementations keep old test adapters valid;
  // AnalyticAdapter reads the active body's planet pull.
  virtual double surfaceGravityMps2(const PlanetAnchor&) const { return 9.80665; }
  virtual void planetPoint(const PlanetAnchor& a, double& x, double& y, double& z) const = 0;  // from globe middle
  virtual double distanceMeters(const PlanetAnchor& a, const PlanetAnchor& b) const = 0;       // along the surface
};

// Uses the engine's double-precision ground and chart formulas. It does not touch the window, GPU or files.
// The radius comes from planet::R for the chosen body; no radius is written into this adapter.
class AnalyticAdapter final : public WorldAdapter {
 public:
  explicit AnalyticAdapter(int body = 0);
  int body() const override;
  double radius() const override;
  uint64_t planetSeed() const override;
  ChartFrame chartOf(const PlanetAnchor& a) const override;
  PlanetAnchor anchorAt(const ChartFrame& chart, double x, double z, double height) const override;
  LocalPoint toLocal(const PlanetAnchor& a) const override;
  void axesAt(const PlanetAnchor& a, double cx[3], double cz[3]) const override;
  double groundHeight(const PlanetAnchor& a) const override;
  double surfaceGravityMps2(const PlanetAnchor& a) const override;
  void planetPoint(const PlanetAnchor& a, double& x, double& y, double& z) const override;
  double distanceMeters(const PlanetAnchor& a, const PlanetAnchor& b) const override;

 private:
  void use() const;
  int body_ = 0;
};

// Switch the active procedural planet to a catalog specification. This changes the terrain seed and home radius.
void activatePlanet(uint64_t planetSeed, double radius, double surfaceGravity);
uint64_t activePlanetSeed();

}  // namespace sandbox
