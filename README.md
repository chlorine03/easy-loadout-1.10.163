# Easy Loadout - Wasteland Edition

Save what you're wearing in Fallout 4 and swap whole outfits with one press.

- An **Outfits** page inside the [DearModdingUI](https://github.com/Dear-Modding-FO4/DearModdingUI) menu, usable with a controller.
- **Next outfit** and **Open Easy Loadout** shortcuts. Assign a key or a controller combo under DearModdingUI's Settings, Client hotkeys.
- Clothes and armour only. Weapons, grenades and the Pip-Boy are left alone.
- Pieces you no longer carry are skipped and named, and the rest of the outfit still goes on.
- Outfits are stored with your save, so each character has their own.

Swapping is off while you're in power armour. Companions aren't supported yet.

## Status

Unofficial personal port of version 1.0.0 to Fallout 4 1.10.163. Tested in game on 1.10.163 (GOG) with F4SE 0.6.23.
The original release was tested on Fallout 4 1.11.240 with an Xbox controller.

## Requirements

- Fallout 4 1.10.163 with F4SE 0.6.23, or Fallout 4 1.11.240 with F4SE 0.7.9
- Address Library for F4SE Plugins, with the database for your game version (`version-1-10-163-0.bin` for 1.10.163)
- DearModdingUI 0.2.5 or newer

## Building

The code and the save data keep the working name `Wardrobe`.

Needs Windows, MSVC with C++23, and [xmake](https://xmake.io) 3 or newer.

```bat
git clone --recurse-submodules https://github.com/chlorine03/easy-loadout-1.10.163 
xmake f -m releasedbg -y
xmake build EasyLoadout
xmake test
```

GitHub Actions does the same on every push and uploads the mod folder as the `EasyLoadout` artifact.

## Licence

GPL-3.0-or-later with the Modding Exception in [EXCEPTIONS](EXCEPTIONS), the same terms as
[CommonLibF4](https://github.com/Dear-Modding-FO4/commonlibf4), which this plugin links against.
Third-party notices are in [THIRD_PARTY](THIRD_PARTY).
