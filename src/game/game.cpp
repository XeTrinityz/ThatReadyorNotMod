#include "game/game.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <format>
#include <map>
#include <regex>
#include <string>
#include <unordered_set>
#include <vector>
#include <windows.h>

#include "xt/unreal/engine.h"
#include "xt/unreal/gamethread.h"
#include "features/track.h"
#include "tron.h"
#include "xt/core/log.h"

namespace tron::game
{
    namespace
    {
        std::atomic<bool> inSave = false;
        std::atomic<bool> joined = false;
        std::atomic<bool> inMission = false;
        std::atomic<bool> inCareer = false;

        // Game thread. A broken name would otherwise log on every tick that runs into it.
        void WarnOnce(std::string text)
        {
            static std::unordered_set<std::string> said;
            if (said.insert(text).second)
                log::Warn("{}", text);
        }

        void NoFunction(const ue::UObject* object, std::string_view function)
        {
            WarnOnce(std::format("{} has no function {}",
                object ? engine::Name(reinterpret_cast<const ue::UObject*>(ue::ClassOf(object))) : "null", function));
        }

        struct Bit
        {
            size_t byte;
            uint8_t mask;
        };
        std::optional<Bit> BitOf(const ue::UObject* object, std::string_view property)
        {
            for (auto type = object ? reinterpret_cast<const ue::UStruct*>(ue::ClassOf(object)) : nullptr; type; type = ue::SuperOf(type))
                for (auto field = ue::ChildPropertiesOf(type); field; field = ue::NextOf(field))
                    if (engine::NameEquals(ue::NameOf(field), property))
                        return Bit{static_cast<size_t>(ue::OffsetOf(reinterpret_cast<const ue::FProperty*>(field))) +
                                       ue::Read<uint8_t>(field, xt::unreal::off::BoolPropertyByteOffset),
                            ue::Read<uint8_t>(field, xt::unreal::off::BoolPropertyFieldMask)};
            return std::nullopt;
        }

        ue::UObject* Follow(ue::UObject* object, std::string_view className, std::string_view property)
        {
            return object ? Read<ue::UObject*>(object, className, property).value_or(nullptr) : nullptr;
        }
    }

    ue::UObject* GameMode()
    {
        return Follow(engine::World(), "World", "AuthorityGameMode");
    }

    ue::UObject* Instance()
    {
        return Follow(engine::World(), "World", "OwningGameInstance");
    }

    ue::UObject* Controller()
    {
        const auto instance = Instance();
        const auto players = instance ? Read<ue::TArray<ue::UObject*>>(instance, "GameInstance", "LocalPlayers") : std::nullopt;
        if (!players || !players->Data || players->Num < 1)
            return nullptr;
        return Follow(players->Data[0], "LocalPlayer", "PlayerController");
    }

    ue::UObject* Pawn()
    {
        const auto pawn = Follow(Controller(), "Controller", "Pawn");
        const auto type = pawn ? engine::FindClass("PlayerCharacter") : nullptr;
        return type && engine::IsA(pawn, type) ? pawn : nullptr;
    }

    ue::UObject* Movement()
    {
        return Follow(Pawn(), "Character", "CharacterMovement");
    }

    ue::UObject* State()
    {
        return Follow(engine::World(), "World", "GameState");
    }

    std::optional<bool> Flag(const ue::UObject* object, std::string_view property)
    {
        const auto bit = BitOf(object, property);
        return bit ? std::optional((ue::Read<uint8_t>(object, bit->byte) & bit->mask) != 0) : std::nullopt;
    }

    bool HoldFlag(const Feature* row, ue::UObject* object, std::string_view property, bool on)
    {
        const auto bit = BitOf(object, property);
        if (!bit)
            return false;
        const auto now = ue::Read<uint8_t>(object, bit->byte);
        const auto wanted = static_cast<uint8_t>(on ? now | bit->mask : now & ~bit->mask);
        track::Write<uint8_t>(row, object, static_cast<int32_t>(bit->byte), wanted);
        return true;
    }

    std::optional<ue::FVector> Where(ue::UObject* actor)
    {
        return actor ? Return<ue::FVector>(actor, "K2_GetActorLocation") : std::nullopt;
    }

    std::optional<ue::FVector> Feet(ue::UObject* character)
    {
        auto at = Where(character);
        const auto half = Read<float>(Follow(character, "Character", "CapsuleComponent"), "CapsuleComponent", "CapsuleHalfHeight");
        if (!at || !half)
            return std::nullopt;
        at->Z -= *half;
        return at;
    }

    bool Move(ue::UObject* character, ue::FVector to, bool beside)
    {
        const auto half = Read<float>(Follow(character, "Character", "CapsuleComponent"), "CapsuleComponent", "CapsuleHalfHeight");
        const auto facing = Return<ue::FRotator>(character, "K2_GetActorRotation");
        if (!half || !facing)
            return false;
        const auto go = [&](const ue::FVector& at) {
            return Return<bool>(character, "K2_TeleportTo", [&](Params& params) {
                return params.Set("DestLocation", at) && params.Set("DestRotation", *facing);
            }).value_or(false);
        };
        constexpr double Beside = 110;
        constexpr double Turn = 0.785398163;
        to.Z += *half;
        if (!beside && go(to))
            return true;
        for (int i = 0; i < 8; ++i)
            if (go({to.X + std::cos(i * Turn) * Beside, to.Y + std::sin(i * Turn) * Beside, to.Z + 15}))
                return true;
        return false;
    }

    ue::UObject* Spawn(ue::UObject* type, ue::FVector at)
    {
        const auto statics = Defaults("GameplayStatics");
        if (!statics || !type)
            return nullptr;
        ue::FTransform transform{};
        transform.Translation = at;
        // Engine.ESpawnActorCollisionHandlingMethod.
        constexpr uint8_t AlwaysSpawn = 1;
        const auto actor = Return<ue::UObject*>(statics, "BeginDeferredActorSpawnFromClass", [&](Params& params) {
            return params.Set<ue::UObject*>("WorldContextObject", engine::World()) && params.Set<ue::UObject*>("ActorClass", type) &&
                   params.Set("SpawnTransform", transform) && params.Set("CollisionHandlingOverride", AlwaysSpawn);
        }).value_or(nullptr);
        if (actor)
            Call(statics, "FinishSpawningActor", [&](Params& params) {
                return params.Set<ue::UObject*>("Actor", actor) && params.Set("SpawnTransform", transform);
            });
        return actor;
    }

    double Open(ue::UObject* from, ue::FVector start, ue::FVector end, float radius)
    {
        // Engine.ETraceTypeQuery, the Camera channel.
        constexpr uint8_t Camera = 1;
        // The start of Engine.HitResult.
        struct Hit
        {
            int32_t face;
            float time;
        };
        double open = 1;
        Call(Defaults("KismetSystemLibrary"), "SphereTraceSingle", [&](Params& params) {
            return params.Set("WorldContextObject", from) && params.Set("Start", start) && params.Set("End", end) && params.Set("Radius", radius) &&
                   params.Set("TraceChannel", Camera) && params.Set("bIgnoreSelf", true);
        }, [&open](Params& params) {
            const auto hit = params.Get<Hit>("OutHit");
            if (params.Get<bool>("ReturnValue").value_or(false) && hit)
                open = hit->time;
        });
        return open;
    }

    void Refresh()
    {
        const auto state = State();
        const auto mission = engine::FindClass("CoopGS");
        inSave = Pawn() != nullptr;
        joined = inSave && !GameMode();
        inMission = inSave && state && mission && engine::IsA(state, mission);
        inCareer = inSave && !inMission && std::ranges::any_of(Assets("RosterManager"), [](const ue::UObject* roster) {
            return Read<ue::UObject*>(roster, "RosterManager", "CommanderProfile").value_or(nullptr) != nullptr;
        });
    }

    bool Joined()
    {
        return joined;
    }

    bool HasSave()
    {
        return inSave;
    }

    bool InMission()
    {
        return inMission;
    }

    bool InCareer()
    {
        return inCareer;
    }

    std::vector<ue::UObject*> Assets(std::string_view className, bool defaults)
    {
        struct Found
        {
            std::vector<engine::Weak> objects;
            ULONGLONG searched = 0;
        };
        static std::map<std::pair<std::string, bool>, Found> known;
        auto& found = known[{std::string(className), defaults}];

        std::vector<ue::UObject*> live;
        for (const auto& weak : found.objects)
            if (const auto object = weak.Get())
                live.push_back(object);
        const ULONGLONG now = GetTickCount64();
        if (now - found.searched < (live.empty() ? 1000u : 10000u))
            return live;
        found.searched = now;

        const auto type = engine::FindClass(className);
        live.clear();
        found.objects.clear();
        for (int32_t i = 0, count = engine::ObjectCount(); type && i < count; ++i)
        {
            const auto object = engine::ObjectAt(i);
            if (!object || engine::IsTemplate(object) != defaults || !engine::IsA(object, type))
                continue;
            live.push_back(object);
            found.objects.push_back(engine::MakeWeak(object));
        }
        return live;
    }

    ue::UObject* Defaults(std::string_view className)
    {
        const auto type = engine::FindClass(className);
        return type ? ue::Read<ue::UObject*>(type, xt::unreal::off::ClassDefaultObject) : nullptr;
    }

    namespace
    {
        ue::UObject* Load(const Soft& soft)
        {
            return Return<ue::UObject*>(Defaults("KismetSystemLibrary"), "LoadAsset_Blocking",
                [&soft](Params& params) { return params.Set("Asset", soft); }).value_or(nullptr);
        }
    }

    ue::UObject* LoadSoft(const ue::UObject* object, std::string_view className, std::string_view property)
    {
        const auto soft = Read<Soft>(object, className, property);
        return soft && engine::Name(soft->package) != "None" ? Load(*soft) : nullptr;
    }

    ue::UObject* LoadAsset(std::wstring_view package)
    {
        const auto path = MakeName(package);
        const auto name = MakeName(package.substr(package.rfind(L'/') + 1));
        return path && name ? Load({{-1, 0}, *path, *name, {}}) : nullptr;
    }

    std::optional<ue::FName> MakeName(std::wstring_view text)
    {
        const auto library = Defaults("KismetStringLibrary");
        if (!library)
            return std::nullopt;
        const std::wstring terminated(text);
        const auto size = static_cast<int32_t>(terminated.size() + 1);
        const ue::FString string{terminated.c_str(), size, size};
        return Return<ue::FName>(library, "Conv_StringToName", [&string](Params& params) { return params.Set("inString", string); });
    }

    std::string Utf8(const ue::FString& text)
    {
        int length = 0;
        while (text.Data && length < text.Num && text.Data[length])
            ++length;
        const int size = length ? WideCharToMultiByte(CP_UTF8, 0, text.Data, length, nullptr, 0, nullptr, nullptr) : 0;
        std::string out(static_cast<size_t>(std::max(size, 0)), '\0');
        if (size > 0)
            WideCharToMultiByte(CP_UTF8, 0, text.Data, length, out.data(), size, nullptr, nullptr);
        return out;
    }

    std::string TextString(const ue::FText& text)
    {
        const auto library = Defaults("KismetTextLibrary");
        const auto string = library ? Return<ue::FString>(library, "Conv_TextToString",
                                          [&text](Params& params) { return params.Set("InText", text); })
                                    : std::nullopt;
        if (!string)
            return {};
        // The game colours words with tags like <span color="..."> and </>.
        static const std::regex tags("<[A-Za-z/][^<>]*>");
        return std::regex_replace(Utf8(*string), tags, "");
    }

    std::string Words(std::string_view name)
    {
        if (name.ends_with("_C"))
            name.remove_suffix(2);
        const auto upper = [](char c) { return c >= 'A' && c <= 'Z'; };
        const auto lower = [](char c) { return c >= 'a' && c <= 'z'; };
        std::string out;
        for (size_t i = 0; i < name.size(); ++i)
        {
            const char c = name[i];
            if (c == '_')
            {
                if (!out.empty() && out.back() != ' ')
                    out += ' ';
                continue;
            }
            const bool starts = i > 0 && upper(c) && (lower(name[i - 1]) || (upper(name[i - 1]) && i + 1 < name.size() && lower(name[i + 1])));
            if (starts && !out.empty() && out.back() != ' ')
                out += ' ';
            out += c;
        }
        while (out.ends_with(' '))
            out.pop_back();
        return out;
    }

    std::string ClassName(const ue::UObject* object)
    {
        return object ? engine::Name(reinterpret_cast<const ue::UObject*>(ue::ClassOf(object))) : std::string{};
    }

    std::vector<ue::UObject*> ComponentsOf(ue::UObject* actor, std::string_view className)
    {
        const auto type = engine::FindClass(className);
        std::vector<ue::UObject*> components;
        Call(
            actor, "K2_GetComponentsByClass", [type](Params& params) { return type && params.Set<ue::UObject*>("ComponentClass", type); },
            [&components](Params& params) { components = params.Array<ue::UObject*>("ReturnValue"); });
        return components;
    }

    Params::Params(ue::UFunction* target)
        // The game reads the parameters buffer even for functions that take none.
        : function(target), buffer(static_cast<size_t>(std::max(ue::Read<int32_t>(target, xt::unreal::off::StructSize), 1)))
    {
    }

    void* Params::Data()
    {
        return buffer.data();
    }

    bool Params::Missing(std::string_view name) const
    {
        WarnOnce(std::format("{} has no parameter {}", engine::Name(reinterpret_cast<const ue::UObject*>(function)), name));
        return false;
    }

    bool Call(ue::UObject* object, std::string_view function, const std::function<bool(Params&)>& fill,
        const std::function<void(Params&)>& after)
    {
        const auto target = engine::FindFunction(object, function);
        if (!target)
        {
            NoFunction(object, function);
            return false;
        }
        Params params(target);
        if (fill && !fill(params))
            return false;
        gamethread::ProcessEvent(object, target, params.Data());
        if (after)
            after(params);
        return true;
    }

    bool Call(ue::UObject* object, std::string_view function)
    {
        return Call(object, function, {}, {});
    }
}
