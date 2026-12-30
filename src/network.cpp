#include "ui.hpp"
#include <cstdlib>

namespace r3 {
namespace {
using std::to_string;
struct NetworkField {
  string key;
  int limit;
  bool required = false;
};

// Limits exclude NHDDL's terminating NUL. IPCONFIG.DAT has positional fields.
vector<NetworkField> fieldsFor(const string &name) {
  if (name == "smb.cnf") return {{"srv", 15, true}, {"user", 31}, {"pass", 31}, {"share", 63, true}};
  if (name == "nfs.cnf") return {{"srv", 15, true}, {"export", 127, true}, {"uid", 10}, {"gid", 10}};
  const bool dat = name == "IPCONFIG.DAT";
  return {{"ip", 15, dat}, {"mask", 15, dat}, {"gw", 15, dat}};
}

bool ipv4(const string &value, bool mask) {
  size_t start = 0;
  unsigned bits = 0;
  for (int i = 0; i < 4; ++i) {
    auto end = value.find('.', start);
    if ((end == string::npos) != (i == 3)) return false;
    string part = value.substr(start, end - start);
    if (part.empty() || part.size() > 3 || part.find_first_not_of("0123456789") != string::npos) return false;
    int n = std::atoi(part.c_str());
    if (n > 255) return false;
    bits = (bits << 8) | unsigned(n);
    start = end + 1;
  }
  return !mask || (~bits & (~bits + 1)) == 0;
}

bool valid(const NetworkField &field, const string &value) {
  if (value.empty()) return !field.required;
  if (value.size() > size_t(field.limit) || value.find_first_of("#\r\n") != string::npos) return false;
  const string &key = field.key;
  if (key == "ip" && !field.required && value == "dhcp") return true;
  if (key == "ip" || key == "mask" || key == "gw" || key == "srv") return ipv4(value, key == "mask");
  if (key == "uid" || key == "gid")
    return value.find_first_not_of("0123456789") == string::npos && std::strtoul(value.c_str(), nullptr, 10) <= 2147483647u;
  return true;
}

// Only replace the three address tokens. Some tools append other data.
string readDat(const string &data, Strings &values) {
  size_t pos = 0;
  for (auto &value : values) {
    auto first = data.find_first_not_of(" \t\r\n", pos);
    if (first == string::npos || data[first] == '\0') break;
    auto end = data.find_first_of(" \t\r\n", first, 5); // Also stop at NUL padding.
    value = data.substr(first, end - first);
    pos = end == string::npos ? data.size() : end;
  }
  return data.empty() ? "\n" : data.substr(pos);
}

// NHDDL ignores commented and empty assignments, and the last nonempty value wins.
string readOption(const Config &cfg, const string &key) {
  for (auto it = cfg.lines.rbegin(); it != cfg.lines.rend(); ++it) {
    if (it->hashes || it->key != key) continue;
    string value = trim(it->value.substr(0, it->value.find('#')));
    if (!value.empty()) return value;
  }
  return {};
}

// Read the same values for the picker and editor, including DAT padding and CNF comments.
struct NetworkFile {
  string name;
  bool dat;
  Document document;
  Read state;
  vector<NetworkField> fields;
  Strings values;
  string suffix;

  explicit NetworkFile(const string &path)
      : name(path.substr(path.rfind('/') + 1)), dat(name == "IPCONFIG.DAT"),
        state(document.openText(path)), fields(fieldsFor(name)), values(fields.size()) {
    if (state != Read::Ok) return;
    if (dat) suffix = readDat(document.original, values);
    else {
      document.config = Config::parse(document.original);
      for (size_t i = 0; i < fields.size(); ++i) values[i] = readOption(document.config, fields[i].key);
    }
  }
};

void writeOption(Config &cfg, const string &key, const string &value) {
  bool found = false;
  for (auto it = cfg.lines.rbegin(); it != cfg.lines.rend(); ++it) {
    if (it->hashes || it->key != key) continue;
    found = true;
    auto &raw = it->raw;
    auto start = raw.find('=') + 1;
    auto comment = raw.find('#', start);
    auto end = comment == string::npos ? raw.size() : comment;
    while (start < end && (raw[start] == ' ' || raw[start] == '\t')) ++start;
    while (end > start && (raw[end - 1] == ' ' || raw[end - 1] == '\t')) --end;
    raw.replace(start, end - start, value);
    // Clearing a key must not reactivate an earlier duplicate.
    if (!value.empty()) return;
  }
  if (!found) cfg.lines.push_back({key, value, 0, key + "=" + value});
}

Strings launchFolders(const Strings &paths) {
  Strings folders;
  std::optional<CardSlots> cards;
  auto add = [&](const string &path) {
    auto dir = workingDirectory(path);
    if (dir.empty() || dir.find(':') == string::npos || dir.find('?') != string::npos) return;
    if (std::find(folders.begin(), folders.end(), dir) == folders.end()) folders.push_back(dir);
  };
  for (const auto &path : paths) {
    if (starts(path, "mc?:") || starts(path, "mmce?:")) {
      if (!cards) cards.emplace();
      for (int i = 0; i < 2; ++i)
        if (cards->present[i]) add(string(path).replace(path.find('?'), 1, to_string(i)));
    } else if (starts(path, "usb:") || starts(path, "mass:")) {
      for (int i = 0; i < 2; ++i) add("usb" + to_string(i) + path.substr(path.find(':')));
    } else add(path);
  }
  return folders;
}
} // namespace

void UI::networkSettings(const ArgumentProfile &profile, const string &arg) {
  const auto folders = launchFolders(profile.nhddlPaths);
  int folder = 0;
  while (true) {
    if (folders.size() > 1) {
      Rows choices;
      for (const auto &dir : folders) {
        choices.emplace_back(dir);
        choices.back().ticker = Ticker::Title;
      }
      folder = pick(Page::ConfigDevice, t("main.which_device"), std::move(choices), "NHDDL", folder);
      if (folder < 0) return;
    }
    string dir = folders.empty() ? "" : folders[folder];
    int selected = 0;
    while (true) {
      Strings files;
      if (!dir.empty()) {
        if (arg == "-device=smb") files.push_back(dir + "smb.cnf");
        if (arg == "-device=nfs") files.push_back(dir + "nfs.cnf");
        files.push_back(dir + "ipconfig.cnf");
      }
      const CardSlots cards;
      for (int i = 0; i < 2; ++i)
        if (cards.present[i]) files.push_back("mc" + to_string(i) + ":/SYS-CONF/IPCONFIG.DAT");
      if (files.empty()) return notice(t("main.which_file"), t("main.no_location"));
      Rows rows;
      for (const auto &path : files) {
        const NetworkFile file(path);
        const bool available = file.state == Read::Ok;
        string status = t(!available ? "net.unavailable" : file.document.exists ? "net.exists" : "net.missing");
        rows.emplace_back(file.dat ? path : file.name, "(" + status + ")");
        auto &row = rows.back();
        row.dimValue = !file.document.exists;
        row.ticker = Ticker::Title;
        if (!available) {
          row.help = path;
          continue;
        }
        Preview preview;
        for (size_t i = 0; i < file.fields.size(); ++i) {
          const auto &key = file.fields[i].key;
          if (key == "pass") continue;
          if (!preview.text.empty()) preview.text += ", ";
          preview.text += (key == "ip" ? "IP" : t("net." + key)) + colon() + " ";
          const auto &value = file.values[i];
          preview.append(value.empty() ? t("common.not_set") : value, value.empty());
        }
        row.setPreview(std::move(preview));
      }
      selected = pick(Page::NetworkFiles, t("main.which_file"), std::move(rows), dir, selected);
      if (selected < 0) break;
      networkFields(files[selected]);
    }
    if (folders.size() <= 1) return;
  }
}

void UI::networkFields(const string &path) {
  NetworkFile file(path);
  if (file.state != Read::Ok) return loadFailed(file.state, path);
  const auto &fields = file.fields;
  auto &values = file.values;
  const auto original = values;
  int selected = 0;
  while (true) {
    bool changed = values != original;
    View view{file.name, path, {}, {label("edit"), {}, changed ? label("save_config") : "", {}, label("back")}};
    for (size_t i = 0; i < fields.size(); ++i) {
      const auto &key = fields[i].key;
      string value = values[i];
      if (key == "pass" && !value.empty()) value = "********";
      string help = file.dat ? "dat" : key;
      view.rows.emplace_back(t("net." + key), value.empty() ? t("common.not_set") : value, t("net.help." + help));
      view.rows.back().ticker = Ticker::Value;
      view.rows.back().dimValue = value.empty();
    }
    Key k = menu(Page::NetworkFields, view, selected);
    if (k == OK) {
      const auto &field = fields[selected];
      auto value = input(view.rows[selected].title, values[selected], field.limit,
                         field.key == "pass" ? InputMode::Password : InputMode::Normal);
      if (!value) continue;
      if (!file.dat && field.key == "ip" && lower(*value) == "dhcp") *value = "dhcp";
      if ((file.dat || !value->empty()) && !valid(field, *value)) {
        notice(t("path_picker.invalid_selection_title"), view.rows[selected].help);
        continue;
      }
      values[selected] = *value;
      continue;
    }
    if (k == Back) {
      if (!changed) return;
      Key action = dialog(t("editor.leave_save_prompt"), path,
                          {label("save_config"), {}, {}, t("hint.discard"), label("cancel")}, Page::SaveDialog);
      if (action == Triangle) return;
      if (action != OK) continue;
    } else if (k != Start || !changed) continue;

    size_t i = 0;
    while (i < fields.size() && valid(fields[i], values[i])) ++i;
    if (i < fields.size()) {
      selected = i;
      notice(t("path_picker.invalid_selection_title"), view.rows[i].title);
      continue;
    }
    string data;
    if (file.dat) data = values[0] + " " + values[1] + " " + values[2] + file.suffix;
    else {
      Config output = file.document.config;
      for (i = 0; i < fields.size(); ++i) {
        const string &key = fields[i].key;
        if (values[i] != original[i] || (!file.document.exists && (key == "user" || key == "pass")))
          writeOption(output, key, values[i]);
      }
      data = output.serialize();
    }
    string error = file.document.saveText(std::move(data));
    if (error.empty()) return notice(t("editor.saved"), path);
    alert(t("editor.save_failed"), formatText(error, path), Page::SaveDialog);
  }
}
} // namespace r3
