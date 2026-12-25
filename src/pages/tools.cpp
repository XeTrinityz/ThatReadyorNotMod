#include "pages/pages.h"

#include <vector>

#include "game/saves.h"
#include "game/unlocks.h"
#include "pages/common.h"

namespace tron::pages
{
    namespace
    {
        uint64_t KeyOf(const std::string& name)
        {
            return std::hash<std::string>{}(name) | 1;
        }

        void Refill(Browser* browser)
        {
            std::vector<xt::browse::Entry> entries;
            const auto queued = saves::Queued();
            const auto now = std::filesystem::file_time_type::clock::now();
            for (const auto& copy : saves::All())
            {
                xt::browse::Entry entry;
                entry.key = KeyOf(copy.name);
                entry.name = copy.name;
                entry.detail = copy.name == queued ? "Goes back when the game next starts" : "";
                entry.category = copy.name.starts_with("Before") ? 1 : 0;
                entry.values[0] = std::chrono::duration<float, std::ratio<3600>>(now - copy.made).count();
                entries.push_back(std::move(entry));
            }
            browser->Set(std::move(entries));
        }

        void AddSaves(catalog::Page& page)
        {
            auto* browser = catalog::Make<Browser>("tools.saves.list", "Save Backups", "Copies of every career and setting");
            browser->categories = {{"Mine", "save", "emerald"}, {"Before a Restore", "clock", "blue"}};
            browser->columns = {{"Age", "", [](float hours) {
                return hours < 0.02f ? std::string("Just now") : hours < 1 ? std::format("{:.0f} min", hours * 60)
                     : hours < 48 ? std::format("{:.0f} h", hours) : std::format("{:.0f} days", hours / 24);
            }}};
            browser->primary.label = "Restore";
            browser->primary.help = "Goes back when the game next starts";
            browser->primary.confirm = "Every career goes back to this copy when you next start the game. What you have then is backed up first.";
            browser->primary.run = [browser](const xt::browse::Entry& entry, int) -> xt::browse::Outcome {
                const bool queued = saves::Queue(entry.name);
                Refill(browser);
                return queued ? xt::browse::Outcome{"Restart the game to finish"} : xt::browse::Outcome{"That backup is gone", true};
            };
            browser->secondary.label = "Delete";
            browser->secondary.help = "Only this copy";
            browser->secondary.many = true;
            browser->secondary.confirm = "The backup is gone for good.";
            browser->secondary.run = [browser](const xt::browse::Entry& entry, int) -> xt::browse::Outcome {
                const bool gone = saves::Delete(entry.name);
                Refill(browser);
                return gone ? xt::browse::Outcome{"Deleted"} : xt::browse::Outcome{"Couldn't delete it", true};
            };
            const auto self = std::make_shared<Button*>(nullptr);
            *self = catalog::Make<Button>("tools.saves.now", "Back Up Now", "Copies every career as it is now", [browser, self] {
                (*self)->Work();
                gamethread::Post([browser, self] {
                    saves::Make([browser, self](bool made) {
                        Refill(browser);
                        (*self)->Flash(made ? "Backed up" : "Couldn't copy the saves. Check the log", !made);
                    });
                });
            });
            browser->extras = {*self};
            catalog::AddBrowser(page, "Save Backups", browser);
            browser->runSecond->danger = true;
            ticker::WhileMenuOpen([browser, pace = Pace(1000)]() mutable {
                if (browser->Listed() && pace.Due())
                    Refill(browser);
            });
        }

        // The game only looks at the locks as it opens a list, and loads more of them later on.
        Toggle* Unlock(const char* id, const char* label, const char* help, void (*open)(bool))
        {
            auto* row = catalog::Make<Toggle>(id, label, help);
            row->wait = []() -> std::string { return gamethread::Running() ? "" : NoHook; };
            row->tick = [open, pace = Pace(1000)]() mutable {
                if (pace.Due())
                    open(true);
            };
            row->restore = [open] { open(false); };
            return row;
        }

        Toggle* Cosmetics()
        {
            return Unlock("tools.unlocks.cosmetics", "Unlock All Cosmetics", "Turn on before you customize. Not DLC", &unlocks::Cosmetics);
        }

        Button* EarnCosmetics()
        {
            const auto self = std::make_shared<Button*>(nullptr);
            auto* row = catalog::Make<Button>("tools.unlocks.earn", "Unlock Cosmetics for Good", "Stays without the mod. Not DLC", [self] {
                (*self)->Work();
                gamethread::Post([self] {
                    saves::Make([self](bool made) {
                        if (!made)
                            return (*self)->Flash("Couldn't back up the saves first. Check the log", true);
                        const auto given = unlocks::EarnCosmetics();
                        (*self)->Flash(!given ? "Your profile isn't loaded" : *given ? "Unlocked and saved" : "You already have them all", !given);
                    });
                });
            });
            *self = row;
            row->confirm = "Your profile will say you earned the mission grades cosmetics ask for. Your next mission can then give you the Dress to Impress achievement, which can't be taken back. Your saves are backed up first.";
            row->wait = []() -> std::string { return gamethread::Running() ? "" : NoHook; };
            return row;
        }

        Toggle* Missions()
        {
            auto* row = Unlock("tools.unlocks.missions", "Unlock All Missions", "Play them in any order. Not DLC", &unlocks::Missions);
            row->block = &HostOnly;
            return row;
        }
    }

    void AddTools()
    {
        auto& page = catalog::AddPage("Tools", "wrench");
        AddSaves(page);
        auto& unlocks = catalog::AddTab(page, "Unlocks");
        catalog::Add(unlocks, "Progress", {Cosmetics(), EarnCosmetics(), Missions()}).Look("lock", "amber");
    }
}
