#pragma once

#include <atomic>

#include "tron.h"

// What happens when someone in the mission is hurt, stunned or noticed. The rows set the rules and the hooks go by them.
namespace tron::combat
{
    struct Rules
    {
        std::atomic<bool> protectSquad = false;
        std::atomic<bool> noFriendlyFire = false;
        // Your officers never treat you as a target.
        std::atomic<bool> loyal = false;
        std::atomic<bool> noStuns = false;
        std::atomic<bool> unseen = false;
        std::atomic<bool> oneHit = false;
        // Shares of the game's own damage, 1 for all of it.
        std::atomic<float> taken = 1;
        std::atomic<float> dealt = 1;
    };
    inline Rules rules;

    // Game thread, every tick. Puts the hooks in once there's a character to find them on, and calms a squad that turned.
    void Update();
    // True once the hooks failed, for row locks.
    bool Failed();
    bool NoticeFailed();
    bool LoyalFailed();
    // Takes the player off the list of enemies every suspect already knows.
    void ForgetMe();
    // Puts them back on for every suspect who sees them right now. The game only tells a suspect once.
    void NoticeMe();
}
