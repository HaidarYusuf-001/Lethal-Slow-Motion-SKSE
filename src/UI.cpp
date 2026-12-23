#include "UI.h"

#include "Settings.h"

#if LETHALSLOWMO_HAS_MENU_FRAMEWORK
#    include <imgui/imgui.h>
#    include <SKSEMenuFramework.h>

namespace
{
    bool dirty = false;

    void MarkChanged(bool changed)
    {
        dirty = dirty || changed;
    }

    void __stdcall RenderSettings()
    {
        auto& c = Settings::current;
        ImGui::TextWrapped("Lethal slow motion triggers when the estimated hit is lethal. Projectile tracking uses the engine target handle when available (including TDM-style homing). Changes apply immediately; use Save to persist them.");
        ImGui::Separator();

        ImGui::Text("Attack categories");
        MarkChanged(ImGui::Checkbox("Melee attacks", &c.enableMelee));
        MarkChanged(ImGui::Checkbox("Arrows / bolts", &c.enableRanged));
        MarkChanged(ImGui::Checkbox("Magic missiles", &c.enableMagic));
        MarkChanged(ImGui::Checkbox("Beam projectiles (experimental)", &c.enableBeam));
        MarkChanged(ImGui::Checkbox("Only hostile targets", &c.onlyHostile));

        ImGui::Separator();
        ImGui::Text("Slow motion");
        MarkChanged(ImGui::SliderFloat("Time multiplier", &c.timeMultiplier, 0.05f, 1.0f, "%.2fx"));
        MarkChanged(ImGui::SliderFloat("Minimum wait (real seconds)", &c.maxWait, 0.2f, 15.0f, "%.2fs"));
        MarkChanged(ImGui::SliderFloat("Maximum projectile slow-mo (real seconds)", &c.maxProjectileSlowMo, 1.0f, 30.0f, "%.1fs"));
        MarkChanged(ImGui::SliderFloat("Tail after kill (real seconds)", &c.tail, 0.0f, 4.0f, "%.2fs"));
        MarkChanged(ImGui::SliderFloat("Cooldown (real seconds)", &c.cooldown, 0.0f, 15.0f, "%.2fs"));
        float chancePercent = c.chance * 100.0f;
        if (ImGui::SliderFloat("Trigger chance", &chancePercent, 0.0f, 100.0f, "%.0f%%")) {
            c.chance = chancePercent / 100.0f;
            dirty = true;
        }

        ImGui::Separator();
        ImGui::Text("Lethal prediction");
        MarkChanged(ImGui::SliderFloat("Melee safety margin", &c.safetyMargin, 0.5f, 2.0f, "%.2fx"));
        MarkChanged(ImGui::SliderFloat("Ranged safety margin", &c.rangedSafetyMargin, 0.5f, 2.0f, "%.2fx"));
        MarkChanged(ImGui::SliderFloat("Magic safety margin", &c.magicSafetyMargin, 0.5f, 2.0f, "%.2fx"));
        MarkChanged(ImGui::SliderFloat("Ranged damage estimate", &c.rangedDamageMultiplier, 0.5f, 2.0f, "%.2fx"));
        MarkChanged(ImGui::SliderFloat("Magic damage estimate", &c.magicDamageMultiplier, 0.5f, 2.0f, "%.2fx"));
        MarkChanged(ImGui::SliderFloat("Melee reach multiplier", &c.meleeReachMult, 0.5f, 2.5f, "%.2fx"));

        ImGui::Separator();
        ImGui::Text("Projectile tracking");
        MarkChanged(ImGui::Checkbox("Use engine desired target (TDM / homing)", &c.useDesiredTarget));
        MarkChanged(ImGui::Checkbox("Accept player ActorCause ownership (auto-cast)", &c.useActorCauseOwnership));
        MarkChanged(ImGui::Checkbox("Use homing-cone fallback for magic missiles", &c.useHomingFallback));
        MarkChanged(ImGui::SliderFloat("Homing fallback acquisition angle", &c.homingFallbackAngleDegrees, 10.0f, 85.0f, "%.0f deg"));
        MarkChanged(ImGui::Checkbox("Require clear line of sight (linear fallback only)", &c.requireProjectileLOS));
        MarkChanged(ImGui::SliderFloat("Fallback trajectory horizon", &c.projectileLeadTime, 0.05f, 5.0f, "%.2fs"));
        MarkChanged(ImGui::SliderFloat("Homing maximum ETA", &c.homingMaxETA, 0.2f, 12.0f, "%.2fs"));
        MarkChanged(ImGui::SliderFloat("Projectile ETA padding", &c.projectileETAPadding, 1.0f, 2.0f, "%.2fx"));
        MarkChanged(ImGui::SliderFloat("Projectile scan interval", &c.projectileScanInterval, 0.01f, 0.20f, "%.3fs"));
        MarkChanged(ImGui::SliderFloat("Hitbox prediction radius", &c.projectileHitRadiusMult, 0.5f, 3.0f, "%.2fx"));
        MarkChanged(ImGui::SliderFloat("Impact grace period", &c.projectileImpactGrace, 0.05f, 1.5f, "%.2fs"));
        MarkChanged(ImGui::Checkbox("Debug logging", &c.debugLog));

        ImGui::Separator();
        if (dirty) {
            ImGui::TextUnformatted("Unsaved changes");
        } else {
            ImGui::TextUnformatted("Settings saved");
        }
        if (ImGui::Button("Save settings")) {
            if (Settings::Save()) {
                dirty = false;
            }
        }
    }
}
#endif

namespace UI
{
    void Register()
    {
#if LETHALSLOWMO_HAS_MENU_FRAMEWORK
        SKSEMenuFramework::SetSection("LethalSlowMo");
        SKSEMenuFramework::AddSectionItem("Settings", RenderSettings);
        logger::info("SKSE Menu Framework page registered");
#else
        logger::warn("SKSE Menu Framework UI tidak dikompilasi; gunakan LethalSlowMo.ini atau build dengan IMGUI_LIB_FOLDER dan SKYRIM_MODS_FOLDER");
#endif
    }
}
