#include "config.hpp"

namespace r3 {
const Strings languages = {"en", "de", "es", "fr", "pl", "pt"};
const Strings keyboardLayouts = {"qwerty", "dvorak", "qwertz", "azerty", "abnt", "abc"};

bool freeBoot(App app) { return app == App::FreeMC || app == App::FreeHD; }
bool bbl(App app) { return app == App::PS2BBL || app == App::PSX; }
bool supportsXfrom(App app) {
  return app == App::OSD || app == App::HOSD || app == App::MBR || app == App::PSX;
}

Strings locations(App app, const string &cwd, bool psx, bool hdd) {
  Strings paths;
  auto cards = [&](const string &name) {
    for (string root : {"mc0:", "mc1:"}) paths.push_back(root + "/SYS-CONF/" + name);
  };
  const string sys = "hdd0:__sysconf:pfs:/";
  if (app == App::Settings) return {cwd + "r3configurator.cnf"};
  if (freeBoot(app)) {
    string file = app == App::FreeMC ? "FREEMCB.CNF" : "FREEHDB.CNF";
    if (app == App::FreeHD && hdd) paths.push_back(sys + "FMCB/" + file);
    cards(file);
    paths.push_back("mass:/" + file);
    paths.push_back("mass1:/" + file);
  } else if (bbl(app)) {
    cards(app == App::PSX ? "PSXBBL.INI" : "PS2BBL.INI");
    for (string device : {"mmce0:", "mmce1:", "usb0:", "usb1:", "mx4sio:", "hdd0:__sysconf:pfs:",
                          "hdd1:__sysconf:pfs:", "ata0:", "ata1:", "xfrom:"}) {
      if (!hdd && (starts(device, "hdd") || starts(device, "ata"))) continue;
      if (device == "xfrom:" && (!psx || app != App::PSX)) continue;
      paths.push_back(device + "/PS2BBL/CONFIG.INI");
    }
  } else {
    string file = app == App::GSM ? "OSDGSM.CNF" : app == App::MBR ? "OSDMBR.CNF" : "OSDMENU.CNF";
    if (app == App::OSD || app == App::GSM) cards(file);
    if (psx && app != App::HOSD) paths.push_back("xfrom:/osdmenu/" + file);
    if (app != App::OSD && hdd) paths.push_back(sys + "osdmenu/" + file);
  }
  return paths;
}

Strings hotkeys(App app) {
  if (app == App::MBR)
    return {"auto", "start", "select", "triangle", "circle", "cross", "square",
            "up", "down", "left", "right", "l1", "l2", "r1", "r2"};
  Strings names = {"TRIANGLE", "CIRCLE", "CROSS", "SQUARE", "UP", "DOWN",
                   "LEFT", "RIGHT", "L1", "L2", "L3", "R1", "R2", "R3", "SELECT", "START"};
  if (freeBoot(app))
    for (auto &name : names) name = name.substr(0, 1) + lower(name.substr(1));
  return names;
}

vector<Fields> schema(App app) {
  if (app == App::Settings) {
    Fields fields = {
      {"video_mode", Choice, "auto", {"auto", "ntsc", "pal", "480p"}},
      {"video_mode_delay", Number, std::to_string(defaultVideoDelayMs), {}, 0, maxVideoDelayMs, 100},
      {"swap_buttons", Toggle, "0"},
      {"default_language", Choice, "en", languages},
      {"keyboard_layout", Choice, "qwerty", keyboardLayouts},
    };
    for (const auto &launcher : launchers)
      fields.push_back({string("show_") + launcher.name, Toggle, "1"});
    fields.insert(fields.end(), {
      {"scene_transition", Choice, "cut", {"cut", "slide", "cross_dissolve", "whip_pan", "zoom", "flip_horizontal", "flip_vertical"}},
      {"scene_transition_frames", Number, "10", {}, 1, 60},
      {"cross", Color, "606060"},
      {"square", Color, "606060"},
      {"triangle", Color, "606060"},
      {"circle", Color, "606060"},
      {"selected", Color, "0072A0"},
      {"selected_dim", Color, "003250"},
      {"unselected", Color, "C8C8C8"},
      {"dim", Color, "606060"},
      {"background", Color, "000000"},
    });
    vector<Fields> groups;
    groups.push_back(std::move(fields));
    return groups;
  }
  if (app == App::GSM) return {};
  if (bbl(app)) return {{
      {"VIDEO_MODE", Choice, "AUTO", {"AUTO", "NTSC", "PAL", "480P"}},
      {"LOGO_DISPLAY", Choice, "3", {"0", "1", "2", "3"}},
      {"OSDHISTORY_READ", Toggle, "1"},
      {"EJECT_TRAY", Toggle, "0"},
      {"DISC_STOP", Toggle, "1"},
      {"APP_GAMEID", Toggle, "1"},
      {"CDROM_DISABLE_GAMEID", Toggle, "0"},
  }, {
      {"KEY_READ_WAIT_TIME", Number, "6000", {}, 500, 600000, 100},
  }};
  Fields disc = {
      {"cdrom_skip_ps2logo", Toggle, "1"},
      {"app_gameid", Toggle, "0"},
      {"cdrom_disable_gameid", Toggle, "0"},
      {"cdrom_use_dkwdrv", Toggle, "0"},
      {"ps1drv_enable_fast", Toggle, "0"},
      {"ps1drv_enable_smooth", Toggle, "0"},
      {"ps1drv_use_ps1vn", Toggle, "1"},
  };
  if (app == App::MBR) {
    disc.push_back({"prefer_bbn", Toggle, "0"});
    disc.push_back({"dvd_player_path", Path, ""});
    disc.push_back({"dvd_esr_path", Path, ""});
    return {{
      {"osd_screentype", Choice, "", {"4:3", "16:9", "full"}},
      {"osd_language", Choice, "", {"jap", "eng", "fre", "spa", "ger", "ita", "dut", "por", "rus", "kor", "tch", "sch"}},
    }, disc};
  }
  Fields menu = {
      {freeBoot(app) ? "hacked_OSDSYS" : "OSDSYS_custom_menu", Toggle, "1"},
      {"OSDSYS_scroll_menu", Toggle, "1"},
      {"OSDSYS_menu_x", Number, "320", {}, 50, 590},
      {"OSDSYS_menu_y", Number, "110", {}, 0, 220},
      {"OSDSYS_enter_x", Number, "30", {}, -1, 520},
      {"OSDSYS_enter_y", Number, "-1", {}, -1, 242},
      {"OSDSYS_version_x", Number, "-1", {}, -1, 520},
      {"OSDSYS_version_y", Number, "-1", {}, -1, 242},
      {"OSDSYS_cursor_max_velocity", Number, "1500"},
      {"OSDSYS_cursor_acceleration", Number, "150"},
      {"OSDSYS_left_cursor", Text, "", {}, 0, 0, 1, 19},
      {"OSDSYS_right_cursor", Text, "", {}, 0, 0, 1, 19},
      {"OSDSYS_menu_top_delimiter", Text, "", {}, 0, 0, 1, 79},
      {"OSDSYS_menu_bottom_delimiter", Text, "", {}, 0, 0, 1, 79},
      {"OSDSYS_num_displayed_items", Number, "7"},
      {"OSDSYS_selected_color", Color, "0x10,0x80,0xE0,0x80"},
      {"OSDSYS_unselected_color", Color, "0x33,0x33,0x33,0x80"},
  };
  if (freeBoot(app)) return {{
      {"OSDSYS_video_mode", Choice, "AUTO", {"AUTO", "PAL", "NTSC"}},
      {"OSDSYS_Skip_Disc", Toggle, "0"},
      {"OSDSYS_Skip_Logo", Toggle, "1"},
      {"OSDSYS_Inner_Browser", Toggle, "0"},
      {"OSDSYS_Skip_MC", Toggle, "1"},
      {"OSDSYS_Skip_HDD", Toggle, "1"},
      {"Debug_Screen", Toggle, "0"},
  }, menu, {
      {"FastBoot", Toggle, "1"},
      {"ESR_Path_E1", Path, "mass:/BOOT/ESR.ELF"},
      {"ESR_Path_E2", Path, "mc?:/BOOT/ESR.ELF"},
      {"ESR_Path_E3", Path, "hdd0:__sysconf:pfs:/FMCB/ESR.ELF"},
  }, {
      {"pad_delay", Number, "0", {}, 0, 600000, 100},
  }};
  menu.insert(menu.begin() + 1, Field{"OSDSYS_browser_launcher", Toggle, "1"});
  disc.push_back({"path_DKWDRV_ELF", Path, ""});
  // The patcher's Browser overrides each have a 50-byte buffer including NUL.
  for (const char *key : {"path_DVDPLAYER_ELF", "path_ESR_ELF"}) {
    Field path{key, Path, ""};
    path.limit = 49;
    disc.push_back(path);
  }
  return {{
      {"OSDSYS_video_mode", Choice, "AUTO", {"AUTO", "PAL", "NTSC", "480p", "1080i"}},
      {"OSDSYS_region", Choice, "AUTO", {"AUTO", "jap", "usa", "eur"}},
      {"OSDSYS_Skip_Disc", Toggle, "1"},
      {"OSDSYS_boot", Choice, "clock", {"clock", "browser", "opening"}},
  }, menu, disc};
}
} // namespace r3
