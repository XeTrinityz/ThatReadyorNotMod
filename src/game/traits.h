#pragma once

#include <array>
#include <atomic>
#include <cstddef>

#include "tron.h"

// The officer traits the game asks about in a mission. Any of them can work without an officer who has it.
namespace tron::traits
{
    enum class Trait
    {
        Armorer,
        Breacher,
        Intimidator,
        Kicker,
        Negotiator,
        Nutritionist,
        Pacifier,
        RiotControl,
        Veteran,
    };
    constexpr size_t Count = 9;

    // The rows set these and the hook goes by them.
    inline std::array<std::atomic<bool>, Count> on{};
    // The chance that someone gives up at the first shout, 0 to 1. The game's own counts when it's higher.
    inline std::atomic<float> surrender = 0;

    // Game thread, every tick.
    void Update();
    // True once the hook failed, for row locks.
    bool Failed();
}
