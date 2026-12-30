#pragma once

namespace Predict
{
    bool  IsCandidate(RE::PlayerCharacter* a_player, RE::Actor* a_target);
    float Health(RE::Actor* a_target);
    bool  IsLethal(RE::Actor* a_target, float a_damage, float a_margin = -1.0f);

    float Melee(RE::PlayerCharacter* a_player, RE::Actor* a_target, RE::InventoryEntryData* a_weapon, bool a_leftHand,
        bool& a_rolledCritical);
    // Optional rule: target HP <= a_percent of maximum HP.
    bool  BelowThreshold(RE::Actor* a_target, float a_percent);
    // The engine's own test behind the killmove condition ShouldAttackKill: would
    // the attack the player is making now kill this actor? Physical damage only.
    bool  EngineSaysKill(RE::PlayerCharacter* a_player, RE::Actor* a_target);
    float Arrow(RE::PlayerCharacter* a_player, RE::Actor* a_target, float a_launchDamage);
    float Spell(RE::PlayerCharacter* a_player, RE::Actor* a_target, RE::MagicItem* a_spell);
}
