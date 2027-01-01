// The order of passes in a frame. record() is the table of contents; the stages follow in the order it calls them.
// The rules for new passes are in docs/DIRECTION.md, "Frame rate: two queues and less work per frame".
#pragma once
#include "engine.h"

inline void Beach::record(VkCommandBuffer v, Globals g, double dt) {
  builder->take();
  if (packBuilder) packBuilder->take();
  Now now{ g, dt, slot() };
  names.clear();
  bringWindow(now);
  bringTrees(now);
  handOver(now);

  // ---- the simulation
  viewing = false;
  const VkCommandBuffer c = vk->sim();
  vk->stamp(c);
  vk::barrier(c);
  loadOnce(c);
  if (tunnelRevision != tunnelCopied) {
    vk::copy(c, TUNstage, TUN);
    vk::copy(c, PORTALstage, PORTAL);
    vk::barrier(c, { vk::TRANSFER, vk::COPY_WRITE }, { vk::ALL_STAGES, vk::SHADER_READ });
    tunnelCopied = tunnelRevision;
  }
  if (roadRevision != roadCopied) {
    vk::copy(c, ROADVstage, ROADV);
    vk::copy(c, ROADGstage, ROADG);
    vk::barrier(c, { vk::TRANSFER, vk::COPY_WRITE }, { vk::ALL_STAGES, vk::SHADER_READ });
    roadCopied = roadRevision;
  }
  if (now.newWood) copyWood(c, now, WOOD);
  moveWindow(c, now);
  watchSky(c, now);
  if (live() && fresh) fillWindow(c, now);
  makeSky(c, now);
  if (live() && !inCave) {
    liveFrames++;
    useHands(c, now);
    burn(c, now);
    workGround(c, now);
    runSteps(c, now);
    layOut(c, now);
    shadeGround(c, now);
  } else {
    simTime += std::min(dt, 0.05);
    stepsLast = 0;
    for (int i = 0; i < 3 && !profile; i++) vk->stamp(c);  // those of the stages left out
  }
  copyForDrawing(c, now);

  // ---- the drawing: on the graphics queue, after this frame's simulation and beside the next one's. Its own globals point at
  // the copies
  viewing = true;
  prepareDrawing(v, now);
  if (packed) {
    drawPacked(v, now);
    vkCmdEndRendering(v);
    vk->stamp(v);
    finish(v, now);
    return;
  }
  vk->beginDraw(v);
  if (inside.on) drawInside(v);
  else if (inCave) drawCave(v);
  else drawWorld(v, now);
  vkCmdEndRendering(v);
  vk->stamp(v);
  finish(v, now);
}

// ---- on the processor

// ground the window leaves is taken out of it, ground that was kept from an earlier visit is laid ready
inline void Beach::bringWindow(Now& now) {
  collect(now.slot);
  if (live() && fresh) pg.win[3] = turned ? 2 : 1;
  now.moved = live() && pg.old[2] == 1 && (pg.old[0] != pg.win[0] || pg.old[1] != pg.win[1]) && !pg.win[3];
  if (now.moved) forget(pg.old, pg.win);
  now.back = putBack(now.moved);
}

inline uint32_t Beach::putBack(bool moved) {
  uint32_t* o = (uint32_t*)INP[slot()].map;
  uint32_t back = 0;
  if (moved || (live() && pg.win[3]))
    for (int z = 0; z < W / 8; z++)
      for (int x = 0; x < N / 8; x++) {
        const int tx = pg.win[0] / 8 + x, tz = pg.win[1] / 8 + z;
        if (moved && inWindow(pg.old, tx, tz)) continue;
        auto it = world->kept.find({ world->chart.id, tx, tz });
        if (it == world->kept.end()) continue;
        uint32_t* r = o + 4 + back++ * 130;
        r[0] = (uint32_t)tx;
        r[1] = (uint32_t)tz;
        memcpy(r + 2, it->second.data(), 512);
      }
  o[0] = back;
  restored += back;
  return back;
}

// the table of trees round you, and which rows of their shadow are worked out in this frame
inline void Beach::bringTrees(Now& now) {
  Globals& g = now.g;
  pg.shNext[3] = 0;
  pg.propN[0] = pg.propN[1] = pg.propN[2] = 0;
  // rocks in the sky (Game::rockNumbers) use the same places as what is built, unless you are where something is built
  auto rocksToo = [&] {
    pg.propN[3] = pg.propN[2] ? 0 : rockN;
    if (pg.propN[3]) std::memcpy(pg.floors, rockList, 44 * 16);
    std::memcpy(pg.floors[44], rockList[44], 4 * 16);
  };
  if (!treesNear()) return rocksToo();
  planet::Wood& wd = world->wood;
  const planet::D3 n = world->chart.dir(g.cam.x, g.cam.z);
  wd.to(treesTo);
  g.opt[4][3] = (float)wd.SIDE;
  wd.update(n, wd.SIDE > 256 ? 900 : 500);
  if (!planet::body) {
    wd.near12(world->chart, n, pg.props, pg.propN[0]);
    float are = 0;  // others than the frame before: their shadows are not there yet
    for (int i = 0; i < pg.propN[0]; i++) are += pg.props[i][3];
    if (std::fabs(are - propsWere) > 1e-3f) shadeOld = true;
    propsWere = are;
  }
  if (planet::wild && !planet::body) {  // (there are no props there, their last places are free for the bare circles)
    pg.propN[1] = bareN;
    std::memcpy(pg.props[8], bare, sizeof bare);
    pg.propN[2] = floorN;
    std::memcpy(pg.floors, floors, sizeof floors);
  } else if (!planet::body && floorN) {  // an old homestead on the large planet
    pg.propN[2] = floorN;
    std::memcpy(pg.floors, floors, sizeof floors);
  }
  rocksToo();
  const float from = std::hypot(g.cam.x - woodAt_[0], g.cam.z - woodAt_[1]);
  if ((wd.dirty && (wd.now || (vk->frame & (wd.SIDE > 256 ? 31 : 3)) == 0)) || turned || from > 25) {
    wd.table(world->chart, n, (float*)woodStage[now.slot].map);
    memcpy(pg.cuts, wd.list, sizeof pg.cuts);
    wd.dirty = wd.now = false;
    now.newWood = true;
    woodAt_[0] = g.cam.x;
    woodAt_[1] = g.cam.z;
    shadeOld = true;
  }

  if (turned) {
    pg.shNow[3] = 0;
    shadeRow = -1;
    shadeOld = true;
  }
  if (shadeRow >= 1024) {  // the new shadow is whole: from now on it is the one to be seen
    pg.shNow[0] = pg.shNext[0];
    pg.shNow[1] = pg.shNext[1];
    pg.shNow[2] ^= 1;
    pg.shNow[3] = 1;
    shadeRow = -1;
  }
  if (shadeRow < 0 && pg.alt < 500 &&
      (shadeOld || std::hypot(g.cam.x - shadeAt[0], g.cam.z - shadeAt[1]) > 12 ||
       std::fabs(g.sun.x - shadeSun.x) + std::fabs(g.sun.y - shadeSun.y) + std::fabs(g.sun.z - shadeSun.z) > 0.004f)) {
    shadeOld = false;
    shadeRow = 0;
    shadeAt[0] = g.cam.x;
    shadeAt[1] = g.cam.z;
    shadeSun = g.sun;
    pg.shNext[0] = (int)std::floor(g.cam.x / 0.2f) - 512;
    pg.shNext[1] = (int)std::floor(g.cam.z / 0.2f) - 512;
  }
  if (shadeRow >= 0 && !inside.on) {  // inside a thing nothing of the world is drawn, its shadows neither
    const int rows = 128;  // never all at once: on some cards that takes long enough for Windows to give them up
    pg.shNext[2] = shadeRow;
    pg.shNext[3] = std::min(rows, 1024 - shadeRow);
    shadeRow += pg.shNext[3];
  }
}

// the frame's numbers, for the simulation and, pointing at the copies, for the drawing
inline void Beach::handOver(Now& now) {
  Globals& g = now.g;
  setAddresses(g);
  memcpy(PLN[now.slot].map, &pg, sizeof pg);
  last = g;
  g.res2[2] = (float)old;
  memcpy(globals[now.slot].map, &g, sizeof g);
  Globals gv = g;
  gv.B[0] = gv.B[1] = Bv[now.slot].at;
  gv.MT = MTv[now.slot].at;
  gv.MB = MBv[now.slot].at;
  gv.BSH = BSHv[now.slot].at;
  gv.WOOD = WOODv.at;
  memcpy(globalsV[now.slot].map, &gv, sizeof gv);
}

inline void Beach::setAddresses(Globals& g) const {
  for (int i = 0; i < 2; i++) {
    g.U[i] = U[i].at;
    g.S[i] = S[i].at;
    g.M[i] = M[i].at;
    g.F[i] = F[i].at;
    g.B[i] = B[i].at;
    g.TP[i] = TP[i].at;
  }
  g.DS = DS.at;
  g.DW = DW.at;
  g.DEP = DEP.at;
  g.TDEP = TDEP.at;
  g.TILE = TILE.at;
  g.SHD = SHD.at;
  g.GRS = GRS.at + (crashTest ? 1ull << 38 : 0);
  g.FIR = FIR.at;
  g.ETCH = ETCH.at;
  g.RMAP = RMAP.at;

  g.MT = MT.at;
  g.MB = MB.at;
  g.BSH = BSH.at;
  g.BIN = BIN.at;
  g.RK = RK.at;
  g.PT = PT.at;
  g.CNT = CNT.at;
  g.DRW = DRW.at;

  g.SKY = sky.at;
  g.SKC = SKC.at;
  g.CLD = CLD.at;
  g.FX = FX.at;

  g.TSH = TSH.at;
  g.INST = INST.at;
  g.TDR = TDR.at;
  g.WOOD = WOOD.at;

  g.PLN = PLN[slot()].at;
  g.OUTP = OUTP[slot()].at;
  g.INP = INP[slot()].at;
  g.ST = state.at;
  g.UIV = UIV[slot()].at;
  g.FONT = FONT.at;
  g.GEAR = GEAR[slot()].at;
  g.CAVE = CAVE.at;
  g.TUNV = TUN.at;
  g.PORTAL = PORTAL.at;
  g.ROADV = ROADV.at;
  g.ROADG = ROADG.at;
}

// ---- the simulation

// the first frame: buffers that have to start empty, and what the program loaded
inline void Beach::loadOnce(VkCommandBuffer c) {
  if (loaded) {
    if (!newLetters) return;
    newLetters = false;
    vk::copy(c, fontStage, FONT);
    vk::barrier(c, { vk::TRANSFER, vk::COPY_WRITE }, { vk::ALL_STAGES, vk::SHADER_READ });
    return;
  }
  loaded = true;
  newLetters = false;
  // Vulkan does not say what is in new memory. NVIDIA hands it out empty, but nothing here may count on that
  for (const vk::Buffer* x : gpuOnly()) vk::clear(c, *x);
  vk::copy(c, fontStage, FONT);
  vk::barrier(c, { vk::TRANSFER | vk::CLEAR, vk::COPY_WRITE }, { vk::ALL_STAGES, vk::SHADER_READ | vk::SHADER_WRITE });
  pass(c, treeC, 10, 128 * 128 / 64, 128);  // the table of noise
}

// the simulation and the drawing have a table of trees each
inline void Beach::copyWood(VkCommandBuffer c, const Now& now, const vk::Buffer& to) {
  const VkDeviceSize side = world->wood.SIDE;
  vk::copy(c, woodStage[now.slot], to, side * side * 32);
  vk::barrier(c, { vk::TRANSFER, vk::COPY_WRITE }, { vk::ALL_STAGES, vk::SHADER_READ });
}

inline void Beach::moveWindow(VkCommandBuffer c, const Now& now) {
  if (pg.shift != 0 && !fresh) grid(c, page, 2);
  if (turned || pg.shift != 0) pass(c, page, turned ? 3 : 5, PARTICLES / 64, 1);
  if (!now.moved) return;
  grid(c, page, 0);
  grid(c, init_, 0);
  if (now.back) pass(c, page, 1, now.back, 1);
  if (!fresh) {
    placeRocks(c);
    mapBodies(c);
  }
}

// has your height or the weather changed so much that the sky table has to be made again?
inline void Beach::watchSky(VkCommandBuffer c, const Now& now) {
  if (altDone < -1e8f) pass(c, sky_, 3, 4, 1);
  if (std::fabs(pg.alt - altDone) > 0.004f * (std::fabs(altDone) + 100)) {
    altDone = pg.alt;
    sunDone = { 9, 9, 9 };
  }
  if (std::fabs(now.g.weather[1] - gloomDone) > 0.01f) {
    gloomDone = now.g.weather[1];
    sunDone = { 9, 9, 9 };
  }
}

// a window that has just been opened
inline void Beach::fillWindow(VkCommandBuffer c, const Now& now) {
  pass(c, tiles, 2, (N + 63) / 64, W / 64);
  grid(c, init_, 0);
  if (now.back) pass(c, page, 1, now.back, 1);
  if (toolsNew) pass(c, body, 2, BODIES / 32, 1);
  placeRocks(c);
  mapBodies(c);
  grid(c, derive, 0);
  fresh = toolsNew = false;
  shadeAll = 1;
}

inline void Beach::makeSky(VkCommandBuffer c, const Now& now) {
  const Vec3& sun = now.g.sun;
  if (std::fabs(sun.x - sunDone.x) + std::fabs(sun.y - sunDone.y) + std::fabs(sun.z - sunDone.z) > 2e-4f) {
    if (sunDone.x > 8) skyAll = 4;
    pass(c, sky_, 0, 256 / 8, 128 / 8);
    pass(c, sky_, 1, 1, 1);
    sunDone = sun;
  }
  // the copy the processor wrote is no longer needed
  if (fontStage.b && loaded && ++stageAge > 8) vk->destroy(fontStage);
  if (inCave && skyAll <= 0) return;  // the little of it one sees through the way in stays as it was
  pass(c, sky_, 4, 256 / 8, 256 / 8, 1, STEP, false);
  if (pg.alt < 1300) pass(c, sky_, 5, 1536 / 32, 384 / 32);
  if (turned || (old & 1)) skyAll = 4;
  if (skyAll > 0) {
    pass(c, sky_, 2, 1024 / 8, 256 / 8);
    skyAll--;
  } else pass(c, sky_, 6 + uint32_t(vk->frame & 3), 1024 / 8, 256 / 8 / 4);
}

// what you point at, take, throw, cut and set off
inline void Beach::useHands(VkCommandBuffer c, const Now& now) {
  const Globals& g = now.g;
  pass(c, interact, 0, 1, 1);
  if (g.spawn[3] > 0.5f || g.ctl[0] > 0.5f) pass(c, body, 1, 1, 1);
  // a clump: bite, then make a body of what came out
  if (g.ctl[0] == 10) {
    grid(c, interact, 3);
    pass(c, body, 4, 1, 1);
  }
  // a blast
  if (g.opt[6][3] > 0) {
    grid(c, interact, 4);
    pass(c, body, 8, BODIES / 32, 1);
  }
  pass(c, power, 0, 1, 1);
  if (g.etch[0] > 0.5f) {
    pass(c, power, 1, 64, 64);
    pass(c, power, 2, 32, 32);
  }
  if (g.powN[0] > 0.5f) {
    grid(c, power, 5);
    pass(c, power, 6, 4, 1);
  }
  pass(c, power, 3, 1, 1);
}

// what burns
inline void Beach::burn(VkCommandBuffer c, const Now& now) {
  const bool ember = planet::body == 3;
  burning = (!planet::body || ember) && pg.fire[0] > 0.5f;
  if ((planet::body && !ember) || pg.fire[1] <= 0.5f) return;
  const float t = (float)std::min(now.dt, 0.05);
  pass(c, fire, 7, 1, 1);
  grid(c, fire, 0, t);
  pass(c, fire, 1, 4, 1, 1, t);
  pass(c, fire, 2, 4, 1, 1, t);
}

// the brush and the feet, the stick, the shovel; then which tiles are awake
inline void Beach::workGround(VkCommandBuffer c, const Now& now) {
  const Globals& g = now.g;
  if (g.brush[0] > 0.5f || g.foot[3] > 0.5f) grid(c, interact, 1);
  if (g.tool[3] > 0.5f) pass(c, trace, 0, 1, 1);
  if (g.pour[3] > 0.5f) pass(c, interact, 2, 1, 1);
  grid(c, tiles, 0);
  pass(c, tiles, 1, N / 64, W / 64);
  if (!profile) vk->stamp(c);
}

// fixed steps of 1/120 s. When the GPU cannot keep up, the sea slows down instead of the frame rate collapsing.
inline void Beach::runSteps(VkCommandBuffer c, const Now& now) {
  acc = std::min(acc + now.dt, maxSteps * (double)STEP);
  stepsLast = 0;
  while (acc >= STEP) {
    simTime += STEP;
    step(c);
    acc -= STEP;
    stepsLast++;
  }
  // blades bend and swing back: once for all the steps together
  if (stepsLast && !planet::body) grid(c, grass, 0, STEP * stepsLast);
  if (!profile) vk->stamp(c);
}

inline void Beach::step(VkCommandBuffer c) {
  // no water on the moon, so nothing to work out for it until somebody brings some
  const bool wet = !planet::body || wetMoon;
  // foam and splashes every second step: nobody sees the difference
  const bool foams = odd && wet;
  // two half steps, the second with the directions swapped, so neither is favoured
  if (wet)
    for (uint32_t k : { 0, 3, 1, 2 }) {
      grid(c, water, k, STEP / 2);
      u ^= 1;
    }
  // these three side by side
  pass(c, body, 0, BODIES / 32, 1, 1, STEP, false);
  if (foams) pass(c, foam, 0, N / 8, W / 8, 1, 2 * STEP, false);
  grid(c, sand, 0);
  b ^= 1;
  s ^= 1;
  if (foams) f ^= 1;
  if (logs) pass(c, body, 9, BODIES / 32, 1);  // what hangs together moves together
  pass(c, part, 0, PARTICLES / 64, 1);
  if (foams) {
    grid(c, cover, 0, 2 * STEP);
    grid(c, cover, 1);
    grid(c, splash, 0);
  }
  odd = !odd;
}

// Has a hand or a power changed the ground or the bodies in this frame? A new one that does has to be asked for here, or what it
// did is not seen until the next step
inline bool Beach::handsOn(const Globals& g) {
  return g.spawn[3] > 0.5f || g.ctl[0] > 0.5f || g.opt[6][3] > 0 || g.etch[0] > 0.5f || g.powN[0] > 0.5f || g.brush[0] > 0.5f ||
         g.foot[3] > 0.5f || g.tool[3] > 0.5f || g.pour[3] > 0.5f;
}

// the map of the bodies, and heights and slopes laid out for the drawing.
// The ground and the bodies change only in a step or by a hand: above 120 fps most frames have neither, and draw what the last
// one left
inline void Beach::layOut(VkCommandBuffer c, const Now& now) {
  const bool touched = handsOn(now.g);
  if (!((old & 2) || stepsLast > 0 || touched || now.moved || turned || pg.shift != 0 || liveFrames < 4)) return;
  mapBodies(c);
  pass(c, power, 4, 4, 1);
  grid(c, derive, 0);
  pass(c, sound, 0, N / 16, W / 16);
  pass(c, sound, 1, 1, 1);
}

// the ground's shadow, a quarter of it a frame
inline void Beach::shadeGround(VkCommandBuffer c, const Now& now) {
  if (now.g.opt[1][0] <= 0 || (old & 8)) {
    shadeAll = 1;
    return;
  }
  if (shadeAll > 0 || now.moved || turned || pg.shift != 0 || liveFrames < 4) {
    grid(c, shadow, 4);
    shadeAll = 0;
  } else pass(c, shadow, uint32_t(vk->frame & 3), N / 8, W / 32);
}

// the end of the simulation: what the drawing reads of the bodies, copied for it
inline void Beach::copyForDrawing(VkCommandBuffer c, const Now& now) {
  vk::barrier(c, { vk::TRANSFER, vk::COPY_READ });
  vk::copy(c, B[b], Bv[now.slot]);
  vk::copy(c, MT, MTv[now.slot]);
  vk::copy(c, MB, MBv[now.slot]);
  vk::copy(c, BSH, BSHv[now.slot]);
  if (vk->async() && !profile) vk->stamp(c);
}

// ---- the drawing

// what is in view, and what only the picture needs. No simulation pass may read what these write
inline void Beach::prepareDrawing(VkCommandBuffer c, const Now& now) {
  vk::barrier(c, { vk::TRANSFER | vk::COMPUTE | vk::CLEAR, vk::COPY_WRITE | vk::SHADER_WRITE },
              { vk::ALL_STAGES, vk::SHADER_READ | vk::SHADER_WRITE | vk::COPY_WRITE | vk::COPY_READ });
  if (now.newWood) copyWood(c, now, WOODv);
  if (trees && !indexed) {
    indexed = true;
    pass(c, treeC, 9, INDICES / 64, 1);
  }
  if (inCave) bringCave(c);
  bakeCrafting(c);
  if (!inside.on && !inCave) {
    if (planet::columnWorld()) {
      // columns that have come near: each level by itself, then the highest of every 8 x 8
      const uint32_t all = world->blockNew;
      for (uint32_t pass_ : { 0u, 32u })
        for (uint32_t k = 0; k < 24; k++)
          if (all >> k & 1) pass(c, blockC, pass_ + k, pass_ ? 8 : 64, pass_ ? 8 : 64, 1, STEP, k == 23 || !(all >> (k + 1)));
      world->blockFilled(pg);
    }
    // the land mesh first: it tells which trees stand behind a hill
    if (!planet::columnWorld()) pass(c, rings, 0, (SEG + 1 + 63) / 64, ringCount() + 1);
    if (treesNear()) {
      if (pg.shNext[3]) pass(c, treeC, 6, 16, pg.shNext[3]);
      pass(c, treeC, 2, 2, 1);
      pass(c, treeC, 3, 64, world->wood.SIDE / 256 * world->wood.SIDE / 256 * 32);
    }
    if (live()) {
      pass(c, body, 3, ROCKS / 32, 1, 1, STEP, !trees);
      if (treesNear()) {
        pass(c, treeC, 5, grassGroups, grassGroups);
        pass(c, treeC, 4, bushGroups, bushGroups);
      }
    }
    // the land's light on itself (landlight.glsl): new places, then a quarter of the rows
    if (!planet::columnWorld()) {
      pass(c, lit, 0, 32, 32, 3);
      pass(c, lit, 5, 32, 32, 1, STEP, false);
      pass(c, lit, 1 + (litTurn++ & 3), 32, 8, 3);
    }
  }
  // the flames to draw (also Ember's runtime lava-contact fire)
  if ((!planet::body || planet::body == 3) && live() && !inCave && pg.fire[1] > 0.5f) {
    pass(c, fire, 3, 1, 1);
    grid(c, fire, 4);
    pass(c, fire, 5, 64 + (BODIES * 12 + 63) / 64, 1);
    pass(c, fire, 6, 1, 1);
  }
  vk::barrier(c, { VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT |
                       VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT,
                   vk::SHADER_READ | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT });
  if (!profile) vk->stamp(c);
}

// bodies first, then the surface, then the sky behind them, then spray over everything
inline void Beach::drawWorld(VkCommandBuffer c, const Now& now) {
  const Globals& g = now.g;
  const bool under = !planet::columnWorld() && live() && liveFrames > 4 && g.cam.y < stateAt(1)[1];  // is the eye under water?
  // the pipeline for this eye; while the driver is still making it, the one for an eye above the water, or the plain one
  auto use = [&](const VkPipeline* p, VkPipeline plain = nullptr) {
    vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, p[under] ? p[under] : p[0] ? p[0] : plain);
  };
  auto stamp = [&] {
    if (profile) vk->stamp(c);
  };

  vk->passing(c, "drawing bodies");
  constants(c, push(0));
  if (live()) {
    use(bodyDraw, bodyPlain);
    vkCmdDrawIndirect(c, DRW.b, 0, ROCKS, 16);
  }
  stamp();

  vk->passed(c);
  vk->passing(c, "drawing plants and props");
  if (indoors) drawGear(c);
  if ((only & 1) && treesNear() && !under && treeCover && treeDraw)
    for (VkPipeline p : { treeCover, treeDraw }) {
      vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
      vkCmdBindIndexBuffer(c, TDR.b, 4096, VK_INDEX_TYPE_UINT32);
      vkCmdDrawIndexedIndirect(c, TDR.b, 0, 120, 20);
    }
  if (pg.propN[0] && propDraw && !under) {
    vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, propDraw);
    vkCmdDraw(c, 36, pg.propN[0], 0, 0);
  }
  if (!indoors) drawGear(c);
  stamp();

  vk->passed(c);
  vk->passing(c, "drawing land and water");
  // the far rings with a shader that need not know what the land is made of (surffar.frag)
  const uint32_t rings_ = ringCount(), close = under ? rings_ : surface[0] ? std::min(closeRings(), rings_) : 0;
  if (planet::columnWorld()) {
    if (const VkPipeline p = pg.alt > 5200 ? blockFar : blockDraw) {
      vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
      vkCmdDraw(c, 3, 1, 0, 0);
    }
  } else {
    use(surface, surfFar);
    if (close) vkCmdDraw(c, 2 * (SEG + 1), close, 0, 0);
  }
  if (close < rings_ && !planet::columnWorld()) {
    vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, surfFar);
    vkCmdDraw(c, 2 * (SEG + 1), rings_ - close, 0, close);
  }
  if (under) {
    use(surface, surfFar);
    constants(c, push(1));
    vkCmdDraw(c, 2 * (SEG + 1), ringCount(), 0, 0);
    constants(c, push(0));
  }
  stamp();

  drawRoad(c, under);
  if (tunnelDrawCount && tunnelDraw != nullptr) {
    vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, tunnelDraw);
    constants(c, push(0));
    vkCmdDraw(c, tunnelDrawCount, 1, 0, 0);
  }
  vk->passed(c);
  vk->passing(c, "drawing the sky");
  use(skyDraw);
  vkCmdDraw(c, 3, 1, 0, 0);
  stamp();

  if (!under && g.weather[0] > 0.01f && g.drift[3] >= 1) {
    use(rainDraw);
    vkCmdDraw(c, 6, (uint32_t)g.drift[3], 0, 0);
  }
  vk->passed(c);
  vk->beginOver(c);
  drawOver(c, now);
}

// sparks, dust, smoke and fire: they end softly where the scene behind them begins
inline void Beach::drawOver(VkCommandBuffer c, const Now& now) {
  const Globals& g = now.g;
  const bool under = !planet::columnWorld() && live() && liveFrames > 4 && g.cam.y < stateAt(1)[1];
  auto use = [&](const VkPipeline* p) { vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, p[under] ? p[under] : p[0]); };
  vk->passing(c, "drawing gas and sparks");
  if (live()) {
    use(partDraw);
    constants(c, push(0));
    if (only & 4) vkCmdDraw(c, 6, PARTICLES, 0, 0);
  }
  if (burning && live()) {
    use(flameDraw);
    const VkDeviceSize at = (VkDeviceSize)N * W * 8;  // the draw commands, behind the grid
    constants(c, push(1));
    vkCmdDrawIndirect(c, FIR.b, at + 16, 1, 16);
    constants(c, push(0));
    vkCmdDrawIndirect(c, FIR.b, at, 1, 16);
  }
  if (g.powN[1] > 0.5f) {
    use(fxDraw);
    constants(c, push(0));
    vkCmdDraw(c, 6, (uint32_t)g.powN[1], 0, 0);
  }
  vk->passed(c);
}

// the same world for a shader pack: first what it is and how it lies, then the pack's own passes make the light, the sky and the
// water of it
inline void Beach::drawPacked(VkCommandBuffer c, const Now& now) {
  auto use = [&](VkPipeline p) { vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, p); };
  vk->passing(c, "drawing for the shader pack");
  pack->begin(c);
  constants(c, push(0));
  if (live()) {
    use(packDraw.body);
    vkCmdDrawIndirect(c, DRW.b, 0, ROCKS, 16);
  }
  if (profile) vk->stamp(c);
  if (treesNear())
    for (VkPipeline p : { packDraw.treeCover, packDraw.tree }) {
      use(p);
      vkCmdBindIndexBuffer(c, TDR.b, 4096, VK_INDEX_TYPE_UINT32);
      vkCmdDrawIndexedIndirect(c, TDR.b, 0, 120, 20);
    }
  if (pg.propN[0]) {
    use(packDraw.prop);
    vkCmdDraw(c, 36, pg.propN[0], 0, 0);
  }
  drawGear(c, packDraw.gear);
  if (profile) vk->stamp(c);
  if (planet::columnWorld()) {
    use(pg.alt > 5200 ? packDraw.blockFar : packDraw.block);
    vkCmdDraw(c, 3, 1, 0, 0);
  } else {
    const uint32_t rings_ = ringCount(), close = std::min(closeRings(), rings_);
    use(packDraw.surface);
    if (close) vkCmdDraw(c, 2 * (SEG + 1), close, 0, 0);
    use(packDraw.surfFar);
    if (close < rings_) vkCmdDraw(c, 2 * (SEG + 1), rings_ - close, 0, close);
  }
  if (profile) vk->stamp(c);
  vk->passed(c);
  pack->run(c, now.g, now.dt, packAt.height, packAt.cold);
  if (profile) vk->stamp(c);
  vk->beginOver(c, false);
  drawOver(c, now);
}

inline void Beach::drawInside(VkCommandBuffer c) {
  vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, diveDraw);
  constants(c, { globalsV[slot()].at, 0, 0, 0, (uint32_t)inside.kind, 0, inside.depth, inside.seconds });
  vkCmdDraw(c, 3, 1, 0, 0);
  for (int i = 0; i < 4 && profile; i++) vk->stamp(c);  // as many as drawWorld has
}

// ---- the survival game

// the cave you went into, all of it or what the pickaxe changed
inline void Beach::bringCave(VkCommandBuffer c) {
  if (!cave_ || !cave_->dirty || !CAVE.b) return;
  constexpr VkDeviceSize HEAD = 64, ROW = CAVEX * 2;
  const int* lo = cave_->dirtyLo;
  const int* hi = cave_->dirtyHi;
  const uint8_t* from = (const uint8_t*)cave_->words.data();
  uint8_t* to = (uint8_t*)caveStage[slot()].map;
  std::vector<VkBufferCopy> parts{ { 0, 0, HEAD } };
  memcpy(to, from, HEAD);
  for (int y = lo[1]; y < hi[1]; y++) {  // whole rows along x, those from z to z in one piece
    const VkDeviceSize at = HEAD + ROW * (lo[2] + (VkDeviceSize)CAVEZ * y), n = ROW * (hi[2] - lo[2]);
    if (!n) break;
    memcpy(to + at, from + at, n);
    parts.push_back({ at, at, n });
  }
  vk::barrier(c, { vk::ALL_STAGES, vk::SHADER_READ }, { vk::TRANSFER, vk::COPY_WRITE });
  vkCmdCopyBuffer(c, caveStage[slot()].b, CAVE.b, (uint32_t)parts.size(), parts.data());
  vk::barrier(c, { vk::TRANSFER, vk::COPY_WRITE }, { vk::ALL_STAGES, vk::SHADER_READ });
  cave_->dirty = false;
}

// what stands, lies, flies and what you hold. The things in your hands come last and are never inside a wall (gear.vert)
inline void Beach::drawGear(VkCommandBuffer c, const VkPipeline* p) {
  if (!p) p = gearDraw;
  if (!things || !(only & 2)) return;
  for (int f = 0; f < 5; f++) {
    if (!p[f] || !(families >> f & 1)) continue;  // the box shader leaves out the things of the other families
    vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, p[f]);
    if (things > thingsHeld) vkCmdDraw(c, 36, things - thingsHeld, 0, thingsHeld);
    if (!thingsHeld) continue;
    constants(c, push(1));
    vkCmdDraw(c, 36, thingsHeld, 0, 0);
    constants(c, push(0));
  }
}

// the Bezier roads and embankments: vertices are read from ROADV by gl_VertexIndex, no vertex buffer is bound
inline void Beach::drawRoad(VkCommandBuffer c, bool under) {
  if (!roadVerts) return;
  const VkPipeline p = under && roadDrawU ? roadDrawU : roadDraw;
  if (!p) return;
  vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
  constants(c, push(0));
  vkCmdDraw(c, roadVerts, 1, 0, 0);
}

inline void Beach::drawCave(VkCommandBuffer c) {
  constants(c, push(0));
  if (caveDraw) {
    vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, caveDraw);
    vkCmdDraw(c, 3, 1, 0, 0);
  }
  drawGear(c);
  for (int i = 0; i < 4 && profile; i++) vk->stamp(c);  // as many as drawWorld has
}

// the window's picture made of the scene, and the panels on it
inline void Beach::finish(VkCommandBuffer c, const Now& now) {
  const Globals& g = now.g;
  const bool clouds = g.opt[9][0] > 0;
  vk->passing(c, "the picture");
  vk->finishScene(c, upscale, push(0), clouds ? (uint32_t)g.opt[8][0] : 0, (uint32_t)g.opt[8][1], g.jit, g.wasP[3] < 0.5f);
  if (vk->clean) vk->keepClean(c);
  if (uiN) {
    vk->beginPanels(c);
    vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, uiDraw);
    constants(c, push(0));
    vkCmdDraw(c, uiN, 1, 0, 0);
    vkCmdEndRendering(c);
  }
  vk->passed(c);
  vk->stamp(c);
}
