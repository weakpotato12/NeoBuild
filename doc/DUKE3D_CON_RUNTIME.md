# Duke3D original CON runtime slice

The Duke3D module optionally reads user-supplied `GAME.CON`. It follows
`include` declarations through the engine filesystem, with each include limited
to a basename. No original CON file or game source is distributed here. This
document describes the new NeoBuild implementation, not a compatibility
claim.

## Recognized declarations

- `define NAME INTEGER` adds a numeric symbol. Values use the engine's bounded
  integer parser. `NO` and `YES` are built-in boolean constants.
- `gamevar NAME INTEGER [FLAGS]` creates a zero-based runtime variable. The
  optional flags value is parsed but does not implement original variable
  scoping or persistence rules.
- `definequote INTEGER "text"` registers a message up to 160 bytes.
- `actor TILE [STRENGTH] ... enda` compiles a per-tile actor script. The
  optional numeric strength is read from the actor header and records an
  initial actor-strength override. The body is invoked for matching live
  actors during the actor-system update. A body runs only if all its reachable
  instructions and called states are supported; a partially supported body is
  skipped as a whole so its side effects cannot duplicate the fallback AI. A
  fully supported body owns that actor update. Any unknown or unimplemented
  command/predicate marks the complete reachable body unsupported, so no part
  of it executes. The current native actor slice includes `ifpdistl`,
  `ifpdistg`, and signed `addphealth`, along with supported
  state/variable/message/health instructions. Dynamic body commands such as
  `strength` remain unsupported and do not change the header override. It does
  not register a new actor definition or implement the original actor/action model.
- `useractor` blocks are bounded and skipped by the gameplay subset. Their
  nested `state` calls do not open top-level state declarations.
- `state NAME ... ends` defines a callable state.
- `gamestartup ... enda` runs when the current CON runtime starts.
- `onevent EVENT_INIT`, `EVENT_GAME`, `EVENT_KILL` and `EVENT_PICKUP` register
  handlers for map start, each fixed gameplay update, actor kills and collected
  pickups, respectively.
- `action`, `ai` and `move` declaration lines are recognized and ignored.

Executable instructions in startup, event and state bodies include `setvar`,
`addvar`, `setvarvar`, `addvarvar`, `state`, `addhealth`, and `quote`. The
variable conditions `ifvare`, `ifvarn`, `ifvarl`, `ifvarg`, `ifvarvare`,
`ifvarvarn`, `ifvarvarl` and `ifvarvarg` are evaluated by the runtime. Each
condition owns the next statement or brace-delimited block; an optional `else`
attaches to that condition, including nested conditions. Single-command branches
and nested brace blocks are both supported, including multiple commands and
nested braces on a single physical line. The comparison conditions
`ifvare`, `ifvarn`, `ifvarl`, `ifvarg` and the `ifvarvar*` forms operate on
the bounded gamevar table used by generated NeoBuild fixtures. They are not
claimed as native Duke3D v1.5 predicates; likewise, `gamevar` and `onevent`
are NeoBuild extensions in this runtime slice. Actor scripts evaluate native `ifpdistl` and `ifpdistg` against the current
actor-to-player horizontal Euclidean distance, then execute `addphealth` as a
signed player-health delta. Negative values decrease health directly without
using armor absorption; positive values heal up to the current 100-health cap.
Actor bodies are preflighted against the 2,048-step per-invocation budget, the
256-gamevar limit and the nesting limit before any command runs. These distance
checks are a first implementation slice, not a claim of bit-exact original
BUILD `ldist` behavior. Native
predicates such as `ifai`, `ifrnd`, `ifaction`, `ifhitweapon`, `ifcount`
and `ifmove` remain unsupported. Any actor script containing one of those
predicates or another unsupported instruction is skipped entirely, including
its otherwise-supported branches; its existing simplified built-in AI remains
active. This avoids partial script side effects being combined with fallback
behavior. Variable-to-variable operations and comparisons read missing
variables as zero, matching the runtime's zero-initialized gamevar table. A quote operand can be a numeric
`definequote` ID or literal token. Missing state calls and undefined quote IDs
are harmless no-ops/messages using the supplied token.

Stock `globalsound`, stock control declarations and state declarations with
extra modifiers are recognized in the bounded loader. Modified state
declarations still resolve by state name and nested executable `state` calls
remain callable.

Common stock non-predicate CONTROL instructions such as `break`, `fall`,
`action`, `ai`, `spawn`, `shoot`, `killit`, `sizeto`, `addweapon`,
and inventory commands are recognized and skipped. Braces and `else` are
parsed as control-flow structure, but commands inside unsupported predicates
are not executed. Negative actor-strength sentinels are accepted in actor blocks.
Actor bodies that pass the supported-instruction check run before, and replace,
the simplified built-in AI update for that tick. Unsupported actor bodies are
not partially executed, so their simplified built-in AI continues as fallback.
Native `useractor` declarations, full action/AI/move semantics and actor-local
CON state are not implemented. Unknown ordinary instructions are retained as
explicit unsupported nodes so they also prevent partial actor-body execution.
`addphealth` interprets negative values as damage and positive values as
healing.

The module logs how many unsupported command lines it skipped while loading a
CON file. Unknown gameplay instructions do not execute. `DUKE3D.SCRIPT`
continues to work as a separate supplemental NeoBuild event language; it is
not used to parse or emulate CON.

## Bounds and failure behavior

The token-stream parser preserves source line numbers for diagnostics while
consuming statements independently of physical newlines. It has a fixed operand
catalog for the supported command subset and selected stock commands. Unknown
ordinary instructions are skipped conservatively up to the next recognized
keyword or structural brace (or the end of the line when no boundary is found).
This is not a complete keyword/operand grammar for every Atomic CON instruction.

The loader limits expanded source to 4 MiB, include files to 32, include depth
to 8, token count to 131,072, line count to 16,384, token length to 4,096
bytes, definitions to 2,048 and quotes to 512, gamevars to 256, event handlers
to 64, and compiled instructions to 65,536. Execution is bounded to 2,048
instructions per invocation and combined control-flow/state nesting of 8. Include cycles,
unsafe include paths, missing included files, unterminated strings/comments,
malformed recognized declarations, unmatched braces, and unclosed actor/state/event
blocks reject the CON load.

`gamestartup` currently runs once per map runtime because gameplay systems and
the CON runtime are recreated at map start. It is not session-global. The
subset does not implement the original preprocessor, general expressions,
expression-based predicates, variable flags/scopes, actor action/AI/movement,
weapons, projectiles, spawning, sounds, rendering, file/native calls, or the
full instruction/event set. Reading a real `GAME.CON` successfully only means
the supported declarations were parsed; it does not establish original-game
behavior.

## Regression coverage

`Duke3DGameplayTests.cpp` exercises numeric declarations, actor strength
overrides, `gamestartup`, an `EVENT_INIT` condition and state call, player
health/message effects, variable-to-variable assignment/addition and all four
variable-to-variable comparisons, nested brace blocks, single-command branches,
true/false paths and nearest-`else` binding, same-line nested commands and
braces, actor script dispatch by tile, native actor distance predicates,
signed `addphealth`, state calls that retain actor context, unsupported
same-line predicates, actor bodies containing unknown commands, all-or-nothing
actor execution, execution-budget preflight, malformed conditional blocks,
kill/pickup/game events, an unclosed actor block, and an unfinished quoted string. These are generated fixtures, not copied retail
CON data and not original-executable comparisons.

The supplied shareware Duke3D GRP also passed real-module startup in
`duke3d-shareware-smoke`: `GAME.CON`, `DEFS.CON` and `USER.CON` expand into the
bounded runtime, stock duplicate state names use last-definition-wins behavior,
and stock `strength 0` actor declarations are accepted. Unsupported stock
instructions remain explicitly counted and skipped; this is bounded parsing,
not original CON compatibility.
