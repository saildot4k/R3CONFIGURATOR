#include "platform.hpp"
#include <algorithm>

namespace r3 {
bool Document::open(App app, const string &file) {
  string data;
  auto result = readFile(file, data);
  if (result == Read::Error || data.find('\0') != string::npos ||
      std::count(data.begin(), data.end(), '\n') > 4096) return false;
  path = file;
  exists = result == Read::Ok;
  original = std::move(data);
  config = exists ? Config::parse(original) : Config::defaults(app);
  return true;
}

bool Document::changed() const { return !exists || config.serialize() != original; }

string Document::save() {
  string data = config.serialize();
  if (data.size() > 128 * 1024 || std::count(data.begin(), data.end(), '\n') > 4096)
    return "Configuration too large";
  string current;
  Read state = readFile(path, current);
  if (state == Read::Error || (state == Read::Ok) != exists || (exists && current != original))
    return "Device or file changed. Reopen the file.";
  if (exists && original == data) return {};

  // Some IOP drivers lack rename. Verify a recovery copy before truncation.
  auto verified = [&](const string &file, const string &bytes, bool create) {
    return writeFile(file, bytes, create) && readFile(file, current) == Read::Ok && current == bytes;
  };
  string backup = path + ".r3bak";
  if (exists && (readFile(backup, current) != Read::Missing || !verified(backup, original, true)))
    return "Check space or existing backup " + backup;
  if (!verified(path, data, !exists)) {
    if (exists) {
      if (!verified(path, original, false)) return "Recovery copy at " + backup;
      removeBackup(backup);
    }
    return "Write or verification failed";
  }
  if (exists) removeBackup(backup);
  exists = true;
  original = std::move(data);
  return {};
}
} // namespace r3
