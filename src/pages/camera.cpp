#include "pages/pages.h"

#include "game/eye.h"
#include "pages/common.h"
#include "xt/input/camera.h"

namespace tron::pages
{
    namespace
    {
        constexpr float GameView = 90;

        Slider* FieldOfView()
        {
            auto* row = catalog::Make<Slider>("player.camera.fov", "Field of View", "Sights still zoom the same", 60.0f, 130.0f, 1.0f, GameView, "\xC2\xB0");
            const auto missing = NewMissing();
            row->wait = NeedsGame(missing, &game::HasSave);
            row->text = [](float value) { return value == GameView ? std::string("Game") : std::format("{:.0f}\xC2\xB0", value); };
            row->tick = [row, missing] { *missing = !eye::Widen(row->Value()); };
            row->restore = [] { eye::Unwiden(); };
            return row;
        }

        Toggle* HideHud()
        {
            auto* row = catalog::Make<Toggle>("player.camera.hud", "Hide HUD", "Nothing on screen but the game");
            LockView(*row);
            const auto show = [](bool on) { game::Call(game::Controller(), on ? "ShowHUD" : "HideHUD"); };
            row->tick = [show, pace = Pace(500)]() mutable {
                if (pace.Due())
                    show(false);
            };
            row->restore = [show] { show(true); };
            return row;
        }

        // Never saved, so the game doesn't start in it.
        Toggle* FreeCamera()
        {
            auto* row = catalog::Make<Toggle>("player.camera.freecam", "Free Camera", "Flies the camera while you stay put");
            auto* controls = catalog::Make<Toggle>("player.camera.freecam.controls", "Show Camera Controls", "The keys and speed on screen", true);
            row->options.push_back(controls);
            row->saved = false;
            row->wait = NeedsGame(nullptr, &game::HasSave);
            row->tick = [] {
                eye::Fly(true);
                if (input::camera::TakeTeleport() && !game::Joined() && !eye::BringPlayer())
                    Alert(L"No floor under the camera");
            };
            row->restore = [] { eye::Fly(false); };
            return row;
        }

        Toggle* ThirdPerson()
        {
            auto* row = catalog::Make<Toggle>("player.camera.third", "Third Person", "Behind you, until you aim");
            auto* back = catalog::Make<Slider>("player.camera.distance", "Camera Distance", "How far behind you it sits", 1.0f, 4.0f, 0.2f, 1.8f, " m");
            row->options.push_back(back);
            LockView(*row);
            row->wait = [first = row->wait]() -> std::string { return eye::Failed() ? NoHook : first(); };
            row->tick = [back] {
                eye::Back(back->Value());
                eye::Behind(true);
            };
            row->restore = [] { eye::Behind(false); };
            return row;
        }
    }

    void AddCamera(catalog::Page& page)
    {
        auto& tab = catalog::AddTab(page, "Camera");
        catalog::Add(tab, "Camera", {FieldOfView(), ThirdPerson(), FreeCamera(), HideHud()}).Look("camera", "cyan");
    }
}
