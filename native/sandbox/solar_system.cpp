#include "solar_system.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace sandbox::solar {
namespace {

inline double wrapTwoPi(double x) {
  const double t = std::fmod(x, 2.0 * PI);
  return t < 0.0 ? t + 2.0 * PI : t;
}

inline double wrapPi(double x) {
  double t = std::fmod(x + PI, 2.0 * PI);
  if (t < 0.0) t += 2.0 * PI;
  return t - PI;
}

inline double gmFromKm3S2(double km3s2) { return km3s2 * 1.0e9; }

inline Vec3d rotateOrbit(Vec3d v, double omega, double inclination, double node) {
  // Rz(node) * Rx(inclination) * Rz(omega), matching JPL's J2000 ecliptic rotation formula.
  const double cw = std::cos(omega), sw = std::sin(omega);
  const double x1 = v.x * cw - v.y * sw, y1 = v.x * sw + v.y * cw, z1 = v.z;
  const double ci = std::cos(inclination), si = std::sin(inclination);
  const double x2 = x1, y2 = y1 * ci - z1 * si, z2 = y1 * si + z1 * ci;
  const double cO = std::cos(node), sO = std::sin(node);
  return { x2 * cO - y2 * sO, x2 * sO + y2 * cO, z2 };
}

inline Vec3d equatorialToEcliptic(Vec3d v) {
  const double ce = std::cos(OBLIQUITY_J2000_RAD), se = std::sin(OBLIQUITY_J2000_RAD);
  return { v.x, ce * v.y + se * v.z, -se * v.y + ce * v.z };
}

inline Vec3d localPlaneToEcliptic(Vec3d v, double poleRa, double poleDec) {
  const double ra = poleRa, dec = poleDec;
  const Vec3d N{ std::cos(dec) * std::cos(ra), std::cos(dec) * std::sin(ra), std::sin(dec) };
  const Vec3d z{ 0.0, 0.0, 1.0 };
  const Vec3d xref = unit(cross(z, N));
  const Vec3d yref = cross(N, xref);
  const Vec3d eq = xref * v.x + yref * v.y + N * v.z;
  return equatorialToEcliptic(eq);
}

struct AtmosphereSpec {
  bool present = false;
  const char* composition = "";
  double pressurePa = 0.0;
  double scaleHeightM = 0.0;
  double molarMassKgMol = 0.0;
};

Atmosphere atmosphere(bool present, const char* composition, double pressurePa, double scaleHeightM,
                      double molarMassKgMol) {
  return Atmosphere{ present, composition, pressurePa, scaleHeightM, molarMassKgMol };
}

void setCommon(Elements& e, const char* name, Body parent, double radiusM, double muKm3s2, double bareKm3s2,
               bool gmIncludesSatellites, double tiltDeg, double spinS, double albedo, Atmosphere atmo) {
  e.name = name;
  e.parent = parent;
  e.radiusM = radiusM;
  e.polarRadiusM = radiusM;
  e.muM3S2 = gmFromKm3S2(muKm3s2);
  e.bareMuM3S2 = gmFromKm3S2(bareKm3s2);
  e.systemMuM3S2 = e.muM3S2;
  e.gmIncludesSatellites = gmIncludesSatellites;
  e.axialTiltRad = tiltDeg * DEG;
  e.siderealSpinPeriodS = spinS;
  e.albedo = albedo;
  e.atmosphere = atmo;
}

// JPL Table 1 (1800 AD - 2050 AD), J2000 mean ecliptic/equinox, elements and rates per Julian century.
void setPlanet(Elements& e, const char* name, double aAu, double e0, double iDeg, double lDeg, double periDeg,
               double nodeDeg, double adotAuCy, double edotCy, double idotCy, double ldotCy, double peridotCy,
               double nodedotCy, double radiusM, double muKm3s2, double bareKm3s2, bool systemGm, double tiltDeg,
               double spinS, double albedo, Atmosphere atmo) {
  setCommon(e, name, Body::Sun, radiusM, muKm3s2, bareKm3s2, systemGm, tiltDeg, spinS, albedo, atmo);
  const double cyS = 36525.0 * DAY;
  e.semiMajorAxisM = aAu * AU;
  e.eccentricity = e0;
  e.inclinationRad = iDeg * DEG;
  e.longitudeAscendingNodeRad = nodeDeg * DEG;
  e.argumentOfPeriapsisRad = (periDeg - nodeDeg) * DEG;
  e.meanAnomalyJ2000Rad = wrapTwoPi((lDeg - periDeg) * DEG);
  e.semiMajorAxisRateMPerS = adotAuCy * AU / cyS;
  e.eccentricityRatePerS = edotCy / cyS;
  e.inclinationRateRadS = idotCy * DEG / cyS;
  e.longitudeAscendingNodeRateRadS = nodedotCy * DEG / cyS;
  e.argumentOfPeriapsisRateRadS = (peridotCy - nodedotCy) * DEG / cyS;
  e.meanMotionRadS = (ldotCy - peridotCy) * DEG / cyS;
}

void setOsculating(Elements& e, const char* name, Body parent, double aKm, double ecc, double iDeg, double nodeDeg,
                   double periDeg, double mDeg, double nDegPerSec, double radiusM, double muKm3s2, double tiltDeg,
                   double spinS, double albedo, Atmosphere atmo) {
  setCommon(e, name, parent, radiusM, muKm3s2, muKm3s2, false, tiltDeg, spinS, albedo, atmo);
  e.semiMajorAxisM = aKm * 1000.0;
  e.eccentricity = ecc;
  e.inclinationRad = iDeg * DEG;
  e.longitudeAscendingNodeRad = nodeDeg * DEG;
  e.argumentOfPeriapsisRad = periDeg * DEG;  // Horizons W is already the argument of periapsis
  e.meanAnomalyJ2000Rad = wrapTwoPi(mDeg * DEG);
  e.meanMotionRadS = nDegPerSec * DEG;
}

void setMoon(Elements& e, const char* name, Body parent, double aKm, double ecc, double iDeg, double nodeDeg,
             double omegaDeg, double mJ2000Deg, double periodDays, double pApsisYr, double pNodeYr,
             double radiusM, double muKm3s2, double tiltDeg, double spinS, double albedo, MoonFrame frame,
             double poleRaDeg, double poleDecDeg, Atmosphere atmo) {
  setCommon(e, name, parent, radiusM, muKm3s2, muKm3s2, false, tiltDeg, spinS, albedo, atmo);
  e.semiMajorAxisM = aKm * 1000.0;
  e.eccentricity = ecc;
  e.inclinationRad = iDeg * DEG;
  e.longitudeAscendingNodeRad = nodeDeg * DEG;
  e.argumentOfPeriapsisRad = omegaDeg * DEG;
  e.meanAnomalyJ2000Rad = wrapTwoPi(mJ2000Deg * DEG);
  e.meanMotionRadS = 2.0 * PI / (periodDays * DAY);
  e.moonFrame = frame;
  e.laplacePoleRaRad = poleRaDeg * DEG;
  e.laplacePoleDecRad = poleDecDeg * DEG;
  if (pApsisYr > 0.0) {
    e.apsidalPrecessionPeriodS = pApsisYr * YEAR;
    e.argumentOfPeriapsisRateRadS = 2.0 * PI / e.apsidalPrecessionPeriodS;
  }
  if (pNodeYr > 0.0) {
    e.nodalPrecessionPeriodS = pNodeYr * YEAR;
    // Nodal regression is westward for prograde moons.
    e.longitudeAscendingNodeRateRadS = -2.0 * PI / e.nodalPrecessionPeriodS;
  }
}

std::array<Elements, BODY_COUNT> buildTable() {
  std::array<Elements, BODY_COUNT> t{};
  auto at = [&](Body b) -> Elements& { return t[static_cast<std::size_t>(static_cast<int>(b))]; };

  // Sun: GM from JPL Lunar Constants and Models / DE440 (km^3/s^2).
  {
    Elements& e = at(Body::Sun);
    setCommon(e, "Sun", Body::Sun, 696340000.0, 132712440017.987, 132712440017.987, false, 7.25, 2192832.0, 0.0,
              atmosphere(false, "", 0.0, 0.0, 0.0));
  }

  // Planets 1-8 and Pluto from JPL Table 1 / Horizons; GM values are JPL system values where satellites are included.
  setPlanet(at(Body::Mercury), "Mercury", 0.38709927, 0.20563593, 7.00497902, 252.25032350, 77.45779628,
            48.33076593, 0.00000037, 0.00001906, -0.00594749, 149472.67411175, 0.16047689, -0.12534081,
            2439700.0, 22032.080486, 22032.080486, false, 0.034, 5067000.0, 0.088,
            atmosphere(true, "Trace Na/O/H exosphere", 0.0, 0.0, 0.0));
  setPlanet(at(Body::Venus), "Venus", 0.72333566, 0.00677672, 3.39467605, 181.97909950, 131.60246718,
            76.67984255, 0.00000390, -0.00004107, -0.00078890, 58517.81538729, 0.00268329, -0.27769418,
            6051800.0, 324858.598826, 324858.598826, false, 177.36, -20996797.8, 0.67,
            atmosphere(true, "CO2 96.5%, N2 3.5%", 9.2e6, 15900.0, 0.04345));
  setPlanet(at(Body::Earth), "Earth", 1.00000261, 0.01671123, -0.00001531, 100.46457166, 102.93768193, 0.0,
            0.00000562, -0.00004392, -0.01294668, 35999.37244981, 0.32327364, 0.0, 6378137.0, 398600.435608,
            398600.435608, false, 23.4392811, 86164.0905, 0.434,
            atmosphere(true, "N2 78.08%, O2 20.95%, Ar 0.93%, CO2 0.04%", 101325.0, 8500.0, 0.02897));
  // Earth's orbit is the Earth-Moon barycentre orbit; its heliocentric motion uses the Earth+Moon system GM.
  at(Body::Earth).systemMuM3S2 = gmFromKm3S2(398600.435608 + 4902.800);
  setPlanet(at(Body::Mars), "Mars", 1.52371034, 0.09339410, 1.84969142, -4.55343205, -23.94362959, 49.55953891,
            0.00001847, 0.00007882, -0.00813131, 19140.30268499, 0.44441088, -0.29257343, 3396200.0,
            42828.314258, 42828.314258 - 0.0008049, true, 25.19, 88642.6848, 0.170,
            atmosphere(true, "CO2 95.3%, N2 2.7%, Ar 1.6%, O2 0.13%", 636.0, 11100.0, 0.04334));
  setPlanet(at(Body::Jupiter), "Jupiter", 5.20288700, 0.04838624, 1.30439695, 34.39644051, 14.72847983,
            100.47390909, -0.00011607, -0.00013253, -0.00183714, 3034.74612775, 0.21252668, 0.20469106,
            71492000.0, 126712767.857796, 126712767.857796 - 26229.74372, true, 3.13, 35729.4, 0.52,
            atmosphere(true, "H2 89.8%, He 10.2%", 100000.0, 27000.0, 0.00222));
  setPlanet(at(Body::Saturn), "Saturn", 9.53667594, 0.05386179, 2.48599187, 49.95424423, 92.59887831,
            113.66242448, -0.00125060, -0.00050991, 0.00193609, 1222.49362201, -0.41897216, -0.28867794,
            60268000.0, 37940626.061137, 37940626.061137 - 9376.63857, true, 26.73, 38362.4, 0.47,
            atmosphere(true, "H2 96.3%, He 3.25%", 100000.0, 59500.0, 0.00207));
  at(Body::Saturn).polarRadiusM = 54364000.0;  // NASA Saturnian Rings Fact Sheet / Saturn fact sheet
  setPlanet(at(Body::Uranus), "Uranus", 19.18916464, 0.04725744, 0.77263783, 313.23810451, 170.95427630,
            74.01692503, -0.00196176, -0.00004397, -0.00242939, 428.48202785, 0.40805281, 0.04240589,
            25559000.0, 5794549.007072, 5794549.007072 - 605.1, true, 97.77, -62064.0, 0.51,
            atmosphere(true, "H2 82.5%, He 15.2%, CH4 2.3%", 100000.0, 27700.0, 0.00264));
  setPlanet(at(Body::Neptune), "Neptune", 30.06992276, 0.00859048, 1.77004347, -55.12002969, 44.96476227,
            131.78422574, 0.00026291, 0.00005105, 0.00035372, 218.45945325, -0.32241464, -0.00508664,
            24764000.0, 6836534.063879, 6836534.063879 - 1431.07888, true, 28.32, 57996.0, 0.41,
            atmosphere(true, "H2 80%, He 19%, CH4 1.5%", 100000.0, 21100.0, 0.00244));

  // Dwarf planets and main-belt hero bodies: JPL Horizons osculating elements at JD 2451545.0 TDB (km / deg / deg/s).
  setOsculating(at(Body::Pluto), "Pluto", Body::Sun, 5.919776464668311e9, 0.2494484952274253, 17.23565301572196,
                110.0399399536200, 115.1786659760940, 14.14365453678677, 4.582690097995667e-8, 1188300.0,
                981.600888, 122.53, -551856.7, 0.52,
                atmosphere(true, "N2 99.9%, CH4 0.5%, CO 0.05%", 1.0, 50000.0, 0.028));
  at(Body::Pluto).bareMuM3S2 = gmFromKm3S2(981.600888 - 106.1);
  at(Body::Pluto).gmIncludesSatellites = true;
  at(Body::Pluto).systemMuM3S2 = at(Body::Pluto).muM3S2;

  setOsculating(at(Body::Ceres), "Ceres", Body::Sun, 4.138619145353079e8, 0.07837566998494590, 10.58335815719593,
                80.49435873476236, 73.92283991168259, 6.176672597391518, 2.479106910071188e-6, 469730.0,
                62.6284, 4.0, 32667.0, 0.09, atmosphere(false, "", 0.0, 0.0, 0.0));
  setOsculating(at(Body::Eris), "Eris", Body::Sun, 1.019357926016617e10, 0.4325050983099005, 43.74050564207167,
                36.12852074096748, 150.8448096449849, 194.2903409988061, 2.028095462060391e-8, 1163000.0,
                1108.0, 78.0, 1365000.0, 0.99, atmosphere(false, "", 0.0, 0.0, 0.0));
  setOsculating(at(Body::Haumea), "Haumea", Body::Sun, 6.419133579383349e9, 0.1999209495775122, 28.20614176692052,
                121.9332385932479, 240.5907776701739, 189.5952699212210, 4.058483919980137e-8, 780000.0,
                267.4, 0.0, 13384.0, 0.51, atmosphere(false, "", 0.0, 0.0, 0.0));
  setOsculating(at(Body::Makemake), "Makemake", Body::Sun, 6.787563233624113e9, 0.1645232903298804,
                29.00018553920375, 79.27490607393277, 296.2809991935310, 139.7201624508065, 3.732567039219940e-8,
                715000.0, 215.0, 0.0, 82560.0, 0.82, atmosphere(false, "", 0.0, 0.0, 0.0));
  setOsculating(at(Body::Vesta), "Vesta", Body::Sun, 3.532805986230214e8, 0.09002246825312220, 7.133937445965114,
                103.9514249504561, 149.5866623090197, 341.0238522814344, 3.143393625288768e-6, 262700.0,
                17.288, 29.0, 19231.0, 0.42, atmosphere(false, "", 0.0, 0.0, 0.0));
  setOsculating(at(Body::Pallas), "Pallas", Body::Sun, 4.147335391670699e8, 0.2296435321697976, 34.84614003622473,
                173.1977991340821, 310.2656379003443, 352.9602856167207, 2.471295695632046e-6, 256000.0,
                13.63, 84.0, 28128.0, 0.16, atmosphere(false, "", 0.0, 0.0, 0.0));
  setOsculating(at(Body::Hygiea), "Hygiea", Body::Sun, 4.695011475575906e8, 0.1194647926154648, 3.842651449337093,
                283.6632054163319, 314.3682343023398, 339.2148139451293, 2.051745371238299e-6, 216500.0,
                5.54, 0.0, 48989.0, 0.07, atmosphere(false, "", 0.0, 0.0, 0.0));

  // Major moons: JPL "Planetary Satellite Mean Elements" (epoch 2000-01-01.5 TDB) and "Physical Parameters".
  // M0 values are anchored to JPL Horizons J2000 vectors (see horizons_reference.h) because mean elements are not
  // an ephemeris; a/e/i/node/omega and precession periods remain the published JPL mean values.
  setMoon(at(Body::Moon), "Moon", Body::Earth, 384400.0, 0.0554, 5.16, 125.08, 318.15, 135.27, 27.322, 5.997,
          18.600, 1737400.0, 4902.800, 6.68, 27.322 * DAY, 0.12, MoonFrame::Ecliptic, 0.0, 0.0,
          atmosphere(false, "Trace exosphere", 0.0, 0.0, 0.0));
  setMoon(at(Body::Phobos), "Phobos", Body::Mars, 9375.0, 0.015, 1.1, 169.2, 216.3, 189.66, 0.3187, 1.1, 2.3,
          11080.0, 0.0007087, 0.0, 0.3187 * DAY, 0.071, MoonFrame::Laplace, 317.7, 52.9,
          atmosphere(false, "", 0.0, 0.0, 0.0));
  setMoon(at(Body::Deimos), "Deimos", Body::Mars, 23457.0, 0.000, 1.8, 54.3, 0.0, 205.10, 1.2625, 0.0, 56.2,
          6200.0, 0.0000962, 0.9, 1.2625 * DAY, 0.068, MoonFrame::Laplace, 316.6, 53.5,
          atmosphere(false, "", 0.0, 0.0, 0.0));
  setMoon(at(Body::Io), "Io", Body::Jupiter, 421800.0, 0.004, 0.0, 0.0, 49.1, 330.80, 1.762732, 1.333, 0.0,
          1821490.0, 5959.91547, 0.0, 1.762732 * DAY, 0.63, MoonFrame::Laplace, 268.1, 64.5,
          atmosphere(true, "Trace SO2", 1.0e-7, 0.0, 0.064));
  setMoon(at(Body::Europa), "Europa", Body::Jupiter, 671100.0, 0.009, 0.5, 184.0, 45.0, 345.40, 3.525463, 1.394,
          30.202, 1560800.0, 3202.71210, 0.0, 3.525463 * DAY, 0.67, MoonFrame::Laplace, 268.1, 64.5,
          atmosphere(true, "Trace O2", 1.0e-12, 0.0, 0.032));
  setMoon(at(Body::Ganymede), "Ganymede", Body::Jupiter, 1070400.0, 0.001, 0.2, 58.5, 198.3, 324.77, 7.155588,
          68.301, 137.812, 2631200.0, 9887.83275, 0.1, 7.155588 * DAY, 0.43, MoonFrame::Laplace, 268.2, 64.6,
          atmosphere(true, "Trace O2", 1.0e-9, 0.0, 0.032));
  setMoon(at(Body::Callisto), "Callisto", Body::Jupiter, 1882700.0, 0.007, 0.3, 309.1, 43.8, 87.52, 16.690440,
          277.921, 577.264, 2410300.0, 7179.28340, 0.4, 16.690440 * DAY, 0.17, MoonFrame::Laplace, 268.7, 64.8,
          atmosphere(true, "Trace CO2", 1.0e-11, 0.0, 0.044));
  setMoon(at(Body::Mimas), "Mimas", Body::Saturn, 186000.0, 0.020, 1.6, 66.2, 160.4, 324.62, 0.942422, 0.493,
          0.986, 198200.0, 2.50349, 0.0, 0.942422 * DAY, 0.962, MoonFrame::Laplace, 40.6, 83.5,
          atmosphere(false, "", 0.0, 0.0, 0.0));
  setMoon(at(Body::Enceladus), "Enceladus", Body::Saturn, 238400.0, 0.005, 0.0, 0.0, 119.5, 62.45, 1.370218,
          2.916, 0.0, 252100.0, 7.21037, 0.0, 1.370218 * DAY, 1.0, MoonFrame::Laplace, 40.6, 83.5,
          atmosphere(true, "Trace H2O vapor", 1.0e-7, 0.0, 0.018));
  setMoon(at(Body::Tethys), "Tethys", Body::Saturn, 295000.0, 0.001, 1.1, 273.0, 335.3, 298.82, 1.887802, 0.005,
          4.982, 531100.0, 41.21353, 0.0, 1.887802 * DAY, 0.8, MoonFrame::Laplace, 40.6, 83.5,
          atmosphere(false, "", 0.0, 0.0, 0.0));
  setMoon(at(Body::Dione), "Dione", Body::Saturn, 377700.0, 0.002, 0.0, 0.0, 116.0, 60.54, 2.736916, 11.698,
          0.0, 561400.0, 73.11607, 0.0, 2.736916 * DAY, 0.998, MoonFrame::Laplace, 40.6, 83.5,
          atmosphere(false, "", 0.0, 0.0, 0.0));
  setMoon(at(Body::Rhea), "Rhea", Body::Saturn, 527200.0, 0.001, 0.3, 133.7, 44.3, 234.21, 4.517503, 33.939,
          35.775, 763800.0, 153.9418, 0.0, 4.517503 * DAY, 0.949, MoonFrame::Laplace, 40.6, 83.5,
          atmosphere(false, "", 0.0, 0.0, 0.0));
  setMoon(at(Body::Titan), "Titan", Body::Saturn, 1221900.0, 0.029, 0.3, 78.6, 78.3, 217.69, 15.945448,
          346.680, 687.370, 2574730.0, 8978.1382, 0.0, 15.945448 * DAY, 0.22, MoonFrame::Laplace, 36.4, 84.0,
          atmosphere(true, "N2 94.2%, CH4 5.65%", 146700.0, 21000.0, 0.028));
  setMoon(at(Body::Iapetus), "Iapetus", Body::Saturn, 3561700.0, 0.028, 7.6, 86.5, 254.5, 219.87, 79.331002,
          1662.900, 3130.302, 734300.0, 120.51511, 0.0, 79.331002 * DAY, 0.3, MoonFrame::Laplace, 288.7, 78.9,
          atmosphere(false, "", 0.0, 0.0, 0.0));
  setMoon(at(Body::Miranda), "Miranda", Body::Uranus, 129846.0, 0.001, 4.4, 100.9, 154.8, 71.91, 1.413479,
          8.939, 17.787, 235800.0, 4.3, 0.0, 1.413479 * DAY, 0.32, MoonFrame::Equatorial, 77.3, 15.2,
          atmosphere(false, "", 0.0, 0.0, 0.0));
  setMoon(at(Body::Ariel), "Ariel", Body::Uranus, 190929.0, 0.001, 0.0, 0.0, 9.6, 193.72, 2.520379, 28.901, 0.0,
          578900.0, 83.5, 0.0, 2.520379 * DAY, 0.39, MoonFrame::Equatorial, 77.3, 15.2,
          atmosphere(false, "", 0.0, 0.0, 0.0));
  setMoon(at(Body::Umbriel), "Umbriel", Body::Uranus, 265986.0, 0.004, 0.1, 174.8, 183.4, 253.00, 4.144177,
          64.126, 129.945, 584700.0, 85.1, 0.0, 4.144177 * DAY, 0.21, MoonFrame::Equatorial, 77.3, 15.2,
          atmosphere(false, "", 0.0, 0.0, 0.0));
  setMoon(at(Body::Titania), "Titania", Body::Uranus, 436298.0, 0.002, 0.1, 29.5, 184.0, 68.16, 8.705869,
          579.928, 1644.649, 788900.0, 226.9, 0.0, 8.705869 * DAY, 0.35, MoonFrame::Equatorial, 77.3, 15.2,
          atmosphere(false, "", 0.0, 0.0, 0.0));
  setMoon(at(Body::Oberon), "Oberon", Body::Uranus, 583511.0, 0.002, 0.1, 76.8, 132.2, 143.48, 13.463237,
          158.604, 192.798, 761400.0, 205.3, 0.0, 13.463237 * DAY, 0.31, MoonFrame::Equatorial, 77.3, 15.2,
          atmosphere(false, "", 0.0, 0.0, 0.0));
  // Neptune equatorial frame uses its rotation pole. Triton is retrograde; its node is entered in the prograde
  // reference sense (-177.7 deg) so the standard rotation formula reproduces the J2000 Horizons position.
  setMoon(at(Body::Triton), "Triton", Body::Neptune, 354800.0, 0.000, 157.3, -177.7, 0.0, 62.68, 5.8792,
          675.2, 299.4, 1352600.0, 1428.49546, 0.0, 5.8792 * DAY, 0.76, MoonFrame::Equatorial, 299.36, 43.46,
          atmosphere(true, "N2 99.9%, CH4 0.1%", 1.4, 8000.0, 0.028));
  setMoon(at(Body::Charon), "Charon", Body::Pluto, 19600.0, 0.000, 0.0, 0.0, 0.0, 304.13, 6.387222, 0.0, 0.0,
          606000.0, 106.1, 0.0, 6.387222 * DAY, 0.372, MoonFrame::Equatorial, 132.993, -6.163,
          atmosphere(false, "", 0.0, 0.0, 0.0));

  return t;
}

const std::array<Elements, BODY_COUNT>& table() {
  static const std::array<Elements, BODY_COUNT> t = buildTable();
  return t;
}

struct RawOrbit {
  Vec3d pos;
  Vec3d vel;
  double meanAnomaly = 0;
  double eccentricAnomaly = 0;
  double trueAnomaly = 0;
  double radius = 0;
  double a = 0;
  double e = 0;
  double inc = 0;
  double node = 0;
  double omega = 0;
};

RawOrbit orbitForElements(const Elements& el, double secondsSinceJ2000) {
  RawOrbit out;
  const double t = secondsSinceJ2000;
  out.a = el.semiMajorAxisM + el.semiMajorAxisRateMPerS * t;
  out.e = std::clamp(el.eccentricity + el.eccentricityRatePerS * t, 0.0, 0.95);
  out.inc = el.inclinationRad + el.inclinationRateRadS * t;
  out.node = el.longitudeAscendingNodeRad + el.longitudeAscendingNodeRateRadS * t;
  out.omega = el.argumentOfPeriapsisRad + el.argumentOfPeriapsisRateRadS * t;
  double n = el.meanMotionRadS;
  if (!(n > 0.0)) {
    const double parentMu = el.parent == Body::Sun ? motionMu(elements(el.parent)) : elements(el.parent).bareMuM3S2;
    const double selfMu = el.parent == Body::Sun ? motionMu(el) : el.muM3S2;
    n = std::sqrt((parentMu + selfMu) / (out.a * out.a * out.a));
  }
  out.meanAnomaly = wrapTwoPi(el.meanAnomalyJ2000Rad + n * t);
  out.eccentricAnomaly = solveKepler(out.meanAnomaly, out.e, 8);
  const double E = out.eccentricAnomaly;
  const double cE = std::cos(E), sE = std::sin(E);
  const double sq = std::sqrt(std::max(0.0, 1.0 - out.e * out.e));
  out.radius = out.a * (1.0 - out.e * cE);
  out.trueAnomaly = std::atan2(sq * sE, cE - out.e);
  const Vec3d orb{ out.a * (cE - out.e), out.a * sq * sE, 0.0 };
  const double Edot = n / (1.0 - out.e * cE);
  const Vec3d velOrb{ -out.a * sE * Edot, out.a * sq * cE * Edot, 0.0 };
  if (el.moonFrame == MoonFrame::Ecliptic) {
    out.pos = rotateOrbit(orb, out.omega, out.inc, out.node);
    out.vel = rotateOrbit(velOrb, out.omega, out.inc, out.node);
  } else {
    const Vec3d localPos = rotateOrbit(orb, out.omega, out.inc, out.node);
    const Vec3d localVel = rotateOrbit(velOrb, out.omega, out.inc, out.node);
    out.pos = localPlaneToEcliptic(localPos, el.laplacePoleRaRad, el.laplacePoleDecRad);
    out.vel = localPlaneToEcliptic(localVel, el.laplacePoleRaRad, el.laplacePoleDecRad);
  }
  return out;
}

OrbitEvaluation toEvaluation(const RawOrbit& r) {
  OrbitEvaluation o;
  o.relativeM = r.pos;
  o.velocityMps = r.vel;
  o.meanAnomalyRad = r.meanAnomaly;
  o.eccentricAnomalyRad = r.eccentricAnomaly;
  o.trueAnomalyRad = r.trueAnomaly;
  o.radiusM = r.radius;
  o.semiMajorAxisM = r.a;
  o.eccentricity = r.e;
  o.inclinationRad = r.inc;
  o.longitudeAscendingNodeRad = r.node;
  o.argumentOfPeriapsisRad = r.omega;
  return o;
}

constexpr std::size_t kGapCount = 5;
constexpr double kKirkwoodGaps[kGapCount][2] = {
  { 2.065, 0.018 },  // 4:1
  { 2.500, 0.025 },  // 3:1
  { 2.820, 0.020 },  // 5:2
  { 2.950, 0.020 },  // 7:3
  { 3.270, 0.030 },  // 2:1
};

std::uint64_t splitmix64(std::uint64_t x) {
  x += 0x9e3779b97f4a7c15ULL;
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
  return x ^ (x >> 31);
}

double random01(std::uint64_t seed, std::uint64_t salt) {
  return static_cast<double>(splitmix64(seed ^ (salt * 0xd1b54a32d192ed03ULL)) >> 11) *
         (1.0 / 9007199254740992.0);
}

}  // namespace

const Elements& elements(Body body) {
  const int i = static_cast<int>(body);
  if (i < 0 || i >= BODY_COUNT) return table()[0];
  return table()[static_cast<std::size_t>(i)];
}

int bodyIndex(const char* name) {
  if (!name) return -1;
  for (int i = 0; i < BODY_COUNT; ++i)
    if (std::string(table()[static_cast<std::size_t>(i)].name) == name) return i;
  return -1;
}

const char* bodyName(Body body) { return elements(body).name; }

double solveKepler(double meanAnomalyRad, double eccentricity, int iterations) {
  const double e = std::clamp(eccentricity, 0.0, 0.95);
  const double m = wrapTwoPi(meanAnomalyRad);
  double E = e < 0.8 ? m : PI;
  const int n = std::max(1, iterations);
  for (int i = 0; i < n; ++i) {
    const double f = E - e * std::sin(E) - m;
    const double fp = 1.0 - e * std::cos(E);
    if (std::fabs(fp) < 1e-14) break;
    E -= f / fp;
  }
  return E;
}

OrbitEvaluation evaluateOrbit(Body body, double secondsSinceJ2000) {
  if (body == Body::Sun) return {};
  const Elements& el = elements(body);
  if (body == Body::Earth) {
    // JPL Table 1 tabulates the Earth-Moon barycentre. Remove the Moon's offset from the barycentre so the Earth
    // centre is the rendered body, while heliocentric mean motion uses the Earth+Moon GM.
    const RawOrbit emb = orbitForElements(el, secondsSinceJ2000);
    const RawOrbit moon = orbitForElements(elements(Body::Moon), secondsSinceJ2000);
    const double earthMu = el.bareMuM3S2 > 0.0 ? el.bareMuM3S2 : el.muM3S2;
    const double moonMu = elements(Body::Moon).muM3S2;
    const double moonFraction = moonMu / (earthMu + moonMu);
    OrbitEvaluation o = toEvaluation(emb);
    o.relativeM = emb.pos - moon.pos * moonFraction;
    o.velocityMps = emb.vel - moon.vel * moonFraction;
    o.radiusM = length(o.relativeM);
    return o;
  }
  const RawOrbit r = orbitForElements(el, secondsSinceJ2000);
  return toEvaluation(r);
}

void SolarSystem::setPlanetScale(double scale) {
  if (!std::isfinite(scale) || scale <= 0.0) scale = 1.0;
  scale_ = scale;
}

BodyState SolarSystem::state(Body body, double secondsSinceJ2000) const {
  BodyState out;
  out.body = body;
  const Elements& el = elements(body);
  out.semiMajorAxisM = el.semiMajorAxisM * scale_;
  out.radiusM = el.radiusM * scale_;
  out.polarRadiusM = (el.polarRadiusM > 0.0 ? el.polarRadiusM : el.radiusM) * scale_;
  out.muM3S2 = el.bareMuM3S2 > 0.0 ? el.bareMuM3S2 : el.muM3S2;
  out.systemMuM3S2 = motionMu(el);
  out.albedo = el.albedo;
  out.spinAxis = unit({ 0.0, std::sin(el.axialTiltRad), std::cos(el.axialTiltRad) });
  const double spinPeriod = std::fabs(el.siderealSpinPeriodS) > 1e-9 ? el.siderealSpinPeriodS : 1.0;
  out.spinAngleRad = wrapTwoPi(2.0 * PI * secondsSinceJ2000 / spinPeriod);

  if (body == Body::Sun) {
    out.valid = true;
    return out;
  }
  const OrbitEvaluation orb = evaluateOrbit(body, secondsSinceJ2000);
  out.parentRelativeM = orb.relativeM * scale_;
  out.orbitalRadiusM = orb.radiusM * scale_;
  out.meanAnomalyRad = orb.meanAnomalyRad;
  out.eccentricAnomalyRad = orb.eccentricAnomalyRad;
  out.trueAnomalyRad = orb.trueAnomalyRad;
  out.velocityMps = orb.velocityMps * scale_;
  out.semiMajorAxisM = orb.semiMajorAxisM * scale_;

  if (el.parent == Body::Sun) {
    out.heliocentricM = out.parentRelativeM;
  } else {
    const BodyState parent = state(el.parent, secondsSinceJ2000);
    out.heliocentricM = parent.heliocentricM + out.parentRelativeM;
    out.velocityMps = parent.velocityMps + orb.velocityMps * scale_;
  }
  if (el.parent != Body::Sun) {
    const double parentMu = elements(el.parent).bareMuM3S2 > 0.0 ? elements(el.parent).bareMuM3S2
                                                                  : elements(el.parent).muM3S2;
    if (parentMu > 0.0) {
      const double massRatio = el.muM3S2 / (3.0 * parentMu);
      out.hillRadiusM = el.semiMajorAxisM * (1.0 - el.eccentricity) * std::cbrt(massRatio) * scale_;
    }
  } else {
    const double sunMu = motionMu(elements(Body::Sun));
    if (sunMu > 0.0) {
      const double massRatio = motionMu(el) / (3.0 * sunMu);
      out.hillRadiusM = el.semiMajorAxisM * (1.0 - el.eccentricity) * std::cbrt(massRatio) * scale_;
    }
  }
  out.valid = true;
  return out;
}

std::array<BodyState, BODY_COUNT> SolarSystem::states(double secondsSinceJ2000) const {
  std::array<BodyState, BODY_COUNT> out;
  for (int i = 0; i < BODY_COUNT; ++i) out[static_cast<std::size_t>(i)] = state(static_cast<Body>(i), secondsSinceJ2000);
  return out;
}

Body SolarSystem::dominantBody(Vec3d heliocentricPositionM, double secondsSinceJ2000) const {
  // Deepest Hill spheres first, then planets, then the Sun. Major moons are included where their spheres are larger
  // than the patch tolerance; the list is ordered from inner to outer so Earth's Moon is tested before Earth.
  const Body order[] = {
    Body::Phobos, Body::Deimos, Body::Io, Body::Europa, Body::Ganymede, Body::Callisto,
    Body::Mimas, Body::Enceladus, Body::Tethys, Body::Dione, Body::Rhea, Body::Titan, Body::Iapetus,
    Body::Miranda, Body::Ariel, Body::Umbriel, Body::Titania, Body::Oberon, Body::Triton, Body::Charon,
    Body::Moon, Body::Earth, Body::Mercury, Body::Venus, Body::Mars, Body::Jupiter, Body::Saturn,
    Body::Uranus, Body::Neptune, Body::Pluto, Body::Ceres, Body::Eris, Body::Haumea, Body::Makemake
  };
  for (Body b : order) {
    const BodyState s = state(b, secondsSinceJ2000);
    if (!s.valid || s.hillRadiusM <= 0.0) continue;
    if (length(heliocentricPositionM - s.heliocentricM) <= s.hillRadiusM) return b;
  }
  return Body::Sun;
}

Vec3d SolarSystem::gravity(Vec3d heliocentricPositionM, double secondsSinceJ2000, Body* around) const {
  const Body b = dominantBody(heliocentricPositionM, secondsSinceJ2000);
  if (around) *around = b;
  const BodyState s = state(b, secondsSinceJ2000);
  const Vec3d r = s.heliocentricM - heliocentricPositionM;
  const double d2 = dot(r, r);
  if (d2 <= 0.0) return {};
  const double inv = 1.0 / (d2 * std::sqrt(d2));
  return r * (s.muM3S2 * inv);
}

double SolarSystem::angularRadiusRad(const BodyState& body, Vec3d observerHeliocentricM) {
  const double dist = length(body.heliocentricM - observerHeliocentricM);
  if (!(dist > body.radiusM) || body.radiusM <= 0.0) return 0.0;
  return std::asin(std::clamp(body.radiusM / dist, 0.0, 1.0));
}

double SolarSystem::angularDiameterPx(const BodyState& body, Vec3d observerHeliocentricM, double fy, double resY) {
  if (!(fy > 0.0) || !(resY > 0.0)) return 0.0;
  const double angular = 2.0 * angularRadiusRad(body, observerHeliocentricM);
  return angular * fy * resY * 0.5;
}

double SolarSystem::irradianceRelative(const Elements& el, double heliocentricRadiusM) {
  (void)el;
  return inverseSquareSolarFlux(heliocentricRadiusM);
}

// -------------------------------------------------------------------------------------------------------------
// Statistical belts
// -------------------------------------------------------------------------------------------------------------
const char* beltPopulationName(BeltPopulation population) {
  switch (population) {
    case BeltPopulation::MainInner: return "MainInner";
    case BeltPopulation::MainMiddle: return "MainMiddle";
    case BeltPopulation::MainOuter: return "MainOuter";
    case BeltPopulation::Hungaria: return "Hungaria";
    case BeltPopulation::Cybele: return "Cybele";
    case BeltPopulation::Hilda: return "Hilda";
    case BeltPopulation::JupiterL4: return "JupiterL4";
    case BeltPopulation::JupiterL5: return "JupiterL5";
    case BeltPopulation::KuiperCold: return "KuiperCold";
    case BeltPopulation::KuiperHot: return "KuiperHot";
    case BeltPopulation::Plutino: return "Plutino";
    case BeltPopulation::HaumeaFamily: return "HaumeaFamily";
    case BeltPopulation::ScatteredDisk: return "ScatteredDisk";
    default: return "Unknown";
  }
}

int beltPopulationIndex(const char* name) {
  if (!name) return -1;
  for (int i = 0; i < BELT_POPULATION_COUNT; ++i)
    if (std::string(beltPopulationName(static_cast<BeltPopulation>(i))) == name) return i;
  return -1;
}

bool isKirkwoodGap(double semiMajorAxisAU) {
  for (std::size_t i = 0; i < kGapCount; ++i)
    if (std::fabs(semiMajorAxisAU - kKirkwoodGaps[i][0]) < kKirkwoodGaps[i][1]) return true;
  return false;
}

double mainBeltDensityWeight(double semiMajorAxisAU) {
  if (!std::isfinite(semiMajorAxisAU) || semiMajorAxisAU < 1.7 || semiMajorAxisAU > 4.3) return 0.0;
  if (isKirkwoodGap(semiMajorAxisAU)) return 0.0;
  // Broad radial profile with the classical inner/middle/outer zones and the Cybele/Hilda tails.
  if (semiMajorAxisAU < 2.0) return 0.35;   // Hungaria
  if (semiMajorAxisAU < 2.5) return 1.0;    // inner main belt
  if (semiMajorAxisAU < 2.8) return 1.15;   // middle main belt
  if (semiMajorAxisAU < 3.3) return 0.90;   // outer main belt
  if (semiMajorAxisAU < 3.7) return 0.25;   // Cybele
  if (semiMajorAxisAU < 4.2) return 0.18;   // Hilda
  return 0.05;
}

namespace {

struct BeltSpec {
  double aMin, aMax;
  double eMin, eMax;
  double iMinDeg, iMaxDeg;
  int zone;  // 0 main with Kirkwood gaps, 1 Trojan, 2 Kuiper cold, 3 Kuiper hot, 4 plutino, 5 Haumea, 6 scattered
  double sampleRadiusMinM, sampleRadiusMaxM;
  double albedoMin, albedoMax;
};

constexpr BeltSpec kBeltSpecs[BELT_POPULATION_COUNT] = {
    { 2.10, 2.50, 0.00, 0.18, 0.0, 10.0, 0, 300.0, 50000.0, 0.04, 0.30 },   // MainInner
    { 2.50, 2.80, 0.00, 0.22, 0.0, 15.0, 0, 300.0, 50000.0, 0.04, 0.30 },   // MainMiddle
    { 2.80, 3.30, 0.00, 0.25, 0.0, 20.0, 0, 300.0, 50000.0, 0.04, 0.30 },   // MainOuter
    { 1.78, 2.00, 0.02, 0.18, 16.0, 27.0, 0, 300.0, 40000.0, 0.05, 0.35 },  // Hungaria
    { 3.30, 3.70, 0.05, 0.30, 5.0, 25.0, 0, 300.0, 50000.0, 0.03, 0.25 },   // Cybele
    { 3.90, 4.20, 0.10, 0.35, 5.0, 20.0, 0, 300.0, 50000.0, 0.03, 0.25 },   // Hilda
    { 5.00, 5.40, 0.00, 0.12, 0.0, 25.0, 1, 300.0, 60000.0, 0.03, 0.20 },   // JupiterL4
    { 5.00, 5.40, 0.00, 0.12, 0.0, 25.0, 1, 300.0, 60000.0, 0.03, 0.20 },   // JupiterL5
    { 42.0, 48.0, 0.00, 0.08, 0.0, 5.0, 2, 2000.0, 350000.0, 0.05, 0.60 },  // KuiperCold
    { 42.0, 48.0, 0.08, 0.30, 5.0, 30.0, 3, 2000.0, 350000.0, 0.05, 0.55 }, // KuiperHot
    { 39.0, 39.9, 0.10, 0.30, 5.0, 25.0, 4, 2000.0, 300000.0, 0.04, 0.45 }, // Plutino
    { 42.5, 43.7, 0.15, 0.25, 26.0, 30.0, 5, 1500.0, 250000.0, 0.05, 0.50 }, // HaumeaFamily
    { 50.0, 100.0, 0.30, 0.70, 0.0, 40.0, 6, 2000.0, 400000.0, 0.04, 0.40 }, // ScatteredDisk
};

RawOrbit keplerState(double aM, double e, double incRad, double nodeRad, double omegaRad, double mRad,
                     double nRadS) {
  RawOrbit out;
  out.a = aM;
  out.e = std::clamp(e, 0.0, 0.95);
  out.inc = incRad;
  out.node = nodeRad;
  out.omega = omegaRad;
  out.meanAnomaly = wrapTwoPi(mRad);
  out.eccentricAnomaly = solveKepler(out.meanAnomaly, out.e, 8);
  const double E = out.eccentricAnomaly;
  const double cE = std::cos(E), sE = std::sin(E);
  const double sq = std::sqrt(std::max(0.0, 1.0 - out.e * out.e));
  out.radius = out.a * (1.0 - out.e * cE);
  out.trueAnomaly = std::atan2(sq * sE, cE - out.e);
  const Vec3d orb{ out.a * (cE - out.e), out.a * sq * sE, 0.0 };
  const double Edot = nRadS / (1.0 - out.e * cE);
  const Vec3d velOrb{ -out.a * sE * Edot, out.a * sq * cE * Edot, 0.0 };
  out.pos = rotateOrbit(orb, out.omega, out.inc, out.node);
  out.vel = rotateOrbit(velOrb, out.omega, out.inc, out.node);
  return out;
}

}  // namespace

BeltBodySample sampleBeltBody(BeltPopulation population, std::uint64_t index, double secondsSinceJ2000) {
  const int pi = std::clamp(static_cast<int>(population), 0, BELT_POPULATION_COUNT - 1);
  const BeltSpec& s = kBeltSpecs[pi];
  const std::uint64_t seed = splitmix64((static_cast<std::uint64_t>(pi) << 48) ^ index ^ 0x5a17c0deULL);
  auto rnd = [&](std::uint64_t salt) { return random01(seed, salt); };

  double aAU = s.aMin + (s.aMax - s.aMin) * rnd(1);
  double ecc = s.eMin + (s.eMax - s.eMin) * rnd(2);
  double incDeg = s.iMinDeg + (s.iMaxDeg - s.iMinDeg) * rnd(3);
  double nodeDeg = 360.0 * rnd(4);
  double omegaDeg = 360.0 * rnd(5);
  double meanAnomalyDeg = 360.0 * rnd(6);

  if (s.zone == 0) {
    for (int attempt = 0; attempt < 64; ++attempt) {
      const double candidate = s.aMin + (s.aMax - s.aMin) * rnd(100 + static_cast<std::uint64_t>(attempt));
      if (!isKirkwoodGap(candidate)) {
        aAU = candidate;
        break;
      }
    }
  } else if (s.zone == 1) {
    // Jupiter Trojans librate around L4/L5, 60 deg ahead/behind Jupiter's mean longitude.
    const OrbitEvaluation jup = evaluateOrbit(Body::Jupiter, secondsSinceJ2000);
    const double jLon = std::atan2(jup.relativeM.y, jup.relativeM.x);
    const double sign = population == BeltPopulation::JupiterL4 ? 1.0 : -1.0;
    const double libration = (rnd(7) - 0.5) * 28.0 * DEG;
    const double targetLon = jLon + sign * (PI / 3.0) + libration;
    aAU = 5.20 + (rnd(8) - 0.5) * 0.10;
    // Solve M so that the osculating longitude lands in the chosen swarm.
    meanAnomalyDeg = (targetLon - nodeDeg * DEG - omegaDeg * DEG) / DEG;
    incDeg = (rnd(3)) * 28.0;
    ecc = std::pow(rnd(2), 1.5) * 0.16;
  } else if (s.zone == 2 || s.zone == 3) {
    // Classical Kuiper belt: a gentle concentration near 43-45 AU, with cold/hot e/i split.
    aAU = 42.0 + 6.0 * std::pow(rnd(1), 0.85);
  } else if (s.zone == 4) {
    // 2:3 Neptune resonance (plutinos).
    aAU = 39.35 + (rnd(1) - 0.5) * 0.65;
  } else if (s.zone == 5) {
    // Haumea collisional family: clustered in proper elements around Haumea.
    aAU = 42.9 + (rnd(1) - 0.5) * 1.0;
    ecc = 0.19 + (rnd(2) - 0.5) * 0.10;
    incDeg = 28.0 + (rnd(3) - 0.5) * 3.0;
    nodeDeg = 122.0 + (rnd(4) - 0.5) * 12.0;
    omegaDeg = 240.0 + (rnd(5) - 0.5) * 24.0;
  } else if (s.zone == 6) {
    // Scattered disk: require perihelion q > 30 AU so samples do not cross into the Kuiper belt interior.
    for (int attempt = 0; attempt < 64; ++attempt) {
      aAU = 50.0 + 50.0 * rnd(200 + static_cast<std::uint64_t>(attempt));
      ecc = 0.30 + 0.40 * rnd(300 + static_cast<std::uint64_t>(attempt));
      if (aAU * (1.0 - ecc) > 30.0) break;
    }
    if (aAU * (1.0 - ecc) <= 30.0) ecc = 1.0 - 31.0 / aAU;
  }

  const double aM = aAU * AU;
  const double muSun = motionMu(elements(Body::Sun));
  const double n = std::sqrt(muSun / (aM * aM * aM));
  const double node = wrapTwoPi(nodeDeg * DEG);
  const double omega = wrapTwoPi(omegaDeg * DEG);
  const double mAnom = wrapTwoPi(meanAnomalyDeg * DEG);
  const double inc = incDeg * DEG;
  const RawOrbit raw = keplerState(aM, ecc, inc, node, omega, mAnom, n);

  BeltBodySample out;
  out.id = seed;
  out.population = static_cast<BeltPopulation>(pi);
  out.semiMajorAxisM = aM;
  out.eccentricity = ecc;
  out.inclinationRad = inc;
  out.longitudeAscendingNodeRad = node;
  out.argumentOfPeriapsisRad = omega;
  out.meanAnomalyRad = mAnom;
  out.meanMotionRadS = n;
  // Physical radii stay small; a handful of hero bodies carry the large diameters.
  const double u = rnd(9);
  out.radiusM = s.sampleRadiusMinM + (s.sampleRadiusMaxM - s.sampleRadiusMinM) * u * u * u;
  // Taxonomic albedo group: C dark carbonaceous, S silicaceous, M metallic, or icy TNO beyond Neptune.
  const double taxDraw = rnd(11);
  if (s.zone >= 2) {
    out.taxonomy = TaxonomyClass::IcyTNO;
  } else if (s.zone == 1) {
    out.taxonomy = taxDraw < 0.86 ? TaxonomyClass::C : (taxDraw < 0.94 ? TaxonomyClass::S : TaxonomyClass::M);
  } else if (pi == 0 || pi == 3) {  // Hungaria and inner main belt: silicate-rich
    out.taxonomy = taxDraw < 0.25 ? TaxonomyClass::C : (taxDraw < 0.80 ? TaxonomyClass::S : TaxonomyClass::M);
  } else if (pi == 1) {
    out.taxonomy = taxDraw < 0.45 ? TaxonomyClass::C : (taxDraw < 0.85 ? TaxonomyClass::S : TaxonomyClass::M);
  } else {
    out.taxonomy = taxDraw < 0.65 ? TaxonomyClass::C : (taxDraw < 0.90 ? TaxonomyClass::S : TaxonomyClass::M);
  }
  double pMin = 0.03, pMax = 0.12;
  switch (out.taxonomy) {
    case TaxonomyClass::C: pMin = 0.03; pMax = 0.12; break;
    case TaxonomyClass::S: pMin = 0.12; pMax = 0.30; break;
    case TaxonomyClass::M: pMin = 0.10; pMax = 0.28; break;
    case TaxonomyClass::IcyTNO: pMin = 0.05; pMax = s.zone == 6 ? 0.40 : 0.60; break;
  }
  out.albedo = pMin + (pMax - pMin) * rnd(12);
  out.slopeG = 0.15;  // default when unmeasured
  out.absoluteMagnitudeH = absoluteMagnitudeHFromDiameter(2.0 * out.radiusM / 1000.0, out.albedo);
  out.epochS = secondsSinceJ2000;
  out.heliocentricM = raw.pos;
  out.velocityMps = raw.vel;
  return out;
}

std::vector<BeltBodySample> sampleBelt(BeltPopulation population, int count, double secondsSinceJ2000) {
  std::vector<BeltBodySample> out;
  if (count <= 0) return out;
  out.reserve(static_cast<std::size_t>(count));
  for (int i = 0; i < count; ++i)
    out.push_back(sampleBeltBody(population, static_cast<std::uint64_t>(i), secondsSinceJ2000));
  return out;
}

const std::vector<IrregularMoon>& irregularMoons() {
  // JPL Planetary Satellite Mean Elements (ecliptic J2000) and published effective radii. These are catalog
  // points, not full spherical body entries; a=km, angles=deg, P=days, radius=km.
  struct Raw {
    const char* name;
    Body parent;
    double aKm, e, wDeg, mDeg, iDeg, nodeDeg, pDays, radiusKm;
  };
  static constexpr Raw raw[] = {
      { "Himalia", Body::Jupiter, 11439000.0, 0.160, 321.1, 78.3, 28.4, 64.2, 249.9090, 85.0 },
      { "Elara", Body::Jupiter, 11710700.0, 0.212, 129.9, 346.9, 27.8, 112.8, 258.8861, 43.0 },
      { "Pasiphae", Body::Jupiter, 23463200.0, 0.412, 172.8, 279.3, 148.3, 315.7, 734.4215, 30.0 },
      { "Sinope", Body::Jupiter, 23679300.0, 0.262, 354.3, 157.4, 157.3, 308.0, 744.5951, 19.0 },
      { "Lysithea", Body::Jupiter, 11699100.0, 0.117, 48.3, 328.5, 27.7, 9.2, 258.5035, 18.0 },
      { "Carme", Body::Jupiter, 23139200.0, 0.261, 6.5, 259.5, 164.6, 115.5, 719.2806, 23.0 },
      { "Ananke", Body::Jupiter, 21029500.0, 0.238, 78.8, 271.7, 147.6, 13.7, 623.1097, 14.0 },
      { "Leda", Body::Jupiter, 11145200.0, 0.162, 271.3, 232.6, 28.2, 216.9, 240.3264, 10.0 },
      { "Callirrhoe", Body::Jupiter, 23789400.0, 0.290, 13.5, 117.9, 144.9, 278.2, 749.7910, 4.3 },
      { "Themisto", Body::Jupiter, 7397000.0, 0.257, 236.3, 289.1, 44.3, 202.7, 129.9681, 8.0 },
      { "Siarnaq", Body::Saturn, 17881100.0, 0.308, 68.4, 62.7, 47.8, 64.0, 892.6799, 40.0 },
      { "Albiorix", Body::Saturn, 16329200.0, 0.482, 62.8, 155.0, 36.8, 111.1, 779.0701, 32.0 },
      { "Tarvos", Body::Saturn, 18216600.0, 0.522, 282.9, 64.5, 37.8, 95.7, 917.9840, 15.0 },
      { "Ijiraq", Body::Saturn, 11344700.0, 0.293, 68.6, 83.4, 49.2, 152.5, 451.1201, 12.0 },
      { "Kiviuq", Body::Saturn, 11307400.0, 0.275, 91.8, 183.2, 48.0, 352.7, 448.9076, 16.0 },
      { "Ymir", Body::Saturn, 22955600.0, 0.338, 45.3, 167.5, 172.3, 204.5, 1298.6819, 18.0 },
      { "Paaliaq", Body::Saturn, 14997700.0, 0.378, 237.6, 318.2, 48.5, 353.2, 685.7153, 22.0 },
      { "Skathi", Body::Saturn, 15575400.0, 0.281, 202.3, 269.3, 151.6, 284.1, 725.7313, 8.0 },
      { "Thrymr", Body::Saturn, 20330500.0, 0.467, 92.2, 216.2, 175.0, 247.3, 1082.2292, 8.0 },
      { "Farbauti", Body::Saturn, 20290700.0, 0.249, 343.6, 9.0, 156.2, 138.0, 1079.1243, 5.0 },
      { "Caliban", Body::Uranus, 7167000.0, 0.200, 349.7, 241.2, 141.4, 174.9, 580.0, 36.0 },
      { "Sycorax", Body::Uranus, 12193200.0, 0.520, 25.4, 332.1, 157.0, 267.1, 1286.0, 75.0 },
      { "Prospero", Body::Uranus, 16221000.0, 0.441, 180.4, 197.6, 149.4, 324.5, 1974.0, 50.0 },
      { "Setebos", Body::Uranus, 17519800.0, 0.579, 356.1, 148.0, 153.9, 244.7, 2215.0, 24.0 },
      { "Stephano", Body::Uranus, 7951400.0, 0.235, 17.1, 164.4, 143.6, 193.3, 677.0, 16.0 },
      { "Trinculo", Body::Uranus, 8502600.0, 0.220, 162.2, 55.6, 167.1, 196.5, 749.0, 9.0 },
      { "Francisco", Body::Uranus, 4275700.0, 0.144, 137.6, 288.4, 146.8, 101.9, 267.0, 6.0 },
      { "Margaret", Body::Uranus, 14425000.0, 0.642, 90.7, 115.9, 60.5, 0.9, 1655.0, 5.0 },
      { "Ferdinand", Body::Uranus, 20421400.0, 0.395, 166.9, 172.3, 169.2, 223.9, 2788.0, 10.0 },
      { "Nereid", Body::Neptune, 5513900.0, 0.751, 296.8, 318.5, 5.1, 319.5, 360.133039, 170.0 },
      { "Halimede", Body::Neptune, 16590500.0, 0.521, 157.9, 135.8, 119.6, 198.5, 1879.0, 31.0 },
      { "Psamathe", Body::Neptune, 47646600.0, 0.413, 148.2, 183.2, 127.8, 302.9, 9149.0, 20.0 },
      { "Sao", Body::Neptune, 22239900.0, 0.296, 93.5, 178.5, 50.2, 41.8, 2919.0, 22.0 },
      { "Laomedeia", Body::Neptune, 23499900.0, 0.419, 146.2, 248.1, 36.9, 57.6, 3168.0, 21.0 },
      { "Neso", Body::Neptune, 49897800.0, 0.455, 89.8, 13.8, 128.4, 55.4, 9805.0, 30.0 },
  };
  static const std::vector<IrregularMoon> list = [] {
    std::vector<IrregularMoon> v;
    v.reserve(sizeof(raw) / sizeof(raw[0]));
    for (std::size_t i = 0; i < sizeof(raw) / sizeof(raw[0]); ++i) {
      const Raw& r = raw[i];
      IrregularMoon m;
      m.name = r.name;
      m.parent = r.parent;
      m.seed = splitmix64(0x9e3779b97f4a7c15ULL ^ i);
      m.semiMajorAxisM = r.aKm * 1000.0;
      m.eccentricity = r.e;
      m.inclinationRad = r.iDeg * DEG;
      m.nodeRad = r.nodeDeg * DEG;
      m.argumentOfPeriapsisRad = r.wDeg * DEG;
      m.meanAnomalyJ2000Rad = wrapTwoPi(r.mDeg * DEG);
      m.periodS = r.pDays * 86400.0;
      m.radiusM = r.radiusKm * 1000.0;
      m.retrograde = r.iDeg > 90.0;
      v.push_back(m);
    }
    return v;
  }();
  return list;
}

IrregularMoonState irregularMoonState(std::size_t catalogIndex, double secondsSinceJ2000, double planetScale) {
  IrregularMoonState out;
  const auto& list = irregularMoons();
  if (catalogIndex >= list.size()) return out;
  const IrregularMoon& m = list[catalogIndex];
  const Elements pe = elements(m.parent);
  const double mu = pe.bareMuM3S2 > 0.0 ? pe.bareMuM3S2 : motionMu(pe);
  const double n = std::sqrt(mu / (m.semiMajorAxisM * m.semiMajorAxisM * m.semiMajorAxisM));
  const double M = wrapTwoPi(m.meanAnomalyJ2000Rad + n * secondsSinceJ2000);
  const RawOrbit raw = keplerState(m.semiMajorAxisM, m.eccentricity, m.inclinationRad, m.nodeRad,
                                   m.argumentOfPeriapsisRad, M, n);
  SolarSystem sys;
  sys.setPlanetScale(planetScale);
  const BodyState parent = sys.state(m.parent, secondsSinceJ2000);
  out.valid = true;
  out.seed = m.seed;
  out.parent = m.parent;
  out.parentRelativeM = raw.pos * planetScale;
  out.heliocentricM = parent.heliocentricM + out.parentRelativeM;
  out.velocityMps = parent.velocityMps + raw.vel * planetScale;
  return out;
}

// -------------------------------------------------------------------------------------------------------------
// Photometry
// -------------------------------------------------------------------------------------------------------------
namespace {

constexpr double kFlatteningUranus = 0.0022927;
constexpr double kSaturnEquatorialRadiusKm = 60268.0;
constexpr double kSaturnPolarRadiusKm = 54364.0;

Vec3d eclipticToEquatorial(Vec3d v) {
  const double ce = std::cos(OBLIQUITY_J2000_RAD), se = std::sin(OBLIQUITY_J2000_RAD);
  return { v.x, ce * v.y - se * v.z, se * v.y + ce * v.z };
}

Vec3d poleEquatorialFromRaDecDeg(double raDeg, double decDeg) {
  const double ra = raDeg * DEG, dec = decDeg * DEG;
  return { std::cos(dec) * std::cos(ra), std::cos(dec) * std::sin(ra), std::sin(dec) };
}

Vec3d saturnPoleEcliptic() {
  // Mallama & Hilton (2018) / Skyfield ICRF pole, converted to the J2000 ecliptic frame.
  static const Vec3d pole = unit(equatorialToEcliptic(unit({ 0.08547883, 0.07323576, 0.99364475 })));
  return pole;
}

Vec3d uranusPoleEcliptic() {
  // North rotation pole (IAU RA=77.3 deg, Dec=+15.2 deg); the 97.77 deg obliquity makes this pole
  // point slightly south of the ecliptic normal, opposite the moon Laplace-plane convention.
  static const Vec3d pole = unit(equatorialToEcliptic(unit({ 0.21199958, 0.94155916, 0.26176809 })));
  return pole;
}

Vec3d marsPoleEquatorial(double secondsSinceJ2000) {
  const double T = secondsSinceJ2000 / (36525.0 * DAY);
  return poleEquatorialFromRaDecDeg(317.68143 - 0.1061 * T, 52.88650 - 0.0609 * T);
}

double wrapDegrees360(double x) {
  double y = std::fmod(x, 360.0);
  if (y < 0.0) y += 360.0;
  return y;
}

// Sub-observer / sub-solar west planetographic longitude of Mars from its IAU prime-meridian rotation model.
double marsWestLongitudeDeg(const Vec3d& marsHelioEcl, const Vec3d& towardHelioEcl, double secondsSinceJ2000) {
  const Vec3d eq = eclipticToEquatorial(unit(towardHelioEcl - marsHelioEcl));
  const Vec3d pole = marsPoleEquatorial(secondsSinceJ2000);
  const double ra = std::atan2(pole.y, pole.x);
  const double dec = std::asin(std::clamp(pole.z, -1.0, 1.0));
  const Vec3d P{ -std::sin(ra), std::cos(ra), 0.0 };
  const Vec3d Q{ -std::sin(dec) * std::cos(ra), -std::sin(dec) * std::sin(ra), std::cos(dec) };
  const double angle = std::atan2(dot(eq, P), dot(eq, Q)) / DEG;
  const double d = secondsSinceJ2000 / DAY;
  const double W = wrapDegrees360(176.901 + 350.8919830 * d);
  return wrapDegrees360(W - angle);
}

constexpr double kMarsL1[40] = {
    0.024, 0.034, 0.036, 0.045, 0.038, 0.023, 0.015, 0.011, 0.000, -0.012,
    -0.018, -0.036, -0.044, -0.059, -0.060, -0.055, -0.043, -0.041, -0.041, -0.036,
    -0.036, -0.018, -0.038, -0.011, 0.002, 0.004, 0.018, 0.019, 0.035, 0.050,
    0.035, 0.027, 0.037, 0.048, 0.025, 0.022, 0.024, 0.034, 0.036, 0.045};

constexpr double kMarsL2[40] = {
    -0.030, -0.017, -0.029, -0.017, -0.014, -0.006, -0.018, -0.020, -0.014, -0.030,
    -0.008, -0.040, -0.024, -0.037, -0.036, -0.032, 0.010, 0.010, -0.001, 0.044,
    0.025, -0.004, -0.016, -0.008, 0.029, -0.054, -0.033, 0.055, 0.017, 0.052,
    0.006, 0.087, 0.006, 0.064, 0.030, 0.019, -0.030, -0.017, -0.029, -0.017};

// Duncombe Stirling interpolation on the 40-entry Mallama Mars tables (10 deg spacing, wrapped at 360).
double marsTableStirling(const double* tab, double angleDeg) {
  const double a = wrapDegrees360(angleDeg);
  int z = static_cast<int>(a / 10.0);
  z = std::clamp(z, 0, 35);
  const double p = a / 10.0 - static_cast<double>(z);
  const double d0 = tab[z + 1] - tab[z];
  const double d1 = tab[z + 2] - tab[z + 1];
  const double d2 = tab[z + 3] - tab[z + 2];
  const double d3 = tab[z + 4] - tab[z + 3];
  const double dd0 = d1 - d0;
  const double dd1 = d2 - d1;
  const double dd2 = d3 - d2;
  const double ddd0 = dd1 - dd0;
  const double ddd1 = dd2 - dd1;
  const double dddd = ddd1 - ddd0;
  const double a0 = tab[z + 2];
  const double a4 = dddd / 24.0;
  const double a3 = (ddd0 + ddd1) / 12.0;
  const double a2 = dd1 / 2.0 - a4;
  const double a1 = (d1 + d2) / 2.0 - a3;
  const double p2 = p * p, p3 = p2 * p, p4 = p3 * p;
  return a0 + a1 * p + a2 * p2 + a3 * p3 + a4 * p4;
}

struct SatelliteCurve {
  const char* model;
  double linear;
  double quad;
  double surge;
  double width;
};

SatelliteCurve satelliteCurve(Body body) {
  switch (body) {
    case Body::Moon:      return { "Moon empirical phase curve (Allen lunar law)", 0.026, 3.2e-5, 0.26, 3.0 };
    case Body::Phobos:    return { "Phobos empirical phase curve", 0.023, 4.0e-5, 0.30, 6.0 };
    case Body::Deimos:    return { "Deimos empirical phase curve", 0.021, 4.0e-5, 0.25, 6.0 };
    case Body::Io:        return { "Io empirical phase curve", 0.019, 3.0e-5, 0.35, 4.0 };
    case Body::Europa:    return { "Europa icy empirical phase curve", 0.015, 2.0e-5, 0.50, 2.5 };
    case Body::Ganymede:  return { "Ganymede empirical phase curve", 0.017, 2.5e-5, 0.30, 3.0 };
    case Body::Callisto:  return { "Callisto empirical phase curve", 0.015, 2.0e-5, 0.18, 4.0 };
    case Body::Mimas:     return { "Mimas empirical phase curve", 0.021, 4.0e-5, 0.35, 3.0 };
    case Body::Enceladus: return { "Enceladus icy empirical phase curve", 0.012, 1.0e-5, 0.60, 2.5 };
    case Body::Tethys:    return { "Tethys icy empirical phase curve", 0.016, 2.0e-5, 0.45, 2.5 };
    case Body::Dione:     return { "Dione empirical phase curve", 0.017, 2.0e-5, 0.35, 3.0 };
    case Body::Rhea:      return { "Rhea empirical phase curve", 0.018, 2.0e-5, 0.30, 3.0 };
    case Body::Titan:     return { "Titan haze empirical phase curve", 0.013, 1.5e-5, 0.08, 6.0 };
    case Body::Iapetus:   return { "Iapetus empirical phase curve", 0.020, 3.0e-5, 0.10, 5.0 };
    case Body::Miranda:   return { "Miranda empirical phase curve", 0.020, 3.0e-5, 0.25, 3.0 };
    case Body::Ariel:     return { "Ariel icy empirical phase curve", 0.017, 2.0e-5, 0.35, 2.5 };
    case Body::Umbriel:   return { "Umbriel empirical phase curve", 0.020, 3.0e-5, 0.15, 4.0 };
    case Body::Titania:   return { "Titania empirical phase curve", 0.019, 2.5e-5, 0.22, 3.0 };
    case Body::Oberon:    return { "Oberon empirical phase curve", 0.019, 2.5e-5, 0.15, 4.0 };
    case Body::Triton:    return { "Triton icy empirical phase curve", 0.015, 2.0e-5, 0.38, 2.5 };
    case Body::Charon:    return { "Charon empirical phase curve", 0.018, 2.5e-5, 0.22, 3.0 };
    default:              return { "Satellite empirical phase curve", 0.018, 2.5e-5, 0.20, 3.0 };
  }
}

bool isMajorMoon(Body body) {
  switch (body) {
    case Body::Moon: case Body::Phobos: case Body::Deimos: case Body::Io: case Body::Europa:
    case Body::Ganymede: case Body::Callisto: case Body::Mimas: case Body::Enceladus: case Body::Tethys:
    case Body::Dione: case Body::Rhea: case Body::Titan: case Body::Iapetus: case Body::Miranda:
    case Body::Ariel: case Body::Umbriel: case Body::Titania: case Body::Oberon: case Body::Triton:
    case Body::Charon: return true;
    default: return false;
  }
}

bool isHgSmallBody(Body body) {
  switch (body) {
    case Body::Pluto: case Body::Ceres: case Body::Eris: case Body::Haumea: case Body::Makemake:
    case Body::Vesta: case Body::Pallas: case Body::Hygiea: return true;
    default: return false;
  }
}

Vec3d beltSamplePosition(const BeltBodySample& s, double seconds) {
  const double dt = seconds - s.epochS;
  const double M = wrapTwoPi(s.meanAnomalyRad + s.meanMotionRadS * dt);
  const double E = solveKepler(M, s.eccentricity, 8);
  const double cE = std::cos(E), sE = std::sin(E);
  const double sq = std::sqrt(std::max(0.0, 1.0 - s.eccentricity * s.eccentricity));
  const Vec3d orb{ s.semiMajorAxisM * (cE - s.eccentricity), s.semiMajorAxisM * sq * sE, 0.0 };
  return rotateOrbit(orb, s.argumentOfPeriapsisRad, s.inclinationRad, s.longitudeAscendingNodeRad);
}

double saturnRingWeightKm2() {
  double sum = 0.0;
  for (const SaturnRingZone& z : saturnRingZones()) {
    const double tau = 0.5 * (z.opticalDepthMin + z.opticalDepthMax);
    const double annulus = z.outerRadiusKm * z.outerRadiusKm - z.innerRadiusKm * z.innerRadiusKm;
    sum += z.albedo * annulus * (1.0 - std::exp(-tau / 0.3));
  }
  return sum;
}

}  // namespace

const char* taxonomyName(TaxonomyClass taxonomy) {
  switch (taxonomy) {
    case TaxonomyClass::C: return "C";
    case TaxonomyClass::S: return "S";
    case TaxonomyClass::M: return "M";
    case TaxonomyClass::IcyTNO: return "IcyTNO";
    default: return "Unknown";
  }
}

double absoluteMagnitudeHFromDiameter(double diameterKm, double geometricAlbedo) {
  return 15.618 - 5.0 * std::log10(std::max(diameterKm, 1e-6)) -
         2.5 * std::log10(std::max(geometricAlbedo, 1e-4));
}

double hgPhaseFunctionMag(double phaseAngleRad, double slopeG) {
  const double a = std::fabs(phaseAngleRad);
  const double t = std::tan(std::clamp(a, 0.0, PI) * 0.5);
  const double phi1 = std::exp(-3.33 * std::pow(t, 0.63));
  const double phi2 = std::exp(-1.87 * std::pow(t, 1.22));
  const double G = std::clamp(slopeG, 0.0, 1.0);
  const double phase = std::max((1.0 - G) * phi1 + G * phi2, 1e-30);
  return -2.5 * std::log10(phase);
}

double hgApparentVMag(double absoluteH, double slopeG, double heliocentricAu, double observerDistanceAu,
                      double phaseAngleRad) {
  const double rd = std::max(heliocentricAu, 1e-12) * std::max(observerDistanceAu, 1e-12);
  return absoluteH + 5.0 * std::log10(rd) + hgPhaseFunctionMag(phaseAngleRad, slopeG);
}

const std::array<SaturnRingZone, 4>& saturnRingZones() {
  static const std::array<SaturnRingZone, 4> zones = {{
      { "C ring", 74658.0, 91975.0, 0.05, 0.35, 0.20 },
      { "B ring", 91975.0, 117507.0, 0.40, 2.50, 0.50 },
      { "Cassini Division", 117507.0, 122340.0, 0.0, 0.10, 0.30 },
      { "A ring", 122340.0, 136780.0, 0.40, 1.00, 0.50 },
  }};
  return zones;
}

double saturnIceOppositionSurge(double phaseAngleRad) {
  const double alphaDeg = std::fabs(phaseAngleRad) / DEG;
  return 1.0 + 0.35 * std::exp(-alphaDeg / 1.5);
}

double saturnRingTiltRad(const Vec3d& saturnHelioEcl, const Vec3d& observerHelioEcl, double secondsSinceJ2000) {
  (void)secondsSinceJ2000;
  const Vec3d pole = saturnPoleEcliptic();
  const Vec3d toObserver = unit(observerHelioEcl - saturnHelioEcl);
  const Vec3d toSun = unit(-saturnHelioEcl);
  const double latE = std::asin(std::clamp(dot(toObserver, pole), -1.0, 1.0));
  const double latS = std::asin(std::clamp(dot(toSun, pole), -1.0, 1.0));
  if (latE * latS < 0.0) return 0.0;
  return std::sqrt(std::max(0.0, latE * latS));
}

double saturnRingFluxRatio(double phaseAngleRad, double ringTiltRad) {
  const double openness = std::fabs(std::sin(ringTiltRad));
  if (!(openness > 0.0)) return 0.0;
  const double normalizedArea = saturnRingWeightKm2() /
                                (kSaturnEquatorialRadiusKm * kSaturnEquatorialRadiusKm);
  static const double gain = 1.073 / (normalizedArea * std::sin(27.0 * DEG) * 1.35);
  return gain * normalizedArea * openness * saturnIceOppositionSurge(phaseAngleRad);
}

PhaseCurveParameters phaseCurveParameters(Body body) {
  const Elements& el = elements(body);
  const double albedo = el.albedo;
  switch (body) {
    case Body::Mercury: return { "Mallama & Hilton (2018) Eq. 2", -0.613, 0, 0, 0, 0, albedo, 0.15 };
    case Body::Venus:   return { "Mallama & Hilton (2018) Eq. 3/4", -4.384, 0, 0, 0, 0, albedo, 0.15 };
    case Body::Earth:   return { "Mallama & Hilton (2018) Eq. 5", -3.99, 0, 0, 0, 0, albedo, 0.15 };
    case Body::Mars:    return { "Mallama & Hilton (2018) Eq. 6/7 + Table 6/8", -1.601, 0, 0, 0, 0, albedo, 0.15 };
    case Body::Jupiter: return { "Mallama & Hilton (2018) Eq. 8/9", -9.395, 0, 0, 0, 0, albedo, 0.15 };
    case Body::Saturn:  return { "Mallama & Hilton (2018) Eq. 10-12 + NASA rings", -8.95, 0, 0, 0, 0, albedo, 0.15 };
    case Body::Uranus:  return { "Mallama & Hilton (2018) Eq. 14/15", -7.110, 0, 0, 0, 0, albedo, 0.15 };
    case Body::Neptune: return { "Mallama & Hilton (2018) Eq. 16/17", -7.00, 0, 0, 0, 0, albedo, 0.15 };
    default: break;
  }
  if (isMajorMoon(body)) {
    const SatelliteCurve c = satelliteCurve(body);
    const double Dkm = 2.0 * el.radiusM / 1000.0;
    const double v10 = absoluteMagnitudeHFromDiameter(Dkm, albedo);
    return { c.model, v10, c.linear, c.quad, c.surge, c.width, albedo, 0.15 };
  }
  if (isHgSmallBody(body)) {
    const double Dkm = 2.0 * el.radiusM / 1000.0;
    return { "Shared two-parameter (H, G) law", absoluteMagnitudeHFromDiameter(Dkm, albedo),
             0, 0, 0, 0, albedo, 0.15 };
  }
  return { "Point source", 0, 0, 0, 0, 0, albedo, 0.15 };
}

Photometry apparentPhotometryFromObserver(Body body, Vec3d observerHelioM, double secondsObs,
                                          bool useRetardedTime) {
  Photometry p;
  p.body = body;
  p.secondsObs = secondsObs;
  p.observerHelioM = observerHelioM;
  const int bi = static_cast<int>(body);
  if (bi < 0 || bi >= BODY_COUNT) return p;

  SolarSystem sys;
  double tEmit = secondsObs;
  BodyState target;
  double distanceM = 0.0;
  for (int iter = 0; iter < 4; ++iter) {
    target = sys.state(body, tEmit);
    if (!target.valid) return p;
    const double dist = length(observerHelioM - target.heliocentricM);
    if (!(dist > 0.0) || !std::isfinite(dist)) return p;
    distanceM = dist;
    if (!useRetardedTime) break;
    const double nextEmit = secondsObs - dist / SPEED_OF_LIGHT_MPS;
    if (std::fabs(nextEmit - tEmit) < 1e-6) {
      tEmit = nextEmit;
      break;
    }
    tEmit = nextEmit;
  }
  target = sys.state(body, tEmit);
  if (!target.valid) return p;
  distanceM = length(observerHelioM - target.heliocentricM);
  if (!(distanceM > 0.0)) return p;

  p.secondsEmit = tEmit;
  p.retardedLightTimeS = useRetardedTime ? distanceM / SPEED_OF_LIGHT_MPS : 0.0;
  p.heliocentricEmitM = target.heliocentricM;
  p.observerHelioM = observerHelioM;
  p.heliocentricDistanceAu = length(target.heliocentricM) / AU;
  p.observerDistanceAu = distanceM / AU;
  p.geometricAlbedo = target.albedo;
  const PhaseCurveParameters curve = phaseCurveParameters(body);

  if (body == Body::Sun) {
    const double deltaAu = std::max(p.observerDistanceAu, 1e-12);
    p.absoluteMagnitudeH = -26.86;
    p.distanceFactorMag = 5.0 * std::log10(deltaAu);
    p.phaseFunctionMag = 0.0;
    p.vMag = -26.86 + p.distanceFactorMag;
    p.valid = true;
    return p;
  }

  const Vec3d toObserver = unit(observerHelioM - target.heliocentricM);
  const Vec3d toSun = unit(-target.heliocentricM);
  const double cosAlpha = std::clamp(dot(toSun, toObserver), -1.0, 1.0);
  p.phaseAngleRad = std::acos(cosAlpha);
  const double alphaDeg = p.phaseAngleRad / DEG;
  const double rAu = std::max(p.heliocentricDistanceAu, 1e-12);
  const double deltaAu = std::max(p.observerDistanceAu, 1e-12);
  p.distanceFactorMag = 5.0 * std::log10(rAu * deltaAu);
  p.slopeG = curve.slopeG;

  double vMag = 0.0;
  double baseV10 = curve.v10;

  switch (body) {
    case Body::Mercury: {
      const double a = alphaDeg;
      const double phase = 6.3280e-2 * a - 1.6336e-3 * a * a + 3.3644e-5 * a * a * a -
                           3.4265e-7 * a * a * a * a + 1.6893e-9 * a * a * a * a * a -
                           3.0334e-12 * a * a * a * a * a * a;
      vMag = -0.613 + p.distanceFactorMag + phase;
      break;
    }
    case Body::Venus: {
      const double a = alphaDeg;
      double phase;
      if (a < 163.7) {
        phase = -1.044e-3 * a + 3.687e-4 * a * a - 2.814e-6 * a * a * a + 8.938e-9 * a * a * a * a;
        vMag = -4.384 + p.distanceFactorMag + phase;
      } else {
        phase = 236.05828 - 2.81914 * a + 8.39034e-3 * a * a;
        vMag = phase + p.distanceFactorMag;
      }
      break;
    }
    case Body::Earth: {
      const double a = alphaDeg;
      const double phase = -1.060e-3 * a + 2.054e-4 * a * a;
      vMag = -3.99 + p.distanceFactorMag + phase;
      break;
    }
    case Body::Mars: {
      // Sub-observer and sub-solar west longitudes plus the orbital season Ls.
      const double lonE = marsWestLongitudeDeg(target.heliocentricM, observerHelioM, tEmit);
      const double lonS = marsWestLongitudeDeg(target.heliocentricM, { 0.0, 0.0, 0.0 }, tEmit);
      double eff = 0.5 * (lonE + lonS);
      if (std::fabs(lonE - lonS) > 180.0) eff += 180.0;
      eff = wrapDegrees360(eff);
      const double hLon = wrapDegrees360(std::atan2(target.heliocentricM.y, target.heliocentricM.x) / DEG);
      const double Ls = wrapDegrees360(hLon - 85.0);
      p.subEarthLongitudeRad = lonE * DEG;
      p.subSolarLongitudeRad = lonS * DEG;
      p.effectiveLongitudeRad = eff * DEG;
      p.marsSeasonLdeg = Ls;
      const double rot = marsTableStirling(kMarsL1, eff);
      const double orb = marsTableStirling(kMarsL2, Ls);
      const double a = alphaDeg;
      if (a <= 50.0) {
        const double phase = 2.267e-2 * a - 1.302e-4 * a * a;
        vMag = -1.601 + p.distanceFactorMag + phase + rot + orb;
      } else {
        const double phase = -0.02573 * a + 0.0003445 * a * a;
        vMag = -0.367 + p.distanceFactorMag + phase + rot + orb;
      }
      break;
    }
    case Body::Jupiter: {
      const double a = alphaDeg;
      if (a <= 12.0) {
        vMag = -9.395 + p.distanceFactorMag + 6.16e-4 * a * a - 3.7e-4 * a;
      } else {
        const double x = a / 180.0;
        const double poly = ((((-1.876 * x + 2.809) * x - 0.062) * x - 0.363) * x - 1.507) * x + 1.0;
        vMag = -9.428 + p.distanceFactorMag - 2.5 * std::log10(std::max(poly, 1e-30));
      }
      break;
    }
    case Body::Saturn: {
      const Vec3d pole = saturnPoleEcliptic();
      const double latERad = std::asin(std::clamp(dot(toObserver, pole), -1.0, 1.0));
      const double latSRad = std::asin(std::clamp(dot(toSun, pole), -1.0, 1.0));
      const double betaRad = (latERad * latSRad >= 0.0) ? std::sqrt(std::max(0.0, latERad * latSRad)) : 0.0;
      const double betaDeg = betaRad / DEG;
      p.ringTiltRad = betaRad;
      p.ringOpenness = std::fabs(std::sin(betaRad));
      p.ringOppositionSurge = saturnIceOppositionSurge(p.phaseAngleRad);
      p.ringFluxRatio = saturnRingFluxRatio(p.phaseAngleRad, betaRad);
      p.ringBoostMag = 2.5 * std::log10(1.0 + p.ringFluxRatio);
      const double a = alphaDeg;
      double globePhase;
      if (a <= 6.5) {
        globePhase = -8.95 - 3.7e-4 * a + 6.16e-4 * a * a;
      } else {
        globePhase = -8.94 + 2.446e-4 * a + 2.672e-4 * a * a - 1.506e-6 * a * a * a +
                     4.767e-9 * a * a * a * a;
      }
      p.globeVMag = globePhase + p.distanceFactorMag;
      const double physicalTotal = p.globeVMag - p.ringBoostMag;
      if (a <= 6.5 && betaDeg <= 27.0) {
        const double sinBeta = std::sin(betaRad);
        const double totalPhase = -8.914 - 1.825 * sinBeta + 0.026 * a -
                                  0.378 * sinBeta * std::exp(-2.25 * a);
        vMag = totalPhase + p.distanceFactorMag;
      } else {
        vMag = physicalTotal;
      }
      break;
    }
    case Body::Uranus: {
      const Vec3d pole = uranusPoleEcliptic();
      const double latEGeoc = std::asin(std::clamp(dot(toObserver, pole), -1.0, 1.0));
      const double latSGeoc = std::asin(std::clamp(dot(toSun, pole), -1.0, 1.0));
      const double e2 = (1.0 - kFlatteningUranus) * (1.0 - kFlatteningUranus);
      const double latEPlanetog = std::atan(std::tan(latEGeoc) / e2);
      const double latSPlanetog = std::atan(std::tan(latSGeoc) / e2);
      p.subEarthLatitudeRad = latEPlanetog;
      p.subSolarLatitudeRad = latSPlanetog;
      const double phiPrimeDeg = 0.5 * (std::fabs(latEPlanetog) + std::fabs(latSPlanetog)) / DEG;
      double phase = -0.00084 * phiPrimeDeg;
      const double a = alphaDeg;
      if (a > 3.1) phase += 6.587e-3 * a + 1.045e-4 * a * a;
      vMag = -7.110 + p.distanceFactorMag + phase;
      break;
    }
    case Body::Neptune: {
      const double year = 2000.0 + secondsObs / YEAR;
      const double drift = std::clamp(-6.89 - 0.0054 * (year - 1980.0), -7.00, -6.89);
      const double a = alphaDeg;
      double phase = 0.0;
      if (a > 1.9 && year > 2000.0) phase = 7.944e-3 * a + 9.617e-5 * a * a;
      vMag = drift + p.distanceFactorMag + phase;
      break;
    }
    default: {
      if (isMajorMoon(body)) {
        const SatelliteCurve c = satelliteCurve(body);
        const double a = alphaDeg;
        const double phase = c.linear * a + c.quad * a * a +
                             c.surge * (1.0 - std::exp(-a / std::max(c.width, 0.1)));
        vMag = curve.v10 + p.distanceFactorMag + phase;
      } else if (isHgSmallBody(body)) {
        const double Dkm = 2.0 * elements(body).radiusM / 1000.0;
        const double H = absoluteMagnitudeHFromDiameter(Dkm, elements(body).albedo);
        baseV10 = H;
        vMag = hgApparentVMag(H, curve.slopeG, rAu, deltaAu, p.phaseAngleRad);
      } else {
        const double phase = hgPhaseFunctionMag(p.phaseAngleRad, curve.slopeG);
        vMag = curve.v10 + p.distanceFactorMag + phase;
      }
      break;
    }
  }

  p.absoluteMagnitudeH = baseV10;
  p.vMag = vMag;
  p.phaseFunctionMag = vMag - baseV10 - p.distanceFactorMag;
  p.valid = std::isfinite(vMag);
  return p;
}

Photometry apparentPhotometryFromEarth(Body body, double secondsObs, bool useRetardedTime) {
  SolarSystem sys;
  const BodyState earth = sys.state(Body::Earth, secondsObs);
  return apparentPhotometryFromObserver(body, earth.heliocentricM, secondsObs, useRetardedTime);
}

double apparentVMagnitudeFromEarth(Body body, double secondsObs, bool useRetardedTime) {
  return apparentPhotometryFromEarth(body, secondsObs, useRetardedTime).vMag;
}

BeltPhotometry beltBodyPhotometry(const BeltBodySample& sample, Vec3d observerHelioM, double secondsObs,
                                  bool useRetardedTime) {
  BeltPhotometry out;
  if (!(sample.radiusM > 0.0) || !std::isfinite(sample.absoluteMagnitudeH)) return out;
  double tEmit = secondsObs;
  Vec3d pos;
  double dist = 0.0;
  for (int iter = 0; iter < 3; ++iter) {
    pos = beltSamplePosition(sample, tEmit);
    dist = length(observerHelioM - pos);
    if (!(dist > 0.0) || !std::isfinite(dist)) return out;
    if (!useRetardedTime) break;
    const double nextEmit = secondsObs - dist / SPEED_OF_LIGHT_MPS;
    if (std::fabs(nextEmit - tEmit) < 1e-6) { tEmit = nextEmit; break; }
    tEmit = nextEmit;
  }
  pos = beltSamplePosition(sample, tEmit);
  const Vec3d toObserver = unit(observerHelioM - pos);
  const Vec3d toSun = unit(-pos);
  const double rAu = length(pos) / AU;
  const double deltaAu = length(observerHelioM - pos) / AU;
  if (!(rAu > 0.0) || !(deltaAu > 0.0)) return out;
  out.phaseAngleRad = std::acos(std::clamp(dot(toSun, toObserver), -1.0, 1.0));
  out.secondsEmit = tEmit;
  out.heliocentricDistanceAu = rAu;
  out.observerDistanceAu = deltaAu;
  out.phaseFunctionMag = hgPhaseFunctionMag(out.phaseAngleRad, sample.slopeG);
  out.vMag = sample.absoluteMagnitudeH + 5.0 * std::log10(rAu * deltaAu) + out.phaseFunctionMag;
  out.valid = std::isfinite(out.vMag);
  return out;
}

BeltSkyGlow beltSkyGlow(Vec3d observerHelioM, double secondsSinceJ2000) {
  BeltSkyGlow out;
  // Effective numbers represented by each deterministic 96-body visual sample. These are aggregate
  // unresolved populations, not individually drawn bright stars.
  static constexpr double kEffectiveCounts[BELT_POPULATION_COUNT] = {
      350000.0, 450000.0, 400000.0, 80000.0, 60000.0, 40000.0, 40000.0, 40000.0,
      120000.0, 80000.0, 30000.0, 10000.0, 50000.0};
  constexpr int kGlowSamples = 48;
  for (int pi = 0; pi < BELT_POPULATION_COUNT; ++pi) {
    const BeltPopulation pop = static_cast<BeltPopulation>(pi);
    double sampleFlux = 0.0;
    for (int j = 0; j < kGlowSamples; ++j) {
      const BeltBodySample s = sampleBeltBody(pop, static_cast<std::uint64_t>(j), secondsSinceJ2000);
      const BeltPhotometry bp = beltBodyPhotometry(s, observerHelioM, secondsSinceJ2000, true);
      if (bp.valid) sampleFlux += std::pow(10.0, -0.4 * bp.vMag);
    }
    const double popFlux = sampleFlux / static_cast<double>(kGlowSamples) * kEffectiveCounts[pi];
    out.totalFlux += popFlux;
    if (pi <= static_cast<int>(BeltPopulation::JupiterL5)) out.mainBeltFlux += popFlux;
    else out.kuiperFlux += popFlux;
  }
  if (out.totalFlux > 0.0) {
    out.totalVMag = -2.5 * std::log10(out.totalFlux);
    // Spread the integrated flux over the zodiacal band (|ecliptic latitude| < 20 deg).
    const double bandSr = 4.0 * PI * std::sin(20.0 * DEG);
    const double areaArcsec2 = bandSr * (206264.80624709636 * 206264.80624709636);
    out.surfaceBrightnessMagArcsec2 = out.totalVMag + 2.5 * std::log10(areaArcsec2);
    out.shaderIntensity = std::clamp(0.05 * std::pow(10.0, -0.4 * (out.surfaceBrightnessMagArcsec2 - 28.0)),
                                     0.0005, 0.04);
  }
  return out;
}

}  // namespace sandbox::solar
