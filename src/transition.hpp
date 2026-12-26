#pragma once
#include "platform.hpp"
#include <cmath>

namespace r3 {
class SceneHistory {
  Page page = Page::Default;
  Scene scene = Scene::List;
  string title;
  bool first = true;

public:
  bool enter(const View &view) {
    // Overlays keep the underlying page active for their entire lifetime.
    if (view.hasPopup() || view.scene == Scene::Exit) return false;
    // Cut into and out of notices and save dialogs. Remember the destination
    // so the next ordinary navigation still animates.
    auto cut = [](Page p) { return p == Page::SaveDialog || p == Page::Notice; };
    const bool skip = cut(page) || cut(view.page);
    // Each browser directory and standalone prompt has its own heading.
    const bool useTitle = view.page == Page::Browser || view.page == Page::Default;
    const bool changed = first ? view.scene != Scene::Main :
        page != view.page || scene != view.scene || (useTitle && title != view.title);
    page = view.page;
    scene = view.scene;
    if (useTitle) title = view.title;
    first = false;
    return changed && !skip;
  }
};

struct LogoFlip {
  static constexpr int steps = 8;
  static constexpr int half = steps / 2;
  int target = -1, previous = -1, frame = 0;
  float direction = 1;

  void select(int index, bool down) {
    if (index == target) return;
    previous = target;
    target = index;
    direction = down ? -1.f : 1.f;
    // When interrupted, go straight to the newest incoming face.
    if (target < 0 || previous < 0) frame = 0;
    else frame = frame ? half + 1 : 1;
  }

  bool advance() {
    if (!frame) return false;
    if (++frame == steps) frame = 0;
    return true;
  }

  bool outgoing() const { return frame && frame <= half; }
  float pitch() const {
    // Lua drew both faces edge-on at the handoff (frames 4 and 5).
    // The last frame is drawn at rest after advance() clears the counter.
    float turn = frame <= half ? float(frame) / half : float(frame - steps) / (half - 1);
    return direction * turn * 1.57079633f;
  }
};

struct ScenePoint { float x, y; };

// The UI occupies a plane centered at (320,224). Only one axis rotates at a time.
struct SceneMotion {
  float scaleX = 1, scaleY = 1, shift = 0, alpha = 1;
  float depthX = 0, depthY = 0;
  bool outgoing = false, reverse = false;
  float trail = 0;
  int frame = 0;

  bool rotating() const { return depthX != 0 || depthY != 0; }

  ScenePoint project(float x, float y) const {
    x -= 320;
    y -= 224;
    float perspective = 1 / (1 - depthX * x - depthY * y);
    return {320 + shift + x * scaleX * perspective, 224 + y * scaleY * perspective};
  }

  static SceneMotion flip(bool horizontal, bool back, float progress) {
    SceneMotion m;
    if (progress >= 1) return m;
    // Switch faces at 90 degrees, continuing in the same direction.
    m.outgoing = progress < .5f;
    float angle = (m.outgoing ? progress : progress - 1) * (back ? 3.14159265f : -3.14159265f);
    m.alpha = std::abs(std::cos(angle));
    // A fixed camera keeps every point along the hinge stationary. The
    // existing UI margins accommodate the near edge without zooming out.
    constexpr float focalLength = 5.f * 640;
    float depth = std::sin(angle) / focalLength;
    if (horizontal) {
      m.scaleX = m.alpha;
      m.depthX = depth;
    } else {
      m.scaleY = m.alpha;
      m.depthY = depth;
    }
    return m;
  }

  static SceneMotion whip(bool back, int index, int count) {
    SceneMotion m;
    m.reverse = back;
    m.frame = index;
    m.trail = 1 - float(index + 1) / count;
    float squared = m.trail * m.trail;
    m.shift = (back ? -1 : 1) * std::floor(640 * squared * squared + .5f);
    return m;
  }
};
} // namespace r3
