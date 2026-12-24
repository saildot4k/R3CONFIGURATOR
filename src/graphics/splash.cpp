#include "graphics/graphics.h"
#include <string.h>

extern unsigned char title_png[];
extern unsigned int size_title_png;
extern unsigned char loading_png[];
extern unsigned int size_loading_png;

static const uint64_t SPLASH_BG_RGBAQ = GS_SETREG_RGBAQ(0x00, 0x00, 0x00, 0x80, 0x00);

static void showRetroGemGameID(GSGLOBAL *gs) {
  static constexpr char id[] = "R3Configura";
  constexpr int length = sizeof(id) - 1;
  static_assert(length <= 11, "RetroGEM Game ID exceeds 11 characters");

  // Sync, address, checksum, length, NUL-terminated ID, end marker, padding.
  uint8_t packet[length + 7] = {0xA5, 0x00, 0x00, length};
  memcpy(packet + 4, id, sizeof(id));
  packet[sizeof(packet) - 2] = 0xD5;
  for (size_t i = 3; i < sizeof(packet); ++i)
    packet[2] -= packet[i];

  const int startX = gs->Width / 2 - 8 * static_cast<int>(sizeof(packet));
  const int y = gs->Height - (gs->Height / 8) * 2 - 20;
  const Color clock = GS_SETREG_RGBA(0xFF, 0x00, 0xFF, 0x80);
  const Color one = GS_SETREG_RGBA(0x00, 0xFF, 0xFF, 0x80);
  const Color zero = GS_SETREG_RGBA(0xFF, 0xFF, 0x00, 0x80);

  clearScreen(SPLASH_BG_RGBAQ);
  int x = startX;
  for (uint8_t byte : packet) {
    for (int bit = 7; bit >= 0; --bit) {
      gsKit_prim_sprite(gs, x, y, x + 1, y + 2, 1, clock);
      gsKit_prim_sprite(gs, x + 1, y, x + 2, y + 2, 1, (byte & (1 << bit)) ? one : zero);
      x += 2;
    }
  }
  flipScreen();
}

void showSplashScreen(void) {
  GSGLOBAL *gs = getGSGLOBAL();
  if (!gs)
    return;

  const int w = gs->Width;
  const int h = gs->Height;

  GSTEXTURE *tex_title = load_png_from_memory(title_png, size_title_png, true);
  GSTEXTURE *tex_loading = load_png_from_memory(loading_png, size_loading_png, true);

  showRetroGemGameID(gs);
  clearScreen(SPLASH_BG_RGBAQ);
  if (tex_title) {
    float tw = (float)tex_title->Width;
    float th = (float)tex_title->Height;
    float cx = (float)w * 0.5f;
    float cy = (float)h * 0.5f - 30.0f;
    drawImage(tex_title, cx - tw / 2, cy - th / 2, tw, th, 0.0f, 0.0f, tw, th, GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x80));
  }
  if (tex_loading) {
    float src_w = (float)tex_loading->Width;
    float src_h = (float)tex_loading->Height;
    float lw = src_w * 0.5f;
    float lh = src_h * 0.5f;
    float cx = (float)w * 0.5f;
    float cy = (float)(h - 100);
    drawImage(tex_loading, cx - lw / 2, cy - lh / 2, lw, lh, 0.0f, 0.0f, src_w, src_h,
              GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x80));
  }

  flipScreen();

  if (tex_title)
    UnloadTexture(tex_title);
  if (tex_loading)
    UnloadTexture(tex_loading);
}
