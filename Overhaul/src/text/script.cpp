#include "text/script.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "core/config.h"
#include "core/hooks.h"
#include "core/log.h"
#include "core/settings.h"
#include "text/strings.h"

namespace dw5::script {
namespace {

settings::Setting g_choice{settings::Page::kGameplay, "text", "japanese_script", "Script for the Japanese voices",
                           "The text shown while the game plays the Japanese voices: a translation of what they say, or the script "
                           "of the US release. The English voices always have the US script. Applies from the next line on.",
                           settings::Type::kChoice, 1, 0, 1, 1, "US release\0" "Translation\0"};

// Speech in a battle is in English in memory already, so a line is known by its voice number and
// the US text (a few numbers have two texts); everything else by the Chinese.
struct Line {
  uint32_t voice, crc, text;
};
struct Other {
  uint32_t crc, text;
};
struct Header {
  char magic[4];
  uint32_t version, lines, others, pool;
};

std::vector<char> g_file;
const Line* g_lines = nullptr;
const Other* g_others = nullptr;
size_t g_line_count = 0, g_other_count = 0, g_pool_size = 0;
const char* g_pool = nullptr;

bool Load() {
  const std::wstring path = config::DataDir() + L"dw5script.dat";
  HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return false;
  LARGE_INTEGER size = {};
  DWORD got = 0;
  bool ok = GetFileSizeEx(f, &size) && size.QuadPart > static_cast<LONGLONG>(sizeof(Header)) && size.QuadPart < (16 << 20);
  if (ok) {
    g_file.resize(static_cast<size_t>(size.QuadPart));
    ok = ReadFile(f, g_file.data(), static_cast<DWORD>(g_file.size()), &got, nullptr) && got == g_file.size();
  }
  CloseHandle(f);
  if (!ok) return false;
  const auto* h = reinterpret_cast<const Header*>(g_file.data());
  const uint64_t need = sizeof(Header) + uint64_t{h->lines} * sizeof(Line) + uint64_t{h->others} * sizeof(Other) + h->pool;
  if (memcmp(h->magic, "DW5S", 4) || h->version != 1 || need != g_file.size() || !h->pool || g_file.back()) {
    LOG("script: dw5script.dat is damaged or from another version");
    return false;
  }
  g_lines = reinterpret_cast<const Line*>(g_file.data() + sizeof(Header));
  g_line_count = h->lines;
  g_others = reinterpret_cast<const Other*>(g_lines + g_line_count);
  g_other_count = h->others;
  g_pool = reinterpret_cast<const char*>(g_others + g_other_count);
  g_pool_size = h->pool;
  LOG("script: %zu battle lines and %zu others for the Japanese voices", g_line_count, g_other_count);
  return true;
}

const char* Spoken(uint32_t voice, const char* us, size_t n) {
  const uint32_t crc = strings::Crc32(us, n);
  const Line* end = g_lines + g_line_count;
  const Line* l = std::lower_bound(g_lines, end, voice, [](const Line& a, uint32_t v) { return a.voice < v; });
  for (; l != end && l->voice == voice; ++l)
    if (l->crc == crc && l->text < g_pool_size) return g_pool + l->text;
  return nullptr;
}

// Reads a message of the battle: takes off the two digits of its type and the number of its voice
// ("@01234"), and turns colours of a side into friend or enemy. The name is filled in afterwards.
int(__cdecl* Read_o)(char*, const char*, int, int, int) = nullptr;
// The callers have 100 bytes, the finished line has 100 more, and the officer's name comes on top.
constexpr size_t kRoom = 88;

int __cdecl Hook_Read(char* dst, const char* src, int again, int one, int other) {
  if (!dst || !src || !*src || strlen(src) > 900) return Read_o(dst, src, again, one, other);
  std::string line = src;
  const size_t name = line.find("\x1bR: ");
  const size_t at = line.rfind('@');
  if (name != std::string::npos && at != std::string::npos && at > name + 4 && Active()) {
    const size_t from = name + 4;
    if (const char* text = Spoken(static_cast<uint32_t>(atoi(line.c_str() + at + 1)), line.c_str() + from, at - from))
      line = line.substr(0, from) + text + line.substr(at);
  }
  char big[1024];
  const int result = Read_o(big, line.c_str(), again, one, other);
  std::string out = big;
  if (out.size() >= kRoom) {
    const size_t end = out.find("\x1bR: ");
    const size_t from = end == std::string::npos ? 0 : end + 4;
    if (out.find('%', from) == std::string::npos) {
      out = out.substr(0, from) + strings::Keep(out.substr(from));
    } else {
      out.resize(kRoom - 1);  // none in the game's files
      LOG("script: a line with a name inside is too long: '%.90s'", big);
    }
  }
  memcpy(dst, out.c_str(), out.size() + 1);
  return result;
}

int(__cdecl* VoiceLanguage)() = reinterpret_cast<int(__cdecl*)()>(0x4E7B80);  // 0 Japanese, 1 English
bool g_language = false;

}  // namespace

bool Active() { return g_line_count && g_language && g_choice.On() && VoiceLanguage() == 0; }

const char* Phrase(uint32_t crc) {
  if (!Active()) return nullptr;
  const Other* end = g_others + g_other_count;
  const Other* o = std::lower_bound(g_others, end, crc, [](const Other& a, uint32_t c) { return a.crc < c; });
  return o != end && o->crc == crc && o->text < g_pool_size ? g_pool + o->text : nullptr;
}

bool Ours(const char* s) { return s >= g_pool && s < g_pool + g_pool_size; }

void Install() {
  const uint8_t read[] = {0x8B, 0x4C, 0x24, 0x08, 0x83, 0xEC, 0x08, 0x85, 0xC9, 0x75, 0x0A, 0x8B, 0x44, 0x24, 0x0C, 0x88, 0x08};
  const uint8_t language[] = {0x0F, 0xB6, 0x80, 0xBA, 0x00, 0x00, 0x00, 0xC3};  // after the call that finds the options
  g_language = hooks::Matches(0x4E7B85, language, sizeof(language));
  if (g_language && Load()) settings::Register(g_choice);
  if (!hooks::Matches(0x598C60, read, sizeof(read))) {
    LOG("script: the battle messages are not where they were expected, left alone");
    return;
  }
  hooks::Detour(reinterpret_cast<void*>(0x598C60), reinterpret_cast<void*>(&Hook_Read), reinterpret_cast<void**>(&Read_o), "battle message");
}

}  // namespace dw5::script
