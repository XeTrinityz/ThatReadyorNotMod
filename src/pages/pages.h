#pragma once

namespace xt::catalog
{
    struct Page;
}

namespace tron::pages
{
    // Every page, in the order the menu shows them. The kit adds Settings after them.
    void Add();

    // Once the settings are read, long before the game has a window.
    void Loaded();

    void AddPlayer();
    // A tab on the Player page.
    void AddCamera(xt::catalog::Page& page);
    void AddSquad();
    void AddWeapons();
    void AddWorld();
    void AddTravel();
    void AddTools();
}
