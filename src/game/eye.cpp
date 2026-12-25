#include "game/eye.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <map>
#include <optional>
#include <vector>

#include <intrin.h>
#include <windows.h>

#include "game/game.h"
#include "game/natives.h"
#include "xt/core/hooks.h"
#include "xt/core/log.h"
#include "xt/core/scan.h"
#include "xt/input/camera.h"
#include "xt/unreal/engine.h"
#include "xt/unreal/gamethread.h"

namespace tron::eye
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        enum class Mode
        {
            Off,
            Free,
            Behind,
        };

        // Centimetres and degrees a second.
        constexpr double BaseSpeed = 600;
        constexpr double StickTurn = 120;
        constexpr double Steepest = 89;
        constexpr double Radians = 0.017453292519943295;

        bool fly = false;
        bool behind = false;
        double back = 180;

        Mode mode = Mode::Off;
        engine::Weak lens;
        // What the view was on before flying, to give it back to.
        engine::Weak previous;
        ue::FVector at;
        double yaw = 0;
        double pitch = 0;
        // How much of the way back is free of walls, 0 to 1.
        double room = 1;
        // With less room than this the camera would be inside the player.
        constexpr double Tightest = 50;
        bool tight = false;
        Clock::time_point last;
        std::atomic<bool> flying = false;
        std::atomic<float> speed = 1;

        Clock::time_point fitted;

        // Whose field of view is held, and since when it has been right.
        engine::Weak widened;
        float width = 0;
        bool lent = true;
        Clock::time_point settled;

        // The gun in the player's hands is a second one, held where their own eyes are, and the game shows it to every camera.
        engine::Weak held;
        std::vector<engine::Weak> parts;

        // Where the player's eyes are while the camera sits behind them.
        ue::FVector head;
        bool seated = false;
        std::atomic<bool> failed = false;
        bool tried = false;

        using ViewPointFn = void (*)(ue::UObject*, ue::FVector*, ue::FRotator*);
        ViewPointFn viewPoint = nullptr;

        // The local player asks for the view to draw it, and that one has to stay behind the player. It's one of its virtuals.
        bool Draws(void* caller, const ue::UObject* controller)
        {
            static std::map<void*, bool> known;
            if (const auto it = known.find(caller); it != known.end())
                return it->second;
            const auto player = game::Read<ue::UObject*>(controller, "PlayerController", "Player").value_or(nullptr);
            DWORD64 base = 0;
            auto entry = RtlLookupFunctionEntry(reinterpret_cast<DWORD64>(caller), &base, nullptr);
            if (!player || !entry)
                return true;
            // A long function is listed in parts, each pointing back to the one before.
            constexpr uint8_t Chained = UNW_FLAG_CHAININFO << 3;
            for (auto info = reinterpret_cast<const uint8_t*>(base + entry->UnwindData); info[0] & Chained;
                info = reinterpret_cast<const uint8_t*>(base + entry->UnwindData))
                entry = reinterpret_cast<PRUNTIME_FUNCTION>(base + entry->UnwindData + 4 + (info[2] + 1) / 2 * 4);
            const auto start = base + entry->BeginAddress;
            const auto virtuals = ue::Read<const uintptr_t*>(player, 0);
            bool draws = false;
            for (size_t i = 0; !draws && scan::InText(virtuals[i]); ++i)
                draws = virtuals[i] == start;
            return known[caller] = draws;
        }

        // What can be used, and how far away it is, goes by the camera. This moves the view up beside the player's head
        // along the same line, so reach counts from them and what's mid screen still gets picked.
        void OnViewPoint(ue::UObject* controller, ue::FVector* from, ue::FRotator* look)
        {
            hooks::Guard guard;
            viewPoint(controller, from, look);
            if (!from || !look || !gamethread::IsGameThread() || !seated || controller != game::Controller() ||
                Draws(_ReturnAddress(), controller))
                return;
            const double cy = std::cos(look->Yaw * Radians), sy = std::sin(look->Yaw * Radians);
            const double cp = std::cos(look->Pitch * Radians), sp = std::sin(look->Pitch * Radians);
            const double along = (head.X - from->X) * cy * cp + (head.Y - from->Y) * sy * cp + (head.Z - from->Z) * sp;
            if (along <= 0 || along > back * 1.5)
                return;
            *from = {from->X + cy * cp * along, from->Y + sy * cp * along, from->Z + sp * along};
        }

        void Hook(ue::UObject* controller)
        {
            if (tried)
                return;
            tried = true;
            const auto target = natives::Virtual(controller, controller, "GetPlayerViewPoint");
            failed = !target || !hooks::Create("GetPlayerViewPoint", target, &OnViewPoint, &viewPoint);
            if (failed)
                log::Warn("view point hook failed, found {}", target != nullptr);
        }

        ue::UObject* Viewed(ue::UObject* controller)
        {
            return game::Return<ue::UObject*>(controller, "GetViewTarget").value_or(nullptr);
        }

        void View(ue::UObject* controller, ue::UObject* target)
        {
            game::Call(controller, "SetViewTargetWithBlend", [target](game::Params& params) { return params.Set("NewViewTarget", target); });
        }

        void ShowHeld()
        {
            for (const auto& part : parts)
                if (const auto component = part.Get())
                    game::Call(component, "SetOnlyOwnerSee", [](game::Params& params) { return params.Set("bNewOnlyOwnerSee", false); });
            parts.clear();
            held = {};
        }

        void HideHeld()
        {
            const auto item = game::Return<ue::UObject*>(game::Pawn(), "GetEquippedItem").value_or(nullptr);
            if (item == held.Get())
                return;
            ShowHeld();
            if (!item)
                return;
            held = engine::MakeWeak(item);
            for (const auto component : game::ComponentsOf(item, "PrimitiveComponent"))
            {
                if (game::Flag(component, "bOnlyOwnerSee").value_or(true))
                    continue;
                game::Call(component, "SetOnlyOwnerSee", [](game::Params& params) { return params.Set("bNewOnlyOwnerSee", true); });
                parts.push_back(engine::MakeWeak(component));
            }
        }

        // Sights, the tablet and the menus only work through the player's own eyes.
        bool OwnEyes(ue::UObject* me, ue::UObject* controller)
        {
            return game::Read<bool>(me, "ReadyOrNotCharacter", "bAiming").value_or(false) ||
                   game::Read<bool>(me, "BasePlayer_C", "TabletOpen").value_or(false) ||
                   game::Flag(controller, "bShowMouseCursor").value_or(false);
        }

        ue::UObject* Eyes(ue::UObject* me)
        {
            return game::Read<ue::UObject*>(me, "PlayerCharacter", "FirstPersonCameraComponent").value_or(nullptr);
        }

        // The player only copies the game's setting when asked to, so it's lent a value for that one call.
        bool Lend(ue::UObject* me, std::optional<float> degrees)
        {
            const auto settings = game::Return<ue::UObject*>(game::Defaults("GameUserSettings"), "GetGameUserSettings").value_or(nullptr);
            const auto offset = reflect::Offset("ReadyOrNotGameUserSettings", "FieldOfView");
            if (!me || !settings || !offset)
                return false;
            auto& setting = *reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(settings) + *offset);
            const float own = setting;
            setting = degrees.value_or(own);
            const bool copied = game::Call(me, "UpdateSettings");
            setting = own;
            return copied;
        }

        // Our camera sees as wide as the player's own eyes.
        void Match(ue::UObject* actor, ue::UObject* me)
        {
            const auto wide = game::Read<float>(Eyes(me), "CameraComponent", "FieldOfView");
            const auto component = game::Read<ue::UObject*>(actor, "CameraActor", "CameraComponent").value_or(nullptr);
            if (wide && game::Read<float>(component, "CameraComponent", "FieldOfView") != wide)
                game::Call(component, "SetFieldOfView", [&wide](game::Params& params) { return params.Set("InFieldOfView", *wide); });
        }

        // The vest other cameras see isn't updated for its own player, so it stays standing when they crouch. The game
        // switches the updates off again by itself, and a new vest starts out the same way.
        void FitVest(ue::UObject* me)
        {
            const auto now = Clock::now();
            if (now - fitted < std::chrono::milliseconds(500))
                return;
            fitted = now;
            const auto vest = game::Read<ue::UObject*>(me, "PlayerCharacter", "ArmorVisualizationComponent").value_or(nullptr);
            if (vest)
                game::Call(vest, "SetComponentTickEnabled", [](game::Params& params) { return params.Set("bEnabled", true); });
        }

        ue::UObject* Lens(ue::UObject* manager)
        {
            if (const auto actor = lens.Get())
                return actor;
            const auto from = game::Return<ue::FVector>(manager, "GetCameraLocation");
            const auto actor = from ? game::Spawn(engine::FindClass("CameraActor"), *from) : nullptr;
            if (!actor)
                return nullptr;
            const auto component = game::Read<ue::UObject*>(actor, "CameraActor", "CameraComponent").value_or(nullptr);
            game::Call(component, "SetConstraintAspectRatio", [](game::Params& params) { return params.Set("bInConstrainAspectRatio", false); });
            lens = engine::MakeWeak(actor);
            return actor;
        }

        void Place(ue::UObject* actor)
        {
            game::Call(actor, "K2_SetActorLocationAndRotation", [](game::Params& params) {
                return params.Set("NewLocation", at) && params.Set("NewRotation", ue::FRotator{pitch, yaw, 0}) && params.Set("bTeleport", true);
            });
        }

        void Leave(ue::UObject* controller)
        {
            const auto actor = lens.Get();
            if (controller && actor && Viewed(controller) == actor)
            {
                const auto to = mode == Mode::Free && previous.Get() && previous.Get() != actor ? previous.Get() : game::Pawn();
                View(controller, to);
            }
            if (mode == Mode::Free)
            {
                flying = false;
                input::camera::SetCaptured(false);
            }
            ShowHeld();
            previous = {};
            mode = Mode::Off;
        }

        void Enter(Mode next, ue::UObject* controller, ue::UObject* manager)
        {
            mode = next;
            last = Clock::now();
            room = 1;
            tight = false;
            if (next != Mode::Free)
                return;
            at = game::Return<ue::FVector>(manager, "GetCameraLocation").value_or(at);
            const auto look = game::Return<ue::FRotator>(manager, "GetCameraRotation").value_or(ue::FRotator{});
            yaw = look.Yaw;
            pitch = std::clamp(std::remainder(look.Pitch, 360.0), -Steepest, Steepest);
            previous = engine::MakeWeak(Viewed(controller));
            input::camera::SetCaptured(true);
            flying = true;
        }

        void MoveFree(double seconds)
        {
            const auto motion = input::camera::Take();
            yaw += motion.yaw + motion.yawRate * StickTurn * seconds;
            pitch = std::clamp(pitch + motion.pitch + motion.pitchRate * StickTurn * seconds, -Steepest, Steepest);
            const double cy = std::cos(yaw * Radians), sy = std::sin(yaw * Radians);
            const double cp = std::cos(pitch * Radians), sp = std::sin(pitch * Radians);
            const double step = BaseSpeed * motion.speed * seconds;
            at.X += (cp * cy * motion.forward - sy * motion.right) * step;
            at.Y += (cp * sy * motion.forward + cy * motion.right) * step;
            at.Z += (sp * motion.forward + motion.up) * step;
            speed = motion.speed;
        }

        bool MoveBehind(ue::UObject* me, double seconds)
        {
            const auto now = game::Return<ue::FVector>(Eyes(me), "K2_GetComponentLocation");
            const auto look = game::Return<ue::FRotator>(me, "GetControlRotation");
            if (!now || !look)
                return false;
            head = *now;
            yaw = look->Yaw;
            pitch = std::remainder(look->Pitch, 360.0);
            const double cy = std::cos(yaw * Radians), sy = std::sin(yaw * Radians);
            const double cp = std::cos(pitch * Radians), sp = std::sin(pitch * Radians);
            const double side = back * 0.28;
            const ue::FVector way{-cy * cp * back - sy * side, -sy * cp * back + cy * side, -sp * back + 12};
            // Close to a wall it moves in at once, and back out slowly.
            const double open = game::Open(me, head, {head.X + way.X, head.Y + way.Y, head.Z + way.Z}, 12);
            room = std::min(open, room + seconds * 3);
            tight = open * back < (tight ? Tightest * 1.5 : Tightest);
            if (tight)
                return false;
            at = {head.X + way.X * room, head.Y + way.Y * room, head.Z + way.Z * room};
            return true;
        }
    }

    void Fly(bool on)
    {
        fly = on;
        if (!on && !behind)
            Leave(game::Controller());
    }

    void Behind(bool on)
    {
        behind = on;
        if (!on && !fly)
            Leave(game::Controller());
    }

    void Back(float metres)
    {
        back = metres * 100;
    }

    bool Widen(float degrees)
    {
        const auto me = game::Pawn();
        if (!me)
            return true;
        const auto now = Clock::now();
        if (me == widened.Get() && degrees == width)
        {
            // Sights and the tablet zoom on their own, and the view takes a moment to settle after them.
            const auto wide = game::Read<float>(Eyes(me), "CameraComponent", "FieldOfView");
            if (!wide || OwnEyes(me, game::Controller()) || std::abs(*wide - degrees) < 0.5f)
                settled = now;
            // The game copies its own setting back when its settings screen closes.
            if (now - settled < std::chrono::seconds(2))
                return lent;
        }
        // Taking the setting over is too slow for every step of a drag.
        else if (now - settled < std::chrono::milliseconds(200))
            return lent;
        widened = engine::MakeWeak(me);
        width = degrees;
        settled = now;
        return lent = Lend(me, degrees);
    }

    void Unwiden()
    {
        widened = {};
        if (const auto me = game::Pawn())
            Lend(me, std::nullopt);
    }

    void Frame()
    {
        seated = false;
        if (!fly && !behind)
        {
            if (const auto actor = lens.Get())
                game::Call(actor, "K2_DestroyActor");
            lens = {};
            return;
        }
        const auto me = game::Pawn();
        const auto controller = game::Controller();
        const auto manager = game::Read<ue::UObject*>(controller, "PlayerController", "PlayerCameraManager").value_or(nullptr);
        if (!me || !manager)
            return Leave(controller);
        if (behind)
            Hook(controller);
        const auto next = fly ? Mode::Free : OwnEyes(me, controller) ? Mode::Off : Mode::Behind;
        if (next != mode)
        {
            Leave(controller);
            if (next != Mode::Off)
                Enter(next, controller, manager);
        }
        if (mode == Mode::Off)
            return;

        const auto now = Clock::now();
        // A hitch shouldn't throw the camera across the map.
        const double seconds = std::min(std::chrono::duration<double>(now - last).count(), 0.1);
        last = now;
        const auto view = Viewed(controller);
        // The game looks elsewhere at times, like through a camera or at the end of a mission. Third person leaves it be.
        if (mode == Mode::Behind && view != me && view != lens.Get())
            return;
        const auto actor = Lens(manager);
        if (!actor)
            return;
        if (mode == Mode::Free)
            MoveFree(seconds);
        else if (!MoveBehind(me, seconds))
        {
            if (view == actor)
                View(controller, me);
            return;
        }
        Place(actor);
        Match(actor, me);
        FitVest(me);
        HideHeld();
        seated = mode == Mode::Behind;
        if (view != actor)
        {
            if (view)
                previous = engine::MakeWeak(view);
            View(controller, actor);
        }
    }

    bool BringPlayer()
    {
        constexpr double Deepest = 10000;
        const auto me = game::Pawn();
        const double down = game::Open(me, at, {at.X, at.Y, at.Z - Deepest}, 0);
        return down < 1 && game::Move(me, {at.X, at.Y, at.Z - down * Deepest});
    }

    bool Failed()
    {
        return failed;
    }

    bool Flying()
    {
        return flying;
    }

    float Speed()
    {
        return speed;
    }
}
