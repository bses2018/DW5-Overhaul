#pragma once

// The launcher leaves the game's own files alone and puts the English ones into dw5ude\linkdata. This leads the game to
// those of them that are there. Call it before the game opens its data files.
namespace dw5::data_files {
void Redirect();
}
