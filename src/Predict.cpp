#include "Predict.h"

#include "Settings.h"

namespace Predict
{
	namespace
	{
		float GameSetting(const char* a_name, float a_fallback)
		{
			auto* settings = RE::GameSettingCollection::GetSingleton();
			auto* setting = settings ? settings->GetSetting(a_name) : nullptr;
			return setting ? setting->GetFloat() : a_fallback;
		}

		float DifficultyMult(RE::PlayerCharacter* a_player)
		{
			static constexpr const char* names[] = {
				"fDiffMultHPByPCVE", "fDiffMultHPByPCE", "fDiffMultHPByPCN",
				"fDiffMultHPByPCH", "fDiffMultHPByPCVH", "fDiffMultHPByPCL"
			};
			const auto level = std::clamp(static_cast<int>(a_player->GetGameStatsData().difficulty), 0, 5);
			return GameSetting(names[level], 1.0f);
		}

		// Vanilla armor formula. The target's anti-projectile perks are not counted.
		float ArmorMult(RE::Actor* a_target)
		{
			using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
			int pieces = 0;
			if (a_target->GetWornArmor(Slot::kHead) || a_target->GetWornArmor(Slot::kHair)) {
				++pieces;
			}
			for (const auto slot : { Slot::kBody, Slot::kHands, Slot::kFeet, Slot::kShield }) {
				if (a_target->GetWornArmor(slot)) {
					++pieces;
				}
			}
			const float percent =
				a_target->CalcArmorRating() * GameSetting("fArmorScalingFactor", 0.12f) +
				static_cast<float>(pieces) * GameSetting("fArmorBaseFactor", 0.03f) * 100.0f;
			const float cap = GameSetting("fMaxArmorRating", 80.0f);
			return 1.0f - std::clamp(percent, 0.0f, cap) / 100.0f;
		}
	}

	bool IsCandidate(RE::PlayerCharacter* a_player, RE::Actor* a_target)
	{
		if (!a_target || a_target == a_player || !a_target->Is3DLoaded() || a_target->IsDead()) {
			return false;
		}
		if (a_target->IsEssential() || a_target->IsGhost() || a_target->IsInKillMove() || a_target->IsPlayerTeammate()) {
			return false;
		}
		if (auto* magicTarget = a_target->GetMagicTarget(); magicTarget && magicTarget->IsInvulnerable()) {
			return false;
		}
		return !Settings::current.onlyHostile || a_target->IsHostileToActor(a_player);
	}

	float Health(RE::Actor* a_target)
	{
		return a_target->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth);
	}

	bool IsLethal(RE::Actor* a_target, float a_damage, float a_margin)
	{
		const float margin = a_margin > 0.0f ? a_margin : Settings::current.safetyMargin;
		return a_target && a_damage > 0.0f && a_damage >= Health(a_target) * margin;
	}

	bool BelowThreshold(RE::Actor* a_target, float a_percent)
	{
		if (!a_target || a_percent <= 0.0f) {
			return false;
		}
		auto* values = a_target->AsActorValueOwner();
		const float maximum = values->GetPermanentActorValue(RE::ActorValue::kHealth) +
			a_target->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kHealth);
		const float health = Health(a_target);
		return maximum > 0.0f && health > 0.0f && health <= maximum * a_percent / 100.0f;
	}

	float Melee(RE::PlayerCharacter* a_player, RE::Actor* a_target, RE::InventoryEntryData* a_weapon, bool a_leftHand,
		bool& a_rolledCritical)
	{
		a_rolledCritical = false;
		// The engine's own damage calculation: skill, perks, power attack, armor.
		auto* hit = RE::HitData::Create(a_player, a_target, a_weapon, a_leftHand);
		if (!hit) {
			return 0.0f;
		}
		float damage = hit->totalDamage;
		a_rolledCritical = hit->flags.all(RE::HitData::Flag::kCritical);
		std::destroy_at(hit);
		RE::free(hit);

		if (Settings::current.difficultyOnMelee) {
			damage *= DifficultyMult(a_player);
		}
		return damage;
	}

	bool EngineSaysKill(RE::PlayerCharacter* a_player, RE::Actor* a_target)
	{
		// Actor::WouldAttackKill, declared here so any CommonLibSSE-NG version builds.
		using func_t = bool(RE::Actor*, RE::Actor*);
		static REL::Relocation<func_t> func{ RELOCATION_ID(37606, 38559) };
		return a_player && a_target && func(a_player, a_target);
	}

	float Arrow(RE::PlayerCharacter* a_player, RE::Actor* a_target, float a_launchDamage)
	{
		// Conservative: sneak/critical/enchantment bonuses are ignored.
		return a_launchDamage * ArmorMult(a_target) * DifficultyMult(a_player);
	}

	float Spell(RE::PlayerCharacter* a_player, RE::Actor* a_target, RE::MagicItem* a_spell)
	{
		if (!a_spell || a_spell->GetCastingType() == RE::MagicSystem::CastingType::kConcentration) {
			return 0.0f;
		}

		auto* magicTarget = a_target->GetMagicTarget();
		if (!magicTarget) {
			return 0.0f;
		}

		float total = 0.0f;
		for (auto* effect : a_spell->effects) {
			if (!effect || !effect->baseEffect) {
				continue;
			}
			auto* base = effect->baseEffect;
			const auto type = base->GetArchetype();
			if (!base->IsDetrimental() || base->data.primaryAV != RE::ActorValue::kHealth) {
				continue;
			}
			// ValueModifier/DualValueModifier are the normal direct-damage
			// archetypes. Absorb can also deal direct Health damage on impact.
			if (type != RE::EffectSetting::Archetype::kValueModifier &&
				type != RE::EffectSetting::Archetype::kDualValueModifier &&
				type != RE::EffectSetting::Archetype::kAbsorb) {
				continue;
			}
			if (effect->effectItem.duration > 0) {
				continue;  // damage over time is not counted
			}
			if (!base->conditions.IsTrue(a_target, a_player) || !effect->conditions.IsTrue(a_target, a_player)) {
				continue;
			}

			float magnitude = effect->effectItem.magnitude;
			RE::BGSEntryPoint::HandleEntryPoint(
				RE::BGSEntryPoint::ENTRY_POINT::kModSpellMagnitude, a_player, a_spell, a_target, std::addressof(magnitude));
			magnitude *= magicTarget->CheckResistance(a_spell, effect, nullptr);
			total += std::max(magnitude, 0.0f);
		}
		return total * DifficultyMult(a_player);
	}
}
