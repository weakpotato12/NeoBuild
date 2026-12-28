# KenBuild combat implementation

This is a focused implementation reference, not a compatibility scorecard.
KenBuild parity remains tracked in [GAME_MODULE_PARITY.md](GAME_MODULE_PARITY.md).

## Current combat slice

`KenBuildCombatSystem` owns weapon selection, firing, projectile status updates,
and direct damage to brown-monster sprites. The three weapon profiles live in
one explicit definition table rather than being inferred from pickup tiles:

| Weapon | Projectile tile | Repeat | Direct hit damage | Movement profile |
|---|---:|---:|---:|---|
| Bomb | 100 | 16 | 1 | `sine * 5 >> 8`; vertical launch from horizon 80; gravity |
| Missile | 169 | 32 | 4 | `sine >> 4`; vertical launch from horizon 100 |
| Grabber | 167 | 64 | 16 | `sine >> 5`; vertical launch from horizon 100 |

Press `1`, `2`, or `3` to select the bomb, missile, or grabber; press `F` to
fire once. Firing consumes one matching ammunition unit. Projectiles use
status 6, retain their owner and damage in sprite fields, move on the KenBuild
3-tick simulation cadence, and are removed or converted to a short status-5
explosion on impact. Missing weapon sounds remain silent through the optional
sound-bank interface.

When combat initializes, brown monsters use status 2 unless already active
(status 1); their health is initialized from sprite repeats
`max((xRepeat * yRepeat) >> 5, 1)`. A direct projectile hit reduces health by
the weapon profile's damage. At zero health, the sprite becomes a non-clipping
gift box in status 12, which uses the existing permanent-pickup path.

## Evidence and limits

The synthetic gameplay tests cover weapon definitions and selection, ammo
consumption, projectile creation and movement, empty-ammo behavior, a missile
hit against a brown-monster fixture, damage, and the death-to-gift-box
transition. Exact observed validation:

```sh
cmake --build src/build/kenbuild-review --target neobuild_tests --parallel 4
cmake --build src/build/kenbuild-review --target BuildEngineHost KenBuildGame --parallel 4
ctest --test-dir src/build/kenbuild-review -R 'kenbuild_(gameplay_tests|game_module_smoke)' --output-on-failure
```

Result: `kenbuild_gameplay_tests` and `kenbuild_game_module_smoke` passed (2/2).
The configured build was headless, used generated fixture data, and did not
load original KenBuild assets or compare against an original executable.

Enemy movement and attacks, full status-list scheduling, bomb blast damage,
grabber homing, bouncing, complete vertical collision physics, player
damage/death/rebirth, weapon cadence/animations, and complete weapon audio are
not implemented or verified. These values and transitions document the
current port behavior; they do not establish complete or reference-verified
KenBuild parity.
