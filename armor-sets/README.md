# Armor Sets for TotK 1.2.1 and 1.4.3

## Temporary repository

This is a temporary repository. Its only purpose is to update the Armor Sets mod to work with Tears of the Kingdom version 1.2.1.

All credit for the mod goes to its author, [TakeyaSaito](https://www.nexusmods.com/legendofzeldatearsofthekingdom/users/2686257). The original mod is on [Nexus Mods](https://www.nexusmods.com/legendofzeldatearsofthekingdom/mods/206). Please download and endorse it there.

## About this build

One build for both game versions. At start-up the mod looks at the instruction held at each of its 17 patch sites and picks the address table (`V143` or `V121` in `source/program/main.cpp`) that matches. If neither matches, it installs nothing and writes why to the log.

## Controls

With a weapon, shield or bow strip open, the R button (right bumper / R1) switches to the sets and back. The right stick is left to the game and to other mods. X and Y are still taken while the sets show.

## Build (Windows)

1. Install devkitPro (<https://devkitpro.org/wiki/Getting_Started>). In its MSYS2 shell run:
   ```
   pacman -S switch-dev python
   ```
2. Put this folder where no folder name has a space, for example `C:\dev\ArmorSets`.
3. Open "MSYS2 MSYS" from the devkitPro folder in the Start menu, then:
   ```
   cd /c/dev/ArmorSets
   export DEVKITPRO=/opt/devkitpro
   ./exlaunch.sh build
   ```
4. The result is `deploy/subsdk9`.

## Install in Ryubing

Copy only `deploy/subsdk9` to:

```
<Ryubing data folder>/mods/contents/0100f2c0115b6000/ArmorSets/exefs/subsdk9
```

Do not copy `main.npdm` and do not use `deploy-ryu`.

## Adding another game version

Fill in one more `Addrs` table (see `V121`) and add it to `kVersions`. Each address needs the matching `main` binary to find.

## Diagnostic build

This build writes `debug.txt`. `ARMOR_DEBUG` is 1 near the top of `source/program/main.cpp`; set it to 0 for a normal build. The file records which hooks run, the pad style the game reads, the R button's state, and whether the game's weapon, shield or bow strip counts as open.

It is in the sdcard folder of the game's profile: `...\sdcard\config\totk-armor-sets\debug.txt` (search for `debug.txt` if unsure).

## About exlaunch

This mod is built on exlaunch, a framework for injecting C/C++ code into Nintendo Switch applications, applets and sysmodules.

> **Note:** exlaunch is a work in progress. If you have issues with the framework, reach out to `shad0w0.` on Discord.

### Credit

- Atmosphère: a great reference and guide.
- oss-rtld: included for (pending) interop with rtld in applications (license [here](https://github.com/shadowninja108/exlaunch/blob/main/source/lib/reloc/rtld/LICENSE.txt)).