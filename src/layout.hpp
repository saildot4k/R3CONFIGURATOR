#pragma once
#include <algorithm>

namespace r3 {
// Drawing coordinates are relative to the centered 448-line plane. Extend
// the menu equally above and below it without moving the rotation axis.
struct MenuLayout {
  int offsetY, headerY, helperY, buttonsY;

  explicit MenuLayout(int height = 448)
      : offsetY((height - 448) / 2), headerY(28 - offsetY),
        helperY(376 + offsetY), buttonsY(407 + offsetY) {}

  struct List { int top, step, visible, first; };

  List list(bool editor, bool summary, int count, int selection) const {
    constexpr int gap = 10;
    const int top = headerY + (summary ? 90 : 50);
    const int step = editor ? 24 : 22;
    const int visible = std::max(1, (helperY - gap - top) / step);
    const int first = std::clamp(selection - (visible - 1) / 2, 0, std::max(0, count - visible));
    return {top, step, visible, first};
  }
};
} // namespace r3
