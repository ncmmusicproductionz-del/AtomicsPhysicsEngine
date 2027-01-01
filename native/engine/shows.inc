// Blasts, and the shows of the Esc menu that come one thing after another: towers, walls and falling rocks. Part of struct Game
// (game.h).

void Game::boom(Vec3 p, float power) {
  blastAt = p;
  blast = power;
  blastSeen(p, power);
  chain(p, power);
  float* k = beach.pg.knock;
  k[0] = p.x;
  k[1] = p.y;
  k[2] = p.z;
  k[3] = (float)beach.simTime;
  const float d = std::hypot(p.x - eye.x, std::hypot(p.y - eye.y, p.z - eye.z));
  jolt = std::min(1.5f, jolt + set_[Settings::SHAKE] * power * 2.2f / (1 + 0.5f * d));
  if (!mute) {
    sound.boomDistance = d;
    sound.boom = std::min(1.f, set_[Settings::VOLUME] * power * 2.f / (1 + 0.25f * d));
  }
}

void Game::play() {
  if (!playable()) {
    jobs.clear();
    return;
  }
  if (jobs.empty() || jobs.front().at > beach.simTime) return;
  const Job j = jobs.front();
  if (j.type == 0) {
    if (blast == 0) {
      jobs.pop_front();
      boom(j.p, j.size);
    }
    return;
  }
  if (spawn[3] != 0 || grab != 0) return;
  jobs.pop_front();
  nextSlot();
  spawn[0] = j.p.x;
  spawn[1] = j.p.y;
  spawn[2] = j.p.z;
  spawn[3] = j.type + (j.upright ? 0.25f : 0.f);
  spawnV[0] = j.v.x;
  spawnV[1] = j.v.y;
  spawnV[2] = j.v.z;
  spawnV[3] = j.size;
}

void Game::show(int what) {
  // half the height of a crate
  Vec3 p;
  const Vec3 f{ std::sin(yaw), 0, std::cos(yaw) }, r{ -f.z, 0, f.x };
  if (!looksAt(p)) p = { eye.x + f.x * 6, beach.stateAt(1)[3], eye.z + f.z * 6 };
  double t = beach.simTime;
  const float S = 0.24f, X = 0.8f * S;
  if (what == BLASTS)
    for (int i = 0; i < 7; i++)
      later({ t + 0.22 * i, 0, set_[Settings::BLAST], { p.x + f.x * 2.2f * i, p.y, p.z + f.z * 2.2f * i }, {}, false });
  if (what == TOWER)
    for (int y = 0; y < 10; y++)
      for (int k = 0; k < 4; k++)
        jobs.push_back({ t,
                         3,
                         S,
                         { p.x + (k & 1 ? 0.265f : -0.265f), p.y + X * 1.01f + y * 2.01f * X, p.z + (k & 2 ? 0.31f : -0.31f) },
                         {},
                         true });
  if (what == WALL)
    for (int y = 0; y < 7; y++)
      for (int k = 0; k < 8 - (y & 1); k++)
        jobs.push_back(
            { t, 3, S, { p.x, p.y + X * 1.01f + y * 2.01f * X, p.z + (k - 3.5f + 0.5f * (y & 1)) * 0.60f }, {}, true });
  if (what == ROCKRAIN || what == BALLRAIN)
    for (int i = 0; i < 90; i++) {
      const float a = any(0, 6.283f), d = 5 * std::sqrt(any(0, 1));
      later({ t + 0.05 * i,
              what == ROCKRAIN ? 1 : 2,
              what == ROCKRAIN ? 0.08f + 0.26f * std::pow(any(0, 1), 2.f) : any(0.10f, 0.28f),
              { p.x + d * std::cos(a), p.y + 14, p.z + d * std::sin(a) },
              { any(-1, 1), -6, any(-1, 1) },
              false });
    }
  if (what == TIDE) {
    bigWave = (float)beach.simTime;
    waveHigh = 2.6f;
  }
  if (what == CLEARALL) {
    jobs.clear();
    order(6);
  }
}
