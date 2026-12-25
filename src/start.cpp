#include "start.h"

#include <format>
#include <stop_token>
#include <windows.h>

#include "xt/unreal/engine.h"
#include "xt/unreal/gamethread.h"
#include "features/track.h"
#include "game/combat.h"
#include "game/eye.h"
#include "game/game.h"
#include "game/markers.h"
#include "game/pictures.h"
#include "game/saves.h"
#include "game/traits.h"
#include "xt/core/log.h"
#include "xt/features/catalog.h"
#include "xt/novus/prompts.h"

namespace tron::start
{
    void Start()
    {
        saves::PutBack();
        // The kit can't ask a start to give up, so the engine's own wait of 60 seconds is the limit.
        if (engine::Init(std::stop_token{}))
            gamethread::Init();
    }

    void Stop()
    {
        engine::RestoreNatives();
        gamethread::Shutdown();
    }

    // The free camera and the markers can't wait for the slower tick.
    void Frame()
    {
        eye::Frame();
        markers::Update();
    }

    void Overlay(ImDrawList* list, const ImVec2& screen)
    {
        static const auto controls = dynamic_cast<const Toggle*>(catalog::Find("player.camera.freecam.controls"));
        const auto speed = std::format("Speed x{:.1f}", eye::Speed());
        xt::novus::prompts::DrawCameraPanel(list, screen, "Free Camera", speed.c_str(), eye::Flying() && controls && controls->On());
    }

    void Refresh(bool)
    {
        game::Refresh();
        combat::Update();
        traits::Update();
        saves::Update();
        pictures::Update();
    }

    void Stopped(const xt::Feature* feature)
    {
        track::Restore(feature);
    }

    void Second()
    {
        track::Prune();
    }
}
