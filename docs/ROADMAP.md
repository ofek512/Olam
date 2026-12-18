# Roadmap

Short status checklist. Full vision and rationale: [agent.MD](../agent.MD).

## Phase 0 — Engine skeleton ✅

- [x] CMake + SDL3, application loop, timing (frame vs simulation ticks), input, logging, files, camera
- [x] Debug overlay, unit tests

## Phase 1 — World representation ✅

- [x] Architecture and world-generation decisions documented
- [x] Build restructure (headless option, determinism flags, per-library tests, `src/app`)
- [x] Core primitives: assert, `StrongId`, `Layer<T>`, xxHash64
- [x] World model: `WorldConfig`, `WorldCoord`, `World`, `TileView`, layer descriptors, world hash

## Phase 2 — Deterministic random generation ✅

- [x] SplitMix64, PCG32, coordinate hash, seed derivation, text seeds
- [x] WorldGen pass skeleton (`WorldGenContext`, `WorldGenerationPass`, `WorldGenerator`)
- [x] Viewer: world texture, hash debug view, tile inspector, seed controls (R / N, `--seed`, `--size`)
- [x] CI: Linux GCC + Clang headless, Windows MSVC full (first run pending push)

## Phase 3 — Natural world generation (= Milestone 1: procedural natural world viewer)

- [x] Infrastructure: noise, math helpers, generation settings, layer descriptors, view framework
- [x] 3A Tectonics + elevation (plates, rock type)
- [x] 3B Ocean (+ distance to ocean)
- [x] 3C Temperature
- [x] 3D Rainfall / moisture
- [x] 3E Hydrology (rivers, lakes)
- [x] Soil
- [x] 3F Biomes
- [x] 3G Fertility
- [x] 3H Vegetation
- [x] 3I Resources
- [x] Debug views, tile inspector with real data, generation statistics
- [x] Save / load generated world
- [x] Golden hashes, performance check (2048² ≤ ~3 s Release)
- [x] 3J Geology & ore genesis: ancient orogens, geological provinces, deposit origins (veins, placers, bedded,
      evaporites, salt pans, bog iron), local stone / clay, natural map colours

## Phase 3.5 — World generation refinement

- [x] 3.5A Landmass analysis (landmasses, size classes, coastline, structure; `olam_generate --landmass-survey`)
- [x] 3.5B Macro landmass variety (continental plates grouped into 1-7 continents with ocean gaps)
- [x] 3.5C Watersheds / drainage basins
- [x] 3.5D River order, width class, navigability

## Phase 4 — First playable settlement

- [x] 4A World → local map (`olam_settlement`; Enter founds a settlement, M returns to the world map)
- [ ] 4A.5 Local ecology, natural resources and visual refinement
  - [x] 4A.5A Mineral accessibility (minor iron occurrences; `olam_generate --mineral-survey`)
  - [x] 4A.5B Hybrid visual rendering (zoom levels, sprite atlas, batched sprites; `olam_generate --local-zoom`)
  - [x] 4A.5C Forest ecology and vegetation diversity (tree kinds, stand structure, understory)
  - [x] 4A.5D Springs, brooks and small water features (brooks, seasonal beds, marshes, wet hollows, springs)
  - [x] 4A.5E Foraging resources (berries, mushrooms, greens, herbs, deadwood, reeds; sparse `ForageData`)
  - [x] 4A.5F Resource inspection and test harvesting (`ResourceState`, G / Shift+G / Y, Vegetation / Forage /
        Minerals views; river courses reworked)
  - [ ] 4A.5G Testing, performance and balancing
- [x] 4B First buildings (plan: [4BPlan.md](../4BPlan.md))
  - [x] 4B.1 Construction grid and structural placement (edge walls, doors, floors; `ConstructionState`,
        `ConstructionTool`; B build mode, 1-4 tools, Q/E material, R flip door, Shift clears obstructions)
  - [x] 4B.2 Blueprints and construction orders (`ConstructionOrder`, derived order stage, debug deliver /
        complete; I instant build, Ctrl+LMB select order, Enter confirm, V deliver, C complete, X cancel)
  - [x] 4B.3 Rooms, enclosure and roofs (`RoomIndex`: local incremental detection, stable room and building
        ids, door-joined buildings, automatic roofs with Auto / Enabled / Disabled and material overrides;
        T roof mode, Shift+T roof material, O roofs / rooms overlay)
  - [x] 4B.4 Room functions, furniture and housing (furniture on a 0.5 m cell grid, `RoomFunctions` catalogue
        with services, `evaluateRoom` capacity / privacy / comfort, bedroom vs dormitory, building names)
  - [x] 4B.5 Material costs, stockpiles and construction bookkeeping (`Goods`, `ConstructionCosts`, `Stockpiles`,
        reservations, debug delivery, refunds, paid roofs, founding stockpile)
  - [x] First game HUD (`UiContext` immediate-mode UI; settlement HUD: resource bar, build menus, room /
        blueprint / stockpile panels)
  - [x] 4B.6 Templates, extension and renovation (`Templates`: shelter, house, dormitory, shed, workshop as plain
        blueprints with room plans, R turns; renovations and demolition blueprints via `Structure::replaces`,
        50 % salvage; shared walls reused)
  - [x] 4B.7 Founding camp and first construction experience (`FoundingCamp`: player-chosen camp site, supply
        stockpile and campfire, 12 settlers housed / at camp; gathered goods go to stockpiles; `SettlementSave`:
        Ctrl+S / Ctrl+L, Enter restores, Shift+Enter founds afresh)
- [x] 4C First population (`SettlementSimulation`: settlers with A* walking, tasks, eating, sleeping, beds; haulers
      and builders carry out confirmed blueprints; speed - / =, settler panel; `olam_generate --simulate <days>`)
- [x] 4D First economy (jobs and targets, woodcutters, foragers, quarriers, farm fields and farmers, ground piles,
      daily ledger, People panel)
- [x] 4E Immigration and growth (newcomers for free beds, food and standard; miserable settlers leave)
- [x] 4F Standard of living V0 (housing, food, rest, room services)

## Phase 5 — Deepen local gameplay (= Milestone 4: production economy)

Decisions: light settlers (age, sex, family, a few skills); seasons with real winter pressure; technology advances
Stone → Bronze → Iron by discovery (doing things unlocks the next step, so geography gates progress); wild game
for hunting, no livestock yet; death by old age, hunger, cold, sickness and work injuries; art from CC0 packs
loaded with vendored stb_image.

- [ ] 5V Art pass (stb_image, `assets/` with per-asset licence metadata, data-driven sprite table; settlers,
      walls, doors, floors, roofs, furniture, stockpiles, fields)
  - [x] Loader, sprite table (`LocalArt`, `assets/local_art.txt`, F12 reloads), sprite quads with flat-colour
        fallback, headless camp preview (`olam_generate --local <site> --simulate <days> --png <file>`)
  - [ ] Map the Ninja Adventure pack (CC0) into the table
- [x] 5A Population structure (12-day years; age, sex, couples, households, children, births, old age and
      starvation deaths, five skills that grow with work and set its speed, family-aware beds)
- [ ] 5B Calendar and seasons (seasons of the 48-day year, temperature from the world tile, sowing and harvest
      windows, winter, seasonal foraging, firewood and cold)
- [ ] 5C Food and cooking (raw foods split, kitchens cook meals, variety in the standard of living, spoilage,
      winter stores)
- [ ] 5D Hunting and wild game (roaming animals, hunters, meat and hides)
- [ ] 5E Health and death (sickness, work injuries, infirmary and herbs, graves)
- [ ] 5F Crafting and stone-age tools (working workshops: tools, planks, firewood, clothing; tools speed work and
      wear out)
- [ ] 5G Discovery and technology (settlement knowledge, discoveries by doing, kiln: bricks and pottery)
- [ ] 5H Bronze (copper and tin mining, smelting, bronze tools; no local tin, no bronze until trade)
- [ ] 5I Iron (ore and bog iron, bloomery, iron tools)

## Phase 6 — Civilization foundations (= Milestone 2)

- [ ] 6A Regions
- [ ] 6B Settlement suitability
- [ ] 6C Generated settlements

## Later phases

- Phase 7 — Roads and trade
- Phase 8 — City states and kingdoms
- Phase 9 — Diplomacy and war
