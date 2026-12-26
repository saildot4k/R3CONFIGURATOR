#ifndef DEVICES_PAD_H
#define DEVICES_PAD_H

#include "sticks.hpp"
#include <libpad.h>
#include <stdint.h>

void pad_init(bool enableRemote);
uint32_t pad_buttons(int port, bool swapButtons = false, Sticks *sticks = nullptr);
int isButtonPressed(uint32_t button);
void pad_deinit(void);

#endif
