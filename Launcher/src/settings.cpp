#include "settings.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "tool.h"

namespace settings {
namespace {
#include "settings_table.inc"
constexpr int kCountAll = static_cast<int>(sizeof(kSettings) / sizeof(kSettings[0]));

std::vector<std::string> Split(const char* list) {
  std::vector<std::string> v;
  for (; list && *list; list += std::strlen(list) + 1) v.emplace_back(list);
  return v;
}

struct Size {
  int w = 0, h = 0;
  bool operator==(const Size&) const = default;
  auto operator<=>(const Size&) const = default;
};

// As ListSizes in game/display.cpp: the usual sizes this screen can show, the desktop's own first.
void Resolutions(const std::string& now, std::vector<std::string>* names, std::vector<std::string>* words) {
  static constexpr Size kUsual[] = {{640, 480}, {800, 600}, {1024, 768}, {1280, 960}, {1280, 720}, {1280, 800}, {1440, 1080}, {1600, 900}, {1600, 1200},
                                    {1680, 1050}, {1920, 1080}, {1920, 1200}, {1920, 1440}, {2560, 1080}, {2560, 1440}, {2560, 1600}, {2880, 1620},
                                    {3200, 1800}, {3440, 1440}, {3840, 1080}, {3840, 1600}, {3840, 2160}, {5120, 1440}, {5120, 2160}, {5120, 2880}};
  DEVMODEW m{};
  m.dmSize = sizeof(m);
  EnumDisplaySettingsW(nullptr, ENUM_REGISTRY_SETTINGS, &m);
  const Size desktop{static_cast<int>(m.dmPelsWidth), static_cast<int>(m.dmPelsHeight)};
  std::vector<Size> modes, list;
  for (DWORD i = 0; EnumDisplaySettingsW(nullptr, i, &m); ++i)
    if (m.dmBitsPerPel == 32) modes.push_back({static_cast<int>(m.dmPelsWidth), static_cast<int>(m.dmPelsHeight)});
  for (const Size& s : kUsual)
    if (s.w <= desktop.w && s.h <= desktop.h && !(s == desktop) && std::find(modes.begin(), modes.end(), s) != modes.end()) list.push_back(s);
  Size extra;
  if (std::sscanf(now.c_str(), "%dx%d", &extra.w, &extra.h) == 2 && extra.w >= 640 && extra.h >= 448 && extra.w <= desktop.w && extra.h <= desktop.h &&
      !(extra == desktop))
    list.push_back(extra);
  std::sort(list.begin(), list.end());
  list.erase(std::unique(list.begin(), list.end()), list.end());
  names->push_back("Native (" + std::to_string(desktop.w) + " x " + std::to_string(desktop.h) + ")");
  words->push_back("native");
  for (const Size& s : list) {
    names->push_back(std::to_string(s.w) + " x " + std::to_string(s.h));
    words->push_back(std::to_string(s.w) + "x" + std::to_string(s.h));
  }
}

bool Installed(const std::string& face) {
  LOGFONTW lf{};
  lf.lfCharSet = DEFAULT_CHARSET;
  wcsncpy_s(lf.lfFaceName, Wide(face).c_str(), _TRUNCATE);
  bool found = false;
  const HDC dc = GetDC(nullptr);
  EnumFontFamiliesExW(dc, &lf, [](const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM p) {
    *reinterpret_cast<bool*>(p) = true;
    return 0;
  }, reinterpret_cast<LPARAM>(&found), 0);
  ReleaseDC(nullptr, dc);
  return found;
}

// As ListFonts in menu/options.cpp.
std::vector<std::string> Fonts(const std::string& now) {
  static const char* const kFaces[] = {"Segoe UI Semibold", "Segoe UI", "Arial", "Calibri", "Candara", "Corbel", "Tahoma", "Verdana", "Trebuchet MS",
                                       "Georgia", "Palatino Linotype", "Times New Roman"};
  std::vector<std::string> v;
  bool have = false;
  for (const char* f : kFaces) {
    const bool is = _stricmp(f, now.c_str()) == 0;
    if (!is && !v.empty() && !Installed(f)) continue;
    v.emplace_back(f);
    have |= is;
  }
  if (!have && !now.empty()) v.push_back(now);
  return v;
}

long long Stamp(const std::wstring& path) {
  WIN32_FILE_ATTRIBUTE_DATA d{};
  if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &d)) return 0;
  return static_cast<long long>(d.ftLastWriteTime.dwHighDateTime) << 32 | d.ftLastWriteTime.dwLowDateTime;
}

float Clean(const Setting& s, float v, float max) {
  if (!std::isfinite(v)) return s.def;
  if (s.type != Type::kFloat) v = std::round(v);
  return std::clamp(v, s.min, max);
}
}  // namespace

int File::Count() const { return kCountAll; }
const Setting& File::At(int i) { return kSettings[i]; }
const std::vector<Group>& File::Groups() {
  static const std::vector<Group> all(std::begin(kGroups), std::end(kGroups));
  return all;
}

void File::Open(const std::wstring& ini) {
  ini_ = ini;
  stamp_ = Stamp(ini);
  ReadAll();
}

void File::Refresh() {
  if (Stamp(ini_) != stamp_) Open(ini_);
}

void File::ReadAll() {
  values_.assign(kCountAll, 0);
  max_.assign(kCountAll, 0);
  choices_.assign(kCountAll, {});
  words_.assign(kCountAll, {});
  for (int i = 0; i < kCountAll; ++i) {
    const Setting& s = kSettings[i];
    wchar_t buf[128] = {};
    GetPrivateProfileStringW(Wide(s.section).c_str(), Wide(s.key).c_str(), L"", buf, 128, ini_.c_str());
    const std::string text = Utf8(buf);
    if (s.source == Source::kResolution) Resolutions(text, &choices_[i], &words_[i]);
    else if (s.source == Source::kFonts) choices_[i] = words_[i] = Fonts(text);
    else choices_[i] = Split(s.choices), words_[i] = Split(s.words);
    max_[i] = s.type == Type::kChoice ? static_cast<float>(choices_[i].size() - 1) : s.max;
    char* end = nullptr;
    const float v = std::strtof(text.c_str(), &end);
    values_[i] = end == text.c_str() ? s.def : Clean(s, v, max_[i]);
    if (!words_[i].empty()) {
      values_[i] = s.def;
      for (size_t k = 0; k < words_[i].size(); ++k)
        if (_stricmp(words_[i][k].c_str(), text.c_str()) == 0) values_[i] = static_cast<float>(k);
    }
  }
}

bool File::Set(int i, float v) {
  const Setting& s = kSettings[i];
  v = Clean(s, v, max_[i]);
  if (v == values_[i]) return true;
  char text[64];
  if (!words_[i].empty()) std::snprintf(text, sizeof(text), "%s", words_[i][static_cast<size_t>(v)].c_str());
  else std::snprintf(text, sizeof(text), "%g", v);
  // The file stays in the ANSI form the DLL reads: these functions only write Unicode into files that are Unicode already.
  if (!WritePrivateProfileStringW(Wide(s.section).c_str(), Wide(s.key).c_str(), Wide(text).c_str(), ini_.c_str())) return false;
  values_[i] = v;
  stamp_ = Stamp(ini_);
  return true;
}

const char* File::Locked(int i) {
  if (kDiscord || std::strcmp(kSettings[i].key, "rich_presence") != 0) return nullptr;
  return "Not available yet: this edition still has to be registered with Discord.";
}
bool File::Listed(int i) const {
  const Setting& s = kSettings[i];
  if (!s.needs) return true;
  for (int k = 0; k < kCountAll; ++k)
    if (std::strcmp(kSettings[k].section, s.section) == 0 && std::strcmp(kSettings[k].key, s.needs) == 0) return values_[k] != 0;
  return true;
}

std::string File::Shown(int i, float v) const {
  const Setting& s = kSettings[i];
  if (s.type == Type::kToggle) return v != 0 ? "On" : "Off";
  if (s.type == Type::kChoice) {
    const size_t k = static_cast<size_t>(v);
    return k < choices_[i].size() ? choices_[i][k] : "?";
  }
  const char* f = s.format ? s.format : s.type == Type::kInt || (s.step >= 1 && s.step == std::floor(s.step)) ? "%.0f" : s.step >= 0.1f ? "%.1f" : "%.2f";
  char text[64];
  std::snprintf(text, sizeof(text), f, v);
  return text;
}

}  // namespace settings
