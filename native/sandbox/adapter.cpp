#include "adapter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

// Reuse the engine's double-precision planet formulas. planet.h is not self-contained, so the standard headers above come
// first. planet.h is read here only; nothing in native/beach is changed.
#include "../engine/planet.h"
#include "../engine/road.h"

namespace sandbox {
namespace {

planet::D3 dirOf(const PlanetAnchor& a) {
  const double l = std::sqrt(a.nx * a.nx + a.ny * a.ny + a.nz * a.nz);
  return { a.nx / l, a.ny / l, a.nz / l };
}

planet::Chart chartFrom(const ChartFrame& f) {
  planet::Chart c;
  c.id = f.id;
  c.N = { f.N[0], f.N[1], f.N[2] };
  c.X = { f.X[0], f.X[1], f.X[2] };
  c.Z = { f.Z[0], f.Z[1], f.Z[2] };
  return c;
}

void put(double to[3], planet::D3 v) {
  to[0] = v.x;
  to[1] = v.y;
  to[2] = v.z;
}

}  // namespace

double homePlanetRadius() { return planet::worldRadius; }

void setHomePlanetRadius(double meters) { planet::setWorldRadius(meters); }

std::string homePlanetSaveName() {
  const std::wstring wide = planet::saveFile();
  return std::string(wide.begin(), wide.end());
}

AnalyticAdapter::AnalyticAdapter(int body) : body_(body) {}

void AnalyticAdapter::use() const {
  if (planet::body != body_) planet::toBody(body_);
}

int AnalyticAdapter::body() const { return body_; }

double AnalyticAdapter::radius() const {
  use();
  return planet::R;
}

uint64_t AnalyticAdapter::planetSeed() const { return planet::worldSeed; }

void activatePlanet(uint64_t planetSeed, double radius, double surfaceGravity) {
  planet::setWorldSeed(planetSeed);
  if (std::isfinite(radius) && radius > 0.0) planet::setWorldRadius(radius);
  if (std::isfinite(surfaceGravity) && surfaceGravity > 0.0) planet::RB[0] = radius;
}

uint64_t activePlanetSeed() { return planet::worldSeed; }

ChartFrame AnalyticAdapter::chartOf(const PlanetAnchor& a) const {
  use();
  const planet::Chart c = planet::Chart::of(dirOf(a));
  ChartFrame f;
  f.id = c.id;
  put(f.N, c.N);
  put(f.X, c.X);
  put(f.Z, c.Z);
  return f;
}

PlanetAnchor AnalyticAdapter::anchorAt(const ChartFrame& chart, double x, double z, double height) const {
  use();
  const planet::Chart c = chartFrom(chart);
  const planet::D3 n = c.dir(x, z);
  return PlanetAnchor{ n.x, n.y, n.z, height };
}

LocalPoint AnalyticAdapter::toLocal(const PlanetAnchor& a) const {
  use();
  const planet::D3 n = dirOf(a);
  const planet::Chart c = planet::Chart::of(n);
  double x = 0, z = 0;
  c.at(n, x, z);
  return LocalPoint{ c.id, body_, x, z, a.height };
}

void AnalyticAdapter::axesAt(const PlanetAnchor& a, double cx[3], double cz[3]) const {
  use();
  const planet::D3 n = dirOf(a);
  const planet::Chart c = planet::Chart::of(n);
  planet::D3 x, z;
  c.axes(n, x, z);
  put(cx, x);
  put(cz, z);
}

double AnalyticAdapter::groundHeight(const PlanetAnchor& a) const {
  use();
  const planet::D3 n = dirOf(a);
  return road::height(n, planet::height(n));
}

double AnalyticAdapter::surfaceGravityMps2(const PlanetAnchor&) const {
  use();
  return 9.80665 * planet::pullOf(body_);
}

void AnalyticAdapter::planetPoint(const PlanetAnchor& a, double& x, double& y, double& z) const {
  use();
  const planet::D3 n = dirOf(a);
  const double d = planet::R + a.height;
  x = n.x * d;
  y = n.y * d;
  z = n.z * d;
}

double AnalyticAdapter::distanceMeters(const PlanetAnchor& a, const PlanetAnchor& b) const {
  use();
  const planet::D3 u = dirOf(a), v = dirOf(b);
  const double dx = u.x - v.x, dy = u.y - v.y, dz = u.z - v.z;
  const double chord = std::sqrt(dx * dx + dy * dy + dz * dz);
  return 2.0 * planet::R * std::asin(std::clamp(chord * 0.5, 0.0, 1.0));
}

}  // namespace sandbox
