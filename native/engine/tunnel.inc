// The live engine bridge for sandbox tunnels (native/sandbox/tunnel.h, tunnel_mesh.h, sandbox_file.h). Part of struct
// Game (game.h). It keeps the sandbox store and inventory loaded from saves/sandbox_1.bin at startup and saved on exit,
// rebuilds the chart mesh and portal mask only when a tunnel node changes (never per frame), uploads them to the GPU
// through staging buffers, drives the local player light, routes level-aim digs to mineTunnel, and hands the player
// over to tunnel collision inside moving.inc.

namespace {

std::string narrowUtf8(const std::wstring& w) { return platform::narrow(w); }

// Nearest tunnel node to a point (surface distance plus height difference). Returns a copy because store lookups
// return into temporaries.
bool nearestTunnelNodeTo(const sandbox::EditStore& store, const sandbox::AnalyticAdapter& world,
                         const sandbox::PlanetAnchor& at, sandbox::ExcavationRecord& out) {
  sandbox::PlanetAnchor flat = at;
  flat.height = 0.0;
  bool found = false;
  double best = 1e300;
  const std::vector<sandbox::ExcavationRecord> nodes = store.tunnelNodes(world);
  for (const sandbox::ExcavationRecord& n : nodes) {
    if (!(n.radius > 0.0) || !std::isfinite(n.height)) continue;
    const double across = world.distanceMeters(flat, sandbox::PlanetAnchor{ n.nx, n.ny, n.nz, 0.0 });
    const double dh = at.height - n.height;
    const double d = std::sqrt(across * across + dh * dh);
    if (d < best) {
      best = d;
      found = true;
      out = n;
    }
  }
  return found;
}

}  // namespace

std::string Game::sandboxTunnelPath() const {
  if (testing) return std::string();
  if (planet::worldSeed != 0) {
    // catalog worlds use the exact lowercase hex seed; legacy worlds keep the old file name
    const std::string dir = narrowUtf8(docs + L"\\..\\saves");
    return sandbox::universe::savePath(dir, planet::worldSeed);
  }
  return narrowUtf8(docs + L"\\..\\saves\\sandbox_1.bin");
}

void Game::sandboxLoad() {
  if (sandboxTunnelLoaded) return;
  sandboxTunnelLoaded = true;
  sandboxTunnelDirty = true;
  sandboxTunnelOn = false;
  const std::string path = sandboxTunnelPath();
  if (path.empty()) return;
  FILE* f = fopen(path.c_str(), "rb");
  if (f == nullptr) return;  // no sandbox save yet: start with an empty inventory and store
  fclose(f);
  sandbox::AnalyticAdapter world(planet::body);
  // Load all sandbox records (inventory, bulk and shard piles, static logs, shafts, tunnels, beams). A missing,
  // truncated, corrupt or newer-version file is ignored safely and leaves the empty state in place.
  sandbox::loadSandboxFile(path, world, sandboxStore, sandboxInv, nullptr, nullptr);
}

void Game::sandboxSave() const {
  // Lazy delta save: an untouched world stays at zero bytes on disk.
  if (sandboxStore.revision() == 0) return;
  const std::string path = sandboxTunnelPath();
  if (path.empty()) return;
  sandbox::AnalyticAdapter world(planet::body);
  sandbox::saveSandboxFile(path, world, sandboxStore, sandboxInv, nullptr);
}

void Game::sandboxTunnelChanged() {
  sandboxTunnelDirty = true;
  sandboxPortalTouchValid = false;
  sandboxSave();
}

void Game::sandboxTunnelUploadMesh() {
  if (beach.TUNstage.map == nullptr || beach.TUNNEL_VERTS == 0) {
    beach.tunnelVerts = 0;
    return;
  }
  const std::size_t cap = (std::size_t)Beach::TUNNEL_VERTS;
  const std::size_t n = std::min(sandboxTunnelMesh.vertices.size(), cap);
  float* o = (float*)beach.TUNstage.map;
  for (std::size_t i = 0; i < n; i++) {
    const sandbox::TunnelMeshVertex& v = sandboxTunnelMesh.vertices[i];
    float* d = o + i * 12;  // three vec4: place (x, height - datum, z), inward normal, colour
    d[0] = (float)v.x;
    d[1] = (float)(v.y - W.datum);
    d[2] = (float)v.z;
    d[3] = 1.0f;
    d[4] = v.nx;
    d[5] = v.ny;
    d[6] = v.nz;
    d[7] = 1.0f;
    d[8] = v.r;
    d[9] = v.g;
    d[10] = v.b;
    d[11] = 1.0f;
  }
  beach.tunnelVerts = (uint32_t)n;
  beach.tunnelRevision++;
}

void Game::sandboxTunnelUploadPortal() {
  if (beach.PORTALstage.map == nullptr) {
    sandboxPortalWords = 0;
    return;
  }
  const int N = beach.N, Wd = beach.W;
  const uint32_t words = (uint32_t)((((uint64_t)N * (uint64_t)Wd) + 31) / 32);
  if (words == 0) return;
  uint32_t* o = (uint32_t*)beach.PORTALstage.map;
  memset(o, 0, (std::size_t)words * 4);
  for (const sandbox::PortalCell& c : sandboxPortals.cells()) {
    if (c.chart != W.chart.id) continue;
    const int64_t mx = ((c.x % N) + N) % N;
    const int64_t mz = ((c.z % Wd) + Wd) % Wd;
    const uint64_t bit = (uint64_t)mx + (uint64_t)N * (uint64_t)mz;
    if ((bit >> 5) < words) o[bit >> 5] |= 1u << (bit & 31);
  }
  // road tunnels reuse the same portal mask: stamp only the cells at their mouths so the hillside stays intact overhead
  const road::RoadNetwork& roadNet = road::network();
  if (roadNet.body == planet::body && roadNet.chart.id == W.chart.id) {
    std::vector<std::pair<int64_t, int64_t>> roadCells;
    if (roadNet.tunnelMouthCells(sandbox::PortalCellSize, roadCells)) {
      for (const auto& c : roadCells) {
        const int64_t mx = ((c.first % N) + N) % N;
        const int64_t mz = ((c.second % Wd) + Wd) % Wd;
        const uint64_t bit = (uint64_t)mx + (uint64_t)N * (uint64_t)mz;
        if ((bit >> 5) < words) o[bit >> 5] |= 1u << (bit & 31);
      }
    }
  }
  sandboxPortalWords = words;
  beach.tunnelRevision++;
}

void Game::sandboxTunnelFrame(Globals& g, float dt) {
  (void)dt;
  if (!sandboxReady || planet::wild) {
    g.tunnelLamp[0] = g.tunnelLamp[1] = g.tunnelLamp[2] = g.tunnelLamp[3] = 0.0f;
    beach.tunnelVerts = 0;
    beach.tunnelDrawCount = 0;
    if (planet::wild && sandboxPortalWin[0] != ~0ull) {
      // survival has no sandbox tunnels: clear the portal mask so the heightfield stays whole
      if (beach.PORTALstage.map != nullptr) {
        const uint32_t words = (uint32_t)((((uint64_t)beach.N * (uint64_t)beach.W) + 31) / 32);
        memset(beach.PORTALstage.map, 0, (std::size_t)words * 4);
        sandboxPortalWords = words;
        beach.tunnelRevision++;
      }
      sandboxPortalWin[0] = ~0ull;
      sandboxTunnelDirty = true;
    }
    return;
  }
  sandbox::AnalyticAdapter world(planet::body);
  // The store revision tells whether any record changed. No chart scan and no mesh rebuild happen on frames where it
  // did not change. When it did, updateTunnelMesh rebuilds only the tunnel groups whose node revisions changed.
  const uint32_t storeRev = sandboxStore.revision();
  const bool chartChanged = sandboxTunnelMesh.chart != W.chart.id;
  const uint64_t winKey = (uint64_t)(uint32_t)beach.pg.win[0] | ((uint64_t)(uint32_t)beach.pg.win[1] << 32);
  if (sandboxTunnelDirty || storeRev != sandboxTunnelStoreRev || chartChanged) {
    const uint64_t oldSig = sandboxTunnelMesh.signature;
    sandboxTunnelStoreRev = storeRev;
    sandbox::updateTunnelMesh(world, sandboxStore, W.chart.id, sandboxTunnelMesh);
    sandboxTunnelDirty = false;
    sandboxHasTunnels = sandboxTunnelMesh.nodes > 0;
    // Only changed groups are rebuilt above; upload the combined list only when it changed.
    if (chartChanged || sandboxTunnelMesh.signature != oldSig || sandboxTunnelMesh.rebuiltGroups > 0) sandboxTunnelUploadMesh();
    // Portal cells: recompute only the tunnel nodes added, changed or removed since the last refresh. Cells of all
    // other tunnel nodes stay in the mask; there is no full portal mask rebuild over all nodes.
    bool portalChanged = false;
    std::vector<uint64_t> refreshed;
    auto refreshPortalNode = [&](uint64_t id) {
      for (uint64_t done : refreshed) {
        if (done == id) return;
      }
      refreshed.push_back(id);
      sandbox::updatePortalCellsForNode(world, sandboxStore, id, sandboxPortals);
      portalChanged = true;
    };
    const std::vector<sandbox::ExcavationRecord> nodes = sandboxStore.tunnelNodes(world);
    std::vector<uint64_t> nowIds;
    std::vector<uint32_t> nowRevs;
    nowIds.reserve(nodes.size());
    nowRevs.reserve(nodes.size());
    for (const sandbox::ExcavationRecord& n : nodes) {
      nowIds.push_back(n.id);
      nowRevs.push_back(n.revision);
    }
    for (std::size_t i = 0; i < sandboxPortalNodeIds.size(); i++) {
      bool still = false;
      for (uint64_t id : nowIds) {
        if (id == sandboxPortalNodeIds[i]) {
          still = true;
          break;
        }
      }
      if (!still) refreshPortalNode(sandboxPortalNodeIds[i]);  // removed node: release only its portal cells
    }
    for (std::size_t i = 0; i < nowIds.size(); i++) {
      uint32_t oldRev = 0;
      bool seen = false;
      for (std::size_t j = 0; j < sandboxPortalNodeIds.size(); j++) {
        if (sandboxPortalNodeIds[j] == nowIds[i]) {
          oldRev = sandboxPortalNodeRevs[j];
          seen = true;
          break;
        }
      }
      if (!seen || oldRev != nowRevs[i]) refreshPortalNode(nowIds[i]);
    }
    sandboxPortalNodeIds.swap(nowIds);
    sandboxPortalNodeRevs.swap(nowRevs);
    // A ground edit near a tunnel mouth can change that mouth's portal cells: refresh only nodes near the edit.
    if (sandboxPortalTouchValid) {
      sandbox::PlanetAnchor touchFlat = sandboxPortalTouch;
      touchFlat.height = 0.0;
      for (const sandbox::ExcavationRecord& n : nodes) {
        const double across = world.distanceMeters(touchFlat, sandbox::PlanetAnchor{ n.nx, n.ny, n.nz, 0.0 });
        if (across <= n.radius + 1.0) refreshPortalNode(n.id);
      }
      sandboxPortalTouchValid = false;
    }
    if (portalChanged || sandboxPortalWin[0] != winKey || sandboxPortalWin[1] != W.chart.id) {
      sandboxTunnelUploadPortal();
      sandboxPortalWin[0] = winKey;
      sandboxPortalWin[1] = W.chart.id;
    }
  } else if (winKey != sandboxPortalWin[0] || W.chart.id != sandboxPortalWin[1]) {
    // the window moved: cells that came into the window need their portal bits
    sandboxTunnelUploadPortal();
    sandboxPortalWin[0] = winKey;
    sandboxPortalWin[1] = W.chart.id;
  }
  // Skip the tunnel draw when no tunnel node is within about 80 m of the camera (TunnelDrawRange). This check runs
  // every frame on node centres only, so walking far from the tunnels costs one small loop and no rebuild.
  const bool drawNear = sandboxTunnelMesh.nodes > 0 &&
                        sandbox::tunnelMeshNear(sandboxTunnelMesh, (double)eye.x, (double)(eye.y + W.datum), (double)eye.z,
                                                sandbox::TunnelDrawRange);
  beach.tunnelDrawCount = (drawNear && beach.tunnelVerts > 0) ? beach.tunnelVerts : 0;
  // One local player light at the eye: full strength inside a tunnel, faint near a mouth.
  g.tunnelLamp[0] = eye.x;
  g.tunnelLamp[1] = eye.y;
  g.tunnelLamp[2] = eye.z;
  g.tunnelLamp[3] = sandboxTunnelOn ? 1.0f : 0.25f;
}

bool Game::sandboxTunnelDig(const Vec3& aimDir, bool widen) {
  sandbox::AnalyticAdapter world(planet::body);
  const planet::D3 up = W.chart.dir(eye.x, eye.z);
  planet::D3 cx, cz;
  W.chart.axes(up, cx, cz);
  const double dir[3] = { cx.x * aimDir.x + up.x * aimDir.y + cz.x * aimDir.z,
                          cx.y * aimDir.x + up.y * aimDir.y + cz.y * aimDir.z,
                          cx.z * aimDir.x + up.z * aimDir.y + cz.z * aimDir.z };
  const double vertical = dir[0] * up.x + dir[1] * up.y + dir[2] * up.z;
  if (std::fabs(vertical) > sandbox::MaxTunnelAimSlope) return false;  // too steep: that is a vertical dig
  const sandbox::PlanetAnchor eyeA{ up.x, up.y, up.z, eye.y + W.datum };
  sandbox::ExcavationRecord node;
  sandbox::TunnelDigResult r;
  bool inside = sandboxTunnelOn;
  if (!inside && sandboxHasTunnels) inside = sandbox::tunnelAt(world, sandboxStore, eyeA, 0.2).inside;
  if (inside) {
    if (!nearestTunnelNodeTo(sandboxStore, world, eyeA, node)) {
      tell("Sandbox: no tunnel node here.", 2.5f);
      return true;
    }
    if (widen) {
      r = sandbox::widenTunnelNode(world, sandboxStore, node.id);
    } else {
      // Advance the drift in front of the player: pass the exact anchor of the front node as the face.
      const double hx = dir[0] - up.x * vertical, hy = dir[1] - up.y * vertical, hz = dir[2] - up.z * vertical;
      const double hl = std::sqrt(hx * hx + hy * hy + hz * hz);
      const double R = world.radius();
      if (R > 1.0 && hl > 1e-12) {
        double pd[3] = { up.x + hx / hl * (1.2 / R), up.y + hy / hl * (1.2 / R), up.z + hz / hl * (1.2 / R) };
        const double pl = std::sqrt(pd[0] * pd[0] + pd[1] * pd[1] + pd[2] * pd[2]);
        if (pl > 1e-12) {
          const sandbox::PlanetAnchor probe{ pd[0] / pl, pd[1] / pl, pd[2] / pl, node.height };
          sandbox::ExcavationRecord front;
          if (nearestTunnelNodeTo(sandboxStore, world, probe, front)) node = front;
        }
      }
      const sandbox::PlanetAnchor face{ node.nx, node.ny, node.nz, node.height };
      r = sandbox::mineTunnel(world, sandboxStore, face, dir);
    }
  } else {
    sandbox::RayHit hit;
    if (!sandboxTarget(world, hit)) {
      tell("Sandbox: no ground in reach.", 2.5f);
      return true;
    }
    r = sandbox::mineTunnel(world, sandboxStore, hit.anchor, dir);
  }
  if (!r.ok) {
    tell(widen ? "Sandbox: this tunnel node cannot be widened further." : "Sandbox: cannot dig a tunnel here.", 2.5f);
    return true;
  }
  if (r.caveIn) {
    char msg[120];
    snprintf(msg, sizeof msg, "Cave-in! The roof gave way: %u loose stone shards on the floor (radius %.2f m).",
             (unsigned)r.rubble, r.radius);
    tell(msg, 3.5f);
  } else if (!r.drops.empty()) {
    uint32_t got = 0, left = 0;
    for (const sandbox::Drop& d : r.drops) {
      const uint32_t n = sandbox::itemCountForVolume(d.material, d.amount);
      const uint32_t rest = sandboxInv.add(d.material, n);
      got += n - rest;
      left += rest;
    }
    char msg[120];
    snprintf(msg, sizeof msg, r.widened ? "Widened tunnel to radius %.2f m: %s x%u." : "Dug drift (radius %.2f m): %s x%u.",
             r.radius, sandbox::materialName(r.drops[0].material), (unsigned)got);
    tell(msg, 2.5f);
    if (left > 0) tell("Sandbox: inventory full, some drops did not fit.", 2.5f);
  } else if (r.rubble > 0) {
    char msg[120];
    snprintf(msg, sizeof msg, r.widened ? "Widened tunnel to radius %.2f m: %u loose shards on the floor." : "Dug drift (radius %.2f m): %u loose shards on the floor.",
             r.radius, (unsigned)r.rubble);
    tell(msg, 3.0f);
  } else {
    char msg[96];
    snprintf(msg, sizeof msg, r.widened ? "Widened tunnel to radius %.2f m." : "Dug drift (radius %.2f m).", r.radius);
    tell(msg, 2.5f);
  }
  sandboxTunnelChanged();
  return true;
}

bool Game::sandboxTunnelSupport() {
  sandbox::AnalyticAdapter world(planet::body);
  const planet::D3 up = W.chart.dir(eye.x, eye.z);
  const sandbox::PlanetAnchor eyeA{ up.x, up.y, up.z, eye.y + W.datum };
  sandbox::ExcavationRecord node;
  if (!nearestTunnelNodeTo(sandboxStore, world, eyeA, node)) {
    tell("Sandbox: no tunnel here for a support beam.", 2.5f);
    return false;
  }
  const sandbox::ItemStack& sel = sandboxInv.selectedStack();
  if (sel.empty() || sel.material != sandbox::Material::Wood) {
    tell("Sandbox: select wood (logs) in the hotbar to set a support beam.", 2.5f);
    return false;
  }
  sandbox::SupportBeam beam;
  beam.a = sandbox::PlanetAnchor{ node.nx, node.ny, node.nz, node.height - node.radius };
  beam.b = sandbox::PlanetAnchor{ node.nx, node.ny, node.nz, node.height + node.radius + node.collapse };
  beam.radius = 0.08;
  if (sandboxStore.findSupportBeamNear(world, sandbox::PlanetAnchor{ node.nx, node.ny, node.nz, node.height }) != nullptr) {
    tell("Sandbox: this tunnel node already has a support beam.", 2.5f);
    return false;
  }
  if (!sandboxStore.addSupportBeam(world, beam)) {
    tell("Sandbox: cannot place a support beam here.", 2.5f);
    return false;
  }
  sandboxInv.remove(sandbox::Material::Wood, 1);
  tell("Set a support beam. Wide tunnel nodes held near a beam do not cave in.", 2.5f);
  sandboxTunnelChanged();
  return true;
}

bool Game::sandboxTunnelMove(float dt, bool low) {
  if (!sandboxReady || planet::wild) return false;
  if (!sandboxHasTunnels && !sandboxTunnelOn) return false;
  sandbox::AnalyticAdapter world(planet::body);
  const double capEye = 1.6;                          // capsule height
  const double eyeOffset = low ? 0.6 : 1.6;           // eye above the feet
  const planet::D3 up = W.chart.dir(eye.x, eye.z);
  const sandbox::PlanetAnchor cur{ up.x, up.y, up.z, eye.y + W.datum - eyeOffset };
  sandbox::TunnelPlayerState player;
  player.eyeHeight = capEye;
  player.radius = 0.35;
  double wishX = 0, wishZ = 0, fall = 0;
  if (sandboxTunnelOn) {
    player.feet = sandboxFeet;
    wishX = eye.x - sandboxFeetX;
    wishZ = eye.z - sandboxFeetZ;
    if (fly)
      fall = (eye.y + W.datum - eyeOffset) - sandboxFeet.height;
    else {
      jump -= grav() * dt;
      fall = jump * dt;
    }
  } else {
    player.feet = cur;
    if (!fly) {
      jump -= grav() * dt;
      fall = jump * dt;
    }
  }
  const sandbox::TunnelPlayerStep step =
      sandbox::stepTunnel(world, sandboxStore, sandboxPortals, player, wishX, wishZ, fall);
  if (!step.insideTunnel) {
    sandboxTunnelOn = false;
    sandboxTunnelNode = 0;
    jump = 0;
    airborne = false;
    return false;
  }
  sandboxTunnelOn = true;
  sandboxTunnelNode = step.nodeId;
  sandboxFeet = step.feet;
  const sandbox::LocalPoint fl = world.toLocal(step.feet);
  if (fl.chartId == W.chart.id) {
    sandboxFeetX = fl.x;
    sandboxFeetZ = fl.z;
    eye.x = (float)fl.x;
    eye.z = (float)fl.z;
  }
  eye.y = (float)(step.feet.height - W.datum + eyeOffset);
  if (step.onFloor) jump = 0;
  if (step.hitRoof && jump > 0) jump = 0;
  airborne = false;
  vel = { 0, 0, 0 };
  return true;
}
