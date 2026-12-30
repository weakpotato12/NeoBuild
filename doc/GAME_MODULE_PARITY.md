# Game module parity

Last updated: 2026-12-30

## Scope

This document scores game-specific behavior implemented by modules loaded through BuildGameSDK. Shared renderer, geometry, audio, resource and host service fidelity is scored separately in ENGINE_PARITY.md.

**Overall status: the game modules are incomplete ports. No module is currently 1:1 with its original game.**

## Status meanings

- **Implemented slice:** the code path exists and is covered by project tests. It is not automatically a match for the original.
- **Partial:** some original responsibilities are present, but known behavior or coverage is missing.
- **Unverified:** synthetic tests or source review exist, but matching original assets or original-executable comparison has not established the result.
- **Not compatible:** a NeoBuild-specific replacement exists instead of the original language, format or behavior.
- **Missing:** the feature is not implemented.
- **Reference-verified:** only the exact behavior, edition, input and conditions that were compared with original output. This label must not be generalized to a whole subsystem.

## Duke Nukem 3D

Duke3DGame is an independently implemented module using engine services. It does not compile or translate the original Duke3D game source files. Original game assets are supplied by the user and are not bundled.

**Overall status: substantial playable development foundation; not 1:1 with shareware 1.1, registered 1.3D or Atomic 1.5.**

### Edition and data coverage

| Edition | Evidence currently available | Assessment |
|---|---|---|
| Shareware 1.1 | The supplied shareware GRP has passed content checks and the real module startup/integration path for E1L1–E1L6, including resource loading and gameplay-system initialization. | **Verified startup/content slice only.** It does not prove every map, event or gameplay behavior matches the original. The three stock shareware demos decode and play, but not deterministically (see Demo recording/playback). |
| Registered 1.3D | Edition selection and synthetic module fixtures exist. Matching full registered assets have not been used for complete acceptance. | **Unverified.** |
| Atomic 1.5 | Edition selection, synthetic registered/Atomic startup fixtures and source-referenced behavior exist. Real commercial data and executable comparisons have not completed. | **Unverified.** |

Keep edition data separate. Never claim that shareware testing validates registered or Atomic content.

### Duke3D subsystem status

| Original area | Current implementation | Game-level assessment |
|---|---|---|
| Original CON runtime (GAMEDEF.C) | A bounded independent `GAME.CON` lexer/parser/runtime for includes, definitions, quotes, states, startup and selected events; nested (up to 256 levels) and same-line conditional control flow; per-tile `actor` and bounded `useractor` dispatch: numeric type flags 0–3, type 0 passive, types 1–3 hostile, types 2–3 additionally stay-put, with optional operand-free default action/move declarations and supported named/numeric movement flags; actor-context `ifp` player-state flags (`palive`, `pdead`, `pfacing`,
`phigher`, movement/jump/duck/ground/fall, steroids and jetpack;
`pkicking` and timed `pshrunk` from SHRINKSPARK hits (full player scaling remains incomplete)), `ifpdistl`/`ifpdistg`, floor/ceiling-distance,
`ifawayfromwall` and previous-wall-hit `ifnotmoving` predicates,
geometry-backed `ifcansee`, bounded randomized-height `ifcanseetarget` and
three-ray `ifcanshoottarget`, player-weapon-only `ifhitweapon`,
source-tile `ifwasweapon` and player/registered-actor/registered-prop radial
`hitradius` with bounded knockback, read-only
projectile-near and actor-owned-no-sound checks, respawn/inventory/palette/
angle/space predicates, `ifactor`, `ifspawnedby`, sector-based `ifonwater`/`ifinwater`/`ifoutside` and
`ifgapzl`, selected `ifai`/`ifaction`/`ifmove`, directional CON action definitions and relative frame playback for documented 2/3/4/5/7/8/9/12/16 view layouts (including zero-frame static poses) with mirrored sprite flags, bounded `ai`/`move` definitions and collision-clipped actor motion using supported flags, parent-owned
transient visual spawn plus registered-definition gameplay-actor creation with
top-level CON volume/skill/level metadata with sequential same-volume fallback routes and delayed `endoflevel` intermission distinct from `endofgame` episode completion, global MUSIC 0 title/end tracks and per-volume legacy map music slots with DUKE3D.MUSIC precedence, next-update script dispatch plus persistent save/load restoration, configured
ranged-projectile shoot with direct registered breakable/explosive impact
routing and bounded explosive chain reactions, bounded projectile dodge,
numbered actor sound and
live sprite size/cstat/palette/clip-distance plus `getlastpal` palette restoration commands, transient `money`,
`mail` and `paper` scatter, per-actor `sleeptime` sleep/wake state with save-version-16
persistence, native zero-operand `nullop`, timed single-player `pkick` with `ifp pkicking`, targeted 15-tic `pstomp` binding and near-target actor removal,
single-player `resetplayer` current-map restart request, native player `wackplayer` camera jolt and `debug` console output, actor-context nearby-sector `operate` through registered world rules, native bounded `mikesnd` actor-yvel sound playback, timed `palfrom` player RGB state and `tossweapon`/`checkweapons` pickup-or-explosion behavior for represented weapons, tagged `respawnhitag` activation and delayed persistent respawn of matching map-marker target tiles,
signed episode kill
credit plus actorstayput clearing via `addkills`, nearest-scope actor-script
`break`,
22-value shareware and 30-value Atomic `gamestartup` layouts with player health/starting armor/ammo limits, movement friction and supported blast radii applied; Atomic maximum-armor cap and gravity applied to actor and player fall; item respawn timer applied through persistent owner-linked red/yellow/green pickup markers when enabled; remaining actor respawn/visibility settings and Atomic camera/sprite-queue/laser configuration parsed only; CON GENERICIMPACTDAMAGE supplies inherited health to DUKE3D.OBJECTS breakables; Atomic freeze bounce and owner-damage options applied to moving FREEZEBLAST projectiles; registered-actor
`fall` physics, actor counters, health/death/strength checks, strict `ifphealthl`/`ifphealthg` and single-player `ifplayersl`/`ifplayersg` predicates, inert legacy `shadeto` syntax, probability-correct bounded `ifrnd` (`0`–`256`), bounded EDuke-style global/per-player/per-actor gamevars with read-only flags and legacy/modern arithmetic, bitwise and bounded random operators, plus commands for strength, count and counter resets, `killit`, `addammo`, `addweapon`, supported `addinventory` mappings (including palette keycards) and signed `addphealth`. Actor bodies are preflighted all-or-nothing with an existing simplified-AI fallback. | **Partial implementation, not compatible.** The runtime is independently written and does not implement the Atomic CON preprocessor, full grammar/expressions, gamearrays, engine-backed system variables, network synchronization, exact action-view boundary/tic ordering and interpolation, complete original AI function timing and target selection (including older `looking`/`fleeplayer` flags, now mapped through bounded single-player behavior), Holoduke/last-shot seek targets and
exact movement/tic-counter semantics, original weapon hitscan effects,
non-glass wall/sector damage and unregistered tile-specific prop effects, full
SHRINKSPARK player visual scaling/collision changes, Atomic's exact knockback
physics and shared RNG ordering, unrestricted projectile and actor construction,
original tile-specific spawn initialization, complete `respawnhitag` transporter-star visuals and monster-off filtering, original shared-TRAND weapon-drop ordering and HandRemote/Grow shared-slot pickup behavior, and setup for effects, pickups and
interactions, original money/mail/paper particle physics and shared RNG ordering,
money-item scoring/collection, full
multiplayer sleep/wake status-list behavior and multiplayer quick-kick ownership/
animation, exact debris/guts/`lotsofglass` post-spawn physics and status-list
ordering, original shared-`TRAND` ordering and glass-break sound routing.
Wall-glass placement, impact-relative angle, ordinary/stained launch ranges,
fixed shade and palette variation now follow the corresponding stock wall
helpers. Ceiling shards use integer edge steps, the original sequential-edge
tile cycle and attacker ownership when the source is known; the module still
uses its separate bounded random stream and simplified transient-particle
integration,
tile-changing `cactor` with save-version-13 persistence, the 2400-tic Holoduke
inventory timer and a saved single-player transient decoy (original multiplayer
ownership, hologram animation/fall and network synchronization remain open),
map/world sound events and unimplemented inventory types, some slope-aware
environment cases, or complete native event order/coverage (the current module dispatches actor kills, pickups and game
ticks after the corresponding gameplay systems). `ifpdistl`/`ifpdistg` use horizontal Euclidean distance, not bit-exact BUILD `ldist`; `ifrnd` is per-actor deterministic rather than the original shared RNG. Action names now drive bounded animation playback using relative tiles, camera-relative directional view selection and mirrored frames for the documented multi-view layouts; action frames now use the original four-unit `TICSPERFRAME` sprite-lotag clock, and `ifactioncount` advances only when the delay threshold is crossed; exact totalclock scheduling and frame-boundary rounding remain open. AI/move definitions now drive a bounded actor-owned motor with baseline
integer per-tic `alterang` velocity convergence (including selected
zero-speed moves), exact `geth`/`getv` half-delta acceleration, distinct
player-facing modes, periodic seek, the
original shared `fleeenemy`/`furthestdir` two-direction escape selection and `furthestdir`-only owner update, with `count`/`ifcount` sharing the movement counter, post-script movement increment and integer BUILD sine-table `spin`/`jumptoplayer` behavior, and
slope-aware vertical limits; projectile dodge now uses the original incoming-projectile
geometry and two possible quarter-turn offsets; per-actor PRNG usage still differs
from shared `TRAND` ordering, while integer timing/physics and several original
target-selection side effects remain open. `ifgotweaponce` remains false
without co-op weapon-record state. `ifdeployed` reads the live single-player
decoy state; its remaining duration and deployment location are saved, while
multiplayer ownership and network synchronization remain unsupported. The stay-put marker
used by `ifactornotstayput` is initialized from supported stock actor tiles,
`useractor` type-2/3 metadata and the optional actor-definition flag; CON and
native-AI clip movement enforce the sector restriction.
Useractor type 0 is passive and types 1–3 are registered as hostile, but
type-specific original AI and initialization are not reproduced. `addphealth` now bypasses armor, respects player god mode and supports the
`ATOMICHEALTH` double-health cap when that tile is defined. `gamevar` global/per-player/per-actor scopes, read-only flags and arithmetic operators plus `onevent` remain bounded NeoBuild extensions. Generated tests cover the implemented slice but do not compare output against the original executable. The supplied shareware GRP startup check proves only that its CON data can be expanded/loaded within the bounded subset; unsupported stock instructions remain skipped. | 
| Player (PLAYER.C) | Physics Parts 1A–1E are merged: horizontal momentum; normal jump/fall; movement/collision/traversal; underwater, scuba, oxygen/drowning, jetpack and crouch; fall reactions, knockback, death movement lock and respawn cleanup | **Partial.** Uses floating-point collision, not bit-exact BUILD fixed-point. Wall-aligned sprite collision and full moving-sector carry/pushers remain open. Fall damage uses a player-local random seed, not original shared RNG call order. Toilet-specific transporter behavior, full landing/death sound/palette/animation, matched camera/eye-height traces and DMO timing remain incomplete. Ladder traversal is a NeoBuild extension, not confirmed Atomic v1.5 behavior. |
| Actors and bosses (ACTORS.C) | Configurable starter actor definitions and basic AI/state, projectiles, damage and effects | **Major gap.** Full enemy/boss/friendly behavior, attack timing, animation, reactions, knockback and physics are not reproduced. |
| Weapons and inventory | Weapon ownership/ammo, hitscan and projectile framework, idle/fire view frames, selected pickup/inventory items | **Partial.** Damage, timing, spread, projectile physics and weapon balance are starter values. Reload/equip animations, complete weapon visuals and full original inventory behavior are missing. |
| Map/world (PREMAP.C, SECTOR.C) | Map startup, tagged doors/switches, keys, exits, hazards, moving surfaces and selected object interactions | **Major gap.** Many original tag families, moving sectors, breakables, transporter details and scripted map behaviors are missing or simplified. |
| Menus and title (MENUES.C, PREMAP.C) | Edition-aware main/pause menus, Help/How to Order, ART-backed Help/Credits, ten-row Options, Sounds controls, Parental Lock password flow, Record entry and deferred full-screen LOADSCREEN transition before map/save loading | **Partial.** Navigation and artwork are substantially implemented, including full-window scaling for the original 320x200 background cards. Shareware data omits retail LOADSCREEN tile 3281 and uses the existing metal panel for transition presentation; registered/Atomic uses the original loading tile. Exact palette fades, timing, all transitions and pixel-identical rendering are not established. The 45-second title-attract demo attempt is an intentional addition; original v1.5 initializes automatic attract playback disabled. **Audit against MENUES.C (matched):** main/pause item order and labels, episode/skill/Options/Sounds rows, menu tile ids, cursor frames, slider ranges and menu sounds. **Open gaps:** the "ABORT this game? (Y/N)", "Quit to Title? (Y/N)" and plain-text "Are you sure you want to quit? (Y/N)" prompts (NeoBuild uses a button-style quit screen and no abort prompt); Y/N/Q keys; right-click back and mouse cursor movement; F1-F4, F6 and F10 hotkeys (NeoBuild binds F5/F9 to quick save/load, F5 is the music toggle in the original); original load/save slot screen (ten named slots, EMPTY label, preview and info lines, overwrite and load confirmations, name entry; NeoBuild has eight numbered slots); left-aligned label/value layout, left-only cursor and greyed-out rows on Options/Sounds; screen-size slider direction; remembered cursor row; Esc behavior on Sounds, Load/Save and the main menu; P as plain pause without the menu; Left/Right/PgUp/PgDn paging in Help/Credits; the shareware episode upsell screen; multiplayer and user-map menus. The main-menu backdrop uses ART tile 1141, which NAMES.H defines as BIGHOLE, not a menu graphic. Controls/keys/mouse/joystick setup are not in the reference menu code (they were in the external setup tool). Screenshots under screenshots/ui predate the current menus and are not parity evidence. |
| HUD and weapon presentation (GAME.C, PLAYER.C) | Tile-backed status bar, crosshair, health/armor/ammo digits, key tiles, a simplified weapon-ammo grid and inventory strip, single-line messages, timed 26-tic CON `tip` overlay (TIP tiles 2576/2577), and one idle/fire view tile per weapon | **Major gap.** Matches: bar tile 2462 at y 166-200, digit tile family, weapon grid cell positions, key tiles and palettes, inventory icon tile ids, crosshair tile 2523. **Open gaps (GAME.C coolgaugetext, displayinventory, weapon_amounts, operatefta; PLAYER.C displayweapon):** the weapon grid now uses the original cell positions, slot numbers, current-weapon highlight and not-owned dimming, but still lacks the slash and per-weapon maximum (no per-weapon ammo limits exist in the player model: one shared bullet pool, cap 999, so the original maxima need a data-source decision), the HandRemote substitution and the original 99 clamp; inventory box shows up to three icons instead of the selected item with amount and ON/OFF/AUTO state; no inventory pop-up row; no Holo Duke; access-card positions differ; messages are left-aligned at the top left with no 100-tic timer, fade, de-duplication or stacking; damage uses a border outline instead of full-screen palette tints and pickups have no flash; no "GAME PAUSED" text; screen-size levels (no bar, mini bar, shrunk view with border) are not implemented and the bar keeps aspect instead of stretching; crosshair ignores look offset and the crosshair toggle; the CON `tip` overlay uses a bounded camera/landing offset approximation rather than the original player sway and complete view-position calculation; weapon hand has no per-weapon position, sway, bob, landing dip, multi-frame animation, raise/lower or knee/fists/tipping sequences, and tile 2556 is used for both Shrinker and Expander. Duke3D has no face display, so the earlier "face states" item does not apply. |
| Automap (GAME.C, ENGINE.C drawmapview) | Engine line overlay via BuildViewSystem::DrawAutomap, player-centered and rotating, opaque grid, Tab toggle | **Major gap.** Matches: rotation with the player, per-level reset. **Open gaps:** only an on/off overlay (the original cycles off, lines over the view, textured map); no zoom keys and no follow/free-scroll mode; discovery now follows the original reveal rule (the player's sector and the open neighbors through unblocked portals, skipping lotag 32767 and collapsed sectors; walls and sprites follow their sector), but the original also marks sprites at spawn time and flood-fills on new maps, which is not reproduced; no show-all-map cheat; wall colors do not follow the original rules (portal vs solid, undiscovered neighbor, cstat marks, equal-height portal skipping); every sprite is drawn as a cross instead of the original cstat filter and wall/floor/face shapes; player marker is two short lines, not the player tile; the grid is a NeoBuild addition; level/episode name text is missing; weapon and crosshair are hidden in every automap state (the original hides them only in the textured mode); Y aspect is not applied; no automated Duke3D automap test (the gameplay test stubs DrawAutomap). |
| Sound effects (SOUNDS.C, SOUNDEFS.H) | PR #43 merged: joins DEFS.CON/USER.CON sound numbers and aliases, metadata inheritance/overrides, pitch/priority/flags, source ownership, priority stealing, eight-voice Duke3D mixer cap, positional pan/range/attenuation/occlusion/water pitch, player voice/parental/ambience gates and MUSICANDSFX lotag/hitag activation | **Partial.** Not every original sound, xyzsound, callsound, CON, actor, menu and map event is integrated. Exact pitch/mixer output and full edition-wide sound-ID coverage need matched reference comparisons. |
| Music | Map-to-MIDI manifest and shareware Episode 1 map mapping; Standard MIDI through the engine's required FluidSynth backend | **Partial/unverified.** Map/track coverage, timing and SoundFont timbre/output have not been compared across editions. FluidSynth is separate from sound effects and has no fallback synthesizer. |
| Intro animation (ANIMLIB.C) | Engine-owned bounded LPF/ANIM decoder/player; Duke3D selects registered/Atomic LOGO.ANM; shareware retains its ART-card sequence | **Implemented path; real-asset result unverified.** Tests use synthetic ANM fixtures. No commercial LOGO.ANM is bundled, so real palette, timing and visual output have not been compared. |
| Demo recording/playback | Engine-owned single-player DMO service, Record menu path and console commands; native `.DMO` is the only replay format | **Partial.** The newer layout (version 117/28, packed 10-byte records) is tested with generated fixtures, and the supplied retail Atomic DEMO1/2/3 (headers name E3L11, E4L11 and E4L2; 2706/3936/3237 tics) decode and start playback from the console. The supplied shareware 1.0/1.1 DEMO1/2/3 files (9-byte header, 10-byte records) decode in the engine service (E1L2, E1L6, E1L1; 2933/1645/4090 tics). Legacy tics use camera-relative movement through the player momentum model at 30 Hz, with doubled turn and halved look units. `TestLegacyDmoFiles` covers decoded records, tic delivery and malformed/truncated/trailing stream rejection; `TestLegacyDmoPlayerSynchronization` covers camera-relative axes, action-bit press/release for jump/crouch/run, and turn/look scaling. Stock-demo visual determinism remains unverified and earlier stock DEMO3 inspection showed divergence from the original simulation. The custom `.D3D` format has no playback path. Multiplayer demos are unsupported. |
| Save/load | Versioned NeoBuild save format v20, including spawned actors, actor sleep/wake state, Holoduke deployment and timed player-shrink state, actorstayput overrides, CON global/player/actor variables, action-frame offsets and the original movement/action counter timing; mutable wall cstat/texture/overtexture and sector ceiling/floor textures; quick save/load, eight numbered slots and transactional restore | **Not original-compatible.** The project-specific format does not store every transient gameplay, animation or input state. Older v7–v19 saves remain readable; pre-v20 CON counters are migrated to the shared movement counter and the action animation restarts at its initial pose. Original Duke3D save compatibility and multiplayer/network state are not implemented. |
| Multiplayer | No original-compatible game sessions or network gameplay | **Missing.** |

### KenBuild

KenBuildGame is a real, separately loaded module and the primary gameplay example. It uses the original resource conventions, but it is a partial behavior port rather than a complete KenBuild release.

**Implemented slice**
- Startup from nukeland.map, tiles000.art and optional stuff.dat, palette/tables/lookups and voxel files.
- Player start conventions, input, 280 Hz timing basis, three-tick gameplay step, movement-vector conversion, clip movement and basic vertical movement.
- Sector trigger tags 1/2; door tags 6/7/8; wall/sprite switches; AL-to-Evil-AL interaction.
- Health, ammunition and flight pickups with respawn behavior; water-fountain healing.
- Data-driven bomb/missile/grabber selection and firing; ammunition consumption; status-6 projectile movement and direct hitscan damage to brown monsters; status-12 gift-box death transition.
- Initial HUD/automap and WAVES.KWV pickup/door/switch sounds.

**Major gaps**
- Enemy movement/attacks and complete status-list simulation; bomb blast damage, grabber homing, bouncing and full projectile physics.
- Player damage/death/rebirth and remaining movement behavior.
- Remaining sector tags including warp, swing, revolve and subway.
- Remaining sound events and original KDM music sequencing.
- Save/load/replay, multiplayer rules, full HUD/OSD and .def processing.
- The current movement and sound paths still use approximations; generated tests are not a substitute for loading and comparing the original data.

**Combat evidence (synthetic only):** `KenBuildGameplayTests.cpp` verifies weapon definitions and selection, ammo consumption, empty-ammo firing, projectile movement, a missile hit against a brown-monster fixture, damage, and the death-to-gift-box transition. The headless build completed for `neobuild_tests`, `BuildEngineHost`, and `KenBuildGame`; `ctest --test-dir src/build/kenbuild-review -R 'kenbuild_(gameplay_tests|game_module_smoke)' --output-on-failure` passed **2/2** (`kenbuild_gameplay_tests`, `kenbuild_game_module_smoke`). Tests use generated room/tile fixtures and no original KenBuild data or executable comparison. See [KENBUILD_GAMEPLAY.md](KENBUILD_GAMEPLAY.md) for behavior and limits. This is an implemented slice, not reference-verified game parity.

SampleBuildGame is a loader/SDK regression module only. It is not a game port.

## Work order

1. **Shareware DMO playback:** legacy input is connected to title-attract playback and applied through the player movement/action systems at 30 Hz (see `ENGINE_PARITY.md`). Compare timing, action-bit meanings and simulation playback against original behavior for all three stock demos; generated-fixture tests do not establish deterministic compatibility.
2. **Original CON support:** extend the existing bounded lexer/parser/runtime toward the selected edition's native CON language: complete preprocessor and declaration semantics, expression grammar, variable flags/scopes/persistence, actor initialization and AI, weapon/world commands, native event order, and exact unsupported-command handling. Keep DUKE3D.SCRIPT supplemental; do not treat it as a CON translator. Validate each command family against a matched original edition.
3. **Gameplay coverage:** expand player edge cases, actors/bosses, weapon timing/damage, inventory, map interactions and progression against reproducible original-game traces.
4. **Presentation and audio:** complete HUD/menu/intro coverage, sound-event auditing and matched visual/audio comparisons. Keep shared renderer fidelity tracked in ENGINE_PARITY.md.
5. **Save games and multiplayer:** identify original formats and behavior first, then implement only with golden fixtures and end-to-end checks.
6. **Edition acceptance:** validate shareware 1.1, registered 1.3D and Atomic 1.5 independently. A release claim must list unsupported features and edition limitations.

## Rules for a parity claim

A passing compile, CTest run, synthetic smoke fixture, successful map load or source inspection alone is not proof of original-game parity.

To mark a behavior reference-verified, record:
- exact original edition and matching user-owned data/executable;
- map, settings, input sequence, camera and timing where relevant;
- original reference trace, file fixture, audio capture or video;
- matching NeoBuild result and reviewed comparison;
- regression coverage for the fixed behavior.

Reference verification is scoped narrowly. Shareware 1.1 evidence does not certify registered 1.3D or Atomic 1.5.
