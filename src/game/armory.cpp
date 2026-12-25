#include "game/armory.h"

#include <algorithm>
#include <optional>
#include <unordered_set>

#include "game/game.h"
#include "game/mission.h"
#include "game/pictures.h"
#include "xt/core/log.h"

namespace tron::armory
{
    namespace
    {
        // ReadyOrNot.EItemType.
        enum : uint8_t
        {
            Rifles = 1,
            Smgs = 2,
            MachineGuns = 3,
            Shotguns = 4,
            Snipers = 5,
            PistolsLethal = 6,
            PistolsNonLethal = 7,
            PrimaryNonLethal = 8,
            Launchers = 9,
        };

        std::optional<Kind> KindOf(std::string_view list, uint8_t type)
        {
            if (list == "GetTacticalItems")
                return Kind::Gear;
            if (list == "GetLongTacticalItems")
                return Kind::LongTactical;
            switch (type)
            {
            case Rifles:
            case MachineGuns:
            case Snipers:
                return Kind::Rifle;
            case Smgs:
                return Kind::Smg;
            case Shotguns:
                return Kind::Shotgun;
            case PistolsLethal:
                return Kind::Sidearm;
            case PistolsNonLethal:
            case PrimaryNonLethal:
                return Kind::LessLethal;
            case Launchers:
                return Kind::Launcher;
            default:
                return std::nullopt;
            }
        }

        // The game's own answer, by EGameVersionRestriction. Everyone has the first two.
        bool Licensed(ue::UObject* defaults)
        {
            struct Element
            {
                int32_t version;
                bool owned;
                int32_t next;
                int32_t index;
            };
            static_assert(sizeof(Element) == 16);
            const auto locks = game::List<int32_t>(defaults, "BaseItem", "LockedToDLC");
            if (locks.empty())
                return true;
            const auto owned = game::List<Element>(game::Instance(), "ReadyOrNotGameInstance", "OwnedDLCMap");
            constexpr int32_t Base = 1;
            return std::ranges::any_of(locks, [&owned](int32_t lock) {
                return lock <= Base || std::ranges::any_of(owned, [lock](const Element& one) { return one.version == lock && one.owned; });
            });
        }

        // The loadout screen has no picture for these, only the HUD.
        ue::UObject* HudIcon(const std::string& lookup)
        {
            if (lookup == "Taser7")
                return game::LoadAsset(L"/Game/ReadyOrNot/UI/PlanningV3/Weapons/Taser_Icon");
            if (lookup == "9Banger")
                return game::LoadAsset(L"/Game/ReadyOrNot/UI/HUD_Revised/Matt/9Bang_Icon");
            return nullptr;
        }

        std::vector<Item> Read()
        {
            std::vector<Item> items;
            const auto manager = game::Read<ue::UObject*>(game::Instance(), "ReadyOrNotGameInstance", "LoadoutManager").value_or(nullptr);
            if (!manager)
                return items;
            for (const auto list : {"GetPrimaryWeapons", "GetSecondaryWeapons", "GetTacticalItems", "GetLongTacticalItems"})
            {
                std::vector<ue::UObject*> found;
                game::Call(manager, list, {}, [&found](game::Params& params) { found = params.Array<ue::UObject*>("ReturnValue"); });
                for (const auto defaults : found)
                {
                    const auto lookup = defaults ? game::Read<ue::FName>(defaults, "BaseItem", "LookupTableIdx") : std::nullopt;
                    const auto kind = KindOf(list, game::Read<uint8_t>(defaults, "BaseItem", "ItemType").value_or(0));
                    if (!lookup || !kind)
                        continue;
                    Item item;
                    item.lookup = engine::Name(*lookup);
                    // The one suspects carry shares its name with the player's.
                    if (item.lookup.starts_with("Suspect_") || item.lookup == "None")
                        continue;
                    item.kind = *kind;
                    item.type = engine::MakeWeak(reinterpret_cast<ue::UObject*>(ue::ClassOf(defaults)));
                    item.key = std::hash<std::string>{}(item.lookup) | 1;
                    const auto label = game::Read<ue::FText>(defaults, "BaseItem", "ItemName");
                    item.name = label ? game::TextString(*label) : item.lookup;
                    item.owned = Licensed(defaults);
                    const auto gun = engine::FindClass("BaseMagazineWeapon");
                    if (gun && engine::IsA(defaults, gun))
                    {
                        if (const auto round = game::Read<ue::FText>(defaults, "BaseMagazineWeapon", "RoundSize"))
                            item.round = game::TextString(*round);
                        const float damage = game::Read<float>(defaults, "BaseWeapon", "Damage").value_or(0);
                        const float between = game::Read<float>(defaults, "BaseWeapon", "FireRate").value_or(0);
                        if (damage > 0 && *kind != Kind::Launcher)
                            item.damage = damage;
                        if (between > 0 && *kind != Kind::Launcher)
                            item.rate = 60 / between;
                    }
                    pictures::Want(item.key, [weak = engine::MakeWeak(defaults), lookup = item.lookup] {
                        const auto icon = game::LoadSoft(weak.Get(), "BaseItem", "ItemIcon");
                        return icon ? icon : HudIcon(lookup);
                    });
                    items.push_back(std::move(item));
                }
            }
            if (!items.empty())
                log::Info("armory has {} items", items.size());
            return items;
        }
    }

    const std::vector<Item>& All()
    {
        static std::vector<Item> items;
        if (items.empty())
            items = Read();
        return items;
    }

    const Item* Find(uint64_t key)
    {
        const auto& items = All();
        const auto it = std::ranges::find(items, key, &Item::key);
        return it == items.end() ? nullptr : &*it;
    }

    int Carried(const Item& item)
    {
        const auto type = item.type.Get();
        return static_cast<int>(std::ranges::count_if(mission::Items(game::Pawn()), [type](ue::UObject* carried) {
            return reinterpret_cast<ue::UObject*>(ue::ClassOf(carried)) == type;
        }));
    }

    bool Give(const Item& item)
    {
        const std::wstring wide(item.lookup.begin(), item.lookup.end());
        const auto size = static_cast<int32_t>(wide.size() + 1);
        const ue::FString text{wide.c_str(), size, size};
        const int before = Carried(item);
        return game::Call(game::Controller(), "Server_Equip", [&text](game::Params& params) { return params.Set("ItemName", text); }) &&
               Carried(item) > before;
    }

    bool OpenLoadout()
    {
        const auto world = engine::World();
        return world && game::Call(game::Defaults("ReadyOrNotGameState"), "HandleOpenLoadout",
                            [world](game::Params& params) { return params.Set("World", world); });
    }
}
