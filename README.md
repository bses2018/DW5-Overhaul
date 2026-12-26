# Dynasty Warriors 5 Ultimate Definitive Edition Overhaul

An unofficial, free fan project for the PC version of **Dynasty Warriors 5 Special** (Shin Sangokumusou 4 Special, Taiwan release) based off the deprecated, abandonware version of the game. It turns your own copy into an English, modern version of the game.

**Status: first beta.** [Download it on the Releases page](../../releases).

**This contains no game.** You need your own PC game and your own two US PlayStation 2 discs; the launcher makes the English game from them on your PC. Please do not ask for game files.

![The launcher](docs/launcher.png)

## What it does

- English text, pictures and voices from the US discs
- Destiny Mode and Edit Mode from Xtreme Legends
- Modern controllers with the right button pictures, and a camera on the right stick
- Up to 4K, wide screens (16:9, 16:10, 21:9, 32:9), HDR, anti-aliasing, longer draw distance, better shadows, higher frame rates. Settings in the game: F10, or press both sticks
- A more accurate script if you play with the Japanese voices
- High-resolution pictures, made on your PC by your graphics card
- Saves from the US PlayStation 2 discs can be brought over
- Mods
- Dynasty Warriors 5: Empires from the main menu (optional, early)

## What you need

| | |
|---|---|
| Windows | 10 or 11, 64-bit |
| Game | Dynasty Warriors 5 Special for PC, complete and unchanged |
| Disc images (.iso) of your own discs | Dynasty Warriors 5 (SLUS-21153) and Dynasty Warriors 5: Xtreme Legends (SLUS-21299), both US |
| Space | About 5 GB. The HD pack takes about 21 GB, 26 GB with Empires |
| HD pack only | A graphics card with Vulkan and at least 2 GB of memory |
| Empires only | Your disc image of Empires for Xbox 360 (European version) and [DW5E-Recomp alpha 13](https://github.com/TheSlackbringer/dw5-empires-recomp) |

## Install

1. Download the zip from [Releases](../../releases) and unpack it to a short path, for example `C:\Games\DW5UDE`.
2. Start `DW5Launcher.exe`. It is not signed, so Windows may warn you.
3. Page **Install**: choose the folder of the PC game and the two disc images, then press **Install**.
4. Page **Play**: install SafeDiscShim if it is missing there, then press **PLAY**.

It installs into the folder of the PC game: the file `dinput8.dll` and one folder, `dw5ude`, with everything else. No file of the game is changed, and **Uninstall** takes both out again.

The install takes a few minutes. The HD pack is made on its own page and takes hours: see the `README.txt` in the download.

## SafeDiscShim and antivirus warnings

Windows 10 and 11 block the driver that the game's copy protection asks for. [SafeDiscShim](https://github.com/RibShark/SafeDiscShim) by RibShark (GPL 3.0) answers in its place. It is in the download, unchanged, and the launcher installs it only after you agree. It does not remove the protection: the game may still ask for its original disc.

An antivirus program may warn about SafeDiscShim, or about `dinput8.dll`, which changes the game in memory. If yours does, please open an issue with the name it gives.

## Known problems

Nobody has played every mode from start to end with it yet: keep copies of your saves. The full list is in the `README.txt` of the download. When you report a problem, say which mode and page you were on, your graphics card, and add `dw5ude\dw5overhaul.log` from the game folder. Look through the log first: it can contain folder names of your PC.

## The source

| Folder | What it is |
|---|---|
| `Overhaul` | `dinput8.dll`: English text, controllers, graphics, the lost modes, the F10 menu |
| `Launcher` | The launcher, and the tools that build the English game and the HD pictures from the player's own discs (`tools`, `pipeline`) |
| `Empires` | Changes to DW5E-Recomp, a patch set of its own |

How to build is in the README of each folder. A finished release also needs parts that are not in here, such as the packaged Python and the upscaler.

## Licence and credit

Our own parts are under the [MIT licence](LICENSE): use them, change them, fork them, but keep the credit. The changes in `Empires` are under the [GNU GPL 3.0](Empires/LICENSE.md). Parts by other people keep their own licences: [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt).

Not made, approved or supported by KOEI TECMO. "Dynasty Warriors" and all its characters belong to KOEI TECMO GAMES.
