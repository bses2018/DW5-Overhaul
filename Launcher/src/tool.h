#pragma once
#include <windows.h>

#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "json.h"

std::wstring Wide(const std::string& s);
std::string Utf8(const std::wstring& s);

// A program that runs unseen and is read line by line. The tools of tools\ speak JSON (dw5_common.py); any other program's lines
// are its log. When the launcher ends, whatever still runs ends with it.
class Tool {
 public:
  struct State {
    bool running = false;
    float part = -1;  // 0 to 1; below 0: not known
    std::string text;
    Json more;  // the last progress as it came, with what only one page reads
    std::vector<std::string> log;
    Json result;
    std::string error;
    bool cancelled = false;
    int code = -1;
  };
  ~Tool();
  // json: a tool of ours, which gets --ipc and stops when told so. Otherwise Cancel ends the program.
  bool Start(const std::wstring& exe, const std::vector<std::wstring>& args, const std::wstring& folder, bool json);
  void Cancel();
  State Look();

 private:
  void Read(HANDLE out);
  void Line(const std::string& s);
  std::mutex lock_;
  State state_;
  std::thread reader_;
  HANDLE process_ = nullptr, job_ = nullptr, in_ = nullptr;
  bool json_ = false;
  ULONGLONG cancel_ = 0;
};
