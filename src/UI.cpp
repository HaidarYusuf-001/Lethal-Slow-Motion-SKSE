#include "UI.h"

#include "MenuAPI.h"
#include "Settings.h"

namespace
{
    constexpr int kOpenByDefault = 1 << 5;  // ImGuiTreeNodeFlags_DefaultOpen
    constexpr float kTooltipWidth = 420.0f;

    bool dirty = false;

    void MarkChanged(bool changed)
    {
        dirty = dirty || changed;
    }

    // Shows a tooltip while the previous widget is hovered.
    void Help(const char* a_help)
    {
        if (MenuAPI::fn.isItemHovered(0) && MenuAPI::fn.beginTooltip()) {
            MenuAPI::fn.pushTextWrapPos(kTooltipWidth);
            MenuAPI::fn.textUnformatted(a_help, nullptr);
            MenuAPI::fn.popTextWrapPos();
            MenuAPI::fn.endTooltip();
        }
    }

    void Text(const char* a_text) { MenuAPI::fn.textUnformatted(a_text, nullptr); }
    void Separator() { MenuAPI::fn.separator(); }

    bool Header(const char* a_label, const char* a_help, int a_flags = 0)
    {
        const bool open = MenuAPI::fn.collapsingHeader(a_label, a_flags);
        Help(a_help);
        return open;
    }

    void Checkbox(const char* a_label, bool& a_value, const char* a_help)
    {
        MarkChanged(MenuAPI::fn.checkbox(a_label, &a_value));
        Help(a_help);
    }

    bool SliderFloat(const char* a_label, float& a_value, float a_min, float a_max, const char* a_format,
        const char* a_help)
    {
        const bool changed = MenuAPI::fn.sliderFloat(a_label, &a_value, a_min, a_max, a_format, 0);
        Help(a_help);
        MarkChanged(changed);
        return changed;
    }

    // Settings shared by every kind of attack. a_id keeps the ImGui IDs unique.
    void DrawProfile(const char* a_id, Settings::Profile& a_profile, bool a_projectile)
    {
        const std::string id = std::string("##") + a_id;
        auto slider = [&](const char* a_label, float& a_value, float a_min, float a_max, const char* a_format,
                          const char* a_help) {
            return SliderFloat((a_label + id).c_str(), a_value, a_min, a_max, a_format, a_help);
        };

        slider("Game speed during slow motion", a_profile.timeMultiplier, 0.05f, 1.0f, "%.2fx",
            "How fast the game runs while slow motion is active.\n0.30x = 30% of normal speed. Lower is slower; 1.00x has no visible effect.");
        if (a_projectile) {
            slider("Minimum wait for the hit (s)", a_profile.maxWait, 0.2f, 15.0f, "%.2fs",
                "Slow motion waits at least this long (real seconds) for the shot to land before giving up. Long shots wait longer on their own, up to the limit under General.");
        } else {
            slider("Maximum wait for the hit (s)", a_profile.maxWait, 0.2f, 15.0f, "%.2fs",
                "If the enemy has not died after this many real seconds, slow motion ends. Raise it if slow motion stops before your swing lands.");
        }
        slider("Keep slow motion after the kill (s)", a_profile.tail, 0.0f, 4.0f, "%.2fs",
            "How long (real seconds) slow motion continues after the enemy dies.");
        float percent = a_profile.chance * 100.0f;
        if (slider("Chance to trigger", percent, 0.0f, 100.0f, "%.0f%%",
                "How often a deadly hit starts slow motion.\n100% = every time, 25% = about one in four.")) {
            a_profile.chance = percent / 100.0f;
        }
        slider("Also trigger below enemy HP", a_profile.healthThreshold, 0.0f, 100.0f, "%.0f%%",
            "Treat any hit as deadly when the enemy's health is at or below this percentage, even if the damage estimate says otherwise. 0% = off.\nExample: 30% triggers on every hit against an enemy with 30% health or less.");
    }

    void DrawTiming(const char* a_id, Settings::FlightTiming& a_timing)
    {
        const std::string id = std::string("##") + a_id;
        Checkbox(("Start time depends on distance" + id).c_str(), a_timing.adaptive,
            "On: close enemies get slow motion the moment you shoot; far enemies get it partway through the flight.\nOff: start by the time left before impact instead.");
        if (a_timing.adaptive) {
            SliderFloat(("Start instantly within (meters)" + id).c_str(), a_timing.nearDistance, 0.0f, 60.0f, "%.0f m",
                "Enemies this close or closer get slow motion as soon as the shot leaves you.\n1 meter is about 70 game units.");
            SliderFloat(("Far enemies: start at this point of the flight" + id).c_str(), a_timing.farStart, 0.0f, 90.0f, "%.0f%%",
                "For enemies farther than the distance above.\n50% = slow motion starts when the shot is halfway there. Higher starts closer to the enemy; 0% starts at launch.");
        } else {
            SliderFloat(("Start this long before impact (s)" + id).c_str(), a_timing.startETA, 0.1f, 12.0f, "%.2fs",
                "Slow motion starts when the shot is this many game seconds from hitting. 12.00 = start as soon as possible.");
        }
    }

    void DrawDelays(const char* a_id, Settings::SwingDelays& a_delays)
    {
        static const char* labels[Settings::kAttackTypes]{ "Light attack", "Power attack", "Sprint attack", "Jump attack", "Bash" };
        for (int type = 0; type < Settings::kAttackTypes; ++type) {
            const std::string label = std::string(labels[type]) + " delay (s)##" + a_id;
            SliderFloat(label.c_str(), a_delays[type], 0.0f, 1.5f, "%.2fs",
                "Waits this long after this kind of swing begins before slowing time. Raise it to slow down closer to impact. 0 = at once. Not used with Freeflow Combat.");
        }
    }

    void DrawWeaponDelays()
    {
        static const char* titles[Settings::kWeaponKinds]{ "Unarmed", "Daggers", "Swords", "War axes", "Maces", "Greatswords", "Battleaxes and warhammers" };
        for (int weapon = 0; weapon < Settings::kWeaponKinds; ++weapon) {
            const std::string id = Settings::kWeaponKindNames[weapon];
            auto& entry = Settings::current.weaponDelays[weapon];
            if (!Header((std::string("Delays: ") + titles[weapon] + "##Delay").c_str(), "Optional delays for this weapon type only.")) {
                continue;
            }
            Checkbox(("Use separate delays for this weapon##" + id).c_str(), entry.own,
                "On: the sliders below replace the delays for all weapons while you hold this weapon type.");
            if (entry.own) {
                DrawDelays(id.c_str(), entry.delay);
            }
        }
    }

    void __stdcall RenderSettings()
    {
        auto& c = Settings::current;
        MenuAPI::fn.pushTextWrapPos(0.0f);
        Text("Slow motion starts when your attack is expected to kill. Hover any option to see what it does. Ctrl+click a slider to type a value. Changes apply at once; press Save settings to keep them.");
        MenuAPI::fn.popTextWrapPos();
        Separator();

        if (Header("What can trigger slow motion", "Turn each kind of attack on or off.", kOpenByDefault)) {
            Checkbox("Melee attacks", c.enableMelee,
                "Weapon and unarmed swings, in both first and third person.");
            Checkbox("Arrows and bolts", c.enableRanged,
                "Shots from bows and crossbows.");
            Checkbox("Magic missiles", c.enableMagic,
                "Spells that fly at the enemy, plus confirmed kills by your other instant magic hits. Runes, cloaks and damage over time never trigger.");
            Checkbox("Beam spells (experimental)", c.enableBeam,
                "Also predict beam-type spells. Only works while Magic missiles is on. May trigger at the wrong moment.");
            Checkbox("Only against hostile enemies", c.onlyHostile,
                "On: slow motion only for actors who are hostile to you.\nOff: any valid actor counts, including neutral ones.");
        }

        if (Header("Melee - First person", "Used for melee attacks while the camera is in first person.")) {
            DrawProfile("Melee1st", c.meleeFirst, false);
            SliderFloat("Delay after the swing starts (s)##Melee1st", c.meleeFirstStartDelay, 0.0f, 1.5f, "%.2fs",
                "Waits this long after the swing begins before slowing time. Raise it to slow down closer to the moment of impact. 0 = at once.");
        }
        if (Header("Melee - Third person", "Used for melee attacks while the camera is in third person.")) {
            DrawProfile("Melee3rd", c.meleeThird, false);
            Text("Delay after the swing starts, all weapons:");
            DrawDelays("All", c.meleeThirdDelay);
            DrawWeaponDelays();
        }
        if (Header("Ranged - Arrows and bolts", "Slow motion settings for bows and crossbows.")) {
            DrawProfile("Ranged", c.ranged, true);
            DrawTiming("Ranged", c.rangedTiming);
        }
        if (Header("Magic", "Slow motion settings for spells.")) {
            DrawProfile("Magic", c.magic, true);
            DrawTiming("Magic", c.magicTiming);
        }

        if (Header("General", "Limits shared by all kinds of attack.")) {
            Checkbox("Only the last enemy", c.onlyLastEnemy,
                "Slow motion only when no other enemy is still fighting you nearby. Enemies who have not noticed you do not count.");
            Checkbox("Slow motion during killmoves", c.slowOnKillmove,
                "Slows your own killmoves. The camera stays with the game's killmove camera.");
            if (c.slowOnKillmove) {
                SliderFloat("Killmove speed", c.killmoveSpeed, 0.1f, 1.0f, "%.2fx", "Game speed while a killmove plays.");
            }
            SliderFloat("Cooldown between slow motions (s)", c.cooldown, 0.0f, 15.0f, "%.2fs",
                "After slow motion ends, it cannot start again for this many real seconds. 0 = no cooldown.");
            SliderFloat("Longest slow motion for shots (s)", c.maxProjectileSlowMo, 1.0f, 30.0f, "%.1fs",
                "Upper limit (real seconds) for arrows and spells, so a very long shot cannot keep the game slowed for too long.");
        }

        if (Header("Atmosphere", "Optional feel while slow motion is active. Works with any combat setup.", kOpenByDefault)) {
            Checkbox("The world goes quiet", c.worldQuiet,
                "Other sounds fade while time is slow. Melee keeps the blades; arrows keep the arrow and wind; magic keeps the spell.");
            if (c.worldQuiet) {
                SliderFloat("How quiet", c.quietStrength, 0.0f, 1.0f, "%.2f",
                    "How far the other sounds fade. 1.00 = silent, only the sounds in focus remain.");
            }
            SliderFloat("Magic: quiet everything but the spell", c.magicOthersQuiet, 0.0f, 1.0f, "%.2f",
                "Wind, ambience, voices and music during magic slow motion. 0 = off.");
            SliderFloat("Boost the sounds in focus", c.focusBoost, 0.0f, 2.0f, "%.2f",
                "Extra volume during slow motion for what you should hear: blades for melee, the arrow and wind for ranged, the spell for magic. 0.50 = 50% louder.");
            Checkbox("Dark edges", c.darkEdges,
                "The edges of the picture go dark while time is slow. Needs SKSE Menu Framework.");
            if (c.darkEdges) {
                SliderFloat("How dark", c.edgeStrength, 0.0f, 1.0f, "%.2f",
                    "Darkness of the corners.");
            }
        }

        if (Header("Experimental", "New features that may not suit every setup. All off by default.")) {
            Checkbox("Cinematic camera", c.cinematicCamera,
                "A camera shot of the lethal blow during slow motion. Third person only. Your camera returns when slow motion ends.");
            if (c.cinematicCamera) {
                Checkbox("Camera for third person melee", c.cameraMelee, "Shows both fighters from a chosen angle.");
                Checkbox("Camera for arrows and bolts", c.cameraRanged, "Cinematic angles on the victim, also from first person.");
                Checkbox("Camera for magic", c.cameraMagic, "Cinematic angles on the victim, also from first person.");
                Checkbox("Ride behind arrows and spells", c.cameraFollow,
                    "A close flight shot before the impact.");
                SliderFloat("Melee close-ups", c.cameraCloseUps, 0.0f, 1.0f, "%.2f",
                    "Share of melee shots that go close on the weapon and the hit, upper body only. 0 = always full bodies.");
                SliderFloat("How often", c.cameraChance, 0.0f, 1.0f, "%.2f", "Share of slow motions that get a camera shot. 1.00 = every one.");
            }
            Checkbox("Letterbox", c.letterbox, "Black bars at the top and bottom during slow motion. Needs SKSE Menu Framework.");
            if (c.letterbox) {
                SliderFloat("Bar height", c.letterboxSize, 0.03f, 0.20f, "%.2f", "Height of each bar as a share of the screen.");
                SliderFloat("Extra bottom bar", c.letterboxBottom, 0.0f, 0.20f, "%.3f",
                    "Only if the bottom bar looks thinner than the top one on your screen: makes it taller.");
            }
            if (c.letterbox) {
                Checkbox("Letterbox also in first person melee", c.letterboxFirstPerson, "Uncheck to keep the full picture in first person melee.");
            }
            Checkbox("Hide the HUD", c.hideHud,
                "Hides the game's HUD and HUD mods during slow motion. Overlays drawn outside the game's menu system may stay.");
            if (c.hideHud) {
                Checkbox("Hide the HUD also in first person melee", c.hideHudFirstPerson, "Uncheck to keep the HUD in first person melee.");
            }
        }

        if (Header("Changing speed (optional)", "Game speed follows a curve instead of one fixed value.")) {
            Checkbox("Dynamic slow motion speed", c.dynamicSpeed,
                "Eases in, gets slower as the hit approaches and eases out. Each attack type's game speed is the slowest point.");
            if (c.dynamicSpeed) {
                SliderFloat("Speed at the start: melee", c.dynamicStartSpeed, 0.1f, 1.0f, "%.2fx", "Never slower than the attack type's own speed.");
                SliderFloat("Speed at the start: arrows and magic", c.dynamicStartSpeedRanged, 0.05f, 1.0f, "%.2fx",
                    "Their flight is short, so a low value here keeps them from feeling fast.");
                SliderFloat("Ease in (s)", c.dynamicRampIn, 0.0f, 1.0f, "%.2fs", "From normal speed to the start speed.");
                SliderFloat("Ease out (s)", c.dynamicRampOut, 0.0f, 1.5f, "%.2fs", "Back to normal speed at the end.");
                SliderFloat("Time to reach the slowest (s)", c.dynamicApproach, 0.1f, 3.0f, "%.2fs",
                    "Real seconds from the start speed to the attack type's speed. The start speed must be above that speed to see a curve.");
                SliderFloat("Curve", c.dynamicCurve, 0.5f, 4.0f, "%.1f", "1 = slows evenly. Higher = stays faster and drops just before the hit.");
            }
        }

        if (Header("Compatibility", "How the mod behaves together with other combat mods.", kOpenByDefault)) {
            Checkbox("No slow motion during killmoves and executions", c.skipSequences,
                "Never start slow motion, and return to normal speed at once, while you or your target are in a killmove, execution or other two-actor animation, or a kill camera.");
            Checkbox("Support custom combat mods (Freeflow Combat)", c.customCombatSupport,
                "For mods that play their own third person attacks. Their hits cannot be predicted, so slow motion starts at the moment your melee attack kills.\nLength is set by 'Keep slow motion after the kill' under Melee.");
            Checkbox("Freeflow: slow down from the attack button", c.startOnAttackPress,
                "Predicts the kill when you press attack, so slow motion covers the swing. The third person HP threshold applies; swing delays do not. If off, it starts only at the kill.");
            Checkbox("Freeflow: slow its attack animations at once", c.syncFreeflow,
                "Freeflow's own animations normally react to slow motion about 0.6 s late. This updates its animation speed in memory; no Freeflow file is changed. Turn off if you see animation glitches.");
            Checkbox("Freeflow: predict with its damage rules", c.freeflowDamageRules,
                "Freeflow can kill enemies that Skyrim's damage estimate would leave alive. This reads its INI and counts the same rules, so more kills are predicted on the button press.");
            SliderFloat("Freeflow: enemy search range (meters)", c.pressTargetRange, 2.0f, 10.0f, "%.1f m",
                "How far ahead to look for the enemy your swing will lunge at.");
        }

        if (Header("Kill prediction accuracy", "Adjust these if slow motion triggers on hits that do not kill, or misses hits that do.")) {
            SliderFloat("Melee: longest wait for the blade", c.meleeContactWait, 1.0f, 6.0f, "%.1f game s",
                "Counted in game time, so it suits every slow motion speed. A hit or the death ends the wait sooner. 'Max wait' is not used for melee swings.");
            SliderFloat("Melee: never longer than", c.longestMelee, 2.0f, 15.0f, "%.1fs",
                "Real seconds. A safety limit so a swing's slow motion cannot get stuck.");
            Checkbox("Melee: learn on-hit damage", c.learnOnHitDamage,
                "Measures the extra damage your weapon hits deal through spells (perks, damage mods) and counts it after a few hits.");
            Checkbox("Melee: slow down at unpredicted kills", c.slowOnMissedKill,
                "If a swing kills without having been predicted, slow motion starts at that moment. Needs custom combat support.");
            Checkbox("Melee: make predicted hits kill", c.guaranteeKill,
                "Off by default: changes combat. If a predicted blow lands and the enemy survives, it dies anyway, like in a killmove. Misses and blocks do not kill.");
            const char* margin =
                "How much estimated damage counts as deadly, compared with the enemy's current health.\n1.00x = damage must equal their health. Higher = fewer false triggers. Lower = fewer missed kills.";
            SliderFloat("Melee: damage needed (x enemy HP)", c.safetyMargin, 0.5f, 2.0f, "%.2fx", margin);
            SliderFloat("Arrows: damage needed (x enemy HP)", c.rangedSafetyMargin, 0.5f, 2.0f, "%.2fx", margin);
            SliderFloat("Magic: damage needed (x enemy HP)", c.magicSafetyMargin, 0.5f, 2.0f, "%.2fx", margin);
            SliderFloat("Arrow damage correction", c.rangedDamageMultiplier, 0.5f, 2.0f, "%.2fx",
                "Multiplies the estimated arrow damage. Raise it if perks or mods make your arrows hit harder than predicted.");
            SliderFloat("Magic damage correction", c.magicDamageMultiplier, 0.5f, 2.0f, "%.2fx",
                "Multiplies the estimated spell damage. Raise it if perks or mods make your spells hit harder than predicted.");
            SliderFloat("Melee reach correction", c.meleeReachMult, 0.5f, 2.5f, "%.2fx",
                "Multiplies your weapon's reach when looking for the enemy you are about to hit. Raise it if long swings are missed.");
            Checkbox("Apply difficulty to melee damage", c.difficultyOnMelee,
                "Include the game difficulty in the melee damage estimate. Turn off only if a mod makes melee predictions consistently too low on high difficulty.");
        }

        if (Header("Advanced: projectile tracking", "How arrows and spells are matched to an enemy. The defaults suit most setups.")) {
            Checkbox("Follow the game's homing target", c.useDesiredTarget,
                "Use the target the game has assigned to the projectile, for example by True Directional Movement target lock or predictive aim.");
            Checkbox("Include auto-cast spells", c.useActorCauseOwnership,
                "Also count projectiles fired by a helper object on your behalf, when the game records you as the cause.");
            Checkbox("Guess the target of homing spells", c.useHomingFallback,
                "If a magic missile has no assigned target, pick a likely enemy in front of it.");
            SliderFloat("Homing guess angle", c.homingFallbackAngleDegrees, 10.0f, 85.0f, "%.0f deg",
                "How far off the flight direction an enemy may be and still be guessed as the target. Wider catches stronger homing but may pick the wrong enemy.");
            Checkbox("Require a clear path (straight shots)", c.requireProjectileLOS,
                "Do not trigger if something blocks the straight line to the enemy. Homing shots skip this check.");
            SliderFloat("Look-ahead for straight shots (s)", c.projectileLeadTime, 0.05f, 5.0f, "%.2fs",
                "How many seconds of straight flight are checked for an enemy in the way.");
            SliderFloat("Look-ahead for homing shots (s)", c.homingMaxETA, 0.2f, 12.0f, "%.2fs",
                "Ignore an assigned or guessed target while the shot is more than this many seconds away from it.");
            SliderFloat("Extra wait for curved flights", c.projectileETAPadding, 1.0f, 2.0f, "%.2fx",
                "Multiplies the expected flight time, so homing curves and moving enemies do not end slow motion too early.");
            SliderFloat("Time between target checks (s)", c.projectileScanInterval, 0.01f, 0.20f, "%.3fs",
                "How often each flying projectile is checked. Higher uses less CPU but reacts later.");
            SliderFloat("Aim tolerance (hitbox size)", c.projectileHitRadiusMult, 0.5f, 3.0f, "%.2fx",
                "Size of the enemy used to predict a hit. Larger counts near misses as hits.");
            SliderFloat("Wait after impact (s)", c.projectileImpactGrace, 0.05f, 1.5f, "%.2fs",
                "If the shot hits but the enemy survives, end slow motion after this long.");
            Checkbox("Write debug log", c.debugLog,
                "Record every trigger in LethalSlowMo.log. Useful for tuning; turn off for normal play.");
        }

        Separator();
        Text(dirty ? "You have unsaved changes" : "No unsaved changes");
        if (MenuAPI::fn.button("Save settings", MenuAPI::Vec2{ 0.0f, 0.0f })) {
            if (Settings::Save()) {
                dirty = false;
            }
        }
        Help("Write the current settings to Data/SKSE/Plugins/LethalSlowMo_User.ini. They are kept after you quit, and updating the mod does not replace this file.");
    }
}

namespace UI
{
    void Register()
    {
        if (!MenuAPI::Load()) {
            return;
        }
        MenuAPI::fn.addSectionItem("LethalSlowMo/Settings", RenderSettings);
        logger::info("SKSE Menu Framework page registered: LethalSlowMo > Settings");
    }
}
