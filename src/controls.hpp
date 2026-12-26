#pragma once
#include "platform.hpp"
#include "devices/sticks.hpp"
#include <array>
#include <cmath>

namespace r3 {
using ButtonMasks = std::array<unsigned, R3 + 1>;

// Held state spans screens so the press that opens a menu cannot activate its first item.
struct ButtonState {
  unsigned previous = 0;
  int held = 0;
  float feedback[R3 + 1] = {};

  Key poll(unsigned now, const ButtonMasks &masks) {
    constexpr int delay = 20, interval = 4;
    unsigned pressed = now & ~previous;
    held = now && previous == now ? held + 1 : 0;
    previous = now;
    if (held >= delay && held % interval == 0) {
      for (Key key : {Up, Down, Left, Right, L1, R1, L2, R2, Square})
        pressed |= now & masks[key];
    }
    for (int i = Up; i <= R3; ++i)
      if (pressed & masks[i]) return static_cast<Key>(i);
    return None;
  }

  bool animate(unsigned now, const ButtonMasks &masks) {
    bool changed = false;
    for (Key key : {OK, Back, Square, Triangle, Start, Select, L1, R1}) {
      float target = (now & masks[key]) ? 1 : 0;
      float &amount = feedback[key];
      if (amount == target) continue;
      amount += (target - amount) * (target ? .55f : .35f);
      if (std::abs(target - amount) < .025f) amount = target;
      changed = true;
    }
    return changed;
  }
};

struct LogoPose {
  float yaw = 0, pitch = 0, roll = 0, depth = 0;

  bool update(const Sticks &sticks) {
    constexpr float pi = 3.141593f;
    bool changed = false;
    auto smooth = [&](float &angle, float target) {
      if (angle == target) return;
      angle = std::abs(target - angle) < .002f ? target : angle + (target - angle) * .22f;
      changed = true;
    };
    smooth(yaw, sticks.left.x * pi);
    smooth(pitch, -sticks.left.y * pi);
    smooth(roll, sticks.right.x * pi);
    smooth(depth, sticks.right.y * 1.2f);
    return changed;
  }
};

// The stick-motion Easter egg counts activity within a single view.
struct StickActivity {
  Sticks previous = {};
  int moving = 0, idle = 0;

  bool update(const Sticks &sticks) {
    float delta = std::abs(sticks.left.x - previous.left.x) + std::abs(sticks.left.y - previous.left.y)
                + std::abs(sticks.right.x - previous.right.x) + std::abs(sticks.right.y - previous.right.y);
    previous = sticks;
    if (delta >= 6.f / 110.f) ++moving;
    else if (moving && ++idle > 30) moving = idle = 0;
    return moving + idle >= 600;
  }
};
} // namespace r3
