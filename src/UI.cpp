#include "UI.h"

#include "MenuAPI.h"
#include "Settings.h"

namespace
{
    bool dirty = false;

    void MarkChanged(bool changed)
    {
        dirty = dirty || changed;
    }

    void Text(const char* a_text) { MenuAPI::fn.textUnformatted(a_text, nullptr); }
    void Separator() { MenuAPI::fn.separator(); }
    bool Checkbox(const char* a_label, bool* a_value) { return MenuAPI::fn.checkbox(a_label, a_value); }

    bool SliderFloat(const char* a_label, float* a_value, float a_min, float a_max, const char* a_format)
    {
        return MenuAPI::fn.sliderFloat(a_label, a_value, a_min, a_max, a_format, 0);
    }

    void __stdcall RenderSettings()
    {
        auto& c = Settings::current;
        MenuAPI::fn.pushTextWrapPos(0.0f);
        Text("Lethal slow motion triggers when the estimated hit is lethal. Projectile tracking uses the engine target handle when available (including TDM-style homing). Changes apply immediately; use Save to persist them.");
        MenuAPI::fn.popTextWrapPos();
        Separator();

        Text("Attack categories");
        MarkChanged(Checkbox("Melee attacks", &c.enableMelee));
        MarkChanged(Checkbox("Arrows / bolts", &c.enableRanged));
        MarkChanged(Checkbox("Magic missiles", &c.enableMagic));
        MarkChanged(Checkbox("Beam projectiles (experimental)", &c.enableBeam));
        MarkChanged(Checkbox("Only hostile targets", &c.onlyHostile));

        Separator();
        Text("Slow motion");
        MarkChanged(SliderFloat("Time multiplier", &c.timeMultiplier, 0.05f, 1.0f, "%.2fx"));
        MarkChanged(SliderFloat("Minimum wait (real seconds)", &c.maxWait, 0.2f, 15.0f, "%.2fs"));
        MarkChanged(SliderFloat("Maximum projectile slow-mo (real seconds)", &c.maxProjectileSlowMo, 1.0f, 30.0f, "%.1fs"));
        MarkChanged(SliderFloat("Tail after kill (real seconds)", &c.tail, 0.0f, 4.0f, "%.2fs"));
        MarkChanged(SliderFloat("Cooldown (real seconds)", &c.cooldown, 0.0f, 15.0f, "%.2fs"));
        float chancePercent = c.chance * 100.0f;
        if (SliderFloat("Trigger chance", &chancePercent, 0.0f, 100.0f, "%.0f%%")) {
            c.chance = chancePercent / 100.0f;
            dirty = true;
        }

        Separator();
        Text("Lethal prediction");
        MarkChanged(SliderFloat("Melee safety margin", &c.safetyMargin, 0.5f, 2.0f, "%.2fx"));
        MarkChanged(SliderFloat("Ranged safety margin", &c.rangedSafetyMargin, 0.5f, 2.0f, "%.2fx"));
        MarkChanged(SliderFloat("Magic safety margin", &c.magicSafetyMargin, 0.5f, 2.0f, "%.2fx"));
        MarkChanged(SliderFloat("Ranged damage estimate", &c.rangedDamageMultiplier, 0.5f, 2.0f, "%.2fx"));
        MarkChanged(SliderFloat("Magic damage estimate", &c.magicDamageMultiplier, 0.5f, 2.0f, "%.2fx"));
        MarkChanged(SliderFloat("Melee reach multiplier", &c.meleeReachMult, 0.5f, 2.5f, "%.2fx"));

        Separator();
        Text("Projectile tracking");
        MarkChanged(Checkbox("Use engine desired target (TDM / homing)", &c.useDesiredTarget));
        MarkChanged(Checkbox("Accept player ActorCause ownership (auto-cast)", &c.useActorCauseOwnership));
        MarkChanged(Checkbox("Use homing-cone fallback for magic missiles", &c.useHomingFallback));
        MarkChanged(SliderFloat("Homing fallback acquisition angle", &c.homingFallbackAngleDegrees, 10.0f, 85.0f, "%.0f deg"));
        MarkChanged(Checkbox("Require clear line of sight (linear fallback only)", &c.requireProjectileLOS));
        MarkChanged(SliderFloat("Fallback trajectory horizon", &c.projectileLeadTime, 0.05f, 5.0f, "%.2fs"));
        MarkChanged(SliderFloat("Homing maximum ETA", &c.homingMaxETA, 0.2f, 12.0f, "%.2fs"));
        MarkChanged(SliderFloat("Projectile ETA padding", &c.projectileETAPadding, 1.0f, 2.0f, "%.2fx"));
        MarkChanged(SliderFloat("Projectile scan interval", &c.projectileScanInterval, 0.01f, 0.20f, "%.3fs"));
        MarkChanged(SliderFloat("Hitbox prediction radius", &c.projectileHitRadiusMult, 0.5f, 3.0f, "%.2fx"));
        MarkChanged(SliderFloat("Impact grace period", &c.projectileImpactGrace, 0.05f, 1.5f, "%.2fs"));
        MarkChanged(Checkbox("Debug logging", &c.debugLog));

        Separator();
        if (dirty) {
            Text("Unsaved changes");
        } else {
            Text("Settings saved");
        }
        if (MenuAPI::fn.button("Save settings", MenuAPI::Vec2{ 0.0f, 0.0f })) {
            if (Settings::Save()) {
                dirty = false;
            }
        }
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
        logger::info("Halaman SKSE Menu Framework terdaftar: LethalSlowMo > Settings");
    }
}
