# DW5 Special overhaul DLL

`dinput8.dll` for the PC version of Dynasty Warriors 5 Special (Shin Sangokumusou 4 Special). It goes next to the game's exe. The exe itself is not changed.

**What it does now**

- Controller support through SDL3 (Xbox, PlayStation, Switch Pro and most others), with hot-plug, rumble and two players. A DualSense works in the game; hot-plug and rumble are not checked there yet.
- Menus confirm with A/Cross and go back with B/Circle, as on the English console versions (`cross_confirm`). The d-pad works as the left stick (`dpad_as_stick`); the game itself never reads a d-pad.
- The key hints at the bottom of the menus are in English and show the buttons of the controller in use: PlayStation, Xbox or Nintendo, or keyboard keys (`prompts`).
- Draws English text, which the game itself leaves blank, and replaces the strings stored in the exe (menus, names, endings). Both need the English data built by `Launcher\pipeline`: `dw5english.dat` next to the DLL, and the rebuilt `linkdata`.
- Fits English into places made for Chinese: smaller letters in text boxes, narrower ones in short labels, right-aligned and centred text placed by its real width, and wider label pictures in Challenge Mode and on the battle preparation screen.
- In the camp, the "Model" row follows the outfit chosen with L2/R2 (the game only changed the figure), and the hint bar shows those buttons.
- A menu for these settings in the game: L3+R3 (click both sticks) or F10. LB/RB or PgUp/PgDn switch the page, X or Del puts a setting back to its default, and the bottom of the menu explains the selected setting. The game gets no input while it is open. It can sit at either side or in the middle (`[menu] position`), and it can hold the battle while it is open (`[menu] pause`, off by default).
- For the first ten seconds a banner says how to open that menu, in the buttons of the controller in use (`[menu] banner`). A click of both sticks no longer reaches the game, where the right one alone starts Musou Rage; a single click arrives up to 110 ms later (`src/input/stick_clicks.h`).
- Holds the game while its window is not in front (`pause_in_background`), and removes the grey background seen when the window is moved.

**Lost modes** (`src/modes`): Destiny Mode and Edit Mode (create an officer) from Xtreme Legends. Their code is in the exe; the DLL adds their rows to the main menu when their files are in `linkdata\LINKDAT2`, which `Launcher\pipeline\modes\mode_files.py` makes from the player's own Xtreme Legends disc.

**Engine fixes** (`src/game`, `src/gfx/post_aa.cpp`, all off until switched on): resolution up to 3840x2160, wide view and HUD in proportion, field of view, window without a frame, exact 60 frames a second, MSAA in a window, FXAA/SMAA, larger and steadier shadows, right stick camera, and logging of faults and frame times.

**Why pads don't work without it:** the game starts with keyboard controls and only has ready layouts for a list of 2006 controller names. Windows has since renamed the Xbox 360 pad, so modern pads match none of them. The DLL shows every pad to the game under the old name.

**Settings:** `dw5overhaul.ini`, written next to the DLL on first run; the menu changes the same file and leaves comments and other keys alone. Log: `dw5overhaul.log`. With `enabled=0` the menu opens with F10 only. The game itself never sees F10.

**Adding a setting to the menu:** declare a `settings::Setting` and call `settings::Register` before the device is made (`src/core/settings.h`). It then appears on its page; the menu needs no change. `changed` runs inside the game's Present, so it must not reset the device there.

**How English is drawn:** the game's font code skips ordinary letters, and each text box has a fixed number of character slots. The DLL draws each stretch of English into its own texture and gives it to the game as one wide character (`src/text/english.cpp`). Chinese text still uses the game's own code.

**Where the English strings come from** (`src/text/strings.cpp`): `dw5english.dat` holds two lists. The first replaces pointers in the exe. The second is for lines of the data files (scene dialogue, narration before a battle, Legend Mode's opening texts): the DLL recognises the Chinese line by its CRC-32 when it is drawn. The game's own `sprintf` is watched too, because English is often longer than the buffer it writes to.

**If a label is cut off:** if it is a picture, look for the call to `5C3750` or `5C3A20` that draws it; the arguments are x, y, z, width, height, u, v, and the width and height taken from the picture. `src/text/labels.cpp` changes those. If it is text, see `CellsOf`, `LinesOf` and `AlignOf` in `src/text/english.cpp`.

## Build

```
cmake --preset x86-release
cmake --build --preset x86-release -- -m:2
```

Add `-DFETCHCONTENT_SOURCE_DIR_SDL3=<folder>` to the first command to reuse an existing SDL 3.4.22 checkout. `_MINHOOK` and `_IMGUI` (1.93.1) work the same way.

## Test without the game

`build\x86\Release\pad_test.exe <folder holding dinput8.dll>` plays scripted presses through the DLL and checks what comes out. Add `watch 30` to print a real pad's input for 30 seconds (keep its window in front).

`build\x86\Release\text_test.exe <strings.txt> <limit> <character width> <picture.bmp>` checks the line breaking and reports how many lines each string needs. It also checks that no speech wraps again inside the bubble made for it.

`build\x86\menu_test\Release\menu_test.exe` checks the menu, the held battle and the keyboard filter. It opens no window and does not use the graphics card. With `pictures <folder> 1280x720 3840x2160` it saves a BMP of every page, with made-up settings on all of them (`tests/menu_demo.cpp`); with `shipped` instead of `pictures`, the real settings only.

`build\x86\Release\device_test.exe <empty folder with a copy of dinput8.dll>` makes, resets and presents a Direct3D 9 device through the DLL's hooks (`src/gfx/device.h`), then opens, uses and closes the menu. It shows a small window. Add `hold` for the held battle, or `shots <folder> 1280x720` for pictures, or `all` for a run with every engine fix on (each has to notice that the game is not there); `hold` and `shots` want the DLL of `--target menu_demo` (`build\x86\demo\Release`), and `hold` also a `dw5overhaul.ini` with `[menu]` `pause=1`.

`device_test <folder> banner <folder for pictures> 1280x720 ...` checks the banner and what the game sees of the stick clicks (same DLL as `shots`; `DW5_TEST_HIDDEN=1` keeps its window hidden).

`build\x86\Release\engine_test.exe` checks the arithmetic of the camera, the display and the shadows. No window.

`build\x86\Release\aa_test.exe [folder for pictures]` smooths a drawn edge with FXAA and SMAA and checks the pixels. It uses the graphics card; its window stays hidden.

`build\x86\Release\modes_test.exe <folder with LINKDAT2.IDX>` checks the name screen, the menu rows and the file numbers of the lost modes. No window.

`build\x86\Release\strings_test.exe` checks the string lists and the `sprintf` protection.

In the game folder, a file named `dw5_input.txt` plays scripted presses on pad 1; the commands are listed in `src/input/script_input.cpp`.

The input code is ported from the DW6 Overhaul project (`src/input`).
