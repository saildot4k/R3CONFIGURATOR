#include "actions.hpp"
#include <algorithm>

namespace r3 {
using std::to_string;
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

} // namespace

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
    View view{title, entry.name, {}, editorHints(label("edit"), !(entry == original))};
    auto &file = view.rows.emplace_back(t("menu_entries.path") + colon() + " " + slotLabel(slot, slot.args),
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
      entry.togglePath(slot);
    } else if (key == Square) {
      entry.slots.erase(entry.slots.begin() + index);
      if (button != "AUTO") renumber(entry.slots);
      return;
    }
  }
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
    const bool canAdd = PathTarget::canInsert(slots, 4096);
    int argFirst = -1;
    Preview preview;
    if (!named || !starts(entry.name, "$!")) {
      preview = argsPreview(args);
      for (const auto &slot : slots) {
        auto &row = rows.emplace_back(slotLabel(slot, args), "", "", entry.off || slot.path.off);
        row.ticker = Ticker::Title;
        // All fallback paths share one preview. Only the dimming differs.
        row.useSharedHelp = !preview.text.empty() && !slot.path.text.empty() && supportsArguments(slot.path.text);
        if (!row.useSharedHelp) row.help = pathHelp(slot.path.text, args);
        else if (row.disabled) row.dimHelp.push_back({0, preview.text.size()});
      }
      if (slots.empty()) {
        rows.push_back(insertRow(t("menu_entries.no_paths"), "insert_path"));
        rows.back().help = t("path_picker.add_path_choose_device");
      } else if (slots.size() == 1 && slots.front().path.text.empty()) rows.back().title = t("menu_entries.no_paths");
      markActions(rows, pathFirst, slots.size(), "insert_path");
      if (showArguments(entry)) argFirst = appendArguments(rows, args);
    }
    View view{title, "", std::move(rows), editorHints(label("edit"), modified || !(entry == original))};
    view.sharedHelp = std::move(preview);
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
      entry.togglePath(slots[i]);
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
  // Empty launch keys and IRX lists open the picker directly. Keep a BBL
  // slot with arguments editable even if its path is blank.
  if (!fixed && std::none_of(slots.begin(), slots.end(), [](const Slot &slot) {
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
      if (irx) title = "E" + to_string(slot.index) + colon() + " " + title;
      rows.emplace_back(title, "", irx ? t("menu_entries.irx_order_hint") : pathHelp(slot.path.text, args),
                        entry.off || slot.path.off);
      rows.back().ticker = Ticker::Title;
      if (perSlot) showSlotArgs(rows.back(), &slot);
    }
    const bool canAdd = PathTarget::canInsert(slots, limit);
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
      entry.togglePath(slots[i]);
    } else if (k == Square) {
      slots.erase(slots.begin() + i);
      renumber(slots);
    }
  }
}

// The timer is row zero. BBL also has a name row before its ten fixed slots.
void UI::appendAutoRows(Rows &rows, const Entry &entry) const {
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

void UI::editAuto(View &view, int &sel, Key key, const Entry &original) {
  const auto section = autoSection();
  auto entry = original;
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
      entry.togglePath(*current);
    } else if (key == L1 || key == R1) {
      int delta = key == L1 ? -1 : 1;
      if (index + delta < 1 || index + delta > count) return;
      if (index + delta != 1 && PathTarget::exclusive(current->path.text, freeBoot(app))) return;
      swapSlots(sel, sel + delta);
      sel += delta;
    }
  } else return;
  std::sort(slots.begin(), slots.end(), [](const Slot &a, const Slot &b) { return a.index < b.index; });
  if (!(entry == original)) doc.config.replace(app, section, {entry});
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
    if (language == "pl" && polishFew(count))
      unit = autoboot ? "menu_entries.path_few" : "menu_entries.entry_few";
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
    const auto entries = doc.config.launchEntries(app, keys);
    rows.reserve(keys.size());
    for (size_t i = 0; i < keys.size(); ++i) {
      const auto &key = keys[i];
      const auto &e = entries[i];
      string summary;
      auto help = launchPreview(e, &summary, key == "auto");
      if (app == App::MBR && !e.hasAssignments()) help.text = t("options_osdmbr.boot_" + key + ".desc");
      if (summary.empty()) summary = t("common.empty");
      rows.emplace_back(key == "auto" ? label("auto") + colon() + " " + summary : summary, "", "", e.disabled(app));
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
    auto edited = entries[sel];
    if (k == OK) paths(edited, section);
    else if (k == Triangle && !view.rows[sel].triangle.empty()) edited.toggle(app);
    else continue;
    if (!(edited == entries[sel])) doc.config.replace(app, section, {edited});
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
