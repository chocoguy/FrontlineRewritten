# GP9: Squad AI (Rewritten)

Hand-maintained. **Done 2026-12-14 (approved 2026-12-13; milestones Q0–Q5, the user's check, and these docs).** This is the final design as built. The history of each milestone, with what was measured, is in [phase2-status.md](phase2-status.md) under "Squad AI".

In Rewritten, enemy soldiers fight as squads. A native squad brain groups them into fireteams and squads and keeps what each squad knows about the player. It gives orders that the soldier scripts carry out with their own cover, charge, noise, grenade and voice states:
- squadmates move cover to cover while others keep firing;
- they flank round the player's side by routes he can't see;
- they keep firing at the spot where he ducked;
- they rush him when he reloads or is badly hurt;
- they grenade him out of hiding;
- they fall back after heavy losses;
- they fan out to search when they lose him;
- they call out what they're doing.

The brain runs on a world model a GameCube couldn't afford: which path nodes can see each other (built on worker threads, cached on disk), a live map of what the player can see, and routes priced by how exposed they are.

## The user's decisions (2026-12-13)

- **Squad brain over scripts:** native code gives orders, and the scripts carry them out through their own states. The Roamer's logic thread is not replaced.
- **Every difficulty, scaled:** Easy is slower and looser; Hard and Unfair coordinate tightly.
- **Voice barks:** orders use the existing voice categories (combat shout, moving to cover, grenade), rate-limited. No new audio.
- **Kept as first set:** after Q5 the user approved the build ("Checks out") and asked for these docs without tuning changes.
- Not asked, following GP4, GP12 and GP13: a live "Squad AI" setting, on by default in Rewritten; single player only. Classic and multiplayer are unchanged. With it off, Rewritten's earlier AI applies (the director's flanking roles).

## The numbers

`kProfiles` in `game/native/ai/state.cpp`; tune names in brackets (`FRONTLINE_AI_TUNE=<name>=<value>`).

| | Easy | Medium | Hard | Unfair |
|---|---|---|---|---|
| Squad think (`squadthink`) | 1 s | 0.6 s | 0.35 s | 0.2 s |
| Fireteam size / teams per squad (`teamsize`, `teamspersquad`) | 2 / 2 | 3 / 2 | 4 / 3 | 4 / 3 |
| Route exposure weight (`exposure`) | 1 | 2 | 3 | 3 |
| Bound: hold first / at once / needs a watcher (`boundhold`, `maxbounders`, `boundneedscover`) | 8 s / 1 / no | 6 s / 1 / yes | 4 s / 2 / yes | 3 s / 3 / yes |
| Flankers / from squads of (`squadflankers`, `flankmin`) | 1 / 4 | 1 / 3 | 2 / 3 | 3 / 3 |
| Suppressors (`suppressors`) | 0 | 1 | 2 | 3 |
| Assault / rushers (`assault`, `chargers`) | no / 0 | yes / 1 | yes / 2 | yes / 3 |
| Flush after hidden (`flushafter`) | 10 s | 6 s | 4 s | 2.5 s |
| Search after / spots (`searchafter`, `searchspots`) | 12 s / 1 | 10 s / 2 | 8 s / 8 | 6 s / 8 |
| Between a squad's barks (`barkrest`) | 5 s | 4 s | 3 s | 2.5 s |

- Unfair is Hard with the setup screen's Unfair AI, as for the AI's other columns.
- **Fixed values** (constants at the top of `squad.cpp`):
  - **Teams:** join within 15, leave past 25, a loner merges within 25.
  - **Squads:** join within 40, leave past 55.
  - **Assault:** within 25 of the squad, lasts 6 s, 12 s apart; chargers' attack distance 6.
  - **Fall back:** 10 s.
  - **Search:** given up after 60 s.
  - **Suppression:** 5 s after the last sighting.
  - **Reach:** bound 30, flank 45, fall back 40.
  - **Flush:** one every 12 s, taken back after 4 s.
  - **An unreachable cover:** left alone for 20 s.
  - **Bark:** a state change's bark waits 2 s for a speaker.

## Facts the design rests on

**Nav data** (`tools/nav_survey.py`): A* path nodes per stage run from 102 (1_2) to 7,953 (4_3). Most stages have 1–2.6k nodes in 5–24 pockets, areas joined only by doors and scripted moves. 6_1 (the beach) has none: squads form there but get no move orders.

**The game's line test isn't thread-safe.** `CCDBObject::TestCollision(const CLine3&)` marks each triangle group it visits by negating the group's count in the level's shared collision data. On worker threads, 29,782 of 160,000 tests disagreed with the game thread. The game also streams compartments in and out, so its live collision holds only some of a stage's 5–24.

**SoldierA_Roamer's levers** (`tools/bsdis.py`; the same script in every level, and its subclasses inherit it). Events climb a state's parents (`bsevents.cpp`), and `BSEventFindDeclaredState` tells whether a thread's state, or one of its parents, handles an event.
- **Cover lost** (0x3E) is handled in logic states 37, 55 (AttackFromCoverPoint), 58 (AdvanceToCoverPoint) and 65. The soldier leaves its cover and picks again through `AIChooseCoverPoint`, which `NativeAIChooseCover` answers.
- **Charge** (0x7A) is handled in Attack (39, and children such as 41) and 45. It enters ChargeTarget (59) when instance word 8 ("may charge") is set and logic global 25 ("gave up") is clear. ChargeTarget sets 25 for 15 s when it finds no way to its target. The charge runs at the move point: the target, or where it was last seen (`UpdateMovePointFromTarget`). It stops at 0.9 times word 21.
- **The charge roll** is at `t0:0x30B` (`script_bias.cpp` site 0).
- **A heard noise** (0x34) is handled only in unengaged states: 12, 14, 15, Alert (16, and children such as 17), 30 and 37.
- **The throw check** is `t1:0x3C7`. It throws if Anim global 30 ("ready") is set, word 32 ("grenade slot") is 0 or more, and either Anim global 31 ("told to throw") is set or the roll passes; then `SetupGrenadeShot` must find an arc. Anim states 227, 339, 448 and 513 (and their children) run it on event 0xAA; attack loops run it as they enter.
- **Voice:** event 37 moves the voice thread (2) to the state its data names. Voice state 8 plays a combat shout (category 3), 11 "moving to cover" (4) and 13 "grenade" (5). Each has a gate, a thread-2 global (6, 9 and 10) that a timer re-arms after 8–12, 3–4 and 10 s.
- **Gun fire** comes from the animation's fire marker (0x7D), gated by the script's own flags, not by sight. In practice the scripts don't fire at a hidden player: 94 shots while seen against 1 while hidden on 1_1.

## How it works

### The setting
- **The flag:** `platform/src/settings.cpp` holds `g_squadAI`, on by default, with `FRONTLINE_SQUAD_AI=0|1`. `NativeSquadAI()` is 0 in Classic; the AI keeps it out of multiplayer. In the AI, `nai::SquadOn()` is the enhanced AI plus the setting.
- **The apps:** sent live through `FrontlineSetSquadAI` (bridge) and the `squadAI` key (`SettingsKeys.swift`). The Mac Settings window's Enemies section and the iOS/tvOS setup screen's Game section have a toggle.
- **Off:** `SquadOff` lets every soldier go (charge words put back, orders dropped), and the director's roles take over again.

### The world model
- **The graph** (`game/native/ai/navgraph.cpp`): path nodes and links from the level, pockets (union-find over links), and cover points with their nearest node. Built at the director's first update in a stage.
- **The AI's own collision** (`sightcache.cpp`): every compartment's `.cdb` is read into the game's memory (`DWI_allocalign`, which a reboot reclaims) and set up with `CCDBObject::Init`. No game code touches these copies. `CCDBObject::LineBlocked` (native only) walks the collision tree without visited marks, so any thread can use it. It agreed with the game's test on all 16,000 tests on 1_1 and on 4_3, and runs in 1.3–1.5 µs against the game's 3.5–5.6.
- **The sight cache:** for every node, the nodes within 60 and whether each is in sight at standing (1.5) and crouching (1.0) eye height.
  - **Building:** pthreads (the CPUs less one, at most 16) build it while the game thread waits at safe points (`NativeSpinWait`).
  - **Disk cache:** saved as `nav_<mission>_<stage>_<key>.bin` in `NativeCacheFolder()` (`~/Library/Caches/FrontlineRewritten` on the Mac, the app's Caches on iOS/tvOS). The key hashes the compartments' bytes and the node positions.
  - **Times:** a stage's first visit builds it in 0.06–2.7 s (release, M5; 1_3 is the slowest). Later visits read it in about a second.
  - **Debug builds:** `sightcache.cpp` and `cdbobject.cpp` are compiled with `-O2` in every configuration, so the debug build takes 4.3 s on 1_3 instead of 11.6.
  - **Memory:** on 4_3 it takes about 21 MB of the game's arena, plus the compartment copies.
- **The threat map** (`threat.cpp`, every 0.2 s):
  - **seen:** the player's nearest node's row at standing height, plus live tests (with doors and props) for up to 24 nodes within 10 of him;
  - **watched:** seen, and within about 40° of where he looks;
  - **soon:** the rows of up to 32 nodes within 8 of him along the graph.
- **Priced routes:** each step of an enemy soldier's A* costs `length × exposure × e` more, where `e` is the mean of the step's two nodes: 1 watched, 0.75 seen, 0.35 soon. The search's cost limit grows by the same factor.
  - **Search sizes:** natively the search node pool is 32,768 (originally 4,096), and the search heap has its own 32,768 slots.
  - **Effect:** on 1_1, priced routes were 8.5% longer with 39% less of their length in his sight.

### Squads (`squad.cpp`)
- **Fireteams and squads** are regrouped every squad think within one pocket, using the distances in "The numbers" and the sizes from the profile.
  - **Leader:** a Roamer where the team has one.
  - **Membership** lives in each soldier's `nai::State` (`team`, `squadId`), because the state table moves entries when soldiers are removed.
  - **Who moves:** non-Roamers (Defenders, guards, snipers, MG posts) join as members that fire, share sightings and hold, but get no move orders.
- **What a squad knows:** where the player was last seen by any member and when, who sees him now, members alive, its peak size and its losses.
  - **Sharing:** members fighting him who can't see him get the squad's last sighting in `m_lastSeenPosition`.
  - **Callouts:** members not yet fighting are called out, wherever they stand in the squad.
- **States:**
  - **unaware / alerted:** never seen; alerted once a member fights.
  - **engage:** a sighting within `searchAfter`.
  - **assault:** a member sees him within 2 s of his starting to reload or becoming badly hurt (`PlayerPressed` turning on), or within 5 s of a flush grenade. Needs two members, within 25, and 12 s since the last assault. Kept 6 s.
  - **fall back:** in a fight already under way, after losses of two at least and as many as are left. Each new loss sends it back again; kept 10 s.
  - **search:** no sighting for `searchAfter`; alerted again after 60 s.

### Orders
- **A move is a cover point.** The soldier is told its cover is lost (0x3E); its script picks cover again, and `NativeAIChooseCover` hands it the ordered one (`OrderedCover`) while it's free and still covers from the threat. While ordered, its charge roll is forced to "don't charge" (`SquadChargeVerdict`).
- **It ends** when the soldier arrives (overwatch), or gives up after 8 s plus the walk at 2.5 a second and then avoids that cover for 20 s.
- **Called off:** bounds and flanks when the squad leaves engage. Fall-back moves may finish in engage.
- **Where to go** (`tactics.cpp`): a Dijkstra search from the soldier's node prices every node within reach (walking distance, plus exposure as the priced A* sees it). Every cover point reached is then scored from the squad's last sighting:
  - +8 if he can see it when crouched; +3 if it can't fire at him standing (+6 for a flanker);
  - the route's exposure, and its length a little;
  - crowding by squadmates' spots and orders;
  - **bound:** gains ground by the profile's `advance`, and stays out of 12;
  - **flank:** at least 60° round him from the squad's middle, on the flanker's side, 10–30 from him;
  - **fall back:** at least 5 further from him than now, the further (up to 20 more) the better. A cover that doesn't face him will do (+4) if he can't see a crouching soldier there.
  - **Left out:** covers taken, claimed or of the wrong team; those outside 8–45 of him; those that don't cover from his last spot (`ProvidesCover`), except as above.

### Tactics
- **Bound:**
  - **Who:** a Roamer settled at cover for `boundHold` goes to cover that scores at least 2 better, a little sooner while the player reloads or isn't looking that way.
  - **Limits:** up to `maxBounders` at once, only while a squadmate sees or suppresses him (`boundNeedsCover`), never while a flanker is moving, and never the last one watching.
- **Flank:** the squad's Roamers furthest off the line from the player to the squad (up to `squadFlankers`, once it has `flankMin` members) go to flank cover on their own side by the most hidden route. A flanker rests 15 s before it's picked again.
- **Suppression:**
  - **Who:** when no member sees him, within 5 s of the sighting, up to `suppressors` members fighting him whose node sees his last spot keep firing there. Also while the squad falls back.
  - **Seeing:** `NativeAISuppressing` in `CheckLineOfSightModeObject` tells their scripts they see him. Their aim (aim.cpp) goes to his last spot, wandering 0.9 across and 0.5–1.5 up every 0.3–0.6 s. They learn nothing of where he is, take no attack tokens, and don't count as seeing him.
- **Assault:**
  - **Who:** the closest Roamers fighting him, up to `chargers`, always leaving one member, and only soldiers whose state takes the charge or cover-lost event.
  - **How:** their charge roll always charges and they take no cover (`SquadCharging`). Word 8 is set and word 21 cut to 6, both put back after. Each second they're sent 0x7A where their state handles it, else 0x3E (then Attack's roll charges).
  - **Gave up:** one whose charge sets "gave up" stops rushing.
- **Flush:**
  - **When:** the player hidden for `flushAfter` while the squad engages.
  - **Who:** the nearest Roamer 10–30 from his last spot that is ready and armed. One whose Anim state handles 0xAA is preferred, since it checks at once.
  - **How:** Anim global 31 is set and 0xAA sent. The throw still goes through `SetupGrenadeShot` and GP13's gate (cap, cooldown, range, a clear arc). Not thrown within 4 s, global 31 is cleared.
- **Fall back:** half the Roamers at a time (at least one), the furthest forward first, each once per fall back. Nobody charges while the squad falls back.
- **Search:**
  - **Where** (`SearchSpots`, `tactics.cpp`): a search from his last spot as far as he could have walked (6 + 1.5 a second since the sighting, 10 to 40). It keeps the nodes no member can see from where it stands and away from spots already searched, then spreads them out: each the furthest from his last spot and from those already picked, until they're closer than 6.
  - **Who:** one spot per Roamer, up to `searchSpots`, each to the nearest searcher. One member keeps watching his last spot (a non-Roamer if there is one, else a Roamer who sees it).
  - **How:** a searcher fighting him gets the spot as where he was last seen. One in an unengaged state hears a noise there (0x34). One still attacking runs there by a charge at where he was last seen, with its "gave up" flag cleared, since the spot is a new place to run to.
  - **Done:** a spot within 6, not reached in 8 s plus a second per 2 away, or that its charge can't reach, is marked searched (16 remembered) and another given, at most every 2 s.
- **Voice barks:**
  - **Combat shout:** on first contact, on finding him again and on an assault, from the nearest member who sees him (or the nearest rusher), tried for 2 s.
  - **"Moving to cover":** from a soldier sent on a bound, flank or fall back.
  - **"Grenade":** from a flusher.
  - **Limits:** one per squad every `barkRest`, and only from a soldier whose voice thread takes event 37 and whose gate is open. The scripts' own shouts still play and close the same gates, so a squad bark never doubles one.

### Hooks in the shared source
All are wholly inside `#ifdef FRONTLINE_NATIVE`, and the AI's run only with `NativeAIOn()`:
- **`AIObject.cpp`:** `NativeAIPathBegin` and `NativeAIPathEnd` around `ComputeAStarPath`; the search heap's own 32,768 slots in `GetNextPathNode`; `NativeAISuppressing` at the top of `CheckLineOfSightModeObject` (`native/ai.h`).
- **`SearchNode.cpp`:** `NativeAIStepCost` in `CSearchNode::Setup`; the pool of 32,768.
- **`cdbobject.cpp` / `cdbobject.h`:** `CCDBObject::LineBlocked`.
- **`AIFilter.cpp` / `AIFilter.h`:** `CAIFilterGlobal::CheckVisionLineToWorld`, the vision test against the static world (the probe's reference; game thread only).
- **`hooks.h`:** `NativeSquadAI()`, `NativeCacheFolder()`.
- **`editor.h`:** the Squad panel's view (`NativeEditorSquadView` and its soldier and squad records, `NativeSquadFillEditor`).
- The AI's own files:
  - new: `navgraph.cpp`, `sightcache.cpp`, `threat.cpp`, `tactics.cpp` and `squad.cpp`;
  - changed: `director.cpp` (squads replace roles while on, `TellNoiseAt`), `cover.cpp` (ordered cover, no cover for chargers), `aim.cpp` (suppressors' aim), `script_bias.cpp` (the charge roll's verdict), `state.cpp` and `ai_internal.h` (the profile columns and per-soldier squad state).

## Development tools

- **The level editor's Squad panel** (developer builds):
  - **Panel:** the graph's totals, the sight cache's size and time, and the probe's findings. Below them, tables of squads (state, members, losses, last sighting) and of soldiers (squad, team, job, whether each sees the player, token, Roamer).
  - **Overlay:** nodes and links by pocket, the threat map, cover points, job rings, lines to ordered and search spots, dotted lines from suppressors, squad labels, and each squad's last sighting.
- **`tools/nav_survey.py`:** per stage, nodes, links, pockets, cover points, node pairs within 60, enemies and allies (`--json`; a stage name lists its pockets).
- **`tools/bsdis.py`:** the Roamer's states (`--states`), a stretch of code (`--range`), callers of a function (`--callers`), per-state summaries (`--summary`).
- **Switches:**
  - `FRONTLINE_SQUAD_AI=0|1`: the setting.
  - `FRONTLINE_AI_TRACE=1`: `[ai]` lines for squads forming and changing state, orders, arrivals and give-ups, each position search with why covers were left out, bounds (and why none), suppression, rushes, flushes and whether the grenade left, search plans and spots, barks, and priced routes against the shortest.
  - `FRONTLINE_SQUAD_PROBE=1`: checks `LineBlocked` against the game's test and the AI's world against the live one, times tests, and counts enemy shots at the player while seen, hidden and suppressing.
  - `FRONTLINE_NAV_CACHE=<folder>`: where sight caches go (`0`: no disk cache). `FRONTLINE_NAV_THREADS=<n>`: build threads.
  - `FRONTLINE_AI_TUNE=<name>=<value>,...`: profile values by name (above). `FRONTLINE_AI=easy|medium|hard|unfair|off`: the profile.

## Checking a change

- **GameCube:** after any shared-source change, `ninja` in `FrontlineDecompiled`, then `tools/regress.py` (0 dropped).
- **Native:** `ninja -C build/ninja` and `-C build/release`. After adding or removing a file, or changing per-file options, regenerate the tvOS project (`cmake build/tvos-sim`). The Xcode generator takes no per-configuration options on a single file.
- **A fight:** headless `FRONTLINE_MODE=rewritten FRONTLINE_AI_TRACE=1 FRONTLINE_WARP=2_2:hard`, walking in with `FRONTLINE_INPUT="60:SUP+10,72:SUP+10,84:SUP+10,..."`.
  - **Stages:** 2_2 and 5_1 reach a fight at about 60 s. 1_1's opening fight doesn't always come, and its enemies fight the Allies first.
  - **Hiding:** stepping back out of sight (`92:SDOWN+8`) brings flushes, suppression and searches.
- **Through the menus:** `FRONTLINE_WARP_AT=<s>:<stage>` reboots in place mid-run, as the app's level start does.
- **Every stage:** warp to each with an empty `FRONTLINE_NAV_CACHE` folder and check for the "built in" line and a run that keeps going.
- **Unfair** is a poor profile for checking tactics: it biases the scripts to charge 73–100% of the time, and the headless player dies every 25 s or so.
- **In zsh**, `$st:hard` and `$IN:q4…` are mangled by modifiers (`:h`, `:q`). Write `"${st}:hard"`, and run sets of headless jobs from a bash script.
- **The user tests everything in the app and on devices.** Headless runs only prove what the trace shows.

## Possible follow-ups

- **Seen only headless:**
  - **Fall back:** soldiers took their ordered cover, but on 2_2 none arrived within the fall back. The scripts restart the walk after each interruption (losing sight, throwing).
  - **Rushes:** they reached ChargeTarget, but on 2_2 the charge often found no way to the player (7 of 16 stopped on "gave up").
  - **Bounds:** they're rare where soldiers seldom settle at cover.
- **Not tried on a device:**
  - **Memory:** 4_3's cache takes about 21 MB of the arena, plus the compartment copies.
  - **First visit:** a stage's first visit builds its cache while the screen waits, so expect a longer first load on slower hardware.
- **Not measured:** the brain's per-frame cost (`FRONTLINE_PERF`).
- **Not built:**
  - unit tests in `tests/aitest` (the parts were checked against the game itself on real data instead);
  - routes that avoid a squadmate's line of fire;
  - stuck detection beyond the order's give-up time;
  - squads joining a neighbour after a fall back (they regroup only by distance).
