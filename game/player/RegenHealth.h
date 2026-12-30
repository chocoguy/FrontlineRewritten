// Rewritten's regenerating health (GP12), implemented in
// game/player/RegenHealth.cpp. The design is in
// docs/port/regen-health-plan.md.
//
// After a while without damage the player's health climbs back to full, and
// there are no health pickups: neither the packs placed in the levels nor
// the health that enemies and crates drop. Single player only, and not in 1999
// mode, which has the disc's: only the pickups heal.
#ifndef _NATIVE_HEALTH_H_
#define _NATIVE_HEALTH_H_

// Whether this stage has no health pickups. Resolved by NativeHealthLevelStart.
extern bool g_nativeNoHealthPickups;
inline bool NativeNoHealthPickups() { return g_nativeNoHealthPickups; }

class CPlayerObject;

// At level load: latches the pickups and takes the difficulty (1 easy, 2
// medium, 3 hard) for the regen's delay and rate.
void NativeHealthLevelStart(int difficulty, bool multiplayer);

// CPlayerObject::BeginUpdate (`dt` in frames): the regen. The level's Player
// script takes damage off the health (script data word 0), so any drop since
// the last frame is a hit, whatever caused it. After the difficulty's delay
// without one, health climbs back to the maximum at its rate. Not while
// dead or paused, in multiplayer, or with the setting off.
void NativeHealthUpdate(CPlayerObject* player, float dt);

// BIFunc_CreateChild, before anything is made for `parent`'s trigger: true
// when the child would be a placed health pack (a powerup whose child script
// is Health10, Health25, Health50 or Health10Bread) on a stage without health
// pickups. Then nothing is made and the caller returns 0. The parent
// (StartPowerup and its variants) is sent event 0x73, as a pack sends it when
// taken, so it settles in its idle state.
struct BSObject;
bool NativeSkipHealthChild(BSObject* parent);
// Whether that child is one.
bool NativeIsHealthPack(const BSObject* parent);

// CreateDumpObject: true when `crc` is a health pack's (the four
// CPlayerObject::OnCollision heals for) on a stage without health pickups.
// Then the caller makes nothing and returns NULL. Covers enemy and crate drops.
bool NativeSkipDumpObject(int crc);

// UserInterface::Draw, single player, while the HUD shows: the red damage
// vignette, stronger the more health is missing, with a flash on each hit.
// Under the HUD, over the world and the gun.
void NativeDamageVignette(CPlayerObject* player);

// CreatePlayer: the health a stage starts with. With regen on, the maximum,
// rather than what the previous stage ended with (Medium and Hard carry it
// over).
int NativeStartHealth(int health, int maxHealth);

// The health a stage is finished with, for the next: with regen on it would have come
// back, so all of it. (A campaign may go on in 1999 mode, where it counts.)
int NativeFinishHealth(int health, int maxHealth);

// He's back at a checkpoint after dying. Without regen, one reached nearly dead would
// have him so each time: as between stages, he has all of it on Easy, at least half on
// Medium, and what he had on Hard.
void NativeHealthAtCheckpoint(CPlayerObject* player);

#endif
