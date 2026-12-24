#pragma once

// Jembatan minimal ke SKSE Menu Framework 3.x (versi biasa untuk user).
//
// Fungsi diambil saat game berjalan lewat GetProcAddress, sehingga build TIDAK
// memerlukan SDK/DEV, file .lib, paket ImGui, atau environment variable apa pun.
// Nama fungsi mengikuti header publik framework:
// https://github.com/QTR-Modding/SKSE-Menu-Framework-3
//
// Jangan include <windows.h> di sini: CommonLib sudah menyediakan REX::W32.

namespace MenuAPI
{
    struct Vec2
    {
        float x;
        float y;
    };

    using RenderFunction = void(__stdcall*)();

    struct Functions
    {
        void (*addSectionItem)(const char*, RenderFunction){ nullptr };
        void (*textUnformatted)(const char*, const char*){ nullptr };
        void (*pushTextWrapPos)(float){ nullptr };
        void (*popTextWrapPos)(){ nullptr };
        void (*separator)(){ nullptr };
        bool (*checkbox)(const char*, bool*){ nullptr };
        bool (*sliderFloat)(const char*, float*, float, float, const char*, int){ nullptr };
        bool (*button)(const char*, const Vec2){ nullptr };
    };

    inline Functions fn;

    template <class T>
    bool Resolve(REX::W32::HMODULE a_framework, T& a_out, const char* a_name)
    {
        a_out = reinterpret_cast<T>(REX::W32::GetProcAddress(a_framework, a_name));
        if (!a_out) {
            logger::error("SKSE Menu Framework tidak mengekspor '{}'", a_name);
        }
        return a_out != nullptr;
    }

    // Panggil setelah semua plugin dimuat (kDataLoaded).
    inline bool Load()
    {
        const auto framework = REX::W32::GetModuleHandleW(L"SKSEMenuFramework");
        if (!framework) {
            logger::warn("SKSEMenuFramework.dll tidak dimuat; pengaturan hanya lewat INI");
            return false;
        }

        bool ok = Resolve(framework, fn.addSectionItem, "AddSectionItem");
        ok = Resolve(framework, fn.textUnformatted, "igTextUnformatted") && ok;
        ok = Resolve(framework, fn.pushTextWrapPos, "igPushTextWrapPos") && ok;
        ok = Resolve(framework, fn.popTextWrapPos, "igPopTextWrapPos") && ok;
        ok = Resolve(framework, fn.separator, "igSeparator") && ok;
        ok = Resolve(framework, fn.checkbox, "igCheckbox") && ok;
        ok = Resolve(framework, fn.sliderFloat, "igSliderFloat") && ok;
        ok = Resolve(framework, fn.button, "igButton") && ok;
        return ok;
    }
}
