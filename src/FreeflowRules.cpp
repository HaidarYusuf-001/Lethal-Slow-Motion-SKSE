#include "FreeflowRules.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <string>

namespace FreeflowRules
{
    namespace
    {
        std::string Trim(const std::string& a_text)
        {
            const auto first = a_text.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) {
                return {};
            }
            return a_text.substr(first, a_text.find_last_not_of(" \t\r\n") - first + 1);
        }
    }

    void Load(const char* a_path)
    {
        values = Values{};
        std::ifstream file{ a_path };
        std::string line;
        while (std::getline(file, line)) {
            line = Trim(line);
            const auto eq = line.find('=');
            if (line.empty() || line[0] == ';' || eq == std::string::npos) {
                continue;
            }
            const auto key = Trim(line.substr(0, eq));
            const auto text = Trim(line.substr(eq + 1));
            char* end = nullptr;
            const float v = std::strtof(text.c_str(), &end);
            if (end == text.c_str()) {
                continue;
            }
            if (key == "bLethalityEnabled") values.lethality = v != 0.0f;
            else if (key == "fLightDamage") values.light = std::clamp(v, 0.25f, 2.0f);
            else if (key == "fHeavyDamage") values.heavy = std::clamp(v, 0.25f, 2.0f);
            else if (key == "fMeleeLethalityMult") values.all = std::clamp(v, 0.25f, 3.0f);
            else if (key == "bAntiSpongeFloorRegular") values.floor = v != 0.0f;
            else if (key == "iMostLightHits") values.lightHits = std::clamp(static_cast<int>(v), 2, 20);
            else if (key == "fBossesLast") values.bossMult = std::clamp(v, 1.0f, 6.0f);
            else if (key == "fHeavyHoldSec") values.heavyHoldSec = std::clamp(v, 0.12f, 0.40f);
            else if (key == "iPowerAttackKey") values.powerKey = std::clamp(static_cast<int>(v), 0, 281);
        }
    }

    float Scale(float a_damage, bool a_heavy)
    {
        return values.lethality ? a_damage * values.all * (a_heavy ? values.heavy : values.light) : a_damage;
    }

    float KillShare(const Target& a_target, bool a_heavy)
    {
        if (!values.lethality || !values.floor || a_target.essential) {
            return 0.0f;
        }
        const float sliver = a_target.person ? 0.12f : 0.07f;
        if (!a_target.person || (a_target.unique && !a_target.boss)) {
            return sliver;
        }
        const float floor = 1.05f / static_cast<float>(values.lightHits) * (a_heavy ? 1.8f : 1.0f) * values.all /
            (a_target.boss ? values.bossMult : 1.0f);
        return std::max(floor, sliver);
    }
}
