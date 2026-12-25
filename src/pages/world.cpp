#include "pages/pages.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "game/markers.h"
#include "game/mission.h"
#include "game/traits.h"
#include "pages/common.h"
#include "xt/ui/markers.h"

namespace tron::pages
{
    namespace
    {
        using mission::Kind;
        using mission::State;
        using mission::Thing;

        // Officers have their own page.
        bool Suspicious(const Thing& thing)
        {
            return thing.kind == Kind::Suspect || thing.kind == Kind::Civilian;
        }

        bool Lootable(const Thing& thing)
        {
            return !thing.Person();
        }

        void Refill(Browser* browser, bool (*shown)(const Thing&), int first)
        {
            const auto me = game::Where(game::Pawn());
            std::vector<xt::browse::Entry> entries;
            for (const auto& thing : mission::Things())
            {
                if (!shown(thing) || !thing.actor.Get())
                    continue;
                xt::browse::Entry entry;
                entry.key = thing.Key();
                entry.name = thing.label;
                entry.detail = thing.detail;
                entry.category = static_cast<int>(thing.kind) - first;
                // A thing is either done or it isn't.
                entry.state = thing.Person() ? static_cast<int>(thing.state) : thing.state == State::Done;
                const float metres = me ? markers::Metres(thing.at, *me) : -1;
                if (thing.Person())
                    entry.values = {std::round(std::max(thing.health, 0.0f) * 100), metres};
                else
                    entry.values = {metres};
                entries.push_back(std::move(entry));
            }
            browser->Set(std::move(entries));
        }

        // Runs something for what's picked in the list, which may be gone since it was drawn.
        xt::browse::Outcome For(uint64_t key, bool (*run)(const Thing&), const char* refused)
        {
            const auto found = mission::Find(key);
            if (!found)
                return {"No longer in this mission", true};
            const Thing thing = *found;
            return run(thing) ? xt::browse::Outcome{} : xt::browse::Outcome{refused, true};
        }

        bool GoTo(const Thing& thing)
        {
            const auto to = thing.Person() && !thing.lying ? game::Feet(thing.actor.Get()) : std::optional(thing.at);
            return to && game::Move(game::Pawn(), *to, true);
        }

        Button* PickedButton(Browser* browser, const char* id, const char* label, const char* help, bool (*run)(const Thing&), const char* refused,
            void (*refill)(Browser*))
        {
            auto* row = JobButton(id, label, help, [browser, run, refused, refill] {
                const auto picked = browser->SelectedEntry();
                PostJob([browser, key = picked ? picked->key : 0, run, refused, refill] {
                    const auto said = For(key, run, refused);
                    mission::Things(true);
                    refill(browser);
                    if (!said.text.empty())
                        report::Say(std::wstring(said.text.begin(), said.text.end()), said.failed);
                });
            });
            Lock(*row);
            row->block = Also(row->block, [browser]() -> std::string { return browser->Locked(); });
            return row;
        }

        void RefillPeople(Browser* browser)
        {
            Refill(browser, &Suspicious, 0);
        }

        void RefillFinds(Browser* browser)
        {
            Refill(browser, &Lootable, static_cast<int>(Kind::Evidence));
        }

        void Watch(Browser* browser, void (*refill)(Browser*))
        {
            ticker::WhileMenuOpen([browser, refill, pace = Pace(500)]() mutable {
                if (browser->Listed() && game::InMission() && pace.Due())
                    refill(browser);
            });
        }

        void AddPeople(catalog::Page& page)
        {
            auto* browser = catalog::Make<Browser>("world.people.list", "People", "Every suspect and civilian here");
            browser->categories = {{"Suspects", "skull", "rose"}, {"Civilians", "user", "emerald"}};
            browser->states = {"Loose", "Gave Up", "To Report", "Done"};
            browser->columns = {{"Health", "", [](float percent) { return std::format("{:.0f}%", percent); }},
                {"Distance", "", [](float metres) { return Distance(metres); }}};
            browser->primary.label = "Arrest";
            browser->primary.help = "Cuffed, wherever they are";
            browser->primary.many = true;
            browser->primary.run = [browser](const xt::browse::Entry& entry, int) {
                const auto said = For(entry.key, &mission::Arrest, entry.state >= static_cast<int>(State::Unreported) ? "They don't need it" : "They can't be arrested now");
                mission::Things(true);
                RefillPeople(browser);
                return said;
            };
            browser->secondary.label = "Report";
            browser->secondary.help = "Calls them in to TOC";
            browser->secondary.many = true;
            browser->secondary.run = [browser](const xt::browse::Entry& entry, int) {
                const auto said = For(entry.key, &mission::Report, entry.state == static_cast<int>(State::Done) ? "Already reported" : "Arrest them first");
                mission::Things(true);
                RefillPeople(browser);
                return said;
            };
            auto* yield = PickedButton(browser, "world.people.surrender", "Make Surrender", "Hands up, gun on the floor", &mission::Surrender,
                "They won't give up now", &RefillPeople);
            yield->block = Also(yield->block, [browser]() -> std::string {
                const auto entry = browser->SelectedEntry();
                return !entry || entry->state == static_cast<int>(State::Loose) ? "" : entry->state == static_cast<int>(State::GaveUp) ? "They already gave up" : "They don't need it";
            });
            auto* go = PickedButton(browser, "world.people.go", "Go To", "You land beside them", &GoTo, "No room to land there", &RefillPeople);
            browser->more = [yield, go](const xt::browse::Entry&) { return std::vector<Feature*>{yield, go}; };
            browser->wait = NeedsGame();
            browser->block = &HostOnly;
            catalog::AddBrowser(page, "People", browser);
            Watch(browser, &RefillPeople);
        }

        bool Finish(const Thing& thing)
        {
            return thing.kind == Kind::Evidence ? mission::Collect(thing)
                   : thing.kind == Kind::Report ? mission::Report(thing)
                                                : mission::Disarm(thing);
        }

        void AddFinds(catalog::Page& page)
        {
            auto* browser = catalog::Make<Browser>("world.finds.list", "Evidence and Traps", "What's left to secure, report or disarm");
            browser->categories = {{"Evidence", "search", "amber"}, {"To Report", "radio", "purple"}, {"Traps", "trap", "rose"}};
            browser->states = {"Left", "Done"};
            browser->columns = {{"Distance", "", [](float metres) { return Distance(metres); }}};
            browser->primary.label = "Secure";
            browser->primary.help = "Collects, reports or disarms it";
            browser->primary.many = true;
            browser->primary.run = [browser](const xt::browse::Entry& entry, int) {
                const auto said = For(entry.key, &Finish, "Nothing left to do there");
                mission::Things(true);
                RefillFinds(browser);
                return said;
            };
            auto* go = PickedButton(browser, "world.finds.go", "Go To", "You land beside it", &GoTo, "No room to land there", &RefillFinds);
            browser->more = [go](const xt::browse::Entry&) { return std::vector<Feature*>{go}; };
            browser->wait = NeedsGame();
            browser->block = &HostOnly;
            catalog::AddBrowser(page, "Evidence and Traps", browser);
            Watch(browser, &RefillFinds);
        }

        // Does one thing to everything it works on, from a copy, since doing it changes the list.
        Button* AllButton(const char* id, const char* label, const char* help, bool (*run)(const Thing&), const wchar_t* done, const wchar_t* none)
        {
            auto* row = JobButton(id, label, help, [run, done, none] {
                PostJob([run, done, none] {
                    const auto things = mission::Things(true);
                    int count = 0;
                    for (const auto& thing : things)
                        count += thing.actor.Get() && run(thing);
                    mission::Things(true);
                    count ? Tell(std::format(L"{} {}", count, done)) : Alert(none);
                });
            });
            Lock(*row);
            return row;
        }

        Slider* EnemySpeed()
        {
            auto* row = catalog::Make<Slider>("world.enemies.speed", "Enemy Speed", "At 0 suspects stand still", 0.0f, 200.0f, 10.0f, 100.0f, "%");
            Lock(*row);
            row->tick = [row] {
                const auto offset = reflect::Offset("Actor", "CustomTimeDilation");
                // An actor that stands still completely never ends what it was doing.
                constexpr float Still = 0.0001f;
                for (const auto& thing : mission::Things())
                    if (const auto actor = thing.actor.Get(); offset && actor && thing.kind == Kind::Suspect)
                        track::Write<float>(row, actor, *offset, std::max(row->Value() / 100, Still));
            };
            return row;
        }

        Slider* SurrenderChance()
        {
            auto* row = catalog::Make<Slider>("world.enemies.odds", "Surrender Chance", "Extra, at your first shout", 0.0f, 100.0f, 5.0f, 0.0f, "%");
            Lock(*row);
            row->wait = Also(row->wait, []() -> std::string { return traits::Failed() ? NoHook : ""; });
            row->tick = [row] { traits::surrender = row->Value() / 100; };
            row->restore = [] { traits::surrender = 0; };
            return row;
        }

        Slider* GameSpeed()
        {
            auto* row = catalog::Make<Slider>("world.time.speed", "Game Speed", "Everything, you too", 10.0f, 300.0f, 10.0f, 100.0f, "%");
            Lock(*row);
            const auto set = [](float speed) {
                const auto library = game::Defaults("GameplayStatics");
                const auto world = engine::World();
                const auto now = game::Return<float>(library, "GetGlobalTimeDilation",
                    [world](game::Params& params) { return params.Set<ue::UObject*>("WorldContextObject", world); });
                if (now && *now != speed)
                    game::Call(library, "SetGlobalTimeDilation", [&](game::Params& params) {
                        return params.Set<ue::UObject*>("WorldContextObject", world) && params.Set("TimeDilation", speed);
                    });
            };
            row->tick = [row, set] { set(row->Value() / 100); };
            row->restore = [set] { set(1); };
            return row;
        }

        Button* Doors()
        {
            auto* row = JobButton("world.doors.unlock", "Unlock All Doors", "Every door in the mission", [] {
                PostJob([] {
                    const auto locked = [] {
                        return std::ranges::count_if(game::Assets("Door"), [](ue::UObject* door) { return game::Flag(door, "bLocked").value_or(false); });
                    };
                    const auto before = locked();
                    if (!before)
                        return Alert(L"No locked doors left");
                    if (!game::Call(game::Controller(), "UnlockAllDoors"))
                        return Alert(L"Not in this game version. Check for an update");
                    const auto opened = before - locked();
                    opened ? Tell(std::format(L"{} unlocked", opened)) : Alert(L"The game kept them locked");
                });
            });
            Lock(*row);
            return row;
        }

        void AddMarkers(catalog::Page& page)
        {
            auto& tab = catalog::AddTab(page, "Markers");
            const auto kind = [](const std::string& key, const char* label, const char* help, float range, bool person) {
                const std::string id = "world.markers." + key;
                markers::Rows rows;
                rows.shown = catalog::Make<Toggle>(id, label, help);
                LockView(*rows.shown);
                rows.range = catalog::Make<Slider>(id + "range", "Range", "How far away they show", 10.0f, 300.0f, 10.0f, range, " m");
                rows.style = xt::markers::ShowRow(id + "style");
                rows.shown->options.push_back(rows.range);
                rows.shown->options.push_back(rows.style);
                if (person)
                {
                    rows.health = catalog::Make<Toggle>(id + "health", "Health", "What each one has left", true);
                    rows.shown->options.push_back(rows.health);
                }
                return rows;
            };
            const auto suspects = kind("suspects", "Suspects", "Until they're arrested and reported", 100, true);
            const auto civilians = kind("civilians", "Civilians", "Until they're arrested and reported", 100, true);
            const auto officers = kind("officers", "Officers", "Your squad, and who's down", 300, true);
            const auto evidence = kind("evidence", "Evidence", "Guns and marked finds to secure", 100, false);
            const auto reports = kind("reports", "To Report", "Bodies and finds to call in", 100, false);
            const auto traps = kind("traps", "Traps", "The ones still armed", 100, false);
            catalog::Add(tab, "Characters", {suspects.shown, civilians.shown, officers.shown}).Look("skull", "rose");
            catalog::Add(tab, "Things to Find", {evidence.shown, reports.shown, traps.shown}).Look("search", "emerald");
            xt::markers::AddRows(tab, "world.look");
            markers::Use({suspects, civilians, officers, evidence, reports, traps});
        }
    }

    void AddWorld()
    {
        auto& page = catalog::AddPage("World", "globe");
        AddPeople(page);
        AddFinds(page);
        auto& tab = catalog::AddTab(page, "General");
        catalog::Add(tab, "Enemies",
            {EnemySpeed(), SurrenderChance(), AllButton("world.enemies.surrender", "Make Everyone Surrender", "Suspects and civilians, hands up",
                               [](const Thing& thing) { return Suspicious(thing) && mission::Surrender(thing); }, L"gave up", L"Nobody left to give up")})
            .Look("skull", "rose");
        catalog::Add(tab, "Wrap Up",
            {AllButton("world.wrap.arrest", "Arrest Everyone", "Cuffed, wherever they are",
                 [](const Thing& thing) { return Suspicious(thing) && mission::Arrest(thing); }, L"arrested", L"Nobody left to arrest"),
                AllButton("world.wrap.report", "Report Everything", "People and finds. Can end the mission",
                    [](const Thing& thing) { return (thing.state == State::Unreported || thing.kind == Kind::Report) && mission::Report(thing); }, L"reported", L"Nothing left to report"),
                AllButton("world.wrap.collect", "Secure All Evidence", "Guns on the floor and marked finds",
                    [](const Thing& thing) { return thing.kind == Kind::Evidence && thing.state != State::Done && mission::Collect(thing); },
                    L"secured", L"No evidence left")})
            .Look("clipboard", "emerald");
        catalog::Add(tab, "Doors",
            {Doors(), AllButton("world.doors.disarm", "Disarm All Traps", "Every trapped door here",
                          [](const Thing& thing) { return thing.kind == Kind::Trap && thing.state != State::Done && mission::Disarm(thing); },
                          L"disarmed", L"No armed traps left")})
            .Look("door", "amber");
        catalog::Add(tab, "Time", {GameSpeed()}).Look("clock", "blue");
        AddMarkers(page);
    }
}
