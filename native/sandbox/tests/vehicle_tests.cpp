// Headless checks for the vehicle core: planet-anchored state, surface queries, suspension, tyres, drivetrain,
// controls and sleeping. No engine, GPU, window or file access. Exit code 0 means all checks passed.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "adapter.h"
#include "edit_store.h"
#include "material.h"
#include "vehicle.h"
#include "cave_crawl.h"
#include "clay_forming.h"
#include "global_wind.h"
#include "log_cabin.h"
#include "weather_events.h"
#include "wood_raft.h"
#include "../engine/road.h"
#ifdef near
#undef near
#endif

namespace {

int checks = 0;
int failures = 0;

void check(bool ok, const char* what) {
  checks++;
  if (!ok) {
    failures++;
    std::printf("FAIL: %s\n", what);
  }
}

bool near(double a, double b, double eps = 1e-6) { return std::fabs(a - b) <= eps; }

namespace vh = sandbox::vehicle;

sandbox::PlanetAnchor makeAnchor(double x, double y, double z, double height = 0.0) {
  const double l = std::sqrt(x * x + y * y + z * z);
  return sandbox::PlanetAnchor{ x / l, y / l, z / l, height };
}

sandbox::PlanetAnchor toSandbox(const sandbox::PlanetAnchor& a) {
  return sandbox::PlanetAnchor{ a.nx, a.ny, a.nz, a.height };
}

vh::Vec3 anchorUp(const sandbox::PlanetAnchor& a) { return vh::normalized(vh::Vec3{ a.nx, a.ny, a.nz }); }

// Spherical ground with a constant material across the whole planet. The hit distance follows the real curved
// heightfield, so radial gravity, ray geometry and settlement are exercised without a full world adapter.
class SphereQuery final : public vh::VehicleSurfaceQuery {
 public:
  explicit SphereQuery(double radius = 600000.0, double ground = 0.0, double mu = 0.9, double sink = 0.0,
                       double rolling = 0.02, double normalTiltRad = 0.0)
      : radius_(radius), ground_(ground), mu_(mu), sink_(sink), rolling_(rolling), normalTiltRad_(normalTiltRad) {}

  double planetRadius() const override { return radius_; }

  bool castRay(const sandbox::PlanetAnchor& origin, const vh::Vec3& directionPlanet, double maxDistance,
               vh::SurfaceHit& hit) const override {
    hit = vh::SurfaceHit{};
    const vh::Vec3 d = vh::normalized(directionPlanet);
    const vh::Vec3 p0 = anchorUp(origin) * (radius_ + origin.height);
    const double b = vh::dot(p0, d);
    const double target = radius_ + ground_;
    const double c = vh::dot(p0, p0) - target * target;
    const double disc = b * b - c;
    if (disc < 0.0) return false;
    const double t = -b - std::sqrt(disc);
    if (!(t >= 0.0) || t > maxDistance || !std::isfinite(t)) return false;
    const vh::Vec3 p = p0 + d * t;
    const double r = vh::lengthOf(p);
    if (!(r > 1e-9)) return false;
    hit.hit = true;
    hit.distance = t;
    hit.height = ground_;
    hit.normal = p / r;
    if (normalTiltRad_ != 0.0) {
      const double ct = std::cos(normalTiltRad_), st = std::sin(normalTiltRad_);
      const vh::Vec3 radial = p / r;
      hit.normal = vh::normalized(vh::Vec3{ radial.x, radial.y * ct - radial.z * st, radial.y * st + radial.z * ct });
    }
    hit.friction = mu_;
    hit.sink = sink_;
    hit.rollingResistance = rolling_;
    hit.material = sandbox::Material::StoneShard;
    return true;
  }

 private:
  double radius_, ground_, mu_, sink_, rolling_, normalTiltRad_;
};

struct LaneCircle {
  double radius = 600000.0;
};

vh::LanePose circleLanePose(double sMeters, void* userData) {
  const LaneCircle& lane = *static_cast<const LaneCircle*>(userData);
  const double theta = sMeters / lane.radius;
  vh::LanePose pose;
  pose.pointPlanetM = { lane.radius * std::sin(theta), 0.0, lane.radius * std::cos(theta) };
  pose.tangentPlanet = { std::cos(theta), 0.0, -std::sin(theta) };
  pose.upPlanet = { std::sin(theta), 0.0, std::cos(theta) };
  return pose;
}

double staticHeightAboveGround(const vh::VehicleSpec& spec, double gravity) {
  const size_t n = spec.wheels.size();
  const double comp = spec.chassis.massKg * gravity / (double(n) * spec.wheels[0].springK);
  const double hardpointAboveCom = spec.wheels[0].hardpointLocal.z - spec.chassis.comLocal.z;
  return spec.wheels[0].restLen - comp - hardpointAboveCom;
}

vh::Vehicle placedCar(const vh::VehicleSpec& spec, const sandbox::PlanetAnchor& anchor, const vh::Quat& q,
                      double gravity, uint64_t id = 0, int body = 0) {
  vh::Vehicle v(spec);
  sandbox::PlanetAnchor a = makeAnchor(anchor.nx, anchor.ny, anchor.nz, anchor.height);
  v.reset(a, q, id, body);
  return v;
}

void testSurfaceProperties() {
  using sandbox::Material;
  const vh::SurfaceProperties dryStone = vh::surfacePropertiesFor(Material::StoneShard);
  const vh::SurfaceProperties drySand = vh::surfacePropertiesFor(Material::Sand);
  check(drySand.sink > dryStone.sink + 0.4, "sand sinks much more than stone");
  check(drySand.rollingResistance > dryStone.rollingResistance, "sand has higher rolling resistance than stone");
  check(dryStone.friction > drySand.friction, "stone has more dry grip than sand");

  vh::SurfaceConditions wet;
  wet.wetness = 1.0;
  const vh::SurfaceProperties wetStone = vh::surfacePropertiesFor(Material::StoneShard, wet);
  check(wetStone.friction < dryStone.friction * 0.85, "wet rock drops peak grip");

  vh::SurfaceConditions ice;
  ice.ice = 1.0;
  const vh::SurfaceProperties iceStone = vh::surfacePropertiesFor(Material::StoneShard, ice);
  check(iceStone.friction < wetStone.friction * 0.7, "ice drops grip sharply below wet rock");

  vh::SurfaceConditions snow;
  snow.snow = 1.0;
  const vh::SurfaceProperties snowStone = vh::surfacePropertiesFor(Material::StoneShard, snow);
  check(snowStone.friction < dryStone.friction * 0.7 && snowStone.sink > 0.1, "snow cuts grip and adds sink");
}

void testGravityQueriesAndPlanetAnchors() {
  sandbox::AnalyticAdapter planet(0);
  sandbox::AnalyticAdapter moon(1);
  const sandbox::PlanetAnchor probe = makeAnchor(0.3, 0.7, 0.64, 0.0);
  const double gp = vh::gravityAt(planet, probe);
  const double gm = vh::gravityAt(moon, probe);
  check(near(gp, 9.80665, 0.01), "the home planet has standard gravity");
  check(near(gm, 1.62, 0.05), "the moon has about 1.62 m/s^2 gravity");

  vh::WorldSurfaceQuery pq(planet);
  vh::WorldSurfaceQuery mq(moon);
  check(near(pq.planetRadius(), planet.radius(), 1e-9), "world surface query reports the planet radius");
  check(near(mq.planetRadius(), moon.radius(), 1e-9), "world surface query reports the moon radius");
  check(mq.planetRadius() < pq.planetRadius(), "the moon is smaller than the home planet");
}

void testOrientationAndTangentFrame() {
  const vh::Vec3 up = vh::normalized(vh::Vec3{ 0.3, 0.7, 0.64 });
  vh::Vec3 hint{ 1, 0, 0 };
  hint = vh::normalized(hint - up * vh::dot(hint, up));
  const vh::Quat q = vh::orientationFromUpForward(up, hint);
  const vh::Vec3 rotUp = vh::rotate(q, vh::Vec3{ 0, 0, 1 });
  const vh::Vec3 rotFwd = vh::rotate(q, vh::Vec3{ 1, 0, 0 });
  check(vh::dot(rotUp, up) > 1.0 - 1e-9, "orientation maps body up to the planet radial");
  check(vh::dot(rotFwd, hint) > 1.0 - 1e-9, "orientation maps body forward to the tangent heading");
  const sandbox::PlanetAnchor a{ up.x, up.y, up.z, 2.0 };
  const vh::TangentFrame frame = vh::tangentFrame(a, q);
  check(vh::dot(frame.up, up) > 1.0 - 1e-9, "tangent frame up is the radial");
  check(near(vh::dot(frame.forward, frame.right), 0.0, 1e-9) && near(vh::dot(frame.forward, frame.up), 0.0, 1e-9),
        "tangent frame axes are square");
  check(vh::dot(vh::cross(frame.up, frame.forward), frame.right) > 1.0 - 1e-9, "tangent frame is right-handed");
}

void testSixWheelContact() {
  vh::VehicleSpec spec = vh::makePassengerCarSpec();
  // Add two middle wheels: the wall is not hardcoded to four wheels.
  vh::WheelSpec middle = spec.wheels[2];
  middle.hardpointLocal.x = 0.0;
  middle.steerable = false;
  spec.wheels.push_back(middle);
  middle.hardpointLocal.y = 0.8;
  spec.wheels.push_back(middle);
  spec.drivetrain.driveSplit.assign(6, 0.0);
  spec.drivetrain.brakeTorque.assign(6, 1000.0);
  spec.drivetrain.handbrakeTorque.assign(6, 0.0);
  spec.drivetrain.driveSplit[2] = 1.0 / 3.0;
  spec.drivetrain.driveSplit[3] = 1.0 / 3.0;
  spec.drivetrain.driveSplit[4] = 1.0 / 3.0;
  const double g = 9.80665;
  SphereQuery surface;
  const sandbox::PlanetAnchor anchor{ 0, 0, 1, staticHeightAboveGround(spec, g) };
  vh::Vehicle v(spec);
  v.reset(anchor, vh::orientationFromUpForward({ 0, 0, 1 }, { 1, 0, 0 }));
  vh::VehicleControlInput in;
  in.brake = 1.0;
  v.substep(in, surface, g, 1.0 / 120.0);
  check(v.contacts().size() == 6, "all six wheel contact slots exist");
  double sumN = 0.0;
  bool allGrounded = v.contacts().size() == 6;
  for (const vh::WheelContact& c : v.contacts()) {
    if (!c.grounded) allGrounded = false;
    sumN += c.normalForce;
  }
  check(allGrounded, "all six wheels are grounded on flat ground");
  check(near(sumN, spec.chassis.massKg * g, 2.0), "six-wheel spring loads support the chassis weight");
}

void testSuspensionDampingAndAntiRoll() {
  const vh::VehicleSpec spec = vh::makePassengerCarSpec();
  const double g = 9.80665;
  SphereQuery surface;
  const vh::Quat level = vh::orientationFromUpForward({ 0, 0, 1 }, { 1, 0, 0 });
  const sandbox::PlanetAnchor rest{ 0, 0, 1, staticHeightAboveGround(spec, g) };

  // Start from rest, initialise the compression history, then move down: bump damping adds force.
  vh::Vehicle bump = placedCar(spec, rest, level, g);
  vh::VehicleControlInput held;
  held.brake = 1.0;
  bump.substep(held, surface, g, 1.0 / 120.0);
  bump.setVelocityLocal({ 0, 0, -0.5 });
  bump.substep(held, surface, g, 1.0 / 120.0);
  bump.substep(held, surface, g, 1.0 / 120.0);
  bool bumpSigns = true, bumpDamp = true;
  for (const vh::WheelContact& c : bump.contacts()) {
    if (!(c.compressionSpeed > 0.05)) bumpSigns = false;
    if (!(c.normalForce > spec.wheels[0].springK * c.compression)) bumpDamp = false;
  }
  check(bumpSigns && bumpDamp, "compression speed adds bump damping force above the spring force");
  check(spec.wheels[0].damperRebound > spec.wheels[0].damperBump, "rebound damping is stiffer than bump damping");

  // Move up from rest: rebound damping subtracts force and the contact stays compressed enough to hold.
  vh::Vehicle rebound = placedCar(spec, rest, level, g);
  rebound.substep(held, surface, g, 1.0 / 120.0);
  rebound.setVelocityLocal({ 0, 0, 0.5 });
  rebound.substep(held, surface, g, 1.0 / 120.0);
  rebound.substep(held, surface, g, 1.0 / 120.0);
  bool reboundSigns = true, reboundDamp = true;
  for (const vh::WheelContact& c : rebound.contacts()) {
    if (!(c.compressionSpeed < -0.05)) reboundSigns = false;
    if (!(c.normalForce < spec.wheels[0].springK * c.compression)) reboundDamp = false;
  }
  check(reboundSigns && reboundDamp, "extension speed subtracts rebound damping force from the spring force");

  // Rolled chassis: the compressed left side pushes up more. An anti-roll bar adds a restoring roll torque.
  const vh::Quat rolled = vh::multiply(vh::quatFromAxisAngle({ 1, 0, 0 }, 0.08), level);
  auto rolledSubstep = [&](double arb) {
    vh::VehicleSpec s = spec;
    s.chassis.antiRollK = arb;
    vh::Vehicle v = placedCar(s, rest, rolled, g);
    v.substep(held, surface, g, 1.0 / 120.0);
    return v;
  };
  const vh::Vehicle noBar = rolledSubstep(0.0);
  const vh::Vehicle withBar = rolledSubstep(25000.0);
  check(withBar.contacts()[0].compression > withBar.contacts()[1].compression,
        "the rolled left wheel compresses more than the right wheel");
  const double diffNoBar = noBar.contacts()[0].normalForce - noBar.contacts()[1].normalForce;
  const double diffWithBar = withBar.contacts()[0].normalForce - withBar.contacts()[1].normalForce;
  check(diffWithBar > diffNoBar + 10.0, "anti-roll transfer raises the load on the compressed side");
  check(withBar.lastForces().torqueLocal.x < noBar.lastForces().torqueLocal.x - 10.0,
        "anti-roll adds a restoring roll torque toward the unloaded side");
}

void testVehicleCoreFixes() {
  const vh::VehicleSpec spec = vh::makePassengerCarSpec();
  const double g = 9.80665, dt = 1.0 / 120.0;
  const vh::Quat level = vh::orientationFromUpForward({ 0, 0, 1 }, { 1, 0, 0 });
  const sandbox::PlanetAnchor rest{ 0, 0, 1, staticHeightAboveGround(spec, g) };
  vh::VehicleControlInput held;
  held.brake = 1.0;

  // Anti-roll transfer cannot make a wheel normal load negative.
  {
    vh::VehicleSpec s = spec;
    s.chassis.antiRollK = 1.0e8;
    const vh::Quat rolled = vh::multiply(vh::quatFromAxisAngle({ 1, 0, 0 }, 0.08), level);
    vh::Vehicle v = placedCar(s, rest, rolled, g);
    v.substep(held, SphereQuery(), g, dt);
    bool finiteNonNegative = true;
    for (const vh::WheelContact& c : v.contacts()) {
      if (!std::isfinite(c.normalForce) || c.normalForce < 0.0) finiteNonNegative = false;
    }
    check(finiteNonNegative && v.contacts()[1].normalForce < 1e-6,
          "clamped anti-roll transfer keeps wheel normal loads non-negative");
  }

  // Suspension normal force scales by max(0, dot(chassisUp, hitNormal)).
  {
    const double tilt = 60.0 * 3.14159265358979323846 / 180.0;
    SphereQuery flat(600000.0, 0.0, 0.9, 0.0, 0.02, 0.0);
    SphereQuery tilted(600000.0, 0.0, 0.9, 0.0, 0.02, tilt);
    vh::Vehicle onFlat = placedCar(spec, rest, level, g);
    vh::Vehicle onTilt = placedCar(spec, rest, level, g);
    onFlat.substep(held, flat, g, dt);
    onTilt.substep(held, tilted, g, dt);
    check(near(onTilt.contacts()[0].normalForce, onFlat.contacts()[0].normalForce * std::cos(tilt), 1.0) &&
              onTilt.contacts()[0].normalForce < onFlat.contacts()[0].normalForce * 0.6,
          "suspension normal force scales by the chassis-up and hit-normal support cosine");
  }

  // Low-speed tyre relaxation keeps first-step lateral slip force small instead of jumping to full grip.
  {
    vh::Vehicle v = placedCar(spec, rest, level, g);
    v.setVelocityLocal({ 0.0, 1.0, 0.0 });
    vh::VehicleControlInput in;
    in.throttle = 0.2;
    v.substep(in, SphereQuery(600000.0, 0.0, 0.95), g, dt);
    bool relaxed = true;
    for (const vh::WheelContact& c : v.contacts()) {
      if (!c.grounded || !(c.lateralForce < 0.0) || !std::isfinite(c.lateralForce)) relaxed = false;
      if (std::fabs(c.lateralForce) > 0.25 * 0.95 * c.normalForce) relaxed = false;
    }
    check(relaxed, "low-speed tyre relaxation eases lateral force toward steady grip");
  }

  // Static friction holds a sliding vehicle below 1.5 m/s, but not above it.
  {
    SphereQuery grip(600000.0, 0.0, 0.95);
    vh::Vehicle slow = placedCar(spec, rest, level, g);
    slow.setVelocityLocal({ 1.0, 0.0, 0.0 });
    vh::VehicleControlInput coast;
    for (int i = 0; i < 120; i++) slow.substep(coast, grip, g, dt);
    check(std::fabs(slow.state().velocityLocal.x) < 0.02,
          "static friction hold stops sub-1.5 m/s creep");
    vh::Vehicle faster = placedCar(spec, rest, level, g);
    faster.setVelocityLocal({ 2.0, 0.0, 0.0 });
    faster.substep(coast, grip, g, dt);
    check(faster.state().velocityLocal.x > 1.5, "speeds above 1.5 m/s are not held by static friction");
  }
}

void testKinematicAlongLane() {
  const vh::VehicleSpec spec = vh::makePassengerCarSpec();
  const double R = 600000.0;
  SphereQuery surface(R);
  vh::Vehicle v(spec);
  v.reset(makeAnchor(0, 0, 1, 0.0), vh::orientationFromUpForward({ 0, 0, 1 }, { 1, 0, 0 }), 9, 3);
  LaneCircle lane{ R };
  double s = 0.0;
  const double newS = vh::stepKinematicAlongLane(v, surface, s, 12.0, 0.5, &circleLanePose, &lane);
  const double theta = 6.0 / R;
  const vh::Vec3 up{ std::sin(theta), 0.0, std::cos(theta) };
  const vh::Vec3 forward{ std::cos(theta), 0.0, -std::sin(theta) };
  check(near(newS, 6.0, 1e-12) && near(s, 6.0, 1e-12) && near(v.state().velocityLocal.x, 12.0, 1e-12),
        "stepKinematicAlongLane advances arc length and body velocity");
  check(near(v.state().anchor.nx, up.x, 1e-9) && near(v.state().anchor.nz, up.z, 1e-9) &&
            near(v.state().anchor.height, 0.0, 1e-6),
        "stepKinematicAlongLane places the double planet anchor on the lane");
  check(vh::dot(vh::rotate(v.state().orientation, { 0, 0, 1 }), up) > 1.0 - 1e-9 &&
            vh::dot(vh::rotate(v.state().orientation, { 1, 0, 0 }), forward) > 1.0 - 1e-9,
        "stepKinematicAlongLane aligns the vehicle up and forward with the lane");
  const double before = s;
  vh::stepKinematicAlongLane(v, surface, s, 12.0, 0.0, &circleLanePose, &lane);
  check(s == before, "stepKinematicAlongLane ignores an invalid time step");
}

void testRoadTier1LaneFollower() {
  road::RoadNetwork net;
  net.chart = planet::Chart::of({ 0, 0, 1 });
  net.body = 0;
  const int n0 = net.addNode({ 0, 0 });
  const int n1 = net.addNode({ 60, 0 });
  const int seg = net.addSegment(n0, n1, { 20, 35 }, { 40, -35 }, 3.5, 0.2, 1.5, 0);
  (void)net.build();
  road::LaneGraph graph;
  bool built = graph.build(net, 0.5, true);
  int edge = -1;
  for (int i = 0; i < int(graph.edges.size()); i++)
    if (graph.edges[size_t(i)].seg == seg && graph.edges[size_t(i)].forward) { edge = i; break; }
  road::LanePath path;
  built = built && edge >= 0 && path.build(net, graph, edge, 1, 0);
  road::Tier1LaneFollower follower;
  const bool bound = built && follower.bind(net, path, 2.0, 9.0, 77, 0);
  bool advanced = false;
  if (bound) {
    const double startS = follower.s;
    const double startX = follower.car.state().anchor.nx;
    const double startZ = follower.car.state().anchor.nz;
    for (int i = 0; i < 24; i++) (void)follower.step(0.25);
    advanced = follower.s > startS + 40.0 &&
               (std::fabs(follower.car.state().anchor.nx - startX) > 1e-5 ||
                std::fabs(follower.car.state().anchor.nz - startZ) > 1e-5);
  }
  bool onSurface = bound;
  if (bound) {
    const sandbox::PlanetAnchor& a = follower.car.state().anchor;
    const planet::D3 dir = planet::unit({ a.nx, a.ny, a.nz });
    double lx = 0, lz = 0;
    net.chart.at(dir, lx, lz);
    const double surfaceH = net.finalLocal(lx, lz, true);
    onSurface = std::isfinite(a.height) && near(a.height, surfaceH, 1e-4) &&
                near(std::sqrt(a.nx * a.nx + a.ny * a.ny + a.nz * a.nz), 1.0, 1e-9);
  }
  check(bound && advanced && onSurface,
        "Tier 1 road lane follower advances along a curved lane and keeps its anchor on the road surface");

  road::TrafficWorld world;
  const bool worldBuilt = world.build(net, 0.5, true);
  world.setCamera(600.0, 0.0);
  const int id = worldBuilt && edge >= 0
                     ? world.spawn(edge, -1, road::trafficProfile(road::kVehicleCar, 1), 2.0, 9.0)
                     : -1;
  bool rail = false, railAdvanced = false, railSurface = false;
  if (id >= 0) {
    const road::TrafficAgent* a = world.findAgent(id);
    rail = a != nullptr && a->tier == road::kTierRail;
    const double startS = a ? a->s : 0.0;
    for (int i = 0; i < 60 && a != nullptr; i++) {
      world.step(0.05);
      a = world.findAgent(id);
      if (!a || !a->active) break;
    }
    if (a) {
      rail = rail && a->tier == road::kTierRail && a->railFollower.active && a->railBoundEdge == a->edge;
      railAdvanced = a->railFollower.s > startS + 20.0 && a->s > startS + 20.0;
      const sandbox::PlanetAnchor& an = a->railFollower.car.state().anchor;
      const planet::D3 dir = planet::unit({ an.nx, an.ny, an.nz });
      double lx = 0, lz = 0;
      net.chart.at(dir, lx, lz);
      railSurface = near(an.height, net.finalLocal(lx, lz, true), 1e-4) &&
                    near(std::sqrt(an.nx * an.nx + an.ny * an.ny + an.nz * an.nz), 1.0, 1e-9);
    }
  }
  check(rail && railAdvanced && railSurface,
        "Tier 1 rail traffic advances with stepKinematicAlongLane and stays on the lane surface");
}

void testSteeringRateAckermannAndSpeedSensitivity() {
  const vh::VehicleSpec spec = vh::makePassengerCarSpec();
  const double g = 9.80665, dt = 1.0 / 120.0;
  SphereQuery surface;
  const vh::Quat level = vh::orientationFromUpForward({ 0, 0, 1 }, { 1, 0, 0 });
  const sandbox::PlanetAnchor rest{ 0, 0, 1, staticHeightAboveGround(spec, g) };
  vh::Vehicle v = placedCar(spec, rest, level, g);
  vh::VehicleControlInput in;
  in.brake = 1.0;
  in.steer = 1.0;
  v.substep(in, surface, g, dt);
  check(v.steerAngle() > 0.0 && v.steerAngle() <= spec.chassis.steerRate * dt + 1e-9,
        "steering angle is rate limited on the first step");
  for (int i = 0; i < 9; i++) v.substep(in, surface, g, dt);
  const double midAngle = v.steerAngle();
  check(midAngle > 0.15 && midAngle < spec.chassis.maxSteerAngle, "steering angle rises toward its target at the rate limit");
  check(v.wheelSteerAngles().size() == 4 && v.wheelSteerAngles()[0] > v.wheelSteerAngles()[1] &&
            v.wheelSteerAngles()[1] > 0.0,
        "Ackermann makes the inner left wheel turn sharper than the outer right wheel");
  check(near(v.wheelSteerAngles()[2], 0.0, 1e-12) && near(v.wheelSteerAngles()[3], 0.0, 1e-12),
        "non-steered rear wheels keep zero steering angle");
  for (int i = 0; i < 30; i++) v.substep(in, surface, g, dt);
  const double lowSpeedAngle = v.steerAngle();
  check(near(lowSpeedAngle, spec.chassis.maxSteerAngle, 1e-9), "holding steer at rest reaches full low-speed lock");

  // Release: steering returns toward the centre at the return rate.
  vh::VehicleControlInput release;
  release.brake = 1.0;
  v.substep(release, surface, g, dt);
  check(v.steerAngle() < lowSpeedAngle && v.steerAngle() >= 0.0, "releasing steer moves the angle back toward centre");

  // Same raw input at highway speed: maximum angle is scaled down by speed.
  vh::Vehicle fast = placedCar(spec, rest, level, g);
  fast.setVelocityLocal({ 30, 0, 0 });
  vh::VehicleControlInput fastIn;
  fastIn.steer = 1.0;
  for (int i = 0; i < 60; i++) fast.substep(fastIn, surface, g, dt);
  check(fast.steerAngle() > 0.0 && fast.steerAngle() < lowSpeedAngle * 0.25,
        "speed-sensitive steering scales the maximum angle down at highway speed");
}

void testGripRollingResistanceAndBrakeClamp() {
  const vh::VehicleSpec spec = vh::makePassengerCarSpec();
  const double g = 9.80665, dt = 1.0 / 120.0;
  SphereQuery highGrip(600000.0, 0.0, 0.95);
  SphereQuery lowGrip(600000.0, 0.0, 0.20);
  const vh::Quat level = vh::orientationFromUpForward({ 0, 0, 1 }, { 1, 0, 0 });
  const sandbox::PlanetAnchor rest{ 0, 0, 1, staticHeightAboveGround(spec, g) };

  vh::Vehicle sliding = placedCar(spec, rest, level, g);
  sliding.setVelocityLocal({ 10.0, 5.0, 0.0 });
  vh::VehicleControlInput coast;
  sliding.substep(coast, highGrip, g, dt);
  bool circleOk = true, lateralOk = true;
  for (const vh::WheelContact& c : sliding.contacts()) {
    if (!c.grounded) circleOk = false;
    const double f = std::hypot(c.longitudinalForce, c.lateralForce);
    if (f > 0.95 * c.normalForce + 1e-6) circleOk = false;
    if (!(c.lateralForce < 0.0)) lateralOk = false;  // sliding right needs a leftward force
  }
  check(circleOk, "combined tyre force stays inside the friction circle");
  check(lateralOk, "lateral sliding generates an opposing lateral force");

  // High grip accelerates faster than low grip with the same car, engine and controls.
  vh::Vehicle fast = placedCar(spec, rest, level, g);
  vh::Vehicle slow = placedCar(spec, rest, level, g);
  vh::VehicleControlInput launch;
  launch.throttle = 1.0;
  for (int i = 0; i < 240; i++) {
    fast.substep(launch, highGrip, g, dt);
    slow.substep(launch, lowGrip, g, dt);
  }
  check(fast.state().velocityLocal.x > slow.state().velocityLocal.x + 1.0,
        "high-grip ground gives more launch acceleration than low-grip ground");

  // Sand sinks and resists rolling more than stone.
  SphereQuery sand(600000.0, 0.0, 0.55, 0.65, 0.05);
  SphereQuery stone(600000.0, 0.0, 0.90, 0.0, 0.012);
  vh::Vehicle onSand = placedCar(spec, rest, level, g);
  vh::Vehicle onStone = placedCar(spec, rest, level, g);
  onSand.setVelocityLocal({ 8, 0, 0 });
  onStone.setVelocityLocal({ 8, 0, 0 });
  onSand.substep(coast, sand, g, dt);
  onStone.substep(coast, stone, g, dt);
  double sandRoll = 0, stoneRoll = 0;
  for (const vh::WheelContact& c : onSand.contacts()) sandRoll += c.rollingResistance;
  for (const vh::WheelContact& c : onStone.contacts()) stoneRoll += c.rollingResistance;
  check(sandRoll > stoneRoll * 1.5, "sinking sand adds large rolling resistance");

  // Service brakes stop wheel spin and clamp at zero: wheels never rotate backward from braking.
  vh::Vehicle braking = placedCar(spec, rest, level, g);
  braking.setVelocityLocal({ 10, 0, 0 });
  vh::VehicleControlInput brake;
  brake.brake = 1.0;
  for (int i = 0; i < 360; i++) braking.substep(brake, highGrip, g, dt);
  const double speed = std::fabs(braking.state().velocityLocal.x);
  bool noReverseWheel = true;
  for (const vh::WheelContact& c : braking.contacts()) {
    if (c.wheelAngularSpeed < -1e-9) noReverseWheel = false;
  }
  check(speed < 0.3, "service brakes bring the vehicle to rest");
  check(noReverseWheel, "brakes clamp wheel spin at zero instead of spinning wheels backward");
}

void testDrivetrainReverseAndAutomaticHysteresis() {
  const double g = 9.80665, dt = 1.0 / 120.0;
  SphereQuery surface(600000.0, 0.0, 0.95);
  const vh::Quat level = vh::orientationFromUpForward({ 0, 0, 1 }, { 1, 0, 0 });

  {
    const vh::VehicleSpec spec = vh::makePassengerCarSpec();
    const sandbox::PlanetAnchor rest{ 0, 0, 1, staticHeightAboveGround(spec, g) };
    vh::Vehicle reverse = placedCar(spec, rest, level, g);
    vh::VehicleControlInput in;
    in.throttle = 1.0;
    in.gearRequest = -1;
    for (int i = 0; i < 240; i++) reverse.substep(in, surface, g, dt);
    check(reverse.gear() == -1, "explicit reverse gear request engages reverse");
    check(reverse.state().velocityLocal.x < -0.5, "reverse gear drives the vehicle backward");
    check(reverse.engineRpm() >= spec.drivetrain.idleRpm - 1e-6 &&
              reverse.engineRpm() <= spec.drivetrain.redlineRpm + 1e-6,
          "engine RPM stays clamped between idle and redline in reverse");
  }

  {
    vh::VehicleSpec spec = vh::makePassengerCarSpec();
    spec.chassis.massKg = 1000.0;
    spec.chassis.dragCdA = 0.5;
    spec.drivetrain.torqueCurve = { { 800, 180 }, { 2200, 210 }, { 3500, 190 }, { 4000, 170 } };
    spec.drivetrain.idleRpm = 800.0;
    spec.drivetrain.redlineRpm = 4000.0;
    spec.drivetrain.gearRatios = { -3.0, 2.5, 1.5 };
    spec.drivetrain.finalDriveRatio = 3.0;
    spec.drivetrain.upshiftRpm = 2200.0;
    spec.drivetrain.downshiftRpm = 1000.0;
    spec.drivetrain.shiftDelay = 0.5;
    const sandbox::PlanetAnchor rest{ 0, 0, 1, staticHeightAboveGround(spec, g) };
    vh::Vehicle v = placedCar(spec, rest, level, g);
    vh::VehicleControlInput in;
    in.throttle = 1.0;
    double shiftTime = -1.0, downTime = -1.0;
    bool upshifted = false, downshifted = false, rpmOk = true, stayedOffUntilDelay = true;
    const int steps = int(12.0 / dt);
    for (int i = 0; i < steps; i++) {
      v.substep(in, surface, g, dt);
      const double t = double(i + 1) * dt;
      if (v.engineRpm() < spec.drivetrain.idleRpm - 1e-6 || v.engineRpm() > spec.drivetrain.redlineRpm + 1e-6)
        rpmOk = false;
      if (v.gear() >= 2 && !upshifted) {
        upshifted = true;
        shiftTime = t;
        // A short full-throttle burst right after the shift must not shift again before the delay elapses.
        in.throttle = 1.0;
        for (int k = 0; k < 30; k++) {
          v.substep(in, surface, g, dt);
          if (v.gear() != 2) stayedOffUntilDelay = false;
        }
        vh::VehicleControlInput slow;
        slow.brake = 0.6;
        in = slow;
        continue;
      }
      if (upshifted && !downshifted && v.gear() == 1) {
        downshifted = true;
        downTime = t;
        break;
      }
    }
    check(upshifted, "automatic gearbox upshifts under full throttle");
    check(downshifted, "automatic gearbox downshifts when braking slows the car");
    check(rpmOk, "engine RPM stays between idle and redline during automatic shifts");
    check(stayedOffUntilDelay, "shift delay prevents an immediate second shift");
    check(downTime > shiftTime && downTime - shiftTime >= spec.drivetrain.shiftDelay - dt - 0.02,
          "downshift waits for the shift delay after the upshift");
    check(spec.drivetrain.upshiftRpm > spec.drivetrain.downshiftRpm, "upshift threshold sits above downshift threshold");
  }

  // Engine braking/spin under held brakes never sends RPM outside its clamp.
  {
    const vh::VehicleSpec spec = vh::makePassengerCarSpec();
    const sandbox::PlanetAnchor rest{ 0, 0, 1, staticHeightAboveGround(spec, g) };
    vh::Vehicle v = placedCar(spec, rest, level, g);
    vh::VehicleControlInput in;
    in.throttle = 1.0;
    in.brake = 1.0;
    for (int i = 0; i < 240; i++) v.substep(in, surface, g, dt);
    check(v.engineRpm() >= spec.drivetrain.idleRpm - 1e-6 &&
              v.engineRpm() <= spec.drivetrain.redlineRpm + 1e-6,
          "held brakes with full throttle keep engine RPM clamped");
    check(std::fabs(v.state().velocityLocal.x) < 0.1, "brakes hold the car against full throttle");
    bool noReverseWheel = true;
    for (const vh::WheelContact& c : v.contacts()) if (c.wheelAngularSpeed < -1e-9) noReverseWheel = false;
    check(noReverseWheel, "wheel spin stays clamped at zero against brakes and throttle");
  }
}

void testSleepWakeAndStaticRecord() {
  const vh::VehicleSpec spec = vh::makePassengerCarSpec();
  const double g = 9.80665, dt = 1.0 / 120.0;
  SphereQuery surface;
  const vh::Quat level = vh::orientationFromUpForward({ 0, 0, 1 }, { 1, 0, 0 });
  const sandbox::PlanetAnchor rest{ 0, 0, 1, staticHeightAboveGround(spec, g) };
  vh::Vehicle v = placedCar(spec, rest, level, g, 42, 7);
  vh::VehicleControlInput idle;
  for (int i = 0; i < 3; i++) v.step(idle, surface, g, 0.25);
  check(!v.asleep(), "a settled car is still active before the sleep delay");
  for (int i = 0; i < 3; i++) v.step(idle, surface, g, 0.25);
  check(v.asleep(), "a settled parked car sleeps after the sleep delay");
  check(v.parkedRecord().valid && v.parkedRecord().id == 42 && v.parkedRecord().body == 7,
        "sleeping car keeps a static record with its id and body");
  check(near(v.parkedRecord().anchor.nx, v.state().anchor.nx, 1e-12) &&
            near(v.parkedRecord().anchor.height, v.state().anchor.height, 1e-9),
        "static record keeps the full double planet anchor");
  const vh::VehicleForces sleepingForces = v.step(idle, surface, g, 0.25);
  check(sleepingForces.forcePlanet.x == 0 && sleepingForces.forcePlanet.y == 0 &&
            sleepingForces.forcePlanet.z == 0,
        "sleeping car outputs no forces and uses no solver step");
  check(v.asleep() && v.state().velocityLocal.x == 0 && v.state().angularVelocityLocal.x == 0,
        "sleeping car stays asleep and motionless under zero input");

  // A bump wakes it and imparts linear and angular velocity; the static record is invalidated.
  v.bump({ spec.chassis.massKg * 2.0, 0.0, 0.0 }, { 0.0, 0.0, 1.0 });
  check(!v.asleep(), "a bump wakes a sleeping car");
  check(near(v.state().velocityLocal.x, 2.0, 1e-6), "bump impulse changes body-local velocity");
  check(v.state().angularVelocityLocal.y > 0.0, "an offset bump adds angular velocity");
  check(!v.parkedRecord().valid, "waking clears the static record");

  // Control input also wakes a parked car.
  vh::Vehicle w = placedCar(spec, rest, level, g, 43, 2);
  for (int i = 0; i < 6; i++) w.step(idle, surface, g, 0.25);
  check(w.asleep(), "second parked car sleeps");
  vh::VehicleControlInput drive;
  drive.throttle = 0.4;
  for (int i = 0; i < 2; i++) w.step(drive, surface, g, 0.25);
  check(!w.asleep(), "control input wakes a sleeping car");
  check(w.state().velocityLocal.x > 0.05, "woken car accelerates from control input");
  check(!w.parkedRecord().valid, "woken car no longer has a static record");
}

void testCurvedPlanetDriveAndMoonGravity() {
  const vh::VehicleSpec spec = vh::makePassengerCarSpec();
  const double dt = 1.0 / 120.0;
  const double R = 600000.0;
  SphereQuery surface(R);
  // Start far from the +Y pole. Forward is a tangent direction, not global +Y.
  const sandbox::PlanetAnchor rest = makeAnchor(0.3, 0.7, 0.64, 0.0);
  vh::Vec3 up = anchorUp(rest);
  vh::Vec3 forward = vh::normalized(vh::Vec3{ -0.7, 0.3, 0.0 } - up * vh::dot(vh::Vec3{ -0.7, 0.3, 0.0 }, up));
  const vh::Quat q = vh::orientationFromUpForward(up, forward);
  const sandbox::PlanetAnchor start{ up.x, up.y, up.z, staticHeightAboveGround(spec, 9.80665) };
  vh::Vehicle v = placedCar(spec, start, q, 9.80665);
  vh::VehicleControlInput in;
  in.throttle = 1.0;
  for (int i = 0; i < 240; i++) v.substep(in, surface, 9.80665, dt);
  check(v.state().velocityLocal.x > 2.0, "the car accelerates in body forward on a curved planet");
  const vh::Vec3 newUp = anchorUp(v.state().anchor);
  check(vh::dot(newUp, up) < 1.0 - 1e-13, "driving moves the anchor to a new radial direction");
  check(std::fabs(v.state().anchor.height - start.height) < 0.4, "the car stays close to the ground while driving");
  check(vh::dot(vh::rotate(v.state().orientation, { 0, 0, 1 }), newUp) > 0.98,
        "the chassis stays aligned with the local radial up while driving");
  // Gravity points along -n: after a free-fall step the body-local up velocity is negative and height drops.
  vh::Vehicle planetFall = placedCar(spec, sandbox::PlanetAnchor{ up.x, up.y, up.z, 8.0 }, q, 9.80665);
  vh::Vehicle moonFall = placedCar(spec, sandbox::PlanetAnchor{ up.x, up.y, up.z, 8.0 }, q, 9.80665);
  vh::VehicleControlInput none;
  for (int i = 0; i < 60; i++) {
    planetFall.substep(none, surface, 9.80665, dt);
    moonFall.substep(none, surface, 1.62, dt);
  }
  check(planetFall.state().velocityLocal.z < -2.0 && planetFall.state().anchor.height < 7.9,
        "planet gravity pulls the chassis toward -n");
  check(moonFall.state().velocityLocal.z < 0.0 && moonFall.state().velocityLocal.z > planetFall.state().velocityLocal.z,
        "moon gravity pulls less than planet gravity on the same chassis");
  check(moonFall.state().anchor.height > planetFall.state().anchor.height,
        "the same chassis falls slower on the moon");
}

void testWorldSurfaceQueryAndTunnels() {
  sandbox::AnalyticAdapter world(0);
  const sandbox::PlanetAnchor flat = makeAnchor(0.2, 0.9, 0.3, 0.0);
  sandbox::PlanetAnchor ground{ flat.nx, flat.ny, flat.nz, world.groundHeight(toSandbox(flat)) };
  vh::WorldSurfaceQuery q(world);
  check(near(q.planetRadius(), world.radius(), 1e-9), "WorldSurfaceQuery exposes the adapter radius");
  sandbox::PlanetAnchor above = ground;
  above.height += 2.0;
  vh::SurfaceHit hit;
  const bool ok = q.castRay(above, -anchorUp(above), 10.0, hit);
  check(ok && hit.hit, "WorldSurfaceQuery hits the live heightfield");
  if (ok) {
    check(near(hit.distance, 2.0, 0.25), "heightfield hit distance is about the height above ground");
    check(near(hit.height, ground.height, 0.25), "heightfield hit reports the ground height over sea");
    check(hit.friction > 0.0 && hit.friction <= 2.0 && hit.sink >= 0.0 && hit.sink <= 1.0,
          "heightfield hit reports material friction and sink");
    vh::SurfaceHit wetHit;
    q.conditions.wetness = 1.0;
    q.castRay(above, -anchorUp(above), 10.0, wetHit);
    check(wetHit.hit && wetHit.friction < hit.friction, "wetness lowers the queried surface friction");
    q.conditions = vh::SurfaceConditions{};
  }

  // A tunnel floor below untouched ground: the heightfield is above it, but a ray from inside the bore hits the floor.
  std::vector<sandbox::ExcavationRecord> nodes;
  sandbox::ExcavationRecord node;
  node.id = 5;
  node.body = 0;
  node.nx = flat.nx; node.ny = flat.ny; node.nz = flat.nz;
  node.radius = 3.0;
  node.height = ground.height - 8.0;
  node.kind = static_cast<uint8_t>(sandbox::ExcavationKind::Tunnel);
  nodes.push_back(node);
  const double floor = node.height - node.radius;
  sandbox::PlanetAnchor inBore{ flat.nx, flat.ny, flat.nz, floor + 1.5 };
  vh::WorldSurfaceQuery tq(world, nullptr, &nodes);
  vh::SurfaceHit thit;
  const bool tok = tq.castRay(inBore, -anchorUp(inBore), 8.0, thit);
  check(tok && thit.hit, "WorldSurfaceQuery hits a tunnel floor from inside the bore");
  if (tok) {
    check(near(thit.height, floor, 0.05), "tunnel floor hit reports the tunnel floor height");
    check(near(thit.distance, 1.5, 0.05), "tunnel floor hit distance matches the height above the floor");
    check(vh::dot(thit.normal, anchorUp(inBore)) > 0.99, "tunnel floor normal points outward along the radial");
    check(thit.friction > 0.0 && thit.material != sandbox::Material::None, "tunnel floor carries rock friction and material");
  }
}

double vesselAnchorHeightForHullOrigin(const vh::VesselSpec& spec, double waterHeight, double hullOriginHeight) {
  return waterHeight + hullOriginHeight + spec.hull.comLocal.z;
}

vh::Vessel placedVessel(const vh::VesselSpec& spec, double hullOriginHeight, const vh::Quat& q,
                        double waterHeight = 0.0) {
  vh::Vessel v(spec);
  v.reset({ 0, 0, 1, vesselAnchorHeightForHullOrigin(spec, waterHeight, hullOriginHeight) }, q, 1, 0);
  return v;
}

void testWaterQueriesAndHullBuoyancy() {
  const double R = 600000.0, g = 9.80665;
  vh::FlatWaterQuery flat(R, 0.0, g);
  const sandbox::PlanetAnchor probe = makeAnchor(0.3, 0.7, 0.64, 0.0);
  vh::WaterSample sample;
  check(flat.sampleWater(probe, 0.0, sample) && near(sample.height, 0.0) &&
            near(vh::dot(sample.normalPlanet, anchorUp(probe)), 1.0, 1e-9) &&
            vh::lengthOf(sample.velocityPlanet) < 1e-12,
        "flat water query returns a level surface with zero velocity");
  check(near(flat.localGravityMps2(probe), g, 1e-9), "flat water query exposes local gravity");
  vh::WaveWaterQuery wave(R, 0.0, 0.4, 24.0, 4.0, g);
  vh::WaterSample w0, w1;
  const bool w0ok = wave.sampleWater(probe, 0.0, w0);
  const bool w1ok = wave.sampleWater(probe, 1.0, w1);
  check(w0ok && w1ok && std::fabs(w0.height - w1.height) > 0.1 && near(vh::lengthOf(w0.normalPlanet), 1.0, 1e-9) &&
            vh::lengthOf(w0.velocityPlanet) > 1e-6,
        "wave query changes height over time and returns a normal and orbital velocity");

  const vh::VehicleSpec base = vh::makePassengerCarSpec();
  (void)base;
  const vh::VesselSpec boatSpec = vh::makeBoatSpec();
  const vh::Quat level = vh::orientationFromUpForward({ 0, 0, 1 }, { 1, 0, 0 });
  vh::Vessel deep = placedVessel(boatSpec, -0.5, level);
  deep.substep({}, flat, g, 1.0 / 120.0);
  check(deep.lastForces().buoyancyForceN > boatSpec.hull.massKg * g,
        "a deeply submerged boat gets more buoyancy than its weight");
  check(deep.lastForces().submergedAreaM2 > 0.0 && deep.lastForces().submergedFraction > 0.0 &&
            deep.lastForces().submergedFraction <= 1.0,
        "submerged hull triangles report wetted area and fraction");
  check(std::isfinite(deep.lastForces().forcePlanet.z) && deep.lastForces().forceLocal.z > 0.0,
        "buoyancy pushes along local planet up");

  vh::VesselSpec freshSpec = boatSpec;
  freshSpec.hull.waterDensityKgM3 = 1000.0;
  vh::Vessel fresh = placedVessel(freshSpec, -0.5, level);
  vh::Vessel salt = placedVessel(boatSpec, -0.5, level);
  fresh.substep({}, flat, g, 1.0 / 120.0);
  salt.substep({}, flat, g, 1.0 / 120.0);
  check(salt.lastForces().buoyancyForceN > fresh.lastForces().buoyancyForceN * 1.02,
        "salt water gives about 2.5 percent more buoyancy than fresh water");

  const vh::Quat rolled = vh::multiply(vh::quatFromAxisAngle({ 1, 0, 0 }, 0.10), level);
  vh::Vessel heeled = placedVessel(boatSpec, -0.35, rolled);
  heeled.substep({}, flat, g, 1.0 / 120.0);
  check(heeled.lastForces().torqueLocal.x < -1.0, "a heeled boat gets a restoring roll torque from shifted buoyancy");
  check(std::fabs(heeled.lastForces().rightingArmM) > 1e-4, "the buoyancy centre produces a righting arm");
}

void testWorldWaterQueryUsesRealSea() {
  sandbox::AnalyticAdapter world(0);
  vh::WorldWaterQuery water(world, 1.0, 0.0);
  const double R = world.radius();
  check(near(water.planetRadius(), R, 1e-9), "WorldWaterQuery exposes the world radius");

  sandbox::PlanetAnchor ocean{}, land{};
  bool foundOcean = false, foundLand = false;
  for (int iy = -12; iy <= 12 && (!foundOcean || !foundLand); iy++) {
    for (int ix = -12; ix <= 12 && (!foundOcean || !foundLand); ix++) {
      const double y = iy / 12.0 * 0.85, a = ix / 12.0 * 3.14159265358979323846;
      const double r = std::sqrt(std::max(0.0, 1.0 - y * y));
      const sandbox::PlanetAnchor d = makeAnchor(r * std::cos(a), y, r * std::sin(a), 0.0);
      const double ground = world.groundHeight(d);
      if (!foundOcean && ground < -12.0) { ocean = d; foundOcean = true; }
      if (!foundLand && ground > 10.0) { land = d; foundLand = true; }
    }
  }
  check(foundOcean && foundLand, "the analytic planet has deep sea and high land to test against");
  if (foundOcean) {
    vh::WaterSample s0, s1, flat;
    const bool ok0 = water.sampleWater(ocean, 0.0, s0);
    const bool ok1 = water.sampleWater(ocean, 1.0, s1);
    check(ok0 && ok1 && s0.valid, "WorldWaterQuery returns water over low ground");
    check(s0.height > -1.0 && s0.height < 1.0, "world sea height stays near sea level over deep ocean");
    check(std::fabs(s0.height - s1.height) > 1e-4, "world waves change height with time");
    check(near(vh::lengthOf(s0.normalPlanet), 1.0, 1e-9), "world wave normal is a unit vector");
    check(vh::lengthOf(s0.velocityPlanet) > 1e-6, "world waves return a water particle velocity");
    check(vh::dot(s0.normalPlanet, anchorUp(ocean)) < 0.9999999, "wave slope tilts the world water normal");
    const double g = water.localGravityMps2(ocean);
    check(near(g, world.surfaceGravityMps2(ocean), 1e-9), "WorldWaterQuery exposes world local gravity");
    water.waveHeightFactor = 0.0;
    const bool flatOk = water.sampleWater(ocean, 0.0, flat);
    check(flatOk && near(flat.height, 0.0, 1e-12) && near(vh::dot(flat.normalPlanet, anchorUp(ocean)), 1.0, 1e-9) &&
              vh::lengthOf(flat.velocityPlanet) < 1e-12,
          "zero wave height gives a level sea that still follows world gravity and coast");
    water.waveHeightFactor = 1.0;
  }
  if (foundLand) {
    vh::WaterSample dry;
    check(!water.sampleWater(land, 0.0, dry) && !dry.valid, "WorldWaterQuery returns no water on high land");
  }

  if (foundOcean) {
    const vh::VesselSpec boatSpec = vh::makeBoatSpec();
    const vh::Vec3 up = anchorUp(ocean);
    const vh::Vec3 hint = vh::Vec3{ 0, 1, 0 } - up * up.y;
    const vh::Vec3 forward = vh::normalized(vh::lengthOf(hint) > 1e-6 ? hint : vh::Vec3{ 1, 0, 0 });
    const vh::Quat q = vh::orientationFromUpForward(up, forward);
    vh::WaterSample s;
    water.sampleWater(ocean, 0.0, s);
    vh::Vessel boat(boatSpec);
    boat.reset({ up.x, up.y, up.z, s.height - 0.5 + boatSpec.hull.comLocal.z }, q, 1, 0);
    const vh::VesselForces f = boat.substep({}, water, 1.0 / 120.0);
    check(f.buoyancyForceN > boatSpec.hull.massKg * water.localGravityMps2(ocean),
          "a boat in world water gets buoyancy from the real sea");
  }
}

void testVesselDemoSpawnsAndDrives() {
  sandbox::AnalyticAdapter world(0);
  vh::WorldWaterQuery water(world, 1.0, 0.0);
  sandbox::PlanetAnchor ocean{};
  bool foundOcean = false;
  for (int iy = -12; iy <= 12 && !foundOcean; iy++) {
    for (int ix = -12; ix <= 12 && !foundOcean; ix++) {
      const double y = iy / 12.0 * 0.85, a = ix / 12.0 * 3.14159265358979323846;
      const double r = std::sqrt(std::max(0.0, 1.0 - y * y));
      const sandbox::PlanetAnchor d = makeAnchor(r * std::cos(a), y, r * std::sin(a), 0.0);
      if (world.groundHeight(d) < -12.0) { ocean = d; foundOcean = true; }
    }
  }
  check(foundOcean, "the vessel demo test has open sea");
  if (!foundOcean) return;

  vh::VesselDemo demo;
  check(demo.spawnNear(world, water, ocean), "the vessel demo finds water and spawns all three vessels");
  check(demo.fleet().liveSlotCount() == 3 && demo.fleet().parkedCount() == 0,
        "the demo registers three live fleet vessels");
  check(demo.spec(0).type == vh::VesselType::Boat && demo.spec(1).type == vh::VesselType::Kayak &&
            demo.spec(2).type == vh::VesselType::JetSki,
        "the demo has one boat, one kayak and one jet ski");
  check(demo.vessel(0).spec().type == vh::VesselType::Boat &&
            demo.vessel(1).spec().type == vh::VesselType::Kayak &&
            demo.vessel(2).spec().type == vh::VesselType::JetSki,
        "the demo vessels use their own hull specs");
  check(demo.activeIndex() == 0, "the boat is the first active demo vessel");
  demo.select(2);
  check(demo.activeIndex() == 2 && demo.activeVessel().spec().type == vh::VesselType::JetSki,
        "selecting the jet ski makes it the active demo vessel");

  vh::VesselControlInput control;
  control.throttle = 1.0;
  control.steer = 0.6;
  control.strokeActive = true;
  for (int i = 0; i < 120; i++) demo.step(control, water, 1.0 / 120.0);
  check(vh::lengthOf(demo.vessel(2).state().velocityLocal) > 0.5,
        "the demo throttle drives the active vessel on world water");
  check(std::fabs(demo.vessel(0).state().velocityLocal.x) < 0.5,
        "idle demo vessels do not take the active throttle");
}

void testWindAndStormRaiseWaves() {
  sandbox::AnalyticAdapter world(0);
  vh::WorldWaterQuery water(world, 1.0, 0.0);
  sandbox::PlanetAnchor ocean{};
  bool foundOcean = false;
  for (int iy = -12; iy <= 12 && !foundOcean; iy++) {
    for (int ix = -12; ix <= 12 && !foundOcean; ix++) {
      const double y = iy / 12.0 * 0.85, a = ix / 12.0 * 3.14159265358979323846;
      const double r = std::sqrt(std::max(0.0, 1.0 - y * y));
      const sandbox::PlanetAnchor d = makeAnchor(r * std::cos(a), y, r * std::sin(a), 0.0);
      if (world.groundHeight(d) < -12.0) { ocean = d; foundOcean = true; }
    }
  }
  check(foundOcean, "the wave test has open sea");
  if (!foundOcean) return;
  auto range = [&](const vh::WorldWaterQuery& q) {
    double lo = 1e9, hi = -1e9;
    for (int i = 0; i < 360; i++) {
      vh::WaterSample s;
      if (q.sampleWater(ocean, 30.0 + i * 0.05, s) && s.valid) { lo = std::min(lo, s.height); hi = std::max(hi, s.height); }
    }
    return hi - lo;
  };
  water.setWindMps(0.0);
  const double calm = range(water);
  water.setWindMps(18.0);
  const double windy = range(water);
  check(windy > calm * 1.5, "increasing wind raises the wave height range");
  water.setWindMps(0.0);
  const vh::Vec3 eye = vh::normalized(vh::Vec3{ ocean.nx, ocean.ny, ocean.nz });
  water.setStorm(eye, 80.0, 2.2);
  const double storm = range(water);
  check(storm > calm * 2.0, "a nearby hurricane raises the local wave height");
  water.setStorm(-eye, 200.0, 2.2);
  const double farStorm = range(water);
  check(storm > farStorm * 1.3, "storm waves fade with distance from the eye");
  water.clearStorm();
  check(near(range(water), calm, 1e-6), "clearing the storm restores the calm sea");
}

void testHullPartialSubmersionAndSlamming() {
  const double g = 9.80665, dt = 1.0 / 120.0;
  vh::FlatWaterQuery flat;
  const vh::Quat level = vh::orientationFromUpForward({ 0, 0, 1 }, { 1, 0, 0 });
  const vh::VesselSpec spec = vh::makeBoatSpec();
  vh::Vessel shallow = placedVessel(spec, 0.10, level);
  vh::Vessel deep = placedVessel(spec, -0.30, level);
  shallow.substep({}, flat, g, dt);
  deep.substep({}, flat, g, dt);
  check(shallow.lastForces().submergedAreaM2 > 0.0 && shallow.lastForces().submergedFraction > 0.0 &&
            shallow.lastForces().submergedFraction < 1.0,
        "a partially submerged hull clips triangles against the water surface");
  check(deep.lastForces().submergedAreaM2 > shallow.lastForces().submergedAreaM2,
        "deeper immersion increases the clipped underwater area");

  vh::Vessel splash = placedVessel(spec, 0.45, level);
  splash.setVelocityLocal({ 0, 0, -4.0 });
  double maxSlam = 0.0;
  for (int i = 0; i < 40; i++) maxSlam = std::max(maxSlam, splash.substep({}, flat, g, dt).slammingForceN);
  check(maxSlam > 0.0, "a hull entering the water receives an upward wave-slam force");
}

void testBoatPlaningRudderAndHullSpeed() {
  const double g = 9.80665, dt = 1.0 / 120.0;
  vh::FlatWaterQuery flat;
  const vh::Quat level = vh::orientationFromUpForward({ 0, 0, 1 }, { 1, 0, 0 });
  const vh::VesselSpec boat = vh::makeBoatSpec();
  vh::Vessel planing = placedVessel(boat, 0.0, level);
  planing.setVelocityLocal({ 8, 0, 0 });
  const vh::VesselForces planingForces = planing.substep({}, flat, g, dt);
  check(planingForces.planingLiftN > 0.0, "angled bottom faces make upward planing lift at speed");
  const vh::VesselSpec displacement = vh::makeDisplacementBoatSpec();
  vh::Vessel heavy = placedVessel(displacement, 0.0, level);
  heavy.setVelocityLocal({ 8, 0, 0 });
  const vh::VesselForces heavyForces = heavy.substep({}, flat, g, dt);
  check(heavyForces.planingLiftN == 0.0, "the displacement preset has no planing lift");

  vh::VesselSpec noWave = boat;
  noWave.hull.waveMakingCdA = 0.0;
  vh::Vessel waveDrag = placedVessel(boat, 0.0, level);
  vh::Vessel noWaveDrag = placedVessel(noWave, 0.0, level);
  waveDrag.setVelocityLocal({ 10, 0, 0 });
  noWaveDrag.setVelocityLocal({ 10, 0, 0 });
  waveDrag.substep({}, flat, g, dt);
  noWaveDrag.substep({}, flat, g, dt);
  check(waveDrag.state().velocityLocal.x < noWaveDrag.state().velocityLocal.x - 1e-4 ||
            waveDrag.lastForces().dragForceN > noWaveDrag.lastForces().dragForceN + 1.0,
        "hull-speed wave-making drag climbs faster than plain drag");

  vh::VehicleControlInput unused;
  (void)unused;
  vh::VesselControlInput poweredIn;
  poweredIn.throttle = 1.0;
  poweredIn.steer = 1.0;
  vh::VesselControlInput coastIn;
  coastIn.steer = 1.0;
  vh::Vessel powered = placedVessel(boat, 0.10, level);
  vh::Vessel coast = placedVessel(boat, 0.10, level);
  powered.setVelocityLocal({ 4, 0, 0 });
  coast.setVelocityLocal({ 4, 0, 0 });
  powered.substep(poweredIn, flat, g, dt);
  coast.substep(coastIn, flat, g, dt);
  check(powered.lastForces().propulsionForceN > 0.0 && powered.state().angularVelocityLocal.z < -1e-5,
        "a boat with left rudder turns left under power");
  check(std::fabs(powered.state().angularVelocityLocal.z) > std::fabs(coast.state().angularVelocityLocal.z) * 1.1,
        "prop wash adds rudder turning force over a coasting boat");
}

void testKayakDirectionalDragPaddleAndStability() {
  const double g = 9.80665, dt = 1.0 / 120.0;
  vh::FlatWaterQuery flat;
  const vh::Quat level = vh::orientationFromUpForward({ 0, 0, 1 }, { 1, 0, 0 });
  const vh::VesselSpec spec = vh::makeKayakSpec();
  vh::Vessel forward = placedVessel(spec, 0.0, level);
  vh::Vessel sideways = placedVessel(spec, 0.0, level);
  forward.setVelocityLocal({ 6, 0, 0 });
  sideways.setVelocityLocal({ 0, 6, 0 });
  forward.substep({}, flat, g, dt);
  sideways.substep({}, flat, g, dt);
  check(std::fabs(forward.state().velocityLocal.x) > std::fabs(sideways.state().velocityLocal.y),
        "low forward drag and high sideways drag keep the kayak tracking straight");

  const vh::Quat smallRoll = vh::multiply(vh::quatFromAxisAngle({ 1, 0, 0 }, 0.08), level);
  const vh::Quat largeRoll = vh::multiply(vh::quatFromAxisAngle({ 1, 0, 0 }, 0.25), level);
  vh::Vessel smallHeel = placedVessel(spec, -0.25, smallRoll);
  vh::Vessel largeHeel = placedVessel(spec, -0.25, largeRoll);
  smallHeel.substep({}, flat, g, dt);
  largeHeel.substep({}, flat, g, dt);
  const vh::VesselForces smallForces = smallHeel.lastForces();
  const vh::VesselForces largeForces = largeHeel.lastForces();
  check(smallForces.torqueLocal.x < 0.0 && largeForces.torqueLocal.x < 0.0,
        "kayak buoyancy gives a restoring roll torque at small and large heel");
  check(std::fabs(largeForces.rightingArmM) >= std::fabs(smallForces.rightingArmM) * 0.95 &&
            std::fabs(largeForces.rightingArmM) > 1e-4,
        "the flared kayak hull tracks a growing righting arm with heel");

  vh::VesselControlInput centered;
  centered.throttle = 1.0;
  centered.strokeActive = true;
  vh::VesselControlInput sweep = centered;
  sweep.steer = 1.0;
  vh::Vessel straight = placedVessel(spec, 0.05, level);
  vh::Vessel turning = placedVessel(spec, 0.05, level);
  for (int i = 0; i < 24; i++) {
    straight.substep(centered, flat, g, dt);
    turning.substep(sweep, flat, g, dt);
  }
  check(straight.lastForces().propulsionForceN > 0.0 && straight.state().velocityLocal.x > 0.05,
        "a centred paddle stroke drives the kayak forward");
  check(std::fabs(straight.state().angularVelocityLocal.z) <
            std::fabs(turning.state().angularVelocityLocal.z) * 0.2,
        "a stroke near the hull drives straight with almost no yaw");
  check(turning.state().velocityLocal.x > 0.05 && turning.state().angularVelocityLocal.z < -0.01,
        "an off-centre sweep stroke turns the kayak sharply");
}

void testJetSkiThrustSteeringAirborneAndLean() {
  const double g = 9.80665, dt = 1.0 / 120.0;
  vh::FlatWaterQuery flat;
  const vh::Quat level = vh::orientationFromUpForward({ 0, 0, 1 }, { 1, 0, 0 });
  const vh::VesselSpec spec = vh::makeJetSkiSpec();
  vh::VesselControlInput full;
  full.throttle = 1.0;
  vh::Vessel rest = placedVessel(spec, 0.10, level);
  rest.substep(full, flat, g, dt);
  check(rest.jetIntakeSubmerged(), "the jet-ski intake is submerged at rest");
  const double thrustAtRest = rest.lastForces().propulsionForceN;
  check(thrustAtRest > 0.0, "the waterjet makes momentum-flux thrust at rest");
  vh::Vessel moving = placedVessel(spec, 0.10, level);
  moving.setVelocityLocal({ 8, 0, 0 });
  moving.substep(full, flat, g, dt);
  check(moving.lastForces().propulsionForceN > 0.0 &&
            moving.lastForces().propulsionForceN < thrustAtRest,
        "jet thrust tapers as forward speed rises");

  vh::VesselControlInput poweredIn;
  poweredIn.throttle = 1.0;
  poweredIn.steer = 1.0;
  vh::VesselControlInput coastIn;
  coastIn.steer = 1.0;
  vh::Vessel powered = placedVessel(spec, 0.10, level);
  vh::Vessel unpowered = placedVessel(spec, 0.10, level);
  powered.setVelocityLocal({ 3, 0, 0 });
  unpowered.setVelocityLocal({ 3, 0, 0 });
  powered.substep(poweredIn, flat, g, dt);
  unpowered.substep(coastIn, flat, g, dt);
  check(powered.lastForces().propulsionForceN > 0.0 && powered.state().angularVelocityLocal.z < -1e-5,
        "the swivelled jet nozzle turns the craft left under throttle");
  check(unpowered.lastForces().propulsionForceN == 0.0 &&
            std::fabs(unpowered.state().angularVelocityLocal.z) <
                std::fabs(powered.state().angularVelocityLocal.z) * 0.05,
        "releasing the throttle cuts thrust and removes jet steering authority");

  vh::Vessel air = placedVessel(spec, 1.0, level);
  vh::VesselControlInput airIn;
  airIn.throttle = 1.0;
  airIn.steer = 1.0;
  for (int i = 0; i < 30; i++) air.substep(airIn, flat, g, dt);
  check(!air.jetIntakeSubmerged() && air.lastForces().propulsionForceN == 0.0,
        "an airborne intake unloads the pump and cuts thrust");
  check(air.engineRpm() > rest.engineRpm() + 1000.0, "unloaded airborne pump lets engine RPM climb");

  vh::Vessel lean = placedVessel(spec, 0.10, level);
  vh::VesselControlInput leanIn;
  leanIn.steer = 1.0;
  for (int i = 0; i < 60; i++) lean.substep(leanIn, flat, g, dt);
  check(lean.comLocal().y < spec.hull.comLocal.y - 0.02, "left steering shifts rider centre of mass to the left");
}

void testVesselSleepStaticRecordAndFleet() {
  const double g = 9.80665, dt = 1.0 / 120.0;
  vh::FlatWaterQuery flat;
  const vh::Quat level = vh::orientationFromUpForward({ 0, 0, 1 }, { 1, 0, 0 });
  const vh::VesselSpec spec = vh::makeBoatSpec();
  vh::Vessel a = placedVessel(spec, 0.0, level);
  vh::Vessel b = placedVessel(spec, 0.0, level);
  vh::Vessel c = placedVessel(spec, 0.0, level);
  a.reset({ 0, 0, 1, vesselAnchorHeightForHullOrigin(spec, 0.0, 0.0) }, level, 11, 2);
  b.reset({ 0, 0, 1, vesselAnchorHeightForHullOrigin(spec, 0.0, 0.0) }, level, 12, 2);
  c.reset({ 0, 0, 1, vesselAnchorHeightForHullOrigin(spec, 0.0, 0.0) }, level, 13, 2);
  vh::VesselFleet fleet;
  check(vh::VesselFleet::MaxLiveSlots == 224, "the vessel fleet exposes 224 live vessel slots");
  check(fleet.add(a) && fleet.add(b) && fleet.add(c), "the vessel fleet registers active vessels");
  check(fleet.liveSlotCount() == 3 && fleet.parkedCount() == 0, "active vessels take live slots on registration");

  vh::VesselControlInput idle;
  for (int i = 0; i < 40 && !(a.asleep() && b.asleep()); i++) {
    a.step(idle, flat, g, 0.25);
    b.step(idle, flat, g, 0.25);
  }
  check(a.asleep() && b.asleep(), "a settled floating vessel sleeps after the sleep delay");
  check(a.parkedRecord().valid && a.parkedRecord().id == 11 && a.parkedRecord().body == 2,
        "a sleeping vessel keeps a static record with its id and body");
  check(near(a.parkedRecord().anchor.nx, a.state().anchor.nx, 1e-12) &&
            near(a.parkedRecord().anchor.height, a.state().anchor.height, 1e-9) &&
            near(a.parkedRecord().orientation.x, a.state().orientation.x, 1e-12),
        "a vessel static record copies its anchor and orientation");
  const vh::VesselForces sleepingForces = a.step(idle, flat, g, 0.25);
  check(sleepingForces.forcePlanet.x == 0.0 && sleepingForces.forcePlanet.y == 0.0 &&
            sleepingForces.forcePlanet.z == 0.0 && sleepingForces.buoyancyForceN == 0.0,
        "a sleeping vessel outputs no forces and uses no solver step");
  check(a.asleep() && a.state().velocityLocal.x == 0.0 && a.state().angularVelocityLocal.z == 0.0,
        "a sleeping vessel stays asleep and motionless under zero input");

  fleet.sync();
  check(fleet.liveSlotCount() == 1 && fleet.parkedCount() == 2,
        "sleeping floating vessels leave live slots and become static records");
  check(fleet.find(11) == &a && fleet.find(12) == &b && fleet.find(13) == &c,
        "the vessel fleet finds parked and live vessels by id");
  vh::Vessel* entered = fleet.enter(11);
  check(entered == &a && !a.asleep() && !a.parkedRecord().valid && fleet.liveSlotCount() == 2 &&
            fleet.parkedCount() == 1,
        "player entry wakes a parked vessel into a live slot and clears its static record");
  vh::Vessel* bumped = fleet.bump(12, { spec.hull.massKg * 2.0, 0.0, 0.0 });
  check(bumped == &b && !b.asleep() && near(b.state().velocityLocal.x, 2.0, 0.01) &&
            !b.parkedRecord().valid && fleet.liveSlotCount() == 3 && fleet.parkedCount() == 0,
        "a bump wakes a parked vessel into a live slot and applies the impulse");
  vh::Vessel duplicate(spec);
  duplicate.reset({ 0, 0, 1, 0.0 }, level, 11, 2);
  check(!fleet.add(duplicate), "the vessel fleet rejects a duplicate vessel id");

  // Steering alone is control input and wakes a sleeping vessel.
  a.wake();
  for (int i = 0; i < 40 && !a.asleep(); i++) a.step(idle, flat, g, 0.25);
  vh::VesselControlInput steer;
  steer.steer = 1.0;
  a.step(steer, flat, g, 0.25);
  check(!a.asleep(), "control input wakes a sleeping vessel");

  std::vector<vh::Vessel> many;
  many.reserve(225);
  for (int i = 0; i < 225; i++) {
    many.emplace_back(spec);
    many.back().reset({ 0, 0, 1, 0.0 }, level, uint64_t(200 + i), 2);
  }
  vh::VesselFleet full;
  int accepted = 0;
  for (vh::Vessel& vessel : many) if (full.add(vessel)) accepted++;
  check(accepted == 224 && full.liveSlotCount() == vh::VesselFleet::MaxLiveSlots,
        "active vessels stop at the 224 live slot cap");
  for (int i = 0; i < 40 && !many[0].asleep(); i++) many[0].step(idle, flat, g, 0.25);
  full.sync();
  check(many[0].asleep() && full.liveSlotCount() == 223 && full.parkedCount() == 1,
        "a sleeping vessel frees its live slot for another active vessel");
  check(full.add(many[224]) && full.liveSlotCount() == 224,
        "the freed live slot accepts a new active vessel");
  (void)dt;
}

void testSpringDamperPacejkaAndLoadSensitivity() {
  const vh::VehicleSpec spec = vh::makePassengerCarSpec();
  const double g = 9.80665, dt = 1.0 / 120.0;
  const double cornerMass = spec.chassis.massKg / double(spec.wheels.size());
  const double ccrit = vh::criticalDamping(spec.wheels[0].springK, cornerMass);
  check(near(ccrit, std::sqrt(4.0 * spec.wheels[0].springK * cornerMass), 1e-9),
        "critical damping is 2 sqrt(k m) for one corner");
  const double bumpRatio = vh::dampingRatio(spec.wheels[0].damperBump, spec.wheels[0].springK, cornerMass);
  const double reboundRatio = vh::dampingRatio(spec.wheels[0].damperRebound, spec.wheels[0].springK, cornerMass);
  check(bumpRatio > 0.1 && reboundRatio > bumpRatio && reboundRatio < 1.0,
        "damping ratio shows a stiffer rebound than bump below critical damping");

  const vh::TireSpec tire;
  const double small = vh::pacejkaMagicFormula(0.02, 1000.0, tire.pacejkaBLong, tire.pacejkaCLong, tire.pacejkaELong);
  const double peak = vh::pacejkaMagicFormula(0.16, 1000.0, tire.pacejkaBLong, tire.pacejkaCLong, tire.pacejkaELong);
  const double slide = vh::pacejkaMagicFormula(0.90, 1000.0, tire.pacejkaBLong, tire.pacejkaCLong, tire.pacejkaELong);
  check(small > 0.0 && small < peak && peak <= 1000.0 + 1e-6 && slide < peak * 0.9,
        "Pacejka curve rises to a peak then falls off into a slide");

  const double nominalPeak = vh::tirePeakForce(0.90, 4000.0, 4000.0, 0.18);
  const double loadedPeak = vh::tirePeakForce(0.90, 8000.0, 4000.0, 0.18);
  check(near(nominalPeak, 3600.0, 1e-6), "nominal tyre peak force is mu times vertical load");
  check(loadedPeak < 2.0 * nominalPeak && loadedPeak > nominalPeak,
        "doubling vertical load raises peak force less than linearly");

  SphereQuery surface;
  const vh::Quat level = vh::orientationFromUpForward({ 0, 0, 1 }, { 1, 0, 0 });
  const sandbox::PlanetAnchor rest{ 0, 0, 1, staticHeightAboveGround(spec, g) };
  const sandbox::PlanetAnchor low{ 0, 0, 1, rest.height - 0.06 };
  vh::Vehicle v = placedCar(spec, low, level, g);
  vh::VehicleControlInput in;
  in.brake = 1.0;
  v.substep(in, surface, g, dt);
  bool bumpStopForce = false;
  const double bumpStart = spec.wheels[0].travel * spec.wheels[0].bumpStopStart;
  for (const vh::WheelContact& c : v.contacts()) {
    if (!c.grounded) continue;
    if (c.compression > bumpStart + 1e-6 && c.normalForce > spec.wheels[0].springK * c.compression + 1.0)
      bumpStopForce = true;
    if (c.compression > spec.wheels[0].travel + 1e-6) bumpStopForce = false;
  }
  check(bumpStopForce, "progressive bump stop adds force past its travel limit");
}

void testAutomaticWorldGravity() {
  sandbox::AnalyticAdapter planetWorld(0);
  sandbox::AnalyticAdapter moonWorld(1);
  const sandbox::PlanetAnchor probe = makeAnchor(0.3, 0.7, 0.64, 0.0);
  vh::WorldSurfaceQuery planetQuery(planetWorld);
  vh::WorldSurfaceQuery moonQuery(moonWorld);
  const double gp = planetQuery.localGravityMps2(probe);
  const double gm = moonQuery.localGravityMps2(probe);
  check(near(gp, vh::gravityAt(planetWorld, probe), 1e-12), "world query gravity matches gravityAt on the planet");
  check(near(gm, 1.62, 0.05), "world query gravity reads the moon surface gravity");
  const vh::Vec3 gv = vh::gravityVectorPlanet(planetWorld, probe);
  check(vh::dot(gv, anchorUp(probe)) < -9.0 && near(vh::lengthOf(gv), gp, 1e-9),
        "gravityVectorPlanet points straight toward -n with the adapter magnitude");

  const vh::VehicleSpec spec = vh::makePassengerCarSpec();
  const sandbox::PlanetAnchor flat = makeAnchor(0.2, 0.9, 0.3, 0.0);
  const vh::Quat level = vh::orientationFromUpForward(anchorUp(flat), { 1, 0, 0 });
  const sandbox::PlanetAnchor start{ flat.nx, flat.ny, flat.nz, planetWorld.groundHeight(flat) + 8.0 };
  vh::Vehicle planetCar = placedCar(spec, start, level, gp);
  vh::Vehicle moonCar = placedCar(spec, start, level, gm);
  vh::VehicleControlInput none;
  const double dt = 1.0 / 120.0;
  for (int i = 0; i < 60; i++) {
    planetCar.step(none, planetQuery, dt);
    moonCar.step(none, moonQuery, dt);
  }
  check(planetCar.state().velocityLocal.z < -2.0 && planetCar.state().anchor.height < start.height - 0.8,
        "the surface query step pulls the chassis toward -n on the planet");
  check(moonCar.state().velocityLocal.z < 0.0 && moonCar.state().anchor.height > planetCar.state().anchor.height + 0.5,
        "the same vehicle feels lighter on the moon through the surface query");
}

void testAntiRollFeedsFrictionCircle() {
  const vh::VehicleSpec base = vh::makePassengerCarSpec();
  vh::VehicleSpec spec = base;
  spec.chassis.antiRollK = 25000.0;
  const double g = 9.80665, dt = 1.0 / 120.0;
  const vh::Quat level = vh::orientationFromUpForward({ 0, 0, 1 }, { 1, 0, 0 });
  const vh::Quat rolled = vh::multiply(vh::quatFromAxisAngle({ 1, 0, 0 }, 0.08), level);
  const sandbox::PlanetAnchor rest{ 0, 0, 1, staticHeightAboveGround(spec, g) };
  vh::Vehicle v = placedCar(spec, rest, rolled, g);
  v.setVelocityLocal({ 0.0, 8.0, 0.0 });
  vh::VehicleControlInput in;
  in.brake = 1.0;
  v.substep(in, SphereQuery(600000.0, 0.0, 0.95), g, dt);
  bool within = true, sawLoadTransfer = false;
  for (const vh::WheelContact& c : v.contacts()) {
    if (!c.grounded) continue;
    const double magnitude = std::hypot(c.longitudinalForce, c.lateralForce);
    if (magnitude > 0.95 * c.normalForce + 1e-6) within = false;
  }
  if (v.contacts().size() == 4 && v.contacts()[0].normalForce > v.contacts()[1].normalForce + 10.0) sawLoadTransfer = true;
  check(sawLoadTransfer, "anti-roll transfer changes the compressed and unloaded contact loads");
  check(within, "tyre force stays inside the friction circle scaled by the anti-roll-adjusted load");
}

void testDriveSplitNormalization() {
  const double g = 9.80665, dt = 1.0 / 120.0;
  SphereQuery surface(600000.0, 0.0, 0.95);
  const vh::Quat level = vh::orientationFromUpForward({ 0, 0, 1 }, { 1, 0, 0 });
  vh::VehicleSpec quarter = vh::makePassengerCarSpec();
  vh::VehicleSpec full = quarter;
  quarter.drivetrain.driveSplit = { 0.25, 0.25, 0.25, 0.25 };
  full.drivetrain.driveSplit = { 1.0, 1.0, 1.0, 1.0 };
  const sandbox::PlanetAnchor rest{ 0, 0, 1, staticHeightAboveGround(quarter, g) };
  vh::Vehicle a = placedCar(quarter, rest, level, g);
  vh::Vehicle b = placedCar(full, rest, level, g);
  vh::VehicleControlInput launch;
  launch.throttle = 1.0;
  for (int i = 0; i < 120; i++) {
    a.substep(launch, surface, g, dt);
    b.substep(launch, surface, g, dt);
  }
  check(a.state().velocityLocal.x > 1.0 && near(a.state().velocityLocal.x, b.state().velocityLocal.x, 0.05),
        "normalized drive shares give the same AWD torque for {0.25,0.25,0.25,0.25} and {1,1,1,1}");
}

void testVehicleFleetParking() {
  const vh::VehicleSpec spec = vh::makePassengerCarSpec();
  const double g = 9.80665;
  SphereQuery surface;
  const vh::Quat level = vh::orientationFromUpForward({ 0, 0, 1 }, { 1, 0, 0 });
  const sandbox::PlanetAnchor rest{ 0, 0, 1, staticHeightAboveGround(spec, g) };
  vh::Vehicle a(spec), b(spec), c(spec);
  a.reset(rest, level, 1, 0);
  b.reset(rest, level, 2, 0);
  c.reset(rest, level, 3, 0);
  vh::VehicleFleet fleet;
  check(vh::VehicleFleet::MaxLiveSlots == 224, "the fleet exposes 224 live vehicle slots");
  check(fleet.add(a) && fleet.add(b) && fleet.add(c), "the fleet registers active vehicles");
  check(fleet.liveSlotCount() == 3 && fleet.parkedCount() == 0, "active vehicles take live slots on registration");

  vh::VehicleControlInput idle;
  for (int i = 0; i < 8; i++) {
    a.step(idle, surface, g, 0.25);
    b.step(idle, surface, g, 0.25);
  }
  check(a.asleep() && b.asleep(), "parked settled vehicles fall asleep");
  fleet.sync();
  check(fleet.liveSlotCount() == 1 && fleet.parkedCount() == 2,
        "sleeping parked vehicles leave live slots and become static records");
  check(fleet.find(1) == &a && fleet.find(2) == &b && fleet.find(3) == &c, "the fleet finds parked and live vehicles by id");

  vh::Vehicle* entered = fleet.enter(1);
  check(entered == &a && !a.asleep() && !a.parkedRecord().valid && fleet.liveSlotCount() == 2 && fleet.parkedCount() == 1,
        "player entry wakes a parked vehicle into a live slot and clears its static record");
  vh::Vehicle* bumped = fleet.bump(2, { spec.chassis.massKg * 2.0, 0.0, 0.0 });
  check(bumped == &b && !b.asleep() && near(b.state().velocityLocal.x, 2.0, 1e-6) &&
            fleet.liveSlotCount() == 3 && fleet.parkedCount() == 0,
        "a bump wakes a parked vehicle into a live slot and applies the impulse");

  vh::Vehicle duplicate(spec);
  duplicate.reset(rest, level, 1, 0);
  check(!fleet.add(duplicate), "the fleet rejects a duplicate vehicle id");

  std::vector<vh::Vehicle> many;
  many.reserve(225);
  for (int i = 0; i < 225; i++) {
    many.emplace_back(spec);
    many.back().reset(rest, level, uint64_t(100 + i), 0);
  }
  vh::VehicleFleet full;
  int accepted = 0;
  for (vh::Vehicle& vehicle : many) if (full.add(vehicle)) accepted++;
  check(accepted == 224 && full.liveSlotCount() == vh::VehicleFleet::MaxLiveSlots,
        "active vehicles stop at the 224 live slot cap");
  for (int i = 0; i < 8; i++) many[0].step(idle, surface, g, 0.25);
  full.sync();
  check(many[0].asleep() && full.liveSlotCount() == 223 && full.parkedCount() == 1,
        "a sleeping vehicle frees its live slot for another active vehicle");
  check(full.add(many[224]) && full.liveSlotCount() == 224,
        "the freed live slot accepts a new active vehicle");
}

void testWoodRaftAndFloatingLogs() {
  using namespace sandbox::wood_raft;
  const double g = 9.80665;
  vh::FlatWaterQuery flat(600000.0, 0.0, g);
  const vh::Vec3 up{ 0, 0, 1 }, forward{ 1, 0, 0 };

  const LogSpec log;
  const double vol = logVolumeM3(log), mass = logMassKg(log);
  check(vol > 0.2 && near(mass, vol * log.densityKgM3, 1e-9), "a log has a positive cylinder volume and mass");
  check(log.densityKgM3 < 1000.0, "seasoned wood is lighter than water and floats");
  const vh::VesselSpec singleSpec = makeLogVesselSpec(log);
  check(!singleSpec.hull.verticesLocal.empty() && singleSpec.hull.triangles.size() >= 36,
        "a single log builds a closed Vessel hull from the boat solver");
  vh::Vessel single(singleSpec);
  single.reset({ 0, 0, 1, 0.0 }, vh::orientationFromUpForward(up, forward), 1, 0);
  for (int i = 0; i < 600; i++) single.step(vh::VesselControlInput{}, flat, g, 1.0 / 120.0);
  const vh::VesselState& ss = single.state();
  check(std::fabs(ss.anchor.height) < 0.08, "a free log settles at the water surface");
  if (single.asleep()) single.wake();
  single.step(vh::VesselControlInput{}, flat, g, 1.0 / 120.0);
  check(single.lastForces().buoyancyForceN > mass * g * 0.85 && single.lastForces().buoyancyForceN < mass * g * 1.15,
        "a free log reaches hydrostatic equilibrium with the same hull solver as boats");

  Raft raft;
  RaftModule first;
  first.id = 1;
  first.log = log;
  first.logCount = 4;
  first.layers = 1;
  check(raft.create(first), "the first bundle of logs creates a raft module");
  check(raft.moduleCount() == 1 && raft.logCount() == 4, "the first raft module ties four logs together");
  check(raft.hull().triangles.size() >= 4 * 36, "the raft hull contains every log's submerged triangles");
  check(raft.totalMassKg() > 4.0 * mass && raft.displacementAtWaterlineKg() > raft.totalMassKg(),
        "tied logs displace more water than their own mass and have buoyancy reserve");
  check(raft.buoyancyReserveKg() > 300.0, "a four-log module carries useful cargo mass");
  const double len1 = raft.lengthM(), width1 = raft.widthM();
  check(len1 >= log.lengthM - 1e-9 && width1 > 2.0 * log.radiusM, "the raft hull has the length and width of its log bundle");

  check(raft.placeOnWater(flat, { 0, 0, 1, 0.0 }, forward), "the raft places onto water at its centre of mass");
  for (int i = 0; i < 720; i++) raft.step(flat, 1.0 / 120.0);
  const vh::VesselState& rs = raft.vessel().state();
  check(std::fabs(rs.anchor.height) < 0.10, "the raft settles on the water surface");
  if (raft.vessel().asleep()) raft.vessel().wake();
  raft.step(flat, 1.0 / 120.0);
  const vh::VesselForces rf = raft.vessel().lastForces();
  check(rf.buoyancyForceN > raft.totalMassKg() * g * 0.85 && rf.buoyancyForceN < raft.totalMassKg() * g * 1.15,
        "the raft floats with buoyancy balanced against its weight");
  const vh::Vec3 upNow = vh::normalized(vh::Vec3{ rs.anchor.nx, rs.anchor.ny, rs.anchor.nz });
  const vh::Vec3 raftUp = vh::rotate(vh::normalized(rs.orientation), { 0, 0, 1 });
  check(vh::dot(upNow, raftUp) > 0.95, "the tied raft stays upright on the water");

  RaftModule second;
  second.id = 2;
  second.log = log;
  second.logCount = 3;
  second.layers = 1;
  const double massBefore = raft.totalMassKg(), reserveBefore = raft.buoyancyReserveKg();
  check(raft.appendModule(second), "more logs can be tied on as a second raft module");
  check(raft.moduleCount() == 2 && raft.logCount() == 7, "the appended module extends the raft");
  check(raft.totalMassKg() > massBefore && raft.buoyancyReserveKg() > reserveBefore && raft.lengthM() > len1 * 1.5,
        "appending a module adds mass, buoyancy reserve and hull length");
  check(raft.placeOnWater(flat, makeAnchor(0.2, 0.1, 0.97), forward), "the extended raft places on water");
  for (int i = 0; i < 480; i++) raft.step(flat, 1.0 / 120.0);
  check(std::fabs(raft.vessel().state().anchor.height) < 0.12, "the extended raft still floats at the surface");
  Raft bad;
  RaftModule invalid;
  invalid.log.radiusM = 0.0;
  check(!bad.create(invalid), "a raft rejects a zero-radius log");
  check(!raft.appendSingleLog(invalid.log), "appending an invalid log fails without changing the raft");
  check(raft.logCount() == 7, "a rejected append leaves the raft unchanged");
}

void testLogCabinStacking() {
  using namespace sandbox::log_cabin;
  CabinSpec spec;
  check(validateCabinSpec(spec).ok, "the default log cabin spec is valid");
  const CabinPlan plan = generateCabinPlan(spec);
  check(plan.valid() && plan.slotCount() > 12 && plan.courses >= 8, "the cabin plan has stacked wall log courses");
  bool alternates = true, openingCut = true, orderOk = true;
  for (int i = 0; i < plan.slotCount(); i++) {
    const LogPlacement& p = plan.slots[static_cast<std::size_t>(i)];
    if (p.alongX != (p.course % 2 == 0)) alternates = false;
    if (p.radiusM <= 0.0 || p.lengthM <= 0.0) orderOk = false;
    if (p.course == 0 && p.alongX && p.wallSide == 0 && p.center.x - 0.5 * p.lengthM < 0.0 &&
        p.center.x + 0.5 * p.lengthM > 0.0)
      openingCut = false;
  }
  check(alternates, "successive log courses alternate direction at the corners");
  check(openingCut, "the door opening cuts the front wall log at ground level");
  bool windowCut = true;
  for (const LogPlacement& p : plan.slots) {
    if (!p.alongX && p.alongX == false && p.wallSide == 0 && p.course > 0 &&
        p.center.y + p.radiusM > spec.windowSillHeightM && p.center.y - p.radiusM < spec.windowSillHeightM + spec.windowHeightM &&
        p.center.z - 0.5 * p.lengthM < 0.0 && p.center.z + 0.5 * p.lengthM > 0.0)
      windowCut = false;
  }
  check(windowCut, "the window opening cuts the right wall logs at sill height");
  check(orderOk, "every planned cabin log has positive size");

  CabinBuilder builder(spec);
  int courseOne = -1;
  for (int i = 0; i < plan.slotCount(); i++)
    if (plan.slots[static_cast<std::size_t>(i)].course == 1) { courseOne = i; break; }
  const char* why = nullptr;
  check(courseOne >= 0 && !builder.canPlace(courseOne, &why),
        "an upper log course is rejected before the crossed course below is placed");
  check(builder.supportCount(courseOne) == 0, "support comes only from already placed logs");
  check(builder.place(courseOne, &why) == false, "placing a floating upper log fails");
  int placedSteps = 0;
  while (!builder.complete() && placedSteps < plan.slotCount() + 2) {
    if (!builder.placeNext(&why)) break;
    placedSteps++;
  }
  check(builder.complete() && builder.placedCount() == plan.slotCount(), "placing logs in supported order completes the cabin");
  check(placedSteps == plan.slotCount(), "every planned slot is used once");
  check(near(builder.usedLogLengthM(), plan.totalLogLengthM, 1e-6), "used log length matches the plan");
  check(builder.supportCount(courseOne) > 0, "upper cabin logs sit on crossed supports below");
  check(!builder.placeNext(&why), "a completed cabin rejects more logs");

  CabinBuilder freeBuild(spec);
  LogPlacement desired = plan.slots[0];
  desired.center.x += 0.15;
  const int snapped = freeBuild.snapSlot(desired, 1.0);
  check(snapped == 0, "cursor placement snaps to the nearest supported wall slot");
  check(freeBuild.placeAt(desired, 1.0, &why), "the snapped log can be placed");
  check(freeBuild.placedCount() == 1 && freeBuild.isPlaced(0), "free placement marks one cabin log placed");

  CabinSpec badSpec = spec;
  badSpec.doorWidthM = spec.widthM + 1.0;
  check(!validateCabinSpec(badSpec).ok, "an impossible door width is rejected");
  CabinBuilder invalid(badSpec);
  check(invalid.plan().slotCount() == 0 && !invalid.placeNext(&why), "an invalid cabin spec produces no placeable logs");
}

void testCaveCrawlPassages() {
  using namespace sandbox::cave_crawl;
  CrawlSpec spec;
  CrawlProfile profile(spec, 77);
  const double center = profile.pinchCenter(1);
  const CrawlSample pinch = profile.sample(center);
  check(pinch.requiresCrawl && pinch.requiredPosture == Posture::Crawling,
        "the pinch centre forces a crawling posture");
  check(pinch.roofHeightM < spec.crouchHeightM && pinch.radiusM < spec.pinchRadiusM + 0.02,
        "the crawl pinch is both low and narrow");
  const CrawlSample open = profile.sample(profile.pinchCenter(1) + 0.5 * spec.pinchSpacingM);
  check(!open.requiresCrawl && open.roofHeightM > spec.standingHeightM && open.requiredPosture == Posture::Standing,
        "normal cave passage between pinches allows standing");
  // Continuity: no step jumps in the roof or wall profile around a pinch.
  double maxRoofStep = 0.0, maxRadiusStep = 0.0;
  CrawlSample prev = profile.sample(center - 2.0);
  for (int i = 1; i <= 400; i++) {
    const CrawlSample cur = profile.sample(center - 2.0 + 4.0 * i / 400.0);
    maxRoofStep = std::max(maxRoofStep, std::fabs(cur.roofHeightM - prev.roofHeightM));
    maxRadiusStep = std::max(maxRadiusStep, std::fabs(cur.radiusM - prev.radiusM));
    prev = cur;
  }
  check(maxRoofStep < 0.04 && maxRadiusStep < 0.02, "crawl passage geometry is continuous with no voxel steps");
  check(std::fabs(profile.sample(center).roofHeightM - profile.sample(center).roofHeightM) < 1e-12,
        "crawl profile sampling is deterministic");

  CrawlWalker walker(profile, center - 3.2, 2.4);
  bool entered = false, left = false, lowEye = false, crawlSpeedOk = true;
  double minEye = 10.0;
  for (int i = 0; i < 900; i++) {
    const CrawlStepResult r = walker.step(1.0 / 60.0, 2.4, true);
    entered = entered || r.enteredCrawl;
    left = left || r.leftCrawl;
    minEye = std::min(minEye, r.eyeHeightM);
    if (r.posture == Posture::Crawling && r.speedMps > spec.crawlingSpeedMps + 0.05) crawlSpeedOk = false;
    if (r.posture == Posture::Standing && r.blockedByCeiling) lowEye = true;
  }
  check(entered && minEye < 0.6, "a walking player automatically drops to a low crawl posture in the pinch");
  check(crawlSpeedOk, "crawling speed is limited to the crawl passage speed");
  check(!lowEye, "standing is blocked under a low roof");
  check(left || walker.posture() == Posture::Standing, "the player can stand again after the pinch");

  sandbox::AnalyticAdapter world(0);
  const double R = world.radius();
  std::vector<sandbox::PlanetAnchor> line;
  const double arc = 28.0 / R;  // about 28 m of cave passage
  for (int i = 0; i < 140; i++) {
    const double a = arc * i / 139.0;
    line.push_back(sandbox::PlanetAnchor{ std::cos(a), std::sin(a), 0.0, 100.0 });
  }
  const std::vector<CrawlNode> nodes = generateCrawlNodes(world, line, profile);
  check(nodes.size() == line.size(), "the crawl profile applies to every cave centreline node");
  bool foundCrawl = false, foundWalk = false, monotonic = true;
  for (std::size_t i = 0; i < nodes.size(); i++) {
    foundCrawl = foundCrawl || nodes[i].requiresCrawl;
    foundWalk = foundWalk || nodes[i].requiredPosture == Posture::Standing;
    if (i > 0 && nodes[i].distanceAlongM <= nodes[i - 1].distanceAlongM) monotonic = false;
  }
  check(foundCrawl && foundWalk, "river cave nodes mix narrow crawl zones with walking passage");
  check(monotonic && nodes.back().distanceAlongM > 25.0, "cave node distances follow the centreline in metres");
}

void testGlobalWindAndWeatherEvents() {
  using namespace sandbox::global_wind;
  const GlobalWindModel wind;
  const auto atLat = [](double latDeg) {
    const double r = latDeg * 3.14159265358979323846 / 180.0;
    return Vec3{ std::cos(r), 0.0, std::sin(r) };
  };
  bool tangentOk = true;
  for (double lat : { -70.0, -45.0, -15.0, 0.0, 15.0, 35.0, 48.0, 78.0 }) {
    const Vec3 n = atLat(lat);
    const WindSample ws = wind.sample(n, 5000.0);
    tangentOk = tangentOk && ws.valid && std::fabs(vh::dot(ws.windPlanet, n)) < 1e-9;
  }
  check(tangentOk, "global wind is tangent to the planet everywhere");
  const WindSample trades = wind.sample(atLat(15.0), 5000.0);
  const WindSample westerlies = wind.sample(atLat(48.0), 5000.0);
  const WindSample polar = wind.sample(atLat(-78.0), 5000.0);
  check(trades.valid && trades.eastMps < -1.0, "Hadley trade winds blow westward near 15 degrees");
  check(westerlies.valid && westerlies.eastMps > 2.0, "mid-latitude westerlies blow eastward near 48 degrees");
  check(polar.valid && polar.eastMps < -0.5, "polar easterlies blow westward near the pole");
  check(std::fabs(trades.coriolisRadS) < westerlies.coriolisRadS && westerlies.coriolisRadS > 0.0 &&
            polar.coriolisRadS < 0.0,
        "the Coriolis parameter changes sign across the equator and peaks poleward");
  const GlobalWindModel again;
  const WindSample w2 = again.sample(atLat(48.0), 5000.0);
  check(near(westerlies.windPlanet.x, w2.windPlanet.x, 1e-12) &&
            near(westerlies.windPlanet.y, w2.windPlanet.y, 1e-12),
        "global wind sampling is deterministic");
  check(GlobalWindModel::itczShiftForYear(3.14159265358979323846 * 0.5) > 0.05,
        "the thermal equator shifts north in northern summer");

  using namespace sandbox::weather;
  WeatherConfig cfg;
  cfg.autoSpawn = false;
  cfg.wind.baseWindMps = 10.0;
  sandbox::AnalyticAdapter world(0);
  const sandbox::PlanetAnchor viewer{ 1.0, 0.0, 0.0, 0.0 };
  const Vec3 viewerDir{ 1.0, 0.0, 0.0 };
  SiteConditions mountain;
  mountain.valid = true;
  mountain.groundY = 900.0;
  mountain.slopeDeg = 38.0;
  mountain.downslopePlanet = Vec3{ 0.0, 0.0, -1.0 };
  mountain.temperatureC = -12.0;
  mountain.cold = 1.0;
  mountain.desert = 0.0;
  mountain.snowyMountain = true;
  mountain.desertRegion = false;
  check(avalancheRisk(38.0, 0.9, 12.0) > avalancheRisk(38.0, 0.1, 12.0),
        "deeper snow raises avalanche risk on a steep slope");
  check(avalancheRisk(38.0, 0.9, 12.0) > 0.58 && avalancheRisk(4.0, 1.5, 12.0) < 0.01,
        "avalanche risk is high on steep loaded slopes and absent on flat ground");
  check(sandSaltationFluxKgPerM2S(15.0, 1.0) > 0.002 && sandSaltationFluxKgPerM2S(2.0, 1.0) == 0.0,
        "sand saltation starts above the wind threshold");

  WeatherEvents events(cfg, 31415);
  const uint64_t blizId = events.spawnBlizzard(viewerDir, 1200.0, 2.0, 180.0);
  check(blizId != 0 && events.activeEvents().size() == 1, "a blizzard event can form in a snowy mountain region");
  const double snowStart = events.snowDepthAt(viewer);
  double snowAfterMid = snowStart;
  bool sawAvalanche = false;
  for (int i = 0; i < 300; i++) {
    const double t = 1.0 + i * 0.25;
    events.step(world, viewer, t, 1.0, 0.25, &mountain);
    if (i == 80) snowAfterMid = events.snowDepthAt(viewer);
    if (!events.avalanches().empty()) sawAvalanche = true;
  }
  const double snowLater = events.snowDepthAt(viewer);
  check(snowLater > snowAfterMid && snowAfterMid > snowStart + 0.05,
        "a blizzard accumulates snow continuously on the mountain surface");
  check(events.snowLobes().size() >= 1, "blizzard accumulation is stored as smooth snow lobes");
  check(events.avalancheCount() > 0 && sawAvalanche,
        "loaded blizzard snow raises the avalanche risk enough to release a slope avalanche");
  check(events.eventIntensityAt(viewer, EventKind::Blizzard) > 0.0, "the blizzard covers the mountain site");

  // Sandstorm accumulation and visibility at a hot desert site.
  SiteConditions desert;
  desert.valid = true;
  desert.groundY = 220.0;
  desert.slopeDeg = 5.0;
  desert.downslopePlanet = Vec3{ 0.0, 1.0, 0.0 };
  desert.temperatureC = 32.0;
  desert.cold = 0.0;
  desert.desert = 1.0;
  desert.snowyMountain = false;
  desert.desertRegion = true;
  WeatherEvents sandEvents(cfg, 27182);
  const double visClear = sandEvents.visibilityAt(viewer, 0.0);
  const uint64_t sandId = sandEvents.spawnSandstorm(viewerDir, 1200.0, 1.5, 120.0);
  check(sandId != 0 && sandEvents.sandstormIntensityAt(viewer) > 0.0, "a sandstorm event can form in a desert");
  const double sandStart = sandEvents.sandDepthAt(viewer);
  for (int i = 0; i < 20; i++) sandEvents.step(world, viewer, 1.0 + i * 0.5, 1.0, 0.5, &desert);
  const double sandLater = sandEvents.sandDepthAt(viewer);
  const double visStorm = sandEvents.visibilityAt(viewer, 12.0);
  check(sandLater > sandStart + 0.002 && sandEvents.sandLobes().size() >= 1,
        "a sandstorm deposits sand downwind as smooth lobes");
  check(visStorm < visClear * 0.5 && visStorm >= 12.0, "a sandstorm cuts visibility");

  // Storm centres are advected by the global wind model at mid-latitude westerlies.
  WeatherEvents drifting(cfg, 99);
  const Vec3 midLat = atLat(48.0);
  const sandbox::PlanetAnchor midAnchor{ midLat.x, midLat.y, midLat.z, 0.0 };
  SiteConditions mild;
  mild.valid = true;
  mild.slopeDeg = 2.0;
  mild.temperatureC = 15.0;
  drifting.spawnBlizzard(midLat, 900.0, 1.0, 400.0);
  const Vec3 before = drifting.activeEvents().front().center;
  const WindSample localWind = drifting.windAt(before, 0.0);
  for (int i = 0; i < 40; i++) drifting.step(world, midAnchor, i + 1.0, 0.0, 1.0, &mild);
  const Vec3 after = drifting.activeEvents().front().center;
  const Vec3 moved = after - before;
  check(vh::lengthOf(moved) > 1e-6 && vh::dot(moved, localWind.windPlanet) > 0.0,
        "weather events drift along the global air-current vector");

  WeatherEvents a(cfg, 1234), b(cfg, 1234);
  a.spawnBlizzard(viewerDir, 1000.0, 1.2, 80.0);
  b.spawnBlizzard(viewerDir, 1000.0, 1.2, 80.0);
  for (int i = 0; i < 10; i++) {
    a.step(world, viewer, 1.0 + i * 0.5, 0.7, 0.5, &mountain);
    b.step(world, viewer, 1.0 + i * 0.5, 0.7, 0.5, &mountain);
  }
  check(near(a.snowDepthAt(viewer), b.snowDepthAt(viewer), 1e-12) &&
            near(a.activeEvents().front().center.x, b.activeEvents().front().center.x, 1e-12),
        "weather events are deterministic for the same seed and time");
  check(sampleSiteConditions(world, midAnchor, 0.7, cfg.wind).valid, "climate site sampling works from the world adapter");
}

void testClayDepositsAndProspecting() {
  using namespace sandbox::clay;
  check(ClayTypeCount == 4, "the clay generator covers at least four clay types");
  const ClayDepositType* types = clayTypes();
  bool metaOk = true;
  for (std::size_t i = 0; i < ClayTypeCount; i++) {
    const ClayDepositType& t = types[i];
    const ClayPhysicalParams& p = t.physical;
    metaOk = metaOk && t.id[0] != 0 && t.name[0] != 0 && t.parentRock[0] != 0 && t.depositionalEnvironment[0] != 0 &&
             t.formationSetting[0] != 0 && t.source[0] != 0;
    metaOk = metaOk && t.depthMinM >= 0.0 && t.depthMaxM > t.depthMinM && t.seamThicknessMinM > 0.0 &&
             t.seamThicknessMaxM > t.seamThicknessMinM;
    metaOk = metaOk && t.indicators.vegetation[0] != 0 && t.indicators.slope[0] != 0 && t.indicators.waterTable[0] != 0;
    metaOk = metaOk && p.defaultMoisture > 0.05 && p.defaultMoisture < 0.5 && p.tauYPa > 500.0 &&
             p.shrinkageRate > 0.01 && p.shrinkageRate < 0.30 && p.ironOxideFraction >= 0.0 &&
             p.fluxFraction >= 0.0 && p.safePitKilnTempC >= 850.0 && p.safePitKilnTempC <= 1500.0 &&
             p.maxWallThicknessM > 0.01 && p.maxWallThicknessM < 0.25;
    metaOk = metaOk && t.physical.unfiredColor.r >= 0.0 && t.physical.unfiredColor.r <= 1.0 &&
             t.physical.firedColor.r >= 0.0 && t.physical.firedColor.r <= 1.0;
  }
  check(metaOk, "every clay exposes setting, depth, seam thickness, clues, physical limits and sources");
  check(std::strcmp(types[0].id, "primary_kaolin") == 0 && std::strcmp(types[1].id, "sedimentary_grey_blue") == 0 &&
            std::strcmp(types[2].id, "fireclay_underclay") == 0 && std::strcmp(types[3].id, "red_alluvial_terracotta") == 0,
        "the four researched clay types are primary kaolin, grey-blue sedimentary, fireclay and red alluvial");
  const ColorRgb kaolinShift = firingColorShift(ClayType::PrimaryKaolin);
  const ColorRgb redShift = firingColorShift(ClayType::RedAlluvial);
  check(kaolinShift.r > 0.0 && redShift.r > 0.0 && types[2].physical.safePitKilnTempC > types[3].physical.safePitKilnTempC,
        "firing colours shift toward pale kaolin and red terracotta, with fireclay rated hotter");

  sandbox::AnalyticAdapter world(0);
  const sandbox::PlanetAnchor probe{ 1.0, 0.0, 0.0, 0.0 };
  const sandbox::ChartFrame chart = world.chartOf(probe);
  ClayField field(world, chart, 2027);
  int present[ClayTypeCount] = {}, positive[ClayTypeCount] = {}, negative[ClayTypeCount] = {};
  double minT[ClayTypeCount] = {}, maxT[ClayTypeCount] = {};
  for (std::size_t i = 0; i < ClayTypeCount; i++) { minT[i] = 1e9; maxT[i] = -1e9; }
  for (int ix = -90; ix <= 90; ix++) {
    for (int iz = -90; iz <= 90; iz++) {
      const double x = ix * 4.0, z = iz * 4.0;
      for (std::size_t i = 0; i < ClayTypeCount; i++) {
        const double th = field.thickness(AllClayTypes[i], x, z);
        const double top = field.top_y(AllClayTypes[i], x, z);
        if (!std::isfinite(th) || !std::isfinite(top)) continue;
        if (th > 0.0) { positive[i]++; present[i] += th > types[i].seamThicknessMaxM ? 0 : 1; }
        else negative[i]++;
        minT[i] = std::min(minT[i], th);
        maxT[i] = std::max(maxT[i], th);
      }
    }
  }
  bool allHaveSeams = true;
  for (std::size_t i = 0; i < ClayTypeCount; i++) {
    allHaveSeams = allHaveSeams && positive[i] > 20 && negative[i] > 20 && maxT[i] > 0.2 && minT[i] < 0.0;
    allHaveSeams = allHaveSeams && maxT[i] <= types[i].seamThicknessMaxM + 1e-6;
  }
  check(allHaveSeams, "each clay forms continuous positive lenses and barren negative ground");
  check(present[0] > 0 && present[1] > 0 && present[2] > 0 && present[3] > 0,
        "all four clay types occur deterministically in the sampled chart region");

  const double x0 = 37.5, z0 = -18.25;
  const ClayDepositSample s0 = field.sample(ClayType::SedimentaryGreyBlue, x0, z0);
  check(near(s0.signedThicknessM, field.thickness(ClayType::SedimentaryGreyBlue, x0, z0), 1e-12),
        "sample thickness comes from the continuous signed thickness field");
  check(near(s0.topY, field.top_y(ClayType::SedimentaryGreyBlue, x0, z0), 1e-12),
        "sample top height comes from the continuous top_y field");
  check(s0.topY <= field.groundY(x0, z0) + 1e-6 && s0.bottomY <= s0.topY,
        "the seam top lies below the ground surface and bottom lies below top");
  const ClayDepositSample sx = field.sample(ClayType::SedimentaryGreyBlue, x0 + 0.02, z0);
  check(std::fabs(sx.signedThicknessM - s0.signedThicknessM) < 0.25 && std::fabs(sx.topY - s0.topY) < 0.25,
        "thickness and top_y fields are continuous across a small step");
  ClayField same(world, chart, 2027), other(world, chart, 9999);
  check(near(same.thickness(ClayType::Fireclay, x0, z0), field.thickness(ClayType::Fireclay, x0, z0), 1e-12) &&
            near(same.top_y(ClayType::Fireclay, x0, z0), field.top_y(ClayType::Fireclay, x0, z0), 1e-12),
        "world-gen clay sampling is deterministic for the same seed");
  bool seedDiffers = false;
  for (int i = 0; i < 20 && !seedDiffers; i++)
    seedDiffers = !near(other.thickness(ClayType::RedAlluvial, x0 + i * 33.0, z0),
                        field.thickness(ClayType::RedAlluvial, x0 + i * 33.0, z0), 1e-9);
  check(seedDiffers, "a different world seed gives a different deposit layout");

  const ClayColumnSample col = sampleClayColumn(world, probe, 2027);
  check(col.valid && col.presentCount >= 0 && col.presentCount <= 4,
        "world-gen sampling returns a valid clay column");
  bool columnConsistent = true;
  int counted = 0;
  for (std::size_t i = 0; i < ClayTypeCount; i++) {
    if (col.layers[i].present) {
      counted++;
      columnConsistent = columnConsistent && col.layers[i].thicknessM > 0.0 &&
                         col.layers[i].signedThicknessM == col.layers[i].thicknessM &&
                         col.layers[i].clayFraction > 0.0 && col.layers[i].moisture > 0.0 && col.layers[i].tauYPa > 0.0;
    }
  }
  check(columnConsistent && counted == col.presentCount, "column layers carry geometry and physical parameters");
  ClayDepositSample dominant;
  const bool hasDominant = sampleDominantClay(world, probe, dominant, 2027);
  check(hasDominant == (col.presentCount > 0), "dominant clay lookup matches the sampled column");

  const ClaySurfaceClues clues = sampleSurfaceClues(world, probe, 1.2, 2027);
  check(clues.valid && std::isfinite(clues.slopeDeg) && clues.slopeDeg >= 0.0 &&
            clues.waterTableDepthM >= 0.3 && clues.waterTableDepthM <= 9.1 && clues.wetness >= 0.0 &&
            clues.wetness <= 1.0 && clues.vegetation[0] != 0 && clues.confidence >= 0.0 && clues.confidence <= 1.0,
        "surface clues report readable slope, water table, vegetation and confidence");
  bool scoresOk = true;
  for (double score : clues.scores) scoresOk = scoresOk && score >= 0.0 && score <= 1.0;
  check(scoresOk, "each clay receives a bounded surface clue score");
  const ClaySurfaceClues clues2 = sampleSurfaceClues(world, probe, 1.2, 2027);
  check(near(clues.soilTint.r, clues2.soilTint.r, 1e-12) && clues.likelyType == clues2.likelyType,
        "surface clue prospecting is deterministic");
}

}  // namespace

int main() {
  testSurfaceProperties();
  testGravityQueriesAndPlanetAnchors();
  testOrientationAndTangentFrame();
  testSixWheelContact();
  testSuspensionDampingAndAntiRoll();
  testVehicleCoreFixes();
  testKinematicAlongLane();
  testRoadTier1LaneFollower();
  testSteeringRateAckermannAndSpeedSensitivity();
  testGripRollingResistanceAndBrakeClamp();
  testDrivetrainReverseAndAutomaticHysteresis();
  testSleepWakeAndStaticRecord();
  testCurvedPlanetDriveAndMoonGravity();
  testWorldSurfaceQueryAndTunnels();
  testAutomaticWorldGravity();
  testAntiRollFeedsFrictionCircle();
  testDriveSplitNormalization();
  testVehicleFleetParking();
  testSpringDamperPacejkaAndLoadSensitivity();
  testWaterQueriesAndHullBuoyancy();
  testWorldWaterQueryUsesRealSea();
  testWindAndStormRaiseWaves();
  testVesselDemoSpawnsAndDrives();
  testHullPartialSubmersionAndSlamming();
  testBoatPlaningRudderAndHullSpeed();
  testKayakDirectionalDragPaddleAndStability();
  testJetSkiThrustSteeringAirborneAndLean();
  testVesselSleepStaticRecordAndFleet();
  testWoodRaftAndFloatingLogs();
  testLogCabinStacking();
  testCaveCrawlPassages();
  testGlobalWindAndWeatherEvents();
  testClayDepositsAndProspecting();
  std::printf("vehicle_tests: %d checks, %d failures\n", checks, failures);
  return failures == 0 ? 0 : 1;
}
