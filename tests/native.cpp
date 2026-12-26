#include "ui.hpp"
#include "transition.hpp"
#include "button.hpp"
#include "controls.hpp"
#include "devices/sticks.hpp"
#include <cassert>
#include <cstdio>
#include <deque>
#include <fstream>
#include <iterator>

namespace r3 {
static std::map<string, string> disk;
static std::deque<Key> presses;
static Strings screens;
static vector<View> views;
static string failWrite;
static string failRecovery, failRemove;
static string unavailable;
static int writes;
static bool cards[] = {true, true};
bool cardPresent(int slot) { return cards[slot]; }

Read readFile(const string &path, string &data, int limit) {
  assert(path.find(".r3bak") == string::npos);
  if (!unavailable.empty() && starts(path, unavailable)) return Read::Unavailable;
  if (!disk.count(path)) return Read::Missing;
  data = disk[path];
  return int(data.size()) <= limit ? Read::Ok : Read::Error;
}
Write writeFile(const string &path, const string &data, bool create) {
  assert(path.find(".r3bak") == string::npos);
  ++writes;
  if (create && disk.count(path)) return Write::Unopened;
  if (failWrite == path || failRecovery == path) {
    disk[path] = data.substr(0, data.size() / 2);
    failWrite.clear();
    return Write::Incomplete;
  }
  disk[path] = data;
  return Write::Complete;
}
bool removeFile(const string &path) {
  assert(path.find(".r3bak") == string::npos);
  return failRemove != path && disk.erase(path) != 0;
}
static Strings listed;
Read list(const string &path, vector<File> &files) {
  listed.push_back(path);
  if (!unavailable.empty() && starts(path, unavailable)) return Read::Unavailable;
  files = {{"BOOT.ELF", false}, {"other.txt", false}, {"CONFIG.INI", false}};
  if (path == "mc1:/") files.push_back({"PROFILE", true});
  return Read::Ok;
}
void configure(const Config &, const string &) {}
static vector<View> loadingViews;
static Strings driverLoads;
static int framesWaited, readyAfter;
static bool cancelWait;
bool deviceReady(const string &device) {
  return device + ":" != unavailable && framesWaited >= readyAfter;
}
void loading(const View &view) {
  assert(view.scene == Scene::Loading);
  loadingViews.push_back(view);
}
void loadDrivers(const string &device) {
  assert(loadingViews.size() == driverLoads.size() + 1);
  driverLoads.push_back(device);
}
bool waitDeviceFrames(int frames, bool allowBack) {
  assert(frames == 12 && !driverLoads.empty());
  assert(allowBack == !loadingViews.back().hints.circle.empty());
  framesWaited += frames;
  return !(cancelWait && allowBack);
}
void showNotice(const View &view, int milliseconds) {
  assert(milliseconds == 2000 && view.page == Page::Notice && view.scene == Scene::Dialog);
  assert(view.hints.cross.empty() && view.hints.circle.empty());
  screens.push_back(view.title);
  views.push_back(view);
}
string languageData(const string &code) {
  std::ifstream file("res/lang/" + code + ".lang");
  assert(file);
  return {std::istreambuf_iterator<char>(file), {}};
}
Key waitKey(const View &view, int selection) {
  for (const auto &row : view.rows) assert(!starts(row.title, "+ "));
  screens.push_back(view.title);
  views.push_back(view);
  if (presses.empty()) {
    std::fprintf(stderr, "Unexpected screen %s, selection %d\n", view.title.c_str(), selection);
    std::abort();
  }
  if (!view.rows.empty()) assert(selection >= 0 && selection < int(view.rows.size()));
  Key key = presses.front();
  presses.pop_front();
  return key;
}

void controls() {
  ButtonMasks masks{};
  for (int i = Up; i <= R3; ++i) masks[i] = 1u << i;
  ButtonState pad;
  for (Key key : {Down, Square, L1, OK, Back, Start}) {
    const bool repeat = key == Down || key == Square || key == L1;
    for (int tick = 0; tick <= 25; ++tick) {
      Key expected = !tick || (repeat && (tick == 20 || tick == 24)) ? key : None;
      assert(pad.poll(masks[key], masks) == expected);
    }
    assert(pad.poll(0, masks) == None);
  }
  assert(pad.poll(masks[Down] | masks[OK], masks) == Down);
  assert(pad.poll(masks[OK], masks) == None);
  assert(pad.animate(masks[OK], masks) && pad.feedback[OK] == .55f);
  for (int tick = 0; tick < 20; ++tick) pad.animate(0, masks);
  assert(pad.feedback[OK] == 0 && !pad.animate(0, masks));

  LogoPose pose;
  for (int tick = 0; tick < 50; ++tick) pose.update({{1, -1}, {-1, 0}});
  assert(pose.yaw > 3.14f && pose.pitch == pose.yaw && pose.roll == -pose.yaw);
  for (int tick = 0; tick < 50; ++tick) pose.update({});
  assert(!pose.update({}) && pose.yaw == 0 && pose.pitch == 0 && pose.roll == 0);

  View view{"", "", {}};
  assert(!view.closesPopup(Back));
  view.popup.anchor = Square;
  assert(view.closesPopup(Square) && view.closesPopup(OK) && view.closesPopup(Back));
  view.popup.glyphs = true;
  assert(!view.closesPopup(Square) && !view.closesPopup(OK) && view.closesPopup(Select));
  view.popup = {};
  view.scene = Scene::Credits;
  assert(view.closesPopup(Triangle) && view.closesPopup(Back) && !view.closesPopup(OK));
}

void buttonEdges() {
  // Each source edge must still be visible at every display size.
  unsigned pixels[32 * 32] = {};
  for (int i = 0; i < 32; ++i) {
    pixels[i] = 0x800000ff;
    pixels[31 * 32 + i] = 0x8000ff00;
    pixels[i * 32] = 0x80ff0000;
    pixels[i * 32 + 31] = 0x80ffffff;
  }
  prepareButton(pixels);
  for (auto tile : {listIcon, hintIcon, pressedIcon}) {
    auto at = [&](int x, int y) { return pixels[(tile.y + y) * 32 + tile.x + x]; };
    int middle = tile.size / 2, end = tile.size - 1;
    unsigned alpha = unsigned(tile.size * 4) << 24;
    assert(at(middle, 0) == (alpha | 0x0000ff));
    assert(at(middle, end) == (alpha | 0x00ff00));
    assert(at(0, middle) == (alpha | 0xff0000));
    assert(at(end, middle) == (alpha | 0xffffff));
    assert(at(middle, middle) == 0);
  }
}

void logoTiming() {
  LogoFlip flip;
  flip.select(2, false);
  assert(!flip.advance() && flip.pitch() == 0);
  constexpr float degrees[] = {22.5f, 45, 67.5f, 90, -90, -60, -30, 0};
  for (bool down : {true, false}) {
    flip.select(down ? 4 : 2, down);
    for (int i = 0; i < 8; ++i) {
      assert(flip.outgoing() == (i < 4));
      assert(flip.previous == (down ? 2 : 4) && flip.target == (down ? 4 : 2));
      float expected = degrees[i] * (down ? -1.f : 1.f);
      assert(std::abs(flip.pitch() * 180 / 3.14159265f - expected) < .0001f);
      assert(flip.advance() == (i < 7));
    }
  }
  flip.select(3, false);
  assert(flip.pitch() > 0);
  flip.select(2, false);
  assert(!flip.outgoing() && flip.target == 2 && flip.pitch() < 0);
  flip.select(4, true);
  assert(!flip.outgoing() && flip.target == 4 && flip.pitch() > 0);
  flip.select(-1, false);
  flip.select(2, false);
  assert(flip.pitch() == 0 && !flip.advance());
}

void transitionGeometry() {
  for (bool horizontal : {false, true}) {
    for (bool back : {false, true}) {
      auto start = SceneMotion::flip(horizontal, back, .25f);
      auto finish = SceneMotion::flip(horizontal, back, .75f);
      assert(start.outgoing && !finish.outgoing);
      assert(std::abs(start.alpha - .70710678f) < 1e-6f);
      for (int step = 0; step <= 60; ++step) {
        auto rotation = SceneMotion::flip(horizontal, back, step / 60.f);
        // The whole axis stays put, including points far from the center.
        for (int offset : {-200, -100, 0, 100, 200}) {
          int x = horizontal ? 320 : 320 + offset;
          int y = horizontal ? 224 + offset : 224;
          auto pivot = rotation.project(x, y);
          assert(pivot.x == x && pivot.y == y);
        }
        // The rotating UI is inset from the framebuffer edges.
        for (int x : {32, 608}) for (int y : {24, 400}) {
          auto corner = rotation.project(x, y);
          assert(corner.x >= -.001f && corner.x <= 640.001f);
          assert(corner.y >= -.001f && corner.y <= 448.001f);
        }
      }
      auto center = start.project(320, 224);
      assert(center.x == 320 && center.y == 224);
      // For a rotating plane, the near edge grows while the far edge shrinks.
      auto span = [&](const SceneMotion &motion, int side) {
        return horizontal ? motion.project(320 + side * 300, 424).y - 224
                          : motion.project(620, 224 + side * 200).x - 320;
      };
      int side = back ? 1 : -1;
      assert(span(start, side) > span(start, -side));
      assert(span(finish, side) < span(finish, -side));
      assert(SceneMotion::flip(horizontal, back, .5f).alpha < 1e-6f);
      auto end = SceneMotion::flip(horizontal, back, 1).project(560, 404);
      assert(end.x == 560 && end.y == 404);
    }
  }
  for (int frame = 0; frame < 10; ++frame) {
    auto forward = SceneMotion::whip(false, frame, 10);
    auto reverse = SceneMotion::whip(true, frame, 10);
    assert(forward.shift == -reverse.shift);
    assert(forward.trail == reverse.trail);
    if (frame == 4) assert(forward.shift == 40 && forward.trail == .5f);
    if (frame == 9) assert(forward.shift == 0 && forward.trail == 0);
  }
}

void stickDeadZones() {
  for (int sign : {-1, 1}) {
    const int extent = sign < 0 ? 128 : 127;
    for (int offset = 0; offset <= extent; ++offset) {
      int raw = 128 + sign * offset;
      auto horizontal = readStick(raw, 128);
      auto vertical = readStick(128, raw);
      assert(horizontal.y == 0 && vertical.x == 0 && horizontal.x == vertical.y);
      float amount = sign * horizontal.x;
      if (offset <= 12) assert(amount == 0);
      else if (offset >= extent - 12) assert(std::abs(amount - 1) < 1e-6f);
      else assert(std::abs(amount - (float(offset) / extent - .10f) / .80f) < 1e-6f);
    }
    for (int other : {-1, 1}) {
      auto diagonal = [&](int delta) { return readStick(128 + sign * delta, 128 + other * delta); };
      auto center = diagonal(8);
      assert(center.x == 0 && center.y == 0);
      auto active = diagonal(10);
      assert(active.x * sign > 0 && active.y * other > 0);
      auto inside = diagonal(80);
      assert(std::hypot(inside.x, inside.y) < 1);
      auto edge = diagonal(82);
      assert(std::abs(std::hypot(edge.x, edge.y) - 1) < 1e-6f);
      auto corner = readStick(sign < 0 ? 0 : 255, other < 0 ? 0 : 255);
      assert(std::abs(corner.x * sign - .70710678f) < 1e-6f);
      assert(std::abs(corner.y * other - .70710678f) < 1e-6f);
    }
  }
}

void formats() {
  string raw = "# hello\r\n\r\nUnknown = foo=bar\r\n# ARG_AUTO_E1 = -gsm=fp1\r\nLK_AUTO_E1=mass:/a.elf";
  auto cfg = Config::parse(raw);
  assert(cfg.serialize() == raw);
  auto app = App::PS2BBL;
  Section automatic{Group::Launch, "AUTO"};
  auto entries = cfg.entries(app, automatic);
  assert(entries.size() == 1 && entries[0].slots.size() == 1);
  auto &slot = entries[0].slots[0];
  assert(slot.args[0].off && slot.args[0].text == "-gsm=fp1");
  slot.args.push_back({"-titleid=SCES_123.45"});
  slot.args.push_back({"game"});
  entries[0].off = true;
  cfg.replace(app, automatic, entries);
  auto saved = cfg.serialize();
  assert(starts(saved, "# hello\r\n\r\nUnknown = foo=bar\r\n"));
  assert(saved.find("## ARG_AUTO_E1 = -gsm=fp1") > saved.find("-titleid"));
  assert(saved.find("game") < saved.find("-titleid"));
  entries = Config::parse(saved).entries(app, automatic);
  assert(entries.front().off && !entries.front().slots.front().path.off);
  assert(entries.front().slots.front().args.back().off);

  cfg = Config::parse("name_OSDSYS_ITEM_5=Game\npath2_OSDSYS_ITEM_5=b\npath1_OSDSYS_ITEM_5=a\narg_OSDSYS_ITEM_5=-appid\n");
  Section menu{Group::Menu};
  entries = cfg.entries(App::OSD, menu);
  assert(entries.size() == 1 && entries.front().index == 5);
  assert(entries.front().slots.front().path.text == "a");
  entries.front().off = true;
  entries.front().slots.back().path.off = true;
  cfg.replace(App::OSD, menu, entries);
  assert(cfg.serialize().find("## path2_OSDSYS_ITEM_5 = b") != string::npos);
  assert(cfg.entries(App::OSD, menu).front().slots.back().path.off);

  cfg = Config::parse("boot_auto=$PSBBN\narg_boot_auto=-noflags\narg_boot_auto=-dev9=NIC\nboot_start=abc\n");
  automatic.button = "auto";
  entries = cfg.entries(App::MBR, automatic);
  cfg.replace(App::MBR, automatic, entries);
  assert(cfg.get("boot_auto_arg1") == "-dev9=NIC");
  assert(cfg.get("boot_auto_arg2") == "-noflags");
  assert(cfg.get("boot_start") == "abc");

  cfg = Config::parse("LK_AUTO_E3=test\nLK_Auto_E4=untouched\nLOAD_IRX_E10=last.irx\n");
  automatic.button = "Auto";
  entries = cfg.entries(App::FreeHD, automatic);
  assert(entries[0].slots.size() == 1 && entries[0].slots[0].index == 3);
  cfg.replace(App::FreeHD, automatic, entries);
  assert(cfg.get("LK_Auto_E3") == "test" && cfg.get("LK_Auto_E4") == "untouched");
  assert(cfg.entries(app, {Group::IRX})[0].slots[0].index == 10);
  assert(titleId("sles12345") == "SLES_123.45" && titleId("foo").empty());
  assert(hotkeys(App::MBR).size() == 15 && hotkeys(app).size() == 16);
  for (int i = 0; i <= int(App::GSM); ++i) {
    App id = static_cast<App>(i);
    assert(!locations(id, "mc0:/", true, true).empty());
    auto data = Config::defaults(id).serialize();
    assert(Config::parse(data).serialize() == data);
  }
  for (auto code : {"en", "de", "fr", "pl", "pt", "es"}) {
    auto lang = Config::parse(languageData(code));
    assert(!lang.get("language_name").empty());
    assert(!lang.get("path_picker.dvd_hint").empty());
    assert(!lang.get("options_osdmenu.OSDSYS_boot.label").empty());
    for (string option : {"options_osdmenu.OSDSYS_browser_launcher", "options_osdmenu.path_DVDPLAYER_ELF",
                          "options_osdmenu.path_ESR_ELF", "options_osdmbr.dvd_player_path", "options_osdmbr.dvd_esr_path"}) {
      assert(!lang.get(option + ".label").empty() && !lang.get(option + ".desc").empty());
    }
  }
}

void organizedFiles() {
  // The bundled settings must already match the layout the editor writes.
  std::ifstream file("r3configurator.cnf", std::ios::binary);
  assert(file);
  string settings(std::istreambuf_iterator<char>{file}, {});
  auto bundled = Config::parse(settings);
  assert(bundled.organized() == settings);
  assert(settings.find("video_mode_delay") == string::npos);

  auto check = [](App app, const string &input, const Strings &expected) {
    auto cfg = Config::parse(input, app);
    assert(cfg.serialize() == input);
    auto saved = cfg.organized();
    assert(Config::parse(saved, app).organized() == saved);
    size_t pos = 0;
    for (const auto &key : expected) {
      pos = saved.find(key, pos);
      if (pos == string::npos) std::fprintf(stderr, "Missing %s in:\n%s\n", key.c_str(), saved.c_str());
      assert(pos != string::npos);
      pos += key.size();
    }
  };
  for (auto app : {App::PS2BBL, App::PSX}) {
    check(app, "# user file\nARG_R1_E2=-mode=mmce\nLK_R1_E2=b\nLK_R1_E1=a\n"
          "LK_AUTO_E10=last\nNAME_R1=Start\nLK_AUTO_E2=first\nload_irx_e2=test.irx\n"
          "KEY_READ_WAIT_TIME=1500\n# Keep this note\nvideo_mode = PAL\nunknown=abc=123",
          {"# user file", "# [Global]", "# Keep this note\nvideo_mode = PAL", "# [IRX modules]",
           "load_irx_e2", "# [Auto boot]", "KEY_READ_WAIT_TIME", "LK_AUTO_E2", "LK_AUTO_E10",
           "# [Launch keys]", "NAME_R1", "LK_R1_E1", "LK_R1_E2", "ARG_R1_E2", "# [Other]", "unknown=abc=123"});
    auto cfg = Config::parse("video_mode=NTSC\n# VIDEO_MODE=AUTO\nVideo_Mode = PAL\n", app);
    assert(cfg.get("VIDEO_MODE") == "PAL");
    cfg.set("VIDEO_MODE", "480P");
    assert(cfg.serialize() == "video_mode=NTSC\n# VIDEO_MODE=AUTO\nVideo_Mode = 480P\n");
    cfg.erase("VIDEO_MODE");
    assert(cfg.serialize() == "# VIDEO_MODE=AUTO\n");
  }
  for (auto app : {App::FreeMC, App::FreeHD})
    check(app, "LK_R1_E1=game\nname_OSDSYS_ITEM_1=Start\nFastBoot=1\n"
          "LK_Auto_E2=OSDSYS\npad_delay=200\nOSDSYS_video_mode=AUTO\n",
          {"# [Global]", "OSDSYS_video_mode", "# [Disc and application launch modifiers]",
           "FastBoot", "# [Auto boot]", "pad_delay", "LK_Auto", "# [Launch keys]", "LK_R1", "# [Menu entries]"});
  for (auto app : {App::OSD, App::HOSD}) {
    check(app, "name_OSDSYS_ITEM_10=X\r\npath1_OSDSYS_ITEM_10=dvd\r\npath2_OSDSYS_ITEM_1=b\r\narg_OSDSYS_ITEM_1=foo=bar\r\n"
          "OSDSYS_menu_x=320\r\nname_OSDSYS_ITEM_1=Game\r\npath1_OSDSYS_ITEM_1=a\r\n"
          "OSDSYS_video_mode=PAL\r\nOSDSYS_video_mode=NTSC\r\n",
          {"# [Global]\r\n", "mode=PAL", "mode=NTSC", "# [Custom menu]", "# [Menu entries]",
           "ITEM_1=Game", "path1_", "path2_", "arg_OSDSYS_ITEM_1=foo=bar", "ITEM_10=X"});
    auto cfg = Config::parse("name_OSDSYS_ITEM_1=One\npath1_OSDSYS_ITEM_1=a\n"
                             "# path1_OSDSYS_ITEM_1=alt\n# name_OSDSYS_ITEM_2=Two\npath1_OSDSYS_ITEM_2=b\n", app);
    Section menu{Group::Menu};
    auto e = cfg.entries(app, menu);
    assert(e[0].slots.front().path.text == "a" && e[1].off);
    e[0].name = "Renamed";
    cfg.replace(app, menu, e);
    auto saved = cfg.organized();
    assert(saved.find("path1_OSDSYS_ITEM_1=a\n# path1_OSDSYS_ITEM_1=alt") != string::npos);
    assert(saved.find("# name_OSDSYS_ITEM_2=Two\npath1_OSDSYS_ITEM_2=b") != string::npos);
    e = cfg.entries(app, menu);
    e[0].index = 3;
    cfg.replace(app, menu, e);
    assert(cfg.get("path1_OSDSYS_ITEM_3") == "a");
    assert(cfg.serialize().find("# path1_OSDSYS_ITEM_3 = alt") != string::npos);
    cfg = Config::parse("name_OSDSYS_ITEM_1=Game\n# path1_OSDSYS_ITEM_1=old\npath1_OSDSYS_ITEM_1=live\n", app);
    for (bool off : {true, false}) {
      e = cfg.entries(app, menu);
      e[0].off = off;
      cfg.replace(app, menu, e);
      cfg = Config::parse(cfg.organized(), app);
    }
    assert(cfg.get("path1_OSDSYS_ITEM_1") == "live");
    assert(cfg.serialize().find("# path1_OSDSYS_ITEM_1=old") != string::npos);
  }
  check(App::MBR, "boot_start_arg1=--opt\nboot_start=b\nboot_auto=$PSBBN\nboot_start=a\nprefer_bbn=1\n",
        {"prefer_bbn", "# [Auto boot]", "boot_auto", "# [Launch keys]", "boot_start=b", "boot_start=a", "boot_start_arg1"});
  check(App::Settings, "cross=ABABAB\nshow_ps2bbl=1\nscene_transition=cut\nvideo_mode=pal\n",
        {"# [Global]", "# [App visibility]", "# [Scene transitions]", "# [Colors]"});
  check(App::GSM, "SLUS_200.02=fp2:2\ndefault=fp1\n# SLUS_200.02=fp1\n",
        {"# [Global]", "default=fp1", "# [Game titles]", "SLUS_200.02=fp2:2", "# SLUS_200.02=fp1"});
  for (int i = 0; i <= int(App::GSM); ++i) {
    auto app = App(i);
    auto data = Config::defaults(app).organized();
    assert(Config::parse(data, app).organized() == data);
  }
}

void pathlessNames() {
  for (App app : {App::OSD, App::HOSD, App::PS2BBL, App::PSX}) {
    const bool loader = bbl(app);
    for (const string &button : loader ? Strings{"AUTO", "R1"} : Strings{""}) {
      Section section{loader ? Group::Launch : Group::Menu, button};
      const string name = loader ? "NAME_" + button : "name_OSDSYS_ITEM_1";
      const string first = loader ? "LK_" + button + "_E1" : "path1_OSDSYS_ITEM_1";
      const string second = loader ? "LK_" + button + "_E2" : "path2_OSDSYS_ITEM_1";
      const string arg = loader ? "ARG_" + button + "_E1" : "arg_OSDSYS_ITEM_1";
      const string label = name + " = Games\n";
      const string path = first + " = mc0:/A.ELF\n";
      const string fallback = second + " = mc1:/B.ELF\n";
      for (const auto &paths : Strings{"", first + " =  \t\n", "# " + path, "# " + path + second + "=\n",
                                        arg + " = --test\n", "# " + path + "# " + fallback}) {
        auto cfg = Config::parse(label + paths, app);
        assert(cfg.entries(app, section).front().disabled(app));
        assert(cfg.serialize() == label + paths);
        // Saving a different field must also suppress previously active names.
        cfg.set(loader ? "VIDEO_MODE" : "OSDSYS_video_mode", "PAL");
        auto saved = cfg.organized();
        assert(saved.find("# " + label) != string::npos);
        cfg = Config::parse(saved, app);
        assert(cfg.organized() == saved && cfg.get(name).empty());
        auto entries = cfg.entries(app, section);
        assert(entries.front().disabled(app));
        entries.front().slots.push_back({3, {"mc0:/C.ELF"}});
        cfg.replace(app, section, entries);
        assert(cfg.get(name) == "Games");
        assert(cfg.get(first).empty() && cfg.get(second).empty());
      }

      auto cfg = Config::parse(label + path + "# " + fallback + arg + " = --test\n", app);
      auto entries = cfg.entries(app, section);
      assert(!entries.front().disabled(app));
      entries.front().slots[0].path.off = true;
      cfg.replace(app, section, entries);
      assert(cfg.get(name).empty() && cfg.get(arg).empty());
      cfg = Config::parse(cfg.organized(), app);
      entries = cfg.entries(app, section);
      assert(entries.front().disabled(app) && entries.front().slots[1].path.off);
      entries.front().slots[0].path.off = false;
      cfg.replace(app, section, entries);
      assert(cfg.get(name) == "Games" && cfg.get(first) == "mc0:/A.ELF");
      assert(cfg.get(second).empty() && cfg.get(arg) == "--test");

      entries = cfg.entries(app, section);
      entries.front().slots.clear();
      cfg.replace(app, section, entries);
      assert(cfg.get(name).empty() && cfg.serialize().find("# " + label) != string::npos);
      cfg = Config::parse(label + "# " + path + fallback, app);
      assert(!cfg.entries(app, section).front().disabled(app));
      assert(Config::parse(cfg.organized(), app).get(name) == "Games");

      // A commented backup for the same slot must not become the selected
      // target just because the last active path was disabled.
      cfg = Config::parse(label + path + "# " + first + " = other\n", app);
      entries = cfg.entries(app, section);
      entries.front().slots.front().path.off = true;
      cfg.replace(app, section, entries);
      cfg = Config::parse(cfg.organized(), app);
      entries = cfg.entries(app, section);
      entries.front().toggle(app);
      cfg.replace(app, section, entries);
      assert(cfg.get(first) == "mc0:/A.ELF" && cfg.get(name) == "Games");
    }
  }
  for (auto app : {App::OSD, App::HOSD, App::FreeMC, App::FreeHD}) {
    const string name = freeBoot(app) ? "No path" : "$!Section";
    auto cfg = Config::parse("name_OSDSYS_ITEM_1 = " + name + "\n", app);
    assert(!cfg.entries(app, {Group::Menu}).front().disabled(app));
    assert(Config::parse(cfg.organized(), app).get("name_OSDSYS_ITEM_1") == name);
  }
}

void recovery() {
  disk.clear();
  Document d;
  const string file = "mc0:/SYS-CONF/PS2BBL.INI";
  assert(d.open(App::PS2BBL, file) == Read::Ok);
  failRemove = failWrite = file;
  assert(d.save().find(file) != string::npos && disk.count(file) && d.changed());
  failRemove.clear();
  disk.clear();
  failWrite = file;
  assert(!d.save().empty() && !disk.count(file) && d.changed());
  assert(d.save().empty() && !d.changed());
  const auto original = disk.at(file);
  d.config.set("KEY_READ_WAIT_TIME", "1900");
  failWrite = file;
  int before = writes;
  assert(!d.save().empty() && disk.at(file) == original && writes == before + 2);
  assert(d.changed() && d.config.get("KEY_READ_WAIT_TIME") == "1900");
  assert(d.save().empty() && !d.changed() && writes == before + 3);
  const auto previous = disk.at(file);
  d.config.set("VIDEO_MODE", "PAL");
  failWrite = file;
  assert(!d.save().empty() && disk.at(file) == previous && d.original == previous);
  failRecovery = file;
  assert(d.save().find("Could not restore") != string::npos);
  assert(d.original == previous && d.changed() && disk.size() == 1);
  failRecovery.clear();
  disk[file] = "\xef\xbb\xbfKEY_READ_WAIT_TIME=1500\rDISC_STOP=1\r\nVIDEO_MODE=PAL\n";
  assert(d.open(App::PS2BBL, file) == Read::Ok && !d.changed());
  assert(d.config.get("KEY_READ_WAIT_TIME") == "1500");
  int count = writes;
  assert(d.save().empty() && writes == count);
  d.config.set("KEY_READ_WAIT_TIME", "1200");
  assert(d.save().empty() && starts(disk[file], "\xef\xbb\xbf") && !d.changed());
  assert(d.config.get("DISC_STOP") == "1" && d.config.get("VIDEO_MODE") == "PAL");
  disk[file] = "KEY_READ_WAIT_TIME=1500\rDISC_STOP=1\r";
  assert(d.open(App::PS2BBL, file) == Read::Ok && !d.changed());
  d.config.set("KEY_READ_WAIT_TIME", "1234");
  assert(d.save().empty() && d.config.get("DISC_STOP") == "1");
  disk[file] = string(4097, '\r');
  assert(d.open(App::PS2BBL, file) == Read::Error);
  disk[file] = string("abc\0def", 7);
  assert(d.open(App::PS2BBL, file) == Read::Error);
  disk[file] = "VIDEO_MODE=PAL\n";
  assert(d.open(App::PS2BBL, file) == Read::Ok);
  d.config.set("unknown", string(128 * 1024, 'x'));
  assert(!d.save().empty() && disk[file] == "VIDEO_MODE=PAL\n" && disk.size() == 1);
}

void storage() {
  Document d;
  string file = "mc0:/SYS-CONF/PS2BBL.INI";
  assert(d.open(App::PS2BBL, file) == Read::Ok && !d.exists && d.changed());
  assert(d.save().empty() && !d.changed());
  const string original = disk[file];
  d.config.set("EJECT_TRAY", "1");
  failWrite = file;
  assert(!d.save().empty() && disk[file] == original && d.changed());
  disk[file] += "# changed";
  assert(!d.save().empty() && disk[file] == original + "# changed");
  disk[file] = original;
  disk[file + ".r3bak"] = "recovery";
  int before = writes;
  assert(d.save().empty() && !d.changed() && writes == before + 1);
  assert(Config::parse(disk[file]).get("EJECT_TRAY") == "1");
  assert(disk.at(file + ".r3bak") == "recovery");
}

// Open the first device's configuration with both card slots populated.
void openTarget(App target) {
  presses.clear();
  if (target == App::Settings) {
    presses.push_back(Square);
    return;
  }
  const App order[] = {App::FreeMC, App::FreeHD, App::OSD, App::MBR, App::HOSD, App::PS2BBL, App::PSX};
  for (auto id : order) {
    if (id == (target == App::GSM ? App::OSD : target)) break;
    presses.push_back(Down);
  }
  presses.push_back(OK);
  if (target != App::HOSD) presses.push_back(OK);
  if (target == App::GSM) presses.push_back(Down);
  if (!freeBoot(target)) presses.push_back(OK);
}

void leaveTarget(App target) {
  if (target != App::Settings) {
    if (!freeBoot(target) && !bbl(target)) presses.push_back(Back);
    if (target != App::HOSD) presses.push_back(Back);
  }
  presses.insert(presses.end(), {Back, OK});
}

void editorSaves() {
  auto edit = [](App app, const string &input, std::initializer_list<Key> script) {
    disk.clear();
    views.clear();
    const auto file = locations(app, "mc0:/", true, true).front();
    disk[file] = input;
    openTarget(app);
    presses.insert(presses.end(), script);
    leaveTarget(app);
    UI({"mc0:/", true, true}).run();
    assert(presses.empty());
    return disk.at(file);
  };
  for (App app : {App::PS2BBL, App::PSX, App::FreeMC, App::FreeHD}) {
    const bool loader = bbl(app);
    const string key = loader ? "KEY_READ_WAIT_TIME" : "pad_delay";
    const string value = loader ? "1500" : "200";
    const string timer = key + " = " + value + "\n";
    if (loader) {
      for (bool automatic : {true, false}) {
        const string keyId = automatic ? "AUTO" : "TRIANGLE";
        const string name = "NAME_" + keyId;
        const string path = "LK_" + keyId + "_E1";
        string data = name + " = Games\n" + path + " = mc0:/BOOT.ELF\n";
        for (bool disabled : {true, false}) {
          data = automatic ? edit(app, data, {Down, OK, Down, Down, Triangle, Start, Back})
                           : edit(app, data, {Up, OK, OK, Down, Triangle, Start, Back});
          const auto cfg = Config::parse(data, app);
          assert(cfg.get(name).empty() == disabled && cfg.get(path).empty() == disabled);
          bool seen = false, after = false;
          for (const auto &view : views)
            if (view.page == (automatic ? Page::Fields : Page::Paths)) {
              after = view.rows.at(automatic ? 1 : 0).disabled;
              if (!seen) assert(after != disabled);
              seen = true;
            }
          assert(seen && after == disabled);
        }
      }
      assert(edit(app, timer, {Down, OK, OK, OK, Back, Back}) == timer);
      auto saved = edit(app, timer, {Down, OK, OK, Left, Up, OK, Start, Back});
      assert(Config::parse(saved).get(key) == "1501");
      saved = edit(app, "video_mode = PAL\n", {OK, Right, Start, Back});
      assert(saved.find("video_mode = 480P") != string::npos && saved.find("VIDEO_MODE") == string::npos);
      saved = edit(app, timer, {Down, OK, L2, Start, Back});
      assert(Config::parse(saved).get(key) == "500");
    } else {
      assert(edit(app, timer, {Down, Down, Down, OK, OK, OK, Back, Back}) == timer);
    }
  }
  auto saved = edit(App::GSM, "SLUS_200.02 = fp2:2\n# SLUS_200.02 = fp1\n",
                    {Down, Down, Square, Down, OK, OK, Start, Back});
  assert(Config::parse(saved).get("SLUS_200.02") == "fp2:2" && saved.find("fp1") == string::npos);
  saved = edit(App::MBR, "boot_auto = $PSBBN\nboot_auto = mc0:/BOOT.ELF\nboot_auto_arg1 = -dev9=NIC\n",
               {Up, OK, Triangle, Start, Back});
  assert(saved.find("# boot_auto_arg1 = -dev9=NIC\n") != string::npos);
  for (auto app : {App::OSD, App::HOSD}) {
    const string item = "name_OSDSYS_ITEM_1 = App\npath1_OSDSYS_ITEM_1 = mc0:/A.ELF\n";
    saved = edit(app, item, {Up, OK, OK, Down, OK, Triangle, Start, Back});
    assert(Config::parse(saved).get("name_OSDSYS_ITEM_1").empty());
    saved = edit(app, saved, {Up, OK, OK, Down, OK, Triangle, Start, Back});
    assert(Config::parse(saved).get("name_OSDSYS_ITEM_1") == "App");
    for (const auto &view : views)
      if (view.page == Page::MenuEntries) assert(view.rows.front().disabled);
    saved = edit(app, item, {Up, OK, OK, Down, OK, Square, Up, OK, OK, Start, Back});
    assert(saved.find("# name_OSDSYS_ITEM_1 = App") != string::npos && saved.find("path1_") == string::npos);
    saved = edit(app, saved, {Up, OK, OK, Down, OK, OK, Down, Down, Down, OK, Start, Back});
    assert(Config::parse(saved).get("name_OSDSYS_ITEM_1") == "App");
    saved = edit(app, "name_OSDSYS_ITEM_1 = App\npath2_OSDSYS_ITEM_1 = fallback\n"
                      "path1_OSDSYS_ITEM_1 = first\n# path1_OSDSYS_ITEM_1 = alt\n"
                      "name_OSDSYS_ITEM_2 = Other\npath1_OSDSYS_ITEM_2 = dvd\n",
                 {Up, OK, Down, Triangle, Start, Back});
    assert(saved.find("path1_OSDSYS_ITEM_1 = first\n# path1_OSDSYS_ITEM_1 = alt\npath2_") != string::npos);
    assert(saved.find("# name_OSDSYS_ITEM_2 = Other") != string::npos);
    auto fields = schema(app).back();
    assert(fields.back().limit == 49 && fields[fields.size() - 2].limit == 49);
    string full;
    for (int i = 1; i <= 200; ++i)
      full += "name_OSDSYS_ITEM_" + std::to_string(i) + "=Game\npath1_OSDSYS_ITEM_" + std::to_string(i) + "=dvd\n";
    assert(edit(app, full, {Up, OK, Select, Back, Back}) == full);
  }
}

void interface() {
  disk.clear();
  views.clear();
  presses = {Triangle, Triangle, Back, Back, Square, Back, Triangle, Back, OK};
  UI({"mc0:/", true, true}).run();
  assert(presses.empty());
  const auto &main = views.front();
  assert(main.scene == Scene::Main && main.rows.size() == 7);
  assert(main.rows[3].title == "OSDMenu MBR" && main.rows[4].title == "HOSDMenu");
  assert(main.hints.cross == "Enter" && main.hints.square == "Settings" && main.hints.start.empty());
  assert(main.hints.triangle == "Credits" && main.hints.circle == "Exit");
  assert(views[1].scene == Scene::Credits && !views[1].credits.empty());
  const auto &exit = views[3];
  assert(exit.scene == Scene::Exit && exit.prompt == "Exit to browser?");
  assert(exit.title == main.title && exit.subtitle == main.subtitle && exit.rows.size() == main.rows.size());
  assert(exit.background == main.background);
  assert(exit.hints.cross == "Yes" && exit.hints.circle == "No" && exit.hints.triangle.empty());
  assert(views[4].scene == Scene::Main);
  SceneHistory history;
  for (int i = 0; i < 5; ++i) assert(!history.enter(views[i]));
  assert(history.enter(views[5]));
  assert(views[5].scene == Scene::Editor && views[5].background == int(App::Settings));
  assert(views[6].hints.triangle == "Discard");
  const auto &options = views[5].rows;
  assert(options[0].value == "AUTO" && options[1].title == "Swap buttons");
  assert(options[2].value == "English" && options[3].value == "QWERTY");
  for (const auto &row : options) assert(row.title != "Show eGSM");
  assert(options[9].title == "Show PS2BBL");

  string file = "mc0:/SYS-CONF/OSDMENU.CNF";
  disk[file] = "OSDSYS_left_cursor=éx\n";
  views.clear();
  presses = {Down, Down, OK, OK, OK, Down, OK, Down, Down, Down, Down, Down, Down, Down, Down, Down, Down, Down,
             OK, Up, Down, Triangle, R1, OK, R1, Square, Start, Start, Back, Back, Back, Back, OK};
  UI({"mc0:/", true, true}).run();
  assert(presses.empty());
  assert(views[2].background == int(App::OSD));
  for (const auto &row : views[2].rows) {
    auto id = static_cast<App>(row.logo);
    assert(row.help == (freeBoot(id) ? "v1.966" : bbl(id) ? "v2.0.0" : "v1.4.0"));
  }
  assert(views[3].title == "Which device?" && views[3].rows[0].title == "Memory Card 1" && views[3].background == int(App::OSD));
  assert(views[5].hints.start.empty() && views[5].hints.cross == "Enter");
  assert(views[7].hints.cross == "Edit" && views[7].background == int(App::OSD));
  const auto &keys = views[19];
  assert(keys.scene == Scene::Keyboard && keys.background == -1);
  assert(keys.keyboard == Strings({"1234567890-=", "qwertyuiop[]", "asdfghjkl;'\\", "zxcvbnm,./", " "}));
  assert(keys.hints.l1 == "Left" && keys.hints.r1 == "Right" && keys.hints.select == "Glyphs");
  assert(keys.hints.start == "Done" && keys.hints.square == "Backspace");
  assert(views[22].keyboard[0] == "!@#$%^&*()_+" && views[23].cursor == 0);
  assert(views[27].hints.start == "Save");
  assert(Config::parse(disk[file]).get("OSDSYS_left_cursor") == "!x");

  views.clear();
  presses = {Down, Down, OK, OK, OK, Down, OK, Down, Down, Down, OK, Right, Up, OK, Start, Back, Back, Back, Back, OK};
  UI({"mc0:/", true, true}).run();
  assert(views[10].title == views[11].title && views[11].title == views[14].title);
  assert(views[11].rows[3].digit == 0 && views[12].rows[3].digit == 1);
  assert(Config::parse(disk[file]).get("OSDSYS_menu_x") == "330");
  views.clear();
  presses = {Square, Up, OK, Up, Square, Right, Up, OK, Start, Back, Back, OK};
  UI({"mc0:/", true, true}).run();
  for (int i = 3; i <= 8; ++i)
    assert(views[i].title == views[2].title && views[i].scene == Scene::Editor);
  assert(views[3].hints.square == "Channel" && views[3].rows.back().value == "R000 G000 B000");
  history.enter(views[1]);
  for (int i = 2; i <= 8; ++i) assert(!history.enter(views[i]));
  assert(Config::parse(disk["mc0:/r3configurator.cnf"]).get("background") == "640A00");

  for (const auto &layout : Strings{"qwerty", "dvorak", "qwertz", "azerty", "abnt", "abc"}) {
    disk["mc0:/r3configurator.cnf"] = "keyboard_layout=" + layout + "\nshow_egsm=1\n";
    views.clear();
    openTarget(App::GSM);
    presses.insert(presses.end(), {Select, Triangle, Back, Back, Triangle});
    leaveTarget(App::GSM);
    UI({"mc0:/", true, true}).run();
    assert(presses.empty());
    const auto &id = views[7];
    assert(id.scene == Scene::Keyboard && id.keyboard.size() == 4);
    assert(id.hints.select.empty() && id.hints.triangle.empty() && id.keyboard == views[8].keyboard);
    string letters;
    for (const auto &row : id.keyboard) letters += row;
    assert(letters.size() == 36 && letters.find_first_not_of("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ") == string::npos);
  }
}

void newConfigurations() {
  const auto probe = [](const string &path) {
    auto it = disk.find(path);
    if (it == disk.end()) return Read::Missing;
    return it->second == "ELF" ? Read::Ok : Read::Error;
  };
  for (const string &root : Strings{"mmce0:/", "mmce1:/", "mc0:/", "mc1:/", "usb0:/", "usb1:/",
                                   "mx4sio:/", "ata0:/", "ata1:/", "hdd0:__sysconf:pfs:/",
                                   "hdd1:__sysconf:pfs:/", "xfrom:/"}) {
    disk.clear();
    const string file = root + "r3configurator.cnf", apps = root + "APPS/";
    disk[root + "test.elf"] = "ELF";
    disk[apps + "r3configurator.cnf"] = "video_mode=pal\n";
    assert(launchDirectory(root + "test.elf", probe) == root);
    assert(launchDirectory(apps + "test.elf", probe) == root);
    disk[apps + "test.elf"] = "unreadable";
    assert(launchDirectory(apps + "test.elf", probe) == apps);
    disk[apps + "test.elf"] = "ELF";
    assert(launchDirectory(apps + "test.elf", probe) == apps);

    int before = writes;
    views.clear();
    presses = {Square, Back, Triangle, Back, OK};
    UI({root, true, true}).run();
    assert(presses.empty() && writes == before && !disk.count(file));
    assert(views.at(1).subtitle == file && views.at(1).rows.at(0).value == "AUTO");
    presses = {Square, Start, Back, Back, OK};
    UI({root, true, true}).run();
    assert(presses.empty() && writes == before + 1);
    assert(disk.at(file) == Config::defaults(App::Settings).organized());
    assert(disk.at(apps + "r3configurator.cnf") == "video_mode=pal\n");
  }

  for (App app : {App::FreeMC, App::FreeHD, App::OSD, App::HOSD, App::MBR, App::PS2BBL,
                  App::PSX, App::GSM, App::Settings}) {
    for (const auto &file : locations(app, "mmce0:/", true, true)) {
      disk.clear();
      int before = writes;
      Document doc;
      assert(doc.open(app, file) == Read::Ok && !doc.exists && doc.changed());
      assert(disk.empty() && writes == before);
      assert(doc.config.serialize() == Config::defaults(app).serialize());
      disk[file] = "# created after opening\n";
      assert(!doc.save().empty() && disk.at(file) == "# created after opening\n" && writes == before);
      disk.clear();
      assert(doc.save().empty() && disk.size() == 1 && writes == before + 1);
      assert(disk.at(file) == Config::defaults(app).organized());
      assert(doc.open(app, file) == Read::Ok && doc.exists && !doc.changed());
      disk[file] = string(128 * 1024 + 1, 'x');
      assert(doc.open(app, file) == Read::Error && writes == before + 1);
    }
  }
  disk.clear();
}

void workingDirectoryAliases() {
  assert(workingDirectory("mmce0:APPS/test.elf") == "mmce0:/APPS/");
  assert(workingDirectory("mass:APP.ELF") == "usb0:/");
  assert(workingDirectory("mass:apps/R3/APP.ELF") == "usb0:/apps/R3/");
  assert(workingDirectory("usb:\\apps\\APP.ELF") == "usb0:/apps/");
  assert(workingDirectory("mass10:/APP.ELF") == "mass10:/");
  assert(workingDirectory("mx4sio2:/APP.ELF") == "mx4sio2:/");
  assert(workingDirectory("hdd0:__sysconf:pfs:APP.ELF") == "hdd0:__sysconf:pfs:/");
  assert(workingDirectory("xfrom0:APP.ELF") == "xfrom:/");
  assert(workingDirectory("xfrom:/APP.ELF") == "xfrom:/");
  assert(workingDirectory("xfrom1:/apps/APP.ELF") == "xfrom1:/apps/");
  assert(workingDirectory("hdd0:__sysconf:pfs:/apps/APP.ELF") == "hdd0:__sysconf:pfs:/apps/");
  auto check = [](const string &device, const string &expected) {
    const string cwd = workingDirectory(device + "/apps/R3/APP.ELF");
    assert(cwd == expected + "/apps/R3/");
    const string file = cwd + "r3configurator.cnf";
    assert(locations(App::Settings, cwd, true, true).front() == file);
    disk.clear();
    views.clear();
    disk[file] = "video_mode=pal\ncustom_path=" + device + "/BOOT.ELF\n";
    presses = {Square, Down, Right, Start, Back, Back, OK};
    UI({cwd, true, true}).run();
    assert(presses.empty() && views.at(1).rows.at(0).value == "PAL");
    assert(views.at(1).rows.at(1).value == "Off");
    assert(disk.size() == 1);
    auto saved = Config::parse(disk.at(file));
    assert(saved.get("swap_buttons") == "1");
    assert(saved.get("custom_path") == device + "/BOOT.ELF");

    // Launch paths in edited files follow the launcher's own conventions.
    const string value = device + "/BOOT.ELF";
    auto config = Config::parse("LK_AUTO_E1=" + value + "\n", App::PS2BBL);
    assert(Config::parse(config.organized()).get("LK_AUTO_E1") == value);
  };
  for (const auto &device : Strings{"xfrom:", "xfrom0:"}) check(device, "xfrom:");
  for (const auto &device : Strings{"mx4sio:", "mx4sio0:", "mx4sio1:", "massX:", "massx:"})
    check(device, "mx4sio:");
  check("ata:", "ata0:");
  check("ata0:", "ata0:");
  check("ata1:", "ata1:");
  check("mass:", "usb0:");
  for (int unit = 0; unit <= 9; ++unit) {
    string suffix = std::to_string(unit) + ":";
    check("mass" + suffix, "usb" + suffix);
  }
}

void xfromLaunchPaths() {
  auto save = [](App app, const string &input) {
    const string file = "mc0:/test.cnf";
    disk.clear();
    disk[file] = input;
    Document doc;
    assert(doc.open(app, file) == Read::Ok && !doc.changed());
    assert(doc.save().empty() && disk.at(file) == input);
    doc.config.set("custom_path", "xfrom0:/untouched");
    assert(doc.save().empty() && !doc.changed());
    assert(doc.config.get("custom_path") == "xfrom0:/untouched");
    assert(doc.config.organized() == disk.at(file));
    return disk.at(file);
  };
  for (App app : {App::OSD, App::HOSD}) {
    auto saved = save(app, "name_OSDSYS_ITEM_1=xfrom0:/label\n"
                           "path1_OSDSYS_ITEM_1 = xfrom0:/My App.ELF\n"
                           "# path2_OSDSYS_ITEM_1=xfrom0:/backup.elf\n"
                           "arg_OSDSYS_ITEM_1=xfrom0:/literal\n"
                           "path_DKWDRV_ELF=xfrom0:/DKWDRV.ELF\n"
                           "path_DVDPLAYER_ELF=xfrom:/dvd.elf\npath_ESR_ELF=xfrom0:/esr.elf\n");
    assert(saved.find("name_OSDSYS_ITEM_1=xfrom0:/label") != string::npos);
    assert(saved.find("path1_OSDSYS_ITEM_1 = xfrom:/My App.ELF") != string::npos);
    assert(saved.find("# path2_OSDSYS_ITEM_1=xfrom:/backup.elf") != string::npos);
    assert(saved.find("arg_OSDSYS_ITEM_1=xfrom0:/literal") != string::npos);
    assert(saved.find("path_DKWDRV_ELF=xfrom:/DKWDRV.ELF") != string::npos);
    assert(saved.find("path_DVDPLAYER_ELF=xfrom:/dvd.elf\npath_ESR_ELF=xfrom:/esr.elf") != string::npos);
  }
  auto mbr = save(App::MBR, "boot_auto=xfrom0:/first.elf\nboot_auto=xfrom1:/second.elf\n"
                            "boot_start=cdrom\nboot_start_arg=-dkwdrv=xfrom0:/D.ELF\n"
                            "dvd_player_path=xfrom0:/dvd.elf\ndvd_esr_path=xfrom0:/esr.elf\n");
  assert(mbr.find("boot_auto=xfrom:/first.elf\nboot_auto=xfrom1:/second.elf") != string::npos);
  assert(mbr.find("boot_start_arg=-dkwdrv=xfrom:/D.ELF") != string::npos);
  assert(mbr.find("dvd_player_path=xfrom:/dvd.elf\ndvd_esr_path=xfrom:/esr.elf") != string::npos);
  auto psx = save(App::PSX, "lk_auto_e1=xfrom0:/boot.elf\nLK_R1_E1=xfrom0:/app.elf\n"
                            "ARG_R1_E1=xfrom0:/literal\nLOAD_IRX_E1=xfrom0:/mod.irx\n");
  assert(psx.find("lk_auto_e1=xfrom:/boot.elf") != string::npos);
  assert(psx.find("LK_R1_E1=xfrom:/app.elf\nARG_R1_E1=xfrom0:/literal") != string::npos);
  assert(psx.find("LOAD_IRX_E1=xfrom:/mod.irx") != string::npos);
  for (App app : {App::PS2BBL, App::FreeMC, App::FreeHD})
    assert(save(app, "LK_R1_E1=xfrom0:/app.elf\n").find("LK_R1_E1=xfrom0:/app.elf") != string::npos);
}

void videoSettings() {
  assert(Config::defaults(App::Settings).organized().find("video_mode_delay") == string::npos);
  disk.clear();
  views.clear();
  const string file = "mc0:/r3configurator.cnf";
  const string legacy = "video_mode=480p\n\n"
      "# Startup delay in milliseconds for non-native video modes (0-10000, 0 disables)\n"
      "video_mode_delay = 0\n\n# personal note\nvideo_mode_delay=9999\ncustom=keep\n";
  disk[file] = legacy;
  presses = {Square, Back, Back, OK};
  UI({"mc0:/", true, true}).run();
  assert(presses.empty() && disk.at(file) == legacy);
  assert(views.at(1).rows.at(0).value == "480p" && views.at(1).rows.at(1).title == "Swap buttons");
  presses = {Square, Right, Start, Back, Back, OK};
  UI({"mc0:/", true, true}).run();
  const auto &saved = disk.at(file);
  assert(presses.empty() && Config::parse(saved).get("video_mode") == "auto");
  assert(saved.find("video_mode_delay") == string::npos && saved.find("# Startup delay") == string::npos);
  assert(saved.find("# personal note") != string::npos && Config::parse(saved).get("custom") == "keep");
  assert(Config::parse("video_mode_delay=42\n", App::OSD).organized().find("video_mode_delay=42") != string::npos);
}

void deviceLoading() {
  disk.clear();
  driverLoads.clear();
  loadingViews.clear();
  framesWaited = 0;
  readyAfter = 24;
  const auto file = locations(App::HOSD, "mc0:/", true, true).front();
  disk[file] = "# existing\n";
  for (int i = 0; i < 2; ++i) {
    openTarget(App::HOSD);
    presses.push_back(Back);
    leaveTarget(App::HOSD);
    UI({"mc0:/", true, true}).run();
    assert(presses.empty() && framesWaited == 24 && driverLoads == Strings{"hdd0"});
    const auto &view = loadingViews.at(0);
    assert(view.title == "Initializing HDD modules..." && view.hints.circle.empty());
    assert(view.subtitle == "Loading HDD drivers and mounting __sysconf");
  }

  auto browse = [](const string &device, bool cancel) {
    const auto sources = locations(App::PS2BBL, "mc0:/", true, true);
    size_t index = 0;
    while (!starts(sources.at(index), device + ":")) ++index;
    framesWaited = 0;
    cancelWait = cancel;
    views.clear();
    presses.assign(5, Down);
    presses.push_back(OK);
    presses.insert(presses.end(), index, Down);
    presses.insert(presses.end(), {OK, Down, OK});
    if (!cancel) presses.push_back(Back);
    presses.push_back(Back);
    leaveTarget(App::PS2BBL);
    UI({"mc0:/", true, true}).run();
    assert(presses.empty() && driverLoads.back() == device);
    assert(framesWaited == (cancel ? 12 : 24));
    assert(loadingViews.back().title == "Waiting for device...");
    assert(loadingViews.back().subtitle.empty() && loadingViews.back().hints.circle == "Back");
    for (const auto &view : views) assert(view.page != Page::Notice);
  };
  for (auto device : {"usb0", "usb1", "mx4sio", "ata0", "ata1", "hdd0", "hdd1"})
    browse(device, false);
  browse("usb0", true);
  readyAfter = 0;
  cancelWait = false;
  framesWaited = 0;
}

void deviceErrors() {
  disk.clear();
  int before = writes;
  auto check = [](App target, const string &device, const string &expected, bool browse = false) {
    unavailable = device;
    views.clear();
    openTarget(target);
    if (browse) {
      presses.pop_back();
      presses.insert(presses.end(), {Down, OK});
    }
    const auto dialog = presses.size();
    if (browse) presses.push_back(Back);
    leaveTarget(target);
    UI({target == App::Settings ? device + "/" : "mc0:/", true, true}).run();
    assert(presses.empty() && views.at(dialog).title == "Failed to load:");
    assert(views.at(dialog).page == Page::Notice && views.at(dialog).subtitle == expected);
    SceneHistory history;
    history.enter(views.at(dialog - 1));
    assert(!history.enter(views.at(dialog)) && !history.enter(views.at(dialog + 1)));
    unavailable.clear();
  };
  check(App::HOSD, "hdd0:", "APA-formatted HDD");
  assert(framesWaited == 180);
  check(App::FreeHD, "hdd0:", "APA-formatted HDD");
  check(App::GSM, "mc0:", "Memory Card 1");
  check(App::PS2BBL, "mc0:", "Memory Card 1", true);
  check(App::Settings, "mc1:", "Memory Card 2");
  check(App::Settings, "mmce0:", "MMCE in slot 1");
  check(App::Settings, "mmce1:", "MMCE in slot 2");
  check(App::Settings, "mass:", "USB Mass Storage 1");
  check(App::Settings, "usb1:", "USB Mass Storage 2");
  check(App::Settings, "mx4sio:", "MX4SIO");
  check(App::Settings, "ata1:", "exFAT-formatted HDD 2");
  check(App::Settings, "xfrom:", "XFROM (PSX ONLY!)");
  assert(disk.empty() && writes == before);

  const auto file = locations(App::HOSD, "mc0:/", true, true).front();
  disk[file] = string("bad\0data", 8);
  check(App::HOSD, "", file);

  // Choosing an absent HDD for a launch key returns to the device picker.
  unavailable = "hdd0:";
  disk[locations(App::FreeMC, "mc0:/", true, true).front()] = "# empty\n";
  views.clear();
  openTarget(App::FreeMC);
  presses.insert(presses.end(), {Up, Up, OK, OK, OK, OK, Up, OK});
  const auto warning = presses.size();
  presses.insert(presses.end(), {Back, Back, Back, Back});
  leaveTarget(App::FreeMC);
  UI({"mc0:/", true, true}).run();
  unavailable.clear();
  assert(presses.empty() && views.at(warning).page == Page::Notice);
  assert(views.at(warning).subtitle == "APA-formatted HDD");
  assert(views.at(warning + 1).page == Page::Browser);
  assert(writes == before);
  disk.clear();
}

void deviceChoices() {
  cards[0] = false;
  cards[1] = true;
  disk.clear();
  views.clear();
  presses = {Down, Down, OK, OK, Back, Back, Back, OK};
  UI({"mc0:/", true, true}).run();
  assert(presses.empty() && views[3].rows.size() == 2);
  assert(views[3].rows[0].title == "Memory Card 2" && views[3].rows[1].title == "XFROM (PSX ONLY!)");
  assert(views[4].rows[0].title == "OSDMENU.CNF" && views[4].rows[1].title == "OSDGSM.CNF");

  // One usable card on a retail console goes straight to the file choices.
  views.clear();
  presses = {Down, OK, OK, Start, Back, Back, Back, OK};
  UI({"mc0:/", false, false}).run();
  assert(presses.empty() && views[2].title == "Which file?" && disk.count("mc1:/SYS-CONF/OSDMENU.CNF"));

  for (bool psx : {false, true}) {
    views.clear();
    listed.clear();
    disk.clear();
    presses.assign(psx ? 6 : 5, Down);
    size_t which = presses.size() + 1;
    presses.insert(presses.end(), {OK, OK, Down, OK, OK, Start, Back, Back, Back, OK});
    UI({"usb1:/apps/", true, true}).run();
    assert(presses.empty());
    const auto &devices = views[which];
    assert(devices.title == "Which device?" && devices.rows.front().title == "Memory Card 2");
    assert(devices.subtitle.find(psx ? "PSXBBL" : "PS2BBL") != string::npos);
    for (const auto &row : devices.rows) {
      assert(row.title != "Memory Card 1" && row.title != "MMCE in slot 1");
      assert(row.title != "USB Mass Storage 1");
    }
    const auto &choices = views[which + 1];
    assert(choices.rows.size() == 2 && choices.rows[1].title == "Browse CONFIG.INI (CWD)");
    assert(choices.rows[0].title == (psx ? "mc1:/SYS-CONF/PSXBBL.INI" : "mc1:/SYS-CONF/PS2BBL.INI"));
    assert(listed == Strings{"mc1:/"} && disk.count("mc1:/CONFIG.INI"));
  }
  // Back restores the selected folder, and a second Enter reopens it.
  listed.clear();
  disk.clear();
  views.clear();
  presses.assign(5, Down);
  presses.insert(presses.end(), {OK, OK, Down, OK, Down, OK, Back, OK, OK, Start, Back, Back, Back, OK});
  UI({"usb1:/apps/", true, true}).run();
  const Strings expected = {"mc1:/", "mc1:/PROFILE/", "mc1:/", "mc1:/PROFILE/"};
  assert(presses.empty() && listed == expected && disk.count("mc1:/PROFILE/CONFIG.INI"));
  SceneHistory history;
  Strings folders;
  for (const auto &view : views)
    if (history.enter(view) && view.page == Page::Browser) folders.push_back(view.title);
  assert(folders == expected);

  cards[1] = false;
  views.clear();
  presses = {Down, OK, Back, OK};
  UI({"usb0:/", false, false}).run();
  assert(presses.empty() && views[2].page == Page::Notice && views[2].subtitle == "No devices");
  cards[0] = cards[1] = true;
}

void launchLists() {
  for (App target : {App::FreeMC, App::FreeHD, App::PS2BBL, App::PSX}) {
    disk.clear();
    views.clear();
    auto file = locations(target, "mc0:/", true, true).front();
    string prefix = bbl(target) ? "AUTO" : "Auto";
    disk[file] = "LK_" + prefix + "_E3 = mc0:/BOOT.ELF\n";
    if (bbl(target)) disk[file] += "ARG_AUTO_E3 = -appid\nLK_TRIANGLE_E1 = $CREDITS\n";
    openTarget(target);
    size_t category = presses.size();
    presses.insert(presses.end(), {OK, Back});
    presses.insert(presses.end(), bbl(target) ? 2 : 4, Down);
    presses.push_back(OK);
    size_t buttons = presses.size();
    presses.insert(presses.end(), {Back, Up, OK});
    size_t automatic = presses.size();
    presses.insert(presses.end(), bbl(target) ? 4 : 3, Down);
    presses.insert(presses.end(), {L1, Start, Back});
    leaveTarget(target);
    UI({"mc0:/", true, true}).run();
    assert(presses.empty());
    if (bbl(target)) {
      assert(views[category].rows.size() == 3);
      assert(views[category+1].rows.back().title == "Edit IRX entries");
      assert(views[buttons].rows.front().title == "Credits");
    }
    assert(views[buttons].rows.size() == 16 && views[buttons].rows.front().icon == "triangle");
    assert(views[buttons].rows.back().icon == "start" && views[buttons].rows.back().triangle.empty());
    assert(views[automatic].rows.size() == (bbl(target) ? 12 : 4));
    assert(views[automatic].rows[bbl(target) ? 4 : 3].title == "mc0:/BOOT.ELF");
    auto saved = Config::parse(disk[file]);
    assert(saved.get("LK_" + prefix + "_E3").empty());
    assert(saved.get("LK_" + prefix + "_E2") == "mc0:/BOOT.ELF");
    if (bbl(target)) assert(saved.get("ARG_AUTO_E2") == "-appid" && saved.get("LK_TRIANGLE_E1") == "$CREDITS");
  }
}

void navigation() {
  // Travel through the real UI and verify both directions, including same-title pages.
  for (App app : {App::FreeMC, App::FreeHD, App::MBR, App::PS2BBL, App::PSX}) {
    disk.clear();
    views.clear();
    disk[locations(app, "mc0:/", true, true).front()] = "# empty\n";
    openTarget(app);
    presses.insert(presses.end(), freeBoot(app) ? 2 : 1, Up);
    presses.insert(presses.end(), {OK, OK});
    size_t paths = presses.size();
    if (bbl(app)) presses.push_back(Down); // Skip the name row.
    presses.push_back(OK);
    size_t picker = presses.size();
    presses.insert(presses.end(), {Back, Back, Back, Back});
    leaveTarget(app);
    UI({"mc0:/", true, true}).run();
    assert(presses.empty());
    SceneHistory history;
    assert(views[paths - 1].page == Page::LaunchKeys);
    history.enter(views[paths - 1]);
    assert(views[paths].page == Page::Paths && history.enter(views[paths]));
    if (bbl(app)) assert(!history.enter(views[paths + 1]));
    assert(views[picker].title == views[paths].title);
    assert(views[picker].page == Page::PathPicker && history.enter(views[picker]));
    assert(views[picker + 1].page == Page::Paths && history.enter(views[picker + 1]));
    assert(views[picker + 2].page == Page::LaunchKeys && history.enter(views[picker + 2]));
  }

  for (App app : {App::OSD, App::HOSD, App::MBR, App::PS2BBL, App::PSX}) {
    disk.clear();
    views.clear();
    auto file = locations(app, "mc0:/", true, true).front();
    openTarget(app);
    if (bbl(app)) {
      disk[file] = "LK_TRIANGLE_E1 = mc0:/BOOT.ELF\n";
      presses.insert(presses.end(), {Up, OK, OK, Down, OK, Down, OK});
    } else if (app == App::MBR) {
      disk[file] = "boot_start = mc0:/BOOT.ELF\n";
      presses.insert(presses.end(), {Up, OK, Down, OK, Down, OK});
    } else {
      disk[file] = "name_OSDSYS_ITEM_1 = Example\npath1_OSDSYS_ITEM_1 = mc0:/BOOT.ELF\n";
      presses.insert(presses.end(), {Up, OK, OK, Up, OK});
    }
    size_t args = presses.size();
    presses.insert(presses.end(), {OK, Back, Back, Back, Back, Back});
    leaveTarget(app);
    UI({"mc0:/", true, true}).run();
    assert(presses.empty());
    SceneHistory history;
    assert(views[args].page == Page::Arguments);
    history.enter(views[args]);
    assert(views[args + 1].title == views[args].title);
    assert(views[args + 1].page == Page::ArgumentPicker && history.enter(views[args + 1]));
    assert(views[args + 2].page == Page::Arguments && history.enter(views[args + 2]));
  }
}

void resetPopups() {
  for (App app : {App::Settings, App::OSD, App::HOSD, App::FreeMC, App::FreeHD}) {
    disk.clear();
    views.clear();
    bool colors = app == App::Settings;
    auto file = locations(app, "mc0:/", true, true).front();
    disk[file] = "# defaults\n";
    openTarget(app);
    if (!colors) presses.insert(presses.end(), {Down, OK});
    // Walk all nine colors or the six coordinates and two cursor settings.
    int count = colors ? 9 : 8;
    if (!colors) presses.insert(presses.end(), freeBoot(app) ? 2 : 3, Down);
    for (int i = 0; i < count; ++i) {
      if (colors || i) presses.push_back(colors ? Up : Down);
      presses.push_back(Triangle);
      if (i + 1 < count) presses.push_back(Back);
    }
    presses.insert(presses.end(), {Down, OK, Start, Back});
    leaveTarget(app);
    UI({"mc0:/", true, true}).run();
    assert(presses.empty());
    int popups = 0;
    for (const auto &view : views) {
      const auto &panel = view.popup;
      if (panel.anchor != Triangle) continue;
      assert(panel.title.empty() && panel.rows.size() == 2 && panel.hints.triangle == "Reset");
      assert(panel.rows[0].title == (colors ? "Default" : "Patched defaults"));
      assert(panel.rows[1].title == (colors ? "Button colors" : "PS2 defaults"));
      if (panel.selected == 0) ++popups;
    }
    assert(popups == count);
    auto saved = Config::parse(disk[file]);
    if (colors) assert(saved.get("cross") == "365172" && saved.get("circle") == "933624");
    else assert(saved.get("OSDSYS_menu_x") == "430" && saved.get("OSDSYS_enter_x") == "-1");
  }
}

void exitControls() {
  for (const auto &swap : Strings{"0", "1"}) {
    disk.clear();
    views.clear();
    disk["mc0:/r3configurator.cnf"] = "swap_buttons=" + swap + "\n";
    int before = writes;
    presses = {Down, Back, Square, Start, Triangle, Back, Back, OK};
    UI({"mc0:/", true, true}).run();
    assert(presses.empty() && writes == before);
    assert(views[2].scene == Scene::Exit && views[3].scene == Scene::Exit && views[4].scene == Scene::Exit);
    assert(views[2].background == views[1].background && views[2].rows.size() == views[1].rows.size());
    assert(views[5].scene == Scene::Exit && views[5].hints.triangle.empty());
    assert(views[6].scene == Scene::Main && views[6].background == views[1].background);
    assert(views[7].scene == Scene::Exit);
  }
}

void mainLanguage() {
  disk.clear();
  views.clear();
  const string file = "mc0:/r3configurator.cnf";
  disk[file] = "default_language=en\n";
  presses = {L1, R1, Square, Down, Down, Right, Start, Back, Back, OK};
  UI({"mc0:/", true, true}).run();
  assert(presses.empty());
  for (int i = 0; i < 3; ++i)
    assert(views[i].page == Page::Main && views[i].hints.square == "Settings");
  assert(Config::parse(disk.at(file)).get("default_language") == "de");
  const auto &main = views[views.size() - 2];
  assert(main.page == Page::Main && main.hints.square == "Einstellungen");
}

void overlays() {
  disk.clear();
  views.clear();
  disk["mc0:/r3configurator.cnf"] = "default_language=en\nkeyboard_layout=qwerty\nshow_egsm=1\n";
  presses = {Square, Down, Down, Down, OK, Start, Back, Back, OK};
  UI({"mc0:/", true, true}).run();
  assert(presses.empty() && views[0].rows.size() == 7 && views[5].rows[3].value == "DVORAK");
  assert(Config::parse(disk["mc0:/r3configurator.cnf"]).get("keyboard_layout") == "dvorak");

  for (auto app : {App::OSD, App::HOSD}) {
    disk.clear();
    views.clear();
    string file = locations(app, "mc0:/", true, true).front();
    disk[file] = "OSDSYS_left_cursor=\n";
    openTarget(app);
    presses.insert(presses.end(), {Down, OK, Down, Down, Down, Triangle});
    size_t reset = presses.size();
    presses.push_back(Back);
    presses.insert(presses.end(), 8, Down);
    presses.insert(presses.end(), {OK, Select});
    size_t glyph = presses.size();
    presses.insert(presses.end(), {Down, OK, Square, OK, Square, OK, Back, Start, Start, Back});
    leaveTarget(app);
    UI({"mc0:/", true, true}).run();
    assert(presses.empty());
    assert(views[reset].scene == Scene::Editor && views[reset].popup.anchor == Triangle);
    assert(views[reset].popup.rows.at(0).title == "Patched defaults" && views[reset].rows[3].title == "Menu X");
    assert(views[glyph].scene == Scene::Keyboard && views[glyph].popup.glyphs);
    assert(views[glyph].popup.rows.at(1).value == "\a" && views[glyph].popup.title == "Glyphs 1/3");
    const auto &symbols = views[glyph + 3].popup;
    assert(symbols.title == "Glyphs 2/3" && symbols.rows[1].title == "o000");
    assert(symbols.rows[1].help == (app == App::HOSD ? "Double-chevron opening quote" : "Down Shafted Arrow"));
    assert(views[glyph + 5].popup.title == "Glyphs 3/3");
    SceneHistory history;
    history.enter(views[reset - 1]);
    assert(!history.enter(views[reset]) && !history.enter(views[reset + 1]));
    assert(history.enter(views[glyph - 1]));
    for (size_t i = glyph; i <= glyph + 7; ++i) assert(!history.enter(views[i]));
    assert(Config::parse(disk[file]).get("OSDSYS_left_cursor") == "\ac0\ao000\ar");
  }
}

void discLaunchers() {
  for (App app : {App::FreeMC, App::FreeHD, App::PS2BBL, App::PSX}) {
    for (auto &group : schema(app))
      for (auto &field : group)
        assert(field.key != "OSDSYS_browser_launcher" && field.key != "path_DVDPLAYER_ELF" &&
               field.key != "path_ESR_ELF" && field.key != "dvd_player_path" && field.key != "dvd_esr_path");
  }
  for (App app : {App::OSD, App::HOSD, App::MBR}) {
    bool mbr = app == App::MBR;
    string player = mbr ? "dvd_player_path" : "path_DVDPLAYER_ELF";
    string esr = mbr ? "dvd_esr_path" : "path_ESR_ELF";
    auto groups = schema(app);
    const auto &disc = groups.back();
    assert(disc.at(disc.size() - 2).key == player && disc.back().key == esr);
    auto defaults = Config::defaults(app);
    assert(defaults.get("OSDSYS_browser_launcher") == (mbr ? "" : "1"));
    assert(defaults.get(player, "unset") == "unset" && defaults.get(esr, "unset") == "unset");

    disk.clear();
    string file = locations(app, "mc0:/", true, true).front();
    disk[file] = "# existing config\n";
    openTarget(app);
    if (!mbr) {
      assert(groups[1][1].key == "OSDSYS_browser_launcher");
      presses.insert(presses.end(), {Down, OK, Down, OK, Back});
    }
    // Use the last two rows to select a wildcard DVD Player path and a fixed ESR path.
    presses.insert(presses.end(), {Down, OK, Up, OK, OK, OK, OK, Back, Up, OK, OK, OK, OK, OK,
                                   Start, Back});
    leaveTarget(app);
    UI({"mc0:/", true, true}).run();
    auto saved = Config::parse(disk[file]);
    assert(presses.empty() && starts(disk[file], "# existing config\n"));
    assert(saved.get("OSDSYS_browser_launcher") == (mbr ? "" : "0"));
    assert(saved.get(player) == "mc?:/BOOT.ELF" && saved.get(esr) == "mc0:/BOOT.ELF");

    // Reopen, reset both overrides, and leave the other settings alone.
    openTarget(app);
    presses.push_back(Down);
    if (!mbr) presses.push_back(Down);
    presses.insert(presses.end(), {OK, Up, Triangle, Up, Triangle, Start, Back});
    leaveTarget(app);
    UI({"mc0:/", true, true}).run();
    saved = Config::parse(disk[file]);
    assert(presses.empty() && saved.get(player, "unset") == "unset" && saved.get(esr, "unset") == "unset");
    assert(saved.get("OSDSYS_browser_launcher") == (mbr ? "" : "0"));
  }
}

void dvdPaths() {
  for (App app : {App::OSD, App::HOSD, App::MBR}) {
    disk.clear();
    views.clear();
    bool mbr = app == App::MBR;
    string file = locations(app, "mc0:/", true, true).front();
    string player = mbr ? "dvd_player_path" : "path_DVDPLAYER_ELF";
    disk[file] = player + " = mc0:/PLAYER.ELF\n";
    if (!mbr) disk[file] += "name_OSDSYS_ITEM_1 = Movies\n";

    // Pick dvd for the first menu entry or the MBR START key.
    openTarget(app);
    presses.insert(presses.end(), {Up, OK});
    if (mbr) presses.insert(presses.end(), {Down, OK, OK});
    else presses.insert(presses.end(), {OK, Down, OK, OK});
    size_t picker = presses.size();
    presses.insert(presses.end(), mbr ? 3 : 5, Down);
    presses.insert(presses.end(), {OK, Start, Back});
    leaveTarget(app);
    UI({"mc0:/", true, true}).run();
    assert(presses.empty());
    assert(views[picker - 1].rows.empty() && views[picker - 1].hints.cross == "Insert");
    if (!mbr) assert(views[picker - 2].rows[1].title == "Paths");
    const auto &rows = views[picker].rows;
    if (mbr) {
      assert(rows.at(4).title == "Browser 2.0 / HOSDMenu");
      assert(rows.at(5).title == "PlayStation Broadband Navigator");
      assert(rows.at(6).title == "XOSD (PSX ONLY!)");
      assert(rows.at(7).title == "OSDMenu (PSX ONLY!)");
    } else assert(rows.at(3).title == "Poweroff");
    size_t dvdIndex = mbr ? 3 : 5;
    assert(rows.at(dvdIndex - 1).title == "Launch disc with overrides");
    const auto &dvd = rows.at(dvdIndex);
    assert(dvd.title == "DVD Player / ESR" && dvd.value.empty());
    assert(dvd.help == " Starts the DVD Player or an ESR launcher.");
    auto &paths = views[picker + dvdIndex + 1];
    assert(paths.rows.size() == 1 && paths.rows.front().title == "DVD Player / ESR");

    auto config = Config::parse(disk[file]);
    assert(config.get(mbr ? "boot_start" : "path1_OSDSYS_ITEM_1") == "dvd");
    assert(config.get(player) == "mc0:/PLAYER.ELF");
    auto entries = config.entries(app, mbr ? Section{Group::Launch, "start"} : Section{Group::Menu});
    assert(entries.size() == 1 && entries[0].slots.size() == 1);
    assert(entries[0].slots[0].path.text == "dvd" && !entries[0].off);
  }
}

void entryActions() {
  disk.clear();
  views.clear();
  string file = "mc0:/SYS-CONF/OSDMENU.CNF";
  disk[file] = "name_OSDSYS_ITEM_1 = Movies\npath1_OSDSYS_ITEM_1 = mass:/Movies.elf\n";
  openTarget(App::OSD);
  presses.insert(presses.end(), {Up, OK, OK, Down, OK, Square, OK, OK, Down, OK});
  size_t folder = presses.size();
  presses.insert(presses.end(), {Down, OK, OK, Back, Start, Back});
  leaveTarget(App::OSD);
  UI({"mc0:/", true, true}).run();
  assert(presses.empty() && views[10].rows.size() == 1 && views[10].hints.square == "Actions");
  assert(views[11].popup.rows.front().title == "Insert");
  assert(views[11].popup.title.empty() && views[11].popup.hints.square == "Actions");
  const auto &rows = views[folder].rows;
  assert(rows.size() == 2 && rows[0].title == "BOOT.ELF" && rows[0].value.empty());
  assert(rows[1].title == "PROFILE" && rows[1].value.empty());
  auto cfg = Config::parse(disk[file]);
  assert(cfg.get("path1_OSDSYS_ITEM_1") == "mass:/Movies.elf");
  assert(cfg.get("path2_OSDSYS_ITEM_1") == "mc1:/PROFILE/BOOT.ELF");

  views.clear();
  disk[file] = "name_OSDSYS_ITEM_1 = Exit\n";
  openTarget(App::OSD);
  presses.insert(presses.end(), {Up, OK, OK, Down, OK, OK, Down, Down, Down, OK,
             Start, Back});
  leaveTarget(App::OSD);
  UI({"mc0:/", true, true}).run();
  assert(presses.empty() && views[15].rows.front().title == "Poweroff");
  assert(Config::parse(disk[file]).get("path1_OSDSYS_ITEM_1") == "POWEROFF");

  disk.clear();
  views.clear();
  string ini = "mc0:/SYS-CONF/PS2BBL.INI";
  disk[ini] = "LK_AUTO_E1 = $CREDITS\n";
  openTarget(App::PS2BBL);
  presses.insert(presses.end(), {Down, OK, Down, Down, OK, OK,
             Down, Down, Down, Down, Down, OK, Start, Back});
  leaveTarget(App::PS2BBL);
  UI({"mc0:/", true, true}).run();
  assert(presses.empty() && views[12].rows.at(2).title == "Credits");
  assert(views[13].title == "Credits" && views[14].subtitle == "Credits");
  assert(views[14].rows.at(5).title == "Check HDD");
  assert(views[20].rows.at(2).title == "Check HDD");
  assert(Config::parse(disk[ini]).get("LK_AUTO_E1") == "$HDDCHECKER");
}

void saveTransitions() {
  // Save from a submenu, recover from a failed write, cancel once and save on exit.
  disk.clear();
  views.clear();
  failWrite = "mc0:/SYS-CONF/OSDMENU.CNF";
  disk[failWrite] = "OSDSYS_video_mode=AUTO\n";
  openTarget(App::OSD);
  presses.insert(presses.end(), {OK, Right, Start});
  size_t failed = presses.size();
  presses.insert(presses.end(), {OK, Back, Back, Back, OK});
  leaveTarget(App::OSD);
  UI({"mc0:/", true, true}).run();
  assert(presses.empty() && failWrite.empty());
  assert(views[failed - 1].page == Page::Fields && views[failed].title == "Save failed");
  assert(views[failed + 1].page == Page::Categories);
  assert(views[failed + 2].title == "Save changes before leaving?");
  assert(views[failed + 3].page == Page::Categories);
  assert(views[failed + 4].page == Page::SaveDialog && views[failed + 5].title == "Saved");
  assert(views[failed + 6].page == Page::ConfigFile);
  SceneHistory history;
  history.enter(views[failed - 1]);
  for (size_t i = failed; i <= failed + 6; ++i) assert(!history.enter(views[i]));
  assert(views[failed + 7].page == Page::ConfigDevice && history.enter(views[failed + 7]));
}

void controller() {
  disk.clear();
  writes = 0;
  string file = "mc0:/SYS-CONF/OSDMENU.CNF";
  disk[file] = "OSDSYS_video_mode=AUTO\n# untouched\n";
  openTarget(App::OSD);
  presses.insert(presses.end(), {OK, Right, Start, Back});
  leaveTarget(App::OSD);
  UI({"mc0:/", true, true}).run();
  assert(presses.empty() && disk[file] == "# [Global]\nOSDSYS_video_mode=PAL\n# untouched\n");
  int count = writes;
  openTarget(App::OSD);
  presses.insert(presses.end(), {OK, Right, Back, Back, Triangle});
  leaveTarget(App::OSD);
  UI({"mc0:/", true, true}).run();
  assert(presses.empty() && writes == count);
  // Create a FreeMCBoot AUTO launch key through the browser and choose mc?:.
  openTarget(App::FreeMC);
  presses.insert(presses.end(), {Down, Down, Down, OK, Down, OK, OK, OK, OK, OK, Start, Back});
  leaveTarget(App::FreeMC);
  UI({"mc0:/", true, true}).run();
  assert(presses.empty());
  assert(Config::parse(disk["mc0:/SYS-CONF/FREEMCB.CNF"]).get("LK_Auto_E1") == "mc?:/BOOT.ELF");

  // Every target should open, save a fresh file and confirm exit.
  const App order[] = {App::FreeMC, App::FreeHD, App::OSD, App::MBR, App::HOSD,
                       App::PS2BBL, App::PSX, App::GSM, App::Settings};
  for (int i = 0; i < 9; ++i) {
    disk.clear();
    screens.clear();
    views.clear();
    App target = order[i];
    openTarget(target);
    presses.push_back(Start);
    size_t saved = presses.size();
    presses.push_back(Back);
    leaveTarget(target);
    UI({"mc0:/", true, true}).run();
    assert(presses.empty() && disk.size() == 1);
    assert(disk.count(locations(target, "mc0:/", true, true).front()));
    assert(views[saved - 1].scene == Scene::Editor);
    assert(views[saved].page == Page::Notice && screens[saved] == "Saved");
    assert(views[saved].subtitle == locations(target, "mc0:/", true, true).front());
    SceneHistory history;
    history.enter(views[saved - 1]);
    assert(!history.enter(views[saved]));
    assert(!history.enter(views[saved + 1]));
    assert(history.enter(views[saved + 2]));
  }

  // Entering and leaving the menu editor must not rewrite comments or spacing.
  disk.clear();
  disk[file] = "name_OSDSYS_ITEM_1=Hello\n# notes\npath1_OSDSYS_ITEM_1 = mc0:/BOOT.ELF\n";
  count = writes;
  openTarget(App::OSD);
  presses.insert(presses.end(), {Up, OK, OK, Back, Back, Back});
  leaveTarget(App::OSD);
  UI({"mc0:/", true, true}).run();
  assert(presses.empty() && writes == count);

  // Editing a nested slot then pressing START must flush the nested changes first.
  disk["mc0:/SYS-CONF/PS2BBL.INI"] = "LK_AUTO_E1 = mc0:/BOOT.ELF\nARG_AUTO_E1 = -appid\n";
  openTarget(App::PS2BBL);
  presses.insert(presses.end(), {Down, OK, Down, Down, OK, Down, OK, Triangle, Start, Back});
  leaveTarget(App::PS2BBL);
  UI({"mc0:/", true, true}).run();
  assert(presses.empty() && disk["mc0:/SYS-CONF/PS2BBL.INI"].find("# ARG_AUTO_E1 = -appid") != string::npos);
}
} // namespace r3

int main() {
  r3::controls();
  r3::buttonEdges();
  r3::logoTiming();
  r3::transitionGeometry();
  r3::stickDeadZones();
  r3::formats();
  r3::organizedFiles();
  r3::storage();
  r3::recovery();
  r3::pathlessNames();
  r3::editorSaves();
  r3::interface();
  r3::newConfigurations();
  r3::workingDirectoryAliases();
  r3::xfromLaunchPaths();
  r3::videoSettings();
  r3::deviceLoading();
  r3::deviceErrors();
  r3::deviceChoices();
  r3::launchLists();
  r3::navigation();
  r3::resetPopups();
  r3::exitControls();
  r3::mainLanguage();
  r3::overlays();
  r3::discLaunchers();
  r3::dvdPaths();
  r3::entryActions();
  r3::saveTransitions();
  r3::controller();
  std::puts("Native configuration, storage and controller tests passed.");
}
