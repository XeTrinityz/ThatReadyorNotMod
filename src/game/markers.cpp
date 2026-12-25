#include "game/markers.h"

#include <cmath>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>

#include "game/game.h"
#include "xt/features/feature.h"
#include "xt/ui/markers.h"
#include "xt/unreal/camera.h"
#include "xt/unreal/engine.h"

namespace tron::markers
{
    namespace
    {
        using mission::Kind;
        using mission::State;

        constexpr const char* Name = "mission";

        struct Type
        {
            ImU32 colour;
            const char* glyph;
        };
        constexpr std::array<Type, mission::Kinds> Types{{
            {IM_COL32(255, 92, 122, 255), "skull"},
            {IM_COL32(110, 231, 150, 255), "user"},
            {IM_COL32(94, 180, 255, 255), "shield"},
            {IM_COL32(255, 196, 84, 255), "search"},
            {IM_COL32(200, 120, 255, 255), "radio"},
            {IM_COL32(255, 130, 60, 255), "trap"},
        }};

        std::array<Rows, mission::Kinds> rows{};

        bool shown = false;

        void Hide()
        {
            if (!shown)
                return;
            shown = false;
            xt::markers::Set(Name, {});
            camera::Follow(nullptr);
        }

        // The tablet, the pause menu and the mission's end all bring the mouse up.
        bool Covered()
        {
            return game::Flag(game::Controller(), "bShowMouseCursor").value_or(false) ||
                   game::Read<bool>(game::Pawn(), "BasePlayer_C", "TabletOpen").value_or(false);
        }

        void Show()
        {
            const auto manager = game::Read<ue::UObject*>(game::Controller(), "PlayerController", "PlayerCameraManager").value_or(nullptr);
            const auto me = manager ? game::Where(game::Pawn()) : std::nullopt;
            if (!me || Covered() || !camera::Follow(manager))
                return Hide();

            std::vector<xt::markers::Marker> list;
            for (const auto& thing : mission::Things())
            {
                const auto actor = thing.actor.Get();
                const auto& row = rows[static_cast<size_t>(thing.kind)];
                // Someone arrested and called in is off the player's list.
                if (!actor || !row.shown->On() || (thing.kind != Kind::Officer && thing.state == State::Done))
                    continue;
                const auto at = thing.Person() && !thing.lying ? game::Where(actor).value_or(thing.at) : thing.at;
                const float metres = Metres(at, *me);
                if (row.range && metres > row.range->Value())
                    continue;
                xt::markers::Marker marker;
                marker.position[0] = static_cast<float>(at.X);
                marker.position[1] = static_cast<float>(at.Y);
                // Someone standing is found by their middle, and a marker there covers them.
                constexpr double Gap = 20;
                marker.position[2] = static_cast<float>(at.Z + (thing.Person() && !thing.lying ? thing.top + Gap : 0));
                const auto& type = Types[static_cast<size_t>(thing.kind)];
                marker.colour = type.colour;
                marker.glyph = type.glyph;
                if (row.style)
                    marker.show = xt::markers::Picked(*row.style);
                if (row.health && row.health->On() && thing.Person())
                    marker.bar = thing.health;
                marker.label = thing.label;
                if (thing.kind != Kind::Officer && thing.state == State::GaveUp)
                    marker.label += " (surrendered)";
                else if (thing.Person() && thing.state == State::Unreported)
                    marker.label += thing.kind == Kind::Officer ? " (down)" : " (not reported)";
                marker.distance = metres;
                list.push_back(std::move(marker));
            }
            shown = true;
            xt::markers::Set(Name, std::move(list));
        }
    }

    float Metres(const ue::FVector& a, const ue::FVector& b)
    {
        return static_cast<float>(std::hypot(a.X - b.X, a.Y - b.Y, a.Z - b.Z) / 100);
    }

    void Use(const std::array<Rows, mission::Kinds>& each)
    {
        rows = each;
        xt::markers::SetProjector(&camera::Project);
    }

    void Update()
    {
        bool any = false;
        for (const auto& row : rows)
            any |= row.shown && row.shown->On();
        if (!any || !game::InMission())
            return Hide();
        Show();
    }
}
