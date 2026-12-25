#include "game/combat.h"

#include <windows.h>

#include <cstdint>
#include <optional>
#include <string_view>

#include "game/game.h"
#include "game/natives.h"
#include "xt/core/hooks.h"
#include "xt/core/log.h"
#include "xt/unreal/engine.h"

namespace tron::combat
{
    namespace
    {
        std::atomic<bool> failed = false;
        std::atomic<bool> noticeFailed = false;
        std::atomic<bool> loyalFailed = false;
        bool tried = false;

        using TakeDamageFn = float (*)(ue::UObject*, float, void*, ue::UObject*, ue::UObject*);
        TakeDamageFn takeDamage = nullptr;
        using StartStunFn = void (*)(ue::UObject*, uint8_t, ue::UObject*, float);
        StartStunFn startStun = nullptr;
        using AddKnownEnemyFn = void (*)(ue::UObject*, ue::UObject*, bool);
        AddKnownEnemyFn addKnownEnemy = nullptr;
        using TurnSquadFn = void (*)(ue::UObject* swatManager, ue::UObject* player, bool bringThem);
        TurnSquadFn turnSquad = nullptr;

        bool Is(const ue::UObject* object, std::string_view className)
        {
            const auto type = object ? engine::FindClass(className) : nullptr;
            return type && engine::IsA(object, type);
        }

        float Rule(ue::UObject* victim, float damage, ue::UObject* instigator)
        {
            if (damage <= 0)
                return damage;
            const auto me = game::Pawn();
            if (victim == me)
                return damage * rules.taken;
            const bool squad = Is(victim, "SWATCharacter") || Is(victim, "PlayerCharacter");
            if (squad && rules.protectSquad)
                return 0;
            if (!instigator || instigator != game::Controller())
                return damage;
            if (rules.noFriendlyFire && (squad || Is(victim, "CivilianCharacter")))
                return 0;
            if (!Is(victim, "SuspectCharacter"))
                return damage;
            constexpr float Overkill = 100000;
            return rules.oneHit ? Overkill : damage * rules.dealt;
        }

        float OnTakeDamage(ue::UObject* victim, float damage, void* event, ue::UObject* instigator, ue::UObject* causer)
        {
            hooks::Guard guard;
            return takeDamage(victim, Rule(victim, damage, instigator), event, instigator, causer);
        }

        void OnStartStun(ue::UObject* victim, uint8_t type, ue::UObject* causer, float duration)
        {
            hooks::Guard guard;
            if (rules.noStuns && victim == game::Pawn())
                return;
            startStun(victim, type, causer, duration);
        }

        // Every way someone finds out about an enemy ends here, whether they saw, heard or felt them.
        void OnAddKnownEnemy(ue::UObject* targeting, ue::UObject* enemy, bool force)
        {
            hooks::Guard guard;
            if (rules.unseen && enemy && enemy == game::Pawn())
                return;
            addKnownEnemy(targeting, enemy, force);
        }

        // Too many hits on them, or on people who can't fight back, all end here.
        void OnTurnSquad(ue::UObject* swatManager, ue::UObject* player, bool bringThem)
        {
            hooks::Guard guard;
            if (!rules.loyal)
                turnSquad(swatManager, player, bringThem);
        }

        ue::UObject* TargetingOf(const ue::UObject* controller)
        {
            return game::Read<ue::UObject*>(controller, "CyberneticController", "TargetingComponent").value_or(nullptr);
        }

        std::vector<ue::UObject*> SuspectTargeting()
        {
            std::vector<ue::UObject*> found;
            for (const auto controller : game::Assets("SuspectController"))
                if (const auto targeting = TargetingOf(controller))
                    found.push_back(targeting);
            return found;
        }

        bool Drop(ue::UObject* targeting, std::string_view list, const ue::UObject* who)
        {
            const auto offset = reflect::Offset("TargetingComponent", list);
            if (!who || !offset)
                return false;
            auto& known = *reinterpret_cast<ue::TArray<ue::UObject*>*>(reinterpret_cast<uint8_t*>(targeting) + *offset);
            bool dropped = false;
            for (int i = known.Num - 1; known.Data && i >= 0; --i)
                if (known.Data[i] == who)
                {
                    known.Data[i] = known.Data[--known.Num];
                    dropped = true;
                }
            return dropped;
        }

        // The game never takes a turned squad back, so undo what it did to each of them.
        void Calm(ue::UObject* me)
        {
            for (const auto controller : game::Assets("SWATController"))
            {
                const auto targeting = TargetingOf(controller);
                if (!targeting || !Drop(targeting, "KnownEnemies", me))
                    continue;
                for (const auto name : {"TrackedTarget", "LastTrackedTarget", "LastKnownEnemy"})
                    if (const auto offset = reflect::Offset("TargetingComponent", name))
                        if (auto& target = *reinterpret_cast<ue::UObject**>(reinterpret_cast<uint8_t*>(targeting) + *offset); target == me)
                            target = nullptr;
                game::Call(targeting, "AddKnownFriendly", [me](game::Params& params) { return params.Set("Friendly", me); });
                const auto officer = game::Read<ue::UObject*>(controller, "Controller", "Pawn").value_or(nullptr);
                const auto health = game::Read<ue::UObject*>(officer, "ReadyOrNotCharacter", "CharacterHealth").value_or(nullptr);
                if (health)
                    game::Call(health, "DisableUnlimitedResource");
                log::Info("calmed an officer who had turned");
            }
        }
    }

    void Update()
    {
        const auto me = game::Pawn();
        if (!me)
            return;
        if (static uint64_t next = 0; rules.loyal && !game::Joined() && GetTickCount64() >= next)
        {
            constexpr uint64_t Every = 500;
            next = GetTickCount64() + Every;
            Calm(me);
        }
        if (tried)
            return;
        tried = true;
        const auto damage = natives::Virtual(me, game::Defaults("GameplayStatics"), "ApplyDamage");
        const auto stun = natives::Virtual(me, me, "StartStun");
        const bool made = damage && hooks::Create("TakeDamage", damage, &OnTakeDamage, &takeDamage) && stun &&
                          hooks::Create("StartStun", stun, &OnStartStun, &startStun);
        if (!made)
            log::Warn("damage hooks failed, take damage {} stun {}", damage != nullptr, stun != nullptr);
        const auto notice = natives::Direct(game::Defaults("TargetingComponent"), "AddKnownEnemy");
        noticeFailed = !notice || !hooks::Create("AddKnownEnemy", notice, &OnAddKnownEnemy, &addKnownEnemy);
        if (noticeFailed)
            log::Warn("notice hook failed, found {}", notice != nullptr);
        const auto turn = natives::LastCall(natives::Direct(game::Defaults("CoopGM"), "IncapHumanKilled"));
        loyalFailed = !turn || !hooks::Create("TurnSquad", turn, &OnTurnSquad, &turnSquad);
        if (loyalFailed)
            log::Warn("squad hook failed, found {}", turn != nullptr);
        failed = !made;
    }

    bool Failed()
    {
        return failed;
    }

    bool NoticeFailed()
    {
        return noticeFailed;
    }

    bool LoyalFailed()
    {
        return loyalFailed;
    }

    void ForgetMe()
    {
        const auto me = game::Pawn();
        for (const auto targeting : SuspectTargeting())
            for (const auto list : {"KnownEnemies", "AllKnownCharacters"})
                Drop(targeting, list, me);
    }

    void NoticeMe()
    {
        const auto me = game::Pawn();
        for (const auto targeting : SuspectTargeting())
            if (me && game::Return<bool>(targeting, "CanCharacterBeSeen", [me](game::Params& params) { return params.Set("InCharacter", me); }).value_or(false))
                game::Call(targeting, "AddKnownEnemy", [me](game::Params& params) { return params.Set("Enemy", me); });
    }
}
