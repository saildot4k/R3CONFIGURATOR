#include "devices/init.h"
#include "devices/mc.h"
#include "devices/pad.h"
#include <iopcontrol.h>
#include <loadfile.h>
#include <rom0_info.h>
#include <sbv_patches.h>
#include <sifrpc.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define NEWLIB_PORT_AWARE
#include <fileXio_rpc.h>

// Macros for loading embedded IOP modules
#define IRX_DEFINE(mod)             \
  extern unsigned char mod##_irx[]; \
  extern unsigned int size_##mod##_irx
#define INT_MODULE(mod, argFunc, deviceType) {#mod, mod##_irx, &size_##mod##_irx, argFunc, deviceType}

// Function used to initialize module arguments. Returned pointer must point to static or const data.
typedef const char *(*moduleArgFunc)(uint32_t *argLength);

typedef struct ModuleListEntry {
  const char *name;
  unsigned char *irx;
  unsigned int *size;
  moduleArgFunc argumentFunction;
  uint32_t type;
} ModuleListEntry;

#ifdef POWERPC_UART
IRX_DEFINE(ppctty);
#endif
IRX_DEFINE(iomanX);
IRX_DEFINE(fileXio);
IRX_DEFINE(sio2man);
IRX_DEFINE(mcman);
IRX_DEFINE(extflash);
IRX_DEFINE(xfromman);
IRX_DEFINE(mcserv);
IRX_DEFINE(padman);
IRX_DEFINE(usbd_mini);
IRX_DEFINE(bdm);
IRX_DEFINE(bdmfs_fatfs);
IRX_DEFINE(usbmass_bd_mini);
IRX_DEFINE(mx4sio_bd_mini);
IRX_DEFINE(mmceman);
IRX_DEFINE(ps2dev9);
IRX_DEFINE(dvrdrv);
IRX_DEFINE(dvrmisc);
IRX_DEFINE(rmmanx);
IRX_DEFINE(ata_bd);
IRX_DEFINE(ps2hdd);
IRX_DEFINE(ps2fs);

// Used to keep track of loaded device modules and devices
static uint32_t loadedModules = 0;
static uint32_t loadedDevices = 0;
static bool servicesReady = false;

// ps2hdd and ps2fs init args
static const char *get_ps2hdd_args(uint32_t *len);
static const char *get_ps2fs_args(uint32_t *len);

// List of modules to load, in order
static ModuleListEntry moduleList[] = {
// Basic modules
#ifdef POWERPC_UART
    INT_MODULE(ppctty, NULL, Device_Basic),
#endif
    INT_MODULE(iomanX, NULL, Device_Basic),
    INT_MODULE(fileXio, NULL, Device_Basic),
    INT_MODULE(sio2man, NULL, Device_Basic),
    INT_MODULE(mcman, NULL, Device_Basic),
    INT_MODULE(mcserv, NULL, Device_Basic),
    INT_MODULE(padman, NULL, Device_Basic),
    // MMCE
    INT_MODULE(mmceman, NULL, Device_MMCE),
    // DEV9
    INT_MODULE(ps2dev9, NULL, Device_HDD | Device_XFROM | Device_Remote),
    // PSX remote via the DVR processor
    INT_MODULE(dvrdrv, NULL, Device_Remote),
    INT_MODULE(dvrmisc, NULL, Device_Remote),
    INT_MODULE(rmmanx, NULL, Device_Remote),
    // BDM
    INT_MODULE(bdm, NULL, Device_USB | Device_HDD | Device_MX4SIO),
    INT_MODULE(bdmfs_fatfs, NULL, Device_USB | Device_HDD | Device_MX4SIO),
    // HDD
    INT_MODULE(ata_bd, NULL, Device_HDD),
    INT_MODULE(ps2hdd, get_ps2hdd_args, Device_HDD),
    INT_MODULE(ps2fs, get_ps2fs_args, Device_HDD),
    // XFROM (DESR external flash)
    INT_MODULE(extflash, NULL, Device_XFROM),
    INT_MODULE(xfromman, NULL, Device_XFROM),
    // USB
    INT_MODULE(usbd_mini, NULL, Device_USB),
    INT_MODULE(usbmass_bd_mini, NULL, Device_USB),
    // MX4SIO
    INT_MODULE(mx4sio_bd_mini, NULL, Device_MX4SIO),
};
#define MODULE_COUNT (sizeof(moduleList) / sizeof(moduleList[0]))

static void iop_reboot(void) {
  printf("devices_init: rebooting IOP\n");
  SifInitRpc(0);
  while (!SifIopReset("", 0)) {
  };
  while (!SifIopSync()) {
  };
  SifInitRpc(0);

  // Apply SBV patches on every IOP reboot (required to load modules from EE RAM)
  sbv_patch_enable_lmb();
  sbv_patch_disable_prefix_check();
  sbv_patch_fileio();
}

// Load a single module entry
static int load_module(ModuleListEntry *mod) {
  uint32_t arglen = 0;
  const char *argStr = NULL;

  if (mod->argumentFunction != NULL) {
    argStr = mod->argumentFunction(&arglen);
    if (argStr == NULL)
      return -1;
  }

  printf("devices_init: loading %s\n", mod->name);
  int iopret = 0;
  int ret = SifExecModuleBuffer(mod->irx, *mod->size, arglen, (char *)argStr, &iopret);
  printf("devices_init: loaded %s with id: %d, ret:%d\n", mod->name, ret, iopret);
  if (ret < 0)
    return ret;
  if (iopret < 0 || iopret == 1)
    ret = -2;

  // Both hddN and ataN use this stack. Give ata_bd one second to settle
  // before ps2hdd starts, or ps2hdd can hang.
  if ((mod->type & Device_HDD) && !strcmp(mod->name, "ata_bd"))
    sleep(1);
  return ret;
}

// Initializes IOP modules for given device type. Does not reboot IOP.
static int init_modules(uint32_t device) {
  int res = 0;
  for (int i = 0; i < (int)MODULE_COUNT; i++) {
    // Ignore unneeded and already loaded modules
    if (!(device & moduleList[i].type) || (loadedModules & (1u << i)))
      continue;

    res = load_module(&moduleList[i]);
    if (res < 0)
      return res;

    // Mark module as loaded
    loadedModules |= (1u << i);
  }
  // Mark device as initialized
  loadedDevices |= device;
  return 0;
}

void device_deinit(void) {
  if (servicesReady) {
    pad_deinit();
    mc_deinit();
    fileXioExit();
    servicesReady = false;
  }
  loadedDevices = 0;
  loadedModules = 0;
}

int device_init(void) {
  device_deinit();
  iop_reboot();

  // Initialize basic modules
  int r = init_modules(Device_Basic);
  if (r < 0) return r;

  // The remote is optional. Only bind librm after its RPC server is loaded.
  bool remoteReady = false;
  if (r == 0 && IsDESRMachine()) {
    remoteReady = init_modules(Device_Remote) == 0;
    if (!remoteReady)
      printf("devices_init: PSX remote modules unavailable\n");
  }

  // Initialize device services
  if (fileXioInit() < 0) return -1;
  if (mc_init() < 0) {
    fileXioExit();
    return -1;
  }
  pad_init(remoteReady);
  servicesReady = true;

  return r;
}

int device_prepare_mc1(void) {
  // MX4SIO keeps slot 2 reserved even though the basic MC modules are loaded.
  if (loadedDevices & Device_MX4SIO) return device_init();
  return servicesReady ? 0 : -1;
}

// Supported device type names for loadModules (not arbitrary IRX names).
// "hdd" = full HDD stack (ATA + APA: ata_bd, ps2hdd, ps2fs). "usb", "mx4sio", "mmce", "xfrom".
static uint32_t device_string_to_type(const char *name) {
  if (strcmp(name, "mc") == 0)
    return Device_Basic;
  if (strcmp(name, "xfrom") == 0)
    return Device_XFROM;
  if (strcmp(name, "hdd") == 0)
    return Device_HDD;
  if (strcmp(name, "usb") == 0)
    return Device_USB;
  if (strcmp(name, "mx4sio") == 0)
    return Device_MX4SIO;
  if (strcmp(name, "mmce") == 0)
    return Device_MMCE;
  return 0;
}

// Load IOP modules by supported device type name.
// Supported device types:
// - "mc" (basic memory card stack)
// - "xfrom" (DESR external flash stack: extflash + xfromman)
// - "mmce"
// - "hdd" (both exFAT and APA)
// - "usb"
// - "mx4sio"
// Returns 0 on success, negative number if failed
int device_init_load_modules(const char *name) {
  uint32_t type = device_string_to_type(name);
  if (type == 0)
    return -1;

  if ((loadedDevices & type) == type)
    return 0;

  // MX4SIO reserves the second memory card port. Switching to MMCE must release it.
  if ((type == Device_MMCE && (loadedDevices & Device_MX4SIO)) ||
      (type == Device_MX4SIO && (loadedDevices & Device_MMCE))) {
    int res = device_init();
    if (res != 0)
      return res;
  }

  return init_modules(type);
}

// ps2hdd/ps2fs init args (null-separated)
static const char ps2hdd_args[] = "-o\0"
                                  "4\0"
                                  "-n\0"
                                  "20\0";
static const char ps2fs_args[] = "-m\0"
                                 "2\0"
                                 "-o\0"
                                 "10\0"
                                 "-n\0"
                                 "40\0";
static const char *get_ps2hdd_args(uint32_t *len) {
  *len = sizeof(ps2hdd_args);
  return ps2hdd_args;
}
static const char *get_ps2fs_args(uint32_t *len) {
  *len = sizeof(ps2fs_args);
  return ps2fs_args;
}
