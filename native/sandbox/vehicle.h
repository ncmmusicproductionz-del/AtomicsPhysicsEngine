// Headless, data-driven vehicle core for the sandbox.
// The chassis is planet-anchored: a double-precision unit radial direction, height over sea, a body-to-planet
// quaternion, and body-local linear and angular velocity. All forces are solved in the local planet tangent frame.
// A vehicle takes any surface query that returns height, normal and material friction/sink, so the same solver works
// on the live heightfield, tunnel floors, or synthetic test surfaces.
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "adapter.h"
#include "edit_store.h"
#include "material.h"

namespace sandbox::vehicle {

inline constexpr double StandardGravityMps2 = 9.80665;
inline constexpr double LowSpeedTyreMps = 1.5;       // below this the tyre relaxes and static friction can hold
inline constexpr double TyreRelaxationLengthM = 0.35;

// ---- small double-precision vector and quaternion math (body axes: +x forward, +y right, +z up) ----
struct Vec3 {
  double x = 0, y = 0, z = 0;
};

inline Vec3 operator+(Vec3 a, Vec3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
inline Vec3 operator-(Vec3 a) { return { -a.x, -a.y, -a.z }; }
inline Vec3 operator*(Vec3 a, double s) { return { a.x * s, a.y * s, a.z * s }; }
inline Vec3 operator*(double s, Vec3 a) { return a * s; }
inline Vec3 operator/(Vec3 a, double s) { return s != 0.0 ? a * (1.0 / s) : Vec3{}; }
inline Vec3& operator+=(Vec3& a, Vec3 b) { a = a + b; return a; }
inline double dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) {
  return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}
inline double lengthOf(Vec3 a) { return std::sqrt(dot(a, a)); }
inline double length(Vec3 a) { return lengthOf(a); }
inline Vec3 normalized(Vec3 a) {
  const double l = lengthOf(a);
  return l > 1e-12 ? a / l : Vec3{ 0, 0, 1 };
}

struct Quat {
  double w = 1, x = 0, y = 0, z = 0;
};

inline Quat normalized(Quat q) {
  const double l = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
  if (!(l > 1e-15)) return Quat{};
  return { q.w / l, q.x / l, q.y / l, q.z / l };
}

inline Quat multiply(Quat a, Quat b) {
  return { a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
           a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
           a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
           a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w };
}

inline Quat conjugate(Quat q) { return { q.w, -q.x, -q.y, -q.z }; }

inline Vec3 rotate(const Quat& q, Vec3 v) {
  const Vec3 u{ q.x, q.y, q.z };
  return u * (2.0 * dot(u, v)) + v * (q.w * q.w - dot(u, u)) + cross(u, v) * (2.0 * q.w);
}

inline Quat quatFromAxisAngle(Vec3 axis, double angleRad) {
  axis = normalized(axis);
  const double h = 0.5 * angleRad, s = std::sin(h);
  return normalized(Quat{ std::cos(h), axis.x * s, axis.y * s, axis.z * s });
}

// Body-to-planet quaternion from an up vector (radial n) and a forward tangent direction.
inline Quat orientationFromUpForward(Vec3 up, Vec3 forward) {
  up = normalized(up);
  forward = forward - up * dot(forward, up);
  if (lengthOf(forward) < 1e-9) {
    const Vec3 hint = std::fabs(up.x) < 0.8 ? Vec3{ 1, 0, 0 } : Vec3{ 0, 1, 0 };
    forward = hint - up * dot(hint, up);
  }
  forward = normalized(forward);
  const Vec3 right = normalized(cross(up, forward));
  // Columns of the rotation matrix are local x (forward), y (right), z (up).
  const double m00 = forward.x, m01 = right.x, m02 = up.x;
  const double m10 = forward.y, m11 = right.y, m12 = up.y;
  const double m20 = forward.z, m21 = right.z, m22 = up.z;
  const double tr = m00 + m11 + m22;
  Quat q;
  if (tr > 0.0) {
    const double s = std::sqrt(tr + 1.0) * 2.0;
    q = { 0.25 * s, (m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s };
  } else if (m00 > m11 && m00 > m22) {
    const double s = std::sqrt(1.0 + m00 - m11 - m22) * 2.0;
    q = { (m21 - m12) / s, 0.25 * s, (m01 + m10) / s, (m02 + m20) / s };
  } else if (m11 > m22) {
    const double s = std::sqrt(1.0 + m11 - m00 - m22) * 2.0;
    q = { (m02 - m20) / s, (m01 + m10) / s, 0.25 * s, (m12 + m21) / s };
  } else {
    const double s = std::sqrt(1.0 + m22 - m00 - m11) * 2.0;
    q = { (m10 - m01) / s, (m02 + m20) / s, (m12 + m21) / s, 0.25 * s };
  }
  return normalized(q);
}

// Local tangent frame at an anchor: +up is radial n, +forward is the body forward projected onto the tangent plane,
// and +right is up x forward.
struct TangentFrame {
  Vec3 forward, right, up;
};

inline TangentFrame tangentFrame(const PlanetAnchor& anchor, const Quat& orientation) {
  Vec3 up = normalized(Vec3{ anchor.nx, anchor.ny, anchor.nz });
  Vec3 forward = rotate(orientation, Vec3{ 1, 0, 0 });
  forward = forward - up * dot(forward, up);
  if (lengthOf(forward) < 1e-9) forward = Vec3{ 1, 0, 0 } - up * up.x;
  if (lengthOf(forward) < 1e-9) forward = Vec3{ 0, 1, 0 } - up * up.y;
  forward = normalized(forward);
  return { forward, normalized(cross(up, forward)), up };
}

// ---- surface queries and material friction / sink ----
struct SurfaceConditions {
  double wetness = 0.0;  // 0 dry .. 1 rain-soaked
  double snow = 0.0;     // 0 none .. 1 snow cover
  double ice = 0.0;      // 0 none .. 1 ice sheet
};

struct SurfaceProperties {
  double friction = 0.8;          // peak dry grip coefficient
  double sink = 0.0;              // 0 hard ground .. 1 soft sand or muck
  double rollingResistance = 0.015;
};

SurfaceProperties surfacePropertiesFor(Material material, const SurfaceConditions& conditions = {});

struct SurfaceHit {
  bool hit = false;
  double distance = 0;  // metres from the ray origin to the surface point
  double height = 0;    // metres over sea at the hit
  Vec3 normal{ 0, 0, 1 };
  double friction = 0.8;
  double sink = 0.0;
  double rollingResistance = 0.015;
  Material material = Material::None;
};

// The only world input the vehicle solver needs. A query casts a ray from a planet anchor along a planet-space
// direction and returns the nearest ground (heightfield or tunnel floor) with its normal, friction and sink.
class VehicleSurfaceQuery {
 public:
  virtual ~VehicleSurfaceQuery() = default;
  virtual double planetRadius() const = 0;
  virtual bool castRay(const PlanetAnchor& origin, const Vec3& directionPlanet, double maxDistance,
                       SurfaceHit& hit) const = 0;
  // Local gravity toward -n supplied by this surface query. WorldSurfaceQuery reads WorldAdapter / interior.
  virtual double localGravityMps2(const PlanetAnchor&) const { return StandardGravityMps2; }
};

// Surface query backed by WorldAdapter::groundHeight / raycastGround plus optional tunnel floor records.
class WorldSurfaceQuery final : public VehicleSurfaceQuery {
 public:
  explicit WorldSurfaceQuery(const WorldAdapter& world, const EditStore* store = nullptr,
                             const std::vector<ExcavationRecord>* extraTunnels = nullptr);
  double planetRadius() const override;
  bool castRay(const PlanetAnchor& origin, const Vec3& directionPlanet, double maxDistance,
               SurfaceHit& hit) const override;
  double localGravityMps2(const PlanetAnchor& anchor) const override;

  SurfaceConditions conditions;
  double gravityDepth = 0.0;  // 0 = adapter surface gravity; >0 = PlanetaryInterior::sampleInterior depth

 private:
  const WorldAdapter& world_;
  const EditStore* store_ = nullptr;
  const std::vector<ExcavationRecord>* extraTunnels_ = nullptr;
};

// Local gravity in m/s^2 toward -n. Depth 0 reads the world adapter's surface gravity (so the moon is 1.62 m/s^2);
// a positive depth reads PlanetaryInterior::sampleInterior at that depth.
double gravityAt(const WorldAdapter& world, const PlanetAnchor& anchor, double depth = 0.0);
// Full local gravity vector in planet space, always pointing toward -n.
Vec3 gravityVectorPlanet(const WorldAdapter& world, const PlanetAnchor& anchor, double depth = 0.0);

// ---- vehicle data: plain SI structs ----
struct ChassisSpec {
  double massKg = 1500.0;
  double Ixx = 2200.0, Iyy = 2800.0, Izz = 1500.0;  // body inertia about +forward, +right, +up
  Vec3 comLocal{ 0.0, 0.0, -0.25 };  // centre of mass relative to the chassis origin; lower z reduces roll torque
  double dragCdA = 0.70;             // Cd * A, m^2
  double downforceCdA = 0.0;         // Cd * A for downforce, m^2
  double airDensity = 1.225;         // kg/m^3
  double antiRollK = 12000.0;        // N/m per left/right axle pair
  double maxSteerAngle = 0.55;       // rad at low speed
  double minSteerAngle = 0.08;       // rad at high speed
  double steerRate = 2.4;            // rad/s when steering away from centre
  double steerReturnRate = 3.2;      // rad/s when returning toward centre
  double speedSteerGain = 0.012;     // max angle scale = 1 / (1 + gain * speed^2)
  double sleepDelay = 1.0;           // s settled before a parked vehicle becomes a static record
  double sleepSpeed = 0.05;          // m/s
  double sleepAngularSpeed = 0.05;   // rad/s
};

struct TireSpec {
  // Pacejka Magic Formula: Y(x) = D sin(C atan(Bx - E(Bx - atan(Bx)))) + Sv.
  double pacejkaBLong = 12.0;
  double pacejkaCLong = 1.6;
  double pacejkaELong = 0.5;
  double pacejkaBLat = 8.0;
  double pacejkaCLat = 1.5;
  double pacejkaELat = 0.5;
  double pacejkaSh = 0.0;              // horizontal slip offset
  double pacejkaSv = 0.0;              // vertical force offset
  double loadSensitivity = 0.18;       // fractional peak-grip drop at twice the nominal load
  double nominalLoadN = 0.0;           // 0 uses the static corner load at the current gravity
};

// Pacejka Magic Formula force for one slip input and peak force D.
double pacejkaMagicFormula(double slip, double peakForce, double B, double C, double E,
                           double horizontalOffset = 0.0, double verticalOffset = 0.0);
// Effective peak force D = mu(Fz) * Fz. Peak grip falls as vertical load climbs above nominal.
double tirePeakForce(double baseFriction, double normalForce, double nominalLoadN, double loadSensitivity);

struct WheelSpec {
  Vec3 hardpointLocal{ 0, 0, 0 };  // suspension mount relative to chassis origin
  double radius = 0.35;            // wheel radius, m
  double restLen = 0.55;           // hardpoint to contact at full extension, m
  double travel = 0.20;            // maximum compression travel, m
  double springK = 25000.0;        // N/m
  double damperBump = 2200.0;      // N*s/m under compression
  double damperRebound = 3200.0;   // N*s/m under extension (stiffer to stop pogo bounce)
  double bumpStopStart = 0.85;     // fraction of travel where the progressive bump stop starts
  double bumpStopK = 180000.0;     // N/m extra rate past the bump stop start
  double bumpStopDamp = 8000.0;    // N*s/m extra damping past the bump stop start
  double wheelInertiaKgM2 = 12.0;  // rotational inertia of wheel and hub
  bool steerable = false;
  TireSpec tire;
};

// Critical damping for one corner: c_crit = 2 sqrt(k m), where m is the corner mass.
inline double criticalDamping(double springK, double cornerMassKg) {
  if (!(springK > 0.0) || !(cornerMassKg > 0.0)) return 0.0;
  return 2.0 * std::sqrt(springK * cornerMassKg);
}
// Damping ratio zeta = c / c_crit.
inline double dampingRatio(double damper, double springK, double cornerMassKg) {
  const double critical = criticalDamping(springK, cornerMassKg);
  return critical > 1e-9 ? damper / critical : 0.0;
}

struct EngineTorquePoint {
  double rpm = 800.0, torqueNm = 0.0;
};

struct DrivetrainSpec {
  std::vector<EngineTorquePoint> torqueCurve;
  double idleRpm = 800.0, redlineRpm = 6500.0;
  // Index 0 is reverse. Indices 1..N are forward gears in order.
  std::vector<double> gearRatios;
  double finalDriveRatio = 3.7;
  std::vector<double> driveSplit;       // one per wheel, 0..1 torque share (FWD, RWD, AWD, 6x6)
  std::vector<double> brakeTorque;      // one per wheel, N*m at full service brake
  std::vector<double> handbrakeTorque;  // one per wheel, N*m at full handbrake (empty = rear/non-steered wheels)
  double engineBrakeTorque = 40.0;      // N*m at zero throttle
  double engineInertiaKgM2 = 0.22;
  double drivetrainEfficiency = 0.9;
  double shiftDelay = 0.35;             // s between automatic shifts
  double upshiftRpm = 5200.0;           // must exceed downshiftRpm (hysteresis gap)
  double downshiftRpm = 2600.0;
};

struct VehicleSpec {
  ChassisSpec chassis;
  std::vector<WheelSpec> wheels;
  DrivetrainSpec drivetrain;
};

// Ready-to-tune passenger car: two steered front wheels, rear-wheel drive and a rear handbrake.
VehicleSpec makePassengerCarSpec();

// Normalized controls. Keyboard, gamepad and tests fill the same struct.
struct VehicleControlInput {
  double throttle = 0.0;   // 0..1
  double brake = 0.0;      // 0..1
  double steer = 0.0;      // -1..1, +1 steers left
  double handbrake = 0.0;  // 0..1
  int gearRequest = 0;     // 0 automatic, -1 reverse, 1..N forward gear
};

// Planet-anchored chassis state. The anchor points to the centre of mass; velocity and angular velocity are
// body-local (+forward, +right, +up).
struct ChassisState {
  PlanetAnchor anchor;
  Quat orientation;
  Vec3 velocityLocal;
  Vec3 angularVelocityLocal;
};

struct WheelContact {
  bool grounded = false;
  double compression = 0.0;
  double compressionSpeed = 0.0;
  double normalForce = 0.0;
  double slipRatio = 0.0;
  double slipAngle = 0.0;
  double longitudinalForce = 0.0;  // tyre friction force along the wheel forward tangent, N
  double lateralForce = 0.0;       // tyre friction force along the wheel lateral tangent, N
  double rollingResistance = 0.0;  // N force magnitude
  double wheelAngularSpeed = 0.0;  // rad/s
  double steerAngle = 0.0;         // rad, + is left
  Vec3 contactPointPlanet;
  Vec3 contactNormalPlanet;
};

// Forces and torques in planet space and in the local tangent frame (+forward, +right, +up) at the anchor.
struct VehicleForces {
  Vec3 forcePlanet;
  Vec3 torquePlanet;
  Vec3 forceLocal;
  Vec3 torqueLocal;
};

// Static record kept while a parked vehicle sleeps, like placed log records: no live physics slot is used.
// Kinematic lane pose in double planet-space coordinates for Tier 1 traffic.
struct LanePose {
  Vec3 pointPlanetM;    // point on the lane centerline, metres from the planet centre
  Vec3 tangentPlanet;   // travel direction along the lane
  Vec3 upPlanet;        // local up; zero falls back to the radial from the planet centre
};
using LanePoseFn = LanePose (*)(double sMeters, void* userData);

struct VehicleStaticRecord {
  uint64_t id = 0;
  uint8_t body = 0;
  PlanetAnchor anchor;
  Quat orientation;
  bool valid = false;
};

class Vehicle {
 public:
  Vehicle() = default;
  explicit Vehicle(const VehicleSpec& spec);

  void setSpec(const VehicleSpec& spec);
  const VehicleSpec& spec() const { return spec_; }

  void reset(const PlanetAnchor& anchor, const Quat& orientation, uint64_t id = 0, int body = 0);
  void setFixedStep(double seconds);  // clamped to 120..240 Hz
  double fixedStep() const { return fixedStep_; }

  // Integrate frameDt in fixed substeps (default 1/120 s).
  VehicleForces step(const VehicleControlInput& control, const VehicleSurfaceQuery& surface, double gravityMps2,
                     double frameDt);
  // Same, with local gravity read from the surface query (WorldSurfaceQuery uses WorldAdapter / interior).
  VehicleForces step(const VehicleControlInput& control, const VehicleSurfaceQuery& surface, double frameDt);
  // One fixed substep, exposed for deterministic tests.
  VehicleForces substep(const VehicleControlInput& control, const VehicleSurfaceQuery& surface, double gravityMps2,
                        double dt);
  VehicleForces substep(const VehicleControlInput& control, const VehicleSurfaceQuery& surface, double dt);

  const ChassisState& state() const { return state_; }
  const VehicleForces& lastForces() const { return lastForces_; }
  const std::vector<WheelContact>& contacts() const { return contacts_; }
  const std::vector<double>& wheelSteerAngles() const { return wheelSteerAngles_; }

  void setVelocityLocal(Vec3 v) { state_.velocityLocal = v; }
  void setAngularVelocityLocal(Vec3 w) { state_.angularVelocityLocal = w; }

  uint64_t id() const { return id_; }
  int body() const { return body_; }
  bool asleep() const { return asleep_; }
  bool wake();
  // Player entry wakes a parked vehicle and clears its static record.
  bool enter() { return wake(); }
  // External bump or player entry: wakes the vehicle and applies a planet-space impulse at a planet-space offset
  // from the centre of mass.
  void bump(const Vec3& impulsePlanet, const Vec3& pointOffsetPlanet = {});
  const VehicleStaticRecord& parkedRecord() const { return parkedRecord_; }

  friend double stepKinematicAlongLane(Vehicle& vehicle, const VehicleSurfaceQuery& surface, double& sMeters,
                                       double speedMps, double dt, LanePoseFn sampleLane, void* userData);

  int gear() const { return gear_; }
  double engineRpm() const { return engineRpm_; }
  double steerAngle() const { return steerAngle_; }  // current base front steer angle, rad, + is left

 private:
  double gearRatio() const;
  double forwardGearCount() const;
  double engineTorqueAt(double rpm) const;
  void updateSteering(const VehicleControlInput& control, double dt);
  void updateGear(const VehicleControlInput& control, double forwardSpeed, double dt);
  bool inputActive(const VehicleControlInput& control) const;
  void rebuildContactStorage();

  VehicleSpec spec_;
  ChassisState state_;
  VehicleForces lastForces_;
  std::vector<WheelContact> contacts_;
  std::vector<double> wheelSteerAngles_;
  std::vector<double> wheelAngularSpeed_;
  std::vector<double> prevCompression_;
  std::vector<char> prevCompressionValid_;
  std::vector<double> relaxedSlipLong_;
  std::vector<double> relaxedSlipLat_;
  double steerAngle_ = 0.0;
  int gear_ = 1;
  double engineRpm_ = 800.0;
  double shiftTimer_ = 0.0;
  double accumulator_ = 0.0;
  double fixedStep_ = 1.0 / 120.0;
  bool asleep_ = false;
  double sleepTimer_ = 0.0;
  uint64_t id_ = 0;
  int body_ = 0;
  VehicleStaticRecord parkedRecord_;
};

// Keeps active vehicles in the 224 live slots and parked, asleep vehicles in compact static records.
// A parked vehicle uses no live slot; entering or bumping it takes a free slot before it simulates again.
class VehicleFleet {
 public:
  static constexpr size_t MaxLiveSlots = 224;

  bool add(Vehicle& vehicle);
  bool remove(uint64_t id);
  size_t sync();
  Vehicle* enter(uint64_t id);
  Vehicle* bump(uint64_t id, const Vec3& impulsePlanet, const Vec3& pointOffsetPlanet = {});
  Vehicle* find(uint64_t id) const;
  const std::vector<Vehicle*>& liveVehicles() const { return live_; }
  const std::vector<VehicleStaticRecord>& parkedRecords() const { return parked_; }
  size_t liveSlotCount() const { return live_.size(); }
  size_t parkedCount() const { return parked_.size(); }

 private:
  bool hasLive(const Vehicle* vehicle) const;
  void removeLive(const Vehicle* vehicle);
  void updateRecord(const Vehicle& vehicle);

  std::vector<Vehicle*> vehicles_;
  std::vector<Vehicle*> live_;
  std::vector<VehicleStaticRecord> parked_;
};

// ---- water vessels: shared submerged hull physics and per-craft propulsion ----
struct WaterSample {
  bool valid = false;
  double height = 0.0;                 // water surface height over sea at the sampled point
  Vec3 normalPlanet{ 0, 0, 1 };        // unit surface normal pointing out of the water
  Vec3 velocityPlanet;                 // orbital water particle velocity in planet space
};

// Water surface query. Return constant height and zero velocity for flat water; wave queries vary with time.
class WaterQuery {
 public:
  virtual ~WaterQuery() = default;
  virtual double planetRadius() const = 0;
  virtual bool sampleWater(const PlanetAnchor& point, double timeSeconds, WaterSample& sample) const = 0;
  virtual double localGravityMps2(const PlanetAnchor&) const { return StandardGravityMps2; }
};

class FlatWaterQuery final : public WaterQuery {
 public:
  explicit FlatWaterQuery(double radiusMeters = 600000.0, double meanHeightMeters = 0.0,
                          double gravityMps2 = StandardGravityMps2);
  double planetRadius() const override { return radiusMeters; }
  bool sampleWater(const PlanetAnchor& point, double timeSeconds, WaterSample& sample) const override;
  double localGravityMps2(const PlanetAnchor&) const override { return gravityMps2; }

  double radiusMeters = 600000.0;
  double meanHeightMeters = 0.0;
  double gravityMps2 = StandardGravityMps2;
};

// Simple analytic swell on a sphere. Set amplitudeMeters to zero for flat water with a wave-capable query.
class WaveWaterQuery final : public WaterQuery {
 public:
  explicit WaveWaterQuery(double radiusMeters = 600000.0, double meanHeightMeters = 0.0,
                          double amplitudeMeters = 0.25, double wavelengthMeters = 24.0,
                          double periodSeconds = 4.0, double gravityMps2 = StandardGravityMps2);
  double planetRadius() const override { return radiusMeters; }
  bool sampleWater(const PlanetAnchor& point, double timeSeconds, WaterSample& sample) const override;
  double localGravityMps2(const PlanetAnchor&) const override { return gravityMps2; }

  double radiusMeters = 600000.0;
  double meanHeightMeters = 0.0;
  double amplitudeMeters = 0.25;
  double wavelengthMeters = 24.0;
  double periodSeconds = 4.0;
  double gravityMps2 = StandardGravityMps2;
};

// Water query backed by the sandbox world. The sea covers the low ground of WorldAdapter::groundHeight, planet radius and
// local gravity come from the world, and wave trains use that gravity for deep-water dispersion and fade over shallows.
// Set waveHeightFactor to zero for a level sea that still follows the world's coastline and gravity.
class WorldWaterQuery final : public WaterQuery {
 public:
  explicit WorldWaterQuery(const WorldAdapter& world, double waveHeightFactor = 1.0,
                          double meanHeightMeters = 0.0, double gravityDepth = 0.0);
  double planetRadius() const override;
  bool sampleWater(const PlanetAnchor& point, double timeSeconds, WaterSample& sample) const override;
  double localGravityMps2(const PlanetAnchor& anchor) const override;

  double waveHeightFactor = 1.0;  // 0 level sea, 1 normal swell
  double meanHeightMeters = 0.0;  // sea level over the adapter's zero height
  double gravityDepth = 0.0;      // 0 = adapter surface gravity; >0 = interior depth
  // Wind and nearby storm fields. Wind speed raises wave height and steepness with a fetch-limited
  // Beaufort-like curve; a nearby storm (hurricane/typhoon/tornado) adds a local raised sea and chop.
  void setWindMps(double windMps);
  void setStorm(const Vec3& centerPlanet, double radiusMeters, double strength);
  void clearStorm();
  double windMps = 0.0;
  double stormStrength = 0.0;
  Vec3 stormCenterPlanet{};
  double stormRadiusMeters = 0.0;

 private:
  const WorldAdapter& world_;
};

enum class VesselType : uint8_t { Boat = 0, Kayak = 1, JetSki = 2 };

struct HullTriangle {
  uint32_t a = 0, b = 0, c = 0;
};

struct HullSpec {
  double massKg = 800.0;
  double Ixx = 600.0, Iyy = 2200.0, Izz = 1800.0;  // body inertia about +forward, +right, +up
  Vec3 comLocal{ 0, 0, -0.1 };                      // nominal centre of mass relative hull reference origin
  std::vector<Vec3> verticesLocal;                  // closed hull mesh, local +x forward, +y right, +z up
  std::vector<HullTriangle> triangles;              // outward-wound triangles
  double waterDensityKgM3 = 1025.0;                 // 1000 fresh, 1025 salt
  double pressureDragCd = 1.0;                      // normal flow moving into water
  double suctionDragCd = 0.15;                      // normal flow pulling out of water
  double skinDragCd = 0.015;                        // tangential skin friction
  double planingLiftCl = 0.6;                       // lift on angled bottom faces
  double slammingCoeff = 0.5;                       // wave-slam impact coefficient
  double hullSpeedMps = 0.0;                        // 0 disables hull-speed wave-making drag
  double waveMakingCdA = 0.0;                       // m^2 at hull speed
  double forwardDragCdA = 0.0;                      // extra directional drag along hull forward, m^2
  double sideDragCdA = 0.0;                         // extra directional drag sideways, m^2
  double linearWaterDamping = 100.0;                // N*s/m at full submersion
  double angularWaterDamping = 180.0;               // N*m*s/rad at full submersion
  double sleepDelay = 1.0;                          // s settled before a floating vessel becomes a static record
  double sleepSpeed = 0.05;                         // m/s
  double sleepAngularSpeed = 0.05;                  // rad/s
};

struct BoatSpec {
  Vec3 propLocal{ -1.5, 0.0, -0.35 };  // outboard or propeller position relative hull origin
  double maxPropThrustN = 5200.0;
  double maxRudderRad = 0.55;
  double propWashSpeedMps = 4.5;       // extra wash flow at full throttle
  double rudderAreaM2 = 0.25;
  double rudderClSlope = 1.5;
};

struct KayakSpec {
  Vec3 bladeRestLocal{ 0.0, 0.0, -0.15 };  // paddle blade reference position relative hull origin
  double bladeAreaM2 = 0.06;
  double bladeDragCd = 1.2;
  double bladeSweepLengthM = 0.45;         // fore-and-aft stroke sweep
  double bladeSpeedMps = 2.5;              // target blade speed through water
  double bladeSideOffsetM = 0.42;          // lateral blade lever arm at full steer
  double paddleCadenceRadPerSec = 2.4;
};

struct JetSkiSpec {
  Vec3 intakeLocal{ -0.45, 0.0, -0.28 };  // pump intake grate relative hull origin
  Vec3 nozzleLocal{ -1.15, 0.0, -0.35 };  // jet exit nozzle relative hull origin
  double nozzleAreaM2 = 0.008;
  double maxExitSpeedMps = 18.0;
  double maxNozzleRad = 0.55;
  double maxRiderLeanM = 0.22;            // lateral centre-of-mass shift at full steer
  double riderLeanRate = 8.0;             // 1/s response to steer
  double idleRpm = 1200.0;
  double redlineRpm = 8500.0;
  double rpmResponse = 4.0;               // 1/s genset response
};

struct VesselSpec {
  VesselType type = VesselType::Boat;
  HullSpec hull;
  BoatSpec boat;
  KayakSpec kayak;
  JetSkiSpec jetSki;
};

// Ready-to-tune presets. makeDisplacementBoatSpec removes planing lift and adds hull-speed drag.
VesselSpec makeBoatSpec();
VesselSpec makeDisplacementBoatSpec();
VesselSpec makeKayakSpec();
VesselSpec makeJetSkiSpec();

struct VesselControlInput {
  double throttle = 0.0;   // 0..1
  double brake = 0.0;      // 0..1 water brake
  double steer = 0.0;      // -1..1, +1 steers left
  bool strokeActive = false;  // kayak paddle power phase
};

struct VesselState {
  PlanetAnchor anchor;  // centre of mass; double planet anchor
  Quat orientation;     // body-to-planet quaternion
  Vec3 velocityLocal;   // body-local linear velocity (+forward, +right, +up)
  Vec3 angularVelocityLocal;
};

struct VesselForces {
  Vec3 forcePlanet, torquePlanet;
  Vec3 forceLocal, torqueLocal;
  double buoyancyForceN = 0.0;
  double dragForceN = 0.0;
  double slammingForceN = 0.0;
  double planingLiftN = 0.0;
  double propulsionForceN = 0.0;
  double submergedAreaM2 = 0.0;
  double submergedFraction = 0.0;
  double rightingArmM = 0.0;
};

// Static record kept while a floating, settled vessel sleeps: it uses no live physics slot.
struct VesselStaticRecord {
  uint64_t id = 0;
  uint8_t body = 0;
  PlanetAnchor anchor;
  Quat orientation;
  bool valid = false;
};

class Vessel {
 public:
  Vessel() = default;
  explicit Vessel(const VesselSpec& spec);

  void setSpec(const VesselSpec& spec);
  const VesselSpec& spec() const { return spec_; }
  void reset(const PlanetAnchor& anchor, const Quat& orientation, uint64_t id = 0, int body = 0);
  void setFixedStep(double seconds);
  double fixedStep() const { return fixedStep_; }

  VesselForces step(const VesselControlInput& control, const WaterQuery& water, double frameDt);
  VesselForces step(const VesselControlInput& control, const WaterQuery& water, double gravityMps2, double frameDt);
  VesselForces substep(const VesselControlInput& control, const WaterQuery& water, double dt);
  VesselForces substep(const VesselControlInput& control, const WaterQuery& water, double gravityMps2, double dt);

  const VesselState& state() const { return state_; }
  const VesselForces& lastForces() const { return lastForces_; }
  void setVelocityLocal(Vec3 v) { state_.velocityLocal = v; }
  void setAngularVelocityLocal(Vec3 w) { state_.angularVelocityLocal = w; }
  Vec3 comLocal() const { return dynamicComLocal_; }
  double engineRpm() const { return engineRpm_; }
  bool jetIntakeSubmerged() const { return jetIntakeSubmerged_; }
  uint64_t id() const { return id_; }
  int body() const { return body_; }
  bool asleep() const { return asleep_; }
  bool wake();
  // Player entry wakes a parked vessel and clears its static record.
  bool enter() { return wake(); }
  // External bump or player entry: wakes the vessel and applies a planet-space impulse at a planet-space offset
  // from the centre of mass.
  void bump(const Vec3& impulsePlanet, const Vec3& pointOffsetPlanet = {});
  const VesselStaticRecord& parkedRecord() const { return parkedRecord_; }

 private:
  bool inputActive(const VesselControlInput& control) const;
  void rebuildHullData();
  void updateRiderLean(double steer, double dt);
  VesselForces integrate(double dt);

  VesselSpec spec_;
  VesselState state_;
  VesselForces lastForces_;
  Vec3 dynamicComLocal_;
  Vec3 riderLeanLocal_;
  std::vector<double> prevSubmergedArea_;
  std::vector<char> prevSubmergedValid_;
  double hullSurfaceAreaM2_ = 0.0;
  double timeSeconds_ = 0.0;
  double accumulator_ = 0.0;
  double fixedStep_ = 1.0 / 120.0;
  double paddlePhase_ = 1.5707963267948966;
  double engineRpm_ = 1200.0;
  bool jetIntakeSubmerged_ = false;
  bool asleep_ = false;
  double sleepTimer_ = 0.0;
  uint64_t id_ = 0;
  int body_ = 0;
  VesselStaticRecord parkedRecord_;
};

// Keeps active vessels in the 224 live slots and parked, asleep vessels in compact static records.
// A parked vessel uses no live slot; entering or bumping it takes a free slot before it simulates again.
class VesselFleet {
 public:
  static constexpr size_t MaxLiveSlots = 224;

  bool add(Vessel& vessel);
  bool remove(uint64_t id);
  size_t sync();
  Vessel* enter(uint64_t id);
  Vessel* bump(uint64_t id, const Vec3& impulsePlanet, const Vec3& pointOffsetPlanet = {});
  Vessel* find(uint64_t id) const;
  const std::vector<Vessel*>& liveVessels() const { return live_; }
  const std::vector<VesselStaticRecord>& parkedRecords() const { return parked_; }
  size_t liveSlotCount() const { return live_.size(); }
  size_t parkedCount() const { return parked_.size(); }

 private:
  bool hasLive(const Vessel* vessel) const;
  void removeLive(const Vessel* vessel);
  void updateRecord(const Vessel& vessel);

  std::vector<Vessel*> vessels_;
  std::vector<Vessel*> live_;
  std::vector<VesselStaticRecord> parked_;
};

// Small playable demo: one boat, one kayak and one jet ski near open water. The active vessel takes the input,
// the others float idle, and the fleet keeps live slots in sync with vessel sleep.
// Finds the nearest open-water surface within the search radius of `near` and returns its planet direction.
bool findOpenWater(const WorldAdapter& world, const WaterQuery& water, const PlanetAnchor& near, PlanetAnchor& out,
                   double timeSeconds = 0.0);

class VesselDemo {
 public:
  static constexpr int Count = 3;

  VesselDemo();
  const VesselSpec& spec(int index) const;
  Vessel& vessel(int index);
  const Vessel& vessel(int index) const;
  int activeIndex() const { return active_; }
  void select(int index);
  Vessel& activeVessel();
  const Vessel& activeVessel() const;
  VesselFleet& fleet() { return fleet_; }
  const VesselFleet& fleet() const { return fleet_; }
  // Finds adjacent deep water near the supplied anchor, resets all three vessels there in a loose row, and clears
  // the fleet. Returns false when no open water is found within the search radius.
  bool spawnNear(const WorldAdapter& world, const WaterQuery& water, const PlanetAnchor& near,
                 double timeSeconds = 0.0);
  // Steps the active vessel with input and the other two with idle controls, then syncs the fleet.
  void step(const VesselControlInput& input, const WaterQuery& water, double dt);

 private:
  VesselSpec specs_[Count];
  Vessel vessels_[Count];
  VesselFleet fleet_;
  int active_ = 0;
  uint64_t nextId_ = 1;
};

// Advances a Tier 1 vehicle along a lane centerline at speedMps for dt seconds. Updates sMeters and the vehicle's
// double planet anchor, orientation and body-local velocity, and returns the new arc length. No wheel forces run.
double stepKinematicAlongLane(Vehicle& vehicle, const VehicleSurfaceQuery& surface, double& sMeters, double speedMps,
                              double dt, LanePoseFn sampleLane, void* userData);

}  // namespace sandbox::vehicle

// Engine bridge headers: app.cpp includes vehicle.h at global scope, so the weather-event declarations are
// available inside the engine include namespace without changing the protected app.cpp include list.
#include "weather_events.h"
