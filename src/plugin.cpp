#include <obs-module.h>
#include <graphics/graphics.h>
#include <util/base.h>
#include "update-check.hpp"

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <Xinput.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

OBS_DECLARE_MODULE()

namespace {
using namespace Gdiplus;
constexpr int width = 800;
constexpr int height = 520;
ULONG_PTR gdiplus_token{};

struct Point {
    float x{}, y{};
};

struct Sample {
    Point position;
    double time;
};

enum StickLayer { radar, rim_impact, compass, fiber, layer_count };
constexpr const char *layer_keys[] = {"stick_radar", "stick_rim_impact", "stick_compass",
                                      "stick_fiber"};
constexpr const char *layer_labels[] = {"Radar blips", "Rim impact", "Etched compass", "Fiber optics"};
constexpr const char *impact_prefixes[] = {"rim_left_", "rim_right_"};

struct RimSettings {
    int style{}, trigger{};
    bool trail_color{}, speed_strength{};
    bool scrape{}, release{}, two_tone{};
    int segments{8};
    Color tint{255, 255, 189, 107};
    Color fade_tint{255, 149, 96, 255};
    float threshold{.94f}, cooldown{.18f}, min_speed{4.f}, duration{.45f}, spread{93.f};
    float thickness{2.8f}, halo{};
};

struct StickLayers {
    std::array<Sample, 6> blips{};
    size_t next_blip{};
    double last_blip{-10}, impact_time{-10};
    float impact_angle{};
    float impact_strength{1.f};
    double release_time{-10};
    float release_angle{}, rim_angle{}, scrape_angle{};
    bool at_rim{};
};

struct Settings {
    bool playstation{};
    bool hide{};
    int slot{};
    float left_radius{}, right_radius{}, trail_seconds{};
    Color shell, accent;
    Color glow{0, 0, 0, 0};
    bool full_face_color{};
    bool custom_face_colors{};
    std::array<Color, 4> face_colors;
    std::array<int, 2> well_style{};
    std::array<bool, layer_count> layers{};
    std::array<RimSettings, 2> rim;
    bool grips{};
    Color grip_color{255, 37, 37, 40};
    bool lcd_enabled{true}, lcd_fill{};
    int lcd_mode{};
    float lcd_speed{50}, lcd_size{22};
    Color lcd_color{255, 87, 231, 238};
    std::wstring lcd_text, lcd_path, logo_path;
    bool logo_enabled{};
    float lcd_pan_x{}, lcd_pan_y{}, logo_pan_x{}, logo_pan_y{};
};

constexpr const char *face_color_keys[][4] = {
    {"face_xbox_a", "face_xbox_b", "face_xbox_x", "face_xbox_y"},
    {"face_ps_cross", "face_ps_circle", "face_ps_square", "face_ps_triangle"},
};
constexpr const char *face_color_labels[][4] = {
    {"A color", "B color", "X color", "Y color"},
    {"Cross color", "Circle color", "Square color", "Triangle color"},
};
constexpr long long face_color_defaults[][4] = {
    {0x5ade66, 0x524fff, 0xffaa4b, 0x48dbff},
    {0xffa573, 0x7368ff, 0xd787e6, 0xb5da4b},
};

struct GifPlayback {
    std::unique_ptr<Image> image;
    std::unique_ptr<Bitmap> scaled_frame;
    std::vector<double> frame_ends;
    double started{};
    UINT frame{};
    UINT scaled_index{};
};

constexpr int water_size = 64;
constexpr float water_center = (water_size - 1) * .5f;
constexpr float water_radius = water_center - 1.f;

bool inside_water(int x, int y) {
    const float dx = x - water_center, dy = y - water_center;
    return dx * dx + dy * dy <= water_radius * water_radius;
}

struct WaterSurface {
    std::array<float, water_size * water_size> height{}, previous{};
    Point last_input{};
    float remainder{};
    bool initialized{};
};

struct WellMotion {
    Point position, velocity;
    float spin{}, angle{};
};

struct VoidParticle {
    Point position, velocity;
    float age{}, life{}, size{};
};

constexpr int ink_size = 56;
constexpr float ink_middle = (ink_size - 1) * .5f;
constexpr float ink_radius = ink_middle - 1.5f;
using InkGrid = std::array<float, ink_size * ink_size>;

struct InkFluid {
    InkGrid horizontal{}, vertical{}, dye{};
    Point input{};
    float remainder{};
    bool initialized{};
};

bool inside_ink(int x, int y) {
    const float dx = x - ink_middle, dy = y - ink_middle;
    return dx * dx + dy * dy < ink_radius * ink_radius;
}

float ink_sample(const InkGrid &field, float x, float y) {
    const float dx = x - ink_middle, dy = y - ink_middle;
    const float distance = std::hypot(dx, dy);
    if (distance > ink_radius - .5f) {
        const float scale = (ink_radius - .5f) / distance;
        x = ink_middle + dx * scale;
        y = ink_middle + dy * scale;
    }
    const int ix = int(x), iy = int(y);
    const float fx = x - ix, fy = y - iy;
    const int i = iy * ink_size + ix;
    const float top = field[i] + (field[i + 1] - field[i]) * fx;
    const float bottom = field[i + ink_size] + (field[i + ink_size + 1] - field[i + ink_size]) * fx;
    return top + (bottom - top) * fy;
}

void update_ink(InkFluid &fluid, Point input, float seconds) {
    constexpr float step = 1.f / 60.f;
    if (!fluid.initialized) {
        fluid.initialized = true;
        fluid.input = input;
    }
    fluid.remainder += std::clamp(seconds, 0.f, .08f);
    const int steps = int(fluid.remainder / step);
    if (!steps)
        return;
    fluid.remainder -= steps * step;
    const Point movement{(input.x - fluid.input.x) / steps, (input.y - fluid.input.y) / steps};
    const float speed = std::hypot(movement.x, movement.y) / step;
    const float force = std::min(speed, 7.f);
    for (int frame = 0; frame < steps; ++frame) {
        fluid.input.x += movement.x;
        fluid.input.y += movement.y;
        const float px = ink_middle + fluid.input.x * (ink_radius - 4.f);
        const float py = ink_middle + fluid.input.y * (ink_radius - 4.f);
        InkGrid u{}, v{}, dye{}, pressure{}, divergence{};
        for (int y = 1; y < ink_size - 1; ++y) {
            for (int x = 1; x < ink_size - 1; ++x) {
                if (!inside_ink(x, y))
                    continue;
                const int i = y * ink_size + x;
                const float old_x = x - fluid.horizontal[i] * step;
                const float old_y = y - fluid.vertical[i] * step;
                u[i] = ink_sample(fluid.horizontal, old_x, old_y) * .983f;
                v[i] = ink_sample(fluid.vertical, old_x, old_y) * .983f;
                if (speed < .12f)
                    continue;
                const float dx = x - px, dy = y - py;
                const float d2 = dx * dx + dy * dy;
                if (d2 > 145.f)
                    continue;
                const float stirring = std::exp(-d2 / 22.f);
                const float cross = (dx * movement.y - dy * movement.x) / (speed * step);
                const float curl = std::clamp(cross * .17f, -.7f, .7f) * stirring * force;
                u[i] += stirring * movement.x * 105.f - dy * curl;
                v[i] += stirring * movement.y * 105.f + dx * curl;
                // Paired eddies peel the dye sideways off the stick's wake.
                const float heading_x = movement.x / (speed * step);
                const float heading_y = movement.y / (speed * step);
                for (const float side : {-1.f, 1.f}) {
                    const float ex = dx + heading_x * 3.8f - heading_y * side * 3.1f;
                    const float ey = dy + heading_y * 3.8f + heading_x * side * 3.1f;
                    const float eddy = side * force * .43f * std::exp(-(ex * ex + ey * ey) / 16.f);
                    u[i] -= ey * eddy;
                    v[i] += ex * eddy;
                }
            }
        }
        for (int y = 1; y < ink_size - 1; ++y)
            for (int x = 1; x < ink_size - 1; ++x) {
                const int i = y * ink_size + x;
                if (inside_ink(x, y))
                    divergence[i] = .5f * (u[i + 1] - u[i - 1] + v[i + ink_size] - v[i - ink_size]);
            }
        for (int pass = 0; pass < 9; ++pass)
            for (int y = 1; y < ink_size - 1; ++y)
                for (int x = 1; x < ink_size - 1; ++x) {
                    if (!inside_ink(x, y))
                        continue;
                    const int i = y * ink_size + x;
                    const auto neighbor = [&](int sx, int sy) {
                        return inside_ink(sx, sy) ? pressure[sy * ink_size + sx] : pressure[i];
                    };
                    pressure[i] = .25f * (neighbor(x - 1, y) + neighbor(x + 1, y) + neighbor(x, y - 1) +
                                          neighbor(x, y + 1) - divergence[i]);
                }
        for (int y = 1; y < ink_size - 1; ++y) {
            for (int x = 1; x < ink_size - 1; ++x) {
                if (!inside_ink(x, y))
                    continue;
                const int i = y * ink_size + x;
                u[i] = std::clamp(u[i] - .5f * (pressure[i + 1] - pressure[i - 1]), -45.f, 45.f);
                v[i] =
                    std::clamp(v[i] - .5f * (pressure[i + ink_size] - pressure[i - ink_size]), -45.f, 45.f);
                const float radius = std::hypot(x - ink_middle, y - ink_middle);
                if (radius > ink_radius - 2.f) {
                    const float nx = (x - ink_middle) / radius, ny = (y - ink_middle) / radius;
                    const float outward = std::max(0.f, u[i] * nx + v[i] * ny);
                    u[i] -= nx * outward;
                    v[i] -= ny * outward;
                }
                const float dx = x - px, dy = y - py;
                const float d2 = dx * dx + dy * dy;
                const float added = speed > .12f && d2 < 30.f ? .065f * force * std::exp(-d2 / 7.7f) : 0.f;
                dye[i] =
                    std::min(2.4f, ink_sample(fluid.dye, x - u[i] * step, y - v[i] * step) * .982f + added);
            }
        }
        fluid.horizontal = u;
        fluid.vertical = v;
        fluid.dye = dye;
    }
    fluid.input = input;
}

struct VoidAnimation {
    static constexpr int heat_size = 24;
    std::array<VoidParticle, 64> particles{};
    std::array<float, heat_size * heat_size> heat{};
    InkFluid ink;
    Point last{}, gel{}, gel_velocity{};
    float emission{};
    float click_pulse{};
    unsigned emitted{};
    int style{};
};

struct Overlay {
    std::array<StickLayers, 2> stick_layers{};
    std::array<WellMotion, 2> well_flow{};
    std::array<WaterSurface, 2> water{};
    std::array<VoidAnimation, 2> void_animation{};
    std::mutex mutex;
    Settings settings;
    XINPUT_GAMEPAD pad{};
    bool connected{};
    bool frame_dirty{true};
    double time{};
    std::array<double, 2> trail_visible_until{};
    std::array<std::deque<Sample>, 2> trails;
    std::unique_ptr<Image> skin;
    std::unique_ptr<Image> artwork;
    std::unique_ptr<Bitmap> scaled_artwork;
    std::unique_ptr<Bitmap> face_colors_cache;
    Rect face_colors_bounds;
    GifPlayback lcd_gif, logo_gif;
    double lcd_started{};
    std::vector<BYTE> pixels = std::vector<BYTE>(width * height * 4);
    std::vector<BYTE> completed_pixels = std::vector<BYTE>(width * height * 4);
    std::vector<BYTE> upload_pixels = std::vector<BYTE>(width * height * 4);
    std::mutex completed_mutex;
    bool completed_frame{}, hide_completed{}, hide_texture{}, texture_ready{};
    std::atomic<bool> paint_requested{true};
    std::mutex work_mutex;
    std::condition_variable work_ready;
    float pending_seconds{};
    bool stopping{};
    std::thread worker;
    gs_texture_t *texture{};
};

Color color(long long value) { return Color(255, BYTE(value), BYTE(value >> 8), BYTE(value >> 16)); }

float axis(SHORT value) { return value < 0 ? value / 32768.f : value / 32767.f; }

Point position(const XINPUT_GAMEPAD &pad, size_t index) {
    const float x = axis(index ? pad.sThumbRX : pad.sThumbLX);
    const float y = -axis(index ? pad.sThumbRY : pad.sThumbLY);
    const float length = std::max(1.f, std::hypot(x, y));
    return {x / length, y / length};
}

// Coordinates are in the unscaled 800 x 512 controller artwork.
Point stick_center(bool ps, size_t index) {
    if (ps)
        return index ? Point{526, 269} : Point{273, 269};
    return index ? Point{504, 276} : Point{202, 158};
}

float stick_radius(const Settings &settings, size_t index) {
    return 52.f + ((index ? settings.right_radius : settings.left_radius) - 30.f) * .4f;
}

float shell_coverage(bool ps, int x, int y, float tone = -1.f) {
    const auto outside = [x, y, tone](float cx, float cy, float radius, float legend_radius) {
        const float distance = std::hypot(x - cx, y - cy);
        const float geometry = std::clamp((distance - radius + 2.f) / 3.f, 0.f, 1.f);
        if (tone < 0.f)
            return geometry;
        // Bright plastic in the gap belongs to the shell even inside a button's bounding circle.
        // Keep painted legends protected in the center of each cap.
        const float lit_shell = std::clamp((tone - .36f) / .20f, 0.f, 1.f);
        const float away_from_legend =
            legend_radius > 0.f ? std::clamp((distance - legend_radius) / 3.f, 0.f, 1.f) : 1.f;
        return std::max(geometry, lit_shell * away_from_legend);
    };
    if (ps) {
        return std::min({outside(167, 115, 30, 0), outside(167, 198, 30, 0), outside(123, 156, 29, 0),
                         outside(210, 156, 29, 0), outside(635, 97, 30, 18), outside(693, 154, 30, 19),
                         outside(579, 154, 30, 19), outside(635, 210, 30, 18)});
    }
    return std::min({outside(299, 280, 66, 0), outside(599, 209, 27, 18), outside(651, 157, 27, 18),
                     outside(547, 157, 27, 18), outside(598, 105, 27, 18), outside(400, 80, 32, 28)});
}

void emboss_shell(Bitmap &art, const Settings &settings) {
    const bool ps = settings.playstation;
    const Point left = stick_center(ps, 0), right = stick_center(ps, 1);
    const float rx = stick_radius(settings, 0) / .95f;
    const float rr = stick_radius(settings, 1) / .95f;
    const float aspect = .95f / (467.f / 512.f);
    const auto smooth = [](float v) {
        v = std::clamp(v, 0.f, 1.f);
        return v * v * (3.f - 2.f * v);
    };
    const auto well_distance = [aspect](Point p, float x, float y) {
        return std::hypot(x - p.x, (y - p.y) / aspect);
    };
    const auto merge = [](float a, float b) {
        const float blend = std::max(.23f - std::abs(a - b), 0.f) / .23f;
        return std::max(a, b) + .0575f * blend * blend * std::min(1.f, std::min(a, b) * 9.f);
    };
    const auto height_at = [&](float x, float y) {
        const float sticks = merge(smooth((rx + 14 - well_distance(left, x, y)) / 14),
                                   smooth((rr + 14 - well_distance(right, x, y)) / 14));
        const float face =
            smooth(((ps ? 101.f : 94.f) - std::hypot(x - (ps ? 635.f : 599.f), y - (ps ? 154.f : 157.f))) /
                   (ps ? 13.f : 19.f));
        const float pad = ps ? smooth((100.f - std::hypot(x - 167.f, y - 156.f)) / 15)
                             : smooth((82.f - std::hypot(x - 299.f, y - 280.f)) / 17.f);
        // The PlayStation button islands already exist in the photograph. Keep their
        // relief as the baseline and add only the new transition from the wells.
        const float islands = merge(face, pad);
        return ps ? merge(sticks, islands) - islands : merge(sticks, merge(face, pad) * .36f);
    };

    // Snapshot the finished shell so filling a fixed collar never reads a modified pixel.
    const std::unique_ptr<Bitmap> original(art.Clone(0, 0, 800, 512, PixelFormat32bppARGB));
    if (!original)
        return;
    for (int y = 52; y <= 376; ++y) {
        for (int x = 72; x <= 731; ++x) {
            const float dl = well_distance(left, float(x), float(y));
            const float dr = well_distance(right, float(x), float(y));
            if (dl < rx - 1 || dr < rr - 1)
                continue;
            const bool near_well =
                dl < std::max(rx + 17, ps ? 84.f : 74.f) || dr < std::max(rr + 17, ps ? 84.f : 74.f);
            if (!near_well && (ps || (std::hypot(float(x) - 599.f, float(y) - 157.f) > 101.f &&
                                      std::hypot(float(x) - 299.f, float(y) - 280.f) > 86.f)))
                continue;
            Color current;
            original->GetPixel(x, y, &current);
            if (current.GetA() < 245)
                continue;
            float r = current.GetR(), g = current.GetG(), b = current.GetB();
            const Point center = dl < dr ? left : right;
            const float d = std::min(dl, dr);
            const float cleanup = ps ? 79.f : 69.f;
            if (near_well && d < cleanup) {
                const float sample_radius = cleanup + 3;
                const float inv = 1.f / d;
                const float ux = (x - center.x) * inv, uy = (y - center.y) * inv;
                const float base = std::max({r, g, b});
                float sum_r = 0, sum_g = 0, sum_b = 0, samples = 0;
                for (int offset = -8; offset <= 8; offset += 4) {
                    const int sx = int(std::lround(center.x + ux * sample_radius - uy * offset));
                    const int sy = int(std::lround(center.y + uy * sample_radius + ux * offset));
                    Color sample;
                    if (original->GetPixel(sx, sy, &sample) != Ok || sample.GetA() < 245 ||
                        std::max({sample.GetR(), sample.GetG(), sample.GetB()}) < base * .67f)
                        continue;
                    sum_r += sample.GetR();
                    sum_g += sample.GetG();
                    sum_b += sample.GetB();
                    samples += 1.f;
                }
                if (samples > 0) {
                    const float weight = smooth((cleanup - d) / 10.f) * std::min(1.f, samples / 4.f) *
                                         shell_coverage(ps, x, y);
                    r += (sum_r / samples - r) * weight;
                    g += (sum_g / samples - g) * weight;
                    b += (sum_b / samples - b) * weight;
                }
            }
            const float hi = height_at(float(x + 2), float(y + 2));
            const float lo = height_at(float(x - 2), float(y - 2));
            float relief = (hi - lo) * 44.f;
            // Let the molding fade out at the LCD and leave button legends intact.
            const float sx = 20.f + x * .95f, sy = 53.f + y * (467.f / 512.f);
            if (settings.lcd_enabled) {
                const float left_edge = ps ? 280.f : 313.f, right_edge = ps ? 520.f : 487.f;
                const float top = ps ? 86.f : 158.f, bottom = ps ? 221.f : 224.f;
                const float dx = std::max({left_edge - sx, 0.f, sx - right_edge});
                const float dy = std::max({top - sy, 0.f, sy - bottom});
                relief *= smooth(std::hypot(dx, dy) / 10.f);
            }
            const float material = smooth((std::max({r, g, b}) - 24.f) / 54.f) * shell_coverage(ps, x, y);
            const auto shade = [relief, material](float v) {
                return BYTE(std::clamp(v + relief * material, 0.f, 255.f) + .5f);
            };
            art.SetPixel(x, y, Color(current.GetA(), shade(r), shade(g), shade(b)));
        }
    }
}

std::unique_ptr<Image> finish_artwork(Image &source, Image *skin, Color tint, bool clear_xbox_center = false,
                                      const Settings *settings = nullptr) {
    auto finished = std::make_unique<Bitmap>(800, 512, PixelFormat32bppARGB);
    {
        Graphics graphics(finished.get());
        graphics.DrawImage(&source, Rect(0, 0, 800, 512));
    }
    Bitmap print(800, 512, PixelFormat32bppARGB);
    if (skin) {
        Graphics graphics(&print);
        graphics.DrawImage(skin, Rect(-21, -47, 842, 559));
    }
    for (int y = 0; y < 512; ++y) {
        for (int x = 0; x < 800; ++x) {
            Color original;
            finished->GetPixel(x, y, &original);
            if (!original.GetA())
                continue;
            const float tone =
                (original.GetR() * .21f + original.GetG() * .72f + original.GetB() * .07f) / 255.f;
            const float material = std::clamp((tone - .15f) / .23f, 0.f, 1.f) *
                                   (settings ? shell_coverage(settings->playstation, x, y, tone) : 1.f);
            Color ink(0, 0, 0, 0);
            if (skin)
                print.GetPixel(x, y, &ink);
            const float opacity = ink.GetA() / 255.f;
            const auto channel = [&](BYTE base, BYTE finish, BYTE pattern) {
                const float pigment = (finish * (1.f - opacity) + pattern * opacity) / 255.f;
                const float colored = base * (.08f + .92f * pigment);
                // The original texture sets the lightness of every printed pixel.
                return BYTE(std::clamp(base + (colored - base) * material, 0.f, 255.f));
            };
            finished->SetPixel(x, y,
                               Color(original.GetA(), channel(original.GetR(), tint.GetR(), ink.GetR()),
                                     channel(original.GetG(), tint.GetG(), ink.GetG()),
                                     channel(original.GetB(), tint.GetB(), ink.GetB())));
            if (settings && !settings->playstation && settings->grips && y > 140) {
                const int mirrored = std::min(x, 799 - x);
                const float down = float(y - 145);
                const float seam = 46.f + .40f * down + .00184f * down * down;
                const float slope = .40f + .00368f * down;
                const float edge = (seam - mirrored) / std::hypot(1.f, slope);
                const float coverage = std::clamp(edge + .5f, 0.f, 1.f);
                if (edge > -3.f) {
                    // Staggered micro marks. Both the mold boundary and pattern are mirrored.
                    const float u = float((mirrored + (y / 9 % 2) * 4) % 9) - 4.f;
                    const float v = float(y % 9) - 4.f;
                    const float radius = std::hypot(u, v);
                    const float ring = std::max(0.f, 1.f - std::abs(radius - 2.75f) * 1.5f);
                    const float mark =
                        radius < 2.5f ? std::max(0.f, 1.f - std::abs(std::abs(u) - std::abs(v)) * 1.5f) : 0.f;
                    const float light =
                        (original.GetR() * .21f + original.GetG() * .72f + original.GetB() * .07f) / 255.f;
                    const unsigned noise = (unsigned(mirrored) * 73856093U) ^ (unsigned(y) * 19349663U);
                    const float grain = (float((noise ^ (noise >> 11)) & 15U) / 15.f - .5f) * 2.7f;
                    const float relief = 1.9f * ring + 5.f * mark + grain;
                    const float roll = std::clamp(1.f - std::abs(mirrored - 112.f) / 120.f, 0.f, 1.f);
                    const float bounce = 7.f * roll * roll;
                    const auto rubber = [&](BYTE shell, BYTE pigment) {
                        const float grip = pigment * (.39f + .78f * light) + relief + bounce;
                        const float mixed = shell + (grip - shell) * coverage;
                        const float groove =
                            .86f * std::clamp(1.18f - std::abs(edge - .20f) * .68f, 0.f, 1.f);
                        const float lip = 11.f * std::clamp(1.f - std::abs(edge + 1.75f), 0.f, 1.f);
                        return BYTE(std::clamp(mixed * (1.f - groove) + 5.f * groove + lip, 0.f, 255.f));
                    };
                    Color shell;
                    finished->GetPixel(x, y, &shell);
                    finished->SetPixel(x, y,
                                       Color(shell.GetA(), rubber(shell.GetR(), settings->grip_color.GetR()),
                                             rubber(shell.GetG(), settings->grip_color.GetG()),
                                             rubber(shell.GetB(), settings->grip_color.GetB())));
                }
            }
        }
    }
    if (clear_xbox_center) {
        // Interpolate the adjacent shell on each row and feather the repair.
        for (int y = 163; y <= 230; ++y) {
            Color left, right;
            finished->GetPixel(364, y, &left);
            finished->GetPixel(436, y, &right);
            for (int x = 365; x < 436; ++x) {
                Color old;
                finished->GetPixel(x, y, &old);
                const float across = (x - 364) / 72.f;
                const float amount =
                    std::min({1.f, (x - 364) / 9.f, (436 - x) / 9.f, (y - 163) / 9.f, (230 - y) / 9.f});
                const auto mix = [across, amount](BYTE base, BYTE a, BYTE b) {
                    return BYTE(base + (a + (b - a) * across - base) * amount + .5f);
                };
                finished->SetPixel(x, y,
                                   Color(old.GetA(), mix(old.GetR(), left.GetR(), right.GetR()),
                                         mix(old.GetG(), left.GetG(), right.GetG()),
                                         mix(old.GetB(), left.GetB(), right.GetB())));
            }
        }
    }
    if (settings && !settings->playstation && settings->logo_enabled) {
        // Restore the shell behind the raised display, including the old logo rim.
        for (int y = 34; y <= 129; ++y) {
            Color left, right;
            finished->GetPixel(351, y, &left);
            finished->GetPixel(449, y, &right);
            for (int x = 352; x < 449; ++x) {
                Color old;
                finished->GetPixel(x, y, &old);
                const float mix = (x - 351) / 98.f;
                const float feather = std::clamp((48.f - std::hypot(x - 400.f, y - 80.f)) / 7.f, 0.f, 1.f);
                const auto clean = [mix, feather](BYTE value, BYTE a, BYTE b) {
                    return BYTE(value + (a + (b - a) * mix - value) * feather + .5f);
                };
                finished->SetPixel(x, y,
                                   Color(old.GetA(), clean(old.GetR(), left.GetR(), right.GetR()),
                                         clean(old.GetG(), left.GetG(), right.GetG()),
                                         clean(old.GetB(), left.GetB(), right.GetB())));
            }
        }
    }
    if (settings)
        emboss_shell(*finished, *settings);
    return finished;
}

std::wstring wide_string(const char *text) {
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, nullptr, 0);
    if (count <= 1)
        return {};
    std::wstring result(count, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, result.data(), count);
    result.pop_back();
    return result;
}

void load_gif(GifPlayback &gif_state, const std::wstring &path, double now) {
    gif_state.image.reset();
    gif_state.frame_ends.clear();
    gif_state.frame = 0;
    gif_state.started = now;
    if (path.empty())
        return;
    auto gif = std::make_unique<Image>(path.c_str());
    GUID format{};
    if (gif->GetLastStatus() != Ok || gif->GetRawFormat(&format) != Ok ||
        !IsEqualGUID(format, ImageFormatGIF))
        return;
    GUID frames = FrameDimensionTime;
    const UINT count = std::max(1U, gif->GetFrameCount(&frames));
    if (count > 20000 || !gif->GetWidth() || !gif->GetHeight() || gif->GetWidth() > 4096 ||
        gif->GetHeight() > 4096)
        return;
    const UINT size = gif->GetPropertyItemSize(PropertyTagFrameDelay);
    std::vector<BYTE> storage(size);
    const auto prop = reinterpret_cast<PropertyItem *>(storage.data());
    const bool has_delays = size >= sizeof(PropertyItem) &&
                            gif->GetPropertyItem(PropertyTagFrameDelay, size, prop) == Ok &&
                            prop->type == PropertyTagTypeLong && prop->value;
    double ending = 0;
    for (UINT i = 0; i < count; ++i) {
        DWORD delay = 10;
        if (has_delays && i < prop->length / sizeof(delay))
            std::memcpy(&delay, static_cast<const BYTE *>(prop->value) + i * sizeof(delay), sizeof(delay));
        ending += std::max(2UL, delay) / 100.0;
        gif_state.frame_ends.push_back(ending);
    }
    gif_state.image = std::move(gif);
}

void advance_gif(GifPlayback &gif_state, double now) {
    if (gif_state.frame_ends.size() < 2)
        return;
    const auto &ends = gif_state.frame_ends;
    const double elapsed = std::fmod(now - gif_state.started, ends.back());
    const UINT frame = UINT(std::upper_bound(ends.begin(), ends.end(), elapsed) - ends.begin());
    if (frame != gif_state.frame && frame < ends.size()) {
        GUID frames = FrameDimensionTime;
        if (gif_state.image->SelectActiveFrame(&frames, frame) == Ok)
            gif_state.frame = frame;
    }
}

void update(void *data, obs_data_t *values) {
    auto &overlay = *static_cast<Overlay *>(data);
    Settings settings;
    settings.playstation = obs_data_get_int(values, "layout") == 1;
    for (size_t i = 0; i < settings.layers.size(); ++i)
        settings.layers[i] = obs_data_get_bool(values, layer_keys[i]);
    const bool linked_rim = obs_data_get_bool(values, "rim_linked");
    for (size_t i = 0; i < settings.rim.size(); ++i) {
        const std::string prefix = impact_prefixes[linked_rim ? 0 : i];
        auto &rim = settings.rim[i];
        const auto get = [&](const char *key, long long lo, long long hi) {
            return std::clamp(obs_data_get_int(values, (prefix + key).c_str()), lo, hi);
        };
        rim.style = int(get("style", 0, 4));
        rim.trigger = int(get("trigger", 0, 2));
        rim.trail_color = obs_data_get_bool(values, (prefix + "trail_color").c_str());
        rim.speed_strength = obs_data_get_bool(values, (prefix + "speed_strength").c_str());
        rim.tint = color(get("color", 0, 0xffffff));
        rim.scrape = obs_data_get_bool(values, (prefix + "scrape").c_str());
        rim.release = obs_data_get_bool(values, (prefix + "release").c_str());
        rim.two_tone = obs_data_get_bool(values, (prefix + "two_tone").c_str());
        rim.fade_tint = color(get("fade_color", 0, 0xffffff));
        rim.segments = get("segments", 8, 16) >= 16 ? 16 : 8;
        rim.thickness = float(std::clamp(obs_data_get_double(values, (prefix + "core_width").c_str()), .5, 8.));
        rim.halo = get("halo", 0, 100) / 100.f;
        rim.threshold = get("threshold", 50, 100) / 100.f;
        rim.cooldown = get("cooldown", 0, 1000) / 1000.f;
        rim.min_speed = get("speed", 50, 2000) / 100.f;
        rim.duration = get("duration", 60, 1500) / 1000.f;
        rim.spread = float(get("spread", 5, 180));
    }
    settings.hide = obs_data_get_bool(values, "hide");
    const auto well_style = [](long long value) {
        return (value >= 0 && value <= 8) || (value >= 12 && value <= 14) ? int(value) : 0;
    };
    settings.well_style = {
        well_style(obs_data_get_int(values, "left_void")),
        well_style(obs_data_get_int(values, "right_void")),
    };
    settings.grips = obs_data_get_bool(values, "xbox_grips");
    settings.grip_color = color(obs_data_get_int(values, "grip_color"));
    settings.lcd_enabled = obs_data_get_bool(values, "lcd_enabled");
    const auto lcd_mode = obs_data_get_int(values, "lcd_mode");
    settings.lcd_mode = lcd_mode == 1 || lcd_mode == 2 ? int(lcd_mode) : 0;
    settings.lcd_fill = obs_data_get_int(values, "lcd_fit") == 1;
    const auto pan = [values](const char *key) {
        return float(std::clamp(obs_data_get_int(values, key), -100LL, 100LL)) / 100.f;
    };
    settings.lcd_pan_x = pan("lcd_pan_x");
    settings.lcd_pan_y = pan("lcd_pan_y");
    settings.logo_enabled = obs_data_get_bool(values, "logo_lcd");
    settings.logo_pan_x = pan("logo_pan_x");
    settings.logo_pan_y = pan("logo_pan_y");
    if (settings.logo_enabled)
        settings.logo_path = wide_string(obs_data_get_string(values, "logo_gif"));
    settings.lcd_speed = float(std::clamp(obs_data_get_int(values, "lcd_speed"), 10LL, 200LL));
    settings.lcd_size = float(std::clamp(obs_data_get_int(values, "lcd_size"), 10LL, 64LL));
    settings.lcd_color = color(obs_data_get_int(values, "lcd_text_color"));
    settings.lcd_text = wide_string(obs_data_get_string(values, "lcd_text"));
    if (settings.lcd_enabled && settings.lcd_mode == 1)
        settings.lcd_path = wide_string(obs_data_get_string(values, "lcd_gif"));
    settings.slot = int(obs_data_get_int(values, "slot"));
    settings.left_radius = float(std::clamp(obs_data_get_int(values, "left"), 30LL, 76LL));
    settings.right_radius = float(std::clamp(obs_data_get_int(values, "right"), 30LL, 90LL));
    settings.trail_seconds = float(std::clamp(obs_data_get_int(values, "trail"), 0LL, 1500LL)) / 1000.f;
    constexpr std::array<long long, 7> finishes{0,        0xefefea, 0xefefea, 0x48633d,
                                                0x654a32, 0x3e39ac, 0x906370};
    const auto finish = std::clamp(obs_data_get_int(values, "finish"), 0LL, 6LL);
    settings.shell = color(finish == 0 ? obs_data_get_int(values, "shell") : finishes[finish]);
    settings.accent = color(obs_data_get_int(values, "accent"));
    settings.full_face_color = obs_data_get_int(values, "face_color_style") == 1;
    settings.custom_face_colors = obs_data_get_bool(values, "custom_face_colors");
    for (size_t i = 0; i < settings.face_colors.size(); ++i) {
        const size_t layout = settings.playstation ? 1 : 0;
        settings.face_colors[i] = color(settings.custom_face_colors
                                            ? obs_data_get_int(values, face_color_keys[layout][i])
                                            : face_color_defaults[layout][i]);
    }
    if (obs_data_get_bool(values, "custom_glow"))
        settings.glow = color(obs_data_get_int(values, "glow_color"));

    std::unique_ptr<Image> skin;
    std::unique_ptr<Image> artwork;
    const char *path = obs_data_get_string(values, "skin");
    if (*path) {
        const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, nullptr, 0);
        if (count > 0) {
            std::wstring wide(count, L'\0');
            MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide.data(), count);
            skin = std::make_unique<Image>(wide.c_str());
            if (skin->GetLastStatus() != Ok)
                skin.reset();
        }
        if (!skin)
            blog(LOG_WARNING, "[Gamepad Overlay] Could not load shell skin: %s", path);
    }
    {
        char *asset = obs_module_file(settings.playstation ? "dualshock4.png" : "xbox.png");
        if (asset) {
            const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, asset, -1, nullptr, 0);
            if (count > 0) {
                std::wstring wide(count, L'\0');
                MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, asset, -1, wide.data(), count);
                artwork = std::make_unique<Image>(wide.c_str());
                if (artwork->GetLastStatus() != Ok)
                    artwork.reset();
            }
            if (artwork)
                blog(LOG_INFO, "[gamepad-overlay] Loaded controller artwork: %s", asset);
            bfree(asset);
        }
    }
    if (artwork)
        artwork = finish_artwork(*artwork, skin.get(), settings.shell,
                                 settings.lcd_enabled && !settings.playstation, &settings);
    std::unique_ptr<Bitmap> scaled_artwork;
    if (artwork) {
        auto scaled = std::make_unique<Bitmap>(760, 467, PixelFormat32bppPARGB);
        Graphics graphics(scaled.get());
        graphics.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        if (graphics.DrawImage(artwork.get(), Rect(0, 0, 760, 467)) == Ok)
            scaled_artwork = std::move(scaled);
    }
    std::lock_guard lock(overlay.mutex);
    if (overlay.settings.slot != settings.slot) {
        overlay.pad = {};
        overlay.connected = false;

        overlay.water = {};
        overlay.well_flow = {};
        overlay.void_animation = {};
        overlay.stick_layers = {};
        for (auto &trail : overlay.trails)
            trail.clear();
        overlay.trail_visible_until = {};
    }
    if (settings.layers != overlay.settings.layers)
        overlay.stick_layers = {};
    if (settings.lcd_path != overlay.settings.lcd_path)
        load_gif(overlay.lcd_gif, settings.lcd_path, overlay.time);
    if (settings.logo_path != overlay.settings.logo_path)
        load_gif(overlay.logo_gif, settings.logo_path, overlay.time);
    overlay.lcd_gif.scaled_frame.reset();
    overlay.logo_gif.scaled_frame.reset();
    if (settings.lcd_mode != overlay.settings.lcd_mode || settings.lcd_text != overlay.settings.lcd_text ||
        settings.lcd_enabled != overlay.settings.lcd_enabled)
        overlay.lcd_started = overlay.time;
    overlay.settings = std::move(settings);
    overlay.skin = std::move(skin);
    overlay.artwork = std::move(artwork);
    overlay.scaled_artwork = std::move(scaled_artwork);
    overlay.face_colors_cache.reset();
    overlay.frame_dirty = true;
}

void run_overlay_worker(Overlay &overlay);

void *create(obs_data_t *values, obs_source_t *) {
    auto overlay = std::make_unique<Overlay>();
    update(overlay.get(), values);
    obs_enter_graphics();
    overlay->texture = gs_texture_create(width, height, GS_BGRA, 1, nullptr, GS_DYNAMIC);
    obs_leave_graphics();
    if (!overlay->texture)
        return nullptr;
    try {
        overlay->worker = std::thread(run_overlay_worker, std::ref(*overlay));
    } catch (...) {
        obs_enter_graphics();
        gs_texture_destroy(overlay->texture);
        obs_leave_graphics();
        blog(LOG_ERROR, "[Gamepad Overlay] Could not start the drawing thread.");
        return nullptr;
    }
    return overlay.release();
}

void destroy(void *data) {
    std::unique_ptr<Overlay> overlay(static_cast<Overlay *>(data));
    {
        std::lock_guard lock(overlay->work_mutex);
        overlay->stopping = true;
    }
    overlay->work_ready.notify_one();
    overlay->worker.join();
    obs_enter_graphics();
    gs_texture_destroy(overlay->texture);
    obs_leave_graphics();
}

void update_water(WaterSurface &surface, Point input, float seconds) {
    constexpr float step = 1.f / 120.f;
    constexpr float spring = .33f;
    if (!surface.initialized) {
        surface.last_input = input;
        surface.initialized = true;
    }
    surface.remainder += std::clamp(seconds, 0.f, .08f);
    const int count = int(surface.remainder / step);
    if (!count)
        return;
    surface.remainder -= count * step;
    const Point delta{(input.x - surface.last_input.x) / count, (input.y - surface.last_input.y) / count};
    const float speed = std::hypot(delta.x, delta.y);
    const float impulse = speed > .0014f ? std::min(speed * 2.1f, .16f) : 0.f;
    for (int iteration = 0; iteration < count; ++iteration) {
        const float reach = water_radius - 3.f;
        const float cx = water_center + (surface.last_input.x + delta.x * (iteration + 1)) * reach;
        const float cy = water_center + (surface.last_input.y + delta.y * (iteration + 1)) * reach;
        for (int y = 1; y < water_size - 1; ++y) {
            for (int x = 1; x < water_size - 1; ++x) {
                if (!inside_water(x, y))
                    continue;
                const int i = y * water_size + x;
                const float h = surface.height[i];
                const auto sample = [&](int sx, int sy) {
                    return inside_water(sx, sy) ? surface.height[sy * water_size + sx] : h;
                };
                const float laplacian =
                    sample(x - 1, y) + sample(x + 1, y) + sample(x, y - 1) + sample(x, y + 1) - 4.f * h;
                float next = (.985f * (h - surface.previous[i]) + h + spring * laplacian) * .997f;
                const float dx = x - cx, dy = y - cy;
                const float distance = dx * dx + dy * dy;
                if (impulse > 0 && distance < 36.f) {
                    const float footprint = std::exp(-distance / 7.f);
                    const float direction = (dx * delta.x + dy * delta.y) / (speed * 2.2f);
                    next += impulse * footprint * std::clamp(direction, -1.f, 1.f);
                }
                surface.previous[i] = std::clamp(next, -.85f, .85f);
            }
        }
        surface.height.swap(surface.previous);
    }
    surface.last_input = input;
}

void update_well_motion(WellMotion &motion, Point input, float seconds) {
    const float dt = std::clamp(seconds, 0.f, .15f);
    if (dt <= 0)
        return;
    const float response = -std::expm1(-dt * 8.f);
    const Point old = motion.position;
    motion.position.x += (input.x - old.x) * response;
    motion.position.y += (input.y - old.y) * response;
    const float blend = -std::expm1(-dt * 5.f);
    motion.velocity.x += ((motion.position.x - old.x) / dt - motion.velocity.x) * blend;
    motion.velocity.y += ((motion.position.y - old.y) / dt - motion.velocity.y) * blend;
    const float torque = old.x * motion.velocity.y - old.y * motion.velocity.x;
    motion.spin = motion.spin * std::exp(-dt * 2.2f) + torque * dt * 1.45f;
    motion.angle = std::remainder(motion.angle + (motion.spin + .055f) * dt, 6.2831853f);
}

float speck(unsigned seed);

void update_void_animation(VoidAnimation &animation, int style, Point input, float seconds) {
    if (animation.style != style) {
        animation = {};
        animation.style = style;
        animation.last = input;
    }
    const float dt = std::clamp(seconds, 0.f, .08f);
    if (dt <= 0 || style < 4)
        return;
    if (style == 14) {
        constexpr int size = VoidAnimation::heat_size;
        const float decay = std::exp(-dt * 1.15f);
        for (auto &heat : animation.heat)
            heat *= decay;
        const float px = (input.x + 1) * (size - 1) / 2;
        const float py = (input.y + 1) * (size - 1) / 2;
        for (int y = std::max(0, int(py) - 1); y <= std::min(size - 1, int(py) + 2); ++y) {
            for (int x = std::max(0, int(px) - 1); x <= std::min(size - 1, int(px) + 2); ++x) {
                const float dx = x - px, dy = y - py;
                auto &heat = animation.heat[y * size + x];
                heat = std::min(1.f, heat + dt * 3.f * std::exp(-(dx * dx + dy * dy) * 1.35f));
            }
        }
        return;
    }
    if (style == 5) {
        const int steps = std::max(1, int(std::ceil(dt * 140)));
        const float step = dt / steps;
        for (int i = 0; i < steps; ++i) {
            animation.gel_velocity.x +=
                ((input.x - animation.gel.x) * 96.f - animation.gel_velocity.x * 7.7f) * step;
            animation.gel_velocity.y +=
                ((input.y - animation.gel.y) * 96.f - animation.gel_velocity.y * 7.7f) * step;
            animation.gel.x += animation.gel_velocity.x * step;
            animation.gel.y += animation.gel_velocity.y * step;
        }
        return;
    }
    if (style == 4) {
        update_ink(animation.ink, input, dt);
        return;
    }
    if (style != 6)
        return;
    for (auto &particle : animation.particles) {
        if (particle.age >= particle.life)
            continue;
        particle.age += dt;
        const float turn = .18f * dt;
        const Point velocity = particle.velocity;
        const float drag = std::exp(-1.65f * dt);
        particle.velocity.x = (velocity.x - velocity.y * turn) * drag;
        particle.velocity.y = (velocity.y + velocity.x * turn) * drag - .26f * dt;
        particle.position.x += particle.velocity.x * dt;
        particle.position.y += particle.velocity.y * dt;
    }

    const Point delta{input.x - animation.last.x, input.y - animation.last.y};
    const float speed = std::hypot(delta.x, delta.y) / dt;
    if (speed > .16f)
        animation.emission += std::min(speed * 29.f, 100.f) * dt;
    const int emit = int(animation.emission);
    animation.emission -= emit;
    for (int i = 0; i < emit; ++i) {
        const unsigned seed = ++animation.emitted;
        auto &p = animation.particles[(seed - 1) % animation.particles.size()];
        const float angle = speck(seed * 3631U) * 6.2831853f;
        const float scatter = speck(seed * 1939U);
        const float t = float(i + 1) / emit;
        p.position = {animation.last.x + delta.x * t, animation.last.y + delta.y * t};
        const float kick = .79f * (.4f + scatter);
        const float departure = std::min(speed, 4.f) * .17f;
        const float distance = std::max(.0001f, std::hypot(delta.x, delta.y));
        p.velocity = {std::cos(angle) * kick - delta.x / distance * departure,
                      std::sin(angle) * kick - delta.y / distance * departure};
        p.age = 0;
        p.life = .19f + scatter * .59f;
        p.size = .013f + .017f * scatter;
    }
    animation.last = input;
}

bool advance_stick_layers(StickLayers &layer, const Settings &settings, const RimSettings &rim,
                          Point previous, Point input,
                          double now, float seconds) {
    const float travel = std::hypot(input.x, input.y);
    if (settings.layers[radar] && now - layer.last_blip > .13 &&
        travel > .35f && std::hypot(input.x - previous.x, input.y - previous.y) > 4.2f * seconds) {
        layer.blips[layer.next_blip++ % layer.blips.size()] = {input, now};
        layer.last_blip = now;
    }
    bool dirty = settings.layers[radar];
    if (settings.layers[rim_impact]) {
        const bool was_at_rim = layer.at_rim;
        const float direction = std::atan2(input.y, input.x) * 57.2957795f;
        if (!layer.at_rim && travel >= rim.threshold - .00001f) {
            layer.at_rim = true;
            const float speed = std::hypot(input.x - previous.x, input.y - previous.y) /
                                std::max(.001f, seconds);
            if (now - layer.impact_time >= rim.cooldown && (rim.trigger != 1 || speed >= rim.min_speed)) {
                layer.impact_angle = direction;
                layer.impact_time = now;
                layer.impact_strength = rim.speed_strength ? std::clamp(.35f + speed / 12.f, .35f, 1.f) : 1.f;
            }
        } else if (travel < rim.threshold - .09f) {
            layer.at_rim = false;
        }
        if (rim.release && was_at_rim && !layer.at_rim) {
            layer.release_time = now;
            layer.release_angle = layer.rim_angle;
        }
        const float previous_scrape = layer.scrape_angle;
        if (rim.scrape) {
            const float target = layer.at_rim && was_at_rim
                ? std::clamp(std::remainder(direction - layer.rim_angle, 360.f) * .10f /
                             std::max(.001f, seconds), -rim.spread, rim.spread)
                : 0.f;
            layer.scrape_angle += (target - layer.scrape_angle) * -std::expm1(-seconds * 15.f);
            if (std::abs(layer.scrape_angle) < .5f)
                layer.scrape_angle = 0.f;
            dirty |= previous_scrape != layer.scrape_angle;
        }
        if (layer.at_rim)
            layer.rim_angle = direction;
        dirty |= was_at_rim != layer.at_rim || now - seconds - layer.impact_time < rim.duration;
        dirty |= rim.release && now - seconds - layer.release_time < rim.duration;
    }
    return dirty;
}

void advance_overlay(Overlay &overlay, float seconds) {
    XINPUT_STATE state{};
    const int slot = overlay.settings.slot;
    const bool connected =
        slot >= 0 && slot < XUSER_MAX_COUNT && XInputGetState(DWORD(slot), &state) == ERROR_SUCCESS;
    const auto pad = connected ? state.Gamepad : XINPUT_GAMEPAD{};
    const auto previous_pad = overlay.pad;
    const WORD newly_pressed = pad.wButtons & ~overlay.pad.wButtons;
    overlay.frame_dirty |= connected != overlay.connected ||
                           std::memcmp(&overlay.pad, &pad, sizeof(pad)) != 0;
    overlay.connected = connected;
    overlay.pad = pad;
    const double previous_time = overlay.time;
    overlay.time += seconds;
    for (auto *gif : {&overlay.lcd_gif, &overlay.logo_gif}) {
        const UINT previous_frame = gif->frame;
        advance_gif(*gif, overlay.time);
        overlay.frame_dirty |= previous_frame != gif->frame;
    }
    overlay.frame_dirty |= overlay.settings.lcd_enabled && overlay.settings.lcd_mode == 2 &&
                           !overlay.settings.lcd_text.empty();
    for (size_t i = 0; i < overlay.trails.size(); ++i) {
        const int style = overlay.settings.well_style[i];
        const Point input = position(overlay.pad, i);
        overlay.frame_dirty |= style != 0;
        update_void_animation(overlay.void_animation[i], connected ? style : 0, input, seconds);
        auto &pulse = overlay.void_animation[i].click_pulse;
        const WORD thumb = i ? XINPUT_GAMEPAD_RIGHT_THUMB : XINPUT_GAMEPAD_LEFT_THUMB;
        pulse = (newly_pressed & thumb) ? 1.f : std::max(0.f, pulse - seconds * 4.f);
        auto &surface = overlay.water[i];
        auto &flow = overlay.well_flow[i];
        if (connected && style == 1)
            update_water(surface, input, seconds);
        else if (surface.initialized)
            surface = {};
        if (connected && (style > 1 || overlay.settings.layers[fiber]))
            update_well_motion(flow, input, seconds);
        else
            flow = {};
        if (connected) {
            overlay.frame_dirty |= advance_stick_layers(overlay.stick_layers[i], overlay.settings, overlay.settings.rim[i],
                                                        position(previous_pad, i), input, overlay.time, seconds);
            if (overlay.settings.layers[fiber])
                overlay.frame_dirty |= std::hypot(flow.velocity.x, flow.velocity.y) > .01f;
        } else {
            overlay.stick_layers[i] = {};
        }
        auto &trail = overlay.trails[i];
        if (!connected || overlay.settings.trail_seconds == 0) {
            trail.clear();
            continue;
        }
        while (!trail.empty() &&
               (overlay.time - trail.front().time > overlay.settings.trail_seconds || trail.size() >= 512))
            trail.pop_front();
        if (!trail.empty()) {
            const Point last = trail.back().position;
            const float radius = overlay.artwork ? stick_radius(overlay.settings, i)
                                                 : (i ? overlay.settings.right_radius : overlay.settings.left_radius);
            const float threshold = .2f / (radius - 5.f);
            const float dx = input.x - last.x, dy = input.y - last.y;
            if (dx * dx + dy * dy >= threshold * threshold)
                overlay.trail_visible_until[i] = overlay.time + overlay.settings.trail_seconds;
        }
        overlay.frame_dirty |= previous_time < overlay.trail_visible_until[i];
        trail.push_back({input, overlay.time});
    }
}

void tick(void *data, float seconds) {
    auto &overlay = *static_cast<Overlay *>(data);
    {
        std::lock_guard lock(overlay.work_mutex);
        overlay.pending_seconds += seconds;
    }
    overlay.work_ready.notify_one();
}

void circle(Graphics &g, Point p, float radius, Color fill, Color border) {
    SolidBrush brush(fill);
    Pen pen(border, 2.f);
    g.FillEllipse(&brush, p.x - radius, p.y - radius, radius * 2, radius * 2);
    g.DrawEllipse(&pen, p.x - radius, p.y - radius, radius * 2, radius * 2);
}

void label(Graphics &g, const wchar_t *text, Point p, float size, Color color) {
    FontFamily family(L"Segoe UI Symbol");
    Font font(&family, size, FontStyleBold, UnitPixel);
    StringFormat centered;
    centered.SetAlignment(StringAlignmentCenter);
    centered.SetLineAlignment(StringAlignmentCenter);
    SolidBrush brush(color);
    g.DrawString(text, -1, &font, PointF(p.x, p.y), &centered, &brush);
}

Color shade(Color color, float factor) {
    return Color(255, BYTE(color.GetR() * factor), BYTE(color.GetG() * factor), BYTE(color.GetB() * factor));
}

void shell(Graphics &g, const Overlay &overlay) {
    if (overlay.skin) {
        g.DrawImage(overlay.skin.get(), Rect(0, 0, width, height));
        return;
    }
    const bool ps = overlay.settings.playstation;
    const Color face = overlay.settings.shell;
    GraphicsPath body;
    if (ps) {
        const PointF contour[] = {{194, 107}, {250, 96},  {291, 116}, {400, 116}, {509, 116}, {550, 96},
                                  {606, 107}, {678, 108}, {706, 161}, {719, 222}, {744, 307}, {769, 435},
                                  {735, 457}, {690, 497}, {647, 461}, {609, 404}, {572, 350}, {543, 336},
                                  {501, 338}, {455, 340}, {345, 340}, {299, 338}, {257, 336}, {228, 350},
                                  {191, 404}, {153, 461}, {110, 497}, {65, 457},  {31, 435},  {56, 307},
                                  {81, 222},  {94, 161},  {122, 108}, {194, 107}};
        body.AddBeziers(contour, static_cast<INT>(std::size(contour)));
    } else {
        const PointF contour[] = {{400, 100}, {484, 100}, {544, 84},  {603, 105}, {680, 128}, {697, 185},
                                  {711, 253}, {728, 327}, {752, 415}, {722, 444}, {696, 473}, {657, 465},
                                  {627, 445}, {591, 420}, {559, 369}, {530, 343}, {492, 315}, {308, 315},
                                  {270, 343}, {241, 369}, {209, 420}, {173, 445}, {143, 465}, {104, 473},
                                  {78, 444},  {48, 415},  {72, 327},  {89, 253},  {103, 185}, {120, 128},
                                  {197, 105}, {256, 84},  {316, 100}, {400, 100}};
        body.AddBeziers(contour, static_cast<INT>(std::size(contour)));
    }
    body.CloseFigure();
    LinearGradientBrush matte(PointF(0, 100), PointF(0, 475), face, shade(face, .82f));
    Pen seam(shade(face, .67f), 2.f);
    g.FillPath(&matte, &body);
    g.DrawPath(&seam, &body);

    SolidBrush dark(Color(255, 30, 32, 35));
    if (ps) {
        GraphicsPath center;
        const PointF insert[] = {{261, 219}, {284, 208}, {306, 220}, {325, 233}, {355, 252},
                                 {445, 252}, {475, 233}, {494, 220}, {516, 208}, {539, 219},
                                 {584, 249}, {599, 296}, {608, 402}, {573, 351}, {542, 338},
                                 {501, 340}, {455, 342}, {345, 342}, {299, 340}, {258, 338},
                                 {227, 351}, {192, 402}, {201, 296}, {216, 249}, {261, 219}};
        center.AddBeziers(insert, static_cast<INT>(std::size(insert)));
        center.CloseFigure();
        g.FillPath(&dark, &center);
        GraphicsPath touchpad;
        const PointF pad[] = {{278, 120}, {321, 115}, {479, 115}, {522, 120}, {532, 121},
                              {535, 130}, {532, 141}, {530, 154}, {522, 189}, {513, 202},
                              {500, 221}, {300, 221}, {287, 202}, {278, 189}, {270, 154},
                              {268, 141}, {265, 130}, {268, 121}, {278, 120}};
        touchpad.AddBeziers(pad, static_cast<INT>(std::size(pad)));
        touchpad.CloseFigure();
        SolidBrush padPaint(shade(face, .92f));
        g.FillPath(&padPaint, &touchpad);
        g.DrawPath(&seam, &touchpad);
        for (int x = 382; x <= 418; x += 9)
            g.FillEllipse(&dark, x, 221, 3, 3);
    }
    circle(g, {400.f, ps ? 268.f : 138.f}, ps ? 13.f : 20.f, Color(255, 40, 42, 46), Color(255, 68, 70, 73));
    label(g, ps ? L"PS" : L"X", {400.f, ps ? 268.f : 138.f}, 14.f, Color(255, 230, 231, 234));
}

void button(Graphics &g, const Overlay &overlay, Point p, const wchar_t *text, WORD mask,
            float radius = 18.f) {
    const bool pressed = (overlay.pad.wButtons & mask) != 0;
    circle(g, p, radius,
           pressed ? (overlay.settings.glow.GetA() ? overlay.settings.glow : overlay.settings.accent)
                   : Color(255, 23, 28, 38),
           pressed ? Color(255, 245, 247, 255) : Color(255, 78, 86, 103));
    label(g, text, p, radius, pressed ? Color(255, 10, 13, 20) : Color(255, 236, 240, 247));
}

void trigger(Graphics &g, Point seam, float half_width, BYTE value, Color custom) {
    const float x = seam.x;
    const float y = seam.y;
    const float w = half_width;
    GraphicsPath strip;
    strip.AddBezier(x - w, y + 3, x - w * .79f, y - 15, x + w * .79f, y - 15, x + w, y + 3);
    strip.AddBezier(x + w, y + 3, x + w * .52f, y - 6, x - w * .52f, y - 6, x - w, y + 3);
    strip.CloseFigure();
    const Color active = custom.GetA() ? custom : Color(235, 244, 255);
    const auto level = [value](int dark, int light) { return BYTE(dark + (light - dark) * value / 255); };
    LinearGradientBrush surface(
        PointF(x, y - 12), PointF(x, y + 4),
        Color(255, level(29, active.GetR()), level(30, active.GetG()), level(32, active.GetB())),
        Color(255, level(8, active.GetR() * 4 / 5), level(8, active.GetG() * 4 / 5),
              level(10, active.GetB() * 4 / 5)));
    g.FillPath(&surface, &strip);
    Pen edge(Color(255, level(27, 200), level(28, 224), level(29, 251)), 1.f);
    g.DrawPath(&edge, &strip);
    Pen split(Color(255, 12, 12, 14), 1.f);
    g.DrawBezier(&split, x - w, y + 3, x - w * .52f, y - 6, x + w * .52f, y - 6, x + w, y + 3);
}

Point plot(Point p, Point center, float radius) { return {center.x + p.x * radius, center.y + p.y * radius}; }

float speck(unsigned seed) {
    seed ^= seed >> 16;
    seed *= 0x7feb352dU;
    seed ^= seed >> 15;
    return float(seed & 0xffffU) / 65535.f;
}

void draw_water(Graphics &g, const WaterSurface &surface, Point center, float radius) {
    std::array<BYTE, water_size * water_size * 4> pixels{};
    for (int y = 0; y < water_size; ++y) {
        for (int x = 0; x < water_size; ++x) {
            const int i = y * water_size + x;
            const float h = surface.height[i];
            const auto sample = [&](int sx, int sy) {
                return inside_water(sx, sy) ? surface.height[sy * water_size + sx] : h;
            };
            const float nx = (sample(x - 1, y) - sample(x + 1, y)) * 11.f;
            const float ny = (sample(x, y - 1) - sample(x, y + 1)) * 11.f;
            const float u = (x - water_center) / water_radius;
            const float v = (y - water_center) / water_radius;
            const float reflected_x = u * .42f + nx + .24f;
            const float reflected_y = v * .55f + ny + .48f;
            const float softbox =
                std::exp(-reflected_x * reflected_x * 4.f - reflected_y * reflected_y * 45.f);
            const float agitation = std::min(1.f, std::hypot(nx, ny) * 2.5f);
            const float diffuse = 2.f + 3.f * std::max(0.f, -v) + 8.f * agitation;
            const float light = diffuse + softbox * (16.f + 91.f * agitation);
            pixels[i * 4] = BYTE(std::min(255.f, light * 1.09f));
            pixels[i * 4 + 1] = BYTE(std::min(255.f, light * 1.16f));
            pixels[i * 4 + 2] = BYTE(std::min(255.f, light * .56f));
            pixels[i * 4 + 3] = 255;
        }
    }
    Bitmap water(water_size, water_size, water_size * 4, PixelFormat32bppARGB, pixels.data());
    const auto saved = g.Save();
    g.SetInterpolationMode(InterpolationModeHighQualityBilinear);
    g.DrawImage(&water, RectF(center.x - radius, center.y - radius, radius * 2, radius * 2));
    g.Restore(saved);
}

void draw_ink(Graphics &g, const InkFluid &fluid, Point center, float radius) {
    std::array<BYTE, ink_size * ink_size * 4> pixels{};
    for (int y = 0; y < ink_size; ++y) {
        for (int x = 0; x < ink_size; ++x) {
            const int i = y * ink_size + x;
            const float dx = (x - ink_middle) / ink_radius, dy = (y - ink_middle) / ink_radius;
            const float light = std::max(0.f, 1.f - .55f * std::hypot(dx + .32f, dy + .42f));
            const float dye = fluid.dye[i];
            const float opacity = 1.f - std::exp(-dye * 1.8f);
            const float edge = inside_ink(x, y) ? fluid.dye[i - 1] - fluid.dye[i + 1] +
                                                      fluid.dye[i - ink_size] - fluid.dye[i + ink_size]
                                                : 0.f;
            const float scattering =
                opacity * (.55f + .45f * light) * (.86f + .14f * std::clamp(edge * 2.f, -1.f, 1.f));
            pixels[i * 4] = BYTE(11 + 196 * scattering);
            pixels[i * 4 + 1] = BYTE(8 + 145 * scattering + 34 * scattering * scattering);
            pixels[i * 4 + 2] = BYTE(7 + 96 * scattering + 57 * scattering * scattering);
            pixels[i * 4 + 3] = 255;
        }
    }
    Bitmap volume(ink_size, ink_size, ink_size * 4, PixelFormat32bppARGB, pixels.data());
    const auto state = g.Save();
    g.SetInterpolationMode(InterpolationModeHighQualityBilinear);
    g.DrawImage(&volume, RectF(center.x - radius, center.y - radius, radius * 2, radius * 2));
    g.Restore(state);
}

void draw_jelly(Graphics &g, const VoidAnimation &animation, Point center, float radius) {
    const Point gel = animation.gel;
    const float speed = std::hypot(animation.gel_velocity.x, animation.gel_velocity.y);
    const float wobble = std::min(.12f, speed * .026f);
    const float direction = std::atan2(animation.gel_velocity.y, animation.gel_velocity.x);
    SolidBrush base(Color(255, 8, 23, 27));
    g.FillEllipse(&base, center.x - radius, center.y - radius, radius * 2, radius * 2);
    std::array<PointF, 48> rim;
    for (size_t i = 0; i < rim.size(); ++i) {
        const float angle = float(i) * (6.2831853f / rim.size());
        const float x = std::cos(angle), y = std::sin(angle);
        const float contour = .89f + .072f * std::clamp(gel.x * x + gel.y * y, -1.f, 1.f) +
                              wobble * std::cos(2.f * (angle - direction)) * .48f;
        rim[i] = PointF(center.x + x * radius * contour, center.y + y * radius * contour);
    }
    GraphicsPath meniscus;
    meniscus.AddClosedCurve(rim.data(), int(rim.size()), .38f);
    PathGradientBrush fill(&meniscus);
    fill.SetCenterPoint(
        PointF(center.x + gel.x * radius * .28f, center.y - radius * .2f + gel.y * radius * .28f));
    fill.SetCenterColor(Color(255, 37, 91, 85));
    Color edge(255, 9, 31, 35);
    INT count = 1;
    fill.SetSurroundColors(&edge, &count);
    g.FillPath(&fill, &meniscus);
    LinearGradientBrush gloss(PointF(center.x, center.y - radius), PointF(center.x, center.y + radius),
                              Color(146, 145, 224, 201), Color(30, 56, 119, 122));
    Pen glint(&gloss, 1.6f);
    g.DrawPath(&glint, &meniscus);
}

void draw_embers(Graphics &g, const VoidAnimation &animation, Point center, float radius) {
    for (const auto &p : animation.particles) {
        if (p.age >= p.life)
            continue;
        const float heat = 1.f - p.age / p.life;
        const Point anchor = plot(p.position, center, radius - 5);
        const float size = std::max(.65f, p.size * radius * (.55f + heat * .55f));
        const BYTE alpha = BYTE(215.f * heat * std::sqrt(heat));
        if (heat > .65f) {
            Pen streak(Color(BYTE(alpha * .44f), 255, 102, 25), std::max(.85f, size * .57f));
            const float length = radius * .11f * (heat - .45f);
            g.DrawLine(&streak, anchor.x - p.velocity.x * length, anchor.y - p.velocity.y * length, anchor.x,
                       anchor.y);
        }
        SolidBrush halo(Color(BYTE(alpha * .24f), 240, 55, 16));
        g.FillEllipse(&halo, anchor.x - size, anchor.y - size, size * 2, size * 2);
        SolidBrush core(Color(alpha, 255, BYTE(45 + heat * 177), BYTE(12 + heat * heat * 150)));
        g.FillEllipse(&core, anchor.x - size * .45f, anchor.y - size * .45f, size * .9f, size * .9f);
    }
}

void draw_gravity(Graphics &g, const WellMotion &flow, Point center, float radius) {
    const float pull = .09f + .65f * std::min(1.f, std::hypot(flow.position.x, flow.position.y));
    const Point lens{flow.position.x * .77f, flow.position.y * .77f};
    const auto warp = [&](float x, float y) {
        const float dx = lens.x - x, dy = lens.y - y;
        const float distance = dx * dx + dy * dy;
        const float edge = std::clamp(1.f - (x * x + y * y) * .53f, 0.f, 1.f);
        const float strength = pull * edge * std::exp(-distance * 2.3f);
        const float spin = std::clamp(flow.spin, -.65f, .65f) * .26f;
        return PointF(center.x + radius * (x + (dx - dy * spin) * strength),
                      center.y + radius * (y + (dy + dx * spin) * strength));
    };
    GraphicsPath well;
    well.AddEllipse(center.x - radius, center.y - radius, radius * 2, radius * 2);
    PathGradientBrush light(&well);
    light.SetCenterPoint(PointF(center.x + lens.x * radius * .68f, center.y + lens.y * radius * .68f));
    light.SetCenterColor(Color(123, 137, 123, 219));
    Color rim(15, 112, 107, 181);
    INT count = 1;
    light.SetSurroundColors(&rim, &count);
    Pen wire(&light, .85f);
    for (int axis = 0; axis < 2; ++axis) {
        for (int line = -5; line <= 5; ++line) {
            const float fixed = line * .21f;
            std::array<PointF, 29> points;
            for (size_t i = 0; i < points.size(); ++i) {
                const float along = -1.13f + 2.26f * float(i) / float(points.size() - 1);
                points[i] = axis ? warp(fixed, along) : warp(along, fixed);
            }
            g.DrawCurve(&wire, points.data(), int(points.size()), .4f);
        }
    }
}

void draw_extra_well(Graphics &g, int style, const WellMotion &flow,
                     const VoidAnimation &animation, Point center, float radius) {
    const float travel = std::min(1.f, std::hypot(flow.position.x, flow.position.y));
    const float speed = std::min(1.f, std::hypot(flow.velocity.x, flow.velocity.y) * .32f);
    const Point focus = plot(flow.position, center, radius - 5);
    const float angle = std::atan2(flow.position.y, flow.position.x);
    switch (style) {
    case 8: { // Phosphor CRT
        SolidBrush glass(Color(255, 2, 13, 8));
        g.FillEllipse(&glass, center.x - radius, center.y - radius, radius * 2, radius * 2);
        Pen scan(Color(49, 55, 169, 102), 1.f);
        for (float y = center.y - radius; y < center.y + radius; y += 4.f)
            g.DrawLine(&scan, center.x - radius, y, center.x + radius, y);
        Pen reticle(Color(90, 56, 184, 104), 1.f);
        g.DrawLine(&reticle, center.x - radius, center.y, center.x + radius, center.y);
        g.DrawLine(&reticle, center.x, center.y - radius, center.x, center.y + radius);
        const float pulse = animation.click_pulse;
        if (pulse > 0) {
            Pen flash(Color(BYTE(190 * pulse), 147, 255, 186), 2.f);
            const float ring = 5.f + (1.f - pulse) * radius * .6f;
            g.DrawEllipse(&flash, focus.x - ring, focus.y - ring, ring * 2, ring * 2);
        }
        break;
    }
    case 12: { // Pressure glass
        const float pressure = std::clamp(travel + speed * .35f + animation.click_pulse * .45f, 0.f, 1.f);
        const float dent = radius * (.21f + pressure * .13f);
        const float ux = travel > .015f ? std::cos(angle) : 0.f;
        const float uy = travel > .015f ? std::sin(angle) : 0.f;
        GraphicsPath contour;
        contour.AddEllipse(focus.x - dent, focus.y - dent, dent * 2, dent * 2);
        PathGradientBrush cavity(&contour);
        cavity.SetCenterPoint(PointF(focus.x + ux * dent * .22f, focus.y + uy * dent * .22f));
        cavity.SetCenterColor(Color(255, 2, 4, 8));
        Color edge_color(BYTE(43 + pressure * 58), 86, 119, 148);
        INT colors = 1;
        cavity.SetSurroundColors(&edge_color, &colors);
        g.FillPath(&cavity, &contour);
        if (pressure > .02f) {
            const float degrees = angle * 180.f / 3.14159265f;
            Pen inner_light(Color(BYTE(170 * pressure), 178, 220, 245), 1.5f);
            g.DrawArc(&inner_light, focus.x - dent, focus.y - dent, 2 * dent, 2 * dent,
                      degrees + 127.f, 106.f);
            const float edge_pressure = std::clamp((travel - .53f) / .47f, 0.f, 1.f);
            const float rim_radius = radius - 2.f;
            Pen rim(Color(BYTE(190 * edge_pressure), 147, 203, 239), 1.6f);
            const float spread = 20.f + edge_pressure * 48.f;
            g.DrawArc(&rim, center.x - rim_radius, center.y - rim_radius, 2 * rim_radius, 2 * rim_radius,
                      degrees - spread / 2.f, spread);
        }
        break;
    }
    case 13: { // Vector grid
        Pen grid(Color(143, 63, 182, 209), 1.f);
        for (int axis = 0; axis < 2; ++axis) {
            for (int line = -4; line <= 4; ++line) {
                PointF points[17];
                for (int i = 0; i <= 16; ++i) {
                    const float u = (i - 8) * radius / 8.f, v = line * radius / 4.f;
                    const float x = center.x + (axis ? v : u), y = center.y + (axis ? u : v);
                    const float dx = focus.x - x, dy = focus.y - y;
                    const float d = std::hypot(dx, dy) / radius;
                    const float bend = (.28f * travel + .16f * speed * std::sin(d * 15.f)) /
                                       (1.f + 6.f * d * d);
                    points[i] = PointF(x + dx * bend, y + dy * bend);
                }
                g.DrawLines(&grid, points, int(std::size(points)));
            }
        }
        break;
    }
    case 14: { // Thermal trail
        constexpr int size = VoidAnimation::heat_size;
        std::array<BYTE, size * size * 4> pixels{};
        const auto channel = [](float value) { return BYTE(255.f * std::clamp(value, 0.f, 1.f)); };
        for (size_t i = 0; i < animation.heat.size(); ++i) {
            const float heat = animation.heat[i];
            pixels[i * 4] = channel(heat * 1.5f - .14f) - channel(heat * 1.5f - .50f) +
                            channel(heat * 2.f - 1.5f);
            pixels[i * 4 + 1] = channel(heat * 1.8f - .63f);
            pixels[i * 4 + 2] = channel(heat * 2.3f);
            pixels[i * 4 + 3] = 255;
        }
        Bitmap thermal(size, size, size * 4, PixelFormat32bppARGB, pixels.data());
        const auto saved = g.Save();
        g.SetInterpolationMode(InterpolationModeBilinear);
        g.DrawImage(&thermal, RectF(center.x - radius, center.y - radius, radius * 2, radius * 2));
        g.Restore(saved);
        break;
    }
    }
}

void draw_well_effect(Graphics &g, const Overlay &overlay, size_t index, Point center, float radius) {
    const int style = overlay.settings.well_style[index];
    if (!style)
        return;

    const WellMotion &flow = overlay.well_flow[index];
    const Point delta{flow.velocity.x * .24f, flow.velocity.y * .24f};
    const float energy = std::min(1.f, std::hypot(delta.x, delta.y));
    const float time = float(std::fmod(overlay.time, 4096.0));
    const Point cursor = plot(flow.position, center, radius - 5);
    const auto dot = [&g](Point p, float size, Color color) {
        SolidBrush brush(color);
        g.FillEllipse(&brush, p.x - size * .5f, p.y - size * .5f, size, size);
    };

    if (style >= 8) {
        draw_extra_well(g, style, flow, overlay.void_animation[index], center, radius);
    } else if (style == 1) {
        draw_water(g, overlay.water[index], center, radius);
    } else if (style == 4) {
        draw_ink(g, overlay.void_animation[index].ink, center, radius);
    } else if (style == 5) {
        draw_jelly(g, overlay.void_animation[index], center, radius);
    } else if (style == 6) {
        draw_embers(g, overlay.void_animation[index], center, radius);
    } else if (style == 7) {
        draw_gravity(g, flow, center, radius);
    } else if (style == 2) {
        for (unsigned i = 0; i < 36; ++i) {
            const float angle = speck(117U + i * 71U) * 6.2831853f + flow.angle * .35f;
            const float depth = .18f + .82f * speck(191U + i * 39U);
            const float orbit = std::sqrt(speck(217U + i * 113U)) * radius * .94f;
            const Point star{center.x + orbit * std::cos(angle) - flow.position.x * depth * radius * .33f,
                             center.y + orbit * std::sin(angle) - flow.position.y * depth * radius * .33f};
            const float twinkle = .78f + .22f * std::sin(time * (1.f + depth) + angle);
            const BYTE alpha = BYTE((31.f + depth * 98.f) * twinkle);
            if (energy > .05f && depth > .52f) {
                Pen streak(Color(BYTE(alpha * energy * .8f), 89, 155, 230), 1.f);
                g.DrawLine(&streak, star.x + delta.x * depth * radius * .23f,
                           star.y + delta.y * depth * radius * .23f, star.x, star.y);
            }
            dot(star, .8f + depth * 1.4f, Color(alpha, 171, 207, 251));
        }
    } else {
        const float influence = std::min(1.f, std::hypot(flow.position.x, flow.position.y) + energy * .70f +
                                                  std::abs(flow.spin) * .22f);
        for (unsigned i = 0; i < 104; ++i) {
            const unsigned thread = i % 11;
            const float angle = thread * .5711987f + flow.angle + .12f * std::sin(time + thread);
            const float orbit = radius * (.55f + .41f * speck(367U + thread * 97U));
            const Point base{center.x + orbit * std::cos(angle), center.y + orbit * std::sin(angle)};
            const float position = std::fmod(speck(491U + i * 83U) + time * .24f, 1.f);
            const float pull = position * position * influence * .94f;
            const float curl = std::sin(position * 3.1415927f) * influence * radius *
                               (.28f + .24f * std::clamp(flow.spin, -.8f, .8f));
            const float noise = (speck(i * 313U + 31U) - .5f) * 8.f * (1.f - influence * .85f);
            const Point grain{base.x + (cursor.x - base.x) * pull - std::sin(angle) * curl + noise,
                              base.y + (cursor.y - base.y) * pull + std::cos(angle) * curl + noise};
            dot(grain, .85f + position * .64f,
                Color(BYTE(28.f + position * 51.f + energy * 31.f), 218, 155, 80));
        }
    }
}

Color trail_color(const Settings &settings, size_t index) {
    return settings.well_style[index] == 8 ? Color(255, 109, 255, 154) : settings.accent;
}

void draw_stick_layers(Graphics &g, const Overlay &overlay, size_t index, Point center, float radius) {
    const auto &enabled = overlay.settings.layers;
    const auto &layer = overlay.stick_layers[index];
    const Point input = position(overlay.pad, index);
    const float travel = std::min(1.f, std::hypot(input.x, input.y));
    const float angle = std::atan2(input.y, input.x) * 57.2957795f;
    const float rim = radius - 3.f;
    const RectF rim_box(center.x - rim, center.y - rim, 2 * rim, 2 * rim);
    constexpr float radians = .0174532925f;
    if (enabled[fiber]) {
        const auto &flow = overlay.well_flow[index];
        Pen strand(Color(120, 111, 186, 229), 1.f);
        const float shimmer = std::min(1.f, std::hypot(flow.velocity.x, flow.velocity.y) * .45f);
        SolidBrush tip(Color(BYTE(104 + 146 * shimmer), 164, 230, 255));
        for (int i = 0; i < 16; ++i) {
            const float theta = i * 22.5f * radians;
            const float x = std::cos(theta), y = std::sin(theta);
            const PointF root(center.x + x * rim, center.y + y * rim);
            const PointF end(center.x + (x * .70f + flow.position.x * .20f) * rim,
                             center.y + (y * .70f + flow.position.y * .20f) * rim);
            g.DrawBezier(&strand, root, PointF(root.X - x * rim * .15f, root.Y - y * rim * .15f),
                         PointF(end.X - flow.velocity.x * rim * .04f, end.Y - flow.velocity.y * rim * .04f), end);
            g.FillEllipse(&tip, end.X - 1.f, end.Y - 1.f, 2.f, 2.f);
        }
    }
    if (enabled[radar]) {
        const float sweep = float(std::fmod(overlay.time * 142.0, 360.0));
        const float scope = radius * .82f;
        const RectF box(center.x - scope, center.y - scope, scope * 2, scope * 2);
        const Color tint = trail_color(overlay.settings, index);
        const auto radar_color = [tint](BYTE alpha) {
            return Color(alpha, tint.GetR(), tint.GetG(), tint.GetB());
        };
        Pen ring(radar_color(62), 1.f);
        g.DrawEllipse(&ring, box);
        g.DrawEllipse(&ring, center.x - scope * .5f, center.y - scope * .5f, scope, scope);
        SolidBrush fan(radar_color(25));
        g.FillPie(&fan, box.X, box.Y, box.Width, box.Height, sweep - 28.f, 28.f);
        Pen scan(radar_color(184), 1.1f);
        g.DrawLine(&scan, center.x, center.y, center.x + std::cos(sweep * radians) * scope,
                   center.y + std::sin(sweep * radians) * scope);
        for (const auto &blip : layer.blips) {
            const double age = overlay.time - blip.time;
            if (blip.time <= 0 || age >= 3.8)
                continue;
            const Point p = plot(blip.position, center, scope);
            SolidBrush ping(radar_color(BYTE(240 * (1 - age / 3.8))));
            g.FillEllipse(&ping, p.x - 2.1f, p.y - 2.1f, 4.2f, 4.2f);
        }
    }
    if (enabled[compass]) {
        Pen etch(Color(135, 188, 197, 210), 1.f);
        for (int i = 0; i < 24; ++i) {
            const float theta = i * 15.f * radians;
            const float x = std::cos(theta), y = std::sin(theta);
            const float inner = rim - (i % 6 == 0 ? 6.f : 3.f);
            g.DrawLine(&etch, center.x + x * inner, center.y + y * inner,
                       center.x + x * rim, center.y + y * rim);
        }
        if (travel > .07f) {
            const float spread = 8.f + travel * 71.f;
            Pen heading(Color(BYTE(75 + 173 * travel), 224, 236, 255), 1.8f);
            g.DrawArc(&heading, rim_box, angle - spread / 2.f, spread);
        }
    }
    if (enabled[rim_impact]) {
        const auto &rim = overlay.settings.rim[index];
        const Color tint = rim.trail_color ? overlay.settings.accent : rim.tint;
        const auto arc = [&](const RectF &box, float start, float sweep, float opacity, float age,
                             float scale = 1.f) {
            const float mix = rim.two_tone ? age : 0.f;
            const auto blend = [mix](BYTE from, BYTE to) { return BYTE(from + (to - from) * mix); };
            const auto lit = [&](float alpha) {
                return Color(BYTE(alpha), blend(tint.GetR(), rim.fade_tint.GetR()),
                             blend(tint.GetG(), rim.fade_tint.GetG()), blend(tint.GetB(), rim.fade_tint.GetB()));
            };
            const float width = rim.thickness * scale;
            if (rim.halo > 0.f) {
                for (float band : {2.f, 1.f}) {
                    Pen halo(lit(opacity * rim.halo * (band == 2.f ? .18f : .32f)),
                             width + band * (1.f + rim.halo * 3.f));
                    g.DrawArc(&halo, box, start, sweep);
                }
            }
            Pen core(lit(opacity), width);
            g.DrawArc(&core, box, start, sweep);
        };
        if (rim.style == 4) {
            const float step = 360.f / rim.segments;
            Pen etch(Color(72, 190, 204, 219), .8f);
            for (int segment = 0; segment < rim.segments; ++segment)
                g.DrawArc(&etch, rim_box, segment * step - step * .41f, step * .82f);
        }
        if (rim.trigger == 2 && layer.at_rim) {
            const float span = std::clamp(rim.spread * .30f, 8.f, 58.f);
            arc(rim_box, angle - span * .5f, span, 160.f, 0.f, .65f);
        }
        if (rim.scrape && layer.scrape_angle != 0.f) {
            const float span = std::abs(layer.scrape_angle);
            for (int section = 0; section < 5; ++section) {
                const float age = section / 5.f;
                const float a = layer.rim_angle - layer.scrape_angle * age;
                const float b = a - layer.scrape_angle / 5.f;
                arc(rim_box, std::min(a, b), span / 5.f, 195.f * (1.f - age) *
                    std::min(1.f, span / 14.f), age, .72f);
            }
        }
        const float released = float((overlay.time - layer.release_time) / rim.duration);
        if (rim.release && released >= 0.f && released < 1.f) {
            const float r = (radius - 3.f) * (1.f - released * .48f);
            const RectF ripple(center.x - r, center.y - r, r * 2.f, r * 2.f);
            const float span = std::clamp(rim.spread * (.30f + released * .40f), 8.f, 95.f);
            arc(ripple, layer.release_angle - span * .5f, span, 155.f * (1.f - released), released, .65f);
        }
        const float progress = float((overlay.time - layer.impact_time) / rim.duration);
        if (progress >= 0.f && progress < 1.f) {
            const float direction = layer.impact_angle;
            const float strength = layer.impact_strength;
            const float spread = rim.spread * strength;
            const float span = std::clamp(spread * (.15f + progress * .13f), 4.f, 48.f);
            const float fade = (1.f - progress) * strength;
            const auto pulse = [&](const RectF &box, float start, float sweep) {
                arc(box, start, sweep, 249.f * fade, progress,
                    (1.f - progress * .57f) * (.72f + .28f * strength));
            };
            switch (rim.style) {
            case 1:
                pulse(rim_box, direction - span * .5f, span);
                break;
            case 2: {
                const float wave = std::min(360.f, span + 360.f * progress);
                const float core = std::clamp(spread * .65f, 10.f, 116.f);
                arc(rim_box, direction - wave * .5f, wave, 105.f * fade, progress, .36f);
                for (float side : {-1.f, 1.f})
                    pulse(rim_box, direction + side * wave * .5f - core * .5f, core);
                break;
            }
            case 3:
                for (int spark = 0; spark < 8; ++spark) {
                    const float side = spark % 2 ? -1.f : 1.f;
                    const float speed = .32f + .68f * speck(unsigned(spark + 1) * 743U);
                    const float theta = direction + side * (2.f + progress * speed * spread);
                    const float inner = radius - 3.f - progress * (4.f + 8.f * speed) - float(spark % 4);
                    const RectF path(center.x - inner, center.y - inner, inner * 2.f, inner * 2.f);
                    const float streak = (3.f + speed * 9.f) * (1.f - progress * .6f);
                    pulse(path, theta + std::min(0.f, side * streak), streak);
                }
                break;
            case 4: {
                const float step = 360.f / rim.segments;
                const float segment = std::round(direction / step) * step;
                pulse(rim_box, segment - step * .41f, step * .82f);
                break;
            }
            default:
                for (float side : {-1.f, 1.f})
                    pulse(rim_box, direction - span * .5f + side * progress * spread, span);
                break;
            }
        }
    }
}

void stick(Graphics &g, const Overlay &overlay, size_t index, Point center, float radius) {
    const int style = overlay.settings.well_style[index];
    const Color accent = trail_color(overlay.settings, index);
    const bool pressed =
        (overlay.pad.wButtons & (index ? XINPUT_GAMEPAD_RIGHT_THUMB : XINPUT_GAMEPAD_LEFT_THUMB)) != 0;
    circle(g, center, radius, Color(255, 0, 0, 0),
           pressed ? Color(255, 236, 240, 249) : Color(255, 48, 49, 53));
    GraphicsPath well;
    well.AddEllipse(center.x - radius, center.y - radius, radius * 2, radius * 2);
    const auto saved = g.Save();
    g.SetClip(&well, CombineModeIntersect);
    draw_well_effect(g, overlay, index, center, radius);
    if (std::any_of(overlay.settings.layers.begin(), overlay.settings.layers.end(), [](bool enabled) { return enabled; }))
        draw_stick_layers(g, overlay, index, center, radius);

    const auto &trail = overlay.trails[index];
    for (size_t i = 1; style != 14 && i < trail.size(); ++i) {
        const double age = overlay.time - trail[i].time;
        if (age >= overlay.settings.trail_seconds)
            continue;
        const auto point = [&](size_t j) { return plot(trail[j].position, center, radius - 5); };
        const Point a = point(i - 1);
        const Point b = point(i);
        const float dx = b.x - a.x, dy = b.y - a.y;
        if (dx * dx + dy * dy < .04f)
            continue;
        const Point previous = point(i > 1 ? i - 2 : i - 1);
        const Point next = point(std::min(i + 1, trail.size() - 1));
        const float remaining = float(1 - age / overlay.settings.trail_seconds);
        Pen pen(Color(BYTE(235 * remaining), accent.GetR(), accent.GetG(), accent.GetB()),
                1.f + 2.2f * remaining);
        pen.SetStartCap(LineCapRound);
        pen.SetEndCap(LineCapRound);
        g.DrawBezier(&pen, PointF(a.x, a.y),
                     PointF(a.x + (b.x - previous.x) / 6, a.y + (b.y - previous.y) / 6),
                     PointF(b.x - (next.x - a.x) / 6, b.y - (next.y - a.y) / 6), PointF(b.x, b.y));
    }
    const Point cursor = plot(position(overlay.pad, index), center, radius - 5);
    SolidBrush marker(accent);
    g.FillEllipse(&marker, cursor.x - 2.f, cursor.y - 2.f, 4.f, 4.f);
    g.Restore(saved);
}

void lcd_outline(GraphicsPath &path, RectF box, float radius) {
    const float d = radius * 2;
    path.AddArc(box.X, box.Y, d, d, 180, 90);
    path.AddArc(box.GetRight() - d, box.Y, d, d, 270, 90);
    path.AddArc(box.GetRight() - d, box.GetBottom() - d, d, d, 0, 90);
    path.AddArc(box.X, box.GetBottom() - d, d, d, 90, 90);
    path.CloseFigure();
}

void draw_gif(Graphics &g, GifPlayback &playback, RectF screen, bool fill, float pan_x, float pan_y) {
    auto &gif = *playback.image;
    const float iw = float(gif.GetWidth()), ih = float(gif.GetHeight());
    const float scale = fill ? std::max(screen.Width / iw, screen.Height / ih)
                             : std::min(screen.Width / iw, screen.Height / ih);
    const float w = iw * scale, h = ih * scale;
    const float x = screen.X + (screen.Width - w) / 2 + screen.Width * pan_x;
    const float y = screen.Y + (screen.Height - h) / 2 + screen.Height * pan_y;
    const int left = int(std::floor(screen.X)), top = int(std::floor(screen.Y));
    if (!playback.scaled_frame || playback.scaled_index != playback.frame) {
        auto scaled = std::make_unique<Bitmap>(int(std::ceil(screen.GetRight())) - left,
                                               int(std::ceil(screen.GetBottom())) - top, PixelFormat32bppPARGB);
        Graphics painter(scaled.get());
        painter.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        if (painter.DrawImage(&gif, RectF(x - left, y - top, w, h), 0, 0, iw, ih, UnitPixel) != Ok) {
            g.DrawImage(&gif, RectF(x, y, w, h), 0, 0, iw, ih, UnitPixel);
            return;
        }
        playback.scaled_frame = std::move(scaled);
        playback.scaled_index = playback.frame;
    }
    g.DrawImage(playback.scaled_frame.get(), left, top,
                int(playback.scaled_frame->GetWidth()), int(playback.scaled_frame->GetHeight()));
}

void draw_logo_lcd(Graphics &g, Overlay &overlay) {
    const auto &settings = overlay.settings;
    const float x = 400.f, y = settings.playstation ? 296.f : 118.f;
    const float radius = settings.playstation ? 25.f : 30.f;
    const RectF seat(x - radius, y - radius, radius * 2, radius * 2);
    SolidBrush contact(Color(95, 0, 0, 0));
    g.FillEllipse(&contact, RectF(seat.X - 1, seat.Y + 1, seat.Width + 2, seat.Height + 2));
    LinearGradientBrush bevel(PointF(x, seat.Y), PointF(x, seat.GetBottom()), Color(255, 17, 18, 22),
                              Color(255, 61, 64, 70));
    g.FillEllipse(&bevel, seat);
    RectF screen = seat;
    screen.Inflate(-2.5f, -2.5f);
    GraphicsPath lens;
    lens.AddEllipse(screen);
    const auto state = g.Save();
    g.SetClip(&lens, CombineModeIntersect);
    SolidBrush black(Color(255, 8, 10, 14));
    g.FillEllipse(&black, screen);
    if (overlay.logo_gif.image)
        draw_gif(g, overlay.logo_gif, screen, true, settings.logo_pan_x, settings.logo_pan_y);

    PathGradientBrush edge(&lens);
    edge.SetCenterPoint(PointF(x - radius * .18f, y - radius * .22f));
    edge.SetCenterColor(Color(0, 3, 4, 8));
    Color perimeter(180, 3, 4, 8);
    INT colors = 1;
    edge.SetSurroundColors(&perimeter, &colors);
    edge.SetFocusScales(.50f, .48f);
    g.FillEllipse(&edge, screen);

    // A broad softbox reflection follows the convex upper curve.
    GraphicsPath reflection;
    const RectF softbox(x - radius * .73f, y - radius * .84f, radius * 1.14f, radius * .76f);
    reflection.AddEllipse(softbox);
    PathGradientBrush sheen(&reflection);
    sheen.SetCenterPoint(PointF(x - radius * .39f, y - radius * .59f));
    sheen.SetCenterColor(Color(66, 231, 243, 255));
    Color clear(0, 231, 243, 255);
    colors = 1;
    sheen.SetSurroundColors(&clear, &colors);
    g.FillEllipse(&sheen, softbox);
    g.Restore(state);

    Pen rim(Color(131, 86, 96, 108), .8f);
    g.DrawArc(&rim, screen, 193.f, 119.f);
}

void draw_lcd(Graphics &g, Overlay &overlay) {
    const auto &settings = overlay.settings;
    const RectF bezel_box =
        settings.playstation ? RectF(280, 86, 240, 135) : RectF((width - 174.f) / 2.f, 158, 174, 66);

    GraphicsPath bezel;
    lcd_outline(bezel, bezel_box, settings.playstation ? 12.f : 16.f);
    const Color shell = settings.shell;
    const auto recess = [shell](float light) {
        return Color(255, BYTE(9 + shell.GetR() * light), BYTE(9 + shell.GetG() * light),
                     BYTE(10 + shell.GetB() * light));
    };
    for (int i = 3; i >= 1; --i) {
        RectF contact = bezel_box;
        contact.Inflate(float(i), float(i));
        contact.Offset(0, float(i) * .5f);
        GraphicsPath contact_edge;
        lcd_outline(contact_edge, contact, (settings.playstation ? 12.f : 16.f) + i);
        SolidBrush shadow(Color(BYTE(14 + (3 - i) * 11), 5, 4, 7));
        g.FillPath(&shadow, &contact_edge);
    }
    LinearGradientBrush rim(PointF(bezel_box.X, bezel_box.Y), PointF(bezel_box.X, bezel_box.GetBottom()),
                            recess(.055f), recess(.21f));
    g.FillPath(&rim, &bezel);
    Pen lip(Color(140, 8, 8, 10), 1.f);
    g.DrawPath(&lip, &bezel);

    RectF screen = bezel_box;
    screen.Inflate(-3, -3);
    GraphicsPath glass;
    lcd_outline(glass, screen, settings.playstation ? 8.f : 12.f);
    const auto saved = g.Save();
    g.SetClip(&glass, CombineModeIntersect);
    LinearGradientBrush black(PointF(screen.X, screen.Y), PointF(screen.X, screen.GetBottom()),
                              Color(255, 16, 18, 22), Color(255, 7, 8, 11));
    g.FillRectangle(&black, screen);
    if (settings.lcd_mode == 1 && overlay.lcd_gif.image) {
        draw_gif(g, overlay.lcd_gif, screen, settings.lcd_fill, settings.lcd_pan_x,
                 settings.lcd_pan_y);
    } else if (settings.lcd_mode == 2 && !settings.lcd_text.empty()) {
        FontFamily family(L"Consolas");
        Font font(&family, settings.lcd_size, FontStyleBold, UnitPixel);
        StringFormat format(StringFormat::GenericTypographic());
        RectF measured;
        g.MeasureString(settings.lcd_text.c_str(), -1, &font, PointF(0, 0), &format, &measured);
        const float length = std::max(1.f, measured.Width) + screen.Width + 18.f;
        const float travel =
            float(std::fmod((overlay.time - overlay.lcd_started) * settings.lcd_speed, length));
        SolidBrush ink(settings.lcd_color);
        g.DrawString(settings.lcd_text.c_str(), -1, &font,
                     PointF(screen.GetRight() - travel, screen.Y + (screen.Height - measured.Height) / 2),
                     &format, &ink);
    }
    Pen scanline(Color(9, 0, 0, 0), 1.f);
    for (float y = screen.Y + 1; y < screen.GetBottom(); y += 3)
        g.DrawLine(&scanline, screen.X, y, screen.GetRight(), y);
    // A broad, soft studio reflection stays fixed while the display content moves.
    const Color reflection[] = {Color(27, 228, 235, 247), Color(17, 225, 232, 243), Color(3, 211, 222, 240),
                                Color(0, 211, 222, 240)};
    const REAL stops[] = {0.f, .24f, .60f, 1.f};
    LinearGradientBrush shine(PointF(screen.X - 1, screen.Y - 1),
                              PointF(screen.GetRight(), screen.GetBottom()), reflection[0], reflection[3]);
    shine.SetInterpolationColors(reflection, stops, 4);
    g.FillRectangle(&shine, screen);
    LinearGradientBrush upper(PointF(screen.X, screen.Y), PointF(screen.X, screen.Y + 10),
                              Color(24, 243, 245, 252), Color(0, 238, 246, 255));
    g.FillRectangle(&upper, RectF(screen.X, screen.Y, screen.Width, 10));
    g.Restore(saved);
    Pen inner(Color(52, 91, 99, 112), 1.f);
    g.DrawPath(&inner, &glass);
}

void render_artwork(Graphics &g, Overlay &overlay) {
    const Color custom = overlay.settings.glow;
    const auto glow_color = [custom](Color standard) { return custom.GetA() ? custom : standard; };
    const bool ps = overlay.settings.playstation;

    auto at = [ps](float x, float y) {
        return Point{20.f + (x - 368.f) * .95f, 53.f + (y - (ps ? 0.f : 512.f)) * (467.f / 512.f)};
    };
    // Upper edges sampled from the alpha of xbox.png, in cropped sprite coordinates.
    const Point left[] = {{140, 51}, {150, 40}, {160, 32}, {170, 26}, {180, 21}, {190, 17},
                          {200, 15}, {210, 12}, {220, 11}, {230, 9},  {240, 9},  {250, 8},
                          {255, 9},  {260, 11}, {265, 15}, {270, 19}, {275, 24}, {280, 27}};
    const Point right[] = {{515, 27}, {520, 24}, {525, 20}, {530, 15}, {535, 11}, {540, 10},
                           {550, 9},  {560, 9},  {570, 10}, {580, 11}, {590, 13}, {600, 16},
                           {610, 19}, {620, 23}, {630, 29}, {640, 35}, {650, 45}, {655, 51}};
    const float left_seam[] = {66, 59, 54, 49, 45, 42, 40, 38, 36, 35, 34, 33, 33, 32, 32, 31, 30, 28};
    const float right_seam[] = {28, 30, 31, 32, 32, 33, 34, 35, 36, 38, 40, 42, 45, 49, 53, 57, 62, 67};
    const Point ps_left[] = {{122, 34}, {125, 27}, {130, 24}, {140, 20}, {150, 17}, {160, 15}, {175, 14},
                             {190, 14}, {200, 16}, {210, 18}, {220, 22}, {225, 28}, {230, 36}};
    const Point ps_right[] = {{570, 35}, {575, 25}, {580, 22}, {590, 18}, {600, 15}, {610, 14}, {625, 14},
                              {640, 15}, {650, 17}, {660, 20}, {670, 24}, {675, 28}, {680, 38}};
    const float ps_left_seam[] = {36, 35, 34, 31, 29, 27, 26, 27, 28, 29, 32, 33, 36};
    const float ps_right_seam[] = {36, 34, 32, 29, 27, 26, 26, 27, 29, 31, 34, 35, 38};
    const auto shoulder = [&](const auto &edge, const auto &seam, BYTE value, bool bumper_pressed,
                              bool behind) {
        constexpr size_t count = std::extent_v<std::remove_reference_t<decltype(edge)>>;
        PointF trigger_outline[count * 2];
        PointF bumper_outline[count * 2 + 1];
        for (size_t i = 0; i < count; ++i) {
            const Point p = at(edge[i].x + 368, edge[i].y + (ps ? 0 : 512));
            const float taper = std::min({1.f, float(i) / 3.f, float(count - 1 - i) / 3.f});
            trigger_outline[i] = PointF(p.x, p.y - 8.f * taper);
            trigger_outline[count * 2 - 1 - i] = PointF(p.x, p.y + 4.f);
            bumper_outline[i] = PointF(p.x, p.y + .35f);
            bumper_outline[count * 2 - (ps ? 1 : 0) - i] =
                PointF(p.x, at(edge[i].x + 368, seam[i] + (ps ? 0 : 512)).y);
        }
        const auto level = [value](int rest, int pressed) {
            return BYTE(rest + (pressed - rest) * value / 255);
        };
        const Color active = glow_color(Color(231, 242, 255));
        SolidBrush trigger_fill(
            Color(255, level(19, active.GetR()), level(19, active.GetG()), level(21, active.GetB())));
        if (behind)
            g.FillPolygon(&trigger_fill, trigger_outline, int(count * 2));
        if (!behind && bumper_pressed) {
            const Point tip = at((edge[0].x < 400 ? 126.f : 670.f) + 368, 512.f + 75.f);
            if (!ps && edge[0].x < 400) {
                std::move_backward(bumper_outline, bumper_outline + count, bumper_outline + count + 1);
                bumper_outline[0] = PointF(tip.x, tip.y);
            } else if (!ps) {
                bumper_outline[count] = PointF(tip.x, tip.y);
            }
            const Color lit_color = glow_color(Color(239, 246, 255));
            SolidBrush bumper_fill(Color(214, lit_color.GetR(), lit_color.GetG(), lit_color.GetB()));
            g.FillPolygon(&bumper_fill, bumper_outline, int(count * 2 + (ps ? 0 : 1)));
        }
    };

    if (ps) {
        shoulder(ps_left, ps_left_seam, overlay.pad.bLeftTrigger, false, true);
        shoulder(ps_right, ps_right_seam, overlay.pad.bRightTrigger, false, true);
    } else {
        shoulder(left, left_seam, overlay.pad.bLeftTrigger, false, true);
        shoulder(right, right_seam, overlay.pad.bRightTrigger, false, true);
    }
    Image *shell = overlay.scaled_artwork ? overlay.scaled_artwork.get() : overlay.artwork.get();
    g.DrawImage(shell, Rect(20, 53, 760, 467));
    if (ps) {
        shoulder(ps_left, ps_left_seam, 0, overlay.pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER, false);
        shoulder(ps_right, ps_right_seam, 0, overlay.pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER, false);
    } else {
        shoulder(left, left_seam, 0, overlay.pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER, false);
        shoulder(right, right_seam, 0, overlay.pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER, false);
    }
    auto lit = [&](float x, float y, WORD mask, float rx, float ry, int direction = -1) {
        if (!(overlay.pad.wButtons & mask))
            return;
        const Point p = at(x, y);
        GraphicsPath shape;
        if (direction >= 0) {
            const PointF petal[] = {{-14, -22}, {14, -22}, {21, -15}, {20, 3},   {14, 13},
                                    {0, 25},    {-14, 13}, {-20, 3},  {-21, -15}};
            shape.AddPolygon(petal, static_cast<INT>(std::size(petal)));
            Matrix placement;
            placement.Translate(p.x, p.y);
            placement.Rotate(direction * 90.f);
            shape.Transform(&placement);
        } else {
            shape.AddEllipse(p.x - rx, p.y - ry, rx * 2, ry * 2);
        }
        for (int spread = 9; spread >= 3; spread -= 3) {
            Pen halo(Color(BYTE(14 + (9 - spread) * 4), 237, 244, 255), float(spread));
            halo.SetLineJoin(LineJoinRound);
            g.DrawPath(&halo, &shape);
        }
        const Color lit_color = glow_color(Color(239, 246, 255));
        SolidBrush fill(Color(164, lit_color.GetR(), lit_color.GetG(), lit_color.GetB()));
        Pen rim(Color(224, 255, 255, 255), 1.8f);
        g.FillPath(&fill, &shape);
        g.DrawPath(&rim, &shape);
    };
    // Button silhouettes sampled from the original sprites, before scene scaling.
    const std::array<Point, 16> ps_buttons[] = {
        {{{663, 210},
          {661, 221},
          {655, 230},
          {646, 236},
          {635, 238},
          {624, 236},
          {615, 230},
          {609, 221},
          {607, 210},
          {609, 199},
          {615, 190},
          {624, 184},
          {635, 181},
          {646, 183},
          {655, 190},
          {661, 199}}},
        {{{722, 154},
          {719, 165},
          {713, 174},
          {704, 180},
          {693, 182},
          {683, 179},
          {673, 174},
          {667, 165},
          {664, 154},
          {666, 143},
          {672, 133},
          {682, 127},
          {693, 125},
          {704, 127},
          {714, 133},
          {720, 143}}},
        {{{606, 154},
          {604, 164},
          {598, 173},
          {589, 179},
          {579, 182},
          {568, 180},
          {559, 174},
          {552, 165},
          {549, 154},
          {551, 143},
          {558, 133},
          {568, 126},
          {579, 125},
          {590, 128},
          {598, 135},
          {604, 144}}},
        {{{663, 97},
          {661, 108},
          {654, 116},
          {645, 122},
          {635, 125},
          {624, 123},
          {615, 117},
          {609, 108},
          {606, 97},
          {608, 86},
          {615, 77},
          {624, 71},
          {635, 69},
          {646, 71},
          {655, 77},
          {661, 86}}},
    };
    const std::array<Point, 16> xbox_buttons[] = {
        {{{626, 209},
          {624, 219},
          {618, 228},
          {609, 234},
          {599, 236},
          {589, 234},
          {580, 228},
          {574, 219},
          {571, 209},
          {573, 198},
          {579, 189},
          {588, 182},
          {599, 180},
          {610, 183},
          {618, 190},
          {624, 199}}},
        {{{677, 157},
          {676, 167},
          {671, 177},
          {662, 183},
          {651, 185},
          {640, 183},
          {631, 177},
          {625, 168},
          {623, 157},
          {624, 146},
          {631, 137},
          {640, 131},
          {651, 130},
          {661, 132},
          {669, 139},
          {675, 147}}},
        {{{573, 157},
          {571, 167},
          {565, 175},
          {557, 182},
          {547, 184},
          {537, 182},
          {528, 176},
          {521, 168},
          {518, 157},
          {520, 146},
          {526, 136},
          {536, 130},
          {547, 128},
          {558, 131},
          {566, 138},
          {572, 147}}},
        {{{625, 105},
          {623, 115},
          {617, 124},
          {608, 130},
          {598, 132},
          {588, 130},
          {579, 124},
          {572, 116},
          {569, 105},
          {571, 94},
          {578, 85},
          {587, 79},
          {598, 77},
          {608, 80},
          {617, 86},
          {623, 95}}},
    };
    const auto highlight = [&](const auto &outline, WORD mask, Color tint = Color(0, 239, 247, 255),
                               Graphics *paint_colors = nullptr) {
        const bool pressed = (overlay.pad.wButtons & mask) != 0;
        if (!paint_colors && !pressed)
            return;
        std::array<PointF, 16> points;
        for (size_t i = 0; i < points.size(); ++i) {
            const Point p = at(outline[i].x + 368, outline[i].y + (ps ? 0 : 512));
            points[i] = PointF(p.x, p.y);
        }
        GraphicsPath shape;
        shape.AddClosedCurve(points.data(), int(points.size()), .2f);
        const bool matte_xbox = paint_colors && !ps && tint.GetA() && !overlay.settings.full_face_color;
        if (matte_xbox) {
            SolidBrush cap(Color(255, 30, 29, 31));
            paint_colors->FillPath(&cap, &shape);
        }
        if (matte_xbox && mask == XINPUT_GAMEPAD_Y) {
            const Point legend[] = {{585, 90},  {591, 90},  {598, 103}, {605, 90}, {611, 90},
                                    {601, 108}, {601, 120}, {595, 120}, {595, 108}};
            std::array<PointF, std::size(legend)> glyph;
            for (size_t i = 0; i < glyph.size(); ++i) {
                const Point p = at(legend[i].x + 368, legend[i].y + 512);
                glyph[i] = PointF(p.x, p.y);
            }
            SolidBrush legend_color(overlay.settings.custom_face_colors ? tint : Color(207, 183, 80));
            paint_colors->FillPolygon(&legend_color, glyph.data(), int(glyph.size()));
        } else if (paint_colors && tint.GetA()) {
            const float r = tint.GetR() / 255.f;
            const float green = tint.GetG() / 255.f;
            const float b = tint.GetB() / 255.f;
            ColorMatrix matrix = {{
                {.21f * r, .21f * green, .21f * b, 0, 0},
                {.72f * r, .72f * green, .72f * b, 0, 0},
                {.07f * r, .07f * green, .07f * b, 0, 0},
                {0, 0, 0, 1, 0},
                {0, 0, 0, 0, 1},
            }};
            // Select the bright painted glyph and preserve the dark cap underneath.
            const bool soften = matte_xbox && !overlay.settings.custom_face_colors;
            ColorMatrix symbol = {{
                {0, 0, 0, .21f * 5.f, 0},
                {0, 0, 0, .72f * 5.f, 0},
                {0, 0, 0, .07f * 5.f, 0},
                {0, 0, 0, 0, 0},
                {soften ? .12f + .69f * r : r, soften ? .12f + .69f * green : green,
                 soften ? .12f + .69f * b : b, -1.1f, 1},
            }};
            ImageAttributes tinted;
            tinted.SetColorMatrix(overlay.settings.full_face_color ? &matrix : &symbol);
            const GraphicsState saved = paint_colors->Save();
            paint_colors->SetClip(&shape, CombineModeIntersect);
            if (matte_xbox) {
                RectF legend;
                shape.GetBounds(&legend);
                legend.Inflate(-9, -8);
                GraphicsPath glyph_area;
                glyph_area.AddEllipse(legend);
                paint_colors->SetClip(&glyph_area, CombineModeIntersect);
            }
            paint_colors->DrawImage(overlay.artwork.get(), Rect(20, 53, 760, 467), 0, 0, 800, 512,
                                    UnitPixel, &tinted);
            paint_colors->Restore(saved);
        }
        if (!paint_colors && pressed) {
            const Color pressed_color = glow_color(tint);
            SolidBrush glow(Color(158, pressed_color.GetR(), pressed_color.GetG(), pressed_color.GetB()));
            if (tint.GetA() && !overlay.settings.full_face_color) {
                Pen edge(Color(235, pressed_color.GetR(), pressed_color.GetG(), pressed_color.GetB()), 2.f);
                g.DrawPath(&edge, &shape);
            } else {
                g.FillPath(&glow, &shape);
            }
        }
    };
    const WORD face_inputs[] = {XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y};
    const auto &face_outlines = ps ? ps_buttons : xbox_buttons;
    if (!overlay.face_colors_cache) {
        float left = width, top = height, right = 0, bottom = 0;
        for (const auto &outline : face_outlines) {
            for (const auto &point : outline) {
                const auto p = at(point.x + 368, point.y + (ps ? 0 : 512));
                left = std::min(left, p.x);
                top = std::min(top, p.y);
                right = std::max(right, p.x);
                bottom = std::max(bottom, p.y);
            }
        }
        constexpr int padding = 4;
        const int x = int(std::floor(left)) - padding, y = int(std::floor(top)) - padding;
        const Rect bounds(x, y, int(std::ceil(right)) - x + padding, int(std::ceil(bottom)) - y + padding);
        auto cache = std::make_unique<Bitmap>(bounds.Width, bounds.Height, PixelFormat32bppPARGB);
        if (cache->GetLastStatus() == Ok) {
            Graphics painter(cache.get());
            painter.Clear(Color(0, 0, 0, 0));
            painter.SetSmoothingMode(g.GetSmoothingMode());
            painter.SetInterpolationMode(g.GetInterpolationMode());
            painter.TranslateTransform(float(-x), float(-y));
            for (size_t i = 0; i < std::size(face_inputs); ++i)
                highlight(face_outlines[i], face_inputs[i], overlay.settings.face_colors[i], &painter);
            overlay.face_colors_bounds = bounds;
            overlay.face_colors_cache = std::move(cache);
        } else {
            for (size_t i = 0; i < std::size(face_inputs); ++i)
                highlight(face_outlines[i], face_inputs[i], overlay.settings.face_colors[i], &g);
        }
    }
    if (overlay.face_colors_cache)
        g.DrawImage(overlay.face_colors_cache.get(), overlay.face_colors_bounds);
    for (size_t i = 0; i < std::size(face_inputs); ++i)
        highlight(face_outlines[i], face_inputs[i], overlay.settings.face_colors[i]);
    // Trace the four directional faces of the Xbox dish in artwork coordinates.
    const auto xbox_direction = [&](WORD mask, int turns) {
        if (!(overlay.pad.wButtons & mask))
            return;
        const PointF face[] = {{-21, -21}, {-21, -61}, {-11, -65}, {0, -66}, {11, -65}, {21, -61}, {21, -21}};
        PointF outline[std::size(face)];
        for (size_t i = 0; i < std::size(face); ++i) {
            float x = face[i].X, y = face[i].Y;
            for (int j = 0; j < turns; ++j) {
                const float previous_x = x;
                x = -y;
                y = previous_x;
            }
            const Point p = at(667.f + x, 792.f + y);
            outline[i] = PointF(p.x, p.y);
        }
        const Color lit_color = glow_color(Color(239, 246, 255));
        SolidBrush fill(Color(175, lit_color.GetR(), lit_color.GetG(), lit_color.GetB()));
        Pen rim(Color(222, 250, 252, 255), 1.4f);
        g.FillPolygon(&fill, outline, static_cast<INT>(std::size(outline)));
        g.DrawPolygon(&rim, outline, static_cast<INT>(std::size(outline)));
    };
    if (ps) {
        const std::array<Point, 16> directions[] = {
            {{{191, 115},
              {190, 125},
              {185, 133},
              {177, 140},
              {167, 148},
              {157, 140},
              {149, 133},
              {144, 125},
              {143, 115},
              {143, 105},
              {148, 96},
              {157, 90},
              {167, 90},
              {177, 90},
              {186, 96},
              {191, 105}}},
            {{{190, 198},
              {190, 208},
              {186, 217},
              {177, 223},
              {167, 224},
              {157, 223},
              {148, 217},
              {142, 208},
              {143, 198},
              {144, 188},
              {149, 180},
              {157, 173},
              {167, 165},
              {177, 173},
              {185, 180},
              {189, 189}}},
            {{{158, 156},
              {148, 166},
              {142, 175},
              {133, 179},
              {123, 179},
              {113, 180},
              {104, 175},
              {99, 166},
              {99, 156},
              {99, 146},
              {104, 137},
              {113, 132},
              {123, 133},
              {132, 134},
              {142, 137},
              {148, 146}}},
            {{{234, 156},
              {233, 166},
              {229, 175},
              {220, 179},
              {210, 179},
              {201, 178},
              {191, 175},
              {185, 166},
              {176, 156},
              {185, 146},
              {192, 138},
              {201, 134},
              {210, 133},
              {220, 132},
              {229, 137},
              {233, 146}}},
        };
        highlight(directions[0], XINPUT_GAMEPAD_DPAD_UP);
        highlight(directions[1], XINPUT_GAMEPAD_DPAD_DOWN);
        highlight(directions[2], XINPUT_GAMEPAD_DPAD_LEFT);
        highlight(directions[3], XINPUT_GAMEPAD_DPAD_RIGHT);
    } else {
        xbox_direction(XINPUT_GAMEPAD_DPAD_UP, 0);
        xbox_direction(XINPUT_GAMEPAD_DPAD_RIGHT, 1);
        xbox_direction(XINPUT_GAMEPAD_DPAD_DOWN, 2);
        xbox_direction(XINPUT_GAMEPAD_DPAD_LEFT, 3);
    }
    if (ps || !overlay.settings.lcd_enabled)
        lit(ps ? 616 : 715, ps ? 78 : 662, XINPUT_GAMEPAD_BACK, ps ? 12.f : 17.f, ps ? 19.f : 16.f);
    if (ps || !overlay.settings.lcd_enabled)
        lit(ps ? 920 : 824, ps ? 78 : 662, XINPUT_GAMEPAD_START, ps ? 12.f : 17.f, ps ? 19.f : 16.f);

    if (overlay.settings.lcd_enabled)
        draw_lcd(g, overlay);
    if (overlay.settings.logo_enabled)
        draw_logo_lcd(g, overlay);
    stick(g, overlay, 0, ps ? at(641, 269) : at(570, 670), stick_radius(overlay.settings, 0));
    stick(g, overlay, 1, ps ? at(894, 269) : at(872, 788), stick_radius(overlay.settings, 1));
}

void paint_frame(Overlay &overlay) {
    Bitmap bitmap(width, height, width * 4, PixelFormat32bppARGB, overlay.pixels.data());
    Graphics g(&bitmap);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.Clear(Color(0, 0, 0, 0));
    if (overlay.artwork) {
        render_artwork(g, overlay);
    } else {
        shell(g, overlay);

        const bool ps = overlay.settings.playstation;
        trigger(g, {218.f, 64.f}, 46.f, overlay.pad.bLeftTrigger, overlay.settings.glow);
        trigger(g, {582.f, 64.f}, 46.f, overlay.pad.bRightTrigger, overlay.settings.glow);
        button(g, overlay, {218.f, 102.f}, ps ? L"L1" : L"LB", XINPUT_GAMEPAD_LEFT_SHOULDER, 21.f);
        button(g, overlay, {582.f, 102.f}, ps ? L"R1" : L"RB", XINPUT_GAMEPAD_RIGHT_SHOULDER, 21.f);
        button(g, overlay, ps ? Point{254.f, 146.f} : Point{351.f, 184.f}, L"\u2212", XINPUT_GAMEPAD_BACK,
               13.f);
        button(g, overlay, ps ? Point{546.f, 146.f} : Point{449.f, 184.f}, L"+", XINPUT_GAMEPAD_START,
               13.f);

        const Point dpad = ps ? Point{207.f, 184.f} : Point{304.f, 245.f};
        button(g, overlay, {dpad.x, dpad.y - 29}, L"\u25B2", XINPUT_GAMEPAD_DPAD_UP, 14.f);
        button(g, overlay, {dpad.x, dpad.y + 29}, L"\u25BC", XINPUT_GAMEPAD_DPAD_DOWN, 14.f);
        button(g, overlay, {dpad.x - 29, dpad.y}, L"\u25C0", XINPUT_GAMEPAD_DPAD_LEFT, 14.f);
        button(g, overlay, {dpad.x + 29, dpad.y}, L"\u25B6", XINPUT_GAMEPAD_DPAD_RIGHT, 14.f);

        button(g, overlay, {593.f, 152.f}, ps ? L"\u25B3" : L"Y", XINPUT_GAMEPAD_Y);
        button(g, overlay, {626.f, 184.f}, ps ? L"\u25CB" : L"B", XINPUT_GAMEPAD_B);
        button(g, overlay, {593.f, 216.f}, ps ? L"\u00D7" : L"A", XINPUT_GAMEPAD_A);
        button(g, overlay, {560.f, 184.f}, ps ? L"\u25A1" : L"X", XINPUT_GAMEPAD_X);

        stick(g, overlay, 0, ps ? Point{302.f, 273.f} : Point{207.f, 179.f},
              overlay.settings.left_radius);
        stick(g, overlay, 1, ps ? Point{498.f, 273.f} : Point{496.f, 245.f},
              overlay.settings.right_radius);
    }
}

void run_overlay_worker(Overlay &overlay) {
    try {
        for (;;) {
            float elapsed;
            {
                std::unique_lock lock(overlay.work_mutex);
                overlay.work_ready.wait(lock, [&] { return overlay.stopping || overlay.pending_seconds > 0; });
                if (overlay.stopping)
                    return;
                elapsed = std::exchange(overlay.pending_seconds, 0.f);
            }
            std::lock_guard lock(overlay.mutex);
            advance_overlay(overlay, elapsed);
            if (!overlay.paint_requested.exchange(false))
                continue;
            if (!overlay.frame_dirty)
                continue;
            const bool hide = !overlay.connected && overlay.settings.hide;
            if (!hide)
                paint_frame(overlay);
            {
                std::lock_guard completed(overlay.completed_mutex);
                overlay.hide_completed = hide;
                overlay.completed_frame = true;
                if (!hide)
                    overlay.pixels.swap(overlay.completed_pixels);
            }
            overlay.frame_dirty = false;
        }
    } catch (...) {
        blog(LOG_ERROR, "[Gamepad Overlay] The drawing thread stopped unexpectedly.");
    }
}

void render(void *data, gs_effect_t *) {
    auto &overlay = *static_cast<Overlay *>(data);
    overlay.paint_requested = true;
    bool upload = false;
    {
        std::unique_lock lock(overlay.completed_mutex, std::try_to_lock);
        if (lock && overlay.completed_frame) {
            overlay.hide_texture = overlay.hide_completed;
            overlay.completed_frame = false;
            if (!overlay.hide_texture) {
                overlay.upload_pixels.swap(overlay.completed_pixels);
                upload = true;
            }
        }
    }
    if (upload) {
        gs_texture_set_image(overlay.texture, overlay.upload_pixels.data(), width * 4, false);
        overlay.texture_ready = true;
    }
    if (overlay.hide_texture || !overlay.texture_ready)
        return;
    auto *effect = obs_get_base_effect(OBS_EFFECT_DEFAULT);
    gs_effect_set_texture(gs_effect_get_param_by_name(effect, "image"), overlay.texture);
    while (gs_effect_loop(effect, "Draw"))
        gs_draw_sprite(overlay.texture, 0, width, height);
}

void defaults(obs_data_t *values) {
    for (size_t layout = 0; layout < std::size(face_color_keys); ++layout)
        for (size_t i = 0; i < std::size(face_color_keys[layout]); ++i)
            obs_data_set_default_int(values, face_color_keys[layout][i], face_color_defaults[layout][i]);
    obs_data_set_default_bool(values, layer_keys[rim_impact], true);
    obs_data_set_default_bool(values, "rim_linked", true);
    for (const std::string prefix : impact_prefixes) {
        obs_data_set_default_int(values, (prefix + "color").c_str(), 0x6bbdff);
        obs_data_set_default_int(values, (prefix + "threshold").c_str(), 94);
        obs_data_set_default_int(values, (prefix + "cooldown").c_str(), 180);
        obs_data_set_default_int(values, (prefix + "speed").c_str(), 400);
        obs_data_set_default_int(values, (prefix + "duration").c_str(), 450);
        obs_data_set_default_int(values, (prefix + "spread").c_str(), 93);
        obs_data_set_default_int(values, (prefix + "fade_color").c_str(), 0xff6095);
        obs_data_set_default_int(values, (prefix + "segments").c_str(), 8);
        obs_data_set_default_double(values, (prefix + "core_width").c_str(), 2.8);
    }
    obs_data_set_default_int(values, "layout", 1);
    obs_data_set_default_bool(values, "xbox_grips", true);
    obs_data_set_default_int(values, "grip_color", 0x282525);
    obs_data_set_default_bool(values, "lcd_enabled", true);
    obs_data_set_default_int(values, "lcd_speed", 50);
    obs_data_set_default_int(values, "lcd_size", 22);
    obs_data_set_default_int(values, "lcd_text_color", 0xeee757);
    obs_data_set_default_int(values, "slot", 0);
    obs_data_set_default_int(values, "left", 56);
    obs_data_set_default_int(values, "right", 76);
    obs_data_set_default_int(values, "trail", 330);
    obs_data_set_default_int(values, "finish", 1);
    obs_data_set_default_int(values, "shell", 0xefefea);
    obs_data_set_default_int(values, "accent", 0xffd48d);
    obs_data_set_default_int(values, "glow_color", 0xffffff);
    obs_data_set_default_bool(values, "hide", false);
}

bool update_property_visibility(obs_properties_t *props, obs_property_t *, obs_data_t *values) {
    while (auto *parent = obs_properties_get_parent(props))
        props = parent;
    const auto show = [props](const char *group, const char *name, bool visible) {
        auto *section = obs_property_group_content(obs_properties_get(props, group));
        if (section)
            obs_property_set_visible(obs_properties_get(section, name), visible);
    };
    const bool lcd = obs_data_get_bool(values, "lcd_enabled");
    const auto mode = obs_data_get_int(values, "lcd_mode");
    const bool xbox = obs_data_get_int(values, "layout") == 0;
    const bool custom_faces = obs_data_get_bool(values, "custom_face_colors");
    for (const auto *key : face_color_keys[0])
        show("appearance", key, custom_faces && xbox);
    for (const auto *key : face_color_keys[1])
        show("appearance", key, custom_faces && !xbox);
    auto *impact = obs_properties_get(props, layer_keys[rim_impact]);
    if (impact) {
        auto *options = obs_property_group_content(impact);
        const bool linked = obs_data_get_bool(values, "rim_linked");
        obs_property_set_visible(obs_properties_get(options, "rim_right"), !linked);
        obs_property_set_description(obs_properties_get(options, "rim_left"), linked ? "Both sticks" : "Left stick");
        for (const std::string prefix : impact_prefixes) {
            auto *fields = obs_property_group_content(obs_properties_get(options, prefix.substr(0, prefix.size() - 1).c_str()));
            obs_property_set_visible(obs_properties_get(fields, (prefix + "speed").c_str()),
                                     obs_data_get_int(values, (prefix + "trigger").c_str()) == 1);
            obs_property_set_visible(obs_properties_get(fields, (prefix + "color").c_str()),
                                     !obs_data_get_bool(values, (prefix + "trail_color").c_str()));
            obs_property_set_visible(obs_properties_get(fields, (prefix + "fade_color").c_str()),
                                     obs_data_get_bool(values, (prefix + "two_tone").c_str()));
            obs_property_set_visible(obs_properties_get(fields, (prefix + "segments").c_str()),
                                     obs_data_get_int(values, (prefix + "style").c_str()) == 4);
        }
    }
    show("appearance", "xbox_grips", xbox);
    show("appearance", "grip_color", xbox && obs_data_get_bool(values, "xbox_grips"));
    show("appearance", "shell", obs_data_get_int(values, "finish") == 0);
    show("appearance", "glow_color", obs_data_get_bool(values, "custom_glow"));
    show("display", "lcd_mode", lcd);
    for (const char *field : {"logo_gif", "logo_pan_x", "logo_pan_y"})
        show("display", field, obs_data_get_bool(values, "logo_lcd"));
    for (const char *field : {"lcd_gif", "lcd_fit", "lcd_pan_x", "lcd_pan_y"})
        show("display", field, lcd && mode == 1);
    for (const char *field : {"lcd_text", "lcd_speed", "lcd_size", "lcd_text_color"})
        show("display", field, lcd && mode == 2);
    return true;
}

bool remove_shell_skin(obs_properties_t *, obs_property_t *, void *data) {
    auto *source = static_cast<obs_source_t *>(data);
    if (!source)
        return false;

    auto *settings = obs_source_get_settings(source);
    obs_data_set_string(settings, "skin", "");
    obs_source_update(source, settings);
    obs_data_release(settings);
    return true;
}

obs_properties_t *properties(void *) {
    auto *props = obs_properties_create();
    auto *controller = obs_properties_create();
    auto *appearance = obs_properties_create();
    auto *sticks = obs_properties_create();
    auto *display = obs_properties_create();
    auto *layout =
        obs_properties_add_list(controller, "layout", "Layout", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(layout, "Xbox", 0);
    obs_property_list_add_int(layout, "PlayStation", 1);
    obs_properties_add_int(controller, "slot", "XInput slot (0 is first)", 0, 3, 1);
    obs_properties_add_int_slider(sticks, "left", "Left stick radius", 30, 76, 1);
    obs_properties_add_int_slider(sticks, "right", "Right stick radius", 30, 90, 1);
    for (const auto &option :
         {std::pair{"left_void", "Left stick style"}, std::pair{"right_void", "Right stick style"}}) {
        auto *style = obs_properties_add_list(sticks, option.first, option.second, OBS_COMBO_TYPE_LIST,
                                              OBS_COMBO_FORMAT_INT);
        obs_property_list_add_int(style, "Plain Black", 0);
        obs_property_list_add_int(style, "Water", 1);
        obs_property_list_add_int(style, "Deep Space", 2);
        obs_property_list_add_int(style, "Magnetic Dust", 3);
        obs_property_list_add_int(style, "Ink in Water", 4);
        obs_property_list_add_int(style, "Jelly", 5);
        obs_property_list_add_int(style, "Embers", 6);
        obs_property_list_add_int(style, "Gravity Well", 7);
        obs_property_list_add_int(style, "Phosphor CRT", 8);
        obs_property_list_add_int(style, "Pressure Glass", 12);
        obs_property_list_add_int(style, "Vector Grid", 13);
        obs_property_list_add_int(style, "Thermal Trail", 14);
    }
    obs_properties_add_int_slider(sticks, "trail", "Trail duration (ms)", 0, 1500, 10);
    auto *finish = obs_properties_add_list(appearance, "finish", "Matte finish", OBS_COMBO_TYPE_LIST,
                                           OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(finish, "Custom", 0);
    obs_property_list_add_int(finish, "Matte White", 1);

    obs_property_list_add_int(finish, "Matte Green", 3);
    obs_property_list_add_int(finish, "Matte Blue", 4);
    obs_property_list_add_int(finish, "Matte Red", 5);
    obs_property_list_add_int(finish, "Matte Purple", 6);
    obs_properties_add_color(appearance, "shell", "Custom matte color");
    obs_properties_add_color(sticks, "accent", "Stick trail color");
    for (size_t i = 0; i < layer_count; ++i) {
        if (i != rim_impact)
            obs_properties_add_bool(sticks, layer_keys[i], layer_labels[i]);
    }
    auto *face_style = obs_properties_add_list(appearance, "face_color_style", "Face button colors",
                                               OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(face_style, "Colored symbols", 0);
    obs_property_list_add_int(face_style, "Full button color", 1);
    obs_properties_add_bool(appearance, "custom_face_colors", "Use custom face button colors");
    for (size_t layout = 0; layout < std::size(face_color_keys); ++layout)
        for (size_t i = 0; i < std::size(face_color_keys[layout]); ++i)
            obs_properties_add_color(appearance, face_color_keys[layout][i], face_color_labels[layout][i]);
    obs_properties_add_bool(appearance, "custom_glow", "Use custom input glow");
    obs_properties_add_color(appearance, "glow_color", "Input glow color");
    obs_properties_add_path(appearance, "skin", "Shell skin (800 x 520 transparent PNG)", OBS_PATH_FILE,
                            "PNG images (*.png)", nullptr);
    obs_properties_add_button(appearance, "remove_skin", "Remove Shell Skin", remove_shell_skin);
    obs_properties_add_bool(display, "lcd_enabled", "Show LCD");
    auto *lcd_mode = obs_properties_add_list(display, "lcd_mode", "LCD content", OBS_COMBO_TYPE_LIST,
                                             OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(lcd_mode, "Blank glass", 0);
    obs_property_list_add_int(lcd_mode, "GIF", 1);
    obs_property_list_add_int(lcd_mode, "Scrolling text", 2);
    obs_properties_add_path(display, "lcd_gif", "LCD GIF", OBS_PATH_FILE, "GIF (*.gif)", nullptr);
    auto *fit =
        obs_properties_add_list(display, "lcd_fit", "GIF scaling", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(fit, "Fit", 0);
    obs_property_list_add_int(fit, "Fill", 1);
    obs_properties_add_int_slider(display, "lcd_pan_x", "LCD GIF horizontal position", -100, 100, 1);
    obs_properties_add_int_slider(display, "lcd_pan_y", "LCD GIF vertical position", -100, 100, 1);
    obs_properties_add_text(display, "lcd_text", "LCD scrolling text", OBS_TEXT_DEFAULT);
    obs_properties_add_int_slider(display, "lcd_speed", "LCD scroll speed (px/s)", 10, 200, 1);
    obs_properties_add_int_slider(display, "lcd_size", "LCD text size", 10, 64, 1);
    obs_properties_add_color(display, "lcd_text_color", "LCD text color");
    obs_properties_add_bool(display, "logo_lcd", "Replace controller logo with domed LCD");
    obs_properties_add_path(display, "logo_gif", "Logo LCD GIF", OBS_PATH_FILE, "GIF (*.gif)", nullptr);
    obs_properties_add_int_slider(display, "logo_pan_x", "Logo GIF horizontal position", -100, 100, 1);
    obs_properties_add_int_slider(display, "logo_pan_y", "Logo GIF vertical position", -100, 100, 1);
    obs_properties_add_bool(controller, "hide", "Hide when controller is disconnected");
    obs_properties_add_bool(appearance, "xbox_grips", "Show textured Xbox grips");
    obs_properties_add_color(appearance, "grip_color", "Xbox grip color");
    obs_properties_add_group(props, "controller", "Controller", OBS_GROUP_NORMAL, controller);
    obs_properties_add_group(props, "appearance", "Appearance", OBS_GROUP_NORMAL, appearance);
    obs_properties_add_group(props, "sticks", "Stick wells and trails", OBS_GROUP_NORMAL, sticks);
    auto *impact_options = obs_properties_create();
    auto *link_rim = obs_properties_add_bool(impact_options, "rim_linked", "Link left and right sticks");
    obs_property_set_modified_callback(link_rim, update_property_visibility);
    for (size_t i = 0; i < std::size(impact_prefixes); ++i) {
        const std::string prefix = impact_prefixes[i];
        auto *stick_rim = obs_properties_create();
        auto *style = obs_properties_add_list(stick_rim, (prefix + "style").c_str(), "Impact style",
                                             OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
        obs_property_list_add_int(style, "Twin Pulse", 0);
        obs_property_list_add_int(style, "Contact Flash", 1);
        obs_property_list_add_int(style, "Shock Ring", 2);
        obs_property_list_add_int(style, "Sparks", 3);
        obs_property_list_add_int(style, "Segmented Rim", 4);
        obs_property_set_modified_callback(style, update_property_visibility);
        auto *segments = obs_properties_add_list(stick_rim, (prefix + "segments").c_str(), "Segment count",
                                                 OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
        obs_property_list_add_int(segments, "8", 8);
        obs_property_list_add_int(segments, "16", 16);
        auto *trigger = obs_properties_add_list(stick_rim, (prefix + "trigger").c_str(), "Trigger mode",
                                               OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
        obs_property_list_add_int(trigger, "Edge Entry", 0);
        obs_property_list_add_int(trigger, "Hard Flick Only", 1);
        obs_property_list_add_int(trigger, "Edge Hold", 2);
        obs_property_set_modified_callback(trigger, update_property_visibility);
        obs_properties_add_int_slider(stick_rim, (prefix + "threshold").c_str(), "Stick travel threshold (%)", 50, 100, 1);
        obs_properties_add_int_slider(stick_rim, (prefix + "speed").c_str(), "Minimum flick speed (% travel/sec)", 50, 2000, 10);
        obs_properties_add_int_slider(stick_rim, (prefix + "cooldown").c_str(), "Cooldown (ms)", 0, 1000, 10);
        auto *trail_color = obs_properties_add_bool(stick_rim, (prefix + "trail_color").c_str(), "Match stick trail color");
        obs_property_set_modified_callback(trail_color, update_property_visibility);
        obs_properties_add_color(stick_rim, (prefix + "color").c_str(), "Impact color");
        auto *two_tone = obs_properties_add_bool(stick_rim, (prefix + "two_tone").c_str(), "Fade to a second color");
        obs_property_set_modified_callback(two_tone, update_property_visibility);
        obs_properties_add_color(stick_rim, (prefix + "fade_color").c_str(), "Fade color");
        obs_properties_add_bool(stick_rim, (prefix + "speed_strength").c_str(), "Scale brightness and spread with flick speed");
        obs_properties_add_int_slider(stick_rim, (prefix + "duration").c_str(), "Duration (ms)", 60, 1500, 10);
        obs_properties_add_int_slider(stick_rim, (prefix + "spread").c_str(), "Spread (degrees)", 5, 180, 1);
        obs_properties_add_float_slider(stick_rim, (prefix + "core_width").c_str(), "Core thickness (px)", .5, 8., .1);
        obs_properties_add_int_slider(stick_rim, (prefix + "halo").c_str(), "Halo glow (%)", 0, 100, 1);
        obs_properties_add_bool(stick_rim, (prefix + "scrape").c_str(), "Rim Scrape");
        obs_properties_add_bool(stick_rim, (prefix + "release").c_str(), "Release Pulse");
        obs_properties_add_group(impact_options, i ? "rim_right" : "rim_left",
                                 i ? "Right stick" : "Both sticks", OBS_GROUP_NORMAL, stick_rim);
    }
    obs_properties_add_group(props, layer_keys[rim_impact], "Rim Impact", OBS_GROUP_CHECKABLE, impact_options);
    obs_properties_add_group(props, "display", "LCD display", OBS_GROUP_NORMAL, display);
    obs_property_set_modified_callback(layout, update_property_visibility);
    if (has_overlay_update())
        obs_properties_add_button(props, "open_overlay_release", "Update available - Open GitHub",
                                  [](obs_properties_t *, obs_property_t *, void *) {
                                      open_overlay_release();
                                      return false;
                                  });
    for (const char *field : {"xbox_grips", "finish", "custom_glow", "custom_face_colors"})
        obs_property_set_modified_callback(obs_properties_get(appearance, field), update_property_visibility);
    for (const char *field : {"lcd_enabled", "lcd_mode", "logo_lcd"})
        obs_property_set_modified_callback(obs_properties_get(display, field), update_property_visibility);
    return props;
}

const char *name(void *) { return "Gamepad Overlay"; }
uint32_t get_width(void *) { return width; }
uint32_t get_height(void *) { return height; }
} // namespace

bool obs_module_load() {
    GdiplusStartupInput input;
    if (GdiplusStartup(&gdiplus_token, &input, nullptr) != Ok)
        return false;

    struct obs_source_info source{};
    // Keep the original source ID so saved OBS scenes continue to load.
    source.id = "machiko_stick_trails";
    source.type = OBS_SOURCE_TYPE_INPUT;
    source.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW;
    source.get_name = name;
    source.create = create;
    source.destroy = destroy;
    source.update = update;
    source.get_defaults = defaults;
    source.get_properties = properties;
    source.video_tick = tick;
    source.video_render = render;
    source.get_width = get_width;
    source.get_height = get_height;
    obs_register_source(&source);
    start_update_check();
    return true;
}

void obs_module_unload() {
    stop_update_check();
    GdiplusShutdown(gdiplus_token);
}
