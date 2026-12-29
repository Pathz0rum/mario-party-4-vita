# Mario Party 4 for PS Vita & PS TV

**The GameCube party, running natively on your PS Vita and PS TV: widescreen at `960×544`, PlayStation button prompts, and room for up to four players.**

This isn't an emulator and it isn't streaming. Mario Party 4's own game code, from the decompilation, is rebuilt for the Vita's processor and graphics chip, and it plays from your own disc image.

**[Download the latest version](../../releases/latest)** · [Install guide](INSTALL.md) · [Controls](CONTROLS.md) · [Settings](SETTINGS.md) · [Multiplayer](MULTIPLAYER.md) · [What's new](CHANGELOG.md)

You'll need your own copy of the game: *Mario Party 4*, GameCube, USA (`GMPE01`).

## What's In It

- **Widescreen.** Boards and minigames are drawn in 16:9 at the Vita's own `960×544`. The original 4:3 is one switch away.
- **Your disc, as it is.** ISO, GCM, RVZ, WIA, GCZ, CISO, NKit or an extracted folder. Copy it over: no PC conversion, no renaming.
- **Made for the Vita.** Button pictures match the PlayStation layout you choose, a tap starts the game, and the LiveArea wears your own disc's title picture.
- **Your controls.** Standard, Nintendo-style or fully custom buttons, D-pad and stick tuning. Or just tap: characters, boards, items and menu lines answer to your finger.
- **Play together.** Share one console, with empty seats filled by the computer. **Playing between consoles is a beta:** over the same Wi-Fi, Vita to Vita, or in online rooms while the community server is running. See [Multiplayer](MULTIPLAYER.md).
- **Settings inside the game,** in the Options room and on both pause screens, with **Unlock Everything**.

## What To Expect

| | |
|---|---|
| **Boards, menus and minigames** | 60 pictures a second in our tests, on a PS Vita with both speed plugins. A change of scene can cost a short moment |
| **Picture** | `960×544` in 16:9 with smooth edges |
| **First visits** | The first time you see a new effect it may look plainer, or cause a short hitch, while the Vita prepares it. It's then saved for next time |
| **Saves** | Normal GameCube save files that you can back up, or bring over from Dolphin |

A few things are still being worked on: see [Known Issues](KNOWN-ISSUES.md).

## Install

You need a Vita or PS TV with custom firmware and VitaShell (**Enable Unsafe Homebrew** on), your own disc image, and `libshacccg.suprx` in `ur0:data/`.

1. Download **[Mario-Party-4-Vita.vpk](../../releases/latest/download/Mario-Party-4-Vita.vpk)**, copy it to your Vita and install it with VitaShell.
2. Copy your disc image to `ux0:data/mp4/`. The file name doesn't matter.
3. Start Mario Party 4 from the LiveArea.

The [install guide](INSTALL.md) has the details. PSVshellPlus and CapUnlocker are recommended and not included.

## Playing

- **Cross** confirms; **Circle** cancels.
- Move with the **left stick** or the **D-pad**.
- **Select** is the GameCube's Z button: the map on a board, practice and instruction screens in minigames.
- **Start** pauses.
- To change the picture, controls or sound, open the **Options room** and choose the station that was the rumble machine, or pick **Vita Settings** on a pause screen.

## Download Contents

| File | What it is |
|---|---|
| `Mario-Party-4-Vita.vpk` | The game app. Install it with VitaShell. |
| `Mario-Party-4-Vita-install.zip` | The VPK plus these guides, checksums ([how to check](docs/CHECK-DOWNLOAD.md)) and the full source. |

## For Developers

[Building for Vita](docs/BUILDING.md) · [Technical notes](docs/TECHNICAL.md) · [Source record](docs/SOURCE.md) · [Privacy](PRIVACY.md)

## Credits

Built with AI agents (Claude), directed by a human, and published as **CBOC-Vita**. It stands on the [mariopartyrd](https://github.com/mariopartyrd/marioparty4) decompilation, Party Board and other open projects: see [CREDITS.md](CREDITS.md) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

This is an unofficial fan project, not affiliated with Nintendo, Hudson Soft or Sony. No game files are included; you supply your own.
