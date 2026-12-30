# Duke3D original CON runtime slice

The Duke3D module optionally reads user-supplied `GAME.CON`. Includes are
expanded through the engine filesystem and are limited to basenames. No
original game source or retail CON scripts are copied into the implementation
or generated tests. This document records the bounded NeoBuild implementation;
it is not a compatibility claim.

## Declarations

- `define NAME INTEGER` adds a numeric symbol. `NO` and `YES` are built-in
  constants.
- `betaname TEXT...` stores the rest of the declaration line as the optional
  79-byte beta/menu name exposed by the CON metadata runtime.
- `gamevar NAME [INTEGER [FLAGS...]]` and its `var` alias create a
  signed 32-bit runtime variable. Omitted initial values and flags default to
  zero. Scope flags are 0 (global), 1 (per-player) or 2 (per-actor); scope flags
  cannot be combined. The read-only flag 4096 may be chained after the scope
  flag (for example, `gamevar FROZEN 7 0 4096`). Unknown/internal flags are
  rejected instead of ignored. These `gamevar`/operator forms are a bounded
  EDuke-style extension, not part of Atomic v1.5's original 112-keyword table.
  Per-player values currently have one local slot because the module has no
  multiplayer sessions; per-actor values are stored per executing actor sprite.
  Save format version 20 persists global and per-player values, per-actor
  values, action-frame offsets, delayed action counters, the shared movement/
  `ifcount` counter, deterministic local random state and mutable wall/sector
  surface state. Versions 17–19 migrate the old separate `ifcount` slot into
  the shared movement counter and restart the action frame/delay phase. The save
  format remains
  NeoBuild-specific; network synchronization and original Duke3D save
  compatibility are not implemented.
- Gamevar operators include `setvar`, `setvarvar`, the legacy `*var` and
  `*varvar` arithmetic/bitwise forms, plus the modern `set/add/sub/mul/div/mod/
  and/or/xor` forms that accept either a constant or another gamevar.
  Integer results wrap as signed 32-bit values. Division or modulo by zero
  aborts that script invocation safely. `rand`, `randvar` and
  `randvarvar` assign inclusive bounded values using a deterministic
  NeoBuild-local random stream; this is not the original shared PRNG order.
- `definequote INTEGER "text"` registers a HUD message up to 160 bytes.
- `endoflevel TICKS` starts a delayed level-ending phase. When its 26 Hz
  countdown expires, the existing intermission/Enter flow continues to the
  next map. Consecutive `definelevelname` entries in one volume provide a
  fallback route only when that level has no explicit `DUKE3D.EPISODE`
  next-map target. `endofgame TICKS` remains whole-episode completion.
Top-level CON metadata is read separately from executable actor code. Volume, skill,
and level declarations supply menu labels, map titles, par times, designer times,
and volume/level indexes. Explicit DUKE3D.EPISODE titles, par times and exit routes
remain authoritative; CON fills missing values and adds only maps present in mounted
loose/group data. MUSIC 0 supplies title/end tracks; MUSIC 1–4 supply per-volume level
slots, including indented continuation lines. MUSIC 0 remains the title/end pair
even when DUKE3D.MUSIC exists; that manifest overrides only per-map MUSIC 1–4
fallback slots. definesound remains handled by the sound bank's existing
USER/DEFS sound-definition loader.

- `actor TILE [STRENGTH] [ACTION] [MOVE] [FLAGS...] ... enda` compiles a
  body for an existing actor tile. The optional numeric strength is applied as
  that tile's initial health override. Optional action and move names establish
  the sprite's initial action and movement state; use a `0` placeholder when
  omitting an earlier positional field. Supported named flags include
  `geth`, `getv`, `face_player`, `face_player_slow`,
  `face_player_smart`, `jumptoplayer`, `spin`, `random_angle`,
  `seekplayer`, `fleeenemy`, `fleeplayer`, `looking`, `furthestdir` and
  `dodgebullet`. The legacy `looking` spelling uses the bounded player-facing
  turn and its older numeric flag bit `2048` is accepted in actor headers.
  `fleeplayer` is mapped to the bounded single-player `fleeenemy` motor;
  no multiplayer target selection is implied. The Atomic `furthestdir` bit
  `1024` remains distinct from that older spelling.
  Numeric movement masks accept the corresponding bounded original flag bits,
  including the compound `257` jump-to-player flag. Initial defaults are
  applied on first actor dispatch and when `cactor` changes the source tile.
  Unknown flag bits and unresolved action/move names reject the load. Body
  `strength` and `addstrength` commands can set or adjust live actor health.
- `useractor TYPE TILE [STRENGTH] [ACTION] [MOVE] [FLAGS...] ... enda`
  compiles a body and registers a generic passive or hostile actor definition.
  The bounded parser accepts numeric type flags 0–3 and the names
  `notbadguy`/`item`, `enemy`/`badguy`, and `badguyjunk`. Its supported
  header fields and movement flags follow the `actor` rules above. Numeric
  type 0 is passive; types 1–3 are hostile. Bit 1 (numeric value 2) adds the
  stay-put sector restriction, so types 2 and 3 are both hostile and stay put.
  This follows the original `actortype` bit tests rather than mapping the
  stay-put bit to NeoBuild's unrelated Guard fallback role. Monster-off
  classification treats all nonzero supported types as badguys. Other
  type-specific initialization and the complete original header grammar are
  not implemented.
- `state NAME ... ends` defines a callable state. Nested state calls preserve
  the current actor context.
- `gamestartup` accepts the bundled shareware 22-value settings record and
  the later Atomic 30-value record. Both layouts apply the player health
  maximum, represented ammo caps and running friction. Shareware slot four
  sets starting armor; Atomic slot four sets maximum armor. RPG, pipe-bomb,
  trip-mine and Devastator blast radii also update
  their supported weapon profiles. Only the 30-value Atomic layout provides
  gravity in slot eight; it drives both actor fall and the original player
  `gc + 80` per-tic gravity step. The 22-value shareware slot is the RPG
  blast radius and retains the `gc == 0` player-gravity baseline.
  The multiplayer item-respawn timer now drives an in-place red/yellow/green
  marker for self-owned static map pickups when `respawnItems` is enabled;
  player-dropped pickups remain non-respawning. Actor-respawn timing and default
  visibility, flame fuel and unmodeled blast families remain parsed but are not
  connected yet. `GENERICIMPACTDAMAGE` supplies health for `DUKE3D.OBJECTS`
  breakables whose health field is `0`; explicit positive health is preserved. Atomic `numfreezebounces` and
  `freezerhurtowner` configure the moving FREEZEBLAST projectile: ordinary
  wall/floor/ceiling impacts consume a bounce and halve projectile energy,
  mirror walls do not consume a bounce, and the owner is ignored unless
  owner damage is enabled. Atomic camera hitability, sprite-queue capacity and
  laser mode remain retained in the startup settings object but are not yet
  applied to gameplay subsystems. The marker reuses the original sprite
  slot and persists through the existing sprite save data; its visual lifecycle
  is a bounded single-sprite approximation of the original separate marker. The old
  `gamestartup ... enda` script block remains a NeoBuild map-start extension.
- `onevent EVENT_INIT`, `EVENT_GAME`, `EVENT_KILL` and `EVENT_PICKUP`
  register the corresponding NeoBuild map-start, fixed-update, actor-kill and
  pickup handlers. These event names/dispatch points are a bounded subset,
  not full native event sequencing.
- Top-level `action NAME [START [FRAMES [VIEWTYPE [INCREMENT [DELAY]]]]]`
  definitions compile into bounded animation descriptors. Omitted values
  default to `0, 1, 0, 1, 0`, so stock one-frame declarations such as
  `action RUBCAN` remain valid. An explicit frame count of zero is accepted as
  a legacy static pose and is normalized to one tile per directional view;
  negative frame counts remain invalid. This covers stock declarations such
  as `ADUMMYDUKESTAND` without creating a zero stride or modulo-by-zero path.
  Actor `action NAME` commands
  select the descriptor; frames remain relative to the actor's stable source
  tile. Frame increments may be negative or greater than one. Directional
  selection supports view types 2 (8 directions/2 tiles), 3 and 4 (16
  directions/4 tiles with mirrored halves), 5 (8 directions/5 tiles), 7
  (12 directions/7 tiles), 8 (8 directions/8 tiles), 9 (16 directions/9
  tiles), 12 (12 directions/12 tiles) and 16 (16 directions/16 tiles).
  View types 0 and 1 use a single image. Direction selection is relative to
  the actor angle and current camera position; mirrored views use the sprite
  horizontal-flip bit. Each view occupies a complete frame run, with frame
  stride derived from frame count and the absolute increment. Delay values use
  four-value bands (0–3 each update, 4–7 every second update, 8–11 every third,
  and so on). This is a bounded implementation of the documented art layouts,
  not a bit-exact comparison with the original executable's renderer or tic
  scheduling.
- Top-level `move NAME [HORIZONTAL [VERTICAL]]` definitions compile into
  horizontal and vertical velocity targets; both components default to zero.
  A selected zero-velocity move remains active so the baseline actor motor
  converges any existing momentum toward zero. Stock stationary declarations
  such as `move RESPAWN_ACTOR_FLAG` are therefore not treated as no movement.
- Top-level `ai NAME ACTION MOVE [FLAGS...]` definitions bind an action,
  movement definition and supported movement flags. `ai NAME` in an actor
  body selects all three and resets the associated actor counters. The current
  flag subset is `geth`, `getv`, `faceplayer`, `faceplayerslow`,
  `faceplayersmart`, `jumptoplayer`, `spin`, `randomangle`,
  `seekplayer`, `fleeenemy`, `fleeplayer`, `looking`, `furthestdir` and
  `dodgebullet`. `fleeplayer` and `looking` use the documented bounded
  single-player mappings; the older numeric `looking` bit 2048 is only accepted
  as an actor-header movement bit, while Atomic numeric bit 1024 remains
  `furthestdir`.
- Actor-body `move NAME [FLAGS...]` selects a compiled movement definition.
  Horizontal motion is collision-clipped through the engine geometry service;
  vertical motion is bounded by the current sector's ceiling and floor.
  Full game-tic velocity convergence uses BUILD integer semantics: `geth` and
  `getv` apply the signed half-delta (`>> 1`), followed by `alterang` baseline
  one-fifth convergence (`/ 5`, truncating toward zero). Fractional sub-tic
  updates retain a bounded interpolation fallback. `fleeenemy` and `furthestdir`
  share the original two-direction
  `furthestangle` selection every 32 move tics. For non-player actors, the
  original 64-tic phase alternates a half-turn with a geometry scan. The scan
  uses `CLIPMASK1` and the original absolute-X-plus-absolute-Y distance
  comparison. Only `furthestdir` assigns the player sprite as owner; `fleeenemy`
  retains its previous owner. Legacy `fleeplayer` maps to this single-player
  flee behavior. `spin` and `jumptoplayer` use the shared BUILD sine table
  with the original integer `>> 6` / `>> 5` impulses. The movement counter
  advances after the CON body, matching the original script/move ordering.
 `dodgebullet` tests same-sector projectiles for the original forward-arc,
  incoming-direction and cross-product threshold, then turns by one of the two
  original 512/1536 angle offsets. Its random bit comes from the actor-local
  stream rather than Atomic's shared `TRAND` ordering; projectile-list filtering
  and exact global random sequencing therefore remain approximate.
- Actor-body `fall` applies the configured gravity to vertical velocity,
  capped at 6144, then uses the actor system's geometry-clipped vertical range.
  Parallax sky floors disable gravity; parallax sky ceilings and underwater
  sectors use one-sixth gravity. The command clears sprite offsets, applies the
  original 256-unit floor stand-off, preserves the underwater high-speed
  velocity adjustment, and handles the water-surface tile exceptions for
  octabrains, drones and commanders. High-impact squish/guts/landing sounds,
  the original cached global-z refresh cadence, and complete slope/player/
  badguy-specific falling cases remain unsupported. Fall currently requires
  the sprite to be registered in the actor system; unregistered scripted sprites
  and ordinary falling items do not yet receive this actor-fall integration.

At the current game integration boundary, the stock `gamestartup` settings
record is parsed during load. Map setup then completes before the retained
NeoBuild `gamestartup ... enda` map-start extension and `EVENT_INIT` run.
Each fixed gameplay update runs
the weapon system, actor system and pickup system first; accumulated actor
kills are then dispatched as `EVENT_KILL`, followed by collected pickups as
`EVENT_PICKUP`, and finally the CON fixed-update/`EVENT_GAME` handler. This is
the module's current dispatch order, not a claim that every original Atomic
event or callback ordering has been reproduced.

## Executable subset

Startup, event, state and actor bodies support `setvar`, `addvar`,
`setvarvar`, `addvarvar`, `state`, `addhealth`, `addphealth`,
`quote`, and the native actor commands described below. The variable
predicates `ifvare`, `ifvarn`, `ifvarl`, `ifvarg`, `ifvarvare`,
`ifvarvarn`, `ifvarvarl` and `ifvarvarg` operate on the bounded runtime
variable stores. These `ifvar*` conditions, `gamevar` and `onevent` are
NeoBuild extensions in this slice, not claims of native Duke3D v1.5 behavior.
Missing variables read as zero.

Actor-body native conditions currently include:

- `ifp FLAG`: evaluates `palive`, `pdead`, `pfacing`, `phigher`,
  `pwalking`, `pwalkingback`, `prunning`, `prunningback`, `pjumping`,
  `pducking`, `ponsteroids`, `pstanding`, `pjetpack`, `ponground`,
  `pfalling` and `pkicking`. Health and timed-inventory flags read the live
  player state; `phigher` compares player camera Z with actor Z (smaller BUILD
  Z is higher), and `pfacing` is a 45-degree camera-facing test.
  Walking/running flags use current directional input and the configured run
  modifier; ducking uses the crouch input. Jumping/grounded/falling and
  standing use the controller's current physics state. `pkicking` reads the
  active single-player quick-kick timer started by `pkick`; it is not an exact
  original animation or tic-state mapping. `pshrunk` reads the timed player
  shrink state applied by an enemy/CON `SHRINKSPARK` projectile; full player
  scale rendering, collision dimensions and shrink animation are not yet
  reproduced.
- `ifpdistl` / `ifpdistg`: strict less-than / greater-than comparisons using
  the actor-to-player horizontal Euclidean distance. This is not bit-exact
  BUILD `ldist`.
- `ifcansee`: queries the engine geometry visibility service from the actor
  eye position to the current player camera.
- `ifcanshoottarget`: preserves the original close-range shortcut (true at
  1024 units or less), then tests the actor's facing direction and two
  neighboring horizontal hitscan rays. Normal enemies use 16-angle-unit
  offsets and a strict 768-unit clearance threshold; large enemies (x-repeat
  above 56) use 48-angle-unit offsets and a 3084-unit threshold for the first
  two rays. The final ray retains the original 768-unit threshold. Actor
  sprites are excluded from their own rays, same-tile sprite hits block the
  predicate. A masked-wall hit on the forward ray short-circuits success for
  non-passive enemy definitions; the same original hitscan sentinel is treated
  as a clear ray for either angled probe.
  Enemy rays start 42 * 256 Build-Z units below the sprite origin. This is a
  bounded geometry-backed approximation: actor classification comes from the
  registered non-passive actor definition, the ray query uses NeoBuild's
  sprite shapes and clip mask, and no hit along the full bounded map ray counts
  as clear. The query uses the original Duke3D `CLIPMASK1` value
  (`0x01000040`), not the engine's actor-movement clip mask. It does not
  establish bit-exact Atomic `hitasprite` behavior.
- `ifhitweapon`: true for a hit caused by the player weapon system,
  including its projectile splash explosions. Hits from actor projectiles and
  generic radius damage do not set this flag. The signal is consumed for the
  actor's next script update.
- `ifwasweapon TILE`: compares the actor's most recently recorded damage
  source tile with the numeric tile operand, matching the original
  `hittype.picnum == TILE` predicate. The source tile remains available after
  the one-update `ifhitweapon` event is consumed and is replaced by a later
  supported damage source. Player-weapon mappings include `KNEE` 2521 for
  kick, `SHOTSPARK1` 2595 for pistol/shotgun/chaingun, `RPG` 2605,
  `RADIUSEXPLOSION` 1670 for pipe bombs/trip mines, `SHRINKSPARK` 1646,
  `DEVISTATORBLAST` 1642, `FREEZEBLAST` 1641 and `COOLEXPLOSION1` 1360.
  CON `hitradius` records the current source actor tile as well. Original
  flame and trip-mine laser sources remain unsupported; this is not complete
  original damage-source parity.
- `ifai`, `ifaction`, `ifmove`: compare the currently selected AI, action
  and move names. AI selection binds its declared action, movement definition
  and movement flags; move selection binds its declared velocity targets.
- `ifcount` reads the shared movement counter (`g_t[0]`), while
  `ifactioncount` reads the action counter (`g_t[2]`). The movement counter
  increments after the actor body; the action counter increments only when the
  sprite-lotag action delay expires. Both use the original greater-or-equal
  comparison. The movement counter also drives periodic AI timing.
- `ifactor TILE`: compares the current actor sprite's tile number.
- `ifspawnedby TILE`: compares the tile of the spawning sprite recorded by
  the current sprite's owner index; unowned map actors do not match a parent
  tile. This uses NeoBuild's retained owner metadata as the source tile.
- `ifonwater`, `ifinwater` and `ifoutside`: inspect the current actor
  sector's lotag (1/2) and parallax ceiling flag.
- `ifgapzl VALUE`: compares the sector's integer vertical gap in BUILD units
  divided by 256, using a strict less-than comparison.
- `iffloordistl VALUE` and `ifceilingdistl VALUE`: measure the actor's
  current geometry distance to the floor or ceiling and compare inclusively
  against `VALUE * 256` Build-Z units. The query uses the actor's current
  sector, a 127-unit radius and the 256-unit z origin offset used by the
  reference actor z-range query. Geometry is refreshed for each actor update,
  rather than reproducing the original cached `hittype` z-range cadence.
- `ifawayfromwall` tests the four diagonal points offset by 108 units from
  the actor center. It is true only when all four points resolve to the actor's
  current sector.
- `ifnotmoving` follows the original `hittype.movflag` wall-collision test:
  it is true when the previous actor movement attempt hit a wall. Sprite-only
  collisions do not set it. The result is sampled on the next actor update and
  is transient; it is not persisted in save files. The full original BUILD
  movement-result bitfield is not represented.
- `ifactornotstayput` is true only for living actors without a stay-put sector.
  The marker is initialized from the map sprite's spawn sector for the stock
  stay-put classes (`LIZTROOPSTAYPUT`, `OCTABRAINSTAYPUT`,
  `COMMANDERSTAYPUT`, `PIGCOPSTAYPUT`, `PIGCOPDIVE`, `LIZMANSTAYPUT`,
  `BOSS1STAYPUT` and `BOSS4STAYPUT`) and for CON `useractor` type 2
  (`badguyjunk`). It remains attached to the actor when `cactor` changes its
  script tile. CON-driven movement and the native AI clip-move paths reject a
  result that leaves the recorded sector. Custom `DUKE3D.ACTORS` definitions
  can set the optional final `stay_put` column to `1`; it defaults to `0`.
- `ifstrength VALUE`: true when live actor health is less than or equal to
  `VALUE`. `ifdead` checks the engine actor's zero-health/dead state; the
  original bytecode tests a negative sprite extra, which this actor model does
  not represent directly.
- `ifphealthl VALUE` and `ifphealthg VALUE`: compare current player health
  strictly less than or strictly greater than `VALUE`; equality satisfies
  neither predicate.
- `ifplayersl VALUE` and `ifplayersg VALUE`: compare the active-player count
  strictly less than or greater than `VALUE`. This module currently runs only
  one local player, so the predicates compare against one; they do not imply
  co-op or network-session support.
- `ifrnd VALUE`: accepts `0` through `256` and compares one deterministic
  per-actor random byte against that threshold, so the documented probability
  is `VALUE / 256` (`0` never passes and `256` always passes). It is not the
  original shared `TRAND` stream or guaranteed to reproduce its random call
  order.

Actor-body native commands currently include:

- `hitradius RADIUS HP1 HP2 HP3 HP4`: applies a bounded radius query to the
  live player, registered gameplay actors and registered breakable/explosive
  world objects in range with line of sight. Horizontal distance selects the
  original three damage bands: `HP3 <= damage < HP4` inside the first third,
  `HP2 <= damage < HP3` inside the middle third, and `HP1 <= damage < HP2`
  in the outer third. Equal band endpoints yield the exact endpoint value.
  Damage uses a separate deterministic local generator, not the original
  shared `TRAND` stream. Each affected actor records the source tile for
  `ifwasweapon`: RPG sources retain tile 2605 and ordinary radius damage
  records RADIUSEXPLOSION tile 1670. Registered props use their normal damage
  path, preserving broken tiles, save state and explosive chain reactions.
  The player receives a bounded horizontal impulse through the normal movement
  velocity/friction path; registered actors receive a collision-clipped
  one-tic outward shove. These are clean-room knockback approximations, not
  Atomic's exact mass-, vertical- and status-list-dependent behavior.
  SHRINKSPARK tile 1646 is rejected because the original command applies a
  shrink effect instead of ordinary HP damage. Radius damage also checks
  supported glass overlays and ceiling-light surfaces with line of sight;
  other wall/sector materials, flammable scenery, status-list filtering and
  exact player/actor damage side effects remain incomplete.
- `strength VALUE`, `addstrength VALUE`, and `killit` to set, adjust or
  remove the current actor.
- `count VALUE` and `resetcount` write the same movement counter used by
  `ifcount`; the movement counter advances once after the actor body, matching
  Atomic `move()` ordering. `resetactioncount` clears the separate action count
  used by `ifactioncount`. The action frame clock advances by four `totalclock`
  units per actor update (`TICSPERFRAME`), and its frame offset advances only
  when `sprite.lotag` becomes strictly greater than the action delay. Action
  delays are limited to 32763 so the signed sprite lotag clock cannot overflow.
- `action NAME` selects a compiled action descriptor and resets its action
  count and frame offset without resetting the shared movement counter. The
  action clock advances before the actor body by `TICSPERFRAME` (4); when the
  sprite lotag becomes strictly greater than the descriptor delay, the action
  count and frame offset advance and the frame offset wraps at the declared
  frame-count/increment cycle. The actor system resolves the accumulated frame
  offset and supported view direction while keeping the source tile stable for
  script dispatch, health definitions and save/restore. Full totalclock
  scheduling, interpolation and directional boundary rounding remain open.
- `ai NAME` applies a compiled AI descriptor and resets the movement counter,
  action count and action frame offset. `move NAME [FLAGS...]` selects a
  compiled move, resets the shared movement counter, and retains the current
  action frame state and its
  movement flags. Active moves always converge toward their horizontal
  velocity target and (while below the original vertical cap) vertical target;
  `geth` and `getv` add the stronger half-delta convergence. Player-facing,
  smart-facing, slow-facing, periodic seek, spin, jump impulse and two-ray
  escape selection are implemented as bounded approximations. Movement uses
  collision clipping and slope-aware z-ranges; exact integer overflow,
  Holoduke/last-shot seek targets, original `dodge()` shared-`TRAND` ordering and
  full weapon-status filtering, sprite-specific collision and actor sleep
  behavior remain open.
- `spawn TILE` creates a child at the executing actor's position and
  preserves the parent sprite index for `ifspawnedby`. When the tile has a
  registered built-in, data-file or CON actor definition, the child becomes a
  normal gameplay actor (bounded by the save format's 4,096-actor limit) with definition health, stay-put metadata and actor
  collision flags. Creation during an actor update is queued until the current
  actor pass ends; the child is inserted before runtime-only transient sprites
  to preserve the save system's persistent-sprite ordering, and its CON body
  first runs on the next update. These actors are included in the normal world
  and actor save state, and load reconstructs their actor records from the saved
  sprite and actor lists. Tiles without
  actor definitions still use the bounded pool of up to 128 transient visual
  sprites, which are not saved. Original tile-specific initializers, complete
  status/action setup, specialized pickup or interaction registration and
  unrestricted actor construction remains unsupported.
- `debris TILE COUNT` and `guts TILE COUNT` create bounded transient pieces
  with deterministic tile variation, parent/player ownership, gravity, wall
  clipping and floor/ceiling bounce.
- `lotsofglass COUNT` dispatches to the stock `spriteglass` behavior using
  `GLASSPIECES` tiles 1031–1033, 36×36 repeats, the source palette, randomized
  shade and the original horizontal/vertical launch ranges. Native world
  impacts now break masked `GLASS` overlays (503 to 504), clear both sides of
  linked glass walls, shatter `STAINGLASS1` overlays with bounded palette
  variation, and replace the six stock wall/ceiling light tiles with busted
  variants. Hitscan, moving projectiles, explosive radius damage and CON
  `hitradius` dispatch these impacts. Wall shards follow the stock
  `lotsofglass`/`lotsofcolourglass` wall layout: one map-unit interior
  normal offset, integer spacing by count+1, per-fragment sector resolution,
  sector-range z selection with the original source-height fallback, fixed
  impact-relative launch angle, stock ordinary/stained vertical-speed ranges,
  fixed -32 shade, 36x36 repeats and the original tile/palette variation.
  The attacker sprite is retained as the fragment owner when the impact has
  one. Wall lights use the ordinary wall-fragment profile. Ceiling shards
  follow `ceilingglass` placement: integer-truncated edge steps, one shard
  after each accumulated step, sequential wall pairs excluding the closing
  edge, and the descending `GLASSPIECES+(j%3)` tile cycle. Every ceiling shard
  retains the source/attacking sprite owner when one is available. The original
  per-edge count is preserved when it fits; oversized sectors and nearly-full
  pools receive an evenly distributed reduced batch rather than losing the
  entire effect. A failed partial allocation rolls the batch back. The owner
  is carried through direct hitscan/projectile impacts and radius damage.
  `lotsofcolourglass` remains an internal game-code helper, not a stock CON
  instruction. The shared transient pool allows 64 particles per batch and
  256 active particles. Random draws use the bounded local effect generator,
  not the original shared `TRAND` stream; sound routing, status-list ordering
  and ongoing particle physics remain approximations.
- `shoot TILE` launches a moving projectile through the actor system when
  the executing actor has a configured ranged projectile definition. The
  operand selects the visual tile; projectile speed, damage and impact behavior
  come from the actor definition. Actor sprites use the actor health path;
  registered breakable and explosive prop sprites use the normal world-object
  damage path, including broken-tile changes and bounded explosive chain
  reactions. Unregistered decorative sprites are not treated as props. Original
  hitscan shot types, auto-aim, spread and weapon-specific hit effects remain
  unsupported.
- `sound NUMBER` plays a numbered effect at the executing actor's sprite.
  `soundonce NUMBER` first checks all active voices with that number and does
  nothing when one is already playing. `stopsound NUMBER` stops every
  SoundBank-managed instance of the number. `globalsound NUMBER` plays at the
  current player sprite, or as a centered direct sound in a headless context.
  Numbered sounds are limited to IDs 0–449 and must exist in the loaded sound
  definitions/assets; missing sounds are silent without forcing actor fallback.
  Exact Atomic multiplayer routing and sound counter timing are not reproduced.
- `break` exits the nearest interpreter loop. At the actor-script root this
  ends the current actor pass; inside a brace block or called `state`, it exits
  only that block/state and the caller resumes after it. It does not kill the
  actor or erase actor-local gamevars.
- `sizeto XREPEAT YREPEAT` moves each repeat toward its target by one unit per
  actor update. Vertical growth is allowed only when the current ART tile height
  fits within the sector's ceiling/floor clearance; shrinking remains allowed.
  `sizeat XREPEAT YREPEAT` assigns both repeat values immediately.
- `cstat FLAGS` replaces the sprite cstat bitfield, while `cstator FLAGS`
  ORs additional bits into it. `spritepal PALETTE` changes the sprite palette,
  and `clipdist VALUE` sets the live sprite's collision clip distance. Palette
  and clip distance values are checked against the sprite byte range; cstat
  values are checked against the sprite bitfield. These commands leave the
  actor's stable source tile unchanged.
- `operate` performs the stock actor-centered sector-near-tag check at 768
  map units, only from an actor in a sector with lotag zero. It accepts the
  stock near-operator lotag family, excludes the locked/flagged cases and
  sectors containing an `ACTIVATOR` sprite, then dispatches only a registered
  NeoBuild world-interaction rule. Unregistered sector operations and the
  broader original `operatesectors` behavior remain unsupported.
- `addkills VALUE` adjusts the current episode's kill tally by the signed
  operand (clamped to 0–1,000,000) and clears the executing actor's stay-put
  sector restriction. It does not synthesize an actor death, a kill event or
  the normal kill score award. The actor's stay-put override is stored in save
  format version 14.
- `addammo WEAPON AMOUNT` adds ammunition to the weapon's mapped ammo pool;
  `addweapon WEAPON AMOUNT` unlocks that weapon and adds the same ammunition,
  selecting it when the current weapon is kick. Weapon indices follow the Duke
  weapon enum; kick (0) has no ammo pool. Ammunition is clamped to the
  per-ammo limits parsed from `gamestartup`: shareware uses its eight declared
  limits, while Atomic maps all nine modeled pools. Pistol and chaingun share
  the bullet pool, so their limits are combined using the larger declared cap.
  The player model applies a hard 999-unit safety ceiling; shareware-only
  unrepresented pools retain that default rather than being assigned a
  fabricated limit. Pickups and CON ammo commands use the same limits.
- `addinventory TYPE AMOUNT` sets amounts for steroids (0), scuba (2),
  jetpack (4), night vision (7), first aid (9) and protective boots (10);
  armor (1) is additive, palette-specific keycards use type 6, and Holoduke
  (3) is supported as an inventory amount. Its deployed state can be toggled
  and saved, but a functional remote Holoduke actor is not yet spawned.
  Other unrepresented inventory types remain unsupported; the entire actor
  body is rejected if one is used.
- `shadeto VALUE` accepts the legacy `-127` to `127` operand but is inert in
  this runtime, matching the retired-command behavior of later Duke-compatible
  runtimes. It does not modify sprite shade or lighting.
- `addphealth VALUE` adjusts player health directly, bypassing armor. It
  honors the player's god-mode flag, and permits a 200-health cap only when
  the executing actor tile matches the loaded `ATOMICHEALTH` definition.
  Positive non-Atomic healing is ignored while the player is already above
  normal health; negative deltas can still reduce overcharged health. Player
  save-state validation accepts the supported 0–200 health range.

Conditions and branches support a following single statement or a
brace-delimited block, nested conditions (up to 256 levels), nearest-`else`
binding, chained `else if` alternatives that continue after a braced branch,
and multiple statements on one physical line. Brace-delimited branches
count as one nesting level. Actor scripts and reachable states
are preflighted before execution. Both branches are validated, but the
execution budget uses the worst branch because only one branch runs. An
unsupported instruction/predicate or movement flag, cyclic or over-deep state
call, unresolved AI/action/move reference, exceeded instruction budget or
global gamevar capacity makes the entire actor body non-executable. No
supported prefix is run before falling back to the simplified built-in AI.
A fully supported actor body owns that actor update, with the documented
approximate action and movement implementations.

## Explicit gaps

The parser has a bounded keyword/operand catalog and is not a complete Atomic
CON grammar or preprocessor. It does not provide general expressions, gamearrays,
engine-backed system variables, complete original per-player selection semantics,
original save/network serialization and replication, exact action-view
boundary/tic ordering and interpolation, complete AI flag semantics, native
actor-local physics outside the registered-actor fall path, broad projectile/weapon
scripting, unrestricted actor construction and tile-specific spawn initialization,
advanced audio routing and exact shared-`TRAND` glass sound/particle ordering,
inventory types other than the documented subset, sector mutation, rendering,
file or native calls, multiplayer synchronization,
or complete event sequencing.
The additional
predicates listed below are executable within their stated approximations;
co-op `ifgotweaponce` currently evaluates false because the module has no
co-op session. `ifdeployed` checks the live single-player Holoduke deployment
state. The Holoduke uses its 2400-tic duration, a transient tile-1348 decoy at
the deployment point, visibility-based attraction for supported actor AI and
CON `seekplayer` steering, and save-version-13 deployment-location data.
The original status-10 multiplayer ownership model, full hologram fall/animation
sequence, and networked decoys are not implemented. `shoot` and `spawn` execute only within the bounded
cases documented above. `addammo`, `addweapon` and the documented
`addinventory` subset are executable. If an unsupported actor command occurs inside an actor body, that
complete body is skipped and built-in simplified AI remains the fallback.
This deliberately avoids partial execution masquerading as compatibility.

The token-stream parser preserves source line numbers and consumes statements
independently of physical newlines. Unknown ordinary commands are conservatively
skipped to the next recognized keyword or structural brace. The loader limits
expanded source to 4 MiB, include files to 32, include depth to 32, tokens to
131,072, lines to 16,384, token length to 4,096 bytes, definitions to 2,048,
quotes to 512, gamevars to 256, event handlers to 64 and compiled instructions
to 65,536. Execution is bounded to 2,048 instructions per invocation and
script control-flow/state nesting to 256. Parsing, actor preflight and runtime
execution share that script limit; include expansion keeps its separate
32-level bound. This allows deep stock `if`/`else if` chains without allowing
unbounded recursive work. Include cycles, unsafe include paths,
missing includes, unterminated strings/comments, malformed recognized
declarations, unmatched braces and unclosed actor/state/event blocks reject
the CON load.

Save format version 20 adds the action-frame offset to the NeoBuild-specific
CON runtime persistence introduced in version 19. It stores global and
per-player gamevars, per-actor gamevars and script/action/move/counter/random
state, in addition to mutable wall flags, wall base and overlay textures, and
sector ceiling/floor textures as runtime state. Versions 17–19 remain readable;
their old standalone counter/action phases are migrated to the shared movement
counter and restarted action phase. This does not provide original Duke3D
save-file or network-session serialization. The v20
map identity check excludes those mutable surface fields so a broken surface
does not invalidate its own save. Versions 7–18 remain readable; older saves
retain their historical map validation and versions before v17 load freshly
initialized CON runtime state because they contain no CON snapshot. This is
NeoBuild save-state support, not original Duke3D save compatibility or network
synchronization.

For pre-v17 saves, CON globals, player variables and actor script state reset
to the declarations' initial values. The startup block is marked as already
completed so a later map transition does not replay `gamestartup` over the
player state restored from the legacy save; as a result, global gamevars that
were changed only by `gamestartup` cannot be recovered from those older files.

The module logs unsupported command counts. `DUKE3D.SCRIPT` remains a separate
supplemental NeoBuild event language; it is not a CON translator. Reading a
real `GAME.CON` successfully means only that the supported declarations could
be loaded; it does not prove original runtime behavior.

## Actor lifecycle commands

`mikesnd` takes no operands and reads the current actor sprite's `yvel` as a numbered sound ID. It plays that sound at the actor only when no SoundBank voice with that number is already active; IDs outside 0–449 fail actor preflight. Missing or disabled audio backends leave playback silent without blocking subsequent CON statements.

`getlastpal` takes no operands. For registered non-player actors, `spritepal VALUE` saves the current sprite palette in dedicated actor state before applying the new palette; `getlastpal` restores it and clears the saved value to zero. This does not reuse `tempang`, which the original AI also uses. The previous-palette byte is serialized in save version 16; versions 7–15 remain readable with a zero default. The original APLAYER-specific player-palookup path is not represented by this actor-only runtime.

`resetplayer` takes no operands. In the supplied single-player `GAME.CON` death/freeze/grow branches, it exits the actor script and restarts the current map through the host loading transition with fresh player state. The original last-saved-position menu path and multiplayer `pickrandomspot`/inventory/weapon reset path are not implemented.

`debug VALUE` takes one numeric operand and writes it to the engine console as a decimal integer, matching the stock command's diagnostic output. It does not display a HUD quote or alter gameplay.

`wackplayer` takes no operands and runs the player angle-shock behavior: horizon increases by 64, the camera begins a nine-tic return-to-center, and a deterministic local random value supplies a small screen-roll/look impulse that damps over the same 30 Hz update path. This does not use the original shared `TRAND` stream, and the separate `look_ang` visual offset is not yet connected to weapon-view placement.

`palfrom TIME RED GREEN BLUE` consumes up to four numeric operands. Omitted trailing values default to zero, so the stock `palfrom 24 16` form means a 24-tic red flash of 16 with green and blue zero. TIME is limited to 0..32767 and each component to 0..63. The player stores and expires this RGB state at 26 Hz. The HUD approximates the effect with a palette-nearest-color screen-edge frame because `BuildGameView` has no full-screen palette blend/remap primitive; full-screen palette rendering remains incomplete.

`endofgame TICS` accepts one delay operand from 0 to 93600 tics. It stops normal actor and input updates, advances a 26 Hz ending countdown, then enters the episode-complete state. The existing end screen is reused; original custom-exit sound behavior, `ud.eog` sequencing and the Atomic ending cinematic are not implemented.

`tossweapon` takes no operands and invokes the bounded single-player equivalent of the original `checkweapons` path. It uses a deterministic local random stream: one branch creates a normal persistent pickup sprite for the current pistol, shotgun, chaingun, RPG, pipe-bomb, shrinker, devastator, trip-mine or freezer weapon; the alternate branch creates the original `EXPLOSION2` effect for RPG and pipe-bomb only. Kick and Expander are left unchanged: the original Grow/Expander slot shares a sprite tile with Shrinker, but the module does not model that original shared pickup meaning, and the original HandRemote slot is absent. This is not original shared-`TRAND` parity.

`respawnhitag` takes no operands. It reads the executing actor's `hitag` (or `yvel` for the original female/statue respawn classes) and activates hidden map `RESPAWN` sprites whose `lotag` matches. Each activated marker advances for 12 actor tics, then creates its `hitag` tile at the marker position. Registered actor tiles join the actor system with their configured health; registered pickup tiles are restored as ordinary persistent pickup sprites. The consumed marker retains tile 9 and a terminal counter as a hidden persistent tombstone, preserving owner-tile metadata, stable sprite indexes and save ordering. The single-player module ignores palette-1 multiplayer-only markers. This bounded path does not reproduce the original transporter-star presentation or monster-off filtering.

`money COUNT`, `mail COUNT` and `paper COUNT` create between zero and 64
tile-1233 MONEY, tile-4410 MAIL or tile-4460 PAPER visuals through the bounded
transient effect pool. All three use the stock base-tile appearance, owner,
initial vertical scatter, shade and repeats. They use the runtime's independent
effect RNG and simplified four-second particle physics rather than the original
shared-`TRAND` ordering and native item update path. Full MONEY/MONEY+1,
MAIL/MAIL+1 and PAPER/PAPER+1 animation and physics remain incomplete; money
scoring and collection are not implemented.

`sleeptime TICS` stores a short-range actor timer (0..32767) on a registered
actor. It decrements at 30 Hz; a value of 1 transitions to sleeping on the next
actor tic. Sleeping actors skip CON and built-in AI execution until the
distance-derived wake counter reaches its threshold and the player is visible.
The sleep state and timer are included in save version 16; readers remain
compatible with versions 7 through 14. This is a bounded single-player
emulation of the original status-2 / `movefta` lifecycle, not an exact status
linked-list or multiplayer implementation.

`resetplayer` is a native single-player current-map restart request that exits the actor script; last-saved-position menu and multiplayer respawn branches remain unsupported. `wackplayer` is a native player camera jolt with bounded recenter and deterministic local look/roll impulse; `debug` writes numeric output to the host console.

`nullop` takes no operands and performs no gameplay operation; it consumes
only its own token and continues to the next statement. It is distinct from
the runtime's unsupported-command marker, so its use does not cause an otherwise
supported actor body to fail preflight.

`tip` takes no operands and restarts the player's 26-tic HUD hint counter.
The counter advances at 26 Hz; while it is active the HUD draws tile 2576 and
then tile 2577, suppressing the normal weapon view. The original vertical-offset
table has 21 entries although the command initializes the counter to 26, so
NeoBuild clamps that lookup to the available range. Camera look and hard-landing
offsets are approximated from the module's camera/controller state; the
original player sway, full view placement and exact weapon-view timing remain
incomplete.

`pkick` starts a 14-tic single-player quick-kick state when one is not already
active. At eight remaining tics, the weapon system emits a KNEE hitscan hit
using source tile 2521. `ifp pkicking` observes the active timer. The original
weapon/camera animation and multiplayer ownership are not implemented.

`pstomp` binds the executing actor sprite to a 15-tic player knee sequence when
the player is alive, has normal-size sprite repeats and can see the target. The
player turns toward the target during the sequence. At completion the actor
system removes the bound registered actor only when it remains within 1400
horizontal BUILD units. This uses the module's normal actor-kill accounting;
original JIBS/BLOODPOOL effects, `SQUISHED` sound, player-on-player kills,
female/statue respawn exceptions and exact knee camera animation remain
incomplete. `pshrunk` is driven by a saved timer from `SHRINKSPARK` projectile
hits; full player-scale rendering and collision changes remain incomplete.

## Regression coverage

`Duke3DGameplayTests.cpp` uses generated fixtures to cover numeric declarations,
startup and event handlers, variable operations and comparisons, nested and
same-line conditional blocks, nearest-`else` binding, chained `else if` after
braced alternatives, actor scripts dispatched
by tile, state calls that retain actor context, distance predicates, geometry
visibility inputs, weapon-only `ifhitweapon` signaling, source-tile
`ifwasweapon` comparisons, bounded player/actor radial `hitradius` and its
distance-band regressions, floor/ceiling-distance,
wall-proximity, previous-wall-hit, three-ray `ifcanshoottarget` and the
additional predicate group (visibility, projectile, sound, respawn, palette,
angle, input, space and weapon-source checks), timed `palfrom` RGB parsing/defaults
and timer behavior, `cactor`, Holoduke inventory and `fall`
gravity settings and
actor vertical motion, AI/action/move state
comparisons, action-definition parsing, directional and mirrored action-view
selection, global/per-player/per-actor variable flags, arithmetic and gamevar
comparison operators, bounded deterministic random assignment, actor-local
variable isolation and read-only enforcement, bounded AI/move definition parsing
and collision-clipped actor movement, parent-owned visual spawn, configured ranged-projectile shoot, numbered actor
sound commands and live sprite size/cstat/palette controls, stable source-tile
damage/save behavior, actor counters and health commands, actor-local gamevar
persistence and isolation between sprites, `actor`/`useractor` header action/move defaults and named/numeric movement flags, `useractor` registration and state
execution, nearest-scope `break` control flow, stock `gamestartup` gravity
settings and registered-actor `fall` physics, unsupported-predicate/command
fail-closed behavior, execution-budget preflight, `killit` termination,
god-mode suppression, Atomic Health's
double-health limit and malformed block/string handling. The `nullop` test
verifies zero-operand parsing, zero unsupported-command count and next-statement
dispatch; the `tip` tests verify 26 Hz countdown and both HUD frames; `money`, `mail` and `paper` tests verify their requested transient
counts and base-tile appearance,
including the bounded 64-item rejection; `sleeptime` tests verify
the 30 Hz countdown, sleep-before-dispatch behavior, proximity/visibility wake
and actor-save restoration; `pkick`/`ifp pkicking` tests verify timer activation
and the scheduled KNEE hit event. The weapon-system regression also verifies
that the timed impact damages a nearby target. Tests do not copy retail CON
scripts or compare against original-executable output.

The supplied shareware Duke3D GRP has also passed the existing
`duke3d-shareware-smoke` startup/data-loading check for `GAME.CON`,
`DEFS.CON` and `USER.CON`. That check demonstrates bounded parsing and
module startup only; unsupported stock behavior remains skipped and this is
not retail runtime or original-executable parity.

## Additional predicate and actor mutation coverage

The following conditions are now mapped from the native CON token stream into
the actor VM: `ifcanseetarget`, `ifbulletnear`, `ifnosounds`, `ifrespawn`,
`ifsquished`, `ifpinventory`, `ifspritepal`, `ifangdiffl`, `ifhitspace`,
`ifmultiplayer`, `ifinspace`, `ifinouterspace` and `ifactornotstayput`.
`ifpinventory` preserves the original not-equal behavior: amount predicates
test whether the live amount differs from the specified value; armor is
compared with the 100-point maximum and access-card checks use the actor
sprite palette. `ifgotweaponce` is co-op weapon-record logic and currently
returns false in this single-player module. `ifdeployed` is an explicit
NeoBuild extension that checks a saved Holoduke deployment flag.

`ifcanseetarget` calls the geometry visibility service from a bounded
randomized-height actor origin; the random stream is per actor, not Atomic's
shared `TRAND`. `ifbulletnear` is a read-only projectile query.
`dodgebullet` now uses the original incoming-projectile geometry and the
original two possible turn offsets, with a per-actor deterministic random bit
instead of shared `TRAND` ordering.
`ifnosounds` checks SoundBank voice ownership, and `ifrespawn` consults the
monster/inventory/item respawn configuration with monster classification
taking precedence. `ifsquished` uses a sector-gap approximation and is not
slope-aware.

`cactor TILE` changes the actor source tile after preflight, creates a
definition copy when necessary, and is persisted by save version 12. The save
reader remains compatible with versions 7 through 11. `DUKE3D.CFG` now reads
and writes `respawn_monsters`, `respawn_items` and `respawn_inventory`.
Useractor type 0 remains passive; types 1–3 are registered as hostile, and
types 2–3 additionally receive the stay-put sector restriction. Synthetic
regressions cover these type bits, but they do not establish full original
initialization or AI parity. Built-in stay-put markers are initialized for the
currently enumerated stock classes; the enumeration is not proven exhaustive
against every edition/map-specific case.
