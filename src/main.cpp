#include <windows.h>

#include "pages/pages.h"
#include "start.h"
#include "xt/entry.h"

XT_MOD({
    .game = "Ready or Not",
    .version = MOD_VERSION,
    .download = "https://www.nexusmods.com/readyornot/mods/10139",
    .pages = &tron::pages::Add,
    .loaded = &tron::pages::Loaded,
    .start = &tron::start::Start,
    .stop = &tron::start::Stop,
    .ticks = {
        .frame = &tron::start::Frame,
        .refresh = &tron::start::Refresh,
        .stopped = &tron::start::Stopped,
        .second = &tron::start::Second,
    },
    .overlay = &tron::start::Overlay,
});
