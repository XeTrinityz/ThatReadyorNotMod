#pragma once

// A camera of our own, flown freely or kept behind the player. It's a plain CameraActor set as the view target, so the
// game's own cameras stay as they are. Game thread unless noted.
namespace tron::eye
{
    // Set by the rows. Flying wins when both are on.
    void Fly(bool on);
    void Behind(bool on);
    // How far back third person sits, in metres.
    void Back(float metres);

    // Holds the game's field of view, in degrees. The game's own setting is never changed. False when it isn't where it was.
    bool Widen(float degrees);
    void Unwiden();

    // Moves the camera, once a frame.
    void Frame();
    // Puts the player on the floor under the camera.
    bool BringPlayer();

    // Any thread. True when the game's view code wasn't found, so nothing could be used from behind.
    bool Failed();
    // Any thread, for the overlay.
    bool Flying();
    // From Shift and the mouse wheel.
    float Speed();
}
