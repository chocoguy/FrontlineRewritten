# Restructure file map (R4) — for review
900 files: 360 renamed, the rest moved with their names. Made by `tools/restructure/make_map.py` (edit its tables, run it again); the full list is `map.tsv`.
Headers move next to their source. Includes become relative to `game/` or `sdk/` (`#include "game/dmesh.h"` becomes `#include "render/DynamicMesh.h"`; `#include "native/hooks.h"` becomes `#include "frontline/hooks.h"`). Folders under `game/ea`, `game/movie`, `game/dwi`, `game/msl` and `sdk/dolphin` keep their file names, so their includes don't change.

## `game/core/` (39 files)
| New | From |
|---|---|
| `ConfigFile.cpp, ConfigFile.h` | include/game/configfile.h, src/game/configfile.cpp |
| `ConfigSection.h` | include/game/CConfigSection.h |
| `DebugPicker.cpp` | src/game/debug_picker.cpp |
| `DestructorQueue.cpp, DestructorQueue.h` | include/game/destructor_queue.h, src/game/destructor_queue.cpp |
| `EASystemBridge.cpp, EASystemBridge.h` | include/game/real_bridge.h, src/game/real_bridge.cpp |
| `Endian.h` | include/game/endian.h |
| `FileSystem.cpp, FileSystem.h` | include/game/filesys.h, src/game/filesys.cpp |
| `GameConfig.h` | include/game/gameconfig.h |
| `GameLoop.cpp, GameLoop.h` | include/game/mainloop.h, src/game/mainloop.cpp |
| `GameTypes.h` | include/game_types.h |
| `LinkedList.cpp, LinkedList.h` | include/game/LinkedList.h, src/game/LinkedList.cpp |
| `LoadElf.h` | include/game/loadelf.h |
| `Main.cpp, Main.h` | include/game/Moh2.h, src/game/Moh2.cpp |
| `MallocInit.cpp, MallocInit.h` | include/game/MallocInit.h, src/game/MallocInit.cpp |
| `Memory.cpp, Memory.h` | include/game/memory.h, src/game/memory.cpp |
| `OffsetPtr.h` | include/game/offsetptr.h |
| `ProfileBin.h` | include/game/SProfileBin.h |
| `ProfileInit.h` | include/game/CProfileInitClass.h |
| `Profiler.cpp, Profiler.h` | include/game/debug_prof.h, src/game/debug_prof.cpp |
| `Publisher.cpp, Publisher.h` | include/game/publisher.h, src/game/publisher.cpp |
| `ScratchPad.cpp, ScratchPad.h` | include/game/gcscratchpad.h, src/game/gcscratchpad.cpp |
| `ScratchPadStack.h` | include/game/CSPRStack.h |
| `Std.h` | include/game/std.h |
| `System.cpp, System.h` | include/game/system.h, src/game/system.cpp |
| `SystemInit.cpp, SystemInit.h` | include/game/gcSystem.h, src/game/gcSystem.cpp |

## `game/math/` (19 files)
| New | From |
|---|---|
| `Line.cpp, Line.h` | include/game/line.h, src/game/line.cpp |
| `MathFun.cpp, MathFun.h` | include/game/MathFun.h, src/game/MathFun.cpp |
| `Matrix.cpp, Matrix.h` | include/game/matrix.h, src/game/matrix.cpp |
| `MatrixStack.cpp, MatrixStack.h` | include/game/matstack.h, src/game/matstack.cpp |
| `Orient.cpp, Orient.h` | include/game/orient.h, src/game/orient.cpp |
| `Plane.cpp, Plane.h` | include/game/plane.h, src/game/plane.cpp |
| `Quaternion.cpp, Quaternion.h` | include/game/quaternion.h, src/game/quaternion.cpp |
| `Trig.cpp, Trig.h` | include/game/trig.h, src/game/trig.cpp |
| `Vector.cpp, Vector.h` | include/game/vector.h, src/game/vector.cpp |
| `Vector4.h` | include/game/CVector4.h |

## `game/script/` (25 files)
| New | From |
|---|---|
| `BuiltInFunctions.h` | include/game/bsbif.h |
| `BuiltIns.cpp, BuiltIns.h` | include/game/bsbifunc.h, src/game/bsbifunc.cpp |
| `ObjectCreation.cpp, ObjectCreation.h` | include/game/objcreate.h, src/game/objcreate.cpp |
| `ScriptDummyObject.h` | include/game/BSGO_Dummy.h |
| `ScriptEvents.cpp, ScriptEvents.h` | include/game/bsevents.h, src/game/bsevents.cpp |
| `ScriptFile.cpp, ScriptFile.h` | include/game/bsfile.h, src/game/bsfile.cpp |
| `ScriptGameObject.h` | include/game/BSGO_Basic.h |
| `ScriptMachine.cpp, ScriptMachine.h` | include/game/bsmachin.h, src/game/bsmachin.cpp |
| `ScriptMessages.cpp, ScriptMessages.h` | include/game/bsmessage.h, src/game/bsmessage.cpp |
| `ScriptObject.cpp, ScriptObject.h` | include/game/bsobject.h, src/game/bsobject.cpp |
| `ScriptPatches.cpp` | native: script_patches.cpp |
| `ScriptSchedule.cpp, ScriptSchedule.h` | include/game/bsschedule.h, src/game/bsschedule.cpp |
| `ScriptTimer.cpp, ScriptTimer.h` | include/game/bstimer.h, src/game/bstimer.cpp |
| `ScriptTypes.h` | include/game/bstypes.h |
| `ScriptUtil.cpp, ScriptUtil.h` | include/game/bsutil.h, src/game/bsutil.cpp |

## `game/world/` (34 files)
| New | From |
|---|---|
| `Alarm.cpp, Alarm.h` | include/game/alarm.h, src/game/alarm.cpp |
| `AnimatedVolume.cpp, AnimatedVolume.h` | include/game/animated_volume.h, src/game/animated_volume.cpp |
| `AttachableObject.cpp, AttachableObject.h` | include/game/attachobject.h, src/game/attachobject.cpp |
| `Compartment.cpp, Compartment.h` | include/game/compartment.h, src/game/compartment.cpp |
| `Corpses.cpp, Corpses.h` | include/native/corpses.h, native: corpses.cpp |
| `FilenameTable.h` | include/game/CFilenameTable.h |
| `HierObject.cpp, HierObject.h` | include/game/hierobject.h, src/game/hierobject.cpp |
| `LevelFile.cpp, LevelFile.h` | include/game/toilet.h, src/game/toilet.cpp |
| `LocalFrame.h` | include/game/SLocalFrame.h |
| `MemFactory.h` | include/game/dwi_CMemFactory.h |
| `MovingSceneNode.h` | include/game/IMovingSceneNode.h |
| `PropertyData.cpp, PropertyData.h` | include/game/propdat.h, src/game/propdat.cpp |
| `ProximityTrigger.cpp, ProximityTrigger.h` | include/game/proxtrig.h, src/game/proxtrig.cpp |
| `Scene.cpp, Scene.h` | include/game/scene.h, src/game/scene.cpp |
| `SceneNode.h` | include/game/ISceneNode.h |
| `StaticObject.cpp, StaticObject.h` | include/game/static_obj.h, src/game/static_obj.cpp |
| `StaticObjectFactory.cpp, StaticObjectFactory.h` | include/game/staticobjfactory.h, src/game/staticobjfactory.cpp |
| `StaticObjectTemplate.h` | include/game/StaticObjectTemplate.h |
| `WorldObject.cpp, WorldObject.h` | include/game/world_object.h, src/game/world_object.cpp |
| `WorldVolume.cpp, WorldVolume.h` | include/game/world_volume.h, src/game/world_volume.cpp |

## `game/collision/` (29 files)
| New | From |
|---|---|
| `CDBGeometry.cpp, CDBGeometry.h` | include/game/cdbgeom.h, src/game/cdbgeom.cpp |
| `CDBObject.cpp, CDBObject.h` | include/game/cdbobject.h, src/game/cdbobject.cpp |
| `Collision.cpp, Collision.h` | include/game/collision.h, src/game/collision.cpp |
| `CollisionContact.h` | include/game/SClsnContact.h |
| `CollisionDatabase.h` | include/game/cdb.h |
| `CollisionTable.cpp` | src/game/clsn_table.cpp |
| `CollisionVolume.cpp, CollisionVolume.h` | include/game/collisionvolume.h, src/game/collisionvolume.cpp |
| `CSGVolume.cpp, CSGVolume.h` | include/game/csg_volume.h, src/game/csg_volume.cpp |
| `LocationCollision.cpp, LocationCollision.h` | include/game/location_collision.h, src/game/location_collision.cpp |
| `LocationCollisionInfo.h` | include/game/CObjLocationCollisionMap_LocationInfo.h |
| `SurfaceType.cpp, SurfaceType.h` | include/game/surfacetype.h, src/game/surfacetype.cpp |
| `Triangle.h` | include/game/triangle.h |
| `VolBox.cpp, VolBox.h` | include/game/box.h, src/game/box.cpp |
| `VolCapsule.cpp, VolCapsule.h` | include/game/capsule.h, src/game/capsule.cpp |
| `VolFiber.cpp, VolFiber.h` | include/game/fiber.h, src/game/fiber.cpp |
| `VolSphere.cpp, VolSphere.h` | include/game/sphere.h, src/game/sphere.cpp |
| `Volume.h` | include/game/IVolume.h |
| `VolumeQueryTest.cpp` | src/game/volume_query_test.cpp |

## `game/anim/` (43 files)
| New | From |
|---|---|
| `Animated.cpp, Animated.h` | include/game/animated.h, src/game/animated.cpp |
| `AnimCallbacks.cpp, AnimCallbacks.h` | include/game/anim_callback.h, src/game/anim_callback.cpp |
| `AnimChannel.cpp, AnimChannel.h` | include/game/animchan.h, src/game/animchan.cpp |
| `AnimChannelTypes.h` | include/game/AnimChannel_t.h |
| `AnimDatabase.cpp, AnimDatabase.h` | include/game/animdb.h, src/game/animdb.cpp |
| `AnimEmotion.cpp, AnimEmotion.h` | include/game/animemot.h, src/game/animemot.cpp |
| `AnimFileList.h` | include/game/animfile.h |
| `AnimInterface.cpp, AnimInterface.h` | include/game/animintf.h, src/game/animintf.cpp |
| `AnimMorph.cpp, AnimMorph.h` | include/game/animmorph.h, src/game/animmorph.cpp |
| `AnimMotion.cpp, AnimMotion.h` | include/game/animmot.h, src/game/animmot.cpp |
| `AnimMotionWeightFrame.h` | include/game/AnimMotWeightFrame_t.h |
| `AnimObject.cpp, AnimObject.h` | include/game/anim_obj.h, src/game/anim_obj.cpp |
| `AnimObjectCollisionInfo.h` | include/game/CAnimObject_CClsnInfo.h |
| `AnimObjectDef.h` | include/game/CAnimObjDef.h |
| `AnimObjectFactory.cpp, AnimObjectFactory.h` | include/game/AnimObjFactory.h, src/game/AnimObjFactory.cpp |
| `AnimSequence.cpp, AnimSequence.h` | include/game/animseq.h, src/game/animseq.cpp |
| `AnimSetup.cpp, AnimSetup.h` | include/game/anim.h, src/game/anim.cpp |
| `AnimSkinned.cpp, AnimSkinned.h` | include/game/animskinned.h, src/game/animskinned.cpp |
| `AnimState.cpp, AnimState.h` | include/game/animst.h, src/game/animst.cpp |
| `AnimTransition.cpp, AnimTransition.h` | include/game/animtran.h, src/game/animtran.cpp |
| `AnimWeight.cpp, AnimWeight.h` | include/game/animwgt.h, src/game/animwgt.cpp |
| `JawController.cpp, JawController.h` | include/game/jaw_controller.h, src/game/jaw_controller.cpp |
| `Skeleton.cpp, Skeleton.h` | include/game/skeleton.h, src/game/skeleton.cpp |
| `SkeletonBlend.cpp, SkeletonBlend.h` | include/game/skelblend.h, src/game/skelblend.cpp |

## `game/render/` (67 files)
| New | From |
|---|---|
| `BlobShadows.cpp, BlobShadows.h` | include/native/shadows.h, native: render/blob_shadows.cpp |
| `BulletDecal.h` | include/game/BulletDecal.h |
| `Camera.cpp, Camera.h` | include/game/camera.h, src/game/camera.cpp |
| `CharacterShadow.cpp, CharacterShadow.h` | include/game/shadow.h, src/game/shadow.cpp |
| `Color.h` | include/game/color.h |
| `Decal.cpp, Decal.h` | include/game/decal.h, src/game/decal.cpp |
| `DrawContext.cpp, DrawContext.h` | include/game/draw_context.h, src/game/draw_context.cpp |
| `DynamicMesh.cpp, DynamicMesh.h` | include/game/dmesh.h, src/game/dmesh.cpp |
| `DynamicMeshCluster.cpp, DynamicMeshCluster.h` | include/game/dmcluster.h, src/game/dmcluster.cpp |
| `DynamicMeshGeometry.cpp, DynamicMeshGeometry.h` | include/game/dmgeom.h, src/game/dmgeom.cpp |
| `DynamicMeshMorph.cpp, DynamicMeshMorph.h` | include/game/dmmorph.h, src/game/dmmorph.cpp |
| `DynamicMeshRender.cpp, DynamicMeshRender.h` | include/game/dmrender.h, src/game/dmrender.cpp |
| `FadeIn.h` | include/game/CFadeIn.h |
| `FadeOut.h` | include/game/CFadeOut.h |
| `Fader.cpp, Fader.h` | include/game/fader.h, src/game/fader.cpp |
| `FinishPartBin.h` | include/game/CFinishPartBin.h |
| `FlashLights.cpp` | native: render/flash_lights.cpp |
| `Fog.h` | include/game/CFog.h |
| `Font.cpp, Font.h` | include/game/font.h, src/game/font.cpp |
| `GXStore.h` | include/game/gxstore.h |
| `LevelLight.h` | include/game/bpdlight.h |
| `Light.cpp, Light.h` | include/game/light.h, src/game/light.cpp |
| `Lighting.h` | include/native/lighting.h |
| `LightVolumeManager.cpp, LightVolumeManager.h` | include/game/lightvolman.h, src/game/lightvolman.cpp |
| `MakeShapeFile.h` | native: shape_file.h |
| `MeshMaterial.h` | include/game/MSHMaterial.h |
| `MeshNode.h` | include/game/MSHNode.h |
| `MotionBlur.cpp, MotionBlur.h` | include/game/motionblur.h, src/game/motionblur.cpp |
| `ParticleSystem.cpp, ParticleSystem.h` | include/game/particlesystem.h, src/game/particlesystem.cpp |
| `RenderBin.h` | include/game/renderbin.h |
| `RenderList.cpp, RenderList.h` | include/game/renderlist.h, src/game/renderlist.cpp |
| `SceneLights.cpp` | native: render/scene_lights.cpp |
| `Screen.cpp, Screen.h` | include/game/Screen.h, src/game/Screen.cpp |
| `ScreenFlash.h` | include/game/CScreenFlash.h |
| `Shape.h` | include/game/shape.h |
| `SkyBox.cpp, SkyBox.h` | include/game/skybox.h, src/game/skybox.cpp |
| `SkyBoxRenderBin.h` | include/game/CSkyBoxRenderBin.h |
| `SkyBoxVertex.h` | include/game/CSkyBox_SVertex.h |
| `Sprite.cpp, Sprite.h` | include/game/sprite.h, src/game/sprite.cpp |
| `StaticMesh.cpp, StaticMesh.h` | include/game/staticmesh.h, src/game/staticmesh.cpp |
| `Texture.cpp, Texture.h` | include/game/texture.h, src/game/texture.cpp |
| `TexturePack.cpp, TexturePack.h` | include/game/texpack.h, src/game/texpack.cpp |
| `Viewport.cpp, Viewport.h` | include/game/viewport.h, src/game/viewport.cpp |

## `game/ai/` (41 files)
| New | From |
|---|---|
| `AIDoodad.cpp, AIDoodad.h` | include/game/AIDoodad.h, src/game/AIDoodad.cpp |
| `AIFilter.cpp, AIFilter.h` | include/game/AIFilter.h, src/game/AIFilter.cpp |
| `AIObject.cpp, AIObject.h` | include/game/AIObject.h, src/game/AIObject.cpp |
| `AIPlayerDoodad.cpp, AIPlayerDoodad.h` | include/game/AIPlayerDoodad.h, src/game/AIPlayerDoodad.cpp |
| `AIPlayerObject.cpp, AIPlayerObject.h` | include/game/AIPlayerObject.h, src/game/AIPlayerObject.cpp |
| `AISoldierDoodad.cpp, AISoldierDoodad.h` | include/game/AISoldierDoodad.h, src/game/AISoldierDoodad.cpp |
| `AISoldierObject.cpp, AISoldierObject.h` | include/game/AISoldierObject.h, src/game/AISoldierObject.cpp |
| `AISplinePath.cpp, AISplinePath.h` | include/game/AISplinePath.h, src/game/AISplinePath.cpp |
| `AIStatus.cpp, AIStatus.h` | include/game/AIStatus.h, src/game/AIStatus.cpp |
| `AITankDoodad.cpp, AITankDoodad.h` | include/game/AITankDoodad.h, src/game/AITankDoodad.cpp |
| `AITankObject.cpp, AITankObject.h` | include/game/AITankObject.h, src/game/AITankObject.cpp |
| `Buddy.cpp, Buddy.h` | include/game/buddy.h, src/game/buddy.cpp |
| `CoverPoint.cpp, CoverPoint.h` | include/game/CoverPoint.h, src/game/CoverPoint.cpp |
| `HearingVolume.cpp, HearingVolume.h` | include/game/hearingvolume.h, src/game/hearingvolume.cpp |
| `ObstacleAvoidance.cpp, ObstacleAvoidance.h` | include/game/ObstacleAvoidance.h, src/game/ObstacleAvoidance.cpp |
| `PathNode.h` | include/game/PathNode.h |
| `PathNodeList.cpp, PathNodeList.h` | include/game/PathNodeList.h, src/game/PathNodeList.cpp |
| `SearchNode.cpp, SearchNode.h` | include/game/SearchNode.h, src/game/SearchNode.cpp |
| `SearchNodeList.cpp, SearchNodeList.h` | include/game/SearchNodeList.h, src/game/SearchNodeList.cpp |
| `SoldierObject.cpp, SoldierObject.h` | include/game/Soldier_object.h, src/game/Soldier_object.cpp |
| `TankObject.cpp, TankObject.h` | include/game/Tank_object.h, src/game/Tank_object.cpp |

## `game/ai/enhanced/` (15 files)
| New | From |
|---|---|
| `AIInternal.h` | native: ai/ai_internal.h |
| `Aim.cpp` | native: ai/aim.cpp |
| `AIMath.h` | native: ai/ai_math.h |
| `Cover.cpp` | native: ai/cover.cpp |
| `Director.cpp` | native: ai/director.cpp |
| `Drops.cpp` | native: ai/drops.cpp |
| `EnhancedAI.h` | include/native/ai.h |
| `Grenades.cpp` | native: ai/grenades.cpp |
| `NavGraph.cpp` | native: ai/navgraph.cpp |
| `ScriptBias.cpp` | native: ai/script_bias.cpp |
| `SightCache.cpp` | native: ai/sightcache.cpp |
| `Squad.cpp` | native: ai/squad.cpp |
| `State.cpp` | native: ai/state.cpp |
| `Tactics.cpp` | native: ai/tactics.cpp |
| `Threat.cpp` | native: ai/threat.cpp |

## `game/player/` (11 files)
| New | From |
|---|---|
| `AnimatedPlayer.cpp, AnimatedPlayer.h` | include/game/animplayer.h, src/game/animplayer.cpp |
| `DeviceManager.cpp, DeviceManager.h` | include/game/devicemgr.h, src/game/devicemgr.cpp |
| `InputManager.cpp, InputManager.h` | include/game/input.h, src/game/input.cpp |
| `KeyMap.cpp` | src/game/keymap.cpp |
| `PlayerObject.cpp, PlayerObject.h` | include/game/player.h, src/game/player.cpp |
| `RegenHealth.cpp, RegenHealth.h` | include/native/health.h, native: health.cpp |

## `game/weapons/` (28 files)
| New | From |
|---|---|
| `Bullet.cpp, Bullet.h` | include/game/bullet.h, src/game/bullet.cpp |
| `BulletFactory.cpp, BulletFactory.h` | include/game/bulletfactory.h, src/game/bulletfactory.cpp |
| `EnemyGrenades.cpp, EnemyGrenades.h` | include/native/enemy_grenades.h, native: enemy_grenades.cpp |
| `Explosion.cpp, Explosion.h` | include/game/explosion.h, src/game/explosion.cpp |
| `Impact.cpp, Impact.h` | include/game/impact.h, src/game/impact.cpp |
| `IronSights.cpp, IronSights.h` | include/native/ironsights.h, native: ironsights.cpp |
| `PlayerWeaponObject.cpp, PlayerWeaponObject.h` | include/game/player_weapon_object.h, src/game/player_weapon_object.cpp |
| `ProjectileBullet.cpp, ProjectileBullet.h` | include/game/projectilebullet.h, src/game/projectilebullet.cpp |
| `RewrittenWeapons.cpp, RewrittenWeapons.h` | include/native/weapons.h, native: weapons.cpp |
| `SightMath.h` | native: sight_math.h |
| `ThrownBullet.cpp, ThrownBullet.h` | include/game/thrownbullet.h, src/game/thrownbullet.cpp |
| `ThrownObject.cpp, ThrownObject.h` | include/game/thrown_obj.h, src/game/thrown_obj.cpp |
| `Tracer.h` | include/game/STracer.h |
| `Weapon.cpp, Weapon.h` | include/game/weapon.h, src/game/weapon.cpp |
| `WeaponFactory.cpp, WeaponFactory.h` | include/game/weaponfactory.h, src/game/weaponfactory.cpp |

## `game/audio/` (11 files)
| New | From |
|---|---|
| `MusicPath.c, MusicPath.h` | include/game/path.h, src/game/path.c |
| `MusicStreams.c, MusicStreams.h` | include/game/pathxSND.h, src/game/pathxSND.c |
| `Sound.cpp, Sound.h` | include/game/sound.h, src/game/sound.cpp |
| `SoundSchedule.cpp, SoundSchedule.h` | include/game/soundschedule.h, src/game/soundschedule.cpp |
| `SoundScheduleRecord.h` | include/game/SoundScheduleRegistrationRecord.h |
| `SoundTable.cpp, SoundTable.h` | include/game/soundtable.h, src/game/soundtable.cpp |

## `game/ui/` (22 files)
| New | From |
|---|---|
| `ControllerConfig.cpp, ControllerConfig.h` | include/game/ConfigGC.h, src/game/ConfigGC.cpp |
| `DiscStatus.h` | include/game/dvdStatus_base.h |
| `GameMessage.cpp, GameMessage.h` | include/game/GameMessage.h, src/game/GameMessage.cpp |
| `GrenadeIndicator.cpp` | native: grenade_indicator.cpp |
| `HintIcons.cpp` | native: hint_icons.cpp |
| `HitMarkers.cpp, HitMarkers.h` | include/native/hit_markers.h, native: hit_markers.cpp |
| `MemoryCard.cpp, MemoryCard.h` | include/game/MemoryCardGC.h, src/game/MemoryCardGC.cpp |
| `Pause.cpp, Pause.h` | include/game/Pause.h, src/game/Pause.cpp |
| `PopUpMessage.cpp, PopUpMessage.h` | include/game/popup.h, src/game/popup.cpp |
| `Prompts.cpp` | native: prompts.cpp |
| `ShellMenu.cpp, ShellMenu.h` | include/game/ShellMenu.h, src/game/ShellMenu.cpp |
| `UserInterface.cpp, UserInterface.h` | include/game/UserInterface.h, src/game/UserInterface.cpp |
| `UserMessages.cpp, UserMessages.h` | include/game/pumhandler.h, src/game/pumhandler.cpp |

## `game/ui/studio/` (31 files)
| New | From |
|---|---|
| `ExportDefs.cpp, ExportDefs.h` | include/game/isexportdefs.h, src/game/isexportdefs.cpp |
| `IStudio.cpp, IStudio.h` | include/game/IStudio.h, src/game/IStudio.cpp |
| `IStudioFuncs.cpp, IStudioFuncs.h` | include/game/IStudioFuncs.h, src/game/IStudioFuncs.cpp |
| `PauseGroup.cpp, PauseGroup.h` | include/game/ispausegroup.h, src/game/ispausegroup.cpp |
| `PauseLibrary.cpp, PauseLibrary.h` | include/game/ispauselibrary.h, src/game/ispauselibrary.cpp |
| `PolygonControl.cpp, PolygonControl.h` | include/game/TibPolygon.h, src/game/TibPolygon.cpp |
| `ShellGroup.cpp, ShellGroup.h` | include/game/isShellGroup.h, src/game/isShellGroup.cpp |
| `ShellLibrary.cpp, ShellLibrary.h` | include/game/isShellLibrary.h, src/game/isShellLibrary.cpp |
| `TextControl.cpp, TextControl.h` | include/game/TibText.h, src/game/TibText.cpp |
| `UISActionProcess.c, UISActionProcess.h` | include/game/UISActionProcess.h, src/game/UISActionProcess.c |
| `UISError.c` | src/game/UISError.c |
| `UISEvent.c, UISEvent.h` | include/game/UISEvent.h, src/game/UISEvent.c |
| `UISStack.c, UISStack.h` | include/game/UISStack.h, src/game/UISStack.c |
| `UISSwap.h` | include/game/uisswap.h |
| `UIStudio.c, UIStudio.h` | include/game/UIStudio.h, src/game/UIStudio.c |
| `UISTypes.h` | include/game/uistypes.h |
| `UISUtils.c, UISUtils.h` | include/game/UISUtils.h, src/game/UISUtils.c |

## `game/editor/` (2 files)
| New | From |
|---|---|
| `EditorView.cpp` | native: editor_view.cpp |
| `LevelOverlay.cpp` | native: level_overlay.cpp |

## `game/mods/` (5 files)
| New | From |
|---|---|
| `EnemyFists.cpp` | native: mods/enemy_fists.cpp |
| `EnemyKnives.cpp` | native: mods/enemy_knives.cpp |
| `Flying.cpp` | native: mods/flying.cpp |
| `Mods.cpp` | native: mods/mods.cpp |
| `ModsInternal.h` | native: mods/mods_internal.h |

## `game/entry/` (2 files)
| New | From |
|---|---|
| `Entry.cpp` | native: entry.cpp |
| `ExitGame.cpp` | native: exit_game.cpp |

## `game/dwi/` (5 files, names kept)
`factory.h`, `fast_vec.h`, `hash_map.h`, `list.h`, `vector.h`

## `game/ea/` (1 file, names kept)
`real.h`

## `game/ea/snd/` (280 files, names kept)
`SNDI_cos.c`, `SNDI_cos.h`, `SNDI_findprime.c`, `SNDI_findprime.h`, `SNDI_mult16.c`, `SNDI_mult16.h`, `SNDI_root1x.c`, `SNDI_root1x.h`, `SNDI_sin.c`, `SNDI_sin.h`, `aems.h`, `coda.cpp`, `coda.h`, `eaxadecf.cpp`, `eaxadecf.h`, `s3dlow.c`, `s3dlow.h`, `saems.c`, `saems.h`, `saemsamb.c`, `saemsamb.h`, `saemsbnk.c`, `saemsbnk.h`, `saemsmbf.c`, `saemsmbf.h`, `saemsstr.c`, `saemsstr.h`, `salloc.c`, `salloc.h`, `saramman.c`, `saramman.h`, `satospkr.c`, `satospkr.h`, `sattrdef.c`, `sattrdef.h`, `sauthor.c`, `sautovol.c`, `sautovol.h`, `sbadd.c`, `sbadd.h`, `sballoc.c`, `sballoc.h`, `sbasync.c`, `sbasync.h`, `sbhdrcpy.c`, `sbhdrcpy.h`, `sbhdrsze.c`, `sbhdrsze.h`, `sbpatinf.c`, `sbpatinf.h`, `sbplay.c`, `sbplay.h`, `sbremove.c`, `sbremove.h`, `sbvalid.c`, `sbvalid.h`, `scalcfx.c`, `scalcfx.h`, `sclcptch.c`, `sclcptch.h`, `sclnt100.c`, `sclnt100.h`, `scrsfl.c`, `scrsfl.h`, `sctlfilt.c`, `sctlfilt.h`, `sctrldry.cpp`, `sctrldry.h`, `sdata.c`, `sdecmut.c`, `sdecmut.h`, `sdfx.c`, `sdfx.h`, `sdspmix.c`, `sdspmix.h`, `seffect.c`, `seffect.h`, `sexithndl.c`, `sexithndl.h`, `sfamplf.c`, `sfamplf.h`, `sfbpffir8.c`, `sfbpffir8.h`, `sfecho.c`, `sfecho.h`, `sfft24.c`, `sfft24.h`, `sfhpffir8.c`, `sfhpffir8.h`, `sfilter.c`, `sfilter.h`, `sfir.c`, `sfir.h`, `sfir8.c`, `sfir8.h`, `sflpf.c`, `sflpf.h`, `sflpffir8.c`, `sflpffir8.h`, `sfmixer.c`, `sfmixer.h`, `sfreson.c`, `sfreson.h`, `sfrsf.c`, `sfrsf.h`, `sfsplit.c`, `sfsplit.h`, `sfsrc.c`, `sfsrc.h`, `sfxlevel.c`, `sfxlevel.h`, `sfxrev.c`, `sfxrev.h`, `sfxrevc.c`, `sfxrevc.h`, `sgetdata.c`, `sgetdata.h`, `sgetpvol.c`, `sgetpvol.h`, `sgettag.c`, `sgettag.h`, `shipass.c`, `shipass.h`, `sinit16.c`, `sinit16.h`, `sinitut.c`, `sinitut.h`, `sinitxa.c`, `sinitxa.h`, `slib.c`, `slib.h`, `slinklst.c`, `slinklst.h`, `slinkmix.c`, `slinkmix.h`, `slowpass.c`, `slowpass.h`, `smasterv.c`, `smasterv.h`, `smath64.c`, `smath64.h`, `smemcpy.c`, `smemcpy.h`, `smemhigh.cpp`, `smemhigh.h`, `smemman.c`, `smemman.h`, `smix.h`, `smixc.c`, `smixc.h`, `smixer.c`, `smixer.h`, `smixfram.c`, `smixfram.h`, `smixfx.c`, `smixfx.h`, `smixhip.c`, `smixhip.h`, `smixlowp.c`, `smixlowp.h`, `smixptch.c`, `smixptch.h`, `smixtmul.c`, `smixtmul.h`, `smixvec.c`, `snddrv.c`, `snddrv.h`, `sndi.h`, `sover.c`, `sover.h`, `spantoaz.c`, `spantoaz.h`, `spat2hdr.c`, `spat2hdr.h`, `spatkey.c`, `spatkey.h`, `spitch.c`, `spitch.h`, `spktctoh.c`, `spktctoh.h`, `spktplay.c`, `spktplay.h`, `splysdef.c`, `splysdef.h`, `spoutlat.c`, `spoutlat.h`, `srandom.c`, `srandom.h`, `srender.c`, `srender.h`, `sresopat.c`, `sresopat.h`, `srrange.c`, `srrange.h`, `sserver.c`, `sserver.h`, `ssine.c`, `ssine.h`, `sst.c`, `sst.h`, `sst3dpos.c`, `sst3dpos.h`, `sstautov.c`, `sstautov.h`, `sstcrtap.c`, `sstcrtap.h`, `sstfxlev.c`, `sstfxlev.h`, `sstgetpv.c`, `sstgetpv.h`, `sstgetrp.c`, `sstgetrp.h`, `ssthighp.c`, `ssthighp.h`, `ssthold.c`, `ssthold.h`, `sstlowp.c`, `sstlowp.h`, `sstop.c`, `sstop.h`, `sstopall.c`, `sstopall.h`, `sstovrhd.c`, `sstovrhd.h`, `sstpmult.c`, `sstpmult.h`, `sstqmem.c`, `sstqmem.h`, `sstqreqi.c`, `sstqreqi.h`, `sstrmdry.cpp`, `sstrmdry.h`, `sstrstat.c`, `sstrstat.h`, `sstsetgl.c`, `sstsetgl.h`, `sststat.c`, `sststat.h`, `ssttmul.c`, `ssttmul.h`, `sstvol.c`, `sstvol.h`, `ssysinit.c`, `ssysinit.h`, `ssysreal.c`, `ssysreal.h`, `ssysserv.c`, `ssysserv.h`, `stagpat.c`, `stagpat.h`, `stimemul.c`, `stimemul.h`, `stimerem.c`, `stimerem.h`, `stpparse.c`, `stpparse.h`, `stretch.c`, `stretch.h`, `supf.c`, `supf.h`, `suplf.c`, `suplf.h`, `supmutf.c`, `supmutf.h`, `supmutpf.c`, `supmutpf.h`, `suppf.c`, `suppf.h`, `supxaf.cpp`, `supxaf.h`, `supxalf.cpp`, `supxalf.h`, `supxapf.cpp`, `supxapf.h`, `susercb.c`, `susercb.h`, `svol.c`, `svol.h`, `sx87d16.c`, `sx87d16.h`

## `game/ea/sys/` (107 files, names kept)
`abortmsg.cpp`, `abortmsg.h`, `aramalloc.cpp`, `aramalloc.h`, `bmem.cpp`, `bmem.h`, `cpudetect.cpp`, `cpudetect.h`, `debugger.h`, `exit.cpp`, `exit.h`, `filedev.cpp`, `filedev.h`, `filesys.cpp`, `filesys.h`, `filesysopts.cpp`, `font.h`, `fontchar.cpp`, `fontchar.h`, `fontcreate.cpp`, `fontcreate.h`, `fontdraw.cpp`, `fontdraw.h`, `fontdriver.cpp`, `fontdriver.h`, `fontinit.cpp`, `fontinit.h`, `fontkern.cpp`, `fontkern.h`, `fontnull.cpp`, `fontnull.h`, `fontstdf.cpp`, `hlafile.cpp`, `hlafile.h`, `hlsfile.cpp`, `hlsfile.h`, `initosalloc.cpp`, `initosalloc.h`, `inittmr.cpp`, `inittmr.h`, `initvblt.cpp`, `initvblt.h`, `ipad.cpp`, `ipad.h`, `locatbig.cpp`, `locatbig.h`, `mbdefault.cpp`, `mem.h`, `memalloc.cpp`, `memalloc.h`, `memblock.cpp`, `memblock.h`, `memclass.cpp`, `memclass.h`, `memclear.cpp`, `memclear.h`, `memcopy.cpp`, `memcopy.h`, `memfill.cpp`, `memfill.h`, `memfree.cpp`, `memfree.h`, `meminit.cpp`, `meminit.h`, `meminitadr.cpp`, `meminitadr.h`, `memlist.cpp`, `memlist.h`, `memmove.cpp`, `memmove.h`, `memrestore.cpp`, `memrestore.h`, `memstd.cpp`, `memstd.h`, `memunused.cpp`, `memunused.h`, `memvars.cpp`, `mutex2.cpp`, `mutex2.h`, `pad.cpp`, `pad.h`, `printn3.cpp`, `printn3.h`, `printstr.cpp`, `printstr.h`, `random.cpp`, `random.h`, `resize.cpp`, `resize.h`, `signals.cpp`, `signals.h`, `stream.cpp`, `stream.h`, `stricmp.cpp`, `stricmp.h`, `syncfile.cpp`, `syncfile.h`, `systask.cpp`, `systask.h`, `systemvars.cpp`, `systemvars.h`, `threads.cpp`, `threads.h`, `timer.cpp`, `timer.h`, `timerthread.cpp`, `timerthread.h`

## `game/movie/` (48 files)
| New | From |
|---|---|
| `AudioPlayer.cpp, AudioPlayer.h` | include/game/audioplayer.h, src/game/audioplayer.cpp |
| `avplayer.cpp, avplayer.h` | include/movie/avplayer.h, src/movie/avplayer.cpp |
| `bigswizzler.cpp, bigswizzler.h` | include/movie/bigswizzler.h, src/movie/bigswizzler.cpp |
| `bigyuvswizzler.cpp, bigyuvswizzler.h` | include/movie/bigyuvswizzler.h, src/movie/bigyuvswizzler.cpp |
| `DISP_OLD_FRAMES.h` | include/movie/DISP_OLD_FRAMES.h |
| `framework.cpp, framework.h` | include/movie/framework.h, src/movie/framework.cpp |
| `gc_idct.h` | include/movie/gc_idct.h |
| `getbits.cpp, getbits.h` | include/movie/getbits.h, src/movie/getbits.cpp |
| `getblk.cpp, getblk.h` | include/movie/getblk.h, src/movie/getblk.cpp |
| `gethdr.cpp, gethdr.h` | include/movie/gethdr.h, src/movie/gethdr.cpp |
| `getpic.cpp, getpic.h` | include/movie/getpic.h, src/movie/getpic.cpp |
| `getvlc.cpp, getvlc.h` | include/movie/getvlc.h, src/movie/getvlc.cpp |
| `hwvideodisplaylist.cpp, hwvideodisplaylist.h` | include/movie/hwvideodisplaylist.h, src/movie/hwvideodisplaylist.cpp |
| `idct.cpp, idct.h` | include/movie/idct.h, src/movie/idct.cpp |
| `motion.cpp, motion.h` | include/movie/motion.h, src/movie/motion.cpp |
| `MPC_FRAME.h` | include/movie/MPC_FRAME.h |
| `mpeg2dec.h` | include/movie/mpeg2dec.h |
| `rcmp.h` | include/movie/rcmp.h |
| `rcmp2real.cpp, rcmp2real.h` | include/movie/rcmp2real.h, src/movie/rcmp2real.cpp |
| `RCMP_AV_MS_TIMER.h` | include/movie/RCMP_AV_MS_TIMER.h |
| `RCMP_CODEC.h` | include/movie/RCMP_CODEC.h |
| `RCMP_FRAME.h` | include/movie/RCMP_FRAME.h |
| `rcmp_main.cpp, rcmp_main.h` | include/movie/rcmp_main.h, src/movie/rcmp_main.cpp |
| `rcmp_mpc_codec.cpp, rcmp_mpc_codec.h` | include/movie/rcmp_mpc_codec.h, src/movie/rcmp_mpc_codec.cpp |
| `rcmp_mpc_codec_chunk_types.cpp` | src/movie/rcmp_mpc_codec_chunk_types.cpp |
| `RCMP_STREAMER.h` | include/movie/RCMP_STREAMER.h |
| `rcmpbase.cpp, rcmpbase.h` | include/movie/rcmpbase.h, src/movie/rcmpbase.cpp |
| `recon.cpp, recon.h` | include/movie/recon.h, src/movie/recon.cpp |
| `swvideodisplaylist.cpp, swvideodisplaylist.h` | include/movie/swvideodisplaylist.h, src/movie/swvideodisplaylist.cpp |

## `game/msl/` (2 files, names kept)
`qsort.c`, `rand.c`

## `game/msl/include/` (6 files, names kept)
`ctype.h`, `math.h`, `stdarg.h`, `stdio.h`, `stdlib.h`, `string.h`

## `sdk/` (1 file, names kept)
`types.h`

## `sdk/dolphin/` (16 files, names kept)
`ai.h`, `ar.h`, `ax.h`, `card.h`, `card_priv.h`, `dsp.h`, `dvd.h`, `dvd_priv.h`, `exi.h`, `gx.h`, `gx_priv.h`, `os.h`, `os_priv.h`, `pad.h`, `si.h`, `vi.h`

## `sdk/dolphin/base/` (1 file, names kept)
`PPCArch.h`

## `sdk/frontline/` (9 files, names kept)
`address.h`, `editor.h`, `hooks.h`, `limits.h`, `mods.h`, `overlay.h`, `ptr32.h`, `render.h`, `swap.h`
