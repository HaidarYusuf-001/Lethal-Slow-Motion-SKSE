# LethalSlowMo — Changelog and Development History

This document records the changes from the initial source project, the Visual Studio 2026 environment adjustments, the development of projectile prediction, the SKSE Menu Framework integration, and the magic-impact detection path up to v0.3.1.

> **Validation status (as of v0.3.1):** the source fix for MSVC error `C7595` had been applied and the ZIP package checked. A full build still had to be run on the user's own Windows machine. An earlier successful compile only proved the parts that no longer errored; the magic-impact runtime hooks were not considered validated until tested in Skyrim.

---

# 0.18.0 — Killmoves and last enemy (both optional, off)

- `bSlowMoOnKillmove`: slow motion while the player's killmove plays, at `fKillmoveSpeed`. The game's killmove camera is left in charge.
- `bOnlyLastEnemy`: slow motion only when no other hostile actor in combat is within range. Applies to melee, arrows, magic and killmoves.
- Sources type-checked with Clang. Not compiled with MSVC, not tested in game.

---

# 0.17.0 — On-hit damage, misses, speed curve, charges

- Melee: damage that spells add on impact is measured from hits and counted (`bLearnOnHitDamage`). The log showed 300 to 1300 extra per hit, not counted before.
- Fixed: a dodge or block (no damage) was taken for Freeflow's finisher and held slow motion for up to 11 s.
- Melee: ends after a swing that did not reach the target; `fLongestMeleeSlowMo` is a hard limit; a swing that kills another enemy counts as the kill.
- Fixed: the changing speed curve was tied to the time left before the hit, often none. It now takes at least `fDynamicApproach` real seconds, and logs `[Speed]` lines.
- Sprint attacks: longer prediction reach; side shots that push in with the run.
- Camera: less tight framing; no close-ups or knee-up impact shots indoors.
- Shot picker, speed curve and bonus estimate tested on Linux; sources type-checked with Clang. Not compiled with MSVC, not tested in game.

---

# 0.16.1 — Free angles for arrow and spell hits

- Fixed: the impact shot of arrows and spells was held to melee's rule of both fighters in full. It now frames the victim alone from eight angles, whole or closer. Only third person melee keeps both.

---

# 0.16.0 — Every Freeflow multiplier, DOT deaths, one shot

- Fixed: melee predictions were not scaled by Freeflow in first person, or in third person with no stamina left.
- Fixed: a damage-over-time tick counted as a weapon's on-hit kill and started a short slow motion. With a swing on the way it now starts one that holds until the swing lands (`weaponSwing`), also on a corpse.
- A slow motion lasts at least 1.2 real seconds.
- Camera: one shot per slow motion; no more cut to a close-up or re-pick. Close-ups are composed for the place of the hit. Nearby enemies are kept in the frame. A passing loss of the camera pauses the shot and no longer drops it.
- Changing speed: separate start speed for arrows and magic (`fDynamicStartSpeedRanged`).
- Shot picker and speed curve tested on Linux; sources type-checked with Clang. Not compiled with MSVC, not tested in game.

---

# 0.15.0 — Close-ups; changing speed

- Camera: five melee close-ups framing the attacker's upper body and the point of impact, for any victim size. Cut to directly when in reach, or after the lunge. `fCameraCloseUps`.
- Optional changing game speed (`bDynamicSpeed`): eases in, slows toward the expected hit or impact, eases back to normal. The expected melee contact time is learned from hits.
- Letterbox and HUD hiding can be turned off for first person melee.
- Shot picker and speed curve tested on Linux; sources type-checked with Clang. Not compiled with MSVC, not tested in game.

---

# 0.14.0 — Wait for the blade; full-body camera

- Removed: the killmove engine test and the learned ratio from 0.13.0. The test answered "kills" on 132 of 133 logged hits.
- Fixed (0.13.0 bug): a damage-over-time tick was taken for the hit and ended slow motion before the swing landed.
- Fixed: predictions from swing events ignored Freeflow's damage multipliers. The INI is re-read while playing; the HP threshold is ignored while those rules scale melee damage down.
- Melee: waits for the blade in game time (`fMeleeContactWait`), not for Max wait. The attack state no longer ends it.
- A target that dies of something else first: slow motion stays until the swing lands or would have landed. The same for arrows and spells in flight.
- Camera: shot styles composed from actor bounds so both fighters are wholly in frame; static shots in cramped interiors; arrows and magic also from first person (switches to third person and back); flight shot optional, off.
- Magic: wind, ambience, voices and music turned down further (`fMagicOthersQuiet`).
- Shot picker tested on Linux; sources type-checked with Clang. Not compiled with MSVC, not tested in game.

---

# 0.13.0 — Killmove test for melee, camera that reads the room

- Melee: kills are decided by `Actor::WouldAttackKill`, the test behind the killmove condition `ShouldAttackKill`. Right hand and two-handed attacks; left hand keeps the estimate.
- Melee: each predicted blow is measured. Real damage that falls short lowers later estimates and can veto the engine's answer. Logged as `[Outcome]`.
- Fixed: a slow motion started by the attack button could time out just before contact (seen in the log).
- Melee: a kill that was not predicted starts slow motion at the kill.
- Optional, off: a predicted blow that lands and leaves the enemy alive kills it anyway.
- Camera: shots are rated for walls, void below, clearance around the lens, visible fighters and objects covering the picture; more and tighter angles; re-checked while running; no shot if none works.
- Fixed: a ray that touched the player counted as clear, so the camera could end up behind a wall.
- Shot picker and calibration tested on Linux; sources type-checked with Clang. Not compiled with MSVC, not tested in game.

---

# 0.12.0 — Camera hook, on-hit kills, letterbox

- Cinematic camera: the old hook was never called by the game. The camera update call is now redirected, and the debug log says which shot was used or why none was.
- A kill by an on-hit effect of a weapon or arrow now counts as melee or ranged, not magic, so the blade is no longer muffled.
- Melee: the equipped weapons' sounds stay in focus even if a sound mod files them under a quieted category.
- Letterbox: limited to the size of the game picture, and a new extra-height setting for the bottom bar.
- Debug log lists the sounds heard during slow motion with their volume before and after.
- Defaults: quiet world on, focus boost 2.0, homing guess off.
- Type-checked against CommonLibSSE-NG headers with Clang. Not compiled with MSVC, not tested in game.

---

# 0.11.1 — Build fix, settings survive updates

- Fixed an MSVC compile error in Focus.cpp (iterating the weather sound list through a const pointer).
- Settings are now saved to `LethalSlowMo_User.ini`, which the package does not contain. An existing `LethalSlowMo.ini` is read and migrated on first launch.
- The package no longer ships an INI.
- Sources were type-checked against the real CommonLibSSE-NG headers with Clang on Linux. Not compiled with MSVC, not tested in game.

---

# 0.11.0 — Sound focus, damage over time fix, experimental camera

- Fixed: burning, poison and other damage over time no longer starts slow motion when it kills.
- The quiet world follows the attack: blades, arrow and wind, or spell. New boost slider for those sounds.
- Experimental: cinematic camera, letterbox, hide HUD.
- Not compiled with MSVC and not tested in game by the author of this change.

---

# 0.10.0 — Atmosphere

- Optional "The world goes quiet" and "Dark edges" effects during slow motion, each with a strength slider. Off by default. Modelled on Freeflow Combat (GPL-3.0); Freeflow is not required.
- Not compiled with MSVC and not tested in game by the author of this change.

---

# 0.9.0 — Delays per attack and weapon; earlier Freeflow predictions

- Third person: separate delay for light, power, sprint, jump and bash, with optional overrides per weapon type and per attack event. The old single value now applies to light attacks only.
- Freeflow: kills are predicted with Freeflow's own damage rules (read from FreeflowCombat.ini), heavy attacks use power attack damage, the prediction is repeated until contact (held and queued presses), the target follows the movement input, and no start delay is applied.
- Default enemy search range is 6.5 m.
- Not compiled with MSVC and not tested in game by the author of this change.

---

# 0.8.0 — Freeflow Combat animations follow at once

- Freeflow Combat's animation clock ignored our slow motion for about 0.6 s, so the swing played at full speed. It is now updated in memory when slow motion starts and ends. No Freeflow file is changed; the old patch file was removed.
- A slow motion started by the attack button waits longer, so heavy swings reach contact.
- New option: "Freeflow: slow its attack animations at once".
- Not compiled with MSVC and not tested in game by the author of this change.

---

# 0.7.0 — Freeflow Combat: slow motion during the swing

- With Freeflow Combat, the kill is now predicted when the attack button is pressed, instead of only being confirmed at death. A slow motion whose swing ends without a kill is cut short.
- New options: start from the attack button, and enemy search range.
- `extras/FreeflowCombat-follow-world-speed.patch`: optional change for Freeflow Combat so its animations follow the slow motion at once.
- Not compiled with MSVC and not tested in game by the author of this change.

---

# 0.6.0 — Freeflow Combat and killmove compatibility

- Freeflow Combat plays its third person attacks itself, so the `weaponSwing` / `preHitFrame` events never fire and melee slow motion never triggered. For such swings, slow motion now starts when the engine reports the player's melee kill.
- No slow motion during killmoves, executions, other paired animations or kill cameras. An active slow motion is cancelled when one starts.
- If another mod remembers our slow speed and restores it after we ended, it is set back to normal.
- New `[Compatibility]` options in the menu and INI.
- Not compiled with MSVC and not tested in game by the author of this change.

---

# 0.5.0 — First/third person melee, distance-based start, tooltips

- Melee now has two full sets of settings, **First person** and **Third person**, including the delay after the swing. The camera view at the moment of the swing picks the set. The delay range is now 0–1.5 s.
- Arrows/bolts and magic missiles have a distance-based start (on by default): enemies within a set distance (10 m) get slow motion at launch; farther enemies get it once the projectile has flown a set percentage of the way (50%). Turned off, the previous time-before-impact setting is used. Beam spells are never held back.
- Every option in the SKSE Menu Framework page has a hover tooltip. Options were reworded and grouped into collapsible sections. "Apply difficulty to melee damage" is now in the menu.
- All text (menu, log, comments, INI, documentation) is in English.
- INI: new `[MeleeFirstPerson]` and `[MeleeThirdPerson]` sections. Old `fMelee...` keys still load and apply to both.
- Not compiled with MSVC and not tested in game by the author of this change.

---

# 0.4.0 — Separate settings per attack type

- Melee, Ranged, and Magic each have their own time multiplier, minimum wait, tail, chance, and HP threshold.
- Separate start timing: a delay after the swing (melee) and remaining flight time (ranged, magic projectile). Defaults behave as before.
- HP threshold (off by default): an attack that damages an enemy with HP <= X% counts as lethal even if the damage estimate is not enough.
- A failed chance roll is not rolled again for the same projectile.
- Old INI keys (`fTimeMultiplier`, `fMaxWaitSeconds`, `fTailSeconds`, `fChance`) are still read and apply to all three categories.

---

# 0.3.2 — Crash fix and SKSE Menu Framework menu

## Crash with Greatblade Phalanx (and other hits)

- **Cause:** the `Actor::HandleHealthDamage` hook in 0.3.0/0.3.1 used vtable slot `0x106` on AE. In CommonLibSSE-NG, `0x106` is the **VR** index; SE **and** AE use `0x104`. The plugin therefore overwrote a different function with a different signature and then treated an arbitrary pointer as an `Actor*`. Both crash logs stopped at `LethalSlowMo.dll+0x290DC` (the `GetActorCause` call on that pointer).
- In addition, the damage value from `HandleHealthDamage` is negative, so the old path (`a_damage <= 0` → return) could never trigger slow motion.

## Changes to the magic-impact path

- Removed: the `MagicTarget::AddTarget`, `ValueModifierEffect::Update` and `Actor::HandleHealthDamage` hooks, along with the once-per-second vtable scan and the pointer map accessed without a lock.
- Replaced with: a `ModifyActorValue` hook (slot `0x20`) on the seven vtables derived from `ValueModifierEffect`, installed once at DataLoaded.
- The hook only records the victim. Slow motion starts on the next frame, from the main thread, **only if the target actually died**. `fMagicSafetyMargin` and `fMagicDamageMultiplier` now apply to projectile prediction only.
- Does not trigger on: concentration, constant effects, ticks of duration effects after 0.25 seconds (DOT), spells from cloaks, and explosion enchantments of Lobber-type projectiles (runes).
- `projectileScans` is now protected by a mutex.

## SKSE Menu Framework

- **Why the menu did not appear:** the 0.3.1 DLL was compiled without the UI code because `SKYRIM_MODS_FOLDER` / `IMGUI_LIB_FOLDER` were not set.
- The new `src/MenuAPI.h` fetches the framework functions at runtime. The UI is always compiled and works with the regular SKSE Menu Framework release. No SDK, ImGui, or environment variable is needed any more.

---

## Version summary

| Stage | Focus | Status |
|---|---|---|
| Initial source / 0.1.0 | Melee, arrow, missile, beam prediction and global slow motion | Base source provided by the user |
| VS2026 port | Generator, toolset, CMake, and Windows macro compatibility | Applied in the build-fix package |
| Cinematic overhaul v1 | TDM desired-target, actor-cause ownership, homing fallback, ETA-aware slow motion, UI settings | Implemented; partly tested by the user |
| Cinematic overhaul v2 | Scan lifetime fixes, candidate filtering, projectile impact / ricochet tracking, and duration limit | Source updated; later became the basis of v3 |
| v0.3.0 magic-impact | MagicTarget, ValueModifierEffect, and Actor health-damage interception | Diagnostic implementation; needed runtime testing |
| **v0.3.1** | Fix for the MSVC 14.51 compile-time format error | **Source fix included in that package; Windows build to be confirmed** |

---

# 1. Initial source — the core LethalSlowMo system

## 1.1 Goal and basic flow

LethalSlowMo is a native SKSE plugin that tries to predict whether a player's attack is likely to kill the target before the actual damage lands. If the prediction passes its checks, the plugin changes the global time multiplier to produce cinematic slow motion.

The initial system splits attacks into three paths:

- **Melee:** detected from the player's animation graph events.
- **Ranged:** detected through `ArrowProjectile` updates.
- **Magic projectile:** detected through `MissileProjectile` updates, with `BeamProjectile` as an experimental path that can be enabled.

From the start the mod only accepts targets that are fair to kill: a living actor that is not the player, not essential, not a ghost, not a teammate, not a killmove target, and — if `Only Hostile` is on — hostile to the player.

## 1.2 Melee detection

The initial source installs an animation event sink on the player and watches these tags:

- `preHitFrame`
- `weaponSwing`
- `weaponLeftSwing`

The event does no heavy scanning. It only sets the `meleePending` flag; the prediction work happens in the next player update hook.

Melee prediction runs these checks in order:

1. Make sure melee is enabled and slow motion can start.
2. Skip killmove situations.
3. Read `attackData` from the player's high process.
4. Get the attacking inventory entry and weapon object.
5. Skip bows, crossbows, and staves so they are not misclassified as melee.
6. Compute melee reach from the base value, weapon reach, player scale, and the configured multiplier.
7. Compute the attack direction from the player's facing and the animation's `attackAngle`.
8. Compute the strike cone from the animation's `strikeAngle`, with a default fallback angle.
9. Find actors through `ProcessLists::highActorHandles`.
10. Filter candidates, blocking state, height difference, horizontal distance, strike cone, and line of sight.
11. Compute damage with `RE::HitData::Create`, so the engine provides the damage estimate from the weapon/attack context.
12. If the predicted hit is a random critical, the initial source chooses not to trigger, because that critical cannot be guaranteed.
13. If the damage passes the safety margin, start slow motion.

Reach and safety margin are settings so that prediction can be tuned without changing the geometry algorithm.

## 1.3 Arrow prediction

The initial source hooks `ArrowProjectile::UpdateImpl`.

For arrows the system:

- Reads the shooter from the projectile runtime data and only accepts projectiles shot by the player.
- Reads the projectile's position and linear velocity.
- Estimates possible contact with actors along the trajectory.
- Accounts for target velocity to estimate the target position at contact time.
- Uses the target's body size as the collision radius/tolerance.
- Uses a line-of-sight / ray check on the trajectory fallback.
- Estimates damage from launch damage, the target's armor multiplier, and the player difficulty multiplier.
- Ignores sneak bonuses, random criticals, enchantments, poisons, and mod-specific damage that is not available at prediction time.

## 1.4 Initial magic projectile prediction

The initial source hooks `MissileProjectile::UpdateImpl` and `BeamProjectile::UpdateImpl`.

For missiles the source needs `data.spell` to compute spell damage. The initial spell estimate covers:

- Detrimental effects whose primary ActorValue is Health.
- The `ValueModifier` and `DualValueModifier` archetypes.
- Condition checks of the base effect and effect item against target/caster.
- The spell magnitude entry point.
- The target's magic resistance.
- The difficulty multiplier.

The initial source deliberately excludes concentration casting and effects with a positive duration from launch-time prediction, because neither can be treated as a single simple direct impact. This limitation later became one reason for adding the magic-impact path in v0.3.

## 1.5 Global slow motion

The initial source uses the global time multiplier through `RE::BSTimer`.

Main behavior:

- `Time Multiplier` sets the global speed during slow motion.
- `Chance` sets the probability of activating when the lethal condition is met.
- `Max Wait` limits the real time spent waiting for impact / target death.
- If the target dies or is no longer available, the system enters the tail period.
- `Cooldown` prevents the next slow motion from starting too soon.
- When finished, the plugin only restores the multiplier to normal if the global multiplier still equals the value the plugin set. This reduces the risk of overwriting another plugin's time multiplier.
- Status/cooldown timing uses `std::chrono::steady_clock`, so the plugin's timers do not slow down with the game.

## 1.6 Initial INI

The initial source uses `Data/SKSE/Plugins/LethalSlowMo.ini` with the groups `[General]`, `[SlowMotion]`, and `[Prediction]`.

The initial configuration includes enable flags per attack category, hostile-only, debug logging, global time multiplier, max wait, tail, cooldown, chance, safety margin, projectile lead time, melee reach multiplier, and the option to use the difficulty multiplier on melee.

---

# 2. Visual Studio 2026 build port

This stage was done because the initial project used a Visual Studio 2022 preset, while the user's environment is Visual Studio 2026.

## 2.1 CMake generator and toolset

Configuration changes:

- Generator `Visual Studio 17 2022` replaced with `Visual Studio 18 2026`.
- Configure preset renamed to `vs2026`.
- Platform architecture set to `x64`.
- Platform toolset set to `v145`, matching the MSVC detected in the user's Visual Studio 2026 install.
- Minimum CMake raised to `4.2`, because the VS2026 generator needs matching CMake support.
- The Release build preset points to the `vs2026` configure preset.
- The target still uses C++23.

## 2.2 CommonLibSSE-NG configuration

The project is configured for a single build with Skyrim SE and AE enabled and Skyrim VR disabled:

- `ENABLE_SKYRIM_SE=ON`
- `ENABLE_SKYRIM_AE=ON`
- `ENABLE_SKYRIM_VR=OFF`

CommonLibSSE-NG is added as an external subdirectory and the plugin is created with the `add_commonlibsse_plugin` helper.

Because VR is off, OpenVR is not a feature dependency of the plugin for this SE/AE target. The stuck Git submodule clone is not part of compiling the plugin source and is not solved by `git add .`.

## 2.3 Windows macro compatibility

Two Windows macro clashes are handled:

- `NOMINMAX` is added as a compile definition so the Windows SDK does not define `min` and `max` macros that break `std::min` / `std::max`.
- `PCH.h` also defines `NOMINMAX` before other headers and does `#undef GetObject` if that macro is defined, so CommonLib's `GetObject()` member calls are not rewritten by the Windows alias `GetObjectA` / `GetObjectW`.

These fixes resolve the earlier group of errors:

- `C2589` on standard-library min/max calls.
- `C2039` stating that `GetObjectA` is not a member of `RE::InventoryEntryData`.
- Follow-on errors `C3536`, `C2059`, and `C2737` from the already broken expression parsing.

---

# 3. Cinematic projectile overhaul v1

This stage targets the weaknesses of the initial prediction, which was late or did not trigger for arrows and magic missiles, especially when TDM used predictive aim or homing.

## 3.1 Engine desired-target tracking

The plugin started reading `ProjectileRuntimeData::desiredTarget` when available.

Benefits:

- The engine's target lock can be used before the projectile gets close to the target.
- ETA is computed from projectile-to-target distance divided by projectile speed.
- If the target is valid and the ETA is within the configured limit, damage prediction is done against that target.
- This path does not require a straight trajectory to still intersect the target, because homing projectiles can turn.

This is integration at the engine data level; the plugin does not hook TDM internals.

## 3.2 ActorCause ownership

Projectile ownership no longer depends only on `runtimeData.shooter`.

If the immediate shooter is a proxy actor, the plugin can also check `ActorCause::actor` to see whether the player is the responsible party.

Goals:

- Allow support for automatic / secondary projectiles.
- Still limit triggers to projectiles that can be attributed to the player.
- Not treat NPC/follower projectiles as player projectiles just because the target is hostile.

If a mod removes `shooter`, `ActorCause`, and other ownership information, the plugin has no safe evidence to attribute the projectile to the player.

## 3.3 Kinematic fallback and actor velocity

Without a `desiredTarget`, trajectory contact prediction is still available.

Improvements:

- Actor velocity is used to lead the target position.
- Candidate filtering is applied during target selection, not only after a target is chosen.
- Blocking actors are not treated as valid lethal targets.
- The fallback trajectory horizon can be extended through configuration.
- The hitbox prediction radius can be tuned.
- Line of sight can be required for straight-line prediction.

## 3.4 Homing-cone fallback for magic missiles

For magic missiles owned by the player that do not fill `desiredTarget`, the system can look for a hostile candidate in a cone in front of the projectile.

How it works:

1. Compute the normalized direction from projectile velocity.
2. Compute the candidate distance and estimated ETA.
3. Lead the candidate position using actor velocity.
4. Measure how well the candidate direction aligns with the projectile direction.
5. Reject candidates outside the acquisition angle.
6. Pick the candidate with the best direction score, with ETA as tie-breaker.

This path is only a heuristic. It does not simulate other mods' steering algorithms and can pick the wrong target if several actors are in similar directions.

## 3.5 Scan throttling and cleanup

Candidate scanning is no longer done without limit on every projectile update.

- Each projectile has a scan timestamp.
- The scan interval is configurable.
- Records of inactive projectiles are cleaned up periodically.
- Cleanup runs on a separate interval so it does not become heavy per-frame work.

The aim is to limit CPU cost when several projectiles are in the world at once.

## 3.6 Damage, safety margin, and ETA

Projectile prediction got tuning separate from melee:

- Ranged safety margin.
- Magic safety margin.
- Ranged damage multiplier.
- Magic damage multiplier.
- Homing maximum ETA.
- Homing fallback angle.
- ETA padding.
- Maximum projectile slow-motion duration.

The melee safety margin stays separate so that ranged/magic tuning does not require changing melee, which already worked well.

## 3.7 Projectile impact and ricochet awareness

Previously every projectile impact could be treated as the end of the trajectory. That stopped tracking too early when a projectile hit scenery or another actor, including with ricochet systems.

Changes:

- Read `ImpactData::collidee` from the projectile.
- Match the collider hit against the tracked target actor.
- An impact on the predicted target can start the impact grace.
- An impact on scenery / another actor does not automatically end an active slow motion.
- A projectile that already hit before prediction could start must not trigger a late slow motion.
- Impact grace is latched once and not extended every frame just because the impact record still exists.

This is friendlier to Ricochet, but is not a complete simulation of that mod's bounce rules.

## 3.8 ETA-based projectile slow motion

For launch-time predictions that have an ETA:

- The game-time ETA is converted to an estimated real time, taking the global time multiplier into account.
- ETA can be padded for homing paths and target movement.
- The wait has a minimum and a projectile-specific maximum.
- A distant projectile cannot hold slow motion without limit.
- If the target dies, the tail period runs.
- If the target is hit but does not die, the impact grace closes the sequence.
- If there is no impact before the timeout, the sequence is stopped.

---

# 4. SKSE Menu Framework and settings overhaul

## 4.1 Optional UI

The project added `src/UI.cpp` and `src/UI.h`.

If the SKSE Menu Framework SDK and ImGui were available at configure time, CMake:

- Found the ImGui Release package.
- Linked `ImGui::imgui`.
- Imported the SKSE Menu Framework library/runtime.
- Added the include directory from the DEV folder.
- Defined `LETHALSLOWMO_HAS_MENU_FRAMEWORK=1`.

Environment variables used:

- `SKYRIM_MODS_FOLDER`
- `IMGUI_LIB_FOLDER`

If unavailable, the UI was not compiled, but the plugin still used the INI. Having the framework installed in MO2 alone does not provide the compile-time SDK. (Replaced in 0.3.2.)

## 4.2 Settings page

The `LethalSlowMo` page covered:

**Attack categories**
- Melee attacks.
- Arrows / bolts.
- Magic missiles.
- Beam projectiles (experimental).
- Only hostile targets.

**Slow motion**
- Global time multiplier.
- Minimum wait / timeout baseline.
- Maximum projectile slow-mo.
- Tail after kill.
- Cooldown.
- Trigger chance.

**Lethal prediction**
- Melee safety margin.
- Ranged safety margin.
- Magic safety margin.
- Ranged damage estimate multiplier.
- Magic damage estimate multiplier.
- Melee reach multiplier.

**Projectile tracking**
- Engine desired target.
- ActorCause ownership.
- Homing-cone fallback.
- Homing acquisition angle.
- LOS for linear fallback.
- Fallback trajectory horizon.
- Homing maximum ETA.
- ETA padding.
- Projectile scan interval.
- Hitbox prediction radius.
- Impact grace period.
- Debug logging.

Control changes apply to the active settings and can be saved with the `Save settings` button.

## 4.3 INI load/save

`Settings.cpp` was extended to:

- Read all keys from the INI.
- Ignore `;` and `#` comments.
- Trim whitespace.
- Handle invalid values with a warning.
- Clamp numeric values to safe ranges.
- Write all options back through `Settings::Save()`.
- Create the `Data/SKSE/Plugins` folder if missing.

The defaults in the v3 INI kept melee on, ranged/magic on, experimental beam off, hostile-only on, global multiplier 0.30, chance 1.0, tail 0.80 seconds, cooldown 4 seconds, and more permissive homing/ETA values than the initial source.

---

# 5. Magic impact overhaul v0.3.0

This was the main development for handling magic that is not a standard arrow/missile projectile.

Problems it aimed to handle:

- Automatic deployment such as Greatblade Phalanx.
- Summoned moving hazards such as Flame Tornado.
- Repeated discrete hits while an entity stays near the target.
- Secondary / auto-cast magic such as Lightning Spheres.
- Magic effects that deal damage repeatedly, where each instance is a real impact/pulse rather than ordinary duration-based periodic DOT.

## 5.1 MagicTarget::AddTarget

A vtable hook was added on `RE::MagicTarget::AddTarget`.

Purpose of the hook:

- Observe the boundary where a magic effect is applied to a target.
- Read the available caster, target, magic item/spell, effect, source, magnitude, and duration.
- Judge whether the caster can be attributed to the player.
- Determine whether the effect is a direct detrimental Health effect.
- Provide temporary context for the health-damage path that runs synchronously while the effect is applied.

The hook still calls the original. If the target does not qualify, the effect is still processed by the engine.

## 5.2 ValueModifierEffect::Update

A global hook was installed on the `RE::ValueModifierEffect` vtable to watch active effect updates.

Purpose:

- Detect active ValueModifier Health effects.
- Observe target, caster, spell, effect, source, magnitude, casting type, and duration.
- Set temporary context while the original function runs.
- Catch direct health damage that occurs inside that update.

The classification used was a heuristic:

- An effect with positive duration on a concentration spell is treated as a continuous concentration tick and suppressed from the lethal-impact path.
- A positive-duration fire-and-forget pulse is not automatically rejected just because its duration is positive.
- A non-concentration pulse can still be checked as a discrete hit.

This classification cannot understand all custom effect semantics. Mods using special archetypes or damage paths may need their own adapter.

## 5.3 Actor::HandleHealthDamage

A hook on the Actor health-damage handler was added as the fallback closest to the HP damage applied by the engine.

Behavior:

- Observe target, attacker, and the damage value passed to the original function.
- If a magic context is active for the same target, use the player ownership metadata from that context.
- Without context, try to identify the direct attacker and its ActorCause.
- Read the target's Health before the original applies the damage.
- Compare delivered health damage with Health times the safety margin.
- Check target candidacy, cooldown/slow-motion activity, and ownership.
- Start slow motion if all checks pass.
- Call the original after the checks.

This path avoids recomputing armor/resistance/difficulty on the actual damage sent by the engine, since that could apply mitigation twice.

Note: this hook does not guarantee that all mods use this function. Damage applied through custom ActorValue paths, native custom functions, or paths that skip this handler may not be caught.

## 5.4 MagicDamageContext and RAII

The implementation used a `thread_local MagicDamageContext` and a `ScopedMagicDamageContext` helper.

The context stored:

- Active flag.
- Player ownership flag.
- DOT/concentration suppression flag.
- Target actor.
- Spell FormID.
- Effect FormID.
- Source FormID.
- Diagnostic source string.

RAII saves the previous context, sets the new one during the original call, then restores the old one when the scope ends. This prevents one update's metadata from leaking into another call on the same thread.

## 5.5 Direct Health effect filtering

The effect check requires:

- A valid effect and base effect.
- A detrimental base effect.
- Primary ActorValue is Health.
- Archetype is `ValueModifier`, `DualValueModifier`, or `Absorb`.

Absorb was added because it can deal direct Health damage to the target.

## 5.6 Player ownership

Magic ownership can be determined through:

- A caster reference that is the player.
- An ActorCause actor pointing back to the player, if ActorCause ownership is on.
- The direct attacker in the Actor health-damage handler.
- The attacker's ActorCause on the fallback path.

This is meant so that projectiles/proxy actors that keep a causal link to the player are attributed correctly. However, if Greatblade or custom magic does not keep that link, the damage hook alone cannot prove that the damage came from the player.

## 5.7 Hook lifecycle and original function chaining

Hooks on actor and MagicTarget vtables were installed gradually through periodic high-process actor scans.

The implementation stored the original function pointer per vtable plus a fallback original pointer. `MagicTarget::AddTarget` was installed after DataLoaded so it could forward to originals previously installed by other plugins, including a possible NOFF hook.

`Actor::HandleHealthDamage` used a slot chosen by runtime:

- SE 1.5.97: `0x104`.
- AE 1.6.x: `0x106`.

The runtime slot must always be verified against the correct CommonLibSSE-NG/runtime target before publishing a build for another runtime. (The AE value above was wrong; see 0.3.2.)

On New Game / load transitions, tracking state and diagnostic caches are reset. The original vtable pointer map is not cleared because the vtable patches are still active; clearing it could make the next install store the plugin's own thunk as the original and cause recursion.

## 5.8 Debug logging

MagicDamage debug mode added these log lines:

- `[MagicDamage] AddTarget`
- `[MagicDamage] AddTarget non-player`
- `[MagicDamage] ValueModifier update`
- `[MagicDamage] concentration tick suppressed`
- `[MagicDamage] probe`
- `[MagicDamage] lethal hit trigger`
- `[MagicDamage] vtables hooked`

The `probe` line was designed to show target, attacker, attackerCause, damage, HP, required damage threshold, ownership, context, candidate, CanStart status, lethal result, spell, effect, and damage source.

This helps tell apart:

1. Damage did not go through a monitored hook.
2. Damage was detected but ownership was not recognized.
3. Ownership was recognized but the target was invalid.
4. Damage did not pass the safety margin.
5. Slow motion was active or on cooldown.
6. Slow motion started successfully.

---

# 6. v0.3.1 — MSVC compile-time formatting fix

## 6.1 Reported error

The user's build stopped at:

```text
src/Hooks.cpp(353,34): error C7595
std::basic_format_string::basic_format_string: call to immediate function is not a constant expression
```

The offending call site was the `ValueModifierEffect::Update` log:

```cpp
"duration={:.3f}"
```

The argument passed was `effect->effectItem.duration`. In the CommonLib layout used by this project that field is the integer-backed `RE::FormID`, while the `.3f` precision needs a floating-point argument. MSVC 14.51's compile-time format check rejects it.

## 6.2 Fix

Before the logger call, the duration is now converted explicitly:

```cpp
const float durationSeconds =
    static_cast<float>(effect->effectItem.duration);
```

The logger then uses `durationSeconds` for `duration={:.3f}`.

This only fixes the logging argument type. It does not change damage calculation, DOT classification, hook order, or slow-motion behavior.

## 6.3 Package version

- CMake project version: `0.3.1`.
- vcpkg manifest version string: `0.3.1`.
- Startup log: `LethalSlowMo v0.3.1 magic-impact build loaded`.

---

# 7. v0.3.1 configuration summary

Default values in the bundled INI:

| Key | Default | Meaning |
|---|---:|---|
| `bEnableMelee` | `1` | Enable melee detection |
| `bEnableRanged` | `1` | Enable arrows / bolts |
| `bEnableMagic` | `1` | Enable magic |
| `bEnableBeam` | `0` | Experimental beam; off by default |
| `bOnlyHostile` | `1` | Hostile targets only |
| `bDebugLog` | `1` | Debug logging on |
| `bDifficultyOnMelee` | `1` | Difficulty multiplier on melee |
| `fTimeMultiplier` | `0.30` | Global game time during slow motion |
| `fMaxWaitSeconds` | `1.50` | Base wait limit |
| `fMaxProjectileSlowMoSeconds` | `8.00` | Slow motion limit for projectiles |
| `fTailSeconds` | `0.80` | Tail after target death |
| `fCooldownSeconds` | `4.00` | Cooldown between triggers |
| `fChance` | `1.00` | Trigger probability |
| `fSafetyMargin` | `1.00` | Melee lethal margin |
| `fRangedSafetyMargin` | `0.95` | Ranged lethal margin |
| `fMagicSafetyMargin` | `0.90` | Magic lethal margin |
| `fProjectileLeadTime` | `2.50` | Fallback trajectory horizon |
| `fHomingMaxETA` | `6.00` | ETA limit for target handle / homing |
| `fHomingFallbackAngleDegrees` | `55.00` | Fallback acquisition angle |
| `fProjectileETAPadding` | `1.25` | ETA padding |
| `fProjectileScanInterval` | `0.035` | Projectile scan interval, real seconds |
| `fProjectileImpactGraceSeconds` | `0.30` | Grace after target impact |
| `fProjectileHitRadiusMult` | `1.15` | Hit prediction radius multiplier |
| `fRangedDamageMultiplier` | `1.00` | Ranged damage calibration |
| `fMagicDamageMultiplier` | `1.00` | Magic damage calibration |
| `fMeleeReachMult` | `1.10` | Melee reach multiplier |
| `bUseDesiredTarget` | `1` | Use the engine target handle |
| `bUseActorCauseOwnership` | `1` | Use ActorCause for ownership |
| `bUseHomingFallback` | `1` | Enable homing-cone fallback |
| `bRequireProjectileLOS` | `1` | LOS for straight-line fallback |

These are package defaults. A user may have a different local INI that should be kept when updating.

---

# 8. Compatibility design and known limitations

## 8.1 Mods considered from the user's mod list

The mod list used during analysis includes, among others:

- True Directional Movement and TDM Target Fix.
- Precision and Precision Creatures.
- Ricochet — Arrow Physics Framework.
- NOFF — No Offensive Friendly Fire.
- Phalanx & Soulmass Magic.
- Radiant Bow.
- BFCO / BFCO NG.
- Combat Pathing Revolution.
- Sekiro Combat S.
- Time Control and Slow Time Edit.

## 8.2 Compatibility principles

The plugin does not edit:

- ESP/ESL records.
- Weapon records.
- Magic records.
- Projectile records.
- Animation behavior files.

Interaction is through SKSE/CommonLib hooks and reading runtime data. This reduces record-level conflicts but **does not guarantee universal compatibility**. Two plugins that overwrite the same vtable slot or engine function still have to chain each other.

## 8.3 TDM and custom homing limitations

`desiredTarget` is the strongest early prediction path when the aim system fills it. The homing-cone fallback is only a heuristic based on direction/velocity and actor candidates. It does not read the steering internals of all mods.

## 8.4 Custom magic entity limitations

The magic impact hooks widen detection coverage but do not guarantee all custom magic.

If a mod:

- Does not fill caster/shooter/ActorCause.
- Uses a non-actor proxy with no ownership reference.
- Changes Health through a path that skips the hooked functions.
- Uses a custom archetype that is not a recognized direct detrimental Health effect.
- Applies damage natively/by script without going through a magic effect.

then LethalSlowMo may still not see enough events to attribute the damage to the player.

## 8.5 DOT versus repeated collision pulses

Classification distinguishes sustained concentration effects from discrete fire-and-forget pulses using casting type, duration, and hook context. It is not perfect semantic proof. Some mods use effect duration for an entity's lifetime while the damage comes from collision pulses; others imitate pulse damage with a different implementation.

## 8.6 Global time multiplier

LethalSlowMo still changes the global time multiplier. Mods such as Time Control and Slow Time Edit can also affect global time. The plugin tries not to force the multiplier back to 1.0 if the global value has changed away from what the plugin set, but real interaction must be tested in game.

---

# 9. Runtime validation checklist (written for v0.3.1)

Suggested tests after building and installing:

1. Lethal melee, to make sure the old path has no regression.
2. A normal arrow at a weak enough target.
3. TDM homing arrow with target lock.
4. A normal magic missile.
5. TDM homing magic missile.
6. Greatblade Phalanx with high test damage.
7. Greatblade Phalanx with normal damage.
8. Fire Storm / Flame Tornado for repeated collision pulses.
9. Lightning Spheres for auto-targeted repeated projectile pulses.
10. Non-player caster / enemy magic, to make sure the player's slow motion is not triggered.
11. A clearly continuous concentration spell, to make sure it does not cause wrong repeated triggers.
12. Save/load or New Game, to make sure the hook lifecycle does not install a recursive thunk.
13. With Time Control / Slow Time Edit active, to check global multiplier conflicts.

## 9.1 Reading the log for Greatblade / custom magic (v0.3.1 log lines)

- No `[MagicDamage] probe` while enemy HP drops: the damage route probably skips the monitored hooks.
- `probe` with `playerOwned=false`: the ownership chain was not identified.
- `probe` with `playerOwned=true`, `candidate=false`: the target was rejected by the target filter.
- `probe` with `lethal=false`: delivered damage did not pass the safety margin.
- `probe` with `canStart=false`: slow motion active, cooldown, or the global time multiplier is being changed by another plugin.
- `lethal=true` and `canStart=true` but no `lethal hit trigger`: audit the `SlowMo::Start` path.
- `[MagicDamage] lethal hit trigger`: the damage-hit fallback started slow motion.

---

# 10. Final status of the v0.3.1 package

**Done in the source:**

- Ported the build configuration from VS2022 to VS2026.
- Fixed Windows macro compatibility.
- Kept the melee prediction system.
- Added early target-handle prediction for projectiles.
- Added ActorCause ownership.
- Added the magic missile homing-cone fallback.
- Added scan throttling and cleanup.
- Improved handling of target and non-target impacts.
- Added ETA-aware projectile slow motion and a duration limit.
- Added the optional SKSE Menu Framework page.
- Extended Settings INI load/save.
- Added MagicTarget / ValueModifier / Actor health-damage interception.
- Added context metadata and MagicDamage diagnostics.
- Kept the original vtable function maps on state reset.
- Fixed duration log formatting for MSVC 14.51.

**Could not yet be claimed done at that time:**

- The final v0.3.1 build had not been confirmed with the user's MSVC.
- The v0.3 magic-impact hooks had not been proven to catch Greatblade Phalanx.
- Fire Storm and Lightning Spheres had not been runtime tested.
- Real compatibility with every plugin that modifies the same hooks/vtables had not been verified.
- Early slow motion for all custom summoned entities was not guaranteed; some fallback paths only trigger on the actual lethal damage pulse.

---

*This changelog was compiled from the initial source project and the LethalSlowMo packages created during the development conversation. Untested runtime parts are explicitly marked as not validated.*
