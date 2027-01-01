#include "cave_crawl.h"

#include <algorithm>
#include <cmath>

namespace sandbox::cave_crawl {
namespace {

double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }

uint64_t mixBits(uint64_t x) {
  x ^= x >> 30;
  x *= 0xbf58476d1ce4e5b9ull;
  x ^= x >> 27;
  x *= 0x94d049bb133111ebull;
  x ^= x >> 31;
  return x;
}

double hashIndex(uint64_t seed, int index) {
  const uint64_t a = mixBits(seed ^ (static_cast<uint64_t>(static_cast<int64_t>(index)) + 0x9e3779b97f4a7c15ull));
  return static_cast<double>(a >> 11) * (1.0 / 9007199254740992.0);
}

double smoothStep(double edge0, double edge1, double x) {
  if (edge1 <= edge0) return x >= edge1 ? 1.0 : 0.0;
  const double t = clamp01((x - edge0) / (edge1 - edge0));
  return t * t * (3.0 - 2.0 * t);
}

double flatHeight(const PlanetAnchor& a, double fallback) { return std::isfinite(a.height) ? a.height : fallback; }

}  // namespace

const char* postureName(Posture p) {
  switch (p) {
    case Posture::Standing: return "standing";
    case Posture::Crouching: return "crouching";
    case Posture::Crawling: return "crawling";
    default: return "standing";
  }
}

CrawlProfile::CrawlProfile(const CrawlSpec& spec, uint64_t seed) : spec_(spec), seed_(seed) {
  spec_.passageRadiusM = std::clamp(spec_.passageRadiusM, 0.8, 4.0);
  spec_.passageRoofHeightM = std::clamp(spec_.passageRoofHeightM, 1.8, 5.0);
  spec_.pinchRadiusM = std::clamp(spec_.pinchRadiusM, 0.35, spec_.passageRadiusM);
  spec_.pinchRoofHeightM = std::clamp(spec_.pinchRoofHeightM, 0.55, spec_.passageRoofHeightM);
  spec_.pinchHalfLengthM = std::clamp(spec_.pinchHalfLengthM, 0.3, 6.0);
  spec_.pinchSpacingM = std::clamp(spec_.pinchSpacingM, 4.0, 120.0);
  spec_.spacingJitter = std::clamp(spec_.spacingJitter, 0.0, 0.45);
  spec_.standingHeightM = std::clamp(spec_.standingHeightM, 1.4, 2.2);
  spec_.crouchHeightM = std::clamp(spec_.crouchHeightM, 0.8, spec_.standingHeightM);
  spec_.walkingSpeedMps = std::max(0.2, spec_.walkingSpeedMps);
  spec_.crouchingSpeedMps = std::clamp(spec_.crouchingSpeedMps, 0.1, spec_.walkingSpeedMps);
  spec_.crawlingSpeedMps = std::clamp(spec_.crawlingSpeedMps, 0.05, spec_.crouchingSpeedMps);
}

double CrawlProfile::pinchCenter(int index) const {
  // The base spacing keeps pinch zones periodic and deterministic; jitter breaks the rhythm gently.
  const double jitter = (hashIndex(seed_, index) * 2.0 - 1.0) * spec_.spacingJitter * spec_.pinchSpacingM * 0.5;
  return (static_cast<double>(index) + 0.5) * spec_.pinchSpacingM + jitter;
}

Posture CrawlProfile::requiredPosture(double roofHeightM) const {
  if (roofHeightM >= spec_.standingHeightM) return Posture::Standing;
  if (roofHeightM >= spec_.crouchHeightM) return Posture::Crouching;
  return Posture::Crawling;
}

double CrawlProfile::eyeHeightM(Posture p) const {
  switch (p) {
    case Posture::Standing: return spec_.standingEyeM;
    case Posture::Crouching: return spec_.crouchingEyeM;
    case Posture::Crawling: return spec_.crawlingEyeM;
    default: return spec_.standingEyeM;
  }
}

double CrawlProfile::maxSpeedMps(Posture p) const {
  switch (p) {
    case Posture::Standing: return spec_.walkingSpeedMps;
    case Posture::Crouching: return spec_.crouchingSpeedMps;
    case Posture::Crawling: return spec_.crawlingSpeedMps;
    default: return spec_.walkingSpeedMps;
  }
}

CrawlSample CrawlProfile::sample(double distanceAlongM) const {
  CrawlSample out;
  const double s = std::isfinite(distanceAlongM) ? distanceAlongM : 0.0;
  out.s = s;
  const int nearIdx = static_cast<int>(std::floor(s / spec_.pinchSpacingM));
  double pinch = 0.0;
  // Look at neighbouring pinch centres so a pinch smoothly enters and leaves the sampled window.
  for (int i = nearIdx - 1; i <= nearIdx + 1; i++) {
    const double center = pinchCenter(i);
    const double d = std::fabs(s - center);
    if (d >= spec_.pinchHalfLengthM) continue;
    const double bump = 1.0 - smoothStep(0.0, spec_.pinchHalfLengthM, d);
    pinch = std::max(pinch, bump);
  }
  out.pinch = pinch;
  // Narrower and lower smoothly toward the pinch centre. The roof field is continuous (C1) everywhere.
  out.radiusM = spec_.passageRadiusM - (spec_.passageRadiusM - spec_.pinchRadiusM) * pinch;
  out.roofHeightM = spec_.passageRoofHeightM - (spec_.passageRoofHeightM - spec_.pinchRoofHeightM) * pinch;
  out.requiresCrawl = out.roofHeightM < spec_.crouchHeightM;
  out.requiresCrouch = out.roofHeightM < spec_.standingHeightM;
  out.requiredPosture = requiredPosture(out.roofHeightM);
  return out;
}

CrawlSample CrawlProfile::minimumAround(double distanceAlongM, double radiusM) const {
  CrawlSample best = sample(distanceAlongM);
  if (!std::isfinite(radiusM) || radiusM <= 0.0) return best;
  // Sample forward and backward offsets to catch a pinch just ahead of the player.
  for (int k = 1; k <= 4; k++) {
    const double off = radiusM * static_cast<double>(k) / 4.0;
    for (double s : { distanceAlongM - off, distanceAlongM + off }) {
      const CrawlSample c = sample(s);
      if (c.roofHeightM < best.roofHeightM) best = c;
    }
  }
  return best;
}

CrawlWalker::CrawlWalker(const CrawlProfile& profile, double startS, double startSpeedMps)
    : profile_(profile), s_(std::isfinite(startS) ? startS : 0.0), speedMps_(std::isfinite(startSpeedMps) ? startSpeedMps : 0.0),
      bodyHeight_(profile.spec().standingHeightM) {
  posture_ = profile_.requiredPosture(profile_.sample(s_).roofHeightM);
  if (posture_ == Posture::Crawling) speedMps_ = std::min(speedMps_, profile_.spec().crawlingSpeedMps);
  else if (posture_ == Posture::Crouching) speedMps_ = std::min(speedMps_, profile_.spec().crouchingSpeedMps);
}

void CrawlWalker::reset(double startS) {
  s_ = std::isfinite(startS) ? startS : 0.0;
  speedMps_ = 0.0;
  posture_ = profile_.requiredPosture(profile_.sample(s_).roofHeightM);
}

CrawlStepResult CrawlWalker::step(double dt, double wantedSpeedMps, bool wantStand) {
  CrawlStepResult out;
  const double h = std::clamp(std::isfinite(dt) ? dt : 0.0, 0.0, 0.1);
  const double wanted = std::isfinite(wantedSpeedMps) ? wantedSpeedMps : 0.0;
  const Posture before = posture_;
  // Look slightly ahead in the travel direction so the body lowers before hitting the low roof.
  const double probeAhead = s_ + (wanted >= 0.0 ? 0.30 : -0.30);
  const Posture neededHere = profile_.requiredPosture(profile_.sample(s_).roofHeightM);
  const Posture neededAhead = profile_.requiredPosture(profile_.sample(probeAhead).roofHeightM);
  auto worse = [](Posture a, Posture b) { return static_cast<int>(a) >= static_cast<int>(b) ? a : b; };
  Posture required = worse(neededHere, neededAhead);
  // Do not stand back up while the roof at the current point or just ahead is too low.
  bool blocked = false;
  if (wantStand) {
    const CrawlSample here = profile_.sample(s_);
    if (here.roofHeightM < profile_.spec().standingHeightM) {
      if (posture_ == Posture::Standing) blocked = true;
      required = worse(required, profile_.requiredPosture(here.roofHeightM));
    }
  }
  posture_ = required;
  out.blockedByCeiling = blocked;

  const double maxSpeed = profile_.maxSpeedMps(posture_);
  double target = std::clamp(wanted, -maxSpeed, maxSpeed);
  // If the wanted direction would move into a lower roof, cap the speed to the crawl limit and keep going.
  const double rate = posture_ == Posture::Crawling ? 7.0 : 12.0;
  speedMps_ += (target - speedMps_) * std::min(1.0, rate * h);
  speedMps_ = std::clamp(speedMps_, -maxSpeed, maxSpeed);
  const double beforeS = s_;
  s_ += speedMps_ * h;
  // Re-evaluate the posture at the new position; if a pinch starts under the feet, lower further.
  const Posture afterPosture = profile_.requiredPosture(profile_.sample(s_).roofHeightM);
  if (static_cast<int>(afterPosture) > static_cast<int>(posture_)) posture_ = afterPosture;
  out.movedM = s_ - beforeS;
  out.s = s_;
  out.speedMps = speedMps_;
  out.posture = posture_;
  out.eyeHeightM = profile_.eyeHeightM(posture_);
  out.enteredCrawl = before != Posture::Crawling && posture_ == Posture::Crawling;
  out.leftCrawl = before == Posture::Crawling && posture_ != Posture::Crawling;
  if (posture_ != Posture::Standing) out.blockedByCeiling = out.blockedByCeiling || !wantStand || blocked;
  return out;
}

double centerlineLengthM(const WorldAdapter& world, const std::vector<PlanetAnchor>& centerline) {
  double total = 0.0;
  for (std::size_t i = 1; i < centerline.size(); i++) {
    const PlanetAnchor a = centerline[i - 1], b = centerline[i];
    const PlanetAnchor af{ a.nx, a.ny, a.nz, 0.0 }, bf{ b.nx, b.ny, b.nz, 0.0 };
    const double across = world.distanceMeters(af, bf);
    const double dh = flatHeight(b, a.height) - flatHeight(a, a.height);
    total += std::sqrt(across * across + dh * dh);
  }
  return total;
}

std::vector<CrawlNode> generateCrawlNodes(const WorldAdapter& world, const std::vector<PlanetAnchor>& centerline,
                                          const CrawlProfile& profile) {
  std::vector<CrawlNode> out;
  if (centerline.empty()) return out;
  out.reserve(centerline.size());
  double s = 0.0;
  for (std::size_t i = 0; i < centerline.size(); i++) {
    if (i > 0) {
      const PlanetAnchor a = centerline[i - 1], b = centerline[i];
      const PlanetAnchor af{ a.nx, a.ny, a.nz, 0.0 }, bf{ b.nx, b.ny, b.nz, 0.0 };
      const double across = world.distanceMeters(af, bf);
      const double dh = flatHeight(b, a.height) - flatHeight(a, a.height);
      s += std::sqrt(across * across + dh * dh);
    }
    const CrawlSample sample = profile.sample(s);
    CrawlNode node;
    node.id = static_cast<uint64_t>(i + 1);
    node.anchor = centerline[i];
    node.distanceAlongM = s;
    node.radiusM = sample.radiusM;
    node.roofHeightM = sample.roofHeightM;
    node.requiredPosture = sample.requiredPosture;
    node.requiresCrawl = sample.requiresCrawl;
    out.push_back(node);
  }
  return out;
}

}  // namespace sandbox::cave_crawl
