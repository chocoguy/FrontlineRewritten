# Enemy ranks (extends GP9)

Hand-maintained. **Built 2026-12-20 (milestones K0–K4); not yet played through in the app.** This is the design as built. Each milestone's history, with what was measured, is in [phase2-status.md](phase2-status.md) under "Enemy ranks and speech". The squad brain it builds on is in [squad-ai-plan.md](squad-ai-plan.md), and the speech system that uses the ranks in [speech-plan.md](speech-plan.md).

On the disc an enemy is a look, up to three guns and a behaviour script. Officer caps sit on riflemen, and nobody leads. Now every enemy soldier has one of five ranks, with a look and guns to match, and the squad brain follows its leaders. Ranks are always on in single player; multiplayer is unchanged.

## The ranks

The rules are in `content/levels/ranks.json`.

| Rank | Who | Guns | Grenade | Squad behaviour |
|---|---|---|---|---|
| Contractor | hostile workers and civilians | handgun (P38) | no | no moves, flanks or charges; aim error x1.6, reactions x1.5 slower |
| Grunt | lower enlisted (Roamers) | the disc's long gun, else one drawn by weight | yes | takes every job |
| Guard | grunts who hold a spot, MG gunners, snipers | the disc's | yes | no moves, flanks or charges; cover only within 6 m of his post |
| NCO | team leaders | MP40 only | yes | picked first to rush and to throw a flush grenade |
| Officer | squad leaders | handgun (P38) | no | no flanks or charges; bounds last; takes cover behind the squad's middle |

Exceptions:
- Service crews in overalls under a service cap (Luftwaffe ground crew, Kriegsmarine mechanics) are grunts or guards, never leaders. They keep exactly the disc's guns, with no grenade added.
- Story and scene characters (`assign.keepScripts`, and dress "special" or "offduty") get a rank but keep their look and guns.
- 2_2 and 6_1 have no pistol animations, so ranks hand out no pistols there.

`tools/ranks.py survey` on 2026-12-21, 1,358 enemies on 19 stages: 155 contractors, 352 grunts, 525 guards, 223 NCOs and 103 officers. 94 of them keep their look and guns as scene characters. 314 looks and 922 gun sets change.

## The user's decisions (2026-12-19/20)

- Five ranks; the specialists fold into them.
- Grenades by rank. GP13's grenade spam stays parked.
- Losing a leader costs coordination only: nobody retreats or flees because of it.
- Contractors keep the clothes the disc gave them (2026-12-30). Until then 30% of those in bare-headed work clothes wore civilian clothes instead (23 men), and two had lost their officer's caps: 25 on 1_2, 1_3, 1_4, 2_3, 3_1 and 5_1.
- Service crews in overalls are lower enlisted with their original armament.

## Handing out ranks

At level start, in this order (`tools/ranks.py --help` has the full rules):

1. Worker and civilian dress: contractor.
2. The rest are grouped by the designers' group ids, and groups within 40 m of a large one form an area. An area of 6 or more gets one officer.
3. An area with 3 or more other fighters gets about one NCO per 4.5 of them, spread over its groups.
4. Other Roamers are grunts; everyone else is a guard.

- **Looks:** every worker's and civilian's look fits a contractor. A soldier keeps the disc's look if it fits his rank and the stage's branches. Otherwise he gets one from the stage, or one of the whole soldier records the stage borrows from at most 2 others (the `"borrow"` block, 9 stages).
- **At the front** (`"helmets"`: D-Day's two stages, 2026-12-26) every look handed out has a helmet, and NCOs and officers who wear one keep it.
- **Played in disguise** (`"readable"`: `2_3` and `4_1`, 2026-12-27) headgear shows the rank: helmets for grunts and guards, side caps for NCOs, peaked caps for officers.
- **Repeatable:** every choice is seeded by stage, soldier and purpose, so restarts give the same soldiers. The tool and the game make the same choices.
- **By hand:** a stage overlay's `"ranks"` block sets a soldier's rank or the stage's branches.

## Leaders

- Each fireteam and squad is led by its most senior member: officer, NCO, then an acting leader (grunt, guard, contractor). A more senior soldier who joins takes over.
- **A leader killed** leaves the squad and his team without orders for a while: 12 s on Easy, 8 on Medium, 5 on Hard, 3 on Unfair (`regroup` in `kProfiles`). Then the next most senior is promoted. Meanwhile everyone fights on through his own script.
- **Orders need a leader:** bounds, flanks, assaults, flushes, fall backs and searches. Moves already under way finish.
- **Tempo:**

| Led by | Gives orders | Limits |
|---|---|---|
| Officer | every think | may flank and bound at once |
| NCO | 4 thinks in 5 | one maneuver at a time |
| Acting leader | 2 thinks in 3 | no flanks |

## Editor (developer builds)

- **Inspector**, under a soldier: the **rank** picker, "by the rules" or a rank set by hand. It applies on Apply (a stage restart).
- **Squad panel:** leader, rank and leads columns; the 3D labels add the rank's letter (C, G, U for guard, N, O), * for a team leader and ** for a squad's.

## After a change

1. Edit `ranks.json`, or a rank in the editor.
2. `tools/ranks.py borrow --write` if looks, rules or overlays changed.
3. `tools/ranks.py check`, then `tools/ranks.py survey <stage>` to see the result.

To check the game against the tool, run it with `FRONTLINE_RANK_TRACE=1` and give the log to `tools/ranks.py compare`.

## Switches

| Switch | What it does |
|---|---|
| `FRONTLINE_RANKS=0` | ranks off; `looks` or `guns` writes only that part |
| `FRONTLINE_RANK_TRACE=1` | each soldier's choice, and what he spawned with |
| `FRONTLINE_AI_TRACE=1` | leaders, losses and promotions, with the rest of the AI trace |
| `FRONTLINE_AI_TUNE=regroup=<s>` | the leaderless time |
| `FRONTLINE_SQUAD_KILL_LEADER=<s>[,...]` | shoots the leader of the led squad nearest the player at those seconds |
| `FRONTLINE_AI_PRESSED_TEST=<s>[,...]` | the player counts as reloading for 3 s from each second, and at no other time (sets off assaults) |
| `FRONTLINE_EDITOR_SQUAD=1` | opens the Squad window |

## Where it lives

| File | Part |
|---|---|
| `content/levels/ranks.json`, `tools/ranks.py` | the rules, and the tool that surveys and checks them |
| `sdk/frontline/ranks.h`, `platform/src/ranks.mm`, `platform/src/overlay.mm` | the rules and hand-set ranks, read for the game |
| `game/ai/enhanced/Ranks.cpp` | hands out ranks, writes looks and guns; `NativeRecordIs` matches overlay entries to soldiers |
| `game/ai/enhanced/Squad.cpp` | leaders, tempo, who may take which job |
| `game/ai/enhanced/Cover.cpp`, `State.cpp` | guards' posts and officers' cover; aim and reactions |

## Lessons

- A look on another skeleton (`BM37_20L` is on `Human.skl`) lacks the soldiers' animations. Only `Soldier.skl` looks are handed out.
- A pistol on a stage without pistol animations crashed it. `guns.animationChecks` guards that, and `CallStateCallback` now skips and logs a missing state.
- Headless, the player reads as reloading from about 1 s and never stops, so no assault starts without `FRONTLINE_AI_PRESSED_TEST`.

## Open

- Nothing has been judged in the app yet: looks in a real fight, how the ranks feel, the rank picker.
- NCOs have been seen rushing first headless, but not throwing a flush grenade.
