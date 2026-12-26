// The settings of the menu inside Empires: names, choices, which of the port's own switches they set, and the file that keeps them.
//
// Copyright (c) 2026 the makers of Dynasty Warriors 5 Ultimate Definitive Edition.
// Part of a set of changes to DW5E-Recomp, and like it under the GNU General Public License, version 3.
#pragma once

#include <filesystem>
#include <vector>

#include "dw5_menu_view.h"

namespace dw5settings {

// Reads what the player has chosen before. Before the graphics start; what the command line says wins.
void Load(const std::filesystem::path& folder);
// The rows as they are now, in the order of the menu.
std::vector<dw5menu::Row> Rows();
void Choose(int row, int choice);  // applies it and writes the file

int ButtonIcons();  // 0 by the controller, 1 PlayStation, 2 Xbox

}  // namespace dw5settings
