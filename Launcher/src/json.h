#pragma once
#include <map>
#include <string>
#include <vector>

// Just enough JSON to read what the tools say and the small files they keep.
class Json {
 public:
  enum class Kind { kNull, kBool, kNumber, kString, kArray, kObject };
  static Json Parse(const std::string& text);  // null when it is not JSON

  Kind kind = Kind::kNull;
  double number = 0;  // also 0 / 1 of a bool
  std::string string;
  std::vector<Json> array;
  std::map<std::string, Json> object;

  const Json& operator[](const char* key) const;  // null when it is not there
  bool Is(Kind k) const { return kind == k; }
  bool On() const { return number != 0; }
  long long Int() const { return static_cast<long long>(number); }
  const std::string& Str() const { return string; }
};
