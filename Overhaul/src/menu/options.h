#pragma once
#include <string>
#include <vector>

#include "core/settings.h"

// The settings of config.h, and the menu's own, as entries of the in-game menu.
namespace dw5::options {

void Register();

enum class Position { kCentre, kLeft, kRight };
Position MenuPosition();
bool StartBanner();  // tell at the start of the game how to open the menu
bool PauseBattle();  // hold the battle while the menu is open

// The settings of a page, in drop-downs. Every registered setting is in one of them.
struct Group {
  int id;  // -1: a section nobody has given a group
  std::string name;
  const char* help;
  bool open;  // to begin with
  const char* none;  // the summary when nothing in it is switched on
  struct Item {
    settings::Setting* setting;
    const char* sum;  // its part of the summary, "%s" for its value; null: none. "!" in front: at 0 / off as well
  };
  std::vector<Item> items;
};
const std::vector<Group>& Groups(settings::Page page);
bool Open(const Group& g);
void SetOpen(const Group& g, bool open);  // kept in the ini by the next settings::Save
bool Listed(const settings::Setting& s);  // false: one without use while another is off

}  // namespace dw5::options
