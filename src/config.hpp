#pragma once
#include <string>
#include <vector>
#include <utility>

namespace r3 {
using std::string;
using std::vector;
using Strings = vector<string>;

string trim(const string &s);
string lower(string s);
bool starts(const string &s, const string &prefix);
bool endsIgnoreCase(const string &s, const string &lowercaseSuffix);
// DESR loaders may include the unit number in argv[0]. Both refer to unit zero.
inline void normalizeXfrom(string &path) {
  if (starts(path, "xfrom0:")) path.erase(5, 1);
}
bool truth(const string &s);
string titleId(const string &input);

enum class App { FreeMC, FreeHD, OSD, HOSD, MBR, PS2BBL, PSX, Settings, GSM };
// The launcher and the visibility settings share this order and these keys.
struct Launcher { App app; const char *name; };
inline constexpr Launcher launchers[] = {
  {App::FreeMC, "freemcboot"}, {App::FreeHD, "freehddboot"}, {App::OSD, "osdmenu"},
  {App::MBR, "osdmenu_mbr"}, {App::HOSD, "hosdmenu"}, {App::PS2BBL, "ps2bbl"}, {App::PSX, "psxbbl"},
};
extern const Strings languages;
extern const Strings keyboardLayouts;

bool freeBoot(App app);
bool bbl(App app);
bool supportsXfrom(App app);
Strings locations(App app, const string &cwd, bool psx, bool hdd);
Strings hotkeys(App app);

enum Kind { Toggle, Choice, Number, Text, Path, Color };
struct Field {
  string key;
  Kind kind;
  string initial;
  Strings choices = {};
  int min = -999999, max = 999999, step = 1, limit = 255;
};
using Fields = vector<Field>;
vector<Fields> schema(App app);

struct Line {
  string key, value;
  int hashes = 0;
  string raw = {};
  string ending = {};
  void update(const string &newValue, int newHashes = 0);
};
using Lines = vector<Line>;

// The editable occurrence and any other assignments with the same identity.
// Indices are valid until the section is committed back to the document.
struct Source {
  size_t line = string::npos;
  vector<size_t> alternatives = {};
};

// A menu item, a boot button or an IRX slot owns all of its launch data.
struct Value {
  string text;
  bool off = false;
  Source source = {};
  bool operator==(const Value &v) const { return text == v.text && off == v.off; }
};
using Values = vector<Value>;
struct Slot {
  int index;
  Value path;
  Values args = {};
  bool operator==(const Slot &s) const { return index == s.index && path == s.path && args == s.args; }
};
struct Entry {
  int index = 0;
  string name;
  bool off = false;
  vector<Slot> slots;  // Per-path arguments for BBL
  Values args;         // Shared arguments for OSDMenu and MBR
  Source nameSource = {};
  bool nameOff = false;
  bool hasAssignments() const { return nameSource.line != string::npos || !slots.empty() || !args.empty(); }
  bool missingPath(App app) const;
  bool disabled(App app) const { return off || missingPath(app); }
  void enableOnly(int slot);
  void togglePath(Slot &slot);
  void toggle(App app);
  bool operator==(const Entry &e) const {
    return index == e.index && name == e.name && off == e.off && slots == e.slots && args == e.args;
  }
};
enum class Group { Menu, Launch, IRX };
struct Section {
  Group type;
  string button = {};
};

struct Config {
  Lines lines;
  string newline = "\n";
  string finalEnding = "\n"; // Independent of which field sorts last.
  bool bom = false;
  App target = App::Settings;
  static Config parse(const string &data, App app = App::Settings);
  static Config defaults(App app);
  string serialize() const;
  bool matchesText(const string &original) const;
  string organized() const;
  string get(const string &key, const string &fallback = {}) const;
  void set(const string &key, const string &value, int hashes = 0);
  void erase(const string &key);
  vector<Entry> entries(App app, const Section &section) const;
  vector<Entry> launchEntries(App app, const Strings &buttons) const;
  void replace(App app, const Section &section, const vector<Entry> &entries);
};
} // namespace r3
