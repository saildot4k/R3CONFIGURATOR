#pragma once

namespace r3::textures {
// Storage belongs to the linked image and survives video mode changes.
struct Texture {
  int width, height;
  unsigned *pixels;
};

extern const Texture title, loading;
extern const Texture logo_freemcboot, logo_freehdboot, logo_osdmenu, logo_hosdmenu,
                     logo_osdmenu_mbr, logo_ps2bbl, logo_psxbbl;
extern const Texture cross, circle, square, triangle, start, select,
                     L1, R1, L2, R2, L3, R3, up, down, left, right;
} // namespace r3::textures
