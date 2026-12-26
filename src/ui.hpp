#pragma once
#include "platform.hpp"
#include <map>
#include <optional>

namespace r3 {
enum class InputMode { Normal, Glyphs, Title, Path };
using Input = std::optional<string>;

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
  string label(const string &key) const;
  void translate(string code);
  void apply(const Config &config);

  Key menu(Page page, View &view, int &selected, bool insertWhenEmpty = false);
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

  Hints editorHints(const string &action) const;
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
  void edit(const string &file);

  Key entryMenu(Page page, View view, int &selected, int first, int size, bool canAdd, bool modified);
  void launches();
  void appendAutoRows(Rows &rows) const;
  void editAuto(View &view, int &sel, Key key);
  void menus();
  void menuEntry(Entry &entry, bool modified);
  void paths(Entry &entry, Group group, bool modified = false);
  void arguments(Values &args, const string &path, bool modified);

  string deviceLabel(const string &path) const;
  bool prepareDevice(const string &path, bool browsing);
  void loadFailed(Read result, const string &path);
  string pathLabel(const string &path, const Values &args = {}) const;
  string pathHelp(const string &path) const;
  Input browse(const string &extension, const string &root = {});
  Input path(const string &current, Group group, Values &args, bool special = true);
  Input argument(const string &path);
};
} // namespace r3
