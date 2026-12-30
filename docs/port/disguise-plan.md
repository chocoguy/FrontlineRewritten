# The disguise for whole levels (GP17)

Plan approved 2026-12-26: On Track (`4_1`) and Operation Repunzel (`2_3`) can be played through in disguise, as the PS1 games' undercover levels were. The user commits and plays after each step.

| Step | What | State |
|---|---|---|
| S0 | The two scenes that force the disguise to be blown are gone | done 2026-12-26 ("Good start") |
| S1 | Each soldier is fooled or knows: guns in sight, witnessed kills, recovery; the station's alarm | done 2026-12-26 ("Good") |
| S2 | Enlisted men ask for papers and back off | done 2026-12-26 ("Good") |
| S3 | NCOs and officers recognise the player; readable ranks; no unavoidable leaders | done 2026-12-27 |
| S4 | Balance, patrols, docs, ADR | done 2026-12-30, not yet played by the user |

How it works in short, and how to add to it: [0021](../architecture/0021-disguise-director.md).

## The user's decisions

- **Blown only for those who know.** Once they're dead or have lost him, the papers work again on everyone else.
- **NCOs and officers take about 4 s** to recognise him after they question him. Out of their sight, or killing them silently and unseen, and the disguise holds. Shorter on Hard and Unfair.
- **On Track's gate check is done by an enlisted guard,** so the rule has no exceptions.
- **Repunzel's disguise lasts until Gerritt is freed.** The escape stays a fight.
- The Golden Lion (`2_2`) isn't part of it.
- **The station's alarm** shouldn't ring while he's undetected (noticed playing S0).

## The rules (S1 to S3)

| Who | What he does |
|---|---|
| Grunt, guard | Stops, faces the player and asks for papers when he passes close in view. Shown them, he goes back to what he did and doesn't ask again. Not shown them, he asks once more, then attacks |
| NCO, officer | Questions him, studies him for about 4 s, then "Imposter!". Papers don't help |
| Worker, cook | Ignores him |
| Anyone | Knows at once if he sees a gun in the player's hands, or a kill |

One soldier asks at a time, not all of them ask, and one made suspicious by a noise or a body asks again.

## S0: the forced scenes (2026-12-26)

- **On Track:** the officer whose uniform was stolen (record 195, `Officer_BoxerShorts`) is gone. The trigger at the station's doors made him; he ran out ("That man stole my pants!"), blew the disguise for the whole level with message 30, and brought four alert men (group 5). They don't come now; S1 brings them back as reinforcements.
- **The men who check papers** there (records 236, 247, and 260, the same man seen from the window) wear a guard's coat and helmet, and are guards by hand. The hint about the officer at the doors (`0x289`) says "guard".
- **Repunzel:** the trigger that set the desk worker off (171) is gone. That wasn't enough: he also accuses the player ("You're not Friedrich!") as soon as he sees him.
- **So a soldier the disguise fools doesn't find the player** (`disguise::Fools`, in `DoTargetSearch`). The soldiers' own scripts ask whether he's disguised only after finding him, and the desk workers and the men who carry crates never ask.
- **The station's doors could stay shut.** The two men who open them do nothing but stand there for about their first 15 s, and papers accepted sooner were lost on them. On the disc that didn't show, since the disguise was blown there anyway. Now "accepted" (message 420) is said again every half second until somebody hears it, for half a minute at most (`disguise::NobodyHeard`, from `BSSendMessage`).

## S1: fooled, or knows (2026-12-26)

Each enemy is fooled or knows, on his own (`nai::State::knows`). The director is `game/ai/enhanced/Disguise.cpp`, and its numbers and lists are `content/levels/disguise.json`, which says what each is.

**A man knows once**
- his search finds the player with a gun out (`DoTargetSearch`; how far and how wide he sees is the disc's),
- he's hit, or sees the player hit someone,
- a shot is fired within 3 m of him, silenced or not,
- a squadmate who sees the player calls him out (GP9's callouts, by difficulty),
- his papers check runs out (message 421),
- or he goes for the player by any other way of the scripts'.

He stays that way. Everyone else is fooled while the player holds the papers, or nothing.

**Blown** is while someone who knows has the player, or lost him less than 20 s ago (`forget`). The screen says "Your Disguise Has Been Blown", and "Your Disguise Works Again" once they're dead or have lost him *and* the papers are out. NCOs and officers are fooled like everyone until S3.

- **"Blown" from a script** (messages 29 and 30) stays with its sender. The player keeps his papers.
- **Sleepers:** cooks, desk workers, the man leaning on the table, the one in the bunk and the man at the microphone attack when a trigger says the player is near (73; cooks also when he leaves, 72). While fooled they don't get those messages; once one knows, he does. So the microphone's ambush in Repunzel doesn't happen to a guest with his papers in order.
- **On Track's four men** (group 5) come when he's blown in the square, called every 2 s, since their spawners are shut while he's close to one.
- **The alarm** in the station's control room was the two control panels' own sound (57), which rang from the moment the room was made. Now they ring only while he's blown.
- **Footsteps** are silent in disguise, as on the disc, but not while blown.
- **Repunzel ends it** at message 9 ("Gerritt Found"): the disc's own "blown" runs then, and takes the papers.

**Checked** (`tools/disguise_survey.py`, twelve scenarios): papers in hand to every trigger that makes or wakes someone, in both stages, and nobody knows; a gun out at the doors, in the kitchen and at the controls; recovery, and men met afterwards who are fooled; the alarm both ways, from recordings as well.

**Not checked:** either stage played through.

**Known**
- A man with his head down (at his desk) doesn't see a gun beside him until it's fired.
- A man who knows and has lost the player goes on looking for him, and recognises him papers or not.

## S2: enlisted men ask (2026-12-26)

A calm grunt or guard who sees the player pass within 4.5 m stops, turns to him and asks. The numbers and lines are `questions` in `disguise.json`; the code is `game/ai/enhanced/Questions.cpp`.

1. **Asks:** a hand up, "I'll need your identification, sir." (No message on the screen: the user had it taken out.)
2. **Waits 8 s.** Shown them (fire with the papers in hand, message 407), he looks them over, says "Thank you. You may proceed." and goes on. He doesn't ask again.
3. **Insists,** if he isn't shown any, or as soon as the player is 8 m away, and waits 6 s more.
4. **Knows,** if he still sees the player then ("Imposter!"). If he doesn't, he goes on, and asks again when they next meet.

- **One man at a time,** with 15 s between two. 60% of the grunts and 90% of the guards ask at all.
- **Papers held up to a man before he asks** will do.
- **A gun out** while he asks, and he knows.
- **On his guard** (a noise, a body), a man asks for certain, even if he had cleared the player.
- **A man on patrol whom the player blocks** asks him. On the disc that blew the disguise.
- Workers and cooks don't ask. NCOs and officers don't until S3.

**How he's stopped** (`game/ai/enhanced/Gestures.cpp`): his script isn't told. His walk is paused, what his script wants him to play is remembered, and letting go plays that, so to the script one animation took a little longer. If his script moves on by itself (he's hit, or hears something), it has him back at once. A long gun goes over to his back meanwhile and returns; a pistol is put away. A man who stood turns back to where he looked.

**The gestures** are the disc's own paper check's (animations 6291 to 6324). Repunzel's file lacks them, so it borrows those 34 from On Track's (`gestures` in `disguise.json`, `game/anim/AnimBorrow.cpp`): 785 frames, 152 KB. They have no transitions and all soldiers share a skeleton, so nothing else was needed. Their own voice cues are left out, since the director says the lines. 6311 to 6317, hands on his hips and looking the player up and down, are there for S3.

**His view for this** is 75 degrees to either side. The soldiers' own search looks only 30 to 45, so men didn't notice someone walking right past them.

**Checked:** `tools/disguise_survey.py`, now twenty-one scenarios (27 by S4), on easy, medium and hard. A one-off run met every calm enlisted man of both stages head-on: all who could see the player asked, looked and went on, and the rest had a wall between, had been shown the papers already, or had walked elsewhere. A quick save taken while he waits comes back byte for byte.

**Not checked:** either stage played through; how often being asked feels right.

## S3: NCOs and officers recognise him (2026-12-27)

A calm NCO or officer who sees the player within 6 m stops, turns to him and makes a remark ("You look pale, sir. Are you feeling well?", "You don't look familiar."). Then he puts his hands on his hips and looks him over. Once he has had him in sight for long enough, he shouts and knows him. Papers don't help.

How long he takes depends on the difficulty (S4's table).

- **Saved by** a second out of his sight, or more than 15 m away. He goes on, and starts over if they meet again after 5 s. Killing him unseen works too.
- **Leaders go first:** the rest between two questions doesn't hold them up. One man at a time still.
- **Those who can't:** men in a scene of their own (the drunk officers, the seated, those at desks) don't look out for the player.
- The numbers and lines are `leaders` in `disguise.json`; the code is in `Questions.cpp`.

**Headgear shows the rank** (`readable` in `ranks.json`, for these two stages): grunts and guards wear helmets, NCOs side caps, officers peaked caps. The disc's men in their own scenes keep what they wear, but the front door's guards and a card player got helmets. A bartender, the man in the bunk and the drunk officers still wear side caps.

**No leader who can't be got round.** `tools/disguise_survey.py leaders` has the game list the path nodes each leader overlooks, then checks whether the stage's paths fall apart without them: for each who stands, and for all of them together. Seven did (210, 216, 218, 225 and 249 on `4_1`, 125 and 127 on `2_3`). They are enlisted now, and in their place are mostly men who walk, who can be waited for (the overlays' `ranks`). It goes by path nodes, not by the player's every step.

**Fixed on the way:** "Your Disguise Works Again" came up when the player died.

**Not checked:** either stage played through; how hard the leaders are to avoid.

## S4: balance and patrols (2026-12-30)

Any number in `disguise.json` can be a list of four, one for each difficulty.

| | Easy | Medium | Hard | Unfair |
|---|---|---|---|---|
| Grunts who ask | 50% | 60% | 75% | 90% |
| Guards who ask | 80% | 90% | all | all |
| Asks from | 4 m | 4.5 m | 5 m | 5.5 m |
| Time to show the papers | 10 s | 8 s | 6 s | 5 s |
| Once more | 8 s | 6 s | 4 s | 3 s |
| Rest between two men | 20 s | 15 s | 12 s | 8 s |
| A leader notices from | 5 m | 6 m | 6 m | 6 m |
| A leader studies him | 6 s | 4 s | 3 s | 2 s |
| He starts over after | 8 s | 5 s | 4 s | 3 s |
| They've lost him after | 15 s | 20 s | 25 s | 30 s |

**Patrols where it was dull.** Along each stage's way, two stretches of about 70 m had nobody who could ask or recognise the player: On Track from the station's doors to the controls, and Repunzel from the kitchen to the dining hall. Each got two men who walk up and down (`patrols`): an NCO who paces across the hall, to be passed behind his back, and a grunt further on who asks. They are clones in the overlays with paths and spawn groups of their own.

**An added man with a rank set by hand no longer changes the others' ranks** (`tools/ranks.py` and the game): four new men had made NCOs of others.

**Checked:** all 27 situations on every difficulty, and that both stages can be passed on Unfair too.

**Not checked:** either stage played through.

## How the disc does it

- **Player script, words 4 and 5:** he has a disguise, and it isn't blown. `IsPlayerDisguised` also wants the papers, or nothing, in his hands.
- **Messages:** 406 puts the disguise on (On Track's uniform), 407 is the papers held up (fire with them in hand), 420 "in order", 421 "not in order", 29 and 30 "blown" (the player loses his papers), 73 wakes scene characters.
- **Soldier script, word 12:** 1 while the disguise fools him; message 29 clears it.
- **A walking soldier the player blocks** five times blows the disguise too (animation thread, state 714).
- **Attack on a trigger** (message 73), whatever he holds: cooks, `DeskWorker`, `LeaningTableNazi`, `Soldier_BunkBed`, the man at the microphone.
- **Paper check** (`AskForPapers`, only on `4_1`): he asks when the player steps into his circle and waits 8 s. Animations 6291 to 6325; `2_3` has only 6325 (S2 borrows the rest).
- **At the window,** `4_1` makes a second pair of doors and guards for Sturmgeist's arrival, and takes them away on the hotel's stairs (trigger 688).

## Checking

- `python3 tools/disguise_survey.py` plays the rules headless, a minute and a half; `--list` says what each scenario does, `check` only looks at `disguise.json`, and `--pictures` keeps a picture each second.
- `FRONTLINE_DISGUISE=off` plays the disc's rules (with the overlays' edits), and `FRONTLINE_DISGUISE_TRACE=1` says what happens (`=2` also lists every man every 2 s: rank, script states, place, facing).
- `FRONTLINE_DISGUISE_ASK=all` makes every enlisted man ask, `=none` nobody, `=leaders` only NCOs and officers.
- `FRONTLINE_DISGUISE_POSE=<s>:<record>:<state>/<state>...` holds a soldier, puts the player before him and plays those animations, to look at gestures.
- On Track runs at twice the speed at most: its opening scene waits for what's said in it, in real time.
- **On Track's gate, headless:** place the player along the whole way, or its triggers don't run: window, uniform, papers, stairs, street, doors.
  ```sh
  FRONTLINE_WARP=4_1:medium FRONTLINE_RETRACE_RATE=120 FRONTLINE_PLACE="26:36.5,46.8,-5.0,0;29:39.5,54.5,-5.0,0;32:37.7,55.5,-5.0,0;36:43.2,47.9,-4.6,0;40:52.8,38.7,-8.4,1.57;42:38.2,49.7,-8.6,1.57;45:17.5,27.7,-8.0,3.14" FRONTLINE_INPUT="35:@NEXT_WEAPON,49:@FIRE,68:SUP+6" FRONTLINE_INPUT_CLOCK=level build/release/apps/headless/frontline_headless orig/GMFE69/disc 46
  ```
