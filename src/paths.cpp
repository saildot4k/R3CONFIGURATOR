#include "ui.hpp"
#include <algorithm>
#include <string_view>

namespace r3 {
namespace {
bool ends(const string &s, const string &suffix) {
  return s.size() >= suffix.size() && lower(s.substr(s.size() - suffix.size())) == suffix;
}

// These picker choices share one executable. Only the ELF and its arguments
// are stored in the target configuration.
constexpr char osdBoot[] = "hdd0:__system:pfs:/p2lboot/osdboot.elf";
struct OsdBootPreset {
  const char *choice, *label, *hint, *first, *second;
};
constexpr OsdBootPreset browserPreset = {"Browser 2.0 / HOSDMenu", "devices.hosdsys", "path_picker.osdboot_hint",
                                         "-dev9=NICHDD", "-titleid=SCPN_601.60"};
constexpr OsdBootPreset linuxNtsc = {"PS2 Linux NTSC", "devices.ps2_linux_ntsc", "path_picker.linux_hint",
                                     "--kernel", "pfs0:/p2lboot/ps2-linux-ntsc"};
constexpr OsdBootPreset linuxVga = {"PS2 Linux VGA", "devices.ps2_linux_vga", "path_picker.linux_hint",
                                    "--kernel", "pfs0:/p2lboot/ps2-linux-vga"};

bool hasBrowserPreset(App app) { return app == App::HOSD || bbl(app); }

const OsdBootPreset *bootPreset(App app, const string &path, const Values &args) {
  const bool saved = path == osdBoot;
  auto active = [&](const char *value) {
    return std::any_of(args.begin(), args.end(), [&](const Value &arg) { return !arg.off && arg.text == value; });
  };
  for (auto preset : {&linuxNtsc, &linuxVga, &browserPreset}) {
    if (preset == &browserPreset && !hasBrowserPreset(app)) continue;
    if (path == preset->choice || (saved && active(preset->first) && active(preset->second))) return preset;
  }
  return nullptr;
}

// Only the token is written to the configuration. Examples belong to the picker.
enum class Preset { Gsm, Dev9, Patinfo, GameId, PsxMode, NoFlags, Disc, Nhddl, Dkwdrv };
struct Argument {
  Preset group;
  const char *token;
  const char *help;
  const char *example = "";
  const char *detail = "";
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
  {Preset::Nhddl, "-video=ntsc", "arg_presets.video", "", "NTSC"},
  {Preset::Nhddl, "-video=pal", "arg_presets.video", "", "PAL"},
  {Preset::Nhddl, "-video=480p", "arg_presets.video_480p"},
  {Preset::Nhddl, "-mode=usb", "arg_presets.mode", "", "USB"},
  {Preset::Nhddl, "-mode=mx4sio", "arg_presets.mode", "", "MX4SIO"},
  {Preset::Nhddl, "-mode=mmce", "arg_presets.mode", "", "MMCE"},
  {Preset::Nhddl, "-mode=ilink", "arg_presets.mode", "", "iLink"},
  {Preset::Nhddl, "-mode=ata", "arg_presets.mode", "", "ATA"},
  {Preset::Nhddl, "-mode=hdl", "arg_presets.mode", "", "HDL"},
  {Preset::Nhddl, "-mode=udpbd", "arg_presets.mode_udpbd"},
  {Preset::Nhddl, "-udpbd_ip=", "arg_presets.udpbd_ip", "XXX.XXX.XXX.XXX"},
  {Preset::Nhddl, "-mode=udpfs", "arg_presets.mode_udpfs"},
  {Preset::Nhddl, "-udpfs_ip=", "arg_presets.udpfs_ip", "XXX.XXX.XXX.XXX"},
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

// Several modes can coexist. Other preset families share one slot per key.
string argumentKey(const string &text) {
  auto eq = text.find('=');
  string key = lower(trim(text.substr(0, eq)));
  if (key == "-mode" && eq != string::npos) key += "=" + lower(trim(text.substr(eq + 1)));
  return key;
}

string companion(const string &key) {
  if (key == "-mode=udpbd") return "-udpbd_ip";
  if (key == "-udpbd_ip") return "-mode=udpbd";
  if (key == "-mode=udpfs") return "-udpfs_ip";
  if (key == "-udpfs_ip") return "-mode=udpfs";
  return {};
}

} // namespace

ArgumentProfile::ArgumentProfile(const Strings &paths) {
  bool allApa = true, any = false;
  for (const auto &value : paths) {
    const string p = lower(trim(value));
    if (p.empty()) continue;
    any = true;
    dkwdrv |= ends(p, "dkwdrv.elf");
    nhddl |= ends(p, "nhddl.elf");
    disc |= p == "cdrom" || p == "$cdvd" || p == "$cdvd_no_ps2logo";
    allApa &= apaPath(p);
  }
  patinfo = any && allApa;
  if (dkwdrv) nhddl = false;
}

int ArgumentProfile::pairedIndex(const Values &args, int selected) const {
  if (!nhddl) return -1;
  const auto other = companion(argumentKey(args[selected].text));
  if (!other.empty())
    for (int i = int(args.size()) - 1; i >= 0; --i)
      if (argumentKey(args[i].text) == other) return i;
  return -1;
}

string UI::deviceLabel(const string &path) const {
  string device = path.substr(0, path.find(':'));
  if (device == "mc0" || device == "mc1") return t(device == "mc0" ? "devices.memory_card_1" : "devices.memory_card_2");
  if (device == "mmce0" || device == "mmce1") return t("devices.mmce_" + device.substr(4));
  if (device == "mass" || device == "mass0" || device == "usb" || device == "usb0") return t("devices.usb_storage_0");
  if (device == "mass1" || device == "usb1") return t("devices.usb_storage_1");
  if ((starts(device, "usb") || starts(device, "mass")) && device.back() >= '2' && device.back() <= '9')
    return "USB " + std::to_string(device.back() - '0' + 1);
  if (device == "mx4sio") return t("devices.mx4sio_sd");
  if (device == "xfrom") return t("devices.xfrom");
  if (starts(device, "ata")) return t("devices.exfat_hdd_mbr_" + device.substr(3));
  if (starts(device, "hdd")) return t(bbl(app) ? "devices.hdd_mbr_" + device.substr(3) :
                                        device == "hdd1" ? "devices.hdd_1" : "devices.hdd");
  return device;
}

void UI::loadFailed(Read result, const string &path) {
  notice(t("main.failed_to_load"), result == Read::Unavailable ? deviceLabel(path) : path);
}

bool UI::prepareDevice(const string &path, bool browsing) {
  const string device = path.substr(0, path.find(':'));
  const bool disk = starts(device, "hdd") || starts(device, "ata");
  if (!disk && !(browsing && (starts(device, "usb") || starts(device, "mass") || device == "mx4sio")))
    return true;
  if (deviceReady(device)) return true;

  // Present a complete frame before the synchronous IOP module load.
  View view{"", "", {}, {}, Scene::Loading, background(app)};
  if (browsing) {
    view.title = t("path_picker.waiting_for_device_drivers");
    view.hints.circle = label("back");
  } else {
    view.title = t("main.init_hdd_title");
    view.subtitle = path.find(":__sysconf:") != string::npos ? t("main.init_hdd_sub") : deviceLabel(path);
  }
  loading(view);
  loadDrivers(device);
  constexpr int probeFrames = 12, timeoutFrames = 180;
  for (int elapsed = 0; elapsed < timeoutFrames; elapsed += probeFrames) {
    if (!waitDeviceFrames(probeFrames, browsing)) return false;
    if (deviceReady(device)) return true;
  }
  loadFailed(Read::Unavailable, path);
  return false;
}

// Resolve labels only when drawing. The editor and file writer keep the original token.
string UI::pathLabel(const string &path, const Values &args) const {
  static const struct { const char *command, *key; } labels[] = {
    {"$hosdsys", "devices.hosdsys"}, {"$psbbn", "devices.psbbn"},
    {"$xosd", "devices.xosd"}, {"$osdmenu", "devices.osdmenu_psx"},
    {"$osdsys", "path_picker.bbl_cmd_osdsys_label"}, {"$credits", "path_picker.bbl_cmd_credits_label"},
    {"$hddchecker", "path_picker.bbl_cmd_hddchecker_label"}, {"$cdvd", "path_picker.bbl_cmd_cdvd_label"},
    {"$cdvd_no_ps2logo", "path_picker.bbl_cmd_cdvd_no_logo_label"},
    {"cdrom", "devices.launch_disc"}, {"poweroff", "devices.shutdown"},
    {"osdsys", "devices.osd"}, {"osdmenu", "devices.osdmenu"}, {"fastboot", "devices.fastboot"},
  };
  if (auto preset = bootPreset(app, path, args)) return t(preset->label);
  string command = lower(trim(path));
  if (command == "dvd") return t("devices.dvd_player") + " / ESR";
  for (const auto &item : labels) if (command == item.command) return t(item.key);
  return path;
}

string UI::pathHelp(const string &path, const Values &args) const {
  if (auto preset = bootPreset(app, path, args)) return t(preset->hint);
  string command = lower(trim(path));
  if (command == "dvd") return " " + t("path_picker.dvd_hint");
  if (command == "cdrom") return t("path_picker.cdrom_hint");
  if (command == "$cdvd") return t("path_picker.cdvd_hint");
  if (command == "$cdvd_no_ps2logo") return t("cdrom_options.nologo.desc");
  if (command == "$credits" || command == "$hddchecker" || command == "$hosdsys" || command == "$psbbn")
    return t("path_picker." + command.substr(1) + "_hint");
  if (command == "$xosd" || command == "$osdmenu") return t("path_picker.mbr_cmd_" + command.substr(1));
  if (freeBoot(app) && (command == "osdsys" || command == "osdmenu" || command == "fastboot" || command == "poweroff"))
    return t("path_picker.fmcb_cmd_" + command);
  if (command == "osdsys" || command == "$osdsys") return t("path_picker.osdsys_hint");
  if (command == "poweroff") return t("path_picker.poweroff_hint");
  return {};
}

Strings UI::pathDevices() const {
  Strings roots;
  const bool card0 = cardPresent(0), card1 = cardPresent(1);
  if (card0) roots.push_back("mc0:/");
  if (card1) roots.push_back("mc1:/");
  if (!freeBoot(app)) {
    if (card0) roots.push_back("mmce0:/");
    if (card1) roots.push_back("mmce1:/");
  }
  roots.insert(roots.end(), {"usb0:/", "usb1:/"});
  if (!freeBoot(app)) roots.push_back("mx4sio:/");
  if (platform.hdd) {
    roots.push_back("hdd0:");
    if (!freeBoot(app)) roots.insert(roots.end(), {"hdd1:", "ata0:/", "ata1:/"});
  }
  if (platform.psx && supportsXfrom(app)) roots.push_back("xfrom:/");
  return roots;
}

Input UI::browse(const string &extension, const string &root) {
  struct Folder { string path; int selected = 0; };
  vector<Folder> stack{{root}};
  const bool ini = extension == ".ini";
  const bool elf = extension == ".elf";
  while (!saving && !stack.empty()) {
    auto &[dir, selected] = stack.back();
    const bool partitions = starts(dir, "hdd") && dir.back() == ':';
    const bool patinfo = partitions && elf && !freeBoot(app);
    const bool canCreate = ini && !partitions;
    Rows rows;
    vector<File> files;
    if (stack.size() == 1 && !prepareDevice(dir, true)) return {};
    auto result = list(dir, files);
    if (result != Read::Ok) {
      loadFailed(result, dir);
      stack.pop_back();
      continue;
    }
    files.erase(std::remove_if(files.begin(), files.end(), [&](const File &f) {
      return !f.dir && !ends(f.name, extension);
    }), files.end());
    rows.reserve(files.size());
    for (const auto &f : files) {
      rows.emplace_back(f.name, f.dir && !elf ? ">" : "");
      rows.back().ticker = Ticker::Title;
    }
    Hints hints{label("enter"), {}, {}, {}, label("back")};
    if (patinfo) hints.square = "PATINFO";
    else if (canCreate) hints.square = label("actions");
    View browser{dir, rows.empty() ? t("common.empty") : "", std::move(rows), hints};
    Key k = menu(Page::Browser, browser, selected);
    if (k == Back) {
      stack.pop_back();
      continue;
    }
    if (k == Square && canCreate) {
      if (popup(browser, selected, Square, {t("hint.create")}) == 0) return dir + "CONFIG.INI";
      continue;
    }
    if (files.empty()) continue;
    const auto &file = files[selected];
    string full = dir + file.name;
    if (k == Square && patinfo) return full + ":PATINFO";
    if (k != OK) continue;
    if (file.dir) {
      full += partitions ? ":pfs:/" : "/";
      stack.push_back({std::move(full)});
      continue;
    }
    if (ini) return full;
    if (freeBoot(app) && starts(full, "usb")) return "mass" + full.substr(4);
    auto colon = full.find(':');
    if ((starts(full, "mc") || starts(full, "mmce") || starts(full, "usb")) &&
        confirm(t("path_picker.wildcard_confirm_title"), full)) {
      full.replace(colon - 1, 1, starts(full, "usb") ? "" : "?");
    }
    return full;
  }
  return {};
}

Input UI::path(const string &current, Group group, Values &args, PathTarget target) {
  bool irx = group == Group::IRX;
  Strings commands;
  if (target.slots && !irx) {
    if (freeBoot(app)) {
      commands = {"OSDSYS", "FASTBOOT", "POWEROFF"};
      if (group == Group::Launch) commands.push_back("OSDMENU");
    } else if (bbl(app)) commands = {"cdrom", "$OSDSYS", "$CREDITS", "$HDDCHECKER"};
    else if (app == App::MBR) {
      commands = {"cdrom", "dvd", "$HOSDSYS", "$PSBBN"};
      if (platform.psx) commands.insert(commands.end(), {"$XOSD", "$OSDMENU"});
    } else commands = {"OSDSYS", "POWEROFF", "cdrom", "dvd"};
    if (platform.hdd && !freeBoot(app)) {
      if (hasBrowserPreset(app)) commands.push_back(browserPreset.choice);
      commands.insert(commands.end(), {linuxNtsc.choice, linuxVga.choice});
    }
  }
  const auto roots = pathDevices();
  View picker{t("path_picker.choose_device"), pathLabel(current, args), {t("path_picker.enter_path_manually")}};
  const string deviceHint = bblDeviceHint();
  const bool blocked = !irx && target.conflicts("");
  for (const auto &root : roots) picker.rows.emplace_back(deviceLabel(root), "", deviceHint, blocked);
  const int firstCommand = picker.rows.size();
  auto inactive = std::stable_partition(commands.begin(), commands.end(), [&](const string &cmd) {
    return !target.conflicts(cmd);
  });
  for (auto it = commands.begin(); it != commands.end(); ++it) {
    if (it == inactive) picker.rows.emplace_back(t("path_picker.inactive_items_separator"), "", "", true);
    picker.rows.emplace_back(pathLabel(*it), "", pathHelp(*it), it >= inactive);
  }
  auto accept = [&](const string &value) {
    auto token = lower(value);
    if (target.slots && !irx && token != lower(current) &&
        (token == "cdrom" || token == "dvd" || token == "osdsys" || token == "poweroff" || token == "fastboot"))
      args.clear();
    return value;
  };
  int selected = 0;
  while (true) {
    Key key = menu(Page::PathPicker, picker, selected);
    if (key == Back) return {};
    if (key != OK) continue;
    if (selected == 0) {
      auto typed = input(t("path_picker.enter_path_prompt"), current, 255, InputMode::Path);
      if (!typed) continue;
      if (supportsXfrom(app)) normalizeXfrom(*typed);
      if (irx && !ends(*typed, ".irx")) {
        alert(t("path_picker.irx_extension_required"));
        continue;
      }
      if (!irx && target.conflicts(*typed)) {
        alert(t("path_picker.invalid_selection_title"), t("path_picker.exclusive_path_warning"));
        continue;
      }
      return accept(*typed);
    }
    if (selected < firstCommand) {
      auto file = browse(irx ? ".irx" : ".elf", roots[selected - 1]);
      if (file) return file;
      continue;
    }
    const auto &cmd = commands[selected - firstCommand];
    if (auto preset = bootPreset(app, cmd, {})) {
      args = {{preset->first}, {preset->second}};
      return osdBoot;
    }
    return accept(cmd);
  }
}

string UI::argumentHelp(const string &value) const {
  for (const auto &preset : presets) {
    const std::string_view token = preset.token;
    if (value.compare(0, token.size(), token) != 0) continue;
    if (token.back() != '=' && value.size() != token.size()) continue;
    string help = t(preset.help);
    auto marker = help.find("%s");
    if (marker != string::npos) help.replace(marker, 2, preset.detail);
    return help;
  }
  return value;
}

Values UI::argument(const string &launchPath, const ArgumentProfile &profile, const Values &args) {
  Strings used;
  for (const auto &arg : args) used.push_back(argumentKey(arg.text));
  auto has = [&](const string &key) { return std::find(used.begin(), used.end(), key) != used.end(); };
  Rows rows = {{t("menu_entries.new_argument_prompt"), "", t("arg_presets.manual")}};
  vector<const char *> options;
  auto add = [&](Preset group) {
    for (const auto &preset : presets) {
      if (preset.group != group) continue;
      options.push_back(preset.token);
      const bool taken = has(argumentKey(preset.token));
      string title = string(preset.token) + preset.example;
      if (taken) title += " (" + t("arg_presets.in_use") + ")";
      rows.emplace_back(title, "", argumentHelp(preset.token), taken);
    }
  };
  if (profile.dkwdrv) add(Preset::Dkwdrv);
  else {
    if (profile.disc) add(Preset::Disc);
    if (!profile.disc || app == App::MBR) {
      if (profile.nhddl) add(Preset::Nhddl);
      if (app != App::MBR) add(Preset::GameId);
      add(Preset::Gsm);
      if (app == App::MBR) add(Preset::PsxMode);
      add(Preset::Dev9);
      if (app == App::MBR) add(Preset::NoFlags);
      if (profile.patinfo) add(Preset::Patinfo);
    }
  }

  View picker{t("menu_entries.arguments"), pathLabel(launchPath, args), std::move(rows)};
  int sel = 0;
  while (true) {
    Key key = menu(Page::ArgumentPicker, picker, sel);
    if (key == Back) return {};
    if (key != OK) continue;
    if (sel == 0) {
      auto text = input(t("menu_entries.new_argument_prompt"));
      if (!text || text->empty()) continue;
      return {{*text}};
    }
    string cmd = options[sel - 1];
    // Picking either half of a network preset completes the pair without
    // duplicating a mode or address already supplied by the user.
    const string other = companion(argumentKey(cmd));
    Values added;
    if (!other.empty() && !has(other)) {
      if (starts(cmd, "-mode=")) {
        added.push_back({cmd});
        cmd = other + "=";
      } else added.push_back({other});
    }
    if (cmd.back() != '=') return {{cmd}};
    Input param;
    if (cmd == "-gsm=") param = gsm("");
    else if (cmd == "-dkwdrv=") {
      Values unused;
      param = path("", Group::Menu, unused);
    } else param = input(cmd, "", cmd == "-titleid=" ? 11 : 15, cmd == "-titleid=" ? InputMode::Title : InputMode::Normal);
    if (!param || param->empty()) continue;
    added.push_back({cmd + *param});
    return added;
  }
}

} // namespace r3
