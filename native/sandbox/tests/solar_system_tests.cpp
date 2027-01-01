// CTest target for the double-precision Solar System model.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "horizons_reference.h"
#include "planet_parameters.h"
#include "solar_system.h"
#include "space_flight.h"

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

bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }

}  // namespace

int main() {
  using namespace sandbox::solar;
  check(AU == 149597870700.0, "IAU 2012 AU is exact");
  check(JD_J2000 == 2451545.0, "J2000 epoch is JD 2451545.0");
  check(near(secondsSinceJ2000(julianDate(1234.5)), 1234.5, 1e-5), "Julian date round trip");
  check(near(julianDate(0.0), 2451545.0, 0.0), "t=0 is J2000");
  check(near(secondsSinceJ2000FromUnix(J2000_UNIX_S), 0.0, 0.0), "Unix J2000 conversion");

  const Elements& sun = elements(Body::Sun);
  check(near(sun.muM3S2, 132712440017.987e9, 1.0) && near(sun.radiusM, 696340000.0, 0.0), "Sun constants");
  const Elements& earth = elements(Body::Earth);
  check(near(earth.semiMajorAxisM, 1.00000261 * AU, 1.0) && near(earth.eccentricity, 0.01671123, 1e-12),
        "Earth/EMB J2000 elements");
  check(near(earth.muM3S2, 398600.435608e9, 1.0) && near(earth.radiusM, 6378137.0, 0.0), "Earth radius and mu");
  check(near(earth.systemMuM3S2, 403503.235608e9, 1.0), "Earth heliocentric motion uses Earth+Moon GM");
  check(!earth.gmIncludesSatellites, "Earth table GM is the bare body");
  check(near(earth.axialTiltRad, 23.4392811 * DEG, 1e-15), "Earth axial tilt");
  check(near(earth.siderealSpinPeriodS, 86164.0905, 0.0), "Earth sidereal day");
  check(bodyIndex("Neptune") == static_cast<int>(Body::Neptune), "body lookup by name");
  check(bodyIndex("Pluto") == static_cast<int>(Body::Pluto), "Pluto is in the body table");
  check(bodyIndex("Titan") == static_cast<int>(Body::Titan), "Titan is in the body table");
  check(bodyIndex("NotAWorld") == -1, "unknown body name");
  check(BODY_COUNT == 38, "38 tracked bodies (planets, dwarf/heroes, major moons)");
  for (int i = 0; i < BODY_COUNT; ++i) {
    const Elements& el = elements(static_cast<Body>(i));
    check(el.name && el.name[0] && el.muM3S2 > 0.0 && el.radiusM > 0.0 && std::isfinite(el.eccentricity),
          "every body has finite physical constants");
  }

  // Kepler solver residual over a sweep of anomalies and eccentricities.
  double worstResidual = 0.0;
  for (double e : { 0.0, 0.016709, 0.0549, 0.0934, 0.20563 }) {
    for (int k = -12; k <= 12; ++k) {
      const double m = k * 0.5235987755982988;
      const double E = solveKepler(m, e, 6);
      const double mm = std::fmod(std::fmod(m, 2.0 * PI) + 2.0 * PI, 2.0 * PI);
      double EE = std::fmod(std::fmod(E, 2.0 * PI) + 2.0 * PI, 2.0 * PI);
      double r = std::fabs(EE - e * std::sin(EE) - mm);
      if (r > PI) r = std::fabs(r - 2.0 * PI);
      worstResidual = std::max(worstResidual, r);
    }
  }
  check(worstResidual < 1e-12, "Kepler equation converges to double precision");

  SolarSystem sys;
  check(sys.planetScale() == 1.0, "true 1:1 scale is the default");
  const auto states = sys.states(0.0);
  for (const BodyState& s : states)
    check(s.valid && std::isfinite(s.heliocentricM.x) && std::isfinite(s.heliocentricM.y) &&
              std::isfinite(s.heliocentricM.z) && std::isfinite(s.velocityMps.x),
          "all J2000 states are finite and valid");

  const BodyState& e0 = states[static_cast<int>(Body::Earth)];
  const double earthAU = length(e0.heliocentricM) / AU;
  check(earthAU > 0.98 && earthAU < 1.02, "Earth is near 1 AU at J2000");
  check(earthAU < 1.0, "Earth is near perihelion at J2000");
  const BodyState& n0 = states[static_cast<int>(Body::Neptune)];
  const double neptuneAU = length(n0.heliocentricM) / AU;
  check(neptuneAU > 29.8 && neptuneAU < 30.4, "Neptune is near 30 AU at J2000");
  const BodyState& merc = states[static_cast<int>(Body::Mercury)];
  check(length(merc.heliocentricM) / AU > 0.30 && length(merc.heliocentricM) / AU < 0.48,
        "Mercury stays on its eccentric orbit");

  const BodyState& moon = states[static_cast<int>(Body::Moon)];
  const double moonDist = length(moon.parentRelativeM);
  check(elements(Body::Moon).semiMajorAxisM == 384400000.0, "Moon semi-major axis is 384,400 km");
  check(moonDist > 366000000.0 && moonDist < 405000000.0, "Moon distance stays near 384,400 km");
  check(near(length(moon.heliocentricM - e0.heliocentricM), moonDist, 0.01), "Moon is anchored to Earth");
  const double hillEarth = e0.hillRadiusM;
  check(hillEarth > 1.3e9 && hillEarth < 1.6e9, "Earth Hill sphere is about 1.5 million km");
  const double hillMoon = moon.hillRadiusM;
  check(hillMoon > 5.0e7 && hillMoon < 8.0e7, "Moon Hill sphere is about 60,000 km");

  // Orbital periods from mean motion: Earth about a year, Neptune about 165 years, Moon about 27.3 days.
  auto period = [](Body b) {
    const Elements& el = elements(b);
    const bool aroundSun = el.parent == Body::Sun;
    const double parentMu = aroundSun ? motionMu(elements(el.parent)) : elements(el.parent).bareMuM3S2;
    const double selfMu = aroundSun ? motionMu(el) : el.muM3S2;
    return 2.0 * PI * std::sqrt(el.semiMajorAxisM * el.semiMajorAxisM * el.semiMajorAxisM /
                                (parentMu + selfMu)) / DAY;
  };
  check(period(Body::Earth) > 365.0 && period(Body::Earth) < 366.0, "Earth period is one year");
  check(period(Body::Neptune) > 164.0 * 365.0 && period(Body::Neptune) < 166.0 * 365.0, "Neptune period");
  check(period(Body::Moon) > 27.0 && period(Body::Moon) < 27.6, "Moon sidereal period");

  // Propagation is analytic and periodic: after one period a body returns, and a day changes smoothly.
  const double earthPeriodS = period(Body::Earth) * DAY;
  const BodyState eLater = sys.state(Body::Earth, earthPeriodS);
  const double driftM = length(eLater.heliocentricM - e0.heliocentricM);
  check(driftM < 2.0e7, "Earth centre returns near the same place after one period (allowing lunar barycentre wobble)");
  const BodyState eDay = sys.state(Body::Earth, DAY);
  check(length(eDay.heliocentricM - e0.heliocentricM) > 1.0e9, "Earth moves about 2.5 million km per day");

  // Double camera subtraction keeps metre precision at 30 AU before converting to float.
  const Vec3d camA = n0.heliocentricM + Vec3d{ 1000.0, 0.0, 0.0 };
  const Vec3d camB = camA + Vec3d{ 1.0, 0.0, 0.0 };
  const Vec3d relA = n0.heliocentricM - camA, relB = n0.heliocentricM - camB;
  const float fxA = static_cast<float>(relA.x), fxB = static_cast<float>(relB.x);
  const float fdx = static_cast<float>(relA.x - relB.x);
  check(near(fdx, 1.0, 1e-5), "1 m camera shift stays exact in double difference");
  check(near(fxA - fxB, 1.0, 1e-3), "relative float coordinates keep metre resolution beside Neptune");
  const float rawA = static_cast<float>(n0.heliocentricM.x);
  check(std::fabs(static_cast<double>(rawA) - n0.heliocentricM.x) > 1000.0,
        "raw heliocentric float loses kilometre precision at 30 AU");

  // Patched conic gravity: Earth's surface gives 9.8 m/s^2 toward Earth, Moon's gives 1.62 toward Moon.
  const BodyState earthNow = sys.state(Body::Earth, 0.0);
  const Vec3d surface = earthNow.heliocentricM + Vec3d{ earthNow.radiusM, 0.0, 0.0 };
  Body around = Body::Sun;
  const Vec3d gEarth = sys.gravity(surface, 0.0, &around);
  check(around == Body::Earth, "surface of Earth is inside Earth Hill sphere");
  check(near(length(gEarth), 9.82, 0.05), "Earth surface gravity is 9.8 m/s^2");
  check(gEarth.x < 0.0, "Earth gravity pulls toward Earth centre");
  const Vec3d moonSurface = moon.heliocentricM + Vec3d{ moon.radiusM, 0.0, 0.0 };
  const Vec3d gMoon = sys.gravity(moonSurface, 0.0, &around);
  check(around == Body::Moon, "lunar surface is inside Moon Hill sphere");
  check(near(length(gMoon), 1.62, 0.05), "Moon surface gravity is 1.62 m/s^2");
  const Vec3d deepSpace = { 10.0 * AU, 0.0, 0.0 };
  const Vec3d gSun = sys.gravity(deepSpace, 0.0, &around);
  check(around == Body::Sun && length(gSun) > 0.0, "deep space uses solar gravity");

  // Angular size and inverse-square irradiance.
  const double earthRadiusRad = SolarSystem::angularRadiusRad(earthNow, earthNow.heliocentricM + Vec3d{ 384400000.0, 0.0, 0.0 });
  check(near(earthRadiusRad, 6378137.0 / 384400000.0, 1e-5), "Earth angular radius seen from the Moon");
  const double earthPx = SolarSystem::angularDiameterPx(earthNow, earthNow.heliocentricM + Vec3d{ 384400000.0, 0.0, 0.0 }, 1.0, 1080.0);
  check(earthPx > 16.0 && earthPx < 20.0, "Earth angular diameter in pixels from the Moon");
  check(near(inverseSquareSolarFlux(AU), 1.0, 1e-15), "1 AU flux is 1");
  check(near(inverseSquareSolarFlux(30.07 * AU), 1.0 / (30.07 * 30.07), 1e-15), "Neptune flux uses inverse square");
  check(SolarSystem::irradianceRelative(elements(Body::Earth), AU) == 1.0, "irradiance helper");

  // Scale multiplier: shrinks distances and radii together, preserving angles.
  SolarSystem scaled;
  scaled.setPlanetScale(0.001);
  const BodyState sEarth = scaled.state(Body::Earth, 0.0);
  check(near(length(sEarth.heliocentricM), length(e0.heliocentricM) * 0.001, 1.0), "planetScale scales distances");
  check(near(sEarth.radiusM, e0.radiusM * 0.001, 1e-9), "planetScale scales radii");
  check(near(SolarSystem::angularRadiusRad(sEarth, { 0.0, 0.0, 0.0 }),
             SolarSystem::angularRadiusRad(e0, { 0.0, 0.0, 0.0 }), 1e-12),
        "planetScale preserves angular size");
  scaled.setPlanetScale(-1.0);
  check(scaled.planetScale() == 1.0, "invalid scale falls back to 1");

  // Spin axis and rotation.
  const BodyState uranus = sys.state(Body::Uranus, 0.0);
  check(uranus.spinAxis.y > 0.99, "Uranus spins nearly sideways");
  const BodyState venus = sys.state(Body::Venus, 0.0);
  check(venus.spinAxis.z < 0.0, "Venus has retrograde tilt");
  const BodyState earthHalfDay = sys.state(Body::Earth, 43082.04525);
  check(near(std::fmod(earthHalfDay.spinAngleRad, 2.0 * PI), PI, 1e-6), "Earth turns 180 degrees in half a sidereal day");

  // Space flight speed curve: gentle near a surface, faster in deep space, no upper cap.
  const auto responseRate = [](double current, double target, double mult = 1.0) { return spaceFlightResponseRate(current, target, mult); };
  const auto speedMps = [](double c, double mult = 1.0) { return spaceFlightSpeedMps(c, mult); };
  double last = 0.0;
  bool rising = true;
  for (double c : { 50.0, 125.0, 1000.0, 20000.0, 150000.0, 400000.0, 6380300.0, 384400000.0, AU }) {
    const double s = speedMps(c);
    rising = rising && s > last;
    last = s;
  }
  check(rising, "space flight speed rises with clearance");
  check(near(speedMps(0.0), 100.0, 1e-12) && near(speedMps(50.0), 100.0, 1e-12), "space flight has the old minimum near a surface");
  check(near(speedMps(20000.0), 0.8 * 20000.0 + 2.0 * 20000.0 * 20000.0 / 420000.0, 1e-9),
        "space flight matches the clearance curve near a body");
  check(speedMps(6380300.0) > 120000.0, "space flight goes past the old 120 km/s cap");
  check(near(speedMps(1000.0, 3.0), speedMps(1000.0) * 3.0, 1e-9), "wheel and Shift scale the space flight speed");
  check(responseRate(200.0, 100.0, 1.0) > responseRate(100.0, 200.0, 1.0), "space flight brakes faster than it accelerates");
  check(near(responseRate(200.0, 100.0, 3.0), 42.0, 1e-12), "braking scales with the speed multiplier");

  // One-dimensional run from planet surface to the next body: it accelerates in space, slows near the surface,
  // has no hard clearance clamp, and arrives in a short time even at the real Earth-Moon distance.
  auto trip = [&](double distanceM, double mult) {
    constexpr double dt = 1.0 / 60.0;
    double x = 50.0, v = 0.0, t = 0.0, peak = 0.0, fastNear = 0.0, fastSurface = 0.0;
    int clampFrames = 0;
    while (x < distanceM - 1.0 && t < 600.0) {
      const double clearance = std::max(std::min(x, distanceM - x), 50.0);
      const double most = 0.4 * clearance / dt;
      const double sp = std::min(speedMps(clearance, mult), most);
      const double rate = responseRate(v, sp, mult);
      v += (sp - v) * (1.0 - std::exp(-dt * rate));
      if (v > most) v = most, clampFrames++;
      x += v * dt;
      t += dt;
      peak = std::max(peak, v);
      if (clearance < 1000.0) fastNear = std::max(fastNear, v);
      if (clearance < 100.0) fastSurface = std::max(fastSurface, v);
    }
    return std::array<double, 6>{ t, peak, distanceM - x, fastNear, fastSurface, double(clampFrames) };
  };
  const auto moonTrip = trip(6380300.0, 1.0);
  check(moonTrip[0] < 30.0, "the moon trip takes seconds, not minutes");
  check(moonTrip[1] > 120000.0, "the moon trip accelerates past the old space speed cap");
  check(moonTrip[4] < 500.0, "the moon trip decelerates near the surface");
  check(moonTrip[2] > -1.0 && moonTrip[2] < 2.0, "the moon trip reaches the surface without overshooting");
  check(moonTrip[5] == 0.0, "the moon trip needs no hard clearance clamp");
  check(trip(6380300.0, 3.0)[0] < 15.0, "Shift shortens the moon trip further");
  const auto realMoon = trip(384400000.0, 1.0);
  check(realMoon[0] < 35.0, "a realistic Earth-Moon distance is crossed in under 35 seconds");
  check(realMoon[2] > -2.0 && realMoon[2] < 2.0, "the realistic Earth-Moon trip stops at the surface");
  const auto auTrip = trip(AU, 1.0);
  check(auTrip[0] < 40.0, "an astronomical unit is crossed in under 40 seconds");

  // World creation: one radius sets mass, surface gravity and escape speed at Earth's mean density.
  const worldparams::Derived earthWorld = worldparams::deriveFromRadiusKm(6371.0);
  check(near(earthWorld.radiusM, 6371000.0, 1e-6), "world creation defaults to Earth's 6,371,000 m radius");
  check(near(earthWorld.gravityMps2, 9.80665, 1e-9), "Earth radius gives Earth surface gravity");
  check(near(earthWorld.massKg, 5.9722e24, 1e12), "Earth radius gives Earth's mass");
  check(near(earthWorld.escapeVelocityMps, 11186.0, 0.5), "Earth radius gives Earth escape speed");
  const worldparams::Derived smallWorld = worldparams::deriveFromRadiusKm(6371.0 * 0.5);
  check(smallWorld.gravityMps2 < earthWorld.gravityMps2 && smallWorld.massKg < earthWorld.massKg &&
            smallWorld.escapeVelocityMps < earthWorld.escapeVelocityMps,
        "a smaller radius lowers mass, gravity and escape speed");
  check(near(smallWorld.massKg / earthWorld.massKg, 0.125, 1e-12) &&
            near(smallWorld.gravityMps2 / earthWorld.gravityMps2, 0.5, 1e-12) &&
            near(smallWorld.escapeVelocityMps / earthWorld.escapeVelocityMps, 0.5, 1e-12),
        "mass scales with radius cubed and gravity and escape speed with radius");
  check(near(worldparams::deriveFromRadiusKm(worldparams::MaxRadiusKm).gravityMps2, 15.392, 0.01),
        "the largest world-creation radius gives a stronger pull");
  check(near(worldparams::deriveFromRadiusKm(-1.0).radiusKm, 6371.0, 0.0), "an invalid radius falls back to Earth");

  // -----------------------------------------------------------------------------------------------------------
  // Authoritative J2000 tables and published JPL Horizons verification.
  // -----------------------------------------------------------------------------------------------------------
  check(elements(Body::Jupiter).gmIncludesSatellites && near(elements(Body::Jupiter).muM3S2, 126712767.857796e9, 1.0),
        "Jupiter GM is the JPL planet-plus-satellites system GM");
  check(elements(Body::Saturn).gmIncludesSatellites && near(elements(Body::Saturn).muM3S2, 37940626.061137e9, 1.0),
        "Saturn GM is the JPL planet-plus-satellites system GM");
  check(elements(Body::Pluto).gmIncludesSatellites && near(elements(Body::Pluto).muM3S2, 981.600888e9, 1.0),
        "Pluto GM is the JPL system GM");
  check(elements(Body::Mars).bareMuM3S2 < elements(Body::Mars).muM3S2,
        "Mars keeps a bare-body GM for surface gravity separate from its system GM");
  check(elements(Body::Jupiter).bareMuM3S2 < elements(Body::Jupiter).muM3S2 &&
            elements(Body::Jupiter).bareMuM3S2 > 0.99 * elements(Body::Jupiter).muM3S2,
        "Jupiter's bare GM removes its satellites without distorting the planet");

  for (int i = 0; i < BODY_COUNT; ++i) {
    const Elements& el = elements(static_cast<Body>(i));
    check(el.albedo >= 0.0 && el.albedo <= 1.0, "every tracked body has a physical albedo");
    check(el.bareMuM3S2 > 0.0 && el.systemMuM3S2 >= el.bareMuM3S2,
          "every tracked body has a bare GM and a non-double-counted motion GM");
  }

  check(elements(Body::Venus).atmosphere.present && near(elements(Body::Venus).atmosphere.surfacePressurePa, 9.2e6, 1.0),
        "Venus has its 92-bar CO2 atmosphere");
  check(elements(Body::Earth).atmosphere.present && near(elements(Body::Earth).atmosphere.surfacePressurePa, 101325.0, 0.01),
        "Earth has its 101325 Pa atmosphere");
  check(elements(Body::Mars).atmosphere.present && near(elements(Body::Mars).atmosphere.surfacePressurePa, 636.0, 1.0),
        "Mars has its thin CO2 atmosphere");
  check(elements(Body::Titan).atmosphere.present && near(elements(Body::Titan).atmosphere.surfacePressurePa, 146700.0, 1.0),
        "Titan has its dense N2 atmosphere");
  check(elements(Body::Jupiter).atmosphere.present && elements(Body::Jupiter).atmosphere.composition[0] != 0,
        "gas giants carry atmosphere composition metadata");
  check(elements(Body::Mercury).atmosphere.present && elements(Body::Mercury).atmosphere.surfacePressurePa == 0.0,
        "airless/trace bodies are explicitly marked with zero surface pressure");

  const double t2026 = (2461042.0 - 2451545.0) * DAY;  // 2026-01-01 12:00 TDB
  for (const horizons_ref::HelioRef& r : horizons_ref::kPlanets) {
    const int bi = bodyIndex(r.name);
    check(bi >= 0, "published planet is present in the model");
    const Body b = static_cast<Body>(bi);
    for (int epoch = 0; epoch < 2; ++epoch) {
      const double t = epoch == 0 ? 0.0 : t2026;
      const double* ref = epoch == 0 ? r.j2000Au : r.y2026Au;
      const BodyState s = sys.state(b, t);
      const double x = s.heliocentricM.x / AU, y = s.heliocentricM.y / AU, z = s.heliocentricM.z / AU;
      const double dx = x - ref[0], dy = y - ref[1], dz = z - ref[2];
      const double errAu = std::sqrt(dx * dx + dy * dy + dz * dz);
      // JPL Table 1 (1800-2050) is explicitly approximate; 0.03 AU is inside its published error envelope
      // while any sign flip in i/Omega/omega changes the position by tens of AU.
      check(errAu < 0.03, "planet position matches published JPL Horizons vector");
      check(std::fabs(dz) < 0.003, "planet ecliptic z sign and inclination match published JPL vector");
    }
  }

  for (const horizons_ref::HelioRef& r : horizons_ref::kSmallBodies) {
    const int bi = bodyIndex(r.name);
    check(bi >= 0, "hero/dwarf body is in the tracked table");
    const Body b = static_cast<Body>(bi);
    const bool mainBelt = std::strcmp(r.name, "Ceres") == 0 || std::strcmp(r.name, "Vesta") == 0 ||
                          std::strcmp(r.name, "Pallas") == 0 || std::strcmp(r.name, "Hygiea") == 0;
    for (int epoch = 0; epoch < 2; ++epoch) {
      const double t = epoch == 0 ? 0.0 : t2026;
      const double* ref = epoch == 0 ? r.j2000Au : r.y2026Au;
      const Vec3d calc = sys.state(b, t).heliocentricM / AU;
      const double errAu = length(calc - Vec3d{ ref[0], ref[1], ref[2] });
      const double tol = mainBelt ? 0.15 : 1.5;
      check(errAu < tol, "hero/dwarf body matches published JPL Horizons vector");
    }
  }

  for (const horizons_ref::MoonRef& r : horizons_ref::kMoons) {
    const int bi = bodyIndex(r.name);
    check(bi >= 0, "major moon is in the tracked table");
    if (bi < 0) continue;
    const Body b = static_cast<Body>(bi);
    const BodyState s = sys.state(b, 0.0);
    const Vec3d rel = s.parentRelativeM / 1000.0;
    const Vec3d ref{ r.parentKm[0], r.parentKm[1], r.parentKm[2] };
    const double ang = std::acos(std::clamp(dot(unit(rel), unit(ref)), -1.0, 1.0)) / DEG;
    const double relErr = std::fabs(length(rel) - length(ref)) / length(ref);
    check(ang < 2.0, "major moon J2000 direction matches published JPL Horizons position");
    check(relErr < 0.03, "major moon J2000 distance matches its JPL mean semi-major axis/eccentricity");
  }

  check(near(elements(Body::Moon).semiMajorAxisM, 384400000.0, 0.0) &&
            near(elements(Body::Moon).muM3S2, 4902.800e9, 1.0) &&
            near(elements(Body::Moon).radiusM, 1737400.0, 0.0),
        "Moon uses JPL a, GM and mean radius");
  check(elements(Body::Mimas).nodalPrecessionPeriodS > 0.0 &&
            elements(Body::Mimas).apsidalPrecessionPeriodS > 0.0 &&
            elements(Body::Io).apsidalPrecessionPeriodS > 0.0,
        "close-in moons carry Papsis/Pnode precession periods");
  check(near(evaluateOrbit(Body::Mimas, YEAR).longitudeAscendingNodeRad,
             elements(Body::Mimas).longitudeAscendingNodeRad +
                 elements(Body::Mimas).longitudeAscendingNodeRateRadS * YEAR,
             1e-9),
        "nodal precession advances linearly with Pnode");
  check(near(evaluateOrbit(Body::Io, YEAR).argumentOfPeriapsisRad,
             elements(Body::Io).argumentOfPeriapsisRad + elements(Body::Io).argumentOfPeriapsisRateRadS * YEAR,
             1e-9),
        "apsidal precession advances linearly with Papsis");
  check(elements(Body::Triton).inclinationRad > 90.0 * DEG,
        "Triton is modelled as a retrograde moon");
  check(elements(Body::Titan).moonFrame == MoonFrame::Laplace &&
            elements(Body::Ariel).moonFrame == MoonFrame::Equatorial,
        "regular moons use local Laplace/equatorial parent planes");

  // Deterministic seeded belt populations, with real structure and no giant per-body orbit allocation.
  check(beltPopulationIndex("MainInner") == static_cast<int>(BeltPopulation::MainInner) &&
            beltPopulationIndex("ScatteredDisk") == static_cast<int>(BeltPopulation::ScatteredDisk),
        "belt population lookup by name");
  check(mainBeltDensityWeight(2.5) == 0.0 && mainBeltDensityWeight(2.82) == 0.0 &&
            mainBeltDensityWeight(3.27) == 0.0 && mainBeltDensityWeight(2.7) > 0.0,
        "Kirkwood gaps are carved out of the main-belt density");
  for (int pi = 0; pi < BELT_POPULATION_COUNT; ++pi) {
    const BeltPopulation pop = static_cast<BeltPopulation>(pi);
    const BeltBodySample a = sampleBeltBody(pop, 42, 0.0);
    const BeltBodySample b2 = sampleBeltBody(pop, 42, 0.0);
    check(a.id == b2.id && length(a.heliocentricM - b2.heliocentricM) == 0.0 &&
              length(a.velocityMps - b2.velocityMps) == 0.0,
          "belt sampling is deterministic for population, index and time");
    check(std::isfinite(a.heliocentricM.x) && std::isfinite(a.velocityMps.y) && a.radiusM > 0.0 &&
              a.radiusM < 500000.0 && a.albedo > 0.0 && a.albedo <= 1.0,
          "belt sample has finite state, sub-500-km physical radius and albedo");
  }
  for (BeltPopulation pop : { BeltPopulation::MainInner, BeltPopulation::MainMiddle, BeltPopulation::MainOuter }) {
    const auto samples = sampleBelt(pop, 400, 0.0);
    bool anyGap = false;
    for (const auto& s : samples) anyGap = anyGap || isKirkwoodGap(s.semiMajorAxisM / AU);
    check(!anyGap, "main-belt samples avoid the Kirkwood resonance gaps");
  }
  {
    const auto l4 = sampleBelt(BeltPopulation::JupiterL4, 256, 0.0);
    const auto l5 = sampleBelt(BeltPopulation::JupiterL5, 256, 0.0);
    const BodyState jup = sys.state(Body::Jupiter, 0.0);
    const double jLon = std::atan2(jup.heliocentricM.y, jup.heliocentricM.x);
    auto meanOffsetDeg = [&](const std::vector<BeltBodySample>& v) {
      double sx = 0.0, sy = 0.0;
      for (const auto& s : v) {
        const double d = std::atan2(s.heliocentricM.y, s.heliocentricM.x) - jLon;
        sx += std::cos(d);
        sy += std::sin(d);
      }
      return std::atan2(sy, sx) / DEG;
    };
    const double o4 = meanOffsetDeg(l4), o5 = meanOffsetDeg(l5);
    check(o4 > 35.0 && o4 < 85.0, "Jupiter L4 swarm sits 60 degrees ahead of Jupiter");
    check(o5 < -35.0 && o5 > -85.0, "Jupiter L5 swarm sits 60 degrees behind Jupiter");
  }
  {
    const auto cold = sampleBelt(BeltPopulation::KuiperCold, 128, 0.0);
    bool coldOk = true;
    for (const auto& s : cold) coldOk = coldOk && s.eccentricity <= 0.0801 && s.inclinationRad <= 5.01 * DEG &&
                                                      s.semiMajorAxisM >= 42.0 * AU - 1.0 &&
                                                      s.semiMajorAxisM <= 48.0 * AU + 1.0;
    check(coldOk, "cold classical Kuiper belt is low-eccentricity and low-inclination");
    const auto hot = sampleBelt(BeltPopulation::KuiperHot, 128, 0.0);
    bool hotOk = true;
    for (const auto& s : hot) hotOk = hotOk && s.eccentricity >= 0.079 && s.inclinationRad >= 4.99 * DEG;
    check(hotOk, "hot classical Kuiper belt is dynamically excited");
    const auto plut = sampleBelt(BeltPopulation::Plutino, 128, 0.0);
    bool plutOk = true;
    for (const auto& s : plut) plutOk = plutOk && s.semiMajorAxisM > 38.9 * AU && s.semiMajorAxisM < 40.0 * AU;
    check(plutOk, "plutinos populate the 2:3 Neptune resonance near 39.4 AU");
    const auto scattered = sampleBelt(BeltPopulation::ScatteredDisk, 128, 0.0);
    bool scatteredOk = true;
    for (const auto& s : scattered) scatteredOk = scatteredOk && s.eccentricity >= 0.299 &&
                                                              s.semiMajorAxisM * (1.0 - s.eccentricity) > 29.9 * AU;
    check(scatteredOk, "scattered-disk objects have high eccentricity and q > 30 AU");
    const auto family = sampleBelt(BeltPopulation::HaumeaFamily, 128, 0.0);
    bool familyOk = true;
    for (const auto& s : family) familyOk = familyOk && s.inclinationRad > 25.5 * DEG && s.inclinationRad < 30.5 * DEG &&
                                                          s.semiMajorAxisM > 42.3 * AU && s.semiMajorAxisM < 43.5 * AU;
    check(familyOk, "Haumea collisional family clusters around Haumea's orbit");
  }

  {
    // Tiny outer irregular moons: lightweight named catalog points in parent frames, including retrograde families.
    const auto& irr = irregularMoons();
    check(irr.size() >= 30, "irregular moon catalog covers the outer moon families");
    int retrograde = 0, prograde = 0;
    bool namesOk = true, parentsOk = true, uniqueSeeds = true, flagOk = true;
    const auto hasName = [&](const char* n) {
      for (const auto& m : irr) if (std::strcmp(m.name, n) == 0) return true;
      return false;
    };
    namesOk = hasName("Himalia") && hasName("Elara") && hasName("Pasiphae") && hasName("Sinope") &&
              hasName("Carme") && hasName("Ananke") && hasName("Siarnaq") && hasName("Sycorax") &&
              hasName("Nereid") && hasName("Neso");
    for (const auto& m : irr) {
      parentsOk = parentsOk && (m.parent == Body::Jupiter || m.parent == Body::Saturn ||
                                m.parent == Body::Uranus || m.parent == Body::Neptune);
      flagOk = flagOk && (m.retrograde == (m.inclinationRad > 90.0 * DEG));
      if (m.retrograde) ++retrograde; else ++prograde;
    }
    for (std::size_t i = 0; i < irr.size(); ++i)
      for (std::size_t j = i + 1; j < irr.size(); ++j)
        if (irr[i].seed == irr[j].seed) uniqueSeeds = false;
    check(namesOk && parentsOk && uniqueSeeds, "irregular catalog has named parented bodies and unique seeds");
    check(retrograde >= 10 && prograde >= 5 && flagOk, "irregular catalog includes prograde and retrograde families");
    bool statesOk = true;
    for (std::size_t i = 0; i < irr.size(); ++i) {
      const auto a = irregularMoonState(i, 0.0);
      const auto b = irregularMoonState(i, 0.0);
      const auto t = irregularMoonState(i, 260.0 * 86400.0);
      const auto c = irregularMoonState(i, 0.0, 0.01);
      const auto& m = irr[i];
      const double r = length(a.parentRelativeM);
      statesOk = statesOk && a.valid && t.valid && a.seed == m.seed &&
                 a.parentRelativeM.x == b.parentRelativeM.x && a.parentRelativeM.y == b.parentRelativeM.y &&
                 a.parentRelativeM.z == b.parentRelativeM.z && std::isfinite(r) &&
                 r >= m.semiMajorAxisM * (1.0 - m.eccentricity) * 0.999 &&
                 r <= m.semiMajorAxisM * (1.0 + m.eccentricity) * 1.001 &&
                 std::abs(length(c.parentRelativeM) - r * 0.01) < r * 1e-9;
    }
    check(statesOk, "irregular moon points propagate deterministically in parent frames and scale");
  }

  std::printf("solar_system tests: %d checks, %d failures\n", checks, failures);
  return failures == 0 ? 0 : 1;
}
