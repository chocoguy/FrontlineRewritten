# Uniform stickers: unit patches, chevrons and German ranks (FRM4)

Hand-maintained. **Approved and built 2026-12-23 (S0 to S5).** How it works, in short, is [0013](../architecture/0013-stickers.md). Patches and insignia are small pictures laid on a soldier's body, chosen soldier by soldier, instead of being painted into a uniform's texture that others share.

## The user's decisions (2026-12-23)

- Chevrons only on Cpl. Barnes (2_1, record 312: two) and one sergeant per squad in Seaside Stowaway (1_1, records 64, 106, 78, 230, 259, 268, 88: three). The lone gunner (408) gets none.
- German NCOs and officers get shoulder and sleeve insignia. Collars stay as painted.
- The pictures are in the repo and the app.

## Steps

The user commits after each, and looks at S2, S3 and S4 before the next.

| Step | What | State |
|---|---|---|
| S0 | The pictures: `content/stickers/src/*.svg`, rendered by `tools/stickers/render.swift` | done 2026-12-23 |
| S1 | The system: file, projection, drawing, tests, test switches | done 2026-12-23 |
| S2 | Unit patches: 101st, 82nd, 2nd Rangers | done 2026-12-23; approved |
| S3 | Chevrons: an `"insignia"` block in the stage overlays, kept by the editor | done 2026-12-23; approved |
| S4 | German ranks: straps, boards, sleeve badges | done 2026-12-23; approved, without boards on the ringed navy jackets |
| S5 | Editor picker, `tools/stickers.py`, an ADR, the other docs | done 2026-12-23 |

## How it works

- **Who wears what:** `content/levels/stickers.json`; its format is in `platform/src/stickers_file.h`. Rules go by uniform, body, the stage the look comes from, and rank.
- **By hand:** a stage overlay's `"insignia"` block (format in `platform/src/overlay.h`) gives named soldiers more sets, on top of the rules. The editor keeps it when it saves; it can't change it until S5.
- **The mesh:** the game stands the body at rest (`DMClusterRestPose`) and the renderer keeps the triangles that face the picture and lie under it (`ProjectSticker` in `platform/src/render/geometry.cpp`), with new texture coordinates. Their corners are the body's own to the last bit, so they land on the same depths and don't flicker. Made once per body and sticker each level.
- **Drawing:** after every part of the characters, with the same bones, lights, fog and fade (`CDMRenderBin::Link`).
- **What's painted underneath:** the airborne bodies have a panel with the disc's patch on it, and the disc's and the upscaled ones differ in shape. A place can name such a panel, which is then drawn as plain cloth from a clean box of its own texture. So it doesn't matter which textures are installed.
- **The 82nd's right sleeve:** the disc's flag reaches nearly to the elbow. A sharp 48-star flag goes higher on the arm instead, for everyone in the 82nd's uniform, so chevrons fit below it.
- **Medics** (BT23B) wear the patch higher, above the armband.

## German ranks (S4)

NCOs dress as a Feldwebel (braid and one pip), officers as a Leutnant (a plain board). Rules with the group `rank` in `stickers.json`; the tunic decides, not the hat. Of the 326 NCOs and officers that `tools/ranks.py survey` gives, 299 wear something:

| Set | Who | How many |
|---|---|---|
| `nco-white`, `officer-white` | army and SS tunics, officer tunics, SS greatcoats, black wraps | 155, 67 |
| `nco-red` | BT01e from 4_2 and 4_3, which the disc paints with red edges | 12 |
| `nco-yellow`, `officer-yellow` | Luftwaffe: BT01g (5_1's is SS), BT02c | 11, 12 |
| `nco-navy`, `officer-navy` | the navy's coats: BT09, BT11, and BT10 in 1_2 | 18, 3 |
| `nco-smock` | SS camouflage smocks: BT03, BT04 | 4 |
| `nco-navy-sleeve` | the navy's jacket and sailor suit: BT01f, BT14 | 17 |
| none | BT16 (three wings are painted on it), and officers in 1_3's and 1_4's BT10 (gold rings are painted on the sleeves), BT18, BT28, BT30 and BT60 | 6, 21 |

- **Suspenders:** on BT01, BT01e and most of BT01g they're painted across the strap. Sets ending in `-suspenders` use a shorter picture (`-tucked`) with a slanted end that stops there, at the `tucked-*` places. BM37's left strap runs on to the collar, so it has the whole one (`-BM37`).
- **Same name, other tunic:** BT01g has suspenders in 5_1, 5_3 and 5_4 but not in 5_2. BT01c from 4_2 and 5_2 is 3_3's BT01e. BT02 has painted straps in 2_1, 2_3, 3_2, 3_3 only.
- **The disc's own straps** have their round end and button at the arm on BM01, 02, 03 and 37. Ours cover them, with the button at the collar as it was worn.
- **Colors:** the straps' silver and white are drawn a dull grey. The game's light brightens uniforms, and true silver came out glaring white.
- **BT10 is two uniforms:** a leather coat in 1_2, and in 1_3 and 1_4 a blue jacket with gold rank rings painted on the sleeves. The jacket's 12 officers had boards at first; the user had them taken off.
- **Places** are in the joint `Top`, which stands upright between the feet of every body, so `at` reads as meters across, forward and up. `stretch` fits the picture to a body's painted strap; `mirror` turns the slanted end round for the right shoulder.

## Editor and tool (S5)

- **Inspector, "insignia"** under a soldier: what the rules give him, and a list of all sets to add by hand. It goes in the stage's `"insignia"` block, and shows after Apply. A set by hand comes on top of the rules'; to change a German's rank insignia, change his rank.
- **`tools/stickers.py`:** `check`, `survey` and `compare` (docs/development.md). `check` found that the Rangers' patch ran past the back of the sleeve on BM36 (nine soldiers) and a little on BM35; both have their own spot now.

## Checked (S5, 2026-12-23)

- **Speed** (`render_bench.py`, 6_1 and 2_2, twice each with and without): 60 fps throughout, and the GPU's 2.5 to 6.2 ms differ less between with and without than between two runs of the same.
- **Every stage** for 60 s with `--draw-check`; 97 soldiers in the traces, no difference from the tool.
- **Lifetimes:** a level saved and loaded in 3_2, 3_2 then 5_3 in one run, dying and restarting in 2_2, and the debug build with Metal checking on 5_3.
- **Not checked:** multiplayer, clicking in the picker itself (its list was opened and drawn), iPhone and Apple TV.

## Found on the way

- The airborne body (BM22) has faint nested stripes at the front of the left shoulder that look like chevrons. Nothing is painted there: the model folds its texture back on itself, with the disc's textures too. Left alone.
- 1_1's jeep crew is killed in the opening ambush, so its sergeant (78) is only seen on the ride in.

## Switches

| Switch | What it does |
|---|---|
| `FRONTLINE_STICKERS=0` | none; the picture is then the same as before, to the pixel |
| `FRONTLINE_STICKER_TRACE=1` | what each placed soldier wears; `tools/stickers.py compare` reads it |
| `FRONTLINE_EDITOR_INSIGNIA_GIVE=<set>` | with `FRONTLINE_EDITOR_SELECT` and a scratch `FRONTLINE_OVERLAYS`: gives the selected soldier a set and saves, as the picker would |
| `FRONTLINE_STICKER_LOOK=<record>[,<degrees>[,<meters>[,<above>]]]` | draws from beside that soldier's shoulder: his left (0), front (90) or right (180), and that many degrees above it |

To see another stage's soldier without playing to him, give 6_2's start soldiers (records 31 to 33) his look in a scratch overlay (`FRONTLINE_OVERLAYS`) that imports it.
