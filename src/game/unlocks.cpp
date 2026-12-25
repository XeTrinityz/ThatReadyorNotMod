#include "game/unlocks.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <map>
#include <set>
#include <string_view>

#include "game/game.h"
#include "xt/core/log.h"
#include "xt/unreal/engine.h"
#include "xt/unreal/gamethread.h"

namespace tron::unlocks
{
    namespace
    {
        template <class T>
        struct Kept
        {
            engine::Weak owner;
            T value{};
        };

        template <class T>
        T* At(ue::UObject* object, std::string_view className, std::string_view property)
        {
            const auto offset = reflect::Offset(className, property);
            return offset ? reinterpret_cast<T*>(reinterpret_cast<uint8_t*>(object) + *offset) : nullptr;
        }

        // Empties a field on every object of a class, and gives it back later. Memory that was freed and used again
        // belongs to another object.
        template <class T>
        class Emptied
        {
        public:
            void Hold(T* field, ue::UObject* owner)
            {
                constexpr T Empty{};
                if (!field || std::memcmp(field, &Empty, sizeof(T)) == 0)
                    return;
                kept[field] = {engine::MakeWeak(owner), *field};
                *field = Empty;
            }

            size_t Restore()
            {
                size_t restored = 0;
                for (const auto& [field, was] : kept)
                    if (was.owner.Get())
                    {
                        *field = was.value;
                        ++restored;
                    }
                kept.clear();
                return restored;
            }

        private:
            std::map<T*, Kept<T>> kept;
        };
    }

    namespace
    {
        // Only the count goes to 0, so the engine's array still owns its memory.
        Emptied<int32_t> tags;

        std::set<uint64_t> Earned(const ue::UObject* profile)
        {
            // An element of a TSet<FName>.
            struct Element
            {
                uint64_t name;
                int32_t next;
                int32_t index;
            };
            static_assert(sizeof(Element) == 16);
            std::set<uint64_t> earned;
            for (const auto& one : game::List<Element>(profile, "MetaGameProfile", "ProgressionTags"))
                earned.insert(one.name);
            return earned;
        }
    }

    std::optional<int> EarnCosmetics()
    {
        const auto profile = engine::FindInstance("MetaGameProfile");
        const auto ending = game::Defaults("EndingGM");
        const auto add = ending ? engine::FindFunction(ending, "AddProgressionTag") : nullptr;
        // The function only takes the world from the object it's called on.
        const auto actor = game::Controller();
        if (!profile || !add || !actor)
            return std::nullopt;
        // With the switch on, the lists look empty.
        tags.Restore();
        std::set<uint64_t> missing;
        for (const auto asset : game::Assets("CustomizationDataBase"))
            for (const auto name : game::List<uint64_t>(asset, "CustomizationDataBase", "RequiredTags"))
                missing.insert(name);
        for (const auto name : Earned(profile))
            missing.erase(name);
        for (auto name : missing)
            gamethread::ProcessEvent(actor, add, &name);
        const auto earned = Earned(profile);
        const auto left = std::ranges::count_if(missing, [&earned](uint64_t name) { return !earned.contains(name); });
        log::Info("profile given {} cosmetic tags, {} didn't take", missing.size(), left);
        return left ? std::nullopt : std::optional(static_cast<int>(missing.size()));
    }

    void Cosmetics(bool open)
    {
        if (!open)
            return log::Info("{} cosmetics locked again", tags.Restore());
        for (const auto asset : game::Assets("CustomizationDataBase"))
            if (auto* list = At<ue::TArray<ue::FName>>(asset, "CustomizationDataBase", "RequiredTags"))
                tags.Hold(&list->Num, asset);
    }

    void Missions(bool open)
    {
        // CoreUObject.SoftObjectPtr.
        using Soft = std::array<uint64_t, 5>;
        static Emptied<bool> order;
        static Emptied<Soft> needed;
        if (!open)
            return log::Info("{} mission locks back", order.Restore() + needed.Restore());
        for (const auto campaign : game::Assets("CampaignData"))
        {
            order.Hold(At<bool>(campaign, "CampaignData", "bEnableLevelProgressionInQuickPlay"), campaign);
            order.Hold(At<bool>(campaign, "CampaignData", "bEnableLevelProgressionInCommanderMode"), campaign);
            needed.Hold(At<Soft>(campaign, "CampaignData", "RequiredCampaign"), campaign);
        }
    }
}
