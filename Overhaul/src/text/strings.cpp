#include "text/strings.h"

#include <windows.h>

#include <algorithm>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "core/config.h"
#include "core/hooks.h"
#include "core/log.h"
#include "text/capacity.h"
#include "text/script.h"

namespace dw5::strings {

uint32_t Crc32(const void* data, size_t n) {
  const auto* p = static_cast<const uint8_t*>(data);
  uint32_t c = ~0u;
  while (n--) {
    c ^= *p++;
    for (int k = 0; k < 8; ++k) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0);
  }
  return ~c;
}

namespace {

struct Entry {
  uint32_t cell, va, crc, text;
};
// A line from the data files, recognised when it is drawn: scene dialogue and the pages before a
// battle, whose buffers are too small for English. Sorted by crc, then voice.
struct Phrase {
  uint32_t crc, voice, text;  // voice kAny: whatever the number
};
constexpr uint32_t kAny = 0xFFFFFFFF;
struct Header {
  char magic[4];
  uint32_t version, count, pool, phrases, words;
};
struct ListWord {
  uint32_t key, text;  // list << 16 | index; sorted
};

std::vector<char> g_file;
const char* g_pool = nullptr;
size_t g_pool_size = 0;
const Phrase* g_phrases = nullptr;
size_t g_phrase_count = 0;
const ListWord* g_words = nullptr;
size_t g_word_count = 0;
std::unordered_set<std::string> g_known;  // the English strings, to recognise copies of them
bool g_active = false;

bool InPool(const char* s) { return (s >= g_pool && s < g_pool + g_pool_size) || script::Ours(s); }

bool Load() {
  const std::wstring path = config::DataDir() + L"dw5english.dat";
  HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) {
    LOG("strings: no dw5english.dat here; the program's own strings stay Chinese");
    return false;
  }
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
  const uint64_t need = sizeof(Header) + uint64_t{h->count} * sizeof(Entry) + uint64_t{h->phrases} * sizeof(Phrase) +
                        uint64_t{h->words} * sizeof(ListWord) + h->pool;
  if (memcmp(h->magic, "DW5E", 4) || h->version != 3 || need != g_file.size() || !h->pool || g_file.back()) {
    LOG("strings: dw5english.dat is damaged or from another version");
    return false;
  }
  g_phrases = reinterpret_cast<const Phrase*>(g_file.data() + sizeof(Header) + h->count * sizeof(Entry));
  g_phrase_count = h->phrases;
  g_words = reinterpret_cast<const ListWord*>(g_phrases + g_phrase_count);
  g_word_count = h->words;
  g_pool = reinterpret_cast<const char*>(g_words + g_word_count);
  g_pool_size = h->pool;
  return true;
}

// Reads the game's string and checks it is the one the English was made for.
bool SameString(uint32_t va, uint32_t crc) {
  __try {
    const auto* s = reinterpret_cast<const uint8_t*>(va);
    size_t n = 0;
    while (n < 2048 && s[n]) ++n;
    return Crc32(s, n) == crc;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

// The English of a line from the data files, or null. *tail: the voice number ("@0123") it ends in.
const char* FindPhrase(const char* s, const char** tail) {
  if (!g_phrase_count) return nullptr;
  size_t n = strlen(s);
  bool chinese = false;
  for (size_t i = 0; i < n && !chinese; ++i) chinese = static_cast<uint8_t>(s[i]) >= 0x81;
  if (!chinese || n > 1000) return nullptr;
  uint32_t voice = kAny;
  *tail = s + n;
  if (n > 5 && s[n - 5] == '@' && strspn(s + n - 4, "0123456789") == 4) {
    voice = static_cast<uint32_t>(atoi(s + n - 4));
    n -= 5;
    *tail = s + n;
  }
  const uint32_t crc = Crc32(reinterpret_cast<const uint8_t*>(s), n);
  if (const char* said = script::Phrase(crc)) return said;
  const Phrase* end = g_phrases + g_phrase_count;
  const Phrase* p = std::lower_bound(g_phrases, end, crc, [](const Phrase& a, uint32_t c) { return a.crc < c; });
  const Phrase* any = nullptr;
  for (; p != end && p->crc == crc; ++p) {
    if (p->text >= g_pool_size) continue;
    if (p->voice == voice && voice != kAny) return g_pool + p->text;
    if (p->voice == kAny) any = p;
  }
  return any ? g_pool + any->text : nullptr;
}

// ---- lines that do not fit -----------------------------------------------------
constexpr char kMark = 0x1E;
constexpr int kMarkSize = 4;
constexpr char kDigits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
constexpr int kBase = 62;
std::mutex g_mutex;
std::unordered_map<std::string, int> g_ids;
std::vector<const std::string*> g_lines;  // the keys of g_ids, which stay where they are

std::string Mark(const std::string& s) {
  std::lock_guard lock(g_mutex);
  auto [it, fresh] = g_ids.try_emplace(s, static_cast<int>(g_lines.size()));
  if (fresh) {
    if (g_lines.size() >= 50000) {  // never seen; keeps memory bounded
      g_ids.erase(it);
      return {};
    }
    g_lines.push_back(&it->first);
  }
  const int id = it->second;
  return {kMark, kDigits[id / kBase / kBase % kBase], kDigits[id / kBase % kBase], kDigits[id % kBase]};
}

int Digit(char c) {
  const char* p = c ? strchr(kDigits, c) : nullptr;
  return p ? static_cast<int>(p - kDigits) : -1;
}

std::string Expanded(const char* s) {
  std::string out;
  while (*s) {
    if (*s == kMark) {
      const int a = Digit(s[1]), b = a < 0 ? -1 : Digit(s[2]), c = b < 0 ? -1 : Digit(s[3]);
      if (c >= 0) {
        std::lock_guard lock(g_mutex);
        const size_t id = static_cast<size_t>((a * kBase + b) * kBase + c);
        if (id < g_lines.size()) out += *g_lines[id];
        s += kMarkSize;
        continue;
      }
    }
    out += *s++;
  }
  return out;
}

// ---- the game's sprintf ----------------------------------------------------------
// Does this call put any of our English into the text? Walks the arguments as printf does.
bool Involved(const char* fmt, va_list args) {
  if (InPool(fmt)) return true;
  for (const char* p = fmt; *p; ++p) {
    if (static_cast<uint8_t>(*p) >= 0x81 && p[1]) {  // Chinese: the second byte may be anything
      ++p;
      continue;
    }
    if (*p != '%') continue;
    if (*++p == '%') continue;
    while (*p && strchr("-+ #0", *p)) ++p;
    for (int part = 0; part < 2; ++part) {
      if (*p == '*') (void)va_arg(args, int), ++p;
      while (*p >= '0' && *p <= '9') ++p;
      if (part || *p != '.') break;
      ++p;
    }
    bool big = false, wide = false;
    if (!strncmp(p, "I64", 3)) big = true, p += 3;
    while (*p == 'l' || *p == 'h' || *p == 'L') wide |= *p == 'l', ++p;
    if (!*p) return false;
    if (strchr("eEfgG", *p)) {
      (void)va_arg(args, double);
    } else if (*p == 's' && !wide) {
      const char*& s = va_arg(args, const char*);
      const char* tail = "";
      if (const char* english = s ? FindPhrase(s, &tail) : nullptr; english && !*tail) s = english;
      if (s && (InPool(s) || strchr(s, kMark) || g_known.count(s))) return true;
    } else if (big) {
      (void)va_arg(args, int64_t);
    } else {
      (void)va_arg(args, int);
    }
  }
  return false;
}

// Text of a message: two digits of type in front and the number of its voice at the end
// are read by the game and must stay in place.
size_t HeadLength(const std::string& s) {
  return s.size() > 2 && isdigit(static_cast<uint8_t>(s[0])) && isdigit(static_cast<uint8_t>(s[1])) && s[2] == 0x1B ? 2 : 0;
}
size_t TailLength(const std::string& s) {
  const size_t at = s.rfind('@');
  if (at == std::string::npos || at + 1 == s.size() || s.size() - at > 7) return 0;
  for (size_t i = at + 1; i < s.size(); ++i)
    if (!isdigit(static_cast<uint8_t>(s[i]))) return 0;
  return s.size() - at;
}

void* g_sprintf = nullptr;

int __cdecl Format(char* dst, const char* fmt, va_list args, uintptr_t caller) {
  if (!dst || !fmt || !Involved(fmt, args)) return -1;
  char big[2048];
  const int n = _vsnprintf_s(big, sizeof(big), _TRUNCATE, fmt, args);
  std::string s = n < 0 && !big[0] ? std::string() : std::string(big);
  const size_t room = Capacity(reinterpret_cast<uintptr_t>(dst), caller);
  if (s.size() >= room) {
    s = Expanded(s.c_str());
    const size_t head = HeadLength(s), tail = TailLength(s);
    const std::string mark = Mark(s.substr(head, s.size() - head - tail));
    s = s.substr(0, head) + mark + s.substr(s.size() - tail);
    if (s.size() >= room) s.resize(room - 1);
    static std::set<uintptr_t> seen;
    if (config::Get().log_text && seen.insert(caller).second)
      LOG("strings: kept a line of %d characters for %08x (room %zu): '%.90s'", n, static_cast<unsigned>(caller), room, big);
  }
  memcpy(dst, s.c_str(), s.size() + 1);
  return static_cast<int>(s.size());
}

__declspec(naked) void Hook_Sprintf() {
  __asm {
    push dword ptr [esp]     // return address
    lea eax, [esp + 16]      // first variable argument
    push eax
    push dword ptr [esp + 16]  // format
    push dword ptr [esp + 16]  // destination
    call Format
    add esp, 16
    test eax, eax
    js pass
    ret
  pass:
    jmp dword ptr [g_sprintf]
  }
}

}  // namespace

bool Active() { return g_active; }

std::string Keep(const std::string& s) { return Mark(s); }

const char* Word(Words list, int index) {
  if (index < 0 || index > 0xFFFF) return nullptr;
  const uint32_t key = static_cast<uint32_t>(list) << 16 | static_cast<uint32_t>(index);
  const ListWord* end = g_words + g_word_count;
  const ListWord* w = std::lower_bound(g_words, end, key, [](const ListWord& a, uint32_t k) { return a.key < k; });
  return w != end && w->key == key && w->text < g_pool_size ? g_pool + w->text : nullptr;
}

const char* Expand(const char* s) {
  if (!s) return s;
  const char* tail = "";
  const char* english = FindPhrase(s, &tail);
  if (english && !*tail) return english;
  if (!english && !strchr(s, kMark)) return s;
  thread_local std::string held[4];
  thread_local int next = 0;
  std::string& out = held[next = (next + 1) & 3];
  out = english ? std::string(english) + tail : Expanded(s);
  return out.c_str();
}

void Install() {
  if (!Load()) return;
  const uint8_t head[] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x20};
  if (!hooks::Matches(0x637429, head, sizeof(head))) {
    LOG("strings: this is not the game version dw5english.dat is for; left alone");
    return;
  }
  const auto* h = reinterpret_cast<const Header*>(g_file.data());
  const auto* e = reinterpret_cast<const Entry*>(g_file.data() + sizeof(Header));
  for (uint32_t i = 0; i < h->count; ++i)
    if (e[i].text < g_pool_size && g_pool[e[i].text]) g_known.insert(g_pool + e[i].text);
  // Longer lines must be safe before the first one is in place.
  if (!hooks::Detour(reinterpret_cast<void*>(0x637429), reinterpret_cast<void*>(&Hook_Sprintf), &g_sprintf, "sprintf")) return;
  uint32_t done = 0, other = 0;
  for (uint32_t i = 0; i < h->count; ++i) {
    uint8_t was[4];
    memcpy(was, &e[i].va, 4);
    if (e[i].text >= g_pool_size || !hooks::Matches(e[i].cell, was, 4) || !SameString(e[i].va, e[i].crc)) {
      if (!other++) LOG("strings: %08x does not hold the expected string", e[i].cell);
      continue;
    }
    const char* text = g_pool + e[i].text;
    done += hooks::Write(e[i].cell, &text, 4);
  }
  g_active = done > 0;
  LOG("strings: %u of %u in English%s, and %zu lines of the data files", done, h->count, other ? " (the others were not as expected)" : "", g_phrase_count);
}

}  // namespace dw5::strings
