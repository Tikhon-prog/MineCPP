# Changelog

## 0.10.0 — Launcher installs versions

- `minecpp-launcher install [VERSION|latest|snapshot]` (and menu item 5) downloads a vanilla version from Mojang into the Minecraft folder: version list, version JSON, client jar, libraries for this OS, asset index, asset objects and the logging config. 8 parallel downloads, every file checked against Mojang's SHA-1 (and size), already present files are skipped, so a broken or interrupted install continues when run again (`--verify` re-hashes existing files).
- Transfers run `curl` without a shell; only https URLs on Mojang's hosts (piston-meta / piston-data / launchermeta / launcher.mojang.com, libraries.minecraft.net, resources.download.minecraft.net) are accepted, paths from the JSON that leave the Minecraft folder are refused. The Java runtime the version asks for (`javaVersion.component`) is downloaded too, into `runtime/<component>/<platform>/<component>/` where the launcher already looks for it (Mojang's runtime list address is written from memory; `--no-java` skips it; on systems Mojang has no runtime for, such as Linux on ARM, you get a note and need a system Java). Mod loaders and Microsoft sign-in are not part of this step.
- New `sha1.hpp` and `install.hpp/.cpp` (planning is pure; the fetcher is a callback, so tests run against a fake server). New test `minecpp_install_tests`: SHA-1 vectors, URL / path safety, manifest, download plan (rules, natives, dedupe), full install, resume, tampered download, unknown version, dead server.
- Versions before 1.19 now launch: natives classifier jars are unpacked (`zip_extract.hpp/.cpp`, stored and DEFLATE, path-safe, honours `extract.exclude`) into `minecpp-natives/<id>` right before start. Tests: launch plan queues the jar, zip extraction (stored, deflated, excludes, `..`, garbage).
- `launch` downloads what is missing: a version that is not installed, or lost libraries/assets/Java, are fetched first (same installer as `install`), then the game starts. `--dry-run` never downloads.
- Not compiled by the author; the first build is the first real test.

## 0.9.0 — Blocks, furnace, projectiles and item abilities

- New blocks (appended to the block ids, old saves still load): oak planks, cobblestone, crafting table, furnace, coal ore, iron ore, gravel, farmland, dirt path, stripped log. Colours, names, hardness and atlas tiles (jar textures when present, flat colours otherwise).
- Worldgen: coal ore (1.4 %, up to y 60), iron ore (0.7 %, up to y 42) and gravel pockets (1 %, y 8-55) replace stone underground.
- Block drops (`block_drop`): grass / farmland / path give dirt, stone gives cobblestone, coal ore gives coal, iron ore gives raw iron (stone pickaxe or better), gravel sometimes flint, leaves sometimes a stick (themselves with shears); bedrock gives nothing.
- Crafting: the plain inventory crafts on a 2x2 grid; right click a crafting table (survival / adventure, not sneaking) for the 3x3 grid. New recipes: planks, crafting table, furnace, tools of wood / stone / gold / iron / diamond, golden / iron / diamond armor, shield, bucket, shears, flint and steel, bow, arrow, compass, clock.
- Furnace (`furnace.hpp`): right click it for input / fuel / output with flame and progress bar. Fuel: coal and charcoal 80 s, logs and planks 15 s, wooden tools 10 s, sticks 5 s. 10 s per item; raw iron, iron ore, cobblestone, logs (charcoal) and raw meat / fish / potato smelt. One long step equals many short ones. Contents drop when the furnace is broken; the state is not saved to disk yet.
- Tools on blocks (`tool_use.hpp`): axe strips logs, hoe tills grass / dirt / path (air above), shovel flattens grass into a path; each costs 1 durability. Buckets pick up a water block and put it down again (it flows now).
- Projectiles (`projectiles.hpp`): bow (hold right click, power curve of the game, arrows from the inventory), crossbow, trident, snowball, egg, ender pearl (teleport with fall damage). Arrows and tridents stick in blocks and can be picked up again; gravity and drag like the game. Shield (hold right click) blocks bites from the front, totem of undying saves from a deadly hit.
- Elytra (`elytra.hpp`): jump, then jump again in the air to glide; pitch trades speed for height with the tick formulas of the game, crash damage on a hard landing, the elytra wears out. Mace smash attack when falling, sword sweep on nearby mobs, armor wears when it absorbs damage, compass HUD.
- Day and night (`daytime.hpp`): 20-minute day, sky colour and a dark tint at night, zombies only spawn at night, clock item shows the time (F3 too).
- Chat and commands (`commands.hpp`): T or / opens the chat, Enter sends, Up / Down recall earlier lines, Esc closes. Commands: /help, /gamemode, /time set|add|query, /give, /clear, /kill, /tp (with ~), /summon pig|zombie, /seed. Hotkeys are off while typing. Messages stay on screen for 8 s.
- Flowing water (`fluid.hpp`): water falls, spreads up to 7 blocks over solid ground (one level less per block) and dries up when its source goes; breaking or placing blocks next to water or the sea lets it flow in. Four steps a second, bounded work per step. Flowing water cannot be scooped with a bucket; flows are saved with the player file.
- Status effects (`effects.hpp`): absorption (golden hearts), resistance, fire resistance, speed, strength, poison (never kills), hunger; list with times at the top right. Golden apples give absorption, enchanted ones also resistance and fire resistance, rotten flesh / raw chicken may give hunger, spider eye / poisonous potato / pufferfish poison, honey cures poison, chorus fruit teleports. Effects are saved with the player.
- Player save (`player_save.hpp`): position, health, food, inventory, worn armor, the clock and furnaces are saved next to the world (`<world>.player`, text) every 20 s and on exit, and loaded at start.
- New tests in `minecpp_gameplay_tests`: furnace (fuel, recipes, timing, blocked output, registry), tool and bucket rules, block drops, recipes with the new blocks, projectiles, elytra.
- Not compiled by the author; the first build is the first real test (paste the errors and they are fixed first).

## 0.8.0 — Mobs and combat

- `mobs.hpp`: pigs and zombies as pure logic (no OpenGL) with tests. Gravity 32 blocks/s^2, one-block jumps, floating in water, knockback, half a second of damage immunity (a stronger hit inside it applies the difference), ray test against mob boxes, cap of 40 mobs, despawn beyond 56 blocks.
- AI: pigs wander; zombies within 20 blocks walk straight at you, jump when blocked and bite for 3 damage once a second (armor applies). No pathfinding yet. Creative and spectator are never bitten.
- Spawning: every 3 s near the player (14-26 blocks away) on the topmost block of a column: pigs on grass (up to 6), zombies on any ground in survival / adventure (up to 5). Never in lakes or on trees. Zombies are removed on respawn.
- Combat: left click within 3 blocks hits the mob under the crosshair (not through blocks). Damage = held item attack damage x (0.2 + 0.8 x charge^2), charge refills at the item's attack speed; x1.5 critical when falling. Costs 0.1 exhaustion; swords lose 1 durability per hit, other tools 2.
- Loot: pigs drop 1-3 raw porkchops, zombies 0-2 rotten flesh (as item entities).
- Drawing: pigs and zombies are built from coloured boxes, legs swing while walking, hurt mobs flash red; the HUD shows the name and health of the mob under the crosshair.
- Item entities and mobs now bisect their last step so they touch the floor exactly.
- New tests in `minecpp_gameplay_tests`: fall and rest, bite timing, no bite when the player cannot be hurt, hits / immunity / knockback / death, ray hits, cap and despawn, swimming, climbing a step.
- Not compiled by the author; the first build is the first real test.

## 0.7.0 — Dropped items and crafting

- Item entities (`item_entity.hpp`): broken blocks and thrown items (Q, Ctrl+Q) now lie in the world as small spinning cubes. Gravity and drag like the game, block collision, pickup radius about 1 block, pickup delay (0.5 s after a break, 2 s after a throw), equal stacks nearby merge, despawn after 5 minutes, at most 512 at once. Survival and adventure pick them up; creative and spectator do not.
- Crafting (`crafting.hpp`): 3x3 grid and result slot in the survival and adventure inventory (no crafting table yet, the 3x3 grid is always there). Shaped recipes (mirror allowed, pattern may sit anywhere in the grid) and shapeless ones. Recipes: log -> 4 oak planks, 2 planks -> 4 sticks, wooden and stone pickaxe/axe/shovel/hoe/sword. Closing the inventory returns the grid contents.
- New item `oak_planks` (crafting material only; planks are not a placeable block yet).
- Closing the inventory now returns a carried item stack too (before it only returned blocks).
- New tests in `minecpp_gameplay_tests`: recipes (shifted, mirrored, extra ingredient), drops (falling, pickup range, merge, delay, despawn, full inventory).
- Not compiled by the author; the first build is the first real test.

## 0.6.0 — Items, tools, food, armor

- Item table `item_data.hpp` (~170 items: all tools and swords of six tiers, hoes, shears, 6 armor sets x 4 pieces + turtle shell, about 40 foods, about 40 materials and misc items). Numbers are the vanilla ones written from memory (durability, mining speed, attack damage and speed, armor points, toughness, hunger and saturation); they are NOT read from the jar. Textures come from your own jar (`textures/item/<key>.png`), flat fallback when missing.
- Inventory holds items: stack limits from the table (tools and armor do not stack, ender pearls 16, ...), durability bar, tooltips with the real stats (`Attack damage: 7  speed 1.6`, `Durability: 1500/1561`, `Food: 8  saturation 12.8`, `Armor: 8  toughness 2`). Creative palette is paged (all blocks and all items, `<` `>`, wheel, PageUp/PageDown).
- Tools matter in survival: break time = hardness x 1.5 / tool speed (x5 when the wrong tool, stone drops only with a pickaxe), tools wear out (swords 2 per block) and break. Survival starts with wooden tools and bread.
- Hunger (`survival.hpp`): exhaustion from sprinting, swimming, jumping and mining uses saturation, then food; heal 1 HP per 4 s at 18+ food; starvation damage down to 1 HP. Hold right click on food to eat (1.6 s, dried kelp 0.8 s); golden apples give Regeneration II. Food bar on the HUD (jar sprites `food_*`, flat fallback).
- Armor: four armor slots right of the inventory panel (click to equip, or right click armor in the hotbar); armor bar on the HUD (jar sprites `armor_*`); vanilla formula `damage_after_armor` with `ArmorSet::reduce`. Fall damage, drowning and starvation ignore armor like in the game, so for now armor has no visible effect other than the bar (there are no mobs yet).
- Only these item abilities are implemented: mining speed/tier, durability, food, regeneration, armor numbers. NOT implemented: crafting, item entities (broken blocks go straight to the inventory, dropped items vanish), enchantments, potions, bows, shields, weapons hitting anything (no mobs), tools changing blocks (hoe, shovel paths, axe stripping), buckets, ender pearls, elytra, bone meal and the rest of the special abilities (the tooltip only describes them).
- New tests in `minecpp_gameplay_tests` (item table, inventory with items, hunger, regeneration, armor) and `minecpp_menu_tests` (palette pages, armor slots layout).
- Not compiled by the author; the first build is the first real test.

## 0.5.0 — Game modes, water, controls, hotbar

- Four game modes (survival, creative, adventure, spectator) with their own rules (`gamemode.hpp`): survival has health, fall damage and drowning (`survival.hpp`), timed block breaking and a block inventory; creative has flying, instant breaking and free blocks; adventure cannot change blocks; spectator flies through blocks. Choose with `--gamemode`, the `game_mode` setting, F4 or the Esc menu.
- Water: new `Block::Water` (not solid, own blended mesh `build_water_mesh`, tinted `water_still` from the jar), worldgen floods hollows to sea level, swimming physics, air bubbles, underwater overlay, spawn on dry land. No flowing yet.
- Keys: F1 hide HUD, F2 screenshot (PNG), F3 debug screen, F4 game mode, F5 camera with a simple player model, Q / Ctrl+Q drop, E inventory (clickable; creative block palette), wheel and 1-9 hotbar, middle-click pick block, sneak (edge guard), Ctrl / double-W sprint, double-Space flight, vanilla walking speeds, jump height and gravity.
- Hotbar: 9 slots with isometric block icons and counts, hearts and air bubbles; uses the jar's HUD sprites (1.20.2+ layout) when present, flat otherwise. New built-in 3x5 pixel font (`font.hpp`) for all text.
- Full in-game menu on Esc: game mode, render distance (applied live), FOV, sensitivity, VSync, fullscreen, textures, controls list, save and quit. Esc no longer quits immediately.
- Movement is stepped in small increments so fast movement cannot tunnel through blocks.
- New tests: `minecpp_gameplay_tests`, `minecpp_menu_tests`; water cases in `minecpp_tests`.
- Not compiled by the author; the first build is the first real test. Not done: item entities, crafting, tools, food, mobs, saved inventory, flowing water.

## 0.4.0 — Launcher starts the real Minecraft

- `minecpp-launcher launch [VERSION|latest]` builds the same java command line as the official launcher from a version it already installed (`versions/`, `libraries/`, `assets/`) and starts the real game with an offline player. Merges `inheritsFrom` profiles (Fabric style), evaluates `rules` (os, arch, custom resolution), substitutes all `${...}` placeholders, supports `-Xmx`, window size, game folder and extra JVM/game arguments. `--dry-run` prints the command.
- Offline UUID is vanilla's `MD5("OfflinePlayer:" + name)` (own MD5 in `md5.hpp`); own strict JSON parser in `json.hpp`.
- `minecpp-launcher` without arguments in a terminal opens an interactive menu: play, choose version, full settings (folder, version, name, Java, memory, game folder, window size, JVM/game args), dry run. Settings live in `minecpp-launcher.cfg`.
- `minecpp-launcher versions` lists installed versions (releases first, newest first).
- Limits: no downloads, no Microsoft sign-in (singleplayer and offline servers only), versions before 1.19 with separately extracted natives are refused with a clear message, `os.version` rules are ignored, Windows spawning is untested. Not compiled by the author; first build is the first real test.
- New tests: `minecpp_json_tests`, `minecpp_launch_tests`.

## 0.3.0 — Textures from your own jar, settings

- The sandbox now draws with the real block textures from the player's own Minecraft client jar. On start it looks for the newest version in `~/.minecraft/versions` (or `--minecraft-dir`/`--jar`), imports it once into `minecpp-data/`, and packs `assets/minecraft/textures/block` into an atlas. Nothing is bundled or downloaded. Without a jar it falls back to the old flat colours.
- Add a PNG decoder (`png.hpp`, uses zlib) and `texture_atlas.hpp`: grass top and leaves get the plains tint baked in, the grass side composites the overlay, animated strips use their first frame, larger resource-pack textures are resampled.
- Mesh vertices carry UVs (`MeshVertex` gained `u`, `v`); `set_mesh_uv_table` selects the atlas. The hotbar shows textured icons.
- Add a settings file `minecpp-settings.cfg` (`render_distance`, `fov`, `mouse_sensitivity`, `vsync`, `fullscreen`, window size, `textures`, `minecraft_dir`, `jar`, `data_dir`) plus CLI overrides, and in-game hotkeys: F11 fullscreen, V vsync, `[` `]` FOV, `-` `=` mouse sensitivity. Hotkey changes are saved on exit.
- Fix two tests that were wrong, not the code: `chunk_section_tests` passed `get_block` arguments in the wrong order, and `nbt_tests` kept a reference into a destroyed temporary.

## 0.2.0 — Native engine foundations

First version of the C++ rewrite's building blocks, with Horizon (MIT) as the reference for structure. Everything is header/test level: the voxel sandbox is unchanged and this is not Minecraft-compatible yet. Nothing here has been compiled or run in CI by the author of these modules; treat the first build as the first real test.

- Add `PackedStorage`: Minecraft-style palette index storage (padded 64-bit words, 1-32 bits per entry) with tests. First module ported with Horizon (MIT) as reference.
- Add `PalettedContainer`: palette + packed indices that grow with the palette, uniform containers without storage, and validated save/load.
- Add `ChunkSection`: 16x16x16 blocks and 4x4x4 biome cells on `PalettedContainer`, vanilla YZX index order, non-air count.
- Add `Aabb`/`Vec3d` and `move_with_collision`: double-precision entity collision with vanilla axis order (Y, then larger of X/Z) and step-up. Full-cube blocks only.
- Add `ItemRegistry`, `ItemStack` and `Inventory`: stack limits, merge/split, pickup order. Data components not yet modelled.
- Add NBT reader/writer (`nbt.hpp`): all 12 tag types, big-endian, nameless network root, depth and length limits against hostile input, modified UTF-8 conversion.
- Add Anvil region reader/writer (`region.hpp`): header tables, sector validation, gzip/zlib/none chunk data, decompression-bomb limit; LZ4 and external `.mcc` chunks are reported as unsupported.
- Add `BlockStateRegistry`/`NameRegistry` and `chunk_io.hpp`: parse and write 1.18+ chunk NBT sections into `ChunkSection` with unknown tags (light, heightmaps, block entities) preserved; malformed palettes and data are rejected.
- Add `random.hpp`: bit-exact `java.util.Random`, Stafford mix13 and xoroshiro128++ with seed expansion. Java Random and mix13 are tested against reference values; xoroshiro seeding is not yet verified against vanilla.
- Add `mth.hpp` and `player_physics.hpp`: vanilla's table-based `Mth.sin/cos`, and one tick of on-foot player movement (gravity, ground and air friction, jump, sprint jump, 0.98 input scaling, collision). Expected values: jump height 1.2522, walk 0.2159 and sprint 0.2806 blocks per tick. Water, ladders, flying, sneaking and potion effects are not modelled.
- Add network primitives: `protocol.hpp` (VarInt/VarLong, strings with UTF-16 length limits, packed positions, UUIDs, bounds-checked reader) and `packet_frame.hpp` (length-prefixed frames with compression threshold, incremental decode, size limits). No packet registry yet.

## 0.1.0 — Native voxel prototype

- Start the project as a native C++20 voxel sandbox instead of a Java launcher.
- Add deterministic terrain generation and 16×16 chunk storage.
- Generate chunks and chunk meshes on a background worker pool.
- Add first-person movement, collision, jumping, sprinting, and mouse look.
- Add block selection, block breaking, and placement.
- Persist world seed and block edits.
- Add CMake, native world tests, and Linux/Windows/macOS GitHub Actions builds.
