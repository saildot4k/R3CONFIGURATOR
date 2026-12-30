#include "config.hpp"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <iterator>
#include <string_view>
#include <tuple>

namespace r3 {
using std::to_string;

string trim(const string &s) {
  const auto a = s.find_first_not_of(" \t\r\n");
  return a == string::npos ? "" : s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}

string lower(string s) {
  for (char &c : s) c = std::tolower(static_cast<unsigned char>(c));
  return s;
}

bool starts(const string &s, const string &prefix) { return s.compare(0, prefix.size(), prefix) == 0; }

bool endsIgnoreCase(const string &s, const string &lowercaseSuffix) {
  return s.size() >= lowercaseSuffix.size() && lower(s.substr(s.size() - lowercaseSuffix.size())) == lowercaseSuffix;
}

bool truth(const string &s) {
  auto v = lower(s);
  return v == "1" || v == "true" || v == "yes" || v == "on";
}

string titleId(const string &input) {
  string letters, digits;
  for (unsigned char c : input) {
    if (std::isalpha(c)) letters += std::toupper(c);
    else if (std::isdigit(c)) digits += c;
    else if (c != '_' && c != '.' && c != '-' && c != ' ') return {};
  }
  if (letters.size() != 4 || digits.size() != 5) return {};
  return letters + "_" + digits.substr(0, 3) + "." + digits.substr(3);
}

void Line::update(const string &newValue, int newHashes) {
  if (value == newValue && hashes == newHashes) return;
  if (!raw.empty() && hashes == newHashes) {
    auto start = raw.find('=') + 1;
    while (start < raw.size() && (raw[start] == ' ' || raw[start] == '\t')) ++start;
    raw.replace(start, value.size(), newValue);
  } else raw.clear();
  value = newValue;
  hashes = newHashes;
}

Config Config::parse(const string &data, App app) {
  Config cfg;
  cfg.target = app;
  cfg.bom = starts(data, "\xef\xbb\xbf");
  size_t size = data.size();
  while (size && data[size - 1] == '\0') --size;
  for (size_t pos = cfg.bom ? 3 : 0; pos < size;) {
    size_t end = data.find_first_of("\r\n", pos);
    string raw = data.substr(pos, std::min(end, size) - pos);
    Line line;
    if (end != string::npos) {
      pos = end + (data.compare(end, 2, "\r\n") == 0 ? 2 : 1);
      line.ending = data.substr(end, pos - end);
      if (cfg.lines.empty()) cfg.newline = line.ending;
    }
    line.raw = raw;
    string s = trim(raw);
    while (line.hashes < 2 && starts(s, "#")) {
      ++line.hashes;
      s = trim(s.substr(1));
    }
    auto eq = s.find('=');
    if (eq != string::npos) {
      line.key = trim(s.substr(0, eq));
      line.value = trim(s.substr(eq + 1));
    }
    cfg.lines.push_back(std::move(line));
    if (end == string::npos) break;
  }
  if (!cfg.lines.empty()) cfg.finalEnding = cfg.lines.back().ending;
  return cfg;
}

Config Config::defaults(App app) {
  Config cfg;
  cfg.target = app;
  if (app == App::GSM) cfg.set("default", "");
  for (const auto &fields : schema(app))
    for (const auto &f : fields)
      if (!f.initial.empty()) cfg.lines.push_back({f.key, f.initial});
  return cfg;
}

// Save and change detection must see exactly the same bytes, including
// mixed line endings. A comparison can stop at the first changed part.
template<class Emit>
static bool emitText(const Config &cfg, Emit emit) {
  if (cfg.bom && !emit("\xef\xbb\xbf")) return false;
  for (const auto &line : cfg.lines) {
    if (!line.raw.empty() || line.key.empty()) {
      if (!emit(line.raw)) return false;
    } else {
      if (line.hashes && !emit(string(line.hashes, '#') + " ")) return false;
      if (!emit(line.key) || !emit(" = ") || !emit(line.value)) return false;
    }
    const auto &ending = &line == &cfg.lines.back() ? cfg.finalEnding :
                         line.ending.empty() ? cfg.newline : line.ending;
    if (!emit(ending)) return false;
  }
  return true;
}

string Config::serialize() const {
  string result;
  emitText(*this, [&](std::string_view part) {
    result += part;
    return true;
  });
  return result;
}

bool Config::matchesText(const string &original) const {
  std::string_view remaining(original);
  return emitText(*this, [&](std::string_view part) {
    if (remaining.substr(0, part.size()) != part) return false;
    remaining.remove_prefix(part.size());
    return true;
  }) && remaining.find_first_not_of('\0') == std::string_view::npos;
}

static bool sameKey(App app, const string &a, const string &b) {
  return a == b || (bbl(app) && a.size() == b.size() && lower(a) == lower(b));
}

string Config::get(const string &key, const string &fallback) const {
  // Loaders apply scalar assignments in order. Repeated arguments are
  // handled separately by entries(), and never go through this lookup.
  for (auto i = lines.rbegin(); i != lines.rend(); ++i)
    if (!i->hashes && sameKey(target, i->key, key)) return i->value;
  return fallback;
}

void Config::set(const string &key, const string &value, int hashes) {
  for (auto i = lines.rbegin(); i != lines.rend(); ++i) {
    if (!i->hashes && sameKey(target, i->key, key)) {
      i->update(value, hashes);
      return;
    }
  }
  lines.push_back({key, value, hashes});
}

void Config::erase(const string &key) {
  // Reset the effective setting without consuming commented alternatives.
  lines.erase(std::remove_if(lines.begin(), lines.end(), [&](const Line &l) {
    return !l.hashes && sameKey(target, l.key, key);
  }), lines.end());
}

namespace {
enum Part { Unknown, Name, File, Arg };
struct Match {
  Part part = Unknown;
  int entry = 1, slot = 0;
};

int indexOf(const string &s) {
  if (s.empty() || s.size() > 6 || s.find_first_not_of("0123456789") != string::npos) return 0;
  return std::atoi(s.c_str());
}

// The same matcher drives reading and replacement so unrelated fields survive.
Match match(const string &key, App app, const Section &section) {
  if (section.type == Group::Menu) {
    auto at = key.find("_OSDSYS_ITEM_");
    if (at == string::npos) return {};
    int n = indexOf(key.substr(at + 13));
    if (!n) return {};
    auto prefix = key.substr(0, at);
    if (prefix == "name") return {Name, n};
    if (prefix == "arg" && !freeBoot(app)) return {Arg, n};
    if (starts(prefix, "path")) {
      int slot = indexOf(prefix.substr(4));
      if (slot) return {File, n, slot};
    }
  } else if (section.type == Group::IRX) {
    if (starts(lower(key), "load_irx_e")) {
      int slot = indexOf(key.substr(10));
      if (slot && slot <= 10) return {File, 1, slot};
    }
  } else if (app == App::MBR) {
    string base = "boot_" + section.button;
    if (key == base) return {File};
    string prefix = base + "_arg";
    if (key == "arg_" + base || key == prefix ||
        (starts(key, prefix) && indexOf(key.substr(prefix.size())))) return {Arg};
  } else {
    string k = lower(key), button = lower(section.button);
    if (bbl(app) && k == "name_" + button) return {Name};
    for (string prefix : {"lk_", "arg_"}) {
      auto base = prefix + button + "_e";
      if (!starts(k, base)) continue;
      int slot = indexOf(k.substr(base.size()));
      if (!slot || slot > (freeBoot(app) ? 3 : 10)) return {};
      if (prefix == "lk_") return {File, 1, slot};
      if (bbl(app)) return {Arg, 1, slot};
    }
  }
  return {};
}

int rank(const string &value, bool mbr) {
  auto eq = value.find('=');
  string key = lower(trim(value.substr(0, eq)));
  if (mbr && key == "-noflags" && eq == string::npos) return 3;
  if (key == "-gsm") return 2;
  if (eq == string::npos && (key == "-appid" || key == "-psxmode" || key == "-patinfo")) return 1;
  if (eq != string::npos && (key == "-titleid" || key == "-dev9")) return 1;
  return 0;
}

enum Heading {
  Global, Visibility, Transitions, Colors, CustomMenu, Disc, Modules, Auto, Launch, Items, Titles, Other
};
constexpr const char *headings[] = {
  "# [Global]", "# [App visibility]", "# [Scene transitions]", "# [Colors]",
  "# [Custom menu]", "# [Disc and application launch modifiers]", "# [IRX modules]",
  "# [Auto boot]", "# [Launch keys]", "# [Menu entries]", "# [Game titles]", "# [Other]"
};

struct Order {
  Heading group;
  int item = 0, slot = 0;
  Part part = Unknown;
  bool operator<(const Order &o) const {
    // Menu arguments follow all paths. BBL arguments follow their own slot.
    if (group == Items && o.group == Items)
      return std::tie(item, part, slot) < std::tie(o.item, o.part, o.slot);
    return std::tie(group, item, slot, part) < std::tie(o.group, o.item, o.slot, o.part);
  }
};

struct Layout {
  App app;
  vector<Fields> fields;
  Strings buttons;
  explicit Layout(App target) : app(target), fields(schema(app)) {
    if (freeBoot(app) || bbl(app) || app == App::MBR) {
      buttons = hotkeys(app);
      if (app != App::MBR) buttons.insert(buttons.begin(), bbl(app) ? "AUTO" : "Auto");
    }
  }

  Order order(const string &key) const {
    if (app == App::GSM) {
      if (key == "default") return {Global};
      return {titleId(key) == key ? Titles : Other};
    }
    for (size_t i = 0; i < fields.size(); ++i) {
      int position = 0;
      for (auto &field : fields[i]) {
        ++position;
        if (!sameKey(app, key, field.key)) continue;
        Heading group = Global;
        if (app == App::Settings) {
          if (starts(key, "show_")) group = Visibility;
          else if (starts(key, "scene_transition")) group = Transitions;
          else if (field.kind == Color) group = Colors;
        } else if (bbl(app)) group = i ? Auto : Global;
        else if (app == App::MBR) group = i ? Disc : Global;
        else if (i == 1) group = CustomMenu;
        else if (i == 2) group = Disc;
        else if (i == 3) group = Auto;
        return {group, 0, position, field.kind == Path ? File : Unknown};
      }
    }
    if (bbl(app)) {
      auto irx = match(key, app, {Group::IRX});
      if (irx.part) return {Modules, irx.slot, 0, irx.part};
    } else if (app != App::Settings && app != App::MBR) {
      auto m = match(key, app, {Group::Menu});
      if (m.part) return {Items, m.entry, m.slot, m.part};
    }
    for (size_t i = 0; i < buttons.size(); ++i) {
      auto m = match(key, app, {Group::Launch, buttons[i]});
      if (m.part) return {i ? Launch : Auto, int(i + 1), m.slot, m.part};
    }
    return {Other};
  }
};
} // namespace

bool Entry::missingPath(App app) const {
  if (app == App::OSD || app == App::HOSD) {
    if (starts(name, "$!")) return false;
  } else if (!bbl(app)) return false;
  return std::none_of(slots.begin(), slots.end(), [](const Slot &s) {
    return !s.path.off && !trim(s.path.text).empty();
  });
}

void Entry::enableOnly(int slot) {
  off = false;
  for (auto &s : slots) s.path.off = s.index != slot;
}

void Entry::togglePath(Slot &slot) {
  if (off) enableOnly(slot.index);
  else slot.path.off = !slot.path.off;
}

void Entry::toggle(App app) {
  if (!disabled(app)) {
    off = true;
    return;
  }
  off = false;
  // A whole-entry toggle restores its former paths. If the last path
  // was disabled individually, Enable must also restore a usable path.
  if (missingPath(app))
    for (auto &s : slots) if (!s.path.text.empty()) s.path.off = false;
}

string Config::organized() const {
  // Stable sorting keeps fallback paths and arguments of equal priority in order.
  const Layout layout(target);
  // An unrelated settings edit can be the first save of a hand-written
  // file. Apply the same rule here without dirtying the file on open.
  vector<unsigned char> suppress(lines.size());
  auto checkNames = [&](const Section &section) {
    for (const auto &entry : entries(target, section)) {
      if (entry.off || !entry.missingPath(target) || entry.nameSource.line == string::npos ||
          lines[entry.nameSource.line].hashes) continue;
      auto mark = [&](const Source &source) {
        if (source.line == string::npos) return;
        suppress[source.line] = lines[source.line].hashes ? 2 : 1;
        // An example with a single # would otherwise outrank a disabled
        // path (##) when this file is reopened.
        for (size_t i : source.alternatives) suppress[i] = 2;
      };
      mark(entry.nameSource);
      for (const auto &arg : entry.args) mark(arg.source);
      for (const auto &slot : entry.slots) {
        mark(slot.path.source);
        for (const auto &arg : slot.args) mark(arg.source);
      }
    }
  };
  if (target == App::OSD || target == App::HOSD) checkNames({Group::Menu});
  if (bbl(target)) for (const auto &button : layout.buttons) checkNames({Group::Launch, button});
  struct Record { Order order; size_t first, last; int priority; };
  vector<Record> records;
  // PSBBN needs one active DEV9 flag for the entire MBR boot key.
  struct Boot { bool psbbn = false; size_t dev9Line = string::npos; int number = 0; };
  vector<Boot> boot(target == App::MBR ? layout.buttons.size() + 1 : 0);
  auto dev9 = [](const Line &line) {
    auto eq = line.value.find('=');
    return eq != string::npos && lower(trim(line.value.substr(0, eq))) == "-dev9";
  };
  Config output;
  output.bom = bom;
  output.newline = newline;
  output.finalEnding = finalEnding;
  output.lines.reserve(lines.size() + 2 * std::size(headings));
  auto append = [&](size_t index) {
    const auto &line = lines[index];
    output.lines.push_back(line);
    if (suppress[index]) output.lines.back().update(line.value, suppress[index]);
  };
  size_t first = 0;
  bool preamble = true;
  for (size_t i = 0; i < lines.size(); ++i) {
    const auto &line = lines[i];
    // Retire the old startup delay only on a settings save. Preserve user comments.
    if (target == App::Settings && !line.hashes && line.key == "video_mode_delay") {
      size_t end = i;
      if (end > first && lines[end - 1].raw ==
          "# Startup delay in milliseconds for non-native video modes (0-10000, 0 disables)") {
        --end;
        if (end > first && lines[end - 1].raw.empty()) --end;
      }
      while (first < end) append(first++);
      first = i + 1;
      continue;
    }
    if (line.key.empty()) {
      if (std::find(std::begin(headings), std::end(headings), line.raw) == std::end(headings)) continue;
      // Replace our heading and its single separator, keeping other comments.
      size_t end = i;
      if (!preamble && end > first && lines[end - 1].raw.empty()) --end;
      while (first < end) append(first++);
      first = i + 1;
      preamble = false;
      continue;
    }
    if (preamble) {
      while (first < i) append(first++);
      preamble = false;
    }
    const auto order = layout.order(line.key);
    const int priority = order.part == Arg ? rank(line.value, target == App::MBR) : 0;
    records.push_back({order, first, i, priority});
    if (target == App::MBR && order.item && !line.hashes) {
      auto &state = boot[order.item];
      if (order.part == File && lower(line.value) == "$psbbn") state.psbbn = true;
      if (order.part == Arg && state.dev9Line == string::npos && dev9(line)) state.dev9Line = i;
    }
    first = i + 1;
  }
  // An inserted flag sorts after other loader flags and before GSM/noflags.
  // Reuse the first active DEV9 line when present, preserving its notes.
  for (size_t i = 1; i < boot.size(); ++i) {
    if (boot[i].psbbn && boot[i].dev9Line == string::npos) {
      boot[i].dev9Line = lines.size();
      records.push_back({{i == 1 ? Auto : Launch, int(i), 0, Arg}, lines.size(), lines.size(), 1});
    }
  }
  std::stable_sort(records.begin(), records.end(), [](const Record &a, const Record &b) {
    return std::tie(a.order, a.priority) < std::tie(b.order, b.priority);
  });
  const Record *previous = nullptr;
  for (const auto &record : records) {
    const auto group = record.order.group;
    if (!previous || previous->order.group != group) {
      if (previous) output.lines.emplace_back();
      output.lines.push_back({{}, {}, 0, headings[group]});
    }
    previous = &record;
    if (record.last == lines.size()) output.lines.push_back({"", "-dev9=NICHDD"});
    else for (size_t i = record.first; i <= record.last; ++i) append(i);
    if (target == App::MBR && record.order.part == Arg) {
      auto &line = output.lines.back();
      auto &state = boot[record.order.item];
      if (state.psbbn && !line.hashes && dev9(line)) {
        // Keep redundant assignments as comments so hand-written values survive.
        if (state.dev9Line == record.last) line.update("-dev9=NICHDD");
        else line.update(line.value, 1);
      }
      string key = "boot_" + layout.buttons[record.order.item - 1] + "_arg" + to_string(++state.number);
      if (line.key != key) {
        line.key = key;
        line.raw.clear();
      }
    }
    // Use the target launcher's path syntax even for hand-edited files.
    // Other arguments are opaque strings passed through to the launched ELF.
    if (supportsXfrom(target)) {
      auto &line = output.lines.back();
      if (record.order.part == File) {
        string path = line.value;
        normalizeXfrom(path);
        line.update(path, line.hashes);
      } else if (record.order.part == Arg && target != App::PSX && starts(line.value, "-dkwdrv=")) {
        string path = line.value.substr(8);
        normalizeXfrom(path);
        line.update("-dkwdrv=" + path, line.hashes);
      }
    }
  }
  while (first < lines.size()) append(first++);
  // Sorting fields must not shuffle the separators in mixed-ending files.
  if (output.lines.size() == lines.size()) {
    for (size_t i = 0; i < lines.size(); ++i) output.lines[i].ending = lines[i].ending;
  } else {
    // A first save can insert headings between previously adjacent assignments.
    size_t source = 0;
    for (auto &line : output.lines) {
      if (line.key.empty()) continue;
      while (source < lines.size() && lines[source].key.empty()) ++source;
      if (source == lines.size()) break;
      line.ending = lines[source++].ending;
    }
  }
  return output.serialize();
}

namespace {
void readAssignment(Entry &entry, const Lines &lines, size_t i, Match m, Group group) {
  const auto &l = lines[i];
  // A commented example never shadows an active value. Retain the other
  // occurrences so moving or renumbering a slot also moves its alternatives.
  auto select = [&](Source &source) {
    if (source.line != string::npos) {
      const auto &previous = lines[source.line];
      const bool blankFallback = group == Group::Menu && m.part == File &&
                                 !previous.hashes && !previous.value.empty() && l.value.empty();
      if (blankFallback || (l.hashes && l.hashes >= previous.hashes)) {
        source.alternatives.push_back(i);
        return false;
      }
      source.alternatives.push_back(source.line);
    }
    source.line = i;
    return true;
  };
  if (m.part == Name) {
    if (select(entry.nameSource)) {
      entry.name = l.value;
      entry.off = l.hashes > 0;
    }
  } else if (m.part == File || m.slot) {
    if (!m.slot) m.slot = entry.slots.size() + 1;
    auto it = std::lower_bound(entry.slots.begin(), entry.slots.end(), m.slot,
                               [](const Slot &s, int n) { return s.index < n; });
    if (it == entry.slots.end() || it->index != m.slot) it = entry.slots.insert(it, Slot{m.slot, {}});
    if (m.part == File) {
      if (select(it->path.source)) {
        it->path.text = l.value;
        it->path.off = l.hashes > 0;
      }
    } else it->args.push_back({l.value, l.hashes > 0, {i}});
  } else entry.args.push_back({l.value, l.hashes > 0, {i}});
}

void resolveFlags(Entry &e, const Lines &lines, App app, Group group) {
  if (group == Group::Launch && !e.slots.empty()) {
    // An active BBL name with only commented slots is an old or hand-edited
    // file. Those comments belong to the slots, not to a whole-key toggle.
    const bool parent = !bbl(app) || e.nameSource.line == string::npos || e.off;
    e.off = parent && std::all_of(e.slots.begin(), e.slots.end(), [app](const Slot &s) {
      return s.path.off || (bbl(app) && s.path.text.empty());
    });
  }
  // A menu name controls its visibility even if its paths are still live.
  // With a disabled parent, a second # marks an independently disabled child.
  if (bbl(app) && e.nameSource.line != string::npos)
    e.nameOff = lines[e.nameSource.line].hashes > int(e.off);
  if (!e.off) return;
  auto child = [&](Value &v) {
    if (v.source.line != string::npos) v.off = lines[v.source.line].hashes > 1;
  };
  for (auto &arg : e.args) child(arg);
  for (auto &s : e.slots) {
    child(s.path);
    for (auto &arg : s.args) child(arg);
  }
  // A name suppressed solely for lack of a path becomes live as soon
  // as a path is added. Keep individually disabled children disabled.
  if (e.missingPath(app)) e.off = false;
}
} // namespace

vector<Entry> Config::entries(App app, const Section &section) const {
  vector<Entry> out;
  if (section.type != Group::Menu) out.emplace_back().index = 1;
  for (size_t i = 0; i < lines.size(); ++i) {
    const auto &l = lines[i];
    Match m = match(l.key, app, section);
    if (!m.part) continue;
    auto e = std::lower_bound(out.begin(), out.end(), m.entry, [](const Entry &e, int n) { return e.index < n; });
    if (e == out.end() || e->index != m.entry) {
      e = out.emplace(e);
      e->index = m.entry;
    }
    readAssignment(*e, lines, i, m, section.type);
  }
  for (auto &entry : out) resolveFlags(entry, lines, app, section.type);
  return out;
}

// Dispatch each line to one candidate button, then use the same matcher
// and flag resolution as the single-section editor.
vector<Entry> Config::launchEntries(App app, const Strings &buttons) const {
  vector<Entry> out(buttons.size());
  Strings names;
  for (const auto &button : buttons) names.push_back(lower(button));
  for (size_t i = 0; i < lines.size(); ++i) {
    const auto &key = lines[i].key;
    // LK_<button>_E#, ARG_<button>_E#, NAME_<button>, boot_<button>[_arg#]
    // and the legacy MBR spelling arg_boot_<button>.
    auto prefix = key.find('_');
    if (prefix == string::npos) continue;
    size_t start = app == App::MBR && starts(key, "arg_boot_") ? 9 : prefix + 1;
    string name = lower(key.substr(start, key.find('_', start) - start));
    auto button = std::find(names.begin(), names.end(), name);
    if (button == names.end()) continue;
    const size_t index = button - names.begin();
    Match m = match(key, app, {Group::Launch, buttons[index]});
    if (m.part) readAssignment(out[index], lines, i, m, Group::Launch);
  }
  for (auto &entry : out) {
    entry.index = 1;
    resolveFlags(entry, lines, app, Group::Launch);
  }
  return out;
}

void Config::replace(App app, const Section &section, const vector<Entry> &updated) {
  const bool menu = section.type == Group::Menu, mbr = app == App::MBR;
  const auto before = entries(app, section);
  vector<bool> remove(lines.size());
  Lines block;
  // Leave untouched items and their comments in place. The save formatter
  // will group the records once, after all nested edits have been committed.
  auto mark = [&](const Entry &old, bool deleted) {
    auto record = [&](const Source &source) {
      if (source.line != string::npos) remove[source.line] = deleted;
      // A deleted launch slot must not reappear from a duplicate assignment.
      // emit() retains the alternatives of any slots we keep.
      if (section.type == Group::Launch)
        for (auto line : source.alternatives) remove[line] = deleted;
    };
    record(old.nameSource);
    for (const auto &arg : old.args) record(arg.source);
    for (const auto &s : old.slots) {
      record(s.path.source);
      for (const auto &arg : s.args) record(arg.source);
    }
  };
  for (const auto &old : before) mark(old, true);

  for (const auto &e : updated) {
    auto old = std::lower_bound(before.begin(), before.end(), e.index,
                                [](const Entry &item, int n) { return item.index < n; });
    if (menu && old != before.end() && *old == e && old->nameSource.line == e.nameSource.line) {
      mark(*old, false);
      continue;
    }
    const bool disabled = section.type != Group::IRX && e.disabled(app);
    auto emit = [&](const string &key, const string &text, bool off, const Source &source, bool repeated = false) {
      const int hashes = int(disabled) + int(off);
      if (source.line == string::npos) {
        block.push_back({key, text, hashes});
        return;
      }
      // Numbered records can be updated in place, keeping their notes. For
      // repeated keys the position itself carries the user's chosen order.
      const bool primaryFirst = hashes && !source.alternatives.empty();
      auto write = [&](size_t index, bool primary) {
        auto &line = lines[index];
        if (!sameKey(app, line.key, key)) {
          line.key = key;
          line.raw.clear();
        }
        if (primary) line.update(text, hashes);
        else if (hashes == 2 || (!line.hashes && hashes)) line.update(line.value, hashes);
        remove[index] = repeated || primaryFirst;
        if (remove[index]) block.push_back(std::move(line));
      };
      // When every occurrence is commented, reopen the one the user disabled.
      write(source.line, true);
      for (size_t i : source.alternatives) write(i, false);
    };
    auto arguments = [&](const string &key, Values args) {
      std::stable_sort(args.begin(), args.end(), [=](const Value &a, const Value &b) {
        return rank(a.text, mbr) < rank(b.text, mbr);
      });
      int i = 0;
      for (auto &a : args) emit(mbr ? key + to_string(++i) : key, a.text, a.off, a.source, true);
    };
    string item = "_OSDSYS_ITEM_" + to_string(e.index);
    string boot = "boot_" + section.button;
    if (menu && (!e.name.empty() || e.nameSource.line != string::npos))
      emit("name" + item, e.name, false, e.nameSource);
    else if (bbl(app) && !e.name.empty()) emit("NAME_" + section.button, e.name, e.nameOff, e.nameSource);
    for (auto &s : e.slots) {
      string n = to_string(s.index);
      string suffix = section.button + "_E" + n;
      string key = section.type == Group::IRX ? "LOAD_IRX_E" + n :
                   menu ? "path" + n + item : mbr ? boot : "LK_" + suffix;
      if (!s.path.text.empty() || s.path.source.line != string::npos)
        emit(key, s.path.text, s.path.off, s.path.source, mbr);
      if (bbl(app)) arguments("ARG_" + suffix, s.args);
    }
    if (mbr) arguments(boot + "_arg", e.args);
    else if (menu) arguments("arg" + item, e.args);
  }
  Lines result;
  result.reserve(lines.size() + block.size());
  bool inserted = false;
  for (size_t i = 0; i < lines.size(); ++i) {
    if (!remove[i]) result.push_back(std::move(lines[i]));
    else if (!inserted) {
      result.insert(result.end(), std::make_move_iterator(block.begin()), std::make_move_iterator(block.end()));
      inserted = true;
    }
  }
  if (!inserted) result.insert(result.end(), std::make_move_iterator(block.begin()), std::make_move_iterator(block.end()));
  lines = std::move(result);
}
} // namespace r3
