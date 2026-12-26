#include "devices/init.h"
#include "ui.hpp"
#include <debug.h>
#include <unistd.h>

int main(int argc, char **argv) {
  const r3::string elf = argc && argv[0] ? argv[0] : "";
  if (device_init() < 0) {
    init_scr();
    scr_printf("R3Configurator could not initialize the IOP.\n");
    sleep(5);
    return 1;
  }
  r3::UI(r3::startup(elf)).run();
  device_deinit();
  r3::shutdownDisplay();
  return 0;
}
