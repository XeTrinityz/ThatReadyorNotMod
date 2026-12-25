#pragma once

#include <optional>

// What the game keeps locked until the player gets further. What needs a DLC still needs it. The two switches only lift
// the locks, so the save stays as it is. Game thread.
namespace tron::unlocks
{
    // Clothes, tattoos, weapon skins and the rest of the wardrobe.
    void Cosmetics(bool open);
    // Gives the profile every mission grade cosmetics ask for, and the game saves it. The game reads the same grades for
    // an achievement. How many were missing, or null when they couldn't be given.
    std::optional<int> EarnCosmetics();
    // The order missions unlock in, in Commander Mode and Quick Play.
    void Missions(bool open);
}
