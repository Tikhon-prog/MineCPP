# MineCPP

**MineCPP 0.9.0 — an offline-first C++20 Minecraft preparation tool, native voxel prototype and engine foundations.**

MineCPP is an independent C++ project. Its first launcher milestone imports an existing Minecraft Java client JAR from disk, safely extracts its ZIP entries, preserves nearby version metadata, and writes a local integrity manifest. It never downloads Minecraft or contacts an account service.

The repository also contains an experimental native voxel sandbox (the minecpp executable). That sandbox is not yet compatible with Minecraft Java Edition. The long-term goal is a native C++ client that can use resources prepared from a player's own local Minecraft installation.

## Game modes, water and controls (0.5.0)

The `minecpp` sandbox now has game modes, water, a full in-game menu and the usual Minecraft keys. Start it with `./build/minecpp` (add `--gamemode survival` etc.). Press **Esc** in the game for the menu: game mode, render distance, FOV, mouse sensitivity, VSync, fullscreen, textures, controls list, save and quit.

| Mode | Break / place | Other |
|---|---|---|
| Survival | yes, breaking takes time (hardness × 1.5 s), blocks go to the inventory | 10 hearts, fall damage after 3 blocks, drowning after 15 s |
| Creative | instant, free blocks | fly with double Space, no damage |
| Adventure | no | takes damage |
| Spectator | no | fly through blocks, no HUD hotbar |

Keys: W A S D, Space (jump / swim up / fly up; twice = fly in creative), Shift (sneak, stops at edges / fly down), Ctrl or W twice (sprint), left click hold (break), right click (place), middle click (pick block), wheel or 1–9 (hotbar), Q (drop one, Ctrl+Q stack), E (inventory; creative has a block palette), F1 hide HUD, F2 screenshot to `minecpp-data/screenshots/`, F3 debug text, F4 next game mode, F5 camera (first / back / front), F11 fullscreen, V vsync, `[` `]` FOV, `-` `=` mouse sensitivity.

Water fills hollows up to sea level, is not solid, blends over the world and lets you swim with Space. It flows when its surroundings change (a broken block next to the sea, a bucket): it falls, spreads up to 7 blocks and dries up without a source. The hotbar has 9 slots with counts; if your jar has the 1.20.2+ HUD sprites (`textures/gui/sprites/hud`) they are used for the hotbar, hearts and air bubbles, otherwise a flat HUD is drawn. Text uses a built-in 3×5 pixel font.

## Drops, crafting, mobs and combat (0.7.0 - 0.8.0)

- Broken blocks and thrown items (Q, Ctrl+Q) lie in the world as small spinning cubes; walk over them to pick them up (survival and adventure). Equal stacks merge, they despawn after 5 minutes.
- Crafting: the survival inventory (E) has a 2x2 grid and a result slot; right click a crafting table for 3x3. Recipes: log -> planks, planks -> sticks, crafting table, furnace, tools of every tier, armor, shield, bucket, shears, bow, arrow, compass, clock.
- Mobs: pigs (passive, drop raw porkchop) appear on grass in every mode, zombies (20 health, bite for 3 once a second, drop rotten flesh) appear in survival and adventure. They wander, zombies walk at you and jump one-block steps; there is no pathfinding and no day / night yet.
- Combat: left click a mob within 3 blocks. Damage is the held item's attack damage, weaker while the attack recharges (a sword needs 0.6 s), x1.5 when falling (critical hit). Mobs get knocked back; worn armor reduces bites; the name and health of the mob under the crosshair show below it.

## Blocks, furnace and item abilities (0.9.0)

- Chat: T or / opens it. Commands: /help, /gamemode, /time set day|noon|night|midnight|N, /give ITEM [N], /clear, /kill, /tp X Y Z (~ = relative), /summon pig|zombie, /seed.
- New blocks: planks, cobblestone, crafting table, furnace, coal and iron ore (generated underground), gravel, farmland, dirt path, stripped log. Stone drops cobblestone, ores drop coal / raw iron (iron needs a stone pickaxe).
- Right click a crafting table (3x3 grid) or a furnace (input, fuel, output; 10 s per item, coal burns 80 s). Sneak while right clicking to place a block against them instead. Breaking a furnace drops its contents.
- Axe strips logs, hoe tills grass and dirt, shovel makes paths, a bucket picks up and pours water (it flows).
- Bow, crossbow, trident, snowball, egg and ender pearl fly and hit mobs; arrows can be picked up again. Shield and totem work; elytra glides (jump twice), mace smashes when falling, swords sweep, armor wears out, a compass shows the spawn direction.

## Items, tools, food and armor (0.6.0)

`item_data.hpp` holds about 170 items with the vanilla numbers (written from memory, not read from the jar): tool tiers wood to netherite, swords, axes, armor sets, foods, materials. Hover an item in the inventory (E) for its stats. In creative the palette has every block and item on pages (`<` `>`, wheel). In survival you start with wooden tools and bread:

- Tools set the mining speed; stone drops only with a pickaxe; tools wear out and break.
- Hunger: sprinting, swimming, jumping and mining use food; hold right click on food to eat; golden apples regenerate health; 0 food slowly hurts down to 1 HP.
- Armor: four slots right of the inventory (click, or right click armor in the hotbar) and an armor bar. It follows the vanilla damage formula and now reduces zombie bites.

Not implemented: crafting table, most recipes, more mobs, ranged combat, enchantments, potions, bows, shields, buckets and the other special abilities (tooltips only describe them), chat, a saved inventory.

## Launching the real game (0.4.0)

```bash
./build/minecpp-launcher                 # interactive menu (terminal)
./build/minecpp-launcher versions        # installed versions
./build/minecpp-launcher launch latest --player Steve --memory 4096
./build/minecpp-launcher launch 1.21.4 --dry-run   # print the command only
```

`./build/minecpp-launcher install 1.21.4` (or `latest`) downloads a version from Mojang into `~/.minecraft` (or `--minecraft-dir`); it needs `curl` (it also downloads the matching Java runtime), checks every file against Mojang's SHA-1 and continues where it stopped when run again. `launch` fetches anything missing by itself; it can also use a version the official launcher installed. It cannot sign in: offline mode, so singleplayer and offline servers. Older versions with separate natives jars are unpacked into `minecpp-natives/<version>` before start. Settings are saved in `minecpp-launcher.cfg`.

## Textures and settings (0.3.0)

`minecpp` uses the block textures from **your own** Minecraft client jar; MineCPP ships no Mojang assets.

1. Install a version with the official Minecraft launcher (it creates `~/.minecraft/versions/<id>/<id>.jar`).
2. Run `./build/minecpp`. The first start imports the newest version into `minecpp-data/` (a few seconds) and then reuses it.
3. Pick another jar with `--jar PATH` or another folder with `--minecraft-dir PATH`. `--no-textures` keeps flat colours.

Settings live in `minecpp-settings.cfg` next to where you run the game (`key = value`, `#` comments): `render_distance`, `fov`, `mouse_sensitivity`, `vsync`, `fullscreen`, `window_width`, `window_height`, `textures`, `minecraft_dir`, `jar`, `data_dir`. Command-line options override the file. In game: F11 fullscreen, V vsync, `[` `]` field of view, `-` `=` mouse sensitivity; these are written back on exit.

## Engine foundations (0.2.0)

Independent C++20 rewrites of Minecraft Java Edition building blocks, structured after the MIT-licensed [Horizon](https://github.com/horizon-rust/horizon) project. Each module has tests under `tests/`.

| Area | Files |
| --- | --- |
| Chunk storage | `packed_storage.hpp`, `paletted_container.hpp`, `chunk_section.hpp`, `chunk_io.hpp`, `registries.hpp` |
| Formats | `nbt.hpp`, `region.hpp`/`region.cpp` (Anvil `.mca`) |
| Randomness and math | `random.hpp` (Java `Random`, xoroshiro128++), `mth.hpp` |
| Physics | `aabb.hpp`, `collision.hpp`, `player_physics.hpp` |
| Items | `items.hpp` (registry, stacks, inventory) |
| Network | `protocol.hpp`, `packet_frame.hpp` |

Not yet: packet registry, world generation parity, lighting, entities beyond the player, rendering of these chunks. See `docs/ROADMAP.md`.

## Launcher 0.1.0

The first release provides a command-line launcher/importer:

- Import an existing client.jar without internet access.
- Detect the version ID from the JAR filename, or specify it explicitly.
- Extract stored and DEFLATE-compressed ZIP entries.
- Reject absolute paths, parent-directory traversal, duplicate/case-colliding paths, symbolic links, encrypted entries, unsupported compression, and unsafe archive sizes.
- Verify each extracted file against its CRC-32 and recorded size.
- Copy the matching version JSON when it sits next to the JAR.
- Keep the original JAR unchanged.
- List imported versions and verify an import again later.
- Replace an existing import only when --force is supplied.

### Import a local Minecraft version

A normal Minecraft installation already has a structure like this:

~~~text
.minecraft/
└── versions/
    └── 1.20.4/
        ├── 1.20.4.jar
        └── 1.20.4.json
~~~

Import the JAR:

~~~bash
./build/minecpp-launcher import ~/.minecraft/versions/1.20.4/1.20.4.jar
~~~

The version ID defaults to the JAR filename (1.20.4). MineCPP extracts the JAR under:

~~~text
minecpp-data/
└── versions/
    └── 1.20.4/
        ├── client/                 # extracted JAR entries
        ├── metadata/
        │   └── version.json        # copied when present beside the JAR
        └── manifest.mcpp           # file sizes and CRC-32 checksums
~~~

The original JAR is not moved, modified, or deleted. The default output folder is minecpp-data in the current working directory.

Other commands:

~~~bash
# Choose the ID and destination explicitly
./build/minecpp-launcher import /path/to/client.jar --id 1.20.4 --data-dir ./game-data

# Show locally imported versions
./build/minecpp-launcher list

# Check every imported file against the manifest
./build/minecpp-launcher verify 1.20.4

# Replace an existing imported version
./build/minecpp-launcher import /path/to/client.jar --id 1.20.4 --force

# Show commands
./build/minecpp-launcher --help
~~~

--force builds a complete staging directory first and then replaces the previous import. A failed extraction does not replace the previous version.

### Current boundaries

This is the first preparation milestone, not a playable Minecraft launcher yet:

- It extracts the client JAR and copies an adjacent version JSON file.
- It does not yet collect the libraries/ and assets/ directories referenced by Minecraft metadata.
- It does not yet implement Mojang's resource exporters, the full native game engine, a graphical launcher, Microsoft authentication, or multiplayer.
- It does not execute the extracted Java classes.
- ZIP64 and multi-disk archives are not supported in this first importer.

No Minecraft code, assets, libraries, or other proprietary game files are bundled in this repository. Supply files from a Minecraft installation you already have.

## Build

MineCPP uses C++20, CMake, GLFW, OpenGL, threads, and zlib. The importer and its tests are C++ code; zlib is used for standard ZIP DEFLATE decompression.

### Linux / Lubuntu

To build only the offline launcher/importer (no OpenGL or GLFW required):

~~~bash
sudo apt update
sudo apt install build-essential cmake zlib1g-dev

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DMINECPP_BUILD_VOXEL_PROTOTYPE=OFF
cmake --build build --parallel
ctest --test-dir build --output-on-failure

./build/minecpp-launcher --help
~~~

To build both the launcher and the experimental voxel prototype, install the graphics dependencies and leave the CMake option enabled:

~~~bash
sudo apt install libglfw3-dev libgl1-mesa-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DMINECPP_BUILD_VOXEL_PROTOTYPE=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
~~~

### Windows

Install Visual Studio 2022 Build Tools with the Desktop development with C++ workload, CMake, and vcpkg. From Developer PowerShell:

~~~powershell
vcpkg install glfw3:x64-windows-static zlib:x64-windows-static
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_INSTALLATION_ROOT/scripts/buildsystems/vcpkg.cmake" -DVCPKG_TARGET_TRIPLET=x64-windows-static
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure

.\build\Release\minecpp-launcher.exe --help
~~~

### macOS

~~~bash
xcode-select --install
brew install cmake glfw zlib

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure

./build/minecpp-launcher --help
~~~

## Native voxel prototype

The separate minecpp executable is an early C++20 voxel sandbox used to develop engine fundamentals:

- GLFW window and OpenGL renderer.
- First-person camera, mouse look, WASD movement, sprinting, jumping, and player collision.
- Deterministic seeded terrain with hills, grass, dirt, stone, sand, trees, and bedrock.
- 16×16 horizontal chunks with world streaming around the player.
- Background worker threads generate terrain and build chunk meshes; OpenGL work stays on the main thread.
- Visible-face meshing, block breaking and placement, a 9-slot hotbar and inventory, water, game modes, and local world saves.

It is a development prototype, not a claim of Minecraft compatibility. Caves, lighting, crafting, mobs, audio, multiplayer, and mod support remain future work.

## Automated tests

CMake builds many small test executables (run them with `ctest --output-on-failure`), among them:

- minecpp_tests: deterministic world generation, water fill, negative chunk coordinates, block edits, saves, and mesh generation (solid and water).
- minecpp_import_tests: JAR import, DEFLATE extraction, metadata copy, duplicate-import protection, CRC verification, tamper detection, and path-traversal rejection.
- minecpp_gameplay_tests: game modes, fall/drowning damage, block inventory, built-in font, PNG writer round trip.
- minecpp_menu_tests: GUI layout, pause menu logic, the game_mode setting.
- minecpp_json_tests, minecpp_launch_tests: JSON, MD5/offline UUID, launch command building.
- plus tests for NBT, regions, chunk IO, random, protocol, PNG, atlas, settings and physics.

GitHub Actions builds and runs tests on Linux, Windows, and macOS.

## Roadmap

See docs/ROADMAP.md for the planned launcher, resource-preparation, and native-client milestones.
