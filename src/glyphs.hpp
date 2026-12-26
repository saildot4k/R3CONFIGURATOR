#pragma once

namespace r3 {
// Atlas slots below 384 match Unicode directly. The extra slots contain
// symbols used by the glyph picker and the hollow square for BEL.
inline constexpr unsigned symbols[] = {0x2190, 0x2191, 0x2192, 0x2193, 0x2195, 0x21bb, 0x25a0, 0x25a1, 0x2600};
inline constexpr int glyphCount = 384 + sizeof(symbols) / sizeof(symbols[0]);

constexpr unsigned glyphCode(int slot) {
  if (slot < 32 || (slot >= 127 && slot < 160)) return 0;
  return slot < 384 ? unsigned(slot) : symbols[slot - 384];
}
} // namespace r3
