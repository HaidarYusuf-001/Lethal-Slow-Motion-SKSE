#include "Focus.h"

namespace Focus
{
    namespace
    {
        using Keys = std::vector<std::uint64_t>;

        void Add(Keys& a_keys, const RE::BGSSoundDescriptorForm* a_form)
        {
            const auto* descriptor = a_form ? a_form->soundDescriptor : nullptr;
            static const auto standard = RE::VTABLE_BGSStandardSoundDef[0].address();
            if (!descriptor || *reinterpret_cast<const std::uintptr_t*>(descriptor) != standard) {
                return;
            }
            for (const auto& file : static_cast<const RE::BGSStandardSoundDef*>(descriptor)->soundFiles) {
                a_keys.push_back(Key(file));
            }
        }

        void Add(Keys& a_keys, const RE::BGSImpactDataSet* a_set)
        {
            if (!a_set) {
                return;
            }
            for (const auto& entry : a_set->impactMap) {
                if (const auto* impact = entry.second) {
                    Add(a_keys, impact->sound1);
                    Add(a_keys, impact->sound2);
                }
            }
        }

        void Add(Keys& a_keys, const RE::BGSExplosion* a_explosion)
        {
            if (a_explosion) {
                Add(a_keys, a_explosion->data.sound1);
                Add(a_keys, a_explosion->data.sound2);
                Add(a_keys, a_explosion->data.impactDataSet);
            }
        }

        void Add(Keys& a_keys, const RE::BGSProjectile* a_projectile)
        {
            if (a_projectile) {
                Add(a_keys, a_projectile->data.activeSoundLoop);
                Add(a_keys, a_projectile->data.countdownSound);
                Add(a_keys, a_projectile->data.deactivateSound);
                Add(a_keys, a_projectile->data.explosionType);
            }
        }

        void Add(Keys& a_keys, const RE::MagicItem* a_spell)
        {
            if (!a_spell) {
                return;
            }
            for (const auto* effect : a_spell->effects) {
                const auto* base = effect ? effect->baseEffect : nullptr;
                if (!base) {
                    continue;
                }
                for (const auto& pair : base->effectSounds) {
                    Add(a_keys, pair.sound);
                }
                Add(a_keys, base->data.projectileBase);
                Add(a_keys, base->data.explosion);
                Add(a_keys, base->data.impactDataSet);
            }
        }

        void Add(Keys& a_keys, const RE::TESObjectWEAP* a_weapon)
        {
            if (a_weapon) {
                Add(a_keys, a_weapon->attackSound);
                Add(a_keys, a_weapon->attackSound2D);
                Add(a_keys, a_weapon->attackLoopSound);
                Add(a_keys, a_weapon->attackFailSound);
                Add(a_keys, a_weapon->impactDataSet);
            }
        }

        void AddWind(Keys& a_keys)
        {
            const auto* sky = RE::Sky::GetSingleton();
            // Not const: CommonLib's BSSimpleList cannot be iterated through a const list.
            auto* weather = sky ? sky->currentWeather : nullptr;
            if (!weather) {
                return;
            }
            for (const auto* sound : weather->sounds) {
                if (sound && sound->type.get() == RE::TESWeather::SoundType::kWind) {
                    Add(a_keys, RE::TESForm::LookupByID<RE::BGSSoundDescriptorForm>(sound->soundFormID));
                }
            }
        }
    }

    std::vector<std::uint64_t> Equipped(Settings::Category a_category)
    {
        Keys keys;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return keys;
        }
        if (a_category == Settings::Category::kMeleeFirstPerson || a_category == Settings::Category::kMeleeThirdPerson) {
            for (const bool left : { false, true }) {
                if (auto* held = player->GetEquippedObject(left)) {
                    Add(keys, held->As<RE::TESObjectWEAP>());
                }
            }
        } else if (a_category == Settings::Category::kRanged) {
            if (auto* held = player->GetEquippedObject(false)) {
                Add(keys, held->As<RE::TESObjectWEAP>());
            }
            if (auto* ammo = player->GetCurrentAmmo()) {
                Add(keys, ammo->GetRuntimeData().data.projectile);
            }
            AddWind(keys);
        } else if (a_category == Settings::Category::kMagic) {
            const auto& data = player->GetActorRuntimeData();
            for (const auto* spell : data.selectedSpells) {
                Add(keys, spell);
            }
            if (data.selectedPower) {
                Add(keys, data.selectedPower->As<RE::SpellItem>());
            }
        }
        return keys;
    }

    std::vector<std::uint64_t> Wind()
    {
        Keys keys;
        AddWind(keys);
        return keys;
    }

    std::vector<std::uint64_t> Of(RE::Projectile* a_projectile)
    {
        Keys keys;
        if (a_projectile) {
            const auto& data = a_projectile->GetProjectileRuntimeData();
            Add(keys, a_projectile->GetProjectileBase());
            Add(keys, data.spell);
            Add(keys, data.weaponSource);
            Add(keys, data.explosion);
        }
        return keys;
    }
}
