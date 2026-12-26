#include "ui.hpp"
#include <algorithm>

namespace r3 {
namespace {
bool ends(const string &s, const string &suffix) {
  return s.size() >= suffix.size() && lower(s.substr(s.size() - suffix.size())) == suffix;
}

} // namespace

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
    {"ps2 linux ntsc", "devices.ps2_linux_ntsc"}, {"ps2 linux vga", "devices.ps2_linux_vga"},
  };
  string command = lower(trim(path));
  if (command == "dvd") return t("devices.dvd_player") + " / ESR";
  if (command == "hdd0:__system:pfs:/p2lboot/osdboot.elf") {
    for (const auto &arg : args)
      if (!arg.off && arg.text == "pfs0:/p2lboot/ps2-linux-vga") return t("devices.ps2_linux_vga");
    return t("devices.ps2_linux_ntsc");
  }
  for (const auto &item : labels) if (command == item.command) return t(item.key);
  return path;
}

string UI::pathHelp(const string &path) const {
  string command = lower(trim(path));
  if (command == "dvd") return " " + t("path_picker.dvd_hint");
  if (command == "$xosd" || command == "$osdmenu") return t("path_picker.mbr_cmd_" + command.substr(1));
  if (freeBoot(app) && (command == "osdsys" || command == "osdmenu" || command == "fastboot" || command == "poweroff"))
    return t("path_picker.fmcb_cmd_" + command);
  return {};
}

Input UI::browse(const string &extension, const string &root) {
  // A nonempty root locks the browser to the device chosen in the BBL picker.
  Strings roots;
  if (root.empty()) {
    const bool card0 = cardPresent(0), card1 = cardPresent(1);
    if (card0) roots.push_back("mc0:/");
    if (card1) roots.push_back("mc1:/");
    roots.insert(roots.end(), {"usb0:/", "usb1:/"});
    if (!freeBoot(app)) {
      if (card0) roots.push_back("mmce0:/");
      if (card1) roots.push_back("mmce1:/");
      roots.push_back("mx4sio:/");
      if (platform.psx && supportsXfrom(app)) roots.push_back("xfrom:/");
      if (platform.hdd) roots.insert(roots.end(), {"ata0:/", "ata1:/", "hdd1:"});
    }
    if (platform.hdd) roots.push_back("hdd0:");
  }

  struct Folder { string path; int selected = 0; };
  vector<Folder> stack{{root}};
  const bool ini = extension == ".ini";
  const bool elf = extension == ".elf";
  while (!saving && !stack.empty()) {
    auto &[dir, selected] = stack.back();
    const bool partitions = starts(dir, "hdd") && dir.back() == ':';
    const bool patinfo = partitions && elf && !freeBoot(app);
    const bool canCreate = ini && !dir.empty() && !partitions;
    Rows rows;
    vector<File> files;
    if (dir.empty()) {
      for (const auto &device : roots) files.push_back({device, true});
    } else {
      if ((partitions || dir.find('/') == dir.size() - 1) && !prepareDevice(dir, true)) {
        stack.pop_back();
        continue;
      }
      auto result = list(dir, files);
      if (result != Read::Ok) {
        loadFailed(result, dir);
        stack.pop_back();
        continue;
      }
      files.erase(std::remove_if(files.begin(), files.end(), [&](const File &f) {
        return !f.dir && !ends(f.name, extension);
      }), files.end());
    }
    rows.reserve(files.size());
    for (const auto &f : files) {
      if (dir.empty()) rows.emplace_back(deviceLabel(f.name));
      else rows.emplace_back(f.name, f.dir && !elf ? ">" : "");
    }
    Hints hints{label("enter"), {}, {}, {}, label("back")};
    if (patinfo) hints.square = "PATINFO";
    else if (canCreate) hints.square = label("actions");
    View browser{dir.empty() ? t("path_picker.choose_device") : dir, rows.empty() ? t("common.empty") : "",
                 std::move(rows), hints};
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
      if (!dir.empty()) full += partitions ? ":pfs:/" : "/";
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

Input UI::path(const string &current, Group group, Values &args, bool special) {
  bool irx = group == Group::IRX;
  Strings commands;
  if (special && !irx) {
    if (freeBoot(app)) {
      commands = {"OSDSYS", "FASTBOOT", "POWEROFF"};
      if (group == Group::Launch) commands.push_back("OSDMENU");
    } else if (bbl(app)) commands = {"cdrom", "$OSDSYS", "$CREDITS", "$HDDCHECKER"};
    else if (app == App::MBR) {
      commands = {"cdrom", "dvd", "$HOSDSYS", "$PSBBN"};
      if (platform.psx) commands.insert(commands.end(), {"$XOSD", "$OSDMENU"});
    } else commands = {"OSDSYS", "POWEROFF", "cdrom", "dvd"};
    if (platform.hdd && !freeBoot(app)) commands.insert(commands.end(), {"PS2 Linux NTSC", "PS2 Linux VGA"});
  }
  Rows rows = {t("path_picker.choose_device"), t("path_picker.enter_path_manually")};
  for (const auto &cmd : commands) rows.emplace_back(pathLabel(cmd), "", pathHelp(cmd));
  int i = pick(Page::PathPicker, label("paths"), std::move(rows), pathLabel(current, args));
  if (i < 0) return {};
  if (i == 0) return browse(irx ? ".irx" : ".elf");
  if (i == 1) {
    auto typed = input(t("path_picker.enter_path_prompt"), current, 255, InputMode::Path);
    if (typed && supportsXfrom(app)) normalizeXfrom(*typed);
    if (typed && irx && !ends(*typed, ".irx")) {
      alert(t("path_picker.irx_extension_required"));
      return {};
    }
    return typed;
  }
  string cmd = commands[i - 2];
  if (starts(cmd, "PS2 Linux")) {
    args = {{"--kernel"}, {ends(cmd, "ntsc") ? "pfs0:/p2lboot/ps2-linux-ntsc" : "pfs0:/p2lboot/ps2-linux-vga"}};
    return "hdd0:__system:pfs:/p2lboot/osdboot.elf";
  }
  return cmd;
}

Input UI::argument(const string &path) {
  Strings options = {"-gsm=", "-dev9=NICHDD", "-dev9=NIC", "-patinfo"};
  if (app == App::MBR) options.insert(options.end(), {"-psxmode", "-noflags"});
  else options.insert(options.end(), {"-appid", "-titleid="});
  const string command = lower(path);
  if (command == "cdrom") {
    options.insert(options.begin(), {"-nologo", "-nogameid", "-dkwdrv", "-dkwdrv=", "-ps1fast", "-ps1smooth", "-ps1vneg"});
  }
  static const Strings nhddl = {"-video=ntsc", "-video=pal", "-video=480p", "-mode=usb", "-mode=mx4sio",
                   "-mode=mmce", "-mode=ilink", "-mode=ata", "-mode=hdl", "-mode=udpbd",
                   "-udpbd_ip=", "-mode=udpfs", "-udpfs_ip="};
  if (command.find("nhddl") != string::npos) options.insert(options.begin(), nhddl.begin(), nhddl.end());
  else options.insert(options.end(), nhddl.begin(), nhddl.end());
  options.insert(command.find("dkwdrv") != string::npos ? options.begin() : options.end(), "-cdboot");
  Rows rows = {t("menu_entries.new_argument_prompt")};
  for (auto &v : options) {
    string key = "cdrom_options." + v.substr(1);
    rows.emplace_back(v, "", t(key + ".desc", v));
  }
  int sel = pick(Page::ArgumentPicker, t("menu_entries.arguments"), std::move(rows), pathLabel(path));
  if (sel < 0) return {};
  if (sel == 0) return input(t("menu_entries.new_argument_prompt"));
  auto cmd = options[sel - 1];
  if (cmd.back() != '=') return cmd;
  Input param;
  if (cmd == "-gsm=") param = gsm("");
  else if (cmd == "-dkwdrv=") param = browse(".elf");
  else param = input(cmd, "", cmd == "-titleid=" ? 11 : 15, cmd == "-titleid=" ? InputMode::Title : InputMode::Normal);
  if (!param || param->empty()) return {};
  return cmd + *param;
}

} // namespace r3
