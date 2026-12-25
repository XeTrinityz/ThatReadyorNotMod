#include "pages/pages.h"

#include <algorithm>
#include <cmath>

#include "game/combat.h"
#include "game/mission.h"
#include "game/pictures.h"
#include "game/roster.h"
#include "game/traits.h"
#include "pages/common.h"

namespace tron::pages
{
    namespace
    {
        // The officers with you. Yours isn't among them.
        std::vector<mission::Thing> Officers()
        {
            auto all = mission::Things(true);
            std::erase_if(all, [](const mission::Thing& thing) {
                return thing.kind != mission::Kind::Officer || !thing.actor.Get() || thing.actor.Get() == game::Pawn();
            });
            return all;
        }

        Button* EveryoneButton(const char* id, const char* label, const char* help, bool (*run)(ue::UObject*), const wchar_t* nobody)
        {
            auto* row = JobButton(id, label, help, [run, nobody] {
                PostJob([run, nobody] {
                    const auto officers = Officers();
                    if (officers.empty())
                        return Alert(L"You're on your own here");
                    int count = 0;
                    for (const auto& officer : officers)
                        count += run(officer.actor.Get());
                    if (!count)
                        return Alert(nobody);
                    Tell(std::format(L"{} officer{}", count, count == 1 ? L"" : L"s"));
                });
            });
            Lock(*row);
            return row;
        }

        void Refill(Browser* browser)
        {
            std::vector<xt::browse::Entry> entries;
            for (const auto& officer : roster::Officers())
            {
                xt::browse::Entry entry;
                entry.key = officer.key;
                entry.name = officer.name;
                entry.category = officer.onSquad ? 0 : 1;
                // From here on the game lets you send them to therapy.
                static const float Stressed = game::Read<float>(game::Defaults("RosterManagerSettings"), "RosterManagerSettings", "MinimumStressForTherapy").value_or(0.5f);
                entry.state = officer.duty == roster::Duty::InTherapy ? 2 : officer.duty == roster::Duty::Injured ? 3 : officer.stress >= Stressed ? 1 : 0;
                entry.detail = entry.state ? browser->states[static_cast<size_t>(entry.state)] : officer.trait;
                entry.values = {std::round(officer.stress * 100), static_cast<float>(officer.missions)};
                entry.about = std::format("Trait: {}{}\n{}", officer.trait, officer.traitWorks ? "" : " (locked)", officer.traitText);
                if (officer.away > 0)
                    entry.about = std::format("Back in: {} mission{}\n", officer.away, officer.away == 1 ? "" : "s") + entry.about;
                entries.push_back(std::move(entry));
            }
            browser->Set(std::move(entries));
        }

        // Runs something for the officer picked in the list, who may be gone since it was drawn.
        template <class Job>
        xt::browse::Outcome For(Browser* browser, uint64_t key, Job job)
        {
            const auto officers = roster::Officers();
            const auto officer = std::ranges::find(officers, key, &roster::Officer::key);
            if (officer == officers.end())
                return {"They've left the force", true};
            const xt::browse::Outcome said = job(*officer);
            Refill(browser);
            return said;
        }

        void AddOfficers(catalog::Page& page)
        {
            auto* browser = catalog::Make<Browser>("squad.officers.list", "Officers", "Everyone on your career's roster");
            browser->categories = {{"On the Squad", "shield", "blue"}, {"In Reserve", "users", "emerald"}};
            browser->states = {"Ready", "Stressed", "In Therapy", "Incapacitated"};
            browser->columns = {{"Stress", "", [](float percent) { return std::format("{:.0f}%", percent); }}, {"Missions", "", {}}};
            browser->art = &pictures::Art;
            browser->primary.label = "Clear Stress";
            browser->primary.help = "Back to 0%";
            browser->primary.confirm = "Their stress goes to 0%. It's saved with your career.";
            browser->primary.many = true;
            browser->primary.run = [browser](const xt::browse::Entry& entry, int) {
                return For(browser, entry.key, [](const roster::Officer& officer) -> xt::browse::Outcome {
                    return roster::ClearStress(officer) ? xt::browse::Outcome{"No stress left"} : xt::browse::Outcome{"They aren't stressed", true};
                });
            };
            browser->secondary.label = "Back on Duty";
            browser->secondary.help = "Out of therapy or hospital";
            browser->secondary.confirm = "They're ready for the next mission. It's saved with your career.";
            browser->secondary.many = true;
            browser->secondary.run = [browser](const xt::browse::Entry& entry, int) {
                return For(browser, entry.key, [](const roster::Officer& officer) -> xt::browse::Outcome {
                    return roster::BackOnDuty(officer) ? xt::browse::Outcome{"Ready for duty"} : xt::browse::Outcome{"They're on duty already", true};
                });
            };
            auto* unlock = JobButton("squad.officers.unlock", "Unlock Trait", "Without the missions it takes", [browser] {
                const auto picked = browser->SelectedEntry();
                PostJob([browser, key = picked ? picked->key : 0] {
                    const auto said = For(browser, key, [](const roster::Officer& officer) -> xt::browse::Outcome {
                        return roster::UnlockTrait(officer) ? xt::browse::Outcome{"It works now"} : xt::browse::Outcome{"It's unlocked already", true};
                    });
                    report::Say(std::wstring(said.text.begin(), said.text.end()), said.failed);
                });
            });
            unlock->confirm = "Their trait works from the next mission on. It's saved with your career.";
            auto* trait = catalog::Make<Choice>("squad.officers.trait", "Trait", "The one Set Trait gives them", std::vector<std::string>{"None"});
            trait->saved = false;
            auto* swap = JobButton("squad.officers.swap", "Set Trait", "Swaps theirs for the one picked", [browser, trait] {
                const auto picked = browser->SelectedEntry();
                PostJob([browser, trait, key = picked ? picked->key : 0] {
                    const auto said = For(browser, key, [trait](const roster::Officer& officer) -> xt::browse::Outcome {
                        return roster::GiveTrait(officer, trait->Selected()) ? xt::browse::Outcome{"Trait set"} : xt::browse::Outcome{"They have that one", true};
                    });
                    report::Say(std::wstring(said.text.begin(), said.text.end()), said.failed);
                });
            });
            swap->confirm = "Their old trait is replaced. It's saved with your career.";
            for (Feature* row : std::initializer_list<Feature*>{unlock, trait, swap})
            {
                Lock(*row, nullptr, &game::InCareer);
                row->block = Also(row->block, [browser]() -> std::string { return browser->Locked(); });
            }
            browser->more = [unlock, trait, swap](const xt::browse::Entry&) { return std::vector<Feature*>{unlock, trait, swap}; };
            browser->wait = NeedsGame(nullptr, &game::InCareer);
            browser->block = &HostOnly;
            catalog::AddBrowser(page, "Officers", browser);
            ticker::WhileMenuOpen([browser, trait, pace = Pace(1000)]() mutable {
                if (!browser->Listed() || !game::InCareer() || !pace.Due())
                    return;
                Refill(browser);
                trait->Offer(roster::Traits());
            });
        }

        // The numbers behind stress and deaths, which the game reads as a mission ends.
        tuning::Source Setting(const char* property)
        {
            return {.className = "RosterManagerSettings", .property = property, .defaults = true};
        }

        Slider* Stress()
        {
            auto* row = ScaleSlider("squad.career.stress", "Officer Stress", "How fast missions wear them out", 0, 200, 10,
                {Setting("StressGainForOfficerFired"), Setting("StressGainForOfficerKilled"), Setting("StressGainForPlayerKilled"),
                    Setting("StressGainForExfil"), Setting("StressGainForActiveShooterExfil"), Setting("StressGainForOfficerNotExfil"),
                    Setting("StressGainForFriendlyKilledByPlayer"), Setting("StressGainForFriendlyKilledByPlayerBase"),
                    Setting("MinBaseStressGainForKill"), Setting("MaxBaseStressGainForKill")});
            row->wait = NeedsGame(nullptr, &game::HasSave);
            return row;
        }

        Toggle* NoDeaths()
        {
            auto* row = catalog::Make<Toggle>("squad.career.deaths", "No Officer Deaths", "Officers who go down always come back");
            Hold(row, {Setting("DeathChance")}, [](Toggle*, double) { return 0.0; });
            row->wait = NeedsGame(nullptr, &game::HasSave);
            return row;
        }

        Toggle* RuleToggle(const char* id, const char* label, const char* help, std::atomic<bool>& rule,
            bool (*failed)() = &combat::Failed)
        {
            auto* row = catalog::Make<Toggle>(id, label, help);
            Lock(*row);
            row->wait = Also(row->wait, [failed]() -> std::string { return failed() ? NoHook : ""; });
            row->tick = [&rule] { rule = true; };
            row->restore = [&rule] { rule = false; };
            return row;
        }

        // The game reads the number when it puts a lobby up and again to close a full one.
        Slider* PlayerLimit()
        {
            auto* row = catalog::Make<Slider>("squad.coop.limit", "Player Limit", "Set it before you host", 5.0f, 16.0f, 1.0f, 5.0f, "");
            const auto missing = NewMissing();
            row->wait = [missing]() -> std::string {
                return *missing ? "Not in this game version. Check for an update" : gamethread::Running() ? "" : NoHook;
            };
            row->block = &HostOnly;
            const auto set = [](int players) {
                return game::Call(game::Defaults("EOSMultiplayerStatics"), "SetMaxPlayers", [players](game::Params& params) {
                    return params.Set("WorldContextObject", game::Instance()) && params.Set("InMaxPlayers", players);
                });
            };
            row->tick = [row, set, missing, pace = Pace(500)]() mutable {
                if (game::Instance() && !game::Joined() && pace.Due() && !set(static_cast<int>(row->Value())))
                    *missing = true;
            };
            row->restore = [set] {
                if (game::Instance() && !game::Joined())
                    set(5);
            };
            return row;
        }

        Toggle* TraitToggle(const char* id, const char* label, const char* help, traits::Trait trait)
        {
            auto* row = catalog::Make<Toggle>(id, label, help);
            row->wait = []() -> std::string { return !gamethread::Running() || traits::Failed() ? NoHook : ""; };
            row->block = &HostOnly;
            auto& on = traits::on[static_cast<size_t>(trait)];
            row->tick = [&on] { on = true; };
            row->restore = [&on] { on = false; };
            return row;
        }

        void AddTraits(catalog::Page& page)
        {
            using traits::Trait;
            auto& tab = catalog::AddTab(page, "Traits");
            catalog::Add(tab, "Suspects",
                {TraitToggle("squad.traits.intimidator", "Intimidator", "Seeing your squad scares them more", Trait::Intimidator),
                    TraitToggle("squad.traits.pacifier", "Pacifier", "Stunned suspects can give up", Trait::Pacifier),
                    TraitToggle("squad.traits.riot", "Riot Control", "Stuns last longer", Trait::RiotControl),
                    TraitToggle("squad.traits.breacher", "Breacher", "Breaching a door scares them more", Trait::Breacher)})
                .Look("skull", "rose");
            catalog::Add(tab, "Your Team",
                {TraitToggle("squad.traits.armorer", "Armorer", "Body armor takes 50% more", Trait::Armorer),
                    TraitToggle("squad.traits.nutritionist", "Nutritionist", "More health from the next mission", Trait::Nutritionist),
                    TraitToggle("squad.traits.veteran", "Veteran", "Officers shoot straighter", Trait::Veteran),
                    TraitToggle("squad.traits.kicker", "Kicker", "Every kick opens the door", Trait::Kicker)})
                .Look("shield", "blue");
        }
    }

    void AddSquad()
    {
        auto& page = catalog::AddPage("Squad", "users");
        auto& tab = catalog::AddTab(page, "General");
        catalog::Add(tab, "Safety",
            {RuleToggle("squad.safety.protect", "Protect Squad", "Nothing hurts your officers", combat::rules.protectSquad),
                RuleToggle("squad.safety.friendly", "No Friendly Fire", "You can't hurt officers or civilians", combat::rules.noFriendlyFire),
                RuleToggle("squad.safety.loyal", "Squad Never Turns on You", "However many of your own you shoot",
                    combat::rules.loyal, &combat::LoyalFailed)})
            .Look("shield", "rose");
        catalog::Add(tab, "Everyone",
            {EveryoneButton("squad.everyone.heal", "Heal Squad", "Full health, no more injuries", &mission::Heal, L"Nobody left to heal"),
                EveryoneButton("squad.everyone.refill", "Refill Squad", "Ammo and used gear",
                    [](ue::UObject* officer) {
                        int given = mission::FillMagazines(officer, true);
                        for (const auto type : mission::UsedGear(officer))
                            given += mission::GiveBack(officer, type);
                        return given > 0;
                    },
                    L"Nobody needs any"),
                EveryoneButton("squad.everyone.bring", "Bring Squad Here", "They land beside you",
                    [](ue::UObject* officer) {
                        const auto to = game::Feet(game::Pawn());
                        return to && game::Move(officer, *to, true);
                    },
                    L"No room beside you")})
            .Look("users", "emerald");
        catalog::Add(tab, "Career", {Stress(), NoDeaths()}).Look("medal", "amber");
        catalog::Add(tab, "Co-op", {PlayerLimit()}).Look("users", "blue");
        AddTraits(page);
        AddOfficers(page);
    }
}
