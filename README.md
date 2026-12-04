# X DiVE Mod Loader (Android)

Loads PC mods for **MEGA MAN X DiVE Offline** on Android. Copy PC mods (Tangerine / BepInEx format, for example
from Nexus Mods) to your device, tick the ones you want, press **START**, and the game opens with them loaded.
The mods are converted for Android on the device itself, so there is nothing to do on a PC.

> Alpha software. Back up your saves before playing with mods, and don't use cloud upload with a modded save.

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
- **Steam save import**: copy the PC save files (32-character names, plus `steam_autocloud.vdf` if you have it) into
  `saves/`, tick the slots in Settings > Steam saves and press START. Each slot replaces the same slot on the device;
  the device's saves are backed up first. X DiVE has to have run once with the loader so it knows the game's save names.
- **Code mods (.dll)**: their data loads, but their C# code does not run on Android. Code needs a hand-written port;
  the Zinogre Iris character from MHR Collab Restored is ported. Other collab characters (MHR, DMC, Street Fighter)
  load but don't play properly yet.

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
bash build_natives.sh 0.0.9alpha          # libxdtool / libxdmod / libxdboot into android/app/src/main/jniLibs
cd android
echo "sdk.dir=/path/to/Android/Sdk" > local.properties
gradle assembleRelease -PxdVersion=0.0.9alpha -PxdCode=9
```

`build_natives.sh` expects the NDK under `$LOCALAPPDATA/Android/Sdk/ndk/27.0.12077973` (Windows); change `N=` in the
script for other systems.

## Credits and licence

MIT licence for the loader's own code (see `LICENSE`). Bundled libraries keep their licences, and the Iris port is
credited to DarkHunter's MHR Collab Restored: see `THIRD_PARTY_NOTICES.md`.

MEGA MAN X DiVE Offline is © CAPCOM. Not affiliated with or endorsed by CAPCOM. No game files are included.
