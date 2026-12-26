#pragma once
#include <cstdarg>

namespace dw5::log {
void Init(const wchar_t* path);
void Write(const char* fmt, ...);
}  // namespace dw5::log

#define LOG(...) ::dw5::log::Write(__VA_ARGS__)
