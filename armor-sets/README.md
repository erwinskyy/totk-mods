# Armor Sets for TotK 1.2.1 and 1.4.3

## Temporary repository

This is a temporary repository. Its only purpose is to update the Armor Sets mod to work with Tears of the Kingdom version 1.2.1, ensure compatibility with other mods, and fix potential bugs.

All credit for the mod goes to its author, [TakeyaSaito](https://www.nexusmods.com/legendofzeldatearsofthekingdom/users/2686257). The original mod is on [Nexus Mods](https://www.nexusmods.com/legendofzeldatearsofthekingdom/mods/206). Please download and endorse it there.

## About this build

One build for both game versions. At start-up the mod looks at the instruction held at each of its 17 patch sites and picks the address table (`V143` or `V121` in `source/program/main.cpp`) that matches. If neither matches, it installs nothing and writes why to the log.

### Works with Quick Weapon Durability and Material Columns

 
Recomp v0.5.1 and earlier did not run Armor Sets' patches when another plugin mod patched the same game function: with Material Columns enabled, the shortcut strip did not open. [v0.5.2-rc2](https://github.com/valentderah/totk-pc-recomp/releases/tag/v0.5.2-rc2), a pre-release, fixes this ([#1643](https://github.com/valentderah/totk-pc-recomp/issues/1643) in its release notes). The changes below also keep Armor Sets out of the other mods' way, so it works on v0.5.1 too. They have been tested on both v0.5.1 and rc2.
 
- **Quick Weapon Durability.** The caption hook sits on the instruction just before the name call, not on the call itself, so Quick Weapon Durability keeps its durability text on weapon, shield and bow strips.
- **Material Columns.** Material Columns hooks the strip's tile-binding function, which used to hold two Armor Sets hooks that then never ran, so R did nothing. Armor Sets no longer patches inside that function. It reads the strip screen from the strip's per-frame update, hooks the shield tile function at its entry, and sets the strip to the shield layout while the sets show.
- **Capped captions (a separate bug).** When you had fewer weapons, shields or bows than sets, the tiles beyond your real items kept the previous tile's caption, so set 3 read "Armor Set 2". The game skips its name call for those tiles, so a new hook at the end of the caption code now sets the name itself.
 
All three fixes are in the `V121` and `V143` tables. They were tested on 1.2.1 and 1.4.3 (Ryubing, and the Recomp v0.5.1 and rc2). The 1.4.3 side uses the same method with addresses taken from the 1.4.3 `main`.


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

## Install in the TotK Recomp

1. Build the mod (see above). Put `deploy/subsdk9` in a folder laid out as `Armor Sets/exefs/subsdk9`.
2. Copy the `Armor Sets` folder into the `mods` folder of the Recomp's data folder.
3. Start the game through the Recomp. The game will rebuild the first time you install the mod.


## Adding another game version

Fill in one more `Addrs` table (see `V121`) and add it to `kVersions`. Each address needs the matching `main` binary to find.

## Diagnostic build

`ARMOR_DEBUG` is 0 near the top of `source/program/main.cpp`; set it to 1 for a diagnostic build. With this enabled, the diagnotic build writes `debug.txt`. The file records which hooks run, the pad style the game reads, the R button's state, and whether the game's weapon, shield or bow strip counts as open.

It is in the sdcard folder of the game's profile: `...\sdcard\config\totk-armor-sets\debug.txt` (search for `debug.txt` if unsure).

## About exlaunch

This mod is built on exlaunch, a framework for injecting C/C++ code into Nintendo Switch applications, applets and sysmodules.

> **Note:** exlaunch is a work in progress. If you have issues with the framework, reach out to `shad0w0.` on Discord.

### Credit

- Atmosphère: a great reference and guide.
- oss-rtld: included for (pending) interop with rtld in applications (license [here](https://github.com/shadowninja108/exlaunch/blob/main/source/lib/reloc/rtld/LICENSE.txt)).