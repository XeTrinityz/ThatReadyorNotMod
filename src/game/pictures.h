#pragma once

#include <cstdint>
#include <functional>

#include "xt/ui/icons.h"
#include "xt/unreal/ue.h"
#include "tron.h"

// The game's own icons for the lists. The engine draws them on a canvas nobody sees and the pixels are read back from it,
// so nothing has to be taken out of the paks.
namespace tron::pictures
{
    // Game thread. Has a picture drawn for a list entry. `load` hands over its texture, loaded if it has to be, or null
    // when there is none.
    void Want(uint64_t key, std::function<ue::UObject*()> load);
    // Shows the picture of `of` for `key` too.
    void Share(uint64_t key, uint64_t of);
    // Game thread, every tick.
    void Update();

    // For Browser::art. Waits for a picture that's about to be drawn.
    bool Art(uint64_t key, xt::ui::icons::Image& image);
}
