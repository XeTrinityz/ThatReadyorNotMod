#include "game/mission.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <unordered_map>
#include <windows.h>

#include "game/game.h"
#include "xt/core/log.h"
#include "xt/core/scan.h"
#include "xt/unreal/bounds.h"

namespace tron::mission
{
    namespace
    {
        constexpr ULONGLONG Fresh = 200;

        std::vector<Thing> things;
        ULONGLONG readAt = 0;
        engine::Weak readWorld;
        // Which number everyone got, so Suspect 3 stays Suspect 3.
        std::unordered_map<const void*, int> numbers;
        std::unordered_map<const void*, double> heights;
        int suspects = 0;
        int civilians = 0;

        bool Is(const ue::UObject* object, std::string_view className)
        {
            const auto type = object ? engine::FindClass(className) : nullptr;
            return type && engine::IsA(object, type);
        }

        bool Ask(ue::UObject* object, std::string_view function)
        {
            return object && game::Return<bool>(object, function).value_or(false);
        }

        ue::UObject* Part(const ue::UObject* object, std::string_view className, std::string_view property)
        {
            return object ? game::Read<ue::UObject*>(object, className, property).value_or(nullptr) : nullptr;
        }

        // Where something is seen. Physics moves the mesh of a body or a dropped gun and leaves the actor where it was.
        std::optional<ue::FVector> Seen(ue::UObject* actor, std::initializer_list<ue::UObject*> meshes)
        {
            for (const auto mesh : meshes)
                if (const auto box = bounds::Of(mesh))
                    return box->middle;
            return game::Where(actor);
        }

        std::optional<ue::FVector> Seen(ue::UObject* actor)
        {
            if (Is(actor, "BaseItem"))
                return Seen(actor, {Part(actor, "BaseItem", "ItemMesh")});
            if (Is(actor, "TrapActor"))
                return Seen(actor, {Part(actor, "TrapActor", "TrapMeshComponent")});
            if (Is(actor, "PickupActor"))
                return Seen(actor, {Part(actor, "PickupActor", "SkeletalMesh"), Part(actor, "PickupActor", "StaticMesh")});
            return game::Where(actor);
        }

        // How far the top of someone's body is over their middle. It moves a little with every breath, so small steps are left out.
        double Top(ue::UObject* person, double middle)
        {
            constexpr double Standing = 90, Step = 15;
            const auto [it, added] = heights.try_emplace(person, Standing);
            if (const auto box = bounds::Of(Part(person, "Character", "Mesh")))
                if (const double now = box->middle.Z + box->half.Z - middle; added || std::abs(now - it->second) > Step)
                    it->second = now;
            return it->second;
        }

        std::string ItemName(ue::UObject* item)
        {
            // Reading a text leaves a few bytes behind, so each class is only read once.
            static std::unordered_map<std::string, std::string> known;
            const auto [it, added] = known.try_emplace(game::ClassName(item));
            if (added)
            {
                const auto label = game::Read<ue::FText>(item, "BaseItem", "ItemName");
                it->second = label ? game::TextString(*label) : std::string{};
                if (it->second.empty())
                    it->second = "Weapon";
            }
            return it->second;
        }

        std::string TextOf(ue::UObject* object, std::string_view className, std::string_view property)
        {
            static std::unordered_map<std::string, std::string> known;
            const auto [it, added] = known.try_emplace(engine::Name(object));
            if (added)
                if (const auto label = game::Read<ue::FText>(object, className, property))
                    it->second = game::TextString(*label);
            return it->second;
        }

        // An officer's name from the career, or from the look they were given.
        std::string OfficerName(ue::UObject* officer)
        {
            if (const auto roster = Part(officer, "SWATCharacter", "RosterCharacter"))
                if (const auto last = game::Read<ue::FString>(roster, "RosterCharacter", "LastName"); last && last->Num > 1)
                    return game::Utf8(*last);
            static const auto look = reflect::NestedOffset("ReadyOrNotCharacter", {"Customization", "Character"});
            const auto asset = look ? ue::Read<ue::UObject*>(officer, static_cast<size_t>(*look)) : nullptr;
            auto name = asset ? engine::Name(asset) : std::string{};
            if (name.starts_with("CC_"))
                name.erase(0, 3);
            return name.empty() ? "Officer" : game::Words(name);
        }

        std::string Status(ue::UObject* person, State state, bool dead, bool down)
        {
            const bool arrested = Ask(person, "IsArrested");
            std::string text = dead ? "Dead" : down ? "Down" : arrested ? "Arrested" : state == State::GaveUp ? "Surrendered" : "";
            if (text.empty())
            {
                const auto gun = game::Return<ue::UObject*>(person, "GetEquippedWeapon").value_or(nullptr);
                text = gun ? std::format("Armed, {}", ItemName(gun)) : Ask(person, "IsSuspect") ? "No weapon in hand" : "Unarmed";
                if (Ask(person, "IsTakingHostage"))
                    text += ", has a hostage";
                else if (Ask(person, "IsHiding"))
                    text += ", hiding";
            }
            if (Ask(person, "IsWearingExplosiveVest"))
                text += ", bomb vest";
            if (state == State::Unreported)
                text += ", not reported";
            return text;
        }

        void AddPeople(ue::UObject* state)
        {
            for (const auto person : game::List<ue::UObject*>(state, "ReadyOrNotGameState", "AllAICharacters"))
            {
                if (!person || engine::IsTemplate(person))
                    continue;
                Thing thing{engine::MakeWeak(person)};
                if (Is(person, "TrailerSWATCharacter"))
                    continue;
                if (Is(person, "SWATCharacter"))
                    thing.kind = Kind::Officer;
                else if (Ask(person, "IsSuspect"))
                    thing.kind = Kind::Suspect;
                else if (Ask(person, "IsCivilian"))
                    thing.kind = Kind::Civilian;
                else
                    continue;
                const auto at = game::Where(person);
                if (!at)
                    continue;
                thing.at = *at;
                const bool down = Ask(person, "IsIncapacitated");
                const bool dead = !down && Ask(person, "IsDeadOrUnconscious");
                const float most = game::Return<float>(person, "GetMaxHealth").value_or(0);
                thing.health = dead ? 0 : most > 0 ? std::clamp(game::Return<float>(person, "GetCurrentHealth").value_or(0) / most, 0.01f, 1.0f) : 1;
                if (thing.kind == Kind::Officer)
                {
                    thing.label = OfficerName(person);
                    thing.state = dead || down ? State::Unreported : State::Done;
                    thing.detail = dead ? "Dead" : down ? "Down" : "Officer";
                }
                else
                {
                    if (dead || down || Ask(person, "IsArrested"))
                        thing.state = Ask(person, "HasBeenReported") ? State::Done : State::Unreported;
                    else
                        thing.state = Ask(person, "IsSurrendered") ? State::GaveUp : State::Loose;
                    const bool suspect = thing.kind == Kind::Suspect;
                    const auto [it, added] = numbers.try_emplace(person, 0);
                    if (added)
                        it->second = suspect ? ++suspects : ++civilians;
                    thing.label = std::format("{} {}", suspect ? "Suspect" : "Civilian", it->second);
                    thing.detail = Status(person, thing.state, dead, down);
                }
                thing.lying = thing.state == State::Unreported || Ask(person, "IsArrested") || dead;
                if (thing.lying)
                    thing.at = Seen(person, {Part(person, "Character", "Mesh")}).value_or(thing.at);
                else
                    thing.top = Top(person, at->Z);
                things.push_back(std::move(thing));
            }
        }

        bool Collectable(ue::UObject* component)
        {
            return component && Ask(component, "CanBeCollected") && !Ask(component, "IsEvidenceCollected");
        }

        bool Armed(ue::UObject* trap)
        {
            // ReadyOrNot.ETrapState.
            constexpr uint8_t Live = 0;
            return game::Read<uint8_t>(trap, "TrapActor", "TrapStatus").value_or(1) == Live;
        }

        void AddObjects(ue::UObject* state)
        {
            const auto add = [](ue::UObject* actor, Kind kind, std::string label, std::string detail) {
                if (const auto at = Seen(actor))
                    things.push_back({engine::MakeWeak(actor), kind, State::Loose, std::move(label), std::move(detail), *at});
            };
            for (const auto evidence : game::List<ue::UObject*>(state, "ReadyOrNotGameState", "AllEvidenceActors"))
                if (Collectable(Part(evidence, "EvidenceActor", "EvidenceComponent")))
                {
                    auto name = TextOf(evidence, "EvidenceActor", "EvidenceName");
                    add(evidence, Kind::Evidence, name.empty() ? "Evidence" : std::move(name), "Evidence");
                }
            for (const auto item : game::List<ue::UObject*>(state, "ReadyOrNotGameState", "AllItems"))
                if (item && Is(item, "BaseWeapon") && !game::Read<bool>(item, "BaseItem", "bInInventory").value_or(true) &&
                    !Part(item, "Actor", "Owner") && Collectable(Part(item, "BaseItem", "EvidenceComponent")))
                    add(item, Kind::Evidence, ItemName(item), "Dropped weapon");
            for (const auto body : game::List<ue::UObject*>(state, "ReadyOrNotGameState", "AllReportableActors"))
                if (body && game::Read<bool>(body, "ReportableActor", "bReportableEnabled").value_or(false) &&
                    !game::Read<bool>(body, "ReportableActor", "bHasBeenReported").value_or(true))
                {
                    auto name = TextOf(body, "ReportableActor", "ReportableName");
                    add(body, Kind::Report, name.empty() ? "Something to Report" : std::move(name), "Call it in");
                }
            for (const auto trap : game::List<ue::UObject*>(state, "ReadyOrNotGameState", "AllDoorTrapActors"))
                if (trap && !game::Flag(trap, "bHidden").value_or(false) && Armed(trap))
                {
                    const auto type = game::Read<ue::FString>(trap, "TrapActor", "TrapName");
                    auto name = type ? game::Utf8(*type) : std::string{};
                    add(trap, Kind::Trap, name.empty() ? "Door Trap" : name + " Trap", "On a door");
                }
        }

        void Refill()
        {
            const auto world = engine::World();
            if (readWorld.Get() != world)
            {
                readWorld = engine::MakeWeak(world);
                numbers.clear();
                heights.clear();
                suspects = civilians = 0;
            }
            things.clear();
            const auto state = game::InMission() ? game::State() : nullptr;
            if (!state)
                return;
            AddPeople(state);
            AddObjects(state);
        }

        ue::UObject* Cuffs()
        {
            const auto type = engine::FindClass("Zipcuffs");
            for (const auto item : Items(game::Pawn()))
                if (type && engine::IsA(item, type))
                    return item;
            return nullptr;
        }

        // Marks evidence as secured, what the end of holding the button on it runs.
        using CollectFn = void (*)(ue::UObject* component, bool byOwner);
        CollectFn CollectAt()
        {
            static const auto at = [] {
                constexpr uintptr_t FromStart = 0xCB;
                const auto inside = scan::Need("collecting evidence", "48 8D 8F E0 18 00 00 E8 ?? ?? ?? ?? 0F B6 83 D1 00 00 00", "Secure Evidence won't work");
                return inside ? *inside - FromStart : 0;
            }();
            return reinterpret_cast<CollectFn>(at);
        }
    }

    std::vector<ue::UObject*> Items(ue::UObject* character)
    {
        auto items = game::List<ue::UObject*>(Part(character, "ReadyOrNotCharacter", "InventoryComp"), "InventoryComponent", "InventoryItems");
        std::erase(items, nullptr);
        return items;
    }

    int FillMagazines(ue::UObject* character, bool loaded)
    {
        // ReadyOrNot.Magazine.
        struct Magazine
        {
            uint16_t ammo;
            uint16_t type;
        };
        const auto offset = reflect::Offset("BaseMagazineWeapon", "Magazines");
        int filled = 0;
        for (const auto gun : Items(character))
        {
            if (!offset || !Is(gun, "BaseMagazineWeapon"))
                continue;
            const auto magazines = ue::Read<ue::TArray<Magazine>>(gun, static_cast<size_t>(*offset));
            const auto current = game::Read<int32_t>(gun, "BaseMagazineWeapon", "MagIndex").value_or(0);
            const auto most = static_cast<uint16_t>(game::Read<float>(gun, "BaseMagazineWeapon", "AmmoMax").value_or(0));
            for (int32_t i = 0; magazines.Data && i < magazines.Num; ++i)
                if ((loaded || i != current) && magazines.Data[i].ammo < most)
                {
                    magazines.Data[i].ammo = most;
                    ++filled;
                }
        }
        return filled;
    }

    const std::vector<Thing>& Things(bool fresh)
    {
        const ULONGLONG now = GetTickCount64();
        if (fresh || now - readAt >= Fresh)
        {
            readAt = now;
            Refill();
        }
        return things;
    }

    const Thing* Find(uint64_t key)
    {
        const auto& all = Things(true);
        const auto it = std::ranges::find(all, key, &Thing::Key);
        return it == all.end() ? nullptr : &*it;
    }

    bool Surrender(const Thing& person)
    {
        const auto who = person.actor.Get();
        return who && person.kind != Kind::Officer && person.state == State::Loose && game::Call(who, "Surrender");
    }

    bool Arrest(const Thing& person)
    {
        const auto who = person.actor.Get();
        const auto cuffs = Cuffs();
        if (!who || !cuffs || person.kind == Kind::Officer || !person.Alive() || Ask(who, "IsArrested"))
            return false;
        if (person.state == State::Loose)
            game::Call(who, "Surrender");
        return game::Call(who, "ArrestComplete", [&](game::Params& params) {
            return params.Set<ue::UObject*>("PlayerMakingArrest", game::Pawn()) && params.Set<ue::UObject*>("Zipcuffs", cuffs);
        });
    }

    bool Report(const Thing& thing)
    {
        const auto what = thing.actor.Get();
        if (!what || (thing.kind != Kind::Report && thing.state != State::Unreported))
            return false;
        return game::Call(game::Pawn(), "Server_ReportToTOC", [&](game::Params& params) {
            return params.Set<ue::UObject*>("Actor", what) && params.Set("bPlayAnimation", false) && params.Set("bTocResponse", false);
        });
    }

    bool Collect(const Thing& evidence)
    {
        const auto what = evidence.actor.Get();
        const auto collect = CollectAt();
        const auto component = !what || evidence.kind != Kind::Evidence ? nullptr
                               : Is(what, "BaseItem")                   ? Part(what, "BaseItem", "EvidenceComponent")
                                                                        : Part(what, "EvidenceActor", "EvidenceComponent");
        const auto collector = reflect::Offset("EvidenceComponent", "CollectingCharacter");
        if (!collect || !component || !collector || !Collectable(component))
            return false;
        *reinterpret_cast<ue::UObject**>(reinterpret_cast<uint8_t*>(component) + *collector) = game::Pawn();
        collect(component, false);
        return true;
    }

    bool Disarm(const Thing& trap)
    {
        const auto what = trap.actor.Get();
        if (!what || trap.kind != Kind::Trap)
            return false;
        game::Call(what, "OnTrapDisarmed", [](game::Params& params) { return params.Set<ue::UObject*>("DisarmedBy", game::Pawn()); });
        return !Armed(what);
    }

    bool Heal(ue::UObject* character)
    {
        const auto health = Part(character, "ReadyOrNotCharacter", "CharacterHealth");
        if (!health || !Ask(character, "IsActive"))
            return false;
        game::Call(character, "ResetHealth");
        game::Call(health, "ResetAllLimbHealth");
        // Full health alone leaves them listed as injured.
        constexpr uint8_t Healthy = 0;
        game::Call(health, "SetHealthStatus", [](game::Params& params) { return params.Set("NewHealthStatus", Healthy); });
        ForgetHits(character);
        return true;
    }

    void ForgetHits(ue::UObject* character)
    {
        if (const auto health = Part(character, "ReadyOrNotCharacter", "CharacterHealth"))
            game::Call(health, "ResetAllLimbTickets");
        // The figure on the HUD keeps a hit limb red for the rest of the mission, whatever the health says.
        constexpr const char* Hud = "W_HumanCharacter_HUD_V2_C";
        constexpr const char* Figure = "W_DamagePaperdoll_C";
        const auto hud = Part(character, "PlayerCharacter", "HumanCharacterWidget_V2");
        for (const auto field : {"W_DamagePaperdoll", "Paperdoll"})
        {
            const auto figure = Is(hud, Hud) ? Part(hud, Hud, field) : nullptr;
            if (!Is(figure, Figure))
                continue;
            for (const std::string limb : {"Head", "Body", "LeftArm", "RightArm", "LeftLeg", "RightLeg"})
            {
                if (const auto hurt = reflect::Offset(Figure, "bDamaged" + limb))
                    *(reinterpret_cast<uint8_t*>(figure) + *hurt) = 0;
                constexpr uint8_t Hidden = 2;
                // New gear clears the mark above and leaves the red showing, so the pictures are checked themselves.
                for (const auto image : game::List<ue::UObject*>(figure, Figure, limb + "Images"))
                    if (game::Read<uint8_t>(image, "Widget", "Visibility").value_or(Hidden) != Hidden)
                        game::Call(image, "SetVisibility", [](game::Params& params) { return params.Set("InVisibility", Hidden); });
            }
        }
    }

    Score Now()
    {
        Score score;
        const auto scoring = Part(game::State(), "ReadyOrNotGameState", "ScoringManager");
        if (!scoring)
            return score;
        game::Call(scoring, "GetTotalScore", {}, [&](game::Params& params) { score.points = params.Get<int32_t>("TotalScore").value_or(0); });
        game::Call(scoring, "GetTotalScorePool", {}, [&](game::Params& params) { score.most = params.Get<int32_t>("MaxScore").value_or(0); });
        if (const auto grade = game::Return<ue::FString>(scoring, "CalculateGradeLetterFromPlayerScore"))
            score.grade = game::Utf8(*grade);
        return score;
    }

    std::vector<ue::UObject*> UsedGear(ue::UObject* character)
    {
        const auto inventory = Part(character, "ReadyOrNotCharacter", "InventoryComp");
        std::vector<ue::UObject*> missing;
        for (const auto slots : {"GrenadeSlots", "TacticalSlots"})
        {
            const auto offset = reflect::NestedOffset("InventoryComponent", {"LastEquippedLoadout", slots});
            if (!inventory || !offset)
                continue;
            const auto list = ue::Read<ue::TArray<ue::UObject*>>(inventory, static_cast<size_t>(*offset));
            if (list.Data && list.Num > 0)
                missing.insert(missing.end(), list.Data, list.Data + list.Num);
        }
        std::erase(missing, nullptr);
        for (const auto item : Items(character))
            if (const auto it = std::ranges::find(missing, reinterpret_cast<ue::UObject*>(ue::ClassOf(item))); it != missing.end())
                missing.erase(it);
        return missing;
    }

    bool GiveBack(ue::UObject* character, ue::UObject* type)
    {
        const auto inventory = Part(character, "ReadyOrNotCharacter", "InventoryComp");
        const auto at = game::Where(character);
        const auto item = inventory && at ? game::Spawn(type, *at) : nullptr;
        return item && game::Return<bool>(inventory, "AddInventoryItem", [item](game::Params& params) {
            return params.Set<ue::UObject*>("Item", item);
        }).value_or(false);
    }
}
