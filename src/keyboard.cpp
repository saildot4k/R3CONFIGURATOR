#include "ui.hpp"
#include <algorithm>

namespace r3 {
using std::to_string;
namespace {
Strings layout(const string &name, bool caps, InputMode mode) {
  struct Layout { const char *name; Strings normal, shifted, title; };
  static const Layout layouts[] = {
    {"qwerty", { "1234567890-=", "qwertyuiop[]", "asdfghjkl;'\\", "zxcvbnm,./" },
      { "!@#$%^&*()_+", "QWERTYUIOP{}", "ASDFGHJKL:\"|", "ZXCVBNM<>?" },
      { "1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM" }},
    {"dvorak", { "1234567890[]", "',.pyfgcrl/=", "aoeuidhtns-\\", ";qjkxbmwvz" },
      { "!@#$%^&*(){}", "\"<>PYFGCRL?+", "AOEUIDHTNS_|", ":QJKXBMWVZ" },
      { "1234567890", "PYFGCRL", "AOEUIDHTNS", "QJKXBMWVZ" }},
    {"qwertz", { "1234567890-=", "qwertzuiop[]", "asdfghjkl;'\\", "yxcvbnm,./" },
      { "!@#$%^&*()_+", "QWERTZUIOP{}", "ASDFGHJKL:\"|", "YXCVBNM<>?" },
      { "1234567890", "QWERTZUIOP", "ASDFGHJKL", "YXCVBNM" }},
    {"azerty", { "1234567890-=", "azertyuiop[]", "qsdfghjklm;'", "wxcvbn\\,./" },
      { "!@#$%^&*()_+", "AZERTYUIOP{}", "QSDFGHJKLM:\"", "WXCVBN|<>?" },
      { "1234567890", "AZERTYUIOP", "QSDFGHJKLM", "WXCVBN" }},
    {"abnt", { "1234567890-=", "qwertyuiop[]", "asdfghjkl;'", "zxcvbnm,./\\" },
      { "!@#$%^&*()_+", "QWERTYUIOP{}", "ASDFGHJKL:\"", "ZXCVBNM<>?|" },
      { "1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM" }},
    {"abc", { "1234567890-=", "abcdefghij[]", "klmnopqrs;'\\", "tuvwxyz,./" },
      { "!@#$%^&*()_+", "ABCDEFGHIJ{}", "KLMNOPQRS:\"|", "TUVWXYZ<>?" },
      { "1234567890", "ABCDEFGHIJ", "KLMNOPQRS", "TUVWXYZ" }},
  };
  const auto *keys = &layouts[0];
  for (auto &l : layouts) if (name == l.name) keys = &l;
  if (mode == InputMode::Title) return keys->title;
  Strings rows = caps ? keys->shifted : keys->normal;
  if (mode == InputMode::Path)
    for (auto &row : rows) row.erase(std::remove(row.begin(), row.end(), caps ? '|' : '\\'), row.end());
  rows.emplace_back(" ");
  return rows;
}

size_t advanceCursor(const string &value, size_t pos, int direction) {
  if ((direction < 0 && !pos) || (direction > 0 && pos >= value.size())) return pos;
  do { pos += direction; } while (pos && pos < value.size() && (value[pos] & 0xc0) == 0x80);
  return pos;
}
} // namespace

void UI::glyphs(View &view, int selection, int limit) {
  const bool hdd = app == App::FreeHD || app == App::HOSD;
  auto tr = [&](const string &key) { return t("text_input.glyphs." + key); };
  auto &panel = view.popup;
  panel.anchor = Square;
  panel.glyphs = true;
  panel.hints = {tr("hint_insert"), tr("hint_page"), {}, {}, tr("hint_cancel")};
  for (int page = 0;; page = (page + 1) % 3) {
    panel.title = t("text_input.glyphs_key_label") + " " + to_string(page + 1) + "/3";
    panel.rows.clear();
    Strings tokens;
    auto line = [&](string code, string preview = {}, string desc = {}, string token = {}) {
      panel.rows.emplace_back(code, preview, desc, token.empty());
      tokens.push_back(token);
    };
    if (page == 0) {
      line(tr("header_manual"));
      line("BEL", "\a", tr("manual_insert_bel"), "\a");
      line(tr("header_colors"));
      for (int i = 0; i < 10; ++i) {
        string code = "c" + to_string(i);
        line(code, "", tr("desc_colors." + code), "\a" + code);
      }
      line(tr("footer_colors_sample"));
    } else if (page == 1) {
      static const char *symbols[] = {"↓|", "→|", "←", "→", "®", "®", "↑", "↓", "←", "→", "[↑]",
                                      "[↓]", "[←]", "[→]", "↻", "↕", "PS2", "S2", "■", "☀", "↕"};
      string profile = hdd ? "symbols_hddosd" : "symbols_ps2rom";
      line(tr("header_" + profile));
      for (int i = 0; i < (hdd ? 24 : 21); ++i) {
        string code = (i < 10 ? "o00" : "o0") + to_string(i);
        line(code, hdd ? "" : symbols[i], tr("desc_" + profile + "." + code), "\a" + code);
      }
      line(tr("footer_symbols_sample"));
    } else {
      line(tr("header_tunables"));
      for (string code : {"r#.##", "y+##", "y-##", "p##", "a###", "w#"}) {
        string token = "\a" + code.substr(0, code.find('#'));
        line(code, token, tr("desc_tunables." + code), token);
      }
    }
    panel.selected = 1;
    while (true) {
      Key k = waitKey(view, selection);
      if (k == Back || k == Select) return;
      if (k == Square) break;
      if (k == Up || k == Down) {
        do { panel.selected = wrap(panel.selected + (k == Down ? 1 : -1), tokens.size()); }
        while (tokens[panel.selected].empty());
      }
      if (k == L1 || k == R1) view.cursor = advanceCursor(view.subtitle, view.cursor, k == L1 ? -1 : 1);
      const string &token = tokens[panel.selected];
      if (k == OK && int(view.subtitle.size() + token.size()) <= limit) {
        view.subtitle.insert(view.cursor, token);
        view.cursor += token.size();
      }
    }
  }
}

Input UI::input(const string &title, string value, int limit, InputMode mode) {
  const bool titleId = mode == InputMode::Title;
  const string layoutName = settings.get("keyboard_layout");
  Hints hints{label("enter"), t("hint.erase"), t("hint.done"), titleId ? "" : t("hint.caps"),
              label("cancel"), t("hint.left"), mode == InputMode::Glyphs ? t("text_input.glyphs_key_label") : "",
              t("hint.right")};
  View keyboard{title, std::move(value), {}, hints, Scene::Keyboard, -1, layout(layoutName, false, mode)};
  string secret;
  const bool password = mode == InputMode::Password;
  if (password) secret.swap(keyboard.subtitle);
  auto &text = password ? secret : keyboard.subtitle;
  auto &cursor = keyboard.cursor;
  auto &keys = keyboard.keyboard;
  auto &x = keyboard.column;
  cursor = text.size();
  int y = 0, topColumn = 5, bottomColumn = 5;
  bool caps = false;
  while (!saving) {
    if (password) keyboard.subtitle.assign(text.size(), '*');
    switch (Key key = waitKey(keyboard, y)) {
    case Back: return {};
    case Start:
      if (int(text.size()) <= limit) return trim(text);
      break;
    case Up:
    case Down: {
      int column = x + (y == 3);
      if (y == 0 && key == Up) topColumn = column;
      if (y == 3 && key == Down) bottomColumn = column;
      if (y == 4) column = key == Down ? topColumn : bottomColumn;
      y = wrap(y + (key == Down ? 1 : -1), keys.size());
      x = std::clamp(column - (y == 3), 0, int(keys[y].size()) - 1);
      break;
    }
    case Left:
    case Right:
      x = wrap(x + (key == Right ? 1 : -1), keys[y].size());
      break;
    case Triangle:
      if (!titleId) {
        caps = !caps;
        keys = layout(layoutName, caps, mode);
        x = std::min(x, int(keys[y].size()) - 1);
      }
      break;
    case L1:
      cursor = cursor ? advanceCursor(text, cursor, -1) : text.size();
      break;
    case R1:
      cursor = cursor == text.size() ? 0 : advanceCursor(text, cursor, 1);
      break;
    case Square:
      if (cursor) {
        auto prev = advanceCursor(text, cursor, -1);
        text.erase(prev, cursor - prev);
        cursor = prev;
      }
      break;
    case OK:
      if (int(text.size()) < limit) {
        text.insert(cursor, 1, keys[y][x]);
        ++cursor;
      }
      break;
    case Select:
      if (mode == InputMode::Glyphs) {
        glyphs(keyboard, y, limit);
        keyboard.popup = {};
      }
      break;
    default: break;
    }
  }
  return {};
}
} // namespace r3
