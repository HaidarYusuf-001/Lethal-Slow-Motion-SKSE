# LethalSlowMo v0.3.2 (VS2026)

Native SKSE plugin for Skyrim SE/AE. It predicts whether a player melee attack or player-owned arrow/magic projectile is likely to kill a hostile target, then applies cinematic global slow motion.

## What changed in this build

v0.3.2 fixes the v0.3.x crash (wrong `HandleHealthDamage` vtable slot) and makes the SKSE Menu Framework page always build. See [`CHANGELOG.md`](CHANGELOG.md).

## Build with Visual Studio 2026

Run from Developer PowerShell for VS2026:

```powershell
cmake --fresh --preset vs2026
cmake --build --preset release --parallel
```

## SKSE Menu Framework page

Always compiled in. Install the regular **SKSE Menu Framework** (3.x) mod; no SDK, ImGui package, or environment variable is needed to build.

## Runtime configuration

After installing the plugin, open SKSE Menu Framework -> LethalSlowMo -> Settings. Changes apply immediately; press **Save settings** to persist them to `Data/SKSE/Plugins/LethalSlowMo.ini`.

The settings of greatest interest for TDM/homing and auto-cast projectiles are:

- `Use engine desired target`: evaluates the projectile's engine target handle early. Keep this enabled with TDM target-lock homing/predictive aim.
- `Accept player ActorCause ownership`: also accepts a projectile if the engine's ActorCause records the player as the original responsible actor, even when a proxy is listed as the immediate shooter. This is the auto-cast compatibility path; it cannot help mods that omit both player shooter and player ActorCause metadata.
- `Homing maximum ETA`: maximum estimated game-time flight time accepted for early trigger.
- `Use homing-cone fallback`: for magic missiles with player ownership metadata but no `desiredTarget`, look for a plausible hostile target in the projectile's forward steering cone. Increase the acquisition angle for stronger steering, or reduce it if false triggers occur.
- `Projectile ETA padding`: extends the calculated flight estimate to account for homing curvature and target movement.
- `Maximum projectile slow-mo`: maximum real-time duration for a projectile-triggered slow motion. It is separate from melee and prevents very distant targets from holding slow motion excessively long.
- `Fallback trajectory horizon`: prediction window for projectiles without an engine target handle.
- `Require clear line of sight`: applied only to fallback straight-line prediction. It is intentionally bypassed for explicit engine targets because TDM homing can curve around obstacles; an actual impact on the predicted target still validates the target hit.
- Separate ranged/magic safety margins and damage multipliers. The distributed defaults are slightly more permissive for ranged and magic than melee to reduce false negatives; tune them upward if false triggers occur.

## Compatibility notes

The plugin does not edit ESP records, animation files, weapon records, magic records, or projectile records. Normal `ArrowProjectile`, `MissileProjectile`, and optional `BeamProjectile` prediction remains the early-trigger path. A second path hooks `ModifyActorValue` on the value-modifier effect classes. It records player-owned magic hits and starts slow motion on the next frame only if the victim actually died. Concentration, constant effects, late damage-over-time ticks, cloak spells and rune (lobber) explosion enchantments are ignored. Damage applied directly by a script (not through a magic effect) is not seen by this path.

The homing-cone fallback remains only a target-acquisition guess, not a simulation of another mod's steering algorithm. It will not reliably predict custom hit-scan implementations or projectile classes with no usable target/ownership metadata. For custom repeated-hit entities the new impact path triggers at a lethal damage pulse, not necessarily at the moment the entity is first launched.

The active modlist supplied for analysis contains True Directional Movement, Precision, Ricochet, NOFF, several custom magic packs (including Phalanx & Soulmass Magic and Radiant Bow), BFCO/BFCO NG, Time Control, and Slow Time Edit. The plugin is deliberately low-intrusion: it does not patch their records or animation data. Ricochet is not specially simulated; non-target impacts are no longer treated as confirmed misses for a projectile whose slow motion was already started, and the projectile's current velocity is re-evaluated after the bounce. A projectile that has already registered an impact before the plugin can identify a lethal target is deliberately not allowed to start a late slow motion. Global-time effects from Time Control / Slow Time Edit can still compete with the plugin's global time multiplier, so test those integrations in-game.

## Important limits

Damage prediction is still an estimate. The engine applies some weapon perks, sneak bonuses, spell-specific scripted logic, enchantments, poisons, and custom magic effects at different points in the hit pipeline. The per-category margins/multipliers let you calibrate false negatives versus false positives, but the plugin cannot guarantee that every predicted lethal hit will kill without observing the real hit.


## Magic impact diagnostics

With `bDebugLog=1`, check `LethalSlowMo.log` (in `Documents/My Games/Skyrim Special Edition/SKSE/`):

- `[MagicImpact] hook terpasang`: hooks installed.
- `[MagicImpact] hit`: a player-owned magic hit on a valid target was recorded.
- `[MagicImpact] kill terkonfirmasi`: that victim died and slow motion started.
