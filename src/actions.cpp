#include "actions.hpp"

namespace r3 {
Row UI::insertRow(string title, const char *key) {
  Row row(std::move(title));
  row.actionable = true;
  if (key) row.insertKey = key;
  else row.insert = true;
  return row;
}

void UI::markActions(Rows &rows, int first, int count, const char *insertKey) const {
  for (int i = first; i < first + count; ++i) {
    auto &row = rows[i];
    row.actionable = true;
    row.insertKey = insertKey;
    row.triangle = label(row.disabled ? "enable" : "disable");
  }
}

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

} // namespace r3
