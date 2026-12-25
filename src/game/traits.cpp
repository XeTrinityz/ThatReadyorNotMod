#include "game/traits.h"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "game/game.h"
#include "xt/core/hooks.h"
#include "xt/core/log.h"
#include "xt/core/scan.h"
#include "xt/unreal/engine.h"
#include "xt/unreal/gamethread.h"

namespace tron::traits
{
    namespace
    {
        constexpr std::array<std::string_view, Count> Names{
            "Armorer", "Breacher", "Intimidator", "Kicker", "Negotiator", "Nutritionist", "Pacifier", "RiotControl", "Veteran"};

        // What each trait gives with the whole squad having it.
        std::array<std::atomic<float>, Count> full{};
        std::atomic<bool> failed = false;
        bool tried = false;

        using StrengthFn = float (*)(ue::FName trait, ue::UObject* world);
        StrengthFn strength = nullptr;

        std::optional<size_t> Known(ue::FName name)
        {
            static std::unordered_map<int32_t, std::optional<size_t>> known;
            const auto [it, added] = known.try_emplace(name.ComparisonIndex);
            if (added)
                if (const auto found = std::ranges::find(Names, engine::Name(name)); found != Names.end())
                    it->second = static_cast<size_t>(found - Names.begin());
            return it->second;
        }

        float OnStrength(ue::FName name, ue::UObject* world)
        {
            hooks::Guard guard;
            const float own = strength(name, world);
            const auto trait = gamethread::IsGameThread() ? Known(name) : std::nullopt;
            if (!trait)
                return own;
            const float held = on[*trait] ? full[*trait].load() : 0;
            return std::max({own, held, *trait == static_cast<size_t>(Trait::Negotiator) ? surrender.load() : 0});
        }

        // The highest point of the trait's curve, which goes by how many officers have it.
        float Highest(ue::UObject* trait)
        {
            // Engine.RichCurveKey.
            struct Key
            {
                uint8_t modes[4];
                float time;
                float value;
                float tangents[4];
            };
            static_assert(sizeof(Key) == 0x1C);
            const auto offset = reflect::NestedOffset("RosterTrait", {"TraitCurve", "EditorCurveData", "Keys"});
            float most = 0;
            if (!offset)
                return most;
            const auto keys = ue::Read<ue::TArray<Key>>(trait, static_cast<size_t>(*offset));
            for (int32_t i = 0; keys.Data && i < keys.Num; ++i)
                most = std::max(most, keys.Data[i].value);
            return most;
        }

        // The traits only load by themselves in Commander Mode.
        void ReadStrengths()
        {
            // ReadyOrNot.RosterTraitEntry.
            struct Entry
            {
                ue::FName name;
                bool enabled;
                game::Soft trait;
            };
            static_assert(sizeof(Entry) == 0x38);
            const auto settings = game::Defaults("RosterManagerSettings");
            const auto library = game::Defaults("KismetSystemLibrary");
            for (const auto& entry : game::List<Entry>(settings, "RosterManagerSettings", "AvailableTraits"))
            {
                const auto trait = Known(entry.name);
                if (!trait)
                    continue;
                const auto asset = game::Return<ue::UObject*>(library, "LoadAsset_Blocking",
                    [&entry](game::Params& params) { return params.Set("Asset", entry.trait); }).value_or(nullptr);
                if (!asset)
                    continue;
                full[*trait] = Highest(asset);
                log::Info("trait {} gives {} at most", Names[*trait], full[*trait].load());
            }
        }
    }

    void Update()
    {
        if (tried || !game::Instance())
            return;
        tried = true;
        const auto at = scan::Need("trait strength",
            "48 89 5C 24 08 57 48 83 EC 20 48 8B D9 48 85 D2 74 ?? 48 8D BA ?? ?? 00 00 48 83 3F 00 74 ?? E8 ?? ?? ?? ?? 48 8B D0 48 8B CF E8 "
            "?? ?? ?? ?? 84 C0 74 ?? 48 8B 07 48 85 C0 74 ?? 48 8B 88 ?? ?? 00 00 48 85 C9 74 ?? 4C 8D 44 24 38 48 8B D3",
            "the trait rows won't work");
        failed = !at || !hooks::Create("TraitStrength", reinterpret_cast<void*>(*at), &OnStrength, &strength);
        if (!failed)
            ReadStrengths();
    }

    bool Failed()
    {
        return failed;
    }
}
