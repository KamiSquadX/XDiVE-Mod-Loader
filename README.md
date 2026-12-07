# X DiVE Mod Loader (Android)

Loads PC mods for **MEGA MAN X DiVE Offline** on Android. Copy PC mods (Tangerine / BepInEx format, for example
from Nexus Mods) to your device, tick the ones you want, press **START**, and the game opens with them loaded.
The mods are converted for Android on the device itself, so there is nothing to do on a PC.

> Beta software. Back up your saves before playing with mods.

## Requirements

- MEGA MAN X DiVE Offline **1.0.2 from the Play Store**, started once so it has downloaded its data.
- Root for the START step, one of:
  - a root app (Magisk, KernelSU, ...), or
  - the **AYN Thor / Odin** built-in *Settings > Thor settings > Run script as Root* (no root app needed).
- Android 9 or newer, ARM64 (x86_64 emulators such as LDPlayer also work).

## Install and use

1. Download the APK from [Releases](../../releases) and install it.
2. Open **X DiVE Mod Loader**, tap **Allow file access** and switch on *Allow access to manage all files*.
3. Pick where the loader keeps its files. An `XDiVEModLoader` folder is made there with:
   - `mods/`: PC mod folders, as they come (`BepInEx/mods/...` layouts work)
   - `config/`: `.cfg` files for code mods
   - `saves/`: Steam (PC) save files to import; replaced Android saves are backed up in `saves/backup`
   - `logs/`: `last-start.log` and `script.txt`, useful when something goes wrong
4. Copy mods into `mods/`, tap **Rescan**, open **Mods** and tick the ones you want.
5. Press **START**.
   - With a root app, the loader does everything and opens the game.
   - On the AYN Thor, it writes `XDiVEModLoader/start.sh`. Run it from *Settings > Thor settings > Run script as Root*.
     The loader comes back by itself to show progress, then the game opens.
6. Press START again whenever you change your mods. Switching a mod off and pressing START removes it again.

The first START converts new mods (a minute or more); later starts reuse the converted copies.

## What works

- Mod tables and text, new and replacement asset bundles (models, textures, effects), sounds, and icons/sprites
  (`AssetRemap`), including new skins in extra skin slots.
- PC shaders are swapped for the game's Android ones, and PC texture formats are converted.
- **Unlock frame rate**: the game's FPS setting gets a third choice at the screen's highest refresh rate, like the PC
  version (120 on the AYN Thor, 144 or 165 on screens that support them). On by default, in the loader's Settings.
- **Steam save import**: copy the PC save files (32-character names) into `saves/` and open Settings > Steam saves.
  The loader works out which slot each save had on Steam and sets it to that slot; pick a different slot for any of
  them if you like, then press START. The device's saves are backed up first. X DiVE has to have run once with the
  loader so it knows the game's save names.
- **Collab characters**: the Monster Hunter, Devil May Cry and Street Fighter collab restorations are ported and
  fully playable, with their skills, effects, sounds and collab shop unlocks. See [Ported Mods](#ported-mods).
- **Collab shop**: collab characters, cards and card packs that a mod lists in the online game's shop (which X DiVE
  Offline doesn't have) are moved to the collab shop, where they unlock with the collab token as on Steam.
- **APK Mods**: mods already converted for Android (for example shared by other players) go in `apkmods/`. They are
  listed under "APK Mods" and installed as they are, without converting.
- **Bundled Mods** (ready, nothing bundled yet): an app build can ship collabs inside the APK (`app/bundle_mods.sh`).
  They are unpacked to `cache/bundled/` and listed under "Bundled Mods", on by default: one row per collab, and the
  triangle opens it to switch single mods.
- **Mods list**: alphabetical within each section; the list options button (three lines) has "Group by subfolder"
  (on by default) for mods kept in sub-folders.
- **Saves and switched-off mods**: if your saves own or use characters or weapons from a mod that is switched off,
  X DiVE stops on its loading screen. START checks this first: it names those mods and offers to turn them back on.
  With **Save protection** on (Settings), START keeps such mods on by itself.
- **Code mods (.dll)**: their data loads, but their C# code does not run on Android. Code needs a hand-written port
  (see below); the three collab restorations are ported.

## Ported Mods

Most mods are only data: tables, text, models, effects, textures and sounds. The loader converts those for Android
by itself, so any such mod just works.

Some mods also contain **C# code**: a `.dll` plugin that BepInEx runs on PC. The collab restorations use one to bring
back each character's skills: how Ryu throws a Hadoken, how Zero Vergil's Judgment Cut End finds its target, and so on.
**That code cannot run on Android.** The PC version of X DiVE runs on Mono, which loads `.dll` files while the game
runs. The Android version is built with IL2CPP: all of the game's code is compiled ahead of time into native ARM code,
and there is no .NET runtime that could load a plugin. Without its code, a collab character still shows up, but its
skills do nothing or play the wrong animation.

So these mods had to be **ported manually**: each character's C# code was rewritten in C++ (`core/port.inc` plus one
file per collab) and runs inside the game through the loader's library, calling the same game methods the PC plugin
calls. Each port was then played through on Android and fixed until it behaved like the PC version. This is done
per mod, so only the mods below are ported. Copy them into `mods/` as they come for PC; the loader recognises them and
switches their port on.

### 1. Monster Hunter Collab Restored (DarkHunter)

[MonHunCollabRestored](https://github.com/DarkHunterX/MonHunCollabRestored) with its `MHR_` character mods (Nexus
Mods #290). All seven characters: **Hunter R, Hunter V, Rathalos Armor X, Crimson Valstrax Zero, Zinogre Iris,
Shagaru Armor X and Gore iCO**, with their skills, effects, sounds and lock-on aiming.

![Monster Hunter collab characters](docs/images/monster-hunter-collab.png)

### 2. Devil May Cry Collab Restored (DarkHunter)

`DmcCollabRestored` (Nexus Mods #271). **X Dante**: Stinger and its follow-up shots, Rainstorm, the Devil Trigger
aura, gun and sword switching. **Zero Vergil**: Hell on Earth, Judgment Cut End and Devil Trigger.

![Devil May Cry collab](docs/images/devil-may-cry-collab.jpg)

### 3. Street Fighter V Collab Restored (RXD: Derivative Work Team)

`SFVCollabRestored` with `SFighter_Ryu`, `SFighter_ChunLi`, `SFighter_Akuma` and `SFighter_Cards`. **Ryu**: Shinku
Hadoken and Denjin Hadoken (aimed up, mid or down) and Denjin Renki. **Chun-Li**: Spinning Bird Kick and Hoyokusen.
**Akuma**: Gou Shoryuken and Shun Goku Satsu.

![Street Fighter collab characters](docs/images/street-fighter-collab.png)

The collab mod files are not included: download them from their authors.

## How it works

- `app/xdtool`: the worker. Converts Tangerine mods (UnityFS bundles, type trees, shaders, textures, tables), installs
  them into the game's data, starts the game and loads the mod library into it. Runs as root.
- `core/xdmod.cpp`: the mod library that runs inside the game. Adds mod tables, bundles, text and sounds through the
  game's own managers, on the main thread, and keeps them in place when the game reloads its data.
- `app/launcher`: the loader app (SDL3 + Dear ImGui).
- `app/android`: the Android project that packages it all.

The game's APK is never modified or re-signed.

## Building

Needs the Android SDK, NDK 27.0.12077973, Gradle 8.11 and a JDK 17+ (Android Studio's works).

```sh
cd app
bash build_natives.sh 0.1.7beta         # libxdtool / libxdmod / libxdboot into android/app/src/main/jniLibs
MODS=/path/to/BepInEx/mods bash bundle_mods.sh   # optional, only with the mod authors' permission: bundles collabs
cd android
echo "sdk.dir=/path/to/Android/Sdk" > local.properties
gradle assembleRelease -PxdVersion=0.1.7beta -PxdCode=175
```

The collab mod files are not in this repository; `bundle_mods.sh` needs a folder that has them. Without it, the
app builds without Bundled Mods.

`build_natives.sh` expects the NDK under `$LOCALAPPDATA/Android/Sdk/ndk/27.0.12077973` (Windows); change `N=` in the
script for other systems.

## Credits and licence

MIT licence for the loader's own code (see `LICENSE`). Bundled libraries keep their licences, and the collab ports
are credited to the authors of the original restorations: see `THIRD_PARTY_NOTICES.md`.

MEGA MAN X DiVE Offline is © CAPCOM. Not affiliated with or endorsed by CAPCOM. No game files are included.
