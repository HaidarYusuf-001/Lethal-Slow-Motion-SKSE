#include "Atmosphere.h"

#include "MenuAPI.h"
#include "Settings.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string_view>
#include <unordered_map>

namespace Atmosphere
{
    namespace
    {
        constexpr float kFadeIn = 0.07f, kFadeOut = 0.40f;  // real seconds

        std::atomic<float> volume{ 1.0f };
        std::atomic<float> darkness{ 0.0f };
        float amount{ 0.0f };  // 0..1, main thread

        // Changing a sound category's volume does not reach sounds that are
        // already playing, so each playing voice is turned down instead, after
        // the game has updated it. Nothing that a save or the audio settings
        // keep is ever changed.
        struct Held
        {
            RE::IXAudio2Voice* voice;
            float own;  // what the game wants
            float set;  // what we wrote
        };
        std::mutex lock;  // mostly the audio thread
        std::unordered_map<const RE::BSXAudio2GameSound*, Held> held;
        std::atomic<int> heldCount{ 0 };

        // Weapon swings, blocks and impacts sit directly under "Effects";
        // everything quieted is in one of these three branches.
        bool Quieted(const RE::BSISoundCategory* a_category)
        {
            static const auto vtable = RE::VTABLE_BGSSoundCategory[2].address();
            if (!a_category || *reinterpret_cast<const std::uintptr_t*>(a_category) != vtable) {
                return false;
            }
            const auto* category = static_cast<const RE::BGSSoundCategory*>(a_category);
            for (int depth = 0; category && depth < 12; ++depth, category = category->parentCategory) {
                switch (category->GetFormID()) {
                case 0x00000E9E:  // ambience, footsteps, magic, creatures
                case 0x000876BD:  // voices
                case 0x00071E64:  // music
                    return true;
                default:
                    break;
                }
            }
            return false;
        }

        RE::IXAudio2Voice* VoiceOf(RE::BSXAudio2GameSound* a_sound)
        {
            return reinterpret_cast<RE::IXAudio2Voice*>(a_sound->sourceVoice);
        }

        void Settle(RE::BSXAudio2GameSound* a_sound)
        {
            const float factor = volume.load(std::memory_order_relaxed);
            if (factor >= 1.0f && heldCount.load(std::memory_order_relaxed) == 0) {
                return;
            }
            const std::scoped_lock guard(lock);
            auto it = held.find(a_sound);
            auto* voice = VoiceOf(a_sound);
            if (it != held.end() && it->second.voice != voice) {  // the object was reused
                held.erase(it);
                it = held.end();
            }
            if (voice && (it != held.end() || (factor < 1.0f && Quieted(a_sound->category)))) {
                float now = 1.0f;
                voice->GetVolume(&now);
                if (it == held.end()) {
                    it = held.emplace(a_sound, Held{ voice, now, now }).first;
                }
                auto& sound = it->second;
                if (std::abs(now - sound.set) > 1e-4f) {
                    sound.own = now;  // the game has set it since
                }
                sound.set = sound.own * factor;
                if (now != sound.set) {
                    voice->SetVolume(sound.set);
                }
                if (factor >= 1.0f) {
                    held.erase(it);
                }
            }
            heldCount.store(static_cast<int>(held.size()), std::memory_order_relaxed);
        }

        // A voice used again must not start with what we left on it.
        void Forget(RE::BSXAudio2GameSound* a_sound)
        {
            if (heldCount.load(std::memory_order_relaxed) == 0) {
                return;
            }
            const std::scoped_lock guard(lock);
            if (const auto it = held.find(a_sound); it != held.end()) {
                if (auto* voice = VoiceOf(a_sound); voice && voice == it->second.voice) {
                    float now = 1.0f;
                    voice->GetVolume(&now);
                    if (std::abs(now - it->second.set) <= 1e-4f) {
                        voice->SetVolume(it->second.own);
                    }
                }
                held.erase(it);
            }
            heldCount.store(static_cast<int>(held.size()), std::memory_order_relaxed);
        }

        struct UpdateHook
        {
            static bool thunk(RE::BSXAudio2GameSound* a_this)
            {
                const bool alive = func(a_this);
                Settle(a_this);
                return alive;
            }
            static inline REL::Relocation<decltype(thunk)> func;
        };
        struct PlayHook
        {
            static void thunk(RE::BSXAudio2GameSound* a_this)
            {
                Forget(a_this);
                func(a_this);
                Settle(a_this);
            }
            static inline REL::Relocation<decltype(thunk)> func;
        };
        struct VolumeHook
        {
            static void thunk(RE::BSXAudio2GameSound* a_this)
            {
                func(a_this);
                Settle(a_this);
            }
            static inline REL::Relocation<decltype(thunk)> func;
        };

        class MenuWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event,
                RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                auto* ui = RE::UI::GetSingleton();
                if (a_event && a_event->opening && ui) {
                    const auto menu = ui->GetMenu(a_event->menuName);
                    if (!menu || menu->PausesGame()) {
                        Release();
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        // The vtable is what we expect only if its RTTI names this class.
        bool IsClass(std::uintptr_t a_table, std::string_view a_class)
        {
            const auto base = REL::Module::get().base();
            const auto word = [](std::uintptr_t a) { return *reinterpret_cast<const std::uint32_t*>(a); };
            const auto size = word(base + word(base + 0x3C) + 0x50);  // SizeOfImage
            const auto inside = [&](std::uintptr_t a, std::size_t a_room) { return a >= base && a + a_room <= base + size; };
            if (!inside(a_table - 8, 16)) {
                return false;
            }
            const auto locator = *reinterpret_cast<const std::uintptr_t*>(a_table - 8);
            if (!inside(locator, 24)) {
                return false;
            }
            const auto name = base + word(locator + 12) + 16;
            if (!inside(name, a_class.size() + 7)) {
                return false;
            }
            const std::string_view text(reinterpret_cast<const char*>(name), a_class.size() + 6);
            return text.starts_with(".?A") && text.substr(4, a_class.size()) == a_class && text.ends_with("@@");
        }

        void InstallSoundHooks()
        {
            REL::Relocation<std::uintptr_t> table{ RE::VTABLE_BSXAudio2GameSound[0] };
            if (!IsClass(table.address(), "BSXAudio2GameSound") ||
                !IsClass(RE::VTABLE_BGSSoundCategory[2].address(), "BGSSoundCategory")) {
                logger::warn("[Atmosphere] this game version plays sounds differently; 'world goes quiet' is unavailable");
                return;
            }
            // The audio thread may be running: know the originals before writing.
            const auto* slots = reinterpret_cast<const std::uintptr_t*>(table.address());
            UpdateHook::func = slots[0x0E];
            PlayHook::func = slots[0x15];
            VolumeHook::func = slots[0x18];
            table.write_vfunc(0x0E, UpdateHook::thunk);
            table.write_vfunc(0x15, PlayHook::thunk);
            table.write_vfunc(0x18, VolumeHook::thunk);
        }

        // ---- the dark edges, drawn through SKSE Menu Framework ----

        struct DrawFunctions
        {
            std::int64_t (*registerHud)(void(__stdcall*)()){ nullptr };
            void* (*io)(){ nullptr };
            void* (*background)(){ nullptr };
            void (*rect)(void*, const MenuAPI::Vec2, const MenuAPI::Vec2, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t){ nullptr };
        } draw;

        // Behind every window, in front of the game. Clear middle, dark corners.
        void __stdcall DrawEdges()
        {
            const float k = darkness.load(std::memory_order_relaxed);
            if (k <= 0.004f) {
                return;
            }
            const auto* io = static_cast<const char*>(draw.io());
            auto* list = draw.background();
            if (!io || !list) {
                return;
            }
            MenuAPI::Vec2 screen{};
            std::memcpy(&screen, io + 8, sizeof(screen));  // ImGuiIO::DisplaySize
            if (screen.x < 16.0f || screen.y < 16.0f) {
                return;
            }
            constexpr int kX = 48, kY = 27;
            const float w = screen.x / kX, h = screen.y / kY;
            const auto dark = [k](int a_x, int a_y) {
                const float distance = std::hypot(2.0f * a_x / kX - 1.0f, 2.0f * a_y / kY - 1.0f);
                const float t = std::clamp((distance - 0.70f) / 0.714f, 0.0f, 1.0f);
                return static_cast<std::uint32_t>(255.0f * k * t * t * (3.0f - 2.0f * t) + 0.5f) << 24;
            };
            for (int y = 0; y < kY; ++y) {
                for (int x = 0; x < kX; ++x) {
                    const auto a = dark(x, y), b = dark(x + 1, y), c = dark(x + 1, y + 1), d = dark(x, y + 1);
                    if (a | b | c | d) {
                        draw.rect(list, { x * w, y * h }, { (x + 1) * w, (y + 1) * h }, a, b, c, d);
                    }
                }
            }
        }

        template <class T>
        bool Find(REX::W32::HMODULE a_module, T& a_out, const char* a_name)
        {
            a_out = reinterpret_cast<T>(REX::W32::GetProcAddress(a_module, a_name));
            return a_out != nullptr;
        }

        void InstallEdges()
        {
            const auto framework = REX::W32::GetModuleHandleW(L"SKSEMenuFramework");
            if (framework && Find(framework, draw.registerHud, "RegisterHudElement") && Find(framework, draw.io, "igGetIO") &&
                Find(framework, draw.background, "igGetBackgroundDrawList_Nil") &&
                Find(framework, draw.rect, "ImDrawList_AddRectFilledMultiColor")) {
                draw.registerHud(DrawEdges);
            } else {
                logger::warn("[Atmosphere] 'dark edges' needs a SKSE Menu Framework that can draw on screen");
            }
        }
    }

    void Install()
    {
        InstallSoundHooks();
        InstallEdges();
        if (auto* ui = RE::UI::GetSingleton()) {
            static MenuWatch watch;
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&watch);
        }
    }

    void Tick(bool a_slow, float a_delta)
    {
        amount = std::clamp(amount + (a_slow ? a_delta / kFadeIn : -a_delta / kFadeOut), 0.0f, 1.0f);
        const auto& cfg = Settings::current;
        const float soft = amount * amount * (3.0f - 2.0f * amount);
        volume.store(cfg.worldQuiet ? 1.0f - soft * cfg.quietStrength : 1.0f, std::memory_order_relaxed);
        darkness.store(cfg.darkEdges ? soft * cfg.edgeStrength : 0.0f, std::memory_order_relaxed);
    }

    void Release()
    {
        amount = 0.0f;
        volume.store(1.0f, std::memory_order_relaxed);
        darkness.store(0.0f, std::memory_order_relaxed);
    }

    float Volume() { return volume.load(std::memory_order_relaxed); }
    float Darkness() { return darkness.load(std::memory_order_relaxed); }
}
