# Atomics Physics Engine

A physics sandbox on a whole planet, written from scratch in C++ with its own Vulkan renderer. Walk on the beach, dig the sand, pick up the sea and throw it, blow things up, then take off, fly through the clouds and out into space, and land anywhere else on the globe.

No game engine and no physics library: the renderer, the water, sand and rigid body physics, the clouds and the planet are all in `native/`.

![The planet from space](docs/images/space.jpg)

## What you can do

- **Water you can hold.** The sea near you is simulated on the GPU. Hold the left mouse button to lift a ball of water out of it, stretch it, drop it or throw it. Waves break on the shore and push things around.

  ![Surf on the beach](docs/images/surf.jpg)
  ![A ball of sea stretched out](docs/images/stretch.jpg)

- **Sand and ground you can move.** Dig, pile and throw sand, dirt and rocks. Dug ground is saved and is still there when you come back.

  ![Pulling sand up into heaps](docs/images/sand.jpg)

- **Things that fall over.** Crates, rocks and balls are rigid bodies. Build a tower and blow it up.

  ![A crate tower after a blast](docs/images/crates.jpg)

- **Clouds you can fly in and drag around.** The clouds are volumes, not pictures. Fly through them, or grab one and pull it across the sky; its shadow moves with it.

  ![Dragging a cloud over the sea](docs/images/cloud_drag.jpg)
  ![The curve of the planet under the clouds](docs/images/clouds.jpg)

- **A whole globe.** Beaches, dunes, coves, fields, mountains with snow, and waterfalls, on a planet of 120 km radius. Fly up and watch the horizon curve.

  ![The beach where you start](docs/images/beach.jpg)
  ![In the wood](docs/images/wood.jpg)
  ![Round the mountain](docs/images/mountain.jpg)
  ![Evening over the clouds](docs/images/evening.jpg)

- **Weather out of formulas.** One wind moves the clouds, waves, grass, trees, dust, spray and loose things. Clear, cloudy, rain and storm, with snow high up, wet ground, lightning, and thunder that arrives as late as it should. No picture files are used for any of it.

  ![Lightning over the sea](docs/images/lightning.jpg)
  ![Snow in the mountains](docs/images/snow.jpg)

- **A moon you can fly to.** It is a real place 2,100 km up, with craters from 6 km across down to a hand's breadth. Land, dig, throw a ball: gravity there is 1.62 m/s², and the planet hangs in the sky.

  ![Craters from 300 m up](docs/images/moon.jpg)
  ![The planet in the moon's sky](docs/images/moon_planet.jpg)
  ![A beach ball and tools on the moon](docs/images/moon_ball.jpg)

- **43 powers.** Black hole, tornado, volcano, flood, earthquake, meteors, a nuke, zero gravity, frozen time. Tab lists them all, Y uses the one you have.

  ![A black hole over the sand](docs/images/power_blackhole.jpg)
  ![A volcano on the beach](docs/images/power_volcano.jpg)

- **Rocks that break and take a name.** The hammer breaks a rock into pieces you can pick up. Laser eyes and the chisel cut lines into rock and sand. Marks in the sand are lost when you go far away.

  ![Letters cut into a rock](docs/images/power_rock.jpg)

- **A moon you can blow up.** Look at it and press J. It cracks and comes apart, the shock wave arrives, and pieces of it come down round you. From the moon you can do the same to the planet, and you can put both back.

  ![The moon in pieces](docs/images/power_moon.jpg)

- **Survival.** A second game on a much smaller planet: woods, rivers, swamps, ruins, camps and small caves. Gather sticks and stones, make a knife, carve a spear or a bow with it (every stroke takes wood off), fish, hunt deer, boar, hares and foxes, and put up a shelter before the night. Caves behind outcrops of rock hold copper, coal and iron: smelt the ore in a furnace, hammer the glowing bar on an anvil, and fit the head to a handle you carved. Build with sticks, planks, logs and stone: floors, walls, stairs, roofs and foundations that follow a slope. Furnish the house: a stone hearth with a chimney, beds, chairs, shelves and tool racks that show what is on them, lanterns, glass windows, and panels you carve with the knife. Pages of a lost survey crew tell how things are made and what became of them.

  ![A house from walls that snap together](docs/images/survival_house.jpg)
  ![Hammering an axe on the anvil](docs/images/survival_forge.jpg)
  ![The way into a cave](docs/images/survival_cave.jpg)
  ![Carving a spear](docs/images/survival_carving.jpg)
  ![A ruin in the wood](docs/images/survival_ruin.jpg)

- **Two voxel planets.** Rime, a world of ice, and Ember, a hot one. You reach them through space like the moon.

## Play it

1. Download the zip from the [Releases](../../releases) page.
2. Unzip the whole folder.
3. Run `Play.bat`.

There is nothing to set up: the game picks the graphics and the quality for your PC.

If Windows shows a blue window "Windows protected your PC", click **More info**, then **Run anyway**. It appears because the game is not signed with a paid certificate.

You need:
- Windows 10 or 11, 64 bit
- A graphics card with Vulkan 1.3, DirectX 12 or OpenGL 4.6 (most NVIDIA, AMD and Intel cards from the last few years)
- Play in a window, a borderless window or full screen: Settings, Picture, Window
- The game looks at your graphics card, processor and memory when it starts, times a few seconds of real frames and picks the quality level that holds 60 frames a second. Change a quality setting yourself and it leaves them alone; the checkbox is on the Picture page of the Esc menu
- A processor with AVX

The main menu starts Sandbox or Survival. Settings changes the picture, physics, weather and controls; point at a setting to read what it does. Reset all settings, on the Picture page, puts everything back.

![The main menu](docs/images/menu.jpg)
![The settings](docs/images/menu_settings.jpg)

### Vulkan, DirectX 12 or OpenGL

The game runs on any of them. It chooses by itself: Vulkan on most cards, DirectX 12 on AMD cards, and after a crash the next one. To choose yourself, open Settings in the main menu, Picture page, Graphics; or start `Play DirectX 12.bat` or `Play OpenGL.bat`. The picture is the same. DirectX 12 is about a fifth slower and OpenGL, meant as the last way out, takes about twice as long for a frame; both have neither DLSS nor shader packs. The first start with each takes some minutes, while the graphics driver prepares the shaders.

If the graphics driver gives up, the game writes what the card was doing to `saves/crash.txt`. Please attach that file to an [issue](../../issues). As long as it is there, the game starts in a slower, more careful way, and after a second crash with simpler shaders and without trees; delete it to go back. A new version starts afresh by itself.

### Shader packs, step by step

Packs made for Iris or OptiFine (Minecraft shaders) can light the planet.

1. Download a pack, for example from [modrinth.com/shaders](https://modrinth.com/shaders). It comes as a `.zip` file. Do not unzip it.
2. Start the game and click **Shader packs** in the main menu.
3. Click **Open packs folder** and put the `.zip` into it. Or drag the `.zip` onto the main menu.
4. The pack shows up in the list by itself. Click it.
5. Start the game. The first start with a pack takes longer, because the graphics driver prepares its shaders.

![The shader pack page](docs/images/menu_packs.jpg)

To go back, click **None** at the top of the list. In the game the same page is under Esc, Shader packs. If the pack has quality levels, choose one below the list; a lower one gives more frames.

If it does not work:
- **The page says that packs need Vulkan.** Click **Use Vulkan** on that page and start the game again. DirectX 12 and OpenGL cannot run packs.
- **The pack is not in the list.** The folder is `shaderpacks`, next to `Play.bat`. A pack is a `.zip`, or a folder, with a folder called `shaders` inside.
- **The game says that the pack failed.** It goes on with its own light. Not every pack works. Tried and working: Complementary Reimagined r5.10.1, Complementary Unbound r5.10.1, SEUS PTGI HRR Test 2.1.

Packs are not part of this project and keep their authors' terms.

## Keys

| Key | What it does |
|---|---|
| WASD | Walk, or fly where you look |
| Mouse | Look |
| Hold left mouse | Pick up sand, ground or water; let go to drop it |
| Right mouse | Throw what you hold |
| Mouse wheel | Size of what you pick up |
| Mouse wheel (flying) | Flight speed |
| Alt (while holding) | Free the mouse to stretch what you hold |
| 1 to 5 (also on the number pad) | Choose what the right mouse button places: sand, dirt, gravel, moss, water |
| Right mouse (empty hands) | Place it |
| Y or middle mouse | Use the power you have |
| O / I | Next / last power |
| Tab | List of all powers; in Survival: make things |
| E | Pick up a thing |
| L | Laser eyes |
| J | Blow up the moon, or the planet when you are on the moon |
| H | Blast |
| Space | Jump. Again in the air: take off |
| F | Fly or land (Sandbox) |
| Space / Ctrl (flying) | Up / down |
| Q / E (in space) | Roll |
| K | Next kind of weather |
| Shift | Faster |
| U | Picture quality |
| F9 | Record a film: the game slows down, the film is smooth at the best quality (needs [ffmpeg](https://ffmpeg.org): run `winget install ffmpeg`, or put `ffmpeg.exe` next to the game); choose size and folder in Esc, Record |
| Esc | Menu: Powers, Showcase with ready-made scenes, Worlds, Record, and all settings |
| M | Main menu |
| Delete | Editor |

Only in the Sandbox: F2 turns digging and carrying on and off. The left mouse button digs, the right one places, F3 picks what you place, F4 crafts. A level aim (left mouse) digs a horizontal drift into a tunnel; inside a tunnel, Shift + left mouse widens the drift and the right mouse with wood selected sets a support beam.

Only in Survival: 1 to 9 or the mouse wheel take a tool, Q empties your hands, E takes or uses what you look at, F eats, B builds (R and the mouse wheel turn a piece). With the hammer in hand, the left mouse button raises a wall to a better one; hold E with it to take a piece down. E also sits down on a chair, opens a store, lights the hearth and lamps, and moves shutters and curtains; with the knife in hand, hold the left mouse button at a panel or a figure to carve it.

Creative mode, under Settings, Cheats, makes everything in Survival free, keeps you from harm and lets you fly: Space twice, F to land. Your own things come back when you turn it off.

## Build it yourself

1. Install Visual Studio 2022 (or its Build Tools) with the C++ desktop workload.
2. Install the [Vulkan SDK](https://vulkan.lunarg.com/).
3. NVIDIA DLSS: the NVIDIA files are not in this repository. Download the [DLSS SDK](https://github.com/NVIDIA/DLSS) and copy the files from its `include` folder, `nvsdk_ngx_s.lib` from `lib/Windows_x86_64/x64` and `nvngx_dlss.dll` from `lib/Windows_x86_64/rel` into `native/dlss`.
4. Install [Python 3](https://www.python.org/): the build translates the shaders for DirectX 12 and OpenGL with it (`tools/dx12/translate.py`, `tools/opengl/translate.py`). This takes some minutes the first time.
5. Run `native/build.bat`. The program is written to `native/bin/AtomicsVoxelEngine.exe`.

How the engine works, file by file, is in [docs/DIRECTION.md](docs/DIRECTION.md).

## Licence

Free and open source. The code is under the [MIT licence](LICENSE). NVIDIA DLSS keeps its own terms, listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Credits

- NVIDIA DLSS by NVIDIA. It is a choice on the Picture page of the Esc menu and works on NVIDIA RTX cards; on other cards the engine uses its own upscaler.
