#pragma once

// Minimal bridge to SKSE Menu Framework 3.x (the regular user release).
//
// Functions are fetched at runtime with GetProcAddress, so building does NOT
// need the SDK/DEV package, a .lib file, ImGui, or any environment variable.
// Function names follow the framework's public header:
// https://github.com/QTR-Modding/SKSE-Menu-Framework-3
//
// Do not include <windows.h> here: CommonLib already provides REX::W32.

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
        bool (*collapsingHeader)(const char*, int){ nullptr };
        bool (*isItemHovered)(int){ nullptr };
        bool (*beginTooltip)(){ nullptr };
        void (*endTooltip)(){ nullptr };
    };

    inline Functions fn;

    template <class T>
    bool Resolve(REX::W32::HMODULE a_framework, T& a_out, const char* a_name)
    {
        a_out = reinterpret_cast<T>(REX::W32::GetProcAddress(a_framework, a_name));
        if (!a_out) {
            logger::error("SKSE Menu Framework does not export '{}'", a_name);
        }
        return a_out != nullptr;
    }

    // Call after all plugins are loaded (kDataLoaded).
    inline bool Load()
    {
        const auto framework = REX::W32::GetModuleHandleW(L"SKSEMenuFramework");
        if (!framework) {
            logger::warn("SKSEMenuFramework.dll is not loaded; settings are only available through the INI");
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
        ok = Resolve(framework, fn.collapsingHeader, "igCollapsingHeader_TreeNodeFlags") && ok;
        ok = Resolve(framework, fn.isItemHovered, "igIsItemHovered") && ok;
        ok = Resolve(framework, fn.beginTooltip, "igBeginTooltip") && ok;
        ok = Resolve(framework, fn.endTooltip, "igEndTooltip") && ok;
        return ok;
    }
}
