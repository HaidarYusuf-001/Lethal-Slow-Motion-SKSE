#include "Settings.h"

namespace Settings
{
    namespace
    {
        constexpr std::string_view kIniPath = "Data/SKSE/Plugins/LethalSlowMo.ini";

        std::string Trim(const std::string& s)
        {
            const auto first = s.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) {
                return {};
            }
            const auto last = s.find_last_not_of(" \t\r\n");
            return s.substr(first, last - first + 1);
        }

        void Apply(const std::string& key, float v)
        {
            auto& c = current;
            if (key == "bEnableMelee") c.enableMelee = v != 0.0f;
            else if (key == "bEnableRanged") c.enableRanged = v != 0.0f;
            else if (key == "bEnableMagic") c.enableMagic = v != 0.0f;
            else if (key == "bEnableBeam") c.enableBeam = v != 0.0f;
            else if (key == "bOnlyHostile") c.onlyHostile = v != 0.0f;
            else if (key == "bDebugLog") c.debugLog = v != 0.0f;
            else if (key == "bDifficultyOnMelee") c.difficultyOnMelee = v != 0.0f;
            else if (key == "bUseDesiredTarget") c.useDesiredTarget = v != 0.0f;
            else if (key == "bUseActorCauseOwnership") c.useActorCauseOwnership = v != 0.0f;
            else if (key == "bUseHomingFallback") c.useHomingFallback = v != 0.0f;
            else if (key == "bRequireProjectileLOS") c.requireProjectileLOS = v != 0.0f;
            else if (key == "fTimeMultiplier") c.timeMultiplier = std::clamp(v, 0.05f, 1.0f);
            else if (key == "fMaxWaitSeconds") c.maxWait = std::clamp(v, 0.2f, 15.0f);
            else if (key == "fMaxProjectileSlowMoSeconds") c.maxProjectileSlowMo = std::clamp(v, 1.0f, 30.0f);
            else if (key == "fTailSeconds") c.tail = std::clamp(v, 0.0f, 10.0f);
            else if (key == "fCooldownSeconds") c.cooldown = std::clamp(v, 0.0f, 30.0f);
            else if (key == "fChance") c.chance = std::clamp(v, 0.0f, 1.0f);
            else if (key == "fSafetyMargin") c.safetyMargin = std::clamp(v, 0.5f, 2.5f);
            else if (key == "fRangedSafetyMargin") c.rangedSafetyMargin = std::clamp(v, 0.5f, 2.5f);
            else if (key == "fMagicSafetyMargin") c.magicSafetyMargin = std::clamp(v, 0.5f, 2.5f);
            else if (key == "fProjectileLeadTime") c.projectileLeadTime = std::clamp(v, 0.05f, 5.0f);
            else if (key == "fHomingMaxETA") c.homingMaxETA = std::clamp(v, 0.2f, 12.0f);
            else if (key == "fHomingFallbackAngleDegrees") c.homingFallbackAngleDegrees = std::clamp(v, 10.0f, 85.0f);
            else if (key == "fProjectileETAPadding") c.projectileETAPadding = std::clamp(v, 1.0f, 2.0f);
            else if (key == "fProjectileScanInterval") c.projectileScanInterval = std::clamp(v, 0.01f, 0.20f);
            else if (key == "fProjectileImpactGraceSeconds") c.projectileImpactGrace = std::clamp(v, 0.05f, 1.5f);
            else if (key == "fProjectileHitRadiusMult") c.projectileHitRadiusMult = std::clamp(v, 0.5f, 3.0f);
            else if (key == "fRangedDamageMultiplier") c.rangedDamageMultiplier = std::clamp(v, 0.25f, 3.0f);
            else if (key == "fMagicDamageMultiplier") c.magicDamageMultiplier = std::clamp(v, 0.25f, 3.0f);
            else if (key == "fMeleeReachMult") c.meleeReachMult = std::clamp(v, 0.5f, 2.5f);
        }
    }

    void Load()
    {
        current = Data{};
        std::ifstream file{ std::string(kIniPath) };
        if (!file) {
            logger::warn("INI tidak ditemukan, memakai nilai default");
            return;
        }

        std::string line;
        while (std::getline(file, line)) {
            const auto comment = line.find_first_of(";#");
            if (comment != std::string::npos) {
                line.erase(comment);
            }
            line = Trim(line);
            const auto eq = line.find('=');
            if (eq == std::string::npos) {
                continue;
            }
            try {
                Apply(Trim(line.substr(0, eq)), std::stof(Trim(line.substr(eq + 1))));
            } catch (const std::exception&) {
                logger::warn("Baris INI tidak valid: {}", line);
            }
        }
        logger::info("LethalSlowMo settings loaded");
    }

    bool Save()
    {
        try {
            std::filesystem::create_directories("Data/SKSE/Plugins");
            std::ofstream file{ std::string(kIniPath), std::ios::trunc };
            if (!file) {
                logger::error("Gagal menulis {}", kIniPath);
                return false;
            }

            const auto& c = current;
            file << std::fixed << std::setprecision(3);
            file << "; LethalSlowMo - can also be edited in SKSE Menu Framework\n\n";
            file << "[General]\n"
                 << "bEnableMelee=" << c.enableMelee << '\n'
                 << "bEnableRanged=" << c.enableRanged << '\n'
                 << "bEnableMagic=" << c.enableMagic << '\n'
                 << "bEnableBeam=" << c.enableBeam << '\n'
                 << "bOnlyHostile=" << c.onlyHostile << '\n'
                 << "bDebugLog=" << c.debugLog << '\n'
                 << "bDifficultyOnMelee=" << c.difficultyOnMelee << '\n\n';

            file << "[SlowMotion]\n"
                 << "fTimeMultiplier=" << c.timeMultiplier << '\n'
                 << "fMaxWaitSeconds=" << c.maxWait << '\n'
                 << "fMaxProjectileSlowMoSeconds=" << c.maxProjectileSlowMo << '\n'
                 << "fTailSeconds=" << c.tail << '\n'
                 << "fCooldownSeconds=" << c.cooldown << '\n'
                 << "fChance=" << c.chance << "\n\n";

            file << "[Prediction]\n"
                 << "fSafetyMargin=" << c.safetyMargin << '\n'
                 << "fRangedSafetyMargin=" << c.rangedSafetyMargin << '\n'
                 << "fMagicSafetyMargin=" << c.magicSafetyMargin << '\n'
                 << "fProjectileLeadTime=" << c.projectileLeadTime << '\n'
                 << "fHomingMaxETA=" << c.homingMaxETA << '\n'
                 << "fHomingFallbackAngleDegrees=" << c.homingFallbackAngleDegrees << '\n'
                 << "fProjectileETAPadding=" << c.projectileETAPadding << '\n'
                 << "fProjectileScanInterval=" << c.projectileScanInterval << '\n'
                 << "fProjectileImpactGraceSeconds=" << c.projectileImpactGrace << '\n'
                 << "fProjectileHitRadiusMult=" << c.projectileHitRadiusMult << '\n'
                 << "fRangedDamageMultiplier=" << c.rangedDamageMultiplier << '\n'
                 << "fMagicDamageMultiplier=" << c.magicDamageMultiplier << '\n'
                 << "fMeleeReachMult=" << c.meleeReachMult << '\n'
                 << "bUseDesiredTarget=" << c.useDesiredTarget << '\n'
                 << "bUseActorCauseOwnership=" << c.useActorCauseOwnership << '\n'
                 << "bUseHomingFallback=" << c.useHomingFallback << '\n'
                 << "bRequireProjectileLOS=" << c.requireProjectileLOS << '\n';

            if (!file.good()) {
                logger::error("Gagal menyelesaikan penulisan INI");
                return false;
            }
            logger::info("LethalSlowMo settings saved");
            return true;
        } catch (const std::exception& e) {
            logger::error("Gagal menyimpan settings: {}", e.what());
            return false;
        }
    }
}
