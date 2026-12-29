# Known Issues

This is the first release, and a few things are still being worked on. If you hit something that isn't here, please [open an issue](../../issues). Tell us what you were doing, whether you play on a Vita or a PS TV, and whether you use PSVshellPlus and CapUnlocker. Adding `ux0:data/mp4/log.txt` helps a lot; look through it for anything personal first, and never attach game files.

## Performance

- **Short dips can happen.** Our tests ran at 60 pictures a second, but they can't cover every moment of a long party. Changes of scene are the most likely place.
- **First visits can hitch.** A new effect may look plainer, or cause a short pause, the first time you see it. After that it's saved on your memory card.
- **The plugins help.** Without PSVshellPlus and CapUnlocker, most of the scenes we tested still ran at 60, but busy minigames can drop to 30 for a few seconds.

## Picture And Words

- **Instruction videos and pictures from the disc** may still show GameCube controllers. Button pictures in menus, messages and minigames are redrawn.
- **The round icon** on the home screen shows your disc's title picture only after you've started the game once and then restarted your Vita. The LiveArea changes as soon as you close the game.
- **Some screens keep their 4:3 layout** in the middle of the widescreen picture.
- **English, USA disc only.**

## Multiplayer

- **Playing between consoles is a beta.** Same Wi-Fi, Nearby and Online have been tested mostly on a PC, not between many real consoles; **Nearby** hasn't been tried between two real Vitas yet. A party may fail to start, drop someone or end early. Playing on one console isn't affected.
- **Short waits:** over Wi-Fi the game may stand still for up to a second now and then, until the other console is heard again.
- **Less tested on one console too:** PS TV, extra controllers and vibration. Reports are very welcome.
- **Everyone needs the same version** of the port, and the same USA disc.
- **Online depends on a small community server.** It has a limit for each day and can be switched off for repairs.
- **Lost Wi-Fi:** a short break is waited out. After a longer one the computer takes your place; online you can come back into the party.
- **French:** the game text is Nintendo's French, from your own EUR disc (see [Install](INSTALL.md)). The menu labels are in English. Only the GMPP01 (European) disc has French.
- **Not tested on a Vita yet:** the language setting and French overlay were checked by host tests and VPK packaging checks only. The LiveArea hand-off call (`sceLiveAreaReplaceAllSync`) is not verified on hardware: if it fails, the game only logs it.
- **No rumble cues in parties:** the five minigames that shake the controller show "!!" marks instead.

## Install

- **Not supported:** Wii discs, WBFS, WIA saved with "purge" compression, CISO made for PSP or PS2.

## If Something Goes Wrong

- **Won't start:** hold **L + R** while it launches (Safe Start).
- **Froze:** close the game with the **PS** button. If it shows nothing new for four minutes, it asks by itself whether to keep waiting, exit or send a report.
- **A setting made things worse:** hold **Select + Start** while it launches, then choose **Reset to Defaults**.
