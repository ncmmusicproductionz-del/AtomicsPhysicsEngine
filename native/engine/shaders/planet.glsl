// The planet: one set of formulas for its ground, its ocean and its light, from a grain of sand under your feet to the whole
// globe. Positions near you are metres on a flat chart that touches the globe (x, z) with height y. Floats cannot hold a place on
// a globe of 600 km to a millimetre, so the program works out in double precision where the chart touches every octave of noise
// (I: whole cells, F: the rest), and the shaders only ever add the small step `dl` from there, in units of the radius. planet.h
// holds the same formulas for the processor: change both.
layout(buffer_reference, scalar) buffer Planet {
  vec3 X;
  float R;  // axes of the chart in the planet's own space, radius (m)
  vec3 N;
  float sea;  // where the chart touches; height of the sea in the chart's heights
  vec3 Z;
  float alt;  // height of the camera above the sea
  // the same axes under the camera; sine of the lowest angle that still shows sky
  vec3 cx;
  float y0;
  vec3 cn;
  float dark;  // how much of the air is below the camera, 0 at the ground to 1 in space
  vec3 cz;
  float turn;  // when the chart changes: how far it turned (page.comp)
  vec3 cd;
  float shift;  // cn - N; when the datum changes: what to add to every height
  // first cell of the simulated window; 1 = there is one; 1 = all of it is new, 2 = the same because the chart changed and you
  // may be holding something
  ivec4 win;
  ivec4 old;  // the same for the last frame
  // the rings of the mesh: radius of ring 200, growth to ring 330, growth after it to ring 420, and how many of these rings one
  // ring of the mesh stands for
  vec4 ring;
  vec4 spot;  // where the tools lie and where you were and are on a changed chart
  vec4 from;
  ivec3 I[28];
  vec3 F[28];
  float f[28];
  // swell of the open sea: direction, waves per radius, phase where the chart touches
  vec3 D[6];
  float kR[6], ph[6];
  // the two maps of tree shadows. Now: first cell x, z, which map, 1 = it can be used. Next: first cell, first row, rows to work
  // out this frame
  ivec4 shNow, shNext;
  // waterfalls near you, three places each: where the lip is (from N), height of the bluff; the way it falls, metres to the
  // river; to its right, how far from you
  vec4 fall[12];
  ivec4 falls;  // how many; 1 = the first is close enough to run
  // palms somebody has chopped: place in the table of trees, how far up the trunk (0 to 1), how deep (share of the thickness; 1:
  // only the stump stands), which side
  vec4 cuts[64];
  // what grows where you are, 0 to 1 each: desert, jungle, cherry hills, cold land (climeOf in planetground.glsl)
  vec4 clime;
  // trees that burn or have burnt: place in the table of trees, how hard, how much is burnt, how far up the flames have got
  vec4 burn[64];
  // 1 = something burns, 1 = something is burnt here, rain (0 to 1), how many places of burn[] are used
  vec4 fire;
  vec4 ice[32];  // blows on the ice near you, two places each (icecrack.glsl)
  ivec4 ices;  // how many; 1 = one of them has just broken through; 1 = redwoods stand near (tree.comp); 1 = this is the
  // survival planet (WILD)
  vec4 knock;  // the last blast: where, and when. It shakes icicles off
  // where the chart touches on its face of the cube, the same squares as the trees stand on: tangents, and how far into a square
  vec4 farm;
  ivec4 farmI;  // which face; 1 = the near side of it is the negative one; which square
  // what people left near you (props.glsl): x, height over the sea, z, which + how far it is turned round (0 to 1); how many
  vec4 props[12];
  ivec4 propN;
  // the outer worlds (blockmarch.glsl). For each face of the cube the two walls between columns that lie near you: normal and
  // distance, then across them and distance from the middle; which columns they are, and (x of the three) the face turned to you
  vec4 blockN[12], blockT[12];
  ivec4 blockI[6];
  ivec4 blockNow[24];  // per face and level: the first column kept, now and the frame before
  ivec4 blockOn;  // 1 = this is one; which bodies the next two are; what is mixed into their land at another star
  vec4 worlds[2];  // other bodies in the sky, besides g.moon: the way there, sine of half their width
  vec4 floors[48];  // survival: what somebody built on the ground, x, -, z, how far round it nothing grows; propN.z of them
  // runtime planet scale: radius, macro growth, detail growth, farm turn; then the seven planet octaves and three cloud octaves;
  // then seasons: spin axis xyz, sin(theta - lag), sin(declination), hour angle, cloud cover, rain;
  // then atmosphere top, Rayleigh scale height, Mie scale height, and reversed-Z near distance
  float build[28];
  // tectonic landforms of the survival planet (planet.h tectonicArcs): 16 boundary arcs, four vec4 each (start dir
  // and style; end dir and overriding side; height and width over R; scarp offset, centre and span), and how many are used
  vec4 arc[64];
  ivec4 arcN;
  // volcanoes of the survival planet (planet.h volcanoes): 12 vents, two vec4 each (centre+kind,
  // radius+height+crater+depression), and how many are used
  vec4 volcano[24];
  ivec4 volcN;
  // x: world seed, 0 for the default land; XORed into the noise seeds on both sides. The rest is 0 at home, and packed in bytes at
  // another star. y: which air (0 away from the planet), how much the land is raised (m, signed), heat (hundredths, signed).
  // z: which leaves (0 away from the planet), rain (hundredths, signed), then air and leaves once more, for the planet in the sky.
  // w: the moon. 3 bits colour, 5 how its great craters are turned, 10 its size (thousandths), 4 how many great craters
  ivec4 seed;
  // Solar System sky bodies, written by the processor in double precision after subtracting the camera position.
  // count.x bodies follow, four vec4 each: (direction xyz, sine of angular radius), (albedo rgb, appearance style),
  // (direction to the Sun in chart axes xyz, relative irradiance 1/r_AU^2), (spin axis xyz in chart axes, spin phase).
  ivec4 solarCount;
  vec4 solar[512];
  // solid planets of the home system: x appearance style (0 none, 1 Mercury .. 8 Makemake), y air kind (0 none, 1 Venus dense,
  // 2 Mars thin), z and w spare
  ivec4 solid;
};
