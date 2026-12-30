#pragma once
#include "config.hpp"
#include <algorithm>

namespace r3 {
enum class Read { Ok, Missing, Unavailable, Error };
struct File { string name; bool dir; };
struct Platform { string cwd; bool psx, hdd; };

// These aliases describe the ELF launch path only. Each launcher has its
// own rules for device names in the files we edit.
inline string workingDirectory(string cwd) {
  std::replace(cwd.begin(), cwd.end(), '\\', '/');
  auto sep = cwd.find_last_of("/:");
  if (sep == string::npos) return {};
  cwd.resize(sep + 1);
  normalizeXfrom(cwd);
  auto colon = cwd.find(':');
  if (colon == string::npos) return cwd;
  string device = cwd.substr(0, colon);
  if (device == "mass" || device == "usb") device = "usb0";
  else if (device.size() == 5 && starts(device, "mass") && device[4] >= '0' && device[4] <= '9')
    device.replace(0, 4, "usb");
  else if (device == "mx4sio0" || device == "mx4sio1" || device == "massX" || device == "massx")
    device = "mx4sio";
  else if (device == "ata") device = "ata0";
  if (cwd.back() == ':') cwd += '/';
  if (!starts(device, "hdd") && cwd[colon + 1] != '/')
    cwd.insert(colon + 1, "/");
  cwd.replace(0, colon, device);
  return cwd;
}

// A loader can supply a stale folder after moving an ELF to the root.
// Only recover on the same volume and with positive evidence for both paths.
inline string launchDirectory(const string &elf, Read (*probe)(const string &)) {
  string cwd = workingDirectory(elf);
  auto colon = cwd.rfind(':');
  if (colon == string::npos) return cwd;
  auto slash = cwd.find('/', colon + 1);
  if (slash == string::npos || slash + 1 == cwd.size()) return cwd;
  string name = elf.substr(elf.find_last_of("/\\:") + 1);
  if (name.size() <= 4 || lower(name.substr(name.size() - 4)) != ".elf") return cwd;
  string root = cwd.substr(0, slash + 1);
  if (probe(cwd + name) == Read::Missing && probe(root + name) == Read::Ok) return root;
  return cwd;
}

Platform startup(const string &elf);
bool cardPresent(int slot);
// Probe once per picker refresh. A device change can reset the IOP.
struct CardSlots {
  bool present[2] = {cardPresent(0), cardPresent(1)};
  bool allows(const string &path) const {
    if (starts(path, "mc0:") || starts(path, "mmce0:")) return present[0];
    if (starts(path, "mc1:") || starts(path, "mmce1:")) return present[1];
    return true;
  }
};
bool deviceReady(const string &device);
void loadDrivers(const string &device);
Read list(const string &path, vector<File> &files);
Read readFile(const string &path, string &data, int limit = 128 * 1024);
enum class Write { Unopened, Incomplete, Complete };
Write writeFile(const string &path, const string &data, bool create);
bool removeFile(const string &path);

struct Document {
  string path, original;
  bool exists = false;
  Config config;
  Read openText(const string &file);
  // Both save methods return an empty string on success or a translation key on failure.
  string saveText(string data);
  Read open(App app, const string &file);
  bool changed() const;
  string save();
};

enum Key { None, Up, Down, Left, Right, OK, Back, Square, Triangle, Start, Select, L1, R1, L2, R2, L3, R3,
           InsertSeparator }; // Popup command only. Physical keys end at R3.
enum class Scene { List, Main, Editor, Keyboard, Dialog, Credits, Exit, Loading };
// Several pages share both a layout and a translated heading.
enum class Page {
  Default, Main, ConfigDevice, ConfigFile, Categories, Fields,
  LaunchKeys, MenuEntries, MenuEntry, SlotOptions,
  Paths, PathPicker, ArgumentPicker, Browser,
  GameTitles, VideoMode, Compatibility, SaveDialog, Notice, NetworkFiles, NetworkFields
};
struct Hints {
  string cross = {}, square = {}, start = {}, triangle = {}, circle = {};
  string l1 = {}, select = {}, r1 = {};
};
enum class Ticker { None, Title, Value };
// Offsets are UTF-8 byte positions, just like the scrolling text cursor.
struct DimSpan { size_t start, end; };
struct Preview {
  string text;
  vector<DimSpan> dim;

  void append(const string &part, bool disabled) {
    const size_t start = text.size();
    text += part;
    if (disabled && !part.empty()) dim.push_back({start, text.size()});
  }
};

struct Row {
  string title;
  string value = {}, help = {};
  vector<DimSpan> dimHelp;
  bool disabled = false, dimValue = false;
  int logo = -1, swatch = -1, digit = -1;
  unsigned char swatchAlpha = 128;
  string icon = {};
  string triangle = {};
  bool actionable = false, removable = false, insert = false, testTransition = false, inlineValue = false;
  bool heading = false, useSharedHelp = false;
  const char *insertKey = "insert";
  Ticker ticker = Ticker::None;
  Row(const char *title) : title(title) {}
  Row(string title, string value = {}, string help = {}, bool disabled = false)
      : title(std::move(title)), value(std::move(value)), help(std::move(help)), disabled(disabled) {}
  void setPreview(Preview preview, bool dimAll = false) {
    help = std::move(preview.text);
    dimHelp = std::move(preview.dim);
    if (dimAll && !help.empty()) dimHelp.assign(1, {0, help.size()});
  }
};
using Rows = vector<Row>;
struct Popup {
  Key anchor = None;
  string title;
  Rows rows;
  int selected = 0;
  Hints hints;
  bool glyphs = false;
};
struct View {
  string title, subtitle;
  Rows rows;
  Hints hints = {};
  Scene scene = Scene::List;
  int background = -1;
  Strings keyboard = {};
  int column = 0;
  size_t cursor = 0;
  Strings credits = {};
  string prompt = {};
  Preview sharedHelp = {};
  Popup popup = {};
  Page page = Page::Default;
  string titleIcon = {};

  struct RowHelp {
    const string &help;
    const vector<DimSpan> &dimHelp;
  };
  RowHelp helpFor(const Row &row) const {
    if (!row.useSharedHelp) return {row.help, row.dimHelp};
    return {sharedHelp.text, row.disabled ? row.dimHelp : sharedHelp.dim};
  }

  bool hasPopup() const { return scene == Scene::Credits || popup.anchor != None; }
  bool closesPopup(Key key) const {
    if (!hasPopup()) return false;
    if (key == Back) return true;
    if (scene == Scene::Credits) return key == Triangle;
    if (popup.glyphs) return key == Select;
    return key == OK || key == popup.anchor;
  }
};
void configure(const Config &settings, const string &cwd);
void shutdownDisplay();
void showNotice(const View &view, int milliseconds);
void loading(const View &view);
bool waitDeviceFrames(int frames, bool allowBack);
string languageData(const string &code, bool firstLineOnly = false);
} // namespace r3
