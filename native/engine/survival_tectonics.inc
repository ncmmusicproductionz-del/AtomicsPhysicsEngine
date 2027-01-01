// The living planet under the survival game: a planet-scale plate mosaic, its boundary faults, subducting slabs and
// earthquakes, plus the landforms they raise and cut into the ground.
// Part of struct Game (game.h); included by app.cpp after survival_power.inc.
//
// The world comes from a seed and the planet radius only (sandbox::PlateTectonics): rigid plates on the sphere with
// Euler rotation vectors, Voronoi plate boundaries, boundary motion that makes thrust, normal and rate-state
// strike-slip faults, a slab under every convergent boundary, and elastic stress transfer from each earthquake to
// patches of the other faults. It does not depend on where the player starts: a player may begin far from every
// boundary and feel nothing until a large quake happens nearby. The survival world is 3 km in radius, so the interior
// is sampled in EarthAnalogue mode and the slabs use smallWorldTectonicParams, whose cold core stays cold through a
// session and whose rate-state plate speed clears the 1e-12 m/s slip floor.
//
// Geological time is accelerated: each real second advances the world by TectonicSecondsPerRealSecond, stepped in
// fixed sandbox::PlateTectonics steps so results do not depend on frame rate. Earthquakes are drained from
// pendingEvents() and felt where the player stands: the camera shakes, rock booms, the HUD says what slipped, and the
// journal (Esc) shows the plates, the nearest boundaries and slab, the loading of the nearest faults, and quake
// history. Every geological epoch the plate world rebuilds itself from the fault activity of the last one: plate
// rotation vectors and cell seeds move, plates grow, shrink, split and merge, and boundaries are born or retired, so
// the mosaic is not fixed. Large earthquakes grow fresh scarps on their boundary. The boundary arcs are copied into
// planet::tectonicArcs so the ground itself carries the mountains, trenches, rift valleys and fresh scarps above them
// (planet.h tectonicLift and planetground.glsl tectonicLift are the same function).
// A hillside patch near the player also runs the Section 6 landslide model: rain builds perched water above
// less-permeable rock, tree roots add cohesion, and earthquakes add Newmark sliding-block displacement. Failures
// are announced in the HUD and described in the journal with factor of safety, saturation, runout and deposit.
// Section 7 soil liquefaction overlays the loose saturated sand in the same patch: strong shaking builds excess
// pore pressure r_u (Seed-Idriss CSR/CRR), the perched water drains and settles the ground with densification, sand
// boils vent under a low-permeability cap, and bearing capacity drops while r_u > 0.8.

namespace {

// ~95 geological years each real second: the first events arrive within a few tens of seconds of play, and the
// cold slab still stays cold for a long session (its thermal time constant is ~24000 years).
constexpr double TectonicSecondsPerRealSecond = 3.0e9;
constexpr double TectonicGeologicalStep = 1.0e8;  // one plate-world step, about 3.2 years
constexpr int TectonicStepsPerTick = 12;          // catch-up limit for one frame (about 0.4 s of real time)
constexpr int TectonicAdvanceGuard = 20000;       // most steps one explicit advance may run
constexpr size_t TectonicLogSize = 4;
constexpr double TectonicMillimetresPerYearPerMps = 3.15576e10;  // 1 m/s in mm per Julian year

// Landslide patch on the survival world (~3 km radius): about 1.5 m of regolith with a few kPa of root and soil
// cohesion. The conductivity fraction fills a saturated column in roughly two minutes of heavy rain, and the
// displacement cap stops a runout at about 12 m.
constexpr double TectSlideThicknessFraction = 5.0e-4;
constexpr double TectSlideBaseCohesionFraction = 8.5e-5;
constexpr double TectSlideRootCohesionFraction = 1.03e-4;
constexpr double TectSlideConductivityFractionPerS = 2.0e-6;
constexpr double TectSlideRainFractionPerS = 2.0e-6;
constexpr double TectSlideMaxDisplacementFraction = 0.004;
constexpr double TectSlideReanchorM = 24.0;  // walk farther than this and the watched patch follows you

// Survival compresses the 3000 m world into playable metres, so the Section 7 shallow zone covers the same
// regolith patch instead of the 9 mm upper layer an Earth-scaled radius would allow. The remaining gates
// (saturation, loose granular sediment) and all formulas are unchanged; r_gen is raised to match the short
// shaking duration of a tiny planet, and c_v lets the excess pressure drain in about a minute.
constexpr double TectLiquefactionRelativeDensity = 0.35;
constexpr double TectLiquefactionFinesFraction = 0.08;
constexpr double TectLiquefactionGenerationRatePerS = 12.0;
constexpr double TectLiquefactionConsolidationM2PerS = 0.05;
constexpr double TectLiquefactionSandBoilHeightFraction = 0.05;

// Steepest local ground slope at a unit direction, from the same finite-difference height samples Survival uses.
double localSlopeAngleRad(const planet::D3& n) {
  float lean[2], y;
  Survival::slope(planet::unit(n), lean, y);
  return std::atan(std::hypot(double(lean[0]), double(lean[1])));
}

}  // namespace

void Game::tectonicsClear() {
  tectLiquefaction.reset();
  tectEnso.reset();
  tectEnsoState = {};
  tectSinkhole = {};
  tectEnsoClock = tectEnsoT_E = 0.0;
  tectEnsoRainMult = 1.0;
  tectEnsoDipole = 0.0;
  tectSlopeModel.reset();
  tectAdapter.reset();
  tectWorld.reset();
  tectRings.reset();
  tectSlopeReady = false;
  tectSlopeRooted = true;
  tectLiquefiedAnnounced = tectSandBoilSeen = false;
  tectSlope = {};
  tectLiquefied = {};
  tectSlopeAngleRad = 0.0;
  tectSlides = tectSandBoils = 0;
  tectLastSlideDisplacementM = tectLastSlideRunoutM = tectLastSlideDepositM = 0.0;
  tectLastSlideAge = -1.f;
  tectStructuresCracked = tectStructuresCollapsed = 0;
  planet::tectonicArcCount = 0;  // the ground goes back to its own shape
  planet::volcanoCount = 0;
  tectAccum = tectTime = 0.0;
  tectLastMagnitude = tectLargestMagnitude = 0.0;
  tectSurfaceK = tectSurfaceG = 0.0;
  tectSlabLengthM = tectSlabThicknessM = tectSlabTipDepthM = tectSlabTipCoreK = tectSlabTipAmbientK = 0.0;
  tectSlabSinkMps = tectBrittleDepthM = 0.0;
  tectShake = 0.f;
  tectQuiet = 999.f;
  for (float& f : tectLoad) f = 0.f;
  for (int k = 0; k < 3; k++) {
    tectNearFault[k] = -1;
    tectNearStyle[k] = 0;
    tectNearDistM[k] = 0.0;
  }
  tectPlates = tectFaults = tectSlabs = 0;
  tectNearestFaultM = tectNearestSlabM = 0.0;
  tectSeismogenic = tectDeepNodes = 0;
  tectEvents = tectFelt = 0;
  tectEpochs = tectBorn = tectRetired = tectSplits = tectMerges = 0;
  tectScarps = 0;
  tectScarpM = 0.0;
  tectVolcanoes = tectVolcanoMelting = tectVolcanoNearest = 0;
  tectEruptions = tectVolcanoExplosive = tectCalderas = 0;
  tectRingsMade = tectRingsActive = tectRingsGone = 0;
  tectNearestRing = -1;
  tectNearestRingM = tectRingRadiusM = tectRingCoreM = tectRingAltitudeM = tectRingCloud = tectRingFormation = 0.0;
  tectNearestVolcanoM = tectVolcanoPressureFrac = 0.0;
  tectVolcanoKind = 0;
  tectLog.clear();
  tectVolcanoLog.clear();
}

// Copies the current plate boundaries (start, end, style, height, width, side, scarp offset, centre and span) into
// planet::tectonicArcs. Called at start and after every advance, because an epoch can move, add or retire boundaries.
void Game::syncTectonicLandforms() {
  if (!tectWorld || !planet::wild) {
    planet::tectonicArcCount = 0;
    return;
  }
  const std::vector<sandbox::PlateBoundaryArc>& arcs = tectWorld->boundaries();
  const int count = int(std::min<size_t>(arcs.size(), planet::ARCS));
  for (int i = 0; i < count; i++) {
    const sandbox::PlateBoundaryArc& in = arcs[size_t(i)];
    planet::TectonicArc& out = planet::tectonicArcs[i];
    out.a = { in.start.x, in.start.y, in.start.z };
    out.b = { in.end.x, in.end.y, in.end.z };
    out.style = double(int(in.style));  // 0 convergent, 1 divergent, 2 transform
    out.amp = in.amplitudeFrac;
    out.width = in.widthFrac;
    out.side = in.sideSign;
    out.scarp = in.scarpOffsetM / planet::R;  // the ground formula counts in radii
    out.scarpCentre = in.scarpCentre;
    out.scarpSpan = in.scarpSpan;
  }
  planet::tectonicArcCount = count;
  // Volcano cones: centre, kind, radius, height, crater and depression (all lengths as fractions of R).
  const sandbox::VolcanoWorld& vw = tectWorld->volcanoes();
  const int vcount = int(std::min(vw.volcanoCount(), planet::VOLCANOES));
  for (int i = 0; i < vcount; i++) {
    const sandbox::VolcanoVent& in = vw.volcano(i);
    planet::Volcano& out = planet::volcanoes[i];
    out.c = { in.center.x, in.center.y, in.center.z };
    out.kind = double(int(in.kind));
    out.radius = in.radiusFrac;
    out.height = in.heightFrac;
    out.crater = in.craterFrac;
    out.depression = in.depressionFrac;
  }
  planet::volcanoCount = vcount;
}

void Game::tectonicsInit() {
  tectonicsClear();
  if (!surv || !planet::wild) return;
  const sandbox::PlanetaryInterior& interior =
      sandbox::PlanetaryInterior::cached(planet::body, planet::R, sandbox::InteriorMode::EarthAnalogue);
  sandbox::PlateWorldParams params;
  // The plate world is the same for every visit to the survival planet; the player's place plays no part in it.
  params.seed = (planet::worldSeed ? planet::worldSeed : 0x77ec70a1c5eed123ull) ^ static_cast<uint64_t>(planet::R);
  params.maxBoundaries = planet::ARCS;
  tectWorld = std::make_unique<sandbox::PlateTectonics>(interior, params);
  tectRings = std::make_unique<sandbox::VortexRingSystem>(interior, params.seed ^ 0x5bd1e9955bd1e995ull);
  tectAdapter = std::make_unique<sandbox::AnalyticAdapter>(planet::body);
  sandbox::LandslideParams slide;
  slide.thicknessFraction = TectSlideThicknessFraction;
  slide.baseCohesionFraction = TectSlideBaseCohesionFraction;
  slide.rootCohesionFraction = TectSlideRootCohesionFraction;
  slide.saturatedConductivityFractionPerS = TectSlideConductivityFractionPerS;
  slide.maxDisplacementFraction = TectSlideMaxDisplacementFraction;
  tectSlopeModel = std::make_unique<sandbox::LandslideModel>(interior, *tectAdapter, slide);
  sandbox::LiquefactionParams liquid;
  liquid.minOverburdenDepthM = 0.0;
  liquid.maxOverburdenDepthM = 1.0e12;  // the compressed Survival regolith stands in for the shallow sand layer
  liquid.generationRatePerS = TectLiquefactionGenerationRatePerS;
  liquid.consolidationCoefficientM2PerS = TectLiquefactionConsolidationM2PerS;
  liquid.sandBoilHeightFraction = TectLiquefactionSandBoilHeightFraction;
  tectLiquefaction = std::make_unique<sandbox::LiquefactionModel>(interior, liquid);
  sandbox::EnsoParams enso;
  // The survival planet is an Earth-like ocean world: enough equatorial ocean, air and rotation for ENSO.
  // H_therm stays in physical metres; the model's radius argument never scales it.
  enso.f_ocean_eq = 0.70;
  enso.P_surf = 101325.0;
  enso.omega_rot = sandbox::EnsoEarthOmegaRotRadPerS;
  tectEnso = std::make_unique<sandbox::EnsoModel>(enso, params.seed ^ 0x454e534f5f57494eull);
  tectEnsoState = tectEnso->makeState();
  tectEnsoClock = simUtcSeconds;
  tectSinkhole = sandbox::makeSinkholeCoverState();
  syncTectonicLandforms();
  tectQuiet = 999.f;
  refreshTectonicSnapshot();
}

// Anchors the watched patch at the slope under the player. Forests root it; open or logged ground has only the
// soil's base cohesion.
void Game::tectonicsLandslideAnchor() {
  tectSlopeReady = false;
  if (!tectSlopeModel) return;
  const planet::D3 u = planet::unit(under());
  const sandbox::D3 here = sandbox::normalized(sandbox::D3{ u.x, u.y, u.z });
  tectSlope = tectSlopeModel->makeState(here);
  tectSlopeAngleRad = localSlopeAngleRad(u);
  tectSlopeRooted = planet::Wood::density(u, planet::height(u, true)) > 0.15;
  tectSlopeModel->refresh(tectSlope, tectSlopeAngleRad, tectSlopeRooted);
  tectLiquefiedAnnounced = tectSandBoilSeen = false;
  if (tectLiquefaction && tectSlope.thicknessM > 0.0) {
    const double h = tectSlope.thicknessM;
    sandbox::LiquefactionInput layer;
    layer.depthM = 0.5 * h;
    layer.layerThicknessM = h;
    layer.waterHeightM = tectSlope.waterHeightM;
    layer.degreeOfSaturation = std::clamp(tectSlope.waterHeightM / h, 0.0, 1.0);
    layer.relativeDensity = TectLiquefactionRelativeDensity;
    layer.finesFraction = TectLiquefactionFinesFraction;
    layer.drainagePathM = h;
    layer.lowPermeabilityCap = true;  // a thin silty/root-bound crust caps the sand
    tectLiquefied = tectLiquefaction->makeState(layer);
  } else {
    tectLiquefied = {};
  }
  tectSlopeReady = true;
}

// One real-time step of the landslide patch: re-anchor if the player has walked well away, infiltrate the current
// rain into perched water, and start sliding as soon as FS <= 1.
void Game::tectonicsLandslide(double realDt) {
  if (!tectSlopeModel || !(realDt > 0.0) || !std::isfinite(realDt)) return;
  const planet::D3 u = planet::unit(under());
  const sandbox::D3 here = sandbox::normalized(sandbox::D3{ u.x, u.y, u.z });
  if (tectSlopeReady) {
    const double angle = std::acos(std::clamp(sandbox::dot3(tectSlope.direction, here), -1.0, 1.0));
    if (angle * tectSlopeModel->radiusM() > TectSlideReanchorM) tectSlopeReady = false;
  }
  if (!tectSlopeReady) tectonicsLandslideAnchor();
  if (!tectSlopeReady) return;
  const double radius = std::max(tectSlopeModel->radiusM(), 1.0);
  const double stepDt = std::min(realDt, 1.0);
  // ENSO rainfall coupling: local latitude/longitude pick the signed dipole, and rain_mult feeds the same
  // precipitation, infiltration, saturation and sinkhole-cover paths without a separate hazard model.
  const double latRad = std::asin(std::clamp(planet::dot(u, spinAxis()), -1.0, 1.0));
  const double lonRad = longitudeDeg() * sandbox::seasons::DEG;
  tectEnsoDipole = tectEnso ? tectEnso->dipole(latRad, lonRad) : 0.0;
  tectEnsoT_E = tectEnsoState.T_E;
  tectEnsoRainMult = tectEnso ? tectEnso->rainMultiplier(tectEnsoT_E, tectEnsoDipole) : 1.0;
  if (tectLiquefaction && tectSlope.thicknessM > 0.0) {
    const double h = tectSlope.thicknessM;
    // The liquefiable layer tracks the falling/rising perched water table; relative density and settlement persist.
    tectLiquefied.input.depthM = 0.5 * h;
    tectLiquefied.input.layerThicknessM = h;
    tectLiquefied.input.waterHeightM = tectSlope.waterHeightM;
    const double baseSaturation = std::clamp(tectSlope.waterHeightM / h, 0.0, 1.0);
    tectLiquefied.input.degreeOfSaturation =
        sandbox::ensoDegreeOfSaturation(baseSaturation, tectEnsoT_E, tectEnsoDipole);
    tectLiquefied.input.drainagePathM = h;
    const double settlementBefore = tectLiquefied.settlementM;
    const sandbox::LiquefactionStressResult lr =
        tectLiquefaction->step(tectLiquefied, stepDt, 0.0, 0.0, 7.0);
    tectSlope.porePressureRatio = tectLiquefied.porePressureRatio;
    tectSlope.referenceEffectiveVerticalStressPa = lr.initialEffectiveVerticalStressPa;
    const bool newBoil = tectLiquefied.sandBoil && !tectSandBoilSeen;
    const bool newLiquefied = tectLiquefied.liquefied && !tectLiquefiedAnnounced;
    if (newBoil) tectSandBoils++;
    if (tectLiquefied.sandBoil) tectSandBoilSeen = true;
    if (tectLiquefied.liquefied) tectLiquefiedAnnounced = true;
    if (!testing && (newBoil || newLiquefied)) {
      char msg[240];
      if (tectLiquefied.sandBoil)
        snprintf(msg, sizeof msg,
                 "The saturated ground liquefies: sand boils vent under pressure and bearing capacity falls to "
                 "%.0f %%.",
                 100.0 * tectLiquefied.bearingCapacityFactor);
      else
        snprintf(msg, sizeof msg,
                 "The saturated ground liquefies (r_u %.2f): shear strength collapses and bearing capacity falls to "
                 "%.0f %%.",
                 tectLiquefied.porePressureRatio, 100.0 * tectLiquefied.bearingCapacityFactor);
      tell(msg, 5.5f);
    }
    if (tectLiquefiedAnnounced && !tectLiquefied.liquefied) {
      tectLiquefiedAnnounced = false;
      if (!testing && tectLiquefied.settlementM > settlementBefore) {
        char msg[180];
        snprintf(msg, sizeof msg,
                 "The liquefied ground settles %.1f cm as the excess water drains; the sand densifies to D_r %.2f.",
                 100.0 * (tectLiquefied.settlementM - settlementBefore), tectLiquefied.input.relativeDensity);
        tell(msg, 5.0f);
      }
    }
    if (!tectLiquefied.sandBoil) tectSandBoilSeen = false;
  }
  const double rain = std::clamp(double(sky.rain), 0.0, 1.5);
  const double baseRainRate = rain * TectSlideRainFractionPerS * radius;
  const double rainRate = sandbox::ensoRainRateMps(baseRainRate, tectEnsoRainMult);
  sandbox::stepSinkholeCover(tectSinkhole, stepDt, baseRainRate, tectEnsoRainMult);
  const bool wasFailed = tectSlope.failed;
  tectSlopeModel->stepRain(tectSlope, stepDt, rainRate, tectSlopeAngleRad, tectSlopeRooted);
  if (!wasFailed && tectSlope.failed) tectonicsLandslideReport(false);
}

// Counts one release and announces it in the HUD.
void Game::tectonicsLandslideReport(bool shaken) {
  if (!tectSlopeReady) return;
  tectSlides++;
  tectLastSlideDisplacementM = tectSlope.displacementM;
  tectLastSlideRunoutM = tectSlope.runoutM;
  tectLastSlideDepositM = tectSlope.depositThicknessM;
  tectLastSlideAge = 0.f;
  if (testing) return;
  char msg[240];
  if (tectLiquefied.porePressureRatio >= 0.5)
    snprintf(msg, sizeof msg,
             "The liquefied ground gives way%s: %s runs %.1f m downslope and leaves a %.2f m deposit.",
             shaken ? " under the earthquake" : "", tectSlope.mudflow ? "a mudflow" : "a landslide", tectSlope.runoutM,
             tectSlope.depositThicknessM);
  else if (tectSlope.mudflow)
    snprintf(msg, sizeof msg, "%s a mudflow runs %.1f m downslope and leaves a %.2f m deposit.",
             shaken ? "The earthquake shakes a saturated slope loose:" : "The rain-soaked hillside gives way:",
             tectSlope.runoutM, tectSlope.depositThicknessM);
  else
    snprintf(msg, sizeof msg, "A landslide gives way%s: it runs %.1f m downslope and leaves a %.2f m deposit.",
             shaken ? " under the earthquake" : "", tectSlope.runoutM, tectSlope.depositThicknessM);
  tell(msg, 5.5f);
}

void Game::refreshTectonicSnapshot() {
  if (!tectWorld) return;
  const sandbox::PlateTectonics& w = *tectWorld;
  const planet::D3 n = under();
  const sandbox::D3 here = sandbox::normalized(sandbox::D3{ n.x, n.y, n.z });
  tectPlates = w.plateCount();
  tectFaults = w.faultCount();
  tectSlabs = w.slabCount();
  tectSeismogenic = 0;
  for (int i = 0; i < w.faultCount(); i++) tectSeismogenic += w.fault(i).seismogenicCount();

  // The three boundary faults nearest to the player, nearest first: style, distance and loading.
  for (int k = 0; k < 3; k++) {
    tectNearFault[k] = -1;
    tectNearStyle[k] = 0;
    tectNearDistM[k] = 0.0;
    tectLoad[k] = 0.f;
  }
  double used[3] = { 1e30, 1e30, 1e30 };
  for (int i = 0; i < w.faultCount(); i++) {
    const double angle = std::acos(std::clamp(sandbox::dot3(here, w.boundaries()[size_t(i)].mid), -1.0, 1.0));
    const double dist = angle * w.radiusM();
    for (int k = 0; k < 3; k++) {
      if (dist < used[k]) {
        for (int m = 2; m > k; m--) {
          used[m] = used[m - 1];
          tectNearFault[m] = tectNearFault[m - 1];
          tectNearDistM[m] = tectNearDistM[m - 1];
          tectNearStyle[m] = tectNearStyle[m - 1];
        }
        used[k] = dist;
        tectNearFault[k] = i;
        tectNearDistM[k] = dist;
        tectNearStyle[k] = int(w.boundaries()[size_t(i)].faultStyle);
        break;
      }
    }
  }
  for (int k = 0; k < 3; k++) {
    if (tectNearFault[k] < 0) continue;
    const sandbox::FaultSystem& f = w.fault(tectNearFault[k]);
    double load = 0.0;
    for (const sandbox::FaultPatch& p : f.patches()) {
      if (!p.seismogenic || !(p.criticalShearPa > 0.0)) continue;
      load = std::max(load, p.shearStressPa / p.criticalShearPa);
    }
    tectLoad[k] = float(std::clamp(load, 0.0, 1.5));
  }
  tectNearestFaultM = tectNearFault[0] >= 0 ? tectNearDistM[0] : 0.0;

  // The nearest subducting slab and its cold core.
  double slabAngle = 0.0;
  const int si = w.nearestSlab(here, &slabAngle);
  tectNearestSlabM = si >= 0 ? slabAngle * w.radiusM() : 0.0;
  tectSlabLengthM = tectSlabThicknessM = tectSlabTipDepthM = tectSlabTipCoreK = tectSlabTipAmbientK = 0.0;
  tectSlabSinkMps = tectBrittleDepthM = 0.0;
  tectDeepNodes = 0;
  if (si >= 0) {
    const sandbox::SubductingSlab& slab = w.slab(si);
    tectSlabLengthM = slab.slabLengthM();
    tectSlabThicknessM = slab.slabThicknessM();
    tectSlabSinkMps = slab.sinkingSpeedMps();
    tectBrittleDepthM = slab.maxBrittleDepthM();
    for (const sandbox::SlabNode& node : slab.nodes())
      if (node.deepQuake) tectDeepNodes++;
    if (slab.nodeCount() > 0) {
      const sandbox::SlabNode& tip = slab.node(slab.nodeCount() - 1);
      tectSlabTipDepthM = tip.depthM;
      tectSlabTipCoreK = tip.slabTemperatureK;
      tectSlabTipAmbientK = tip.ambientTemperatureK;
    }
  }
  const sandbox::PlanetaryInterior& interior =
      sandbox::PlanetaryInterior::cached(planet::body, planet::R, sandbox::InteriorMode::EarthAnalogue);
  const sandbox::InteriorSample hereSample = interior.sampleInterior(here, 0.0);
  tectSurfaceK = hereSample.temperatureK;
  tectSurfaceG = hereSample.gravityMps2;
  tectEpochs = w.epochs();
  tectBorn = w.faultsBorn();
  tectRetired = w.faultsRetired();
  tectSplits = w.plateSplits();
  tectMerges = w.plateMerges();
  tectScarps = 0;
  tectScarpM = 0.0;
  for (const sandbox::PlateBoundaryArc& a : w.boundaries()) {
    if (a.scarpOffsetM <= 0.0) continue;
    tectScarps++;
    tectScarpM = std::max(tectScarpM, a.scarpOffsetM);
  }
  // Volcanoes: how many are melting, and the nearest vent for the journal.
  const sandbox::VolcanoWorld& vw = w.volcanoes();
  tectVolcanoes = vw.volcanoCount();
  tectVolcanoMelting = 0;
  tectVolcanoNearest = -1;
  tectNearestVolcanoM = 0.0;
  tectVolcanoPressureFrac = 0.0;
  tectVolcanoKind = 0;
  double bestVolcano = 1e30;
  for (int i = 0; i < vw.volcanoCount(); i++) {
    const sandbox::VolcanoVent& v = vw.volcano(i);
    if (v.magma.melting) tectVolcanoMelting++;
    const double angle = std::acos(std::clamp(sandbox::dot3(here, v.center), -1.0, 1.0));
    const double dist = angle * w.radiusM();
    if (dist < bestVolcano) {
      bestVolcano = dist;
      tectVolcanoNearest = i;
      tectNearestVolcanoM = dist;
      tectVolcanoPressureFrac = v.roofStrengthPa > 0.0 ? std::clamp(v.overpressurePa / v.roofStrengthPa, -1.0, 2.0) : 0.0;
      tectVolcanoKind = int(v.kind);
    }
  }
  // Steam vortex rings: count them and find the one nearest to the player.
  tectRingsMade = tectRingsActive = tectRingsGone = 0;
  tectNearestRing = -1;
  tectNearestRingM = tectRingRadiusM = tectRingCoreM = tectRingAltitudeM = tectRingCloud = tectRingFormation = 0.0;
  if (tectRings) {
    tectRingsMade = tectRings->totalSpawned();
    tectRingsActive = tectRings->activeCount();
    tectRingsGone = tectRings->totalDissolved();
    double bestRing = 1e30;
    for (int i = 0; i < tectRings->ringCount(); i++) {
      const sandbox::VortexRing& r = tectRings->ring(i);
      if (!r.alive) continue;
      const double angle = std::acos(std::clamp(sandbox::dot3(here, r.center), -1.0, 1.0));
      const double dist = angle * w.radiusM();
      if (dist < bestRing) {
        bestRing = dist;
        tectNearestRing = i;
        tectNearestRingM = dist;
        tectRingRadiusM = r.majorRadiusM;
        tectRingCoreM = r.coreRadiusM;
        tectRingAltitudeM = r.altitudeM;
        tectRingCloud = r.cloudFraction;
        tectRingFormation = r.formationNumber;
      }
    }
  }
}

// One new earthquake: how hard it is felt depends on its magnitude, its depth and how far its boundary fault is from
// the player along the surface. Weak or distant ones pass unnoticed; the rest shake the view, sound through the rock
// and are written to the HUD and journal.
void Game::tectonicsFelt(const sandbox::TectonicEvent& e) {
  if (!surv || !tectWorld) return;
  const sandbox::Earthquake& q = e.quake;
  const double R = std::max(tectWorld->radiusM(), 1.0);
  const planet::D3 n = under();
  const sandbox::D3 here = sandbox::normalized(sandbox::D3{ n.x, n.y, n.z });
  // Use the quake's own epicentre: a boundary can be retired by a plate epoch while the event is still pending.
  sandbox::D3 at = e.epicenter;
  if (!(sandbox::dot3(at, at) > 0.25)) {
    if (e.faultIndex < 0 || e.faultIndex >= tectWorld->faultCount()) return;
    at = tectWorld->boundaries()[size_t(e.faultIndex)].mid;
  } else {
    at = sandbox::normalized(at);
  }
  const double angle = std::acos(std::clamp(sandbox::dot3(here, at), -1.0, 1.0));
  const double distanceM = R * angle;
  const double nearness = std::clamp(1.0 - distanceM / (1.15 * R), 0.0, 1.0);
  const double shallow = 1.0 - 0.55 * std::clamp(q.centroidDepthFraction / 0.02, 0.0, 1.0);
  double strength = std::clamp((q.magnitude - 2.0) / 1.4, 0.0, 1.2) * (0.35 + 0.65 * shallow) * nearness;
  if (surv->inCave) strength *= 1.25;  // closed rock carries the shaking better
  if (!(strength >= 0.06)) return;     // not felt from where the player stands

  const float s = float(std::clamp(strength, 0.0, 1.0));
  tectFelt++;
  tectLastMagnitude = q.magnitude;
  tectLargestMagnitude = std::max(tectLargestMagnitude, q.magnitude);
  tectQuiet = 0.f;
  tectShake = std::max(tectShake, 0.55f + 1.1f * s);
  jerk(0.30f + 0.75f * s);
  if (s > 0.35f) sound.boom = 0.55f * s * loud();
  sound.rock = (0.35f + 0.45f * s) * loud();
  const int crackedBefore = tectStructuresCracked, collapsedBefore = tectStructuresCollapsed;
  tectonicsShakeStructures(s, q.magnitude);

  const double depthM = q.centroidDepthFraction * R;
  // A felt quake builds excess pore pressure in loose saturated sand (Section 7) and drives the Newmark sliding
  // block of the hillside patch near the player (Section 6).
  if (tectSlopeModel) {
    if (!tectSlopeReady) tectonicsLandslideAnchor();
    if (tectSlopeReady) {
      const double patchAngle = std::acos(std::clamp(sandbox::dot3(tectSlope.direction, at), -1.0, 1.0));
      const double rHyp = std::hypot(R * patchAngle, depthM);
      const bool wasFailed = tectSlope.failed;
      if (tectLiquefaction && tectSlope.thicknessM > 0.0) {
        const sandbox::LiquefactionStressResult lr =
            tectLiquefaction->applyEarthquake(tectLiquefied, q.magnitude, rHyp);
        tectSlope.porePressureRatio = tectLiquefied.porePressureRatio;
        tectSlope.referenceEffectiveVerticalStressPa = lr.initialEffectiveVerticalStressPa;
        tectSlopeModel->refresh(tectSlope, tectSlopeAngleRad, tectSlopeRooted);
      }
      tectSlopeModel->applyEarthquake(tectSlope, q.magnitude, rHyp, tectSlopeAngleRad, tectSlopeRooted);
      if (!wasFailed && tectSlope.failed) tectonicsLandslideReport(true);
    }
  }
  char msg[260];
  if (s >= 0.45f) {
    const char* verb = e.style == sandbox::FaultStyle::Thrust      ? "A thrust fault slips"
                       : e.style == sandbox::FaultStyle::Normal    ? "A normal fault drops"
                                                                   : "A strike-slip fault snaps";
    if (surv->inCave)
      snprintf(msg, sizeof msg, "%s! Dust falls from the cave roof (M %.1f, %.0f m deep).", verb, q.magnitude, depthM);
    else
      snprintf(msg, sizeof msg, "%s. The ground shakes (M %.1f, %.0f m deep).", verb, q.magnitude, depthM);
  } else {
    snprintf(msg, sizeof msg, "A %s tremor runs through the ground (M %.1f).", sandbox::faultStyleName(e.style),
             q.magnitude);
  }
  if (tectStructuresCollapsed > collapsedBefore) {
    const char* tail = " Part of your building comes down!";
    strncat(msg, tail, sizeof msg - strlen(msg) - 1);
  } else if (tectStructuresCracked > crackedBefore && s >= 0.35f) {
    const char* tail = " Your building creaks and cracks.";
    strncat(msg, tail, sizeof msg - strlen(msg) - 1);
  }
  if (!testing) tell(msg, 4.5f);

  TectonicLogEntry entry;
  entry.magnitude = float(q.magnitude);
  entry.depthM = float(depthM);
  entry.feature = int(e.feature);
  entry.age = 0.f;
  tectLog.insert(tectLog.begin(), entry);
  if (tectLog.size() > TectonicLogSize) tectLog.resize(TectonicLogSize);
  refreshTectonicSnapshot();
}

static float pieceQuakeFragility(int shape) {
  using S = Survival;
  if (S::Piece::weak(shape)) return 1.5f;  // fences, half walls and curtains give way first
  if (shape == S::B_STONEWALL || shape == S::B_STONEDOOR || shape == S::B_STONEWINDOW || shape == S::B_FOUNDATION ||
      shape == S::B_SHINGLES)
    return 0.65f;  // stone and heavy roofs hold on longer
  return 1.f;
}

// One earthquake shakes every piece and thing the player has built, whether on the ground or in a house. How much
// integrity a structure loses follows the felt strength s (which grows with magnitude, shallow depth and nearness) and
// the magnitude itself. A piece whose integrity reaches zero breaks at once; what stood on it or hung on it is put
// into falls, so it comes down a little later and leaves rubble that can be salvaged only in part.
void Game::tectonicsShakeStructures(float s, double magnitude) {
  if (!surv || !std::isfinite(s) || !(s >= 0.10f)) return;
  Survival& sv = *surv;
  if (sv.pieces.empty() && sv.things.empty()) return;
  const float quakePower = float(std::clamp(magnitude - 3.0, 0.0, 5.0));
  const float dmg = s * (0.15f + 0.12f * quakePower);
  const std::vector<int> before = restAll(*this);
  std::vector<bool> stood;
  for (const Survival::Thing& t : sv.things) stood.push_back(thingHolds(*this, t, before));
  int cracked = 0, collapsed = 0;
  std::vector<Vec3> rubbleAt;
  std::vector<int> dead;
  for (size_t i = 0; i < sv.pieces.size(); i++) {
    Survival::Piece& p = sv.pieces[i];
    if (!(p.integrity >= 0.f && p.integrity <= 1.f)) p.integrity = 1.f;
    const float loss = std::min(p.integrity, dmg * pieceQuakeFragility(p.shape));
    if (!(loss > 0.f)) continue;
    p.integrity -= loss;
    cracked++;
    if (p.integrity <= 1e-4f) dead.push_back((int)i);
  }
  for (int k = (int)dead.size() - 1; k >= 0; k--) {
    const int idx = dead[(size_t)k];
    Vec3 at;
    float turn;
    pieceAt(sv.houses[sv.pieces[(size_t)idx].house], sv.pieces[(size_t)idx], at, turn);
    rubbleAt.push_back(add(at, { 0, 0.8f, 0 }));
    sv.pieces.erase(sv.pieces.begin() + idx);
    collapsed++;
  }
  std::vector<Survival::Thing> lost;
  for (size_t i = 0; i < sv.things.size();) {
    Survival::Thing& t = sv.things[i];
    if (!(t.integrity >= 0.f && t.integrity <= 1.f)) t.integrity = 1.f;
    const float loss = std::min(t.integrity, dmg * 0.9f);
    if (!(loss > 0.f)) {
      i++;
      continue;
    }
    t.integrity -= loss;
    cracked++;
    if (t.integrity <= 1e-4f) {
      Vec3 at;
      float turn;
      thingAt(t, at, turn);
      rubbleAt.push_back(add(at, { 0, 0.6f, 0 }));
      lost.push_back(t);
      sv.things.erase(sv.things.begin() + (long long)i);
      stood.erase(stood.begin() + (long long)i);
      collapsed++;
      continue;
    }
    i++;
  }
  // What stood on a broken piece, or on a lost thing, now has no hold: it joins the falling rubble.
  const std::vector<int> after = restAll(*this);
  std::vector<Survival::Fall> down;
  size_t n = 0;
  for (size_t i = 0; i < before.size(); i++) {
    if (std::binary_search(dead.begin(), dead.end(), (int)i)) continue;
    if (n < after.size() && before[i] >= 0 && after[n] < 0) down.push_back({ false, sv.pieces[n], {}, 0.f });
    n++;
  }
  for (size_t i = 0; i < sv.things.size();) {
    if (stood[i] && !thingHolds(*this, sv.things[i], after)) {
      lost.push_back(sv.things[i]);
      sv.things.erase(sv.things.begin() + (long long)i);
      stood.erase(stood.begin() + (long long)i);
      continue;
    }
    i++;
  }
  for (const Survival::Thing& t : lost) down.push_back({ true, {}, t, 0.f });
  std::stable_sort(down.begin(), down.end(), [](const Survival::Fall& a, const Survival::Fall& b) {
    return (a.thing ? 9 : a.p.k) < (b.thing ? 9 : b.p.k);
  });
  for (size_t i = 0; i < down.size(); i++) {
    down[i].in = std::min(2.f, 0.2f + 0.14f * (float)i);
    if (down[i].thing) spill(down[i].t);
    else std::erase(sv.pieces, down[i].p);
    sv.falls.push_back(down[i]);
  }
  for (const Vec3& at : rubbleAt) dust(sv, at);
  if (cracked > 0) {
    tectStructuresCracked += cracked;
    tectStructuresCollapsed += collapsed;
    if (collapsed > 0 || s >= 0.5f) {
      const float thud = 0.7f * loud();
      if (thud > sound.thud) sound.thud = thud;
    }
  }
}

// One eruption: shakes the view and booms when it is close, writes a line to the HUD and to the volcano log, and
// counts toward the journal. A caldera collapse is always announced.
void Game::tectonicsEruption(const sandbox::VolcanoEruption& e) {
  if (!surv || !tectWorld) return;
  tectEruptions++;
  if (e.style == sandbox::EruptionStyle::Explosive) tectVolcanoExplosive++;
  if (e.caldera) tectCalderas++;
  const double R = std::max(tectWorld->radiusM(), 1.0);
  const planet::D3 n = under();
  const sandbox::D3 here = sandbox::normalized(sandbox::D3{ n.x, n.y, n.z });
  const double angle = std::acos(std::clamp(sandbox::dot3(here, e.center), -1.0, 1.0));
  const double distanceM = R * angle;
  const float closeness = float(std::clamp(1.0 - distanceM / (0.75 * R), 0.0, 1.0));
  const bool explosive = e.style == sandbox::EruptionStyle::Explosive;
  if (explosive && closeness > 0.f) {
    tectShake = std::max(tectShake, 0.35f + 0.8f * closeness);
    jerk(0.20f + 0.55f * closeness);
    if (closeness > 0.35f) sound.boom = 0.5f * closeness * loud();
  }
  if ((closeness > 0.08f || e.caldera) && !testing) {
    char msg[200];
    if (e.caldera)
      snprintf(msg, sizeof msg, "A caldera collapses %.0f m away! A %s volcano sinks into its empty chamber.", distanceM,
               sandbox::volcanoKindName(e.kind));
    else if (explosive)
      snprintf(msg, sizeof msg, "A %s volcano erupts %.0f m away: an ash column %.0f m high (%.2f km3 of tephra).",
               sandbox::volcanoKindName(e.kind), distanceM, e.ashColumnHeightM, e.volumeM3 * 1e-9);
    else
      snprintf(msg, sizeof msg, "Lava pours from a %s volcano %.0f m away (%.3f km3 of lava).",
               sandbox::volcanoKindName(e.kind), distanceM, e.volumeM3 * 1e-9);
    tell(msg, 5.0f);
  }
  VolcanoLogEntry entry;
  entry.kind = int(e.kind);
  entry.style = int(e.style);
  entry.volumeM3 = float(e.volumeM3);
  entry.columnM = float(e.ashColumnHeightM);
  entry.intensity = float(e.intensity);
  entry.caldera = e.caldera;
  entry.age = 0.f;
  tectVolcanoLog.insert(tectVolcanoLog.begin(), entry);
  if (tectVolcanoLog.size() > TectonicLogSize) tectVolcanoLog.resize(TectonicLogSize);
  // A clean gas puff from a low-viscosity basaltic vent can form a steam vortex ring.
  if (tectRings && e.vent >= 0 && e.vent < tectWorld->volcanoes().volcanoCount()) {
    const sandbox::VolcanoVent& v = tectWorld->volcanoes().volcano(e.vent);
    if (tectRings->spawnFromEruption(e, v) && closeness > 0.25f && !testing) {
      char ringMsg[160];
      snprintf(ringMsg, sizeof ringMsg, "A white steam vortex ring lifts off the volcano %.0f m away.", distanceM);
      tell(ringMsg, 5.0f);
    }
  }
  refreshTectonicSnapshot();
}

// Steps the geological clock by geologicalSeconds and feels every earthquake that happened. Non-positive or
// non-finite times are ignored; the work is bounded by TectonicAdvanceGuard steps.
void Game::tectonicsAdvance(double geologicalSeconds) {
  if (!tectWorld || !(geologicalSeconds > 0.0) || !std::isfinite(geologicalSeconds)) return;
  double remaining = geologicalSeconds;
  int calls = 0;
  while (tectWorld && remaining >= TectonicGeologicalStep * (1.0 - 1.0e-9) && calls < TectonicAdvanceGuard) {
    tectWorld->step(TectonicGeologicalStep);
    remaining -= TectonicGeologicalStep;
    calls++;
    const std::vector<sandbox::TectonicEvent>& events = tectWorld->pendingEvents();
    for (const sandbox::TectonicEvent& e : events) {
      tectEvents++;
      tectonicsFelt(e);
    }
    if (tectWorld) {
      tectWorld->clearPendingEvents();
      for (const sandbox::VolcanoEruption& e : tectWorld->volcanoes().pendingEruptions()) tectonicsEruption(e);
      tectWorld->volcanoes().clearPendingEruptions();
    }
  }
  if (tectWorld) {
    tectTime = tectWorld->timeSeconds();
    syncTectonicLandforms();  // an epoch may have moved, added or retired boundaries
  }
  refreshTectonicSnapshot();
}

void Game::tectonicsTick(float dt) {
  if (!surv || !tectWorld || !(dt > 0.f) || !std::isfinite(dt)) return;
  const double realDt = std::min(double(dt), 1.0);  // a stalled frame must not fast-forward the planet
  tectAccum += realDt * TectonicSecondsPerRealSecond;
  double advance = 0.0;
  int steps = 0;
  while (tectAccum >= TectonicGeologicalStep && steps < TectonicStepsPerTick) {
    tectAccum -= TectonicGeologicalStep;
    advance += TectonicGeologicalStep;
    steps++;
  }
  // too far behind (paused debugger, slow load): drop the backlog rather than spiral
  if (tectAccum > TectonicGeologicalStep * TectonicStepsPerTick) tectAccum = 0.0;
  if (advance > 0.0) tectonicsAdvance(advance);
  if (tectEnso) {
    const double climateDt = simUtcSeconds - tectEnsoClock;
    tectEnsoClock = simUtcSeconds;
    if (std::isfinite(climateDt) && climateDt > 0.0)
      tectEnso->step(tectEnsoState, climateDt, yearAngle());
  }
  if (tectRings) tectRings->step(realDt);  // rings live in real seconds above the crater, not on the geological clock
  tectonicsLandslide(realDt);              // rain infiltration and static sliding of the hillside patch near you

  tectQuiet += float(realDt);
  if (tectLastSlideAge >= 0.f) tectLastSlideAge += float(realDt);
  for (TectonicLogEntry& l : tectLog) l.age += float(realDt);
  for (VolcanoLogEntry& l : tectVolcanoLog) l.age += float(realDt);
  if (tectShake > 0.f) {
    jolt = std::max(jolt, std::min(0.9f, 0.30f * tectShake) * set_[Settings::SHAKE]);
    tectShake = std::max(0.f, tectShake - float(realDt) * 1.6f);
  }
  refreshTectonicSnapshot();
}

// The journal's account of the planet under the player, drawn when the Esc menu shows the journal.
void Game::tectonicsJournal() {
  ui.heading("The planet under your feet");
  if (!tectWorld) {
    ui.words("The ground is still.");
    return;
  }
  char b[360];
  snprintf(b, sizeof b,
           "Your world is %.2f km in radius. The crust here is broken into %d plates; their boundaries carry %d active "
           "faults (%d seismogenic patches) and %d subducting slabs. At the surface here the interior model gives %.1f C "
           "and gravity %.2f m/s2.",
           planet::R / 1000.0, tectPlates, tectFaults, tectSeismogenic, tectSlabs, tectSurfaceK - 273.15, tectSurfaceG);
  ui.words(b);
  if (tectNearFault[0] >= 0) {
    const sandbox::FaultStyle s0 = static_cast<sandbox::FaultStyle>(std::clamp(tectNearStyle[0], 0, 2));
    snprintf(b, sizeof b, "The nearest plate boundary is %.0f m away (%s fault, loaded to %.0f %% of its strength).",
             tectNearestFaultM, sandbox::faultStyleName(s0), tectLoad[0] * 100.0);
    ui.words(b);
    for (int k = 1; k < 3; k++) {
      if (tectNearFault[k] < 0) continue;
      const sandbox::FaultStyle sk = static_cast<sandbox::FaultStyle>(std::clamp(tectNearStyle[k], 0, 2));
      snprintf(b, sizeof b, "  Next nearest: a %s fault %.0f m away, loaded to %.0f %%.", sandbox::faultStyleName(sk),
               tectNearDistM[k], tectLoad[k] * 100.0);
      ui.words(b);
    }
  }
  if (tectSlabs > 0 && tectSlabThicknessM > 0.0) {
    snprintf(b, sizeof b,
             "The nearest cold slab dives under its boundary %.0f m from you: %.0f m thick and %.0f m long, its tip "
             "%.0f m down at %.0f C in %.0f C mantle. It sinks %.1f mm a year; its brittle core reaches %.0f m and "
             "holds %d deep-quake points.",
             tectNearestSlabM, tectSlabThicknessM, tectSlabLengthM, tectSlabTipDepthM, tectSlabTipCoreK - 273.15,
             tectSlabTipAmbientK - 273.15, tectSlabSinkMps * TectonicMillimetresPerYearPerMps, tectBrittleDepthM,
             tectDeepNodes);
    ui.words(b);
  }
  snprintf(b, sizeof b, "The clock is at %.0f years; %d earthquakes have happened across the world, %d were felt here.",
           tectTime / (365.25 * 86400.0), tectEvents, tectFelt);
  ui.words(b);
  if (tectEpochs > 0) {
    if (tectScarpM > 0.0)
      snprintf(b, sizeof b,
               "The plate mosaic has shifted %d times: %d boundaries were born, %d retired, %d plates split and %d "
               "merged. %d boundaries show fresh quake scarps up to %.1f m.",
               tectEpochs, tectBorn, tectRetired, tectSplits, tectMerges, tectScarps, tectScarpM);
    else
      snprintf(b, sizeof b,
               "The plate mosaic has shifted %d times: %d boundaries were born, %d retired, %d plates split and %d "
               "merged.",
               tectEpochs, tectBorn, tectRetired, tectSplits, tectMerges);
    ui.words(b);
  }
  if (tectEvents > 0) {
    snprintf(b, sizeof b, "The strongest was M %.1f.", tectLargestMagnitude);
    ui.words(b);
  }
  if (tectVolcanoes > 0) {
    snprintf(b, sizeof b,
             "%d volcanoes stand on the crust (%d with melt below them); %d have erupted since you arrived, %d "
             "explosively and %d caldera collapses.",
             tectVolcanoes, tectVolcanoMelting, tectEruptions, tectVolcanoExplosive, tectCalderas);
    ui.words(b);
    if (tectVolcanoNearest >= 0 && tectWorld && tectWorld->volcanoes().volcanoCount() > 0) {
      const sandbox::VolcanoWorld& vw = tectWorld->volcanoes();
      const sandbox::VolcanoVent& v = vw.volcano(std::clamp(tectVolcanoNearest, 0, vw.volcanoCount() - 1));
      snprintf(b, sizeof b,
               "The nearest volcano is a %s %.0f m away; its chamber stands at %.0f %% of its roof strength, its magma "
               "is %.0f %% silica at %.0f Pa s with %.0f %% gas and %.1f %% melt.",
               sandbox::volcanoKindName(v.kind), tectNearestVolcanoM, tectVolcanoPressureFrac * 100.0,
               v.magma.silicaFraction * 100.0, v.magma.viscosityPaS, v.magma.gasFraction * 100.0,
               v.magma.meltFraction * 100.0);
      ui.words(b);
    }
    for (const VolcanoLogEntry& l : tectVolcanoLog) {
      const sandbox::VolcanoKind kind = static_cast<sandbox::VolcanoKind>(std::clamp(l.kind, 0, 1));
      if (l.caldera)
        snprintf(b, sizeof b, "  caldera collapse at a %s, %.0f s ago", sandbox::volcanoKindName(kind), l.age);
      else if (l.style == int(sandbox::EruptionStyle::Explosive))
        snprintf(b, sizeof b, "  explosive eruption at a %s, column %.0f m, %.1f s ago", sandbox::volcanoKindName(kind),
                 l.columnM, l.age);
      else
        snprintf(b, sizeof b, "  effusive eruption at a %s, %.3f km3 of lava, %.1f s ago", sandbox::volcanoKindName(kind),
                 l.volumeM3 * 1e-9, l.age);
      ui.words(b);
    }
  }
  if (tectRings && (tectRingsMade > 0 || tectRingsActive > 0)) {
    snprintf(b, sizeof b,
             "%d steam vortex rings have formed above the basaltic vents; %d still rise and %d have broken down.",
             tectRingsMade, tectRingsActive, tectRingsGone);
    ui.words(b);
    if (tectNearestRing >= 0 && tectNearestRing < tectRings->ringCount()) {
      const sandbox::VortexRing& r = tectRings->ring(tectNearestRing);
      snprintf(b, sizeof b,
               "The nearest ring is %.0f m away, %.1f m up: radius %.1f m, core %.2f m, cloud %.2f, formation number "
               "%.1f, rising %.1f m/s.",
               tectNearestRingM, r.altitudeM, r.majorRadiusM, r.coreRadiusM, r.cloudFraction, r.formationNumber,
               r.ascentSpeedMps);
      ui.words(b);
    }
  }
  if (tectStructuresCracked > 0) {
    snprintf(b, sizeof b, "Earthquakes have damaged %d pieces of what you built; %d of them came down.",
             tectStructuresCracked, tectStructuresCollapsed);
    ui.words(b);
  }
  if (tectEnso) {
    snprintf(b, sizeof b,
             "The equatorial ocean is in a %s phase (T_E %.2f K, thermocline anomaly h_W %.2f m, h_norm %.2f). "
             "The local ENSO dipole is %.2f, so rainfall x%.2f feeds the hillside, liquefaction and sinkhole cover "
             "(cavity water %.2f m, buoyant support %.0f Pa, cover density %.0f kg/m3, pore pressure %.0f Pa).",
             sandbox::ensoPhaseName(tectEnsoState.phase), tectEnsoState.T_E, tectEnsoState.h_W, tectEnsoState.h_norm,
             tectEnsoDipole, tectEnsoRainMult, tectSinkhole.h_cav, tectSinkhole.p_buoy, tectSinkhole.rho_cap,
             tectSinkhole.P_f);
    ui.words(b);
  }
  if (tectSlopeModel && tectSlopeReady) {
    const double betaDeg = tectSlopeAngleRad * 180.0 / 3.14159265358979323846;
    const double saturation =
        tectSlope.thicknessM > 0.0 ? std::clamp(tectSlope.waterHeightM / tectSlope.thicknessM, 0.0, 1.0) : 0.0;
    snprintf(b, sizeof b,
             "The hillside patch near you rests at %.0f deg on %.2f m of regolith over less-permeable rock at %.2f m. "
             "Its effective cohesion is %.0f Pa (%s roots), perched water is %.2f m (%.0f %% saturated), and the "
             "factor of safety is %.2f with critical acceleration %.2f m/s2.",
             betaDeg, tectSlope.thicknessM, tectSlopeModel->bedrockDepthM(tectSlope.direction),
             tectSlopeModel->effectiveCohesionPa(tectSlopeRooted), tectSlopeRooted ? "forest" : "open or logged",
             tectSlope.waterHeightM, 100.0 * saturation, tectSlope.factorOfSafety,
             tectSlope.criticalAccelerationMps2);
    ui.words(b);
    if (tectSlope.failed) {
      snprintf(b, sizeof b,
               "The patch has failed: it has slid %.2f m and its slip surface runs out %.1f m at a %.0f deg angle of "
               "repose, leaving a %.2f m deposit.",
               tectSlope.displacementM, tectSlope.runoutM,
               tectSlope.angleOfReposeRad * 180.0 / 3.14159265358979323846, tectSlope.depositThicknessM);
      ui.words(b);
    }
    if (tectSlides > 0) {
      snprintf(b, sizeof b,
               "%d landslides have released here; the last moved %.1f m and ran out %.1f m with a %.2f m deposit "
               "%.0f s ago.",
               tectSlides, tectLastSlideDisplacementM, tectLastSlideRunoutM, tectLastSlideDepositM,
               std::max(0.f, tectLastSlideAge));
      ui.words(b);
    }
    if (tectLiquefaction) {
      const sandbox::LiquefactionEligibility gate = tectLiquefaction->eligibility(tectLiquefied);
      snprintf(b, sizeof b,
               "The loose sand layer %.2f m down has D_r %.2f (fines %.0f %%), saturation %.0f %% and is %s "
               "(gates: %s). With r_u %.2f its excess pore pressure is %.0f Pa, total pore pressure %.0f Pa, CSR "
               "%.2f, CRR %.2f and FS_liq %.2f; bearing capacity is %.0f %%.",
               tectLiquefied.input.depthM, tectLiquefied.input.relativeDensity,
               tectLiquefied.input.finesFraction * 100.0, tectLiquefied.input.degreeOfSaturation * 100.0,
               gate.eligible ? "eligible to liquefy" : "not eligible", sandbox::liquefactionGateName(gate.gate),
               tectLiquefied.porePressureRatio, tectLiquefied.excessPorePressurePa,
               tectLiquefied.totalPorePressurePa, tectLiquefied.cyclicStressRatio,
               tectLiquefied.cyclicResistanceRatio, tectLiquefied.factorOfSafetyLiq,
               tectLiquefied.bearingCapacityFactor * 100.0);
      ui.words(b);
      if (tectSandBoils > 0 || tectLiquefied.settlementM > 0.0 || tectLiquefied.sandBoil) {
        snprintf(b, sizeof b,
                 "Liquefaction has opened %d sand boils here; the ground has settled %.2f m and the sand has "
                 "densified to D_r %.2f%s.",
                 tectSandBoils, tectLiquefied.settlementM, tectLiquefied.input.relativeDensity,
                 tectLiquefied.sandBoil ? " (boils venting now)" : "");
        ui.words(b);
      }
    }
  }
  for (const TectonicLogEntry& l : tectLog) {
    const sandbox::TectonicFeature feature = static_cast<sandbox::TectonicFeature>(std::clamp(l.feature, 0, 2));
    const sandbox::FaultStyle style = feature == sandbox::TectonicFeature::ThrustStickSlip ? sandbox::FaultStyle::Thrust
                                      : feature == sandbox::TectonicFeature::NormalStickSlip ? sandbox::FaultStyle::Normal
                                                                                             : sandbox::FaultStyle::StrikeSlip;
    snprintf(b, sizeof b, "  M %.1f, %s fault, %.0f m deep, %.0f s ago", l.magnitude, sandbox::faultStyleName(style),
             l.depthM, l.age);
    ui.words(b);
  }
}
