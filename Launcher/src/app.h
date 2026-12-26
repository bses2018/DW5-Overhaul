#pragma once
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "json.h"
#include "settings.h"
#include "theme.h"
#include "tool.h"

constexpr const char* kExe = "Shin Sangokumusou 4 Special.exe";

enum class Place { kPlay, kInstall, kSettings, kMods, kSaves, kHd, kCount };

// One run of a tool, and what to do with its answer.
struct Job {
  std::string name, title;
  Tool tool;
  Tool::State state;  // as of this frame
  std::function<void(const Tool::State&)> done;
  ULONGLONG start = 0;
  bool still = false;  // for pictures: a state that stays as it is
};

class App {
 public:
  // -- where things are
  std::wstring root;         // the folder with tools\ and pipeline\.
  std::wstring data;         // launcher.ini lies here
  std::string game, us, xl;  // the game, which gets our files into its folder, and the two discs
  std::string save;          // save.dat of the PC game
  std::string port;          // folder of DW5E-Recomp
  bool keep_build = true;
  bool direct = false;       // our shortcuts start the game, not the launcher
  std::wstring link_folder;  // tests: takes the place of the desktop and the start menu
  bool windowless = false;   // while --play works: only what the start needs is asked
  bool shot = false;         // pictures only: nothing outside the data folder is looked at

  // -- what is there
  struct {
    bool exe = false, dll = false, text = false, script = false, ours = false, ready = false, running = false, log = false;
    bool Installed() const { return exe && text; }
    std::string status;
    Json install;
  } there;
  bool Playable() const { return there.exe && there.dll && there.text && (!there.ours || there.ready); }
  enum class Shim { kYes, kNo } shim = Shim::kNo;
  Json hd, make, mods, saves, steam;  // the last answers of the tools; null: not known yet
  std::string hd_error, make_error, mods_error, saves_error;
  settings::File settings;

  Place page = Place::kPlay;
  std::string version;

  void Load();
  void Save();
  std::string Home() const;       // the folder of our data in the game folder
  void LookAround();              // everything about the game folder, anew
  void Watch();                   // now and then: does the game run
  bool Pump();                    // each frame: answers of tools that have ended; true when there was one

  // -- tools
  // main: one that changes something; only one of these at a time, shown with its progress.
  bool Run(const std::string& name, const std::string& title, const std::wstring& script, std::vector<std::string> args,
           std::function<void(const Tool::State&)> done);
  void Ask(const std::string& name, const std::wstring& script, std::vector<std::string> args, std::function<void(const Tool::State&)> done);
  bool RunProgram(const std::string& name, const std::string& title, const std::wstring& exe, const std::vector<std::wstring>& args,
                  const std::wstring& folder, std::function<void(const Tool::State&)> done);
  Job* Main() { return main_.get(); }
  bool Busy() const { return main_ != nullptr; }
  bool Making() const { return main_ && main_->name == "make"; }  // the HD pack: the only work beside which the game may be played
  bool Waiting() const { return main_ || shim_setup_ || !queries_.empty(); }
  bool Asking(const std::string& name) const { return queries_.count(name) != 0; }
  void ShowJob(const std::string& name, const std::string& title, Tool::State state);  // for pictures
  void DropJob() { main_.reset(); }
  bool HasPython() const;

  // -- questions
  void Question(const std::string& title, const std::string& text, const std::string& yes, std::function<void()> then);
  void Message(const std::string& title, const std::string& text) { Question(title, text, "", nullptr); }
  bool Dialog() const { return question_.open; }
  const std::string& Said() const { return question_.text; }
  void DrawQuestion();
  void DropQuestion() { question_.dropped = question_.open; }

  // -- Windows
  HWND hwnd = nullptr;
  bool PickFolder(const char* title, std::string* path);
  bool PickFile(const char* title, const char* kind, const wchar_t* pattern, std::string* path);
  void OpenPath(const std::string& path);
  void OpenPage(const char* address);  // in the browser
  void StartGame();
  bool Launch(HANDLE* process, std::string* why);
  std::string ShimSetup() const;   // the installer of SafeDiscShim that comes along
  std::string ShimWrong() const;   // empty: it is there and as its author gives it out
  void OfferShim();                // asks, then starts it
  bool Shimming() const { return shim_setup_ != nullptr; }
  std::string PlayNow();
  void AskMake();                  // what there is of the HD pack made here
  bool TellMaker(const std::string& level, bool pause);  // read by it while it works
  void AskSteam();                 // whether we are in the library of the account that is signed in
  void StartSteam(const std::string& program);
  enum class Link { kDesktop, kMenu };
  int LinkState(Link where) const;
  bool SetLink(Link where, bool on);
  std::wstring Me() const;         // this program

  void DrawJob(const char* name);  // the card of the running job, on its page
  void Frame();                    // everything in the window

 private:
  std::wstring Python() const;
  void LookForShim();
  void InstallShim();
  bool ShimEnded();
  void ShimForGame() const;
  HANDLE shim_setup_ = nullptr, shim_file_ = nullptr;
  bool offered_ = false;
  struct {
    bool open = false, fresh = false, dropped = false;
    std::string title, text, yes;
    std::function<void()> then;
  } question_;
  std::unique_ptr<Job> main_;
  std::map<std::string, std::unique_ptr<Job>> queries_;
  ULONGLONG watched_ = 0;
  bool late_ = false;  // pictures that were waiting for the end of the game have been seen to
};

bool Exists(const std::string& path);
std::string Join(const std::string& folder, const std::string& name);
std::string ReadText(const std::string& path, size_t last = 0);  // last: only so many bytes from the end
std::string Bytes(double n);
std::string Many(long long n, const char* one, const char* more = nullptr);  // "1 file", "3 files"

void PagePlay(App& a);
void PageInstall(App& a);
void PageSettings(App& a);
void PageMods(App& a);
void PageSaves(App& a);
void PageHd(App& a);
void HdMakeScene(const Json& progress, double running);  // for pictures
void EmpiresCard(App& a);              // on the page Install
bool EmpiresGoesAlong(const App& a);    // chosen and built by its own program, but not in the game yet
void BuildEmpires(App& a, bool undo);  // runs Empires\install.ps1
theme::Mark InstallBadge(App& a);
void InstallScene(const Json& check);  // for pictures
void SettingsScene(int page, bool all_open);
void HdScene(const std::string& source, const Json& look);
void SavesScene(const std::string& source, const Json& preview);
