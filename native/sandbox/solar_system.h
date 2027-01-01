// Real Solar System model around the home planet. All state and orbital elements are double precision in SI units.
// Positions are propagated analytically with Kepler's equation from J2000.0 (JD 2451545.0), never integrated
// frame by frame. The renderer subtracts a double camera position before casting chart-relative coordinates to float.
//
// Reference tables:
//  * Planets: JPL Solar System Dynamics, "Approximate Positions of the Planets", Table 1 (1800 AD - 2050 AD),
//    with J2000 mean ecliptic/equinox elements and secular rates per Julian century.
//  * Small bodies: JPL Horizons osculating heliocentric elements at JD 2451545.0 TDB, with published mean motion.
//  * Major moons: JPL "Planetary Satellite Mean Elements" (epoch 2000-01-01.5 TDB) and "Planetary Satellite
//    Physical Parameters". Moon phases are anchored to JPL Horizons J2000 vectors because the mean-element table
//    explicitly warns that it is not an ephemeris. Regular moons use the local Laplace plane pole (ICRF R.A., Dec.);
//    close moons advance apsis and node linearly using the published P_apsis and P_node periods.
//  * Statistical belts: seeded proper-element distributions; a handful of hero bodies are tracked individually.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace sandbox::solar {

// Exact IAU 2012 astronomical unit, metres.
inline constexpr double AU = 149597870700.0;
inline constexpr double DAY = 86400.0;
inline constexpr double YEAR = 365.25 * DAY;
inline constexpr double PI = 3.14159265358979323846;
inline constexpr double DEG = PI / 180.0;
inline constexpr double JD_J2000 = 2451545.0;
// 2000-01-01 12:00:00 UTC in Unix seconds (the TT/UTC offset is below one minute and not relevant to this model).
inline constexpr double J2000_UNIX_S = 946728000.0;
inline constexpr double OBLIQUITY_J2000_RAD = 23.439291111 * DEG;
inline constexpr double SPEED_OF_LIGHT_MPS = 299792458.0;

constexpr double julianDate(double secondsSinceJ2000) { return JD_J2000 + secondsSinceJ2000 / DAY; }
constexpr double secondsSinceJ2000(double julianDate) { return (julianDate - JD_J2000) * DAY; }
constexpr double secondsSinceJ2000FromUnix(double unixSeconds) { return unixSeconds - J2000_UNIX_S; }

struct Vec3d {
  double x = 0, y = 0, z = 0;
};

inline Vec3d operator+(Vec3d a, Vec3d b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
inline Vec3d operator-(Vec3d a, Vec3d b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
inline Vec3d operator*(Vec3d a, double s) { return { a.x * s, a.y * s, a.z * s }; }
inline Vec3d operator/(Vec3d a, double s) { return { a.x / s, a.y / s, a.z / s }; }
inline Vec3d operator-(Vec3d a) { return { -a.x, -a.y, -a.z }; }

inline double dot(Vec3d a, Vec3d b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline double length(Vec3d a) { return std::sqrt(dot(a, a)); }
inline Vec3d cross(Vec3d a, Vec3d b) {
  return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}
inline Vec3d unit(Vec3d a) {
  const double l = length(a);
  return l > 0.0 ? a / l : Vec3d{};
}

// Sun through Neptune keep their historical indices so existing callers and saves stay valid.
// Dwarf/hero bodies and major moons are appended after Neptune.
enum class Body : int {
  Sun = 0,
  Mercury,
  Venus,
  Earth,
  Moon,
  Mars,
  Jupiter,
  Saturn,
  Uranus,
  Neptune,
  Pluto,
  Ceres,
  Eris,
  Haumea,
  Makemake,
  Phobos,
  Deimos,
  Io,
  Europa,
  Ganymede,
  Callisto,
  Mimas,
  Enceladus,
  Tethys,
  Dione,
  Rhea,
  Titan,
  Iapetus,
  Miranda,
  Ariel,
  Umbriel,
  Titania,
  Oberon,
  Triton,
  Charon,
  Vesta,
  Pallas,
  Hygiea,
  Count
};
inline constexpr int BODY_COUNT = static_cast<int>(Body::Count);

enum class MoonFrame : int {
  Ecliptic = 0,   // elements already referred to the J2000 ecliptic
  Laplace = 1,    // local Laplace plane from the per-satellite pole
  Equatorial = 2  // parent equatorial plane (pole supplied by parent ephemeris)
};

struct Atmosphere {
  bool present = false;
  const char* composition = "";
  double surfacePressurePa = 0.0;
  double scaleHeightM = 0.0;
  double meanMolarMassKgMol = 0.0;
};

struct Elements {
  const char* name = "";
  Body parent = Body::Sun;
  double semiMajorAxisM = 0;       // metres; zero for the Sun
  double eccentricity = 0;
  double inclinationRad = 0;
  double longitudeAscendingNodeRad = 0;  // Omega
  double argumentOfPeriapsisRad = 0;     // omega
  double meanAnomalyJ2000Rad = 0;        // M0
  double radiusM = 0;                    // equatorial/mean radius
  double polarRadiusM = 0;               // polar radius (oblate bodies such as Saturn)
  double muM3S2 = 0;                     // G * M from the catalog (system GM for planets with satellites)
  double bareMuM3S2 = 0;                 // physical body GM used for surface gravity/Hill sphere
  double systemMuM3S2 = 0;               // GM used for heliocentric/parent mean motion (no moon double count)
  bool gmIncludesSatellites = false;     // true when muM3S2 is a planet-plus-satellites system GM
  double axialTiltRad = 0;               // obliquity
  double siderealSpinPeriodS = 0;        // negative for retrograde spin
  double albedo = 0;                     // geometric albedo for point/albedo rendering

  // Secular/precession rates. Zero for fixed J2000 epochs and for the Sun.
  double semiMajorAxisRateMPerS = 0;
  double eccentricityRatePerS = 0;
  double inclinationRateRadS = 0;
  double argumentOfPeriapsisRateRadS = 0;
  double longitudeAscendingNodeRateRadS = 0;
  double meanMotionRadS = 0;  // if > 0, overrides sqrt(mu/a^3)

  // Close-moon precession periods (seconds), zero when not applicable.
  double apsidalPrecessionPeriodS = 0;
  double nodalPrecessionPeriodS = 0;
  bool retrogradePrecession = false;

  MoonFrame moonFrame = MoonFrame::Ecliptic;
  double laplacePoleRaRad = 0;
  double laplacePoleDecRad = 0;
  Atmosphere atmosphere;
};

struct BodyState {
  Body body = Body::Sun;
  bool valid = false;
  Vec3d heliocentricM;       // double metres in the J2000 ecliptic frame
  Vec3d parentRelativeM;      // double metres from its parent
  Vec3d velocityMps;          // double metres per second in the J2000 ecliptic frame
  Vec3d spinAxis;             // unit north pole in the J2000 ecliptic frame
  double semiMajorAxisM = 0;
  double orbitalRadiusM = 0;
  double radiusM = 0;
  double polarRadiusM = 0;
  double muM3S2 = 0;          // bare-body GM used by patched-conic gravity
  double systemMuM3S2 = 0;    // catalog/system GM
  double albedo = 0;
  double hillRadiusM = 0;     // patched-conic sphere of influence round the parent
  double meanAnomalyRad = 0;
  double eccentricAnomalyRad = 0;
  double trueAnomalyRad = 0;
  double spinAngleRad = 0;
};

// Table and helpers: names, parents, J2000 orbital elements, physical constants.
const Elements& elements(Body body);
int bodyIndex(const char* name);  // -1 when the name is unknown
const char* bodyName(Body body);
inline double motionMu(const Elements& e) { return e.systemMuM3S2 > 0.0 ? e.systemMuM3S2 : e.muM3S2; }

// Solve M = E - e sin(E) with Newton-Raphson; six iterations by default.
double solveKepler(double meanAnomalyRad, double eccentricity, int iterations = 6);

// Evaluate one body's parent-relative Kepler ellipse at seconds since J2000. Returns double SI metres and m/s.
// This helper uses the unscaled elements; SolarSystem applies planetScale to the result.
struct OrbitEvaluation {
  Vec3d relativeM;
  Vec3d velocityMps;
  double meanAnomalyRad = 0;
  double eccentricAnomalyRad = 0;
  double trueAnomalyRad = 0;
  double radiusM = 0;
  double semiMajorAxisM = 0;
  double eccentricity = 0;
  double inclinationRad = 0;
  double longitudeAscendingNodeRad = 0;
  double argumentOfPeriapsisRad = 0;
};
OrbitEvaluation evaluateOrbit(Body body, double secondsSinceJ2000);

// Celestial mechanics for the whole system: one scale multiplier for lengths and radii, time in seconds since J2000.
class SolarSystem {
 public:
  // 1.0 = true 1:1 radii and distances. A smaller value keeps the same geometry and speeds travel between worlds.
  void setPlanetScale(double scale);
  double planetScale() const { return scale_; }

  void setTimeSeconds(double secondsSinceJ2000) { timeS_ = secondsSinceJ2000; }
  double timeSeconds() const { return timeS_; }
  void setJulianDate(double jd) { timeS_ = sandbox::solar::secondsSinceJ2000(jd); }
  double julianDate() const { return sandbox::solar::julianDate(timeS_); }

  // Parent-relative and heliocentric state of one body at secondsSinceJ2000.
  BodyState state(Body body, double secondsSinceJ2000) const;
  std::array<BodyState, BODY_COUNT> states(double secondsSinceJ2000) const;
  std::array<BodyState, BODY_COUNT> currentStates() const { return states(timeS_); }

  // Patched conic: inside a body's Hill sphere use that body's gravity, otherwise the Sun's.
  Body dominantBody(Vec3d heliocentricPositionM, double secondsSinceJ2000) const;
  Vec3d gravity(Vec3d heliocentricPositionM, double secondsSinceJ2000, Body* around = nullptr) const;

  // Angular radius seen from an observer in heliocentric double coordinates.
  static double angularRadiusRad(const BodyState& body, Vec3d observerHeliocentricM);
  // Apparent width in pixels for a vertical field of view of 2 * atan(1 / fy) and resY pixels.
  static double angularDiameterPx(const BodyState& body, Vec3d observerHeliocentricM, double fy, double resY);
  // Irradiance relative to Earth at 1 AU, from the heliocentric distance of the body in the table's AU.
  static double irradianceRelative(const Elements& elements, double heliocentricRadiusM);

 private:
  double scale_ = 1.0;
  double timeS_ = 0.0;
};

// 1 / r_AU^2 for a heliocentric distance in metres.
inline double inverseSquareSolarFlux(double heliocentricRadiusM) {
  const double au = heliocentricRadiusM / AU;
  return au > 0.0 ? 1.0 / (au * au) : 0.0;
}

// -------------------------------------------------------------------------------------------------------------
// Statistical small-body populations. Hero small bodies (Ceres, Vesta, Pallas, Hygiea, Pluto, Eris, Haumea,
// Makemake) are tracked in the Body table above; the remaining millions are represented by deterministic seeded
// proper-element samples that are cheap to evaluate on demand instead of stored as individual orbit objects.
// -------------------------------------------------------------------------------------------------------------
enum class BeltPopulation : int {
  MainInner = 0,     // 2.1 - 2.5 AU
  MainMiddle,        // 2.5 - 2.8 AU
  MainOuter,         // 2.8 - 3.3 AU
  Hungaria,          // 1.78 - 2.0 AU, high inclination
  Cybele,            // 3.3 - 3.7 AU
  Hilda,             // 3.9 - 4.2 AU, 3:2 resonance with Jupiter
  JupiterL4,         // 60 deg ahead of Jupiter
  JupiterL5,         // 60 deg behind Jupiter
  KuiperCold,        // 42 - 48 AU, low e/i classical belt
  KuiperHot,         // 42 - 48 AU, excited classical belt
  Plutino,           // 2:3 Neptune resonance near 39.4 AU
  HaumeaFamily,      // collisional family clustered near Haumea's orbit
  ScatteredDisk,     // high-eccentricity trans-Neptunian population
  Count
};
inline constexpr int BELT_POPULATION_COUNT = static_cast<int>(BeltPopulation::Count);

const char* beltPopulationName(BeltPopulation population);
int beltPopulationIndex(const char* name);

// Taxonomies for statistically sampled small bodies. Albedo ranges follow the standard C/S/M/TNO groups.
enum class TaxonomyClass : int { C = 0, S, M, IcyTNO };
const char* taxonomyName(TaxonomyClass taxonomy);

struct BeltBodySample {
  std::uint64_t id = 0;
  BeltPopulation population = BeltPopulation::MainInner;
  double semiMajorAxisM = 0;
  double eccentricity = 0;
  double inclinationRad = 0;
  double longitudeAscendingNodeRad = 0;
  double argumentOfPeriapsisRad = 0;
  double meanAnomalyRad = 0;
  double meanMotionRadS = 0;
  double epochS = 0;                 // time at which meanAnomalyRad was sampled
  double radiusM = 0;
  double albedo = 0;                 // geometric V-band albedo p_V drawn from the taxonomy group
  TaxonomyClass taxonomy = TaxonomyClass::C;
  double slopeG = 0.15;              // H,G slope parameter (0.15 when unmeasured)
  double absoluteMagnitudeH = 0;     // derived once from diameter and p_V
  Vec3d heliocentricM;
  Vec3d velocityMps;
};

// Shared two-parameter (H, G) photometry law for statistically sampled asteroids and TNOs.
double absoluteMagnitudeHFromDiameter(double diameterKm, double geometricAlbedo);
double hgPhaseFunctionMag(double phaseAngleRad, double slopeG);
double hgApparentVMag(double absoluteH, double slopeG, double heliocentricAu, double observerDistanceAu,
                      double phaseAngleRad);

// Deterministic sample: same population/index/time always yields the same body. Index is the population member
// number, so a renderer can draw a sparse camera-bubble subset without allocating the full population.
BeltBodySample sampleBeltBody(BeltPopulation population, std::uint64_t index, double secondsSinceJ2000);
std::vector<BeltBodySample> sampleBelt(BeltPopulation population, int count, double secondsSinceJ2000);

// Real structure helpers used by the sampler and tests.
double mainBeltDensityWeight(double semiMajorAxisAU);  // 0 inside Kirkwood gaps
bool isKirkwoodGap(double semiMajorAxisAU);

// Tiny outer irregular moons are not spherical worlds and are not given full body entries. They are stored as a
// lightweight named catalog in their parent's ecliptic frame (JPL mean elements), with a deterministic seed id.
// This includes the prograde Himalia/Gallic groups and the retrograde Pasiphae/Carme/Ananke, Phoebe-like,
// Sycorax and Halimede families around Jupiter, Saturn, Uranus and Neptune.
struct IrregularMoon {
  const char* name = "";
  Body parent = Body::Jupiter;
  std::uint64_t seed = 0;
  double semiMajorAxisM = 0;
  double eccentricity = 0;
  double inclinationRad = 0;
  double nodeRad = 0;
  double argumentOfPeriapsisRad = 0;
  double meanAnomalyJ2000Rad = 0;
  double periodS = 0;
  double radiusM = 0;
  double albedo = 0.06;
  bool retrograde = false;
};

const std::vector<IrregularMoon>& irregularMoons();

struct IrregularMoonState {
  bool valid = false;
  std::uint64_t seed = 0;
  Body parent = Body::Jupiter;
  Vec3d parentRelativeM;
  Vec3d heliocentricM;
  Vec3d velocityMps;
};

// Lightweight point propagation from the catalog; scale follows SolarSystem::planetScale().
IrregularMoonState irregularMoonState(std::size_t catalogIndex, double secondsSinceJ2000, double planetScale = 1.0);

// -------------------------------------------------------------------------------------------------------------
// Photometry. Individually tracked planets and major moons use empirical phase curves (Mallama & Hilton 2018 for
// the planets, and body-specific empirical V(1,0)+5log10(r*delta)+phase laws for the major moons). Statistically
// sampled belt rocks and individually tracked small bodies share the two-parameter (H, G) law above.
// -------------------------------------------------------------------------------------------------------------
struct SaturnRingZone {
  const char* name = "";
  double innerRadiusKm = 0;
  double outerRadiusKm = 0;
  double opticalDepthMin = 0;
  double opticalDepthMax = 0;
  double albedo = 0;
};

// NASA Saturnian Rings Fact Sheet: C, B, Cassini Division and A rings.
const std::array<SaturnRingZone, 4>& saturnRingZones();

double saturnIceOppositionSurge(double phaseAngleRad);
double saturnRingFluxRatio(double phaseAngleRad, double ringTiltRad);
double saturnRingTiltRad(const Vec3d& saturnHelioEcl, const Vec3d& observerHelioEcl, double secondsSinceJ2000);

struct PhaseCurveParameters {
  const char* model = "";
  double v10 = 0;                    // V at r = delta = 1 AU, alpha = 0 (or H for H,G bodies)
  double linearMagPerDeg = 0;        // empirical satellite phase slope
  double quadraticMagPerDeg2 = 0;
  double oppositionSurgeMag = 0;
  double oppositionWidthDeg = 0;
  double geometricAlbedo = 0;
  double slopeG = 0.15;
};

// Every tracked body has an explicit phase curve; planets use the published Mallama & Hilton piecewise laws.
PhaseCurveParameters phaseCurveParameters(Body body);

struct Photometry {
  bool valid = false;
  Body body = Body::Sun;
  double secondsObs = 0;
  double secondsEmit = 0;
  double retardedLightTimeS = 0;
  double heliocentricDistanceAu = 0;
  double observerDistanceAu = 0;
  double phaseAngleRad = 0;
  double geometricAlbedo = 0;
  double slopeG = 0.15;
  double absoluteMagnitudeH = 0;     // H for H,G bodies; V(1,0) for empirical curves
  double distanceFactorMag = 0;      // 5 log10(r * delta)
  double phaseFunctionMag = 0;
  double vMag = 0;                   // apparent Johnson V from the given observer
  double globeVMag = 0;              // Saturn globe-only magnitude when applicable
  double ringBoostMag = 0;           // Saturn ring brightening (positive magnitude difference)
  double ringFluxRatio = 0;
  double ringTiltRad = 0;
  double ringOpenness = 0;
  double ringOppositionSurge = 1.0;
  double subEarthLongitudeRad = 0;   // Mars west planetographic longitude
  double subSolarLongitudeRad = 0;
  double effectiveLongitudeRad = 0;
  double marsSeasonLdeg = 0;
  double subEarthLatitudeRad = 0;    // Uranus planetographic latitude (Saturn geocentric)
  double subSolarLatitudeRad = 0;
  Vec3d heliocentricEmitM;
  Vec3d observerHelioM;
};

// Apparent V magnitude as seen from Earth at secondsObs, using retarded target state t_emit = t_obs - delta / c.
Photometry apparentPhotometryFromEarth(Body body, double secondsObs, bool useRetardedTime = true);
Photometry apparentPhotometryFromObserver(Body body, Vec3d observerHelioM, double secondsObs,
                                          bool useRetardedTime = true);
double apparentVMagnitudeFromEarth(Body body, double secondsObs, bool useRetardedTime = true);

// H,G apparent V of a sampled belt body from an observer, with retarded emission time.
struct BeltPhotometry {
  bool valid = false;
  double secondsEmit = 0;
  double phaseAngleRad = 0;
  double heliocentricDistanceAu = 0;
  double observerDistanceAu = 0;
  double phaseFunctionMag = 0;
  double vMag = 0;
};
BeltPhotometry beltBodyPhotometry(const BeltBodySample& sample, Vec3d observerHelioM, double secondsObs,
                                  bool useRetardedTime = true);

// Integrated unresolved belt flux accumulated into one faint ecliptic/zodiacal sky glow (never dropped and never
// drawn as millions of bright stars). Sampling is deterministic and matched to estimated population counts.
struct BeltSkyGlow {
  double totalFlux = 0;              // relative flux in zero-magnitude units
  double totalVMag = 0;              // integrated apparent V
  double surfaceBrightnessMagArcsec2 = 0;
  double mainBeltFlux = 0;
  double kuiperFlux = 0;
  double shaderIntensity = 0;        // small linear weight for the sky shader
};
BeltSkyGlow beltSkyGlow(Vec3d observerHelioM, double secondsSinceJ2000);

}  // namespace sandbox::solar
