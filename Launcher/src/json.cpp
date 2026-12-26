#include "json.h"

#include <cstdlib>

namespace {
struct Reader {
  const std::string& s;
  size_t i = 0;
  bool bad = false;

  void Space() { while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i; }
  bool Take(char c) { return i < s.size() && s[i] == c ? (++i, true) : false; }
  bool Word(const char* w) {
    const std::string t = w;
    return s.compare(i, t.size(), t) == 0 ? (i += t.size(), true) : false;
  }
  unsigned Hex() {
    if (i + 4 > s.size()) return bad = true, 0;
    const unsigned v = static_cast<unsigned>(std::strtoul(s.substr(i, 4).c_str(), nullptr, 16));
    i += 4;
    return v;
  }
  static void Utf8(std::string& out, unsigned c) {
    if (c < 0x80) out += static_cast<char>(c);
    else if (c < 0x800) (out += static_cast<char>(0xC0 | c >> 6)) += static_cast<char>(0x80 | (c & 63));
    else if (c < 0x10000) ((out += static_cast<char>(0xE0 | c >> 12)) += static_cast<char>(0x80 | (c >> 6 & 63))) += static_cast<char>(0x80 | (c & 63));
    else (((out += static_cast<char>(0xF0 | c >> 18)) += static_cast<char>(0x80 | (c >> 12 & 63))) += static_cast<char>(0x80 | (c >> 6 & 63))) += static_cast<char>(0x80 | (c & 63));
  }
  std::string Text() {
    std::string out;
    while (i < s.size() && s[i] != '"') {
      if (s[i] != '\\') { out += s[i++]; continue; }
      if (++i >= s.size()) break;
      const char c = s[i++];
      if (c == 'u') {
        unsigned v = Hex();
        if (v >= 0xD800 && v < 0xDC00 && Word("\\u")) v = 0x10000 + ((v - 0xD800) << 10) + (Hex() - 0xDC00);
        Utf8(out, v);
      } else {
        out += c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c == 'b' ? '\b' : c == 'f' ? '\f' : c;
      }
    }
    if (!Take('"')) bad = true;
    return out;
  }
  Json Value(int depth) {
    Json v;
    Space();
    if (bad || i >= s.size() || depth > 60) return bad = true, v;
    if (Take('"')) {
      v.kind = Json::Kind::kString;
      v.string = Text();
    } else if (Take('{')) {
      v.kind = Json::Kind::kObject;
      for (Space(); !Take('}'); Space()) {
        if (!v.object.empty() && !Take(',')) return bad = true, v;
        Space();
        if (!Take('"')) return bad = true, v;
        const std::string key = Text();
        Space();
        if (!Take(':')) return bad = true, v;
        v.object[key] = Value(depth + 1);
        if (bad) return v;
      }
    } else if (Take('[')) {
      v.kind = Json::Kind::kArray;
      for (Space(); !Take(']'); Space()) {
        if (!v.array.empty() && !Take(',')) return bad = true, v;
        v.array.push_back(Value(depth + 1));
        if (bad) return v;
      }
    } else if (Word("true")) {
      v.kind = Json::Kind::kBool, v.number = 1;
    } else if (Word("false")) {
      v.kind = Json::Kind::kBool;
    } else if (!Word("null")) {
      char* end = nullptr;
      v.number = std::strtod(s.c_str() + i, &end);
      if (end == s.c_str() + i) return bad = true, v;
      i = static_cast<size_t>(end - s.c_str());
      v.kind = Json::Kind::kNumber;
    }
    return v;
  }
};
const Json kNone;
}  // namespace

Json Json::Parse(const std::string& text) {
  Reader r{text};
  if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) r.i = 3;
  Json v = r.Value(0);
  r.Space();
  return r.bad || r.i != text.size() ? Json() : v;
}

const Json& Json::operator[](const char* key) const {
  const auto it = object.find(key);
  return it == object.end() ? kNone : it->second;
}
