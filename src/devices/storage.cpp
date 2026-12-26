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

string massRoot(string device) {
  if (starts(device, "mass")) device.replace(0, 4, "usb");
  string type = starts(device, "mx4sio") ? device : device.substr(0, 3);
  int index = device.size() == 4 ? device[3] - '0' : 0;
  device_init_load_modules(type == "ata" ? "hdd" : type.c_str());
  for (int attempt = 0; attempt < 20; ++attempt) {
    int found = 0;
    for (int i = 0; i < 8; ++i) {
      string root = "mass" + to_string(i) + ":/";
      if (!directory(root)) continue;
      const char *driver = devices_get_bdm_driver(root.c_str());
      if (!driver || string(driver) == "mass") driver = "usb";
      if (type == driver && found++ == index) return root.substr(0, root.size() - 1);
    }
    usleep(100000);
  }
  return {};
}

// Keep logical paths in documents. A driver switch may reboot the IOP,
// invalidate PFS mounts and change the numerical BDM device assignments.
struct Access {
  string path;
  bool mounted = false;
  explicit Access(const string &logical) {
    auto colon = logical.find(':');
    if (colon == string::npos || logical.size() >= 255) return;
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
      if (!split || split == string::npos) return;
      string partition = device + ":" + tail.substr(0, split);
      if (fileXioMount("pfs0:", partition.c_str(), FIO_MT_RDWR) < 0) return;
      mounted = true;
      auto rest = tail.substr(split);
      if (starts(rest, ":pfs:")) rest.erase(0, 5);
      path = "pfs0:" + string(starts(rest, "/") ? "" : "/") + rest;
    } else {
      if (starts(device, "mmce") && device_init_load_modules("mmce") < 0) return;
      if (device == "xfrom" && device_init_load_modules("xfrom") < 0) return;
      path = logical;
    }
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
    if (files.size() >= 8192) {
      r = -1;
      break;
    }
    files.push_back({name, hdd || FIO_S_ISDIR(entry.stat.mode)});
  }
  fileXioDclose(fd);
  return r == 0;
}

// IOP modules return different error numbers. Confirm absence by reading
// the nearest accessible parent, including for a new SYS-CONF directory.
bool missing(string path) {
  while (true) {
    auto slash = path.rfind('/');
    if (slash == string::npos) return false;
    vector<File> files;
    if (enumerate(path.substr(0, slash + 1), files)) {
      string name = lower(path.substr(slash + 1));
      for (auto &f : files) if (lower(f.name) == name) return false;
      return true;
    }
    path.resize(slash);
  }
}
} // namespace

bool cardPresent(int slot) {
  int type = 0, space = 0, formatted = 0, status = 0;
  // A newly inserted card can report a change before the first successful query.
  for (int attempt = 0; attempt < 2; ++attempt) {
    if (mcGetInfo(slot, 0, &type, &space, &formatted) < 0) return false;
    if (mcSync(MC_WAIT, nullptr, &status) < 0) return false;
    if (status != -1) break;
  }
  return status >= -1 && type == MC_TYPE_PS2 && formatted;
}

bool list(const string &path, vector<File> &files) {
  Access access(path);
  files.clear();
  if (access.path.empty() || !enumerate(access.path, files)) return false;
  std::sort(files.begin(), files.end(), [](const File &a, const File &b) {
    return a.dir != b.dir ? a.dir : a.name < b.name;
  });
  return true;
}

Read readFile(const string &path, string &data, int limit) {
  Access access(path);
  if (access.path.empty()) return Read::Error;
  int fd = fileXioOpen(access.path.c_str(), FIO_O_RDONLY, 0);
  if (fd < 0) return missing(access.path) ? Read::Missing : Read::Error;
  int length = fileXioLseek(fd, 0, SEEK_END);
  bool ok = length >= 0 && length <= limit && fileXioLseek(fd, 0, SEEK_SET) == 0;
  if (ok) data.resize(length);
  for (int i = 0; ok && i < length;) {
    int n = fileXioRead(fd, data.data() + i, std::min(16384, length - i));
    if (n <= 0) ok = false;
    else i += n;
  }
  return fileXioClose(fd) >= 0 && ok ? Read::Ok : Read::Error;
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
  int flags = FIO_O_WRONLY | FIO_O_TRUNC | FIO_O_CREAT;
  if (create) flags |= FIO_O_EXCL;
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
  Platform result{"", all || IsDESRMachine(), all || std::atoi(version) < 220};
  string path = elf;
  std::replace(path.begin(), path.end(), '\\', '/');
  if (starts(path, "mass")) {
    device_init_load_modules("usb");
    if (result.hdd) device_init_load_modules("hdd");
    device_init_load_modules("mx4sio");
    string tail = path.substr(path.find(':') + 1);
    if (!starts(tail, "/")) tail = "/" + tail;
    // Locate the ELF again after reset and remember its logical driver.
    bool found = false;
    for (int attempt = 0; attempt < 20 && !found; ++attempt) {
      int usb = 0, ata = 0;
      for (int i = 0; i < 8; ++i) {
        string root = "mass" + to_string(i) + ":";
        if (!directory(root + "/")) continue;
        auto driver = devices_get_bdm_driver((root + "/").c_str());
        string type = driver ? driver : "usb";
        string logical = type == "ata" ? "ata" + to_string(ata++) :
                         type == "mx4sio" ? type : "usb" + to_string(usb++);
        int fd = fileXioOpen((root + tail).c_str(), FIO_O_RDONLY, 0);
        if (fd < 0) continue;
        fileXioClose(fd);
        path = logical + ":" + tail;
        found = true;
        break;
      }
      if (!found) usleep(100000);
    }
  }
  auto sep = path.find_last_of("/:");
  if (sep != string::npos) result.cwd = path.substr(0, sep + 1);
  if (!result.cwd.empty() && result.cwd.back() == ':') result.cwd += '/';
  return result;
}
} // namespace r3
