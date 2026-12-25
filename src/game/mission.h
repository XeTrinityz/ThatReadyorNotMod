#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "xt/unreal/engine.h"
#include "xt/unreal/ue.h"
#include "tron.h"

// Everyone and everything in the running mission, from the lists its game state keeps. Game thread.
namespace tron::mission
{
    enum class Kind
    {
        Suspect,
        Civilian,
        Officer,
        // Marked evidence and guns lying around, which the game wants secured.
        Evidence,
        // A body or a find that has to be called in.
        Report,
        Trap,
        Count,
    };
    inline constexpr size_t Kinds = static_cast<size_t>(Kind::Count);

    enum class State
    {
        Loose,
        GaveUp,
        // Arrested or down, and not called in yet.
        Unreported,
        Done,
    };

    struct Thing
    {
        engine::Weak actor;
        Kind kind{};
        State state{};
        std::string label;
        std::string detail;
        ue::FVector at;
        // On the ground or cuffed, so they're where their body is and not where they last stood.
        bool lying = false;
        // From their middle to the top of their head, only for people who aren't lying.
        double top = 0;
        // 0 to 1, only for people.
        float health = -1;

        uint64_t Key() const
        {
            return reinterpret_cast<uint64_t>(actor.object);
        }
        bool Person() const
        {
            return kind == Kind::Suspect || kind == Kind::Civilian || kind == Kind::Officer;
        }
        bool Alive() const
        {
            return health > 0;
        }
    };

    // Read again when it's older than a moment, so every row and marker can ask each tick.
    const std::vector<Thing>& Things(bool fresh = false);
    // Null when it left the mission.
    const Thing* Find(uint64_t key);

    // What the game's own functions do for one of them. False when there was nothing to do.
    bool Surrender(const Thing& person);
    bool Arrest(const Thing& person);
    bool Report(const Thing& thing);
    bool Collect(const Thing& evidence);
    bool Disarm(const Thing& trap);
    // Gets an officer back to full health.
    bool Heal(ue::UObject* character);
    // Clears the limbs the game still marks as hit.
    void ForgetHits(ue::UObject* character);

    // The numbers the mission ends with.
    struct Score
    {
        int points = 0;
        int most = 0;
        std::string grade;
    };
    Score Now();

    // Everything a character carries.
    std::vector<ue::UObject*> Items(ue::UObject* character);
    // Tops up the magazines of every gun they carry, and says how many were short. `loaded` takes the one in the gun too.
    int FillMagazines(ue::UObject* character, bool loaded);
    // The classes of the tactical gear someone started with and has used up since.
    std::vector<ue::UObject*> UsedGear(ue::UObject* character);
    bool GiveBack(ue::UObject* character, ue::UObject* type);
}
