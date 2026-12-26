# Dynasty Warriors 5 Empires, part of the Ultimate Definitive Edition

Changes to [DW5E-Recomp](https://github.com/TheSlackbringer/dw5-empires-recomp) (alpha 13, build 3149a1c4): a menu in the look of
Dynasty Warriors 5 (F10, or both sticks clicked), a banner at the start that tells how to open it, and the way back to Dynasty Warriors 5.
Nothing here comes from the game's disc.

- `src` is new; it goes to `dw5e-data\app\src`.
- `port` holds the files of the port that are changed, whole. `originals.txt` has the checksums of the ones they replace.
- `install.ps1 -Port <DW5E-Recomp> [-Game <Dynasty Warriors 5>]` checks the version, keeps the originals in `dw5e-data\dw5_original`, builds
  with the port's own compiler, and writes `dw5empires.ini` into the folder of Dynasty Warriors 5, which then has an EMPIRES row in its main
  menu. Lines starting with `FAILED:` or `DONE:` end it. `-Undo` puts the port back as it was.
- `tests\menu_view.cpp` draws the menu into pictures without a window.
- `tests\trip_run.py` plays Dynasty Warriors 5 from a test copy on a hidden desktop, goes to Empires (the real one or a stand-in) and back, and checks that it lives.

- `tests\hidden_run.py` plays the built program on a desktop nobody sees, without sound, from a list of buttons, and takes pictures. For that
  the program reads the file named by the environment variable `DW5_TEST_INPUT`, plays it and deletes it; without the variable nothing is read.
  `key:9011` gives the steps after it to a second controller, `key:9010` to the first again. With `DW5_TEST_PERF=<file>` set as well, every picture
  becomes a line of that file (milliseconds, draw calls and so on).

Dynasty Warriors 5 starts `dw5e.exe` with the environment variable `DW5_RETURN_TO` set to its process id. "Restart Empires now" on the page of the settings
ends the program with the number 0x44573552: Dynasty Warriors 5 then starts it again at once. Without that variable the program starts itself.

GNU General Public License, version 3 (`LICENSE.md`), like the port. The two files under `port\rexglue-sdk` are from ReXGlue and Xenia
(BSD 3-clause, see the notices in them).

## Settings

The menu has three pages: "Picture", "Distance and effects" and "Controls, camera and sound". `dw5_settings.cpp` lists their rows and the switches they set, the port's own and ours. What the player chooses is kept in `dw5_settings.toml` in the
folder given as `config_root` (`dw5e-data` when Dynasty Warriors 5 starts it); the command line wins over it. The same file leaves out the logos of the companies.

## Sound

`sdl_audio_driver.cpp`: when no sound device can be opened (none connected, or another program holds it alone), the other devices are tried, and with none of them the game goes on without sound until it is
started again. The port as published ends about a second after the start then, because the game reads through a null pointer.

## Graphics

`dw5_graphics.cpp` changes the game's own drawing with hooks (`REX_HOOK_RAW`); the port's code generator does not have to run again. All of it applies at once.

- `dw5_draw_distance` (1 to 3): objects, soldiers, officers, ground and the haze that hides their end. The game's lists are too short for that, so they are made
  longer when the game makes them. If one cannot be, or a number is not the expected one, the distance stays as it was and `runtime.log` says so.
- `dw5_object_detail` (1 to 4): how far the detailed models of objects reach. `dw5_scenery` (1 to 2): hills, walls and trees of the background.
- `dw5_bloom`, `dw5_bloom_intensity` (0 to 3), `dw5_bloom_threshold` (0.25 to 8).
- `dw5_hd` (0 off, 1 full, 2 half): the pictures of the HD pack. The row is in the menu only when a pack is there.
- `dw5_musou_glow`: the glow around officers whose Musou gauge is full.
- The game always draws its battles with 4x MSAA, the most the console has. More comes from `resolution_scale` above the display's resolution (supersampling,
  up to 6 in the menu, needs a restart) or FXAA on top.

## Camera

`dw5_camera.cpp`, all of it at once. Left and right on the right stick is the work of the port, the rest is ours. Our place of the camera is put in after the
game's step and taken out before the next one, so the game only ever sees its own.

- `dw5_camera_tilt` (0 to 4), `dw5_camera_tilt_invert`: up and down with the right stick, from 15 degrees below to 55 above the officer's head. The officer stays in view.
- `dw5_camera_distance` (0.5 to 3), `dw5_camera_height` (degrees, -15 to 40), `dw5_camera_fov` (0.5 to 2). Walls still bring the camera closer.
- `dw5_camera_hold` (seconds): how long after the right stick the game does not swing the camera behind the officer.

## Displays that are not 16:9

`dw5_wide.cpp`, switch `dw5_screen`: 0 battles fill the display, 1 always 16:9, 2 everything stretched. The game goes on drawing 1280 x 720; in a battle the port
stretches that over the window, the camera shows more at the sides (on 16:10 above and below), and every piece of the 2D layer is made narrower and put at its
edge or in the middle (`SideOf`). Menus and the pages of the pause stay 16:9 between bars.

For tests: `DW5_RUN_ARGS="window_width=2560 window_height=1080"` for `hidden_run.py`. With `DW5_TEST_DUMP=<file>` set, creating `<file>.ask` writes the pieces of
the next picture's 2D layer to `<file>`.

## Buttons and words

With a PlayStation controller the game shows PlayStation buttons, also in the picture on its page of the controls; with an Xbox controller those of the disc.
The sheets are known by a checksum (`dw5_textures.cpp`) and painted over in memory: no picture of the game is in this folder, and none is changed on disk.
For tests: `dw5_buttons=1` on the command line without a controller; `key:9000` and `key:9001` in `hidden_run.py` change it while the game runs;
`DW5_TEXTURE_DUMP=<folder>` writes every texture the game loads to a file. Files under `port` that start with `dw5_` are new, the others replace those in `originals.txt`.
