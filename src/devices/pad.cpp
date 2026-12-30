#include "devices/pad.h"
#include <kernel.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

// Some PS2SDK releases omit the C++ linkage guard in librm.h.
extern "C" {
#include <librm.h>
}

static char padBuf[256] __attribute__((aligned(64)));
static unsigned char remoteBuf[256] __attribute__((aligned(64)));
static bool remoteOpen = false;
static constexpr int remotePort = 1;

static int waitPadReadyState(int p, int s, int maxPolls) {
  int state = PAD_STATE_DISCONN;
  int polls = (maxPolls > 0) ? maxPolls : 1;
  for (int i = 0; i < polls; ++i) {
    state = padGetState(p, s);
    if ((state == PAD_STATE_STABLE) || (state == PAD_STATE_FINDCTP1) || (state == PAD_STATE_DISCONN))
      break;
    usleep(1000);
  }
  return state;
}

static void tryEnableAnalogMode(int p, int s) {
  int state = waitPadReadyState(p, s, 2000);
  if (state == PAD_STATE_DISCONN) {
    printf("devices_pad: controller disconnected; analog mode skipped\n");
    return;
  }

  int modeCount = padInfoMode(p, s, PAD_MODETABLE, -1);
  if (modeCount <= 0) {
    int cur = padInfoMode(p, s, PAD_MODECURID, 0);
    printf("devices_pad: mode table unavailable (count=%d, current=%d)\n", modeCount, cur);
    return;
  }

  int hasDualShock = 0;
  for (int i = 0; i < modeCount; ++i) {
    int mode = padInfoMode(p, s, PAD_MODETABLE, i);
    if (mode == PAD_TYPE_DUALSHOCK) {
      hasDualShock = 1;
      break;
    }
  }

  if (!hasDualShock) {
    int cur = padInfoMode(p, s, PAD_MODECURID, 0);
    printf("devices_pad: no dualshock mode in table (count=%d, current=%d)\n", modeCount, cur);
    return;
  }

  int setRet = padSetMainMode(p, s, PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK);
  waitPadReadyState(p, s, 300);
  int cur = padInfoMode(p, s, PAD_MODECURID, 0);
  printf("devices_pad: analog request ret=%d current_mode=%d\n", setRet, cur);
}

// Map the PSX remote to pad inputs, following pcm720's NHDDL remote support.
static uint32_t remoteButtons(bool swapButtons) {
  remote_data data = {};
  RMMan_Read(remotePort, 0, &data);
  if (data.status != RM_KEYPRESSED)
    return 0;

  // DESR remote modes 1, 2 and 3 differ only in the device byte.
  uint32_t key = data.button;
  if ((key & 0xff) == RM_DESR_MODE_2 || (key & 0xff) == RM_DESR_MODE_3)
    key = (key & ~0xffu) | RM_DESR_MODE_1;

  switch (key) {
  // Only the dedicated Enter and Return keys have fixed actions.
  case RM_DESR_ENTER:
  case RM_DVD_ENTER:
    return swapButtons ? PAD_CIRCLE : PAD_CROSS;
  case RM_DESR_RETURN:
  case RM_DVD_RETURN:
    return swapButtons ? PAD_CROSS : PAD_CIRCLE;
  // Pass face buttons through unchanged. The UI applies swap_buttons once.
  case RM_DESR_CROSS_BACK:
  case RM_PS2_CROSS:
    return PAD_CROSS;
  case RM_DESR_CIRCLE:
  case RM_PS2_CIRCLE:
    return PAD_CIRCLE;
  case RM_DESR_START:
  case RM_PS2_START:
    return PAD_START;
  case RM_DESR_SELECT:
  case RM_PS2_SELECT:
    return PAD_SELECT;
  case RM_DESR_UP:
  case RM_PS2_UP:
  case RM_DVD_UP:
    return PAD_UP;
  case RM_DESR_DOWN:
  case RM_PS2_DOWN:
  case RM_DVD_DOWN:
    return PAD_DOWN;
  case RM_DESR_LEFT:
  case RM_PS2_LEFT:
  case RM_DVD_LEFT:
    return PAD_LEFT;
  case RM_DESR_RIGHT:
  case RM_PS2_RIGHT:
  case RM_DVD_RIGHT:
    return PAD_RIGHT;
  case RM_DESR_SQUARE_VIEW:
  case RM_PS2_SQUARE:
    return PAD_SQUARE;
  case RM_DESR_TRIANGLE_OPTION:
  case RM_PS2_TRIANGLE:
    return PAD_TRIANGLE;
  case RM_DESR_L1_PREV:
  case RM_PS2_L1:
    return PAD_L1;
  case RM_DESR_R1_NEXT:
  case RM_PS2_R1:
    return PAD_R1;
  case RM_DESR_L2_SCAN_BACK:
  case RM_PS2_L2:
    return PAD_L2;
  case RM_DESR_R2_SCAN_FORW:
  case RM_PS2_R2:
    return PAD_R2;
  case RM_DESR_L3:
  case RM_PS2_L3:
    return PAD_L3;
  case RM_DESR_R3:
  case RM_PS2_R3:
    return PAD_R3;
  default:
    return 0;
  }
}

uint32_t pad_buttons(int port, bool swapButtons, Sticks *sticks) {
  uint32_t mask = (port == 0 && remoteOpen) ? remoteButtons(swapButtons) : 0;
  int state = padGetState(port, 0);
  padButtonStatus buttons = {};
  if ((state == PAD_STATE_STABLE || state == PAD_STATE_FINDCTP1) && padRead(port, 0, &buttons)) {
    mask |= 0xffff ^ buttons.btns;
    if (sticks && (buttons.mode >> 4) == PAD_TYPE_DUALSHOCK) {
      *sticks = {readStick(buttons.ljoy_h, buttons.ljoy_v), readStick(buttons.rjoy_h, buttons.rjoy_v)};
    }
  }
  return mask;
}

int isButtonPressed(uint32_t button) {
  return (pad_buttons(0) & button) != 0;
}

void pad_init(bool enableRemote) {
  printf("devices_pad: initializing\n");
  padInit(0);

  if (padPortOpen(0, 0, padBuf))
    tryEnableAnalogMode(0, 0);
  else
    printf("devices_pad: padPortOpen failed\n");

  if (enableRemote && RMMan_Init() > 0) {
    memset(remoteBuf, 0, sizeof(remoteBuf));
    remoteOpen = RMMan_Open(remotePort, 0, remoteBuf) > 0;
    if (!remoteOpen)
      RMMan_End();
  }
  if (enableRemote && !remoteOpen)
    printf("devices_pad: PSX remote unavailable\n");
}

void pad_deinit(void) {
  printf("devices_pad: closing\n");
  if (remoteOpen) {
    RMMan_Close(remotePort, 0);
    RMMan_End();
    remoteOpen = false;
  }
  padPortClose(0, 0);
  padEnd();
}
