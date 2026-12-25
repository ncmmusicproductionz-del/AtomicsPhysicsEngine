// The live engine bridge for the headless sandbox module (native/sandbox). Part of struct Game (game.h).
// The sandbox keeps inventory stacks and sparse bulk records in full double planet anchors (direction plus height over
// sea). This bridge targets with the GPU hit result (stateAt(0)), falls back to the PR 2 CPU raycast, and turns an edit
// record into the existing terrain brush and paint values (or a body spawn) so interact.comp k = 1 does the change and
// the existing wake and touched rules apply. No shader or physics solver is rewritten.

void Game::sandboxInit() {
  sandboxReady = true;
  sandboxChart = W.chart.id;
  sandboxLoad();
  static const char* paths[] = { "native/sandbox/recipes.txt", "sandbox/recipes.txt", "../sandbox/recipes.txt",
                                 "../../sandbox/recipes.txt" };
  std::string err;
  for (const char* p : paths) {
    if (sandboxRecipes.loadFromFile(p, &err)) return;
  }
  // Same recipes as native/sandbox/recipes.txt, for a start where the working folder has no recipe file.
  sandboxRecipes.loadFromText(
      "gravel_from_stone: 1 stone_shard -> 2 gravel\n"
      "sand_from_gravel: 2 gravel -> 3 sand\n"
      "dirt_mix: 1 sand + 1 gravel -> 2 dirt\n");
}

void Game::sandboxChartChanged() {
  // Records already keep full double planet anchors, so they stay valid. Drop the one-frame pending edit and note the
  // new chart; the next target and edit use the new chart through W.chart.
  sandboxChart = W.chart.id;
  sandboxQueue.clear();
  sandboxAimFix = false;
  sandboxHold = 0;
  sandboxTunnelDirty = true;
  sandboxTunnelOn = false;
  sandboxTunnelNode = 0;
  sandboxFeet = {};
  sandboxFeetX = sandboxFeetZ = 0;
}

void Game::sandboxLocal(const sandbox::PlanetAnchor& a, float out[3]) const {
  const planet::D3 n{ a.nx, a.ny, a.nz };
  double x = 0, z = 0;
  W.chart.at(n, x, z);
  out[0] = (float)x;
  out[1] = (float)(a.height - W.datum);
  out[2] = (float)z;
}

bool Game::sandboxTarget(const sandbox::AnalyticAdapter& world, sandbox::RayHit& out) const {
  out = sandbox::RayHit{};
  const planet::D3 up = W.chart.dir(eye.x, eye.z);
  const sandbox::PlanetAnchor origin{ up.x, up.y, up.z, eye.y + W.datum };

  // Prefer the GPU hit result from stateAt(0): local chart x, height over sea relative to the datum, z.
  const float* s = beach.stateAt(0);
  if (beach.live() && s[3] > 0.5f && std::isfinite(s[0]) && std::isfinite(s[1]) && std::isfinite(s[2])) {
    sandbox::PlanetAnchor a;
    const planet::D3 n = W.chart.dir(s[0], s[2]);
    a.nx = n.x;
    a.ny = n.y;
    a.nz = n.z;
    a.height = s[1] + W.datum;
    out.hit = true;
    out.anchor = a;
    const double r = world.radius() + a.height;
    out.point[0] = a.nx * r;
    out.point[1] = a.ny * r;
    out.point[2] = a.nz * r;
    out.normal[0] = a.nx;
    out.normal[1] = a.ny;
    out.normal[2] = a.nz;
    double ox = 0, oy = 0, oz = 0;
    world.planetPoint(origin, ox, oy, oz);
    const double dx = out.point[0] - ox, dy = out.point[1] - oy, dz = out.point[2] - oz;
    out.distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    for (int i = 0; i < 3; i++) out.adjacent[i] = out.point[i] + out.normal[i] * sandbox::AdjacentStep;
    return true;
  }

  // Fallback: the PR 2 CPU raycast against the analytic ground.
  planet::D3 cx, cz;
  W.chart.axes(up, cx, cz);
  const Vec3 f = fwd();
  const double dir[3] = { cx.x * f.x + up.x * f.y + cz.x * f.z, cx.y * f.x + up.y * f.y + cz.y * f.z,
                          cx.z * f.x + up.z * f.y + cz.z * f.z };
  out = sandbox::raycastGround(world, origin, dir, 32.0);
  return out.hit;
}

void Game::sandboxControl(float dt) {
  if (!sandboxReady) sandboxInit();
  const bool settling = sandboxHold > 0;
  if (sandboxHold > 0) --sandboxHold;
  if (menuOpen || editing || dive.on) {
    sandboxPrevL = in.left;
    sandboxPrevR = in.right;
    return;
  }
  if (in.hit[VK_F2]) {
    sandboxOn = !sandboxOn;
    clickHold = false;
    prevL = prevR = in.left = in.right = false;
    sandboxPrevL = false;
    sandboxPrevR = false;
    tell(sandboxOn ? "Sandbox on. LMB harvests, RMB places, F3 picks a slot, F4 crafts, F5 prospects." : "Sandbox off.", 4);
  }
  if (!sandboxOn) {
    sandboxPrevL = in.left;
    sandboxPrevR = in.right;
    return;
  }
  if (in.hit[VK_F3]) {
    sandboxInv.select((sandboxInv.selected() + 1) % sandbox::HotbarSlots);
    const sandbox::ItemStack& s = sandboxInv.selectedStack();
    char msg[96];
    snprintf(msg, sizeof msg, "Sandbox slot %d: %s x%u", sandboxInv.selected() + 1,
             sandbox::materialName(s.material), (unsigned)s.count);
    tell(msg, 2.5f);
  }
  if (in.hit[VK_F4]) {
    const sandbox::Recipe* active = sandboxRecipes.firstCraftable(sandboxInv);
    if (active != nullptr) {
      const sandbox::CraftResult c = sandboxRecipes.craft(active->id, sandboxInv);
      if (c.ok) {
        char msg[96];
        snprintf(msg, sizeof msg, "Crafted %s.", active->id.c_str());
        tell(msg, 2.5f);
      }
    } else {
      tell("No recipe has its materials in the inventory.", 2.5f);
    }
  }
  // F5 prospecting. Key check: VK_F5 is not used by any other beach input path (the only function keys in native/beach
  // are F2, F3 and F4 here, and F9 for film recording). F5 keeps the existing sandbox keys unchanged.
  if (in.hit[VK_F5]) {
    sandbox::AnalyticAdapter world(planet::body);
    const planet::D3 up = W.chart.dir(eye.x, eye.z);
    double dir[3] = { up.x, up.y, up.z };
    double depth = 0.0;
    sandbox::RayHit hit;
    if (sandboxTarget(world, hit)) {
      dir[0] = hit.anchor.nx;
      dir[1] = hit.anchor.ny;
      dir[2] = hit.anchor.nz;
      const sandbox::PlanetAnchor flat{ dir[0], dir[1], dir[2], 0.0 };
      const double surface = world.groundHeight(flat);
      if (std::isfinite(surface) && std::isfinite(hit.anchor.height)) {
        depth = surface - hit.anchor.height;
        if (depth < 0.0) depth = 0.0;
      }
    }
    const sandbox::D3 nDir = sandbox::normalized(sandbox::D3{ dir[0], dir[1], dir[2] });
    const double radius = std::clamp(sandboxProspectRadius, sandbox::MinNodeSearchRadius, sandbox::MaxNodeSearchRadius);
    sandbox::DensityResult density;
    sandbox::NodeReadings node;
    if (sandbox::prospectAt(world, nDir, depth, radius, density, node)) {
      sandboxProspectDensity = density;
      sandboxProspectNode = node;
      sandboxProspectDepth = depth;
      sandboxProspectRadius = radius;
      sandboxProspectValid = true;
      char msg[180];
      snprintf(msg, sizeof msg, "Prospect %.1f m deep, %.0f m radius: %s; %s", depth, radius,
               sandbox::densityText(density).c_str(), sandbox::nodeText(node).c_str());
      tell(msg, 3.0f);
    } else {
      tell("Sandbox: prospecting radius must be 6 to 12 m.", 2.5f);
    }
  }
  const bool pressL = in.left && !sandboxPrevL;
  const bool pressR = in.right && !sandboxPrevR;
  sandboxPrevL = in.left;
  sandboxPrevR = in.right;
  // Edits apply one per frame. A click waits until the queue is empty and the look point comes from a frame with no
  // held aim point, so the target and its height are current.
  const bool wait = settling || !sandboxQueue.empty();
  if (pressL && !wait) sandboxHarvest();
  if (pressR && !wait) {
    if (sandboxTunnelOn) sandboxTunnelSupport();
    else sandboxPlace();
  }
  in.left = in.right = false;  // sandbox clicks do not also pick up, throw or dig
  (void)dt;
}

bool Game::sandboxHarvest() {
  sandbox::AnalyticAdapter world(planet::body);
  // Level aim digs a horizontal drift (tunnel.inc); steep aim harvests the ground as before.
  {
    const Vec3 f = fwd();
    const planet::D3 up = W.chart.dir(eye.x, eye.z);
    planet::D3 cx, cz;
    W.chart.axes(up, cx, cz);
    const double dir[3] = { cx.x * f.x + up.x * f.y + cz.x * f.z, cx.y * f.x + up.y * f.y + cz.y * f.z,
                            cx.z * f.x + up.z * f.y + cz.z * f.z };
    const double vertical = dir[0] * up.x + dir[1] * up.y + dir[2] * up.z;
    if (std::fabs(vertical) <= sandbox::MaxTunnelAimSlope) {
      sandboxTunnelDig(f, in.key[VK_SHIFT] && sandboxTunnelOn);
      return true;
    }
  }
  sandbox::RayHit hit;
  if (!sandboxTarget(world, hit)) {
    tell("Sandbox: no ground in reach.", 2.5f);
    return false;
  }
  // Ground rock type comes from the geology strata at the hit point; removed ground records count in the depth, so a
  // dug hole reaches deeper strata.
  const sandbox::Material ground = sandbox::materialForRock(sandbox::groundRockAt(world, sandboxStore, hit.anchor));
  const double amount = 0.25;
  const sandbox::HarvestResult r = sandbox::harvestBulk(world, sandboxStore, hit, ground, amount);
  if (!r.ok) {
    tell("Sandbox: nothing to harvest here.", 2.5f);
    return false;
  }
  sandboxTunnelDirty = true;  // a pit near a tunnel mouth can change its portal cells
  sandboxPortalTouch = hit.anchor;
  sandboxPortalTouchValid = true;
  if (!r.drops.empty()) {
    uint32_t got = 0, left = 0;
    for (const sandbox::Drop& d : r.drops) {
      const uint32_t n = sandbox::itemCountForVolume(d.material, d.amount);
      const uint32_t rest = sandboxInv.add(d.material, n);
      got += n - rest;
      left += rest;
    }
    if (left > 0) tell("Sandbox: inventory full, some drops did not fit.", 2.5f);
    else {
      char msg[96];
      snprintf(msg, sizeof msg, r.loose ? "Cleared rubble: %s x%u." : "Harvested %s x%u.",
               sandbox::materialName(r.drops[0].material), (unsigned)got);
      tell(msg, 2.5f);
    }
  } else if (r.rubble > 0) {
    char msg[120];
    snprintf(msg, sizeof msg, "Dug stone. %u loose cobblestone shards fill the hole; grab them to dig deeper.",
             (unsigned)r.rubble);
    tell(msg, 3.0f);
  }
  // Send the change to the engine through the terrain brush path. A dug floor is removed one dig deeper. A grabbed
  // placed record or loose cobblestone shard removes only the pile that was added for that record, so the floor is not
  // dug again. A deep stone dig also queues one pile edit for each loose shard so the rubble shows in the terrain.
  const sandbox::Drop drop = r.drops.empty() ? sandbox::Drop{ ground, amount } : r.drops[0];
  sandbox::BulkEdit change;
  change.anchor = r.at;
  change.material = drop.material;
  change.amount = drop.amount;
  change.kind = sandbox::EditKind::Removed;
  change.loose = !r.fromGround && r.loose;
  float local[3] = {};
  sandboxLocal(change.anchor, local);
  sandbox::EngineEdit dug =
      sandbox::toEngineEdit(change, local, r.fromGround ? (float)sandbox::DigRadius : 0.0f);
  if (r.fromGround) {
    // Lower the ground from the live hit height to the floor depth kept in the record, so the visible hole floor and
    // the removed record stay at the same depth even when the dig is not at the exact hole center.
    sandbox::PlanetAnchor flat = r.at;
    flat.height = 0.0;
    const double surface = world.groundHeight(flat);
    const double floorDepth = sandbox::dugDepthAt(world, sandboxStore, r.at, sandbox::DigRadius);
    dug.amount = sandbox::digAmountForFloor(hit.anchor.height, surface, floorDepth, sandbox::DigRadius, amount);
  }
  if (dug.useBrush) sandboxQueue.push_back(dug);
  for (const sandbox::BulkEdit& shard : r.rubbleEdits) {
    float at[3] = {};
    sandboxLocal(shard.anchor, at);
    const sandbox::EngineEdit pile = sandbox::toEngineEdit(shard, at);
    if (pile.useBrush) sandboxQueue.push_back(pile);
  }
  return true;
}

bool Game::sandboxPlace() {
  const sandbox::ItemStack& sel = sandboxInv.selectedStack();
  if (sel.empty()) {
    tell("Sandbox: the selected slot is empty.", 2.5f);
    return false;
  }
  sandbox::AnalyticAdapter world(planet::body);
  sandbox::RayHit hit;
  if (!sandboxTarget(world, hit)) {
    tell("Sandbox: no ground in reach.", 2.5f);
    return false;
  }
  sandbox::PlayerCapsule player;
  const planet::D3 up = W.chart.dir(eye.x, eye.z);
  player.feet = sandbox::PlanetAnchor{ up.x, up.y, up.z, eye.y + W.datum - 1.6 };
  player.radius = 0.35;
  player.height = 1.8;
  const sandbox::Material material = sel.material;
  // One carried item places only its own volume, so a thrown cobblestone shard puts back the 0.0625 m3 it was grabbed
  // with and does not grow the rubble pile.
  const double amount = sandbox::itemVolume(material);
  const sandbox::PlaceResult r = sandbox::placeBulk(world, sandboxStore, hit, material, amount, player);
  if (!r.ok) {
    const char* why = r.error == sandbox::PlaceError::PlayerOverlap ? "too close to you"
                     : r.error == sandbox::PlaceError::Occupied   ? "that place is already edited"
                     : r.error == sandbox::PlaceError::NotBulkMaterial ? "this material is not bulk"
                     : r.error == sandbox::PlaceError::BadAmount  ? "bad amount"
                                                                  : "no target";
    char msg[120];
    snprintf(msg, sizeof msg, "Sandbox: cannot place: %s.", why);
    tell(msg, 2.5f);
    return false;
  }
  if (!sandboxInv.remove(material, 1)) {
    sandboxStore.removeBulk(r.edit.id);
    sandboxPortalTouch = r.edit.anchor;
    sandboxPortalTouchValid = true;
    tell("Sandbox: the selected stack is empty.", 2.5f);
    return false;
  }
  float local[3] = {};
  sandboxLocal(r.edit.anchor, local);
  const sandbox::EngineEdit edit = sandbox::toEngineEdit(r.edit, local);
  if (edit.useBrush) sandboxQueue.push_back(edit);
  sandboxTunnelDirty = true;
  sandboxPortalTouch = r.edit.anchor;
  sandboxPortalTouchValid = true;
  char msg[96];
  snprintf(msg, sizeof msg, "Placed %s.", sandbox::materialName(material));
  tell(msg, 2.5f);
  return true;
}

void Game::sandboxBrushDig(float radius, float rate, float step) {
  sandbox::AnalyticAdapter world(planet::body);
  sandbox::RayHit hit;
  if (!sandboxTarget(world, hit)) return;
  if (!std::isfinite(radius) || !(radius > 0.0f)) radius = (float)sandbox::DigRadius;
  // A dig brush lowers the ground at its centre by rate * step metres this frame (interact.comp, mode 1).
  const double lowering = (double)rate * (double)step;
  if (!std::isfinite(lowering) || !(lowering > 0.0)) return;
  const sandbox::Material material = sandbox::materialForRock(sandbox::groundRockAt(world, sandboxStore, hit.anchor));
  sandbox::brushDig(world, sandboxStore, hit, radius, lowering, material);
  sandboxTunnelDirty = true;
  sandboxPortalTouch = hit.anchor;
  sandboxPortalTouchValid = true;
}

// Lightweight sandbox HUD strip over the picture: the nine-slot hotbar with item name, count and volume in cubic
// metres, the active recipe (first craftable recipe, the one F4 makes), and the latest F5 prospecting result (regional
// ore probabilities and node readings). Drawn with the existing UI quads; no extra shader or buffer.
void Game::sandboxHudWords(int W, int H) {
  if (!sandboxReady || !sandboxOn || surv || editing) return;
  const float margin = 8.0f, gap = 4.0f;
  const float slotW = (W - 2.0f * margin - gap * (float)(sandbox::HotbarSlots - 1)) / (float)sandbox::HotbarSlots;
  if (slotW < 24.0f) return;  // window too narrow for the strip
  const float rowH = ui.lineH + 3.0f, slotH = rowH * 2.0f + 8.0f;
  float lift = 8.0f;
  if (hint > 0 && !hasStick()) lift += ui.lineH + 12.0f;  // stay above the bottom key hint
  if (crouching()) lift = std::max(lift, 2.0f * ui.lineH + 28.0f);
  const float hotY = H - lift - slotH;

  char l0[128], l1[160], l2[192];
  const sandbox::Recipe* active = sandboxRecipes.firstCraftable(sandboxInv);
  snprintf(l0, sizeof l0, "Recipe: %s%s", active != nullptr ? active->id.c_str() : "none",
           active != nullptr ? " (F4 craft)" : "");
  if (sandboxProspectValid) {
    const std::string region = sandbox::densityText(sandboxProspectDensity);
    const std::string node = sandbox::nodeText(sandboxProspectNode);
    snprintf(l1, sizeof l1, "Regional: %s", region.c_str());
    snprintf(l2, sizeof l2, "Node %.1f m deep, %.0f m radius: %s", sandboxProspectDepth, sandboxProspectRadius,
             node.c_str());
  } else {
    snprintf(l1, sizeof l1, "Regional: F5 to prospect");
    snprintf(l2, sizeof l2, "Node: F5 to prospect");
  }
  const float sumH = 3.0f * ui.lineH + 12.0f;
  const float sumY = hotY - gap - sumH;
  if (sumY > 2.0f) {
    ui.chip(margin, sumY, W - 2.0f * margin, sumH, 0.5f);
    const float tx = margin + 8.0f;
    ui.text(tx, sumY + 5.0f, l0, UI::WHITE);
    ui.text(tx, sumY + 5.0f + (ui.lineH + 2.0f), l1, UI::SOFT);
    ui.text(tx, sumY + 5.0f + 2.0f * (ui.lineH + 2.0f), l2, UI::SOFT);
  }

  for (int i = 0; i < sandbox::HotbarSlots; i++) {
    const float x = margin + (float)i * (slotW + gap);
    const bool sel = i == sandboxInv.selected();
    ui.chip(x, hotY, slotW, slotH, sel ? 0.82f : 0.5f);
    if (sel) ui.rect(x, hotY + slotH - 2.0f, slotW, 2.0f, UI::ACCENT);
    const sandbox::ItemStack& s = sandboxInv.stack(i);
    char head[48], foot[48];
    if (s.empty()) snprintf(head, sizeof head, "%d -", i + 1);
    else snprintf(head, sizeof head, "%d %s", i + 1, sandbox::materialName(s.material));
    foot[0] = 0;
    if (!s.empty()) snprintf(foot, sizeof foot, "x%u %.2f m3", (unsigned)s.count, s.volume());
    const float hw = (float)ui.textW(head);
    ui.text(x + std::max(3.0f, (slotW - hw) * 0.5f), hotY + 4.0f, head, sel ? UI::ACCENT : UI::WHITE);
    if (foot[0]) {
      const float fw = (float)ui.textW(foot);
      ui.text(x + std::max(3.0f, (slotW - fw) * 0.5f), hotY + 4.0f + rowH, foot, UI::SOFT);
    }
  }
}

void Game::sandboxFrame(Globals& g, float dt) {
  sandboxTunnelFrame(g, dt);
  sandboxAimFix = false;
  sandbox::EngineEdit e;
  if (!sandboxQueue.empty()) {
    e = sandboxQueue.front();
    sandboxQueue.erase(sandboxQueue.begin());
  }
  if (!e.useBrush && !e.spawn) {
    // The engine's own dig brush (editor Dig, shovel bite) also leaves a removed ground record at the new floor and an
    // excavation record. Hold sandbox clicks until stateAt(0) shows the brush-dug ground.
    if (g.brush[0] > 0.5f && g.brush[0] < 1.5f && g.brush[3] > 0.0f) {
      sandboxBrushDig(g.brush[1], g.brush[2], g.brush[3]);
      sandboxHold = 3;
    }
    return;
  }
  if (e.useBrush) {
    const float step = std::clamp(dt, 0.001f, 0.05f);
    const float area = std::max(1e-4f, 3.14159265f * e.radius * e.radius);
    g.brush[0] = (float)e.brushMode;
    g.brush[1] = e.radius;
    g.brush[2] = e.amount / (step * area);  // metres a second: total ~ amount over this frame
    g.brush[3] = step;
    for (int i = 0; i < 4; i++) g.paint[i] = e.paint[i];
    // Hold the brush at the edit's own anchor this frame. After the first edit of a dig the look ray would land on
    // the changed ground, so the queued rubble piles would miss the hole.
    if (!editing && !pulling) {
      sandboxAimFix = true;
      sandboxAimAt[0] = e.at[0];
      sandboxAimAt[1] = e.at[1];
      sandboxAimAt[2] = e.at[2];
      sandboxHold = 3;  // wait until stateAt(0) comes from a frame with no held aim point
    }
  }
  if (e.spawn) {
    for (int i = 0; i < 3; i++) g.spawn[i] = e.at[i];
    g.spawn[3] = (float)e.bodyType;
    for (int i = 0; i < 3; i++) g.spawnV[i] = e.vel[i];
    g.spawnV[3] = e.bodySize;
    nextSlot();
    g.ctl[1] = (float)slot;
  }
}
