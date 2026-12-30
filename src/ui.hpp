#pragma once
#include "platform.hpp"
#include <map>
#include <optional>

namespace r3 {
enum class InputMode { Normal, Glyphs, Title, Path, Password };
using Input = std::optional<string>;

struct ArgumentProfile {
  bool nhddl = false, dkwdrv = false, disc = false, patinfo = false;
  explicit ArgumentProfile(const Strings &paths);
  Strings nhddlPaths;
  bool conflicts(const Values &args, const string &value, const Value *editing = nullptr) const;
  bool network(const string &arg) const;
};

struct PathTarget {
  const vector<Slot> *slots = nullptr;
  int replacing = 0; // Zero inserts a new path.
  bool freeAuto = false;
  static bool exclusive(const string &path, bool freeAuto);
  static bool canInsert(const vector<Slot> &slots, size_t limit);
  bool conflicts(const string &value) const;
};

class UI {
public:
  explicit UI(Platform platform) : platform(std::move(platform)) {}
  void run();

private:
  Platform platform;
  Config settings;
  std::map<string, string> strings;
  string language;
  App app = App::Settings;
  Document doc;
  bool saving = false;

  static int wrap(int index, int count) { return (index % count + count) % count; }
  static int background(App id) { return int(id == App::GSM ? App::OSD : id); }
  string t(const string &key, const string &fallback = {}) const;
  string formatText(const string &key, const string &value) const;
  string colon() const { return language == "fr" ? " :" : ":"; }
  static bool polishFew(size_t n) { return n % 10 >= 2 && n % 10 <= 4 && n % 100 / 10 != 1; }
  string secondsUnit(int milliseconds) const;
  string label(const string &key) const;
  void translate(string code);
  void apply(const Config &config);

  Key waitKey(const View &view, int selection);
  Key waitForDialog(const View &view, int selection);
  Key menu(Page page, View &view, int &selected);
  int pick(Page page, const string &title, Rows rows, const string &subtitle = {}, int selected = 0);
  int popup(View &view, int selection, Key anchor, Rows choices);
  Key dialog(const string &title, const string &message, Hints hints, Page page = Page::Default);
  bool confirm(View &view, int selection);
  bool confirm(const string &title, const string &message = {});
  void alert(const string &title, const string &message = {}, Page page = Page::Default);
  void notice(const string &title, const string &message);
  void selectConfig();

  Input input(const string &title, string value = {}, int limit = 255, InputMode mode = InputMode::Normal);
  void glyphs(View &view, int selection, int limit);

  Hints editorHints(const string &action, bool modified = false) const;
  string choiceLabel(const string &name, const string &value) const;
  Row fieldRow(const Field &field, const string &prefix, bool menuLayout) const;
  bool hasPreset(const Field &field, bool menuLayout) const;
  bool applyPreset(const Fields &options, View &editor, int sel);
  Input editField(const Field &field, View &editor, int sel, Key key, bool menuLayout);
  Input digits(const Field &field, const string &value, View &view, int sel);
  Input gsm(string value);
  void titles();
  void fields(const Fields &options, const string &title);
  void categories();
  // Only a completed editing session should bypass the file and device pickers.
  bool edit(const string &file);

  static Row insertRow(string title, const char *key = nullptr);
  void markActions(Rows &rows, int first, int count, const char *insertKey) const;
  Key actionPopup(View &view, int selected, bool canMove, bool canAdd, bool canRemove, bool moving);
  template<class Swap>
  Key rowActions(View &view, int &selected, int first, int size, bool canAdd, bool canRemove, Swap swapRows);
  template<class T>
  Key entryMenu(Page page, View view, int &selected, int first, vector<T> &items, bool canAdd, bool modified,
                bool irx = false);
  template<class T>
  Key listActions(Key key, View &view, int &selected, int first, vector<T> &items, bool canAdd, bool irx = false);
  void launches();
  Section autoSection() const { return {Group::Launch, bbl(app) ? "AUTO" : "Auto"}; }
  Preview launchPreview(const Entry &entry, string *summary = nullptr, bool autoboot = false) const;
  void appendAutoRows(Rows &rows, const Entry &entry) const;
  void editAuto(View &view, int &sel, Key key, const Entry &original);
  void moveEsr(View &view, int &sel, const Fields &options, int first);
  void menus();
  void sharedEntry(Entry &entry, const Section &section, bool modified);
  void paths(Entry &entry, const Section &section, bool modified = false);
  bool editPath(Entry &entry, Group group, int index, bool insert);
  string slotLabel(const Slot &slot, const Values &args) const;
  Preview argsPreview(const Values &args, const char *separator = ", ") const;
  string argCountLabel(size_t count) const;
  void showSlotArgs(Row &row, const Slot *slot) const;
  void editSlot(Entry &entry, int index, const string &button, const Entry &original);
  int appendArguments(Rows &rows, const Values &args) const;
  void argumentAction(Key key, Values &args, int &selected, int first, const Strings &paths);

  string deviceLabel(const string &path) const;
  string bblDeviceHint() const;
  bool prepareDevice(const string &path, bool browsing);
  void loadFailed(Read result, const string &path);
  string pathLabel(const string &path, const Values &args = {}) const;
  string pathHelp(const string &path, const Values &args = {}) const;
  string argumentHelp(const string &value) const;
  Strings pathDevices() const;
  Input browse(const string &extension, const string &root, bool literal = false);
  Input path(const string &current, Group group, Values &args, PathTarget target = {});
  Input argument(const string &launchPath, const ArgumentProfile &profile, const Values &args,
                 const Value *editing = nullptr);
  Input nhddlParameter(const string &token, const string &current = {});
  void networkSettings(const ArgumentProfile &profile, const string &arg);
  void networkFields(const string &file);
};
} // namespace r3
