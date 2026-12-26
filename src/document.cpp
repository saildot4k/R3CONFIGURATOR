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

bool matches(const string &path, const string &bytes) {
  string actual;
  return readFile(path, actual) == Read::Ok && actual == bytes;
}

// Never remove a pre-existing file or a file that changed after we opened
// it. Only clean up a newly created file containing our own write prefix.
string createVerified(const string &path, const string &bytes) {
  Write result = writeFile(path, bytes, true);
  if (result == Write::Unopened) return "Cannot create " + path;
  string actual;
  Read state = readFile(path, actual);
  if (result == Write::Complete && state == Read::Ok && actual == bytes) return {};
  if (state == Read::Missing ||
      (state == Read::Ok && starts(bytes, actual) && removeFile(path)))
    return "Write or verification failed";
  return "Check incomplete file " + path;
}
} // namespace

bool Document::open(App app, const string &file) {
  string data;
  auto result = readFile(file, data);
  if (result == Read::Error || data.find('\0') != string::npos || tooLarge(data)) return false;
  path = file;
  exists = result == Read::Ok;
  backupLeft = false;
  original = std::move(data);
  config = exists ? Config::parse(original, app) : Config::defaults(app);
  return true;
}

bool Document::changed() const { return !exists || config.serialize() != original; }

string Document::save() {
  if (!changed()) return {};
  string data = config.organized();
  if (tooLarge(data)) return "Configuration too large";
  string backup = path + ".r3bak";
  string current;
  Read state = readFile(path, current);
  if (state == Read::Error || (state == Read::Ok) != exists || (exists && current != original))
    return "Device or file changed. Reopen the file.";

  // Some IOP drivers lack rename. Verify a recovery copy before truncation.
  if (readFile(backup, current) != Read::Missing) return "Check existing backup " + backup;
  if (!exists) {
    auto error = createVerified(path, data);
    if (!error.empty()) return error;
  } else if (data != original) {
    auto error = createVerified(backup, original);
    if (!error.empty()) return error;
    if (!matches(path, original)) return "File changed. Recovery copy at " + backup;
    Write result = writeFile(path, data, false);
    if (result != Write::Complete || !matches(path, data)) {
      if (result != Write::Unopened &&
          (!matches(backup, original) || writeFile(path, original, false) != Write::Complete ||
           !matches(path, original))) return "Recovery copy at " + backup;
      if (!matches(path, original) || !matches(backup, original) || !removeFile(backup))
        return "Check recovery copy at " + backup;
      return "Write or verification failed";
    }
    // The new file is valid even if the card cannot remove the backup.
    // Surface that state separately so the user knows why a later save stops.
    backupLeft = !matches(backup, original) || !removeFile(backup);
  }
  exists = true;
  original = std::move(data);
  config = Config::parse(original, config.target);
  return {};
}
} // namespace r3
