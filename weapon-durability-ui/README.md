# Quick Weapon Durability (name + durability caption)

A Tears of the Kingdom mod that shows an item's durability in its on-screen caption, after the item's name:

```
Royal Guard's Claymore (120)
```

- **Game:** The Legend of Zelda: Tears of the Kingdom, **version 1.2.1 only**
- **Platform:** Switch emulators that load `exefs` mods
- **File:** `subsdk6`, a Switch NSO built on the exlaunch framework

## Credits

Original mod: [quick durability UI](https://gamebanana.com/mods/731973) by **YUNWULIAN** on GameBanana. This build is a modified version of that mod.

## What it does

When the game draws the caption for an item, the mod checks the item type. For weapons, bows and shields it reads the item's durability, turns it into text, and shows it in parentheses after the name. Other item types keep the game's own caption.

If the original name can't be read safely, the caption shows the number alone.

## Install

Place `subsdk6` in the mod's `exefs` folder:

```
<emulator mods folder>/0100F2C0115B6000/<mod name>/exefs/subsdk6
```

`0100F2C0115B6000` is the TotK title ID. Enable the mod in your emulator's mod list.

## Technical notes

| Item | Value |
| --- | --- |
| Patched game call site | main + `0x1acd474` |
| Game caption function | main + `0xb519b0` |
| Game durability getter | main + `0x882864` |
| Item types handled | 0, 1, 3 |
| Name limit | 112 characters |

## Known limits

- TotK 1.2.1 only. Other versions need new addresses.
- Names over 112 characters show the number alone.
- The mod assumes the game's name text is UTF-16 with a pointer and length. A bad pointer could crash the game.
