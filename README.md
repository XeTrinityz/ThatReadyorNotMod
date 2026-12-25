# That Ready or Not Mod

An in-game mod menu for Ready or Not on PC. It works with keyboard and mouse or a controller, and nothing changes in the game until you turn a row on.

The menu runs on [xtkit](https://github.com/XeTrinityz/xtkit), the kit my mods share.

## What it does

The menu has a page for each part of the game.

- Player: health, refills, speed and noclip, plus field of view, third person and a free camera.
- Squad: keep your officers alive and on your side, heal and refill them, turn on trait bonuses, and manage your career's roster. Player Limit is here too.
- Weapons: ammo, damage and handling, the whole armory in any mission, and the game's loadout screen anywhere.
- World: a list of everyone and everything left to deal with, one-press buttons to wrap up a mission, enemies, doors, traps, game speed and markers.
- Travel: teleport to anyone or anything in the mission, or to a spot you marked.
- Tools: save backups, and unlocks for missions and cosmetics.
- Settings: layout, menu size and side, opacity, the open key and the controller options.

Most rows are switches and sliders, and putting one back puts the game back. Rows that are on stay on through missions and game restarts. Others are one-off actions. Anything that changes your career's officers or your profile for good asks first.

Rows that can't work right now, like most rows in the main menu, show a lock and the reason.

In co-op, only the host can use the rows that change the mission.

## Requirements

- Ready or Not on Steam, version 1.6.1. Other stores haven't been tested.
- [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) x64. It comes in the zip as `winmm.dll`.
- DirectX 11 or 12.

## Install

1. Open the game folder. In Steam, right-click Ready or Not, then Manage, then Browse local files.
2. Copy the `ReadyOrNot` folder from the zip into it and let it merge. You end up with `winmm.dll` next to `ReadyOrNotSteam-Win64-Shipping.exe` in `ReadyOrNot\Binaries\Win64`, and `plugins\ThatReadyorNotMod.asi` beside it.
3. Start the game.

If another mod already gave you an ASI loader as `winmm.dll`, `version.dll` or `dinput8.dll`, keep yours and copy only the `plugins` folder.

When you update, copy the new files over the old ones. Your settings stay.

## Controls

The menu has two layouts. Keyboard and mouse gets a window you click around in. A controller gets a sheet at the side of the screen. It follows whatever you used last, and Settings can pin one.

| Action | Keyboard | Controller |
|---|---|---|
| Open or close | F1 | Both sticks pressed in |
| Look around, or go back to the menu | Middle mouse | |
| Move | Arrow keys | D-pad |
| Change a value | Left, Right | D-pad left, right |
| Select or toggle | Enter | A |
| Back | Backspace | B |
| Previous or next tab | Page Up, Page Down | LB, RB |
| Reset a row | Delete | Y |
| A row's options | Space | X |

Both layouts take these keys. While the keyboard and mouse layout has the mouse, Delete and Space stay with the menu and don't reach the game.

The game keeps running while the menu is open. You can change the open key in Settings, and turn off opening with the sticks there too. The welcome screen lets you pick another key for looking around.

### Hotkeys

With keyboard and mouse, point at a switch, slider, choice or button, press B and then the key you want, like F2 or Shift + F2. You can also click the small keycap after its name. Backspace takes it off again. The key works with the menu open or closed, and a message says what it did. On a slider it goes between the normal value and yours.

## Settings and logs

Everything lives in `Win64\plugins\ThatReadyorNotMod`.

- `settings.toml` holds your settings and hotkeys. Delete it to go back to defaults.
- `saves` holds your save backups.
- `logs\ThatReadyorNotMod.log` is this run. `logs\ThatReadyorNotMod.prev.log` is the run before.

When the game starts, the mod asks GitHub if there's a newer version and tells you if there is. It never downloads anything. Turn it off with Check for Updates in Settings, on the About tab.

## Other mods

The mod changes no game files. A pak mod that changes the same value as a row can clash with it, so leave that row alone or take the pak out.

If a game update breaks something, the rows that need it stop working and the rest of the menu keeps going.

## Reporting a problem

Send `ThatReadyorNotMod.log` from the run where it went wrong. If the game crashed or you restarted it, send `ThatReadyorNotMod.prev.log` too.

## Known limits

- Unlock Cosmetics for Good can give you the Dress to Impress achievement after your next mission. It asks first and backs up your saves.
- DLC missions and cosmetics stay locked.
- With Player Limit up, the tablet still shows 5 as the most players. More than five people in one game hasn't been tested.
- Reporting the last find ends the mission, so Report Everything can too.
- If your squad turned on you, Squad Never Turns on You calms them. It doesn't give back the health you lost, so press Heal.
- The spots you mark last until the mission ends.
- Co-op hasn't been tested yet.

## Uninstall

Delete `winmm.dll`, `plugins\ThatReadyorNotMod.asi` and the `plugins\ThatReadyorNotMod` folder from `ReadyOrNot\Binaries\Win64`. Keep `winmm.dll` if another mod uses it. Copy your backups out of `plugins\ThatReadyorNotMod\saves` first if you want them.

## Building

You need Visual Studio 2022 or newer with the C++ desktop workload and its CMake tools. vcpkg comes with Visual Studio.

The mod builds on xtkit. Clone it into `external\xtkit`, or set `XTKIT_DIR` to a checkout you already have.

```
git clone https://github.com/XeTrinityz/xtkit.git external/xtkit
powershell -NoProfile -ExecutionPolicy Bypass -File dev/build.ps1 -Preset release
python external/xtkit/dev/pack.py
```

The zip is written to `dist`. `pack.py` needs `pefile` (`pip install pefile`).

## Credits

- [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) by ThirteenAG, MIT
- [Dear ImGui](https://github.com/ocornut/imgui), MIT
- [MinHook](https://github.com/TsudaKageyu/minhook), BSD 2-Clause
- [toml++](https://github.com/marzer/tomlplusplus), MIT
- [JSON for Modern C++](https://github.com/nlohmann/json), MIT
- [FreeType](https://freetype.org), FreeType License
- [zlib](https://zlib.net), zlib License
- [Manrope](https://github.com/sharanda/manrope) and [Space Grotesk](https://github.com/floriankarsten/space-grotesk), SIL Open Font License
- [Dumper-7](https://github.com/Encryqed/Dumper-7) by Encryqed, which mapped out the game

Their licence texts ship in `plugins\ThatReadyorNotMod\licenses`.

## License

All rights reserved. Free to download and use for yourself. Re-uploading, selling, modifying or reusing any of it needs
my permission. See `LICENSE`.
