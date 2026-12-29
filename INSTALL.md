# Install Guide

## What You Need

- **A PS Vita or PS TV with custom firmware** (HENkaku or Ensō) and **VitaShell**.
- **Enable Unsafe Homebrew** turned on, in Settings > HENkaku Settings.
- **Your own copy of Mario Party 4**, GameCube, USA (`GMPE01`), as a disc image or an extracted folder.
- **`libshacccg.suprx`** in `ur0:data/`. This is Sony's shader compiler, taken from your own console; many homebrew-ready Vitas already have it.
- **Free space:** about 1.5 GB for a plain ISO, about 0.5 GB for an RVZ.

## Steps

1. Connect with VitaShell (**Select** starts USB or FTP).
2. Copy the VPK to the Vita. Don't unzip it.
3. Make the folder `ux0:data/mp4/` and copy your disc image into it. **The file name doesn't matter.**
4. In VitaShell, press **Cross** on the VPK to install it, and confirm the extended permissions.
5. Start **Mario Party 4** from the LiveArea.
6. The first time you play, the game makes a LiveArea from your own disc's title picture. You see it when you close the game. The round icon follows after you restart the Vita.

At start the game checks the disc image, the shader compiler, the save folder and the speed plugins, and tells you if something is missing. If PSVshellPlus is installed, it writes a speed profile for this game and restarts once.

## Disc Formats

| Format | Ending | Good to know |
|---|---|---|
| ISO or GCM | `.iso`, `.gcm` | Plain image. The best choice for loading speed |
| RVZ | `.rvz` | Dolphin's smaller format |
| WIA | `.wia` | Not when saved with "purge" compression |
| CISO | `.ciso` | GameCube CISO only |
| GCZ | `.gcz` | Dolphin's older format. Slower |
| NKit | `.nkit.iso` | Works as it is |
| Extracted folder | `sys` and `files` | Put both in `ux0:data/mp4/game/` |

For a slow format the game offers to make a plain ISO on the Vita (about 1.5 GB free needed). You can stop and carry on later, and it asks before deleting anything. The offer is also in Settings > About.

## Where The Game Looks

1. `ux0:data/mp4/`, including the folders inside it
2. `ux0:data/`
3. `ux0:download/`
4. `uma0:data/mp4/` and `imc0:data/mp4/`

Saves and settings always stay in `ux0:data/mp4/`.

## Optional: More Speed

Two community plugins give the game more speed. They aren't included, and the game starts without them.

- **PSVshellPlus** for faster clock speeds. If it is installed, the game sets up its own 500 MHz profile at the first start. To go back, choose 444 MHz under Clock Speed in Settings.
- **CapUnlocker** for the Vita's fourth processor core.

If one is missing the game tells you at start: **Cross** exits so you can install it, **Circle** plays anyway and it won't ask again. The check can be turned back on in Settings > Speed.

## Your Save File

- **Where:** `ux0:data/mp4/save/slotA/`, one `.gci` file for each of the game's three boxes (`MARIPA4BOX0` to `MARIPA4BOX2`).
- **Backing up:** close the game and copy the folder. Deleting the game's bubble doesn't delete it.
- **From Dolphin or a memory card (USA):** put the `.gci` under the same name in that folder, and delete the matching `.gci.bak`.
- **Protection:** the previous save is kept as `.gci.bak`. If the newest one is damaged, the game tells you before it goes back to that copy.

## Updating And Removing

Install a new VPK over the old one; disc image, saves and settings stay. To remove the game, delete the bubble, then `ux0:data/mp4/` (**your saves and online account are in there**), and `ur0:data/PSVshell/profiles/MP4V00001` if you used PSVshellPlus.

## Français (texte officiel)

Le texte français est la traduction officielle de Nintendo, lue depuis **votre** disque européen (GMPP01). Rien de traduit n'est fourni avec le VPK.

1. Extrayez votre disque européen GMPP01 (Dolphin : « Extract Entire Disc »).
2. Lancez `port/vita/tools/release/make_fr_overlay.py <dossier_disque_eur> <dossier_jeu>` : il copie `files/mess/board_f.dat` et `mini_f.dat` et vérifie leur SHA-256.
3. Dans les Réglages du Vita, choisissez **Français**.

Sans ces fichiers, le jeu reste en anglais. Les libellés du menu restent en anglais.

## If It Doesn't Start

| The game says | What to do |
|---|---|
| Disc image not found | Put it in `ux0:data/mp4/` |
| This is not Mario Party 4 (USA) | You need the version with game ID `GMPE01` |
| The disc image is incomplete or damaged | Copy it again and let the transfer finish |
| A graphics file is missing | Put `libshacccg.suprx` in `ur0:data/` |
| PSVshellPlus or CapUnlocker is missing | See above, or press **Circle** to play anyway |
| The save data cannot be read | The memory card does not answer. Check that it sits well, then choose Try again. Nothing was changed |
| Save data problem | Free some space and check the card isn't locked |

**Nothing happens, or it closes?** Hold **L + R** while the game launches for a **Safe Start**, which turns speed-ups and extras off for one start. See also [Known Issues](KNOWN-ISSUES.md).
