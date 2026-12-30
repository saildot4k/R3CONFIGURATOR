#include "ui.hpp"
#include <algorithm>
#include <cctype>

namespace r3 {

string UI::t(const string &key, const string &fallback) const {
  auto i = strings.find(key);
  return i == strings.end() ? (fallback.empty() ? key : fallback) : i->second;
}

string UI::label(const string &key) const { return t("menu_entries." + key + "_label"); }

string UI::formatText(const string &key, const string &value) const {
  string text = t(key);
  auto marker = text.find("%s");
  if (marker != string::npos) text.replace(marker, 2, value);
  return text;
}

string UI::secondsUnit(int milliseconds) const {
  if (milliseconds == 1000 || (language == "fr" && milliseconds < 2000)) return t("common.second");
  if (language == "pl" && milliseconds % 1000 == 0 && !polishFew(milliseconds / 1000))
    return t("common.seconds_many");
  return t("common.seconds");
}

Hints UI::editorHints(const string &action, bool modified) const {
  return {action, {}, modified || doc.changed() ? label("save_config") : "", {}, label("back")};
}

void UI::translate(string code) {
  if (std::find(languages.begin(), languages.end(), code) == languages.end()) code = "en";
  language = code;
  strings.clear();
  auto merge = [&](const string &data) {
    for (auto &l : Config::parse(data).lines)
      if (!l.hashes && !l.key.empty()) strings[std::move(l.key)] = std::move(l.value);
  };
  // These names belong to the target language, independent of the active translation.
  for (const auto &id : languages) {
    strings["options_r3configurator.default_language.enumDisplayMap." + id] =
        Config::parse(languageData(id, true)).get("language_name", id);
  }
  auto uppercaseLabel = [&](const string &field, const string &id) {
    string name = id;
    for (auto &c : name) c = std::toupper(static_cast<unsigned char>(c));
    strings["options_r3configurator." + field + ".enumDisplayMap." + id] = name;
  };
  for (const auto &layout : keyboardLayouts) uppercaseLabel("keyboard_layout", layout);
  for (const auto *mode : {"auto", "pal", "ntsc"}) uppercaseLabel("video_mode", mode);
  merge(languageData("en"));
  if (language != "en") merge(languageData(language));
  string overrideText;
  if (readFile(platform.cwd + "strings.lang", overrideText) == Read::Ok) merge(overrideText);
}

void UI::apply(const Config &config) {
  settings = config;
  configure(settings, platform.cwd);
  string code = config.get("default_language", "en");
  if (code != language) translate(code);
}

Key UI::menu(Page page, View &view, int &selected) {
  if (saving) return Back;
  view.page = page;
  if (view.scene != Scene::Main) view.background = background(app);
  if (view.hints.circle.empty()) view.hints = {label("enter"), {}, {}, {}, label("back")};
  int count = view.rows.size();
  selected = std::clamp(selected, 0, std::max(0, count - 1));
  const Hints base = view.hints;
  while (true) {
    view.hints = base;
    if (count) {
      const auto &row = view.rows[selected];
      if (view.scene == Scene::Main) view.background = row.logo;
      if (!row.triangle.empty()) view.hints.triangle = row.triangle;
      if (row.actionable) view.hints.square = label("actions");
      if (row.removable) view.hints.square = label("remove");
      if (row.testTransition) view.hints.square = t("editor.test_label");
      if (row.insert) view.hints.cross = label("insert");
    }
    auto key = waitKey(view, selected);
    if (key == Up || key == Down) {
      if (count) {
        do { selected = wrap(selected + (key == Down ? 1 : -1), count); }
        while (view.rows[selected].heading || (view.rows[selected].disabled &&
               (view.rows[selected].testTransition || page == Page::ArgumentPicker || page == Page::PathPicker)));
      }
    } else if (key == Start && !view.hints.start.empty() && !doc.path.empty()) {
      if (page == Page::NetworkFields) return Start;
      saving = true;
      return Back;
    } else if (count || key == Back || key == Select || key == Square || key == Triangle) return key;
  }
}

int UI::pick(Page page, const string &title, Rows rows, const string &subtitle, int selected) {
  View view{title, subtitle, std::move(rows)};
  while (true) {
    auto k = menu(page, view, selected);
    if (k == Back) return -1;
    if (k == OK) return selected;
  }
}

int UI::popup(View &view, int selection, Key anchor, Rows choices) {
  if (choices.empty() || saving) return -1;
  view.background = background(app);
  auto &panel = view.popup;
  panel.anchor = anchor;
  panel.rows = std::move(choices);
  panel.selected = 0;
  panel.hints = {label("enter"), anchor == Square ? label("actions") : "", {},
                 anchor == Triangle ? t("hint.reset") : "", label("cancel")};
  while (true) {
    Key key = waitKey(view, selection);
    if (key == OK) return panel.selected;
    if (key == Back || key == anchor) return -1;
    if (key == Up || key == Down)
      panel.selected = wrap(panel.selected + (key == Up ? -1 : 1), panel.rows.size());
  }
}

Key UI::waitForDialog(const View &view, int selection) {
  while (true) {
    Key key = waitKey(view, selection);
    if (key == OK || key == Back || (key == Triangle && !view.hints.triangle.empty())) return key;
  }
}

Key UI::dialog(const string &title, const string &message, Hints hints, Page page) {
  View view{title, message, {}, hints, Scene::Dialog, background(app)};
  view.page = page;
  return waitForDialog(view, 0);
}

bool UI::confirm(View &view, int selection) {
  view.hints = {t("hint.yes"), {}, {}, {}, t("hint.no")};
  return waitForDialog(view, selection) == OK;
}

bool UI::confirm(const string &title, const string &message) {
  View view{title, message, {}, {}, Scene::Dialog, background(app)};
  return confirm(view, 0);
}

void UI::alert(const string &title, const string &message, Page page) {
  dialog(title, message, {label("confirm"), {}, {}, {}, label("back")}, page);
}

void UI::notice(const string &title, const string &message) {
  View view{title, message, {}, {}, Scene::Dialog, background(app)};
  view.page = Page::Notice;
  showNotice(view, 2000);
}

string UI::bblDeviceHint() const {
  if (!bbl(app)) return {};
  string help = t("path_picker.bbl_build_device_hint");
  auto marker = help.find("PS?BBL");
  if (marker != string::npos) help.replace(marker, 6, app == App::PSX ? "PSXBBL" : "PS2BBL");
  return help;
}

void UI::selectConfig() {
  const App target = app;
  int source = 0;
  while (true) {
    Strings files;
    Rows devices;
    const CardSlots cards;
    for (const auto &file : locations(target, platform.cwd, platform.psx, platform.hdd)) {
      if (!cards.allows(file)) continue;
      if ((starts(platform.cwd, "usb0:") && (starts(file, "usb1:") || starts(file, "mass1:"))) ||
          (starts(platform.cwd, "usb1:") && (starts(file, "usb0:") || starts(file, "mass:")))) continue;
      files.push_back(file);
      devices.emplace_back(deviceLabel(file));
    }
    if (files.empty()) return notice(t("main.which_device"), t("path_picker.no_devices"));
    bool single = files.size() == 1;
    if (single) source = 0;
    else {
      source = pick(Page::ConfigDevice, t("main.which_device"), std::move(devices), bblDeviceHint(), source);
      if (source < 0) return;
    }
    const string &file = files[source];
    if (freeBoot(target)) {
      if (edit(file)) return;
    } else if (bbl(target)) {
      // Keep the INI browser rooted on the selected device.
      View choices{t("main.which_file"), "", {file, t("main.select_config_browse_ini")},
                   {t("hint.load"), {}, {}, {}, label("back")}};
      choices.rows.front().ticker = Ticker::Title;
      int sel = 0;
      while (true) {
        Key key = menu(Page::ConfigFile, choices, sel);
        if (key == Back) break;
        if (key != OK) continue;
        Input chosen;
        if (sel) {
          string root = file.substr(0, file.find(':') + 1);
          if (!starts(root, "hdd")) root += "/";
          chosen = browse(".ini", root);
          if (!chosen) continue;
        }
        if (edit(chosen ? *chosen : file)) return;
        break;
      }
    } else {
      const string folder = file.substr(0, file.rfind('/') + 1);
      Rows choices = {t(target == App::MBR ? "main.select_config_osdmbr_cnf" : "main.select_config_osdmenu_cnf"),
                      t("main.select_config_osdgsm_cnf")};
      int sel = 0;
      while ((sel = pick(Page::ConfigFile, t("main.which_file"), choices, "", sel)) >= 0) {
        app = sel ? App::GSM : target;
        const bool completed = edit(sel ? folder + "OSDGSM.CNF" : file);
        app = target;
        if (completed) return;
      }
    }
    if (single) return;
  }
}

void UI::run() {
  const string settingsFile = locations(App::Settings, platform.cwd, platform.psx, platform.hdd).front();
  {
    Document startup;
    if (startup.open(App::Settings, settingsFile) == Read::Ok) apply(startup.config);
    else apply(Config::defaults(App::Settings));
  }
  int sel = 0;
  while (true) {
    Rows rows;
    vector<App> ids;
    for (const auto &launcher : launchers) {
      const auto id = launcher.app;
      const string name = launcher.name;
      if (!truth(settings.get("show_" + name, "1"))) continue;
      if (!platform.psx && id == App::PSX) continue;
      if (!platform.hdd && (id == App::FreeHD || id == App::HOSD || id == App::MBR)) continue;
      string version = freeBoot(id) ? "v1.966" : bbl(id) ? "v2.0.0" : "v1.4.0";
      rows.emplace_back(t("main.main_" + name + (bbl(id) ? "_mc" : "")), "", version);
      rows.back().logo = background(id);
      ids.push_back(id);
    }
    Hints hints{rows.empty() ? "" : label("enter"), t("main.main_settings"), {}, t("main.main_credits"), t("hint.exit")};
    View main{t("main.main_title"), t("main.main_sub"), std::move(rows), hints, Scene::Main};
    Key k = menu(Page::Main, main, sel);
    app = ids.empty() ? App::Settings : ids[sel];
    if (k == Back) {
      main.scene = Scene::Exit;
      main.prompt = t("main.main_exit_prompt");
      if (confirm(main, sel)) return;
    } else if (k == Triangle) {
      View credits{main.title, main.subtitle, std::move(main.rows),
                   {{}, {}, {}, t("main.main_credits"), label("cancel")}, Scene::Credits, background(app)};
      credits.credits = {t("main.main_credits_built_using"), "-PS2SDK / gsKit / FreeType",
        t("main.main_credits_thanks_to"), "-pcm720", "-R3Z3N", "-Berion", "-GhostTownUS",
        t("main.main_credits_translators"), "-ViZoR: " + t("main.main_credits_language_spanish"),
        "-nuno: " + t("main.main_credits_language_portuguese")};
      Key dismiss;
      do { dismiss = waitKey(credits, sel); } while (dismiss != Back && dismiss != Triangle);
    } else if (k == Square) {
      app = App::Settings;
      edit(settingsFile);
    } else if (k == OK) {
      selectConfig();
    }
  }
}
} // namespace r3
