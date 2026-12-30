#include "ui.hpp"
#include "layout.hpp"
#include "transition.hpp"
#include "controls.hpp"
#include "button.hpp"
#include "textures.hpp"
#include "glyphs.hpp"
#include "devices/init.h"
#include "devices/pad.h"
#include <algorithm>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <iterator>
#include <malloc.h>
#include <kernel.h>
#include <timer.h>
#include <dmaKit.h>
#include <gsKit.h>
#include <ft2build.h>
#include FT_FREETYPE_H

#define ASSET(name) extern unsigned char name[]; extern unsigned int size_##name
ASSET(ui_font);
ASSET(lang_en);
ASSET(lang_es);
ASSET(lang_fr);
ASSET(lang_de);
ASSET(lang_pt);
ASSET(lang_pl);
#undef ASSET

namespace r3 {
string languageData(const string &code, bool firstLineOnly) {
  auto read = [firstLineOnly](const unsigned char *data, size_t size) {
    const auto *start = reinterpret_cast<const char *>(data);
    const auto *end = start + size;
    return string(start, firstLineOnly ? std::find(start, end, '\n') : end);
  };
#define LANG(id) if (code == #id) return read(lang_##id, size_lang_##id)
  LANG(en);
  LANG(es);
  LANG(fr);
  LANG(de);
  LANG(pt);
  LANG(pl);
  return {};
}

namespace {
GSGLOBAL *gs;
GSTEXTURE atlas, logos[8], buttons[16];
struct Glyph { int x, y, width, height, left, top, advance; };
Glyph glyphs[2][glyphCount];
ButtonState pad;
string transition;
SceneHistory history;
int frames;
MenuLayout layout;
bool swapButtons;
unsigned bg, fg, selected, muted, bar, buttonColors[4];
float opacity = 1;
SceneMotion motion;
LogoPose pose;
LogoFlip logoFlip;
ChannelHighlight channelHighlight;
TextTicker rowTicker, helpTicker;
float helpX = 0;

u64 rgba(unsigned rgb, float alpha) {
  return GS_SETREG_RGBA((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, int(alpha * 128));
}

void flip() {
  device_poll_poweroff();
  gsKit_queue_exec(gs);
  gsKit_finish();
  gsKit_sync_flip(gs);
}

void waitFrame() {
  device_poll_poweroff();
  gsKit_vsync_wait();
}

void screen(int mode) {
  gs->Mode = mode;
  gs->Width = 640;
  gs->Height = mode == GS_MODE_DTV_480P ? 480 : mode == GS_MODE_PAL ? 512 : 448;
  layout = MenuLayout(gs->Height);
  gs->Interlace = mode == GS_MODE_DTV_480P ? GS_NONINTERLACED : GS_INTERLACED;
  gs->Field = mode == GS_MODE_DTV_480P ? GS_FRAME : GS_FIELD;
  gs->PSM = GS_PSM_CT24;
  gs->PSMZ = GS_PSMZ_16S;
  gs->ZBuffering = GS_SETTING_OFF;
  gs->DoubleBuffering = GS_SETTING_ON;
  gs->PrimAlphaEnable = GS_SETTING_ON;
  gs->Dithering = GS_SETTING_OFF;
  gsKit_vram_clear(gs);
  gsKit_init_screen(gs);
  gsKit_mode_switch(gs, GS_ONESHOT);
  gsKit_set_primalpha(gs, GS_SETREG_ALPHA(0, 1, 0, 1, 0), 0);
  gsKit_set_clamp(gs, GS_CMODE_CLAMP);
  gsKit_set_texfilter(gs, GS_FILTER_LINEAR);
}

void upload(GSTEXTURE &tex, int w, int h, u32 *pixels) {
  tex = {};
  tex.Width = w;
  tex.Height = h;
  tex.PSM = GS_PSM_CT32;
  tex.Filter = GS_FILTER_LINEAR;
  tex.Mem = pixels;
  tex.Vram = gsKit_vram_alloc(gs, gsKit_texture_size(w, h, tex.PSM), GSKIT_ALLOC_USERBUFFER);
  if (tex.Vram != GSKIT_ALLOC_ERROR) gsKit_texture_upload(gs, &tex);
  else tex.Width = 0;
  tex.Mem = nullptr;
}

void upload(GSTEXTURE &tex, const textures::Texture &image) {
  upload(tex, image.width, image.height, image.pixels);
}

// Cache just the visible primitives for the outgoing face, independent of list size.
struct Primitive {
  GSTEXTURE *texture;
  float x, y, w, h;
  unsigned color;
  float alpha;
  float u = 0, v = 0, tw = 0, th = 0;
};
struct SceneFace {
  vector<Primitive> items;
  int background = -1;
  Hints hints;
  bool keyboard = false;
};
SceneFace face;
bool recording = false;

bool flipTransition() { return transition == "flip_horizontal" || transition == "flip_vertical"; }

void render(const Primitive &p) {
  if (recording) face.items.push_back(p);
  auto a = motion.project(p.x, p.y);
  auto d = motion.project(p.x + p.w, p.y + p.h);
  // GS samples at integer pixel centers. Align every texture, including the
  // controller art, so the first and last rows get equal coverage.
  float inset = p.texture ? .5f : 0.f;
  a.x -= inset;
  a.y += layout.offsetY - inset;
  d.x -= inset;
  d.y += layout.offsetY - inset;
  auto color = rgba(p.color, p.alpha * motion.alpha);
  if (!motion.rotating()) {
    if (p.texture) {
      gsKit_prim_sprite_texture(gs, p.texture, a.x, a.y, p.u, p.v, d.x, d.y,
                                p.u + p.tw, p.v + p.th, 1, color);
    } else {
      gsKit_prim_sprite(gs, a.x, a.y, d.x, d.y, 1, color);
    }
    return;
  }

  auto b = motion.project(p.x, p.y + p.h);
  auto c = motion.project(p.x + p.w, p.y);
  b.x -= inset;
  b.y += layout.offsetY - inset;
  c.x -= inset;
  c.y += layout.offsetY - inset;
  if (p.texture) {
    gsKit_prim_quad_texture(gs, p.texture, a.x, a.y, p.u, p.v, b.x, b.y, p.u, p.v + p.th,
                            c.x, c.y, p.u + p.tw, p.v, d.x, d.y, p.u + p.tw, p.v + p.th, 1, color);
  } else {
    gsKit_prim_quad(gs, a.x, a.y, b.x, b.y, c.x, c.y, d.x, d.y, 1, color);
  }
}

void box(int x, int y, int w, int h, unsigned color, float alpha = 1) {
  render({nullptr, float(x), float(y), float(w), float(h), color, opacity * alpha});
}

void sprite(GSTEXTURE &tex, float x, float y, float w, float h, unsigned color = 0x808080) {
  if (tex.Width) render({&tex, x, y, w, h, color, opacity, 0, 0, float(tex.Width), float(tex.Height)});
}

void buttonIcon(int id, float x, float y, ButtonTile tile, unsigned color = 0x808080) {
  auto &tex = buttons[id];
  float size = tile.size;
  if (tex.Width != 32 || tex.Height != 32) return sprite(tex, x, y, size, size, color);
  render({&tex, x, y, size, size, color, opacity, float(tile.x), float(tile.y), size, size});
}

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
  const u64 clock = GS_SETREG_RGBA(0xFF, 0x00, 0xFF, 0x80);
  const u64 one = GS_SETREG_RGBA(0x00, 0xFF, 0xFF, 0x80);
  const u64 zero = GS_SETREG_RGBA(0xFF, 0xFF, 0x00, 0x80);

  gsKit_clear(gs, GS_SETREG_RGBA(0, 0, 0, 128));
  int x = startX;
  for (uint8_t byte : packet) {
    for (int bit = 7; bit >= 0; --bit) {
      gsKit_prim_sprite(gs, x, y, x + 1, y + 2, 1, clock);
      gsKit_prim_sprite(gs, x + 1, y, x + 2, y + 2, 1, (byte & (1 << bit)) ? one : zero);
      x += 2;
    }
  }
  flip();
}


bool makeAtlas(const unsigned char *bytes, size_t length) {
  FT_Library library;
  FT_Face face;
  if (FT_Init_FreeType(&library)) return false;
  if (FT_New_Memory_Face(library, bytes, length, 0, &face)) {
    FT_Done_FreeType(library);
    return false;
  }
  constexpr int w = 512, h = 320;
  auto *pixels = static_cast<u32 *>(memalign(128, w * h * 4));
  bool ok = pixels != nullptr;
  if (ok) std::fill_n(pixels, w * h, 0x00808080);
  std::memset(glyphs, 0, sizeof(glyphs));
  int x = 1, y = 1, line = 0;
  for (int small = 0; ok && small < 2; ++small) {
    ok = !FT_Set_Pixel_Sizes(face, 0, small ? 12 : 18);
    for (int c = 32; ok && c < glyphCount; ++c) {
      unsigned code = glyphCode(c);
      if (!code || FT_Load_Char(face, code, FT_LOAD_RENDER)) continue;
      auto slot = face->glyph;
      const auto &b = slot->bitmap;
      if (x + int(b.width) >= w) {
        x = 1;
        y += line + 2;
        line = 0;
      }
      if (x + int(b.width) >= w || y + int(b.rows) >= h) {
        ok = false;
        break;
      }
      glyphs[small][c] = {x, y, int(b.width), int(b.rows), slot->bitmap_left, slot->bitmap_top, int(slot->advance.x >> 6)};
      for (unsigned r = 0; r < b.rows; ++r)
        for (unsigned col = 0; col < b.width; ++col) {
          unsigned alpha = (b.buffer[r * b.pitch + col] + 1) / 2;
          pixels[(y + r) * w + x + col] |= alpha << 24;
        }
      x += b.width + 2;
      line = std::max(line, int(b.rows));
    }
  }
  FT_Done_Face(face);
  FT_Done_FreeType(library);
  if (ok) upload(atlas, w, h, pixels);
  free(pixels);
  return ok;
}

const Glyph &nextGlyph(const string &s, size_t &i, bool small = false) {
  unsigned c = static_cast<unsigned char>(s[i++]);
  if (c >= 192) {
    c &= c < 224 ? 31 : c < 240 ? 15 : 7;
    while (i < s.size() && (s[i] & 0xc0) == 0x80) c = (c << 6) | (s[i++] & 63);
  }
  if (c == 7) c = 0x25a1; // The BEL byte is displayed as a hollow square.
  if (c >= 384) {
    auto match = std::find(std::begin(symbols), std::end(symbols), c);
    c = 384 + (match - std::begin(symbols));
  }
  return glyphs[small][c < glyphCount && glyphs[small][c].advance ? c : '?'];
}

float width(const string &s, bool small = false) {
  float w = 0;
  for (size_t i = 0; i < s.size();) w += nextGlyph(s, i, small).advance;
  return w;
}

void drawGlyph(const Glyph &g, float x, float y, unsigned color, float fit, bool small, float scale) {
  if (!g.width || !atlas.Width) return;
  float left = x + g.left * fit, top = y + ((small ? 11 : 16) - g.top) * scale;
  render({&atlas, left, top, g.width * fit, g.height * scale, color, opacity,
          float(g.x), float(g.y), float(g.width), float(g.height)});
}

void text(float x, float y, const string &s, unsigned color, float limit = 560, bool small = false, float scale = 1) {
  float fit = std::clamp(limit / std::max(width(s, small), 1.f), .7f, scale);
  float right = x + limit;
  for (size_t i = 0; i < s.size();) {
    auto &g = nextGlyph(s, i, small);
    if (x + g.advance * fit > right + .01f) break;
    drawGlyph(g, x, y, color, fit, small, scale);
    x += g.advance * fit;
  }
}

void hints(const Hints &h, bool keyboard) {
  constexpr int x[] = {40, 157, 275, 392, 510, 604};
  auto slot = [&](int col, int id, int y, const string &label) {
    constexpr Key keys[] = {OK, Back, Square, Triangle, Start, Select, L1, R1};
    float held = label.empty() ? 0 : pad.feedback[keys[id]];
    if (swapButtons && id < 2) id = 1 - id;
    opacity = label.empty() ? 13.f/128 : 1;
    unsigned light = unsigned(128 * (1 - .24f * held));
    int inset = held >= .5f ? 1 : 0;
    buttonIcon(id, x[col] + inset, y + inset, inset ? pressedIcon : hintIcon, light * 0x010101);
    opacity = 1;
    text(x[col] + 17, y - 1, label, id < 4 ? buttonColors[id] : fg, x[col+1] - x[col] - 21, true);
  };
  const int y = layout.buttonsY;
  slot(0, 0, y, h.cross);
  slot(1, 2, y, h.square);
  slot(2, 4, y, h.start);
  slot(3, 3, y, h.triangle);
  slot(4, 1, y, h.circle);
  if (keyboard) {
    slot(1, 6, y - 19, h.l1);
    slot(2, 5, y - 19, h.select);
    slot(3, 7, y - 19, h.r1);
  }
}

void keyboard(const View &view, int selection) {
  const auto &keys = view.keyboard;
  int columns = 0;
  for (int r = 0; r < 4; ++r) columns = std::max(columns, int(keys[r].size()) + (r == 3));
  const int left = 321 - columns * 17, span = columns * 34 - 2;
  text(left, 88, view.title, muted, span);
  string before = view.subtitle.substr(0, view.cursor);
  string after = view.subtitle.substr(view.cursor);
  size_t start = 0, end = 0;
  float w = width(before);
  while (w > span - 5 && start < before.size()) w -= nextGlyph(before, start).advance;
  float remaining = span - w - 4;
  while (end < after.size()) {
    size_t next = end;
    remaining -= nextGlyph(after, next).advance;
    if (remaining < 0) break;
    end = next;
  }
  text(left, 108, before.substr(start), 0xffffff, span);
  box(left + w + 1, 110, 2, 17, selected);
  text(left + w + 4, 108, after.substr(0, end), 0xffffff, span);
  for (int r = 0; r < int(keys.size()); ++r) {
    for (int c = 0; c < int(keys[r].size()); ++c) {
      int x = left + (c + (r == 3)) * 34, y = 171 + r * 26, keyWidth = 32;
      if (r == 4) {
        auto er = lower(keys[1]).find("er"), kl = lower(keys[2]).find("kl");
        if (er != string::npos && kl != string::npos && kl > er) {
          x = left + (er + 1) * 34;
          keyWidth = (kl - er + 1) * 34 - 2;
        } else {
          x = 247;
          keyWidth = 181;
        }
      }
      bool focus = r == selection && c == view.column;
      bool down = focus && !view.popup.glyphs && pad.feedback[OK] > .3f;
      if (down) {
        ++x;
        ++y;
        keyWidth -= 2;
      }
      int height = down ? 22 : 24;
      box(x, y, keyWidth, height, focus ? 0xb4a064 : 0x646464);
      box(x + 1, y + 1, keyWidth - 2, height - 2, down ? 0x363636 : focus ? 0x505050 : 0x383838);
      string ch(1, keys[r][c]);
      float scale = down ? .88f : 1.f;
      text(x + int((keyWidth - width(ch) * scale) / 2), y + 2, ch, focus ? 0xffdc64 : 0xffffff, keyWidth, false, scale);
    }
  }
}

void logo(int index) {
  if (index < 0) return;
  auto &tex = logos[logoFlip.outgoing() ? logoFlip.previous : index];
  if (!tex.Width) return;
  const float w = tex.Width == tex.Height ? 128 : 256, h = w * tex.Height / tex.Width;
  float saved = opacity;
  opacity *= .25f;
  // A menu flip temporarily overrides the sticks without resetting their position.
  const auto [yaw, pitch, roll, depth] = logoFlip.frame ? LogoPose{0, logoFlip.pitch()} : pose;
  if (yaw == 0 && pitch == 0 && roll == 0 && depth == 0) {
    sprite(tex, 320 - w/2, 224 - h/2, w, h);
  } else {
    // Subdivide for perspective interpolation on the GS.
    const float cp = std::cos(pitch), sp = std::sin(pitch);
    const float cy = std::cos(yaw), syaw = std::sin(yaw);
    const float cr = std::cos(roll), sr = std::sin(roll);
    struct Point { float x, y, u, v; };
    Point points[5][9];
    for (int r = 0; r <= 4; ++r) for (int c = 0; c <= 8; ++c) {
      float px = c/4.f - 1, py = (r/2.f - 1) * h/w;
      float z = px * syaw + depth * cy;
      float k = 1.5f * w / std::max(.2f, 3 - z * cp - py * sp);
      // Rotate around screen center after projection. Positive turns are clockwise on the GS.
      float x = k * (px * cy - depth * syaw), y = k * (py * cp - z * sp);
      points[r][c] = {319.5f + x * cr - y * sr, layout.offsetY + 223.5f + x * sr + y * cr,
                      c * tex.Width / 8.f, r * tex.Height / 4.f};
    }
    for (int r = 0; r < 4; ++r) for (int c = 0; c < 8; ++c) {
      auto a = points[r][c], b = points[r+1][c], d = points[r][c+1], e = points[r+1][c+1];
      gsKit_prim_quad_texture(gs, &tex, a.x,a.y,a.u,a.v, b.x,b.y,b.u,b.v,
                              d.x,d.y,d.u,d.v, e.x,e.y,e.u,e.v, 1, rgba(0x808080, opacity));
    }
  }
  opacity = saved;
}

void tickerText(float x, int y, const string &s, unsigned color, float limit,
                TextTicker *ticker, TextTicker::Timing timing, bool small = false,
                const vector<DimSpan> &dim = {}) {
  const float right = x + limit;
  size_t i = ticker ? ticker->first : 0, afterFirst = 0;
  auto span = dim.begin();
  while (i < s.size()) {
    while (span != dim.end() && span->end <= i) ++span;
    const unsigned ink = span != dim.end() && span->start <= i ? muted : color;
    const auto &g = nextGlyph(s, i, small);
    if (x + std::max(g.advance, g.left + g.width) > right) {
      if (ticker && afterFirst) ticker->schedule(afterFirst, true, timing);
      return;
    }
    if (!afterFirst) afterFirst = i;
    drawGlyph(g, x, y, ink, 1, small, 1);
    x += g.advance;
  }
  if (ticker) ticker->schedule(afterFirst, false, timing);
}

void description(View::RowHelp row) {
  if (!helpX) {
    // Once the text reaches the left margin, the rest cannot affect centering.
    float w = 0;
    for (size_t i = 0; i < row.help.size() && w < 484;) w += nextGlyph(row.help, i, true).advance;
    helpX = std::max(40.f, 282 - std::floor(w/2));
  }
  tickerText(helpX, layout.helperY, row.help, fg, 560, &helpTicker, TextTicker::help, true, row.dimHelp);
}

int drawListIcon(const string &name, int x, int y) {
  if (name.empty()) return x;
  static const Strings names = {"cross", "circle", "square", "triangle", "start", "select", "l1", "r1",
                                "l2", "r2", "l3", "r3", "up", "down", "left", "right"};
  auto icon = std::find(names.begin(), names.end(), name);
  if (icon == names.end()) return x;
  buttonIcon(icon - names.begin(), x, y + 3, listIcon);
  return x + listIcon.size + 8;
}

void colorValue(const Row &row, int y, int right) {
  box(359, y, 30, 20, 0xffffff);
  box(360, y + 1, 28, 18, row.swatch, std::min(1.f, row.swatchAlpha / 128.f));
  if (row.digit < 0) return;

  // Fit the entire "R000 G000 B000 [A000]" run with one horizontal scale.
  constexpr unsigned colors[] = {0xe64646, 0x50c850, 0x3c50aa, 0xd2d2d2};
  constexpr int start = 394, stride = 5;
  const float fit = std::min(1.f, (right - start - 2) / std::max(1.f, width(row.value)));
  const int block = row.digit / stride * stride;
  channelHighlight.slide(start + width(row.value.substr(0, block)) * fit - 2,
                         width(row.value.substr(block, stride - 1)) * fit + 4);
  box(std::round(channelHighlight.x), y - 2, std::round(channelHighlight.width), 22, 0x606060, 110.f / 128);
  float x = start;
  for (size_t i = 0; i < row.value.size();) {
    unsigned color = i % stride == 0 ? colors[i / stride] : int(i) == row.digit ? selected : fg;
    const auto &glyph = nextGlyph(row.value, i);
    drawGlyph(glyph, x, y, color, fit, false, 1);
    x += glyph.advance * fit;
  }
}

void menuRows(const View &view, int selection) {
  bool main = view.scene == Scene::Main || view.scene == Scene::Credits || view.scene == Scene::Exit;
  bool editor = view.scene == Scene::Editor;
  const int header = layout.headerY;
  if (main) {
    text(40, header, view.title, 0xffffff);
    text(600 - std::min(280.f, width(APP_VERSION)), header, APP_VERSION, muted, 280);
    text(40, header + 22, view.subtitle, muted);
  } else if (editor) text(40, header, view.subtitle, muted);
  else {
    const int x = drawListIcon(view.titleIcon, 40, header);
    text(x, header, view.title, 0xffffff, 600 - x);
    text(40, header + 22, view.subtitle, muted);
  }
  const int count = view.rows.size();
  const auto [top, step, visible, first] = layout.list(editor, count, selection);
  int left = editor ? 56 : 60, right = count > visible ? 584 : 600;
  for (int i = first; i < std::min(count, first + visible); ++i) {
    int y = top + (i - first) * step;
    const auto &row = view.rows[i];
    unsigned ink = row.disabled ? (i == selection ? bar : muted) : (i == selection ? selected : fg);
    const int x = drawListIcon(row.icon, left, y);
    TextTicker *active = i == selection && !view.hasPopup() ? &rowTicker : nullptr;
    auto title = [&](float space) {
      if (row.ticker == Ticker::Title) tickerText(x, y, row.title, ink, space, active, TextTicker::title);
      else text(x, y, row.title, ink, space);
    };
    if (row.inlineValue) {
      // Keep the argument count visible even when the path needs clipping.
      float space = std::max(0.f, right - x - width(row.value) - 6);
      title(space);
      float suffix = x + std::min(width(row.title), space) + 6;
      text(suffix, y, row.value, ink, right - suffix);
      continue;
    }
    title((row.value.empty() ? right : 350) - x);
    const unsigned valueInk = row.disabled || row.dimValue ? muted : fg;
    if (row.swatch >= 0) colorValue(row, y, right);
    else if (row.digit >= 0) {
      string before = row.value.substr(0, row.digit), digit = row.value.substr(row.digit, 1);
      int cursor = 360 + width(before), after = cursor + width(digit);
      text(360, y, before, fg);
      text(cursor, y, digit, selected);
      text(after, y, row.value.substr(row.digit + 1), fg, right - after);
    } else if (row.ticker == Ticker::Value) {
      tickerText(360, y, row.value, valueInk, right - 360, active, TextTicker::value);
    } else text(360, y, row.value, valueInk, right - 360);
  }
  if (count > visible) {
    int height = visible * step;
    int thumb = std::max(6, (height - 2) * visible / count);
    box(592, top, 8, height, muted);
    box(593, top + 1, 6, height - 2, bg);
    box(593, top + 1 + (height - 2 - thumb) * first / (count - visible), 6, thumb, fg);
  }
  if (count) description(view.helpFor(view.rows[selection]));
  if (view.scene == Scene::Exit) {
    int w = std::min(512.f, width(view.prompt));
    opacity *= 110.f/128;
    box(296 - w/2, 201, w + 48, 46, 0x282830);
    opacity *= 128.f/110;
    text(320 - w/2, 213, view.prompt, fg, w);
  }
}

void overlay(const View &view, float amount) {
  if (amount <= 0) return;
  const auto &panel = view.popup;
  const bool credits = view.scene == Scene::Credits;
  const int count = credits ? view.credits.size() : panel.rows.size();
  int visible = credits ? count : std::min(count, 8);
  int first = std::clamp(panel.selected - visible / 2, 0, count - visible);
  int x = credits || panel.anchor == Triangle ? 392 : panel.anchor == Square ? 157 : 40;
  int w = credits ? 200 : panel.glyphs ? 349 : 114;
  if (!credits && !panel.glyphs) {
    for (const auto &row : panel.rows) w = std::max(w, int(width(row.title, true)) + 32);
    w = std::min(w, 560);
  }
  x = std::min(x, 600 - w);
  int lines = panel.glyphs ? 8 : visible;
  int h = 12 + (lines + !panel.title.empty()) * 17;
  int y = layout.buttonsY - 4 - h + int((1 - amount) * 14 + .5f);
  opacity = amount * (120.f / 128);
  box(x, y, w, h, 0x282830);
  opacity = amount;
  if (count > visible) {
    int range = h - 10;
    int thumb = std::max(6, range * visible / count);
    box(x + w - 6, y + 5, 2, range, muted);
    box(x + w - 6, y + 5 + (range - thumb) * first / (count - visible), 2, thumb, fg);
  }
  y += 6;
  if (!panel.title.empty()) {
    text(x + 17, y, panel.title, 0xffffff, w - 25, true);
    y += 17;
  }
  for (int i = first; i < first + visible; ++i, y += 17) {
    if (credits) {
      const auto &line = view.credits[i];
      text(x + 17, y, line, starts(line, "-") ? fg : 0x365172, w - 25, true);
      continue;
    }
    const auto &row = panel.rows[i];
    unsigned color = row.disabled ? muted : i == panel.selected ? selected : fg;
    if (i == panel.selected) text(x + 5, y, ">", color, 11, true);
    if (panel.glyphs && !row.disabled) {
      text(x + 17, y, row.title, color, 40, true);
      text(x + 62, y, row.value, color, 32, true);
      text(x + 98, y, row.help, color, w - 110, true);
    } else text(x + 17, y, row.title, color, w - 27, true);
  }
  opacity = 1;
}

void whipOverlay(const SceneMotion &m) {
  int edge = int(m.shift) + (m.reverse ? 640 : 0);
  auto strip = [&](int x, int y, int w, int h, unsigned color, int alpha) {
    if (alpha > 0) gsKit_prim_sprite(gs, x, y, x + w, y + h, 1, rgba(color, alpha / 128.f));
  };
  int trail = int(640 * (.10f + .28f * m.trail));
  int band = trail / 10;
  for (int i = 0; i < 10; ++i) {
    int x = edge - (m.reverse ? trail : 0) + i * band;
    strip(x, 0, band, gs->Height, 0x1a1a20, int(82 * m.trail * (1 - i / 9.f) + .5f));
  }
  strip(edge - (m.reverse ? 3 : 0), 0, 3, gs->Height, 0xd0d0d8, int(106 * (.35f + .65f * m.trail) + .5f));
  int streak = int(trail * .72f);
  int ghost = streak + int(trail * .35f);
  int alpha = int(68 * m.trail + .5f);
  for (int y = (m.frame * 6) % 9; y < gs->Height; y += 9)
    strip(edge - (m.reverse ? streak : 0), y, streak, 1, 0xb4b4c0, alpha);
  for (int y = (m.frame * 3) % 13; y < gs->Height; y += 13)
    strip(edge - (m.reverse ? ghost : 0), y, ghost, 1, 0x808090, int(alpha * .45f + .5f));
}

void draw(const View &view, int selection, float amount = 1, SceneMotion effect = {}, bool remember = true) {
  gsKit_clear(gs, GS_SETREG_RGBA((bg >> 16) & 255, (bg >> 8) & 255, bg & 255, 128));
  logo(effect.outgoing ? face.background : view.background);
  motion = effect;
  recording = remember && flipTransition() && !motion.rotating();
  if (recording) {
    face.items.clear();
    face.background = view.background;
    face.hints = view.hints;
    face.keyboard = view.scene == Scene::Keyboard;
  }
  if (motion.outgoing) {
    for (const auto &primitive : face.items) render(primitive);
  } else if (view.scene == Scene::Keyboard) keyboard(view, selection);
  else if (view.scene == Scene::Loading) {
    auto centered = [](const string &s, int y, unsigned color, float scale) {
      text(320 - std::min(560.f, width(s) * scale) / 2, y, s, color, 560, false, scale);
    };
    if (view.subtitle.empty()) centered(view.title, 207, 0xffffff, 1);
    else {
      centered(view.title, 197, 0xffffff, 1.1f);
      centered(view.subtitle, 229, muted, .85f);
    }
  } else if (view.scene == Scene::Dialog) {
    int w = std::clamp(int(std::max(width(view.title), width(view.subtitle))) + 32, 220, 560);
    int h = view.subtitle.empty() ? 54 : 76;
    box(320 - w/2, 224 - h/2, w, h, 0x282830);
    text(320 - std::min(width(view.title), w-32.f)/2, 240 - h/2, view.title, fg, w-32);
    text(320 - std::min(width(view.subtitle), w-32.f)/2, 226, view.subtitle, fg, w-32);
  } else menuRows(view, selection);
  // The footer stays anchored while the scene transitions.
  recording = false;
  motion = {};
  opacity = 1;
  if (view.hasPopup()) overlay(view, amount);
  if (effect.outgoing) hints(face.hints, face.keyboard);
  else hints(view.popup.anchor == None ? view.hints : view.popup.hints, view.scene == Scene::Keyboard && !view.popup.glyphs);
  if (effect.trail > 0) whipOverlay(effect);
  flip();
}
constexpr int panelFrames = 6;

SceneMotion transitionFrame(int frame, int count, bool back) {
  const float t = float(frame + 1) / count;
  if (transition == "whip_pan") return SceneMotion::whip(back, frame, count);
  if (flipTransition()) {
    // Without a cached outgoing face, render just the incoming half of the turn.
    return SceneMotion::flip(transition == "flip_horizontal", back, face.items.empty() ? .5f + .5f * t : t);
  }
  SceneMotion effect;
  if (transition == "slide") effect.shift = (1 - t) * 240;
  else if (transition == "cross_dissolve") effect.alpha = t;
  else if (transition == "zoom") effect.scaleX = effect.scaleY = .5f + .5f * t;
  return effect;
}

void enterView(const View &view, int selection, Key lastKey, int panelFrame) {
  if (view.rows.empty() || view.rows[selection].swatch < 0 || view.rows[selection].digit < 0)
    channelHighlight = {};
  logoFlip.select(view.scene == Scene::Main ? view.background : -1, lastKey == Down);
  rowTicker = helpTicker = {};
  helpX = 0;
  const bool animate = history.enter(view) && transition != "cut";
  if (!animate) return draw(view, selection, float(panelFrame) / panelFrames);
  for (int frame = 0; frame < frames; ++frame)
    draw(view, selection, 1, transitionFrame(frame, frames, lastKey == Back));
}

ButtonMasks buttonMasks() {
  ButtonMasks masks = {0, PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_CROSS, PAD_CIRCLE,
    PAD_SQUARE, PAD_TRIANGLE, PAD_START, PAD_SELECT, PAD_L1, PAD_R1, PAD_L2, PAD_R2, PAD_L3, PAD_R3};
  if (swapButtons) std::swap(masks[OK], masks[Back]);
  return masks;
}

void holdScreen(u64 start, int milliseconds) {
  const u64 duration = MSec2TimerBusClock(milliseconds);
  while (GetTimerSystemTime() - start < duration) waitFrame();
}

void drawSplash(GSTEXTURE &title, GSTEXTURE &loading) {
  gsKit_clear(gs, GS_SETREG_RGBA(0, 0, 0, 128));
  sprite(title, 192, 66, 256, 256);
  sprite(loading, 270, 348, 100, 18);
  flip();
}

// Initialize the display only after the startup CNF is available. The first
// menu keeps the splash framebuffer setup and reuses its title texture.
bool prepareScreen(const Config &settings) {
  const bool startup = !gs;
  if (startup) {
    gs = gsKit_init_global();
    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC, D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);
  }
  static const int nativeMode = gsKit_check_rom();
  const string video = lower(settings.get("video_mode", "auto"));
  const int mode = video == "480p" ? GS_MODE_DTV_480P : video == "pal" ? GS_MODE_PAL :
                   video == "ntsc" ? GS_MODE_NTSC : nativeMode;
  if (!startup && gs->Mode == mode) return false;
  face.items.clear();
  screen(mode);
  // Present black from both buffers before showing anything in the new mode.
  for (int i = 0; i < 2; ++i) {
    gsKit_clear(gs, GS_SETREG_RGBA(0, 0, 0, 128));
    flip();
  }
  upload(logos[7], textures::title);
  if (startup) {
    GSTEXTURE loading = {};
    upload(loading, textures::loading);
    showRetroGemGameID(gs);
    // Show the Game ID for one frame, then finish the sync delay on black.
    const u64 syncStart = GetTimerSystemTime();
    gsKit_clear(gs, GS_SETREG_RGBA(0, 0, 0, 128));
    flip();
    constexpr int startupSyncMs = 1800;
    holdScreen(syncStart, startupSyncMs);
    drawSplash(logos[7], loading);
  }
  return true;
}

} // namespace

void configure(const Config &settings, const string &cwd) {
  swapButtons = truth(settings.get("swap_buttons"));
  auto color = [&](const string &key, unsigned fallback) {
    string value = settings.get(key);
    if (value.size() != 6 || value.find_first_not_of("0123456789ABCDEFabcdef") != string::npos) return fallback;
    return unsigned(std::strtoul(value.c_str(), nullptr, 16));
  };
  bg = color("background", 0);
  fg = color("unselected", 0xc8c8c8);
  selected = color("selected", 0x0072a0);
  muted = color("dim", 0x606060);
  bar = color("selected_dim", 0x003250);
  const char *names[] = {"cross", "circle", "square", "triangle"};
  for (int i = 0; i < 4; ++i) buttonColors[i] = color(names[i], 0x606060);
  transition = settings.get("scene_transition", "cut");
  frames = std::clamp(std::atoi(settings.get("scene_transition_frames", "10").c_str()), 1, 60);
  const bool startup = !gs;
  if (!prepareScreen(settings)) return;
  const u64 splashStart = GetTimerSystemTime();
  string font;
  if (readFile(cwd + "font.ttf", font, 2 * 1024 * 1024) != Read::Ok ||
      !makeAtlas(reinterpret_cast<const unsigned char *>(font.data()), font.size()))
    makeAtlas(ui_font, size_ui_font);
  const textures::Texture *const artwork[] = {
    &textures::logo_freemcboot, &textures::logo_freehdboot, &textures::logo_osdmenu,
    &textures::logo_hosdmenu, &textures::logo_osdmenu_mbr, &textures::logo_ps2bbl, &textures::logo_psxbbl
  };
  const textures::Texture *const icons[] = {
    &textures::cross, &textures::circle, &textures::square, &textures::triangle, &textures::start, &textures::select,
    &textures::L1, &textures::R1, &textures::L2, &textures::R2, &textures::L3, &textures::R3,
    &textures::up, &textures::down, &textures::left, &textures::right
  };
  static_assert(std::size(artwork) + 1 == std::size(logos)); // The splash uses the last slot.
  static_assert(std::size(icons) == std::size(buttons));
  for (size_t i = 0; i < std::size(artwork); ++i) upload(logos[i], *artwork[i]);
  for (size_t i = 0; i < std::size(icons); ++i) upload(buttons[i], *icons[i]);
  // Count font and texture loading toward the minimum time the logo is visible.
  constexpr int minimumSplashMs = 2000;
  if (startup) holdScreen(splashStart, minimumSplashMs);
}

void shutdownDisplay() {
  if (!gs) return;
  face = {};
  gsKit_vram_clear(gs);
  gsKit_deinit_global(gs);
  gs = nullptr;
}

void loading(const View &view) {
  draw(view, 0, 1, {}, false);
}

bool waitDeviceFrames(int count, bool allowBack) {
  const auto masks = buttonMasks();
  for (int i = 0; i < count; ++i) {
    waitFrame();
    if (pad.poll(pad_buttons(0, swapButtons), masks) == Back && allowBack) return false;
  }
  return true;
}

void showNotice(const View &view, int milliseconds) {
  enterView(view, 0, None, panelFrames);
  holdScreen(GetTimerSystemTime(), milliseconds);
  // A button held during the notice must not trigger the next menu.
  pad = {};
  pad.previous = pad_buttons(0, swapButtons);
}

Key UI::waitKey(const View &view, int selection) {
  static Key lastKey = None;
  static bool panelOpen = false;
  static bool eggShown = false;
  int panelFrame = view.hasPopup() && !panelOpen ? 1 : panelFrames;
  panelOpen = view.hasPopup();
  enterView(view, selection, lastKey, panelFrame);

  const auto masks = buttonMasks();
  StickActivity activity;
  bool flipped = true;
  for (;;) {
    // draw() already waits for a vertical sync when it flips the buffers.
    if (!flipped) waitFrame();
    Sticks sticks = {};
    unsigned now = pad_buttons(0, swapButtons, &sticks);
    Key key = pad.poll(now, masks);
    // Hand off a new main-menu selection before spending a refresh on the old logo.
    if (view.scene == Scene::Main && (key == Up || key == Down)) {
      lastKey = key;
      return key;
    }

    bool redraw = pad.animate(now, masks) || channelHighlight.moving;
    if (panelFrame < panelFrames) {
      ++panelFrame;
      redraw = true;
    }
    if (view.background >= 0) {
      redraw |= pose.update(sticks);
      redraw |= logoFlip.advance();
    }
    redraw |= rowTicker.advance();
    redraw |= helpTicker.advance();
    if (redraw) draw(view, selection, float(panelFrame) / panelFrames);
    flipped = redraw;

    if (!eggShown && activity.update(sticks)) {
      eggShown = true;
      View egg{t("main.egg_title"), t("main.egg_hint"), {t("main.egg_end")}, {{}, {}, {}, {}, label("back")}};
      const auto previous = history;
      while (waitKey(egg, 0) != Back) {}
      panelOpen = view.hasPopup();
      if (panelOpen || view.scene == Scene::Exit) history = previous;
      enterView(view, selection, Back, panelFrame);
      flipped = true;
      continue;
    }
    if (key == None) continue;
    lastKey = key;
    if (key == Square && !view.hasPopup() && !view.rows.empty() && view.rows[selection].testTransition)
      history = {}; // Replay the configured entrance effect on the same settings screen.
    if (view.closesPopup(key)) {
      for (int frame = panelFrame - 1; frame >= 0; --frame)
        draw(view, selection, float(frame) / panelFrames);
      panelOpen = false;
    }
    return key;
  }
}
} // namespace r3
