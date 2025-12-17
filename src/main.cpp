#define SDL_MAIN_HANDLED

#include <SDL.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace {

struct Vec2 {
  float x = 0.0f;
  float y = 0.0f;
};

struct Vec3 {
  float x = 0.0f;
  float y = 0.0f;
  float z = 0.0f;
};

float dist2(Vec3 a, Vec3 b);
float dot(Vec3 a, Vec3 b);
Vec3 add(Vec3 a, Vec3 b);
Vec3 sub(Vec3 a, Vec3 b);
Vec3 mul(Vec3 v, float s);
Vec3 cross(Vec3 a, Vec3 b);
Vec3 normalize(Vec3 v);

struct Color {
  std::uint8_t r = 0;
  std::uint8_t g = 0;
  std::uint8_t b = 0;
  std::uint8_t a = 255;
};

struct Hsv {
  float h = 0.0f;  // [0, 360)
  float s = 0.0f;  // [0, 1]
  float v = 0.0f;  // [0, 1]
};

float clampf(float value, float lo, float hi) { return std::max(lo, std::min(hi, value)); }

Color hsv_to_rgb(Hsv hsv) {
  float h = std::fmod(hsv.h, 360.0f);
  if (h < 0.0f) h += 360.0f;
  float s = clampf(hsv.s, 0.0f, 1.0f);
  float v = clampf(hsv.v, 0.0f, 1.0f);

  float c = v * s;
  float hp = h / 60.0f;
  float x = c * (1.0f - std::fabs(std::fmod(hp, 2.0f) - 1.0f));

  float r1 = 0.0f;
  float g1 = 0.0f;
  float b1 = 0.0f;

  if (0.0f <= hp && hp < 1.0f) {
    r1 = c;
    g1 = x;
  } else if (1.0f <= hp && hp < 2.0f) {
    r1 = x;
    g1 = c;
  } else if (2.0f <= hp && hp < 3.0f) {
    g1 = c;
    b1 = x;
  } else if (3.0f <= hp && hp < 4.0f) {
    g1 = x;
    b1 = c;
  } else if (4.0f <= hp && hp < 5.0f) {
    r1 = x;
    b1 = c;
  } else {
    r1 = c;
    b1 = x;
  }

  float m = v - c;
  auto to_u8 = [](float f) -> std::uint8_t {
    int v = static_cast<int>(std::lround(clampf(f, 0.0f, 1.0f) * 255.0f));
    return static_cast<std::uint8_t>(std::clamp(v, 0, 255));
  };

  return Color{to_u8(r1 + m), to_u8(g1 + m), to_u8(b1 + m), 255};
}

float srgb_to_linear(float c) {
  if (c <= 0.04045f) return c / 12.92f;
  return std::pow((c + 0.055f) / 1.055f, 2.4f);
}

float relative_luminance(Color c) {
  float r = srgb_to_linear(c.r / 255.0f);
  float g = srgb_to_linear(c.g / 255.0f);
  float b = srgb_to_linear(c.b / 255.0f);
  return 0.2126f * r + 0.7152f * g + 0.0722f * b;
}

Color black_or_white_for_contrast(Color background) {
  return (relative_luminance(background) > 0.5f) ? Color{0, 0, 0, 255} : Color{255, 255, 255, 255};
}

struct Cursor {
  Vec2 position;
  bool active = false;
};

enum class IconKind : std::uint8_t { Objective = 0, Enemy = 1 };

struct Icon {
  Vec2 position;
  Vec2 velocity;
  float z = 0.0f;
  float vz = 0.0f;
  float radius = 12.0f;
  IconKind kind = IconKind::Objective;
  int state = 0;
  int state_count = 2;
  float spin = 0.0f;
  float spin_speed = 0.0f;
};

enum class Dimension : std::uint8_t { TwoD = 0, ThreeD = 1 };

struct Engine {
  int viewport_w = 960;
  int viewport_h = 540;

  Cursor cursor;
  std::vector<Icon> icons;
  std::mt19937 rng;
  Color bg_top;
  Color bg_bottom;
  Color cursor_color;
  Color cursor_outline;

  float keyboard_speed_px_s = 420.0f;
  float mouse_sensitivity = 1.0f;

  float time_limit_s = 90.0f;
  float time_remaining_s = 90.0f;
  bool game_over = false;
  int final_score = 0;
  Dimension dimension = Dimension::TwoD;

  void clamp_cursor() {
    cursor.position.x = clampf(cursor.position.x, 0.0f, std::max(0.0f, static_cast<float>(viewport_w - 1)));
    cursor.position.y = clampf(cursor.position.y, 0.0f, std::max(0.0f, static_cast<float>(viewport_h - 1)));
  }
};

struct InputFrame {
  float move_x = 0.0f;
  float move_y = 0.0f;
  float mouse_dx = 0.0f;
  float mouse_dy = 0.0f;
  bool active_hold = false;
  bool active_pressed = false;
  bool mouse_left_pressed = false;
  bool quit_requested = false;
  bool toggle_mouse_capture = false;
  bool reset_cursor = false;
  bool mouse_moved_absolute = false;
  int mouse_x = 0;
  int mouse_y = 0;
};

void set_draw_color(SDL_Renderer* renderer, Color c) {
  SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
}

Color lerp_color(Color a, Color b, float t) {
  t = clampf(t, 0.0f, 1.0f);
  auto lerp_u8 = [&](std::uint8_t av, std::uint8_t bv) -> std::uint8_t {
    float v = (1.0f - t) * static_cast<float>(av) + t * static_cast<float>(bv);
    return static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::lround(v)), 0, 255));
  };
  return Color{lerp_u8(a.r, b.r), lerp_u8(a.g, b.g), lerp_u8(a.b, b.b), lerp_u8(a.a, b.a)};
}

struct Glyph5x7 {
  std::uint8_t rows[7]{};
};

Glyph5x7 glyph_5x7(char c) {
  auto bits = [](std::uint8_t r0,
                 std::uint8_t r1,
                 std::uint8_t r2,
                 std::uint8_t r3,
                 std::uint8_t r4,
                 std::uint8_t r5,
                 std::uint8_t r6) -> Glyph5x7 {
    return Glyph5x7{{r0, r1, r2, r3, r4, r5, r6}};
  };

  static const Glyph5x7 kSpace = bits(0, 0, 0, 0, 0, 0, 0);
  static const Glyph5x7 kColon = bits(0b00000, 0b00100, 0b00100, 0b00000, 0b00100, 0b00100, 0b00000);

  c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  switch (c) {
    case ' ':
      return kSpace;
    case ':':
      return kColon;

    case '0':
      return bits(0b01110, 0b10001, 0b10011, 0b10101, 0b11001, 0b10001, 0b01110);
    case '1':
      return bits(0b00100, 0b01100, 0b00100, 0b00100, 0b00100, 0b00100, 0b01110);
    case '2':
      return bits(0b01110, 0b10001, 0b00001, 0b00010, 0b00100, 0b01000, 0b11111);
    case '3':
      return bits(0b11110, 0b00001, 0b00001, 0b01110, 0b00001, 0b00001, 0b11110);
    case '4':
      return bits(0b00010, 0b00110, 0b01010, 0b10010, 0b11111, 0b00010, 0b00010);
    case '5':
      return bits(0b11111, 0b10000, 0b10000, 0b11110, 0b00001, 0b00001, 0b11110);
    case '6':
      return bits(0b01110, 0b10000, 0b10000, 0b11110, 0b10001, 0b10001, 0b01110);
    case '7':
      return bits(0b11111, 0b00001, 0b00010, 0b00100, 0b01000, 0b01000, 0b01000);
    case '8':
      return bits(0b01110, 0b10001, 0b10001, 0b01110, 0b10001, 0b10001, 0b01110);
    case '9':
      return bits(0b01110, 0b10001, 0b10001, 0b01111, 0b00001, 0b00001, 0b01110);

    case 'A':
      return bits(0b01110, 0b10001, 0b10001, 0b11111, 0b10001, 0b10001, 0b10001);
    case 'B':
      return bits(0b11110, 0b10001, 0b10001, 0b11110, 0b10001, 0b10001, 0b11110);
    case 'C':
      return bits(0b01111, 0b10000, 0b10000, 0b10000, 0b10000, 0b10000, 0b01111);
    case 'D':
      return bits(0b11110, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b11110);
    case 'E':
      return bits(0b11111, 0b10000, 0b10000, 0b11110, 0b10000, 0b10000, 0b11111);
    case 'F':
      return bits(0b11111, 0b10000, 0b10000, 0b11110, 0b10000, 0b10000, 0b10000);
    case 'G':
      return bits(0b01111, 0b10000, 0b10000, 0b10011, 0b10001, 0b10001, 0b01111);
    case 'H':
      return bits(0b10001, 0b10001, 0b10001, 0b11111, 0b10001, 0b10001, 0b10001);
    case 'I':
      return bits(0b01110, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b01110);
    case 'J':
      return bits(0b00111, 0b00010, 0b00010, 0b00010, 0b00010, 0b10010, 0b01100);
    case 'K':
      return bits(0b10001, 0b10010, 0b10100, 0b11000, 0b10100, 0b10010, 0b10001);
    case 'L':
      return bits(0b10000, 0b10000, 0b10000, 0b10000, 0b10000, 0b10000, 0b11111);
    case 'M':
      return bits(0b10001, 0b11011, 0b10101, 0b10101, 0b10001, 0b10001, 0b10001);
    case 'N':
      return bits(0b10001, 0b11001, 0b10101, 0b10011, 0b10001, 0b10001, 0b10001);
    case 'O':
      return bits(0b01110, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01110);
    case 'P':
      return bits(0b11110, 0b10001, 0b10001, 0b11110, 0b10000, 0b10000, 0b10000);
    case 'Q':
      return bits(0b01110, 0b10001, 0b10001, 0b10001, 0b10101, 0b10010, 0b01101);
    case 'R':
      return bits(0b11110, 0b10001, 0b10001, 0b11110, 0b10100, 0b10010, 0b10001);
    case 'S':
      return bits(0b01111, 0b10000, 0b10000, 0b01110, 0b00001, 0b00001, 0b11110);
    case 'T':
      return bits(0b11111, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100);
    case 'U':
      return bits(0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01110);
    case 'V':
      return bits(0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01010, 0b00100);
    case 'W':
      return bits(0b10001, 0b10001, 0b10001, 0b10101, 0b10101, 0b10101, 0b01010);
    case 'X':
      return bits(0b10001, 0b10001, 0b01010, 0b00100, 0b01010, 0b10001, 0b10001);
    case 'Y':
      return bits(0b10001, 0b10001, 0b01010, 0b00100, 0b00100, 0b00100, 0b00100);
    case 'Z':
      return bits(0b11111, 0b00001, 0b00010, 0b00100, 0b01000, 0b10000, 0b11111);

    default:
      return kSpace;
  }
}

int text_width_px(std::string_view text, int scale) {
  if (text.empty()) return 0;
  return (static_cast<int>(text.size()) * 6 - 1) * scale;
}

int text_height_px(int scale) { return 7 * scale; }

void draw_text(SDL_Renderer* renderer, int x, int y, std::string_view text, int scale, Color color) {
  if (scale <= 0 || text.empty()) return;
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  set_draw_color(renderer, color);

  SDL_Rect px{0, 0, scale, scale};
  int pen_x = x;
  for (char c : text) {
    Glyph5x7 g = glyph_5x7(c);
    for (int row = 0; row < 7; ++row) {
      std::uint8_t bits = g.rows[row];
      for (int col = 0; col < 5; ++col) {
        bool on = (bits & (1u << (4 - col))) != 0;
        if (!on) continue;
        px.x = pen_x + col * scale;
        px.y = y + row * scale;
        SDL_RenderFillRect(renderer, &px);
      }
    }
    pen_x += 6 * scale;
  }
}

Color icon_state_color(const Engine& engine, const Icon& icon);

struct SoftwareFrame {
  int w = 0;
  int h = 0;
  SDL_Texture* texture = nullptr;
  std::vector<std::uint32_t> pixels;
  std::vector<float> depth;
};

std::uint32_t pack_argb(Color c) {
  return (0xFFu << 24) | (static_cast<std::uint32_t>(c.r) << 16) | (static_cast<std::uint32_t>(c.g) << 8) |
         static_cast<std::uint32_t>(c.b);
}

Color scale_rgb(Color c, float s) {
  s = std::max(0.0f, s);
  auto sc = [&](std::uint8_t v) -> std::uint8_t {
    int out = static_cast<int>(std::lround(static_cast<float>(v) * s));
    return static_cast<std::uint8_t>(std::clamp(out, 0, 255));
  };
  return Color{sc(c.r), sc(c.g), sc(c.b), c.a};
}

bool ensure_software_frame(SDL_Renderer* renderer, SoftwareFrame& frame, int w, int h) {
  w = std::max(1, w);
  h = std::max(1, h);
  if (frame.texture && frame.w == w && frame.h == h) return true;

  if (frame.texture) SDL_DestroyTexture(frame.texture);
  frame.texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
  if (!frame.texture) return false;
  SDL_SetTextureBlendMode(frame.texture, SDL_BLENDMODE_NONE);

  frame.w = w;
  frame.h = h;
  frame.pixels.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0u);
  frame.depth.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), std::numeric_limits<float>::infinity());
  return true;
}

void clear_depth(SoftwareFrame& frame, float value) { std::fill(frame.depth.begin(), frame.depth.end(), value); }

void clear_gradient(SoftwareFrame& frame, Color top, Color bottom) {
  int w = frame.w;
  int h = frame.h;
  if (w <= 0 || h <= 0) return;

  for (int y = 0; y < h; ++y) {
    float t = (h == 1) ? 0.0f : static_cast<float>(y) / static_cast<float>(h - 1);
    Color row = lerp_color(top, bottom, t);
    std::uint32_t packed = pack_argb(row);
    std::size_t base = static_cast<std::size_t>(y) * static_cast<std::size_t>(w);
    for (int x = 0; x < w; ++x) frame.pixels[base + static_cast<std::size_t>(x)] = packed;
  }
}

void depth_pixel(SoftwareFrame& frame, int x, int y, float depth, Color color) {
  if (x < 0 || y < 0 || x >= frame.w || y >= frame.h) return;
  std::size_t idx = static_cast<std::size_t>(y) * static_cast<std::size_t>(frame.w) + static_cast<std::size_t>(x);
  if (depth >= frame.depth[idx]) return;
  frame.depth[idx] = depth;
  frame.pixels[idx] = pack_argb(color);
}

void blend_pixel(SoftwareFrame& frame, int x, int y, Color src) {
  if (x < 0 || y < 0 || x >= frame.w || y >= frame.h) return;
  std::size_t idx = static_cast<std::size_t>(y) * static_cast<std::size_t>(frame.w) + static_cast<std::size_t>(x);

  std::uint32_t dst = frame.pixels[idx];
  int dr = static_cast<int>((dst >> 16) & 0xFFu);
  int dg = static_cast<int>((dst >> 8) & 0xFFu);
  int db = static_cast<int>(dst & 0xFFu);

  int sa = static_cast<int>(src.a);
  int inv = 255 - sa;
  int r = (static_cast<int>(src.r) * sa + dr * inv) / 255;
  int g = (static_cast<int>(src.g) * sa + dg * inv) / 255;
  int b = (static_cast<int>(src.b) * sa + db * inv) / 255;
  frame.pixels[idx] = (0xFFu << 24) | (static_cast<std::uint32_t>(r) << 16) | (static_cast<std::uint32_t>(g) << 8) |
                      static_cast<std::uint32_t>(b);
}

void draw_line_stipple(SoftwareFrame& frame, int x0, int y0, int x1, int y1, Color color, bool stipple) {
  int dx = std::abs(x1 - x0);
  int sx = (x0 < x1) ? 1 : -1;
  int dy = -std::abs(y1 - y0);
  int sy = (y0 < y1) ? 1 : -1;
  int err = dx + dy;
  int x = x0;
  int y = y0;

  for (;;) {
    if (!stipple || ((x + y) & 1) == 0) blend_pixel(frame, x, y, color);
    if (x == x1 && y == y1) break;
    int e2 = 2 * err;
    if (e2 >= dy) {
      err += dy;
      x += sx;
    }
    if (e2 <= dx) {
      err += dx;
      y += sy;
    }
  }
}

void present_software_frame(SDL_Renderer* renderer, const SoftwareFrame& frame) {
  SDL_UpdateTexture(frame.texture, nullptr, frame.pixels.data(), frame.w * static_cast<int>(sizeof(std::uint32_t)));
  SDL_RenderCopy(renderer, frame.texture, nullptr, nullptr);
}

struct Camera3D {
  Vec3 eye;
  Vec3 right;
  Vec3 up;
  Vec3 forward;
  float focal = 800.0f;
  int w = 0;
  int h = 0;
  float cx = 0.0f;
  float cy = 0.0f;
};

Camera3D make_camera3d(int w, int h) {
  Camera3D cam;
  cam.w = w;
  cam.h = h;
  cam.cx = static_cast<float>(w) * 0.5f;
  cam.cy = static_cast<float>(h) * 0.5f;
  cam.eye = Vec3{0.0f, 0.55f, 3.35f};
  Vec3 target{0.0f, 0.0f, 0.0f};
  Vec3 up{0.0f, 1.0f, 0.0f};
  cam.forward = normalize(sub(target, cam.eye));
  cam.right = normalize(cross(cam.forward, up));
  cam.up = cross(cam.right, cam.forward);
  cam.focal = static_cast<float>(std::min(w, h)) * 2.2f;
  return cam;
}

Vec3 world_to_camera(const Camera3D& cam, Vec3 p) {
  Vec3 d = sub(p, cam.eye);
  return Vec3{dot(d, cam.right), dot(d, cam.up), dot(d, cam.forward)};
}

bool project_cam_to_screen(const Camera3D& cam, Vec3 c, float& sx, float& sy, float& inv_z) {
  if (c.z <= 0.01f) return false;
  float scale = cam.focal / c.z;
  sx = cam.cx + c.x * scale;
  sy = cam.cy - c.y * scale;
  inv_z = 1.0f / c.z;
  return true;
}

bool project_world_to_screen(const Camera3D& cam, Vec3 p, float& sx, float& sy, float& scale) {
  Vec3 c = world_to_camera(cam, p);
  if (c.z <= 0.01f) return false;
  scale = cam.focal / c.z;
  sx = cam.cx + c.x * scale;
  sy = cam.cy - c.y * scale;
  return true;
}

struct ScreenVert {
  float x = 0.0f;
  float y = 0.0f;
  float inv_z = 0.0f;
};

float edge_fn(const ScreenVert& a, const ScreenVert& b, float px, float py) {
  return (px - a.x) * (b.y - a.y) - (py - a.y) * (b.x - a.x);
}

void raster_triangle(SoftwareFrame& frame, ScreenVert v0, ScreenVert v1, ScreenVert v2, Color color) {
  float area = edge_fn(v0, v1, v2.x, v2.y);
  if (std::fabs(area) < 1e-6f) return;

  float min_x = std::floor(std::min({v0.x, v1.x, v2.x}));
  float max_x = std::ceil(std::max({v0.x, v1.x, v2.x}));
  float min_y = std::floor(std::min({v0.y, v1.y, v2.y}));
  float max_y = std::ceil(std::max({v0.y, v1.y, v2.y}));

  int x0 = std::clamp(static_cast<int>(min_x), 0, frame.w - 1);
  int x1 = std::clamp(static_cast<int>(max_x), 0, frame.w - 1);
  int y0 = std::clamp(static_cast<int>(min_y), 0, frame.h - 1);
  int y1 = std::clamp(static_cast<int>(max_y), 0, frame.h - 1);

  for (int y = y0; y <= y1; ++y) {
    float py = static_cast<float>(y) + 0.5f;
    for (int x = x0; x <= x1; ++x) {
      float px = static_cast<float>(x) + 0.5f;

      float w0 = edge_fn(v1, v2, px, py);
      float w1 = edge_fn(v2, v0, px, py);
      float w2 = edge_fn(v0, v1, px, py);

      if ((w0 >= 0.0f && w1 >= 0.0f && w2 >= 0.0f && area > 0.0f) ||
          (w0 <= 0.0f && w1 <= 0.0f && w2 <= 0.0f && area < 0.0f)) {
        float inv_z = (w0 * v0.inv_z + w1 * v1.inv_z + w2 * v2.inv_z) / area;
        if (inv_z <= 0.0f) continue;
        float depth = 1.0f / inv_z;
        depth_pixel(frame, x, y, depth, color);
      }
    }
  }
}

Vec3 rotate_y(Vec3 v, float a) {
  float c = std::cos(a);
  float s = std::sin(a);
  return Vec3{v.x * c + v.z * s, v.y, -v.x * s + v.z * c};
}

Vec3 rotate_x(Vec3 v, float a) {
  float c = std::cos(a);
  float s = std::sin(a);
  return Vec3{v.x, v.y * c - v.z * s, v.y * s + v.z * c};
}

const std::array<Vec3, 12>& icosahedron_vertices() {
  static const std::array<Vec3, 12> verts = [] {
    constexpr float t = 1.61803398875f;
    std::array<Vec3, 12> v{{
        Vec3{-1.0f, t, 0.0f},
        Vec3{1.0f, t, 0.0f},
        Vec3{-1.0f, -t, 0.0f},
        Vec3{1.0f, -t, 0.0f},
        Vec3{0.0f, -1.0f, t},
        Vec3{0.0f, 1.0f, t},
        Vec3{0.0f, -1.0f, -t},
        Vec3{0.0f, 1.0f, -t},
        Vec3{t, 0.0f, -1.0f},
        Vec3{t, 0.0f, 1.0f},
        Vec3{-t, 0.0f, -1.0f},
        Vec3{-t, 0.0f, 1.0f},
    }};
    for (auto& p : v) {
      float len = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
      p.x /= len;
      p.y /= len;
      p.z /= len;
    }
    return v;
  }();
  return verts;
}

constexpr std::array<std::uint16_t, 60> kIcosaIndices{{
    0, 11, 5, 0, 5, 1, 0, 1, 7, 0, 7, 10, 0, 10, 11, 1, 5, 9, 5, 11, 4, 11, 10, 2, 10, 7, 6, 7, 1, 8,
    3, 9, 4, 3, 4, 2, 3, 2, 6, 3, 6, 8, 3, 8, 9, 4, 9, 5, 2, 4, 11, 6, 2, 10, 8, 6, 7, 9, 8, 1,
}};

constexpr std::array<Vec3, 6> kOctaVerts{{
    Vec3{1.0f, 0.0f, 0.0f},
    Vec3{-1.0f, 0.0f, 0.0f},
    Vec3{0.0f, 1.0f, 0.0f},
    Vec3{0.0f, -1.0f, 0.0f},
    Vec3{0.0f, 0.0f, 1.0f},
    Vec3{0.0f, 0.0f, -1.0f},
}};

constexpr std::array<std::uint16_t, 24> kOctaIndices{{
    2, 0, 4, 2, 4, 1, 2, 1, 5, 2, 5, 0, 3, 4, 0, 3, 1, 4, 3, 5, 1, 3, 0, 5,
}};

struct Mesh3D {
  const Vec3* vertices = nullptr;
  int vertex_count = 0;
  const std::uint16_t* indices = nullptr;
  int index_count = 0;  // multiple of 3
};

Mesh3D mesh_for_kind(IconKind kind) {
  if (kind == IconKind::Objective) {
    const auto& v = icosahedron_vertices();
    return Mesh3D{v.data(), static_cast<int>(v.size()), kIcosaIndices.data(), static_cast<int>(kIcosaIndices.size())};
  }
  return Mesh3D{kOctaVerts.data(), static_cast<int>(kOctaVerts.size()), kOctaIndices.data(), static_cast<int>(kOctaIndices.size())};
}

int find_hovered_icon_3d(const Engine& engine, const Camera3D& cam) {
  int best = -1;
  float best_d2 = 1e30f;
  float best_z = std::numeric_limits<float>::infinity();
  for (std::size_t i = 0; i < engine.icons.size(); ++i) {
    const Icon& icon = engine.icons[i];
    Vec3 p{icon.position.x, icon.position.y, icon.z};
    Vec3 c = world_to_camera(cam, p);
    if (c.z <= 0.01f) continue;

    float scale = cam.focal / c.z;
    float sx = cam.cx + c.x * scale;
    float sy = cam.cy - c.y * scale;

    float r = icon.radius * scale + 10.0f;
    float dx = engine.cursor.position.x - sx;
    float dy = engine.cursor.position.y - sy;
    float d2 = dx * dx + dy * dy;
    if (d2 > r * r) continue;

    if (c.z < best_z - 1e-4f || (std::fabs(c.z - best_z) <= 1e-4f && d2 < best_d2)) {
      best_z = c.z;
      best_d2 = d2;
      best = static_cast<int>(i);
    }
  }
  return best;
}

void render_box_grid(SoftwareFrame& frame, const Camera3D& cam, Color line) {
  constexpr float kHalf = 1.0f;
  constexpr float step = 0.25f;
  line.a = 80;

  auto draw_world_line = [&](Vec3 a, Vec3 b, bool stipple) {
    float ax = 0.0f;
    float ay = 0.0f;
    float as = 0.0f;
    float bx = 0.0f;
    float by = 0.0f;
    float bs = 0.0f;
    if (!project_world_to_screen(cam, a, ax, ay, as)) return;
    if (!project_world_to_screen(cam, b, bx, by, bs)) return;
    draw_line_stipple(frame,
                      static_cast<int>(std::lround(ax)),
                      static_cast<int>(std::lround(ay)),
                      static_cast<int>(std::lround(bx)),
                      static_cast<int>(std::lround(by)),
                      line,
                      stipple);
  };

  // Floor (y = -kHalf)
  for (float x = -kHalf; x <= kHalf + 1e-3f; x += step) {
    draw_world_line(Vec3{x, -kHalf, -kHalf}, Vec3{x, -kHalf, kHalf}, true);
  }
  for (float z = -kHalf; z <= kHalf + 1e-3f; z += step) {
    draw_world_line(Vec3{-kHalf, -kHalf, z}, Vec3{kHalf, -kHalf, z}, true);
  }

  // Back wall (z = -kHalf)
  for (float x = -kHalf; x <= kHalf + 1e-3f; x += step) {
    draw_world_line(Vec3{x, -kHalf, -kHalf}, Vec3{x, kHalf, -kHalf}, true);
  }
  for (float y = -kHalf; y <= kHalf + 1e-3f; y += step) {
    draw_world_line(Vec3{-kHalf, y, -kHalf}, Vec3{kHalf, y, -kHalf}, true);
  }
}

void render_box_edges(SoftwareFrame& frame, const Camera3D& cam, Color edge) {
  constexpr float kHalf = 1.0f;
  edge.a = 160;

  std::array<Vec3, 8> c{{
      Vec3{-kHalf, -kHalf, -kHalf},
      Vec3{kHalf, -kHalf, -kHalf},
      Vec3{kHalf, kHalf, -kHalf},
      Vec3{-kHalf, kHalf, -kHalf},
      Vec3{-kHalf, -kHalf, kHalf},
      Vec3{kHalf, -kHalf, kHalf},
      Vec3{kHalf, kHalf, kHalf},
      Vec3{-kHalf, kHalf, kHalf},
  }};

  constexpr std::array<std::uint8_t, 24> e{{
      0, 1, 1, 2, 2, 3, 3, 0, 4, 5, 5, 6, 6, 7, 7, 4, 0, 4, 1, 5, 2, 6, 3, 7,
  }};

  for (std::size_t i = 0; i < e.size(); i += 2) {
    Vec3 a = c[e[i]];
    Vec3 b = c[e[i + 1]];
    float ax = 0.0f;
    float ay = 0.0f;
    float as = 0.0f;
    float bx = 0.0f;
    float by = 0.0f;
    float bs = 0.0f;
    if (!project_world_to_screen(cam, a, ax, ay, as)) continue;
    if (!project_world_to_screen(cam, b, bx, by, bs)) continue;
    draw_line_stipple(frame,
                      static_cast<int>(std::lround(ax)),
                      static_cast<int>(std::lround(ay)),
                      static_cast<int>(std::lround(bx)),
                      static_cast<int>(std::lround(by)),
                      edge,
                      false);
  }
}

void render_icon_3d(SoftwareFrame& frame, const Camera3D& cam, const Engine& engine, const Icon& icon, bool hovered) {
  Mesh3D mesh = mesh_for_kind(icon.kind);
  float scale = hovered ? 1.12f : 1.0f;
  float r = icon.radius * scale;
  Vec3 center{icon.position.x, icon.position.y, icon.z};

  Color base = icon_state_color(engine, icon);
  Color outline = hovered ? engine.cursor_color : engine.cursor_outline;
  outline.a = 200;

  Vec3 light_dir = normalize(Vec3{0.25f, 1.0f, 0.15f});
  float ambient = 0.26f;
  float diffuse = 0.74f;

  bool filled = icon.state != 0;

  for (int t = 0; t < mesh.index_count; t += 3) {
    Vec3 v0 = mesh.vertices[mesh.indices[t + 0]];
    Vec3 v1 = mesh.vertices[mesh.indices[t + 1]];
    Vec3 v2 = mesh.vertices[mesh.indices[t + 2]];

    float a0 = icon.spin;
    float a1 = icon.spin * 0.7f;
    v0 = rotate_x(rotate_y(v0, a0), a1);
    v1 = rotate_x(rotate_y(v1, a0), a1);
    v2 = rotate_x(rotate_y(v2, a0), a1);

    Vec3 p0 = add(center, mul(v0, r));
    Vec3 p1 = add(center, mul(v1, r));
    Vec3 p2 = add(center, mul(v2, r));

    Vec3 n = normalize(cross(sub(p1, p0), sub(p2, p0)));
    float ndotl = std::max(0.0f, dot(n, light_dir));
    float brightness = ambient + diffuse * ndotl + (hovered ? 0.08f : 0.0f);
    Color shaded = scale_rgb(base, brightness);

    Vec3 c0 = world_to_camera(cam, p0);
    Vec3 c1 = world_to_camera(cam, p1);
    Vec3 c2 = world_to_camera(cam, p2);

    float sx0 = 0.0f;
    float sy0 = 0.0f;
    float iz0 = 0.0f;
    float sx1 = 0.0f;
    float sy1 = 0.0f;
    float iz1 = 0.0f;
    float sx2 = 0.0f;
    float sy2 = 0.0f;
    float iz2 = 0.0f;
    if (!project_cam_to_screen(cam, c0, sx0, sy0, iz0)) continue;
    if (!project_cam_to_screen(cam, c1, sx1, sy1, iz1)) continue;
    if (!project_cam_to_screen(cam, c2, sx2, sy2, iz2)) continue;

    ScreenVert sv0{sx0, sy0, iz0};
    ScreenVert sv1{sx1, sy1, iz1};
    ScreenVert sv2{sx2, sy2, iz2};

    if (filled) raster_triangle(frame, sv0, sv1, sv2, shaded);

    int x0 = static_cast<int>(std::lround(sx0));
    int y0 = static_cast<int>(std::lround(sy0));
    int x1 = static_cast<int>(std::lround(sx1));
    int y1 = static_cast<int>(std::lround(sy1));
    int x2 = static_cast<int>(std::lround(sx2));
    int y2 = static_cast<int>(std::lround(sy2));
    draw_line_stipple(frame, x0, y0, x1, y1, outline, false);
    draw_line_stipple(frame, x1, y1, x2, y2, outline, false);
    draw_line_stipple(frame, x2, y2, x0, y0, outline, false);
  }
}

void render_scene_3d(SoftwareFrame& frame, const Camera3D& cam, const Engine& engine, int hovered_index) {
  clear_gradient(frame, engine.bg_top, engine.bg_bottom);
  clear_depth(frame, std::numeric_limits<float>::infinity());

  Color ui = black_or_white_for_contrast(lerp_color(engine.bg_top, engine.bg_bottom, 0.5f));
  render_box_grid(frame, cam, ui);

  for (std::size_t i = 0; i < engine.icons.size(); ++i) {
    render_icon_3d(frame, cam, engine, engine.icons[i], static_cast<int>(i) == hovered_index);
  }

  render_box_edges(frame, cam, ui);
}

void render_vertical_gradient(SDL_Renderer* renderer, int w, int h, Color top, Color bottom) {
  if (h <= 0 || w <= 0) return;
  for (int y = 0; y < h; ++y) {
    float t = (h == 1) ? 0.0f : static_cast<float>(y) / static_cast<float>(h - 1);
    auto lerp_u8 = [&](std::uint8_t a, std::uint8_t b) -> std::uint8_t {
      float v = (1.0f - t) * static_cast<float>(a) + t * static_cast<float>(b);
      return static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::lround(v)), 0, 255));
    };

    set_draw_color(renderer, Color{lerp_u8(top.r, bottom.r), lerp_u8(top.g, bottom.g), lerp_u8(top.b, bottom.b), 255});
    SDL_RenderDrawLine(renderer, 0, y, w - 1, y);
  }
}

void render_cursor(SDL_Renderer* renderer, const Engine& engine, float time_s) {
  int cx = static_cast<int>(std::lround(engine.cursor.position.x));
  int cy = static_cast<int>(std::lround(engine.cursor.position.y));

  float pulse = engine.cursor.active ? (0.5f + 0.5f * std::sin(time_s * 6.0f)) : 0.0f;
  int base_size = engine.cursor.active ? 18 : 12;
  int size = base_size + static_cast<int>(std::lround(pulse * 4.0f));
  int half = size / 2;

  SDL_Rect rect{cx - half, cy - half, size, size};

  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

  if (engine.cursor.active) {
    set_draw_color(renderer, engine.cursor_color);
    SDL_RenderFillRect(renderer, &rect);
    set_draw_color(renderer, engine.cursor_outline);
    SDL_RenderDrawRect(renderer, &rect);
  } else {
    set_draw_color(renderer, engine.cursor_outline);
    SDL_RenderDrawRect(renderer, &rect);
    set_draw_color(renderer, engine.cursor_color);
    SDL_Rect inner{cx - half + 2, cy - half + 2, std::max(0, size - 4), std::max(0, size - 4)};
    SDL_RenderDrawRect(renderer, &inner);
  }

  set_draw_color(renderer, engine.cursor_outline);
  int tick = std::max(6, half + 2);
  SDL_RenderDrawLine(renderer, cx - tick, cy, cx + tick, cy);
  SDL_RenderDrawLine(renderer, cx, cy - tick, cx, cy + tick);
}

float dist2(Vec2 a, Vec2 b) {
  float dx = a.x - b.x;
  float dy = a.y - b.y;
  return dx * dx + dy * dy;
}

float dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }

Vec2 sub(Vec2 a, Vec2 b) { return Vec2{a.x - b.x, a.y - b.y}; }

float dist2(Vec3 a, Vec3 b) {
  float dx = a.x - b.x;
  float dy = a.y - b.y;
  float dz = a.z - b.z;
  return dx * dx + dy * dy + dz * dz;
}

float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

Vec3 add(Vec3 a, Vec3 b) { return Vec3{a.x + b.x, a.y + b.y, a.z + b.z}; }

Vec3 sub(Vec3 a, Vec3 b) { return Vec3{a.x - b.x, a.y - b.y, a.z - b.z}; }

Vec3 mul(Vec3 v, float s) { return Vec3{v.x * s, v.y * s, v.z * s}; }

Vec3 cross(Vec3 a, Vec3 b) {
  return Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

float length(Vec3 v) { return std::sqrt(dot(v, v)); }

Vec3 normalize(Vec3 v) {
  float len = length(v);
  if (len <= 1e-8f) return Vec3{0.0f, 0.0f, 0.0f};
  return mul(v, 1.0f / len);
}

void keep_icon_in_bounds(Engine& engine, Icon& icon) {
  float min_x = icon.radius;
  float min_y = icon.radius;
  float max_x = std::max(min_x, static_cast<float>(engine.viewport_w - 1) - icon.radius);
  float max_y = std::max(min_y, static_cast<float>(engine.viewport_h - 1) - icon.radius);

  if (icon.position.x < min_x) {
    icon.position.x = min_x;
    icon.velocity.x = std::fabs(icon.velocity.x);
  } else if (icon.position.x > max_x) {
    icon.position.x = max_x;
    icon.velocity.x = -std::fabs(icon.velocity.x);
  }

  if (icon.position.y < min_y) {
    icon.position.y = min_y;
    icon.velocity.y = std::fabs(icon.velocity.y);
  } else if (icon.position.y > max_y) {
    icon.position.y = max_y;
    icon.velocity.y = -std::fabs(icon.velocity.y);
  }
}

void resolve_icon_collisions(Engine& engine) {
  constexpr float kEpsilon = 1e-6f;
  constexpr float kPi = 3.14159265358979323846f;
  std::uniform_real_distribution<float> angle_dist(0.0f, 2.0f * kPi);

  for (std::size_t i = 0; i < engine.icons.size(); ++i) {
    for (std::size_t j = i + 1; j < engine.icons.size(); ++j) {
      Icon& a = engine.icons[i];
      Icon& b = engine.icons[j];

      Vec2 delta = sub(b.position, a.position);
      float min_dist = a.radius + b.radius;
      float min_dist2 = min_dist * min_dist;
      float d2 = delta.x * delta.x + delta.y * delta.y;
      if (d2 >= min_dist2) continue;

      Vec2 n;
      float dist = 0.0f;
      if (d2 <= kEpsilon) {
        float angle = angle_dist(engine.rng);
        n = Vec2{std::cos(angle), std::sin(angle)};
        dist = 0.0f;
      } else {
        dist = std::sqrt(d2);
        n = Vec2{delta.x / dist, delta.y / dist};
      }

      float overlap = min_dist - dist;
      float push = overlap * 0.5f;
      a.position.x -= n.x * push;
      a.position.y -= n.y * push;
      b.position.x += n.x * push;
      b.position.y += n.y * push;

      Vec2 rel = sub(a.velocity, b.velocity);
      float approaching = dot(rel, n);
      if (approaching > 0.0f) {
        a.velocity.x -= approaching * n.x;
        a.velocity.y -= approaching * n.y;
        b.velocity.x += approaching * n.x;
        b.velocity.y += approaching * n.y;
      }

      keep_icon_in_bounds(engine, a);
      keep_icon_in_bounds(engine, b);
    }
  }
}

void step_icons(Engine& engine, float dt) {
  dt = clampf(dt, 0.0f, 0.05f);
  constexpr float kMaxSubstep = 0.01f;
  int substeps = std::clamp(static_cast<int>(std::ceil(dt / kMaxSubstep)), 1, 6);
  float h = (substeps > 0) ? (dt / static_cast<float>(substeps)) : dt;

  for (int step = 0; step < substeps; ++step) {
    for (Icon& icon : engine.icons) {
      icon.position.x += icon.velocity.x * h;
      icon.position.y += icon.velocity.y * h;
      keep_icon_in_bounds(engine, icon);
    }

    for (int iter = 0; iter < 2; ++iter) resolve_icon_collisions(engine);
  }
}

void keep_icon_in_bounds_3d(Icon& icon) {
  constexpr float kHalf = 1.0f;
  float min_x = -kHalf + icon.radius;
  float max_x = kHalf - icon.radius;
  float min_y = -kHalf + icon.radius;
  float max_y = kHalf - icon.radius;
  float min_z = -kHalf + icon.radius;
  float max_z = kHalf - icon.radius;

  if (icon.position.x < min_x) {
    icon.position.x = min_x;
    icon.velocity.x = std::fabs(icon.velocity.x);
  } else if (icon.position.x > max_x) {
    icon.position.x = max_x;
    icon.velocity.x = -std::fabs(icon.velocity.x);
  }

  if (icon.position.y < min_y) {
    icon.position.y = min_y;
    icon.velocity.y = std::fabs(icon.velocity.y);
  } else if (icon.position.y > max_y) {
    icon.position.y = max_y;
    icon.velocity.y = -std::fabs(icon.velocity.y);
  }

  if (icon.z < min_z) {
    icon.z = min_z;
    icon.vz = std::fabs(icon.vz);
  } else if (icon.z > max_z) {
    icon.z = max_z;
    icon.vz = -std::fabs(icon.vz);
  }
}

void resolve_icon_collisions_3d(Engine& engine) {
  constexpr float kEpsilon = 1e-6f;
  constexpr float kPi = 3.14159265358979323846f;
  std::uniform_real_distribution<float> angle_dist(0.0f, 2.0f * kPi);
  std::uniform_real_distribution<float> z_dist(-1.0f, 1.0f);

  for (std::size_t i = 0; i < engine.icons.size(); ++i) {
    for (std::size_t j = i + 1; j < engine.icons.size(); ++j) {
      Icon& a = engine.icons[i];
      Icon& b = engine.icons[j];

      Vec3 pa{a.position.x, a.position.y, a.z};
      Vec3 pb{b.position.x, b.position.y, b.z};
      Vec3 delta = sub(pb, pa);
      float min_dist = a.radius + b.radius;
      float min_dist2 = min_dist * min_dist;
      float d2 = dot(delta, delta);
      if (d2 >= min_dist2) continue;

      Vec3 n;
      float dist = 0.0f;
      if (d2 <= kEpsilon) {
        float z = z_dist(engine.rng);
        float theta = angle_dist(engine.rng);
        float r = std::sqrt(std::max(0.0f, 1.0f - z * z));
        n = Vec3{r * std::cos(theta), r * std::sin(theta), z};
        dist = 0.0f;
      } else {
        dist = std::sqrt(d2);
        n = mul(delta, 1.0f / dist);
      }

      float overlap = min_dist - dist;
      float push = overlap * 0.5f;
      a.position.x -= n.x * push;
      a.position.y -= n.y * push;
      a.z -= n.z * push;
      b.position.x += n.x * push;
      b.position.y += n.y * push;
      b.z += n.z * push;

      float rvx = a.velocity.x - b.velocity.x;
      float rvy = a.velocity.y - b.velocity.y;
      float rvz = a.vz - b.vz;
      float approaching = rvx * n.x + rvy * n.y + rvz * n.z;
      if (approaching > 0.0f) {
        a.velocity.x -= approaching * n.x;
        a.velocity.y -= approaching * n.y;
        a.vz -= approaching * n.z;
        b.velocity.x += approaching * n.x;
        b.velocity.y += approaching * n.y;
        b.vz += approaching * n.z;
      }

      keep_icon_in_bounds_3d(a);
      keep_icon_in_bounds_3d(b);
    }
  }
}

void step_icons_3d(Engine& engine, float dt) {
  dt = clampf(dt, 0.0f, 0.05f);
  constexpr float kMaxSubstep = 0.01f;
  int substeps = std::clamp(static_cast<int>(std::ceil(dt / kMaxSubstep)), 1, 6);
  float h = (substeps > 0) ? (dt / static_cast<float>(substeps)) : dt;

  for (int step = 0; step < substeps; ++step) {
    for (Icon& icon : engine.icons) {
      icon.position.x += icon.velocity.x * h;
      icon.position.y += icon.velocity.y * h;
      icon.z += icon.vz * h;
      icon.spin += icon.spin_speed * h;
      keep_icon_in_bounds_3d(icon);
    }

    for (int iter = 0; iter < 2; ++iter) resolve_icon_collisions_3d(engine);
  }
}

void draw_circle_outline(SDL_Renderer* renderer, int cx, int cy, int radius) {
  int x = radius;
  int y = 0;
  int err = 0;

  while (x >= y) {
    SDL_RenderDrawPoint(renderer, cx + x, cy + y);
    SDL_RenderDrawPoint(renderer, cx + y, cy + x);
    SDL_RenderDrawPoint(renderer, cx - y, cy + x);
    SDL_RenderDrawPoint(renderer, cx - x, cy + y);
    SDL_RenderDrawPoint(renderer, cx - x, cy - y);
    SDL_RenderDrawPoint(renderer, cx - y, cy - x);
    SDL_RenderDrawPoint(renderer, cx + y, cy - x);
    SDL_RenderDrawPoint(renderer, cx + x, cy - y);

    if (err <= 0) {
      ++y;
      err += 2 * y + 1;
    }
    if (err > 0) {
      --x;
      err -= 2 * x + 1;
    }
  }
}

void draw_circle_filled(SDL_Renderer* renderer, int cx, int cy, int radius) {
  for (int dy = -radius; dy <= radius; ++dy) {
    float inside = static_cast<float>(radius * radius - dy * dy);
    int dx = (inside > 0.0f) ? static_cast<int>(std::floor(std::sqrt(inside))) : 0;
    SDL_RenderDrawLine(renderer, cx - dx, cy + dy, cx + dx, cy + dy);
  }
}

void draw_diamond_outline(SDL_Renderer* renderer, int cx, int cy, int radius) {
  for (int dy = -radius; dy <= radius; ++dy) {
    int dx = radius - std::abs(dy);
    SDL_RenderDrawPoint(renderer, cx - dx, cy + dy);
    SDL_RenderDrawPoint(renderer, cx + dx, cy + dy);
  }
}

void draw_diamond_filled(SDL_Renderer* renderer, int cx, int cy, int radius) {
  for (int dy = -radius; dy <= radius; ++dy) {
    int dx = radius - std::abs(dy);
    SDL_RenderDrawLine(renderer, cx - dx, cy + dy, cx + dx, cy + dy);
  }
}

Color icon_state_color(const Engine& engine, const Icon& icon) {
  int count = std::max(1, icon.state_count);
  int idx = icon.state % count;
  float t = (count == 1) ? 0.0f : static_cast<float>(idx) / static_cast<float>(count - 1);
  return lerp_color(engine.cursor_outline, engine.cursor_color, t);
}

void render_icons(SDL_Renderer* renderer, const Engine& engine, int hovered_index) {
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

  for (std::size_t i = 0; i < engine.icons.size(); ++i) {
    const Icon& icon = engine.icons[i];
    int cx = static_cast<int>(std::lround(icon.position.x));
    int cy = static_cast<int>(std::lround(icon.position.y));
    int radius = std::max(2, static_cast<int>(std::lround(icon.radius)));
    bool hovered = static_cast<int>(i) == hovered_index;

    Color fill = icon_state_color(engine, icon);
    Color outline = engine.cursor_outline;

    if (hovered) {
      radius += 2;
      outline = engine.cursor_color;
    }

    if (icon.state != 0) {
      set_draw_color(renderer, fill);
      if (icon.kind == IconKind::Objective) {
        draw_circle_filled(renderer, cx, cy, radius);
      } else {
        draw_diamond_filled(renderer, cx, cy, radius);
      }
    }

    set_draw_color(renderer, outline);
    if (icon.kind == IconKind::Objective) {
      draw_circle_outline(renderer, cx, cy, radius);
    } else {
      draw_diamond_outline(renderer, cx, cy, radius);
    }
  }
}

void respawn_icons(Engine& engine, int count) {
  engine.icons.clear();
  engine.icons.reserve(static_cast<std::size_t>(std::max(0, count)));

  std::uniform_real_distribution<float> radius_dist(10.0f, 18.0f);
  std::uniform_int_distribution<int> kind_dist(0, 1);
  constexpr float kPi = 3.14159265358979323846f;
  std::uniform_real_distribution<float> angle_dist(0.0f, 2.0f * kPi);
  std::uniform_real_distribution<float> speed_dist(55.0f, 140.0f);
  std::uniform_real_distribution<float> spin_dist(0.0f, 2.0f * kPi);
  std::uniform_real_distribution<float> spin_speed_dist(-1.2f, 1.2f);

  for (int i = 0; i < count; ++i) {
    Icon icon;
    icon.radius = radius_dist(engine.rng);
    icon.kind = (kind_dist(engine.rng) == 0) ? IconKind::Objective : IconKind::Enemy;
    icon.state = 0;
    icon.state_count = 2;
    icon.z = 0.0f;
    icon.vz = 0.0f;
    icon.spin = spin_dist(engine.rng);
    icon.spin_speed = spin_speed_dist(engine.rng);

    float pad = icon.radius + 16.0f;
    float min_x = pad;
    float min_y = pad;
    float max_x = std::max(min_x, static_cast<float>(engine.viewport_w - 1) - pad);
    float max_y = std::max(min_y, static_cast<float>(engine.viewport_h - 1) - pad);
    std::uniform_real_distribution<float> x_dist(min_x, max_x);
    std::uniform_real_distribution<float> y_dist(min_y, max_y);

    bool placed = false;
    for (int attempt = 0; attempt < 64 && !placed; ++attempt) {
      icon.position = Vec2{x_dist(engine.rng), y_dist(engine.rng)};

      float min_from_cursor = icon.radius + 48.0f;
      if (dist2(icon.position, engine.cursor.position) < min_from_cursor * min_from_cursor) continue;

      bool overlaps = false;
      for (const Icon& other : engine.icons) {
        float min_dist = icon.radius + other.radius + 12.0f;
        if (dist2(icon.position, other.position) < min_dist * min_dist) {
          overlaps = true;
          break;
        }
      }
      if (overlaps) continue;

      placed = true;
    }

    if (!placed) icon.position = Vec2{x_dist(engine.rng), y_dist(engine.rng)};

    float angle = angle_dist(engine.rng);
    float speed = speed_dist(engine.rng);
    icon.velocity = Vec2{std::cos(angle) * speed, std::sin(angle) * speed};
    engine.icons.push_back(icon);
  }
}

void respawn_icons_3d(Engine& engine, int count) {
  engine.icons.clear();
  engine.icons.reserve(static_cast<std::size_t>(std::max(0, count)));

  std::uniform_real_distribution<float> radius_dist(0.065f, 0.11f);
  std::uniform_int_distribution<int> kind_dist(0, 1);
  constexpr float kPi = 3.14159265358979323846f;
  std::uniform_real_distribution<float> angle_dist(0.0f, 2.0f * kPi);
  std::uniform_real_distribution<float> z_dir_dist(-1.0f, 1.0f);
  std::uniform_real_distribution<float> speed_dist(0.32f, 0.75f);
  std::uniform_real_distribution<float> spin_dist(0.0f, 2.0f * kPi);
  std::uniform_real_distribution<float> spin_speed_dist(-1.2f, 1.2f);

  for (int i = 0; i < count; ++i) {
    Icon icon;
    icon.radius = radius_dist(engine.rng);
    icon.kind = (kind_dist(engine.rng) == 0) ? IconKind::Objective : IconKind::Enemy;
    icon.state = 0;
    icon.state_count = 2;
    icon.spin = spin_dist(engine.rng);
    icon.spin_speed = spin_speed_dist(engine.rng);

    float pad = icon.radius + 0.05f;
    float min_p = -1.0f + pad;
    float max_p = 1.0f - pad;
    std::uniform_real_distribution<float> pos_dist(min_p, max_p);

    bool placed = false;
    for (int attempt = 0; attempt < 96 && !placed; ++attempt) {
      icon.position = Vec2{pos_dist(engine.rng), pos_dist(engine.rng)};
      icon.z = pos_dist(engine.rng);

      bool overlaps = false;
      Vec3 p{icon.position.x, icon.position.y, icon.z};
      for (const Icon& other : engine.icons) {
        float min_dist = icon.radius + other.radius + 0.03f;
        Vec3 o{other.position.x, other.position.y, other.z};
        if (dist2(p, o) < min_dist * min_dist) {
          overlaps = true;
          break;
        }
      }
      if (overlaps) continue;
      placed = true;
    }

    if (!placed) {
      icon.position = Vec2{pos_dist(engine.rng), pos_dist(engine.rng)};
      icon.z = pos_dist(engine.rng);
    }

    float z = z_dir_dist(engine.rng);
    float theta = angle_dist(engine.rng);
    float r = std::sqrt(std::max(0.0f, 1.0f - z * z));
    Vec3 dir{r * std::cos(theta), r * std::sin(theta), z};
    float speed = speed_dist(engine.rng);
    icon.velocity = Vec2{dir.x * speed, dir.y * speed};
    icon.vz = dir.z * speed;
    engine.icons.push_back(icon);
  }
}

int find_hovered_icon(const Engine& engine) {
  int best = -1;
  float best_d2 = 1e30f;
  for (std::size_t i = 0; i < engine.icons.size(); ++i) {
    const Icon& icon = engine.icons[i];
    float r = icon.radius + 10.0f;
    float d2 = dist2(engine.cursor.position, icon.position);
    if (d2 <= r * r && d2 < best_d2) {
      best_d2 = d2;
      best = static_cast<int>(i);
    }
  }
  return best;
}

std::string format_time_mm_ss(float seconds) {
  int remaining = static_cast<int>(std::ceil(seconds));
  if (remaining < 0) remaining = 0;
  int mm = remaining / 60;
  int ss = remaining % 60;
  char buf[32];
  std::snprintf(buf, sizeof(buf), "TIME: %02d:%02d", mm, ss);
  return std::string(buf);
}

int icon_points(const Icon& icon) {
  constexpr int kObjectivePoints = 100;
  constexpr int kEnemyPoints = 150;  // 1.5x
  return (icon.kind == IconKind::Enemy) ? kEnemyPoints : kObjectivePoints;
}

bool all_icons_in_second_state(const Engine& engine) {
  if (engine.icons.empty()) return false;
  for (const Icon& icon : engine.icons) {
    if (icon.state != 1) return false;
  }
  return true;
}

int score_from_engine(const Engine& engine) {
  int score = 0;
  for (const Icon& icon : engine.icons) {
    if (icon.state == 1) score += icon_points(icon);
  }
  return score;
}

void end_game(Engine& engine) {
  engine.game_over = true;
  engine.time_remaining_s = std::max(0.0f, engine.time_remaining_s);
  engine.final_score = score_from_engine(engine);
}

void restart_game(Engine& engine) {
  engine.game_over = false;
  engine.final_score = 0;
  engine.time_remaining_s = engine.time_limit_s;
  engine.cursor.position = Vec2{engine.viewport_w * 0.5f, engine.viewport_h * 0.5f};
  engine.cursor.active = false;
  engine.clamp_cursor();
  if (engine.dimension == Dimension::ThreeD) {
    respawn_icons_3d(engine, 12);
  } else {
    respawn_icons(engine, 12);
  }
}

Engine make_engine(int w, int h) {
  Engine engine;
  std::random_device rd;
  engine.rng = std::mt19937(rd());
  auto& rng = engine.rng;
  std::uniform_real_distribution<float> hue(0.0f, 360.0f);
  std::uniform_real_distribution<float> sat(0.55f, 0.9f);
  std::uniform_real_distribution<float> val(0.35f, 0.75f);

  Hsv base;
  base.h = hue(rng);
  base.s = sat(rng);
  base.v = val(rng);

  Hsv top = base;
  Hsv bottom = base;
  top.v = clampf(base.v + 0.18f, 0.0f, 1.0f);
  bottom.v = clampf(base.v - 0.18f, 0.0f, 1.0f);

  Hsv cursor_hsv;
  cursor_hsv.h = std::fmod(base.h + 180.0f, 360.0f);
  cursor_hsv.s = clampf(base.s * 0.9f + 0.1f, 0.0f, 1.0f);
  cursor_hsv.v = (base.v < 0.5f) ? 0.95f : 0.12f;

  engine.viewport_w = w;
  engine.viewport_h = h;
  engine.cursor.position = Vec2{w * 0.5f, h * 0.5f};
  engine.bg_top = hsv_to_rgb(top);
  engine.bg_bottom = hsv_to_rgb(bottom);
  engine.cursor_color = hsv_to_rgb(cursor_hsv);
  engine.cursor_outline = black_or_white_for_contrast(engine.cursor_color);
  engine.clamp_cursor();
  respawn_icons(engine, 12);
  return engine;
}

}  // namespace

int main(int argc, char** argv) {
  bool start_uncaptured = false;
  for (int i = 1; i < argc; ++i) {
    std::string_view arg(argv[i]);
    if (arg == "--no-capture") start_uncaptured = true;
  }

  SDL_SetMainReady();
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) {
    std::cerr << "SDL_Init failed: " << SDL_GetError() << "\n";
    return 1;
  }

  SDL_Window* window = SDL_CreateWindow(
      "RenderMe - Cursor Framework",
      SDL_WINDOWPOS_CENTERED,
      SDL_WINDOWPOS_CENTERED,
      960,
      540,
      SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
  if (!window) {
    std::cerr << "SDL_CreateWindow failed: " << SDL_GetError() << "\n";
    SDL_Quit();
    return 1;
  }

  SDL_Renderer* renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
  if (!renderer) renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
  if (!renderer) renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
  if (!renderer) {
    std::cerr << "SDL_CreateRenderer failed: " << SDL_GetError() << "\n";
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 1;
  }

  SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");

  SDL_Cursor* default_cursor = SDL_GetDefaultCursor();
  SDL_Cursor* blank_cursor = nullptr;
  {
    constexpr int kCursorW = 8;
    constexpr int kCursorH = 8;
    constexpr int kBytesPerRow = (kCursorW + 7) / 8;
    Uint8 data[kBytesPerRow * kCursorH] = {};
    Uint8 mask[kBytesPerRow * kCursorH] = {};
    blank_cursor = SDL_CreateCursor(data, mask, kCursorW, kCursorH, 0, 0);
  }

  enum class AppScreen : std::uint8_t { ModeSelect = 0, Playing = 1 };

  bool desired_capture = !start_uncaptured;
  bool mouse_captured = false;
  AppScreen screen = AppScreen::ModeSelect;
  auto apply_mouse_capture = [&]() {
    if (mouse_captured) {
      SDL_SetRelativeMouseMode(SDL_TRUE);
      if (blank_cursor) {
        SDL_SetCursor(blank_cursor);
        SDL_ShowCursor(SDL_ENABLE);
      } else {
        SDL_ShowCursor(SDL_DISABLE);
      }
    } else {
      SDL_SetRelativeMouseMode(SDL_FALSE);
      SDL_SetCursor(default_cursor);
      SDL_ShowCursor(SDL_ENABLE);
    }
  };
  apply_mouse_capture();

  int out_w = 0;
  int out_h = 0;
  SDL_GetRendererOutputSize(renderer, &out_w, &out_h);

  Engine engine = make_engine(std::max(1, out_w), std::max(1, out_h));
  SoftwareFrame frame3d;

  std::cout << "Controls:\n"
            << "  Select mode: click 2D or 3D in the window\n"
            << "  Move: WASD / Arrow Keys, or mouse motion\n"
            << "  Active: hold Space or Left Mouse Button\n"
            << "  Interact: tap Space / Left Mouse near an icon\n"
            << "  Toggle mouse capture: M\n"
            << "  Restart (timer + icons): R\n"
            << "  Quit: Esc\n";

  using clock = std::chrono::steady_clock;
  auto last = clock::now();
  float elapsed_s = 0.0f;

  bool running = true;
  int last_abs_mouse_x = 0;
  int last_abs_mouse_y = 0;
  SDL_GetMouseState(&last_abs_mouse_x, &last_abs_mouse_y);
  bool prev_mouse_left = false;
  bool prev_space = false;

  while (running) {
    auto now = clock::now();
    float dt = std::chrono::duration_cast<std::chrono::duration<float>>(now - last).count();
    last = now;
    dt = clampf(dt, 0.0f, 0.05f);
    elapsed_s += dt;

    InputFrame input;

    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      switch (e.type) {
        case SDL_QUIT:
          input.quit_requested = true;
          break;
        case SDL_KEYDOWN:
          if (e.key.repeat) break;
          if (e.key.keysym.sym == SDLK_ESCAPE) input.quit_requested = true;
          if (screen == AppScreen::Playing) {
            if (e.key.keysym.sym == SDLK_m) input.toggle_mouse_capture = true;
            if (e.key.keysym.sym == SDLK_r) input.reset_cursor = true;
          }
          break;
        case SDL_WINDOWEVENT:
          if (e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED || e.window.event == SDL_WINDOWEVENT_RESIZED) {
            SDL_GetRendererOutputSize(renderer, &out_w, &out_h);
            engine.viewport_w = std::max(1, out_w);
            engine.viewport_h = std::max(1, out_h);
            engine.clamp_cursor();
            if (screen == AppScreen::Playing && engine.dimension == Dimension::TwoD) {
              for (Icon& icon : engine.icons) keep_icon_in_bounds(engine, icon);
            }
          }
          break;
        case SDL_MOUSEMOTION:
          if (mouse_captured) {
            input.mouse_dx += static_cast<float>(e.motion.xrel);
            input.mouse_dy += static_cast<float>(e.motion.yrel);
          } else {
            input.mouse_moved_absolute = true;
            input.mouse_x = e.motion.x;
            input.mouse_y = e.motion.y;
          }
          break;
        default:
          break;
      }
    }

    if (input.quit_requested) running = false;
    if (!running) break;

    if (input.toggle_mouse_capture && screen == AppScreen::Playing) {
      mouse_captured = !mouse_captured;
      apply_mouse_capture();
      int mx = 0;
      int my = 0;
      SDL_GetMouseState(&mx, &my);
      last_abs_mouse_x = mx;
      last_abs_mouse_y = my;
    }

    const std::uint8_t* keys = SDL_GetKeyboardState(nullptr);
    bool up = keys[SDL_SCANCODE_W] || keys[SDL_SCANCODE_UP];
    bool down = keys[SDL_SCANCODE_S] || keys[SDL_SCANCODE_DOWN];
    bool left = keys[SDL_SCANCODE_A] || keys[SDL_SCANCODE_LEFT];
    bool right = keys[SDL_SCANCODE_D] || keys[SDL_SCANCODE_RIGHT];

    input.move_y = (down ? 1.0f : 0.0f) - (up ? 1.0f : 0.0f);
    input.move_x = (right ? 1.0f : 0.0f) - (left ? 1.0f : 0.0f);

    std::uint32_t mouse_buttons = SDL_GetMouseState(nullptr, nullptr);
    bool mouse_left = (mouse_buttons & SDL_BUTTON(SDL_BUTTON_LEFT)) != 0;
    bool space = keys[SDL_SCANCODE_SPACE] != 0;
    input.active_hold = mouse_left || space;
    input.mouse_left_pressed = mouse_left && !prev_mouse_left;
    input.active_pressed = input.mouse_left_pressed || (space && !prev_space);
    prev_mouse_left = mouse_left;
    prev_space = space;

    if (!mouse_captured) {
      int mx = 0;
      int my = 0;
      SDL_GetMouseState(&mx, &my);
      if (input.mouse_moved_absolute) {
        input.mouse_dx += static_cast<float>(mx - last_abs_mouse_x);
        input.mouse_dy += static_cast<float>(my - last_abs_mouse_y);
        last_abs_mouse_x = mx;
        last_abs_mouse_y = my;
      }
    }

    if (input.reset_cursor) restart_game(engine);

    if (screen == AppScreen::ModeSelect) {
      int win_w = 0;
      int win_h = 0;
      SDL_GetWindowSize(window, &win_w, &win_h);
      int mx_win = 0;
      int my_win = 0;
      SDL_GetMouseState(&mx_win, &my_win);
      int mx = (win_w > 0) ? (mx_win * engine.viewport_w) / win_w : mx_win;
      int my = (win_h > 0) ? (my_win * engine.viewport_h) / win_h : my_win;

      int btn_w = std::max(240, engine.viewport_w / 4);
      int btn_h = 92;
      int gap = 28;
      int total_w = btn_w * 2 + gap;
      int start_x = (engine.viewport_w - total_w) / 2;
      int start_y = engine.viewport_h / 2 - btn_h / 2;
      SDL_Rect btn2d{start_x, start_y, btn_w, btn_h};
      SDL_Rect btn3d{start_x + btn_w + gap, start_y, btn_w, btn_h};

      auto in_rect = [](int x, int y, const SDL_Rect& r) {
        return x >= r.x && y >= r.y && x < (r.x + r.w) && y < (r.y + r.h);
      };
      bool hover2d = in_rect(mx, my, btn2d);
      bool hover3d = in_rect(mx, my, btn3d);

      if (input.mouse_left_pressed && (hover2d || hover3d)) {
        engine.dimension = hover3d ? Dimension::ThreeD : Dimension::TwoD;
        restart_game(engine);
        screen = AppScreen::Playing;
        mouse_captured = desired_capture;
        apply_mouse_capture();
      }

      SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
      set_draw_color(renderer, engine.bg_top);
      SDL_RenderClear(renderer);
      render_vertical_gradient(renderer, engine.viewport_w, engine.viewport_h, engine.bg_top, engine.bg_bottom);

      Color ui = black_or_white_for_contrast(lerp_color(engine.bg_top, engine.bg_bottom, 0.5f));
      Color panel = (ui.r > 127) ? Color{0, 0, 0, 160} : Color{255, 255, 255, 120};
      Color outline = ui;

      SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
      set_draw_color(renderer, panel);
      SDL_RenderFillRect(renderer, &btn2d);
      SDL_RenderFillRect(renderer, &btn3d);

      set_draw_color(renderer, hover2d ? engine.cursor_color : outline);
      SDL_RenderDrawRect(renderer, &btn2d);
      set_draw_color(renderer, hover3d ? engine.cursor_color : outline);
      SDL_RenderDrawRect(renderer, &btn3d);

      int title_scale = 5;
      std::string_view title = "SELECT MODE";
      int title_w = text_width_px(title, title_scale);
      draw_text(renderer, (engine.viewport_w - title_w) / 2, std::max(24, start_y - 130), title, title_scale, ui);

      int btn_scale = 5;
      std::string_view t2d = "2D";
      std::string_view t3d = "3D";
      draw_text(renderer,
                btn2d.x + (btn2d.w - text_width_px(t2d, btn_scale)) / 2,
                btn2d.y + (btn2d.h - text_height_px(btn_scale)) / 2,
                t2d,
                btn_scale,
                ui);
      draw_text(renderer,
                btn3d.x + (btn3d.w - text_width_px(t3d, btn_scale)) / 2,
                btn3d.y + (btn3d.h - text_height_px(btn_scale)) / 2,
                t3d,
                btn_scale,
                ui);

      int hint_scale = 3;
      std::string_view hint = "CLICK A MODE TO START";
      int hint_w = text_width_px(hint, hint_scale);
      draw_text(renderer, (engine.viewport_w - hint_w) / 2, start_y + btn_h + 24, hint, hint_scale, ui);

      SDL_RenderPresent(renderer);
      continue;
    }

    int hovered_icon = -1;
    if (!engine.game_over) {
      engine.time_remaining_s -= dt;
      if (engine.time_remaining_s <= 0.0f) {
        engine.time_remaining_s = 0.0f;
        end_game(engine);
      }
    }

    if (!engine.game_over) {
      engine.cursor.active = input.active_hold;

      Vec2 dir{input.move_x, input.move_y};
      float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
      if (len > 0.001f) {
        dir.x /= len;
        dir.y /= len;
      } else {
        dir = Vec2{0.0f, 0.0f};
      }

      engine.cursor.position.x += dir.x * engine.keyboard_speed_px_s * dt;
      engine.cursor.position.y += dir.y * engine.keyboard_speed_px_s * dt;
      engine.cursor.position.x += input.mouse_dx * engine.mouse_sensitivity;
      engine.cursor.position.y += input.mouse_dy * engine.mouse_sensitivity;
      engine.clamp_cursor();

      if (engine.dimension == Dimension::ThreeD) {
        Camera3D cam = make_camera3d(engine.viewport_w, engine.viewport_h);
        hovered_icon = find_hovered_icon_3d(engine, cam);
      } else {
        hovered_icon = find_hovered_icon(engine);
      }
      if (input.active_pressed && hovered_icon >= 0) {
        Icon& icon = engine.icons[static_cast<std::size_t>(hovered_icon)];
        int count = std::max(1, icon.state_count);
        icon.state = (icon.state + 1) % count;
        if (all_icons_in_second_state(engine)) end_game(engine);
      }

      if (!engine.game_over) {
        if (engine.dimension == Dimension::ThreeD) {
          step_icons_3d(engine, dt);
          Camera3D cam = make_camera3d(engine.viewport_w, engine.viewport_h);
          hovered_icon = find_hovered_icon_3d(engine, cam);
        } else {
          step_icons(engine, dt);
          hovered_icon = find_hovered_icon(engine);
        }
      } else {
        hovered_icon = -1;
      }
    } else {
      engine.cursor.active = false;
    }

    if (engine.dimension == Dimension::ThreeD) {
      if (!ensure_software_frame(renderer, frame3d, engine.viewport_w, engine.viewport_h)) {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
        set_draw_color(renderer, Color{0, 0, 0, 255});
        SDL_RenderClear(renderer);
      } else {
        Camera3D cam = make_camera3d(frame3d.w, frame3d.h);
        render_scene_3d(frame3d, cam, engine, engine.game_over ? -1 : hovered_icon);
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
        set_draw_color(renderer, Color{0, 0, 0, 255});
        SDL_RenderClear(renderer);
        present_software_frame(renderer, frame3d);
      }
    } else {
      SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
      set_draw_color(renderer, engine.bg_top);
      SDL_RenderClear(renderer);
      render_vertical_gradient(renderer, engine.viewport_w, engine.viewport_h, engine.bg_top, engine.bg_bottom);
      render_icons(renderer, engine, hovered_icon);
    }
    render_cursor(renderer, engine, elapsed_s);

    Color hud_color = black_or_white_for_contrast(lerp_color(engine.bg_top, engine.bg_bottom, 0.35f));
    draw_text(renderer, 16, 16, format_time_mm_ss(engine.time_remaining_s), 3, hud_color);

    if (engine.game_over) {
      SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
      set_draw_color(renderer, Color{0, 0, 0, 180});
      SDL_Rect overlay{0, 0, engine.viewport_w, engine.viewport_h};
      SDL_RenderFillRect(renderer, &overlay);

      std::string score_text = "FINAL SCORE: " + std::to_string(engine.final_score);
      int scale = 5;
      int w = text_width_px(score_text, scale);
      int h = text_height_px(scale);
      int x = (engine.viewport_w - w) / 2;
      int y = (engine.viewport_h - h) / 2;
      draw_text(renderer, x, y, score_text, scale, Color{255, 255, 255, 255});

      std::string restart_text = "PRESS R TO RESTART";
      int scale2 = 3;
      int w2 = text_width_px(restart_text, scale2);
      int x2 = (engine.viewport_w - w2) / 2;
      int y2 = y + h + 18;
      draw_text(renderer, x2, y2, restart_text, scale2, Color{255, 255, 255, 255});
    }

    SDL_RenderPresent(renderer);
  }

  if (blank_cursor) {
    SDL_SetCursor(default_cursor);
    SDL_FreeCursor(blank_cursor);
  }
  if (frame3d.texture) SDL_DestroyTexture(frame3d.texture);
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
