# Roadmap
✅ == Feature implemented and ready
⚠️ == Feature implemented but still needs some work
⛔️ == Feature implemented but it's functionality was commented out after play-testing

## Planned Features



### Gameplay

- ✅ GP1: Quicksave feature (Mac Exclusive) (Done: F3 saves and F4 loads, kept in memory until the level ends; see docs/port/quicksave-plan.md)
- ✅ GP2: Increased enemy/allied count in scenes (Most notably the D-Day mission) (Done for D-Day, always on in single player: about 70 men, real gunners, landing craft; other stages have as many as before. See docs/port/dday-plan.md)
- GP3: Unlimited bullet holes, Corpses don't disappear like the original (The corpses are done: they stay for the whole stage, and so do their guns; see docs/port/weapon-slots-plan.md. The bullet holes are open)
- ✅ GP4: Aim down real iron sights instead of zoom on crosshairs (Done, always on in single player; see docs/port/iron-sights-plan.md)
- GP6: No transition between 2 part missions
- ✅ GP7: Free flying camera for picture mode (Done, single player on the Mac: photo mode in the pause menu stops the game and saves pictures, and F5 flies a live camera to film the battle, which Patterson can't be hurt in. See docs/architecture/0022-free-camera.md)
- ✅ GP9: Squad AI, Enemies are smarter and manuever properly (Done, always on in single player; see docs/port/squad-ai-plan.md. Extended with enemy ranks and squad leaders: built, not yet played through; see docs/port/squad-ranks-plan.md)
- GP10: Co-Op Campaign
- GP11: LAN PvP Multiplayer and ability to play against bots
- ✅ GP12: Swap to a Regenerating health system instead of health pick ups. (Done, always on in single player; see docs/port/regen-health-plan.md)
- ⛔️ GP13: Enemies grenade spam you like COD World at War, Grenades also have an increased blast radius (Built, then parked in the restructure: the code is kept, switched off in `NativeEnemyGrenades()`; see docs/port/enemy-grenades-plan.md)
- GP14: Allies added to more missions
- ✅ GP15: Checkpoint system (Done: one at each completed objective, and dying returns there; kept in memory until the level ends; see docs/port/quicksave-plan.md)
- GP25: Checkpoints that survive quitting (On disk: every soldier, script and door saved by name; what it takes is listed in docs/port/save-plan.md)
- ✅ GP17: Disguise system underused, should complete entire levels with diguise (Done for On Track and Operation Repunzel, always on in single player: only those who see through you know, enlisted men ask for your papers, NCOs and officers recognise you; harder by difficulty. The Golden Lion isn't included. See docs/architecture/0021-disguise-director.md)
- GP18: "Random" mod, THe whole game but everything is random (Random voice lines, random uniforms, etc..)
- ✅ GP20: Enhanced Enemy speech system, enemies can hold conversations and the unused dialogue is implemented (Built, always on in single player. Second pass 2026-12-30: 147 soldiers on 16 stages have lines of their own, chosen for who and where they are, the cooks have their threats back, and conversations make sense together. Still open: tuning by ear; see docs/port/speech-plan.md)
- GP21: Inaccuracies: Refer to Inaccuracies.md (Started: D-Day's easy ones are done and marked there; what's left needs models, textures or animations of our own. See docs/port/dday-plan.md)
- GP22: In game trainer
- ✅ GP23: Add ability to walk while aiming instead of strafing (Done, always on in single player: half pace while aiming; see "Walking while aiming" in docs/port/iron-sights-plan.md)
- ✅ GP24: Upon player death, play enemy taunt (Done, always on in single player except D-Day; see "Death taunts" in docs/port/speech-plan.md)



### Weapons

- ✅ GPM1: SMG Adjustments: swap the Thompson to a 30 round clip instead of 20, Slower fire rate on the MP40 (Done, always on in single player; see docs/port/rewritten-weapons-plan.md)
- ✅ GPM2: Machine gun Adjustments: Faster fire rate on MG42 Machine gun emplacements, Slower fire rate on the Browning Machine gun emplacement, Slower fire rate on the enemy tank machine guns (Done, always on in single player; see docs/port/rewritten-weapons-plan.md)
- ✅ GPM3: Silenced pistol adjustments: swap to a 10 round clip instead of 7, Rename to "High Standard HDM" (Done, always on in single player; see docs/port/rewritten-weapons-plan.md)
- ✅ GPM4: Shotgun: Swap to 5 round max capacity load instead of 8, Rename to "Winchester 1897", Shotgun hammer is broken, it moves up and down simply by walking around, Increased damage range more functional similar to how shotguns work in a real world scenario (Done, always on in single player; see docs/port/rewritten-weapons-plan.md)
- ✅ GPM5: Different reload animation for weapons when magazine is not empty (Done, always on in single player; see docs/port/rewritten-weapons-plan.md)
- ✅ GPM6: Reloading a weapon when the magazine is not empty will show a N + 1 ammo count, to account for the round in the chamber (Done, always on in single player; see docs/port/rewritten-weapons-plan.md)
- ✅ GPM7: Slam-Firing toggle for the Winchester 1897 Shotgun (Done, a live setting, O toggles it on the Mac; see docs/port/rewritten-weapons-plan.md)
- ✅ GPM8: Add a new weapon: A carrot sniper rifle: This is the proof of concept for adding new models down the line (Done, a setting, off by default, for every single player stage; only new models are added, the disc's are never edited; see docs/port/new-models-plan.md)
- ✅ GPM9: Weapon slots, Player can now hold a max of 2 weapons, Grenades get their own button. Can pick up weapons from enemies, Ammo crates in levels to supplement ammo depletion (tied to ME6) (Done, always on in single player, with a new Kar98k; see docs/port/weapon-slots-plan.md)

### Graphics
 
- ✅ GR1: Ray tracing on supported Apple Silicon chips (Done, a setting, M3 and later: gunfire and explosions cast shadows, and water, glass and metal mirror the level; see docs/port/ray-tracing-plan.md)
- GR2: MetalFX Frame interpolation for 120hz gameplay
- ✅ GR3: HDR Output (Done, a setting, on by default on a screen that shows HDR: gunfire, explosions, fire, the sun and the moon are brighter than white; see docs/port/hdr-plan.md)
- GR4: Shadow Maps
- GR5: Volumetric smoke and fog (its better looking water came with GR10)
- ✅ GR7: A brighter more saturated color palette (Applies outside of the D-Day mission) (Done, always on; see docs/port/color-palette-plan.md)
- ✅ GR8: Fully native text rendering using CoreText (Done with ME0; see docs/port/menu-plan.md)
- ✅ GR9: Realistic Skybox (Done: the GPU draws each stage's clouds, sun or moon and stars as it loads; the Sky setting brings the original back; see docs/port/skybox-plan.md)
- ✅ GR10: Realistic Water (Done: the GPU draws each stage's sea, canals and rivers with moving waves, foam and surf; the Water setting brings the original back; see docs/port/water-plan.md)
- ✅ GR11: Native muzzle Flash effects and explosion effects rather than relying on textures (Done: the GPU draws flashes, explosions, fires, smoke and splashes; the Effects setting brings the original back; see docs/port/effects-plan.md)

### Menu
All of these tasks are tied to the new menu system
The goal was to drop the old gamecube based menu. Decided 2026-12-24: the old 4:3 menu stays, with sharp text, new art and a few new screens; the 3D remake is dropped

- ✅ ME0: CoreText for Native Text rendering (Done: all real text is EB Garamond, sharp at any resolution; see docs/port/menu-plan.md)
- ✅ ME1: New Menu Screens (Done as decided above: Controls with rebinding, Save and Load on paper, a new logo; the other screens are the disc's; see docs/port/menu-plan.md)
- ✅ ME2: New HUD (Done for single player: ammo, icons and the date stamp; the compass is only in 1999 mode, P2; see docs/port/menu-plan.md)
- ✅ ME3: New system for mission briefings (Done: text pages from content/text/briefings.json; see docs/port/menu-plan.md)
- ✅ ME4: New system to display in-game hints and subtitles (Done: a four-line subtitle log at the bottom left; hints keep their place, in the new font; see docs/port/menu-plan.md)
- ME5: In-Game Trainer
- ✅ ME6: Mission loadout selector, Like BO2 you get to pick your weapons before you start the level, unlock more as you progress through the game (Done: two guns before every stage but the three with a story start; finishing a stage unlocks its guns; see docs/port/weapon-slots-plan.md)
- ✅ ME7: Play in Day/Night options for missions (Done: a finished stage can be replayed at the other time of day, all but the two that never see the sky; see docs/architecture/0023-day-and-night.md)



### Engine

- ✅ E1: Game logic out of drawing (Done: enemies you can't see now shoot as straight as the ones you can; see docs/port/draw-split-plan.md)
- ✅ E2: Renderer from GX (Done: GX is gone and one native renderer draws everything; see docs/port/renderer-plan.md)
- ✅ E3: New game save system (Done: autosave, named saves with our own screens, and a level format ready for GP15 and GP1; see docs/port/save-plan.md)
- ✅ E4: Load entire levels (Done: a level's walls, floors and collision are all there from the start; see docs/port/load-levels-plan.md)
- ✅ E5: Native audio and Improved Atmospheric Sound (Done: one native mixer with real 5.1, and sounds that stay put, echo by place and are muffled by walls and distance; see docs/port/native-audio-plan.md)
- E6: asset conversion to modern system


### Misc

- FRM1: New logo ✅
- FRM2: New box art for promo
- FRM3: Hype video for promo
- ✅ FRM4: HD Asset upscaling will be done at the user level, otherwise normal assets apply. (Done: the Mac's launcher upscales the levels' textures from the player's disc, in about 20 seconds on an M5, and the iPhone, iPad and Apple TV apps come with them; the "Fun" pack isn't made; see docs/architecture/0025-hd-textures.md) A "Fun" pack download will be provided that will override some assets with original ones I created.
In addition, leave room if possible for asset overrides, ex: The Unit patches look messed up when upscaled, Adding the Rangers unit patch to soldiers in the D-Day mission, Adding rank patches, etc... I wonder if we can dynamical stich those in with provided SVG files... ✅ (Done: unit patches, chevrons and German rank insignia are drawn from SVGs onto single soldiers; the "Fun" pack isn't. See docs/port/stickers-plan.md)



## Possible Features

- P1: Ragdoll physics
- ✅ P2: 1999 mode, makes the game look and sound like the original PS1 MOH (Done: a switch in the launcher, off by default; low resolution and bending textures, the compass at the top left, health packs instead of regenerating health, crunchy sound; see docs/architecture/0024-1999-mode.md)
- P3: New weapons
- P4: New levels, Unofficial expansion pack
- P5: New sounds effects for weapons
- P6: Generate new voice lines and sound effects



