#pragma once
#include <string>
#include <vector>

// The settings of dw5overhaul.ini, with the names and groups of the menu in the game (settings_table.inc, made by gen_settings.py).
// Read and written as core/settings.cpp of the DLL does: a key is only written when it is changed, everything else in the file stays.
namespace settings {

enum class Page { kDisplay, kImage, kControls, kGameplay, kCount };
enum class Type { kToggle, kInt, kFloat, kChoice };
enum class Source { kFixed, kResolution, kFonts };  // where the choices come from

struct Setting {
  Page page;
  const char *section, *key, *label, *help;
  Type type;
  float def, min, max, step;
  const char *choices, *words, *format;
  bool restart;
  Source source;
  const char* needs;  // key of the same section that has to be on for this one to be listed
};
struct Group {
  Page page;
  const char *name, *help;
  bool open;
  std::vector<int> items;
};

class File {
 public:
  void Open(const std::wstring& ini);  // the file does not have to be there yet
  void Refresh();                      // again, when somebody else has written it
  int Count() const;
  static const std::vector<Group>& Groups();
  static const Setting& At(int i);
  float Value(int i) const { return values_[i]; }
  bool Set(int i, float v);  // writes it; false when that failed
  bool Listed(int i) const;
  static const char* Locked(int i);  // why it cannot be switched on yet, or null
  float Max(int i) const { return max_[i]; }
  std::string Shown(int i, float v) const;
  const std::vector<std::string>& Choices(int i) const { return choices_[i]; }
  const std::wstring& Path() const { return ini_; }

 private:
  void ReadAll();
  std::wstring ini_;
  long long stamp_ = 0;
  std::vector<float> values_, max_;
  std::vector<std::vector<std::string>> choices_, words_;
};

}  // namespace settings
