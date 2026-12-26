// Checks the replacement of the game's sprintf without the game: lines that fit are written as
// they are, longer ones never pass the end of the buffer and come back whole from Expand.
#include "../src/text/strings.cpp"

namespace dw5::log {
void Write(const char*, ...) {}
}  // namespace dw5::log
namespace dw5::hooks {
bool Detour(void*, void*, void**, const char*) { return true; }
bool Matches(uintptr_t, const uint8_t*, size_t) { return true; }
bool Write(uintptr_t, const void*, size_t) { return true; }
}  // namespace dw5::hooks
namespace dw5::config {
const std::wstring& GameDir() {
  static std::wstring s;
  return s;
}
const Settings& Get() {
  static Settings s;
  return s;
}
}  // namespace dw5::config

namespace {
using namespace dw5::strings;
int g_bad = 0;
void Check(bool ok, const char* what) {
  printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  g_bad += !ok;
}
const auto Game = reinterpret_cast<int(__cdecl*)(char*, const char*, ...)>(&Hook_Sprintf);
int g_original = 0;
int __cdecl Original(char* d, const char* f, ...) {
  ++g_original;
  va_list a;
  va_start(a, f);
  const int n = vsprintf_s(d, 1000, f, a);
  va_end(a);
  return n;
}
struct Buffer {
  char text[16];
  char guard[2000];
  Buffer() { memset(this, 0x5A, sizeof(*this)); }
  bool Whole() const {
    for (char c : guard)
      if (c != 0x5A) return false;
    return true;
  }
};
}  // namespace

int main() {
  static const char pool[] = "Recruit %s\0Sun Shang Xiang\0Zhao Yun\0%s was crushed or %s' soldiers attack %s and %s\0Gongsun Zan's Forces";
  const char* recruit = pool;
  const char* xiang = recruit + strlen(recruit) + 1;
  const char* yun = xiang + strlen(xiang) + 1;
  const char* lose = yun + strlen(yun) + 1;
  const char* zan = lose + strlen(lose) + 1;
  g_pool = pool, g_pool_size = sizeof(pool);
  for (const char* s : {recruit, xiang, yun, lose, zan}) g_known.insert(s);
  g_sprintf = reinterpret_cast<void*>(&Original);

  Buffer b;
  int n = Game(b.text, "%d/%d %.1f %s", 3, 4, 2.5, "ab");
  Check(g_original == 1 && !strcmp(b.text, "3/4 2.5 ab") && n == 10, "a line without our English goes to the game's own function");
  n = Game(b.text, "%s", yun);
  Check(g_original == 1 && !strcmp(b.text, "Zhao Yun") && n == 8 && b.Whole(), "a short name is written directly");
  n = Game(b.text, recruit, xiang);
  Check(b.Whole() && n == static_cast<int>(strlen(b.text)) && n < 16 && !strcmp(Expand(b.text), "Recruit Sun Shang Xiang"), "a line too long for 16 bytes is kept whole");
  Buffer c;
  Game(c.text, "%d: %s!", 7, b.text);
  Check(c.Whole() && !strcmp(Expand(c.text), "7: Recruit Sun Shang Xiang!"), "a kept line can be part of another");
  Buffer d;
  Game(d.text, lose, zan, zan, zan, zan);
  Check(d.Whole() && strlen(Expand(d.text)) == strlen(lose) - 8 + 4 * strlen(zan), "a very long objective is kept whole");
  char copy[16];
  strcpy_s(copy, "Zhao Yun");
  n = Game(d.text, "54\x1b" "C3%s\x1b" "R: Come and fight me, all of you!@01897", copy);
  Check(d.Whole() && !strncmp(d.text, "54", 2) && !strcmp(d.text + strlen(d.text) - 6, "@01897"), "message type and voice number stay in place");
  Check(!strcmp(Expand(d.text), "54\x1b" "C3Zhao Yun\x1b" "R: Come and fight me, all of you!@01897"), "and the message reads the same");
  const char* plain = "Zhao Yun";
  Check(Expand(plain) == plain, "ordinary text is passed on untouched");
  bool same = true;
  char first[16];
  Game(first, recruit, xiang);
  for (int i = 0; i < 5000; ++i) {
    char e[16];
    Game(e, "%s has %d men", xiang, i);
    char want[40];
    sprintf_s(want, "%s has %d men", xiang, i);
    same &= !strcmp(Expand(e), want);
  }
  char again[16];
  Game(again, recruit, xiang);
  Check(same && !strcmp(first, again), "thousands of different lines, and the same line twice gives the same stand-in");
  Check(Capacity(0x860B20, 0) == 100 && Capacity(0x12F000, 0x57C643) == 64 && Capacity(0x12F000, 0x580722) == 16, "buffer sizes");
  // Lines of the data files: found with or without their voice number, one text per voice.
  static const char more[] = "Ahh...\0Ugh...\0Prepare yourself, Lu Bu! This is where you fall!";
  const char* zh = "\xb3\x6f\xa1\x42\xb3\x6f";  // the second bytes are ordinary letters
  const uint32_t crc = Crc32(reinterpret_cast<const uint8_t*>(zh), strlen(zh));
  static Phrase list[] = {{crc, 7, 7}, {crc, kAny, 0}};
  g_pool = more, g_pool_size = sizeof(more), g_phrases = list, g_phrase_count = 2;
  const std::string with = std::string(zh) + "@0007", other = std::string(zh) + "@0008", longer = std::string(zh) + "\xa1\x49";
  Check(!strcmp(Expand(zh), "Ahh...") && !strcmp(Expand(with.c_str()), "Ugh...@0007") && !strcmp(Expand(other.c_str()), "Ahh...@0008"),
        "scene lines become English and keep their voice number");
  Check(Expand(longer.c_str()) == longer.c_str() && !strcmp(Expand("Zhao Yun@0007"), "Zhao Yun@0007"), "other lines are left alone");
  static Phrase big[] = {{crc, kAny, 14}};
  g_phrases = big, g_phrase_count = 1;
  Buffer scene;
  Game(scene.text, "%s", zh);
  Check(scene.Whole() && !strcmp(Expand(scene.text), more + 14), "a scene line in a formatted text, longer than the buffer");
  printf("%d failed\n", g_bad);
  return g_bad;
}
