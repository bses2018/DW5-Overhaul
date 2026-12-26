#include "tool.h"

#include <algorithm>
#include <cstdio>

std::wstring Wide(const std::string& s) {
  std::wstring w(MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0), 0);
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), static_cast<int>(w.size()));
  return w;
}

std::string Utf8(const std::wstring& w) {
  std::string s(WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr), 0);
  WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), static_cast<int>(s.size()), nullptr, nullptr);
  return s;
}

namespace {
// Quotes one argument so that the C runtime of the other program reads it back as it was.
std::wstring Quoted(const std::wstring& a) {
  if (!a.empty() && a.find_first_of(L" \t\"") == std::wstring::npos) return a;
  std::wstring out = L"\"";
  size_t slashes = 0;
  for (const wchar_t c : a) {
    if (c == L'\\') ++slashes;
    else {
      if (c == L'"') out.append(slashes + 1, L'\\');
      slashes = 0;
    }
    out += c;
  }
  return out.append(slashes, L'\\') + L'"';
}
}  // namespace

bool Tool::Start(const std::wstring& exe, const std::vector<std::wstring>& args, const std::wstring& folder, bool json) {
  json_ = json;
  state_.running = true;
  std::wstring line = Quoted(exe);
  for (const std::wstring& a : args) line += L' ' + Quoted(a);
  if (json) line += L" --ipc";

  SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
  HANDLE out_read = nullptr, out_write = nullptr, in_read = nullptr;
  CreatePipe(&out_read, &out_write, &sa, 0);
  CreatePipe(&in_read, &in_, &sa, 0);
  SetHandleInformation(out_read, HANDLE_FLAG_INHERIT, 0);
  SetHandleInformation(in_, HANDLE_FLAG_INHERIT, 0);
  // Only these two go to the child, not the pipes of another tool that starts at the same time.
  SIZE_T size = 0;
  InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
  std::vector<char> room(size);
  auto* list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(room.data());
  HANDLE given[] = {in_read, out_write};
  InitializeProcThreadAttributeList(list, 1, 0, &size);
  UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, given, sizeof(given), nullptr, nullptr);
  STARTUPINFOEXW si{};
  si.StartupInfo.cb = sizeof(si);
  si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
  si.StartupInfo.hStdInput = in_read;
  si.StartupInfo.hStdOutput = si.StartupInfo.hStdError = out_write;
  si.lpAttributeList = list;
  PROCESS_INFORMATION pi{};
  SetEnvironmentVariableW(L"PYTHONUTF8", L"1");
  SetEnvironmentVariableW(L"PYTHONDONTWRITEBYTECODE", L"1");
  const BOOL ok = CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, TRUE,
                                 CREATE_NO_WINDOW | CREATE_SUSPENDED | BELOW_NORMAL_PRIORITY_CLASS | EXTENDED_STARTUPINFO_PRESENT, nullptr,
                                 folder.empty() ? nullptr : folder.c_str(), &si.StartupInfo, &pi);
  const DWORD why = GetLastError();
  DeleteProcThreadAttributeList(list);
  CloseHandle(out_write);
  CloseHandle(in_read);
  if (!ok) {
    CloseHandle(out_read);
    state_.running = false;
    state_.error = "\"" + Utf8(exe) + "\" could not be started (error " + std::to_string(why) + ").";
    return false;
  }
  job_ = CreateJobObjectW(nullptr, nullptr);
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
  info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
  SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &info, sizeof(info));
  AssignProcessToJobObject(job_, pi.hProcess);
  ResumeThread(pi.hThread);
  CloseHandle(pi.hThread);
  process_ = pi.hProcess;
  reader_ = std::thread(&Tool::Read, this, out_read);
  return true;
}

void Tool::Line(const std::string& s) {
  const Json j = json_ ? Json::Parse(s) : Json();
  const std::lock_guard<std::mutex> hold(lock_);
  const std::string& type = j["type"].Str();
  if (type == "progress") {
    state_.part = j["total"].number > 0 ? static_cast<float>(std::clamp(j["done"].number / j["total"].number, 0., 1.)) : -1;
    state_.text = j["text"].Str();
    state_.more = j;
  } else if (type == "result") {
    state_.result = j;
  } else if (type == "error") {
    state_.error = j["text"].Str();
    state_.cancelled = j["cancelled"].On();
  } else {
    std::string t = type == "log" ? j["text"].Str() : s;
    int done = 0, all = 0;
    if (!json_ && std::sscanf(t.c_str(), "[%d/%d]", &done, &all) == 2 && all > 0) state_.part = static_cast<float>(done) / all;  // ninja's
    if (state_.log.size() > 4000) state_.log.erase(state_.log.begin(), state_.log.begin() + 1000);
    state_.log.push_back(std::move(t));
  }
}

void Tool::Read(HANDLE out) {
  std::string rest;
  char buf[8192];
  DWORD n = 0;
  while (ReadFile(out, buf, sizeof(buf), &n, nullptr) && n) {
    rest.append(buf, n);
    size_t at;
    while ((at = rest.find('\n')) != std::string::npos) {
      std::string line = rest.substr(0, at);
      while (!line.empty() && line.back() == '\r') line.pop_back();
      rest.erase(0, at + 1);
      Line(line);
    }
  }
  if (!rest.empty()) Line(rest);
  CloseHandle(out);
  WaitForSingleObject(process_, INFINITE);
  DWORD code = 0;
  GetExitCodeProcess(process_, &code);
  const std::lock_guard<std::mutex> hold(lock_);
  state_.code = static_cast<int>(code);
  if (cancel_ && state_.error.empty() && !state_.result.Is(Json::Kind::kObject)) state_.error = "Cancelled.", state_.cancelled = true;
  if (json_ && state_.error.empty() && !state_.result.Is(Json::Kind::kObject))
    state_.error = "The tool ended without an answer (code " + std::to_string(state_.code) + "). Antivirus software may have stopped it.";
  state_.running = false;
}

void Tool::Cancel() {
  const std::lock_guard<std::mutex> hold(lock_);
  if (!state_.running) return;
  if (!cancel_) cancel_ = GetTickCount64();
  if (json_ && in_) {
    DWORD n = 0;
    WriteFile(in_, "cancel\n", 7, &n, nullptr);
    CloseHandle(in_);
    in_ = nullptr;
    state_.text = "Stopping ...";
  } else if (!json_) {
    TerminateJobObject(job_, 2);
  }
}

Tool::State Tool::Look() {
  const std::lock_guard<std::mutex> hold(lock_);
  if (state_.running && json_ && cancel_ && GetTickCount64() - cancel_ > 20000) TerminateJobObject(job_, 2);  // it does not listen
  return state_;
}

Tool::~Tool() {
  if (job_) TerminateJobObject(job_, 2);
  if (reader_.joinable()) reader_.join();
  for (HANDLE h : {process_, job_, in_})
    if (h) CloseHandle(h);
}
