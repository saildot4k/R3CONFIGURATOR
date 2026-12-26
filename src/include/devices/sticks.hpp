#pragma once
#include <cmath>
#include <cstdint>

struct Stick { float x, y; };
struct Sticks { Stick left, right; };

// Rescale the travel between the deadzones without changing the stick's direction.
inline Stick readStick(std::uint8_t horizontal, std::uint8_t vertical) {
  constexpr float inner = .10f, outer = .10f;
  auto axis = [](int raw) { return (raw - 128) / (raw < 128 ? 128.f : 127.f); };
  float x = axis(horizontal), y = axis(vertical);
  float radius = std::sqrt(x * x + y * y);
  if (radius <= inner) return {};
  float magnitude = radius >= 1 - outer ? 1.f : (radius - inner) / (1 - inner - outer);
  float scale = magnitude / radius;
  return {x * scale, y * scale};
}
