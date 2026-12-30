#include "ui.hpp"
#include "layout.hpp"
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
  if (path == "usb0:/") files.push_back({"GAME.ISO", false});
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
string languageData(const string &code, bool firstLineOnly) {
  std::ifstream file("res/lang/" + code + ".lang");
  assert(file);
  if (firstLineOnly) {
    string first;
    std::getline(file, first);
    return first;
  }
  return {std::istreambuf_iterator<char>(file), {}};
}
Key UI::waitKey(const View &view, int selection) {
  assert(view.scene != Scene::Dialog || view.title != "Remove");
  for (const auto &row : view.rows) assert(!starts(row.title, "+ "));
  screens.push_back(view.title);
  views.push_back(view);
  if (presses.empty()) {
    std::fprintf(stderr, "Unexpected screen %s, selection %d\n", view.title.c_str(), selection);
    std::abort();
  }
  if (!view.rows.empty()) {
    assert(selection >= 0 && selection < int(view.rows.size()));
    assert(!view.rows[selection].heading);
  }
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

void menuLayout() {
  const int modes[][3] = {{448, 12, 13}, {480, 13, 14}, {512, 14, 16}};
  for (const auto &[height, editorRows, listRows] : modes) {
    MenuLayout layout(height);
    assert(layout.headerY + layout.offsetY == 28);
    assert(layout.buttonsY + layout.offsetY == height - 41);
    assert(layout.helperY + 31 == layout.buttonsY);
    for (bool editor : {false, true}) {
      const auto [top, step, visible, first] = layout.list(editor, 0, 0);
      assert(first == 0 && top + layout.offsetY == 78);
      assert(visible == (editor ? editorRows : listRows));
      assert(top + visible * step + 10 <= layout.helperY);
      assert(top + (visible + 1) * step + 10 > layout.helperY);
      for (int count : {1, visible, visible + 1, 50}) {
        for (int sel = 0; sel < count; ++sel) {
          int start = layout.list(editor, count, sel).first;
          assert(start >= 0 && start <= sel && sel < start + visible);
          if (count <= visible) assert(start == 0);
          else if (sel == count - 1) assert(start == count - visible);
        }
      }
    }
  }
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
        for (int height : {448, 480, 512}) {
          MenuLayout layout(height);
          assert(rotation.project(320, 224).y + layout.offsetY == height / 2);
          for (int x : {32, 608}) for (int y : {layout.headerY - 4, layout.helperY + 24}) {
            auto corner = rotation.project(x, y);
            assert(corner.x >= -.001f && corner.x <= 640.001f);
            assert(corner.y + layout.offsetY >= -.001f && corner.y + layout.offsetY <= height + .001f);
          }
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
  const auto english = Config::parse(languageData("en"));
  for (const auto &code : languages) {
    const auto lang = Config::parse(languageData(code));
    assert(lang.lines.front().key == "language_name");
    std::map<string, string> messages;
    for (const auto &line : lang.lines) {
      if (line.hashes || line.raw.empty()) continue;
      assert(!line.key.empty() && !line.value.empty());
      assert(messages.emplace(line.key, line.value).second);
    }
    for (const auto &line : english.lines) {
      if (line.hashes || line.key.empty()) continue;
      const auto &text = messages.at(line.key);
      for (const string token : {"%s", "PS?BBL", "-dev9=NICHDD", "SCPN_601.60", "LOAD_IRX_E#",
                                 "smb.cnf", "nfs.cnf", "IPCONFIG.DAT", "r0.00", "p00", "w1"}) {
        auto occurrences = [&](const string &s) {
          int count = 0;
          for (size_t i = 0; (i = s.find(token, i)) != string::npos; i += token.size()) ++count;
          return count;
        };
        assert(occurrences(text) == occurrences(line.value));
      }
    }
    if (code == "pl") assert(messages.count("menu_entries.path_few") &&
                             messages.count("menu_entries.entry_few") && messages.count("common.seconds_many"));
    assert(!lang.get("language_name").empty());
    assert(!lang.get("menu_entries.path_many").empty());
    assert(!lang.get("path_picker.dvd_hint").empty());
    assert(!lang.get("options_osdmenu.OSDSYS_boot.label").empty());
    for (string option : {"options_osdmenu.OSDSYS_browser_launcher", "options_osdmenu.path_DVDPLAYER_ELF",
                          "options_osdmenu.path_ESR_ELF", "options_osdmbr.dvd_player_path", "options_osdmbr.dvd_esr_path"}) {
      assert(!lang.get(option + ".label").empty() && !lang.get(option + ".desc").empty());
    }
  }
}

void configLookups() {
  for (auto app : {App::PS2BBL, App::PSX, App::FreeMC, App::FreeHD, App::MBR}) {
    const auto buttons = hotkeys(app);
    string text = "unknown=preserve\n# unrelated\n";
    for (const auto &key : buttons) {
      if (app == App::MBR) {
        text += "boot_" + key + "=first\n# boot_" + key + "=second\n";
        text += "arg_boot_" + key + "=legacy\nboot_" + key + "_arg2=new\n";
      } else {
        text += "LK_" + key + "_E1=one\n# lk_" + key + "_e1=alt\n";
        text += "## LK_" + key + "_E3=three\nNAME_" + key + "=App\narg_" + key + "_E3=opt\n";
      }
    }
    const auto cfg = Config::parse(text, app);
    const auto all = cfg.launchEntries(app, buttons);
    assert(all.size() == buttons.size());
    for (size_t i = 0; i < buttons.size(); ++i) {
      Section section{Group::Launch, buttons[i]};
      const auto single = cfg.entries(app, section);
      assert(all[i] == single.front() && all[i].slots.size() == 2);
      assert(all[i].slots[0].path.source.line == single.front().slots[0].path.source.line);
      assert(all[i].slots[0].path.source.alternatives == single.front().slots[0].path.source.alternatives);
    }
  }

  for (const auto &text : Strings{"", "\r\n", "a = b", "\xef\xbb\xbf# note\r\na = b\nother=2\r"}) {
    auto cfg = Config::parse(text);
    assert(cfg.matchesText(text) && cfg.matchesText(text + string(3, '\0')));
    assert(!cfg.matchesText(text + "\n"));
    cfg.set("extra", "value", 2);
    assert(!cfg.matchesText(text) && cfg.matchesText(cfg.serialize()));
    cfg.lines.pop_back();
    assert(cfg.matchesText(text));
  }
}

void organizedFiles() {
  // The bundled settings must already match the layout the editor writes.
  std::ifstream file("r3configurator.cnf", std::ios::binary);
  assert(file);
  string settings(std::istreambuf_iterator<char>{file}, {});
  auto bundled = Config::parse(settings);
  assert(bundled.organized() == settings);
  assert(settings.find("# [Global]") != string::npos);
  assert(settings.find("video_mode_delay") == string::npos);

  auto check = [](App app, const string &input, const Strings &expected) {
    auto cfg = Config::parse(input, app);
    assert(cfg.serialize() == input);
    auto saved = cfg.organized();
    assert(saved.find("# [") != string::npos && saved.front() != '[' && saved.find("\n[") == string::npos);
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
    check(app, "LK_AUTO_E1=mass:/NHDDL.ELF\nARG_AUTO_E1=-GSM=fp1\nARG_AUTO_E1=-appId\n"
               "ARG_AUTO_E1=-mode=usb\n# ARG_AUTO_E1=-dev9=NIC\nARG_AUTO_E1=game\n"
               "LK_AUTO_E2=app\nARG_AUTO_E2=-titleid=1\nARG_AUTO_E2=other\n",
          {"-mode=usb", "game", "-appId", "# ARG_AUTO_E1=-dev9=NIC", "-GSM=fp1", "LK_AUTO_E2", "other", "-titleid=1"});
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
    check(app, "name_OSDSYS_ITEM_1=App\npath1_OSDSYS_ITEM_1=a\narg_OSDSYS_ITEM_1=-gsm=fp2\n"
               "arg_OSDSYS_ITEM_1=-dev9=NIC\narg_OSDSYS_ITEM_1=--kernel\narg_OSDSYS_ITEM_1=linux\n"
               "arg_OSDSYS_ITEM_1=-patinfo\narg_OSDSYS_ITEM_1=-noflags\n",
          {"--kernel", "linux", "-noflags", "-dev9=NIC", "-patinfo", "-gsm=fp2"});
    check(app, "name_OSDSYS_ITEM_10=X\r\npath1_OSDSYS_ITEM_10=dvd\r\npath2_OSDSYS_ITEM_1=b\r\narg_OSDSYS_ITEM_1=foo=bar\r\n"
          "OSDSYS_menu_x=320\r\nname_OSDSYS_ITEM_1=Game\r\npath1_OSDSYS_ITEM_1=a\r\n"
          "OSDSYS_video_mode=PAL\r\nOSDSYS_video_mode=NTSC\r\n",
          {"# [Global]\r\n", "mode=PAL\r\n", "mode=NTSC\r\n", "# [Custom menu]\r\n", "OSDSYS_menu_x=320\r\n", "# [Menu entries]\r\n",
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
        {"prefer_bbn", "# [Auto boot]", "boot_auto", "boot_auto_arg1 = -dev9=NICHDD",
         "# [Launch keys]", "boot_start=b", "boot_start=a", "boot_start_arg1"});
  check(App::MBR, "boot_start=$PSBBN\nboot_start_arg1=-noflags\nboot_start_arg2=-gsm=fp1\n"
                  "boot_start_arg3=-dev9=NIC\narg_boot_start=game\n# keep\nboot_start_arg5=-psxmode\n"
                  "boot_auto=elf\n# boot_auto=$PSBBN\nboot_auto_arg1=-dev9=NIC\n",
        {"boot_auto_arg1=-dev9=NIC", "boot_start_arg1 = game", "boot_start_arg2 = -dev9=NICHDD",
         "# keep\nboot_start_arg3 = -psxmode", "boot_start_arg4 = -gsm=fp1", "boot_start_arg5 = -noflags"});
  check(App::Settings, "cross=ABABAB\nshow_ps2bbl=1\nscene_transition=cut\nvideo_mode=pal\n",
        {"# [Global]", "# [App visibility]", "# [Scene transitions]", "# [Colors]"});
  check(App::GSM, "SLUS_200.02=fp2:2\ndefault=fp1\n# SLUS_200.02=fp1\n",
        {"# [Global]", "default=fp1", "# [Game titles]", "SLUS_200.02=fp2:2", "# SLUS_200.02=fp1"});
  for (int i = 0; i <= int(App::GSM); ++i) {
    auto app = App(i);
    auto data = Config::defaults(app).organized();
    assert(data.find('\0') == string::npos && (data.empty() || starts(data, "# [")));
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
  assert(d.save() == "editor.save_incomplete" && disk.count(file) && d.changed());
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
  assert(d.save() == "editor.save_restore");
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

void configFileEndings() {
  disk.clear();
  const string file = "xfrom:/osdmenu/OSDMBR.CNF";
  Document doc;
  const string sample = "boot_auto = $XOSD\n#----------------------------------\n"
                        "boot_square = xfrom:/apps/nhddl.elf\nboot_square_arg1 = -mode=udpfs\n"
                        "boot_square_arg2 = -mode=mmce\nboot_square_arg3 = -ip=192.168.1.6\n"
                        "osd_screentype = \nosd_language = ";
  const string padded = sample + string(31, '\0');
  disk[file] = padded;
  const int before = writes;
  assert(doc.open(App::MBR, file) == Read::Ok && !doc.changed());
  assert(doc.config.serialize() == sample && doc.config.get("osd_language", "missing").empty());
  assert(doc.save().empty() && writes == before && disk.at(file) == padded);
  auto square = doc.config.entries(App::MBR, {Group::Launch, "square"}).front();
  assert(square.args.size() == 3 && square.args[2].text == "-ip=192.168.1.6");
  doc.config.set("osd_language", "1");
  disk[file].pop_back();
  assert(!doc.save().empty() && writes == before); // Detect even a padding-only change.
  disk[file] = padded;
  failWrite = file;
  assert(!doc.save().empty() && disk.at(file) == padded); // Roll back exact original bytes.
  assert(doc.save().empty() && !doc.changed());
  assert(disk.at(file) == "# [Global]\nosd_screentype = \nosd_language = 1\n\n# [Auto boot]\n"
                          "boot_auto = $XOSD\n\n# [Launch keys]\n" +
                          sample.substr(sample.find('#'), sample.find("\nosd_screentype") - sample.find('#')));
  assert(doc.config.organized() == disk.at(file));
  assert(doc.config.entries(App::MBR, {Group::Launch, "square"}).front() == square);

  for (int i = 0; i <= int(App::GSM); ++i) {
    for (const string &eol : Strings{"\r\n", "\n", "\r"}) {
      for (const string &last : Strings{"", eol}) {
        disk[file] = "one=1" + eol + "two=2" + last + string(3, '\0');
        assert(doc.open(App(i), file) == Read::Ok && !doc.changed());
        doc.config.set("two", "3");
        doc.config.set("three", "4");
        assert(doc.save().empty() && !doc.changed());
        assert(disk.at(file) == "# [Other]" + eol + "one=1" + eol + "two=3" + eol + "three = 4" + last);
        assert(doc.config.organized() == disk.at(file));
      }
    }
  }
  disk[file] = "boot_start=second\r\nboot_auto=first\n";
  assert(doc.open(App::MBR, file) == Read::Ok);
  doc.config.set("boot_auto", "new");
  assert(doc.save().empty() && disk.at(file) == "# [Auto boot]\r\nboot_auto=new\r\n\r\n# [Launch keys]\r\nboot_start=second\n");
  assert(doc.config.organized() == disk.at(file));
  disk[file] = sample + string(1, '\0') + "more=1\n" + string(3, '\0');
  assert(doc.open(App::MBR, file) == Read::Error);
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

void exitFromMain() {
  presses.insert(presses.end(), {Back, OK});
}

string edit(App app, const string &input, std::initializer_list<Key> script) {
  disk.clear();
  views.clear();
  const auto file = locations(app, "mc0:/", true, true).front();
  disk[file] = input;
  openTarget(app);
  presses.insert(presses.end(), script);
  exitFromMain();
  UI({"mc0:/", true, true}).run();
  assert(presses.empty());
  return disk.at(file);
}

void moveActions() {
  auto checkArgumentMove = [](Page page, int first) {
    auto panel = std::find_if(views.begin(), views.end(), [=](const View &view) {
      return view.page == page && view.hasPopup() && view.popup.rows.size() >= 2 &&
             view.popup.rows[1].title == "Insert arg";
    });
    assert(panel != views.end() && views.end() - panel >= 3);
    assert(panel->popup.rows.at(0).title == "Move" && panel->popup.rows.at(2).title == "Remove");
    assert(starts(panel[1].rows.at(first).title, "[Move] ") && panel[1].hints.cross == "Confirm");
    assert(panel[2].rows.at(first + 1).title == panel[1].rows[first].title && panel[2].hints.circle == "Cancel");
  };
  const string items = "name_OSDSYS_ITEM_1=One\npath1_OSDSYS_ITEM_1=a\n# path2_OSDSYS_ITEM_1=b\n"
                       "arg_OSDSYS_ITEM_1=opt\nname_OSDSYS_ITEM_3=Three\npath1_OSDSYS_ITEM_3=c\n"
                       "name_OSDSYS_ITEM_4=Four\npath1_OSDSYS_ITEM_4=d\n";
  auto saved = edit(App::OSD, items, {Up, OK, Square, OK, Up, Down, Down, Down, OK, Start, Back});
  auto list = Config::parse(saved).entries(App::OSD, {Group::Menu});
  assert(list.size() == 3 && list[0].name == "Three" && list[1].name == "Four");
  assert(list[1].index == 3 && list[2].index == 4 && list[2].name == "One");
  assert(list[2].slots.at(1).path.off && list[2].args.at(0).text == "opt");
  auto panel = std::find_if(views.begin(), views.end(), [](const View &v) { return v.hasPopup(); });
  assert(panel != views.end() && panel->popup.rows.at(0).title == "Move" && panel->popup.rows.at(1).title == "Insert entry");
  assert(panel->popup.rows.at(2).title == "Insert separator");
  assert(panel[1].hints.cross == "Confirm" && panel[1].hints.circle == "Cancel" && panel[1].hints.start.empty());
  assert(panel[2].rows[0].title == "[Move] One" && panel[3].rows[1].title == "[Move] One");
  assert(panel[5].rows[2].title == "[Move] One" && panel[5].hints.start == "Save");
  assert(panel[6].rows[2].title == "One" && panel[6].hints.circle == "Back");

  // Cancel restores the original selection. A second pickup via Square
  // must grab the same item, and Cancel move leaves no pending save.
  int before = writes;
  assert(edit(App::HOSD, items, {Up, OK, Square, OK, Down, Down, Back, Square, OK, Down,
                               Square, OK, Back, Back}) == items);
  int pickups = 0;
  bool cancel = false;
  for (const auto &view : views) {
    if (view.page != Page::MenuEntries) continue;
    if (view.rows[0].title == "[Move] One") ++pickups;
    if (view.hasPopup() && view.popup.rows.front().title == "Cancel move") cancel = true;
  }
  assert(cancel && pickups == 2 && writes == before);

  // Closing Actions keeps the row held. Cancel preserves the earlier toggle.
  saved = edit(App::OSD, items, {Up, OK, OK, Down, Triangle, Square, OK, Down,
                                 Square, Back, Back, Start, Back});
  auto restored = Config::parse(saved).entries(App::OSD, {Group::Menu}).front();
  assert(restored.slots[0].path.text == "a" && restored.slots[1].path.text == "b");
  assert(restored.slots[0].path.off && restored.slots[1].path.off);

  saved = edit(App::MBR, "boot_auto=a\nboot_auto=b\nboot_auto_arg1=x\nboot_auto_arg2=y\n",
               {Up, OK, OK, Square, OK, Down, Down, OK, Down, Square, OK, Down, Start, Back});
  auto boot = Config::parse(saved).entries(App::MBR, {Group::Launch, "auto"}).front();
  assert(boot.slots[0].path.text == "b" && boot.slots[1].path.text == "a");
  assert(boot.args[0].text == "y" && boot.args[1].text == "x");
  checkArgumentMove(Page::Paths, 3);

  for (App app : {App::OSD, App::HOSD}) {
    saved = edit(app, items + "arg_OSDSYS_ITEM_1=second\n",
                 {Up, OK, OK, Down, Down, Down, Square, OK, Down, Back, Back, Back, Back});
    checkArgumentMove(Page::MenuEntry, 4);
    assert(saved == items + "arg_OSDSYS_ITEM_1=second\n");
  }

  for (App app : {App::PS2BBL, App::PSX}) {
    saved = edit(app, "NAME_TRIANGLE=Tools\nLK_TRIANGLE_E1=a\nARG_TRIANGLE_E1=opt\nLK_TRIANGLE_E2=b\n",
                 {Up, OK, OK, Down, Square, OK, Up, Down, OK, Start, Back});
    auto cfg = Config::parse(saved, app);
    assert(cfg.get("NAME_TRIANGLE") == "Tools" && cfg.get("LK_TRIANGLE_E1") == "b");
    assert(cfg.get("LK_TRIANGLE_E2") == "a" && cfg.get("ARG_TRIANGLE_E2") == "opt");
    saved = edit(app, "LK_TRIANGLE_E1=a\n# ARG_TRIANGLE_E1=first\nARG_TRIANGLE_E1=second\n",
                 {Up, OK, OK, Down, OK, Down, Square, OK, Down, OK, Start, Back});
    checkArgumentMove(Page::SlotOptions, 2);
    auto args = Config::parse(saved, app).entries(app, {Group::Launch, "TRIANGLE"}).front().slots[0].args;
    assert(args.size() == 2 && args[0].text == "second" && args[1].text == "first" && args[1].off);
    saved = edit(app, "LK_AUTO_E1=a\nARG_AUTO_E1=opt\nLK_AUTO_E3=b\n",
                 {Down, OK, Down, Down, Square, OK, Up, Down, Down, Start, Back});
    cfg = Config::parse(saved, app);
    assert(cfg.get("LK_AUTO_E1").empty() && cfg.get("LK_AUTO_E2") == "b");
    assert(cfg.get("LK_AUTO_E3") == "a" && cfg.get("ARG_AUTO_E3") == "opt");
    saved = edit(app, "LOAD_IRX_E1=a.irx\nLOAD_IRX_E4=b.irx\n",
                 {OK, Up, OK, Square, OK, Down, OK, Start, Back});
    cfg = Config::parse(saved, app);
    assert(cfg.get("LOAD_IRX_E1") == "b.irx" && cfg.get("LOAD_IRX_E4") == "a.irx");
  }
  for (App app : {App::FreeMC, App::FreeHD}) {
    saved = edit(app, items, {Up, OK, OK, Down, Square, OK, Up, Down, Down, OK, Start, Back});
    auto paths = Config::parse(saved).entries(app, {Group::Menu}).front().slots;
    assert(paths.size() == 2 && paths[0].path.off && paths[0].path.text == "b" && paths[1].path.text == "a");
    saved = edit(app, "FastBoot=1\nESR_Path_E1=a\n# ESR_Path_E2=b\n",
                 {Down, Down, OK, Down, Square, OK, Up, Down, OK, Start, Back});
    assert(saved.find("# ESR_Path_E1 = b") != string::npos && Config::parse(saved).get("ESR_Path_E2") == "a");
  }
}

void editorSaves() {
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
                    {Down, Down, Square, Down, OK, Start, Back});
  assert(Config::parse(saved).get("SLUS_200.02") == "fp2:2" && saved.find("fp1") == string::npos);
  saved = edit(App::MBR, "boot_auto = $PSBBN\nboot_auto = mc0:/BOOT.ELF\nboot_auto_arg1 = -dev9=NIC\n",
               {Up, OK, Triangle, Start, Back});
  assert(saved.find("# boot_auto_arg1 = -dev9=NIC\n") != string::npos);
  for (auto app : {App::OSD, App::HOSD}) {
    const string item = "name_OSDSYS_ITEM_1 = App\npath1_OSDSYS_ITEM_1 = mc0:/A.ELF\n";
    saved = edit(app, item, {Up, OK, OK, Down, Triangle, Start, Back});
    assert(Config::parse(saved).get("name_OSDSYS_ITEM_1").empty());
    saved = edit(app, saved, {Up, OK, OK, Down, Triangle, Start, Back});
    assert(Config::parse(saved).get("name_OSDSYS_ITEM_1") == "App");
    for (const auto &view : views)
      if (view.page == Page::MenuEntries) assert(view.rows.front().disabled);
    saved = edit(app, item, {Up, OK, OK, Down, Square, Up, OK, Start, Back});
    assert(saved.find("# name_OSDSYS_ITEM_1 = App") != string::npos && saved.find("path1_") == string::npos);
    saved = edit(app, saved, {Up, OK, OK, Down, OK, Up, Up, Up, Up, Up, OK, Start, Back});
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
             OK, Up, Down, Triangle, R1, OK, R1, Square, Start, Start, Back, Back, OK};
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
  presses = {Down, Down, OK, OK, OK, Down, OK, Down, Down, Down, OK, Right, Up, OK, Start, Back, Back, OK};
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
  assert(views[3].rows.back().swatch == 0 && views[3].rows.back().digit == 1);
  assert(views[4].rows.back().swatch == 0x640000 && views[5].rows.back().digit == 6);
  assert(views[7].rows.back().swatch == 0x640a00 && views[7].rows.back().swatchAlpha == 128);
  assert(views[8].rows.back().swatch == 0x640a00 && views[8].rows.back().digit == -1);
  history.enter(views[1]);
  for (int i = 2; i <= 8; ++i) assert(!history.enter(views[i]));
  assert(Config::parse(disk["mc0:/r3configurator.cnf"]).get("background") == "640A00");

  for (const auto &layout : Strings{"qwerty", "dvorak", "qwertz", "azerty", "abnt", "abc"}) {
    disk["mc0:/r3configurator.cnf"] = "keyboard_layout=" + layout + "\nshow_egsm=1\n";
    views.clear();
    openTarget(App::GSM);
    presses.insert(presses.end(), {Select, Triangle, Back, Back, Triangle});
    exitFromMain();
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
  assert(Config::parse(mbr).get("boot_start_arg1") == "-dkwdrv=xfrom:/D.ELF");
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
    exitFromMain();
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
    presses.insert(presses.end(), {Back, Back}); // File and device pickers are still active.
    exitFromMain();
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
    // Failed opens leave the existing pickers available for another attempt.
    if (browse || target == App::GSM || target == App::HOSD) presses.push_back(Back);
    if (target != App::Settings && target != App::HOSD) presses.push_back(Back);
    exitFromMain();
    UI({target == App::Settings ? device + "/" : "mc0:/", true, true}).run();
    assert(presses.empty() && views.at(dialog).title == "Failed to load:");
    assert(views.at(dialog).page == Page::Notice && views.at(dialog).subtitle == expected);
    const Page retry = target == App::Settings ? Page::Main : browse || target == App::GSM || target == App::HOSD
                       ? Page::ConfigFile : Page::ConfigDevice;
    assert(views.at(dialog + 1).page == retry);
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
  presses.insert(presses.end(), {Up, Up, OK, OK, Down, Down, Down, Down, Down, OK});
  const auto warning = presses.size();
  presses.insert(presses.end(), {Back, Back, Back});
  exitFromMain();
  UI({"mc0:/", true, true}).run();
  unavailable.clear();
  assert(presses.empty() && views.at(warning).page == Page::Notice);
  assert(views.at(warning).subtitle == "APA-formatted HDD");
  assert(views.at(warning + 1).page == Page::PathPicker);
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
  assert(views[5].page == Page::ConfigDevice && views[6].scene == Scene::Main);

  // One usable card on a retail console goes straight to the file choices.
  views.clear();
  presses = {Down, OK, OK, Start, Back, Back, OK};
  UI({"mc0:/", false, false}).run();
  assert(presses.empty() && views[2].title == "Which file?" && disk.count("mc1:/SYS-CONF/OSDMENU.CNF"));

  for (bool psx : {false, true}) {
    views.clear();
    listed.clear();
    disk.clear();
    presses.assign(psx ? 6 : 5, Down);
    size_t which = presses.size() + 1;
    presses.insert(presses.end(), {OK, OK, Down, OK, OK, Start, Back, Back, OK});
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
    assert(choices.rows[0].ticker == Ticker::Title && choices.rows[1].ticker == Ticker::None);
    const auto &browser = views.at(which + 3);
    assert(browser.page == Page::Browser && browser.rows.at(1).title == "PROFILE");
    assert(browser.rows[1].value.empty());
    assert(listed == Strings{"mc1:/"} && disk.count("mc1:/CONFIG.INI"));
  }
  // Back restores the selected folder, and a second Enter reopens it.
  listed.clear();
  disk.clear();
  views.clear();
  presses.assign(5, Down);
  presses.insert(presses.end(), {OK, OK, Down, OK, Down, OK, Back, OK, OK, Start, Back, Back, OK});
  UI({"usb1:/apps/", true, true}).run();
  const Strings expected = {"mc1:/", "mc1:/PROFILE/", "mc1:/", "mc1:/PROFILE/"};
  assert(presses.empty() && listed == expected && disk.count("mc1:/PROFILE/CONFIG.INI"));
  SceneHistory history;
  Strings folders;
  for (const auto &view : views)
    if (history.enter(view) && view.page == Page::Browser) {
      folders.push_back(view.title);
      for (const auto &row : view.rows) assert(row.ticker == Ticker::Title);
    }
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
    exitFromMain();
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
    if (bbl(target)) {
      assert(views[automatic].rows[2].value == "(0 args)");
      assert(views[automatic].rows[4].value == "(1 arg)" && views[automatic].rows[4].inlineValue);
    } else assert(views[automatic].rows[3].value.empty());
    auto saved = Config::parse(disk[file]);
    assert(saved.get("LK_" + prefix + "_E3").empty());
    assert(saved.get("LK_" + prefix + "_E2") == "mc0:/BOOT.ELF");
    if (bbl(target)) assert(saved.get("ARG_AUTO_E2") == "-appid" && saved.get("LK_TRIANGLE_E1") == "$CREDITS");
  }
}

void removeLaunchAssignments() {
  for (App app : {App::FreeMC, App::FreeHD, App::PS2BBL, App::PSX, App::MBR}) {
    const bool mbr = app == App::MBR;
    const string keep = mbr ? "boot_select=keep\n" : "LK_Circle_E1=keep\n";
    const string timer = mbr ? "prefer_bbn=1\n" : bbl(app) ? "KEY_READ_WAIT_TIME=4000\n" : "pad_delay=2000\n";
    string data = "# user comment\n" + timer + keep;
    if (mbr) {
      data += "boot_auto=gone\nboot_auto=gone2\n# boot_auto_arg1=gone\n"
              "# boot_start=gone\n## boot_start=gone2\n# arg_boot_start=gone\n# boot_start_arg2=gone\n";
    } else {
      data += "LK_Auto_E1=gone\n# LK_Auto_E1=gone2\nLK_Auto_E3=gone3\n"
              "# LK_Triangle_E1=gone\n## LK_Triangle_E1=gone2\n# LK_Triangle_E3=gone3\n";
      if (bbl(app)) data += "NAME_AUTO=gone\nARG_AUTO_E1=gone\n# ARG_AUTO_E3=gone\n"
                            "# NAME_TRIANGLE=gone\n## NAME_TRIANGLE=gone2\n# ARG_TRIANGLE_E1=gone\n";
    }
    // Remove immediately, then try Square again on the cleared assignment.
    // The other key and the timer must survive both removals.
    const int before = writes;
    string saved;
    if (mbr)
      saved = edit(app, data, {Up, OK, Square, Square, Down, Square, Start, Back});
    else if (bbl(app))
      saved = edit(app, data, {Down, Square, Square, Down, OK, Square, Start, Back});
    else
      saved = edit(app, data, {Up, Up, Up, Square, Square, Down, OK, Square, Start, Back});
    assert(writes == before + 1 && saved.find("gone") == string::npos);
    assert(saved.find(keep) != string::npos && saved.find(timer) != string::npos);
    assert(saved.find("# user comment") != string::npos);
    int removals = 0;
    for (size_t i = 0; i + 1 < views.size(); ++i) {
      if (views[i].hints.square != "Remove") continue;
      assert(views[i + 1].page == views[i].page && !views[i + 1].hasPopup());
      assert(views[i + 1].hints.square.empty() && views[i + 1].hints.start == "Save");
      ++removals;
    }
    assert(removals == 2);
  }

  // Names or arguments alone are still removable. Discard leaves the file untouched.
  const string orphan = "boot_auto_arg1=orphan\n";
  assert(edit(App::MBR, orphan, {Up, OK, Square, Back, Back, Triangle}) == orphan);
  assert(edit(App::MBR, orphan, {Up, OK, Square, Start, Back}).empty());
  assert(edit(App::PS2BBL, "# NAME_AUTO=orphan\n", {Down, Square, Start, Back}).empty());
  assert(edit(App::PSX, "NAME_TRIANGLE=orphan\n", {Up, OK, Square, Start, Back}).empty());

  // Choosing Remove in Actions also completes the edit in one step.
  assert(edit(App::FreeMC, "LK_Auto_E1=one\n", {Down, Down, Down, OK, Down, Square, OK, Start, Back}).empty());
  assert(edit(App::PS2BBL, "LOAD_IRX_E1=mod.irx\n", {OK, Up, OK, Square, Up, OK, Start, Back}).empty());
  assert(edit(App::OSD, "name_OSDSYS_ITEM_1=App\npath1_OSDSYS_ITEM_1=one\n",
              {Up, OK, Square, Up, OK, Start, Back}).empty());
}

template<class T>
Strings dimParts(const T &row) {
  Strings parts;
  size_t last = 0;
  for (const auto &span : row.dimHelp) {
    assert(last <= span.start && span.start < span.end && span.end <= row.help.size());
    parts.push_back(row.help.substr(span.start, span.end - span.start));
    last = span.end;
  }
  return parts;
}

void launchPreviews() {
  for (App app : {App::FreeMC, App::FreeHD, App::PS2BBL, App::PSX}) {
    const bool loader = bbl(app);
    string data = "LK_TRIANGLE_E3=third\n# LK_TRIANGLE_E2=skip\nLK_TRIANGLE_E1=first\n"
                  "# LK_CIRCLE_E1=skip\nLK_CIRCLE_E2=second\nLK_CIRCLE_E3=\n"
                  "# LK_CROSS_E1=disabled\n# LK_CROSS_E2=disabled2\n"
                  "LK_AUTO_E3=third\n# LK_AUTO_E2=skip\nLK_AUTO_E1=first\n";
    if (loader) data += "ARG_TRIANGLE_E1=-mode=mmce\n# ARG_TRIANGLE_E1=skip\nARG_TRIANGLE_E2=skip\n"
                        "ARG_TRIANGLE_E3=-mode=usb\nARG_CIRCLE_E1=skip\nARG_CIRCLE_E2=ok\n"
                        "ARG_CIRCLE_E3=orphan\n# ARG_CROSS_E1=skip\n"
                        "ARG_AUTO_E1=-mode=mmce\n# ARG_AUTO_E1=skip\nARG_AUTO_E2=skip\nARG_AUTO_E3=-mode=usb\n"
                        "NAME_SQUARE=Games\nLK_SQUARE_E1=a\nLK_SQUARE_E2=b\n";
    else data += "LK_Square_E1=a\nLK_Square_E2=b\nLK_Square_E3=c\n";
    const string expected = loader ? "first -mode=mmce skip → skip skip → third -mode=usb" : "first → skip → third";
    const Strings dim = loader ? Strings{"skip", " → ", "skip", "skip"} : Strings{" → ", "skip"};
    auto saved = loader ? edit(app, data, {Up, OK, Back, Up, OK, Back, Back})
                        : edit(app, data, {Up, Up, OK, Back, Up, OK, Back, Back});
    assert(saved == data);
    for (Page page : {Page::LaunchKeys, Page::Categories, Page::Fields}) {
      auto view = std::find_if(views.begin(), views.end(), [=](const View &v) { return v.page == page; });
      assert(view != views.end());
      const auto &rows = view->rows;
      if (page == Page::LaunchKeys) {
        assert(rows[1].ticker == Ticker::Title);
        assert(rows[0].title == (loader ? "first" : "(2 entries)") && rows[0].help == expected);
        assert(dimParts(rows[0]) == dim);
        assert(rows[1].title == "second" && rows[1].help == (loader ? "skip skip → second ok" : "skip → second"));
        assert(rows[2].disabled && rows[2].title == (loader ? "disabled" : "(2 entries)"));
        assert(rows[2].help == (loader ? "disabled skip → disabled2" : "disabled → disabled2"));
        assert(dimParts(rows[2]) == Strings{rows[2].help});
        if (loader) assert(rows[3].title == "Games" && rows[3].help == "a → b");
        else assert(rows[3].title == "(3 entries)" && rows[3].help == "a → b → c");
        assert(rows.back().title == "(empty)" && rows.back().help.empty());
      } else if (page == Page::Categories) {
        const auto &automatic = rows[loader ? 1 : 3];
        assert(automatic.ticker == Ticker::Value);
        assert(automatic.value == "(2 paths)" && automatic.help == expected);
        assert(dimParts(automatic) == dim);
      } else {
        const int first = loader ? 2 : 1;
        assert(rows[first].ticker == Ticker::Title);
        if (loader) assert(rows[1].help == expected);
        assert(rows[first].help == (loader ? "Args: -mode=mmce, skip" : "first"));
        assert(rows[first + 1].disabled && rows[first + 1].help == (loader ? "Args: skip" : "skip"));
        assert(dimParts(rows[first + 1]) == Strings{rows[first + 1].help});
        assert(rows[first + 2].help == (loader ? "Args: -mode=usb" : "third"));
      }
    }
  }
  for (App app : {App::PS2BBL, App::PSX}) {
    const string named = "NAME_AUTO=Games\nLK_AUTO_E1=a\nLK_AUTO_E2=b\nLK_AUTO_E3=c\n";
    assert(edit(app, named, {Back}) == named);
    auto view = std::find_if(views.begin(), views.end(), [](const View &v) { return v.page == Page::Categories; });
    assert(view != views.end() && view->rows[1].value == "Games (3 paths)");
  }
  auto preview = [](App app, const string &data) -> const Rows & {
    assert(edit(app, data, {Up, OK, Back, Back}) == data);
    const Page page = app == App::MBR ? Page::LaunchKeys : Page::MenuEntries;
    auto view = std::find_if(views.begin(), views.end(), [=](const View &v) { return v.page == page; });
    assert(view != views.end());
    return view->rows;
  };
  for (App app : {App::OSD, App::HOSD}) {
    const auto &rows = preview(app,
        "name_OSDSYS_ITEM_1=Games\npath4_OSDSYS_ITEM_1=mc1:/FOUR.ELF\n"
        "path2_OSDSYS_ITEM_1=mmce0:/NHDDL.ELF -mode=mmce\npath1_OSDSYS_ITEM_1=mc0:/ONE.ELF\n"
        "path3_OSDSYS_ITEM_1=usb:/NHDDL.ELF -mode=usb\n"
        "name_OSDSYS_ITEM_2=Tools\n# path1_OSDSYS_ITEM_2=skip\npath2_OSDSYS_ITEM_2=\n"
        "path3_OSDSYS_ITEM_2=mc0:/TOOLS.ELF\narg_OSDSYS_ITEM_2=-appid\n"
        "# arg_OSDSYS_ITEM_2=skip\narg_OSDSYS_ITEM_2=-noflags\n"
        "# name_OSDSYS_ITEM_3=Hidden\n# path1_OSDSYS_ITEM_3=skip\n# arg_OSDSYS_ITEM_3=skip\n");
    assert(rows[0].title == "Games");
    assert(rows[0].help == "mc0:/ONE.ELF → mmce0:/NHDDL.ELF -mode=mmce → usb:/NHDDL.ELF -mode=usb → mc1:/FOUR.ELF");
    assert(rows[1].help == "skip → mc0:/TOOLS.ELF | args: -appid skip -noflags");
    assert((dimParts(rows[1]) == Strings{"skip", "skip"}));
    assert(rows[2].disabled && rows[2].help == "skip skip" && dimParts(rows[2]) == Strings{"skip skip"});
  }
  const auto &rows = preview(App::MBR,
      "boot_auto=mc1:/B.ELF\nboot_auto=mc0:/A.ELF\nboot_auto_arg1=-appid\n# boot_auto_arg2=skip\n"
      "# boot_start=skip\nboot_start=\nboot_start=$PSBBN\nboot_start_arg1=-dev9=NICHDD\n"
      "boot_select=a\nboot_select=b\nboot_select=c\n# boot_circle=skip\n# boot_circle_arg1=skip\n"
      "boot_cross_arg1=orphan\n");
  assert(rows[0].title == "Auto: (2 paths) (1 arg)" && rows[0].help == "mc1:/B.ELF → mc0:/A.ELF | args: -appid skip");
  assert(dimParts(rows[0]) == Strings{"skip"});
  assert(rows[1].title == "PlayStation Broadband Navigator");
  assert(rows[1].help == "skip → PlayStation Broadband Navigator | args: -dev9=NICHDD");
  assert(dimParts(rows[1]) == Strings{"skip"});
  assert(rows[2].icon == "select" && rows[2].title == "(3 entries) (0 args)" && rows[2].help == "a → b → c");
  assert(rows[3].title == "(empty)" && !rows[3].help.empty());
  assert(rows[4].disabled && rows[4].title == "skip" && rows[4].help == "skip skip" && rows[5].help.empty());
  assert(dimParts(rows[4]) == Strings{rows[4].help});
  const auto &off = preview(App::MBR, "# boot_auto=a\n# boot_auto=b\n# boot_auto_arg1=-appid\n").front();
  assert(off.disabled && off.title == "Auto: (2 paths) (1 arg)" && off.help == "a → b | args: -appid");
  assert(dimParts(off) == Strings{off.help});
  assert(preview(App::MBR, "boot_auto=\n").front().title == "Auto: (empty)");
  const auto &start = preview(App::MBR,
      "boot_start=a\n# boot_start=skip\nboot_start=\nboot_start=b\n"
      "boot_start_arg1=-appid\n# boot_start_arg2=skip\nboot_start_arg3=\nboot_start_arg4=-noflags\n").at(1);
  assert(start.icon == "start" && start.title == "(2 entries) (2 args)");
  assert(start.help == "a → skip → b | args: -appid skip -noflags");
  assert((dimParts(start) == Strings{" → ", "skip", "skip"}));
}

void pathLists() {
  auto first = [](Page page) -> const View & {
    auto view = std::find_if(views.begin(), views.end(), [page](const View &v) { return v.page == page; });
    assert(view != views.end());
    return *view;
  };
  for (App app : {App::OSD, App::HOSD, App::MBR}) {
    const bool mbr = app == App::MBR;
    auto openPaths = [&](const string &data) -> const View & {
      assert(edit(app, data, {Up, OK, OK, Down, Back, Back, Back}) == data);
      return first(mbr ? Page::Paths : Page::MenuEntry);
    };
    const string args = mbr ? "boot_auto_arg1=-appid\n# boot_auto_arg2=skip\nboot_auto_arg3=\nboot_auto_arg4=-noflags\n"
                            : "arg_OSDSYS_ITEM_1=-appid\n# arg_OSDSYS_ITEM_1=skip\narg_OSDSYS_ITEM_1=\narg_OSDSYS_ITEM_1=-noflags\n";
    const string name = mbr ? "" : "name_OSDSYS_ITEM_1=Tools\n";
    const string path = mbr ? "boot_auto=" : "path1_OSDSYS_ITEM_1=";
    const string fallback = mbr ? "boot_auto=b\n# boot_auto=c\nboot_auto=\n"
                                : "path2_OSDSYS_ITEM_1=b\n# path3_OSDSYS_ITEM_1=c\npath4_OSDSYS_ITEM_1=\n";
    const int firstPath = mbr ? 0 : 1;
    const auto &list = openPaths(name + path + "a\n" + fallback + args);
    const Rows rows(list.rows.begin() + firstPath, list.rows.end());
    assert(rows.at(4).heading && rows[4].title == "Arguments:");
    assert(rows.at(5).title == "-appid" && rows.at(6).title == "skip" && rows[6].disabled);
    const auto preview = list.helpFor(rows[0]);
    assert(preview.help == "Args: -appid, skip, -noflags" && rows[0].value.empty());
    assert(&list.helpFor(rows[1]).help == &preview.help && &list.helpFor(rows[2]).help == &preview.help);
    assert(list.helpFor(rows[3]).help.empty());
    assert(dimParts(preview) == Strings{"skip"} && dimParts(list.helpFor(rows[2])) == Strings{preview.help});
    auto firstHelp = [&](const string &value) {
      const auto &view = openPaths(name + path + value);
      return view.helpFor(view.rows[firstPath]).help;
    };
    assert(firstHelp("dvd\n" + args) == " Starts the DVD Player or an ESR launcher.");
    assert(firstHelp("cdrom\n" + args) == "Args: -appid, skip, -noflags");
    assert(firstHelp(mbr ? "cdrom\n# boot_auto_arg1=skip\n" : "cdrom\n# arg_OSDSYS_ITEM_1=skip\n") == "Args: skip");
    assert(firstHelp("cdrom\n") == "Launch the disc with this entry's disc settings.");
  }
  const string start = "boot_start=$PSBBN\nboot_start_arg1=-dev9=NICHDD\n";
  assert(edit(App::MBR, start, {Up, OK, Down, OK, Back, Back, Back}) == start);
  const auto &startView = first(Page::Paths);
  assert(startView.helpFor(startView.rows.at(0)).help == "Args: -dev9=NICHDD");
  for (App app : {App::PS2BBL, App::PSX}) {
    const string slots =
        "NAME_TRIANGLE=R3LaunchELF\nNAME_AUTO=Browser 2.0\n"
        "LK_TRIANGLE_E1=one.elf\nARG_TRIANGLE_E1=-mode=usb\n# ARG_TRIANGLE_E1=skip\n"
        "ARG_TRIANGLE_E1=\nARG_TRIANGLE_E1=-video=480p\n"
        "LK_TRIANGLE_E2=two.elf\n# ARG_TRIANGLE_E2=skip\n# LK_TRIANGLE_E3=three.elf\nARG_TRIANGLE_E3=skip\n"
        "LK_AUTO_E1=auto.elf\nARG_AUTO_E1=-dev9=NICHDD\n# ARG_AUTO_E1=skip\nARG_AUTO_E1=-titleid=SCPN_601.60\n"
        "LK_AUTO_E2=other.elf\n# ARG_AUTO_E2=skip\n";
    assert(edit(app, slots, {Up, OK, OK, Down, Down, Down, Back, Back, Up, OK, Down, Down, Back, Back}) == slots);
    const auto &launch = first(Page::Paths);
    assert(launch.titleIcon == "triangle" && launch.title == "- Launch Key");
    assert(launch.rows[1].help == "Args: -mode=usb, skip, -video=480p");
    assert(dimParts(launch.rows[1]) == Strings{"skip"});
    assert(launch.rows[2].help == "Args: skip" && launch.rows[3].help == "Args: skip");
    assert(dimParts(launch.rows[2]) == Strings{"skip"} && dimParts(launch.rows[3]) == Strings{"Args: skip"});
    const auto &autoRows = first(Page::Fields).rows;
    assert(autoRows[2].help == "Args: -dev9=NICHDD, skip, -titleid=SCPN_601.60");
    assert(autoRows[3].help == "Args: skip" && dimParts(autoRows[3]) == Strings{"skip"});

    const string data = "LK_TRIANGLE_E1=mc0:/A.ELF\nARG_TRIANGLE_E1=one\n# ARG_TRIANGLE_E1=two\n"
                        "LK_TRIANGLE_E2=\nARG_TRIANGLE_E3=orphan\n";
    assert(edit(app, data, {Up, OK, OK, Down, OK, Down, Back, Back, Back, Back}) == data);
    const auto &rows = first(Page::Paths).rows;
    assert(rows.size() == 4 && rows[1].title == "mc0:/A.ELF" && rows[1].value == "(2 args)");
    assert(rows[1].ticker == Ticker::Title && first(Page::SlotOptions).rows[0].ticker == Ticker::Title);
    assert(rows[1].help == "Args: one, two" && dimParts(rows[1]) == Strings{"two"} && rows[3].help.empty());
    assert(rows[2].title == "(empty)" && rows[2].value == "(0 args)");
    assert(rows[3].title == "(not set)" && rows[3].value == "(1 arg)");
    const auto &slot = first(Page::SlotOptions);
    assert(slot.subtitle.empty());
    assert(slot.hints.cross == "Edit" && slot.hints.square == "Remove");
    assert(slot.rows.size() == 4 && slot.rows[1].heading && slot.rows[1].title == "Arguments:");
    assert(slot.rows[2].title == "one" && !slot.rows[2].disabled && slot.rows[2].ticker == Ticker::Title);
    assert(slot.rows[3].title == "two" && slot.rows[3].disabled && slot.rows[3].triangle == "Enable");
    const auto &pathRow = first(Page::SlotOptions).rows[0];
    assert(pathRow.help == "Args: one two" && dimParts(pathRow) == Strings{"two"});
    assert(edit(app, slots, {Up, OK, OK, Down, Down, Down, OK, Back, Back, Back, Back}) == slots);
    const auto &disabledPath = first(Page::SlotOptions).rows[0];
    assert(first(Page::SlotOptions).subtitle == "R3LaunchELF");
    assert(first(Page::SlotOptions).rows[2].title == "skip");
    assert(disabledPath.help == "Args: skip" && dimParts(disabledPath) == Strings{"Args: skip"});
    assert(edit(app, slots, {Down, OK, Down, Down, OK, Back, Back, Back}) == slots);
    const auto &autoPath = first(Page::SlotOptions).rows[0];
    assert(first(Page::SlotOptions).subtitle == "Browser 2.0");
    assert(first(Page::SlotOptions).rows[3].disabled && first(Page::SlotOptions).rows[4].title == "-titleid=SCPN_601.60");
    assert(autoPath.help == "Args: -dev9=NICHDD skip -titleid=SCPN_601.60" && dimParts(autoPath) == Strings{"skip"});
    // E2 exists in the file even though its path is blank. It gets the
    // same inline editor as a populated slot, and remains E2 on save.
    auto filled = edit(app, data, {Up, OK, OK, Down, Down, OK, OK, Down, OK, OK, Back,
                                   Down, OK, Down, OK, Back, Start, Back});
    const auto &detail = first(Page::SlotOptions);
    assert(detail.titleIcon == "triangle" && detail.title == "- E2" && detail.rows[0].title == "Path: (empty)");
    assert(detail.rows[1].heading && detail.rows[2].title == "(no arguments set)");
    const auto filledConfig = Config::parse(filled, app);
    assert(filledConfig.get("LK_TRIANGLE_E2") == "mc0:/BOOT.ELF");
    assert(filledConfig.get("ARG_TRIANGLE_E2") == "-appid" && filledConfig.get("ARG_TRIANGLE_E3") == "orphan");
    assert(std::any_of(views.begin(), views.end(), [](const View &v) {
      return v.page == Page::SlotOptions && v.rows[0].title == "Path: mc0:/BOOT.ELF" &&
             v.rows[0].help == "Args: -appid" && v.rows[2].title == "-appid" && v.hints.start == "Save";
    }));
    // Inserting from Actions opens the new path's editor after choosing the ELF.
    auto inserted = edit(app, "LK_TRIANGLE_E1=first\n", {Up, OK, OK, Down, Square, OK,
                         Down, OK, OK, Back, Down, OK, Down, OK, Start, Back});
    assert(first(Page::SlotOptions).titleIcon == "triangle" && first(Page::SlotOptions).title == "- E2");
    assert(Config::parse(inserted, app).get("ARG_TRIANGLE_E2") == "-appid");
    auto automatic = edit(app, "# empty\n", {Down, OK, Down, Down, Down, Down, OK,
                          Down, OK, OK, Back, Down, OK, Down, OK, Start, Back});
    assert(first(Page::SlotOptions).titleIcon.empty() && first(Page::SlotOptions).title == "AUTO - E3");
    assert(Config::parse(automatic, app).get("ARG_AUTO_E3") == "-appid");
    // Deleting the only path leaves Name as the sole row. Confirm on
    // that row starts a new path without opening the name keyboard.
    auto replaced = edit(app, "NAME_TRIANGLE=Tools\nLK_TRIANGLE_E1=first\n",
                         {Up, OK, OK, Down, OK, Square, OK, Down, OK, OK, Back, Start, Back});
    assert(Config::parse(replaced, app).get("NAME_TRIANGLE") == "Tools");
    assert(Config::parse(replaced, app).get("LK_TRIANGLE_E1") == "mc0:/BOOT.ELF");
    assert(std::any_of(views.begin(), views.end(), [](const View &v) {
      return v.page == Page::Paths && v.rows.size() == 1 && v.rows[0].title == "Name: Tools";
    }));
    const string disc = "LK_TRIANGLE_E1=$CDVD_NO_PS2LOGO\nARG_TRIANGLE_E1=-nologo\n";
    assert(edit(app, disc, {Up, OK, OK, Down, OK, Back, Back, Back, Back}) == disc);
    assert(first(Page::SlotOptions).rows.at(2).title == "-nologo");

    // Fill the original E3, including its arguments, without creating an E1.
    auto saved = edit(app, "LK_TRIANGLE_E3=\nARG_TRIANGLE_E3=one\n",
                      {Up, OK, OK, Down, OK, OK, Down, OK, OK, Back, Start, Back});
    const auto cfg = Config::parse(saved, app);
    assert(cfg.get("LK_TRIANGLE_E3") == "mc0:/BOOT.ELF" && cfg.get("ARG_TRIANGLE_E3") == "one");
    assert(saved.find("LK_TRIANGLE_E1") == string::npos);
    assert(first(Page::Paths).rows[1].value == "(1 arg)");

    int before = writes;
    assert(edit(app, "# empty\n", {OK, Up, OK, Back, Back, Back}) == "# empty\n");
    assert(first(Page::PathPicker).title == "Choose device" && writes == before);
    assert(std::none_of(views.begin(), views.end(), [](const View &v) { return v.page == Page::Paths; }));
  }
  for (App app : {App::OSD, App::HOSD}) {
    int before = writes;
    assert(edit(app, "# empty\n", {Up, OK, OK, Back, Back, Back}) == "# empty\n");
    assert(first(Page::MenuEntries).rows.at(0).title == "Insert entry" && writes == before);
    assert(first(Page::MenuEntry).rows.front().title == "Name: (none set)");
    auto created = edit(app, "# empty\n", {Up, OK, OK, Down, OK, Down, OK, OK, Back, Up, OK, OK, Start, Start, Back});
    assert(Config::parse(created).get("name_OSDSYS_ITEM_1") == "1");
    assert(Config::parse(created).get("path1_OSDSYS_ITEM_1") == "mc0:/BOOT.ELF");
    const string item = "name_OSDSYS_ITEM_1=App\npath1_OSDSYS_ITEM_1=mc0:/A.ELF\narg_OSDSYS_ITEM_1=one\n";
    auto saved = edit(app, item, {Up, OK, OK, Down, Square, Up, OK,
                                  OK, Down, OK, OK, Back, Start, Back});
    const auto &detail = first(Page::MenuEntry).rows;
    assert(detail[0].title == "Name: App" && detail[1].title == "mc0:/A.ELF" && detail[1].value.empty());
    auto empty = std::find_if(views.begin(), views.end(), [](const View &v) {
      return v.page == Page::MenuEntry && v.rows.at(1).title == "(no paths set)" && v.rows.at(3).title == "one";
    });
    assert(empty != views.end() && empty[1].page == Page::PathPicker);
    const auto cfg = Config::parse(saved);
    assert(cfg.get("path1_OSDSYS_ITEM_1") == "mc0:/BOOT.ELF" && cfg.get("arg_OSDSYS_ITEM_1") == "one");

    // Square opens a draft in the entry editor. Cancelling the two empty
    // pickers and backing out must not insert a row or renumber the file.
    before = writes;
    const string sparse = item + "name_OSDSYS_ITEM_5=Last\npath1_OSDSYS_ITEM_5=mc1:/B.ELF\n";
    assert(edit(app, sparse, {Up, OK, Square, Down, OK, Down, OK, Back, Down, OK, Back, Back, Back, Back}) == sparse);
    assert(writes == before);
    const auto &draft = first(Page::MenuEntry);
    assert(draft.subtitle.empty() && draft.hints.start.empty());
    assert(draft.rows.size() == 4 && draft.rows[0].title == "Name: (none set)" &&
           draft.rows[1].title == "(no paths set)" && draft.rows[2].heading && draft.rows[2].title == "Arguments:" &&
           draft.rows[3].title == "(no arguments set)");
    for (const auto &v : views) {
      assert(v.page != Page::Paths && v.scene != Scene::Keyboard);
      if (v.page == Page::MenuEntries) assert(v.rows.size() == 2);
    }
    // Edit name, choose a path, then add an argument without reselecting
    // the draft in the menu list. Save directly from the nested editor.
    saved = edit(app, item, {Up, OK, Square, OK, OK, OK, Start, Down, OK, Down, OK, OK, Back,
                             Down, OK, Down, OK, Start, Back});
    const auto inserted = Config::parse(saved, app);
    assert(inserted.get("name_OSDSYS_ITEM_2") == "1" && inserted.get("path1_OSDSYS_ITEM_2") == "mc0:/BOOT.ELF");
    assert(inserted.get("arg_OSDSYS_ITEM_2") == "-appid" && inserted.get("arg_OSDSYS_ITEM_1") == "one");

    // Insert fills the first vacant assignment, preserving the fallback
    // and the arguments shared by both paths.
    saved = edit(app, item + "path2_OSDSYS_ITEM_1=\npath3_OSDSYS_ITEM_1=mc1:/last.elf\n",
                 {Up, OK, OK, Down, Square, Down, OK, Down, OK, OK, Back, Start, Back});
    const auto filled = Config::parse(saved, app);
    assert(filled.get("path2_OSDSYS_ITEM_1") == "mc0:/BOOT.ELF");
    assert(filled.get("path3_OSDSYS_ITEM_1") == "mc1:/last.elf" && filled.get("arg_OSDSYS_ITEM_1") == "one");
    assert(saved.find("path4_OSDSYS_ITEM_1") == string::npos);
  }
  const string argsOnly = "boot_auto_arg1=one\n";
  auto saved = edit(App::MBR, argsOnly, {Up, OK, OK, OK, Down, OK, OK, Back, Start, Back});
  const auto &rows = first(Page::Paths).rows;
  assert(rows[0].title == "(no paths set)" && rows.at(1).heading && rows.at(2).title == "one");
  assert(Config::parse(saved).get("boot_auto") == "mc0:/BOOT.ELF" && saved.find("one") != string::npos);
}

void largeSharedPreview() {
  string data;
  for (int i = 1; i <= 1000; ++i) data += "boot_auto=usb:/app" + std::to_string(i) + ".elf\n";
  for (int i = 1; i <= 1000; ++i) data += "boot_auto_arg" + std::to_string(i) + "=" + string(40, 'x') + "\n";
  assert(edit(App::MBR, data, {Up, OK, OK, Back, Back, Back}) == data);
  auto view = std::find_if(views.begin(), views.end(), [](const View &v) { return v.page == Page::Paths; });
  assert(view != views.end() && view->rows.size() == 2001 && view->sharedHelp.text.size() == 42004);
  for (int i = 0; i < 1000; ++i) {
    const Row &path = view->rows[i];
    assert(path.help.empty() && &view->helpFor(path).help == &view->sharedHelp.text);
  }
}

void slotArgumentActions() {
  const Values inserted = {{"-device=usb"}, {"-device=mx4sio"}};
  const Values replaced = {{"-device=mmce", true}, {"-device=usb"}};
  const Values unchanged = {{"keep"}};
  for (App app : {App::PS2BBL, App::PSX}) {
    const string base = "LK_TRIANGLE_E1=mc0:/APPS/NHDDL.ELF\nLK_TRIANGLE_E2=other\nARG_TRIANGLE_E2=keep\n";
    const Section section{Group::Launch, "TRIANGLE"};
    auto saved = edit(app, base, {Up, OK, OK, Down, OK, Down, Square, OK, Down, OK,
                                  Square, OK, Down, OK, Start, Back});
    auto slots = Config::parse(saved, app).entries(app, section).front().slots;
    assert(slots.size() == 2 && slots[0].args == inserted && slots[1].args == unchanged);
    int popups = 0;
    for (const auto &v : views) {
      if (v.page != Page::SlotOptions || !v.hasPopup()) continue;
      assert(v.hints.cross == "Edit" && v.hints.square == "Actions");
      assert(v.popup.rows.front().title == "Insert arg");
      if (popups++ == 0) assert(v.popup.rows.size() == 1 && v.rows[2].title == "(no arguments set)");
      else assert(v.popup.rows.size() == 2 && v.popup.rows[1].title == "Remove");
    }
    assert(popups == 2);

    // Edit starts on the current preset. The argument being replaced does
    // not block itself, but other arguments still constrain the picker.
    saved = edit(app, base + "# ARG_TRIANGLE_E1=-device=mx4sio\nARG_TRIANGLE_E1=-device=usb\n",
                 {Up, OK, OK, Down, OK, Down, OK, Down, OK, Start, Back});
    slots = Config::parse(saved, app).entries(app, section).front().slots;
    assert(slots.size() == 2 && slots[0].args == replaced && slots[1].args == unchanged);
    auto picker = std::find_if(views.begin(), views.end(), [](const View &v) { return v.page == Page::ArgumentPicker; });
    assert(picker != views.end() && picker[-1].page == Page::SlotOptions && picker[2].page == Page::SlotOptions);
    assert(picker->rows[2].disabled && !picker->rows[3].disabled && picker->rows[3].title == "-device=mx4sio");

    const string custom = "LK_AUTO_E1=app\nARG_AUTO_E1=existing\n";
    assert(edit(app, custom, {Down, OK, Down, Down, OK, Down, OK, OK, Back, Back, Back, Back, Back}) == custom);
    assert(std::any_of(views.begin(), views.end(), [](const View &v) {
      return v.scene == Scene::Keyboard && v.subtitle == "existing";
    }));
  }
}

void sharedEntryActions() {
  for (App app : {App::OSD, App::HOSD, App::MBR}) {
    const bool mbr = app == App::MBR;
    const Section section = mbr ? Section{Group::Launch, "auto"} : Section{Group::Menu};
    const string name = mbr ? "" : "name_OSDSYS_ITEM_1=Tools\n";
    const string blanks = mbr ? "boot_auto=\nboot_auto_arg1=\n" : "path1_OSDSYS_ITEM_1=\narg_OSDSYS_ITEM_1=\n";
    for (bool blank : {false, true}) {
      const auto input = "# test\n" + name + (blank ? blanks : "");
      const auto saved = mbr
          ? edit(app, input, {Up, OK, OK, Square, OK, Down, OK, OK, Back,
                              Down, Square, OK, OK, OK, Start, Start, Back})
          : edit(app, input, {Up, OK, OK, Down, Square, OK, Down, OK, OK, Back,
                              Down, Square, OK, OK, OK, Start, Start, Back});
      Strings choices;
      for (const auto &v : views) {
        if (v.page != (mbr ? Page::Paths : Page::MenuEntry) || !v.hasPopup()) continue;
        assert(v.popup.rows.size() == (blank ? 2u : 1u));
        choices.push_back(v.popup.rows.front().title);
        assert(v.rows.at(mbr ? 2 : 3).title == "(no arguments set)");
        if (choices.size() == 1) assert(v.rows.at(mbr ? 0 : 1).title == "(no paths set)");
      }
      assert(choices == Strings({"Insert path", "Insert arg"}));
      const auto entry = Config::parse(saved, app).entries(app, section).front();
      assert(entry.slots.size() == 1 && entry.slots.front().path.text == "mc0:/BOOT.ELF");
      assert(entry.args.size() == 1 && entry.args.front().text == "1");
      assert(entry.name == (mbr ? "" : "Tools"));
    }
  }
}

void navigation() {
  // The heading follows the physical launch key even when Circle is Cancel.
  for (App app : {App::FreeMC, App::FreeHD, App::MBR, App::PS2BBL, App::PSX}) {
    if (freeBoot(app))
      edit(app, "LK_Circle_E1=game\n", {Up, Up, OK, Down, OK, Back, Back, Back});
    else if (app == App::MBR)
      edit(app, "boot_circle=game\n", {Up, OK, Down, Down, Down, Down, OK, Back, Back, Back});
    else
      edit(app, "LK_CIRCLE_E1=game\n", {Up, OK, Down, OK, Down, OK, Back, Back, Back, Back});
    auto heading = std::find_if(views.begin(), views.end(), [](const View &v) { return v.page == Page::Paths; });
    assert(heading != views.end() && heading->titleIcon == "circle" && heading->title == "- Launch Key");
    if (bbl(app)) {
      auto detail = std::find_if(views.begin(), views.end(), [](const View &v) { return v.page == Page::SlotOptions; });
      assert(detail != views.end() && detail->titleIcon == "circle" && detail->title == "- E1");
    }
  }

  // Travel through the real UI and verify both directions, including same-title pages.
  for (App app : {App::FreeMC, App::FreeHD, App::MBR, App::PS2BBL, App::PSX}) {
    disk.clear();
    views.clear();
    disk[locations(app, "mc0:/", true, true).front()] = "# empty\n";
    openTarget(app);
    presses.insert(presses.end(), freeBoot(app) ? 2 : 1, Up);
    presses.insert(presses.end(), {OK, OK});
    const bool mbr = app == App::MBR;
    if (mbr) presses.push_back(OK);
    size_t picker = presses.size();
    presses.insert(presses.end(), mbr ? 4 : 3, Back);
    exitFromMain();
    UI({"mc0:/", true, true}).run();
    assert(presses.empty());
    SceneHistory history;
    assert(views[picker - 1].page == (mbr ? Page::Paths : Page::LaunchKeys));
    history.enter(views[picker - 1]);
    assert(views[picker].title == "Choose device");
    assert(views[picker].rows.at(0).title == "Enter path manually");
    assert(views[picker].rows.at(1).title == "Memory Card 1");
    if (bbl(app)) assert(views[picker].rows.at(1).help.find(app == App::PSX ? "PSXBBL" : "PS2BBL") != string::npos);
    for (const auto &row : views[picker].rows)
      if (row.title == "Credits" || row.title == "Poweroff" || row.title == "OSDSYS" ||
          row.title == "Check HDD" || row.title == "Browser 2.0 / HOSDMenu") assert(!row.help.empty());
    assert(views[picker].page == Page::PathPicker && history.enter(views[picker]));
    const auto &parent = views[picker + 1];
    assert(parent.page == views[picker - 1].page && history.enter(parent));
    assert(parent.hints.start.empty());
  }

  // Cancel and reopen the second launch key. A cursor reset would open the
  // existing first key's path list instead of the device picker.
  for (App app : {App::FreeMC, App::FreeHD, App::MBR, App::PS2BBL, App::PSX}) {
    const string data = app == App::MBR ? "boot_auto=first\nboot_start=\n" : "LK_TRIANGLE_E1=first\nLK_CIRCLE_E1=\n";
    int before = writes;
    auto saved = freeBoot(app) ? edit(app, data, {Up, Up, OK, Down, OK, Back, OK, Back, Back, Back})
               : app == App::MBR ? edit(app, data, {Up, OK, Down, OK, OK, Back, Back, OK, OK, Back, Back, Back, Back})
                                 : edit(app, data, {Up, OK, Down, OK, Back, OK, Back, Back, Back});
    assert(saved == data);
    assert(writes == before);
    assert(std::count_if(views.begin(), views.end(), [](const View &v) { return v.page == Page::PathPicker; }) == 2);
    assert(std::any_of(views.begin(), views.end(), [](const View &v) { return v.page == Page::Paths; }) == (app == App::MBR));
  }

  for (App app : {App::FreeMC, App::FreeHD}) {
    // A later fallback still counts, including a disabled one.
    for (const string &prefix : Strings{"", "# "}) {
      const string data = "LK_Triangle_E1=\n" + prefix + "LK_Triangle_E3=mc1:/BOOT.ELF\n";
      assert(edit(app, data, {Up, Up, OK, OK, Back, Back, Back}) == data);
      auto paths = std::find_if(views.begin(), views.end(), [](const View &v) { return v.page == Page::Paths; });
      assert(paths != views.end() && paths->rows.at(1).title == "mc1:/BOOT.ELF");
      assert(std::none_of(views.begin(), views.end(), [](const View &v) { return v.page == Page::PathPicker; }));
    }
    // Choosing the first path opens its editor and saves an active assignment.
    for (const string &data : Strings{"# empty\n", "# LK_Triangle_E1=\n"}) {
      auto saved = edit(app, data, {Up, Up, OK, OK, Up, OK, Start, Back});
      assert(Config::parse(saved, app).get("LK_Triangle_E1") == "OSDMENU");
      auto picker = std::find_if(views.begin(), views.end(), [](const View &v) { return v.page == Page::PathPicker; });
      assert(picker != views.end() && picker[2].page == Page::Paths && !picker[2].rows.front().disabled);
    }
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
    size_t picker = presses.size();
    presses.insert(presses.end(), {OK, Back}); // Cancel manual entry, then cancel the picker.
    presses.insert(presses.end(), bbl(app) ? 5 : 4, Back);
    exitFromMain();
    UI({"mc0:/", true, true}).run();
    assert(presses.empty());
    SceneHistory history;
    const Page parent = bbl(app) ? Page::SlotOptions : app == App::MBR ? Page::Paths : Page::MenuEntry;
    assert(views[picker - 1].page == parent);
    history.enter(views[picker - 1]);
    assert(views[picker].page == Page::ArgumentPicker && history.enter(views[picker]));
    assert(views[picker].rows.front().title == "Custom argument");
    assert(views[picker].rows.front().help == "Enter a custom argument with the keyboard.");
    for (const auto &row : views[picker].rows) {
      assert(!row.help.empty() && row.help != row.title && row.help.find("%s") == string::npos);
      assert(!starts(row.help, "arg_presets.") && !starts(row.help, "cdrom_options."));
    }
    assert(views[picker + 1].scene == Scene::Keyboard && history.enter(views[picker + 1]));
    assert(views[picker + 1].title == "Custom argument");
    assert(views[picker + 2].page == Page::ArgumentPicker && history.enter(views[picker + 2]));
    assert(views[picker + 3].page == parent && history.enter(views[picker + 3]));
  }

  // Removing the last argument leaves the placeholder selected. Edit goes
  // directly to the presets, and Back keeps the deletion pending.
  for (App app : {App::MBR, App::PS2BBL, App::PSX}) {
    auto saved = bbl(app)
        ? edit(app, "LK_TRIANGLE_E1=game\nARG_TRIANGLE_E1=remove-me\n",
               {Up, OK, OK, Down, OK, Down, Square, Up, OK, OK, Back, Start, Back})
        : edit(app, "boot_auto=game\nboot_auto_arg1=remove-me\n",
               {Up, OK, OK, Down, Square, Up, OK, OK, Back, Start, Back});
    assert(saved.find("remove-me") == string::npos && saved.find("game") != string::npos);
    const Page parent = bbl(app) ? Page::SlotOptions : Page::Paths;
    auto picker = std::find_if(views.begin(), views.end(), [](const View &v) { return v.page == Page::ArgumentPicker; });
    assert(picker != views.end() && picker[-1].page == parent && picker[1].page == parent);
  }
}

void textTickers() {
  for (auto timing : {TextTicker::title, TextTicker::value, TextTicker::help}) {
    TextTicker ticker;
    ticker.schedule(1, false, timing);
    assert(!ticker.advance() && !ticker.remaining);
    auto step = [&](size_t afterFirst, bool more, int frames, size_t expected) {
      for (int i = 1; i <= frames; ++i) {
        ticker.schedule(afterFirst, more, timing);
        assert(ticker.advance() == (i == frames));
      }
      assert(ticker.first == expected);
    };
    step(2, true, timing.start + timing.step, 2);
    step(5, true, timing.step, 5);
    step(6, false, timing.end, 0);
  }

  for (App app : {App::OSD, App::HOSD, App::FreeMC, App::FreeHD}) {
    const string file = "OSDSYS_menu_top_delimiter=" + string(64, '=') + "\n";
    assert(edit(app, file, {Down, OK, Back, Down, OK, Back, Back}) == file);
    const auto groups = schema(app);
    size_t group = 1;
    for (const auto &view : views) {
      if (view.page != Page::Fields) continue;
      const auto &fields = groups.at(group++);
      for (size_t i = 0; i < fields.size(); ++i) {
        bool scroll = fields[i].kind == Path || fields[i].kind == Text;
        assert(view.rows.at(i).ticker == (scroll ? Ticker::Value : Ticker::None));
      }
    }
    assert(group == 3);
  }
}

void offValues() {
  const string file = "OSDSYS_scroll_menu=0\n";
  assert(edit(App::OSD, file, {Down, OK, Down, Down, OK, Back, Back, Triangle}) == file);
  bool sawOff = false, sawOn = false;
  for (const auto &view : views) {
    if (view.page != Page::Fields) continue;
    const auto &row = view.rows.at(2);
    assert(row.title == "Infinite scrolling" && !row.disabled);
    if (row.value == "Off") {
      assert(row.dimValue);
      sawOff = true;
    } else {
      assert(row.value == "On" && !row.dimValue);
      sawOn = true;
    }
  }
  assert(sawOff && sawOn);
  for (App app : {App::PS2BBL, App::PSX}) {
    const string logo = "LOGO_DISPLAY=0\n";
    assert(edit(app, logo, {OK, Back, Back}) == logo);
    auto fields = std::find_if(views.begin(), views.end(), [](const View &v) { return v.page == Page::Fields; });
    assert(fields != views.end());
    const auto &row = fields->rows.at(1);
    assert(row.value == "Off" && row.dimValue && !row.disabled);
  }
}

void colorPicker() {
  ChannelHighlight highlight;
  highlight.slide(392, 48);
  assert(!highlight.moving && highlight.x == 392);
  highlight.slide(442, 50);
  assert(highlight.moving && highlight.x > 392 && highlight.x < 442);
  for (int i = 0; i < 12; ++i) highlight.slide(442, 50);
  assert(!highlight.moving && highlight.x == 442 && highlight.width == 50);

  const string file = "OSDSYS_unselected_color=0x33,0x44,0x55,0x40\n";
  for (App app : {App::OSD, App::HOSD, App::FreeMC, App::FreeHD}) {
    assert(edit(app, file, {Down, OK, Up, OK, Left, Up, Back, Back, Back}) == file);
    auto active = std::find_if(views.begin(), views.end(), [](const View &v) {
      return v.page == Page::Fields && v.rows.back().digit >= 0;
    });
    assert(active != views.end() && views.end() - active > 3);
    const auto &row = active->rows.back();
    assert(row.value == "R051 G068 B085 A064" && row.swatch == 0x334455 && row.swatchAlpha == 64);
    assert(active[1].rows.back().digit == 18 && active[2].rows.back().swatchAlpha == 65);
    assert(active[3].rows.back().digit == -1 && active[3].rows.back().swatchAlpha == 64);
    auto saved = edit(app, file, {Down, OK, Up, OK, Up, Left, Up, OK, Start, Back});
    assert(Config::parse(saved).get("OSDSYS_unselected_color") == "0x97,0x44,0x55,0x41");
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
    exitFromMain();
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

void localizedScreens() {
  for (const auto &code : languages) {
    const auto lang = Config::parse(languageData(code));
    disk.clear();
    views.clear();
    disk["mc0:/r3configurator.cnf"] = "default_language=" + code + "\n";
    const auto file = locations(App::OSD, "mc0:/", true, true).front();
    disk[file] = "OSDSYS_video_mode=AUTO\n";
    failRecovery = file;
    openTarget(App::OSD);
    presses.insert(presses.end(), {OK, Right, Start, OK, Back, Triangle});
    exitFromMain();
    UI({"mc0:/", true, true}).run();
    failRecovery.clear();
    assert(presses.empty() && views.front().hints.square == lang.get("main.main_settings"));
    auto failure = std::find_if(views.begin(), views.end(), [](const View &v) { return v.page == Page::SaveDialog; });
    assert(failure != views.end() && failure->title == lang.get("editor.save_failed"));
    auto message = lang.get("editor.save_restore");
    message.replace(message.find("%s"), 2, file);
    assert(failure->subtitle == message);
  }

  disk.clear();
  disk["mc0:/r3configurator.cnf"] = "default_language=pl\n";
  const auto file = locations(App::MBR, "mc0:/", true, true).front();
  disk[file] = "boot_auto=a\nboot_auto=b\nboot_start=a\nboot_start=b\n"
               "boot_select=a\nboot_select=b\nboot_select=c\nboot_select=d\nboot_select=e\n";
  views.clear();
  openTarget(App::MBR);
  presses.insert(presses.end(), {Up, OK, Back, Back});
  exitFromMain();
  UI({"mc0:/", true, true}).run();
  auto keys = std::find_if(views.begin(), views.end(), [](const View &v) { return v.page == Page::LaunchKeys; });
  assert(keys != views.end() && keys->rows.at(0).title == "Auto: (2 ścieżki) (0 arg.)");
  assert(keys->rows.at(1).title == "(2 wpisy) (0 arg.)");
  assert(keys->rows.at(2).title == "(5 wpisów) (0 arg.)");

  const auto bblFile = locations(App::PS2BBL, "mc0:/", true, true).front();
  for (const auto &[ms, expected] : std::map<int, string>{
           {1000, "1 sekunda"}, {1500, "1.5 sekundy"}, {5000, "5 sekund"},
           {12000, "12 sekund"}, {22000, "22 sekundy"}}) {
    disk[bblFile] = "KEY_READ_WAIT_TIME=" + std::to_string(ms) + "\n";
    views.clear();
    openTarget(App::PS2BBL);
    presses.insert(presses.end(), {Down, OK, Back, Back});
    exitFromMain();
    UI({"mc0:/", true, true}).run();
    auto fields = std::find_if(views.begin(), views.end(), [](const View &v) { return v.page == Page::Fields; });
    assert(fields != views.end() && fields->rows.front().value == expected);
  }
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
    exitFromMain();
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
    presses.insert(presses.end(), {Down, OK, Up, OK, Down, OK, OK, Back, Up, OK, Down, OK, OK, OK,
                                   Start, Back});
    exitFromMain();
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
    exitFromMain();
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
    else presses.insert(presses.end(), {OK, Down, OK});
    size_t picker = presses.size();
    const size_t toDvd = mbr ? 7 : app == App::HOSD ? 4 : 3;
    presses.insert(presses.end(), toDvd, Up);
    presses.insert(presses.end(), {OK, Start, Back});
    exitFromMain();
    UI({"mc0:/", true, true}).run();
    assert(presses.empty());
    assert(views[picker - 1].page == (mbr ? Page::Paths : Page::MenuEntry));
    assert(views[picker - 1].rows[mbr ? 0 : 1].title == "(no paths set)");
    const auto &rows = views[picker].rows;
    const size_t dvdIndex = rows.size() - toDvd;
    if (mbr) {
      assert(rows.at(dvdIndex + 1).title == "Browser 2.0 / HOSDMenu");
      assert(rows.at(dvdIndex + 2).title == "PlayStation Broadband Navigator");
      assert(rows.at(dvdIndex + 3).title == "XOSD (PSX ONLY!)");
      assert(rows.at(dvdIndex + 4).title == "OSDMenu (PSX ONLY!)");
    } else assert(rows.at(dvdIndex - 2).title == "Poweroff");
    assert(rows.at(dvdIndex - 1).title == "Launch disc with overrides");
    const auto &dvd = rows.at(dvdIndex);
    assert(dvd.title == "DVD Player / ESR" && dvd.value.empty());
    assert(dvd.help == " Starts the DVD Player or an ESR launcher.");
    auto &paths = views[picker + toDvd + 1];
    assert(paths.rows.size() == (mbr ? 1u : 2u) && paths.rows.back().title == "DVD Player / ESR");

    auto config = Config::parse(disk[file]);
    assert(config.get(mbr ? "boot_start" : "path1_OSDSYS_ITEM_1") == "dvd");
    assert(config.get(player) == "mc0:/PLAYER.ELF");
    auto entries = config.entries(app, mbr ? Section{Group::Launch, "start"} : Section{Group::Menu});
    assert(entries.size() == 1 && entries[0].slots.size() == 1);
    assert(entries[0].slots[0].path.text == "dvd" && !entries[0].off);
  }
}

void browserPreset() {
  const string elf = "hdd0:__system:pfs:/p2lboot/osdboot.elf";
  const string label = "Browser 2.0 / HOSDMenu";
  const Values expected = {{"-dev9=NICHDD"}, {"-titleid=SCPN_601.60"}};
  auto checkRow = [&](Page page) {
    auto view = std::find_if(views.rbegin(), views.rend(), [=](const View &v) { return v.page == page; });
    assert(view != views.rend());
    auto match = [&](const Row &r) { return r.title == label; };
    assert(std::count_if(view->rows.begin(), view->rows.end(), match) == 1);
    auto row = std::find_if(view->rows.begin(), view->rows.end(), match);
    assert(view->helpFor(*row).help.find("SCPN_601.60") != string::npos);
  };
  for (App app : {App::HOSD, App::PS2BBL, App::PSX}) {
    const bool loader = bbl(app);
    auto saved = loader ? edit(app, "# empty\n", {Up, OK, OK, Up, Up, Up, OK, Start, Back})
                        : edit(app, "name_OSDSYS_ITEM_1=BBN\n",
                               {Up, OK, OK, Down, OK, Up, Up, Up, OK, Start, Back});
    checkRow(Page::PathPicker);
    checkRow(loader ? Page::Paths : Page::MenuEntry);
    const string path = loader ? "LK_TRIANGLE_E1" : "path1_OSDSYS_ITEM_1";
    const string arg = loader ? "ARG_TRIANGLE_E1" : "arg_OSDSYS_ITEM_1";
    assert(saved.find(path + " = " + elf + "\n" + arg + " = -dev9=NICHDD\n" +
                      arg + " = -titleid=SCPN_601.60") != string::npos);
    const auto cfg = Config::parse(saved, app);
    auto entry = cfg.entries(app, loader ? Section{Group::Launch, "TRIANGLE"} : Section{Group::Menu}).front();
    assert(entry.slots.size() == 1 && entry.slots[0].path.text == elf);
    assert((loader ? entry.slots[0].args : entry.args) == expected);
    if (loader) assert(edit(app, saved, {Up, OK, OK, Back, Back, Back}) == saved);
    else assert(edit(app, saved, {Up, OK, OK, Down, Back, Back, Back}) == saved);
    checkRow(loader ? Page::Paths : Page::MenuEntry);
    if (!loader) continue;

    const string autoBoot = "LK_AUTO_E1=first\nARG_AUTO_E1=keep\nLK_AUTO_E2=" + elf +
        "\nARG_AUTO_E2=--kernel\nARG_AUTO_E2=pfs0:/p2lboot/ps2-linux-vga\nLK_AUTO_E3=" + elf +
        "\nLK_AUTO_E4=" + elf + "\nARG_AUTO_E4=--kernel\nARG_AUTO_E4=pfs0:/p2lboot/ps2-linux-ntsc\n";
    saved = edit(app, autoBoot, {Down, OK, Down, Down, Down, OK, OK, Up, Up, Up, OK, Start, Back});
    auto fields = std::find_if(views.begin(), views.end(), [](const View &v) { return v.page == Page::Fields; });
    assert(fields != views.end() && fields->rows[3].title == "PS2 Linux VGA");
    assert(fields->rows[4].title == elf && fields->rows[5].title == "PS2 Linux NTSC");
    auto slots = Config::parse(saved, app).entries(app, {Group::Launch, "AUTO"}).front().slots;
    assert(slots[0].args.at(0).text == "keep" && slots[1].args == expected && slots[2].args.empty());
  }
}

void networkEditor() {
  const string launcher = locations(App::HOSD, "mc0:/", true, true).front();
  const string root = "mmce0:/APPS/";
  const string ip = root + "ipconfig.cnf", smb = root + "smb.cnf", nfs = root + "nfs.cnf";
  const string dat = "mc0:/SYS-CONF/IPCONFIG.DAT";
  const string base = "name_OSDSYS_ITEM_1=Games\npath1_OSDSYS_ITEM_1=" + root + "NHDDL.ELF\n";
  auto run = [&](const string &device, std::initializer_list<Key> script) {
    const string config = base + "arg_OSDSYS_ITEM_1=-device=" + device + "\n";
    disk[launcher] = config;
    views.clear();
    openTarget(App::HOSD);
    presses.insert(presses.end(), {Up, OK, OK, Up, OK, OK});
    presses.insert(presses.end(), script);
    presses.insert(presses.end(), {Back, Back, Back, Back});
    exitFromMain();
    UI({"mc0:/", true, true}).run();
    assert(presses.empty() && disk.at(launcher) == config);
  };
  disk.clear();
  cards[1] = false;
  disk[ip] = "# PS2\r\nip = 1.1.1.2 # static\r\n#gw=1.1.1.1\r\nother=keep\r\n";
  run("udpfs", {OK, OK, Square, OK, Start, Start});
  assert(disk[ip] == "# PS2\r\nip = 1.1.1.1 # static\r\n#gw=1.1.1.1\r\nother=keep\r\n");
  auto list = std::find_if(views.begin(), views.end(), [](const View &v) { return v.page == Page::NetworkFiles; });
  assert(list != views.end() && list->rows.size() == 2 && list->rows[0].title == "ipconfig.cnf");
  assert(list->rows[0].value == "(exists)" && list->rows[1].title == dat && list->rows[1].value == "(doesn't exist)");
  assert(list->rows[0].help == "IP: 1.1.1.2, Subnet mask: (not set), Gateway: (not set)");
  assert(list->rows[0].dimHelp.size() == 2 && list->rows[1].dimHelp.size() == 3);
  auto lastPicker = []() -> const Rows & {
    auto it = std::find_if(views.rbegin(), views.rend(), [](const View &v) { return v.page == Page::NetworkFiles; });
    assert(it != views.rend());
    return it->rows;
  };
  assert(lastPicker()[0].help == "IP: 1.1.1.1, Subnet mask: (not set), Gateway: (not set)");
  disk[dat] = "10.0.0.2 255.255.255.0 10.0.0.1\r\nkeep\r\n";
  run("smb", {Down, Down, OK, OK, Square, Right, Right, OK, Start, Back, OK});
  assert(disk[dat] == "10.0.0.3 255.255.255.0 10.0.0.1\r\nkeep\r\n");
  assert(lastPicker().size() == 3 && lastPicker()[0].title == "smb.cnf" &&
         lastPicker()[1].title == "ipconfig.cnf" && lastPicker()[2].title == dat);
  assert(lastPicker()[2].help == "IP: 10.0.0.3, Subnet mask: 255.255.255.0, Gateway: 10.0.0.1");
  disk[dat] = "10.0.0.2 255.255.255.0 10.0.0.1" + string(2, '\0');
  run("nfs", {Down, Down, OK, OK, Square, Right, Right, OK, Start, Start});
  assert(disk[dat] == "10.0.0.3 255.255.255.0 10.0.0.1" + string(2, '\0'));
  // Empty and DHCP addresses are valid only in the CNF. Reject them in the
  // card editor immediately, leaving its original address and padding intact.
  const string staticDat = disk.at(dat);
  int before = writes;
  run("udpfs", {Down, OK, OK, Square, Square, Square, Square, Square, Square, Square, Square, Start, Back});
  auto rejected = [] {
    return std::any_of(views.begin(), views.end(), [](const View &v) {
      return v.page == Page::Notice && v.title == "Invalid selection";
    });
  };
  assert(rejected() && writes == before);
  run("smb", {Down, Down, OK, OK, Square, Square, Square, Square, Square, Square, Square, Square,
              Down, Down, Right, Right, OK, Right, Right, Right, OK, Down, Left, Left, OK,
              Up, Up, Right, Right, Right, Right, Right, Right, OK, Start, Back});
  assert(rejected() && writes == before && disk.at(dat) == staticDat);
  disk[ip] = "ip=1.1.1.1\n";
  run("nfs", {Down, OK, OK, Square, Square, Square, Square, Square, Square, Square, Start, Start});
  assert(disk.at(ip) == "ip=\n");
  run("udpfs", {OK, OK, Down, Down, Right, Right, OK, Right, Right, Right, OK, Down, Left, Left, OK,
                Up, Up, Right, Right, Right, Right, Right, Right, OK, Start, Start});
  assert(disk.at(ip) == "ip=dhcp\n" && disk.at(dat) == staticDat);
  disk[smb] = "srv=10.0.0.3\nuser=guest\npass=secret\nshare=PS2\n";
  run("smb", {OK, Down, Down, OK, OK, Start, Start});
  assert(disk[smb] == "srv=10.0.0.3\nuser=guest\npass=secret1\nshare=PS2\n");
  assert(lastPicker()[0].help == "Server IP address: 10.0.0.3, Username: guest, Share name: PS2");
  assert(lastPicker()[1].help == "IP: dhcp, Subnet mask: (not set), Gateway: (not set)");
  for (const auto &view : views) {
    assert(view.subtitle.find("secret") == string::npos);
    for (const auto &r : view.rows)
      assert(r.value.find("secret") == string::npos && r.help.find("secret") == string::npos);
  }
  cards[1] = true;
  disk["mc1:/SYS-CONF/IPCONFIG.DAT"] = "192.168.1.10 255.255.255.0 192.168.1.1";
  disk[nfs] = "srv=10.0.0.2\nexport=/srv/ps2\n#uid=0\n";
  run("nfs", {OK, Down, Down, OK, OK, Start, Start});
  assert(disk[nfs] == "srv=10.0.0.2\nexport=/srv/ps2\n#uid=0\nuid=1\n");
  assert(lastPicker().size() == 4 && lastPicker()[0].title == "nfs.cnf" && lastPicker()[1].title == "ipconfig.cnf" &&
         lastPicker()[2].title == dat && lastPicker()[3].title == "mc1:/SYS-CONF/IPCONFIG.DAT");
  assert(lastPicker()[0].help == "Server IP address: 10.0.0.2, Export path: /srv/ps2, User ID: 1, Group ID: (not set)");
  assert(lastPicker()[3].help == "IP: 192.168.1.10, Subnet mask: 255.255.255.0, Gateway: 192.168.1.1");
  disk.erase(ip);
  run("nfs", {Down, OK, OK, OK, Start, Back}); // Invalid IP, no file created.
  assert(!disk.count(ip));
  run("smb", {Down, OK, OK, OK, Up, Up, Right, Right, Right, Right, OK, Down, Down, OK,
              Up, Up, OK, Down, Down, OK, Up, Up, OK, Down, Down, OK, Start, Back, Triangle});
  assert(!disk.count(ip));
  run("smb", {Down, OK, OK, OK, Up, Up, Right, Right, Right, Right, OK, Down, Down, OK,
              Up, Up, OK, Down, Down, OK, Up, Up, OK, Down, Down, OK, Start, Start});
  assert(disk.at(ip) == "ip=1.1.1.1\n");
  // Open network settings immediately when adding SMB. Cancel out of the
  // file list and save the new argument independently.
  const auto updated = edit(App::HOSD, base, {Up, OK, OK, Up, OK, Down, Down, Down, Down, Down, Down,
                                             Down, Down, Down, OK, OK, Back, Select, Back, Start, Back});
  assert(Config::parse(updated).get("arg_OSDSYS_ITEM_1") == "-device=smb");
  bool checkedShare = false, checkedConflict = false;
  for (const auto &view : views) {
    if (view.page == Page::NetworkFiles) checkedShare = view.rows.front().title == "smb.cnf";
    if (view.page == Page::ArgumentPicker)
      for (const auto &row : view.rows)
        if (row.title == "-device=nfs (incompatible)") checkedConflict = row.disabled;
  }
  assert(checkedShare && checkedConflict);
  const ArgumentProfile profile({root + "NHDDL.ELF"});
  Values devices = {{"-device=smb"}, {"-device=usb"}, {"-video=480p"}};
  assert(profile.conflicts(devices, "-device=nfs"));
  assert(profile.conflicts(devices, "-device=usb"));
  assert(profile.conflicts(devices, "-video=720p"));
  devices[0].text = "-device=nfs";
  assert(profile.conflicts(devices, "-device=smb"));
  assert(!profile.conflicts(devices, "-device=udpfs"));
  devices[0].off = true;
  assert(!profile.conflicts(devices, "-device=smb"));
}

void editGsmArguments() {
  auto checkPicker = [](Page parent) {
    auto mode = std::find_if(views.begin(), views.end(), [](const View &v) { return v.page == Page::VideoMode; });
    assert(mode != views.end() && mode != views.begin() && mode[-1].page == parent);
    assert(mode->subtitle == "fp2:1" && mode[2].page == Page::Compatibility && mode[2].subtitle == "fp1");
    assert(std::none_of(views.begin(), views.end(), [](const View &v) {
      return v.page == Page::ArgumentPicker || v.scene == Scene::Keyboard;
    }));
  };
  for (App app : {App::OSD, App::HOSD, App::MBR}) {
    const bool mbr = app == App::MBR;
    const string key = mbr ? "boot_auto_arg1" : "arg_OSDSYS_ITEM_1";
    const string base = mbr ? "boot_auto=game\n" : "name_OSDSYS_ITEM_1=Game\npath1_OSDSYS_ITEM_1=game\n";
    auto saved = edit(app, base + key + "=-gsm=fp2:1\n",
                      {Up, OK, OK, mbr ? Down : Up, OK, Up, OK, Down, OK, Start, Back});
    checkPicker(mbr ? Page::Paths : Page::MenuEntry);
    assert(Config::parse(saved, app).get(key) == "-gsm=fp1:2");
  }
  for (App app : {App::PS2BBL, App::PSX}) {
    const string key = "LK_TRIANGLE_E1=game\n# ARG_TRIANGLE_E1=-GSM=fp2:1\n";
    auto saved = edit(app, key, {Up, OK, OK, Down, OK, Down, OK, Up, OK, Down, OK, Start, Back});
    checkPicker(Page::SlotOptions);
    auto slots = Config::parse(saved, app).entries(app, {Group::Launch, "TRIANGLE"}).front().slots;
    assert(slots[0].args[0].off && slots[0].args[0].text == "-gsm=fp1:2");

    const string autoBoot = "LK_AUTO_E1=game\nARG_AUTO_E1=-gsm=fp2:1\n";
    assert(edit(app, autoBoot, {Down, OK, Down, Down, OK, Down, OK, Up, OK, Back, Back, Back, Back}) == autoBoot);
    checkPicker(Page::SlotOptions);
    saved = edit(app, autoBoot, {Down, OK, Down, Down, OK, Down, OK, Up, Up, OK, Start, Back});
    slots = Config::parse(saved, app).entries(app, {Group::Launch, "AUTO"}).front().slots;
    assert(slots[0].args[0].off && slots[0].args[0].text == "-gsm=fp2:1");
  }
}

void argumentExamples() {
  auto row = [](Page page, const string &title) -> const Row & {
    for (const auto &view : views)
      if (view.page == page)
        for (const auto &r : view.rows) if (r.title == title) return r;
    std::fprintf(stderr, "Missing row %s\n", title.c_str());
    std::abort();
  };
  const string item = "name_OSDSYS_ITEM_1=Test\npath1_OSDSYS_ITEM_1=mc0:/BOOT.ELF\n";
  auto saved = edit(App::OSD, item, {Up, OK, OK, Up, OK, Down, Down, Down, OK,
                                   Down, Down, OK, Down, OK, Start, Back});
  assert(Config::parse(saved).get("arg_OSDSYS_ITEM_1") == "-gsm=fp2:1");
  assert(row(Page::ArgumentPicker, "-gsm=v:c").help == row(Page::MenuEntry, "-gsm=fp2:1").help);
  assert(row(Page::ArgumentPicker, "-titleid=XXXX_XXX.XX").help.find("11") != string::npos);
  assert(row(Page::ArgumentPicker, "-dev9=NIC").help != row(Page::ArgumentPicker, "-dev9=NICHDD").help);
  for (const auto &view : views)
    if (view.page == Page::ArgumentPicker)
      for (const auto &r : view.rows)
        assert(!starts(r.title, "-device=") && !starts(r.title, "-video=") && !starts(r.title, "-lang=") &&
               r.title != "-patinfo" && r.title != "-cdboot");

  saved = edit(App::HOSD, item + "path2_OSDSYS_ITEM_1=mass:/NHDDL.ELF\n",
               {Up, OK, OK, Up, OK, Down, Down, Down, Down, Down, Down, Down, Down, OK, Back, Start, Back});
  assert(Config::parse(saved).get("arg_OSDSYS_ITEM_1") == "-device=udpfs");
  assert(saved.find("_ip=") == string::npos);
  assert(row(Page::ArgumentPicker, "-device=usb").help.find("USB") != string::npos);
  assert(row(Page::ArgumentPicker, "-device=udpfs").help == row(Page::MenuEntry, "-device=udpfs").help);
  for (const auto &view : views) {
    if (view.page != Page::ArgumentPicker) continue;
    int count = 0;
    for (const auto &r : view.rows) {
      if (r.title == "Launcher options") break;
      if (r.disabled || r.title.front() != '-') continue;
      assert(!r.help.empty() && !starts(r.help, "nhddl.") && !starts(r.help, "-"));
      assert(!starts(r.title, "-mode=") && r.title.find("_ip=") == string::npos);
      ++count;
    }
    assert(count == 24);
    break;
  }
  assert(row(Page::ArgumentPicker, "-device=dvr").help.find("PSX") != string::npos);

  const string mixedCase = "name_OSDSYS_ITEM_1=Games\npath1_OSDSYS_ITEM_1=usb0:/NhDdL.ElF\n";
  saved = edit(App::HOSD, mixedCase, {Up, OK, OK, Up, OK, Up, Up, Up, Up, Up, Up, Up, Up, Up, Up,
                                     OK, Back, OK, OK, Start, Back});
  assert(Config::parse(saved).get("arg_OSDSYS_ITEM_1") == "-lang=en");
  assert(row(Page::ArgumentPicker, "-lang=").help == row(Page::MenuEntry, "-lang=en").help);
  auto language = std::find_if(views.begin(), views.end(), [](const View &v) {
    return v.title == "Select language" && v.subtitle == "NHDDL";
  });
  assert(language != views.end() && language->rows.size() == languages.size());
  assert(language->rows.front().title == "English" && language->rows.front().value == "-lang=en");
  assert(language->rows[1].title == "Deutsch" && language->rows[1].value == "-lang=de");
  saved = edit(App::HOSD, saved, {Up, OK, OK, Up, OK, Down, OK, Start, Back});
  assert(Config::parse(saved).get("arg_OSDSYS_ITEM_1") == "-lang=de");
  saved = edit(App::HOSD, saved, {Up, OK, OK, Up, OK, Up, OK, Start, Back});
  assert(Config::parse(saved).get("arg_OSDSYS_ITEM_1") == "-lang=en");
  const string custom = mixedCase + "arg_OSDSYS_ITEM_1=-lang=it\n";
  assert(edit(App::OSD, custom, {Up, OK, OK, Up, OK, OK, Back, Back, Back}) == custom);

  const string nhddl = item + "path2_OSDSYS_ITEM_1=mmce0:/NHDDL.ELF\n";
  saved = edit(App::HOSD, nhddl, {Up, OK, OK, Up, OK, Down, Down, Down, Down, Down, Down,
                                 Down, Down, Down, Down, Down, OK, Down, Down, OK, Start, Back});
  assert(Config::parse(saved).get("arg_OSDSYS_ITEM_1") == "-probe_delay=5");
  assert(row(Page::ArgumentPicker, "-probe_delay=N").help == row(Page::MenuEntry, "-probe_delay=5").help);
  saved = edit(App::HOSD, nhddl, {Up, OK, OK, Up, OK, Up, Up, Up, Up, Up, Up, Up, Up, Up,
                                 OK, Down, OK, OK, Start, Back});
  assert(Config::parse(saved).get("arg_OSDSYS_ITEM_1") == "-neutrino=mc0:/BOOT.ELF");
  saved = edit(App::HOSD, nhddl, {Up, OK, OK, Up, OK, Up, Up, Up, Up, Up, Up, Up, Up,
                                 OK, Down, Down, Down, Down, Down, OK, OK, Start, Back});
  assert(Config::parse(saved).get("arg_OSDSYS_ITEM_1") == "-dvd=usb0:/GAME.ISO");

  saved = edit(App::MBR, "boot_auto=cdrom\n", {Up, OK, OK, Down, OK, Down, Down, Down, Down, OK,
                                              Down, OK, OK, Back, Start, Back});
  assert(Config::parse(saved).get("boot_auto_arg1") == "-dkwdrv=mc0:/BOOT.ELF");
  assert(row(Page::ArgumentPicker, "-dkwdrv=<path>").help != row(Page::ArgumentPicker, "-dkwdrv").help);
  assert(row(Page::ArgumentPicker, "-noflags").help == "Skip all disc and application launch modifiers.");
}

void launchRules() {
  assert(ArgumentProfile({"hdd0:__sysconf:pfs:/a", "pfs0:/b"}).patinfo);
  assert(ArgumentProfile({"hdd1:game:PATINFO"}).patinfo);
  assert(!ArgumentProfile({"hdd0:game:pfs:/a", "mass:/b"}).patinfo);
  assert(!ArgumentProfile({"mass:/nhddl/boot.elf"}).nhddl);
  assert(!ArgumentProfile({"mass:/nhddl.elf", "mc0:/dkwdrv.elf"}).nhddl);
  auto picker = []() -> const View & {
    auto v = std::find_if(views.begin(), views.end(), [](const View &v) { return v.page == Page::ArgumentPicker; });
    assert(v != views.end());
    return *v;
  };
  const string item = "name_OSDSYS_ITEM_1=App\npath1_OSDSYS_ITEM_1=mass:/NHDDL.ELF\n";
  auto saved = edit(App::OSD, item + "arg_OSDSYS_ITEM_1=-video=pal\n# arg_OSDSYS_ITEM_1=-dev9=NIC\n",
                    {Up, OK, OK, Down, Down, Select, Down, OK, Start, Back});
  assert(Config::parse(saved).get("arg_OSDSYS_ITEM_1") == "-device=usb");
  int blocked = 0;
  for (const auto &r : picker().rows) if (r.disabled && starts(r.title, "-")) {
    assert(r.title.find("(in use)") != string::npos);
    ++blocked;
  }
  assert(blocked == 7);
  const ArgumentProfile nhddl({"mc0:/other.elf", "usb0:/apps/NhDdL.ElF"});
  Values video = {{"-video=720p"}};
  assert(nhddl.conflicts(video, "-widescreen"));
  assert(!nhddl.conflicts(video, "-widescreen", &video[0]));
  assert(!ArgumentProfile({"mc0:/other.elf"}).conflicts(video, "-widescreen"));
  video[0].off = true;
  assert(!nhddl.conflicts(video, "-widescreen"));
  video[0] = {"-video=480p"};
  assert(!nhddl.conflicts(video, "-widescreen"));
  video[0] = {"-widescreen"};
  assert(nhddl.conflicts(video, "-video=720p") && !nhddl.conflicts(video, "-video=576p"));

  const auto hd = item + "arg_OSDSYS_ITEM_1=-video=720p\n";
  assert(edit(App::OSD, hd, {Up, OK, OK, Up, Select, Back, Back, Back, Back}) == hd);
  assert(std::any_of(picker().rows.begin(), picker().rows.end(), [](const Row &row) {
    return starts(row.title, "-widescreen") && row.disabled;
  }));
  const auto disabled = hd + "# arg_OSDSYS_ITEM_1=-widescreen\n";
  assert(edit(App::OSD, disabled, {Up, OK, OK, Up, Triangle, Back, Back, Back}) == disabled);
  assert(std::any_of(views.begin(), views.end(), [](const View &v) { return v.page == Page::Notice; }));
  saved = edit(App::PS2BBL, "LK_TRIANGLE_E1=mass:/NHDDL.ELF\nARG_TRIANGLE_E1=-udpbd_ip=10.0.0.1\n",
               {Up, OK, OK, Down, OK, Down, Select, Down, Down, OK, Start, Back});
  auto args = Config::parse(saved, App::PS2BBL).entries(App::PS2BBL, {Group::Launch, "TRIANGLE"}).front().slots[0].args;
  assert(args.size() == 2 && args[0].text == "-udpbd_ip=10.0.0.1" && args[1].text == "-device=mx4sio");
  saved = edit(App::OSD, item + "arg_OSDSYS_ITEM_1=-mode=udpfs\narg_OSDSYS_ITEM_1=-udpfs_ip=1.2.3.4\n",
               {Up, OK, OK, Down, Down, Square, Up, OK, Start, Back});
  assert(saved.find("-mode=udpfs") == string::npos && saved.find("-udpfs_ip=1.2.3.4") != string::npos);
  edit(App::PSX, "LK_TRIANGLE_E1=mc0:/DKWDRV.ELF\n",
       {Up, OK, OK, Down, OK, Down, OK, Back, Back, Back, Back, Back});
  assert(picker().rows.size() == 2 && picker().rows.back().title == "-cdboot");

  for (App app : {App::OSD, App::HOSD}) {
    saved = edit(app, item, {Up, OK, Square, Down, OK, Start, Start, Back});
    auto panel = std::find_if(views.begin(), views.end(), [](const View &v) { return v.hasPopup(); });
    assert(panel != views.end() && panel->popup.rows.at(0).title == "Insert entry");
    assert(panel->popup.rows.at(1).title == "Insert separator" && panel[2].scene == Scene::Keyboard);
    assert(Config::parse(saved).get("name_OSDSYS_ITEM_2") == "$!");
    assert(saved.find("path1_OSDSYS_ITEM_2") == string::npos);
    saved = edit(app, item, {Up, OK, Square, OK, OK, OK, Start, Start, Back});
    assert(saved.find("# name_OSDSYS_ITEM_2 = 1") != string::npos);
    assert(views.end() != std::find_if(views.begin(), views.end(), [](const View &v) {
      return v.scene == Scene::Keyboard && v.subtitle == "1";
    }));
  }

  vector<Slot> slots = {{1, {"mc0:/BOOT.ELF"}}};
  PathTarget extra{&slots, 0};
  assert(extra.conflicts("dvd") && extra.conflicts("cdrom") && extra.conflicts("$CREDITS"));
  assert(!extra.conflicts("$OSDSYS") && !extra.conflicts("usb0:/APP.ELF"));
  PathTarget automatic{&slots, 2, true};
  assert(!automatic.conflicts("OSDSYS") && !automatic.conflicts("FASTBOOT") && automatic.conflicts("POWEROFF"));
  slots[0].path.text = "OSDSYS";
  assert(automatic.conflicts("OSDMENU") && !automatic.conflicts("FASTBOOT"));
  slots.clear();
  assert(automatic.conflicts("POWEROFF"));

  // With a fallback path, the exclusive commands are dimmed and skipped.
  saved = edit(App::OSD, item + "path2_OSDSYS_ITEM_1=second\n",
               {Up, OK, OK, Down, OK, Up, Back, Back, Back, Back});
  auto view = std::find_if(views.begin(), views.end(), [](const View &v) { return v.page == Page::PathPicker; });
  assert(view != views.end() && view->rows.back().title == "DVD Player / ESR" && view->rows.back().disabled);
  assert(view->rows[view->rows.size() - 2].disabled);
  assert(Config::parse(saved).get("path2_OSDSYS_ITEM_1") == "second");
}

void pathPicker() {
  // Editing starts on manual entry. Back from the keyboard or a device
  // returns to the same picker and retains the selected row.
  const string item = "name_OSDSYS_ITEM_1=Movies\npath1_OSDSYS_ITEM_1=mc0:/OLD.ELF\n";
  listed.clear();
  auto saved = edit(App::OSD, item, {Up, OK, OK, Down, OK, OK, Back, Down, OK, Back, OK,
                                    OK, Back, Start, Back});
  auto picker = std::find_if(views.begin(), views.end(), [](const View &v) { return v.page == Page::PathPicker; });
  assert(picker != views.end() && picker->title == "Choose device" && picker->subtitle == "mc0:/OLD.ELF");
  Strings titles;
  for (const auto &row : picker->rows) titles.push_back(row.title);
  assert(titles == Strings({"Enter path manually", "Memory Card 1", "Memory Card 2", "MMCE in slot 1",
      "MMCE in slot 2", "USB Mass Storage 1", "USB Mass Storage 2", "MX4SIO", "APA-formatted HDD",
      "APA-formatted HDD 2", "exFAT-formatted HDD 1", "exFAT-formatted HDD 2", "XFROM (PSX ONLY!)",
      "OSDSYS", "Poweroff", "Launch disc with overrides", "DVD Player / ESR", "PS2 Linux NTSC", "PS2 Linux VGA"}));
  assert(picker[1].scene == Scene::Keyboard && picker[1].subtitle == "mc0:/OLD.ELF");
  assert(picker[2].page == Page::PathPicker && picker[4].page == Page::Browser);
  assert(picker[5].page == Page::PathPicker && picker[6].page == Page::Browser);
  assert(listed == Strings({"mc0:/", "mc0:/"}));
  assert(Config::parse(saved).get("path1_OSDSYS_ITEM_1") == "mc0:/BOOT.ELF");

  // IRX browsing excludes special commands and both rows for a missing card.
  cards[1] = false;
  edit(App::PS2BBL, "LOAD_IRX_E1=mc0:/mod.irx\n", {OK, Up, OK, OK, Back, Back, Back, Back});
  cards[1] = true;
  picker = std::find_if(views.begin(), views.end(), [](const View &v) { return v.page == Page::PathPicker; });
  assert(picker != views.end() && picker->title == "Choose device");
  assert(picker->rows.at(0).title == "Enter path manually" && picker->rows.at(1).title == "Memory Card 1");
  assert(picker->rows.at(2).title == "MMCE in slot 1" && picker->rows.at(3).title == "USB Mass Storage 1");
  assert(picker->rows.back().title == "exFAT-formatted HDD 2");
}

void entryActions() {
  disk.clear();
  views.clear();
  string file = "mc0:/SYS-CONF/OSDMENU.CNF";
  disk[file] = "name_OSDSYS_ITEM_1 = Movies\npath1_OSDSYS_ITEM_1 = mass:/Movies.elf\n";
  openTarget(App::OSD);
  presses.insert(presses.end(), {Up, OK, OK, Down, Square, OK, Down, Down, OK});
  size_t folder = presses.size();
  presses.insert(presses.end(), {Down, OK, OK, Back, Start, Back});
  exitFromMain();
  UI({"mc0:/", true, true}).run();
  assert(presses.empty() && views[9].rows.size() == 4 && views[9].hints.square == "Actions");
  assert(views[10].popup.rows.front().title == "Insert path");
  assert(views[10].popup.title.empty() && views[10].popup.hints.square == "Actions");
  const auto &rows = views[folder].rows;
  assert(rows.size() == 2 && rows[0].title == "BOOT.ELF" && rows[0].value.empty());
  assert(rows[1].title == "PROFILE" && rows[1].value.empty());
  auto cfg = Config::parse(disk[file]);
  assert(cfg.get("path1_OSDSYS_ITEM_1") == "mass:/Movies.elf");
  assert(cfg.get("path2_OSDSYS_ITEM_1") == "mc1:/PROFILE/BOOT.ELF");

  views.clear();
  disk[file] = "name_OSDSYS_ITEM_1 = Exit\n";
  openTarget(App::OSD);
  presses.insert(presses.end(), {Up, OK, OK, Down, OK, Up, Up, Up, Up, Up, OK,
             Start, Back});
  exitFromMain();
  UI({"mc0:/", true, true}).run();
  assert(presses.empty() && views[16].rows.at(1).title == "Poweroff");
  assert(Config::parse(disk[file]).get("path1_OSDSYS_ITEM_1") == "POWEROFF");

  disk.clear();
  views.clear();
  string ini = "mc0:/SYS-CONF/PS2BBL.INI";
  disk[ini] = "LK_AUTO_E1 = $CREDITS\n";
  openTarget(App::PS2BBL);
  presses.insert(presses.end(), {Down, OK, Down, Down, OK, OK,
             Up, Up, Up, Up, OK, Start, Back});
  exitFromMain();
  UI({"mc0:/", true, true}).run();
  assert(presses.empty() && views[12].rows.at(2).title == "Credits");
  assert(views[13].rows.at(0).title == "Path: Credits" && views[14].subtitle == "Credits");
  assert(views[14].rows.at(views[14].rows.size() - 4).title == "Check HDD");
  assert(views[19].page == Page::SlotOptions && views[19].rows.at(0).title == "Path: Check HDD");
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
  exitFromMain();
  UI({"mc0:/", true, true}).run();
  assert(presses.empty() && failWrite.empty());
  assert(views[failed - 1].page == Page::Fields && views[failed].title == "Save failed");
  assert(views[failed + 1].page == Page::Categories);
  assert(views[failed + 2].title == "Save changes before leaving?");
  assert(views[failed + 3].page == Page::Categories);
  assert(views[failed + 4].page == Page::SaveDialog && views[failed + 5].title == "Saved");
  assert(views[failed + 6].scene == Scene::Main && views[failed + 6].background == int(App::OSD));
  SceneHistory history;
  history.enter(views[failed - 1]);
  for (size_t i = failed; i <= failed + 6; ++i) assert(!history.enter(views[i]));
  assert(views[failed + 7].scene == Scene::Exit && !history.enter(views[failed + 7]));

  // A failed Save on the way out must leave the edits available until
  // the user retries or explicitly discards them.
  const string original = "OSDSYS_video_mode=AUTO\n";
  failWrite = locations(App::OSD, "mc0:/", true, true).front();
  assert(edit(App::OSD, original, {OK, Right, Back, Back, OK, OK, Back, Triangle}) == original);
  auto failure = std::find_if(views.begin(), views.end(), [](const View &v) { return v.title == "Save failed"; });
  assert(failure != views.end() && views.end() - failure >= 4);
  assert(failure[1].page == Page::Categories && failure[1].hints.start == "Save");
  assert(failure[2].page == Page::SaveDialog && failure[3].scene == Scene::Main);
  assert(failure[3].background == int(App::OSD));
}

void controller() {
  disk.clear();
  writes = 0;
  string file = "mc0:/SYS-CONF/OSDMENU.CNF";
  disk[file] = "OSDSYS_video_mode=AUTO\n# untouched\n";
  openTarget(App::OSD);
  presses.insert(presses.end(), {OK, Right, Start, Back});
  exitFromMain();
  UI({"mc0:/", true, true}).run();
  assert(presses.empty() && disk[file] == "# [Global]\nOSDSYS_video_mode=PAL\n# untouched\n");
  int count = writes;
  openTarget(App::OSD);
  presses.insert(presses.end(), {OK, Right, Back, Back, Triangle});
  exitFromMain();
  UI({"mc0:/", true, true}).run();
  assert(presses.empty() && writes == count);
  // Create a FreeMCBoot AUTO launch key through the browser and choose mc?:.
  openTarget(App::FreeMC);
  presses.insert(presses.end(), {Down, Down, Down, OK, Down, OK, Down, OK, OK, OK, Start, Back});
  exitFromMain();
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
    exitFromMain();
    UI({"mc0:/", true, true}).run();
    assert(presses.empty() && disk.size() == 1);
    assert(disk.count(locations(target, "mc0:/", true, true).front()));
    assert(views[saved - 1].scene == Scene::Editor);
    assert(views[saved].page == Page::Notice && screens[saved] == "Saved");
    assert(views[saved].subtitle == locations(target, "mc0:/", true, true).front());
    assert(views[saved + 1].scene == Scene::Editor && views[saved + 2].scene == Scene::Main);
    const App selected = target == App::GSM ? App::OSD : target == App::Settings ? App::FreeMC : target;
    assert(views[saved + 2].background == int(selected));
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
  exitFromMain();
  UI({"mc0:/", true, true}).run();
  assert(presses.empty() && writes == count);

  // Editing a nested slot then pressing START must flush the nested changes first.
  disk["mc0:/SYS-CONF/PS2BBL.INI"] = "LK_AUTO_E1 = mc0:/BOOT.ELF\nARG_AUTO_E1 = -appid\n";
  openTarget(App::PS2BBL);
  presses.insert(presses.end(), {Down, OK, Down, Down, OK, Down, Triangle, Start, Back});
  exitFromMain();
  UI({"mc0:/", true, true}).run();
  assert(presses.empty() && disk["mc0:/SYS-CONF/PS2BBL.INI"].find("# ARG_AUTO_E1 = -appid") != string::npos);
}
} // namespace r3

int main() {
  r3::controls();
  r3::buttonEdges();
  r3::logoTiming();
  r3::menuLayout();
  r3::transitionGeometry();
  r3::stickDeadZones();
  r3::formats();
  r3::configLookups();
  r3::organizedFiles();
  r3::storage();
  r3::recovery();
  r3::configFileEndings();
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
  r3::removeLaunchAssignments();
  r3::launchPreviews();
  r3::pathLists();
  r3::largeSharedPreview();
  r3::slotArgumentActions();
  r3::sharedEntryActions();
  r3::navigation();
  r3::textTickers();
  r3::offValues();
  r3::colorPicker();
  r3::resetPopups();
  r3::exitControls();
  r3::mainLanguage();
  r3::localizedScreens();
  r3::overlays();
  r3::discLaunchers();
  r3::dvdPaths();
  r3::browserPreset();
  r3::editGsmArguments();
  r3::argumentExamples();
  r3::networkEditor();
  r3::launchRules();
  r3::pathPicker();
  r3::entryActions();
  r3::moveActions();
  r3::saveTransitions();
  r3::controller();
  std::puts("Native configuration, storage and controller tests passed.");
}
