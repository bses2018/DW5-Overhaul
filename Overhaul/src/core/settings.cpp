#include "core/settings.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/config.h"
#include "core/log.h"

namespace dw5::settings {
namespace {

struct Entry {
  Setting* setting;
  bool dirty;
};
std::vector<Entry> g_entries;
std::vector<Setting*> g_all;

float Clean(const Setting& s, float v) {
  if (!std::isfinite(v)) return s.def;
  if (s.type != Type::kFloat) v = std::round(v);
  return std::clamp(v, s.min, s.max);
}

}  // namespace

void Register(Setting& s) {
  if (std::find(g_all.begin(), g_all.end(), &s) != g_all.end()) return;
  char text[64] = {};
  GetPrivateProfileStringA(s.section, s.key, "", text, sizeof(text), config::IniPath().c_str());
  char* end = text;
  const float v = std::strtof(text, &end);
  s.value = end == text ? s.def : Clean(s, v);
  if (s.words) {
    s.value = s.def;  // a word that is not in the list, or an older version's number
    for (int i = 0; const char* w = Nth(s.words, i); ++i)
      if (_stricmp(w, text) == 0) s.value = Clean(s, static_cast<float>(i));
  }
  if (s.value != s.def) LOG("settings: [%s] %s=%g", s.section, s.key, s.Float());
  g_all.push_back(&s);
  g_entries.push_back({&s, false});
}

void Set(Setting& s, float value) {
  const float v = Clean(s, value);
  if (v == s.value) return;
  s.value = v;
  for (Entry& e : g_entries) e.dirty |= e.setting == &s;
  LOG("settings: [%s] %s is now %g", s.section, s.key, s.Float());
  if (s.changed) s.changed(s);
}

void Save() {
  for (Entry& e : g_entries) {
    if (!e.dirty) continue;
    char text[64];
    const char* word = e.setting->words ? Nth(e.setting->words, e.setting->Int()) : nullptr;
    if (word) std::snprintf(text, sizeof(text), "%s", word);
    else std::snprintf(text, sizeof(text), "%g", e.setting->Float());
    if (WritePrivateProfileStringA(e.setting->section, e.setting->key, text, config::IniPath().c_str())) e.dirty = false;
    else LOG("settings: could not save %s (%lu)", e.setting->key, GetLastError());
  }
}

const std::vector<Setting*>& All() { return g_all; }

const char* Nth(const char* list, int i) {
  if (!list || i < 0) return nullptr;
  for (; *list; list += std::strlen(list) + 1)
    if (i-- == 0) return list;
  return nullptr;
}

}  // namespace dw5::settings
