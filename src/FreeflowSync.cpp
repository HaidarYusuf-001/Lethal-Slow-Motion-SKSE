#include "FreeflowSync.h"

#include "Settings.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace FreeflowSync
{
    namespace
    {
        // Memory layout of TPC::Sovereign::SlowBeat in Freeflow Combat 1.0.0
        // (GPL-3.0, src/sovereign/SlowBeat.h). "base" is the speed its
        // animations follow while it runs no slow motion of its own.
        struct Beat
        {
            std::uint8_t  on;
            std::uint8_t  padding[3];
            float         base, now, scale, left, sec, seen, held, echo;
            float         wrote[24];
            std::uint32_t padding2;
            std::uint64_t count;
        };
        static_assert(sizeof(Beat) == 144);

        constexpr std::uint32_t kWritable = 0x80000000;

        std::uint8_t* module{ nullptr };
        std::uint8_t* beat{ nullptr };
        float written{ 1.0f };  // the value we put into "base"; 1 = none
        float retry{ 0.0f };
        int failures{ 0 };

        template <class T>
        T Read(const std::uint8_t* a_address)
        {
            T value;
            std::memcpy(&value, a_address, sizeof(T));
            return value;
        }

        // The object as it looks before Freeflow has ever run a slow motion,
        // after at least 0.6 s of normal speed. Specific enough to be unique.
        bool Untouched(const Beat& a_beat)
        {
            return a_beat.on == 0 && a_beat.base == 1.0f && a_beat.now == 1.0f && a_beat.scale == 1.0f &&
                a_beat.left == 0.0f && a_beat.sec == 0.0f && a_beat.echo == 0.0f && a_beat.count == 0 &&
                std::abs(a_beat.seen - 1.0f) < 0.01f && a_beat.held >= 0.6f && a_beat.held < 1.0e7f &&
                std::all_of(std::begin(a_beat.wrote), std::end(a_beat.wrote), [](float v) { return v == 0.0f; });
        }

        // Still looks like the object we found. Checked before every write.
        bool Plausible(const Beat& a_beat)
        {
            return a_beat.on <= 1 && a_beat.base >= 0.15f && a_beat.base <= 1.0f && a_beat.now > 0.0f &&
                a_beat.now <= 1.0f && a_beat.scale > 0.0f && a_beat.scale <= 1.0f && a_beat.count <= 24;
        }

        // Searches the writable sections of the DLL. Returns null unless there
        // is exactly one match.
        std::uint8_t* Find(std::uint8_t* a_module)
        {
            const auto* headers = a_module + Read<std::int32_t>(a_module + 0x3C);
            if (Read<std::uint32_t>(headers) != 0x00004550) {  // "PE"
                return nullptr;
            }
            const auto sections = Read<std::uint16_t>(headers + 6);
            const auto* section = headers + 24 + Read<std::uint16_t>(headers + 20);
            std::uint8_t* found = nullptr;
            for (std::uint16_t i = 0; i < sections; ++i, section += 40) {
                if ((Read<std::uint32_t>(section + 36) & kWritable) == 0) {
                    continue;
                }
                const auto size = Read<std::uint32_t>(section + 8);
                auto* data = a_module + Read<std::uint32_t>(section + 12);
                for (std::size_t offset = 0; offset + sizeof(Beat) <= size; offset += 4) {
                    if (Untouched(Read<Beat>(data + offset))) {
                        if (found) {
                            return nullptr;
                        }
                        found = data + offset;
                    }
                }
            }
            return found;
        }

        void WriteBase(float a_value)
        {
            std::memcpy(beat + offsetof(Beat, base), &a_value, sizeof(a_value));
        }
    }

    void Init(void* a_module)
    {
        module = static_cast<std::uint8_t*>(a_module);
        beat = nullptr;
        written = 1.0f;
        retry = 0.0f;
        failures = 0;
    }

    bool Loaded() { return module != nullptr; }

    void Update(bool a_normalSpeed, float a_delta)
    {
        if (!module || beat || failures >= 60 || !a_normalSpeed || !Settings::current.syncFreeflow) {
            return;
        }
        retry += a_delta;
        if (retry < 1.0f) {
            return;
        }
        retry = 0.0f;
        beat = Find(module);
        if (beat) {
            logger::info("[Freeflow] animation clock found; its animations will follow slow motion at once");
        } else if (++failures == 60) {
            logger::warn("[Freeflow] animation clock not found (different Freeflow version?); its animations follow about 0.6 s late");
        }
    }

    void Apply(float a_speed)
    {
        if (!beat || !Settings::current.syncFreeflow || !Plausible(Read<Beat>(beat))) {
            return;
        }
        written = std::clamp(a_speed, 0.15f, 1.0f);  // Freeflow's own lower limit is 0.15
        WriteBase(written);
    }

    bool OwnSlowMoRunning()
    {
        if (!beat) {
            return false;
        }
        const auto state = Read<Beat>(beat);
        return Plausible(state) && state.on == 1;
    }

    void Release()
    {
        if (!beat || written == 1.0f) {
            return;
        }
        const auto state = Read<Beat>(beat);
        if (Plausible(state) && std::abs(state.base - written) < 0.001f) {
            WriteBase(1.0f);
        }
        written = 1.0f;
    }
}
