#include "devices/init.h"
#include "devices/pad.h"
#include "ui.hpp"
#include <debug.h>
#include <kernel.h>
#include <unistd.h>

int main(int argc, char **argv) {
  if (device_init() < 0) {
    init_scr();
    scr_printf("R3Configurator could not initialize the IOP.\n");
    sleep(5);
    Exit(-1);
  }
  auto platform = r3::startup(argc && argv[0] ? argv[0] : "");
  r3::UI ui(platform);
  ui.run();
  pad_deinit();
  Exit(0);
  return 0;
}
