// Button prompts in the player's controller style. The game draws its A/X/Y/B prompts two ways
// (INPUT3 report): as font glyphs, in the last row of the font pages "fonts/360/simple.png"
// (bootstrap.bld, 512x512) and "fonts/360/contemp.png" (global.bld, 1024x1024), both DXT5; and as
// one 128x128 DXT1 sprite per button for the HUD prompts ("Mash!" at a chest), stored upside down.
// All are Xbox 360 tiled. This rewrites them in guest memory with art made here from the game's own
// orbs: PlayStation symbols on a dark orb, or Nintendo's letters on a grey orb. No art ships.

#include <SDL3/SDL_gamepad.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include <rex/cvar.h>
#include <rex/graphics/pipeline/texture/util.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>
#include <rex/thread/mutex.h>

#include "game_ui/game_ui.h"

REXCVAR_DEFINE_STRING(button_prompts, "auto", "Input",
                      "Button icons in menus and hints: auto (match the connected controller), xbox, "
                      "playstation or nintendo.");

namespace giantsrecomp::game_ui {
namespace {

using rex::memory::load_and_swap;
using Clock = std::chrono::steady_clock;

constexpr uint32_t kVtTexture = 0x82110168;  // texture object; its GPU fetch constant is at +0x24
constexpr uint32_t kFormatDxt1 = 0x12, kFormatDxt5 = 0x14;
constexpr uint32_t kHeapStart = 0xA0000000, kHeapEnd = 0xC0000000;
constexpr double kSweepBytesPerSecond = 128.0 * 1024 * 1024;  // a pass over the 512 MB heap every 4 s, ~3% of a core

enum class Style { kXbox, kPlayStation, kNintendo };
enum Button { kA, kX, kY, kB };  // the font row's order

struct Rgba {
  float r, g, b, a;
};

// --- DXT1/DXT5 blocks (the 360 stores each 16-bit word byte-swapped) ---

Rgba Rgb565(uint16_t c) {
  return {((c >> 11) & 31) * 255.0f / 31, ((c >> 5) & 63) * 255.0f / 63, (c & 31) * 255.0f / 31, 255};
}
Rgba Mix(const Rgba& a, const Rgba& b, float t) {
  return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}
float Luma(const Rgba& p) { return 0.299f * p.r + 0.587f * p.g + 0.114f * p.b; }

// The colour half of a block, 8 bytes in little-endian order. Opaque only: these icons have no holes.
void DecodeColour(const uint8_t* b, Rgba out[16]) {
  const uint16_t e0 = uint16_t(b[0] | b[1] << 8), e1 = uint16_t(b[2] | b[3] << 8);
  const Rgba c0 = Rgb565(e0), c1 = Rgb565(e1);
  const Rgba pal[4] = {c0, c1, e0 > e1 ? Mix(c0, c1, 1.0f / 3) : Mix(c0, c1, 0.5f),
                       e0 > e1 ? Mix(c0, c1, 2.0f / 3) : Rgba{0, 0, 0, 0}};
  const uint32_t bits = b[4] | b[5] << 8 | b[6] << 16 | uint32_t(b[7]) << 24;
  for (int i = 0; i < 16; ++i) out[i] = pal[(bits >> (2 * i)) & 3];
}

// Bounding-box encoder: plenty for flat-shaded icons.
void EncodeColour(const Rgba in[16], uint8_t* b) {
  float lo[3] = {255, 255, 255}, hi[3] = {0, 0, 0};
  for (int i = 0; i < 16; ++i) {
    const float c[3] = {in[i].r, in[i].g, in[i].b};
    for (int k = 0; k < 3; ++k) lo[k] = std::fmin(lo[k], c[k]), hi[k] = std::fmax(hi[k], c[k]);
  }
  auto to565 = [](const float c[3]) {
    return uint16_t(int(std::lround(c[0] * 31 / 255)) << 11 | int(std::lround(c[1] * 63 / 255)) << 5 |
                    int(std::lround(c[2] * 31 / 255)));
  };
  uint16_t e0 = to565(hi), e1 = to565(lo);
  if (e0 < e1) std::swap(e0, e1);  // e0 > e1 keeps the 4-colour mode
  uint32_t bits = 0;
  if (e0 != e1) {
    const Rgba c0 = Rgb565(e0), c1 = Rgb565(e1);
    const Rgba p[4] = {c0, c1, Mix(c0, c1, 1.0f / 3), Mix(c0, c1, 2.0f / 3)};
    for (int i = 0; i < 16; ++i) {
      int best = 0;
      float best_d = 1e30f;
      for (int k = 0; k < 4; ++k) {
        const float d = (in[i].r - p[k].r) * (in[i].r - p[k].r) + (in[i].g - p[k].g) * (in[i].g - p[k].g) +
                        (in[i].b - p[k].b) * (in[i].b - p[k].b);
        if (d < best_d) best_d = d, best = k;
      }
      bits |= uint32_t(best) << (2 * i);
    }
  }
  b[0] = uint8_t(e0), b[1] = uint8_t(e0 >> 8), b[2] = uint8_t(e1), b[3] = uint8_t(e1 >> 8);
  for (int i = 0; i < 4; ++i) b[4 + i] = uint8_t(bits >> (8 * i));
}

void DecodeBlock(const uint8_t* src, bool dxt5, Rgba out[16]) {
  uint8_t b[16];
  const int size = dxt5 ? 16 : 8;
  for (int i = 0; i < size; i += 2) b[i] = src[i + 1], b[i + 1] = src[i];
  DecodeColour(dxt5 ? b + 8 : b, out);
  if (!dxt5) return;
  float alpha[8] = {float(b[0]), float(b[1])};
  for (int i = 1; i < 7; ++i) {
    alpha[i + 1] = b[0] > b[1] ? (b[0] * (7 - i) + b[1] * i) / 7.0f
                   : i < 5     ? (b[0] * (5 - i) + b[1] * i) / 5.0f
                               : (i == 5 ? 0.0f : 255.0f);
  }
  uint64_t abits = 0;
  for (int i = 0; i < 6; ++i) abits |= uint64_t(b[2 + i]) << (8 * i);
  for (int i = 0; i < 16; ++i) out[i].a = alpha[(abits >> (3 * i)) & 7];
}

void EncodeBlock(const Rgba in[16], bool dxt5, uint8_t* dst) {
  uint8_t b[16] = {};
  EncodeColour(in, dxt5 ? b + 8 : b);
  if (dxt5) {
    float amin = 255, amax = 0;
    for (int i = 0; i < 16; ++i) amin = std::fmin(amin, in[i].a), amax = std::fmax(amax, in[i].a);
    const uint8_t a0 = uint8_t(std::lround(amax)), a1 = uint8_t(std::lround(amin));
    b[0] = a0, b[1] = a1;
    uint64_t abits = 0;
    if (a0 > a1) {
      for (int i = 0; i < 16; ++i) {
        const int step = int(std::lround((a0 - in[i].a) * 7.0f / (a0 - a1)));  // 0 = a0 .. 7 = a1
        abits |= uint64_t(step == 0 ? 0 : step == 7 ? 1 : step + 1) << (3 * i);
      }
    }
    for (int i = 0; i < 6; ++i) b[2 + i] = uint8_t(abits >> (8 * i));
  }
  for (int i = 0; i < (dxt5 ? 16 : 8); i += 2) dst[i] = b[i + 1], dst[i + 1] = b[i];
}

// --- a rectangle of a tiled texture, as raw blocks and as pixels ---

struct Rect {
  uint32_t data = 0, size = 0;  // guest address, width and height in pixels (square textures)
  bool dxt5 = false;
  int bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;  // in 4x4 blocks
  int BlockBytes() const { return dxt5 ? 16 : 8; }
};

uint8_t* Base() { return rex::system::kernel_state()->memory()->virtual_membase(); }
uint32_t U32(uint32_t a) { return load_and_swap<uint32_t>(Base() + a); }

uint8_t* BlockPtr(const Rect& r, int bx, int by) {
  return Base() + r.data +
         uint32_t(rex::graphics::texture_util::GetTiledOffset2D(bx, by, r.size / 4, r.dxt5 ? 4 : 3));
}

std::vector<uint8_t> ReadBlocks(const Rect& r) {
  std::vector<uint8_t> out;
  for (int by = r.by0; by < r.by1; ++by) {
    for (int bx = r.bx0; bx < r.bx1; ++bx) out.insert(out.end(), BlockPtr(r, bx, by), BlockPtr(r, bx, by) + r.BlockBytes());
  }
  return out;
}

void WriteBlocks(const Rect& r, const std::vector<uint8_t>& blocks) {
  // Host stores through the physical views no longer fault (SDK 7a230c0), so tell the texture cache
  // about the whole texture ourselves; it reloads it at its next use.
  const uint32_t bytes = (r.size / 4) * (r.size / 4) * uint32_t(r.BlockBytes());
  rex::system::kernel_state()->memory()->TriggerPhysicalMemoryCallbacks(
      rex::thread::global_critical_region::AcquireDirect(), r.data, bytes, true, false);
  size_t i = 0;
  for (int by = r.by0; by < r.by1; ++by) {
    for (int bx = r.bx0; bx < r.bx1; ++bx, i += r.BlockBytes()) {
      std::memcpy(BlockPtr(r, bx, by), &blocks[i], r.BlockBytes());
    }
  }
}

struct Pixels {
  Rect rect;
  int w = 0;
  std::vector<Rgba> px;
  Rgba& at(int x, int y) { return px[size_t(y - rect.by0 * 4) * w + (x - rect.bx0 * 4)]; }
};

Pixels Decode(const Rect& r, const std::vector<uint8_t>& blocks) {
  Pixels p{r, (r.bx1 - r.bx0) * 4, {}};
  p.px.resize(size_t(p.w) * (r.by1 - r.by0) * 4);
  size_t i = 0;
  for (int by = r.by0; by < r.by1; ++by) {
    for (int bx = r.bx0; bx < r.bx1; ++bx, i += r.BlockBytes()) {
      Rgba b[16];
      DecodeBlock(&blocks[i], r.dxt5, b);
      for (int k = 0; k < 16; ++k) p.at(bx * 4 + k % 4, by * 4 + k / 4) = b[k];
    }
  }
  return p;
}

std::vector<uint8_t> Encode(Pixels& p) {
  const Rect& r = p.rect;
  std::vector<uint8_t> out;
  for (int by = r.by0; by < r.by1; ++by) {
    for (int bx = r.bx0; bx < r.bx1; ++bx) {
      Rgba b[16];
      for (int k = 0; k < 16; ++k) b[k] = p.at(bx * 4 + k % 4, by * 4 + k / 4);
      out.resize(out.size() + r.BlockBytes());
      EncodeBlock(b, r.dxt5, &out[out.size() - r.BlockBytes()]);
    }
  }
  return out;
}

// --- the art ---

struct Orb {
  float cx, cy, radius;
  bool flipped;  // stored upside down
};

float SegmentDistance(float px, float py, float ax, float ay, float bx, float by) {
  const float vx = bx - ax, vy = by - ay;
  const float t = std::fmax(0.0f, std::fmin(1.0f, ((px - ax) * vx + (py - ay) * vy) / (vx * vx + vy * vy)));
  return std::hypot(px - ax - t * vx, py - ay - t * vy);
}

// Distance from (u, v), in orb radii from its centre with v down on screen, to the PlayStation
// symbol's stroke centre line.
float SymbolDistance(int button, float u, float v) {
  switch (button) {
    case kA:  // cross
      return std::fmin(SegmentDistance(u, v, -0.42f, -0.42f, 0.42f, 0.42f),
                       SegmentDistance(u, v, -0.42f, 0.42f, 0.42f, -0.42f));
    case kX:  // square
      return std::fabs(std::fmax(std::fabs(u), std::fabs(v)) - 0.38f);
    case kY: {  // triangle
      const float t[3][2] = {{0.0f, -0.48f}, {0.47f, 0.34f}, {-0.47f, 0.34f}};
      float d = 1e9f;
      for (int i = 0; i < 3; ++i) d = std::fmin(d, SegmentDistance(u, v, t[i][0], t[i][1], t[(i + 1) % 3][0], t[(i + 1) % 3][1]));
      return d;
    }
    default:  // B: circle
      return std::fabs(std::hypot(u, v) - 0.44f);
  }
}

constexpr Rgba kSymbolColour[4] = {{125, 165, 235, 255}, {225, 125, 200, 255}, {85, 205, 170, 255}, {235, 95, 95, 255}};

// Whether a pixel of the source orb belongs to its letter: the letter is brighter than the body.
using LetterTest = bool (*)(const Rgba& p, float body);

// The orb's body brightness per line, from its non-letter pixels.
std::vector<float> BodyRows(Pixels& src, const Orb& o, LetterTest is_letter) {
  const int r = int(std::ceil(o.radius));
  std::vector<float> body(size_t(2 * r + 1), -1.0f);
  for (int j = -r; j <= r; ++j) {
    std::vector<float> l;
    for (int i = -r; i <= r; ++i) {
      if (std::hypot(i, j) <= o.radius * 0.8f) l.push_back(Luma(src.at(int(o.cx + i), int(o.cy + j))));
    }
    if (l.empty()) continue;
    std::sort(l.begin(), l.end());
    const float dark = l[l.size() * 3 / 10];  // the letter is the bright minority of a line
    float sum = 0;
    int n = 0;
    for (int i = -r; i <= r; ++i) {
      if (std::hypot(i, j) > o.radius * 0.8f) continue;
      const Rgba& p = src.at(int(o.cx + i), int(o.cy + j));
      if (!is_letter(p, dark)) sum += Luma(p), ++n;
    }
    if (n) body[size_t(j + r)] = sum / n;
  }
  for (size_t j = 1; j < body.size(); ++j) if (body[j] < 0) body[j] = body[j - 1];
  for (size_t j = body.size() - 1; j-- > 0;) if (body[j] < 0) body[j] = body[j + 1];
  return body;
}

// Paints one orb: the rim of the source orb in grey, the body as grey shading without the letter,
// then either the PlayStation symbol or (`letter` set) a letter mask in light grey.
template <typename LetterCover>
void PaintOrb(Pixels& out, Pixels& src, const Orb& o, LetterTest is_letter, float shade, int symbol,
              LetterCover letter) {
  const std::vector<float> body = BodyRows(src, o, is_letter);
  const int r = int(std::ceil(o.radius));
  const float rim = std::fmax(3.0f, o.radius * 0.1f);
  for (int j = -r; j <= r; ++j) {
    for (int i = -r; i <= r; ++i) {
      const int x = int(o.cx + i), y = int(o.cy + j);
      if (std::hypot(i, j) > o.radius + 1) continue;
      const Rgba& p = src.at(x, y);
      const float l = (std::hypot(i, j) > o.radius - rim ? Luma(p) : body[size_t(j + r)]) * shade;
      Rgba c{l, l, l * 1.05f, p.a};
      float cover = 0;
      Rgba ink{215, 215, 215, 255};
      if (symbol >= 0) {
        ink = kSymbolColour[symbol];
        for (int sy = 0; sy < 4; ++sy) {
          for (int sx = 0; sx < 4; ++sx) {
            const float u = (i + (sx + 0.5f) / 4 - 0.5f) / o.radius;
            const float v = (j + (sy + 0.5f) / 4 - 0.5f) / o.radius * (o.flipped ? -1.0f : 1.0f);
            cover += SymbolDistance(symbol, u, v) < 0.085f ? 1.0f / 16 : 0.0f;
          }
        }
      } else {
        cover = letter(float(i) / o.radius, float(j) / o.radius * (o.flipped ? -1.0f : 1.0f));
      }
      out.at(x, y) = {c.r + (ink.r - c.r) * cover, c.g + (ink.g - c.g) * cover, c.b + (ink.b - c.b) * cover, c.a};
    }
  }
}

// Font orbs: a saturated body with a grey letter.
bool FontLetter(const Rgba& p, float) {
  return std::fmax(p.r, std::fmax(p.g, p.b)) - std::fmin(p.r, std::fmin(p.g, p.b)) < 30 && p.a > 100;
}
// Sprite orbs: a letter of the body's hue, much brighter.
bool SpriteLetter(const Rgba& p, float dark) { return Luma(p) > dark * 1.5f + 10; }

// --- font pages ---

// A page's button row: the A, X, Y and B orbs (measured on the disc's pages, INPUT3) and the
// 4x4 blocks that hold them.
struct PageDef {
  uint32_t size;
  float cx[4], cy, radius;
  int bx0, by0, bx1, by1;
};
constexpr PageDef kPages[] = {
    {512, {23.5f, 68.5f, 116.5f, 171.5f}, 471.5f, 21.0f, 0, 112, 49, 124},
    {1024, {72.5f, 159.5f, 251.5f, 353.5f}, 956.5f, 42.0f, 7, 228, 100, 250},
};
constexpr size_t kLetterPage = 1;  // the big page's letters make the Nintendo sprites

Orb FontOrb(const PageDef& d, int button) { return {d.cx[button], d.cy, d.radius, false}; }

// The letter of `button` on the big page, as a mask: pixels brighter than the darker part of their
// line, or much greyer than it (the yellow Y orb is as bright as its letter).
struct FontLetterMask {
  int r = 0;
  std::vector<uint8_t> m;
  FontLetterMask(Pixels& page, int button) {
    const PageDef& d = kPages[kLetterPage];
    r = int(std::ceil(d.radius));
    m.assign(size_t(2 * r + 1) * (2 * r + 1), 0);
    auto sat = [](const Rgba& p) { return std::fmax(p.r, std::fmax(p.g, p.b)) - std::fmin(p.r, std::fmin(p.g, p.b)); };
    for (int j = -r; j <= r; ++j) {
      std::vector<float> l, s;
      for (int i = -r; i <= r; ++i) {
        if (std::hypot(i, j) > d.radius * 0.8f) continue;
        const Rgba& p = page.at(int(d.cx[button]) + i, int(d.cy) + j);
        l.push_back(Luma(p)), s.push_back(sat(p));
      }
      if (l.empty()) continue;
      std::sort(l.begin(), l.end()), std::sort(s.begin(), s.end());
      const float dark = l[l.size() * 3 / 10], grey = s[s.size() * 7 / 10] * 0.6f;
      for (int i = -r; i <= r; ++i) {
        if (std::hypot(i, j) > d.radius * 0.8f) continue;
        const Rgba& p = page.at(int(d.cx[button]) + i, int(d.cy) + j);
        m[size_t(j + r) * (2 * r + 1) + (i + r)] = Luma(p) > dark * 1.3f + 8 || sat(p) < grey;
      }
    }
  }
  // Coverage at (u, v) in orb radii (v down), from 4 samples.
  float operator()(float u, float v) const {
    const float radius = kPages[kLetterPage].radius;
    float cover = 0;
    for (int k = 0; k < 4; ++k) {
      const int x = int(std::lround((u + (k % 2 - 0.5f) * 0.02f) * radius)) + r;
      const int y = int(std::lround((v + (k / 2 - 0.5f) * 0.02f) * radius)) + r;
      if (x >= 0 && y >= 0 && x <= 2 * r && y <= 2 * r && m[size_t(y) * (2 * r + 1) + x]) cover += 0.25f;
    }
    return cover;
  }
};

struct Tracked {
  uint32_t object = 0;
  Rect rect;
  int button = -1;                // sprites only: which button the sprite shows
  std::vector<uint8_t> original;  // the blocks as loaded
  std::vector<uint8_t> written;   // what we last wrote (empty: the original is in place)
  Style style = Style::kXbox;     // what it shows
};

struct State {
  std::array<Tracked, 2> pages;
  std::vector<Tracked> sprites;
  uint32_t sweep = kHeapStart;
  Clock::duration sweep_time{};
  Clock::time_point last_sweep{};
  bool sweep_logged = false;
  Clock::time_point last_check{};
} s;

// The fetch constant's texture, if the object is a tiled square texture of this format and size.
bool TextureAt(uint32_t object, uint32_t format, uint32_t size, uint32_t* data) {
  if (U32(object) != kVtTexture) return false;
  const uint32_t f0 = U32(object + 0x24), f1 = U32(object + 0x28), f2 = U32(object + 0x2C);
  if (!(f0 >> 31) || (f1 & 0x3F) != format) return false;
  if ((f2 & 0x1FFF) + 1 != size || ((f2 >> 13) & 0x1FFF) + 1 != size) return false;
  *data = kHeapStart | (f1 & 0x1FFFF000u);
  return true;
}

Rect PageRect(const PageDef& d, uint32_t data) { return {data, d.size, true, d.bx0, d.by0, d.bx1, d.by1}; }

// Mean colour of an orb's opaque pixels.
Rgba OrbColour(Pixels& p, const Orb& o, float min_alpha) {
  float r = 0, g = 0, b = 0, n = 0;
  for (int y = int(o.cy - o.radius); y <= int(o.cy + o.radius); ++y) {
    for (int x = int(o.cx - o.radius); x <= int(o.cx + o.radius); ++x) {
      if (std::hypot(x - o.cx, y - o.cy) > o.radius * 0.9f) continue;
      const Rgba& q = p.at(x, y);
      if (q.a >= min_alpha) r += q.r, g += q.g, b += q.b, ++n;
    }
  }
  return n ? Rgba{r / n, g / n, b / n, n} : Rgba{0, 0, 0, 0};
}

// Whether a page's orbs have the Xbox colours: green A, blue X, yellow Y, red B.
bool IsButtonRow(Pixels& p, const PageDef& d) {
  for (int o = 0; o < 4; ++o) {
    const Rgba c = OrbColour(p, FontOrb(d, o), 200);
    if (c.a < 2.0f * d.radius * d.radius) return false;  // a full orb covers ~2.5 r^2 inside 0.9 r
    const bool ok = o == kA ? c.g > c.r + 15 && c.g > c.b + 10
                    : o == kX ? c.b > c.r + 20
                    : o == kY ? c.r > c.b + 40 && c.g > c.b + 40
                              : c.r > c.g + 20;
    if (!ok) return false;
  }
  return true;
}

// --- HUD sprites: 128x128 DXT1, an orb on black (measured: x 4..126, y 2..124 for A and Y) ---

constexpr uint32_t kSpriteSize = 128;
constexpr Orb kSpriteOrb{65.0f, 63.0f, 61.0f, true};

// The button a sprite shows, by its orb's colour, or -1. Assumed for B and X (not loaded in Level 213).
int SpriteButton(Pixels& p) {
  for (const auto& [x, y] : {std::pair{1, 1}, {126, 1}, {1, 126}, {126, 126}}) {
    if (Luma(p.at(x, y)) > 12) return -1;  // the corners are black
  }
  const Rgba c = OrbColour(p, kSpriteOrb, 0);
  if (Luma(c) < 40) return -1;
  if (c.g > c.r + 30 && c.g > c.b + 30) return kA;
  if (c.b > c.r + 30 && c.b > c.g) return kX;
  if (c.r > 2 * c.g && c.r > c.b + 60) return kB;
  if (c.r > c.b + 60 && c.g > c.b + 40) return kY;
  return -1;
}

// --- choosing the style ---

Style ControllerStyle() {
  int count = 0;
  SDL_JoystickID* ids = SDL_GetGamepads(&count);
  Style style = Style::kXbox;
  if (ids && count > 0) {
    switch (SDL_GetGamepadTypeForID(ids[0])) {
      case SDL_GAMEPAD_TYPE_PS3:
      case SDL_GAMEPAD_TYPE_PS4:
      case SDL_GAMEPAD_TYPE_PS5:
        style = Style::kPlayStation;
        break;
      case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
      case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
      case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
      case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        style = Style::kNintendo;
        break;
      default:
        break;
    }
  }
  SDL_free(ids);
  return style;
}

Style WantedStyle() {
  const std::string v = REXCVAR_GET(button_prompts);
  if (v == "xbox") return Style::kXbox;
  if (v == "playstation") return Style::kPlayStation;
  if (v == "nintendo") return Style::kNintendo;
  return ControllerStyle();
}

const char* StyleName(Style s) {
  return s == Style::kXbox ? "xbox" : s == Style::kPlayStation ? "playstation" : "nintendo";
}

// --- applying it ---

// The pixels of the big page's original row, for the Nintendo sprites' letters; empty if not found yet.
Pixels LetterPage() {
  const Tracked& t = s.pages[kLetterPage];
  return t.object ? Decode(t.rect, t.original) : Pixels{};
}

std::vector<uint8_t> Restyled(Tracked& t, Style style, bool is_page, size_t page, Pixels& letters) {
  Pixels src = Decode(t.rect, t.original), out = src;
  const auto none = [](float, float) { return 0.0f; };
  if (is_page) {
    const PageDef& d = kPages[page];
    for (int b = 0; b < 4; ++b) {
      if (style == Style::kPlayStation) {
        PaintOrb(out, src, FontOrb(d, b), FontLetter, 0.75f, b, none);
      } else {
        // Nintendo: the Switch's labels sit swapped against the Xbox's (A<->B, X<->Y).
        const int from = b ^ 3;
        const int dx = int(d.cx[from] - d.cx[b]), r = int(std::ceil(d.radius));
        for (int j = -r; j <= r; ++j) {
          for (int i = -r; i <= r; ++i) {
            const Rgba& p = src.at(int(d.cx[b]) + i + dx, int(d.cy) + j);
            const float l = Luma(p) * 1.1f;
            out.at(int(d.cx[b]) + i, int(d.cy) + j) = {l, l, l, p.a};
          }
        }
      }
    }
  } else if (style == Style::kPlayStation) {
    PaintOrb(out, src, kSpriteOrb, SpriteLetter, 0.55f, t.button, none);
  } else {
    PaintOrb(out, src, kSpriteOrb, SpriteLetter, 0.6f, -1, FontLetterMask(letters, t.button ^ 3));
  }
  return Encode(out);
}

// Brings one tracked texture to the wanted style. Returns false when it was unloaded.
bool Apply(Tracked& t, Style want, bool is_page, size_t page, Pixels& letters) {
  // A texture we restyled that no longer holds our blocks was reloaded by the game: new originals.
  const bool reloaded = !t.written.empty() && ReadBlocks(t.rect) != t.written;
  if (want == t.style && !reloaded) return true;
  if (reloaded) t.original = ReadBlocks(t.rect);
  if (want == Style::kXbox) {
    if (!reloaded) WriteBlocks(t.rect, t.original);
    t.written.clear();
  } else {
    if (!is_page && want == Style::kNintendo && letters.px.empty()) return true;  // wait for the big page
    t.written = Restyled(t, want, is_page, page, letters);
    WriteBlocks(t.rect, t.written);
  }
  t.style = want;
  REXLOG_INFO("button_glyphs: {} {:08X} set to {}", is_page ? "font page" : "sprite", t.rect.data, StyleName(want));
  return true;
}

bool StillThere(const Tracked& t, uint32_t format) {
  uint32_t data = 0;
  return TextureAt(t.object, format, t.rect.size, &data) && data == t.rect.data;
}

// Looks at the next stretch of the heap for the font pages and button sprites.
void Sweep() {
  auto* mem = rex::system::kernel_state()->memory();
  uint8_t* base = Base();
  const auto start = Clock::now();
  const double seconds = std::chrono::duration<double>(start - s.last_sweep).count();
  s.last_sweep = start;
  const uint32_t bytes = uint32_t(std::clamp(seconds * kSweepBytesPerSecond, 65536.0, 8388608.0)) & ~0xFFFu;
  const uint32_t end = std::min<uint64_t>(uint64_t(s.sweep) + bytes, kHeapEnd);
  for (uint32_t page = s.sweep; page < end; page += 0x1000) {
    auto* heap = mem->LookupHeap(page);
    uint32_t protect = 0;
    if (!heap || !heap->QueryProtect(page, &protect) || !(protect & rex::memory::kMemoryProtectRead)) continue;
    for (uint32_t a = page; a < page + 0x1000 - 0x30; a += 4) {
      if (load_and_swap<uint32_t>(base + a) != kVtTexture) continue;
      uint32_t data = 0;
      for (size_t k = 0; k < 2; ++k) {
        if (s.pages[k].object || !TextureAt(a, kFormatDxt5, kPages[k].size, &data)) continue;
        Tracked t{a, PageRect(kPages[k], data)};
        t.original = ReadBlocks(t.rect);
        Pixels p = Decode(t.rect, t.original);
        if (!IsButtonRow(p, kPages[k])) continue;
        s.pages[k] = std::move(t);
        REXLOG_INFO("button_glyphs: font page {}x{} at {:08X}", kPages[k].size, kPages[k].size, data);
      }
      if (TextureAt(a, kFormatDxt1, kSpriteSize, &data) &&
          std::none_of(s.sprites.begin(), s.sprites.end(), [&](const Tracked& t) { return t.rect.data == data; })) {
        Tracked t{a, {data, kSpriteSize, false, 0, 0, int(kSpriteSize / 4), int(kSpriteSize / 4)}};
        t.original = ReadBlocks(t.rect);
        Pixels p = Decode(t.rect, t.original);
        t.button = SpriteButton(p);
        if (t.button < 0) continue;
        REXLOG_INFO("button_glyphs: button sprite {} at {:08X}", "AXYB"[t.button], data);
        s.sprites.push_back(std::move(t));
      }
    }
  }
  s.sweep_time += Clock::now() - start;
  s.sweep = end >= kHeapEnd ? kHeapStart : end;
  if (s.sweep == kHeapStart && !s.sweep_logged) {
    s.sweep_logged = true;
    REXLOG_INFO("button_glyphs: one pass over the heap took {:.1f} ms of work",
                std::chrono::duration<double, std::milli>(s.sweep_time).count());
  }
}

}  // namespace

void ButtonGlyphsOnFrame() {
  static Style want = Style::kXbox;
  const auto now = Clock::now();
  const bool check = now - s.last_check >= std::chrono::milliseconds(500);
  if (check) {
    s.last_check = now;
    want = WantedStyle();
    for (Tracked& t : s.pages) {
      if (t.object && !StillThere(t, kFormatDxt5)) t = {};
    }
    std::erase_if(s.sprites, [](const Tracked& t) { return !StillThere(t, kFormatDxt1); });
  }
  // Nothing to find while the game's own icons are wanted and none of ours are on screen.
  const bool ours = std::any_of(s.pages.begin(), s.pages.end(), [](const Tracked& t) { return t.style != Style::kXbox; }) ||
                    std::any_of(s.sprites.begin(), s.sprites.end(), [](const Tracked& t) { return t.style != Style::kXbox; });
  if (want == Style::kXbox && !ours) return;
  Sweep();
  if (!check) return;
  Pixels letters = want == Style::kNintendo ? LetterPage() : Pixels{};
  for (size_t k = 0; k < 2; ++k) {
    if (s.pages[k].object) Apply(s.pages[k], want, true, k, letters);
  }
  for (Tracked& t : s.sprites) Apply(t, want, false, 0, letters);
}

}  // namespace giantsrecomp::game_ui
