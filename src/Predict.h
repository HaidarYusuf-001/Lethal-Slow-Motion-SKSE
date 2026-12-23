#pragma once

namespace Predict
{
    bool  IsCandidate(RE::PlayerCharacter* a_player, RE::Actor* a_target);
    float Health(RE::Actor* a_target);
    bool  IsLethal(RE::Actor* a_target, float a_damage, float a_margin = -1.0f);

    float Melee(RE::PlayerCharacter* a_player, RE::Actor* a_target, RE::InventoryEntryData* a_weapon, bool a_leftHand);
    float Arrow(RE::PlayerCharacter* a_player, RE::Actor* a_target, float a_launchDamage);
    float Spell(RE::PlayerCharacter* a_player, RE::Actor* a_target, RE::MagicItem* a_spell);
}
