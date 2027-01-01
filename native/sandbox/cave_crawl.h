// Narrow crawl passages for caves, built from continuous passage profile fields.
//
// A CrawlProfile evaluates a smooth centreline profile: normal walking passage in between, and periodic
// low-roof / narrow pinch zones that force crouching or crawling. No voxels or height grid are used.
// CrawlWalker is the matching movement state: it lowers the eye, limits speed and refuses to stand until
// the roof rises again. generateCrawlNodes applies the profile to an existing cave centreline.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "adapter.h"

namespace sandbox::cave_crawl {

enum class Posture : uint8_t { Standing = 0, Crouching = 1, Crawling = 2 };
const char* postureName(Posture p);

struct CrawlSpec {
  double passageRadiusM = 1.55;       // radius of normal walking passage
  double passageRoofHeightM = 2.65;   // floor-to-ceiling height of normal passage
  double pinchRadiusM = 0.66;         // narrowest lateral radius in a crawl pinch
  double pinchRoofHeightM = 0.92;     // lowest roof in a crawl pinch (forces a 1.7 m walker to crawl)
  double pinchHalfLengthM = 1.25;     // half-length of one smooth pinch along the tunnel
  double pinchSpacingM = 18.0;        // nominal distance between pinch centres
  double spacingJitter = 0.32;        // fraction of spacing used for deterministic irregular spacing
  double standingHeightM = 1.70;      // body height needed to walk upright
  double crouchHeightM = 1.12;        // body height needed to crouch
  double standingEyeM = 1.62;
  double crouchingEyeM = 1.02;
  double crawlingEyeM = 0.46;
  double walkingSpeedMps = 2.4;
  double crouchingSpeedMps = 1.35;
  double crawlingSpeedMps = 0.82;
};

struct CrawlSample {
  double s = 0.0;              // distance along tunnel centreline, metres
  double radiusM = 0.0;        // lateral passage radius
  double roofHeightM = 0.0;    // floor-to-ceiling height
  double pinch = 0.0;          // 0 normal passage, 1 at pinch centre, smooth in between
  bool requiresCrouch = false; // upright headroom is below standing height
  bool requiresCrawl = false;  // headroom is below crouching height
  Posture requiredPosture = Posture::Standing;
};

// Continuous, deterministic pinch profile along a tunnel centreline.
class CrawlProfile {
 public:
  explicit CrawlProfile(const CrawlSpec& spec = {}, uint64_t seed = 0);

  CrawlSample sample(double distanceAlongM) const;
  // Smallest passage height and radius within [s - radiusM, s + radiusM]; useful for collision checks.
  CrawlSample minimumAround(double distanceAlongM, double radiusM = 0.75) const;
  Posture requiredPosture(double roofHeightM) const;
  double eyeHeightM(Posture p) const;
  double maxSpeedMps(Posture p) const;

  const CrawlSpec& spec() const { return spec_; }
  uint64_t seed() const { return seed_; }
  // Deterministic centre of pinch `index` (index may be negative; spacing repeats smoothly).
  double pinchCenter(int index) const;

 private:
  CrawlSpec spec_;
  uint64_t seed_ = 0;
};

struct CrawlStepResult {
  double movedM = 0.0;             // signed distance moved along the centreline
  double s = 0.0;                  // new distance along the centreline
  double speedMps = 0.0;           // actual speed this step
  double eyeHeightM = 1.62;
  Posture posture = Posture::Standing;
  bool enteredCrawl = false;
  bool leftCrawl = false;
  bool blockedByCeiling = false;   // standing was requested where the roof is too low
};

// Player movement state inside a crawl passage: automatically crouches/crawls under low roof and
// refuses to stand until there is vertical clearance again.
class CrawlWalker {
 public:
  CrawlWalker(const CrawlProfile& profile, double startS = 0.0, double startSpeedMps = 0.0);

  CrawlStepResult step(double dt, double wantedSpeedMps, bool wantStand = true);

  double s() const { return s_; }
  double speedMps() const { return speedMps_; }
  Posture posture() const { return posture_; }
  double eyeHeightM() const { return profile_.eyeHeightM(posture_); }
  double bodyHeightM() const { return bodyHeight_; }
  bool insideCrawl() const { return posture_ == Posture::Crawling; }
  void reset(double startS = 0.0);

 private:
  const CrawlProfile& profile_;
  double s_ = 0.0;
  double speedMps_ = 0.0;
  Posture posture_ = Posture::Standing;
  double bodyHeight_ = 1.70;
};

// One classified node on a cave centreline after the crawl profile is applied.
struct CrawlNode {
  uint64_t id = 0;
  PlanetAnchor anchor;
  double distanceAlongM = 0.0;
  double radiusM = 0.0;
  double roofHeightM = 0.0;
  Posture requiredPosture = Posture::Standing;
  bool requiresCrawl = false;
};

// Applies the continuous crawl profile to a cave centreline. The centreline anchors are ordered along the
// passage; distances are measured with the world adapter, so the result is metric and deterministic.
std::vector<CrawlNode> generateCrawlNodes(const WorldAdapter& world, const std::vector<PlanetAnchor>& centerline,
                                          const CrawlProfile& profile);

// Total centreline length in metres, measured the same way as generateCrawlNodes.
double centerlineLengthM(const WorldAdapter& world, const std::vector<PlanetAnchor>& centerline);

}  // namespace sandbox::cave_crawl
