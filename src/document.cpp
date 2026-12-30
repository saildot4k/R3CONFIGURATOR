#include "platform.hpp"

namespace r3 {
namespace {
bool tooLarge(const string &data) {
  if (data.size() > 128 * 1024) return true;
  int count = 0;
  char previous = 0;
  for (char ch : data) {
    if (ch == '\r' || (ch == '\n' && previous != '\r')) ++count;
    previous = ch;
  }
  return count > 4096;
}

string writeVerified(const Document &doc, const string &data) {
  const auto &path = doc.path;
  string current;
  Read state = readFile(path, current);
  if (doc.exists ? state != Read::Ok || current != doc.original : state != Read::Missing)
    return "editor.save_changed";
  if (doc.exists && data == doc.original) return {};

  Write result = writeFile(path, data, !doc.exists);
  if (result == Write::Unopened) return "editor.save_write";
  state = readFile(path, current);
  if (result == Write::Complete && state == Read::Ok && current == data) return {};

  // Only undo a partial write if the file still contains our write prefix.
  // A different file may have appeared if the device was swapped.
  if (!doc.exists && state == Read::Missing) return "editor.save_unconfirmed";
  if (state != Read::Ok || !starts(data, current)) return "editor.save_verify";
  if (doc.exists) {
    if (writeFile(path, doc.original, false) != Write::Complete ||
        readFile(path, current) != Read::Ok || current != doc.original)
      return "editor.save_restore";
  } else if (!removeFile(path)) return "editor.save_incomplete";
  return "editor.save_unconfirmed";
}
} // namespace

Read Document::openText(const string &file) {
  string data;
  auto result = readFile(file, data);
  if (result != Read::Ok && result != Read::Missing) return result;
  // Keep the exact bytes for change detection and recovery. Only a trailing
  // run of NULs is padding. Never silently drop text after an embedded NUL.
  const auto nul = data.find('\0');
  if (nul != string::npos && data.find_first_not_of('\0', nul) != string::npos)
    return Read::Error;
  if (tooLarge(data)) return Read::Error;
  path = file;
  exists = result == Read::Ok;
  original = std::move(data);
  return Read::Ok;
}

Read Document::open(App app, const string &file) {
  auto result = openText(file);
  if (result != Read::Ok) return result;
  config = exists ? Config::parse(original, app) : Config::defaults(app);
  return Read::Ok;
}

bool Document::changed() const {
  return !exists || !config.matchesText(original);
}

string Document::saveText(string data) {
  if (tooLarge(data)) return "editor.save_large";
  auto error = writeVerified(*this, data);
  if (!error.empty()) return error;
  exists = true;
  original = std::move(data);
  return {};
}

string Document::save() {
  if (!changed()) return {};
  auto error = saveText(config.organized());
  if (!error.empty()) return error;
  config = Config::parse(original, config.target);
  return {};
}
} // namespace r3
