#include "actions.hpp"
#include <algorithm>

namespace r3 {
namespace {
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

} // namespace

bool PathTarget::exclusive(const string &s, bool freeAuto) {
  auto p = lower(s);
  if (freeAuto && (p == "osdsys" || p == "fastboot")) return false;
  return p == "cdrom" || p == "dvd" || p == "$credits" || p == "$hddchecker" ||
         p == "$cdvd" || p == "$cdvd_no_ps2logo" || p == "poweroff" || p == "osdsys" || p == "fastboot";
}

bool PathTarget::canInsert(const vector<Slot> &slots, size_t limit) {
  return slots.size() < limit && std::none_of(slots.begin(), slots.end(), [](const Slot &slot) {
    return exclusive(slot.path.text, false);
  });
}

bool PathTarget::conflicts(const string &value) const {
  if (!slots) return false;
  const auto a = lower(trim(value));
  const bool single = exclusive(a, freeAuto);
  if (replacing > 1 && single) return true;
  for (const auto &slot : *slots) {
    if (slot.index == replacing || slot.path.text.empty()) continue;
    if (single || exclusive(slot.path.text, freeAuto)) return true;
    const auto b = lower(slot.path.text);
    if (a == b && a == "fastboot") return true;
    if ((a == "osdsys" || a == "osdmenu") && (b == "osdsys" || b == "osdmenu")) return true;
  }
  return false;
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
  const CardSlots cards;
  for (const string root : {"mc0:/", "mc1:/", "mmce0:/", "mmce1:/"})
    if (cards.allows(root) && !(freeBoot(app) && starts(root, "mmce"))) roots.push_back(root);
  roots.insert(roots.end(), {"usb0:/", "usb1:/"});
  if (!freeBoot(app)) roots.push_back("mx4sio:/");
  if (platform.hdd) {
    roots.push_back("hdd0:");
    if (!freeBoot(app)) roots.insert(roots.end(), {"hdd1:", "ata0:/", "ata1:/"});
  }
  if (platform.psx && supportsXfrom(app)) roots.push_back("xfrom:/");
  return roots;
}

Input UI::browse(const string &extension, const string &root, bool literal) {
  struct Folder { string path; int selected = 0; };
  vector<Folder> stack{{root}};
  const bool ini = extension == ".ini";
  const bool elf = extension == ".elf";
  while (!saving && !stack.empty()) {
    auto &[dir, selected] = stack.back();
    const bool partitions = starts(dir, "hdd") && dir.back() == ':';
    const bool patinfo = partitions && elf && !literal && !freeBoot(app);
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
      return !f.dir && !endsIgnoreCase(f.name, extension);
    }), files.end());
    rows.reserve(files.size());
    for (const auto &f : files) {
      rows.emplace_back(f.name);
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
    if (ini || literal) return full;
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
      if (irx && !endsIgnoreCase(*typed, ".irx")) {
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

bool UI::editPath(Entry &entry, Group group, int index, bool insert) {
  auto &slots = entry.slots;
  const bool perSlot = bbl(app) && group != Group::IRX;
  Values args = perSlot ? (insert ? Values{} : slots[index].args) : entry.args;
  auto value = path(insert ? "" : slots[index].path.text, group, args, {&slots, insert ? 0 : slots[index].index});
  if (!value || value->empty()) return false;
  if (insert) {
    slots.insert(slots.begin() + index, Slot{0, {}});
    renumber(slots);
  }
  auto &slot = slots[index];
  if (slot.path.text.empty()) {
    if (entry.off && (perSlot || app == App::MBR || (group == Group::Menu && !freeBoot(app))))
      entry.enableOnly(slot.index);
    slot.path.off = false;
  }
  slot.path.text = *value;
  if (perSlot) slot.args = std::move(args);
  else entry.args = std::move(args);
  return true;
}

} // namespace r3
