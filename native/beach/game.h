// struct Game: everything that is known about the game while it runs, with its small functions. The large ones are only named
// here; the line above them says in which file they are. The order of the data is the order in which it is set up.

// how a thing is turned, x y z w
struct Quat {
  float x = 0, y = 0, z = 0, w = 1;

  // from where its three axes point
  static Quat of(Vec3 X, Vec3 Y, Vec3 Z) {
    const float t = X.x + Y.y + Z.z;
    Quat q;
    if (t > 0) {
      const float s = 2 * std::sqrt(t + 1);
      q = { (Y.z - Z.y) / s, (Z.x - X.z) / s, (X.y - Y.x) / s, s / 4 };
    } else if (X.x > Y.y && X.x > Z.z) {
      const float s = 2 * std::sqrt(std::max(1e-9f, 1 + X.x - Y.y - Z.z));
      q = { s / 4, (Y.x + X.y) / s, (Z.x + X.z) / s, (Y.z - Z.y) / s };
    } else if (Y.y > Z.z) {
      const float s = 2 * std::sqrt(std::max(1e-9f, 1 + Y.y - X.x - Z.z));
      q = { (Y.x + X.y) / s, s / 4, (Z.y + Y.z) / s, (Z.x - X.z) / s };
    } else {
      const float s = 2 * std::sqrt(std::max(1e-9f, 1 + Z.z - X.x - Y.y));
      q = { (Z.x + X.z) / s, (Z.y + Y.z) / s, s / 4, (X.y - Y.x) / s };
    }
    return q;
  }

  Vec3 turn(Vec3 v) const {
    const Vec3 a{ y * v.z - z * v.y + w * v.x, z * v.x - x * v.z + w * v.y, x * v.y - y * v.x + w * v.z };
    return { v.x + 2 * (y * a.z - z * a.y), v.y + 2 * (z * a.x - x * a.z), v.z + 2 * (x * a.y - y * a.x) };
  }
};

struct Herds;  // survival_beasts.inc
struct BeastAnimal;

struct Game {
  Beach beach;
  float eyeWide = 0;
  int clump = 0, stuff = 0;
  bool clickHold = false, prevL = false, prevR = false;
  float loadMat[4] = {};
  Vec3 eye{ 29.5f, 2.2f, 12 };
  float yaw = -1.35f, pitch = -0.22f, brush = 0.35f, sunAngle = 0.75f, waves = 1, bigWave = -100, exposure = 1, stride = 0;
  bool fly = false, leftFoot = false, soak = true, walls = false;
  double last = 0, fps = 0;
  float tool[2] = {};
  bool stamp = false, held = false, mute = false;
  std::wstring shot;
  vk::Buffer* film = nullptr;
  bool cine = false;
  Sound sound;
  int slot = 97;
  float spawn[4] = {}, spawnV[4] = {}, grab = 0;
  float seen[3] = {};
  float focusAt = 0;  // m: what the lens is sharp on, for films; 0: on what you look at
  float discBest = -1.f;
  int discStatus = 0;

  // ---- the editor: the Delete key frees the mouse and opens the panels
  int place = 0, editorPage = 0, editorOffsets[4] = {};
  float tip = 0, sizes[11] = { 0, 0.16f, 0.19f, 0.24f, 0.0785f, 0.30f, 0.135f, 0, 0.15f, 0.048f, 0.36f }, aim[3] = {},
        speedOfTime = 1, hint = 15;
  bool wasFly = false, painting = false, dragging = false, reset = false, openAdd = true, openSea = true, openLook = true,
       openPicture = true, openInsp = true, openScene = true;
  bool morphPickup = false, editorBlob = false, blobDrag = false, blobRotate = false;
  int blobMouseX = 0, blobMouseY = 0;
  float blobShape = 0.f, blobRoll = 0.f, blobPitch = 0.f;

  void morphWheel(float ticks) { blobShape = std::clamp(blobShape + 0.16f * ticks, -1.f, 1.f); }

  static constexpr const char* NAME[11] = { "",      "Rock",   "Ball", "Crate",        "Can", "Shovel", "Flying disc",
                                            "Clump", "Bucket", "Cup",  "Tracing stick" };
  static constexpr int STICK = 10;
  bool traceDrag = false;
  float traceMode = 0.f;

  bool hasStick() const { return beach.stateAt(2)[3] == STICK; }

  // what the brush piles up (keys 1 to 5, also on the number pad; water only on the planet)
  static constexpr const char* STUFF[5] = { "Sand", "Dirt", "Gravel", "Moss", "Water" };

  // editor.inc
  void setEdit(bool on);

  void nextSlot() { slot = slot == 119 ? 128 : slot >= 223 ? 98 : slot + 1; }  // 120 to 127 are the clumps

  void put(int type, Vec3 p) {
    spawn[0] = p.x;
    spawn[1] = p.y;
    spawn[2] = p.z;
    spawn[3] = (float)type;
    spawnV[0] = spawnV[1] = spawnV[2] = 0;
    spawnV[3] = sizes[type];
    nextSlot();
  }

  void order(int what, float with = 0) {
    grab = (float)what;
    spawnV[3] = with;
  }

  // menu.inc
  void take();
  void give();
  void setMenu(bool on);

  float tan_() const { return std::tan(0.5f * set_[Settings::FOV] * 0.017453293f); }

  // menu.inc
  void options(Globals& g);

  // what pulls at you: the number from the menu, less on the moon
  float grav() const { return bubble ? 0.f : set_[Settings::GRAVITY] * (float)planet::PULL[planet::body]; }

  // ---- weather. Each kind is a handful of numbers; what is now runs slowly after them. By itself it goes from one to the next
  // after a minute or more
  struct Sky {
    float cover, gloom, rain, wind;
  };

  static constexpr Sky SKIES[5] = {
    { 0, 0, 0, 5 }, { 0, 0, 0, 5 }, { 0.80f, 0.20f, 0, 7 }, { 1.70f, 0.70f, 0.55f, 10 }, { 2.10f, 1, 1, 18 }
  };
  Sky sky = SKIES[1];
  float damp = 0, blown = 0, flash = 0, flashT = 9, strikeIn = 5, bolt[4] = {}, saidSky = 0;
  int kind = 1;
  double skyFor = 100;

  struct Clap {
    double at;
    float power;
  };

  std::vector<Clap> claps;

  // weather is below you when you are up here
  float high(double a, double b) const { return !planet::body ? (float)(1 - planet::step(a, b, eye.y + W.datum)) : 0.f; }

  float cover() const { return std::clamp(set_[Settings::CLOUDCOVER] + sky.cover * high(8000, 40000), -1.f, 2.6f); }

  // weather.inc
  void strike(float away, float side);
  void weather(float dt);

  // metres per second
  float windy() const {
    return planet::voxel() && !bubble ? 4.5f * set_[Settings::WIND]
           : planet::body || bubble   ? 0.f
                                      : sky.wind * set_[Settings::WIND];
  }

  // weather.inc
  void skyNumbers(Globals& g);

  Vec3 blastAt;
  float blast = 0, jolt = 0, waveHigh = 1;

  // ---- blasts, and things that come one after another: towers are built and rocks fall one a frame
  // type 0: a blast of strength size
  struct Job {
    double at;
    int type;
    float size;
    Vec3 p, v;
    bool upright;
  };

  std::deque<Job> jobs;

  // shows.inc
  void boom(Vec3 p, float power);
  void play();

  // ---- the powers (powers.inc)
  // as in powers.glsl and fx.vert
  enum Kind {
    HOLE = 1,
    TORNADO,
    PULLED,
    FLOATS,
    FLIPPED,
    SHIELD,
    WHIRL,
    PARTING,
    GEYSER,
    VOLCANO,
    HILL,
    PIT,
    FLOOD,
    DRAIN,
    QUAKE,
    PUSH,
    FIREBALL = 20,
    SHELL,
    BEAM,
    BOLT,
    METEOR,
    MUSHROOM,
    SPARK
  };

  enum Power {
    CANBOMB,
    CRATEBOMB,
    CLUSTER,
    IMPLODE,
    NUKE,
    DEPTHS,
    AIRSTRIKE,
    ONEMETEOR,
    SHOWER,
    THUNDER,
    ORBITAL,
    LASER,
    CHISEL,
    AXE,
    HAMMER,
    CANNON,
    GROW,
    SHRINK,
    TRACTOR,
    SHOVE,
    BLACKHOLE,
    TWISTER,
    ZEROG,
    FLIPG,
    DOME,
    SHAKEN,
    RAISE,
    SINK,
    ERUPT,
    SPOUT,
    FLOODED,
    DRAINED,
    SPIN,
    PART,
    TSUNAMI,
    LEAP,
    ROCKETJUMP,
    FREEZE,
    SLOW,
    BLOWUP,
    PUTBACK,
    CAMPFIRE,
    PLANCKDIVE,
    POWERS
  };

  struct PowerName {
    const char *group, *name, *what;
  };

  static constexpr PowerName POWER[POWERS] = {
    { "Bombs", "Can bomb", "Throw a can that goes off after 2 seconds." },
    { "Bombs", "Crate bomb", "Throw a crate that goes off after 5 seconds, twice as hard." },
    { "Bombs", "Cluster bomb", "A ball that bursts into eight smaller blasts." },
    { "Bombs", "Implosion", "Pulls everything together, then blows it apart." },
    { "Bombs", "Nuke", "A crater 20 m wide. Stand well back." },
    { "Bombs", "Depth charge", "Throw it in the water: it goes off on the bottom." },
    { "From above", "Air strike", "Nine bombs in a row, away from you." },
    { "From above", "Meteor", "One burning rock, where you look." },
    { "From above", "Meteor shower", "Sixteen of them in ten seconds." },
    { "From above", "Lightning", "A stroke where you look." },
    { "From above", "Orbital beam", "A beam from orbit that bores into the ground." },
    { "Hands", "Laser eyes",
      "Hold: burns lines into rock and ground and sets wood, trees and grass on fire. L works at any time. Wheel: width." },
    { "Hands", "Chisel", "Hold: cuts into rock and ground within reach. Wheel: width." },
    { "Hands", "Axe", "Hold: chops palms. They fall where the notch and their own lean take them. Chop the trunk into logs." },
    { "Hands", "Hammer", "Breaks rocks and crates into pieces you can pick up." },
    { "Hands", "Rock cannon", "Hold: a stream of fast rocks." },
    { "Hands", "Grow ray", "Hold on a rock, crate, ball or can." },
    { "Hands", "Shrink ray", "Hold on a rock, crate, ball or can." },
    { "Hands", "Tractor beam", "Hold: loose things come and hang in front of you." },
    { "Hands", "Force push", "Knocks everything in front of you away." },
    { "Fields", "Black hole", "Swallows sand, water and things for 14 seconds." },
    { "Fields", "Tornado", "Wanders off and takes loose things along." },
    { "Fields", "Zero gravity", "A bubble where nothing weighs anything." },
    { "Fields", "Flip gravity", "A bubble where things fall up." },
    { "Fields", "Shield dome", "Keeps rocks, sand and water away from you." },
    { "Ground", "Earthquake", "Shakes the ground for 8 seconds." },
    { "Ground", "Raise hill", "Pushes the ground up where you look." },
    { "Ground", "Sinkhole", "Lets the ground fall in where you look." },
    { "Ground", "Volcano", "Grows a cone and throws hot rock for 30 seconds." },
    { "Ground", "Geyser", "Water shoots up where you look." },
    { "Water", "Flood", "Pours water over the place you look at." },
    { "Water", "Drain", "Takes the water away where you look." },
    { "Water", "Whirlpool", "Look at the water." },
    { "Water", "Part the sea", "Opens a way through the water in front of you." },
    { "Water", "Giant wave", "The same wave as in the Showcase." },
    { "You, time", "Super jump", "About 10 m high on the planet." },
    { "You, time", "Rocket jump", "A blast under your feet." },
    { "You, time", "Freeze time", "Stops everything but you. Use it again to go on." },
    { "You, time", "Slow motion", "One fifth of the speed. Use it again to go back." },
    { "Sky", "Blow up", "The moon, or the planet when you are on the moon. Look at it. J does the same." },
    { "Sky", "Put it back", "Runs the explosion backwards." },
    { "Fire", "Campfire", "Stones, wood and a fire, where you look. What you throw in burns too." },
    { "Voxels", "Planck dive",
      "Look at anything near you, ground, water, trees or things, and shrink into it, down to 1.6e-35 m." }
  };

  // c: a direction or far end. v: metres per second. blow: how hard it blows up at its end (meteors)
  struct Effect {
    int kind;
    Vec3 p;
    float R, S, age, life;
    Vec3 c, v;
    float seed, blow;
  };

  std::vector<Effect> fx;

  struct Fuse {
    int slot, what;
    double at;
    float strength;
  };

  std::vector<Fuse> fuses;
  int power = LASER;
  bool using_ = false, etching = false, frozen = false, cutOnce = false, tractor = false, rayOn = false, bubble = false,
       bubbled = false;

  // deed: Globals::act
  float slowTo = 1, etchMode = 0, deed[4] = {}, shotIn = 0, swingIn = 0, toldFor = 0, shakeFor = 0, rumble = 0, picked = 0,
        floatIn = 0;
  char told[140] = {};
  Effect ray{};

  void tell(const char* s, float t = 4) {
    snprintf(told, sizeof told, "%s", s);
    toldFor = t;
  }

  float timeRate() const { return frozen ? 0.f : speedOfTime * slowTo; }

  void start(int kind, Vec3 p, float R, float S, float life, Vec3 c = {}, Vec3 v = {}, float blow = 0, float wait = 0) {
    if (fx.size() >= 60) fx.erase(fx.begin());
    fx.push_back({ kind, p, R, S, -wait, life, c, v, any(0, 1), blow });
  }

  void later(Job j) {
    jobs.insert(std::upper_bound(jobs.begin(), jobs.end(), j, [](const Job& a, const Job& b) { return a.at < b.at; }), j);
  }

  void blastAfter(float wait, Vec3 p, float strength) { later({ beach.simTime + wait, 0, strength, p, {}, false }); }

  void jerk(float k) { jolt = std::min(1.5f, jolt + k * set_[Settings::SHAKE]); }

  // There is no air to carry sound out there: only a dull rest comes through your suit
  float loud() const { return mute ? 0.f : set_[Settings::VOLUME] * (inSpace ? 0.18f : 1.f); }

  float groundAt(float x, float z) const {
    return float(std::max(planet::height(W.chart.dir(x, z)), planet::body ? -1e9 : 0.0) - W.datum);
  }

  bool playable() const { return beach.live() && (beach.liveFrames > 4); }

  // the place in the window that you point at, else one on the ground in front of you
  Vec3 spot(float ahead = 9, float most = 18) const {
    const float* s = beach.stateAt(18);
    if (s[3] > 0.5f && std::hypot(s[0] - eye.x, s[2] - eye.z) < most) return { s[0], s[1], s[2] };
    if (bubble) return add(eye, fwd(), ahead);
    const float x = eye.x + std::sin(yaw) * ahead, z = eye.z + std::cos(yaw) * ahead;
    return { x, groundAt(x, z), z };
  }

  // ---- fire. The card burns the ground and what lies about (shaders/fire.comp); the standing trees burn here, for they are
  // known here
  float fireFor = 0, spreadIn = 0;
  bool scorched = false;

  // powers.inc
  void ignite(const planet::Wood::Tree* t, float q);
  void burn(float dt, float rain);

  // ---- ice. Every blow makes cracks, hard ones a hole; the shape of both is worked out from the place, the seed and the size
  // (shaders/icecrack.glsl)
  struct Blow {
    planet::D3 n;
    float E = 0, reach = 0, goal = 0, hole = 0, was = 0, seed = 0, born = 0, broke = -9;
    bool due = false;
  };

  std::vector<Blow> blows;
  float iceSeen = 0;

  // powers.inc
  bool onIce(float x, float z) const;
  void iceBlow(float x, float z, float E, float hole = 0);
  void iceStep(float dt);
  void blastSeen(Vec3 p, float s);

  // palms that come down, one a frame
  struct Fell {
    std::array<int, 3> who;
    float at, side, kick;
  };

  std::vector<Fell> falling;

  // powers.inc
  const planet::Wood::Tree* palmAt(int place) const;

  // driftwood you look at becomes a thing that can be moved, cut and burnt. kick: less than 0 for a blow of the axe, else how
  // fast it flies off
  int driftLook = 0;

  // powers.inc
  bool touchDrift(float kick);
  void swing();
  void fallNext();
  void fellTrees(Vec3 p, float R);
  void meteor(Vec3 to, float strength, float R, float wait, Vec3 from = { 30, 62, 22 });
  void bomb(int type, float size, float speed, int what, float after, float strength);
  void poured_();

  // ---- a sandbox far out in space: a small piece of the world is opened round you, without ground and without weight
  double bubbleAt = 0;

  // powers.inc
  void openBubble();

  // ---- the other body blown up. Each remembers when; its picture is worked out from that in sky.frag
  struct Lost {
    bool on = false, back = false;
    float age = 0, seed = 0;
    int said = 0;
  };

  Lost lost[planet::BODIES];
  static constexpr float SPLIT = 1.6f;
  static constexpr float PULL_LATE = 1.3f;  // s until the sea feels it: gravity is as fast as light, over the way from our moon
  static constexpr int FALLING = 5;
  float skyFlash = 0;
  float seaPull = 1;  // how much of its waves the sea has: none without a moon
  bool seaTold = false;
  double arrives = -1;

  bool gone() const { return lost[planet::partner()].on; }

  // powers.inc
  float offTarget() const;
  void blowUp();
  void debris(Lost& l, float dt);
  void use(int P, bool press, float dt);
  void powers(float dt);
  void powerNumbers(Globals& g, float dt);
  void powerPage();
  void powerPanels(int w, int h);

  // ---- the dive (dive.h)
  Dive dive;

  // dive.inc
  void diveInto();
  void diveOn(float dt);
  void diveNumbers(Globals& g);
  void diveWords(int W, int H);

  // the spot you look at: water or ground, no further than 25 m
  bool looksAt(Vec3& p) const {
    const float *w = beach.stateAt(9), *s = beach.stateAt(0);
    const float* q = w[3] > 0 ? w : s;
    if (q[3] <= 0) return false;
    p = { q[0], q[1], q[2] };
    return std::hypot(p.x - eye.x, p.z - eye.z) < 25;
  }

  static float any(float a, float b) { return a + (b - a) * (rand() % 10000) / 10000.f; }

  enum Show { BLASTS, TOWER, WALL, ROCKRAIN, BALLRAIN, TIDE, CLEARALL };

  // shows.inc
  void show(int what);

  // ---- Alt with a ball of water or earth in your hand: the mouse comes free, and you draw the ball out by its ends. Alt again
  // puts the mouse back; a click drops it.
  bool keepOrb = false, strand = false, endHeld = false;

  // the two ends as the camera sees them: right, up, ahead
  Vec3 endA, endB, endOff;
  float orbBase = 0.1f;

  // hands.inc
  void stretchOrb(float);

  // ---- clouds: the pass that goes through them, and the ones you moved. Their places ride along with the wind, like the noise
  // they are made of
  struct Moved {
    planet::D3 from, to;
    double r;
  };

  std::vector<Moved> moved;
  int cloudHeld = -1, cloudOdd = 0;
  double cloudWide = 900;

  planet::D3 wind() const { return W.drift; }

  // clouds.inc
  void cloudNumbers(Globals& g);
  bool cloudAt(planet::D3& q) const;
  static double cloudCover(planet::D3 q, double cover);
  bool grabCloud();

  planet::D3 cloudOff;

  // clouds.inc
  void dragCloud();

  // menu.inc
  void menu(int W, int H);
  bool recordPage(bool& changed);
  void showcase();

  float saidFilm = 0;  // seconds the news of a finished film stays
  bool plain = false;  // nothing over the picture, for taking one

  // panels.inc
  void panels();
  void marker(int w, int h);

  // ---- the Pull tool: the ground you took hold of follows the mouse, in the upright plane that faces you
  static constexpr int PULL = 20;
  bool pulling = false;
  Vec3 pullAt;

  // editor.inc
  void pull(float dt);
  void editWorld();

  // ---- the shovel. E picks it up; LMB drives the blade into the sand you look at and lifts a load, LMB again tips the load
  // out there, RMB flings it. The load leaves as flying grains, so every litre that was dug lands somewhere again.
  // radius and depth of one bite (m), seconds in the sand, grains in a load
  static constexpr float BITE = 0.13f, DEEP = 0.10f, DIG = 0.16f, GRAINS = 160;

  enum Act { REST, SCOOP, TIP, FLING };

  Act act = REST;
  bool shovel = false, wasL = false, wasR = false;
  float load = 0, loadWet = 0, shake = 0, actT = 0, poured = 0, from = 0, pour[4] = {}, pourV[4] = {}, holdP[4] = {},
        holdQ[4] = { 0, 0, 0, 1 }, dig = 0;
  Vec3 mark;

  static Vec3 add(Vec3 a, Vec3 b, float k = 1) { return { a.x + b.x * k, a.y + b.y * k, a.z + b.z * k }; }

  static Vec3 mix(Vec3 a, Vec3 b, float t) { return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t }; }

  static Vec3 cross(Vec3 a, Vec3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }

  static Vec3 unit(Vec3 a) {
    float n = std::max(1e-6f, std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z));
    return { a.x / n, a.y / n, a.z / n };
  }

  static float ease(float t) {
    t = std::clamp(t, 0.f, 1.f);
    return t * t * (3 - 2 * t);
  }

  // hands.inc
  void useShovel(float dt);
  void spill(Vec3 p, Vec3 v, int n);
  void toss(int type, float size, float speed);

  Vec3 fwd() const { return { std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw) }; }

  void lookAt(Vec3 e, Vec3 t) {
    eye = e;
    float x = t.x - e.x, y = t.y - e.y, z = t.z - e.z;
    yaw = std::atan2(x, z);
    pitch = std::atan2(y, std::hypot(x, z));
  }

  bool crouching() const { return !fly && !editing && in.key[VK_CONTROL]; }

  // moving.inc
  void control(float dt);

  // ---- jumping, and flying far out, where there is no up: the mouse turns you about your own axes, Q and E roll, and you go
  // where you look
  bool airborne = false, inSpace = false;
  float jump = 0, roll = 0, pace = 1, turnX = 0, turnY = 0;

  // space.inc
  Vec3 right() const;
  bool deep() const;
  planet::D3 moonWay() const;

  // from the middle of the body you are at
  planet::D3 standAt() const { return under() * (planet::R + eye.y + W.datum); }

  // from you to the middle of the other one
  planet::D3 other() const { return wayTo(planet::partner()); }

  // where a body is, from the middle of the planet; the way from you to its middle
  planet::D3 middle(int b) const {
    if (b == 1) return moonWay() * planet::MOONWAY;
    if (b == 0) return {};
    const planet::D3 d = b == 2 ? planet::D3{ -0.62, 0.40, -0.55 } : planet::D3{ 0.70, 0.34, -0.48 };
    return planet::unit(home[0] * d.x + home[1] * d.y + home[2] * d.z) * (b == 2 ? 3.0e6 : 3.8e6);
  }

  planet::D3 wayTo(int b) const { return middle(b) - middle(planet::body) - standAt(); }

  // to one of the bodies, onto a place worth seeing
  void travel(int b);
  void travelPage();

  struct Frame3 {
    planet::D3 F, U, R, V;
  };

  // space.inc
  Frame3 frame3() const;
  void settle(planet::D3 p, const Frame3& q);
  void spaceMove(float dt, float f, float r);
  void nextBody();
  void goTo(int b);

  bool moonTurn = false, hadWorld = false, saidEarly = false;
  planet::D3 wasAt;
  Frame3 wasTo;

  // ---- the planet. eye is on the chart W.chart, its height over the sea is eye.y + W.datum
  planet::World W;
  Vec3 vel;
  planet::D3 home[3];
  bool tooled = false;
  planet::D3 toolsAt;
  int visits = 0;

  // ---- sandbox (sandbox.inc): material inventory, sparse bulk records and the live bridge to the engine
  bool sandboxOn = false, sandboxPrevL = false, sandboxPrevR = false, sandboxReady = false;
  sandbox::Inventory sandboxInv;
  sandbox::EditStore sandboxStore;
  sandbox::RecipeBook sandboxRecipes;
  // Latest F5 prospecting result for the sandbox HUD strip (regional density and node readings at the aim point).
  bool sandboxProspectValid = false;
  sandbox::DensityResult sandboxProspectDensity;
  sandbox::NodeReadings sandboxProspectNode;
  double sandboxProspectDepth = 0;
  double sandboxProspectRadius = 10.0;  // metres; clamped to 6..12 when F5 runs
  std::vector<sandbox::EngineEdit> sandboxQueue;  // edits for the engine, one brush edit per frame
  bool sandboxAimFix = false;  // put this frame's brush at sandboxAimAt instead of the look point
  float sandboxAimAt[3] = {};
  int sandboxHold = 0;  // frames to ignore sandbox clicks after a held aim point, until stateAt is fresh again
  uint64_t sandboxChart = 0;

  // ---- sandbox tunnels (tunnel.inc): chart mesh, portal mask, player light and collision handoff
  sandbox::PortalMask sandboxPortals;       // portal cells at tunnel mouths (sparse chart cell list)
  sandbox::TunnelMesh sandboxTunnelMesh;    // triangle-list mesh of the current chart
  uint32_t sandboxTunnelStoreRev = ~0u;     // store revision the mesh and portal cells were built for
  std::vector<uint64_t> sandboxPortalNodeIds;   // tunnel node ids whose portal cells were last refreshed
  std::vector<uint32_t> sandboxPortalNodeRevs;  // their node revision at that refresh
  bool sandboxPortalTouchValid = false;     // a ground edit can change portal cells near sandboxPortalTouch
  sandbox::PlanetAnchor sandboxPortalTouch; // the last ground edit anchor for that local portal refresh
  uint64_t sandboxPortalWin[2] = {};        // window key and chart the GPU portal mask was uploaded for
  uint32_t sandboxPortalWords = 0;          // uints in the portal bit mask
  bool sandboxTunnelDirty = true;           // rebuild mesh and portal cells before the next frame
  bool sandboxTunnelLoaded = false;
  bool sandboxHasTunnels = false;           // this chart has tunnel nodes (collision check runs only then)
  bool sandboxTunnelOn = false;             // the player is inside a tunnel volume or portal cell
  uint64_t sandboxTunnelNode = 0;           // node the player is inside
  sandbox::PlanetAnchor sandboxFeet;        // last resolved feet anchor inside the tunnel
  double sandboxFeetX = 0, sandboxFeetZ = 0;  // its local chart x and z

  planet::D3 under() const { return W.chart.dir(eye.x, eye.z); }

  // charts.inc
  void startPlanet();
  void placeOn(planet::D3 n, planet::D3 look, double above);

  // ---- the survival game (survival.h); null in the sandbox
  Survival* surv = nullptr;
  static inline Survival* clearedBy = nullptr;

  // something you cannot walk through, or can stand on: a box, turned; x and z of c are its middle
  struct Solid {
    Vec3 c;
    float sn, cs, hx, hz, low, high;
    float rise = 0;  // stairs: the top climbs by this towards -z

    float top(float v) const { return rise ? high + rise * std::clamp((hz - v) / (2 * hz), 0.f, 1.f) : high; }
  };

  struct Near {  // a thing the formulas put near you
    const Survival::Find* f;
    Vec3 p;
    Quat q;
    float far_;
    bool gone;
  };

  // --beach-shot terrain survival gallery: things put up to be looked at
  struct Shown {
    Vec3 p;
    Quat q;
    int kind;
    float seed, pose, glow;
    float size = 1;
  };

  std::vector<Shown> gallery;

  std::vector<Solid> solids;
  std::vector<Vec3> trunks;
  std::vector<Near> near_;
  std::unordered_map<uint64_t, int> blows_;  // of the axe into a log
  float caveGot[cave::ROCKS] = {}, roastFor = 0, caveBackYaw = 0;
  Vec3 caveBack;
  std::string prompt;
  Survival::Piece ghost;
  Survival::House ghostHouse;
  Survival::Thing ghostThing;  // the ghost of what stands free
  std::string ghostWhy;
  float standingOn = -1e9f;  // the floor you were on
  bool ghostOn = false, ghostNew = false, ghostFits = false;


  // survival.inc
  void mode(bool survival);
  void startSurvival();
  std::wstring survivalFile() const;
  void saveSurvival();
  Vec3 localOf(planet::D3 n, float y) const;
  void poseOf(const Survival::Find& f, Vec3& p, Quat& q) const;
  bool blocked(Vec3 a, Vec3 b, Vec3& at, int& what);
  float standing(float x, float z, float foot) const;
  void bump();
  void pieceAt(const Survival::House& h, const Survival::Piece& p, Vec3& at, float& turn) const;
  Survival::Piece snapped(int shape, Survival::House& house, bool& fresh, bool& fits, const char*& why);

  // survival_build.inc
  float turnAt(planet::D3 n, float turn) const;
  void thingAt(const Survival::Thing& t, Vec3& at, float& turn) const;
  Survival::Thing placed(int shape, bool& fits, const char*& why);
  Vec3 aimPoint();
  void buildPick(int shape);
  void buildKeys(const Input& mine);
  void buildMode(float dt, const Input& mine, bool press, bool pressR);
  bool hammerWork(const Input& mine, bool press);
  bool buildUse(bool doIt, std::string& words);
  bool lookedAt(int& piece, int& thing, float reach);
  void takeDown(int piece, int thing);
  void buildTick(float dt);
  void settleFalls();
  void buildSolids();
  std::vector<Shown> buildShown();
  float shelterHere();                    // 0..1: a roof above you, walls round you
  bool nearThing(int shape, float r) const;  // is a workbench, a furnace ... within r metres?
  void buildHud(int w, int h);
  void spill(const Survival::Thing& t);  // what a station held comes back to you
  bool eWaits = false;                   // E was pressed and has not acted yet

  // survival_home.inc: the furnishings
  static constexpr float DRY_TIME = 150, STEW_TIME = 25, REST_TIME = 14;  // seconds

  struct Lamp {
    int shape;
    float up, ahead, much;
  };

  int seat = -1;          // in things: what you sit on
  bool homeWarm = false;  // a hearth burns near you
  bool mapOpen = false;   // the journal's page shows the map on the table
  std::string storeName;  // of the store that is open
  double mapFor = 0;
  std::vector<uint8_t> mapWet;
  Survival::Thing homePlaced(const Survival::Home_& h, bool& fits, const char*& why);
  float homePose(const Survival::Thing& t) const;
  float homeGlow(const Survival::Thing& t) const;
  static const Lamp* lampOf(int shape);
  const Survival::Thing* hearthOf(const Survival::Thing& pot) const;
  void homeShown(std::vector<Shown>& out) const;
  static const char* nameOfPiece(int shape);
  bool homeUse(bool doIt, std::string& words);
  bool carveHome(float dt, bool down);
  void getUp();
  void sitKeys();
  void sitDown(float dt);
  void homeTick(float dt);
  int homeKinds() const;
  int openWindows() const;
  void mapPage();

  // survival_beasts.inc: the animals of the land
  std::shared_ptr<Herds> herds;
  void beastsOn(float dt);
  void beastsAbout();
  void beastMoves(BeastAnimal& a, float dt);
  BeastAnimal& beastPut(int kind, Vec3 p, float yaw);
  bool beastGround(int kind, float x, float z, bool squeeze = false) const;
  bool beastTree(float x, float z, float r, float* out) const;
  float beastSteer(const BeastAnimal& a, float wish, bool& open) const;
  void beastAlarm(BeastAnimal& a, Vec3 from);
  void beastHurt(BeastAnimal& a, float damage);
  void beastDie(BeastAnimal& a);
  void beastDrop(const BeastAnimal& a);
  void beastCall(int what, Vec3 at, float how);
  bool beastShot(Survival::Shot& o, Vec3 from, Vec3 tip);
  bool beastReach(bool doIt, std::string& words);
  template <class F>
  void beastStage(F put_);

  // survival_play.inc
  void gain(int item, int n);
  void hurt(float much, const char* why);
  void lookRound();
  void flyBirds(float dt);
  void swimFish(float dt);
  void flyThings(float dt);
  void enterCave(uint64_t id, Vec3 mouth, Vec3 outward);
  void leaveCave();
  void prepareCave();
  void caveOn(float dt);
  void strike();
  bool reachFor(bool doIt, std::string& words);
  void drinkUp();
  void craft(int i);
  void survive(float dt, const Input& mine);
  void creative(float dt);
  void stage(Globals& g);
  // survival_hands.inc: what the hands hold, put into the list stage is making
  using PutThing = std::function<void(Vec3 p, Quat q, int kind, float size, float seed, float pose, float glow)>;
  using PutLamp = std::function<void(Vec3 p, float much)>;
  int handShown = -1, handSwings = 0;  // what was drawn last, and how many blows there were
  float handUp = 0, handRun = 0, handWas = 0;
  double handAt = 0;
  void stageHands(const Globals& g, const PutThing& put, const PutLamp& light);
  void survivalWords(int w, int h);

  // survival_craft.inc: the crafting screen
  struct CraftScreen {
    int chosen = -1, laid[4] = { -1, -1, -1, -1 };  // in BOOK; or what you have laid down to see what comes of it
    int shelf = 0, from = 0, bagFrom[2] = {};  // the shelf of the book, and the first rows that are seen
    bool only = false, enter = false, shift = false, creative = false;  // shift: for tests
    int more = 0, last = -1;  // how many of the last recipe are still to be made
    int drag = -1, downX = 0, downY = 0, downAt = -1;
    bool dragging = false;
    int station = 0, page = 0;  // page: the menu's other page, for Esc
    double at = 0, doneAt = -9;
    float board[8] = {};  // what the board was made for

    struct Hot {  // for tests: where things can be pressed
      int what, which;
      float x, y, w, h;
    };

    std::vector<Hot> hot;
  } craft_;

  int pictureOf(int kind, float seed = 7, float pose = 0, float glow = 0);
  int pictureOfItem(int item);
  int pictureOfPiece(int shape);
  int pictureOfRecipe(int i);
  void craftPictures();
  void drawPicture(int which, float x, float y, float size, float bright = 1, float alpha = 1, bool grey = false);
  bool craftFits(int i) const;
  int craftMany(int i) const;
  void craftGo(int i, int n);
  void craftTick(float dt);
  void craftDone();
  void craftScreen(int W, int H);
  void chestScreen(int W, int H);

  // survival_forge.inc: the stations, what is done at them, the journal and the goals
  static constexpr int JOURNALPAGE = 100, GOALS = 14;  // a page of the menu that is no page of settings
  static constexpr float CHAR_TIME = 40, RACK_TIME = 180;  // seconds: a log to charcoal, a hide to leather

  struct Station {
    int shape = 0;
    uint64_t key = 0;
    Vec3 at;
    float turn = 0;
  };

  struct Thing {  // to be drawn; kind 0: a light only
    Vec3 p;
    Quat q;
    int kind;
    float size, seed, pose, glow;
  };

  std::vector<std::pair<uint64_t, Vec3>> pageSpots;  // the journal pages that lie near you
  std::vector<Station> stations() const;
  bool stationNear(int shape, float far_) const;
  bool stationSeen(Station& out, int shape) const;
  float stationGlow(const Vec3& at) const;
  float sunUp(float a) const;
  void sleepAt();
  void sparks(Vec3 at, int n, bool steam);
  void startForge(int shape);
  bool forgeBlow();
  void jobDone(int job);
  void openPage(int page);
  bool forgeReach(bool doIt, std::string& words);
  void forgeTick(float dt);
  std::vector<Thing> forgeThings();
  bool goalDone(int i) const;
  const char* goalWords() const;
  void journalPage();

  // the land animals: a blow or a shot from here that way. true: it hit one
  bool hitBeast(Vec3 from, Vec3 dir, float reach, float damage);

  // charts.inc
  void closeWindow();

  // moving.inc
  void planetMove(float dt, float f, float r, float sp);
  void planetGround(float dt, bool low);

  // charts.inc
  void planetFrame();

  // the last frame's camera, for putting frames together. A chart that changes under you takes it along
  Vec3 lastCam[4];
  bool hadFrame = false;
  uint32_t shiftNo = 0;
  float note = 0;

  // charts.inc
  void cameraTurned(float turn, float x0, float z0);

  // sandbox.inc
  void sandboxInit();
  void sandboxControl(float dt);
  void sandboxFrame(Globals& g, float dt);
  void sandboxHudWords(int W, int H);
  void sandboxChartChanged();
  void sandboxLocal(const sandbox::PlanetAnchor& a, float out[3]) const;
  bool sandboxTarget(const sandbox::AnalyticAdapter& world, sandbox::RayHit& out) const;
  void sandboxBrushDig(float radius, float rate, float step);
  bool sandboxHarvest();
  bool sandboxPlace();

  // tunnel.inc
  std::string sandboxTunnelPath() const;
  void sandboxLoad();
  void sandboxSave() const;
  void sandboxTunnelChanged();
  void sandboxTunnelUploadMesh();
  void sandboxTunnelUploadPortal();
  void sandboxTunnelFrame(Globals& g, float dt);
  bool sandboxTunnelDig(const Vec3& aimDir, bool widen);
  bool sandboxTunnelSupport();
  bool sandboxTunnelMove(float dt, bool low);

  // frame.inc
  void packPart(Globals& g);
  void picturePart(Globals& g, double dt);
  Vec3 planetSun(Vec3 s) const;
  void hear();
  void listen();
  int footing();
  int listenIn = 0;  // frames until the place is listened to again
  void frame(double dt);
};
