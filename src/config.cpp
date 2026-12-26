#include "config.hpp"
#include <algorithm>
#include <cctype>
#include <cstdlib>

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

bool truth(const string &s) {
  auto v = lower(s);
  return v == "1" || v == "true" || v == "yes" || v == "on";
}

int videoDelayMs(const string &value) {
  if (value.empty() || value.find_first_not_of("0123456789") != string::npos) return defaultVideoDelayMs;
  return std::min<unsigned long>(std::strtoul(value.c_str(), nullptr, 10), maxVideoDelayMs);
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

Config Config::parse(const string &data) {
  Config cfg;
  cfg.trailing = data.empty() || data.back() == '\n';
  if (data.find("\r\n") != string::npos) cfg.newline = "\r\n";
  for (size_t pos = 0; pos < data.size();) {
    size_t end = data.find('\n', pos);
    string raw = data.substr(pos, end - pos);
    if (!raw.empty() && raw.back() == '\r') raw.pop_back();
    Line line;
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
    pos = end + 1;
  }
  return cfg;
}

Config Config::defaults(App app) {
  Config cfg;
  if (app == App::GSM) cfg.set("default", "");
  for (const auto &fields : schema(app))
    for (const auto &f : fields)
      if (!f.initial.empty()) cfg.lines.push_back({f.key, f.initial});
  return cfg;
}

string Config::serialize() const {
  string result;
  for (const auto &line : lines) {
    if (!line.raw.empty() || line.key.empty()) result += line.raw;
    else {
      if (line.hashes) result += string(line.hashes, '#') + " ";
      result += line.key + " = " + line.value;
    }
    if (trailing || &line != &lines.back()) result += newline;
  }
  return result;
}

string Config::get(const string &key, const string &fallback) const {
  for (const auto &l : lines) if (l.key == key && !l.hashes) return l.value;
  return fallback;
}

void Config::set(const string &key, const string &value, int hashes) {
  Line *target = nullptr;
  for (auto &l : lines) {
    if (l.key != key) continue;
    target = &l;
    if (!l.hashes) break;
  }
  if (!target) lines.push_back({key, value, hashes});
  else if (target->value != value || target->hashes != hashes) *target = {key, value, hashes};
}

void Config::erase(const string &key) {
  lines.erase(std::remove_if(lines.begin(), lines.end(), [&](const Line &l) { return l.key == key; }), lines.end());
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
    if (starts(key, "LOAD_IRX_E")) {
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
  string key = lower(trim(value.substr(0, value.find('='))));
  if (mbr && key == "-noflags") return 3;
  if (key == "-gsm") return 2;
  if (key == "-appid" || key == "-titleid" || key == "-dev9" || key == "-psxmode" || key == "-patinfo") return 1;
  return 0;
}
} // namespace

vector<Entry> Config::entries(App app, const Section &section) const {
  vector<Entry> out;
  if (section.type != Group::Menu) out.emplace_back().index = 1;
  for (const auto &l : lines) {
    Match m = match(l.key, app, section);
    if (!m.part) continue;
    auto e = std::lower_bound(out.begin(), out.end(), m.entry, [](const Entry &e, int i) { return e.index < i; });
    if (e == out.end() || e->index != m.entry) {
      e = out.emplace(e);
      e->index = m.entry;
    }
    if (m.part == Name) {
      e->name = l.value;
      e->off = l.hashes > 0;
    } else if (m.part == File || m.slot) {
      if (!m.slot) m.slot = e->slots.size() + 1;
      auto it = std::lower_bound(e->slots.begin(), e->slots.end(), m.slot,
                                 [](const Slot &s, int i) { return s.index < i; });
      if (it == e->slots.end() || it->index != m.slot) it = e->slots.insert(it, Slot{m.slot, {}});
      if (m.part == File) it->path = {l.value, l.hashes > 0};
      else it->args.push_back({l.value, l.hashes > 0});
    } else e->args.push_back({l.value, l.hashes > 0});
  }
  // When the whole parent is disabled, ## alone marks a disabled child.
  for (auto &e : out) {
    if (section.type == Group::Menu && std::any_of(e.slots.begin(), e.slots.end(),
        [](const Slot &s) { return !s.path.off && !s.path.text.empty(); })) e.off = false;
    if (section.type == Group::Launch && !e.slots.empty())
      e.off = std::all_of(e.slots.begin(), e.slots.end(), [](const Slot &s) { return s.path.off; });
    if (!e.off) continue;
    size_t path = 0, arg = 0;
    vector<size_t> perSlot(e.slots.size());
    for (const auto &l : lines) {
      Match m = match(l.key, app, section);
      if (m.entry != e.index || (m.part != File && m.part != Arg)) continue;
      if (m.part == Arg && !m.slot) e.args[arg++].off = l.hashes > 1;
      else {
        if (!m.slot) m.slot = ++path;
        for (size_t i = 0; i < e.slots.size(); ++i) {
          auto &s = e.slots[i];
          if (s.index != m.slot) continue;
          if (m.part == File) s.path.off = l.hashes > 1;
          else s.args[perSlot[i]++].off = l.hashes > 1;
        }
      }
    }
  }
  return out;
}

void Config::replace(App app, const Section &section, const vector<Entry> &entries) {
  Lines block;
  const bool mbr = app == App::MBR;
  for (auto &e : entries) {
    auto emit = [&](const string &key, const Value &value) {
      block.push_back({key, value.text, int(e.off) + int(value.off)});
    };
    auto arguments = [&](const string &key, Values args) {
      std::stable_sort(args.begin(), args.end(), [=](const Value &a, const Value &b) {
        return rank(a.text, mbr) < rank(b.text, mbr);
      });
      int i = 0;
      for (auto &a : args) emit(mbr ? key + to_string(++i) : key, a);
    };
    string item = "_OSDSYS_ITEM_" + to_string(e.index);
    string boot = "boot_" + section.button;
    if (section.type == Group::Menu) emit("name" + item, {e.name});
    else if (bbl(app) && !e.name.empty()) emit("NAME_" + section.button, {e.name});
    bool psbbn = false;
    for (auto &s : e.slots) {
      string n = to_string(s.index);
      if (section.type == Group::IRX) emit("LOAD_IRX_E" + n, s.path);
      else if (section.type == Group::Menu) emit("path" + n + item, s.path);
      else if (mbr) {
        emit(boot, s.path);
        if (!s.path.off && lower(s.path.text) == "$psbbn") psbbn = true;
      } else {
        string suffix = section.button + "_E" + n;
        emit("LK_" + suffix, s.path);
        arguments("ARG_" + suffix, s.args);
      }
    }
    if (mbr) {
      Values args = e.args;
      if (psbbn) {
        args.erase(std::remove_if(args.begin(), args.end(), [](const Value &a) {
          return starts(lower(a.text), "-dev9=");
        }), args.end());
        args.push_back({"-dev9=NICHDD"});
      }
      arguments(boot + "_arg", args);
    } else if (section.type == Group::Menu) arguments("arg" + item, e.args);
  }
  size_t at = lines.size();
  lines.erase(std::remove_if(lines.begin(), lines.end(), [&](const Line &line) {
    if (!match(line.key, app, section).part) return false;
    if (at == lines.size()) at = &line - lines.data();
    return true;
  }), lines.end());
  lines.insert(lines.begin() + at, block.begin(), block.end());
}
} // namespace r3
