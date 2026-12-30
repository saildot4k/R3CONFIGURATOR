#include "ui.hpp"
#include <algorithm>
#include <type_traits>

namespace r3 {
using std::to_string;
namespace {

Row insertRow(string title) {
  Row row(std::move(title));
  row.insert = row.actionable = true;
  return row;
}

bool exclusive(const string &s, bool freeAuto) {
  auto p = lower(s);
  if (freeAuto && (p == "osdsys" || p == "fastboot")) return false;
  return p == "cdrom" || p == "dvd" || p == "$credits" || p == "$hddchecker" ||
         p == "$cdvd" || p == "$cdvd_no_ps2logo" || p == "poweroff" || p == "osdsys" || p == "fastboot";
}

} // namespace

bool PathTarget::conflicts(const string &value) const {
  if (!slots) return false;
  const auto a = lower(trim(value));
  if (replacing > 1 && exclusive(a, freeAuto)) return true;
  for (const auto &slot : *slots) {
    if (slot.index == replacing || slot.path.text.empty()) continue;
    const auto b = lower(slot.path.text);
    if (exclusive(a, freeAuto) || exclusive(b, freeAuto)) return true;
    if (a == b && (a == "fastboot" || a == "osdmenu")) return true;
    if ((a == "osdsys" || a == "osdmenu") && (b == "osdsys" || b == "osdmenu")) return true;
  }
  return false;
}

namespace {
bool supportsArguments(const string &path) {
  const auto command = lower(trim(path));
  return command != "dvd" && command != "poweroff" && command != "osdsys";
}

bool showArguments(const Entry &entry) {
  // Keep any existing arguments accessible when the user changes the path.
  return !entry.args.empty() || entry.slots.size() != 1 || supportsArguments(entry.slots.front().path.text);
}

Strings argumentPaths(const Entry &entry, App app) {
  Strings paths;
  for (const auto &slot : entry.slots)
    if (app != App::MBR || !slot.path.off) paths.push_back(slot.path.text);
  return paths;
}

size_t appendArgs(Preview &preview, const Values &args, const string &prefix = {}, const char *separator = " ",
                  bool pathOff = false) {
  bool first = true;
  size_t enabled = 0;
  for (const auto &arg : args) {
    if (arg.text.empty()) continue;
    if (first) preview.text += prefix;
    preview.text += first ? " " : separator;
    preview.append(arg.text, pathOff || arg.off);
    if (!arg.off) ++enabled;
    first = false;
  }
  return enabled;
}

template<class T>
void renumber(vector<T> &rows) {
  int index = 1;
  for (auto &row : rows) row.index = index++;
}
} // namespace

Key UI::actionPopup(View &view, int selected, bool canMove, bool canAdd, bool canRemove, bool moving) {
  Rows choices;
  vector<Key> commands;
  auto add = [&](const string &name, Key command) {
    commands.push_back(command);
    choices.emplace_back(label(name));
  };
  if (canMove) add(moving ? "cancel_move" : "grab", moving ? Back : OK);
  if (canAdd && view.page == Page::MenuEntries && !freeBoot(app)) {
    add("add_entry", Select);
    add("insert_separator", InsertSeparator);
  } else if (canAdd) add(view.rows[selected].insertKey, Select);
  if (canRemove) add("remove", Square);
  int choice = popup(view, selected, Square, std::move(choices));
  view.popup = {};
  return choice < 0 ? None : commands[choice];
}

// Only adjacent swaps are allowed while holding a row. Reversing the steps
// restores the order and cursor without copying the entire configuration.
template<class Swap>
Key UI::rowActions(View &view, int &selected, int first, int size, bool canAdd, bool canRemove, Swap swapRows) {
  Key action = actionPopup(view, selected, size > 1, canAdd, canRemove, false);
  if (action != OK) return action;

  const int origin = selected;
  const string tag = "[" + t("menu_entries.grabbed_tag") + "] ";
  const string save = view.hints.start;
  auto step = [&](int delta) {
    int next = selected + delta;
    if (next < first || next >= first + size) return;
    swapRows(selected, next);
    selected = next;
  };
  while (true) {
    auto &title = view.rows[selected].title;
    title.insert(0, tag);
    view.hints = {label("confirm"), label("actions"), selected == origin ? save : label("save_config"),
                  {}, label("cancel")};
    Key key = waitKey(view, selected);
    if (key == Square) {
      key = actionPopup(view, selected, true, canAdd, canRemove, true);
      if (key == Square || key == Select || key == InsertSeparator) {
        title.erase(0, tag.size());
        return key;
      }
    }
    title.erase(0, tag.size());
    if (key == Up || key == Down) step(key == Up ? -1 : 1);
    else if (key == OK) return None;
    else if (key == Back) {
      while (selected != origin) step(selected < origin ? 1 : -1);
      return None;
    } else if (key == Start && !view.hints.start.empty() && !doc.path.empty()) {
      saving = true;
      return Back;
    }
  }
}

template<class T>
Key UI::entryMenu(Page page, View view, int &selected, int first, vector<T> &items, bool canAdd, bool modified,
                  bool irx) {
  const int size = items.size();
  view.hints = editorHints(label(bbl(app) && page == Page::Paths && !irx ? "enter" : "edit"));
  if (modified) view.hints.start = label("save_config");
  for (int i = first; i < first + size; ++i) {
    auto &row = view.rows[i];
    row.actionable = true;
    row.triangle = label(row.disabled ? "enable" : "disable");
  }
  Key key = menu(page, view, selected);
  return listActions(key, view, selected, first, items, canAdd, irx);
}

template<class T>
Key UI::listActions(Key key, View &view, int &selected, int first, vector<T> &items, bool canAdd, bool irx) {
  const int size = items.size();
  if (key == Select && !canAdd) return None;
  if (key != Square && key != L1 && key != R1) return key;
  int i = selected - first;
  if (i < 0 || i >= size) {
    if (key == Square && !size && canAdd && view.rows[selected].actionable)
      return actionPopup(view, selected, false, true, false, false);
    return None;
  }
  auto swapRows = [&](int a, int b) {
    auto &left = items[a - first], &right = items[b - first];
    std::swap(left, right);
    // Slot numbers belong to positions, including gaps in hand-written files.
    if constexpr (!std::is_same_v<T, Value>) std::swap(left.index, right.index);
    std::swap(view.rows[a], view.rows[b]);
    if constexpr (std::is_same_v<T, Slot>) {
      if (irx) {
        for (int row : {a, b}) {
          const auto &slot = items[row - first];
          view.rows[row].title = "E" + to_string(slot.index) + ": " + slotLabel(slot, {});
        }
      }
    }
  };
  if (key == Square) return rowActions(view, selected, first, size, canAdd, true, swapRows);
  int delta = key == L1 ? -1 : 1;
  if (i + delta >= 0 && i + delta < size) {
    swapRows(selected, selected + delta);
    selected += delta;
  }
  return None;
}

void UI::markActions(Rows &rows, int first, bool empty, const char *insertKey) const {
  for (int i = first; i < int(rows.size()); ++i) {
    auto &row = rows[i];
    row.actionable = true;
    row.insertKey = insertKey;
    if (!empty) row.triangle = label(row.disabled ? "enable" : "disable");
  }
}

int UI::appendArguments(Rows &rows, const Values &args) const {
  rows.emplace_back(t("menu_entries.arguments") + ":");
  rows.back().heading = true;
  const int first = rows.size();
  if (args.empty() || (args.size() == 1 && args.front().text.empty())) {
    rows.emplace_back(t("menu_entries.no_arguments"));
  } else {
    for (const auto &a : args) {
      rows.emplace_back(a.text.empty() ? t("common.empty") : a.text, "", argumentHelp(a.text), a.off);
      rows.back().ticker = Ticker::Title;
    }
  }
  markActions(rows, first, args.empty(), "insert_arg");
  return first;
}

void UI::argumentAction(Key k, Values &args, int &selected, int first, const Strings &paths) {
  const int index = selected - first;
  if (k == Square) {
    args.erase(args.begin() + index);
    selected = first + std::max(0, std::min(index, int(args.size()) - 1));
    return;
  }
  if (k != Select && k != OK && k != Triangle) return;
  Value *current = args.empty() ? nullptr : &args[index];
  // Both shared and per-slot arguments use the same video/compatibility editor.
  if (k == OK && current) {
    const auto eq = current->text.find('=');
    if (lower(trim(current->text.substr(0, eq))) == "-gsm") {
      auto mode = gsm(eq == string::npos ? "" : lower(trim(current->text.substr(eq + 1))));
      if (!mode) return;
      if (mode->empty()) current->off = true;
      else current->text = "-gsm=" + *mode;
      return;
    }
  }
  const ArgumentProfile profile(paths);
  const bool vacant = current && current->text.empty();
  if (k == Select || (k == OK && (!current || vacant || bbl(app)))) {
    const Value *editing = k == OK && !vacant ? current : nullptr;
    auto value = argument(paths.empty() ? "" : paths.front(), profile, args, editing);
    if (!value) return;
    if (vacant || editing) {
      current->text = *value;
      if (vacant) current->off = false;
    } else {
      const int pos = args.empty() ? 0 : index + 1;
      args.insert(args.begin() + pos, Value{*value});
      selected = first + pos;
    }
    if (profile.network(*value) && confirm(t("net.prompt"), *value)) networkSettings(profile, *value);
    return;
  }
  if (args.empty()) return;
  auto &arg = args[index];
  string value = arg.text;
  if (k == OK) {
    if (profile.network(value)) {
      Key choice = dialog(t("net.prompt"), value, {t("hint.yes"), {}, {}, label("edit"), label("back")});
      if (choice == OK) networkSettings(profile, value);
      if (choice != Triangle) return;
    }
    const string token = value.substr(0, value.find('=') + 1);
    if (profile.nhddl && (token == "-lang=" || token == "-probe_delay=" || token == "-autolaunch=" ||
                          token == "-neutrino=" || token == "-dvd=")) {
      auto param = nhddlParameter(token, value.substr(token.size()));
      if (!param) return;
      value = token + *param;
    } else {
      auto text = input(t("menu_entries.edit_argument_prompt"), value);
      if (!text || text->empty() || *text == value) return;
      value = *text;
    }
  }
  const bool enable = k == Triangle ? arg.off : !arg.off;
  if (enable && profile.conflicts(args, value, &arg)) {
    notice(t("path_picker.invalid_selection_title"), t("nhddl.conflict"));
    return;
  }
  arg.text = value;
  arg.off = !enable;
  if (enable && profile.network(value) && confirm(t("net.prompt"), value)) networkSettings(profile, value);
}

string UI::slotLabel(const Slot &slot, const Values &args) const {
  if (!slot.path.text.empty()) return pathLabel(slot.path.text, args);
  return t(slot.path.source.line == string::npos ? "common.not_set" : "common.empty");
}

Preview UI::argsPreview(const Values &args, const char *separator) const {
  Preview preview;
  if (!args.empty()) appendArgs(preview, args, t("menu_entries.args_preview"), separator);
  return preview;
}

string UI::argCountLabel(size_t count) const {
  return "(" + to_string(count) + " " + t(count == 1 ? "menu_entries.arg_one" : "menu_entries.arg_many") + ")";
}

void UI::showSlotArgs(Row &row, const Slot *slot) const {
  const size_t count = slot ? slot->args.size() : 0;
  row.value = argCountLabel(count);
  row.inlineValue = true;
  if (!slot || slot->path.text.empty() || !count) return;
  auto preview = argsPreview(slot->args);
  if (!preview.text.empty()) row.setPreview(std::move(preview), row.disabled);
}

void UI::editSlot(Entry &entry, int index, const string &button, const Entry &original) {
  auto &slot = entry.slots[index];
  const string title = (button == "AUTO" ? "AUTO - E" : "- E") + to_string(slot.index);
  int sel = 0;
  while (!saving) {
    auto hints = editorHints(label("edit"));
    if (!(entry == original)) hints.start = label("save_config");
    View view{title, entry.name, {}, hints};
    auto &file = view.rows.emplace_back(t("menu_entries.path") + ": " + slotLabel(slot, slot.args),
                                       "", "", entry.off || slot.path.off);
    auto preview = argsPreview(slot.args, " ");
    if (preview.text.empty()) file.help = pathHelp(slot.path.text, slot.args);
    else file.setPreview(std::move(preview), file.disabled);
    file.removable = true;
    file.ticker = Ticker::Title;
    file.triangle = label(file.disabled ? "enable" : "disable");
    const int argFirst = appendArguments(view.rows, slot.args);
    if (button != "AUTO") view.titleIcon = lower(button);
    Key key = menu(Page::SlotOptions, view, sel);
    if (key == Back) return;
    if (sel >= argFirst) {
      key = listActions(key, view, sel, argFirst, slot.args, true);
      if (key == Back) return;
      if (key != None) argumentAction(key, slot.args, sel, argFirst, {slot.path.text});
    } else if (key == OK) {
      editPath(entry, Group::Launch, index, false);
    } else if (key == Triangle) {
      if (entry.off) entry.enableOnly(slot.index);
      else slot.path.off = !slot.path.off;
    } else if (key == Square) {
      entry.slots.erase(entry.slots.begin() + index);
      if (button != "AUTO") renumber(entry.slots);
      return;
    }
  }
}

bool UI::editPath(Entry &entry, Group group, int index, bool insert) {
  auto &slots = entry.slots;
  const bool perSlot = bbl(app) && group != Group::IRX;
  Values args = perSlot ? (insert ? Values{} : slots[index].args) : entry.args;
  auto value = path(insert ? "" : slots[index].path.text, group, args, {&slots, insert ? 0 : slots[index].index});
  if (!value || value->empty()) return false;
  if (insert) {
    slots.insert(slots.begin() + index, Slot{0, {}});
    renumber(slots);
  }
  auto &slot = slots[index];
  if (slot.path.text.empty()) {
    if (entry.off && (perSlot || app == App::MBR || (group == Group::Menu && !freeBoot(app))))
      entry.enableOnly(slot.index);
    slot.path.off = false;
  }
  slot.path.text = *value;
  if (perSlot) slot.args = std::move(args);
  else entry.args = std::move(args);
  return true;
}

// OSDMenu paths are fallbacks for one shared argument list. Keep the two
// ranges independent so moving or deleting a row never crosses the heading.
void UI::sharedEntry(Entry &entry, const Section &section, bool modified) {
  const auto original = entry;
  const bool named = section.type == Group::Menu;
  const bool keyed = !named && section.button != "auto";
  const string title = named ? t("menu_entries.entry_index") + " " + to_string(entry.index)
                             : keyed ? "- " + label("launch_key") : label("auto");
  auto &slots = entry.slots;
  auto &args = entry.args;
  int sel = 0;
  while (!saving) {
    Rows rows;
    if (named) {
      const string name = entry.name.empty() ? t("menu_entries.none_set") : entry.name;
      rows.emplace_back(t("menu_entries.name") + " " + name, "", "", entry.disabled(app));
      rows.back().ticker = Ticker::Title;
    }
    const int pathFirst = rows.size();
    const bool canAdd = slots.size() < 4096 && std::none_of(slots.begin(), slots.end(), [](const Slot &slot) {
      return exclusive(slot.path.text, false);
    });
    int argFirst = -1;
    if (!named || !starts(entry.name, "$!")) {
      const auto preview = argsPreview(args);
      for (const auto &slot : slots) {
        rows.emplace_back(slotLabel(slot, args), "", pathHelp(slot.path.text, args), entry.off || slot.path.off);
        auto &row = rows.back();
        row.ticker = Ticker::Title;
        if (!preview.text.empty() && !slot.path.text.empty() && supportsArguments(slot.path.text))
          row.setPreview(preview, row.disabled);
      }
      if (slots.empty()) rows.emplace_back(t("menu_entries.no_paths"), "", t("path_picker.add_path_choose_device"));
      else if (slots.size() == 1 && slots.front().path.text.empty()) rows.back().title = t("menu_entries.no_paths");
      markActions(rows, pathFirst, slots.empty(), "insert_path");
      if (showArguments(entry)) argFirst = appendArguments(rows, args);
    }
    auto hints = editorHints(label("edit"));
    if (modified || !(entry == original)) hints.start = label("save_config");
    View view{title, "", std::move(rows), hints};
    if (keyed) view.titleIcon = lower(section.button);
    Key k = menu(named ? Page::MenuEntry : Page::Paths, view, sel);
    if (k == Back) return;
    if (sel < pathFirst) {
      if (k == OK) {
        auto name = input(t("menu_entries.entry_name_prompt"), entry.name, 79, InputMode::Glyphs);
        if (name && !name->empty()) entry.name = *name;
      }
      continue;
    }
    if (argFirst >= 0 && sel >= argFirst) {
      k = listActions(k, view, sel, argFirst, args, true);
      if (k == Back) return;
      if (k != None) argumentAction(k, args, sel, argFirst, argumentPaths(entry, app));
      continue;
    }
    k = listActions(k, view, sel, pathFirst, slots, canAdd);
    if (k == Back) return;
    int i = sel - pathFirst;
    if (k == Select || k == OK) {
      bool insert = slots.empty();
      if (k == Select && !slots.empty()) {
        // Reuse a vacant assignment before renumbering existing fallbacks.
        auto empty = std::find_if(slots.begin(), slots.end(), [](const Slot &slot) { return slot.path.text.empty(); });
        insert = empty == slots.end();
        i = insert ? i + 1 : int(empty - slots.begin());
      }
      if (editPath(entry, section.type, i, insert)) sel = pathFirst + i;
    } else if (k == Triangle && !slots.empty()) {
      if (entry.off) entry.enableOnly(slots[i].index);
      else slots[i].path.off = !slots[i].path.off;
    } else if (k == Square) {
      slots.erase(slots.begin() + i);
      renumber(slots);
      if (i && i == int(slots.size())) --sel;
    }
  }
}

void UI::paths(Entry &entry, const Section &section, bool modified) {
  if (app == App::MBR || app == App::OSD || app == App::HOSD) return sharedEntry(entry, section, modified);
  const Group group = section.type;
  const auto original = entry;
  bool irx = group == Group::IRX;
  bool perSlot = bbl(app) && !irx;
  bool fixed = freeBoot(app) && group == Group::Menu;
  bool hasName = perSlot || fixed;
  int limit = freeBoot(app) ? 3 : 10;
  auto &slots = entry.slots;
  int sel = 0;
  // Fixed FMCB/FHDB menu entries and keys with arguments still need their
  // editor. Empty launch keys go straight to the picker, even with blank slots.
  if (!fixed && (group != Group::Launch || entry.args.empty()) &&
      std::none_of(slots.begin(), slots.end(), [](const Slot &slot) {
        return !slot.path.text.empty() || !slot.args.empty();
      })) {
    if (!editPath(entry, group, 0, slots.empty())) return;
    if (freeBoot(app) && entry.off) entry.enableOnly(slots.front().index);
    sel = int(hasName);
  }
  while (true) {
    Rows rows;
    if (perSlot) {
      const auto name = entry.name.empty() ? t("common.name_not_defined") : entry.name;
      rows.emplace_back(t("menu_entries.name") + " " + name, "",
                        slots.empty() ? t("path_picker.add_path_choose_device") : "", entry.nameOff || entry.disabled(app));
    } else if (fixed) {
      rows.emplace_back(t("menu_entries.edit_name"), entry.name, "", entry.nameOff || entry.disabled(app));
    }
    for (auto &slot : slots) {
      const auto &args = perSlot ? slot.args : entry.args;
      string title = slotLabel(slot, args);
      if (irx) title = "E" + to_string(slot.index) + ": " + title;
      rows.emplace_back(title, "", irx ? t("menu_entries.irx_order_hint") : pathHelp(slot.path.text, args),
                        entry.off || slot.path.off);
      rows.back().ticker = Ticker::Title;
      if (perSlot) showSlotArgs(rows.back(), &slot);
    }
    bool canAdd = int(slots.size()) < limit && std::none_of(slots.begin(), slots.end(), [&](const Slot &slot) {
      return exclusive(slot.path.text, false);
    });
    if (fixed) {
      for (int i = slots.size(); i < limit; ++i) {
        rows.emplace_back(t("common.not_set"));
        rows.back().insert = canAdd;
      }
    } else if (slots.empty() && !perSlot) {
      rows.push_back(insertRow(t(freeBoot(app) ? "common.not_set" : "menu_entries.add_path")));
    }
    string title = irx ? t("menu_entries.edit_irx_entries") : label("paths");
    const bool keyed = group == Group::Launch && section.button != "auto";
    if (keyed) title = "- " + label("launch_key");
    bool changed = modified || !(entry == original);
    string subtitle = irx && slots.empty() ? t("menu_entries.irx_order_hint") : fixed ? entry.name : "";
    View view{title, subtitle, std::move(rows)};
    if (keyed) view.titleIcon = lower(section.button);
    Key k = entryMenu(Page::Paths, std::move(view), sel, int(hasName), slots, canAdd, changed, irx);
    if (k == Back) return;
    int i = sel - int(hasName);
    int size = slots.size();
    // A BBL launch key always has a Name row. With no slots it starts the
    // first path, so there is no separate selectable placeholder.
    if (perSlot && !size && k == OK) k = Select;
    if (i < 0 && k == OK) {
      auto name = input(t("menu_entries.entry_name_prompt"), entry.name, 64, perSlot ? InputMode::Normal : InputMode::Glyphs);
      if (name && (!name->empty() || perSlot)) entry.name = *name;
      continue;
    }
    bool add = canAdd && (k == Select || (k == OK && i >= size));
    if (!add && (i < 0 || i >= size)) continue;
    if (add || k == OK) {
      if (add) i = std::min(i + 1, size);
      if ((add || !perSlot) && !editPath(entry, group, i, add)) continue;
      sel = i + int(hasName);
      if (perSlot) editSlot(entry, i, section.button, original);
    } else if (k == Triangle) {
      if (entry.off) entry.enableOnly(slots[i].index);
      else slots[i].path.off = !slots[i].path.off;
    } else if (k == Square) {
      slots.erase(slots.begin() + i);
      renumber(slots);
    }
  }
}

// The timer is row zero. BBL also has a name row before its ten fixed slots.
void UI::appendAutoRows(Rows &rows) const {
  const auto entries = doc.config.entries(app, autoSection());
  const auto &entry = entries.front();
  if (bbl(app)) {
    rows.emplace_back(t("menu_entries.name"), entry.name.empty() ? t("common.not_set") : entry.name,
                      "", entry.nameOff || entry.disabled(app));
    rows.back().setPreview(launchPreview(entry));
  }
  for (int i = 1; i <= (bbl(app) ? 10 : 3); ++i) {
    auto slot = std::find_if(entry.slots.begin(), entry.slots.end(), [i](const Slot &s) { return s.index == i; });
    if (slot == entry.slots.end()) {
      rows.emplace_back(t("common.not_set"));
      if (bbl(app)) showSlotArgs(rows.back(), nullptr);
      continue;
    }
    const bool disabled = entry.off || slot->path.off;
    rows.emplace_back(slotLabel(*slot, slot->args), "", "", disabled);
    rows.back().ticker = Ticker::Title;
    if (!slot->path.text.empty()) rows.back().setPreview({rows.back().title, {}}, disabled);
    if (bbl(app)) showSlotArgs(rows.back(), &*slot);
    rows.back().triangle = label(rows.back().disabled ? "enable" : "disable");
    rows.back().actionable = true;
  }
}

void UI::editAuto(View &view, int &sel, Key key) {
  const auto section = autoSection();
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
  } else if (key == OK && freeBoot(app)) {
    Slot slot = current == slots.end() ? Slot{index, {}} : *current;
    auto value = path(slot.path.text, Group::Launch, slot.args, {&slots, index, true});
    if (!value || value->empty()) return;
    if (slot.path.text.empty()) slot.path.off = false;
    slot.path.text = *value;
    if (current == slots.end()) slots.push_back(slot);
    else *current = slot;
  } else if (key == OK) {
    const auto original = entry;
    const int pos = current - slots.begin();
    if (current == slots.end()) slots.push_back({index, {}});
    auto &slot = slots[pos];
    if (slot.path.text.empty() && slot.args.empty() && !editPath(entry, Group::Launch, pos, false)) return;
    editSlot(entry, pos, section.button, original);
  } else if (current != slots.end()) {
    const int first = 1 + int(bbl(app));
    const int count = bbl(app) ? 10 : 3;
    auto swapSlots = [&](int a, int b) {
      auto other = find(b - first + 1);
      if (other != slots.end()) other->index = current->index;
      current->index = b - first + 1;
      std::swap(view.rows[a], view.rows[b]);
    };
    if (key == Square)
      key = rowActions(view, sel, first, slots.size() > 1 ? count : 1, false, true, swapSlots);
    if (key == Square) {
      slots.erase(current);
    } else if (key == Triangle) {
      if (entry.off) entry.enableOnly(index);
      else current->path.off = !current->path.off;
    } else if (key == L1 || key == R1) {
      int delta = key == L1 ? -1 : 1;
      if (index + delta < 1 || index + delta > count) return;
      if (index + delta != 1 && exclusive(current->path.text, freeBoot(app))) return;
      swapSlots(sel, sel + delta);
      sel += delta;
    }
  } else return;
  std::sort(slots.begin(), slots.end(), [](const Slot &a, const Slot &b) { return a.index < b.index; });
  if (entries != doc.config.entries(app, section)) doc.config.replace(app, section, entries);
}

void UI::moveEsr(View &view, int &sel, const Fields &options, int first) {
  int order[] = {0, 1, 2};
  const int origin = sel;
  rowActions(view, sel, first, 3, false, false, [&](int a, int b) {
    std::swap(order[a - first], order[b - first]);
    std::swap(view.rows[a].value, view.rows[b].value);
    std::swap(view.rows[a].disabled, view.rows[b].disabled);
  });
  if (sel == origin) return;
  // Move all occurrences of each slot together, including disabled alternatives.
  for (auto &line : doc.config.lines) {
    for (int i = 0; i < 3; ++i) {
      if (order[i] == i || line.key != options[first + order[i]].key) continue;
      line.key = options[first + i].key;
      line.raw.clear();
      break;
    }
  }
}

Preview UI::launchPreview(const Entry &entry, string *summary, bool autoboot) const {
  const bool named = bbl(app) && !entry.nameOff && !entry.name.empty();
  if (summary) *summary = named ? entry.name : "";
  Preview help;
  size_t total = 0, enabled = 0;
  for (const auto &slot : entry.slots) {
    if (slot.path.text.empty()) continue;
    const auto label = pathLabel(slot.path.text, bbl(app) ? slot.args : entry.args);
    if (total) help.append(" → ", slot.path.off);
    help.append(label, slot.path.off);
    if (summary && !named && (!total || (!enabled && !slot.path.off))) *summary = label;
    appendArgs(help, slot.args, {}, " ", slot.path.off);
    ++total;
    if (!slot.path.off) ++enabled;
  }
  if (!total) return {};

  // OSDMenu and MBR share one argument list across all fallback paths.
  size_t argCount = 0;
  if (!entry.args.empty())
    argCount = appendArgs(help, entry.args, total > 1 ? " | " + t("menu_entries.args") : "");
  // A whole-key toggle preserves the individual path and argument flags.
  if (entry.off || !enabled) help.dim.assign(1, {0, help.text.size()});
  const size_t count = enabled ? enabled : total;
  if (summary && count > 1 && (autoboot || !bbl(app))) {
    const char *unit = autoboot ? "menu_entries.path_many" : "menu_entries.entry_many";
    if (autoboot && language == "pl" && count % 10 >= 2 && count % 10 <= 4 && count % 100 / 10 != 1)
      unit = "menu_entries.path_few";
    *summary = (named ? entry.name + " " : "") + "(" + to_string(count) + " " + t(unit) + ")";
    if (app == App::MBR) *summary += " " + argCountLabel(argCount);
  }
  return help;
}

void UI::launches() {
  auto keys = hotkeys(app);
  int sel = 0;
  while (true) {
    Rows rows;
    for (auto &key : keys) {
      auto entries = doc.config.entries(app, {Group::Launch, key});
      const auto &e = entries.front();
      string summary;
      auto help = launchPreview(e, &summary, key == "auto");
      if (app == App::MBR && !e.hasAssignments()) help.text = t("options_osdmbr.boot_" + key + ".desc");
      if (summary.empty()) summary = t("common.empty");
      rows.emplace_back(key == "auto" ? label("auto") + ": " + summary : summary, "", "", e.disabled(app));
      rows.back().setPreview(std::move(help));
      rows.back().ticker = Ticker::Title;
      rows.back().removable = e.hasAssignments();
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
    if (k == Square && view.rows[sel].removable) {
      doc.config.replace(app, section, {});
      continue;
    }
    auto entries = doc.config.entries(app, section);
    auto &e = entries.front();
    if (k == OK) paths(e, section);
    else if (k == Triangle && !view.rows[sel].triangle.empty()) e.toggle(app);
    else continue;
    if (entries != doc.config.entries(app, section)) doc.config.replace(app, section, entries);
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
      const bool hasPath = std::any_of(e.slots.begin(), e.slots.end(), [](const Slot &s) {
        return !s.path.text.empty();
      });
      if (!freeBoot(app) && starts(name, "$!")) name = name.substr(2) + " " + t("menu_entries.separator_suffix");
      else if (name.empty()) name = t(hasPath ? "common.name_not_defined" : "common.empty");
      else if (!hasPath) name = t("common.path_not_defined");
      rows.emplace_back(name, "", "", e.disabled(app));
      rows.back().setPreview(launchPreview(e));
    }
    const bool full = freeBoot(app) ? entries.size() >= 99 :
        std::count_if(entries.begin(), entries.end(), [&](const Entry &e) {
          return !e.disabled(app) && !e.name.empty();
        }) >= 200;
    bool canAdd = !full;
    if (entries.empty()) rows.push_back(insertRow(label("add_entry")));
    bool changed = entries != original;
    Key k = entryMenu(Page::MenuEntries, {t("menu_entries.edit_menu_entries"), doc.path, std::move(rows)},
                      sel, 0, entries, canAdd, changed);
    if (k == Back) break;
    if (canAdd && (k == Select || k == InsertSeparator || (k == OK && entries.empty()))) {
      const int pos = entries.empty() ? 0 : sel + 1;
      Entry draft;
      draft.index = pos + 1;
      if (freeBoot(app) || k == InsertSeparator) {
        const bool separator = k == InsertSeparator;
        auto name = input(t("menu_entries.entry_name_prompt"), "", separator ? 77 : 79, InputMode::Glyphs);
        if (!name || (!separator && name->empty())) continue;
        draft.name = separator && !starts(*name, "$!") ? "$!" + *name : *name;
      } else {
        paths(draft, section, changed);
        if (draft.name.empty() && draft.slots.empty() && draft.args.empty()) continue;
      }
      entries.insert(entries.begin() + pos, std::move(draft));
      renumber(entries);
      sel = pos;
    } else if (!entries.empty()) {
      auto &entry = entries[sel];
      if (k == OK) {
        if (!freeBoot(app) && starts(entry.name, "$!")) {
          auto text = input(t("menu_entries.entry_name_prompt"), entry.name.substr(2), 77, InputMode::Glyphs);
          if (text) entry.name = starts(*text, "$!") ? *text : "$!" + *text;
          continue;
        }
        const bool atLimit = !freeBoot(app) && full && (entry.disabled(app) || entry.name.empty());
        paths(entry, section, changed);
        // Defining the first path or a missing name can also enable an item.
        if (atLimit && !entry.disabled(app) && !entry.name.empty()) {
          entry.off = true;
          alert(t("menu_entries.limit"));
        }
      } else if (k == Triangle) {
        if (entry.disabled(app) && !freeBoot(app) && full) alert(t("menu_entries.limit"));
        else entry.toggle(app);
      } else if (k == Square) {
        entries.erase(entries.begin() + sel);
        renumber(entries);
      }
    }
  }
  if (entries != original) doc.config.replace(app, section, entries);
}
} // namespace r3
