# The carrot sniper rifle: new gun models (GPM8)

Hand-maintained. **Approved and built 2026-12-23 (C0 to C4).** How it works, and how to add another gun, is in [0014](../architecture/0014-new-models.md). This is the record: what was decided, what was measured and what isn't checked.

An extra gun in every single-player stage: a whole carrot with its leaves on, that shoots as the Springfield does. It proves that models of our own can be added.

## The user's decisions (2026-12-23)

- **New things only.** The disc's models are never exported, edited or replaced. (The first draft had editing too; dropped the same day, since editing game assets gets kludgy.)
- **A whole carrot:** the tip is the muzzle.
- **The model is scripted,** and the file can be swapped for one made by hand.
- **A setting, for any stage, off by default.**
- **The leaves show, and there's no scope on it.** Zooming in still brings up the scope's crosshairs.
- Not asked: it has the Springfield's numbers and sounds, 100 spare rounds at the start of each stage, no pickups, and its kills count as the Springfield's.

## Steps

| Step | What | State |
|---|---|---|
| C0 | The file's format, its reader and tests, `tools/models.py` | done 2026-12-23 |
| C1 | Weapon type 45, looking like the Springfield | done 2026-12-23 |
| C2 | Our model drawn, with a first carrot | done 2026-12-23 |
| C3 | The carrot reshaped, the setting | done 2026-12-23, approved by the user in the app |
| C4 | Docs | done 2026-12-23 |

## The carrot

`tools/carrot_rifle.py` makes `content/models/carrot_rifle.glb`: 18,180 triangles and three small pictures it paints itself. It comes out the same every time.

- **It follows the Springfield where hands touch it.** The left hand holds it from 15 to 31 cm along the barrel, where it's 4 to 5 cm wide. The right hand holds a bunch of the leaves' stems, where the stock was.
- **The crown is as far back as the player can see.** On the first carrot it was where the butt goes, and the leaves were always out of view.
- **The bolt is a stalk** on the joint `Bolt_03`, which stands at (0, 48.4, 4.2) cm in the gun's space, unturned. The disc's animation works it.
- **The muzzle** is on the Springfield's, so its flash is in the right place.
- **For about a quarter of a second** as the player zooms in, the leaves rise in front of the view, until the crosshairs come up.

## What it rests on

- **The Springfield** has two gun textures on the joints `Weapon` (1029 triangles) and `Bolt_03` (280). The hands are the parts with `GI_256`.
- **On all 21 first-person guns and grenades** no triangle of the gun spans two joints. The two sets of ID papers bend.
- **In a gun's joint** the barrel is +y and up is +z, in meters, which is how Blender has it too.
- **Animations are picked by weapon number,** and an unknown one gets the first gun's (`weapon_cb`).
- **The Player script's 8011:** with one round left as it fires, guns 14, 15 and 29 play 8011 instead of 8004, without working the bolt.
- **Scripts only ever take away the ID papers** (`SetWeaponEnable` with type 37, on all 19 stages), so nothing has to take ours.

## Checked (headless, 2026-12-23)

- **Against the real Springfield on 2_1,** with the same key presses: the same shots, clips, reloads and animations, within a few milliseconds. The real one does the same with the setting on or off.
- **It fires** on 1_1, 2_1, 2_2, 2_3, 3_3, 4_1, 5_2 and 6_2. On 2_3 the papers stay first until a gun is drawn.
- **Dying and restarting,** and finishing a stage and playing the next.
- **A level saved with it in hand:** all 61 values come back. With the setting off, the player gets another gun.
- **A model with a wrong joint** isn't handed out, and the log says why.
- **A real Springfield borrowed from the same stage** keeps its own look.
- **Metal's checks** report nothing, with 4x anti-aliasing and ambient occlusion on.
- **Every stage** for 60 s with `--draw-check`, on and off, and all nine test programs.

**The user** tried it in the app with the toggle: "Works well".

## Not checked

- A model saved by Blender itself. The reader was only given files that scripts made.
- Kills showing as the Springfield's on the stats screen.
- What drawing it costs. The disc's guns have 1,000 to 2,100 triangles.
- iPhone, Apple TV and split screen.

## Found on the way

- **On 4_1 the sleeve turns American** while the player holds it. That stage's own guns have the German uniform built into their hands, and the borrowed hands don't.
- **Full Auto Springfield works on it too,** since it acts as one.
- **After `FRONTLINE_LEVEL_LOAD=1` no gun moves or fires** on 1_1, whichever is in hand. It was so before this work. It matters for checkpoints (GP15).
- **For headless scripts:** a dumped picture's number runs one to three seconds behind the game's clock. The `[headless]` line's retrace count ÷ 59.94 is the time. In zsh write `${stage}:easy`, since `$stage:e` means something else.
