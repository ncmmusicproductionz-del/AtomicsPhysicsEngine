// The stations and what is done at them: fire and charcoal, furnace, anvil, bench, rack, chest, bed; clay, the lantern, the
// journal and the quiet goals. Part of struct Game (game.h).

// Real thermal budgets of the forge: a one-kilogram charge, its sensible heat, its latent heat plateau, and
// heat loss to the room. The timings keep the old game balance (copper near 18 s, iron near 25 s).
namespace {
double forgeAmbientK() {
  sandbox::AnalyticAdapter world(planet::body);
  const sandbox::PlanetaryInterior& interior = sandbox::PlanetaryInterior::cached(world, sandbox::InteriorMode::Physical);
  const sandbox::D3 n{ 0.0, 1.0, 0.0 };
  return interior.sampleInterior(n, 0.0).temperatureK;
}
constexpr double ForgeTargetK = 1000.0;  // iron glows brightly at this working temperature
constexpr double ForgePowerW = 110000.0;
constexpr double ForgeLossWPerK = 15.0;
constexpr double QuenchLossWPerK = 3000.0;
constexpr double ChargeMassKg = 1.0;
constexpr double FurnacePowerW = 33000.0;
constexpr double FurnaceLossWPerK = 2.0;

sandbox::Substance chargeSubstance(int ore) {
  if (ore == Survival::IRON) return sandbox::Substance::Iron;
  if (ore == Survival::SAND) return sandbox::Substance::Silica;
  return sandbox::Substance::Copper;
}

float workHeatFromK(double t) {
  return float(std::clamp((t - forgeAmbientK()) / (ForgeTargetK - forgeAmbientK()), 0.0, 1.0));
}

double workKFromHeat(float h) {
  return forgeAmbientK() + std::clamp(double(h), 0.0, 1.0) * (ForgeTargetK - forgeAmbientK());
}
}  // namespace

// ---- the stations: pieces you built. Their state is kept by where they stand

std::vector<Game::Station> Game::stations() const {
  const Sv& s = *surv;
  std::vector<Station> out;
  for (const Sv::Piece& p : s.pieces) {
    if ((p.shape < Sv::B_WORKBENCH || p.shape > Sv::B_RACK) && p.shape != Sv::B_GENERATOR) continue;
    const Sv::House& h = s.houses[p.house];
    Station o;
    o.shape = p.shape;
    pieceAt(h, p, o.at, o.turn);
    Vec3 c;
    float turn;
    pieceAt(h, Sv::Piece{ p.house, Sv::S_FLOOR, 0, 0, 0, 0 }, c, turn);
    // in the house's own axes, to a quarter metre: the same after a change of the chart
    const float dx = o.at.x - c.x, dz = o.at.z - c.z, u = dx * std::cos(turn) - dz * std::sin(turn),
                v = dx * std::sin(turn) + dz * std::cos(turn);
    auto q = [](float a) { return uint64_t(std::clamp((int)std::lround(a * 4) + 30000, 0, 65535)); };
    o.key = uint64_t(p.house + 1) << 48 | q(u) << 32 | q(v) << 16 | q(o.at.y - c.y);
    out.push_back(o);
  }
  // the ones built from the strip stand free
  for (const Sv::Thing& t : s.things) {
    if ((t.shape < Sv::B_WORKBENCH || t.shape > Sv::B_RACK) && t.shape != Sv::B_GENERATOR) continue;
    Station o;
    o.shape = t.shape;
    thingAt(t, o.at, o.turn);
    o.key = thingKey(t);
    out.push_back(o);
  }
  return out;
}

bool Game::stationNear(int shape, float far_) const {
  if (surv->inCave) return false;
  for (const Station& o : stations())
    if (o.shape == shape && std::hypot(o.at.x - eye.x, o.at.z - eye.z) < far_ && std::fabs(o.at.y + 1 - eye.y) < 2.5f)
      return true;
  return false;
}

// the one you look at
bool Game::stationSeen(Station& out, int shape) const {
  const Vec3 d = fwd();
  float best = 0.75f;
  bool any = false;
  for (const Station& o : stations()) {
    if (shape && o.shape != shape) continue;
    const Vec3 p = add(o.at, { 0, 0.55f, 0 });
    if (leng(add(p, eye, -1)) > 3.2f) continue;
    const float l = toLine(p, eye, add(eye, d, 3.4f));
    if (l < best) {
      best = l;
      out = o;
      any = true;
    }
  }
  return any;
}

float Game::stationGlow(const Vec3& at) const {
  for (const Station& o : stations())
    if (o.shape == Sv::B_FURNACE && leng(add(o.at, at, -1)) < 0.2f) {
      const auto f = surv->furnaces.find(o.key);
      return f == surv->furnaces.end() ? 0.f : f->second.heat;
    }
  return 0;
}

// ---- the sun, for sleeping

float Game::sunUp(float a) const {
  return planetSun(sunHomeFor(a, yearAngle())).y;
}

void Game::sleepAt() {
  Sv& s = *surv;
  s.bed = under();
  if (sunUp(sunAngle) > 0.12f) {
    tell("This is your bed now: here you wake if you fall. Sleep in it when it is dark.", 4);
    return;
  }
  // on to where the sun stands a little over the hills, on its way up
  for (int i = 1; i < 400; i++) {
    const float a = sunAngle + i * 0.0158f;
    if (sunUp(a) > 0.22f && sunUp(a) > sunUp(a - 0.02f)) {
      const double turn = sandbox::seasons::wrapTurn(double(a) - double(sunAngle));
      simUtcSeconds += turn / (2.0 * sandbox::seasons::PI) * sandbox::seasons::SECONDS_PER_DAY;
      sunAngle = std::fmod(a, 6.2831853f);
      break;
    }
  }
  s.health = std::min(1.f, s.health + 0.5f);
  s.food = std::max(0.05f, s.food - 0.08f);
  s.drink = std::max(0.05f, s.drink - 0.08f);
  s.lived += 300;
  for (Sv::Thing& t : s.things) {
    if (t.shape == Sv::H_HEARTH) t.t = std::max(0.f, t.t - 300);
    if (t.shape == Sv::H_DRYLINE && t.a == 2) t.t = std::min(DRY_TIME, t.t + 300);
    if (t.shape == Sv::B_SNARE && !t.a) t.t += 300;
  }
  for (Sv::Fire& f : s.fires) f.left -= 300;
  s.dark = 1;
  tell("Morning.", 3);
  saveSurvival();
}

// ---- the furnace and the anvil

void Game::sparks(Vec3 at, int n, bool steam) {
  Sv& s = *surv;
  for (int i = 0; i < n && s.sparks.size() < 80; i++) {
    Sv::Spark o;
    o.steam = steam;
    o.p = add(at, { any(-0.06f, 0.06f), 0.02f, any(-0.06f, 0.06f) });
    if (steam) o.v = { any(-0.12f, 0.12f), any(0.3f, 0.7f), any(-0.12f, 0.12f) };
    else o.v = { any(-1.8f, 1.8f), any(0.4f, 2.6f), any(-1.8f, 1.8f) };
    o.life = steam ? any(0.8f, 1.8f) : any(0.25f, 0.75f);
    s.sparks.push_back(o);
  }
}

void Game::startForge(int shape) {
  Sv& s = *surv;
  const Sv::Recipe* r = nullptr;
  for (const Sv::Recipe& q : Sv::BOOK)
    if (q.where == Sv::ANVIL && q.makes == Sv::FORGE[shape].item) r = &q;
  Station at;
  bool there = false;
  for (const Station& o : stations())
    if (o.shape == Sv::B_ANVIL && std::hypot(o.at.x - eye.x, o.at.z - eye.z) < 3.5f && !there) at = o, there = true;
  if (!there) return tell("Stand by an anvil for that.", 2.5f);
  if (s.work.shape >= 0) return tell("Finish what is on the anvil first.", 2.5f);
  if (!s.have[Sv::HAMMER]) return tell("You need a hammer: make one of copper at the workbench.", 3);
  if (!s.can(*r)) return tell("You have not got all you need.", 2.5f);
  s.pay(*r);
  s.work = {};
  s.work.shape = shape;
  s.work.anvil = at.key;
  // taken out of a fire that burns close by, it comes hot
  for (const Station& o : stations())
    if (o.shape == Sv::B_FURNACE && std::hypot(o.at.x - at.at.x, o.at.z - at.at.z) < 5 && s.furnaces[o.key].heat > 0.6f)
      s.work.heat = 1, s.work.tempT = ForgeTargetK;
  s.hand = Sv::HAMMER;
  s.building = -1;
  tell(s.work.heat > 0 ? "The glowing bar is on the anvil. Look at it and hold LMB."
                       : "The bar is cold. Look at a furnace and press E to heat it.",
       5);
}

static std::string celsius(double k) { return std::to_string(int(std::lround(k - 273.15))) + " C"; }

// a blow of the hammer: is it on the hot bar?
bool Game::forgeBlow() {
  Sv& s = *surv;
  Sv::Work& w = s.work;
  Station o;
  if (s.hand != Sv::HAMMER || w.shape < 0 || w.fire || w.progress >= 1 || !stationSeen(o, Sv::B_ANVIL)) return false;
  w.anvil = o.key;
  const Vec3 top = add(o.at, { 0, Sv::ANVIL_TOP + 0.03f, 0 });
  jerk(0.05f);
  if (w.heat < 0.35f) {
    sound.clang = 0.2f * loud();
    tell(("Too cold to move, " + celsius(w.tempT) + ". Back into the fire with it: E on a furnace.").c_str(), 2.5f);
    return true;
  }
  w.progress = std::min(1.f, w.progress + 1.001f / Sv::FORGE[w.shape].blows);
  sound.clang = (0.55f + 0.45f * w.heat) * loud();
  sparks(top, 6 + int(14 * w.heat), false);
  if (w.tempT < 0) w.tempT = workKFromHeat(w.heat);
  w.tempT = std::max(forgeAmbientK(), w.tempT - 0.028 * (ForgeTargetK - forgeAmbientK()));
  w.heat = workHeatFromK(w.tempT);
  if (w.progress >= 1) {
    w.quench = 2.2f;
    sound.hiss = loud();
    sparks(top, 14, true);
  }
  return true;
}

// what was carved for its own sake is done: a handle, or notches
void Game::jobDone(int job) {
  Sv& s = *surv;
  if (job == Sv::NOTCH) {
    if (s.notching >= 0) s.notch[s.notching] = s.notch[s.notching] % 3 + 1;
    tell("Your mark is on it.", 2);
    return;
  }
  if (s.work.shape < 0) return;
  const Sv::Forged& f = Sv::FORGE[s.work.shape];
  if (!s.has(f.fit, 2)) return;
  for (const Sv::Need& n : f.fit) s.have[n.item] -= n.n;
  s.work = {};
  s.forged++;
  gain(f.item, 1);
  if (Sv::held(f.item)) s.hand = f.item;
  sound.creak = 0.5f * loud();
}

void Game::openPage(int page) {
  menuPage = page;
  setMenu(true);
}

// what E would do at a station or with a page, and its words; false: none of them is looked at
bool Game::forgeReach(bool doIt, std::string& words) {
  Sv& s = *surv;
  const Vec3 d = fwd();
  for (auto& [id, p] : pageSpots)
    if (leng(add(p, eye, -1)) < 3 && toLine(p, eye, add(eye, d, 3.2f)) < 0.5f) {
      words = "E  read the page";
      if (doIt) {
        s.taken[id] = 1e15;
        s.pages = std::min(s.pages + 1, (int)std::size(LORE));
        sound.creak = 0.15f * loud();
        openPage(JOURNALPAGE);
        saveSurvival();
      }
      return true;
    }
  Station o;
  if (!stationSeen(o, 0)) return false;
  auto pct = [](float v) { return std::to_string(int(std::clamp(v, 0.f, 1.f) * 100)) + " %"; };
  auto lower = [](int item) {
    std::string n = Sv::NAME[item];
    n[0] = (char)std::tolower(n[0]);
    return n;
  };
  Sv::Work& w = s.work;
  if (o.shape == Sv::B_WORKBENCH) {
    words = "E  work at the bench";
    if (doIt) openPage(Settings::POWERPAGE);
  } else if (o.shape == Sv::B_CHEST) {
    words = "E  open the chest";
    if (doIt) s.openChest = o.key, storeName = "chest", openPage(Settings::POWERPAGE);
  } else if (o.shape == Sv::B_BED) {
    words = sunUp(sunAngle) > 0.12f ? "E  make this your bed (sleep when it is dark)" : "E  sleep until morning";
    if (doIt) sleepAt();
  } else if (o.shape == Sv::B_RACK) {
    Sv::Rack& r = s.racks[o.key];
    if (r.leather) {
      words = "E  take the leather";
      if (doIt) gain(Sv::LEATHER, r.leather), r.leather = 0;
    } else if (s.have[Sv::HIDE]) {
      words = "E  hang the hide to dry";
      if (doIt) r.hides += s.have[Sv::HIDE], s.have[Sv::HIDE] = 0, sound.creak = 0.3f * loud();
    } else words = r.hides ? (driesAt(o.at) ? "Hides drying, " : "The rain keeps the hides wet: put a tarp over them. ") + pct(r.t / RACK_TIME) : "A drying rack. A hide hung here turns to leather";
  } else if (o.shape == Sv::B_ANVIL) {
    if (w.quench > 0) words = "Quenching...";
    else if (w.shape >= 0 && w.progress >= 1) {
      const Sv::Forged& f = Sv::FORGE[w.shape];
      if (s.has(f.fit, 2)) {
        words = s.knife() ? "E  carve a handle and fit it" : "E  fit the handle";
        if (doIt) {
          s.hand = -1;
          if (!s.knife()) jobDone(Sv::HANDLE);
          else
            for (int i = 0; i < Sv::RECIPES; i++)
              if (Sv::BOOK[i].makes == Sv::HANDLE) s.making = i, s.makeT = 0, s.building = -1;
        }
      } else {
        words = "The handle wants";
        for (const Sv::Need& n : f.fit)
          if (n.n) words += " " + std::to_string(n.n) + " " + lower(n.item);
      }
    } else if (w.shape >= 0) {
      words = w.fire                  ? "The bar is in the furnace"
              : w.heat < 0.35f        ? "The bar is cold: E on a furnace heats it"
              : s.hand != Sv::HAMMER  ? "Take the hammer in your hand"
                                      : "Hold LMB to hammer   " + pct(w.progress);
    } else {
      words = "E  choose what to forge";
      if (doIt) openPage(Settings::POWERPAGE);
    }
  } else if (o.shape == Sv::B_FURNACE) {
    Sv::Furnace& f = s.furnaces[o.key];
    const int fuel = s.have[Sv::CHARCOAL] ? Sv::CHARCOAL : s.have[Sv::COAL] ? Sv::COAL : -1;
    int ore = f.ores ? f.ore : s.have[Sv::IRON] >= 2 ? Sv::IRON
                                : s.have[Sv::COPPER_ORE] < 2 && s.have[Sv::SAND] >= 2 ? Sv::SAND
                                                                                     : Sv::COPPER_ORE;
    const int room = 6 - f.ores, can = std::min(s.have[ore], room) / 2 * 2;
    const bool cold = f.fuel == 0 && f.burn <= 0;
    auto feed = [&] {
      const int n = std::min(s.have[fuel], fuel == Sv::COAL ? 1 : 2);
      s.have[fuel] -= n;
      f.fuel += n * (fuel == Sv::COAL ? 2 : 1);
      sound.thud = 0.2f * loud();
    };
    auto ores = [&] {
      s.have[ore] -= can;
      f.ore = ore;
      f.ores += can;
      sound.rock = 0.2f * loud();
    };
    const std::string how = celsius(f.chargeT < 0 ? forgeAmbientK() : f.chargeT) + (f.melted > 0 ? ", " + pct((float)f.melted) + " melted" : "");
    if (w.fire == o.key) words = "The bar is heating, " + celsius(w.tempT);
    else if (f.outs) {
      words = "E  take the " + lower(f.out);
      if (doIt) {
        gain(f.out, f.outs);
        f.outs = 0;
        f.out = -1;
        sound.clang = 0.2f * loud();
      }
    } else if (w.shape >= 0 && w.progress < 1 && !w.fire && w.heat < 0.6f) {
      if (cold && fuel < 0) words = "The fire wants charcoal to heat the bar";
      else {
        words = "E  heat the bar";
        if (doIt) {
          if (cold) feed();
          w.fire = o.key;
          w.fireT = 0;
          sound.thud = 0.2f * loud();
        }
      }
    } else if (f.ores < 2 && can) {
      words = "E  put in " + lower(ore) + " (" + std::to_string(can) + ")";
      if (doIt) ores();
    } else if (f.ores >= 2 && cold) {
      words = fuel < 0 ? "The furnace wants charcoal. Lay logs in a campfire" : "E  add " + lower(fuel) + " and light it";
      if (doIt && fuel >= 0) feed();
    } else if (can) {
      words = "E  put in " + lower(ore) + " (" + std::to_string(can) + ")";
      if (doIt) ores();
    } else if (f.ores >= 2 && f.fuel < 2 && fuel >= 0) {
      words = "E  add " + lower(fuel) + "   (" + how + ")";
      if (doIt) feed();
    } else
      words = f.ores >= 2 ? (f.heat < 0.7f ? "The furnace is heating up" : "Smelting, " + how)
                          : "Furnace: two lumps of ore make a bar, sand makes glass. It burns charcoal";
  } else if (o.shape == Sv::B_GENERATOR) {
    Sv::Generator& g = s.generators[o.key];
    if (g.on) {
      words = "E  stop the generator   " + pct(g.output);
      if (doIt) {
        g.on = false;
        sound.creak = 0.2f * loud();
      }
    } else if (g.burn > 0) {
      words = "E  start the generator   wire " + std::to_string(int(g.wireT - 273.15f)) + " C";
      if (doIt) {
        g.on = true;
        sound.thud = 0.3f * loud();
      }
    } else if (s.have[Sv::CHARCOAL]) {
      words = "E  put in charcoal and start the generator";
      if (doIt) {
        s.have[Sv::CHARCOAL] = std::max(0, s.have[Sv::CHARCOAL] - 1);
        g.burn = 90;
        g.on = true;
        sound.thud = 0.3f * loud();
      }
    } else words = "A generator. It burns charcoal and lights its coil";
  }
  return true;
}

void Game::forgeTick(float dt) {
  Sv& s = *surv;
  if (!menuOpen) s.openChest = 0, mapOpen = false;
  s.clayIn = std::max(0.f, s.clayIn - dt);
  for (Sv::Fire& f : s.fires)
    if (f.logs && f.left > 0 && (f.cook += dt) >= CHAR_TIME) {
      f.cook = 0;
      f.logs--;
      f.coal += 2;
    }
  Sv::Work& w = s.work;
  if (w.shape >= 0) {
    // A manual or old-save change of heat takes over the physical temperature.
    if (w.tempT < 0) w.tempT = workKFromHeat(w.heat);
    else if (std::fabs(w.heat - workHeatFromK(w.tempT)) > 0.08f) w.tempT = workKFromHeat(w.heat);
  }
  for (auto& [key, f] : s.furnaces) {
    const bool heats = w.shape >= 0 && w.fire == key, wanted = f.ores >= 2 || heats;
    if (f.burn <= 0 && f.fuel > 0 && wanted) f.fuel--, f.burn = 30;
    if (f.burn > 0) f.burn -= dt, f.heat = std::min(1.f, f.heat + dt / 8);
    else f.heat = std::max(0.f, f.heat - dt / 25);
    const int bar = Sv::smelted(f.ore);
    const bool canSmelt = f.ore >= 0 && f.ores >= 2 && (!f.outs || f.out == bar);
    if (canSmelt) {
      const sandbox::Substance sub = chargeSubstance(f.ore);
      const sandbox::BulkProperties bp = sandbox::bulkProperties(sub, forgeAmbientK());
      const sandbox::SmeltMethod method = f.ore == Sv::IRON ? sandbox::SmeltMethod::Bloomery : sandbox::SmeltMethod::Crucible;
      const sandbox::Material oreMat = f.ore == Sv::IRON      ? sandbox::Material::IronOre
                                       : f.ore == Sv::COPPER_ORE ? sandbox::Material::CopperOre
                                                                 : sandbox::Material::None;
      const sandbox::SmeltRecipe* recipe = sandbox::smeltRecipe(method, oreMat);
      const double meltK = recipe ? recipe->temperatureC + 273.15 : bp.meltingPointK, latent = bp.latentHeatFusionJPerKg;
      if (f.chargeT < 0) f.chargeT = forgeAmbientK(), f.melted = 0, f.done = 0;
      sandbox::ThermalBody cold(sub, ChargeMassKg, forgeAmbientK());
      sandbox::ThermalBody liquid(sub, ChargeMassKg, meltK);
      liquid.addHeat(ChargeMassKg * latent);
      const double h0 = cold.enthalpyJ(), h1 = liquid.enthalpyJ();
      sandbox::ThermalBody charge(sub, ChargeMassKg, std::clamp(f.chargeT, 1.0, sandbox::ThermalBody::MaxTemperatureK));
      if (f.melted > 0 && f.chargeT <= meltK + 1e-6) {
        charge.setTemperature(meltK);
        charge.addHeat(ChargeMassKg * latent * std::clamp(f.melted, 0.0, 1.0));
      }
      const bool hot = f.heat > 0.7f && f.burn > 0;
      charge.step(forgeAmbientK(), dt, FurnaceLossWPerK, hot ? FurnacePowerW * f.heat : 0.0);
      f.chargeT = charge.temperatureK();
      f.melted = (charge.temperatureK() <= meltK + 1e-3)
                     ? charge.meltedFraction()
                     : (charge.phase() == sandbox::MatterPhase::Liquid ? 1.0 : 0.0);
      f.done = h1 > h0 ? float(std::clamp((charge.enthalpyJ() - h0) / (h1 - h0), 0.0, 1.0)) : 0.f;
      if (hot && f.done >= 1.f) {
        f.done = 0;
        f.ores -= 2;
        f.out = bar;
        f.outs++;
        f.chargeT = -1;
        f.melted = 0;
        if (!f.ores) f.ore = -1;
      }
    } else if (f.ores < 2) {
      f.chargeT = -1, f.melted = 0, f.done = 0;
    }
    if (heats) {
      if (f.heat > 0.6f) {
        w.fireT += dt;
        sandbox::ThermalBody barBody(sandbox::Substance::Iron, ChargeMassKg,
                                     std::clamp(w.tempT, 1.0, sandbox::ThermalBody::MaxTemperatureK));
        barBody.step(forgeAmbientK(), dt, ForgeLossWPerK, ForgePowerW * f.heat);
        w.tempT = barBody.temperatureK();
        w.heat = workHeatFromK(w.tempT);
        if (w.heat >= 0.95f && w.fireT >= 2.5f) {
          w.fire = 0;
          w.tempT = ForgeTargetK;
          w.heat = 1;
          sound.clang = 0.2f * loud();
          tell("The bar glows. To the anvil with it.", 2.5f);
        }
      } else if (!f.fuel && f.burn <= 0) w.fire = 0;  // the fire died under it
    }
  }
  if (w.shape >= 0) {
    if (!w.fire) {
      // An iron bar cools to the room; quenching cools it fast in the trough.
      sandbox::ThermalBody barBody(sandbox::Substance::Iron, ChargeMassKg,
                                   std::clamp(w.tempT, 1.0, sandbox::ThermalBody::MaxTemperatureK));
      barBody.step(forgeAmbientK(), dt, w.quench > 0 ? QuenchLossWPerK : ForgeLossWPerK, 0.0);
      w.tempT = barBody.temperatureK();
      w.heat = workHeatFromK(w.tempT);
    }
    if (w.quench > 0) {
      for (const Station& o : stations())
        if (o.key == w.anvil && any(0, 1) < dt * 14) sparks(add(o.at, { 0, Sv::ANVIL_TOP, 0 }), 1, true);
      if ((w.quench -= dt) <= 0) {
        w.quench = 0;
        const Sv::Forged& f = Sv::FORGE[w.shape];
        if (!f.fit[0].n) {  // nails and the lantern want no handle
          s.work = {};
          s.forged++;
          gain(f.item, f.item == Sv::NAILS ? 8 : 1);
          if (Sv::held(f.item)) s.hand = f.item;
        } else tell("Done. Look at it and press E to fit the handle.", 3);
      }
    }
  }
  for (auto& [key, r] : s.racks)
    if (r.hides && (sky.rain < 0.05f || dryRack(key)) && (r.t += dt) >= RACK_TIME) r.leather += r.hides, r.hides = 0, r.t = 0;
  for (Sv::Spark& o : s.sparks) {
    o.age += dt;
    if (!o.steam) o.v.y -= grav() * dt;
    o.p = add(o.p, o.v, dt);
  }
  std::erase_if(s.sparks, [](const Sv::Spark& o) { return o.age > o.life; });
  if (s.lantern() && (s.lanternLeft -= dt) <= 0) {
    if (s.have[Sv::CHARCOAL]) s.have[Sv::CHARCOAL]--, s.lanternLeft = 600;
    else s.lanternLeft = 0, tell("The lantern has gone out. It burns charcoal.", 3);
  }
  // a page of the Survey lies at every camp, ruin and way into a cave, as long as there are pages left to find
  pageSpots.clear();
  if (!s.inCave && s.pages < (int)std::size(LORE))
    Sv::squares(under(), Sv::LARGE, 40, [&](int f, int i, int j) {
      const Sv::Site& q = s.siteAt(f, i, j);
      if (q.what == Sv::NOTHING || q.parts.empty()) return;
      const uint64_t id = q.id | uint64_t(255) << 56;
      if (s.taken.count(id)) return;
      const bool camp = q.what == Sv::CAMP && q.parts.size() > 2;
      const Sv::Find& by = camp ? q.parts[2] : q.what == Sv::CAVE ? q.parts[0] : q.parts.back();
      Vec3 p;
      Quat turn;
      poseOf(by, p, turn);
      p = add(p, turn.turn(q.what == Sv::CAVE ? Vec3{ 1.6f, 0, 2.0f } : camp ? Vec3{ 0.5f, 0, 0.35f } : Vec3{ 0.8f, 0, 0.3f }));
      p.y = groundAt(p.x, p.z) + 0.03f;
      pageSpots.push_back({ id, p });
    });
  if (s.goal < GOALS && goalDone(s.goal)) s.goal++;
}

// what of all this is to be seen, beside the pieces themselves
std::vector<Game::Thing> Game::forgeThings() {
  Sv& s = *surv;
  std::vector<Thing> out;
  if (s.inCave) return out;
  const Sv::Work& w = s.work;
  auto facing = [&](float turn) { return upright({ 0, 1, 0 }, { std::sin(turn), 0, std::cos(turn) }); };
  for (const Station& o : stations()) {
    if (leng(add(o.at, eye, -1)) > 45) continue;
    const Vec3 ahead{ std::sin(o.turn), 0, std::cos(o.turn) };
    if (o.shape == Sv::B_FURNACE) {
      const auto it = s.furnaces.find(o.key);
      const Vec3 hearth = add(add(o.at, ahead, 0.42f), { 0, Sv::HEARTH, 0 });
      if (it != s.furnaces.end()) {
        const Sv::Furnace& f = it->second;
        if (f.outs && f.out == Sv::GLASS) out.push_back({ add(hearth, { 0, 0.12f, 0 }), facing(o.turn), Sv::H_GLASS, 0.24f, 3, 0, 0 });
        else if (f.outs) out.push_back({ hearth, facing(o.turn), f.out == Sv::IRON_BAR ? Sv::M_IRON_BAR : Sv::M_COPPER_BAR, 0.6f, 3, 0, f.heat });
        if (f.heat > 0.05f) out.push_back({ hearth, facing(o.turn), 0, 0, 0, 0, f.heat });  // kind 0: a light only
      }
      if (w.shape >= 0 && w.fire == o.key)
        out.push_back({ hearth, facing(o.turn), Sv::M_HOTBAR, 1, 3, std::min(w.progress, 0.999f) + 2 * w.shape, w.heat });
    } else if (o.shape == Sv::B_ANVIL && w.shape >= 0 && !w.fire && w.anvil == o.key)
      out.push_back({ add(o.at, { 0, Sv::ANVIL_TOP, 0 }), facing(o.turn), Sv::M_HOTBAR, 1, 3,
                      std::min(w.progress, 0.999f) + 2 * w.shape, w.heat });
    else if (o.shape == Sv::B_RACK) {
      const auto it = s.racks.find(o.key);
      if (it == s.racks.end()) continue;
      if (it->second.hides) out.push_back({ add(o.at, { 0, 0.9f, 0 }), facing(o.turn), Sv::A_HIDE, 0.8f, 5, 0, 0 });
      if (it->second.leather) out.push_back({ add(o.at, { 0, 0.9f, 0 }), facing(o.turn), Sv::M_LEATHER, 1, 5, 0, 0 });
    }
  }
  for (const Sv::Fire& f : s.fires)
    if (f.coal) out.push_back({ add(localOf(f.n, f.y), { 0.3f, 0.05f, 0.1f }), Quat(), Sv::M_CHARCOAL, 0.5f, 9, 0, 0 });
  for (const Sv::Thing& t : s.things)
    if (t.shape == Sv::B_SNARE && t.a) {
      Vec3 at;
      float turn;
      thingAt(t, at, turn);
      out.push_back({ add(at, { 0, 0.02f, 0 }), facing(turn + 1.2f), Sv::A_HARE, 1, 3, 5, 0 });
    }
  for (auto& [id, p] : pageSpots) out.push_back({ p, facing(float(id % 628) * 0.01f), Sv::M_PAGE, 1, 4, 0, 0 });
  for (const Sv::Spark& o : s.sparks)
    out.push_back({ o.p, Quat(), Sv::S_SPARK, o.steam ? 1 - 0.7f * o.age / o.life : 1 - 0.6f * o.age / o.life, 5,
                    o.steam ? 2.f : 1 - o.age / o.life, 0 });
  return out;
}

// ---- the quiet goals: one line that says a sensible next thing

bool Game::goalDone(int i) const {
  const Sv& s = *surv;
  auto built = [&](int shape) {
    return std::any_of(s.pieces.begin(), s.pieces.end(), [&](const Sv::Piece& p) { return p.shape == shape; }) ||
           std::any_of(s.things.begin(), s.things.end(), [&](const Sv::Thing& t) { return t.shape == shape; });
  };
  const int* h = s.have;
  const bool copper = h[Sv::COPPER] || h[Sv::HAMMER] || h[Sv::COPPER_PICK] || h[Sv::COPPER_AXE],
             iron = h[Sv::IRON_BAR] || s.forged;
  switch (i) {
    case 0: return s.knife();
    case 1: return s.anyAxe() || copper;
    case 2: return h[Sv::PICK] || copper || h[Sv::COPPER_PICK] || h[Sv::IRON_PICK];
    case 3: return !s.fires.empty() || !s.pieces.empty() || !s.things.empty();
    case 4: return h[Sv::CLAY] || built(Sv::B_FURNACE);
    case 5: return built(Sv::B_WORKBENCH);
    case 6: return built(Sv::B_FURNACE);
    case 7: return h[Sv::CHARCOAL] || copper;
    case 8: return h[Sv::COPPER_ORE] || copper;
    case 9: return copper;
    case 10: return h[Sv::COPPER_PICK] || h[Sv::IRON_PICK];
    case 11: return h[Sv::IRON] >= 2 || iron;
    case 12: return built(Sv::B_ANVIL) && h[Sv::HAMMER];
    case 13: return s.forged > 0;
  }
  return false;
}

const char* Game::goalWords() const {
  static constexpr const char* G[GOALS] = {
    "Gather flint, a stick and fibre, then make a flint knife (Tab)", "Make a stone axe",
    "Make a stone pickaxe", "Make a campfire or a shelter before the night",
    "Find clay: look down at the river bank or in the swamp", "Build a workbench",
    "Build a furnace of stone and clay", "Lay logs in your campfire for charcoal",
    "Find green copper ore in a cave", "Smelt a copper bar in the furnace",
    "Make a copper pickaxe at the workbench", "Go deeper into the caves for iron ore",
    "Build an anvil and make a hammer", "Forge a tool of iron"
  };
  return surv->goal < GOALS ? G[surv->goal] : nullptr;
}

// ---- pages of the Esc menu

void Game::journalPage() {
  Sv& s = *surv;
  if (mapOpen) return mapPage();
  tectonicsJournal();
  ui.cy += 10;
  if (!s.pages) {
    ui.words("No pages yet. The Hollow Survey left them at their camps, in their ruins and by the ways into the caves.");
    return;
  }
  ui.words((std::to_string(s.pages) + " of " + std::to_string((int)std::size(LORE)) + " pages found. The newest is on top.")
               .c_str());
  for (int i = std::min(s.pages, (int)std::size(LORE)) - 1; i >= 0; i--) {
    ui.heading(LORE[i].title);
    ui.words(LORE[i].text, UI::WHITE);
    ui.cy += 8;
  }
}
