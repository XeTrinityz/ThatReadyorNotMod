#include "game/natives.h"

#include <cstdint>
#include <optional>

#include "xt/core/scan.h"
#include "xt/unreal/engine.h"

namespace tron::natives
{
    namespace
    {
        const uint8_t* ThunkOf(const ue::UObject* owner, std::string_view function)
        {
            const auto declared = owner ? engine::FindFunction(owner, function) : nullptr;
            const auto code = declared ? ue::Read<const uint8_t*>(declared, xt::unreal::off::FunctionFunc) : nullptr;
            return scan::InText(reinterpret_cast<uintptr_t>(code)) ? code : nullptr;
        }

        // The virtual a function calls, by the offset in its thunk's first call through a vtable. Reading the parameters
        // before it only takes direct calls.
        std::optional<size_t> SlotOf(const ue::UObject* owner, std::string_view function)
        {
            const auto code = ThunkOf(owner, function);
            if (!code)
                return std::nullopt;
            constexpr size_t Longest = 0x300;
            for (size_t i = 0; i < Longest; ++i)
                // call or jmp qword ptr [rax+disp32].
                if (code[i] == 0xFF && (code[i + 1] == 0x90 || code[i + 1] == 0xA0) && code[i + 4] == 0 && code[i + 5] == 0)
                    return code[i + 2] | code[i + 3] << 8;
            return std::nullopt;
        }
    }

    void* Direct(const ue::UObject* owner, std::string_view function)
    {
        return LastCall(ThunkOf(owner, function));
    }

    void* LastCall(const void* function)
    {
        const auto code = static_cast<const uint8_t*>(function);
        uintptr_t last = 0;
        constexpr size_t Longest = 0x200;
        for (size_t i = 0; code && i < Longest; ++i)
        {
            // add rsp, imm8.
            if (code[i] == 0x48 && code[i + 1] == 0x83 && code[i + 2] == 0xC4)
                return reinterpret_cast<void*>(last);
            if (code[i] != 0xE8)
                continue;
            const auto target = reinterpret_cast<uintptr_t>(code + i + 5) + ue::Read<int32_t>(code + i, 1);
            if (scan::InText(target))
                last = target;
        }
        return nullptr;
    }

    void* Virtual(const ue::UObject* object, const ue::UObject* owner, std::string_view function)
    {
        const auto slot = SlotOf(owner, function);
        if (!object || !slot)
            return nullptr;
        const auto target = ue::Read<void*>(ue::Read<const void*>(object, 0), *slot);
        return scan::InText(reinterpret_cast<uintptr_t>(target)) ? target : nullptr;
    }
}
