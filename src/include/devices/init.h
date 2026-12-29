#ifndef DEVICES_INIT_H
#define DEVICES_INIT_H

// Supported devices
#define Device_Basic (1 << 0)  // Memory cards
#define Device_HDD (1 << 1)    // exFAT and APA HDD
#define Device_USB (1 << 2)    // USB
#define Device_MX4SIO (1 << 3) // MX4SIO
#define Device_MMCE (1 << 4)   // MMCE
#define Device_BDM (1 << 5)    // Catch-all for BDM, only used by devices_guess_device_type
#define Device_XFROM (1 << 6)  // XFROM external flash (DESR)
#define Device_Remote (1 << 7) // Built-in PSX (DESR) infrared receiver
#define Device_Power (1 << 8)  // PS2 and PSX power button

// Load basic IOP modules (iomanX, fileXio, sio2man, mcman, mcserv, padman) and init device services.
// Will reboot IOP and reinitialize device services on every call.
// Returns 0 on success.
int device_init(void);
void device_deinit(void);
// Service a power-button request on the main thread, outside file operations.
void device_poll_poweroff(void);
int device_prepare_mc1(void);

// Load IOP modules by supported device type name.
// Supported device types:
// - "mc" (basic memory card stack)
// - "xfrom" (DESR external flash: extflash + xfromman)
// - "mmce"
// - "hdd" (both exFAT and APA)
// - "usb"
// - "mx4sio"
// Switching between MMCE and MX4SIO reboots the IOP before loading the new driver.
// Returns 0 on success, negative number if failed
int device_init_load_modules(const char *name);

#endif
