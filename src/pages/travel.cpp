#include "pages/pages.h"

#include <algorithm>
#include <optional>
#include <vector>

#include "game/markers.h"
#include "game/mission.h"
#include "pages/common.h"

namespace tron::pages
{
    namespace
    {
        // The browser's categories. The kinds come first, in their own order.
        constexpr int SpotCategory = static_cast<int>(mission::Kinds);

        // Game thread. Only good in the mission it was marked in.
        struct Spot
        {
            engine::Weak world;
            ue::FVector at;
            int number;
        };
        std::vector<Spot> spots;

        bool Here(const Spot& spot)
        {
            return spot.world.Get() && spot.world.Get() == engine::World();
        }

        void Refill(Browser* browser)
        {
            std::vector<xt::browse::Entry> entries;
            const auto me = game::Where(game::Pawn());
            for (const auto& thing : mission::Things())
            {
                const auto actor = thing.actor.Get();
                if (!me || !actor || actor == game::Pawn() || (!thing.Person() && thing.state == mission::State::Done))
                    continue;
                xt::browse::Entry entry;
                entry.key = thing.Key();
                entry.name = thing.label;
                entry.detail = thing.detail;
                entry.category = static_cast<int>(thing.kind);
                entry.values[0] = markers::Metres(thing.at, *me);
                entries.push_back(std::move(entry));
            }
            for (const auto& spot : spots)
                if (me && Here(spot))
                {
                    xt::browse::Entry entry;
                    entry.key = static_cast<uint64_t>(spot.number);
                    entry.name = std::format("Spot {}", spot.number);
                    entry.category = SpotCategory;
                    entry.values[0] = markers::Metres(spot.at, *me);
                    entries.push_back(std::move(entry));
                }
            browser->Set(std::move(entries));
        }

        xt::browse::Outcome Go(const xt::browse::Entry& entry)
        {
            std::optional<ue::FVector> to;
            const bool marked = entry.category == SpotCategory;
            if (marked)
            {
                const auto spot = std::ranges::find(spots, static_cast<int>(entry.key), &Spot::number);
                if (spot != spots.end() && Here(*spot))
                    to = spot->at;
            }
            else if (const auto thing = mission::Find(entry.key))
                to = thing->Person() && !thing->lying ? game::Feet(thing->actor.Get()) : thing->at;
            if (!to)
                return {marked ? "That spot isn't there anymore" : "No longer in this mission", true};
            return game::Move(game::Pawn(), *to, !marked) ? xt::browse::Outcome{} : xt::browse::Outcome{"No room to land there", true};
        }
    }

    void AddTravel()
    {
        auto& page = catalog::AddPage("Travel", "map-pin");
        auto* browser = catalog::Make<Browser>("travel.places.list", "Teleport", "Everyone and everything in this mission");
        browser->categories = {{"Suspects", "skull", "rose"}, {"Civilians", "user", "emerald"}, {"Officers", "shield", "blue"},
            {"Evidence", "search", "amber"}, {"To Report", "radio", "purple"}, {"Traps", "trap", "rose"}, {"My Spots", "map-pin", "cyan"}};
        browser->columns = {{"Distance", "", [](float metres) { return Distance(metres); }}};
        browser->primary.label = "Teleport";
        browser->primary.help = "You land beside it";
        browser->primary.run = [browser](const xt::browse::Entry& entry, int) {
            const auto said = Go(entry);
            Refill(browser);
            return said;
        };
        browser->secondary.label = "Forget Spot";
        browser->secondary.help = "Takes it off the list";
        browser->secondary.run = [browser](const xt::browse::Entry& entry, int) -> xt::browse::Outcome {
            if (!std::erase_if(spots, [&entry](const Spot& spot) { return static_cast<uint64_t>(spot.number) == entry.key; }))
                return {"Not one of your spots", true};
            Refill(browser);
            return {"Forgotten"};
        };
        auto* mark = JobButton("travel.places.mark", "Mark Spot", "Adds where you stand to the list", [browser] {
            PostJob([browser] {
                const auto at = game::Feet(game::Pawn());
                if (!at)
                    return Alert(L"You aren't anywhere right now");
                std::erase_if(spots, [](const Spot& spot) { return !Here(spot); });
                static int number = 0;
                spots.push_back({engine::MakeWeak(engine::World()), *at, ++number});
                Refill(browser);
                Tell(std::format(L"Marked spot {}", number));
            });
        });
        Lock(*mark);
        browser->extras = {mark};
        browser->wait = NeedsGame();
        browser->block = &HostOnly;
        catalog::AddBrowser(page, "Teleport", browser);
        browser->runSecond->block = Also(browser->runSecond->block, [browser]() -> std::string {
            const auto entry = browser->SelectedEntry();
            return entry && entry->category != SpotCategory ? "Not one of your spots" : "";
        });
        // Nearest first, until the player picks another order.
        browser->sort->Pick(2);
        ticker::WhileMenuOpen([browser, pace = Pace(500)]() mutable {
            if (browser->Listed() && game::InMission() && pace.Due())
                Refill(browser);
        });
    }
}
