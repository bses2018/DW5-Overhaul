# Launcher

`DW5Launcher.exe` (C++, Dear ImGui) shows the pages; the work is done by the Python tools in `tools` and `pipeline`.

## Build

```
cmake --preset x64-release
cmake --build --preset x64-release
```

Result: `build\Release\DW5Launcher.exe`. CMake downloads Dear ImGui; `-DFETCHCONTENT_SOURCE_DIR_IMGUI=<folder>` uses a copy you have.

To run it from here it needs Python 3.12 with NumPy, SciPy, Pillow and soundfile in a folder `python` beside `tools`. The download on the Releases page has everything in place.

## Folders

- `src`: the launcher
- `tools`: install, mods, saves, HD pack, Steam. Each writes its progress as JSON lines
- `pipeline`: builds the English files and the HD pictures from the player's own game and discs. The tools set the environment: `DW5_GAME`, `DW5_XL_ISO`, `DW5_US_ISO`, `DW5_OUT`, `DW5_HD`
- `native`: C sources of the DLLs in `pipeline`: `lzp2.c` (`lzp2.dll`), `texcook.c` (`texcook.dll`, `texcook_sse.dll`), `ipu.c` with `tables.h` (`modes\c\ipu.dll`), `dxt1.c`
- `release`: the texts of a release and the script that puts one together. It expects the finished parts on the maker's PC

## Tests

No window, no game: `python tests\parallel.py`, and `build\Release\launcher_test.exe EMPTY_FOLDER`.
