// struct Game: everything that is known about the game while it runs, with its small functions. The large ones are only named
// here; the line above them says in which file they are. The order of the data is the order in which it is set up.

// how a thing is turned, x y z w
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
  tickets::Draft ticket;  // F1 report: screenshot, category and what the player wrote
  int ticketScroll = 0;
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
        speedOfTime = 1, hint = 25;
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
  static constexpr const char* STUFF[6] = { "Sand", "Dirt", "Gravel", "Moss", "Water", "Lava" };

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
  float grav() const { return bubble ? 0.f : set_[Settings::GRAVITY] * (float)planet::pullOf(planet::body); }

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
  // seasons and calendar: spin axis from the start point, year angle from the UTC timestamp, sun and air temperature
  double simUtcSeconds = 0, timeScale = 1.0, systemZoneOffset = 0;
  bool syncDateWithSystem = false, syncDateOnly = false, clockInit = false;
  planet::D3 spinAxis() const;
  double yearAngle() const;
  double longitudeDeg() const;
  double localSolarHour() const;
  void updateClock(double dt);
  planet::D3 sunVectorFor(float a, double theta) const;
  Vec3 sunHomeFor(float a, double theta) const;
  planet::D3 sunVector() const { return sunVectorFor(sunAngle, yearAngle()); }
  float airTempC(const planet::D3& n, double height) const;

  // metres per second
  float windy() const {
    return planet::columnWorld() && !bubble ? 4.5f * set_[Settings::WIND]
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
    SPARK,
    DUST,   // over the ground, away from a blast
    PLUME,  // the smoke that stays
    MARK,   // a ring on what you point at: S 0 to 1 how near it is to going off, blow 1: right where you look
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
    { "Bombs", "Can bomb", "Throw a can that goes off after 2 seconds. Other cans near it go off too." },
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
    { "Hands", "Axe", "Hold: fells any tree. It falls to the side you cut, by its own weight. Chop the trunk into logs." },
    { "Hands", "Hammer", "Breaks rocks and crates into pieces you can pick up." },
    { "Hands", "Rock cannon", "Hold: a stream of fast rocks." },
    { "Hands", "Grow ray", "Hold on a rock, crate, ball or can." },
    { "Hands", "Shrink ray", "Hold on a rock, crate, ball or can." },
    { "Hands", "Tractor beam", "Hold: loose things come and hang in front of you." },
    { "Hands", "Force push", "Knocks everything in front of you away." },
    { "Fields", "Black hole", "Swallows sand, water, things and houses for 14 seconds." },
    { "Fields", "Tornado", "Wanders off, takes roofs and trees down and whirls the planks round." },
    { "Fields", "Zero gravity", "A bubble where nothing weighs anything." },
    { "Fields", "Flip gravity", "A bubble where things fall up." },
    { "Fields", "Shield dome", "Keeps rocks, sand and water away from you." },
    { "Ground", "Earthquake", "Shakes the ground for 8 seconds. Trees fall and houses come apart." },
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
    { "Deep dive", "Planck dive",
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
  float markFor = 0, markWide = 0;  // seconds that the ring of the brush stays after the wheel changed it; how wide it was
  void marks(std::vector<Effect>& list, float dt);

  // stars.inc
  struct Away {
    bool on = false, seen = false;  // seen: you look at `aim`
    uint32_t land = 0, homeSeed = 0;
    universe::V3 here;  // light years from home
    universe::Star at, to, aim;
    universe::Planet world;
    float heat = 0, warp = 0;  // heat: K of the sun here, 0 at home. warp: 0 to 1, how much of the picture the jump has
    int phase = 0;             // 1: leaving, 2: coming out
  } star_;

  universe::Sky sky_;
  bool away() const;
  bool hidden(planet::D3 d) const;
  void starsOn(float dt);
  // which star you are at, kept in a file, so that the sandbox goes on there
  std::wstring starFile() const { return docs + L"\\..\\saves\\star.txt"; }
  void keepStar(const std::wstring& file) const;
  void backToStar(const std::wstring& file);
  void jumpTo(const universe::Star& s);
  void jumpAnywhere();
  void land(const universe::Star& s);
  void starMarks(int w, int h);

  // fields.inc
  float ravageIn = 0, tickIn = 0, hitStop = 0;  // hitStop: seconds that the world holds its breath as a nuke lands
  bool fieldsOn() const;
  Vec3 fieldAt(Vec3 p, Vec3 v, float light, float& fall, bool& inside) const;
  void ravage(float t);
  void chain(Vec3 p, float power);
  float slowTo = 1, etchMode = 0, deed[4] = {}, shotIn = 0, swingIn = 0, toldFor = 0, shakeFor = 0, rumble = 0, picked = 0,
        floatIn = 0;
  char told[140] = {};
  Effect ray{};

  void tell(const char* s, float t = 4) {
    snprintf(told, sizeof told, "%s", s);
    toldFor = t;
  }

  float timeRate() const { return frozen ? 0.f : speedOfTime * slowTo * (hitStop > 0 ? 0.08f : 1.f); }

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
    const planet::D3 n = W.chart.dir(x, z);
    return float(std::max(road::height(n, planet::height(n)), planet::body ? -1e9 : 0.0) - W.datum);
  }

  double terrainAt(const planet::D3& n) const { return road::height(n, planet::height(n)); }

  // the road or embankment height under x, z, when a road touches that place
  bool roadGround(float x, float z, float& out) const {
    const planet::D3 n = W.chart.dir(x, z);
    bool on = false;
    const double h = road::height(n, planet::height(n), &on);
    if (!on) return false;
    out = float(std::max(h, planet::body ? -1e9 : 0.0) - W.datum);
    return true;
  }

  // road.inc
  uint64_t roadChart = 0;
  bool roadToolOn = false, roadHasStart = false, roadToolPrevL = false, roadToolPrevR = false;
  double roadStartX = 0, roadStartZ = 0;
  uint32_t roadMarkPreset = road::kMarkAll;  // marking rule for new junctions and split nodes
  char roadToolInfo[200] = {};  // live preview line for the road tool HUD
  void makeRoads();
  void updateRoadMesh();
  bool roadRaycast(double& x, double& z, float maxDist = 140.f) const;  // ray onto H_final in the view chart
  void updateRoadPreview();  // live snapped point, snap type, elevation and pending geometry
  void roadTool(float dt);  // road placement and edit tool (F6) and marking editor (F8)
  void roadTraffic(float dt);  // lane-graph autonomous traffic (F10)

  bool playable() const { return beach.live() && (beach.liveFrames > 4); }

  // the place in the window that you point at, else one on the ground in front of you
  Vec3 spot(float ahead = 9, float most = 18) const {
    const float* s = beach.stateAt(18);
    if (s[3] > 0.5f && std::hypot(s[0] - eye.x, s[2] - eye.z) < most) return { s[0], s[1], s[2] };
    if (bubble) return add(eye, fwd(), ahead);
    if (s[3] > 0.5f) {  // too far away: as far that way as it goes
      const float k = most / std::hypot(s[0] - eye.x, s[2] - eye.z), x = eye.x + (s[0] - eye.x) * k, z = eye.z + (s[2] - eye.z) * k;
      return { x, groundAt(x, z), z };
    }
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
    bool palm = false;  // felled with the axe
  };

  std::vector<Fell> falling;

  struct Tipping {  // a tree on its way down (felling.inc)
    std::array<int, 3> who;
    float a, w;  // how far it leans, radians, and how fast
    int hits = 0;
  };

  std::vector<Tipping> tipping;
  std::map<std::array<int, 3>, float> shudder;  // trees that tremble under the axe
  std::array<int, 3> trimmed{ -1, 0, 0 };       // the fallen tree you work on, and how many blows it had
  float trims = 0;
  float axeBite = 1;  // how deep a blow goes against that of a stone axe

  void bite(const planet::Wood::Tree& t, const std::array<int, 3>& who, const float* s);
  void sandboxFellTree(const planet::Wood::Tree& t, const planet::Cut& c);
  void topple(const planet::Wood::Tree& t, const Fell& f);
  void tipOn(float dt);
  void trunkSolids();
  Vec3 onTrunk(const planet::Wood::Tree& t, const planet::Cut& c, float y, float out = 0) const;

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
  int cloudNew = 0, cloudBody = -1, cloudChart = -1;  // frames in which the clouds are made anew, and where they belong
  uint32_t cloudWorld = 0;
  planet::D3 cloudPlace;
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
  void ticketDialog(UI& ui, int W, int H);
  void ticketInput(wchar_t ch, bool submit = false);
  void ticketSave();
  void ticketCancel();
  void ticketOpen();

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
  static constexpr float LEDGE = 1.3f;  // m: ground that is this far below your feet is not walked down but fallen down
  // half the weight of a litre of water times the area and the shape of a body, against 75 kg, feet first (1/m)
  static constexpr float SWIM_DRAG = 0.5f * 1000 * 0.9f * 0.12f / 75;

  // how fast you get on in water `deep` metres deep. Your legs push as hard as on land, m k (v0 - v), the water holds you back with
  // rho Cd A v^2 / 2 over what it covers of you; where the two are equal lies the speed
  static float wading(float v0, float deep) {
    const float c = 0.5f * 1000 * 1.0f * 0.60f / (75 * 8.f) * std::clamp(deep / 1.8f, 0.f, 1.f);
    return c * v0 < 1e-4f ? v0 : (std::sqrt(1 + 4 * c * v0) - 1) / (2 * c);
  }

  float jump = 0, roll = 0, pace = 1, turnX = 0, turnY = 0;

  // space.inc
  Vec3 right() const;
  bool deep() const;
  planet::D3 moonPosition() const;
  planet::D3 starMoon() const;
  planet::D3 moonWay() const;

  // from the middle of the body you are at
  planet::D3 standAt() const { return under() * (planet::R + eye.y + W.datum); }

  // from you to the middle of the other one
  planet::D3 other() const { return wayTo(planet::partner()); }

  // where a body is, from the middle of the planet; the way from you to its middle
  planet::D3 middle(int b) const {
    if (b == 1) return moonPosition();
    if (b == 0) return {};
    if (b == planet::ROCK) return { planet::rock.x, planet::rock.y, planet::rock.z };
    const planet::D3 d = planet::sys.at[b - 2];
    return planet::unit(home[0] * d.x + home[1] * d.y + home[2] * d.z) * planet::sys.far_[b - 2];
  }

  planet::D3 wayTo(int b) const { return middle(b) - middle(planet::body) - standAt(); }

  // to one of the bodies, onto a place worth seeing
  void travel(int b);
  void travelPage();
  std::string bodyName(int b) const;

  struct Frame3 {
    planet::D3 F, U, R, V;
  };

  // space.inc
  Frame3 frame3() const;
  void settle(planet::D3 p, const Frame3& q);
  void spaceMove(float dt, float f, float r);
  void nextBody();
  void goTo(int b);

  // loose rocks near you, the nearest first. Where they are is a formula of the place in space, so they are always the same
  std::vector<planet::Loose> rocks;
  planet::D3 moonWas{};  // where the moon was a frame ago (spaceMove)

  // those the laser cut in two (space.inc). n: across the cut, off: how far it passes from the middle, in radii; gap: how far each
  // half has drifted from it by now, in radii
  struct SlicedRock {
    uint32_t seed;
    planet::D3 n;
    double off = 0, gap = 0;
    float age = 0;
  };

  std::vector<SlicedRock> slicedRocks;
  std::vector<std::pair<uint32_t, planet::D3>> beamRocks_;  // the beam is crossing it: where it came in, seen from you
  bool beamRockWas = false;
  void beamRocks(float dt);
  SlicedRock* slicedRock(uint32_t seed) {
    for (SlicedRock& o : slicedRocks)
      if (o.seed == seed) return &o;
    return nullptr;
  }
  planet::D3 rocksAt{ 1e30, 0, 0 };
  float rocksT = -1e9f;
  void findRocks();
  void rockNumbers();
  double toRock(const planet::Loose& l) const {  // from you to its middle (m)
    const planet::D3 d = planet::D3{ l.x, l.y, l.z } - middle(planet::body) - standAt();
    return std::sqrt(planet::dot(d, d));
  }

  // coming down through the air: how hot the gas in front of you is (K), and how hard it presses (m/s2)
  float entryPress = 0;  // m/s2
  void entry(float dt);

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

  // Sandbox has one too, for what stands about there (homestead.inc); only in the survival game somebody plays it
  bool plays() const { return surv && playing_; }

  bool playing_ = false;
  static inline Survival* clearedBy = nullptr;

  // ---- the survival planet's live interior and planet-scale tectonics (survival_tectonics.inc). Runtime only: the
  // plate world starts again with each visit to the survival world and the survival save stays as it was.
  std::unique_ptr<sandbox::PlateTectonics> tectWorld;  // null outside the survival game
  struct TectonicLogEntry {
    float magnitude = 0, depthM = 0, age = 0;  // age in real seconds ago
    int feature = 0;                           // sandbox::TectonicFeature
  };
  double tectAccum = 0, tectTime = 0;          // real-time accumulator, geological seconds simulated
  double tectLastMagnitude = 0, tectLargestMagnitude = 0;
  double tectSurfaceK = 0, tectSurfaceG = 0;   // interior sample at the surface under the player
  double tectSlabLengthM = 0, tectSlabThicknessM = 0, tectSlabTipDepthM = 0, tectSlabTipCoreK = 0, tectSlabTipAmbientK = 0;
  double tectSlabSinkMps = 0, tectBrittleDepthM = 0;
  float tectShake = 0, tectQuiet = 999.f, tectLoad[3] = {};  // decay left, seconds since felt, load of 3 nearest faults
  int tectPlates = 0, tectFaults = 0, tectSlabs = 0, tectSeismogenic = 0, tectDeepNodes = 0;
  int tectNearFault[3] = { -1, -1, -1 }, tectNearStyle[3] = {};  // three nearest boundary faults to the player
  double tectNearDistM[3] = {}, tectNearestFaultM = 0, tectNearestSlabM = 0;
  int tectEvents = 0, tectFelt = 0;
  int tectEpochs = 0, tectBorn = 0, tectRetired = 0, tectSplits = 0, tectMerges = 0, tectScarps = 0;
  double tectScarpM = 0;
  struct VolcanoLogEntry {
    float age = 0, volumeM3 = 0, columnM = 0, intensity = 0;  // age in real seconds ago
    int kind = 0, style = 0;                                   // sandbox::VolcanoKind, sandbox::EruptionStyle
    bool caldera = false;
  };
  int tectVolcanoes = 0, tectVolcanoMelting = 0, tectVolcanoNearest = -1;
  int tectEruptions = 0, tectVolcanoExplosive = 0, tectCalderas = 0, tectVolcanoKind = 0;
  double tectNearestVolcanoM = 0, tectVolcanoPressureFrac = 0;
  std::vector<VolcanoLogEntry> tectVolcanoLog;  // newest first
  std::unique_ptr<sandbox::VortexRingSystem> tectRings;  // steam rings from basaltic vents (real-time)
  int tectRingsMade = 0, tectRingsActive = 0, tectRingsGone = 0, tectNearestRing = -1;
  double tectNearestRingM = 0, tectRingRadiusM = 0, tectRingCoreM = 0, tectRingAltitudeM = 0, tectRingCloud = 0,
         tectRingFormation = 0;
  std::vector<TectonicLogEntry> tectLog;  // newest first
  // The local hillside patch near the player: rain builds perched water and quakes add Newmark displacement.
  std::unique_ptr<sandbox::AnalyticAdapter> tectAdapter;       // world interface for the geology strata
  std::unique_ptr<sandbox::LandslideModel> tectSlopeModel;     // Section 6 infinite-slope, rain and Newmark model
  std::unique_ptr<sandbox::LiquefactionModel> tectLiquefaction;  // Section 7 cyclic pore-pressure and sand-boil model
  std::unique_ptr<sandbox::EnsoModel> tectEnso;                // equatorial ocean-atmosphere oscillator
  sandbox::EnsoState tectEnsoState;
  sandbox::SinkholeCoverState tectSinkhole;                    // Section 8 cover-collapse coupling state
  double tectEnsoClock = 0.0, tectEnsoT_E = 0.0, tectEnsoRainMult = 1.0, tectEnsoDipole = 0.0;
  bool tectSlopeReady = false, tectSlopeRooted = true;
  bool tectLiquefiedAnnounced = false, tectSandBoilSeen = false;
  sandbox::LandslideState tectSlope;
  sandbox::LiquefactionState tectLiquefied;
  double tectSlopeAngleRad = 0;
  int tectSlides = 0, tectSandBoils = 0;
  double tectLastSlideDisplacementM = 0, tectLastSlideRunoutM = 0, tectLastSlideDepositM = 0;
  float tectLastSlideAge = -1.f;  // real seconds since the last slide, negative when none
  int tectStructuresCracked = 0, tectStructuresCollapsed = 0;  // player-built pieces and things hurt or lost to quakes
  // swimming: stroke oscillator state, surge, stamina speed factor and current head depth
  double swimPhase = 0.0;
  int swimStroke = 0;
  float swimSpeedCmd = 0.f, swimEffort = 0.f, swimHeadDepthM = 0.f, swimSurge = 1.f, swimSpeedFactor = 1.f;
  bool swimActive = false;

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
    const Survival::Piece::Cut* cut = nullptr;  // where the laser went through it
    int cuts = 0;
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
  void mode(bool survival, bool zaluskia = false);

  // homestead.inc
  struct Farm {
    planet::D3 n, f;
    double worth = -1e9;
    int tries = 0;
    bool up = false;
  };

  std::map<uint64_t, Farm> farms;
  std::wstring guestFile() const;
  void makeGuest();
  void lookOn(float dt);
  void farmsOn();
  void raiseFarm(Farm& o);
  bool toFarm();
  uint64_t farmOf(const Farm* o) const;

  // wreck.inc
  void shatter(int shape, Vec3 at, float turn, float mid, Vec3 box, Vec3 from, float push);
  void wrecksOn(float dt);
  void blastBuilt(Vec3 p, float R, float push = -1);

  struct BeamOn {  // a piece of a house the laser is crossing: where it came in and where it is now
    Survival::Piece piece;
    Vec3 in, out;
    bool edge, now;
    bool free_ = false;  // not a piece but something that stands about: that is `thing`
    Survival::Thing thing;
  };

  std::vector<BeamOn> beamOn;
  bool beamWas = false;
  float beamFar = 0;
  void beamBuilt(float dt, float reach);
  bool slicePiece(const BeamOn& o);
  // the trunk the beam is on: which tree, where it stands, on which side of it the beam came in, how long it has rested there
  struct BeamTree {
    std::array<int, 3> who{ -1, 0, 0 };
    Vec3 at;
    float in = 0, high = 0, rest = 0;
  } beamTree;
  void beamWood(float dt);
  bool sliceThing(const BeamOn& o);
  void afterSlice();
  void tearDown(const std::vector<bool>& piece, const std::vector<bool>& thing, Vec3 from, float push);
  void startSurvival();
  std::wstring survivalFile() const;
  // the file surv came from. By the time a world is saved the seed may already be the one of the next world
  std::wstring survIn;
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
  void fallsOn(float dt);
  void settleFalls();
  void buildSolids();
  std::vector<Shown> buildShown();
  float shelterHere();                    // 0..1: a roof above you, walls round you
  bool coveredAt(Vec3 p) const;           // a roof or a hung cloth over it
  bool driesAt(Vec3 p) const;
  bool dryRack(uint64_t key) const;       // the rack stands under one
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

  // survival_curios.inc: the things of the camp that work
  static constexpr float TRIPOD_TIME = 7;  // seconds to roast what hangs there

  struct Swing {  // a pendulum or a needle: its angle and how fast it turns
    float at = 0, speed = 0;
  };

  std::unordered_map<uint64_t, Swing> swings;                 // by where the thing stands
  std::unordered_map<uint64_t, std::pair<bool, planet::D3>> hollows;  // the cave each needle points to
  int weatherNext = 2;                                       // the sky that comes after this one
  Survival::Thing curioPlaced(int shape, Vec3 to, bool& fits, const char*& why);
  Vec3 skyAxis() const;
  float curioPose(const Survival::Thing& t);
  float gust() const;
  static void harpNote(float speed, int& string, float& hz, float& loud_);
  float glassPressure() const;
  const planet::D3* hollowNear(const Survival::Thing& t);
  std::string bearingWord(float dx, float dz) const;
  bool curioUse(bool doIt, std::string& words);
  void curioTick(float dt);
  void curioHud(int w, int h);
  void shockFelt(Vec3 p, float strength);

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
  bool headUnderWater() const;
  bool inDeepWater() const;
  float waterTop() const;
  float waterBed() const;
  bool deepWater(float dt);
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
  void chartOn();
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
  float generatorGlow(const Survival::Thing& t) const;
  float sunUp(float a) const;
  void sleepAt();
  void sparks(Vec3 at, int n, bool steam);
  void startForge(int shape);
  bool forgeBlow();
  void jobDone(int job);
  void openPage(int page);
  bool forgeReach(bool doIt, std::string& words);
  void forgeTick(float dt);
  void powerTick(float dt);

  // survival_tectonics.inc: the plate mosaic, boundary faults, slabs, earthquakes and landforms of the survival world
  void tectonicsInit();
  void tectonicsClear();
  void tectonicsAdvance(double geologicalSeconds);
  void tectonicsTick(float dt);
  void tectonicsFelt(const sandbox::TectonicEvent& e);
  void tectonicsEruption(const sandbox::VolcanoEruption& e);
  void tectonicsShakeStructures(float s, double magnitude);
  void syncTectonicLandforms();
  void refreshTectonicSnapshot();
  void tectonicsLandslideAnchor();
  void tectonicsLandslide(double realDt);
  void tectonicsLandslideReport(bool shaken);
  void tectonicsJournal();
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
  void toLand(uint32_t seed);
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
