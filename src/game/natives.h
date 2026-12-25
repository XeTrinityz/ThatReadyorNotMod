#pragma once

#include <string_view>

#include "tron.h"
#include "xt/unreal/ue.h"

// The game's own code behind a blueprint function, to hook. Null when it isn't found.
namespace tron::natives
{
    // For one that isn't virtual.
    void* Direct(const ue::UObject* owner, std::string_view function);
    // The last call a short function makes, for one that only passes on to what's wanted.
    void* LastCall(const void* function);
    // For one that calls a virtual. `object` is what it runs on, and `owner` has the function.
    void* Virtual(const ue::UObject* object, const ue::UObject* owner, std::string_view function);
}
