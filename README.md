# LethalSlowMo (VS2026)

Native SKSE plugin for Skyrim SE/AE. It predicts whether a player melee attack or player-owned arrow/magic projectile is likely to kill a hostile target, then applies cinematic global slow motion.

## What changed in this build

- Keeps the existing melee animation-event prediction path.
- For player-owned arrows and magic missiles, reads `Projectile::GetProjectileRuntimeData().desiredTarget` when available. TDM explicitly writes this handle for player target-lock arrow/missile aim support; its homing mode then steers the projectile toward the retained target point. The plugin can therefore estimate lethality near projectile launch rather than waiting for the projectile to approach the target.
- Uses `ActorCause::actor` as an optional secondary ownership check for automatic/secondary projectiles whose immediate shooter is a proxy actor. This remains player-only; NPC/follower projectiles are not accepted just because they are hostile to the player.
- Falls back to a kinematic trajectory prediction when no desired target is set, with a longer configurable horizon and actor-motion lead.
- For magic missiles only, adds an optional homing-cone acquisition fallback. It is used only after linear contact prediction fails and no engine target handle is available; it scores hostile actors against the projectile's current forward vector and a lead-predicted target position. This improves support for auto-cast homing spells that do not publish `desiredTarget`, but it is intentionally a heuristic and can produce false positives when several actors are close to the launch direction.
- Uses separate ranged and magic lethality margins and damage-estimation multipliers so projectile tuning does not change melee behaviour.
- Throttles fallback projectile scans and expires per-projectile tracking records to avoid scanning the actor list on every projectile update.
- Tracks projectile impact notifications by the actual `ImpactData::collidee`. Only an impact on the predicted target starts the impact grace timer. Collisions with scenery or another actor do not immediately abort the prediction, so arrow ricochet systems can continue to be tracked after a bounce. The impact timer is latched once (it is not extended on every update frame).
- Adds an optional SKSE Menu Framework settings page. Without the SDK build paths, the plugin still builds and remains configurable through the INI.
- Caps the real-time hold for projectile slow motion independently of melee, so a distant homing target cannot keep global time slowed for an unbounded period. The cap is configurable.

## Build with Visual Studio 2026

Run from Developer PowerShell for VS2026:

```powershell
cmake --fresh --preset vs2026
cmake --build --preset release --parallel
```

## Enable the SKSE Menu Framework page

The runtime framework and the SDK used to compile against it are separate. Your MO2 modlist already contains SKSE Menu Framework, but CMake also needs the SDK's ImGui package and the framework mod folder.

1. Get the SDK from <https://github.com/Thiago099/SKSE-Menu-Framework-SDK>.
2. Set these environment variables in the same Developer PowerShell session. Adjust paths to your installation:

```powershell
$env:IMGUI_LIB_FOLDER = "C:\dev\SKSE-Menu-Framework-SDK\ImGui"
$env:SKYRIM_MODS_FOLDER = "D:\Modding\MO2\mods"
```

`SKYRIM_MODS_FOLDER` must contain the MO2 mod folders named `SKSE Menu Framework` and `SKSE Menu Framework DEV`. The Release build links to the regular `SKSE Menu Framework` import library and uses the DEV folder for the SDK header include path, following the SDK's documented CMake integration.

3. Reconfigure and build:

```powershell
cmake --fresh --preset vs2026
cmake --build --preset release --parallel
```

If those variables are absent, CMake warns that the in-game UI is disabled; the INI settings still work. Do not copy the DEV runtime DLL into a normal Release game profile. Use the regular framework mod for Release.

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

The plugin does not edit ESP records, animation files, weapon records, magic records, or projectile records. Its projectile path is generic for normal engine `ArrowProjectile`, `MissileProjectile`, and optional `BeamProjectile` updates. It does not hook trap/hazard/grenade or DOT delivery; direct magic damage is estimated only from instantaneous Health-damaging effects represented in the projectile spell (including direct Absorb Health). The homing-cone fallback is only a target-acquisition guess, not a simulation of another mod's steering algorithm. It will not reliably predict custom hit-scan implementations, scripted damage not represented in the spell's effects, projectiles with no `MagicItem` data, or projectiles whose shooter/ActorCause/target metadata are all replaced. Mods that replace the same engine vtable hook must chain it.

The active modlist supplied for analysis contains True Directional Movement, Precision, Ricochet, NOFF, several custom magic packs (including Phalanx & Soulmass Magic and Radiant Bow), BFCO/BFCO NG, Time Control, and Slow Time Edit. The plugin is deliberately low-intrusion: it does not patch their records or animation data. Ricochet is not specially simulated; non-target impacts are no longer treated as confirmed misses for a projectile whose slow motion was already started, and the projectile's current velocity is re-evaluated after the bounce. A projectile that has already registered an impact before the plugin can identify a lethal target is deliberately not allowed to start a late slow motion. Global-time effects from Time Control / Slow Time Edit can still compete with the plugin's global time multiplier, so test those integrations in-game.

## Important limits

Damage prediction is still an estimate. The engine applies some weapon perks, sneak bonuses, spell-specific scripted logic, enchantments, poisons, and custom magic effects at different points in the hit pipeline. The per-category margins/multipliers let you calibrate false negatives versus false positives, but the plugin cannot guarantee that every predicted lethal hit will kill without observing the real hit.
