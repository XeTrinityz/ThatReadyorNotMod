#pragma once

#include <array>

#include "game/mission.h"
#include "xt/unreal/ue.h"
#include "tron.h"

namespace xt
{
    class Choice;
    class Slider;
    class Toggle;
}

// The mission's people and things, drawn over the game by the kit.
namespace tron::markers
{
    // The rows of one kind. `range` is in metres.
    struct Rows
    {
        xt::Toggle* shown = nullptr;
        xt::Slider* range = nullptr;
        xt::Choice* style = nullptr;
        // Only for people.
        xt::Toggle* health = nullptr;
    };

    // Before the first frame. In the order of mission::Kind.
    void Use(const std::array<Rows, mission::Kinds>& rows);

    float Metres(const ue::FVector& a, const ue::FVector& b);

    // Game thread, every tick. Does nothing while every row is off.
    void Update();
}
