// Copyright (c) 2026 the makers of Dynasty Warriors 5 Ultimate Definitive Edition. GNU General Public License, version 3.
#include "dw5_host.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <string>
#include <thread>

#include <imgui.h>

#include <rex/cvar.h>
#include <rex/input/input.h>
#include <rex/input/input_system.h>
#include <rex/logging.h>
#include <rex/perf/counter.h>
#include <rex/runtime.h>
#include <rex/system/kernel_state.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/keybinds.h>
#include <rex/ui/window.h>
#include <rex/ui/windowed_app_context.h>

#include "dw5_menu_view.h"
#include "dw5_settings.h"
#include "dw5_wide.h"
#include "dw5_stick_clicks.h"

namespace {

using dw5menu::Buttons;
using dw5menu::Page;

enum : uint32_t { kUp = 1, kDown = 2, kLeft = 4, kRight = 8, kStart = 0x10, kBoth = 0xC0, kSouth = 0x1000, kEast = 0x2000 };  // as the Xbox has them

rex::ui::WindowedAppContext* g_context = nullptr;
rex::ui::Window* g_window = nullptr;
rex::ui::ImGuiDrawer* g_drawer = nullptr;
rex::input::InputSystem* g_input = nullptr;
std::atomic<bool> g_open{false}, g_stop{false};
std::atomic<uint32_t> g_pressed{0};  // while the menu is open, with the repeats of a direction that is held
std::atomic<int> g_buttons{static_cast<int>(Buttons::kKeyboard)};
std::thread g_watch;

DWORD Dw5Process() {  // who started us and gets the display back; 0: started on our own
  static const DWORD id = [] {
    const char* v = std::getenv("DW5_RETURN_TO");
    return v ? static_cast<DWORD>(std::strtoul(v, nullptr, 10)) : 0;
  }();
  return id;
}

// Dynasty Warriors 5 waits for this number and starts Empires again (Overhaul/src/modes/empires.cpp); started on its own the program
// starts itself. The end is the port's own way to close (ReXApp::OnClosing), but for the number. In the thread of the window.
constexpr int kAgain = 0x44573552;
void StartAgain() {
  auto* runtime = rex::Runtime::instance();
  if (runtime && runtime->kernel_state()) runtime->kernel_state()->TerminateTitle();
  rex::FlushLogging();
  if (!Dw5Process()) {
    std::wstring line = GetCommandLineW();
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
      AllowSetForegroundWindow(pi.dwProcessId);
      CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
    }
  }
  std::_Exit(kAgain);
}

void Leave(bool again) {
  REXLOG_INFO("dw5: leaving Empires{}", again ? ", to be started again" : Dw5Process() ? ", back to Dynasty Warriors 5" : "");
  if (Dw5Process()) AllowSetForegroundWindow(Dw5Process());
  // Not from inside the drawing of the window that goes.
  if (again) g_context->CallInUIThreadDeferred(&StartAgain);
  else g_context->CallInUIThreadDeferred([] { g_window->RequestClose(); });
}

class Menu final : public rex::ui::ImGuiDialog {
 public:
  explicit Menu(rex::ui::ImGuiDrawer* d) : ImGuiDialog(d) {
    view_.from_dw5 = Dw5Process() != 0;
    view_.age = 0;
    g_pressed = 0;
    g_open = true;
  }
  ~Menu() override { g_open = false; }
  bool done() const { return done_; }

 protected:
  void OnDraw(ImGuiIO& io) override;

 private:
  void Go(Page page, int at) { view_.page = page, view_.at = at, view_.list = -1; }
  void Read() {
    view_.rows.clear();
    for (dw5menu::Row& r : dw5settings::Rows())
      if (r.sheet == view_.sheet) view_.rows.push_back(std::move(r));
    dw5menu::Row again;
    again.group = "RESTART", again.name = "Restart Empires now";
    again.help = "Closes Empires and starts it again at once, with everything that is marked * in use. Save your campaign first: what you have done since the last save is lost.";
    view_.rows.push_back(again);
  }
  void Set(int choice) {
    dw5settings::Choose(view_.rows[view_.at].id, choice);
    Read();
    view_.list = -1;
  }
  void Ask(bool restart) { view_.restart = restart, Go(Page::kAsk, 0); }
  void Unask() {
    if (view_.restart) Go(Page::kSettings, static_cast<int>(view_.rows.size()) - 1);
    else Go(Page::kMain, 4);
  }
  void Choose() {
    if (left_) return;
    switch (view_.page) {
      case Page::kMain:
        if (view_.at == 0) return Finish();
        if (view_.at == 4) return Ask(false);
        view_.sheet = view_.at - 1;
        Read();
        return Go(Page::kSettings, 0);
      case Page::kSettings:
        if (view_.rows[view_.at].choices.empty()) return Ask(true);
        if (view_.list >= 0) Set(view_.list);
        else view_.list = std::max(0, view_.rows[view_.at].at);
        return;
      case Page::kAsk:
        if (view_.at == 0) return Unask();
        left_ = true;
        Leave(view_.restart);
    }
  }
  void Back() {
    if (left_) return;
    if (view_.page == Page::kMain) Finish();
    else if (view_.list >= 0) view_.list = -1;
    else if (view_.page == Page::kAsk) Unask();
    else Go(Page::kMain, 1 + view_.sheet);
  }
  void Move(int by) {
    const bool list = view_.list >= 0;
    const int count = list ? static_cast<int>(view_.rows[view_.at].choices.size()) : dw5menu::Entries(view_);
    int& at = list ? view_.list : view_.at;
    at = (at + by + count) % count;
  }
  void Step(int by) {  // left and right change a setting without its list
    if (view_.page != Page::kSettings || view_.list >= 0) return;
    const dw5menu::Row& r = view_.rows[view_.at];
    if (r.choices.empty()) return;
    const int to = std::clamp(r.at + by, 0, static_cast<int>(r.choices.size()) - 1);
    if (to != r.at) Set(to);
  }
  void Finish();

  dw5menu::View view_;
  ImVec2 mouse_{-1, -1};
  bool done_ = false, left_ = false;
};

class Banner final : public rex::ui::ImGuiDialog {
 public:
  explicit Banner(rex::ui::ImGuiDrawer* d) : ImGuiDialog(d) {}

 protected:
  void OnDraw(ImGuiIO& io) override;

 private:
  float age_ = -2;  // the first pictures are black
};

std::unique_ptr<Menu> g_menu;
std::unique_ptr<Banner> g_banner;

void Menu::Finish() {
  if (done_) return;
  done_ = true;
  g_context->CallInUIThreadDeferred([] { g_menu.reset(); });
}

void Menu::OnDraw(ImGuiIO& io) {
  view_.age += io.DeltaTime;
  view_.buttons = static_cast<Buttons>(g_buttons.load());
  if (!done_) {
    // Arrow keys and letters come as buttons too (the port's keyboard controls); only what the menus of
    // Windows programs use is read here.
    const bool enter = ImGui::IsKeyPressed(ImGuiKey_Enter, false), escape = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    uint32_t p = g_pressed.exchange(0);
    if (enter || ImGui::IsKeyDown(ImGuiKey_Enter)) p &= ~uint32_t{kStart};
    if (p & kUp) Move(-1);
    if (p & kDown) Move(1);
    if (p & kLeft) Step(-1);
    if (p & kRight) Step(1);
    const bool list = view_.list >= 0, moved = io.MousePos.x != mouse_.x || io.MousePos.y != mouse_.y;
    const int under = list ? dw5menu::ChoiceUnder(io.DisplaySize, view_, io.MousePos) : dw5menu::EntryUnder(io.DisplaySize, view_, io.MousePos);
    if (under >= 0 && moved) (list ? view_.list : view_.at) = under;
    mouse_ = io.MousePos;
    const bool click = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    if (p & kStart) Finish();
    else if (escape || (p & kEast)) Back();
    else if (enter || (p & kSouth)) Choose();
    else if (under >= 0 && click) (list ? view_.list : view_.at) = under, Choose();
    else if (list && click) view_.list = -1;
  }
  dw5menu::Draw(ImGui::GetForegroundDrawList(), io.DisplaySize, view_);
}

void Banner::OnDraw(ImGuiIO& io) {
  age_ += std::min(io.DeltaTime, .1f);
  if (age_ > dw5menu::kBannerSeconds || g_open) {
    g_context->CallInUIThreadDeferred([] { g_banner.reset(); });
    return;
  }
  dw5menu::DrawBanner(ImGui::GetForegroundDrawList(), io.DisplaySize, static_cast<Buttons>(g_buttons.load()), age_);
}

void Toggle() {
  if (!g_drawer) return;
  if (g_menu) g_menu.reset();
  else g_menu = std::make_unique<Menu>(g_drawer);
}

// For tests on a desktop nobody sees, where no window has the keyboard: DW5_TEST_INPUT names a file with a line for each
// step, "<buttons in hex> <left stick x> <left stick y> <triggers, 1 left 2 right; right stick, -32 to 31 each, x << 2, y << 8> <milliseconds> <key>". It is
// played and deleted. The key is 0 or the Windows number of one the port has a use for, as 121 for F10.
class TestInput {
 public:
  TestInput() {
    const char* v = std::getenv("DW5_TEST_INPUT");
    if (v) file_ = v;
    if (const char* csv = std::getenv("DW5_TEST_PERF"); csv && v) rex::perf::SetCsvLogPath(csv);   // one line for each picture
  }
  void Run() {
    if (file_.empty()) return;
    const DWORD now = GetTickCount();
    if (steps_.empty() && now - looked_ > 50) {
      looked_ = now;
      if (FILE* f = std::fopen(file_.c_str(), "r")) {
        unsigned buttons, triggers, ms, key;
        int x, y;
        while (std::fscanf(f, "%x %d %d %u %u %u", &buttons, &x, &y, &triggers, &ms, &key) == 6)
          steps_.push_back({uint64_t{1} << 63 | uint64_t{triggers & 0x3FFF} << 48 | uint64_t{static_cast<uint16_t>(y)} << 32 |
                                uint64_t{static_cast<uint16_t>(x)} << 16 | (buttons & 0xFFFF), ms, key});
        std::fclose(f);
        std::remove(file_.c_str());
        since_ = now;
      }
    }
    while (!steps_.empty() && now - since_ >= steps_.front().ms) since_ += steps_.front().ms, steps_.pop_front();
    if (!steps_.empty() && steps_.front().key) {
      const auto key = static_cast<rex::ui::VirtualKey>(steps_.front().key);
      steps_.front().key = 0;
      if (const unsigned player = static_cast<unsigned>(key) - kPlayer; player < 2) {
        g_input->SetTestPad(uint64_t{1} << 63, player_);   // lets go
        player_ = static_cast<int>(player);
        return g_input->SetTestPad(uint64_t{1} << 63, player_);
      }
      if (steps_.front().ms && static_cast<unsigned>(key) >= kButtonPictures) {
        rex::cvar::SetFlagByName("dw5_buttons", std::to_string(static_cast<unsigned>(key) - kButtonPictures));
        return g_input->SetTestPad(steps_.front().pad, player_);
      }
      g_context->CallInUIThreadDeferred([key] {
        rex::ui::KeyEvent e(g_window, key, 1, false, false, false, false, false);
        rex::ui::ProcessKeyEvent(e);
      });
    }
    g_input->SetTestPad(steps_.empty() ? uint64_t{1} << 63 : steps_.front().pad, player_);
  }

 private:
  struct Step {
    uint64_t pad;
    unsigned ms, key;
  };
  static constexpr unsigned kButtonPictures = 9000;  // 9000 as on the disc, 9001 PlayStation
  static constexpr unsigned kPlayer = 9010;          // 9010: the lines after it are the first controller's, 9011 the second's
  int player_ = 0;
  std::string file_;
  std::deque<Step> steps_;
  DWORD since_ = 0, looked_ = 0;
};

// Where the game says that it saves: words of the program itself, put into its messages. Only what is exactly there is changed.
bool FixWords() {
  static const struct {
    uint32_t at;
    const char *old, *now;
  } kWords[] = {{0x8208FE58, "Xbox 360 Hard Drive or the Xbox 360 Memory Unit", "hard drive"},
                {0x8208FEE0, "Xbox 360 Hard Drive", "hard drive"},
                {0x8208FEA0, "Xbox 360 Memory Unit", "memory unit"},
                {0x8208FE28, "disque dur Xbox 360 ou carte m\xAEmoire Xbox 360", "disque dur"},
                {0x8208FECC, "disque dur Xbox 360", "disque dur"},
                {0x8208FE88, "carte m\xAEmoire Xbox 360", "carte m\xAEmoire"},
                {0x8208FDF8, "Xbox 360 Festplatte oder Xbox 360 Memory Unit", "Festplatte"},
                {0x8208FEB8, "Xbox 360 Festplatte", "Festplatte"}};
  auto* runtime = rex::Runtime::instance();
  if (!runtime || !runtime->virtual_membase()) return false;
  int done = 0;
  for (const auto& w : kWords) {
    auto* text = reinterpret_cast<char*>(runtime->virtual_membase() + w.at);
    const size_t size = std::strlen(w.old) + 1;
    MEMORY_BASIC_INFORMATION m{};
    if (!VirtualQuery(text, &m, sizeof(m)) || m.State != MEM_COMMIT || (m.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    if (std::memcmp(text, w.old, size)) continue;
    DWORD was = 0;
    if (!VirtualProtect(text, size, PAGE_READWRITE, &was)) continue;
    std::memset(text, 0, size);
    std::memcpy(text, w.now, std::strlen(w.now));
    VirtualProtect(text, size, was, &was);
    ++done;
  }
  if (done) REXLOG_INFO("dw5: {} words changed", done);
  return done != 0;
}

void Watch() {
  TestInput test;
  uint32_t before = 0;
  bool held = false;
  DWORD again = 0;  // when a direction that is held counts once more
  dw5menu::StickClicks clicks;
  int pictures = -1, tries = 0;
  while (!g_stop) {
    if (tries >= 0 && (FixWords() || ++tries > 2000)) tries = -1;
    test.Run();
    dw5wide::Window(static_cast<int>(g_window->GetActualPhysicalWidth()), static_cast<int>(g_window->GetActualPhysicalHeight()));
    rex::input::X_INPUT_STATE s{};
    uint32_t now = 0;
    bool pad = false, sony = false;
    if (g_input->GetRawState(0, &s) == 0) {
      now = static_cast<uint16_t>(s.gamepad.buttons);
      const int y = static_cast<int16_t>(s.gamepad.thumb_ly), x = static_cast<int16_t>(s.gamepad.thumb_lx);
      if (x < -20000 && std::abs(y) < 16000) now |= kLeft;
      if (x > 20000 && std::abs(y) < 16000) now |= kRight;
      if (y > 16000) now |= kUp;
      if (y < -16000) now |= kDown;
    }
    for (const auto& d : g_input->Devices()) {
      if (d.synthetic || d.ordinal != 0) continue;
      pad = true;
      for (const char* name : {"PS3", "PS4", "PS5", "DualShock", "DualSense", "PlayStation", "Sony", "Wireless Controller"})
        sony |= d.name.find(name) != d.name.npos;
      if (d.name.find("Xbox") != d.name.npos) sony = false;
    }
    g_buttons = static_cast<int>(!pad ? Buttons::kKeyboard : sony ? Buttons::kPlayStation : Buttons::kXbox);
    // The game's own hints show the buttons of the controller in use. The part that draws is loaded a little later.
    const int icons = dw5settings::ButtonIcons(), want = icons ? icons == 1 : pad ? sony : pictures;
    if (want >= 0 && pictures != want && rex::cvar::SetFlagByName("dw5_buttons", want ? "1" : "0")) pictures = want;
    // The pair of clicks that opens the menu stays out of the game, where one of them may do something.
    g_input->SetClicks(static_cast<int>(clicks.See((now & kBoth) >> 6, GetTickCount()) << 6));
    const uint32_t went = now & ~before;
    before = now;
    if ((now & kBoth) == kBoth && (went & kBoth)) g_context->CallInUIThreadDeferred(&Toggle);
    else if (g_open) {
      constexpr uint32_t kWays = kUp | kDown | kLeft | kRight;
      if (went & kWays) again = GetTickCount() + 400;
      const bool repeat = (now & kWays) && !(went & kWays) && static_cast<LONG>(GetTickCount() - again) >= 0;
      if (repeat) again = GetTickCount() + 110;
      g_pressed |= went | (repeat ? now & kWays : 0);
    }
    // Until everything is let go the game sees nothing: the press that closed the menu is not its business.
    const bool block = g_open || (held && now);
    if (block != held) {
      held = block;
      g_input->SetBlocked(block);
      if (block) {
        rex::input::X_INPUT_VIBRATION still{};
        g_input->SetState(0, &still);
      }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(8));
  }
  g_input->SetClicks(-1);
}

}  // namespace

void Dw5AddFonts(ImFontAtlas* atlas) {
  // The display the window is on is not known yet; the largest one decides how fine the letters are made.
  float tall = static_cast<float>(GetSystemMetrics(SM_CYSCREEN));
  EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR, HDC, LPRECT r, LPARAM p) -> BOOL {
    auto& t = *reinterpret_cast<float*>(p);
    t = std::max(t, static_cast<float>(r->bottom - r->top));
    return TRUE;
  }, reinterpret_cast<LPARAM>(&tall));
  dw5menu::AddFonts(atlas, tall, 1);
}

void Dw5CreateMenu(rex::ui::WindowedAppContext& context, rex::ui::Window* window, rex::ui::ImGuiDrawer* drawer) {
  g_context = &context, g_window = window, g_drawer = drawer;
  window->SetTitle("Dynasty Warriors 5 Empires");
  rex::ui::RegisterBind("bind_dw5_menu", "F10", "Open the menu", &Toggle);
  g_banner = std::make_unique<Banner>(drawer);
  if (Dw5Process()) REXLOG_INFO("dw5: started from Dynasty Warriors 5, process {}", Dw5Process());
}

void Dw5WatchPads(rex::input::InputSystem* input) {
  if (!input || g_watch.joinable()) return;
  g_input = input;
  g_watch = std::thread(&Watch);
}

void Dw5DestroyMenu() {
  g_stop = true;
  if (g_watch.joinable()) g_watch.join();
  rex::ui::UnregisterBind("bind_dw5_menu");
  g_menu.reset(), g_banner.reset();
  g_drawer = nullptr;
}
