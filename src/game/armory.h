#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "xt/unreal/engine.h"
#include "tron.h"

// Everything the loadout screen offers. Game thread.
namespace tron::armory
{
    enum class Kind
    {
        Rifle,
        Smg,
        Shotgun,
        LessLethal,
        Launcher,
        Sidearm,
        Gear,
        LongTactical,
    };

    struct Item
    {
        uint64_t key = 0;
        engine::Weak type;
        // What the game's own equip command calls it.
        std::string lookup;
        std::string name;
        std::string round;
        Kind kind{};
        float damage = -1;
        // Rounds a minute.
        float rate = -1;
        bool owned = true;
    };

    const std::vector<Item>& All();
    const Item* Find(uint64_t key);
    // Puts it in the player's hands.
    bool Give(const Item& item);
    // How many of it the player carries.
    int Carried(const Item& item);
    // The game's own gear screen, wherever you are.
    bool OpenLoadout();
}
