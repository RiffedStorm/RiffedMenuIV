# RiffedMenu IV

An in-game trainer menu for **GTA IV: The Complete Edition** (Steam). It loads as an `.asi` plugin.

Press **F4** in game to open it.

## Features

- **Player:** god mode, never wanted, freeze the wanted level, infinite armour, unlimited sprint, seatbelt, stay on bikes, ignored by police, health and armour regeneration, money, noclip, invisible, fall over (ragdoll), can't drown, drunk mode, armed bodyguards who follow you
- **Vehicle:** spawn any vehicle and star your favourites, indestructible vehicle, auto repair, auto flip, repair, clean or keep clean, flip, boost (also from a key), all four paint colours, get into the nearest vehicle, open the doors, burst or fix the tyres, lock the doors, headlights always on or off and brighter
- **Weapons:** every weapon of the episode you're playing, quick packs, infinite ammo, refill, remove all, keep your weapons when busted, rapid fire, damage multiplier, perfect accuracy, exploding bullets
- **Combat:** silent aimbot (your shots hit the enemy nearest the crosshair, also in drive-bys) with an aim area circle, and ESP: boxes, health bars and distances for enemies, police, partners and everyone else, through walls
- **Missions:** pass or fail the current mission, replay any story mission (and keep your story progress if you like), teleport to the objective, kill the mission's enemies, invincible partners
- **Outfit:** change each piece of clothing, hats and glasses, play as story characters, police, gangs and more (your own clothes come back when you switch back)
- **Teleport:** to your map marker, to saved places, or to coordinates
- **World:** time, weather, game speed, slow motion while aiming, traffic and pedestrian amount, clear the area of cars, people or police, open all islands early, hide the HUD and radar for screenshots
- **Settings:** English or Polish, rebindable keys, named configs, update notifications, accent colours, frosted-glass background
- **Search:** find any option from the search box at the top of the menu

Works in GTA IV, The Lost and Damned and The Ballad of Gay Tony.

## Screenshots

![Player page](screenshots/player.webp)

![Vehicle page](screenshots/vehicle.webp)

![Weapons page](screenshots/weapons.webp)

![World page](screenshots/world.webp)

## Install

You need three things in the game folder (the one with `GTAIV.exe`):

1. **[FusionFix](https://github.com/ThirteenAG/GTAIV.EFLC.FusionFix/releases) with Vulkan turned on.** It's required, and it also brings the ASI loader. Install FusionFix first, start the game, turn on Vulkan in FusionFix's graphics settings and restart, **before** you add RiffedMenu IV. Without Vulkan (on the game's normal DirectX 9), the game crashes on startup with RiffedMenu IV installed.
2. **ScriptHook for the Complete Edition**, which comes in two downloads:
   - `ScriptHook.dll` from [GTA IV .Net ScriptHook](https://hazardx.com/files/gta4_net_scripthook-83). You only need `ScriptHook.dll` from it.
   - `aCompleteEditionHook.asi` from the [Compatibility Patch for GTA IV Complete Edition](https://www.lcpdfr.com/downloads/gta4mods/g17media/26726-compatibility-patch-for-gta-iv-complete-edition/).

   The [Mod Dependencies guide](https://gillian-guide.github.io/mod-dependencies/) explains this in more detail.
3. **RiffedMenu IV:** download `RiffedMenuIV.asi` from [Releases](../../releases/latest) and put it in the same folder.

Then start the game, load a save and press **F4**.

## Controls

| Key | Action |
|---|---|
| F4 | Open or close the menu |
| F5 | Noclip on or off |
| G | Vehicle boost: tap for one, hold for a steady boost (turn on "Boost key" in the Vehicle tab first) |
| W A S D | Noclip: move where the camera looks |
| Space / Ctrl | Noclip: up / down |
| Shift | Noclip: faster |

You can change these keys in Settings.

## Good to know

- **Single-player only.**
- **Saving:** anything you change can end up in your save if you save the game. "Open all islands" stays open, like when the story unlocks them.
- **Missions:** "Fail mission" works in every mission. "Pass mission" works in most story missions; some end at once, others skip to their last part. Replays with "Keep story progress" put the story back as it was afterwards.
- **Playing as another character:** cutscenes only work with the main character. The menu switches you back when a mission starts. You can turn that off in the Outfit tab.

## Something not working?

RiffedMenu IV writes `RiffedMenuIV.log` in the game folder. Send that file to whoever is helping you. Your settings are in the `RiffedMenuIV` folder, which it creates by itself.

- **The menu opens, but nothing changes in the game:** ScriptHook isn't installed. In the menu, Settings > Diagnostics shows "ScriptHook: not available".
- **The menu doesn't open:** check that the ASI loader is installed and that `RiffedMenuIV.asi` is next to `GTAIV.exe`.
- **The game crashes or closes at startup (black window):** turn on Vulkan in FusionFix. Take `RiffedMenuIV.asi` out of the game folder, start the game, turn on Vulkan in FusionFix's graphics settings, quit, then put `RiffedMenuIV.asi` back.

Tested on the Steam Complete Edition (1.2.0.59) with FusionFix on Vulkan.

## Building from source

You need a MinGW cross compiler (`i686-w64-mingw32`), CMake and Ninja.

```bash
git clone https://github.com/RiffedStorm/RiffedMenuIV.git
cd RiffedMenuIV
cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-i686.cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build --target RiffedMenuIV-release    # -> build/release/RiffedMenuIV.asi
```

`build.sh` builds and copies the files into the game folder (it expects the repo inside the game folder). While the game runs, it swaps in the new menu without a restart.

## How it works (short version)

Game features go through the game's own script functions (natives), called with Aru's C++ ScriptHook. The menu is drawn with [Dear ImGui](https://github.com/ocornut/imgui), and the Direct3D hooks use [MinHook](https://github.com/TsudaKageyu/minhook).

| File | What's in it |
|---|---|
| `src/game.cpp` | Everything that changes the game |
| `src/menu.cpp` | The menu |
| `src/config.cpp` | Saved settings |
| `src/i18n.cpp` | Polish text |
| `src/hooks.cpp` | Drawing, input, Direct3D hooks |
| `src/loader.cpp` | Loads the menu part (and reloads it on the fly in dev builds) |
| `tools/` | Scripts used to study the game's own mission scripts |

Text is drawn with the [Inter](https://fonts.google.com/specimen/Inter) and [Barlow Condensed](https://fonts.google.com/specimen/Barlow+Condensed) fonts (SIL Open Font License 1.1), built into the `.asi`. Their licences are in `assets/fonts`.

## Licence

MIT, see [LICENSE](LICENSE). Dear ImGui and MinHook keep their own licences (in `external/`).
