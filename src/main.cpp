#include "Hooks.h"
#include "Settings.h"
#include "UI.h"
#include "SlowMo.h"

namespace
{
	void OnMessage(SKSE::MessagingInterface::Message* a_message)
	{
		switch (a_message->type) {
		case SKSE::MessagingInterface::kDataLoaded:
			Settings::Load();
			Hooks::Install();
			UI::Register();
			break;
		case SKSE::MessagingInterface::kPreLoadGame:
		case SKSE::MessagingInterface::kNewGame:
			Hooks::ResetState();
			SlowMo::Reset();
			break;
		default:
			break;
		}
	}
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
	SKSE::Init(a_skse);
	SKSE::AllocTrampoline(14);  // the cinematic camera redirects one call
	SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
	logger::info("LethalSlowMo v0.18.0 loaded");
	return true;
}
