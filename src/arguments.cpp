#include "ui.hpp"
#include <algorithm>
#include <string_view>

namespace r3 {
namespace {
// Only the token is written to the configuration. Examples belong to the picker.
enum class Preset { Gsm, Dev9, Patinfo, GameId, PsxMode, NoFlags, Disc, Devices, Timing, Video, Launch, Dkwdrv };
struct Argument {
  Preset group;
  const char *token;
  const char *help;
  const char *example = "";
  const char *detail = "";

  bool matches(std::string_view value) const {
    const std::string_view key(token);
    return key.back() == '=' ? value.substr(0, key.size()) == key : value == key;
  }
};

constexpr Argument presets[] = {
  {Preset::Gsm, "-gsm=", "arg_presets.gsm", "v:c"},
  {Preset::Dev9, "-dev9=NICHDD", "arg_presets.dev9_nichdd"},
  {Preset::Dev9, "-dev9=NIC", "arg_presets.dev9_nic"},
  {Preset::Patinfo, "-patinfo", "arg_presets.patinfo"},
  {Preset::PsxMode, "-psxmode", "arg_presets.psxmode"},
  {Preset::NoFlags, "-noflags", "arg_presets.noflags"},
  {Preset::GameId, "-appid", "options_osdmenu.app_gameid.desc"},
  {Preset::GameId, "-titleid=", "arg_presets.titleid", "XXXX_XXX.XX"},
  {Preset::Disc, "-nologo", "cdrom_options.nologo.desc"},
  {Preset::Disc, "-nogameid", "cdrom_options.nogameid.desc"},
  {Preset::Disc, "-dkwdrv", "cdrom_options.dkwdrv.desc"},
  {Preset::Disc, "-dkwdrv=", "options_osdmenu.path_DKWDRV_ELF.desc", "<path>"},
  {Preset::Disc, "-ps1fast", "cdrom_options.ps1fast.desc"},
  {Preset::Disc, "-ps1smooth", "cdrom_options.ps1smooth.desc"},
  {Preset::Disc, "-ps1vneg", "cdrom_options.ps1vneg.desc"},
  {Preset::Devices, "-device=usb", "nhddl.scan", "", "USB"},
  {Preset::Devices, "-device=mx4sio", "nhddl.scan", "", "MX4SIO"},
  {Preset::Devices, "-device=mmce", "nhddl.scan", "", "MMCE"},
  {Preset::Devices, "-device=ilink", "nhddl.scan", "", "iLink"},
  {Preset::Devices, "-device=ata", "nhddl.scan", "", "ATA (exFAT)"},
  {Preset::Devices, "-device=hdl", "nhddl.hdl"},
  {Preset::Devices, "-device=dvr", "nhddl.dvr"},
  {Preset::Devices, "-device=udpfs", "nhddl.udpfs"},
  {Preset::Devices, "-device=smb", "nhddl.smb"},
  {Preset::Devices, "-device=nfs", "nhddl.nfs"},
  {Preset::Timing, "-probe_delay=", "nhddl.probe", "N"},
  {Preset::Timing, "-autolaunch=", "nhddl.autolaunch", "N"},
  {Preset::Video, "-video=480i", "arg_presets.video", "", "480i (NTSC)"},
  {Preset::Video, "-video=576i", "arg_presets.video", "", "576i (PAL)"},
  {Preset::Video, "-video=480p", "arg_presets.video", "", "480p"},
  {Preset::Video, "-video=576p", "arg_presets.video", "", "576p"},
  {Preset::Video, "-video=720p", "nhddl.hd"},
  {Preset::Video, "-widescreen", "nhddl.widescreen"},
  {Preset::Video, "-folder_view", "nhddl.folder"},
  {Preset::Video, "-lang=", "nhddl.language"},
  {Preset::Launch, "-neutrino=", "nhddl.neutrino", "<path>"},
  {Preset::Launch, "-dvd=", "nhddl.dvd", "<path>"},
  {Preset::Launch, "-noinit", "nhddl.noinit"},
  {Preset::Launch, "-reset", "nhddl.reset"},
  {Preset::Dkwdrv, "-cdboot", "arg_presets.cdboot"},
};

bool apaPath(const string &p) {
  if (p.size() < 6 || p[3] < '0' || p[3] > '9' || p[4] != ':') return false;
  if (starts(p, "pfs")) return p[5] == '/';
  if (!starts(p, "hdd")) return false;
  const auto sep = p.find_first_of(":/", 5);
  return sep != string::npos && sep > 5 &&
         (p[sep] == '/' || p.compare(sep, 5, ":pfs:") == 0 || p.substr(sep) == ":patinfo");
}

// Several devices can coexist. Other preset families share one slot per key.
string argumentKey(const string &text) {
  auto eq = text.find('=');
  string key = lower(trim(text.substr(0, eq)));
  if (key == "-device" && eq != string::npos) key += "=" + lower(trim(text.substr(eq + 1)));
  return key;
}

} // namespace

ArgumentProfile::ArgumentProfile(const Strings &paths) {
  bool allApa = true, any = false;
  for (const auto &value : paths) {
    const string p = lower(trim(value));
    if (p.empty()) continue;
    any = true;
    dkwdrv |= endsIgnoreCase(p, "dkwdrv.elf");
    if (endsIgnoreCase(p, "nhddl.elf")) nhddlPaths.push_back(trim(value));
    disc |= p == "cdrom" || p == "$cdvd" || p == "$cdvd_no_ps2logo";
    allApa &= apaPath(p);
  }
  patinfo = any && allApa;
  nhddl = !dkwdrv && !nhddlPaths.empty();
}

bool ArgumentProfile::network(const string &arg) const {
  return nhddl && (arg == "-device=udpfs" || arg == "-device=smb" || arg == "-device=nfs");
}

bool ArgumentProfile::conflicts(const Values &args, const string &value, const Value *editing) const {
  if (!nhddl) return false;
  const string key = argumentKey(value);
  if (!starts(key, "-device=") && key != "-video" && key != "-widescreen") return false;
  const bool forcesWidescreen = key == "-video" && lower(trim(value)) == "-video=720p";
  for (const auto &arg : args) {
    if (&arg == editing || arg.off) continue;
    const string other = argumentKey(arg.text);
    // NHDDL forces 16:9 at 720p, regardless of the order of the arguments.
    if ((key == "-widescreen" && lower(trim(arg.text)) == "-video=720p") ||
        (forcesWidescreen && other == "-widescreen")) return true;
    if (key == other || (key == "-device=smb" && other == "-device=nfs") ||
                        (key == "-device=nfs" && other == "-device=smb")) return true;
  }
  return false;
}

int UI::appendArguments(Rows &rows, const Values &args) const {
  rows.emplace_back(t("menu_entries.arguments") + colon());
  rows.back().heading = true;
  const int first = rows.size();
  if (args.empty() || (args.size() == 1 && args.front().text.empty())) {
    rows.push_back(insertRow(t("menu_entries.no_arguments"), "insert_arg"));
  } else {
    for (const auto &a : args) {
      rows.emplace_back(a.text.empty() ? t("common.empty") : a.text, "", argumentHelp(a.text), a.off);
      rows.back().ticker = Ticker::Title;
    }
  }
  markActions(rows, first, args.size(), "insert_arg");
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

string UI::argumentHelp(const string &value) const {
  for (const auto &preset : presets) {
    if (!preset.matches(value)) continue;
    return formatText(preset.help, preset.detail);
  }
  return value;
}

Input UI::nhddlParameter(const string &token, const string &current) {
  if (token == "-lang=") {
    // Reuse the localized names, retaining codes from custom NHDDL builds.
    Strings codes = languages;
    if (!current.empty() && std::find(codes.begin(), codes.end(), current) == codes.end())
      codes.push_back(current);
    int selected = 0;
    Rows rows;
    for (const auto &code : codes) {
      if (code == current) selected = rows.size();
      rows.emplace_back(choiceLabel("options_r3configurator.default_language", code),
                        token + code, argumentHelp(token));
    }
    int i = pick(Page::Default, t("main.main_select_language"), std::move(rows), "NHDDL", selected);
    if (i >= 0) return codes[i];
    return {};
  }
  if (token == "-probe_delay=" || token == "-autolaunch=") {
    const bool probe = token == "-probe_delay=";
    const int choices[] = {0, 3, 5, 10, 15, probe ? 20 : 30};
    int selected = 0;
    Rows rows;
    for (int n : choices) {
      string value = std::to_string(n);
      if (value == current) selected = rows.size();
      rows.emplace_back(value + " " + secondsUnit(n * 1000), "", argumentHelp(token));
    }
    int i = pick(Page::Default, token + "N", std::move(rows), "", selected);
    if (i >= 0) return std::to_string(choices[i]);
    return {};
  }

  const auto roots = pathDevices();
  Rows rows = {t("path_picker.enter_path_manually")};
  for (const auto &root : roots) rows.emplace_back(deviceLabel(root), "", argumentHelp(token));
  int selected = 0;
  while (true) {
    selected = pick(Page::PathPicker, t("path_picker.choose_device"), rows, token + current, selected);
    if (selected < 0) return {};
    Input file = selected == 0 ? input(token, current, 255 - token.size(), InputMode::Path)
                               : browse(token == "-dvd=" ? ".iso" : ".elf", roots[selected - 1], true);
    if (file && !file->empty()) return file;
  }
}

Input UI::argument(const string &launchPath, const ArgumentProfile &profile, const Values &args,
                   const Value *editing) {
  Strings used;
  for (const auto &arg : args)
    if (&arg != editing) used.push_back(argumentKey(arg.text));
  auto has = [&](const string &key) { return std::find(used.begin(), used.end(), key) != used.end(); };
  Rows rows = {{t("menu_entries.new_argument_prompt"), "", t("arg_presets.manual")}};
  vector<const char *> options;
  int sel = 0;
  auto add = [&](Preset group, const char *heading = nullptr) {
    if (heading) {
      rows.emplace_back(t(heading), "", "", true);
      options.push_back(nullptr);
    }
    for (const auto &preset : presets) {
      if (preset.group != group) continue;
      if (!platform.psx && std::string_view(preset.token) == "-device=dvr") continue;
      options.push_back(preset.token);
      const bool taken = has(argumentKey(preset.token));
      const bool blocked = !taken && profile.conflicts(args, preset.token, editing);
      string title = preset.token;
      title += std::string_view(preset.example) == "<path>" ? t("arg_presets.path") : preset.example;
      if (taken || blocked) title += " (" + t(taken ? "arg_presets.in_use" : "nhddl.incompatible") + ")";
      else if (editing && preset.matches(editing->text)) sel = rows.size();
      rows.emplace_back(title, "", argumentHelp(preset.token), taken || blocked);
    }
  };
  if (profile.dkwdrv) add(Preset::Dkwdrv);
  else {
    if (profile.disc) add(Preset::Disc);
    if (!profile.disc || app == App::MBR) {
      if (profile.nhddl) {
        add(Preset::Devices, "nhddl.devices");
        add(Preset::Timing, "nhddl.timing");
        add(Preset::Video, "nhddl.video");
        add(Preset::Launch, "nhddl.launch");
        rows.emplace_back(t("nhddl.loader"), "", "", true);
        options.push_back(nullptr);
      }
      if (app != App::MBR) add(Preset::GameId);
      add(Preset::Gsm);
      if (app == App::MBR) add(Preset::PsxMode);
      add(Preset::Dev9);
      if (app == App::MBR) add(Preset::NoFlags);
      if (profile.patinfo) add(Preset::Patinfo);
    }
  }

  View picker{t("menu_entries.arguments"), pathLabel(launchPath, args), std::move(rows)};
  while (true) {
    Key key = menu(Page::ArgumentPicker, picker, sel);
    if (key == Back) return {};
    if (key != OK) continue;
    if (sel == 0) {
      auto text = input(t("menu_entries.new_argument_prompt"), editing ? editing->text : "");
      if (!text || text->empty()) continue;
      if (profile.conflicts(args, *text, editing)) {
        notice(t("path_picker.invalid_selection_title"), t("nhddl.conflict"));
        continue;
      }
      return text;
    }
    if (picker.rows[sel].disabled) continue;
    string cmd = options[sel - 1];
    if (cmd.back() != '=') return cmd;
    const string current = editing && starts(editing->text, cmd) ? editing->text.substr(cmd.size()) : "";
    Input param;
    if (cmd == "-gsm=") param = gsm(current);
    else if (cmd == "-dkwdrv=") {
      Values unused;
      param = path(current, Group::Menu, unused);
    } else if (cmd == "-titleid=") param = input(cmd, current, 11, InputMode::Title);
    else param = nhddlParameter(cmd, current);
    if (!param || param->empty()) continue;
    return cmd + *param;
  }
}

} // namespace r3
