#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// Copies of the game's save folder, kept beside the mod's settings. Any thread.
namespace tron::saves
{
    struct Copy
    {
        std::string name;
        std::filesystem::path folder;
        std::filesystem::file_time_type made;
    };

    std::vector<Copy> All();
    // Game thread. The game writes its files as things happen, so they are copied as they are. `done` hears whether it
    // worked.
    void Make(std::function<void(bool)> done);
    // Game thread, every tick.
    void Update();
    bool Delete(const std::string& name);

    // The game keeps its saves in memory and writes over them, so a copy only goes back before the game reads them.
    bool Queue(const std::string& name);
    std::string Queued();
    // Before the game reads its saves. Keeps a copy of what it replaces.
    void PutBack();
}
