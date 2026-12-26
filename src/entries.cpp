#include "ui.hpp"
#include <algorithm>

namespace r3 {
using std::to_string;
namespace {

bool exclusive(const string &s, bool freeAuto) {
  auto p = lower(s);
  if (freeAuto && (p == "osdsys" || p == "fastboot")) return false;
  return p == "cdrom" || p == "dvd" || p == "$credits" || p == "$hddchecker" ||
         p == "$cdvd" || p == "$cdvd_no_ps2logo" || p == "poweroff" || p == "osdsys" || p == "fastboot";
}

bool conflicts(const vector<Slot> &slots, int replacing, const string &value, bool freeAuto) {
  const auto a = lower(value);
  for (const auto &slot : slots) {
    if (slot.index == replacing || slot.path.text.empty()) continue;
    const auto b = lower(slot.path.text);
    if (exclusive(a, freeAuto) || exclusive(b, freeAuto)) return true;
    if (freeAuto && ((a == "fastboot" && a == b) ||
        ((a == "osdsys" || a == "osdmenu") && (b == "osdsys" || b == "osdmenu")))) return true;
  }
  return false;
}

string commandFor(const Entry &entry) {
  return entry.slots.size() == 1 ? lower(entry.slots.front().path.text) : "";
}

bool showArguments(const Entry &entry) {
  // Keep any existing arguments accessible when the user changes the path.
  if (!entry.args.empty()) return true;
  auto command = commandFor(entry);
  return command != "dvd" && command != "poweroff" && command != "osdsys";
}

template<class T>
void moveRow(vector<T> &rows, int &selected, Key key) {
  int target = selected + (key == L1 ? -1 : 1);
  if (target < 0 || target >= int(rows.size())) return;
  std::swap(rows[selected], rows[target]);
  selected = target;
}

template<class T>
void renumber(vector<T> &rows) {
  int index = 1;
  for (auto &row : rows) row.index = index++;
}
} // namespace

Key UI::entryMenu(Page page, View view, int &selected, int first, int size, bool canAdd, bool modified) {
  bool empty = view.rows.empty() && canAdd;
  view.hints = editorHints(label(empty ? "insert" : "edit"));
  if (empty) view.hints.square = label("actions");
  if (modified) view.hints.start = label("save_config");
  for (int i = first; i < first + size; ++i) {
    auto &row = view.rows[i];
    row.actionable = true;
    row.triangle = label(row.disabled ? "enable" : "disable");
  }
  Key key = menu(page, view, selected, empty);
  if (key == Select && !canAdd) return None;
  if (key != Square) return key;
  int i = selected - first;
  if (!empty && (i < 0 || i >= size)) return None;
  Rows choices;
  vector<Key> commands;
  auto add = [&](string title, Key command) {
    choices.emplace_back(title);
    commands.push_back(command);
  };
  if (i > 0) add(label("grab") + " -1", L1);
  if (i + 1 < size) add(label("grab") + " +1", R1);
  if (canAdd) add(label("insert"), Select);
  if (!empty) add(label("remove"), Square);
  int choice = popup(view, selected, Square, std::move(choices));
  return choice < 0 ? None : commands[choice];
}

void UI::arguments(Values &args, const string &path, bool modified) {
  const auto original = args;
  int sel = 0;
  while (true) {
    Rows rows;
    for (auto &a : args) rows.emplace_back(a.text, "", a.text, a.off);
    Key k = entryMenu(Page::Arguments, {t("menu_entries.arguments"), pathLabel(path, args), std::move(rows)},
                      sel, 0, args.size(), true, modified || args != original);
    if (k == Back) return;
    if (k == Select) {
      auto val = argument(path);
      if (!val || val->empty()) continue;
      if (!args.empty()) ++sel;
      args.insert(args.begin() + sel, Value{*val});
    } else if (!args.empty()) {
      auto &arg = args[sel];
      if (k == OK) {
        auto val = input(t("menu_entries.edit_argument_prompt"), arg.text);
        if (val && !val->empty()) arg.text = *val;
      } else if (k == Triangle) arg.off = !arg.off;
      else if (k == Square && confirm(label("remove"), arg.text)) args.erase(args.begin() + sel);
      else if (k == L1 || k == R1) moveRow(args, sel, k);
    }
  }
}

void UI::paths(Entry &entry, Group group, bool modified) {
  const auto original = entry;
  bool irx = group == Group::IRX;
  bool perSlot = bbl(app) && !irx;
  bool fixed = freeBoot(app) && group == Group::Menu;
  bool hasName = perSlot || fixed;
  int limit = freeBoot(app) ? 3 : (irx || perSlot) ? 10 : 4096;
  auto &slots = entry.slots;
  int sel = 0;
  while (true) {
    Rows rows;
    if (hasName) rows.emplace_back(t("menu_entries.edit_name"), entry.name, "",
                                   entry.nameOff || entry.disabled(app));
    for (auto &slot : slots) {
      string title = pathLabel(slot.path.text, perSlot ? slot.args : entry.args);
      if (irx) title = "E" + to_string(slot.index) + ": " + title;
      rows.emplace_back(title, "", pathHelp(slot.path.text), entry.off || slot.path.off);
    }
    bool canAdd = int(slots.size()) < limit && std::none_of(slots.begin(), slots.end(), [&](const Slot &slot) {
      return exclusive(slot.path.text, false);
    });
    if (fixed || (perSlot && slots.empty())) {
      int count = fixed ? limit : 1;
      for (int i = slots.size(); i < count; ++i) {
        rows.emplace_back(t(fixed ? "common.not_set" : "common.empty"));
        rows.back().insert = canAdd;
      }
    }
    bool argsRow = app == App::MBR && (!slots.empty() || !entry.args.empty()) && showArguments(entry);
    if (argsRow) {
      string title = t(commandFor(entry) == "cdrom" ? "menu_entries.launch_disc_options" : "menu_entries.arguments");
      if (!entry.args.empty()) title += " (" + to_string(entry.args.size()) + ")";
      rows.emplace_back(title);
    }
    string title = irx ? t("menu_entries.edit_irx_entries") : label("paths");
    if (group == Group::Menu && !fixed) {
      title = t("menu_entries.paths_for_entry_title");
      auto pos = title.rfind("%s");
      if (pos != string::npos) title.replace(pos, 2, to_string(entry.index));
      pos = title.find("%s");
      if (pos != string::npos) title.replace(pos, 2, entry.name);
    }
    bool changed = modified || !(entry == original);
    Key k = entryMenu(Page::Paths, {title, hasName ? entry.name : "", std::move(rows)},
                      sel, int(hasName), slots.size(), canAdd, changed);
    if (k == Back) return;
    int i = sel - int(hasName);
    int size = slots.size();
    if (i < 0 && k == OK) {
      auto name = input(t("menu_entries.entry_name_prompt"), entry.name, 64, perSlot ? InputMode::Normal : InputMode::Glyphs);
      if (name && (!name->empty() || perSlot)) entry.name = *name;
      continue;
    }
    if (argsRow && k == OK && i == size) {
      arguments(entry.args, size ? slots.front().path.text : "", changed);
      continue;
    }
    bool add = canAdd && (k == Select || (k == OK && i >= size && !argsRow));
    if (!add && (i < 0 || i >= size)) continue;
    if (add || k == OK) {
      if (perSlot && !add) {
        int choice = pick(Page::SlotOptions, pathLabel(slots[i].path.text, slots[i].args),
                          {label("paths"), t("menu_entries.arguments")});
        if (choice < 0) continue;
        if (choice == 1) {
          arguments(slots[i].args, slots[i].path.text, changed);
          continue;
        }
      }
      Values args = perSlot ? (add ? Values{} : slots[i].args) : entry.args;
      auto value = path(add ? "" : slots[i].path.text, group, args);
      if (!value || value->empty()) continue;
      if (conflicts(slots, add ? 0 : slots[i].index, *value, false)) {
        alert(t("path_picker.invalid_selection_title"), t("path_picker.exclusive_path_warning"));
        continue;
      }
      if (add) {
        i = std::min(i + 1, size);
        slots.insert(slots.begin() + i, Slot{0, {}});
        renumber(slots);
        sel = i + int(hasName);
      }
      if (entry.off && (add || slots[i].path.text.empty()) && (perSlot || (group == Group::Menu && !fixed)))
        entry.enableOnly(slots[i].index);
      if (slots[i].path.text.empty()) slots[i].path.off = false;
      slots[i].path.text = *value;
      if (perSlot) slots[i].args = args;
      else entry.args = args;
    } else if (k == Triangle) {
      if (entry.off) entry.enableOnly(slots[i].index);
      else slots[i].path.off = !slots[i].path.off;
    } else if (k == Square && confirm(label("remove"), pathLabel(slots[i].path.text, perSlot ? slots[i].args : entry.args))) {
      slots.erase(slots.begin() + i);
      renumber(slots);
    } else if (k == L1 || k == R1) {
      moveRow(slots, i, k);
      sel = i + int(hasName);
      renumber(slots);
    }
  }
}

// The timer is row zero. BBL also has a name row before its ten fixed slots.
void UI::appendAutoRows(Rows &rows) const {
  const auto entries = doc.config.entries(app, {Group::Launch, bbl(app) ? "AUTO" : "Auto"});
  const auto &entry = entries.front();
  if (bbl(app)) rows.emplace_back(t("menu_entries.name"), entry.name.empty() ? t("common.not_set") : entry.name,
                                  "", entry.nameOff || entry.disabled(app));
  for (int i = 1; i <= (bbl(app) ? 10 : 3); ++i) {
    auto slot = std::find_if(entry.slots.begin(), entry.slots.end(), [i](const Slot &s) { return s.index == i; });
    if (slot == entry.slots.end()) {
      rows.emplace_back(t("common.not_set"));
      continue;
    }
    string title = slot->path.text.empty() ? t("common.empty") : pathLabel(slot->path.text, slot->args);
    rows.emplace_back(title, "", pathHelp(slot->path.text), entry.off || slot->path.off);
    rows.back().triangle = label(rows.back().disabled ? "enable" : "disable");
    rows.back().actionable = true;
  }
}

void UI::editAuto(View &view, int &sel, Key key) {
  Section section{Group::Launch, bbl(app) ? "AUTO" : "Auto"};
  auto entries = doc.config.entries(app, section);
  auto &entry = entries.front();
  auto &slots = entry.slots;
  const int index = sel - int(bbl(app));
  auto find = [&](int i) {
    return std::find_if(slots.begin(), slots.end(), [i](const Slot &s) { return s.index == i; });
  };
  auto current = find(index);
  if (!index) {
    if (key != OK) return;
    auto name = input(t("menu_entries.entry_name_prompt"), entry.name, 64);
    if (!name) return;
    entry.name = *name;
  } else if (key == OK) {
    Slot slot = current == slots.end() ? Slot{index, {}} : *current;
    int choice = 0;
    if (bbl(app) && (!slot.path.text.empty() || !slot.args.empty())) {
      choice = pick(Page::SlotOptions, pathLabel(slot.path.text, slot.args),
                    {label("paths"), t("menu_entries.arguments")});
      if (choice < 0) return;
    }
    if (choice == 1) arguments(slot.args, slot.path.text, false);
    else {
      auto value = path(slot.path.text, Group::Launch, slot.args);
      if (!value || value->empty()) return;
      if (conflicts(slots, index, *value, freeBoot(app)))
        return alert(t("path_picker.invalid_selection_title"), t("path_picker.exclusive_path_warning"));
      if (slot.path.text.empty()) {
        if (entry.off && bbl(app)) entry.enableOnly(index);
        slot.path.off = false;
      }
      slot.path.text = *value;
    }
    if (current == slots.end()) slots.push_back(slot);
    else *current = slot;
  } else if (current != slots.end()) {
    if (key == Square) {
      if (popup(view, sel, Square, {label("remove")}) != 0 ||
          !confirm(label("remove"), view.rows[sel].title)) return;
      slots.erase(current);
    } else if (key == Triangle) {
      if (entry.off) entry.enableOnly(index);
      else current->path.off = !current->path.off;
    } else if (key == L1 || key == R1) {
      int delta = key == L1 ? -1 : 1;
      if (index + delta < 1 || index + delta > (bbl(app) ? 10 : 3)) return;
      auto other = find(index + delta);
      if (other != slots.end()) other->index = index;
      current->index += delta;
      sel += delta;
    } else return;
  } else return;
  std::sort(slots.begin(), slots.end(), [](const Slot &a, const Slot &b) { return a.index < b.index; });
  if (entries != doc.config.entries(app, section)) doc.config.replace(app, section, entries);
}

void UI::launches() {
  auto keys = hotkeys(app);
  int sel = 0;
  while (true) {
    Rows rows;
    for (auto &key : keys) {
      auto entries = doc.config.entries(app, {Group::Launch, key});
      const auto &e = entries.front();
      string summary = e.name;
      if (summary.empty() && !e.slots.empty())
        summary = pathLabel(e.slots.front().path.text, bbl(app) ? e.slots.front().args : e.args);
      if (summary.empty()) summary = t("common.empty");
      rows.emplace_back(key == "auto" ? label("auto") + ": " + summary : summary, "", "", e.disabled(app));
      if (key != "auto") rows.back().icon = lower(key);
      if (!e.slots.empty() || !e.name.empty()) rows.back().triangle = label(e.disabled(app) ? "enable" : "disable");
      else if (app != App::MBR) rows.back().disabled = true;
    }
    bool mbr = app == App::MBR;
    View view{label("launch_keys"), mbr ? doc.path : "", std::move(rows), editorHints(label("enter")),
              mbr ? Scene::Editor : Scene::List};
    Key k = menu(Page::LaunchKeys, view, sel);
    if (k == Back) return;
    Section section{Group::Launch, keys[sel]};
    auto entries = doc.config.entries(app, section);
    auto &e = entries.front();
    if (k == OK) paths(e, Group::Launch);
    else if (k == Triangle && !view.rows[sel].triangle.empty()) e.toggle(app);
    else continue;
    if (entries != doc.config.entries(app, section)) doc.config.replace(app, section, entries);
  }
}

void UI::menuEntry(Entry &entry, bool modified) {
  if (freeBoot(app)) return paths(entry, Group::Menu, modified);
  const auto original = entry;
  int sel = 0;
  while (!saving) {
    const bool separator = starts(entry.name, "$!");
    const bool disc = commandFor(entry) == "cdrom";
    Rows rows = {t("menu_entries.edit_name")};
    if (!separator) {
      rows.emplace_back(label("paths"));
      if (showArguments(entry)) rows.emplace_back(t(disc ? "menu_entries.launch_disc_options" : "menu_entries.arguments"));
    }
    bool changed = modified || !(entry == original);
    auto hints = editorHints(label("edit"));
    if (changed) hints.start = label("save_config");
    string name = separator ? entry.name.substr(2) : entry.name;
    View view{t("menu_entries.entry_index") + " " + to_string(entry.index),
              t("menu_entries.name") + " " + name, std::move(rows), hints};
    auto count = [&](size_t n, const string &key) {
      return n ? to_string(n) + " " + t("menu_entries." + key) : t("menu_entries.none");
    };
    view.summary = t("menu_entries.paths") + " " + count(entry.slots.size(), "path_s") +
                   ", " + t("menu_entries.args") + " " + count(entry.args.size(), "arg_s");
    Key k = menu(Page::MenuEntry, view, sel);
    if (k == Back) return;
    if (k != OK) continue;
    if (sel == 0) {
      auto edited = input(t("menu_entries.entry_name_prompt"), entry.name, 79, InputMode::Glyphs);
      if (edited && !edited->empty()) entry.name = *edited;
    } else if (sel == 1) paths(entry, Group::Menu, changed);
    else arguments(entry.args, entry.slots.empty() ? "" : entry.slots.front().path.text, changed);
  }
}

void UI::menus() {
  Section section{Group::Menu};
  const auto original = doc.config.entries(app, section);
  auto entries = original;
  int sel = 0;
  while (true) {
    Rows rows;
    for (auto &e : entries) {
      string name = e.name;
      if (!freeBoot(app) && starts(name, "$!")) name = name.substr(2) + " " + t("menu_entries.separator_suffix");
      else if (name.empty()) name = t(e.slots.empty() ? "common.empty" : "common.name_not_defined");
      else if (e.slots.empty()) name = t("common.path_not_defined");
      rows.emplace_back(name, "",
          e.slots.empty() ? "" : pathLabel(e.slots.front().path.text, e.args), e.disabled(app));
    }
    const bool full = freeBoot(app) ? entries.size() >= 99 :
        std::count_if(entries.begin(), entries.end(), [&](const Entry &e) {
          return !e.disabled(app) && !e.name.empty();
        }) >= 200;
    bool canAdd = !full;
    bool changed = entries != original;
    Key k = entryMenu(Page::MenuEntries, {t("menu_entries.edit_menu_entries"), doc.path, std::move(rows)},
                      sel, 0, entries.size(), canAdd, changed);
    if (k == Back) break;
    if (canAdd && k == Select) {
      int type = freeBoot(app) ? 0 : pick(Page::InsertEntry, label("insert"),
                                         {label("add_entry"), label("insert_separator")});
      if (type < 0) continue;
      auto name = input(t("menu_entries.entry_name_prompt"), type ? "$!" : "", 79, InputMode::Glyphs);
      if (!name || name->empty()) continue;
      if (!entries.empty()) ++sel;
      Entry e;
      e.name = *name;
      entries.insert(entries.begin() + sel, e);
      renumber(entries);
    } else if (!entries.empty()) {
      auto &entry = entries[sel];
      if (k == OK) {
        const bool atLimit = !freeBoot(app) && full && (entry.disabled(app) || entry.name.empty());
        menuEntry(entry, changed);
        // Defining the first path or a missing name can also enable an item.
        if (atLimit && !entry.disabled(app) && !entry.name.empty()) {
          entry.off = true;
          alert(t("menu_entries.limit"));
        }
      } else if (k == Triangle) {
        if (entry.disabled(app) && !freeBoot(app) && full) alert(t("menu_entries.limit"));
        else entry.toggle(app);
      } else if (k == Square && confirm(label("remove"), entry.name)) {
        entries.erase(entries.begin() + sel);
        renumber(entries);
      } else if (k == L1 || k == R1) {
        moveRow(entries, sel, k);
        renumber(entries);
      }
    }
  }
  if (entries != original) doc.config.replace(app, section, entries);
}
} // namespace r3
