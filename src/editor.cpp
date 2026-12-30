#include "ui.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace r3 {
using std::to_string;
namespace {
bool isTimer(const Field &field) {
  return field.key == "pad_delay" || field.key == "KEY_READ_WAIT_TIME";
}

int numberValue(const Field &field, const string &value) {
  return std::clamp<long long>(std::atoll(value.c_str()), field.min, field.max);
}

int adjustment(Key key) {
  switch (key) {
  case Left: return -1;
  case Right: return 1;
  case L1: return -10;
  case R1: return 10;
  case L2: return -100;
  case R2: return 100;
  default: return 0;
  }
}

bool isLayoutField(const Field &field) {
  return field.kind == Number && field.key != "OSDSYS_num_displayed_items";
}

string optionPrefix(App app) {
  if (app == App::Settings) return "options_r3configurator.";
  if (bbl(app)) return "options_bbl.";
  if (app == App::MBR) return "options_osdmbr.";
  return "options_osdmenu.";
}
} // namespace

string UI::choiceLabel(const string &name, const string &value) const {
  if (value.empty()) return t("common.not_set");
  string prefix = name + ".enumDisplayMap.";
  return t(prefix + value, t(prefix + lower(value), value));
}

Input UI::digits(const Field &field, const string &value, View &view, int sel) {
  const bool color = field.kind == Color, rgb = app == App::Settings;
  const bool timer = isTimer(field);
  const int channels = color ? (rgb ? 3 : 4) : 1;
  const int places = color ? 3 : int(to_string(std::max(std::abs(field.min), field.max)).size());
  auto &row = view.rows[sel];
  int v[4] = {};
  if (color) {
    const int swatch = std::max(0, row.swatch);
    v[0] = swatch >> 16;
    v[1] = (swatch >> 8) & 255;
    v[2] = swatch & 255;
    v[3] = row.swatchAlpha;
  } else {
    v[0] = numberValue(field, value);
  }
  view.hints = {label("confirm"), color ? label("channel") : "", {}, {}, label("cancel")};
  row.testTransition = false;
  int pos = 0;
  while (true) {
    int channel = pos / places;
    row.value.clear();
    for (int i = 0; i < channels; ++i) {
      if (i) row.value += ' ';
      if (color) row.value += "RGBA"[i];
      else if (field.min < 0) row.value += v[i] < 0 ? '-' : ' ';
      if (i == channel) row.digit = int(row.value.size()) + pos % places;
      auto number = to_string(std::abs(v[i]));
      row.value += string(places - number.size(), '0') + number;
    }
    if (timer) {
      row.value.insert(places - 3, ".");
      if (pos >= places - 3) ++row.digit;
      row.value += " " + secondsUnit(v[0]);
    }
    char hex[64];
    if (color) {
      row.swatch = (v[0] << 16) | (v[1] << 8) | v[2];
      row.swatchAlpha = v[3];
      std::snprintf(hex, sizeof(hex), rgb ? "%02X%02X%02X" : "0x%02X,0x%02X,0x%02X,0x%02X",
                    unsigned(v[0]), unsigned(v[1]), unsigned(v[2]), unsigned(v[3]));
      if (rgb) {
        Config preview = doc.config;
        preview.set(field.key, hex);
        configure(preview, platform.cwd);
      }
    }
    Key k = waitKey(view, sel);
    if (k == Back) {
      if (rgb && color) configure(doc.config, platform.cwd);
      return {};
    }
    if (k == OK) return color ? string(hex) : to_string(v[0]);
    if (k == Left || k == Right) pos = wrap(pos + (k == Right ? 1 : -1), channels * places);
    if (color && k == Square) pos = wrap(pos + places, channels * places);
    if (k == Up || k == Down) {
      int step = k == Up ? 1 : -1;
      for (int i = pos % places + 1; i < places; ++i) step *= 10;
      int low = color ? 0 : field.min, high = color ? 255 : field.max;
      v[channel] = std::clamp(v[channel] + step, low, high);
    }
  }
}

Input UI::gsm(string value) {
  Strings modes = {"disabled", "fp1", "fp2", "1080ix1", "1080ix2", "1080ix3"};
  Strings labels = {"common.off", "egsm.video_240p", "egsm.video_480p", "egsm.video_1080i_1x",
                    "egsm.video_1080i_2x", "egsm.video_1080i_3x"};
  Rows rows;
  int mode = 0, compat = 0;
  for (int i = 0; i < 6; ++i) {
    rows.emplace_back(t(labels[i]), modes[i]);
    if (starts(value, modes[i])) mode = i;
  }
  mode = pick(Page::VideoMode, t("egsm.video_header"), std::move(rows), value, mode);
  if (mode < 0) return {};
  if (!mode) return string{};
  auto sep = value.find(':');
  if (sep != string::npos) compat = std::atoi(value.substr(sep + 1).c_str());
  compat = pick(Page::Compatibility, t("egsm.compat_header"), {t("egsm.compat_none"), t("egsm.compat_1"),
                t("egsm.compat_2"), t("egsm.compat_3")}, modes[mode], compat);
  if (compat < 0) return {};
  return modes[mode] + (compat ? ":" + to_string(compat) : "");
}

void UI::titles() {
  int sel = 0;
  auto &cfg = doc.config;
  while (true) {
    Rows rows = {{t("egsm.default_label"), t("common.off")}};
    Strings keys = {"default"};
    vector<size_t> sources = {string::npos};
    for (size_t i = 0; i < cfg.lines.size(); ++i) {
      const auto &l = cfg.lines[i];
      if (l.key == "default") {
        if (!l.hashes || sources[0] == string::npos) {
          rows[0] = {rows[0].title, l.value, "", l.hashes != 0};
          sources[0] = i;
        }
      } else if (!l.key.empty() && titleId(l.key) == l.key) {
        sources.push_back(i);
        keys.push_back(l.key);
        rows.emplace_back(l.key, l.value, "", l.hashes != 0);
      }
    }
    rows.front().dimValue = sources.front() == string::npos;
    auto hints = editorHints(label("edit"));
    hints.square = label("actions");
    for (size_t i = 0; i < rows.size(); ++i)
      if (sources[i] != string::npos) rows[i].triangle = label(rows[i].disabled ? "enable" : "disable");
    View editor{"eGSM", doc.path, std::move(rows), hints, Scene::Editor};
    Key k = menu(Page::GameTitles, editor, sel);
    if (k == Square) {
      Rows actions = {t("hint.add")};
      if (sel) actions.emplace_back(label("remove"));
      int action = popup(editor, sel, Square, std::move(actions));
      if (action < 0) continue;
      k = action ? Square : Select;
    }
    if (k == Back) return;
    string key = keys[sel];
    const size_t source = sources[sel];
    if (k == Square && sel) {
      cfg.lines.erase(cfg.lines.begin() + source);
      continue;
    }
    if (k == Triangle && source != string::npos)
      cfg.lines[source].update(editor.rows[sel].value, !editor.rows[sel].disabled);
    if (k == Select || k == OK) {
      if (k == Select) {
        auto text = input(t("egsm.title_id_prompt"), "", 11, InputMode::Title);
        if (!text) continue;
        key = titleId(*text);
        if (key.empty() || std::find(keys.begin(), keys.end(), key) != keys.end()) {
          alert(t("path_picker.invalid_selection_title"));
          continue;
        }
      }
      auto val = gsm(k == Select ? "" : editor.rows[sel].value);
      if (!val) continue;
      if (k == Select || source == string::npos) cfg.set(key, *val);
      else cfg.lines[source].update(*val, cfg.lines[source].hashes);
    }
  }
}

Row UI::fieldRow(const Field &field, const string &prefix, bool menuLayout) const {
  const auto &cfg = doc.config;
  const string value = cfg.get(field.key, field.initial);
  const string name = prefix + field.key;
  Row row{t(name + ".label", field.key), "",
          t(name + ".enumDescMap." + value, t(name + ".desc", field.key))};

  if (field.kind == Path || field.kind == Text) row.ticker = Ticker::Value;
  if (field.kind == Toggle) {
    const bool on = truth(value);
    row.value = t(on ? "common.on" : "common.off");
    row.dimValue = !on;
  } else if (field.kind == Path && !value.empty()) row.value = pathLabel(value);
  else if (isTimer(field)) {
    const int milliseconds = numberValue(field, value);
    char time[32];
    std::snprintf(time, sizeof(time), "%g", milliseconds / 1000.);
    row.value = string(time) + " " + secondsUnit(milliseconds);
  } else {
    row.value = choiceLabel(name, value);
    row.dimValue = field.key == "LOGO_DISPLAY" && value == "0";
  }

  if (field.kind == Color) {
    unsigned r, g, b, a = 128;
    const char *format = app == App::Settings ? "%2x%2x%2x" : "%x,%x,%x,%x";
    if (std::sscanf(value.c_str(), format, &r, &g, &b, &a) >= 3 && r < 256 && g < 256 && b < 256) {
      row.swatch = int((r << 16) | (g << 8) | b);
      row.swatchAlpha = std::min(a, 255u);
    }
  }
  row.testTransition = field.key == "scene_transition" || field.key == "scene_transition_frames";
  row.disabled = field.key == "scene_transition_frames" && cfg.get("scene_transition", "cut") == "cut";
  if (value != field.initial || hasPreset(field, menuLayout)) row.triangle = t("hint.reset");
  return row;
}

bool UI::hasPreset(const Field &field, bool menuLayout) const {
  return (app == App::Settings && field.kind == Color) || (menuLayout && isLayoutField(field));
}

bool UI::applyPreset(const Fields &options, View &editor, int sel) {
  bool colors = options[sel].kind == Color;
  Rows choices = colors ? Rows{label("default"), label("button_colors")}
                        : Rows{label("patched_defaults"), label("ps2_defaults")};
  int preset = popup(editor, sel, Triangle, std::move(choices));
  if (preset < 0) return false;

  auto &cfg = doc.config;
  for (const auto &field : options)
    if (colors ? field.kind == Color : isLayoutField(field)) cfg.set(field.key, field.initial);
  if (!preset) return true;
  if (colors) {
    cfg.set("cross", "365172");
    cfg.set("square", "AF4B6D");
    cfg.set("triangle", "358D4E");
    cfg.set("circle", "933624");
    cfg.set("selected", "365172");
  } else {
    cfg.set("OSDSYS_menu_x", "430");
    cfg.set("OSDSYS_enter_x", "-1");
  }
  return true;
}

Input UI::editField(const Field &field, View &editor, int sel, Key key, bool menuLayout) {
  if (key == Triangle) return field.initial;
  const int delta = adjustment(key);
  if (key != OK && !delta) return {};

  const string value = doc.config.get(field.key, field.initial);
  switch (field.kind) {
  case Toggle:
    return truth(value) ? "0" : "1";
  case Choice: {
    const auto &choices = field.choices;
    // An empty default adds an explicit unset position before the first choice.
    const int first = field.initial.empty() ? 1 : 0;
    const string current = lower(value);
    auto found = std::find_if(choices.begin(), choices.end(), [&](const string &v) { return lower(v) == current; });
    int index = found == choices.end() ? 0 : int(found - choices.begin()) + first;
    index = wrap(index + (delta < 0 ? -1 : 1), int(choices.size()) + first);
    return index < first ? string{} : choices[index - first];
  }
  case Number:
    if (delta) return to_string(std::clamp(numberValue(field, value) + delta * field.step, field.min, field.max));
    return digits(field, value, editor, sel);
  case Color:
    if (key == OK) return digits(field, value, editor, sel);
    break;
  case Path:
    if (key == OK) {
      Values unused;
      auto selected = path(value, Group::Menu, unused);
      if (selected && selected->size() > size_t(field.limit)) {
        alert(t("path_picker.invalid_selection_title"), t("path_picker.path_too_long") + " " + to_string(field.limit));
        return {};
      }
      return selected;
    }
    break;
  case Text:
    if (key == OK) return input(editor.rows[sel].title, value, field.limit,
                                menuLayout ? InputMode::Glyphs : InputMode::Normal);
    break;
  }
  return {};
}

void UI::fields(const Fields &options, const string &title) {
  int sel = 0;
  auto &cfg = doc.config;
  const bool autoBoot = std::any_of(options.begin(), options.end(), isTimer);
  const bool menuLayout = std::any_of(options.begin(), options.end(), [](const Field &field) {
    return field.key == "OSDSYS_menu_x";
  });
  const string prefix = optionPrefix(app);
  auto esr = std::find_if(options.begin(), options.end(), [](const Field &f) { return f.key == "ESR_Path_E1"; });
  const int firstEsr = esr - options.begin();
  while (true) {
    View editor{title, doc.path, {}, editorHints(label("edit")), Scene::Editor};
    auto &rows = editor.rows;
    rows.reserve(options.size());
    for (const auto &field : options) rows.push_back(fieldRow(field, prefix, menuLayout));
    if (esr != options.end()) {
      int filled = 0;
      for (int i = firstEsr; i < firstEsr + 3; ++i) {
        const Line *slot = nullptr;
        for (const auto &line : cfg.lines)
          if (line.key == options[i].key && (!slot || !line.hashes)) slot = &line;
        bool used = slot && !slot->value.empty();
        if (used) ++filled;
        rows[i].value = used ? pathLabel(slot->value) : t("common.not_set");
        rows[i].disabled = slot && slot->hashes;
      }
      for (int i = firstEsr; i < firstEsr + 3; ++i) rows[i].actionable = filled > 1;
    }
    vector<Entry> automatic;
    if (autoBoot) {
      automatic = cfg.entries(app, autoSection());
      appendAutoRows(rows, automatic.front());
    } else if (bbl(app)) rows.emplace_back(t("options_bbl._bbl_irx_entries.label"), "", t("options_bbl._bbl_irx_entries.desc"));

    Key key = menu(Page::Fields, editor, sel);
    if (key == Back) return;
    if (sel >= int(options.size())) {
      if (autoBoot) editAuto(editor, sel, key, automatic.front());
      else if (key == OK) {
        Section irx{Group::IRX};
        const auto original = cfg.entries(app, irx);
        auto entries = original;
        paths(entries.front(), irx);
        if (entries != original) cfg.replace(app, irx, entries);
      }
      continue;
    }

    const auto &field = options[sel];
    if (key == Square && sel >= firstEsr && rows[sel].actionable) {
      moveEsr(editor, sel, options, firstEsr);
      continue;
    }
    if (key == Triangle && rows[sel].triangle.empty()) continue;
    if (key == Triangle && hasPreset(field, menuLayout)) {
      if (!applyPreset(options, editor, sel)) continue;
    } else {
      auto next = editField(field, editor, sel, key, menuLayout);
      if (!next) continue;
      if (next->empty()) cfg.erase(field.key);
      else cfg.set(field.key, *next);
    }
    if (app == App::Settings) apply(cfg);
  }
}

void UI::categories() {
  if (app == App::GSM) return titles();
  auto groups = schema(app);
  if (app == App::Settings) return fields(groups.front(), t("main.main_settings"));
  string ns = freeBoot(app) ? "categories_freemcboot" : bbl(app) ? "categories_bbl" :
              app == App::MBR ? "categories_osdmbr" : "categories";
  Rows rows;
  int autoRow = -1;
  for (size_t i = 0; i < groups.size(); ++i) {
    if (std::any_of(groups[i].begin(), groups[i].end(), isTimer)) autoRow = int(i);
    rows.emplace_back(t(ns + "." + to_string(i + 1)));
  }
  bool keys = freeBoot(app) || bbl(app) || app == App::MBR;
  if (keys) rows.emplace_back(t(ns + "." + to_string(rows.size() + 1)));
  if (!bbl(app) && app != App::MBR) rows.emplace_back(t("menu_entries.edit_menu_entries"));
  int sel = 0;
  View categories{ns, doc.path, std::move(rows), {}, Scene::Editor};
  while (true) {
    if (autoRow >= 0) {
      auto &row = categories.rows[autoRow];
      row.ticker = Ticker::Value;
      const auto entries = doc.config.entries(app, autoSection());
      row.removable = entries.front().hasAssignments();
      row.setPreview(launchPreview(entries.front(), &row.value, true));
      row.disabled = !row.value.empty() && entries.front().disabled(app);
    }
    categories.hints = editorHints(label("enter"));
    Key k = menu(Page::Categories, categories, sel);
    if (k == Back) return;
    if (k == Square && sel == autoRow && categories.rows[sel].removable)
      doc.config.replace(app, autoSection(), {});
    if (k != OK) continue;
    if (sel < int(groups.size())) fields(groups[sel], categories.rows[sel].title);
    else if (sel == int(groups.size()) && keys) launches();
    else menus();
  }
}

bool UI::edit(const string &file) {
  if (!prepareDevice(file, false)) return false;
  auto result = doc.open(app, file);
  if (result != Read::Ok) {
    loadFailed(result, file);
    return false;
  }
  Config previous = settings;
  while (true) {
    categories();
    bool save = saving;
    saving = false;
    if (!save) {
      if (!doc.changed()) break;
      Key action = dialog(t("editor.leave_save_prompt"), file,
                          {label("save_config"), {}, {}, t("hint.discard"), label("cancel")}, Page::SaveDialog);
      if (action == Triangle) break;
      if (action != OK) continue;
    }
    string error = doc.save();
    if (!error.empty()) alert(t("editor.save_failed"), formatText(error, doc.path), Page::SaveDialog);
    else {
      if (app == App::Settings) previous = doc.config;
      notice(t("editor.saved"), file);
      if (!save) break;
    }
  }
  if (app == App::Settings) apply(previous);
  doc = {};
  return true;
}

} // namespace r3
