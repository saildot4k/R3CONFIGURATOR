#include "platform.hpp"
#include "devices/init.h"
#include "devices/pad.h"
#include "devices/utils.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <hdd-ioctl.h>
#include <libmc.h>
#include <rom0_info.h>
#include <unistd.h>
#define NEWLIB_PORT_AWARE
#include <fileXio_rpc.h>
#include <io_common.h>

namespace r3 {
namespace {
using std::to_string;

bool directory(const string &path) {
  int fd = fileXioDopen(path.c_str());
  if (fd < 0) return false;
  fileXioDclose(fd);
  return true;
}

string findMassRoot(string device) {
  if (starts(device, "mass")) device.replace(0, 4, "usb");
  string type = starts(device, "mx4sio") ? device : device.substr(0, 3);
  int index = device.size() == 4 ? device[3] - '0' : 0;
  int found = 0;
  for (int i = 0; i < 10; ++i) {
    string root = "mass" + to_string(i) + ":/";
    if (!directory(root)) continue;
    const char *driver = devices_get_bdm_driver(root.c_str());
    if (!driver || string(driver) == "mass") driver = "usb";
    if (type == driver && found++ == index) return root.substr(0, root.size() - 1);
  }
  return {};
}

const char *driverFor(const string &device) {
  if (starts(device, "ata") || starts(device, "hdd")) return "hdd";
  return device == "mx4sio" ? "mx4sio" : "usb";
}

string massRoot(const string &device) {
  device_init_load_modules(driverFor(device));
  for (int attempt = 0; attempt < 20; ++attempt) {
    auto root = findMassRoot(device);
    if (!root.empty()) return root;
    usleep(100000);
  }
  return {};
}

// Keep logical paths in documents. A driver switch may reboot the IOP,
// invalidate PFS mounts and change the numerical BDM device assignments.
struct Access {
  string path;
  bool mounted = false;
  Read error = Read::Error;
  explicit Access(const string &logical) {
    auto colon = logical.find(':');
    if (colon == string::npos || logical.size() >= 255) return;
    error = Read::Unavailable;
    string device = logical.substr(0, colon), tail = logical.substr(colon + 1);
    if (starts(device, "usb") || starts(device, "mass") || starts(device, "ata") || device == "mx4sio") {
      auto root = massRoot(device);
      if (!root.empty()) path = root + tail;
    } else if (starts(device, "hdd")) {
      if (device_init_load_modules("hdd") < 0) return;
      if (tail.empty()) {
        path = logical;
        return;
      }
      auto split = tail.find_first_of(":/");
      if (!split || split == string::npos) {
        error = Read::Error;
        return;
      }
      string partition = device + ":" + tail.substr(0, split);
      if (fileXioMount("pfs0:", partition.c_str(), FIO_MT_RDWR) < 0) {
        if (directory(device + ":")) error = Read::Error;
        return;
      }
      mounted = true;
      auto rest = tail.substr(split);
      if (starts(rest, ":pfs:")) rest.erase(0, 5);
      path = "pfs0:" + string(starts(rest, "/") ? "" : "/") + rest;
    } else {
      if (device == "mc1" && device_prepare_mc1() < 0) return;
      if (starts(device, "mmce") && device_init_load_modules("mmce") < 0) return;
      path = logical;
      normalizeXfrom(path);
      if (starts(path, "xfrom:") && device_init_load_modules("xfrom") < 0) path.clear();
    }
  }
  // Probe the resolved volume only on failure. A readable root means
  // the error belongs to the specific file or folder.
  Read readError() const {
    if (path.empty()) return error;
    string root = path.substr(0, path.find(':') + 1);
    if (!starts(root, "hdd")) root += '/';
    return directory(root) ? Read::Error : Read::Unavailable;
  }
  ~Access() { if (mounted) fileXioUmount("pfs0:"); }
};

bool enumerate(const string &path, vector<File> &files) {
  int fd = fileXioDopen(path.c_str());
  if (fd < 0) return false;
  iox_dirent_t entry = {};
  int r;
  while ((r = fileXioDread(fd, &entry)) > 0) {
    entry.name[sizeof(entry.name) - 1] = 0;
    string name = entry.name;
    if (name.empty() || name == "." || name == "..") continue;
    bool hdd = starts(path, "hdd");
    if (hdd && (entry.stat.attr & APA_FLAG_SUB)) continue;
    if (files.size() >= 8192) break; // Keep r positive so overflow is never treated as EOF.
    files.push_back({name, hdd || FIO_S_ISDIR(entry.stat.mode)});
  }
  const int closed = fileXioDclose(fd);
  if (r == 0) return true;
  // MMCEMAN also returns -1 at EOF. Only accept it for browsing if the
  // card acknowledged the close and the same directory is still accessible.
  return r == -1 && starts(path, "mmce") && closed >= 0 && directory(path);
}

// Confirm absence in the nearest accessible parent, including when a
// directory like SYS-CONF doesn't exist yet. Don't apply the browser's
// entry limit or build a full listing for a single file lookup.
bool missing(string path) {
  while (true) {
    auto slash = path.rfind('/');
    if (slash == string::npos) return false;
    const string parent = path.substr(0, slash + 1);
    int fd = fileXioDopen(parent.c_str());
    if (fd < 0) {
      path.resize(slash);
      continue;
    }
    const string name = lower(path.substr(slash + 1));
    iox_dirent_t entry = {};
    int result;
    while ((result = fileXioDread(fd, &entry)) > 0) {
      entry.name[sizeof(entry.name) - 1] = 0;
      if (lower(entry.name) == name) break;
    }
    if (fileXioDclose(fd) < 0 || result > 0) return false;
    if (result == 0) return true;

    // MMCEMAN can return -1 for both end of directory and a read error.
    // Cross-check the exact path before allowing defaults or a new file.
    if (result != -1 || !starts(path, "mmce")) return false;
    iox_stat_t stat = {};
    if (fileXioGetStat(path.c_str(), &stat) != -1) return false;
    int check = fileXioOpen(path.c_str(), FIO_O_RDONLY, 0);
    if (check >= 0) fileXioClose(check);
    return check == -1 && directory(parent);
  }
}

Read probeElf(const string &path) {
  Access access(path);
  if (access.path.empty()) return Read::Error;
  int fd = fileXioOpen(access.path.c_str(), FIO_O_RDONLY, 0);
  if (fd < 0) return missing(access.path) ? Read::Missing : Read::Error;
  char magic[4];
  int n = fileXioRead(fd, magic, sizeof(magic));
  bool valid = n == 4 && std::equal(magic, magic + 4, "\177ELF");
  return fileXioClose(fd) >= 0 && valid ? Read::Ok : Read::Error;
}
} // namespace

bool deviceReady(const string &device) {
  // Probe the selected unit. exFAT can be ready even if APA initialization failed.
  return starts(device, "hdd") ? directory(device + ":") : !findMassRoot(device).empty();
}

void loadDrivers(const string &device) {
  device_init_load_modules(driverFor(device));
}

bool cardPresent(int slot) {
  if (slot == 1 && device_prepare_mc1() < 0) return false;
  int type = 0, space = 0, formatted = 0, status = 0;
  // A newly inserted card can report a change before the first successful query.
  for (int attempt = 0; attempt < 2; ++attempt) {
    if (mcGetInfo(slot, 0, &type, &space, &formatted) < 0) return false;
    if (mcSync(MC_WAIT, nullptr, &status) < 0) return false;
    if (status != -1) break;
  }
  return status >= -1 && type == MC_TYPE_PS2 && formatted;
}

Read list(const string &path, vector<File> &files) {
  Access access(path);
  files.clear();
  if (access.path.empty() || !enumerate(access.path, files)) return access.readError();
  std::sort(files.begin(), files.end(), [](const File &a, const File &b) {
    return a.dir != b.dir ? a.dir : a.name < b.name;
  });
  return Read::Ok;
}

Read readFile(const string &path, string &data, int limit) {
  Access access(path);
  if (access.path.empty()) return access.readError();
  int fd = fileXioOpen(access.path.c_str(), FIO_O_RDONLY, 0);
  if (fd < 0) return missing(access.path) ? Read::Missing : access.readError();
  int length = fileXioLseek(fd, 0, SEEK_END);
  bool ok = length >= 0 && length <= limit && fileXioLseek(fd, 0, SEEK_SET) == 0;
  if (ok) data.resize(length);
  for (int i = 0; ok && i < length;) {
    int n = fileXioRead(fd, data.data() + i, std::min(16384, length - i));
    if (n <= 0) ok = false;
    else i += n;
  }
  return fileXioClose(fd) >= 0 && ok ? Read::Ok : access.readError();
}

Write writeFile(const string &path, const string &data, bool create) {
  Access access(path);
  const string &file = access.path;
  if (file.empty()) return Write::Unopened;
  if (create) {
    if (!missing(file)) return Write::Unopened;
    for (auto slash = file.find('/'); slash != string::npos; slash = file.find('/', slash + 1)) {
      if (slash && file[slash - 1] != ':' && !directory(file.substr(0, slash + 1)) &&
          fileXioMkdir(file.substr(0, slash).c_str(), 0777) < 0) return Write::Unopened;
    }
  }
  // mcman recreates an existing file only when sceMcFileCreateFile
  // (FIO_O_CREAT) is set. TRUNC alone leaves the old tail on a shorter save.
  int flags = FIO_O_WRONLY | FIO_O_CREAT | (create ? FIO_O_EXCL : FIO_O_TRUNC);
  int fd = fileXioOpen(file.c_str(), flags, 0666);
  if (fd < 0) return Write::Unopened;
  size_t i = 0;
  while (i < data.size()) {
    int n = fileXioWrite(fd, data.data() + i, std::min<size_t>(16384, data.size() - i));
    if (n <= 0) break;
    i += n;
  }
  return fileXioClose(fd) >= 0 && i == data.size() ? Write::Complete : Write::Incomplete;
}

bool removeFile(const string &path) {
  Access access(path);
  return !access.path.empty() && fileXioRemove(access.path.c_str()) >= 0;
}

Platform startup(const string &elf) {
  bool all = false;
  for (int i = 0; i < 6; ++i) {
    all |= isButtonPressed(PAD_SELECT);
    usleep(17000);
  }
  char version[5] = {};
  int rom = fileXioOpen("rom0:ROMVER", FIO_O_RDONLY, 0);
  if (rom >= 0) {
    fileXioRead(rom, version, 4);
    fileXioClose(rom);
  }
  return {launchDirectory(elf, probeElf), all || IsDESRMachine(), all || std::atoi(version) < 220};
}
} // namespace r3
