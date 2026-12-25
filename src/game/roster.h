#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "xt/unreal/engine.h"
#include "tron.h"

// The officers of the Commander Mode career that's loaded. Game thread. What changes here goes into the save the next time
// the game writes it.
namespace tron::roster
{
    // ReadyOrNot.ERosterCharacterState.
    enum class Duty : uint8_t
    {
        Available,
        Injured,
        InTherapy,
        Dead,
    };

    struct Officer
    {
        uint64_t key = 0;
        engine::Weak object;
        std::string name;
        Duty duty{};
        bool onSquad = false;
        // 0 to 1.
        float stress = 0;
        int missions = 0;
        // Missions until they're back, when they're away.
        int away = 0;
        bool traitWorks = false;
        std::string trait;
        std::string traitText;
    };

    std::vector<Officer> Officers();

    bool ClearStress(const Officer& officer);
    bool BackOnDuty(const Officer& officer);
    bool UnlockTrait(const Officer& officer);

    // The traits an officer can come with, by the game's own names.
    std::vector<std::string> Traits();
    bool GiveTrait(const Officer& officer, const std::string& trait);
}
