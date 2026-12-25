#include "pages/pages.h"

#include <cmath>

#include "game/combat.h"
#include "game/mission.h"
#include "pages/common.h"

namespace tron::pages
{
    namespace
    {
        // What the damage hook does goes by a rule, so the row only has to keep it set.
        void LockHooked(Feature& row)
        {
            Lock(row);
            row.wait = [first = row.wait]() -> std::string { return combat::Failed() ? NoHook : first(); };
        }

        // A long fall still marks the legs as hit, even when it takes no health.
        Toggle* Invincibility()
        {
            auto* row = catalog::Make<Toggle>("player.survival.god", "Invincibility", "Nothing hurts or stuns you");
            const auto missing = NewMissing();
            Lock(*row, missing);
            row->tick = [row, missing, pace = Pace(500)]() mutable {
                const auto me = game::Pawn();
                if (me && !game::HoldFlag(row, me, "bGodMode", true))
                    *missing = true;
                if (me && pace.Due() && game::Return<bool>(me, "IsFullHealth").value_or(false))
                    mission::ForgetHits(me);
            };
            return row;
        }

        Toggle* Ignored()
        {
            auto* row = catalog::Make<Toggle>("player.survival.unseen", "Ignored by Enemies", "Suspects don't see you");
            Lock(*row);
            row->wait = [first = row->wait]() -> std::string { return combat::NoticeFailed() ? NoHook : first(); };
            row->tick = [pace = Pace(500)]() mutable {
                combat::rules.unseen = true;
                if (pace.Due())
                    combat::ForgetMe();
            };
            row->restore = [] {
                combat::rules.unseen = false;
                combat::NoticeMe();
            };
            return row;
        }

        Slider* Regeneration()
        {
            auto* row = catalog::Make<Slider>("player.survival.regen", "Health Regeneration", "Health back each second", 0.0f, 50.0f, 1.0f, 0.0f, "");
            Lock(*row);
            row->tick = [row, pace = Pace(500)]() mutable {
                const auto me = game::Pawn();
                if (me && pace.Due() && game::Return<bool>(me, "IsActive").value_or(false) && !game::Return<bool>(me, "IsFullHealth").value_or(true))
                    game::Call(me, "IncreaseHealth", [row](game::Params& params) { return params.Set("Amount", row->Value() / 2); });
            };
            return row;
        }

        // Moves the player along the camera with the game's own movement input, so it works on keys and sticks alike.
        Toggle* Fly()
        {
            auto* row = catalog::Make<Toggle>("player.movement.fly", "Noclip", "Where you look, through walls");
            auto* speed = catalog::Make<Slider>("player.movement.flyspeed", "Noclip Speed", "Metres a second", 1.0f, 30.0f, 1.0f, 6.0f, " m/s");
            row->options.push_back(speed);
            row->saved = false;
            Lock(*row);
            // Engine.EMovementMode.
            enum : uint8_t
            {
                Falling = 3,
                Flying = 5,
            };
            const auto mode = [](uint8_t to) {
                game::Call(game::Movement(), "SetMovementMode", [to](game::Params& params) { return params.Set("NewMovementMode", to); });
            };
            const auto solid = [](bool on) {
                game::Call(game::Pawn(), "SetActorEnableCollision", [on](game::Params& params) { return params.Set("bNewActorEnableCollision", on); });
            };
            row->tick = [row, speed, mode, solid] {
                const auto me = game::Pawn();
                const auto movement = game::Movement();
                if (!me || !movement)
                    return;
                const auto way = game::Return<ue::FVector>(me, "GetLastMovementInputVector");
                const auto look = game::Return<ue::FRotator>(me, "GetControlRotation");
                const auto now = game::Read<uint8_t>(movement, "CharacterMovementComponent", "MovementMode");
                const auto velocity = reflect::Offset("MovementComponent", "Velocity");
                const auto braking = reflect::Offset("CharacterMovementComponent", "BrakingDecelerationFlying");
                const auto top = reflect::Offset("CharacterMovementComponent", "MaxFlySpeed");
                if (!way || !look || !now || !velocity || !braking || !top)
                    return;
                if (*now != Flying)
                {
                    mode(Flying);
                    solid(false);
                }
                const float most = speed->Value() * 100;
                track::Write<float>(row, movement, *top, most);
                track::Write<float>(row, movement, *braking, 100000.0f);
                constexpr double Radians = 0.017453292519943295;
                const double yaw = look->Yaw * Radians, pitch = look->Pitch * Radians;
                const double ahead = way->X * std::cos(yaw) + way->Y * std::sin(yaw);
                const double aside = way->Y * std::cos(yaw) - way->X * std::sin(yaw);
                const ue::FVector to{(std::cos(yaw) * std::cos(pitch) * ahead - std::sin(yaw) * aside) * most,
                    (std::sin(yaw) * std::cos(pitch) * ahead + std::cos(yaw) * aside) * most, std::sin(pitch) * ahead * most};
                *reinterpret_cast<ue::FVector*>(reinterpret_cast<uint8_t*>(movement) + *velocity) = to;
            };
            row->restore = [mode, solid] {
                if (!game::Pawn())
                    return;
                solid(true);
                mode(Falling);
            };
            return row;
        }

        int GiveUsedGear()
        {
            int given = 0;
            for (const auto type : mission::UsedGear(game::Pawn()))
                given += mission::GiveBack(game::Pawn(), type);
            return given;
        }

        Button* RefillRow(const char* id, const char* label, const char* help, bool health, bool ammo, bool gear)
        {
            auto* row = JobButton(id, label, help, [health, ammo, gear] {
                PostJob([health, ammo, gear] {
                    if (health && !mission::Heal(game::Pawn()))
                        return Alert(L"You're down");
                    const int filled = ammo ? mission::FillMagazines(game::Pawn(), true) : 0;
                    const int given = gear ? GiveUsedGear() : 0;
                    if (ammo && !health)
                        filled ? Tell(std::format(L"{} magazine{} filled", filled, filled == 1 ? L"" : L"s")) : Alert(L"Every magazine is full");
                    if (gear && !health)
                        given ? Tell(std::format(L"{} back", given)) : Alert(L"You haven't used any");
                });
            });
            Lock(*row);
            return row;
        }
    }

    void AddPlayer()
    {
        auto& page = catalog::AddPage("Player", "user");
        auto& tab = catalog::AddTab(page, "General");

        auto* stuns = catalog::Make<Toggle>("player.survival.stuns", "No Stuns", "Flashbangs, gas and tasers do nothing");
        LockHooked(*stuns);
        stuns->tick = [] { combat::rules.noStuns = true; };
        stuns->restore = [] { combat::rules.noStuns = false; };

        auto* taken = catalog::Make<Slider>("player.survival.taken", "Damage Taken", "How hard you're hit", 0.0f, 200.0f, 10.0f, 100.0f, "%");
        LockHooked(*taken);
        taken->tick = [taken] { combat::rules.taken = taken->Value() / 100; };
        taken->restore = [] { combat::rules.taken = 1.0f; };

        catalog::Add(tab, "Survival",
            {Invincibility(), Ignored(), stuns, taken, Regeneration()})
            .Look("shield", "rose");

        catalog::Add(tab, "Refill",
            {RefillRow("player.refill.all", "Refill Everything", "Health, ammo and used gear", true, true, true),
                RefillRow("player.refill.health", "Heal", "Full health, no more injuries", true, false, false),
                RefillRow("player.refill.ammo", "Refill Ammo", "Every magazine you carry", false, true, false),
                RefillRow("player.refill.gear", "Refill Gear", "Grenades and devices you used up", false, false, true)})
            .Look("heart", "emerald");

        catalog::Add(tab, "Movement",
            {ScaleSlider("player.movement.speed", "Move Speed", "Walking and running", 50, 300, 10,
                 {{.className = "PlayerCharacter", .property = "RunSpeed", .pick = [] {
                       const auto me = game::Pawn();
                       return me ? std::vector{me} : std::vector<ue::UObject*>{};
                   }}}),
                Fly()})
            .Look("footsteps", "cyan");

        AddCamera(page);
    }
}
