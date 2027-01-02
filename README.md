# LethalSlowMo v0.18.0 (VS2026)

Native SKSE plugin for Skyrim SE/AE. It predicts whether a player melee attack or player-owned arrow/magic projectile is likely to kill a hostile target, then applies cinematic global slow motion.

## What changed in this build

- Extra on-hit damage from spells is learned and counted.
- Misses, dodges and blocks end a melee slow motion; it has a hard time limit.
- The changing speed curve runs in real time and logs what it did.
- Side shots for sprint attacks; less tight shots indoors.

## Tests

`tests/` holds checks for the shot picker. They need no game:

```
g++ -std=c++23 -Isrc tests/shots.cpp -o shots && ./shots
g++ -std=c++23 -Isrc tests/speed.cpp -o speed && ./speed
g++ -std=c++23 -Isrc tests/bonus.cpp -o bonus && ./bonus
```

With Freeflow Combat, the kill is predicted when the attack button is pressed (third person HP threshold and start delay apply). Keyboard-rebound power attack keys set inside Freeflow Combat are not seen; those kills start at contact.

Freeflow Combat's own animations normally follow a changed game speed after about 0.6 s. LethalSlowMo updates that animation speed in memory so they follow at once (`bFreeflowSyncAnimations`). This depends on Freeflow 1.0.0's memory layout; with a different version the log says the clock was not found and the delay remains.

## Third person swing delays

Each attack type (light, power, sprint, jump, bash) has its own delay, and each weapon type can override them. Attacks from other mods count by their power/bash/sprint/jump nature; a specific one can be tuned in the INI with `fDelay3P_Event_<animation event>` (the debug log prints the name). Freeflow Combat does not use these delays.

## Atmosphere (optional, off by default)

*The world goes quiet* fades everything except what the attack is about: blades for melee, the arrow and wind for ranged, the spell for magic. *Boost the sounds in focus* makes those louder. *Dark edges* darkens the corners.

## Experimental (off by default)

*Cinematic camera* (third person only): a side shot for melee; for arrows and spells a follow shot, then a shot at the target. It overrides only the final camera transform and FOV, so camera mods take over again when it ends. *Letterbox* adds black bars. *Hide the HUD* hides Scaleform menus, including most HUD mods.

## Installing or removing mid-save

Safe either way, with the game closed. The plugin has no ESP, scripts or save data; settings live in `LethalSlowMo_User.ini`.

Executions that are not two-actor (paired) animations cannot be detected.

See [`CHANGELOG.md`](CHANGELOG.md).

## Build with Visual Studio 2026

Run from Developer PowerShell for VS2026:

```powershell
cmake --fresh --preset vs2026
cmake --build --preset release --parallel
```

## SKSE Menu Framework page

Always compiled in. Install the regular **SKSE Menu Framework** (3.x) mod; no SDK, ImGui package, or environment variable is needed to build.

## Runtime configuration

After installing the plugin, open SKSE Menu Framework -> LethalSlowMo -> Settings. Changes apply immediately; press **Save settings** to persist them.

### Where settings are kept

Settings live in `Data/SKSE/Plugins/LethalSlowMo_User.ini`. The plugin creates it on first launch and the release package never contains it, so updates do not overwrite it. With Mod Organizer 2 it appears in **Overwrite** (keep it there, or move it into a separate mod of its own, not into this mod's folder). With Vortex or a manual install it is in the game's `Data` folder.

`LethalSlowMo.ini` from versions before 0.11.1 is still read, and copied into the user file on first launch. Updating by replacing the whole mod removes that old file, so **copy it and name the copy `LethalSlowMo_User.ini` before updating from an older version**. To reset to defaults, delete both files.

Hover any option to read what it does. The sections are:

- **What can trigger slow motion**: attack kinds and the hostile-only filter.
- **Melee - First person / Third person**: game speed, wait, linger after kill, chance, HP threshold, delay after the swing. The camera view at the moment of the swing decides which set is used.
- **Ranged** and **Magic**: the same options plus start timing. With *Start time depends on distance* on, enemies within *Start instantly within* get slow motion at launch; farther enemies get it once the projectile has covered the chosen percentage of the distance.
- **General**, **Kill prediction accuracy**, **Advanced: projectile tracking**.

INI files from older versions still load: `fMelee...` keys apply to both camera views, and unprefixed keys such as `fChance` apply to every profile.

## Compatibility notes

The plugin does not edit ESP records, animation files, weapon records, magic records, or projectile records. Normal `ArrowProjectile`, `MissileProjectile`, and optional `BeamProjectile` prediction remains the early-trigger path. A second path hooks `ModifyActorValue` on the value-modifier effect classes. It records player-owned magic hits and starts slow motion on the next frame only if the victim actually died. Concentration, constant effects, late damage-over-time ticks, cloak spells and rune (lobber) explosion enchantments are ignored. Damage applied directly by a script (not through a magic effect) is not seen by this path.

The homing-cone fallback remains only a target-acquisition guess, not a simulation of another mod's steering algorithm. It will not reliably predict custom hit-scan implementations or projectile classes with no usable target/ownership metadata. For custom repeated-hit entities the new impact path triggers at a lethal damage pulse, not necessarily at the moment the entity is first launched.

The active modlist supplied for analysis contains True Directional Movement, Precision, Ricochet, NOFF, several custom magic packs (including Phalanx & Soulmass Magic and Radiant Bow), BFCO/BFCO NG, Time Control, and Slow Time Edit. The plugin is deliberately low-intrusion: it does not patch their records or animation data. Ricochet is not specially simulated; non-target impacts are no longer treated as confirmed misses for a projectile whose slow motion was already started, and the projectile's current velocity is re-evaluated after the bounce. A projectile that has already registered an impact before the plugin can identify a lethal target is deliberately not allowed to start a late slow motion. Global-time effects from Time Control / Slow Time Edit can still compete with the plugin's global time multiplier, so test those integrations in-game.

## Important limits

Damage prediction is still an estimate. The engine applies some weapon perks, sneak bonuses, spell-specific scripted logic, enchantments, poisons, and custom magic effects at different points in the hit pipeline. The per-category margins/multipliers let you calibrate false negatives versus false positives, but the plugin cannot guarantee that every predicted lethal hit will kill without observing the real hit.


## Magic impact diagnostics

With `bDebugLog=1`, check `LethalSlowMo.log` (in `Documents/My Games/Skyrim Special Edition/SKSE/`):

- `[MagicImpact] hooks installed`: hooks installed.
- `[MagicImpact] hit`: a player-owned magic hit on a valid target was recorded.
- `[MagicImpact] kill confirmed`: that victim died and slow motion started.
