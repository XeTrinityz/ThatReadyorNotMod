#include "game/roster.h"

#include <algorithm>
#include <unordered_map>

#include "game/game.h"
#include "game/pictures.h"

namespace tron::roster
{
    namespace
    {
        ue::UObject* Manager()
        {
            for (const auto manager : game::Assets("RosterManager"))
                if (game::Read<ue::UObject*>(manager, "RosterManager", "CommanderProfile").value_or(nullptr))
                    return manager;
            return nullptr;
        }

        struct TraitText
        {
            std::string name;
            std::string about;
        };

        // Reading a text leaves a few bytes behind, so each trait is only read once.
        const TraitText& TextOf(ue::UObject* trait)
        {
            static std::unordered_map<std::string, TraitText> known;
            const auto [it, added] = known.try_emplace(engine::Name(trait));
            if (added)
            {
                const auto read = [trait](std::string_view property) {
                    const auto text = game::Read<ue::FText>(trait, "RosterTrait", property);
                    return text ? game::TextString(*text) : std::string{};
                };
                it->second = {read("Name"), read("Description")};
            }
            return it->second;
        }

        template <class T>
        bool Put(ue::UObject* officer, std::string_view property, T value)
        {
            const auto offset = reflect::Offset("RosterCharacter", property);
            if (!officer || !offset)
                return false;
            *reinterpret_cast<T*>(reinterpret_cast<uint8_t*>(officer) + *offset) = value;
            return true;
        }

        // The game's own roster commands end by having the station show its officers again. This one changes nobody when
        // it's given no position.
        void ShowAgain()
        {
            game::Call(game::Controller(), "SetRosterTrait", [](game::Params&) { return true; });
        }

        // The traits this version can hand out. The others are leftovers with no effect.
        std::vector<ue::UObject*> Known()
        {
            // ReadyOrNot.RosterTraitEntry.
            struct Entry
            {
                ue::FName name;
                bool enabled;
                uint64_t trait[5];
            };
            static_assert(sizeof(Entry) == 0x38);
            std::vector<ue::UObject*> traits;
            const auto entries = game::List<Entry>(game::Defaults("RosterManagerSettings"), "RosterManagerSettings", "AvailableTraits");
            for (const auto trait : game::Assets("RosterTrait"))
                if (const auto reference = game::Read<ue::FName>(trait, "RosterTrait", "Reference"))
                    if (std::ranges::any_of(entries, [name = engine::Name(*reference)](const Entry& one) { return one.enabled && engine::Name(one.name) == name; }))
                        traits.push_back(trait);
            return traits;
        }
    }

    std::vector<Officer> Officers()
    {
        std::vector<Officer> officers;
        for (const auto one : game::List<ue::UObject*>(Manager(), "RosterManager", "Characters"))
        {
            if (!one)
                continue;
            Officer officer;
            officer.key = reinterpret_cast<uint64_t>(one);
            officer.object = engine::MakeWeak(one);
            const auto word = [one](std::string_view property) {
                const auto text = game::Read<ue::FString>(one, "RosterCharacter", property);
                return text ? game::Utf8(*text) : std::string{};
            };
            officer.name = word("FirstName") + " " + word("LastName");
            officer.duty = static_cast<Duty>(game::Read<uint8_t>(one, "RosterCharacter", "State").value_or(0));
            officer.onSquad = game::Read<uint8_t>(one, "RosterCharacter", "Position").value_or(0) != 0;
            officer.stress = game::Read<float>(one, "RosterCharacter", "StressLevel").value_or(0);
            officer.missions = game::Read<int32_t>(one, "RosterCharacter", "MissionsPlayed").value_or(0);
            officer.away = game::Read<int32_t>(one, "RosterCharacter", "MissionsUntilReturn").value_or(0);
            officer.traitWorks = game::Read<bool>(one, "RosterCharacter", "bTraitUnlocked").value_or(false);
            if (const auto trait = game::Read<ue::UObject*>(one, "RosterCharacter", "Trait").value_or(nullptr))
            {
                officer.trait = TextOf(trait).name;
                officer.traitText = TextOf(trait).about;
            }
            pictures::Want(officer.key, [weak = engine::MakeWeak(game::Read<ue::UObject*>(one, "RosterCharacter", "Character").value_or(nullptr))] {
                return game::LoadSoft(weak.Get(), "CustomizationCharacter", "ProfileImage");
            });
            officers.push_back(std::move(officer));
        }
        return officers;
    }

    bool ClearStress(const Officer& officer)
    {
        const bool cleared = officer.stress > 0 && Put(officer.object.Get(), "StressLevel", 0.0f);
        ShowAgain();
        return cleared;
    }

    bool BackOnDuty(const Officer& officer)
    {
        const auto one = officer.object.Get();
        if (officer.duty != Duty::Injured && officer.duty != Duty::InTherapy)
            return false;
        // Therapy done early still did its work, like in the game's own version of this.
        if (officer.duty == Duty::InTherapy)
            Put(one, "StressLevel", 0.0f);
        const bool back = Put(one, "MissionsUntilReturn", int32_t{0}) && Put(one, "State", Duty::Available);
        ShowAgain();
        return back;
    }

    bool UnlockTrait(const Officer& officer)
    {
        const bool unlocked = !officer.traitWorks && Put(officer.object.Get(), "bTraitUnlocked", true);
        ShowAgain();
        return unlocked;
    }

    std::vector<std::string> Traits()
    {
        std::vector<std::string> names;
        for (const auto trait : Known())
            names.push_back(TextOf(trait).name);
        std::ranges::sort(names);
        return names;
    }

    bool GiveTrait(const Officer& officer, const std::string& trait)
    {
        for (const auto one : Known())
            if (TextOf(one).name == trait && officer.trait != trait)
            {
                const bool given = Put(officer.object.Get(), "Trait", one);
                ShowAgain();
                return given;
            }
        return false;
    }
}
