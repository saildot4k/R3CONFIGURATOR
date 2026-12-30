#pragma once
#include "ui.hpp"
#include <type_traits>

namespace r3 {
template<class T>
void renumber(vector<T> &rows) {
  int index = 1;
  for (auto &row : rows) row.index = index++;
}

// Adjacent swaps let Cancel retrace the move without copying the list.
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
  view.hints = editorHints(label(bbl(app) && page == Page::Paths && !irx ? "enter" : "edit"), modified);
  markActions(view.rows, first, items.size(), "insert");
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
          view.rows[row].title = "E" + std::to_string(slot.index) + ": " + slotLabel(slot, {});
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

} // namespace r3
