#include "pages/pages.h"

#include <algorithm>

#include "game/armory.h"
#include "game/combat.h"
#include "game/mission.h"
#include "game/pictures.h"
#include "pages/common.h"
#include "xt/input/wndproc.h"

namespace tron::pages
{
    namespace
    {
        std::vector<ue::UObject*> Guns(const char* className)
        {
            const auto type = engine::FindClass(className);
            auto items = mission::Items(game::Pawn());
            std::erase_if(items, [type](ue::UObject* item) { return !type || !engine::IsA(item, type); });
            return items;
        }

        // Only the player's guns, so suspects don't shoot better too.
        tuning::Source Mine(const char* property)
        {
            return {.className = "BaseWeapon", .property = property, .pick = [] { return Guns("BaseWeapon"); }};
        }

        Toggle* SpareAmmo()
        {
            auto* row = catalog::Make<Toggle>("weapons.ammo.reserve", "Infinite Ammo", "Your spare magazines stay full");
            Lock(*row);
            row->tick = [pace = Pace(250)]() mutable {
                if (pace.Due())
                    mission::FillMagazines(game::Pawn(), false);
            };
            return row;
        }

        Toggle* NoReload()
        {
            auto* row = catalog::Make<Toggle>("weapons.ammo.clip", "No Reload", "The magazine stays full");
            Lock(*row);
            row->tick = [row] {
                for (const auto gun : Guns("BaseMagazineWeapon"))
                    game::HoldFlag(row, gun, "bInfiniteAmmo", true);
            };
            return row;
        }

        Toggle* Gear()
        {
            auto* row = catalog::Make<Toggle>("weapons.ammo.gear", "Infinite Gear", "Used grenades and devices come back");
            Lock(*row);
            row->tick = [pace = Pace(1000)]() mutable {
                if (!pace.Due())
                    return;
                for (const auto type : mission::UsedGear(game::Pawn()))
                    mission::GiveBack(game::Pawn(), type);
            };
            return row;
        }

        // A reload lasts as long as its animation, on the arms, the body and the gun alike.
        Slider* ReloadSpeed()
        {
            auto* row = catalog::Make<Slider>("weapons.handling.reload", "Reload Speed", "How fast you change magazines", 50.0f, 400.0f, 10.0f, 100.0f, "%");
            Lock(*row);
            row->tick = [row] {
                const auto offset = reflect::Offset("SkeletalMeshComponent", "GlobalAnimRateScale");
                const auto me = game::Pawn();
                if (!offset || !me)
                    return;
                const auto quicken = [&](ue::UObject* mesh, bool reloading) {
                    if (mesh)
                        track::Write<float>(row, mesh, *offset, track::Original<float>(row, mesh, *offset) * (reloading ? row->Value() / 100 : 1));
                };
                bool any = false;
                for (const auto gun : Guns("BaseMagazineWeapon"))
                {
                    const bool reloading = game::Read<bool>(gun, "BaseMagazineWeapon", "bReloading").value_or(false);
                    any |= reloading;
                    quicken(game::Read<ue::UObject*>(gun, "BaseItem", "ItemMesh").value_or(nullptr), reloading);
                }
                quicken(game::Read<ue::UObject*>(me, "PlayerCharacter", "Mesh1P").value_or(nullptr), any);
                quicken(game::Read<ue::UObject*>(me, "Character", "Mesh").value_or(nullptr), any);
            };
            return row;
        }

        // Guns without an automatic mode get it in place of single fire.
        Toggle* FullAuto()
        {
            auto* row = catalog::Make<Toggle>("weapons.handling.auto", "Full Auto", "Pistols and shotguns too");
            Lock(*row);
            row->tick = [row] {
                // ReadyOrNot.EFireMode.
                enum : uint8_t
                {
                    Single = 0,
                    Auto = 1,
                };
                const auto current = reflect::Offset("BaseWeapon", "CurrentFireMode");
                const auto list = reflect::Offset("BaseWeapon", "AvailableFireModes");
                if (!current || !list)
                    return;
                for (const auto gun : Guns("BaseMagazineWeapon"))
                {
                    const auto modes = ue::Read<ue::TArray<uint8_t>>(gun, static_cast<size_t>(*list));
                    if (!modes.Data || modes.Num != 1 || modes.Data[0] != Single)
                        continue;
                    track::Write<uint8_t>(row, gun, *current, Auto);
                }
            };
            return row;
        }

        void Refill(Browser* browser)
        {
            std::vector<xt::browse::Entry> entries;
            for (const auto& item : armory::All())
            {
                xt::browse::Entry entry;
                entry.key = item.key;
                entry.name = item.name;
                entry.detail = item.round;
                entry.tags = item.lookup;
                entry.category = static_cast<int>(item.kind);
                const int carried = armory::Carried(item);
                entry.values = {item.damage, item.rate, static_cast<float>(carried)};
                entry.state = !item.owned ? 2 : carried ? 0 : 1;
                entries.push_back(std::move(entry));
            }
            browser->Set(std::move(entries));
        }

        void AddArmory(catalog::Page& page)
        {
            auto* browser = catalog::Make<Browser>("weapons.armory.list", "Armory", "Any gun or tool, in any mission");
            browser->categories = {{"Rifles", "rifle", "rose"}, {"Submachine Guns", "smg", "blue"}, {"Shotguns", "shotgun", "amber"},
                {"Less Lethal", "taser", "teal"}, {"Launchers", "launcher", "purple"}, {"Sidearms", "pistol", "rose"}, {"Gear", "grenade", "emerald"},
                {"Long Tactical", "battering-ram", "cyan"}};
            const auto number = [](const char* unit) {
                return [unit](float value) { return value < 0 ? std::string{} : std::format("{:.0f}{}", value, unit); };
            };
            browser->columns = {{"Damage", "", number("")}, {"Fire Rate", "", number(" RPM")}, {"Carried", "", {}}};
            browser->states = {"Carried", "Not Carried", "DLC Needed"};
            browser->art = &pictures::Art;
            browser->primary.label = "Take It";
            browser->primary.help = "Into your hands, only for this mission";
            browser->primary.run = [browser](const xt::browse::Entry& entry, int) -> xt::browse::Outcome {
                const auto item = armory::Find(entry.key);
                if (!item)
                    return {"Not in the game's armory anymore", true};
                const bool given = armory::Give(*item);
                Refill(browser);
                return given ? xt::browse::Outcome{"You have the " + item->name} : xt::browse::Outcome{"The game wouldn't hand it over", true};
            };
            browser->lock = [](const xt::browse::Entry& entry) -> std::string { return entry.state == 2 ? "You don't own its DLC" : ""; };
            browser->wait = NeedsGame();
            browser->block = &HostOnly;
            auto* loadout = JobButton("weapons.armory.loadout", "Open Loadout", "The game's own gear screen, anywhere", [] {
                input::Close();
                PostJob([] {
                    if (!armory::OpenLoadout())
                        Alert(L"The game wouldn't open it");
                });
            });
            Lock(*loadout);
            browser->extras = {loadout};
            catalog::AddBrowser(page, "Armory", browser);
            ticker::WhileMenuOpen([browser, pace = Pace(1000)]() mutable {
                if (browser->Listed() && game::HasSave() && pace.Due())
                    Refill(browser);
            });
        }
    }

    void AddWeapons()
    {
        auto& page = catalog::AddPage("Weapons", "crosshair");
        auto& tab = catalog::AddTab(page, "General");
        catalog::Add(tab, "Ammo", {SpareAmmo(), NoReload(), Gear()}).Look("magazine", "amber");

        const auto rule = [](Feature* row) {
            Lock(*row);
            row->wait = [first = row->wait]() -> std::string { return combat::Failed() ? NoHook : first(); };
        };
        auto* kill = catalog::Make<Toggle>("weapons.damage.onehit", "One-Hit Kills", "Any hit of yours kills a suspect");
        rule(kill);
        kill->tick = [] { combat::rules.oneHit = true; };
        kill->restore = [] { combat::rules.oneHit = false; };
        auto* damage = catalog::Make<Slider>("weapons.damage.dealt", "Damage", "How hard you hit suspects", 10.0f, 500.0f, 10.0f, 100.0f, "%");
        rule(damage);
        damage->tick = [damage] { combat::rules.dealt = damage->Value() / 100; };
        damage->restore = [] { combat::rules.dealt = 1.0f; };
        auto* rate = catalog::Make<Slider>("weapons.damage.rate", "Fire Rate", "How fast your guns fire", 50.0f, 300.0f, 10.0f, 100.0f, "%");
        Hold(rate, {Mine("FireRate")}, [](Slider* slider, double original) { return original * 100.0 / slider->Value(); });
        catalog::Add(tab, "Damage", {kill, damage, rate}).Look("flame", "rose");

        catalog::Add(tab, "Handling",
            {ScaleSlider("weapons.handling.recoil", "Recoil", "How far shots kick your aim", 0, 200, 10,
                {Mine("RecoilFireStrength"), Mine("RecoilFireStrengthFirst"), Mine("RecoilAngleStrength"), Mine("RecoilPattern"),
                    Mine("RecoilRotationBuildup"), Mine("RecoilPositionBuildup"), Mine("RecoilMultiplierPitch"), Mine("RecoilMultiplierYaw")}),
                ReloadSpeed(), FullAuto()})
            .Look("rifle", "blue");
        AddArmory(page);
    }
}
