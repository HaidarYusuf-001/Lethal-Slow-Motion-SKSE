#include "Settings.h"

namespace Settings
{
    namespace
    {
        // The player's settings live in a file the mod never ships, so an update
        // cannot overwrite them. The other file is where versions before 0.11.1
        // kept them; it is still read, and never written.
        constexpr std::string_view kUserPath = "Data/SKSE/Plugins/LethalSlowMo_User.ini";
        constexpr std::string_view kOldPath = "Data/SKSE/Plugins/LethalSlowMo.ini";

        std::string Trim(const std::string& s)
        {
            const auto first = s.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) {
                return {};
            }
            const auto last = s.find_last_not_of(" \t\r\n");
            return s.substr(first, last - first + 1);
        }

        struct ProfileKey
        {
            const char* suffix;
            float Profile::*field;
            float low;
            float high;
        };

        constexpr ProfileKey kProfileKeys[] = {
            { "TimeMultiplier", &Profile::timeMultiplier, 0.05f, 1.0f },
            { "MaxWaitSeconds", &Profile::maxWait, 0.2f, 15.0f },
            { "TailSeconds", &Profile::tail, 0.0f, 10.0f },
            { "Chance", &Profile::chance, 0.0f, 1.0f },
            { "HealthThresholdPercent", &Profile::healthThreshold, 0.0f, 100.0f },
        };

        // Key forms: "fRangedChance" sets one profile, "fMeleeChance" sets both
        // melee views (pre-0.5.0), "fChance" sets every profile (pre-0.4.0).
        bool ApplyProfile(const std::string& key, float v)
        {
            if (key.size() < 2 || key[0] != 'f') {
                return false;
            }
            const std::string_view name = std::string_view(key).substr(1);
            auto& c = current;
            for (const auto& entry : kProfileKeys) {
                const std::string_view suffix{ entry.suffix };
                const float value = std::clamp(v, entry.low, entry.high);
                if (name == suffix) {
                    c.meleeFirst.*entry.field = value;
                    c.meleeThird.*entry.field = value;
                    c.ranged.*entry.field = value;
                    c.magic.*entry.field = value;
                    return true;
                }
                if (!name.ends_with(suffix)) {
                    continue;
                }
                const auto prefix = name.substr(0, name.size() - suffix.size());
                if (prefix == "MeleeFirstPerson") c.meleeFirst.*entry.field = value;
                else if (prefix == "MeleeThirdPerson") c.meleeThird.*entry.field = value;
                else if (prefix == "Melee") c.meleeFirst.*entry.field = c.meleeThird.*entry.field = value;
                else if (prefix == "Ranged") c.ranged.*entry.field = value;
                else if (prefix == "Magic") c.magic.*entry.field = value;
                else continue;
                return true;
            }
            return false;
        }

        void WriteProfile(std::ofstream& a_file, const char* a_prefix, const Profile& a_profile)
        {
            for (const auto& entry : kProfileKeys) {
                a_file << 'f' << a_prefix << entry.suffix << '=' << a_profile.*entry.field << '\n';
            }
        }

        void WriteTiming(std::ofstream& a_file, const char* a_prefix, const FlightTiming& a_timing)
        {
            a_file << 'b' << a_prefix << "DistanceBasedStart=" << a_timing.adaptive << '\n'
                   << 'f' << a_prefix << "InstantDistanceMeters=" << a_timing.nearDistance << '\n'
                   << 'f' << a_prefix << "FarStartPercent=" << a_timing.farStart << '\n'
                   << 'f' << a_prefix << "StartETASeconds=" << a_timing.startETA << '\n';
        }

        // fDelay3P_<Attack>, b/fDelay3P_<Weapon>_<Own|Attack>, fDelay3P_Event_<name>
        bool ApplyDelay(const std::string& key, float v)
        {
            constexpr std::string_view kStem = "Delay3P_";
            if (key.size() < 2 || std::string_view(key).substr(1, kStem.size()) != kStem) {
                return false;
            }
            auto& c = current;
            const std::string rest = key.substr(1 + kStem.size());
            const float seconds = std::clamp(v, 0.0f, 1.5f);
            if (rest.starts_with("Event_")) {
                std::string name = rest.substr(6);
                std::transform(name.begin(), name.end(), name.begin(),
                    [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
                c.eventDelays[name] = seconds;
                return true;
            }
            for (int type = 0; type < kAttackTypes; ++type) {
                if (rest == kAttackTypeNames[type]) {
                    c.meleeThirdDelay[type] = seconds;
                    return true;
                }
            }
            for (int weapon = 0; weapon < kWeaponKinds; ++weapon) {
                const std::string prefix = std::string(kWeaponKindNames[weapon]) + '_';
                if (!rest.starts_with(prefix)) {
                    continue;
                }
                const std::string_view what = std::string_view(rest).substr(prefix.size());
                if (what == "Own") {
                    c.weaponDelays[weapon].own = v != 0.0f;
                }
                for (int type = 0; type < kAttackTypes; ++type) {
                    if (what == kAttackTypeNames[type]) {
                        c.weaponDelays[weapon].delay[type] = seconds;
                    }
                }
            }
            return true;
        }

        void WriteDelays(std::ofstream& a_file)
        {
            const auto& c = current;
            for (int type = 0; type < kAttackTypes; ++type) {
                a_file << "fDelay3P_" << kAttackTypeNames[type] << '=' << c.meleeThirdDelay[type] << '\n';
            }
            for (int weapon = 0; weapon < kWeaponKinds; ++weapon) {
                const auto* name = kWeaponKindNames[weapon];
                a_file << "bDelay3P_" << name << "_Own=" << c.weaponDelays[weapon].own << '\n';
                for (int type = 0; type < kAttackTypes; ++type) {
                    a_file << "fDelay3P_" << name << '_' << kAttackTypeNames[type] << '=' << c.weaponDelays[weapon].delay[type] << '\n';
                }
            }
            for (const auto& [name, seconds] : c.eventDelays) {
                a_file << "fDelay3P_Event_" << name << '=' << seconds << '\n';
            }
        }

        void Apply(const std::string& key, float v)
        {
            if (ApplyProfile(key, v) || ApplyDelay(key, v)) {
                return;
            }
            auto& c = current;
            if (key == "bEnableMelee") c.enableMelee = v != 0.0f;
            else if (key == "bEnableRanged") c.enableRanged = v != 0.0f;
            else if (key == "bEnableMagic") c.enableMagic = v != 0.0f;
            else if (key == "bEnableBeam") c.enableBeam = v != 0.0f;
            else if (key == "bOnlyHostile") c.onlyHostile = v != 0.0f;
            else if (key == "bDebugLog") c.debugLog = v != 0.0f;
            else if (key == "bDifficultyOnMelee") c.difficultyOnMelee = v != 0.0f;
            else if (key == "bNoSlowMoDuringKillmoves") c.skipSequences = v != 0.0f;
            else if (key == "bCustomCombatSupport") c.customCombatSupport = v != 0.0f;
            else if (key == "bFreeflowSyncAnimations") c.syncFreeflow = v != 0.0f;
            else if (key == "bDynamicSpeed") c.dynamicSpeed = v != 0.0f;
            else if (key == "fDynamicStartSpeed") c.dynamicStartSpeed = std::clamp(v, 0.1f, 1.0f);
            else if (key == "fDynamicStartSpeedRanged") c.dynamicStartSpeedRanged = std::clamp(v, 0.05f, 1.0f);
            else if (key == "bSlowMoOnKillmove") c.slowOnKillmove = v != 0.0f;
            else if (key == "fKillmoveSpeed") c.killmoveSpeed = std::clamp(v, 0.1f, 1.0f);
            else if (key == "bOnlyLastEnemy") c.onlyLastEnemy = v != 0.0f;
            else if (key == "fDynamicApproach") c.dynamicApproach = std::clamp(v, 0.1f, 3.0f);
            else if (key == "fLongestMeleeSlowMo") c.longestMelee = std::clamp(v, 2.0f, 15.0f);
            else if (key == "bLearnOnHitDamage") c.learnOnHitDamage = v != 0.0f;
            else if (key == "fDynamicRampIn") c.dynamicRampIn = std::clamp(v, 0.0f, 1.0f);
            else if (key == "fDynamicRampOut") c.dynamicRampOut = std::clamp(v, 0.0f, 1.5f);
            else if (key == "fDynamicCurve") c.dynamicCurve = std::clamp(v, 0.5f, 4.0f);
            else if (key == "fCameraCloseUps") c.cameraCloseUps = std::clamp(v, 0.0f, 1.0f);
            else if (key == "bLetterboxFirstPersonMelee") c.letterboxFirstPerson = v != 0.0f;
            else if (key == "bHideHudFirstPersonMelee") c.hideHudFirstPerson = v != 0.0f;
            else if (key == "fMeleeContactWait") c.meleeContactWait = std::clamp(v, 1.0f, 6.0f);
            else if (key == "bCameraFollowProjectile") c.cameraFollow = v != 0.0f;
            else if (key == "fMagicOthersQuiet") c.magicOthersQuiet = std::clamp(v, 0.0f, 1.0f);
            else if (key == "bSlowOnUnpredictedKill") c.slowOnMissedKill = v != 0.0f;
            else if (key == "bGuaranteeKill") c.guaranteeKill = v != 0.0f;
            else if (key == "bFreeflowDamageRules") c.freeflowDamageRules = v != 0.0f;
            else if (key == "fFocusBoost") c.focusBoost = std::clamp(v, 0.0f, 2.0f);
            else if (key == "bCinematicCamera") c.cinematicCamera = v != 0.0f;
            else if (key == "bCameraMeleeThirdPerson") c.cameraMelee = v != 0.0f;
            else if (key == "bCameraRanged") c.cameraRanged = v != 0.0f;
            else if (key == "bCameraMagic") c.cameraMagic = v != 0.0f;
            else if (key == "fCameraChance") c.cameraChance = std::clamp(v, 0.0f, 1.0f);
            else if (key == "bLetterbox") c.letterbox = v != 0.0f;
            else if (key == "fLetterboxBottomExtra") c.letterboxBottom = std::clamp(v, 0.0f, 0.20f);
            else if (key == "fLetterboxSize") c.letterboxSize = std::clamp(v, 0.03f, 0.20f);
            else if (key == "bHideHUD") c.hideHud = v != 0.0f;
            else if (key == "bWorldGoesQuiet") c.worldQuiet = v != 0.0f;
            else if (key == "fQuietStrength") c.quietStrength = std::clamp(v, 0.0f, 1.0f);
            else if (key == "bDarkEdges") c.darkEdges = v != 0.0f;
            else if (key == "fDarkEdgesStrength") c.edgeStrength = std::clamp(v, 0.0f, 1.0f);
            else if (key == "bStartOnAttackPress") c.startOnAttackPress = v != 0.0f;
            else if (key == "fAttackPressRangeMeters") c.pressTargetRange = std::clamp(v, 2.0f, 10.0f);
            else if (key == "bUseDesiredTarget") c.useDesiredTarget = v != 0.0f;
            else if (key == "bUseActorCauseOwnership") c.useActorCauseOwnership = v != 0.0f;
            else if (key == "bUseHomingFallback") c.useHomingFallback = v != 0.0f;
            else if (key == "bRequireProjectileLOS") c.requireProjectileLOS = v != 0.0f;
            else if (key == "fMaxProjectileSlowMoSeconds") c.maxProjectileSlowMo = std::clamp(v, 1.0f, 30.0f);
            else if (key == "fMeleeStartDelaySeconds") c.meleeFirstStartDelay = c.meleeThirdDelay[kLight] = std::clamp(v, 0.0f, 1.5f);
            else if (key == "fMeleeFirstPersonStartDelaySeconds") c.meleeFirstStartDelay = std::clamp(v, 0.0f, 1.5f);
            else if (key == "fMeleeThirdPersonStartDelaySeconds") c.meleeThirdDelay[kLight] = std::clamp(v, 0.0f, 1.5f);
            else if (key == "bRangedDistanceBasedStart") c.rangedTiming.adaptive = v != 0.0f;
            else if (key == "fRangedInstantDistanceMeters") c.rangedTiming.nearDistance = std::clamp(v, 0.0f, 60.0f);
            else if (key == "fRangedFarStartPercent") c.rangedTiming.farStart = std::clamp(v, 0.0f, 90.0f);
            else if (key == "fRangedStartETASeconds") c.rangedTiming.startETA = std::clamp(v, 0.1f, 12.0f);
            else if (key == "bMagicDistanceBasedStart") c.magicTiming.adaptive = v != 0.0f;
            else if (key == "fMagicInstantDistanceMeters") c.magicTiming.nearDistance = std::clamp(v, 0.0f, 60.0f);
            else if (key == "fMagicFarStartPercent") c.magicTiming.farStart = std::clamp(v, 0.0f, 90.0f);
            else if (key == "fMagicStartETASeconds") c.magicTiming.startETA = std::clamp(v, 0.1f, 12.0f);
            else if (key == "fCooldownSeconds") c.cooldown = std::clamp(v, 0.0f, 30.0f);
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

        bool ReadFile(std::string_view a_path)
        {
            std::ifstream file{ std::string(a_path) };
            if (!file) {
                return false;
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
                    logger::warn("Invalid INI line: {}", line);
                }
            }
            logger::info("LethalSlowMo settings read from {}", a_path);
            return true;
        }
    }

    void Load()
    {
        current = Data{};
        ReadFile(kOldPath);  // settings from before 0.11.1, if still there
        if (!ReadFile(kUserPath)) {
            // First run: keep what was just read (or the defaults) in the user's own file.
            Save();
        }
    }

    bool Save()
    {
        try {
            std::filesystem::create_directories("Data/SKSE/Plugins");
            std::ofstream file{ std::string(kUserPath), std::ios::trunc };
            if (!file) {
                logger::error("Could not write {}", kUserPath);
                return false;
            }

            const auto& c = current;
            file << std::fixed << std::setprecision(3);
            file << "; LethalSlowMo - your settings. Updating the mod never replaces this file.\n"
                 << "; Change them in SKSE Menu Framework, or edit here while the game is closed.\n\n";
            file << "[General]\n"
                 << "bEnableMelee=" << c.enableMelee << '\n'
                 << "bEnableRanged=" << c.enableRanged << '\n'
                 << "bEnableMagic=" << c.enableMagic << '\n'
                 << "bEnableBeam=" << c.enableBeam << '\n'
                 << "bOnlyHostile=" << c.onlyHostile << '\n'
                 << "bDebugLog=" << c.debugLog << '\n'
                 << "bDifficultyOnMelee=" << c.difficultyOnMelee << '\n'
                 << "fMeleeContactWait=" << c.meleeContactWait << '\n'
                 << "bDynamicSpeed=" << c.dynamicSpeed << '\n'
                 << "fDynamicStartSpeed=" << c.dynamicStartSpeed << '\n'
                 << "fDynamicStartSpeedRanged=" << c.dynamicStartSpeedRanged << '\n'
                 << "bSlowMoOnKillmove=" << c.slowOnKillmove << '\n'
                 << "fKillmoveSpeed=" << c.killmoveSpeed << '\n'
                 << "bOnlyLastEnemy=" << c.onlyLastEnemy << '\n'
                 << "fDynamicApproach=" << c.dynamicApproach << '\n'
                 << "fLongestMeleeSlowMo=" << c.longestMelee << '\n'
                 << "bLearnOnHitDamage=" << c.learnOnHitDamage << '\n'
                 << "fDynamicRampIn=" << c.dynamicRampIn << '\n'
                 << "fDynamicRampOut=" << c.dynamicRampOut << '\n'
                 << "fDynamicCurve=" << c.dynamicCurve << '\n'
                 << "fCameraCloseUps=" << c.cameraCloseUps << '\n'
                 << "bLetterboxFirstPersonMelee=" << c.letterboxFirstPerson << '\n'
                 << "bHideHudFirstPersonMelee=" << c.hideHudFirstPerson << '\n'
                 << "bCameraFollowProjectile=" << c.cameraFollow << '\n'
                 << "fMagicOthersQuiet=" << c.magicOthersQuiet << '\n'
                 << "bSlowOnUnpredictedKill=" << c.slowOnMissedKill << '\n'
                 << "bGuaranteeKill=" << c.guaranteeKill << "\n\n";

            file << "[Compatibility]\n"
                 << "bNoSlowMoDuringKillmoves=" << c.skipSequences << '\n'
                 << "bCustomCombatSupport=" << c.customCombatSupport << '\n'
                 << "bStartOnAttackPress=" << c.startOnAttackPress << '\n'
                 << "bFreeflowSyncAnimations=" << c.syncFreeflow << '\n'
                 << "bFreeflowDamageRules=" << c.freeflowDamageRules << '\n'
                 << "fAttackPressRangeMeters=" << c.pressTargetRange << "\n\n";

            file << "[Atmosphere]\n"
                 << "bWorldGoesQuiet=" << c.worldQuiet << '\n'
                 << "fQuietStrength=" << c.quietStrength << '\n'
                 << "bDarkEdges=" << c.darkEdges << '\n'
                 << "fDarkEdgesStrength=" << c.edgeStrength << '\n'
                 << "fFocusBoost=" << c.focusBoost << "\n\n";

            file << "[Experimental]\n"
                 << "bCinematicCamera=" << c.cinematicCamera << '\n'
                 << "bCameraMeleeThirdPerson=" << c.cameraMelee << '\n'
                 << "bCameraRanged=" << c.cameraRanged << '\n'
                 << "bCameraMagic=" << c.cameraMagic << '\n'
                 << "fCameraChance=" << c.cameraChance << '\n'
                 << "bLetterbox=" << c.letterbox << '\n'
                 << "fLetterboxSize=" << c.letterboxSize << '\n'
                 << "fLetterboxBottomExtra=" << c.letterboxBottom << '\n'
                 << "bHideHUD=" << c.hideHud << "\n\n";

            file << "[SlowMotion]\n"
                 << "fMaxProjectileSlowMoSeconds=" << c.maxProjectileSlowMo << '\n'
                 << "fCooldownSeconds=" << c.cooldown << "\n\n";

            file << "[MeleeFirstPerson]\n";
            WriteProfile(file, "MeleeFirstPerson", c.meleeFirst);
            file << "fMeleeFirstPersonStartDelaySeconds=" << c.meleeFirstStartDelay << "\n\n";
            file << "[MeleeThirdPerson]\n";
            WriteProfile(file, "MeleeThirdPerson", c.meleeThird);
            WriteDelays(file);
            file << '\n';
            file << "[Ranged]\n";
            WriteProfile(file, "Ranged", c.ranged);
            WriteTiming(file, "Ranged", c.rangedTiming);
            file << "\n[Magic]\n";
            WriteProfile(file, "Magic", c.magic);
            WriteTiming(file, "Magic", c.magicTiming);
            file << '\n';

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
                logger::error("Could not finish writing the INI");
                return false;
            }
            logger::info("LethalSlowMo settings saved");
            return true;
        } catch (const std::exception& e) {
            logger::error("Could not save settings: {}", e.what());
            return false;
        }
    }
}
