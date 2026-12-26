#pragma once
#include <atomic>
#include <vector>

// Settings that modules declare themselves. Each one is read from dw5overhaul.ini when it is
// registered, shown by the in-game menu, and written back when it is changed there.
// (config.h holds the older settings, read once at start.)
namespace dw5::settings {

enum class Type { kToggle, kInt, kFloat, kChoice };
enum class Page { kDisplay, kImage, kControls, kGameplay, kCount };

struct Setting {
  Page page;
  const char* section;  // [section] key=value
  const char* key;
  const char* label;    // in the menu, short
  const char* help;     // in the menu, one or two sentences
  Type type;
  float def, min, max, step;
  const char* choices = nullptr;             // kChoice: "Off\0 2x\0 4x\0" (value = index)
  bool restart = false;                      // takes effect at the next start
  void (*changed)(const Setting&) = nullptr;  // after a change from the menu (game thread)
  std::atomic<float> value{0};
  const char* words = nullptr;   // kChoice kept in the ini as words, in the order of choices: "auto\0xbox\0"
  const char* format = nullptr;  // numbers in the menu, printf style ("%.0f nits"); null = by the step

  bool On() const { return value.load(std::memory_order_relaxed) != 0; }
  int Int() const { return static_cast<int>(value.load(std::memory_order_relaxed)); }
  float Float() const { return value.load(std::memory_order_relaxed); }
};

// s must live as long as the DLL (a namespace-scope object). Reads its value from the ini;
// a missing key gives the default and is not written.
void Register(Setting& s);
// Clamps, stores, calls changed. The ini is written by the next Save.
void Set(Setting& s, float value);
// Writes the settings changed since the last Save; comments and other keys stay.
void Save();
const std::vector<Setting*>& All();
// Item i of a "one\0two\0" list; null past its end.
const char* Nth(const char* list, int i);

}  // namespace dw5::settings
