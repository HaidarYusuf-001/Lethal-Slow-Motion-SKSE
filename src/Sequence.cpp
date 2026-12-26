#include "Sequence.h"

namespace Sequence
{
    namespace
    {
        // The engine's own GetPairedAnimation condition. Covers executions that
        // do not set the killmove flag.
        bool InPairedAnimation(RE::Actor* a_actor)
        {
            static RE::TESConditionItem* condition = [] {
                auto* item = new RE::TESConditionItem();
                item->next = nullptr;
                item->data.functionData.function = RE::FUNCTION_DATA::FunctionID::kGetPairedAnimation;
                item->data.functionData.params[0] = nullptr;
                item->data.functionData.params[1] = nullptr;
                item->data.comparisonValue.f = 0.0f;
                item->data.flags.opCode = RE::CONDITION_ITEM_DATA::OpCode::kNotEqualTo;
                item->data.object = RE::CONDITIONITEMOBJECT::kSelf;
                return item;
            }();
            RE::ConditionCheckParams params(a_actor, nullptr);
            return (*condition)(params);
        }

        bool KillCameraRunning()
        {
            const auto* camera = RE::PlayerCamera::GetSingleton();
            return camera && camera->currentState && camera->currentState->id == RE::CameraState::kVATS;
        }
    }

    bool Active(RE::Actor* a_actor)
    {
        if (!a_actor) {
            return false;
        }
        if (a_actor->IsInKillMove() || (a_actor->IsPlayerRef() && KillCameraRunning())) {
            return true;
        }
        // Riding can look like a synced animation, so skip the checks below when mounted.
        if (!a_actor->Is3DLoaded() || a_actor->IsOnMount()) {
            return false;
        }
        bool synced = false;
        if (a_actor->GetGraphVariableBool("bIsSynced", synced) && synced) {
            return true;
        }
        return InPairedAnimation(a_actor);
    }
}
