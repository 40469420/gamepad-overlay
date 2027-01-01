#include <obs-module.h>
#include <graphics/graphics.h>
#include <util/base.h>
#include "update-check.hpp"
#include "twitch.hpp"
#include <ctime>

#include <graphics/vec4.h>
#include <graphics/vec3.h>
#include <windows.h>
#include <objidl.h>
#include <shlwapi.h>
#include <commdlg.h>
#include <shellapi.h>
#include <chrono>
#include "media.hpp"
#include <gdiplus.h>
#include <Xinput.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "controller-input.hpp"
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

enum StickLayer { radar, rim_impact, compass, fiber, tension, afterimage, constellation, deadzone_ring, chromatic, shockwaves, motion_blur, shedding, elastic, satellites, edge_light, velocity_color, trail_layer, layer_count };
constexpr const char *layer_keys[] = {"stick_radar", "stick_rim_impact", "stick_compass",
                                      "stick_fiber", "stick_tension", "stick_afterimage", "stick_constellation", "stick_deadzone_ring", "stick_chromatic","stick_shockwaves","stick_motion_blur","stick_shedding","stick_elastic","stick_satellites","stick_edge_light","stick_velocity_color","stick_trail_enabled"};
constexpr const char *layer_labels[] = {"Radar blips", "Rim impact", "Etched compass", "Fiber optics", "Stick tension", "Afterimage", "Constellation", "Deadzone ring", "Chromatic split","Shockwaves","Motion blur","Particle shedding","Elastic tether","Satellites","Edge lighting","Velocity color","Trail"};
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

constexpr double ghost_lifetime = .32;
struct StickLayers {
    std::array<Sample, 8> ghosts{};
    size_t next_ghost{};
    double last_ghost{-10};
    bool fading{};
    std::array<Sample, 6> blips{};
    size_t next_blip{};
    double last_blip{-10}, impact_time{-10};
    float impact_angle{};
    float impact_strength{1.f};
    double release_time{-10};
    float release_angle{}, rim_angle{}, scrape_angle{};
    bool at_rim{};
};

constexpr const char *icon_keys[] = {"icon_a", "icon_b", "icon_x", "icon_y"};
constexpr WORD cap_masks[] = {XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y};
struct Component { const char *id, *label; int x,y; };
constexpr Component parts[] = {
    {"left_stick","Left stick",140,246},{"right_stick","Right stick",660,246},
    {"face","Face buttons",610,407},{"pad","D-pad",190,407},
    {"lt","Left trigger",160,82},{"rt","Right trigger",640,82},
    {"lb","Left bumper",160,86},{"rb","Right bumper",640,86},
    {"screen","LCD",400,180},{"badge","Logo LCD",400,65},
    {"back","Back / Share",350,345},{"start","Start / Options",450,345}
};
constexpr bool spotify_mode(long long mode) { return mode==3 || mode==6; }
constexpr bool gif_mode(long long mode) { return mode==1 || mode==6; }

#include "lcd-settings.inl"
#include "well-options.inl"
Color color(long long);
#include "living-options.inl"
#include "button-fx.inl"
constexpr bool resinMaterial(long long id) { return id>=5 && id<=7; }
#include "stream-options.inl"
#include "studio-options.inl"
#include "shell-map.inl"
#include "component-layout.inl"
struct MusicLight {
    bool enabled{};
    int track{}, band{}, target{}, sensitivity{}, release{};
    Color low, high;
    bool perimeter() const { return enabled && target!=2; }
    bool wells() const { return enabled && target!=1; }
};
struct Settings : ComponentLayout {
    LivingOptions living;
    MusicLight lighting;
    ShellMap mapping;
    int transition{};
    float transitionSeconds=.32f;
    bool customTrail[2]{};
    Color trailTint[2];
    StudioSettings studio;
    StreamOptions stream;
    int padStyle{},capFinish{},lettering{},angle{},relief{100};
    bool reflections{},partTint{};
    Color bumper,triggerColor,direction,stickTrim,menu;
    float lx{1},ly{1};
    std::array<FxConfig,18> fx{};
    bool hasFx{};
    LcdOptions panel;
    int gif_brightness{45};
    bool fade{}, floating{}, heatmap{},sessionHeat{};
    int animationFps{};
    int effectBudgetMs{};
    bool press_travel{};
    int press_depth{};
    int press_response{};
    float rebound{};
    bool stick_tilt{};
    int tilt_amount{};
    int tilt_smooth{};
    bool well_light{};
    int light_power{};
    int light_width{};
    bool light_trail{};
    Color light_tint{};
    int idle_style{};
    float delay{10}, fade_time{1}, floor_alpha{}, decay{10};
    bool spotify_bars{};
    bool rgb{}, reactive{}, icons{};
    int material{}, perimeter_mode{}, mix{};
    float clarity{.82f}, led_level{.72f};
    Color resin_tint{255,222,237,255}, led_color{255,150,206,255};
    bool internal_led{};
    Color edge_a, edge_b;
    float cycles{};
    float ring_radius{.15f};
    bool playstation{};
    bool hide{};
    int slot{};
    float left_radius{}, right_radius{}, trail_seconds{};
    float stickLineScale{1.f};
    Color shell, accent;
    Color glow{0, 0, 0, 0};
    bool full_face_color{};
    bool custom_face_colors{};
    std::array<Color, 4> face_colors;
    std::array<int, 2> well_style{};
    float spread{};
    bool mixInk{};
    Color dyeA,dyeB;
    std::array<std::array<WellTune,layer_count+1>,2> tuning{};
    std::array<std::array<bool, layer_count>,2> layers{};
    std::array<RimSettings, 2> rim;
    bool grips{};
    Color grip_color{255, 37, 37, 40};
    bool lcd_enabled{true}, lcd_fill{};
    int lcd_mode{};
    bool deep_notch{};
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

#include "gif-decoder.inl"
struct GifPlayback {
    std::unique_ptr<GifDecoder> decoder;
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
    InkGrid horizontal{}, vertical{}, dye{}, veil{};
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

void update_ink(InkFluid &fluid, Point input, float seconds,bool mix) {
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
    const float share=mix?std::clamp(.5f+(.8f*movement.x+.6f*movement.y)*.5f/std::max(.00001f,speed*step),0.f,1.f):1.f;
    for (int frame = 0; frame < steps; ++frame) {
        fluid.input.x += movement.x;
        fluid.input.y += movement.y;
        const float px = ink_middle + fluid.input.x * (ink_radius - 4.f);
        const float py = ink_middle + fluid.input.y * (ink_radius - 4.f);
        InkGrid u{}, v{}, dye{}, veil{}, pressure{}, divergence{};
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
                    std::min(2.4f, ink_sample(fluid.dye, x - u[i] * step, y - v[i] * step) * .982f + added*share);
                // A slower, more persistent pigment suspended below the main plume.
                veil[i]=std::min(2.f,ink_sample(fluid.veil,x-u[i]*step*.72f,y-v[i]*step*.72f+.045f)*.989f+added*(mix?1-share:.42f));
            }
        }
        fluid.horizontal = u;
        fluid.vertical = v;
        fluid.dye = dye;
        fluid.veil = veil;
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
    bool liveEmbers{};
    int style{};
};

struct ShellFX {
    struct Pixel { int offset; BYTE strength, shade; };
    std::vector<Pixel> print, edge, leds, audience, music, environment;
    struct SpillPoint { int offset; BYTE mask,angle,distance; };
    std::array<std::vector<SpillPoint>,2> spill;
    // Quantized light-space stripes, built once per shell.
    std::vector<std::vector<Pixel>> stripes;
    float pulse{};
    std::array<std::vector<Pixel>, 4> light;
    std::array<float, 4> energy{};
    std::vector<BYTE> film;
    GifPlayback gif;
    bool refresh{true};
};
struct Spectrum {
    std::array<float, 1024> samples{};
    std::array<float, 16> bars{}, levels{};
    std::mutex mutex;
    bool fresh{};
    int mix{-1};
    static void receive(void *param, size_t, audio_data *audio) {
        auto &self = *static_cast<Spectrum *>(param);
        if (!audio || !audio->data[0] || !audio->frames) return;
        std::unique_lock guard(self.mutex, std::try_to_lock);
        if (!guard) return;
        const size_t n = std::min<size_t>(audio->frames, self.samples.size());
        const float *src = reinterpret_cast<const float *>(audio->data[0]) + audio->frames - n;
        std::memmove(self.samples.data(), self.samples.data()+n, (self.samples.size()-n)*sizeof(float));
        std::copy_n(src, n, self.samples.end()-n);
        self.fresh = true;
    }
    void listen(int track) {
        if (track == mix) return;
        if (mix >= 0) obs_remove_raw_audio_callback(size_t(mix), receive, this);
        mix = track;
        samples.fill(0);
        bars.fill(0);
        levels.fill(0);
        fresh = false;
        if (mix >= 0) {
            audio_convert_info format{24000, AUDIO_FORMAT_FLOAT, SPEAKERS_MONO, false};
            obs_add_raw_audio_callback(size_t(mix), &format, receive, this);
        }
    }
    ~Spectrum() { listen(-1); }
    bool step() {
        std::array<float, 1024> frame;
        bool available;
        {
            std::lock_guard guard(mutex);
            available = std::exchange(fresh,false);
            if (available) frame = samples;
        }
        static const auto window = [] {
            std::array<float,1024> w;
            for (size_t j=0;j<w.size();++j) w[j]=.5f-.5f*std::cos(6.2831853f*j/1023.f);
            return w;
        }();
        // One windowed transform supplies all 16 logarithmic bands.
        using Bin=std::complex<float>;
        static const auto roots=[] {
            std::array<Bin,512> table;
            for (size_t i=0;i<table.size();++i)
                table[i]=std::polar(1.f,-6.283185307f*float(i)/1024.f);
            return table;
        }();
        std::array<Bin,1024> bins;
        if (available) {
            for (size_t i=0,j=0;i<frame.size();++i) {
                bins[j]=frame[i]*window[i];
                size_t bit=frame.size()/2;
                while (bit && (j&bit)) { j^=bit; bit>>=1; }
                j^=bit;
            }
            for (size_t half=1;half<bins.size();half*=2) {
                const size_t stride=roots.size()/half;
                for (size_t base=0;base<bins.size();base+=2*half) {
                    for (size_t k=0;k<half;++k) {
                        const Bin odd=bins[base+k+half]*roots[k*stride];
                        bins[base+k+half]=bins[base+k]-odd;
                        bins[base+k]+=odd;
                    }
                }
            }
        }
        bool dirty=false;
        int first=2;
        for (size_t i=0;i<bars.size();++i) {
            const int end=std::max(first+1,int(std::round(2*std::pow(210.,(i+1)/16.))));
            float peak=0;
            if (available)
                for (int k=first;k<end;++k) peak=std::max(peak,std::norm(bins[k]));
            first=end;
            const float level=std::clamp(1.f+std::log10(1e-9f+peak/65536.f)/6.f,0.f,1.f);
            levels[i]=level;
            const float next=std::max(level,bars[i]-.075f);
            dirty |= next != bars[i];
            bars[i]=next;
        }
        return dirty;
    }
};

struct MusicEnvelope {
    // Separate from the LCD's peak hold so short kicks can decay between beats.
    std::array<float,3> target{}, value{};
    bool active() const { return value[0]>0 || value[1]>0 || value[2]>0; }
    void analyze(const Spectrum &audio,const MusicLight &cfg) {
        // At 24 kHz the first five bands end at 258 Hz, the next six at 1.85 kHz.
        auto peak=[&](int first,int end){
            float p=*std::max_element(audio.levels.begin()+first,audio.levels.begin()+end);
            // Shift the useful dynamic range in dB, keeping digital silence dark.
            float gain=(cfg.sensitivity-100)*.003f;
            return std::clamp((p-.30f+gain)*1.65f,0.f,1.f);
        };
        target={peak(0,5),peak(5,11),peak(11,16)};
        if(cfg.band!=4){
            float p=cfg.band?target[cfg.band-1]:*std::max_element(target.begin(),target.end());
            target.fill(p);
        }
    }
    bool tick(float seconds,int release){
        bool changed=false;
        for(size_t i=0;i<value.size();++i){
            float &v=value[i],before=v;
            const float tau=target[i]>v?.014f:release*.001f;
            v+=(target[i]-v)*(1.f-std::exp(-seconds/tau));
            if(std::abs(target[i]-v)<.002f)v=target[i];
            changed|=v!=before;
        }
        return changed;
    }
    float power(float x) const {
        return value[1]+(value[x<.5f?0:2]-value[1])*std::abs(2*x-1);
    }
    static Color tint(const MusicLight &cfg,float x) {
        auto lerp=[x](int a,int b){return BYTE(a+(b-a)*x+.5f);};
        return Color(255,lerp(cfg.low.GetR(),cfg.high.GetR()),lerp(cfg.low.GetG(),cfg.high.GetG()),
                     lerp(cfg.low.GetB(),cfg.high.GetB()));
    }
};

struct Sprite {
    std::unique_ptr<Bitmap> bitmap;
    Rect box;
    template<class Draw>
    void paint(Graphics &g,Rect bounds,Draw draw) {
        if (!bitmap) {
            auto image=std::make_unique<Bitmap>(bounds.Width,bounds.Height,PixelFormat32bppPARGB);
            if (image->GetLastStatus()!=Ok) { draw(g); return; }
            Graphics out(image.get());
            out.Clear(Color(0,0,0,0));
            out.SetSmoothingMode(SmoothingModeAntiAlias);
            out.SetInterpolationMode(InterpolationModeHighQualityBicubic);
            out.TranslateTransform(float(-bounds.X),float(-bounds.Y));
            draw(out);
            box=bounds;
            bitmap=std::move(image);
        }
        g.DrawImage(bitmap.get(),box);
    }
};
float shell_coverage(bool,int,int,float);
#include "studio-renderer.inl"
#include "game-reflection.inl"
struct EffectBudget {
    int limit{},level{},slow{},fast{};
    void configure(int ms){
        if(ms!=limit){limit=ms;level=slow=fast=0;}
    }
    void sample(double ms){
        if(!limit)return;
        slow=ms>limit ? slow+1 : 0;
        fast=ms<limit*.65 ? fast+1 : 0;
        if(slow>=8){level=std::min(2,level+1);slow=0;}
        if(fast>=60){level=std::max(0,level-1);fast=0;}
    }
    int rate(int base)const{
        return level==2 ? 10 : level==1 ? std::min(base,15) : base;
    }
};
struct Overlay {
    EffectBudget effectBudget;
    // Worker publishes only fixed diagnostic categories, never track or user data.
    std::atomic<unsigned> diagnosticState{};
    std::atomic<bool> privacy{},muteReactions{};
    std::atomic<unsigned> skipCards{},counterAdds{};
    std::atomic<bool> resetCount{};
    LivingScene living;
    StudioRenderer gpu;
    GameReflection reflection;
    bool useStudio{};
    std::atomic<bool> studioRequested{},studioReady{};
    std::shared_ptr<StudioModel> studioModel;
    std::shared_ptr<StudioSky> studioSky;
    std::string bakedConfig;
    StudioFrame completedStudio,visibleStudio;
    uint64_t visibleSerial{};
    StreamView stream;
    std::wstring engraving;
    std::unique_ptr<Bitmap> emblem;
    bool watching{};
    ~Overlay(){if(watching)twitch::watch(false);}
    std::mutex configLock;
    std::unique_ptr<obs_data_t,decltype(&obs_data_release)> inputConfig{nullptr,obs_data_release};
    std::atomic<unsigned> inputRevision{};
    unsigned activeDevice=0;
    int fallbackSlot=-1;
    double probeDue=0;
    // The preview and program workers each own their own baked shell.
    bool previewOnly{},studioPreview{},thumbnailOnly{};
    bool forceFrame{true};
    double nextFrame{};
    std::string bakedSkin;
    std::array<FxState,18> fxState{};
    std::array<float,16> pressSpeed{};
    std::array<float,2> triggerTravel{},triggerSpeed{};
    int demoButton{-1};
    float demoTime{};
    obs_source_t *source{};
    std::array<Sprite,11> caps;
    Sprite screen_cache,outgoing;
    LcdLens lensCache;
    double transitionAt{};
    std::unique_ptr<Bitmap> layer_surface;
    GifPlayback boot_gif;
    std::unique_ptr<Image> panel_mark;
    struct Press {
        int key;
        double start{},end{-1};
        unsigned group{};
        Press(int k,double t=0,unsigned g=0):key(k),start(t),group(g){}
        operator int()const{return key;}
    };
    std::deque<Press> presses;
    unsigned chord{};
    int stickDirection[2]{-1,-1};
    double boot_at{-100},idle_since{},last_press{-100};
    float sleep_mix{};
    bool starting{};
    int screen_mode{-1}, screen_battery{-2};
    UINT screen_frame{};
    bool screen_connected{};
    std::array<float,16> screen_bars{};
    std::wstring screen_title, screen_artist, screen_status;
    double screen_progress{}, screen_duration{};
    bool screen_playing{};
    float rest{}, opacity{1}, drift{}, completed_drift{}, texture_drift{};
    std::array<float,16> travel{};
    Point tilt{}, completed_tilt{}, texture_tilt{};
    Point rock{},rockSpeed{};
    std::array<float,18> heat{};
    Spectrum spectrum, lightingSpectrum;
    MusicEnvelope envelope;
    SpotifyReader spotify;
    Track track;
    std::unique_ptr<Bitmap> cover,previousCover;
    double artworkAt{},progressAt{},progressBase{};
    std::array<Color,2> albumTint{},previousTint{};
    int battery{-1};
    double battery_due{};
    ShellFX fx;
    std::array<std::unique_ptr<Image>, 4> icons;
    std::array<StickLayers, 2> stick_layers{};
    mutable std::array<WellScene,2> scenes{};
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
    pads110::Clock::time_point lastMotion{};
    std::unique_ptr<Image> skin;
    std::unique_ptr<Image> artwork;
    std::unique_ptr<Bitmap> scaled_artwork;
    std::vector<BYTE> shell_base;
    int baseTriggers{-1},lastTriggers{-1};
    std::unique_ptr<Bitmap> face_colors_cache;
    Rect face_colors_bounds;
    GifPlayback lcd_gif, logo_gif;
    double lcd_started{};
    std::vector<BYTE> pixels = std::vector<BYTE>(width * height * 4);
    std::vector<BYTE> completed_pixels, upload_pixels;
    std::mutex completed_mutex;
    bool completed_frame{}, hide_completed{}, hide_texture{}, texture_ready{};
    std::mutex work_mutex;
    std::condition_variable work_ready;
    std::unique_ptr<obs_data_t,decltype(&obs_data_release)> pendingConfig{nullptr,obs_data_release};
    float pending_seconds{};
    bool stopping{};
    std::thread worker;
    gs_texture_t *texture{};
    gs_effect_t *fadeEffect{};
    bool transformDirty{},presentationDirty{},completedImage{},completedScene{};
    float completedAlpha{1},textureAlpha{1};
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
        return std::min({outside(400,266,26,23),outside(248,78,16,11),outside(552,78,16,11),
                         outside(167, 115, 30, 0), outside(167, 198, 30, 0), outside(123, 156, 29, 0),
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
        return ps ? merge(sticks, islands) - islands + islands*(settings.relief-100)*.003f : merge(sticks, merge(face * .24f, pad * .62f));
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
            if (!resinMaterial(settings.material) && near_well && d < cleanup) {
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
            const float hi = height_at(x+2*settings.lx,y+2*settings.ly);
            const float lo = height_at(x-2*settings.lx,y-2*settings.ly);
            float relief = (hi - lo) * .44f * settings.relief;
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

// Chopped bundles in resin. Each bundle shares a reflection direction, but
// its individual fibres have uneven ends and slightly different brightness.
const std::vector<BYTE> &carbon_finish() {
    static const auto plate=[] {
        std::vector<BYTE> out(800*512,24);
        unsigned seed=0xc93d17b5;
        const auto random=[&](){
            seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
            return float(seed>>8)/16777216.f;
        };
        for(int n=0;n<13200;++n){
            const float x0=random()*854-27, y0=random()*566-27;
            const float theta=random()*3.141593f;
            const float dx=std::cos(theta),dy=std::sin(theta);
            const float scale=n<6500 ? 1.f : (n<10100 ? .64f:.32f);
            const float length=(7+random()*17)*scale, radius=(1.8f+random()*5)*scale;
            const float slope=(random()-.5f)*.8f, curl=(random()-.5f)*radius;
            const float cut=(random()-.5f)*.65f;
            const float light=std::cos(theta-.6f+(x0-400)*.0016f+y0*.0007f);
            const float glint=light*light*light*light;
            const float level=14+random()*17+glint*(7+random()*40);
            const float taper=random()*.55f, phase=random()*6.28f;
            float ends[32], fibres[32];
            for(int i=0;i<32;++i){ends[i]=random()*.23f;fibres[i]=random()-.5f;}
            const int rx=int(std::abs(dx)*length*1.5f+std::abs(dy)*radius*1.6f+2);
            const int ry=int(std::abs(dy)*length*1.5f+std::abs(dx)*radius*1.6f+2);
            for(int y=std::max(0,int(y0)-ry);y<=std::min(511,int(y0)+ry);++y){
                for(int x=std::max(0,int(x0)-rx);x<=std::min(799,int(x0)+rx);++x){
                    const float along=((x-x0)*dx+(y-y0)*dy)/length;
                    if(std::abs(along)>1.45f)continue;
                    const float cross=(y-y0)*dx-(x-x0)*dy-curl*along*along;
                    const float v=cross/radius;
                    if(std::abs(v)>1.3f)continue;
                    const int strand=int((v+1.4f)*11);
                    const float side=radius*(1-std::abs(v)-taper*std::abs(along)+slope*along*.4f);
                    const float end=length*(1-ends[strand]-std::abs(along+cut*v));
                    const float coverage=std::clamp(std::min(side,end)+.5f,0.f,1.f);
                    if(!coverage)continue;
                    const float value=level*(1+.33f*fibres[strand]+.11f*std::sin(phase+cross*3)+.14f*along);
                    auto &pixel=out[y*800+x];
                    pixel=BYTE(pixel+(value-pixel)*coverage+.5f);
                }
            }
        }
        return out;
    }();
    return plate;
}
// Work in the original 800 x 512 artwork space. Keep the painted legends,
// cap rims and shadows separate so tinting never flattens the button profile.
void xbox_caps(Bitmap &art,const Settings &cfg) {
    constexpr Point centers[]={{599,209},{651,157},{546,157},{598,105}};
    for (size_t i=0;i<4;++i) {
        const auto tint=cfg.face_colors[i];
        const int cx=int(centers[i].x),cy=int(centers[i].y);
        for(int dy=-33;dy<=36;++dy)for(int dx=-33;dx<=33;++dx) {
            const float r=std::hypot(float(dx),float(dy));
            if(r>34)continue;
            Color src;
            art.GetPixel(cx+dx,cy+dy,&src);
            const float light=.21f*src.GetR()+.72f*src.GetG()+.07f*src.GetB();
            const float rim=std::clamp((r-26)/2,0.f,1.f)*std::clamp((34-r)/5,0.f,1.f);
            const float shadow=1-rim*(.10f+.065f*dy/30.f);
            // Smooth coverage from the source's antialiased lettering.
            const float coverage=std::clamp((light-61)/134,0.f,1.f)*std::clamp((21-r)/2,0.f,1.f);
            const float bevel=std::clamp((light-197)/55,-1.f,1.f);
            auto channel=[&](BYTE value,BYTE pigment) {
                float target=cfg.custom_face_colors ? float(pigment) : 16.f+.80f*pigment;
                target*=1.f+.12f*bevel;
                return BYTE(std::clamp((value*shadow*(1-coverage)+target*coverage)+.5f,0.f,255.f));
            };
            art.SetPixel(cx+dx,cy+dy,Color(src.GetA(),channel(src.GetR(),tint.GetR()),
                channel(src.GetG(),tint.GetG()),channel(src.GetB(),tint.GetB())));
        }
    }
}
std::unique_ptr<Image> finish_artwork(Image &source, Image *skin, Color tint, bool clear_xbox_center = false,
                                      const Settings *settings = nullptr, Bitmap *inside = nullptr) {
    auto finished = std::make_unique<Bitmap>(800, 512, PixelFormat32bppARGB);
    {
        Graphics graphics(finished.get());
        graphics.DrawImage(&source, Rect(0, 0, 800, 512));
    }
    // Repair the original plastic before applying the carbon, so the fibres stay continuous.
    const auto repair_center=[&](){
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
    };
    const BYTE *carbon=settings && settings->material==1 ? carbon_finish().data() : nullptr;
    if(carbon || inside || skin)repair_center();
    Bitmap print(800, 512, PixelFormat32bppARGB);
    if (skin) {
        Graphics graphics(&print);
        mapSkin(graphics,*skin,settings?settings->mapping:ShellMap{},true);
    }
    for (int y = 0; y < 512; ++y) {
        for (int x = 0; x < 800; ++x) {
            Color original;
            finished->GetPixel(x, y, &original);
            if (!original.GetA())
                continue;
            const float tone =
                (original.GetR() * .21f + original.GetG() * .72f + original.GetB() * .07f) / 255.f;
            float material = std::clamp((tone - .15f) / .23f, 0.f, 1.f) *
                                   (settings ? shell_coverage(settings->playstation, x, y, tone) : 1.f);
            if(settings && settings->playstation)
                material*=std::clamp((std::hypot(x-400.f,y-266.f)-24.f)/2.f,0.f,1.f);
            // Re-dye the existing molded parts before shell finishing. Retain
            // photographic seams, recesses and contact shadows at the edges.
            if(settings && settings->partTint){
                const bool sony=settings->playstation;
                const bool pad=!settings->padStyle && (sony ?
                    (x>=96 && x<=238 && y>=87 && y<=227 && tone<.44f):
                    std::hypot((x-299.f)*.975f,y-280.f)<66.f);
                const bool menu=sony && (std::abs(x-248)<15 || std::abs(x-552)<15) && std::abs(y-78)<24;
                if(pad || menu){
                    Color paint=menu?settings->menu:settings->direction;
                    float mix=std::clamp((.42f-tone)*6.f,0.f,1.f)*std::clamp((tone-.035f)*12.f,0.f,1.f);
                    if(sony){
                        // Limit dye to the raised face. The black groove and
                        // bright outer fillet can share the same source luma.
                        const float dx=std::abs(x-167.f),dy=std::abs(y-156.f);
                        const bool vertical=dy>dx;
                        float u=std::min(dx,dy),v=std::max(dx,dy);
                        float qx=u-(vertical?13.f:12.f),qy=v-(vertical?56.f:57.f);
                        float dist=std::max(u-v+8.f,std::max(qx,qy)-8.f);
                        if(qx>0 && qy>0)dist=std::max(dist,std::hypot(qx,qy)-8.f);
                        if(menu)dist=std::hypot(std::min(std::abs(x-248.f),std::abs(x-552.f)),
                                                std::max(0.f,std::abs(y-78.f)-8.f))-11.5f;
                        mix*=std::clamp((1.f-dist)*.45f,0.f,1.f);
                    }
                    auto dye=[&](BYTE v,BYTE c){
                        float dyed=std::min(255.f,c*(.32f+tone*2.6f)+tone*30);
                        return BYTE(v+(dyed-v)*mix);
                    };
                    original=Color(original.GetA(),dye(original.GetR(),paint.GetR()),
                                   dye(original.GetG(),paint.GetG()),dye(original.GetB(),paint.GetB()));
                    material*=1-mix;
                }
            }
            Color ink(0, 0, 0, 0);
            if (skin)
                print.GetPixel(x, y, &ink);
            float grain = 0;
            const float projection=settings ? (x-400)*settings->lx+(y-230)*settings->ly : 0;
            const float glint=std::max(0.f,1-std::abs(projection+145)/112);
            if (settings && settings->material) {
                const auto noise = [](unsigned n) {
                    n = (n ^ (n >> 16)) * 0x7feb352dU;
                    n = (n ^ (n >> 15)) * 0x846ca68bU;
                    return float((n ^ (n >> 16)) & 255) / 255.f - .5f;
                };
                const float fine = noise(x + y * 800);
                switch (settings->material) {
                case 1: grain=fine*4; break;
                case 2: grain = 5*noise(y*800+x/56)+fine*4+3*noise(y)+13*glint-8; break;
                case 3: grain = 17 + fine * 22 + 28 * std::pow(std::max(0.f, std::cos((x+y) * .009f)), 8.f); break;
                case 4: grain = -tone * 42 + fine * 15; break;
                case 8: grain=fine*6+glint*14+tone*tone*9-15; break;
                case 9: grain=glint*glint*glint*20+tone*6+fine*2; break;
                case 10: grain=glint*8+fine*3-5; break;
                case 11: {
                    const float u=(x+y)*.7071f,v=(x-y+512)*.7071f;
                    const bool warp=((int(u/4)+int(v/4))%4)<2;
                    const float strand=warp?u:v;
                    const float bundle=std::sin(std::fmod(strand,4.f)*.785398f);
                    grain=fine*3+bundle*(warp?7+glint*5:4+glint*2)+
                          .8f*std::cos(strand*3.14159f);
                    break;
                }
                }
            }
            float clearcoat=0;
            if(carbon) {
                const float sweep=(x+.77f*y-314.f)/123.f;
                clearcoat=std::max(0.f,1.f-sweep*sweep);
                clearcoat=clearcoat*clearcoat*12.f;
            }
            float contour=0;
            if(settings && settings->playstation){
                const float side=std::abs(x-400.f)/400.f;
                const float rim=std::clamp((side-.58f)*2.5f,0.f,1.f);
                contour=6*std::max(0.f,1.f-std::abs(y+.17f*x-162.f)/170.f)
                    -14*rim*rim-6*std::clamp((y-251.f)/185.f,0.f,1.f);
            }
            if(settings && !settings->playstation) {
                // Broad soft light across the crown, rolled sides and undercut.
                const float side=std::abs(x-400.f)/400.f;
                const float roll=std::clamp((side-.48f)*2.f,0.f,1.f);
                const float crown=std::max(0.f,1-std::abs(y-107.f)/210.f);
                contour=10*crown-21*roll*roll-9*std::clamp((y-205.f)/170.f,0.f,1.f);
                const auto island=[&](float cx,float cy,float radius) {
                    const float d=std::hypot(x-cx,y-cy);
                    const float t=std::clamp((radius-d)/8.f,0.f,1.f);
                    const float lip=std::max(0.f,1.f-std::abs(d-radius+3.f)/4.f);
                    const float shade=std::max(0.f,1.f-std::abs(d-radius-4.f)/10.f);
                    const float slope=((cy-y)+.38f*(cx-x))/radius;
                    return t*(5.f+3.f*slope)+lip*7.f*slope-shade*(6.f-5.f*slope);
                };
                if(x>492 && y<264)contour+=.32f*island(599,157,93);
                if(x>207 && x<392 && y>186)contour+=island(299,280,81);
                if(!settings->material) {
                    unsigned seed=unsigned(x+800*y)*0x9e3779b9u;
                    seed=(seed^(seed>>16))*0x7feb352du;
                    grain+=(float((seed>>24)&255)/255.f-.5f)*6.f;
                }
            }
            if(settings && settings->angle)contour+=std::clamp(((x-400)+(y-230)-projection)*.022f,-14.f,14.f);
            const float opacity = ink.GetA() / 255.f * (settings?settings->mapping.opacity*.01f:1.f);
            Color board(0,0,0,0);
            float shine=0;
            if (inside) {
                inside->GetPixel(x,y,&board);
                const float stripe=std::max(0.f,1-std::abs((x+.68f*y-311.f)/115.f));
                shine=std::max(0.f,tone-.77f)*125.f+stripe*stripe*10.f;
                if (settings->material==6) grain=float((unsigned(x+y*800)*2654435761u)>>24)*.025f-3.f;
            }
            const auto channel = [&](BYTE base, BYTE finish, BYTE pattern, BYTE layer, BYTE dye, float phase) {
                const float pigment = (finish * (1.f - opacity) + pattern * opacity) / 255.f;
                float colored = base * (.08f + .92f * pigment);
                if(settings && settings->material==10)colored+=(4.f+2.f*glint)*std::sin(projection*.007f+phase);
                if(settings && settings->material==11)colored=colored*.185f+tone*8;
                if (carbon) {
                    const float depth=carbon[y*800+x]*(.20f+.8f*tone);
                    const float resin=depth*(.39f+.63f*finish/255.f)+tone*tone*(14.f+clearcoat);
                    colored=resin+(colored-resin)*opacity;
                }
                if (inside) {
                    const bool frost=settings->material==6, dark=settings->material==7;
                    const float filter=dye/255.f;
                    const float visibility=settings->clarity*(frost?.52f:1.f);
                    const float plastic=base*filter*(dark?.19f:(frost?1.f:1.f-.56f*settings->clarity));
                    const float detail=layer*(.35f+.65f*filter)*(.81f+.31f*tone)*(dark?.52f:1.f);
                    const float resin=plastic+(detail-plastic)*visibility+shine*(dark?.62f:1.f);
                    colored=resin+(colored-resin)*opacity;
                }
                // The original texture sets the lightness of every printed pixel.
                return BYTE(std::clamp(base + (colored + grain + contour*(.24f+.76f*colored/255.f) - base) * material, 0.f, 255.f));
            };
            finished->SetPixel(x, y,
                               Color(original.GetA(), channel(original.GetR(), tint.GetR(), ink.GetR(), board.GetR(), settings ? settings->resin_tint.GetR() : 255, 0.f),
                                     channel(original.GetG(), tint.GetG(), ink.GetG(), board.GetG(), settings ? settings->resin_tint.GetG() : 255, 2.f),
                                     channel(original.GetB(), tint.GetB(), ink.GetB(), board.GetB(), settings ? settings->resin_tint.GetB() : 255, 4.f)));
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
                    const float relief = 2.6f*ring + 6.f*mark + 1.5f*grain - v*ring*1.6f;
                    const float roll = std::clamp(1.f - std::abs(mirrored - 112.f) / 120.f, 0.f, 1.f);
                    const float shoulder=std::clamp(1.f-std::abs(mirrored-(153.f-.19f*y))/89.f,0.f,1.f);
                    const float bounce=13.f*shoulder*shoulder*light+3.f*roll
                        +10.f*std::max(0.f,1.f-std::abs(edge-3.f)/2.f);
                    const auto rubber = [&](BYTE shell, BYTE pigment) {
                        const float grip = pigment * (.15f + 1.02f * light) + relief + bounce;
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
    if(!carbon && !inside && !skin)repair_center();
    if (settings)
        emboss_shell(*finished, *settings);
    if(settings && !settings->playstation && !settings->full_face_color)
        xbox_caps(*finished,*settings);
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
    gif_state={};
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
    if(count>1){
        auto decoder=std::make_unique<GifDecoder>();
        if(decoder->start(gif,count))gif_state.decoder=std::move(decoder);
    }
    gif_state.image = std::move(gif);
}

void advance_gif(GifPlayback &gif_state, double now) {
    if (gif_state.frame_ends.size() < 2)
        return;
    const auto &ends = gif_state.frame_ends;
    const double elapsed = std::fmod(now - gif_state.started, ends.back());
    const UINT frame = UINT(std::upper_bound(ends.begin(), ends.end(), elapsed) - ends.begin());
    if(gif_state.decoder){
        if(frame<ends.size())gif_state.decoder->advance(frame,gif_state.frame,gif_state.image);
        return;
    }
    if (frame != gif_state.frame && frame < ends.size()) {
        GUID frames = FrameDimensionTime;
        if (gif_state.image->SelectActiveFrame(&frames, frame) == Ok)
            gif_state.frame = frame;
    }
}

void prepare_shell(ShellFX &fx, Image &source, const Settings &cfg,bool audience) {
    std::vector<BYTE> raw(width * height * 4);
    {
        Bitmap img(width, height, width*4, PixelFormat32bppARGB, raw.data());
        Graphics g(&img);
        g.DrawImage(&source, Rect(20, 53, 760, 467));
    }
    const Point xbox[] = {{599,209},{651,157},{547,157},{598,105}};
    const Point sony[] = {{635,210},{693,154},{579,154},{635,97}};
    const Point *caps = cfg.playstation ? sony : xbox;
    if (cfg.reflections) fx.stripes.resize(768);
    if (fx.gif.image) fx.film.resize(raw.size());
    for (int y = 53; y < height; ++y) {
        for (int x = 20; x < 780; ++x) {
            const int off = (y*width+x)*4;
            const BYTE *pixel = raw.data()+off;
            if (pixel[3] < 150) continue;
            if (cfg.rgb || cfg.panel.albumColors || cfg.lighting.perimeter()) {
                const int reach=cfg.lighting.perimeter()?18:5;
                for (int d = 1; d <= reach; ++d) {
                    if (y+d >= height || pixel[d*4+3]<128 || pixel[3-d*4]<128 ||
                        pixel[3-d*width*4]<128 || pixel[3+d*width*4]<128) {
                        if((cfg.rgb || cfg.panel.albumColors) && d<=5){
                            const float angle = std::atan2(float(y-270),float(x-400));
                            fx.edge.push_back({off, BYTE(d<=2 ? 224 : (6-d)*30), BYTE((angle+3.141593f)*40.5f)});
                        }
                        if(cfg.lighting.perimeter()){
                            const float fade=(19-d)/16.f;
                            fx.music.push_back({off,BYTE(d<=3?255:155*fade*fade),BYTE((x-20)*255/759)});
                        }
                        break;
                    }
                }
            }
            if (!cfg.living.active() && !cfg.spread && !cfg.reactive && !audience && !cfg.internal_led && !cfg.reflections && !fx.gif.image) continue;
            const int u = (x-20)*800/760, v = (y-53)*512/467;
            auto luminance=[](const BYTE *p){return (.21f*p[2]+.72f*p[1]+.07f*p[0])/255.f;};
            float tone=luminance(pixel);
            // Match finish_artwork's repaired shell under the Xbox LCD. The
            // original share legend must not punch through an animated print.
            if(!cfg.playstation && cfg.lcd_enabled && u>364 && u<436 && v>163 && v<230){
                auto row=raw.data()+y*width*4;
                float left=luminance(row+366*4),right=luminance(row+434*4);
                float strength=std::min({1.f,(u-364)/9.f,(436-u)/9.f,(v-163)/9.f,(230-v)/9.f});
                tone+=(left+(right-left)*(u-364)/72.f-tone)*strength;
            }
            float mask = shell_coverage(cfg.playstation,u,v) * std::clamp((tone-.15f)/.23f,0.f,1.f);
            if (!cfg.playstation && cfg.grips && v>140) {
                const float down = float(v-145);
                if (std::min(u,799-u) < 49 + .40f*down + .00184f*down*down) continue;
            }
            if (mask <= 0) continue;
            if(cfg.living.layer())fx.environment.push_back({off,BYTE(mask*pixel[3]),BYTE(148+107*tone)});
            if(cfg.spread || cfg.living.bounce)for(int side=0;side<2;++side){
                Point center=stick_center(cfg.playstation,side);
                float dx=x-20-center.x*.95f,dy=y-53-center.y*467/512;
                float dist=std::sqrt(dx*dx+dy*dy)-stick_radius(cfg,side);
                if(dist>=0 && dist<80)fx.spill[side].push_back({off,BYTE(mask*pixel[3]),
                    BYTE((std::atan2(dy,dx)+3.141593f)*40.5f),BYTE(dist)});
            }
            if(audience)fx.audience.push_back({off,BYTE(mask*pixel[3]),BYTE((u+v/2)*255/1056)});
            if (cfg.reflections) {
                int band=384+int(((u-400)*cfg.lx+(v-230)*cfg.ly)*.5f);
                fx.stripes[std::clamp(band,0,767)].push_back({off,BYTE(mask*pixel[3]),0});
            }
            if (fx.gif.image) fx.print.push_back({off,BYTE(mask*224*(cfg.mapping.opacity*.01f)),BYTE(tone*255)});
            if (cfg.internal_led) {
                const float side=float(std::min(u,799-u));
                const float d=std::min({std::hypot(side-106.f,v-226.f),std::hypot(side-208.f,v-54.f),
                                        std::hypot(side-92.f,v-428.f)});
                if (d<72) {
                    const float a=1-d/72;
                    fx.leds.push_back({off,BYTE(mask*cfg.led_level*(155*a*a+100*std::max(0.f,1-d/10))),0});
                }
            }
            if (!cfg.reactive || u<440 || v>310) continue;
            for (size_t i=0; i<4; ++i) {
                const float dist = std::hypot(u-caps[i].x,v-caps[i].y);
                if (dist>=95) continue;
                const float falloff = std::clamp((95.f-dist)/66.f,0.f,1.f);
                fx.light[i].push_back({off,BYTE(180*mask*falloff*falloff),0});
            }
        }
    }
}

Color blendAlbum(Color,Color,float);
bool albumActive(const Overlay &);
Color albumColor(const Overlay &,int);
Color albumMix(const Overlay &,float);
void paintLiving(Overlay &o);
void advanceLiving(Overlay &o,const XINPUT_GAMEPAD &previous,float seconds);
void apply_shell(Graphics &g, Overlay &o) {
    auto &fx = o.fx;
    const bool lit=!fx.music.empty() && o.envelope.active();
    const bool spread=o.settings.spread>0 && (o.scenes[0].energy>.005f || o.scenes[1].energy>.005f ||
        o.scenes[0].splashAge<.62f || o.scenes[1].splashAge<.62f);
    const bool living=o.settings.living.active();
    if (!living && !spread && !lit && !o.stream.effect && fx.stripes.empty() && !fx.gif.image && fx.edge.empty() && fx.pulse<=0 &&
        std::none_of(fx.energy.begin(), fx.energy.end(), [](float e){return e>0;})) return;
    g.Flush(FlushIntentionSync);
    auto blend = [](BYTE &dst, int src, int a) {
        dst = BYTE((dst*(255-a)+src*a+127)/255);
    };
    if (fx.gif.image) {
        if (fx.refresh) {
            Bitmap film(width,height,width*4,PixelFormat32bppARGB,fx.film.data());
            Graphics painter(&film);
            painter.Clear(Color(0,0,0,0));
            painter.SetInterpolationMode(InterpolationModeBilinear);
            mapSkin(painter,*fx.gif.image,o.settings.mapping,false);
            fx.refresh = false;
        }
        for (auto p : fx.print) {
            BYTE *dst = o.pixels.data()+p.offset;
            const BYTE *src = fx.film.data()+p.offset;
            const int a = src[3]*p.strength/255;
            for (int c=0;c<3;++c) blend(dst[c],src[c]*p.shade/255,a);
        }
    }
    if(living)paintLiving(o);
    if(!fx.stripes.empty()){
        const auto &cfg=o.settings;
        constexpr int strength[]={8,15,18,16,5,24,14,18,16,26,18,12};
        constexpr int spread[]={72,54,64,76,96,32,66,36,54,29,67,44};
        const int radius=spread[cfg.material];
        const float mid=312+108*(o.tilt.x*cfg.lx+o.tilt.y*cfg.ly);
        for(int i=std::max(0,int(mid)-radius);i<=std::min(767,int(mid)+radius);++i){
            const float d=(i-mid)/radius;
            const float f=std::max(0.f,1-d*d);
            const int level=int(strength[cfg.material]*f*f);
            if(!level)continue;
            for(auto p:fx.stripes[i]){
                BYTE *dst=o.pixels.data()+p.offset;
                const int a=p.strength*level/255;
                for(int j=0;j<3;++j)blend(dst[j],dst[3],a);
            }
        }
    }
    for (size_t i=0;i<4;++i) {
        if (fx.energy[i]<=0) continue;
        const Color color = o.settings.glow.GetA() ? o.settings.glow : o.settings.face_colors[i];
        const BYTE rgb[] = {color.GetB(),color.GetG(),color.GetR()};
        for (auto p : fx.light[i]) {
            BYTE *dst = o.pixels.data()+p.offset;
            const int a = int(p.strength * fx.energy[i]);
            for (int c=0;c<3;++c) blend(dst[c],std::min(255,rgb[c]+dst[c]/3),a);
        }
    }
    if (fx.pulse>0) {
        const auto c=o.settings.led_color;
        const BYTE rgb[]={c.GetB(),c.GetG(),c.GetR()};
        for (auto p:fx.leds) {
            BYTE *dst=o.pixels.data()+p.offset;
            const int alpha=int(p.strength*fx.pulse);
            for(int k=0;k<3;++k)dst[k]=BYTE(std::min(255,dst[k]+rgb[k]*alpha/255));
        }
    }
    if(o.stream.effect){
        const int mode=o.stream.effect;
        const float power=mode==1?.35f+.27f*std::sin(float(o.time)*7):.52f;
        const Color tint=mode==5?o.stream.takeover:mode==4?o.settings.stream.color:mode==3?Color(255,45,197,255):Color(255,186,92,255);
        BYTE colors[256][3];
        for(int i=0;i<256;++i){
            const BYTE rgb[]={tint.GetB(),tint.GetG(),tint.GetR()};
            for(int j=0;j<3;++j)colors[i][j]=mode==2?BYTE(128+125*std::sin(i*.02454+o.time*3+j*2.094)):rgb[j];
        }
        for(auto p:fx.audience){
            BYTE *dst=o.pixels.data()+p.offset;
            if(mode==5){
                int light=(dst[0]+2*dst[1]+dst[2])/4;
                for(int j=0;j<3;++j){
                    int value=colors[p.shade][j]*(90+light)/275+light/13;
                    blend(dst[j],std::min(value,int(dst[3])),p.strength*9/10);
                }
            }else for(int j=0;j<3;++j)blend(dst[j],colors[p.shade][j]*dst[3]/255,int(power*p.strength));
        }
    }
    if(spread)for(int side=0;side<2;++side){
        const auto &s=o.scenes[side];const auto &cfg=o.settings;
        const int style=cfg.well_style[side];
        if(!style || (s.energy<.005f && s.splashAge>=.62f))continue;
        auto &tune=cfg.tuning[side][layer_count];
        const float reach=8+cfg.spread*72,age=std::min(1.f,s.splashAge/.62f);
        float amount[256],kick[256];BYTE shades[256][3];
        for(int i=0;i<256;++i){
            float angle=i/40.5f-3.141593f,x=std::cos(angle),y=std::sin(angle);
            float dir=std::max(0.f,x*s.last.x+y*s.last.y);
            float alignment=std::max(0.f,x*s.impact.x+y*s.impact.y);
            amount[i]=s.energy*(.15f+.8f*dir*dir);
            kick[i]=std::pow(alignment,14.f)*s.splashPower*(1-age);
            Color tint=style==pond?Color(255,72,221,211):style==6?Color(255,255,126,33):cfg.accent;
            if(style==16)tint=Color(255,210,233,255);
            if(style==4 && cfg.mixInk)tint=blendAlbum(cfg.dyeB,cfg.dyeA,std::clamp(.5f+.4f*x+.3f*y,0.f,1.f));
            if(tune.palette)tint=blendAlbum(tune.a,tune.b,.5f+.5f*x);
            shades[i][0]=tint.GetB();shades[i][1]=tint.GetG();shades[i][2]=tint.GetR();
        }
        for(auto p:fx.spill[side]){
            float dist=p.distance/reach;
            if(dist>=1)continue;
            float front=std::max(0.f,1-std::abs(dist-age)*5);
            int a=int(p.mask*tune.alpha*std::min(.90f,(1-dist)*(amount[p.angle]+front*kick[p.angle])));
            if(!a)continue;
            auto *dst=o.pixels.data()+p.offset;
            for(int c=0;c<3;++c)blend(dst[c],shades[p.angle][c]*dst[3]/255,a);
        }
    }
    if (!fx.edge.empty() && (o.settings.rgb || albumActive(o))) {
        BYTE palette[256][3];
        const auto &cfg = o.settings;
        const float phase = float(std::fmod(o.time * cfg.cycles, 1.));
        const bool album=albumActive(o);
        const auto ca=album?albumColor(o,0):cfg.edge_a,cb=album?albumColor(o,1):cfg.edge_b;
        const BYTE a[] = {ca.GetB(),ca.GetG(),ca.GetR()};
        const BYTE b[] = {cb.GetB(),cb.GetG(),cb.GetR()};
        for (int i=0;i<256;++i) {
            const float angle = 6.283185f*(i/256.f+phase);
            const float t = album?.5f+.5f*std::cos(6.283185f*i/256):cfg.perimeter_mode == 1 ? 0.f : .5f+.5f*std::cos(angle);
            for (int c=0;c<3;++c)
                palette[i][c] = !album && cfg.perimeter_mode == 0 ? BYTE(138+117*std::cos(angle+2.094395f*c))
                                                        : BYTE(a[c]+(b[c]-a[c])*t);
        }
        for (auto p : fx.edge) {
            BYTE *dst = o.pixels.data()+p.offset;
            for (int c=0;c<3;++c) blend(dst[c],palette[p.shade][c],p.strength);
        }
    }
    if(lit){
        BYTE ramp[256][4];
        for(int i=0;i<256;++i){
            float x=i/255.f;
            Color c=albumActive(o)?albumMix(o,x):MusicEnvelope::tint(o.settings.lighting,x);
            ramp[i][0]=c.GetB();ramp[i][1]=c.GetG();ramp[i][2]=c.GetR();
            ramp[i][3]=BYTE(255*o.envelope.power(x));
        }
        for(auto p:fx.music){
            BYTE *dst=o.pixels.data()+p.offset;
            const BYTE *src=ramp[p.shade];
            int a=p.strength*src[3]/255;
            for(int c=0;c<3;++c)blend(dst[c],src[c]*dst[3]/255,a);
        }
    }
}

#include "panel-transition.inl"
#include "album-light.inl"
#include "well-tick.inl"
#include "button-render.inl"
bool sameFinish(const Settings &a,const Settings &b){
    if(a.floating!=b.floating || a.playstation!=b.playstation)return false;
    if(a.floating)return true;
    if(a.living.layer()!=b.living.layer() || bool(a.living.bounce)!=bool(b.living.bounce))return false;
    if(!(a.mapping==b.mapping))return false;
    if(a.stream.reacts()!=b.stream.reacts())return false;
    if(a.deep_notch!=b.deep_notch || a.angle!=b.angle || a.relief!=b.relief || a.reflections!=b.reflections ||
       a.capFinish!=b.capFinish || a.lettering!=b.lettering || a.partTint!=b.partTint ||
       a.padStyle!=b.padStyle || a.bumper.GetValue()!=b.bumper.GetValue() ||
       a.triggerColor.GetValue()!=b.triggerColor.GetValue() || a.direction.GetValue()!=b.direction.GetValue() ||
       a.stickTrim.GetValue()!=b.stickTrim.GetValue() || a.menu.GetValue()!=b.menu.GetValue())return false;
    if(a.material!=b.material || a.left_radius!=b.left_radius || a.right_radius!=b.right_radius ||
       a.shell.GetValue()!=b.shell.GetValue() || a.lcd_enabled!=b.lcd_enabled || a.logo_enabled!=b.logo_enabled ||
       a.grips!=b.grips || a.grip_color.GetValue()!=b.grip_color.GetValue() ||
       a.full_face_color!=b.full_face_color || a.custom_face_colors!=b.custom_face_colors ||
       a.rgb!=b.rgb || bool(a.spread)!=bool(b.spread) || a.panel.albumColors!=b.panel.albumColors || a.lighting.perimeter()!=b.lighting.perimeter() ||
       a.reactive!=b.reactive || a.internal_led!=b.internal_led ||
       a.led_level!=b.led_level || a.clarity!=b.clarity || a.resin_tint.GetValue()!=b.resin_tint.GetValue())
        return false;
    for(size_t i=0;i<a.face_colors.size();++i)
        if(a.face_colors[i].GetValue()!=b.face_colors[i].GetValue())return false;
    return true;
}
void applyConfig(void *data, obs_data_t *values) {
    auto &overlay = *static_cast<Overlay *>(data);
    Settings settings;
    const auto well_style = [](long long value) {
        return (value >= 0 && value <= 8) || (value >= 12 && value <= lastWell) ? int(value) : 0;
    };
    settings.well_style = {
        well_style(obs_data_get_int(values, "left_void")),
        well_style(obs_data_get_int(values, "right_void")),
    };
    settings.studio=readStudio(values);
    std::string config;
    const bool allowStudio=!overlay.previewOnly || overlay.studioPreview;
    if(allowStudio){
        // Well selection and shader edits don't require restarting media or baking the shell.
        // Keep the path in the comparison so a new panorama is always decoded.
        auto *copy=obs_data_create();
        obs_data_apply(copy,values);
        for(auto k:{"studio_mode","studio_profile","studio_sky","studio_environment","left_void","right_void"})obs_data_erase(copy,k);
        for(auto &range:studioRanges)obs_data_erase(copy,range.key);
        if(auto *json=obs_data_get_json(copy))config=json;
        obs_data_release(copy);
        if(!config.empty() && config==overlay.bakedConfig &&
           overlay.settings.playstation==pads110::isPS(values)){
            bool studio=settings.studio.mode && !overlay.settings.floating;
            auto mesh=studio?stockModel(overlay.settings.playstation):nullptr;
            auto sky=studio?studioEnvironment(obs_data_get_string(values,"studio_map"),overlay.studioSky):nullptr;
            std::lock_guard lock(overlay.mutex);
            if(overlay.settings.studio.mode!=settings.studio.mode)overlay.frame_dirty=true;
            overlay.studioModel=std::move(mesh);
            overlay.studioSky=std::move(sky);
            overlay.studioRequested=studio;
            for(int side=0;side<2;side++){
                if(overlay.settings.well_style[side]==settings.well_style[side])continue;
                overlay.scenes[side]={};
                overlay.water[side]={};
                overlay.well_flow[side]={};
                overlay.void_animation[side]={};
                overlay.settings.well_style[side]=settings.well_style[side];
                overlay.frame_dirty=true;
            }
            if(overlay.settings.studio.mode!=settings.studio.mode)overlay.pressSpeed={};
            overlay.settings.studio=settings.studio;
            overlay.forceFrame=overlay.transformDirty=true;
            overlay.nextFrame=0;
            return;
        }
    }
    std::shared_ptr<StudioModel> model;
    std::shared_ptr<StudioSky> environment;
    settings.fade=obs_data_get_bool(values,"auto_fade");
    const auto budget=obs_data_get_int(values,"effect_budget_ms");
    if(budget==4 || budget==8 || budget==12)settings.effectBudgetMs=int(budget);
    const auto fps=obs_data_get_int(values,"animation_fps");
    if(fps==15 || fps==24 || fps==30 || fps==45 || fps==60)settings.animationFps=int(fps);
    settings.press_travel=obs_data_get_bool(values,"press_travel");
    settings.press_depth=std::clamp(int(obs_data_get_int(values,"press_depth")),1,100);
    readTuning(settings,values);
    fxLoad(settings,values);

    settings.press_response=std::clamp(int(obs_data_get_int(values,"press_response")),15,160);
    settings.rebound=float(std::clamp(obs_data_get_int(values,"press_rebound"),0LL,100LL))*.01f;
    settings.stick_tilt=obs_data_get_bool(values,"gyro_tilt");
    settings.tilt_amount=std::clamp(int(obs_data_get_int(values,"tilt_amount")),1,100);
    settings.tilt_smooth=std::clamp(int(obs_data_get_int(values,"tilt_smooth")),10,350);
    settings.well_light=obs_data_get_bool(values,"well_light");
    settings.light_power=std::clamp(int(obs_data_get_int(values,"light_power")),1,100);
    settings.light_width=std::clamp(int(obs_data_get_int(values,"light_width")),1,100);
    settings.light_trail=obs_data_get_bool(values,"light_trail");
    settings.light_tint=color(obs_data_get_int(values,"light_tint"));
    settings.idle_style=int(obs_data_get_int(values,"idle_motion"));
    settings.delay=float(obs_data_get_int(values,"idle_delay"));
    settings.fade_time=std::max(.1f,float(obs_data_get_int(values,"fade_ms"))*.001f);
    settings.floor_alpha=std::clamp(float(obs_data_get_int(values,"idle_alpha"))*.01f,0.f,1.f);
    settings.heatmap=obs_data_get_bool(values,"input_heat");
    settings.sessionHeat=obs_data_get_bool(values,"heat_session");
    settings.decay=std::max(1.f,float(obs_data_get_int(values,"heat_decay")));
    settings.floating=obs_data_get_bool(values,"float_layout");
    settings.living=livingSettings(values);
    static_cast<ComponentLayout&>(settings)=readComponents(values);
    settings.playstation = pads110::isPS(values);
    for (size_t i=0;i<layer_count;++i) {
        const bool on=obs_data_get_bool(values,layer_keys[i]);
        const auto side=obs_data_get_int(values,(std::string(layer_keys[i])+"_side").c_str());
        settings.layers[0][i]=on && side!=2;
        settings.layers[1][i]=on && side!=1;
    }
    settings.ring_radius = std::clamp(float(obs_data_get_int(values, "ring_radius")) * .01f, .01f, .95f);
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
    settings.grips = obs_data_get_bool(values, "xbox_grips");
    settings.grip_color = color(obs_data_get_int(values, "grip_color"));
    settings.lcd_enabled = obs_data_get_bool(values, "lcd_enabled");
    settings.transition=int(std::clamp(obs_data_get_int(values,"lcd_transition"),0LL,4LL));
    settings.transitionSeconds=std::clamp(obs_data_get_int(values,"lcd_transition_ms"),100LL,1500LL)*.001f;
    settings.deep_notch = obs_data_get_int(values, "xbox_notch") == 75;
    const auto lcd_mode = obs_data_get_int(values, "lcd_mode");
    settings.lcd_mode = lcd_mode >= 1 && lcd_mode <= stack_mode ? int(lcd_mode) : 0;
    auto &panel=settings.panel;
    panel=panel_options(values);
    if(settings.lcd_enabled && panel.boot)panel.boot_file=wide_string(obs_data_get_string(values,"boot_file"));
    if(settings.lcd_enabled && (panel.boot||panel.saver) && panel.logo==4)
        panel.logo_file=wide_string(obs_data_get_string(values,"panel_png"));
    settings.gif_brightness=int(std::clamp(obs_data_get_int(values,"gif_brightness"),0LL,100LL));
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
    if (settings.lcd_enabled && panel.uses(settings.lcd_mode,1))
        settings.lcd_path = wide_string(obs_data_get_string(values, "lcd_gif"));
    settings.slot = int(obs_data_get_int(values, "slot"));
    settings.left_radius = float(std::clamp(obs_data_get_int(values, "left"), 30LL, 76LL));
    settings.right_radius = float(std::clamp(obs_data_get_int(values, "right"), 30LL, 90LL));
    settings.trail_seconds = float(std::clamp(obs_data_get_int(values, "trail"), 0LL, 1500LL)) / 1000.f;
    settings.stickLineScale = float(std::clamp(obs_data_get_int(values, "well_line_width"), 25LL, 600LL)) / 100.f;
    constexpr std::array<long long, 7> finishes{0,        0xefefea, 0xefefea, 0x48633d,
                                                0x654a32, 0x3e39ac, 0x906370};
    const auto finish = std::clamp(obs_data_get_int(values, "finish"), 0LL, 6LL);
    settings.shell = color(finish == 0 ? obs_data_get_int(values, "shell") : finishes[finish]);
    settings.accent = color(obs_data_get_int(values, "accent"));
    settings.mapping=readMap(values);
    for(int side=0;side<2;++side){
        settings.customTrail[side]=obs_data_get_bool(values,side?"well_right_custom":"well_left_custom");
        settings.trailTint[side]=color(obs_data_get_int(values,side?"well_right_color":"well_left_color"));
    }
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
    settings.perimeter_mode = int(obs_data_get_int(values,"perimeter_mode"));
    settings.edge_a = color(obs_data_get_int(values,"edge_a"));
    settings.edge_b = color(obs_data_get_int(values,"edge_b"));
    settings.cycles = float(obs_data_get_int(values,"edge_speed")) / 120.f;
    settings.spotify_bars = obs_data_get_bool(values,"spotify_bars");
    settings.mix = int(std::clamp(obs_data_get_int(values,"visual_mix"),0LL,5LL));
    settings.rgb = obs_data_get_bool(values, "rgb_edge");
    settings.reactive = obs_data_get_bool(values, "reactive_shell");
    settings.icons = obs_data_get_bool(values, "use_icons");
    settings.material = int(std::clamp(obs_data_get_int(values, "material"),0LL,11LL));
    auto option=[values](const char *key,int limit){return int(std::clamp<long long>(obs_data_get_int(values,key),0,limit));};
    auto &tw=settings.stream;
    auto flag=[&](const char *key){return obs_data_get_bool(values,key);};
    auto &light=settings.lighting;
    settings.spread=option("well_spread",100)*.01f;
    settings.mixInk=flag("well_mix");
    settings.dyeA=color(obs_data_get_int(values,"well_ink_a"));
    settings.dyeB=color(obs_data_get_int(values,"well_ink_b"));
    light.enabled=flag("music_on");
    light.target=settings.floating?2:option("music_target",2);
    if(settings.floating && !settings.visible[0] && !settings.visible[1])light.enabled=false;
    light.track=option("music_mix",6)-1;
    if(light.track<0)light.track=settings.mix;
    light.band=option("music_band",4);
    light.sensitivity=option("music_sensitivity",200);
    light.release=std::max(40,option("music_release",500));
    light.low=color(obs_data_get_int(values,"music_left"));
    light.high=color(obs_data_get_int(values,"music_right"));
    tw.engrave=flag("tw_engrave");
    tw.enabled=flag("tw_on");tw.alerts=flag("tw_alerts");tw.chat=flag("tw_chat");tw.points=flag("tw_points");
    tw.interval=std::max(3,option("tw_interval",60));tw.duration=std::max(2,option("tw_duration",30));
    tw.cooldown=std::max(1,option("tw_cooldown",300));tw.rewardCooldown=option("tw_reward_wait",300);
    tw.color=color(obs_data_get_int(values,"tw_color"));
    for(int i=0;i<twitch::ReactionCount;++i)tw.reactions[i]=option(reactionKeys[i],i==twitch::Redemption?5:4);
    for(int i=0;i<twitch::ReactionCount;++i)tw.priority[i]=option(priorityKeys[i],2);
    tw.minBits=std::max(1,option("tw_min_bits",1000));tw.minRaid=std::max(1,option("tw_min_raid",500));
    tw.clockStyle=option("tw_clock_style",3);tw.counterSource=option("tw_counter_source",6);
    tw.counterStart=option("tw_counter_start",999);
    tw.counterLabel=wide_string(obs_data_get_string(values,"tw_counter_label"));
    tw.reward=wide_string(obs_data_get_string(values,"tw_reward"));
    tw.title=wide_string(obs_data_get_string(values,"tw_title"));
    tw.caption=wide_string(obs_data_get_string(values,"tw_caption"));
    for(int i=0;i<widgetCount;++i){
        tw.widgets[i]=flag(widgetKeys[i]);
        auto component=[&](const char *suffix,int low,int high){
            auto k=std::string(widgetKeys[i])+suffix;
            return .01f*std::clamp<long long>(obs_data_get_int(values,k.c_str()),low,high);
        };
        auto &p=tw.placement[i];
        p.scale=component("_size",35,175);p.x=component("_x",-50,50);p.y=component("_y",-50,50);
    }
    tw.mode=option("feed_mode",2);tw.font=std::max(9,option("feed_font",22));
    tw.durationChat=std::max(3,option("feed_duration",120));
    tw.idle=std::max(3,option("feed_idle",120));tw.shade=option("feed_shade",100);
    tw.hideCommands=flag("feed_commands");tw.hideBots=flag("feed_bots");
    tw.ignored=wide_string(obs_data_get_string(values,"feed_ignore"));
    settings.padStyle=option("pad_design",4);
    settings.capFinish=option("cap_finish",4);
    settings.lettering=option("letter_style",3);
    settings.relief=option("mold_depth",175);
    settings.angle=option("key_angle",360);
    const float theta=(settings.angle+45)*.01745329252f;
    settings.lx=std::cos(theta)*1.41421356f;
    settings.ly=std::sin(theta)*1.41421356f;
    settings.reflections=obs_data_get_bool(values,"tilt_glint");
    settings.partTint=obs_data_get_bool(values,"part_colors");
    settings.bumper=color(obs_data_get_int(values,"part_bumper"));
    settings.triggerColor=color(obs_data_get_int(values,"part_trigger"));
    settings.direction=color(obs_data_get_int(values,"part_pad"));
    settings.stickTrim=color(obs_data_get_int(values,"part_stick"));
    settings.menu=color(obs_data_get_int(values,"part_menu"));
    settings.clarity=std::clamp(obs_data_get_int(values,"shell_clarity")*.01f,0.f,1.f);
    settings.resin_tint=color(obs_data_get_int(values,"resin_tint"));
    settings.internal_led=resinMaterial(settings.material) && obs_data_get_bool(values,"internal_led");
    settings.led_level=std::clamp(obs_data_get_int(values,"led_level")*.01f,0.f,1.f);
    settings.led_color=color(obs_data_get_int(values,"led_color"));
    std::array<std::unique_ptr<Image>, 4> icons;
    if (settings.icons) {
        for (size_t i = 0; i < icons.size(); ++i) {
            auto file = wide_string(obs_data_get_string(values, icon_keys[i]));
            if (file.empty()) continue;
            auto image = std::make_unique<Image>(file.c_str());
            if (image->GetLastStatus() == Ok && image->GetWidth() && image->GetHeight() &&
                image->GetWidth() <= 4096 && image->GetHeight() <= 4096)
                icons[i] = std::move(image);
        }
    }
    auto engraving=wide_string(obs_data_get_string(values,"studio_engrave")).substr(0,64);
    std::unique_ptr<Bitmap> emblem;
    if(auto file=wide_string(obs_data_get_string(values,"studio_emblem"));!file.empty()){
        Bitmap source(file.c_str());
        if(source.GetLastStatus()==Ok && source.GetWidth() && source.GetHeight() &&
           source.GetWidth()<=4096 && source.GetHeight()<=4096){
            emblem=std::make_unique<Bitmap>(48,48,PixelFormat32bppARGB);
            Graphics canvas(emblem.get());
            canvas.SetInterpolationMode(InterpolationModeHighQualityBicubic);
            float scale=46.f/std::max(source.GetWidth(),source.GetHeight());
            float w=scale*source.GetWidth(),h=scale*source.GetHeight();
            canvas.DrawImage(&source,RectF(24-w/2,24-h/2,w,h));
        }
    }
    ShellFX fx;
    const char *path = (settings.floating || !settings.mapping.opacity || !obs_data_get_bool(values,"skin_enabled")) ? "" : obs_data_get_string(values, "skin");
    // A user-provided skin may have changed on disk since the last Apply.
    const bool reuse=(overlay.previewOnly || !*path) && (settings.floating || overlay.artwork) &&
        (overlay.previewOnly || !settings.studio.mode || overlay.studioModel) &&
        overlay.bakedSkin==path && sameFinish(settings,overlay.settings);
    std::unique_ptr<Bitmap> scaled_artwork;
    if(!reuse){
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
            blog(LOG_WARNING, "[Gamepad Overlay] Could not load the selected shell skin.");
    }
    if (!settings.floating) {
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
                blog(LOG_INFO, "[gamepad-overlay] Loaded %s artwork", settings.playstation ? "PlayStation" : "Xbox");
            bfree(asset);
        }
    }
    if (skin) {
        GUID type{};
        if (skin->GetRawFormat(&type) == Ok && IsEqualGUID(type, ImageFormatGIF)) {
            load_gif(fx.gif, wide_string(path), 0);
            if (fx.gif.frame_ends.size() > 1) skin.reset();
            else fx.gif = {};
        }
    }
    std::unique_ptr<Bitmap> inside;
    if (artwork && resinMaterial(settings.material)) {
        const bool frost=settings.material==6;
        const char *name=settings.playstation ? (frost?"ps-frost.png":"ps-inside.png")
                                              : (frost?"xbox-frost.png":"xbox-inside.png");
        if (char *asset=obs_module_file(name)) {
            inside=std::make_unique<Bitmap>(wide_string(asset).c_str());
            bfree(asset);
            if (inside->GetLastStatus()!=Ok || inside->GetWidth()!=800 || inside->GetHeight()!=512)
                inside.reset();
        }
        if (!inside) {
            blog(LOG_WARNING,"[gamepad-overlay] Missing interior %s, using original finish",name);
            settings.material=0;
            settings.internal_led=false;
        }
    }
    if(artwork && settings.studio.mode && allowStudio){
        model=overlay.studioModel;
        if(!model || model->ps!=settings.playstation)model=stockModel(settings.playstation,artwork.get());
        environment=studioEnvironment(obs_data_get_string(values,"studio_map"),overlay.studioSky);
    }
    const bool audience=overlay.previewOnly || settings.stream.reacts();
    if (artwork && !settings.floating && (settings.living.active() || audience || settings.spread || settings.rgb || settings.panel.albumColors || settings.lighting.perimeter() ||
        settings.reactive || settings.internal_led || settings.reflections || fx.gif.image))
        prepare_shell(fx, *artwork, settings,audience);
    if (artwork)
        artwork = finish_artwork(*artwork, skin.get(), settings.shell,
                                 settings.lcd_enabled && !settings.playstation, &settings, inside.get());
    if (artwork) {
        auto scaled = std::make_unique<Bitmap>(760, 467, PixelFormat32bppPARGB);
        Graphics graphics(scaled.get());
        graphics.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        graphics.SetPixelOffsetMode(PixelOffsetModeHalf);
        ImageAttributes edges;
        edges.SetWrapMode(WrapModeTileFlipXY);
        if (graphics.DrawImage(artwork.get(), Rect(0, 0, 760, 467),0,0,artwork->GetWidth(),artwork->GetHeight(),UnitPixel,&edges) == Ok)
            scaled_artwork = std::move(scaled);
    }
    }
    std::lock_guard lock(overlay.mutex);
    if(reuse && settings.studio.mode && !settings.floating && allowStudio){
        model=overlay.studioModel;
        environment=studioEnvironment(obs_data_get_string(values,"studio_map"),overlay.studioSky);
    }
    if (settings.floating && !overlay.settings.floating) {
        overlay.water={};
        overlay.well_flow={};
    }
    for(int i:fxKeys)if(settings.fx[i].style!=overlay.settings.fx[i].style || settings.slot!=overlay.settings.slot)
        overlay.fxState[i]={};
    if (overlay.settings.slot != settings.slot) {
        overlay.fallbackSlot=-1;overlay.probeDue=0;overlay.activeDevice=0;overlay.lastMotion={};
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
    for(int side=0;side<2;side++){
        if(settings.well_style[side]!=overlay.settings.well_style[side] || settings.slot!=overlay.settings.slot)
            overlay.scenes[side]={};
        overlay.scenes[side].rendered=-1;
    }
    if (settings.layers != overlay.settings.layers)
        overlay.stick_layers = {};
    if (settings.lcd_path != overlay.settings.lcd_path)
        load_gif(overlay.lcd_gif, settings.lcd_path, overlay.time);
    if (settings.logo_path != overlay.settings.logo_path)
        load_gif(overlay.logo_gif, settings.logo_path, overlay.time);
    const auto &old_panel=overlay.settings.panel;
    if(panel.boot_file!=old_panel.boot_file)
        load_gif(overlay.boot_gif,panel.boot_file,overlay.time);
    overlay.boot_gif.scaled_frame.reset();
    if(panel.logo_file!=old_panel.logo_file || panel.logo!=old_panel.logo ||
       settings.playstation!=overlay.settings.playstation || !overlay.panel_mark){
        overlay.panel_mark.reset();
        if(settings.lcd_enabled && (panel.boot || panel.saver)){
            const bool ps=panel.logo==2 || (!panel.logo && settings.playstation);
            std::wstring file=panel.logo_file;
            if(panel.logo!=4){
                file.clear();
                if(char *path=obs_module_file(panel.logo==3?"lcd-obs.png":ps?"lcd-ps.png":"lcd-xbox.png")){
                    file=wide_string(path);
                    bfree(path);
                }
            }
            if(!file.empty()){
                auto mark=std::make_unique<Image>(file.c_str());
                if(mark->GetLastStatus()==Ok && mark->GetWidth() && mark->GetHeight() &&
                   mark->GetWidth()<=4096 && mark->GetHeight()<=4096)overlay.panel_mark=std::move(mark);
            }
        }
    }
    if(!panel.boot||!settings.lcd_enabled)overlay.starting=false;
    if(panel.saver!=old_panel.saver || settings.lcd_enabled!=overlay.settings.lcd_enabled ||
       settings.slot!=overlay.settings.slot){
        overlay.idle_since=overlay.time;
        overlay.sleep_mix=0;
    }
    if(!settings.lcd_enabled || (settings.floating && !settings.visible[8]) ||
       !panel.uses(settings.lcd_mode,history_mode)||settings.slot!=overlay.settings.slot ||
       panel.directions!=overlay.settings.panel.directions){
        overlay.presses.clear();
        overlay.stickDirection[0]=overlay.stickDirection[1]=-1;
    }
    overlay.lcd_gif.scaled_frame.reset();
    overlay.logo_gif.scaled_frame.reset();
    if (settings.lcd_mode != overlay.settings.lcd_mode || settings.lcd_text != overlay.settings.lcd_text ||
        settings.lcd_enabled != overlay.settings.lcd_enabled)
        overlay.lcd_started = overlay.time;
    const int mode = settings.lcd_enabled && (!settings.floating || settings.visible[8]) ? settings.lcd_mode : 0;
    const bool music=panel.uses(mode,3)||panel.uses(mode,album_mode);
    const bool visual=panel.uses(mode,4) || (panel.uses(mode,3) && settings.spotify_bars);
    // Hand a track back to the LCD before attaching its shared listener.
    if(visual && overlay.lightingSpectrum.mix==settings.mix)overlay.lightingSpectrum.listen(-1);
    overlay.spectrum.listen(!overlay.thumbnailOnly && visual ? settings.mix : -1);
    overlay.lightingSpectrum.listen(!overlay.thumbnailOnly && (light.enabled || settings.living.equalizer) && light.track!=overlay.spectrum.mix ? light.track : -1);
    if(!light.enabled || overlay.settings.lighting.track!=light.track || overlay.settings.lighting.band!=light.band)
        overlay.envelope={};
    overlay.spotify.enable(!overlay.thumbnailOnly && music);
    if (!music) {
        overlay.track = {};
        overlay.cover.reset();
        overlay.previousCover.reset();
    }
    overlay.battery_due = 0;
    if (!settings.stick_tilt) overlay.tilt={};
    if (!settings.press_travel) overlay.travel={};
    if(!settings.press_travel || !overlay.settings.press_travel){
        overlay.triggerTravel={};overlay.triggerSpeed={};
    }
    if(!settings.press_travel || settings.studio.mode!=overlay.settings.studio.mode)overlay.pressSpeed={};
    overlay.rest=overlay.drift=0;
    overlay.opacity=1;
    if (!settings.heatmap || settings.sessionHeat!=overlay.settings.sessionHeat || overlay.settings.slot!=settings.slot) overlay.heat.fill(0);
    if(!overlay.previewOnly && overlay.watching!=settings.stream.enabled){
        overlay.watching=settings.stream.enabled;twitch::watch(overlay.watching);
    }
    overlay.stream.next=0;
    if(!overlay.settings.stream.widgets[6] || !tw.widgets[6] ||
       tw.counterSource!=overlay.settings.stream.counterSource){
        overlay.counterAdds=0;overlay.resetCount=false;
    }
    if(!overlay.settings.stream.localCards() && !overlay.settings.stream.enabled)overlay.skipCards=0;
    if(!tw.widgets[6] || tw.counterSource!=overlay.settings.stream.counterSource ||
       settings.slot!=overlay.settings.slot)overlay.stream.presses=0;
    overlay.studioModel=std::move(model);
    overlay.studioSky=std::move(environment);
    overlay.bakedConfig=std::move(config);
    overlay.studioRequested=settings.studio.mode && !settings.floating && allowStudio;
    const auto &old=overlay.settings;
    bool sameGlass=old.lcd_enabled && settings.lcd_enabled && old.playstation==settings.playstation &&
        old.deep_notch==settings.deep_notch && old.floating==settings.floating;
    bool different=old.lcd_mode!=settings.lcd_mode || old.lcd_path!=settings.lcd_path ||
        old.lcd_text!=settings.lcd_text || old.panel.order!=settings.panel.order;
    for(int i=0;i<lcd_count;++i)
        different|=old.panel.layers[i].visible!=settings.panel.layers[i].visible;
    if(old.living.weather!=settings.living.weather || old.living.accumulation!=settings.living.accumulation ||
       old.living.water!=settings.living.water || old.playstation!=settings.playstation ||
       old.living.tint.GetValue()!=settings.living.tint.GetValue() ||
       old.living.links!=settings.living.links || old.living.layer()!=settings.living.layer())
        overlay.living={};
    overlay.living.dirty=true;
    overlay.settings = std::move(settings);
    if(!overlay.settings.lcd_enabled || !overlay.settings.panel.glass)overlay.lensCache={};
    if(!sameGlass || !overlay.settings.transition)overlay.outgoing={};
    else if(different)beginTransition(overlay);
    overlay.engraving=std::move(engraving);
    overlay.emblem=std::move(emblem);
    overlay.icons = std::move(icons);
    if(!reuse){
    overlay.bakedSkin=path;
    fx.gif.started = overlay.time;
    overlay.fx = std::move(fx);
    if (artwork) skin.reset();
    overlay.skin = std::move(skin);
    overlay.artwork = std::move(artwork);
    overlay.scaled_artwork = std::move(scaled_artwork);
    overlay.shell_base.clear();
    }
    // Trigger tint and travel can change independently of the shell material.
    overlay.baseTriggers=overlay.lastTriggers=-1;
    overlay.face_colors_cache.reset();
    overlay.caps={};
    overlay.screen_cache={};

    overlay.forceFrame=overlay.frame_dirty=true;
    overlay.nextFrame=0;
}

void defaults(obs_data_t *);
void update(void *data, obs_data_t *values){
    auto &o=*static_cast<Overlay*>(data);
    std::lock_guard guard(o.configLock);
    o.inputRevision=pads110::revision.load();
    o.inputConfig.reset();
    if(obs_data_get_int(values,"layout")==2){
        o.inputConfig.reset(obs_data_create());
        defaults(o.inputConfig.get());
        obs_data_apply(o.inputConfig.get(),values);
    }
    applyConfig(data,values);
}
// OBS can invoke update on the video thread. Take a snapshot there and let
// the source worker coalesce slider edits and decode assets off that thread.
void queueConfig(void *data,obs_data_t *values){
    auto &o=*static_cast<Overlay*>(data);
    decltype(o.pendingConfig) copy(obs_data_create(),obs_data_release);
    if(!copy)return;
    obs_data_apply(copy.get(),values);
    {
        std::lock_guard guard(o.work_mutex);
        o.pendingConfig.swap(copy);
    }
    o.work_ready.notify_one();
}
void syncLayout(Overlay &o){
    if(o.inputRevision.load()==pads110::revision.load())return;
    std::lock_guard guard(o.configLock);
    o.inputRevision=pads110::revision.load();
    if(!o.inputConfig)return;
    auto d=pads110::resolve(int(obs_data_get_int(o.inputConfig.get(),"slot")));
    if(d.instance && d.ps!=o.settings.playstation)applyConfig(&o,o.inputConfig.get());
}
void run_overlay_worker(Overlay &overlay);

// Keep OBS's default sampling and apply source opacity in the same sprite pass.
gs_effect_t *createFadeEffect(){
    static const char effect[]=R"fx(
uniform float4x4 ViewProj;
uniform texture2d image;
uniform float opacity;
sampler_state linearSampler {
    Filter = Linear;
    AddressU = Clamp;
    AddressV = Clamp;
};
struct Vertex {
    float4 pos : POSITION;
    float2 uv : TEXCOORD0;
};
Vertex VS(Vertex v){
    v.pos = mul(float4(v.pos.xyz,1.0),ViewProj);
    return v;
}
float4 PS(Vertex v) : TARGET {
    float4 rgba = image.Sample(linearSampler,v.uv);
    rgba.a *= opacity;
    return rgba;
}
technique Draw {
    pass {
        vertex_shader = VS(v);
        pixel_shader = PS(v);
    }
}
)fx";
    char *error=nullptr;
    auto *fx=gs_effect_create(effect,"gamepad-fade.effect",&error);
    if(!fx)blog(LOG_WARNING,"[Gamepad Overlay] Using CPU fade: %s",error?error:"shader unavailable");
    bfree(error);
    return fx;
}
// OBS owns the bindings and releases them with the source. No keyboard polling.
void registerOverlayKeys(Overlay &o){
    auto bind=[&](const char *name,const char *label,obs_hotkey_func fn){
        obs_hotkey_register_source(o.source,name,label,fn,&o);
    };
    bind("gamepad.privacy","Gamepad Overlay: Hide / restore entire overlay",[](void *p,auto,auto*,bool down){
        if(down){auto &v=static_cast<Overlay*>(p)->privacy;v=!v.load();}
    });
    bind("gamepad.reactions","Gamepad Overlay: Pause / resume Twitch effects",[](void *p,auto,auto*,bool down){
        if(down){auto &v=static_cast<Overlay*>(p)->muteReactions;v=!v.load();}
    });
    bind("gamepad.next","Gamepad Overlay: Next LCD card",[](void *p,auto,auto*,bool down){
        if(down)++static_cast<Overlay*>(p)->skipCards;
    });
    bind("gamepad.count","Gamepad Overlay: Increment local counter",[](void *p,auto,auto*,bool down){
        if(down)++static_cast<Overlay*>(p)->counterAdds;
    });
    bind("gamepad.reset","Gamepad Overlay: Reset local counter",[](void *p,auto,auto*,bool down){
        if(down){auto &o=*static_cast<Overlay*>(p);o.counterAdds=0;o.resetCount=true;}
    });
}
void *create(obs_data_t *values, obs_source_t *source) {
    auto overlay = std::make_unique<Overlay>();
    overlay->source=source;
    overlay->completed_pixels.resize(overlay->pixels.size());
    overlay->upload_pixels.resize(overlay->pixels.size());
    update(overlay.get(), values);
    obs_enter_graphics();
    overlay->texture = gs_texture_create(width, height, GS_BGRA, 1, nullptr, GS_DYNAMIC);
    if(overlay->texture)overlay->fadeEffect=createFadeEffect();
    obs_leave_graphics();
    if (!overlay->texture)
        return nullptr;
    try {
        overlay->worker = std::thread(run_overlay_worker, std::ref(*overlay));
    } catch (...) {
        obs_enter_graphics();
        overlay->gpu.release();
        if(overlay->fadeEffect)gs_effect_destroy(overlay->fadeEffect);
    gs_texture_destroy(overlay->texture);
        obs_leave_graphics();
        blog(LOG_ERROR, "[Gamepad Overlay] Could not start the drawing thread.");
        return nullptr;
    }
    if(source)registerOverlayKeys(*overlay);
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
    overlay->gpu.release();
    overlay->reflection.release();
    if(overlay->fadeEffect)gs_effect_destroy(overlay->fadeEffect);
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

void collideWithRim(VoidParticle &particle){
    auto &p=particle.position;
    float r2=p.x*p.x+p.y*p.y;
    if(r2<=1)return;
    float inverse=1/std::sqrt(r2);
    p.x*=inverse;p.y*=inverse;
    auto &v=particle.velocity;
    float bounce=1.56f*std::max(0.f,p.x*v.x+p.y*v.y);
    v.x-=bounce*p.x;v.y-=bounce*p.y;
}
void update_void_animation(VoidAnimation &animation, int style, Point input, float seconds,bool mix=false,bool spatial=false) {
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
        update_ink(animation.ink, input, dt,mix);
        return;
    }
    if (style != 6)
        return;
    animation.liveEmbers=false;
    for (auto &particle : animation.particles) {
        if (particle.age >= particle.life)
            continue;
        particle.age += dt;
        if(particle.age>=particle.life)continue;
        animation.liveEmbers=true;
        float dx=particle.position.x-input.x,dy=particle.position.y-input.y;
        const float push=dt*std::max(0.f,1-5*(dx*dx+dy*dy));
        particle.velocity.x+=push*(dx*9-3*dy);
        particle.velocity.y+=push*(dy*9+3*dx);
        const float turn = .18f * dt;
        const Point velocity = particle.velocity;
        const float drag = std::exp(-1.65f * dt);
        particle.velocity.x = (velocity.x - velocity.y * turn) * drag;
        particle.velocity.y = (velocity.y + velocity.x * turn) * drag - .26f * dt;
        particle.position.x += particle.velocity.x * dt;
        particle.position.y += particle.velocity.y * dt;
        if(spatial)collideWithRim(particle);
    }

    const Point delta{input.x - animation.last.x, input.y - animation.last.y};
    const float speed = std::hypot(delta.x, delta.y) / dt;
    if (speed > .16f)
        animation.emission += std::min(speed * 29.f, 100.f) * dt;
    const int emit = int(animation.emission);
    animation.liveEmbers|=emit>0;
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
        if(spatial)collideWithRim(p);
        p.life = .19f + scatter * .59f;
        p.size = .013f + .017f * scatter;
    }
    animation.last = input;
}

bool advance_stick_layers(StickLayers &layer, const std::array<bool,layer_count> &layers, const RimSettings &rim,
                          Point previous, Point input,
                          double now, float seconds) {
    const float travel = std::hypot(input.x, input.y);
    if (layers[radar] && now - layer.last_blip > .13 &&
        travel > .35f && std::hypot(input.x - previous.x, input.y - previous.y) > 4.2f * seconds) {
        layer.blips[layer.next_blip++ % layer.blips.size()] = {input, now};
        layer.last_blip = now;
    }
    bool dirty = layers[radar];
    if (layers[rim_impact]) {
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
    if (layers[afterimage]) {
        if (now - layer.last_ghost >= .04 && (input.x != previous.x || input.y != previous.y)) {
            layer.ghosts[layer.next_ghost++ % layer.ghosts.size()] = {previous, now};
            layer.last_ghost = now;
        }
        // Include one final clean frame when the last ghost expires.
        dirty |= layer.fading;
        layer.fading = now - layer.last_ghost < ghost_lifetime;
        dirty |= layer.fading;
    }
    return dirty;
}

// Exact underdamped spring. Preserve velocity across a mid-stroke reversal.
float buttonSpring(float v,float &speed,float goal,float w,float rebound,float dt){
    const float d=v-goal;
    const float damping=w*(1.f-.56f*rebound);
    const float frequency=std::sqrt(std::max(0.f,w*w-damping*damping));
    const float decay=std::exp(-damping*dt),c=std::cos(frequency*dt);
    const float s=frequency>.001f?std::sin(frequency*dt)/frequency:dt;
    float next=goal+decay*(d*c+(speed+damping*d)*s);
    speed=decay*(speed*c-(damping*speed+w*w*d)*s);
    if(std::abs(next-goal)<.001f && std::abs(speed)<.15f){speed=0;return goal;}
    return std::clamp(next,-.06f*rebound,1.f+.06f*rebound);
}
// Exact critically damped return, independent of the OBS tick rate.
bool studioRock(Point &angle,Point &velocity,const XINPUT_GAMEPAD &before,
                const XINPUT_GAMEPAD &pad,float amount,float dt){
    const auto pressed=pad.wButtons & ~before.wButtons;
    const float left=(pressed & 0x014f ? 1.f:0.f)+std::max(0,int(pad.bLeftTrigger)-before.bLeftTrigger)/255.f;
    const float right=(pressed & 0xf280 ? 1.f:0.f)+std::max(0,int(pad.bRightTrigger)-before.bRightTrigger)/255.f;
    const float decay=std::exp(-22.f*dt);
    auto step=[&](float &x,float &v,float kick){
        const float old=x;
        if(!amount){x=v=0;return old!=0;}
        v=std::clamp(v+amount*kick,-6.f,6.f);
        float c=v+22.f*x;
        x=std::clamp((x+dt*c)*decay,-.12f,.12f);
        v=(v-22.f*dt*c)*decay;
        if(std::abs(x)<.0002f && std::abs(v)<.005f)x=v=0;
        return old!=x;
    };
    bool moved=step(angle.x,velocity.x,(right-left)*4.5f);
    return step(angle.y,velocity.y,(left+right)*2.f) || moved;
}
void behavior(Overlay &o,const XINPUT_GAMEPAD &pad,float dt) {
    fxTick(o,pad,dt);
    const auto &cfg=o.settings;
    if(cfg.studio.rock || o.rock.x || o.rock.y || o.rockSpeed.x || o.rockSpeed.y)
        o.transformDirty|=studioRock(o.rock,o.rockSpeed,o.pad,pad,
            o.useStudio && cfg.studio.mode==2 && o.connected ? cfg.studio.rock:0.f,dt);
    if (cfg.fade || cfg.idle_style) {
        const auto moving=[&](size_t i) {
            const Point p=position(pad,i);
            return p.x*p.x+p.y*p.y>.0225f;
        };
        const bool active=pad.wButtons || pad.bLeftTrigger>30 || pad.bRightTrigger>30 || moving(0) || moving(1);
        o.rest=active ? 0.f : o.rest+dt;
        const float idle=std::max(0.f,o.rest-cfg.delay);
        const float t=std::min(1.f,idle/cfg.fade_time);
        float alpha=cfg.fade ? 1-(1-cfg.floor_alpha)*t*t*(3-2*t) : 1.f;
        const float wave=idle*1.5707963f;
        if (cfg.idle_style==1) alpha*=.84f+.16f*std::cos(wave);
        const float drift=cfg.idle_style==2 ? std::sin(wave)*5*std::min(idle,1.f) : 0;
        bool changed=BYTE(o.opacity*255)!=BYTE(alpha*255) || std::abs(o.drift-drift)>.0001f;
        if(o.fadeEffect)o.presentationDirty|=changed;
        else o.frame_dirty|=changed;
        o.frame_dirty|=(o.opacity==0)!=(alpha==0);
        o.opacity=alpha; o.drift=drift;
    }
    if (cfg.press_travel) {
        for(int i=0;i<2;++i){
            float pressure=(i?pad.bRightTrigger:pad.bLeftTrigger)/255.f;
            auto &v=o.triggerTravel[i];
            float next=buttonSpring(v,o.triggerSpeed[i],pressure,7200.f/cfg.press_response,cfg.rebound*.68f,dt);
            o.frame_dirty|=v!=next;
            v=next;
        }
        for (unsigned i=0;i<16;++i) {
            const bool held=(pad.wButtons & (1u<<i))!=0;
            float &v=o.travel[i];
            float next;
            if(cfg.rebound || (o.useStudio && cfg.studio.mode==2)){
                auto &speed=o.pressSpeed[i];
                float goal=held?1.f:0.f;
                if(goal==v && !speed)continue;
                next=buttonSpring(v,speed,goal,(held?5800.f:4400.f)/cfg.press_response,cfg.rebound,dt);
            }else next=std::clamp(v+dt*(held?1000.f:-720.f)/cfg.press_response,0.f,1.f);
            o.frame_dirty |= next!=v;
            v=next;
        }
    }
    if (cfg.stick_tilt) {
        const auto axis=[](float v) {return std::copysign(std::max(0.f,std::abs(v)-.12f)/.88f,v);};
        const Point a=position(pad,0), b=position(pad,1);
        const float follow=1-std::exp(-1000.f*dt/cfg.tilt_smooth);
        const auto step=[&](float &v,float left,float right) {
            const float goal=(.65f*axis(left)+.35f*axis(right))*cfg.tilt_amount*.01f;
            const float next=std::abs(goal-v)<.001f ? goal : v+(goal-v)*follow;
            if(cfg.reflections && !cfg.floating)o.frame_dirty|=next!=v;
            if(o.source || o.previewOnly)o.transformDirty|=next!=v;
            else o.frame_dirty|=next!=v;
            v=next;
        };
        step(o.tilt.x,a.x,b.x);
        step(o.tilt.y,a.y,b.y);
    }
    if (!cfg.heatmap) return;
    const auto inputs=[](const XINPUT_GAMEPAD &p) {
        return unsigned(p.wButtons) | (unsigned(p.bLeftTrigger>30)<<16) | (unsigned(p.bRightTrigger>30)<<17);
    };
    const unsigned down=inputs(pad), before=inputs(o.pad);
    for (size_t i=0;i<o.heat.size();++i) {
        float &v=o.heat[i];
        const float last=v;
        if(cfg.sessionHeat){
            if((down & ~before) & (1u<<i))v+=.075f*(1.f-v);
        }else if (down & (1u<<i))
            v=std::min(1.f,v+((before & (1u<<i)) ? dt*.35f : .32f));
        else v=std::max(0.f,v-dt/cfg.decay);
        o.frame_dirty |= int(last*150)!=int(v*150);
    }
}

float warmth(const Overlay &o,unsigned mask) {
    if (!o.settings.heatmap || !mask) return 0;
    unsigned i=0;
    while ((mask>>=1)!=0) ++i;
    return o.heat[i];
}
Color heat_color(float value) {
    return Color(BYTE(value*160),255,BYTE(200-160*value),32);
}

unsigned buttonBits(const XINPUT_GAMEPAD &v){
    return unsigned(v.wButtons & 0xf3ff)|(unsigned(v.bLeftTrigger>30)<<16)|(unsigned(v.bRightTrigger>30)<<17);
}
// Use sub-frame edges for history and counters only. The cursor and live
// button artwork always use the most recent state, even after a slow tick.
template<class Visit>
void buttonEdges(const Overlay &o,const XINPUT_GAMEPAD &pad,const pads110::MotionBatch *batch,float dt,Visit visit){
    unsigned previous=buttonBits(o.pad);
    auto emit=[&](const XINPUT_GAMEPAD &state,double when){
        unsigned down=buttonBits(state);
        if(down!=previous)visit(down,down&~previous,when);
        previous=down;
    };
    if(batch && o.connected && batch->count>1){
        auto latest=batch->frames[batch->count-1].stamp;
        for(size_t i=0;i+1<batch->count;++i){
            const auto &sample=batch->frames[i];
            double age=std::chrono::duration<double>(latest-sample.stamp).count();
            if(age>=0 && age<=std::min(.25,std::max(.035,1.5*dt)))
                emit(sample.pad,o.time+std::max(0.,dt-age));
        }
    }
    emit(pad,o.time+dt);
}
void panel_tick(Overlay &o,const XINPUT_GAMEPAD &pad,bool connected,float dt,const pads110::MotionBatch *batch=nullptr){
    const auto &p=o.settings.panel;
    const double now=o.time+dt;
    const bool step=int(now*30)!=int(o.time*30);
    bool dirty=false;
    if(connected!=o.connected){
        o.presses.clear();
        o.idle_since=now;
        o.sleep_mix=0;
        o.starting=p.boot && connected;
        o.boot_at=now;
        o.boot_gif.started=now;
        dirty=true;
    }
    if(o.starting){
        if(now-o.boot_at>=p.duration)o.starting=false;
        else advance_gif(o.boot_gif,now);
        dirty|=step||!o.starting;
        o.idle_since=now;
    }
    if(p.uses(o.settings.lcd_mode,history_mode)){
        auto record=[&](int i,double when){
            if(o.presses.empty() || when-o.last_press>.045 || o.presses.back().end>=0)++o.chord;
            if(o.presses.size()>=10)o.presses.pop_front();
            o.presses.emplace_back(i,when,o.chord);
            o.last_press=when;
            o.forceFrame=true;
            dirty=true;
        };
        if(connected)buttonEdges(o,pad,batch,dt,[&](unsigned down,unsigned pressed,double when){
            for(auto &entry:o.presses)if(entry.end<0 && entry.key<18 && !(down&(1u<<entry.key))){
                entry.end=when;dirty=true;
            }
            if(pressed)o.idle_since=now;
            for(int i=0;i<18;++i)if(pressed&(1u<<i))record(i,when);
        });
        for(int side=0;side<2;++side){
            int &last=o.stickDirection[side];
            if(!connected || !o.connected || !(p.directions&(1<<side)))last=-1;
            if(!(p.directions&(1<<side)))continue;
            auto cursor=position(pad,side);
            float length=std::hypot(cursor.x,cursor.y);
            int next=-1;
            if(length>(last<0?.60f:.42f)){
                float sector=std::atan2(cursor.y,cursor.x)*1.27323954f;
                next=(int(std::round(sector))+8)%8;
                if(last>=0 && std::abs(std::remainder(sector-last,8.f))<.61f)next=last;
            }
            if(last==next)continue;
            if(last>=0)for(auto &entry:o.presses)if(entry.end<0 && entry.key==18+side*8+last)entry.end=now;
            if(next>=0)record(18+side*8+next,now);
            last=next;dirty=true;
        }
        if(p.holds && int(now*10)!=int(o.time*10))
            for(auto &entry:o.presses)dirty|=entry.end<0;
        dirty|=step && o.time-o.last_press<.16;
    }
    if(p.saver){
        const auto moving=[&](int i){auto v=position(pad,i);return std::hypot(v.x,v.y)>.14f;};
        if(pad.wButtons || pad.bLeftTrigger>30 || pad.bRightTrigger>30 || moving(0)||moving(1))o.idle_since=now;
        const float old=o.sleep_mix;
        const bool sleeping=now-o.idle_since>=p.delay;
        const float delta=p.fade>0?dt/p.fade:1.f;
        o.sleep_mix=std::clamp(old+(sleeping?delta:-delta),0.f,1.f);
        dirty|=old!=o.sleep_mix || (o.sleep_mix>0 && (p.saver==3?int(now)!=int(o.time):step));
    }
    if(dirty){o.screen_cache={};o.frame_dirty=true;}
}

#include "lcd-chat.inl"
#include "stream-render.inl"
int backgroundRate(const Overlay &o,int style){
    // Let the pond animate independently of tilt, buttons and cursor motion.
    return o.effectBudget.rate(style==pond && o.useStudio && o.settings.studio.profile==0 ? 15 : 30);
}
int gpuWell(const Overlay &o,size_t i){
    if(!o.useStudio || o.settings.tuning[i][layer_count].custom)return 0;
    int id=o.settings.well_style[i];
    if(id==4 && o.settings.mixInk)return 26;
    return id==1 || id==4 || id==16 || id==17 || id==25 ? id:0;
}
StudioFrame snapshotStudio(const Overlay &o){
    StudioFrame f{};
    if(!o.useStudio)return f;
    auto &cfg=o.settings;
    f.cfg=cfg.studio;
    if(f.cfg.mode==2 && f.cfg.direction>0){
        const auto a=position(o.pad,0),b=position(o.pad,1);
        auto axis=[&](float x){return f.cfg.direction*std::copysign(std::clamp((std::abs(x)-.08f)/.92f,0.f,1.f),x);};
        const float x=axis(a.x+b.x),y=axis(a.y+b.y);
        f.cfg.azimuth+=x*2.05f;
        f.cfg.elevation=std::clamp(f.cfg.elevation-.68f*y,.21f,1.48f);
        f.cfg.rotation+=x*.14f;
    }
    f.cfg.frameLimit=cfg.animationFps;
    f.dyeA=cfg.dyeA;f.dyeB=cfg.dyeB;
    f.model=o.studioModel;
    f.skyMap=o.studioSky;
    f.time=o.time;f.tilt=o.tilt;
    if(cfg.studio.mode==2 && cfg.studio.rock){f.tilt.x+=o.rock.x;f.tilt.y+=o.rock.y;}
    f.light={-cfg.lx*.707107f,-cfg.ly*.707107f};
    f.metal=(cfg.material==2 || cfg.material==8)?.85f:.04f;
    f.accent=cfg.glow.GetA()?cfg.glow:cfg.accent;
    f.edgeA=cfg.edge_a;f.edgeB=cfg.perimeter_mode==1?cfg.edge_a:cfg.edge_b;
    f.rainbow=cfg.rgb && !cfg.perimeter_mode;
    f.phase=cfg.perimeter_mode==1?0.f:float(std::fmod(o.time*cfg.cycles,1.));
    if(albumActive(o)){
        f.rainbow=false;f.edgeA=albumColor(o,0);f.edgeB=albumColor(o,1);f.energy={1,1,1};
    }
    if(cfg.rgb)f.energy={1,1,1};
    if(cfg.lighting.enabled && o.envelope.active()){
        f.rainbow=false;
        if(!albumActive(o)){f.edgeA=cfg.lighting.low;f.edgeB=cfg.lighting.high;}
        f.energy=o.envelope.value;
    }
    f.lcd=cfg.lcd_enabled;f.deep=cfg.deep_notch;f.originalPad=!cfg.padStyle;
    auto depth=[&](int id){
        if(cfg.fx[id].style)return fxDepth(o,id);
        if(!cfg.press_travel)return 0.f;
        float t=id<16?o.travel[id]:o.triggerTravel[id-16];
        return t*cfg.press_depth*.01f;
    };
    f.lt=depth(16);f.rt=depth(17);f.lb=depth(8);f.rb=depth(9);
    f.pressure[0]=o.pad.bLeftTrigger/255.f;f.pressure[1]=o.pad.bRightTrigger/255.f;
    f.stickL=depth(6);f.stickR=depth(7);
    for(int i=0;i<4;i++){
        f.down[i]=(o.pad.wButtons & cap_masks[i])?1.f:0.f;
        f.travel[i]=depth(12+i);f.direction[i]=depth(i);
    }
    for(int i=0;i<2;i++){
        Point p=stick_center(cfg.playstation,i);
        f.wells[i]={{20+p.x*.95f,53+p.y*467/512},position(o.pad,i),stick_radius(cfg,i),gpuWell(o,i),o.scenes[i].focus};
    }
    return f;
}
void advance_overlay(Overlay &overlay, float seconds) {
    const bool active=overlay.studioRequested && overlay.studioReady && overlay.artwork && overlay.studioModel;
    if(overlay.useStudio!=active){
        overlay.useStudio=active;
        overlay.forceFrame=overlay.frame_dirty=true;
    }
    XINPUT_STATE state{};
    int slot=overlay.settings.slot;
    pads110::MotionBatch motion;
    motion.since=overlay.lastMotion;
    auto device=pads110::resolve(slot,&motion);
    bool connected=device.instance!=0;
    // Auto-detection retains SDL's chosen device. Use its exact XInput slot,
    // including when another controller is also connected.
    if(device.key>=0 && device.key<XUSER_MAX_COUNT){
        motion.count=0;
        connected=pads110::native::latest(unsigned(device.key),motion,state);
    }else if(connected)state.Gamepad=device.pad;
    else if(slot==pads110::automatic){
        slot=overlay.fallbackSlot;
        if(slot>=0)connected=pads110::native::latest(unsigned(slot),motion,state);
        if(!connected && overlay.time>=overlay.probeDue){
            overlay.probeDue=overlay.time+.5;
            slot=-1;
            for(int i=0;i<XUSER_MAX_COUNT;++i)if(XInputGetState(DWORD(i),&state)==ERROR_SUCCESS){
                slot=i;connected=true;break;
            }
            overlay.fallbackSlot=slot;
        }
    }
    if(motion.count){
        const auto latest=motion.frames[motion.count-1].stamp;
        // Do not connect an old trail to the new position after a hidden scene.
        if(latest-overlay.lastMotion>std::chrono::milliseconds(250)){
            motion.count=0;
            for(auto &trail:overlay.trails)trail.clear();
            overlay.trail_visible_until={};
            overlay.frame_dirty=true;
        }
        overlay.lastMotion=latest;
    }
    unsigned identity=!connected?0:device.instance?device.instance:0x80000000u+unsigned(slot);
    if(identity!=overlay.activeDevice){
        motion.count=0;
        overlay.lastMotion=connected?pads110::Clock::now():pads110::Clock::time_point{};
        overlay.scenes={};
        overlay.activeDevice=identity;
        overlay.living={};
        overlay.presses.clear();
        overlay.stickDirection[0]=overlay.stickDirection[1]=-1;
        overlay.starting=false;overlay.sleep_mix=0;overlay.idle_since=overlay.time;
        overlay.screen_cache={};overlay.outgoing={};
        for(int i:fxKeys)overlay.fxState[i]={};
        overlay.battery_due=0;
        overlay.pad={};overlay.connected=false;
        overlay.forceFrame=overlay.frame_dirty=true;
        overlay.stick_layers={};overlay.water={};overlay.well_flow={};overlay.void_animation={};
        for(auto &trail:overlay.trails)trail.clear();
        overlay.trail_visible_until={};overlay.travel={};overlay.pressSpeed={};overlay.heat={};overlay.tilt={};
        overlay.triggerTravel={};overlay.triggerSpeed={};
    }
    auto pad = connected ? state.Gamepad : XINPUT_GAMEPAD{};
    if(overlay.demoTime>0){
        const int id=overlay.demoButton;
        if(id==16)pad.bLeftTrigger=255;
        else if(id==17)pad.bRightTrigger=255;
        else if(id>=0 && id<16)pad.wButtons|=WORD(1u<<id);
        overlay.demoTime-=seconds;
    }
    behavior(overlay,pad,seconds);
    const auto previous_pad = overlay.pad;
    overlay.forceFrame |= connected!=overlay.connected || pad.wButtons!=previous_pad.wButtons ||
        (pad.bLeftTrigger>30)!=(previous_pad.bLeftTrigger>30) ||
        (pad.bRightTrigger>30)!=(previous_pad.bRightTrigger>30);
    const WORD newly_pressed = pad.wButtons & ~overlay.pad.wButtons;
    overlay.frame_dirty |= connected != overlay.connected ||
                           std::memcmp(&overlay.pad, &pad, sizeof(pad)) != 0;
    const auto visible=[&](size_t part){ return !overlay.settings.floating || overlay.settings.visible[part]; };
    const auto &light=overlay.settings.lighting;
    const bool sample=int(overlay.time*24)!=int((overlay.time+seconds)*24);
    const bool equalizer=overlay.settings.living.equalizer;
    const bool shared=(light.enabled || equalizer) && overlay.spectrum.mix==light.track;
    if(light.enabled || equalizer){
        if(sample){
            auto &audio=shared?overlay.spectrum:overlay.lightingSpectrum;
            if(audio.step() && (equalizer || (shared && (overlay.sleep_mix<1 || !overlay.stream.feed.empty()))))
                overlay.frame_dirty=true;
            if(light.enabled)overlay.envelope.analyze(audio,light);
        }
        if(light.enabled)overlay.frame_dirty|=overlay.envelope.tick(seconds,light.release);
    }
    if (overlay.settings.lcd_enabled && visible(8)) {
        panel_tick(overlay,pad,connected,seconds,&motion);
        const auto &lcd=overlay.settings.panel;
        const int mode = overlay.settings.lcd_mode;
        if ((overlay.sleep_mix < 1 || !overlay.stream.feed.empty()) && overlay.spectrum.mix >= 0 && sample && !shared)
            overlay.frame_dirty |= overlay.spectrum.step();
        if(lcd.uses(mode,aquarium_id) && sample && overlay.sleep_mix<1){
            overlay.frame_dirty=true;overlay.screen_cache={};
        }
        if (lcd.uses(mode,5) && (overlay.time >= overlay.battery_due || connected != overlay.connected)) {
            XINPUT_BATTERY_INFORMATION info{};
            int state = device.battery;
            if (!device.instance && connected && XInputGetBatteryInformation(DWORD(slot),BATTERY_DEVTYPE_GAMEPAD,&info)==ERROR_SUCCESS) {
                if (info.BatteryType == BATTERY_TYPE_WIRED) state=4;
                else if (info.BatteryType == BATTERY_TYPE_ALKALINE || info.BatteryType == BATTERY_TYPE_NIMH)
                    state=int(info.BatteryLevel);
            }
            overlay.frame_dirty |= state != overlay.battery;
            overlay.battery = state;
            overlay.battery_due = overlay.time+5;
        }
        if (lcd.uses(mode,3)||lcd.uses(mode,album_mode)) {
            Track next;
            if (overlay.spotify.read(next))acceptSong(overlay,std::move(next));
            advanceSong(overlay,seconds);
        }
    }
    if(overlay.settings.stream.widgets[6] && overlay.connected && connected){
        const int source=overlay.settings.stream.counterSource;
        const unsigned mask=source==1?XINPUT_GAMEPAD_A:source==2?0xf000:0;
        if(mask)buttonEdges(overlay,pad,&motion,seconds,[&](unsigned,unsigned pressed,double){
            for(unsigned down=pressed&mask;down;down&=down-1)++overlay.stream.presses;
        });
    }
    overlay.connected = connected;
    overlay.pad = pad;
    const double previous_time = overlay.time;
    overlay.time += seconds;
    advanceTransition(overlay);
    auto &view=overlay.stream;
    const auto &tw=overlay.settings.stream;
    if((overlay.previewOnly && widgetPreviewUntil.load()>GetTickCount64()) || !view.feed.empty() || tw.enabled || tw.localCards() || !view.engraving.empty() || view.effect || !view.value.empty() || (overlay.previewOnly && sampleStream.load())){
        const auto stamp=GetTickCount64();
        if(stamp>=view.next){
            advanceStream(overlay,stamp,tw.enabled?twitch::read():twitch::Snapshot{});
            view.next=stamp+125;
        }
        if(!view.feed.empty() && (tw.mode==2 || (tw.mode==0 && overlay.time-view.chatStart<.27))){
            overlay.screen_cache={};overlay.frame_dirty=true;
        }
        if(view.effect)overlay.frame_dirty=true;
    }
    auto &fx = overlay.fx;
    if (fx.gif.image) {
        const auto before = fx.gif.frame;
        advance_gif(fx.gif, overlay.time);
        fx.refresh |= before != fx.gif.frame;
        overlay.frame_dirty |= fx.refresh;
    }
    if (!overlay.settings.floating && overlay.settings.rgb && !albumActive(overlay) && overlay.settings.perimeter_mode != 1 && overlay.settings.cycles > 0)
        overlay.frame_dirty |= int(previous_time * 30) != int(overlay.time * 30);
    if (!fx.leds.empty()) {
        const float old=fx.pulse;
        const float input=pad.wButtons ? 1.f : std::max(pad.bLeftTrigger,pad.bRightTrigger)/255.f;
        fx.pulse=std::max(input,old-seconds*2.8f);
        overlay.frame_dirty |= old!=fx.pulse;
    }
    if (!overlay.settings.floating && overlay.settings.reactive) {
        for (size_t i = 0; i < fx.energy.size(); ++i) {
            const float old = fx.energy[i];
            fx.energy[i] = (pad.wButtons & cap_masks[i]) ? 1.f : std::max(0.f, old - seconds * 3.5f);
            overlay.frame_dirty |= old != fx.energy[i];
        }
    }
    for (auto *gif : {&overlay.lcd_gif, &overlay.logo_gif}) {
        const auto &cfg=overlay.settings;
        if(gif==&overlay.logo_gif && !cfg.logo_enabled)continue;
        if(gif==&overlay.lcd_gif && (!cfg.lcd_enabled || !cfg.panel.uses(cfg.lcd_mode,1) ||
           (overlay.sleep_mix>=1 && overlay.stream.feed.empty())))continue;
        if (!visible(gif==&overlay.lcd_gif ? 8:9)) continue;
        const UINT previous_frame = gif->frame;
        advance_gif(*gif, overlay.time);
        overlay.frame_dirty |= previous_frame != gif->frame;
    }
    overlay.frame_dirty |= visible(8) && overlay.sleep_mix < 1 && overlay.settings.lcd_enabled && overlay.settings.panel.uses(overlay.settings.lcd_mode,2) &&
                           !overlay.settings.lcd_text.empty();
    for (size_t i = 0; i < overlay.trails.size(); ++i) {
        if (!visible(i)) continue;
        const int style = overlay.settings.well_style[i];
        const Point input = position(overlay.pad, i);
        advanceScene(overlay,i,input,seconds);
        const bool gpu=gpuWell(overlay,i)!=0;
        if(gpu)overlay.transformDirty=true;
        else if(style>=pond){
            const int rate=backgroundRate(overlay,style);
            overlay.frame_dirty |= std::floor(previous_time*rate)!=std::floor(overlay.time*rate);
        }else overlay.frame_dirty |= style!=0 && style!=6;
        auto &tune=overlay.settings.tuning[i][layer_count];
        Point response{std::clamp(input.x*tune.sense,-1.f,1.f),std::clamp(input.y*tune.sense,-1.f,1.f)};
        auto &animation=overlay.void_animation[i];
        const bool hadEmbers=animation.liveEmbers;
        update_void_animation(animation, connected && style<pond && !gpu ? style : 0, response, seconds*tune.rate,overlay.settings.mixInk,overlay.useStudio && overlay.settings.studio.mode==2);
        // Paint once after the final ember expires, then sleep until movement.
        overlay.frame_dirty|=hadEmbers || animation.liveEmbers;
        auto &pulse = overlay.void_animation[i].click_pulse;
        const WORD thumb = i ? XINPUT_GAMEPAD_RIGHT_THUMB : XINPUT_GAMEPAD_LEFT_THUMB;
        pulse = (newly_pressed & thumb) ? 1.f : std::max(0.f, pulse - seconds * 4.f);
        auto &surface = overlay.water[i];
        auto &flow = overlay.well_flow[i];
        if (connected && style == 1 && !gpu)
            update_water(surface, response, seconds*tune.rate);
        else if (surface.initialized)
            surface = {};
        if (connected && ((style>1 && style<pond && style!=6 && !gpu) || overlay.settings.layers[i][fiber]))
            update_well_motion(flow, response, seconds*tune.rate/tune.life);
        else
            flow = {};
        if (connected) {
            overlay.frame_dirty |= advance_stick_layers(overlay.stick_layers[i], overlay.settings.layers[i], overlay.settings.rim[i],
                                                        position(previous_pad, i), input, overlay.time, seconds);
            if(overlay.settings.layers[i][afterimage])
                overlay.frame_dirty |= previous_time-overlay.stick_layers[i].last_ghost<ghost_lifetime*overlay.settings.tuning[i][afterimage].life;
            if (overlay.settings.layers[i][fiber])
                overlay.frame_dirty |= std::hypot(flow.velocity.x, flow.velocity.y) > .01f;
        } else {
            overlay.stick_layers[i] = {};
        }
        auto &trail = overlay.trails[i];
        const float lifetime=overlay.settings.trail_seconds*overlay.settings.tuning[i][trail_layer].life;
        if (!connected || !overlay.settings.layers[i][trail_layer] || overlay.settings.trail_seconds == 0) {
            trail.clear();
            continue;
        }
        while (!trail.empty() &&
               (overlay.time - trail.front().time > lifetime || trail.size()+motion.count >= 512))
            trail.pop_front();
        // Replay only intermediate stick points, never old buttons or cursor positions.
        // Reject samples from before a pause or a different controller.
        if(motion.count>1 && !trail.empty()){
            const float r=overlay.artwork?stick_radius(overlay.settings,i):
                (i?overlay.settings.right_radius:overlay.settings.left_radius);
            const float tolerance=.35f/std::max(1.f,r-5.f);
            for(size_t j=0;j+1<motion.count;j++){
                const auto &sample=motion.frames[j];
                const double age=std::chrono::duration<double>(overlay.lastMotion-sample.stamp).count();
                if(age>std::min({.25,double(lifetime),std::max(.035,double(seconds)*1.5)}))continue;
                const double when=std::max(overlay.time-age,trail.back().time);
                const Point p=position(sample.pad,i),last=trail.back().position;
                if(std::abs(p.x-last.x)+std::abs(p.y-last.y)<tolerance)continue;
                trail.push_back({p,when});
                overlay.trail_visible_until[i]=overlay.time+lifetime;
                overlay.frame_dirty=true;
            }
        }
        if (!trail.empty()) {
            const Point last = trail.back().position;
            const float radius = overlay.artwork ? stick_radius(overlay.settings, i)
                                                 : (i ? overlay.settings.right_radius : overlay.settings.left_radius);
            const float threshold = .2f / (radius - 5.f);
            const float dx = input.x - last.x, dy = input.y - last.y;
            if (dx * dx + dy * dy >= threshold * threshold)
                overlay.trail_visible_until[i] = overlay.time + lifetime;
        }
        overlay.frame_dirty |= previous_time < overlay.trail_visible_until[i];
        // Once the line has faded, keep one anchor for the next movement.
        if (overlay.time >= overlay.trail_visible_until[i] && !trail.empty() &&
            input.x == trail.back().position.x && input.y == trail.back().position.y) {
            if (trail.size() > 1) trail.erase(trail.begin(), trail.end()-1);
            trail.back().time = overlay.time;
        } else {
            trail.push_back({input, overlay.time});
        }
    }
    if(overlay.settings.living.active())advanceLiving(overlay,previous_pad,seconds);
}

void tick(void *data, float seconds) {
    auto &overlay = *static_cast<Overlay *>(data);
    // Keep studio previews active. OBS counts both preview and program as showing.
    if(overlay.source && !obs_source_showing(overlay.source))return;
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

void draw_ink(Graphics &g, const InkFluid &fluid, Point center, float radius,const Settings &cfg) {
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
            pixels[i * 4] = BYTE(11 + 196 * scattering+44*(1-opacity)*fluid.veil[i]);
            pixels[i * 4 + 1] = BYTE(8 + 145 * scattering + 34 * scattering * scattering);
            pixels[i * 4 + 2] = BYTE(7 + 96 * scattering + 57 * scattering * scattering+23*(1-opacity)*fluid.veil[i]);
            if(cfg.mixInk){
                const float total=dye+fluid.veil[i];
                Color dyeColor=blendAlbum(cfg.dyeB,cfg.dyeA,dye/std::max(.00001f,total));
                float amount=(1-std::exp(-total*2.4f))*(.76f+.24f*light);
                pixels[i*4]=BYTE(11+.95f*amount*dyeColor.GetB());
                pixels[i*4+1]=BYTE(8+.95f*amount*dyeColor.GetG());
                pixels[i*4+2]=BYTE(7+.95f*amount*dyeColor.GetR());
            }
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

#include "well-scenes.inl"
#include "well-compose.inl"
#include "stick-accents.inl"
void draw_well_effect(Graphics &g, const Overlay &overlay, size_t index, Point center, float radius) {
    const int style = overlay.settings.well_style[index];
    if (!style)
        return;

    const WellMotion &flow = overlay.well_flow[index];
    const Point delta{flow.velocity.x * .24f, flow.velocity.y * .24f};
    const float energy = std::min(1.f, std::hypot(delta.x, delta.y));
    const float time = float(std::fmod(overlay.scenes[index].clock, 4096.0));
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
        draw_ink(g, overlay.void_animation[index].ink, center, radius,overlay.settings);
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
    if(settings.customTrail[index])return settings.trailTint[index];
    return settings.well_style[index] == 8 ? Color(255, 109, 255, 154) : settings.accent;
}

#include "living-scene.inl"
void draw_stick_layers(Graphics &g, const Overlay &overlay, size_t index, Point center, float radius,
                       const std::array<bool,layer_count> &enabled) {
    const auto &tuning=overlay.settings.tuning[index];
    const auto &layer = overlay.stick_layers[index];
    const Point input = position(overlay.pad, index);
    const float travel = std::min(1.f, std::hypot(input.x, input.y));
    const float angle = std::atan2(input.y, input.x) * 57.2957795f;
    const float rim = radius - 3.f;
    const RectF rim_box(center.x - rim, center.y - rim, 2 * rim, 2 * rim);
    constexpr float radians = .0174532925f;
    const float reach = radius - 5.f;
    const Point head = plot(input, center, reach);
    const auto tint_layer = [c = trail_color(overlay.settings, index)](BYTE alpha) {
        return Color(alpha, c.GetR(), c.GetG(), c.GetB());
    };
    if (enabled[constellation]) {
        // Stable golden-angle distribution, displaced locally by the cursor.
        std::array<Point, 18> stars{};
        SolidBrush star(tint_layer(205));
        Pen link(tint_layer(78), .85f);
        for (size_t i = 0; i < stars.size(); ++i) {
            const float theta = float(i) * 2.399963f + float(index);
            const float d = std::sqrt((float(i) + .5f) / stars.size()) * reach;
            Point p{center.x + d * std::cos(theta), center.y + d * std::sin(theta)};
            const float dx = head.x - p.x, dy = head.y - p.y;
            const float pull = std::max(0.f, 1.f - (dx * dx + dy * dy) / (.55f * reach * reach));
            p.x += dx * pull * .38f;
            p.y += dy * pull * .38f;
            stars[i] = p;
            for (size_t j = 0; j < i; ++j) {
                const float x = p.x - stars[j].x, y = p.y - stars[j].y;
                if (x*x + y*y < .32f * reach * reach)
                    g.DrawLine(&link, p.x, p.y, stars[j].x, stars[j].y);
            }
            const float r = .75f + .65f * pull + (i % 4 == 0 ? .45f : 0.f);
            g.FillEllipse(&star, p.x-r, p.y-r, 2*r, 2*r);
        }
    }
    if (enabled[deadzone_ring]) {
        const float threshold = overlay.settings.ring_radius;
        const float r = reach * threshold;
        const bool active = travel >= threshold;
        Pen boundary(tint_layer(active ? 220 : 85), active ? 1.6f : 1.f);
        g.DrawEllipse(&boundary, center.x-r, center.y-r, 2*r, 2*r);
    }
    if (enabled[tension] && travel > .015f) {
        Pen cord(tint_layer(BYTE(80 + 145 * travel)), (1.6f - .75f * travel) * overlay.settings.stickLineScale);
        const float bend = reach * travel * (1.f - travel) * .55f*tuning[tension].sense;
        for (float side : {-1.f, 1.f}) {
            const float x = -side * input.y / travel * bend;
            const float y = side * input.x / travel * bend;
            g.DrawBezier(&cord, center.x, center.y, center.x+x, center.y+y,
                         head.x+x, head.y+y, head.x, head.y);
        }
    }
    if (enabled[afterimage]) {
        for (const auto &ghost : layer.ghosts) {
            const double age = overlay.time - ghost.time;
            if (ghost.time <= 0 || age >= ghost_lifetime*tuning[afterimage].life)
                continue;
            const float fade = float(1 - age / (ghost_lifetime*tuning[afterimage].life));
            const Point p = plot(ghost.position, center, reach);
            SolidBrush echo(tint_layer(BYTE(175 * fade)));
            const float r = 1.f + fade;
            g.FillEllipse(&echo, p.x-r, p.y-r, 2*r, 2*r);
        }
    }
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
        const float sweep = float(std::fmod(overlay.time * 142.0*tuning[radar].rate, 360.0));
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
        const Color tint = rim.trail_color ? (overlay.settings.customTrail[index]?overlay.settings.trailTint[index]:overlay.settings.accent) : rim.tint;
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

void stick(Graphics &g, Overlay &overlay, size_t index, Point center, float radius) {
    const int style = overlay.settings.well_style[index];
    const Color accent = speedTint(overlay,index,trail_color(overlay.settings, index));
    const bool pressed =
        !overlay.settings.fx[6+index].style && (overlay.pad.wButtons & (index ? XINPUT_GAMEPAD_RIGHT_THUMB : XINPUT_GAMEPAD_LEFT_THUMB)) != 0;
    circle(g, center, radius, Color(255, 0, 0, 0),
           pressed ? Color(255, 236, 240, 249) : Color(255, 48, 49, 53));
    GraphicsPath well;
    well.AddEllipse(center.x - radius, center.y - radius, radius * 2, radius * 2);
    const auto saved = g.Save();
    g.SetClip(&well, CombineModeIntersect);
    if(style && !gpuWell(overlay,index))composeWell(g,overlay,index,layer_count,center,radius,[&](Graphics &out){
        draw_well_effect(out,overlay,index,center,radius);
    });
    if(style && overlay.settings.living.bounce && !gpuWell(overlay,index))
        sampleLivingWell(g,overlay,index,center,radius);
    const auto &cfg=overlay.settings;
    if (cfg.well_light) {
        const Point p=position(overlay.pad,index);
        const float power=std::max(0.f,std::hypot(p.x,p.y)-.08f)*cfg.light_power*.01f;
        if (power>.002f) {
            const Color c=cfg.light_trail ? accent : cfg.light_tint;
            const float angle=std::atan2(p.y,p.x)*57.29578f+180.f;
            const float spread=radius*(.03f+.0017f*cfg.light_width);
            for (int i=0;i<18;++i) {
                const float f=1.f-i*.054f, w=1.f+spread*f, r=radius-1.f-w*.5f;
                const float arc=(25.f+.95f*cfg.light_width)*f;
                Pen glint(Color(BYTE(power*(8+1.9f*i)),c.GetR(),c.GetG(),c.GetB()),w);
                glint.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
                g.DrawArc(&glint,center.x-r,center.y-r,2*r,2*r,angle-arc*.5f,arc);
            }
        }
    }
    auto shared=cfg.layers[index];
    for(int id=0;id<chromatic;id++)if(shared[id] && cfg.tuning[index][id].custom){
        shared[id]=false;
        std::array<bool,layer_count> solo{};solo[id]=true;
        composeWell(g,overlay,index,id,center,radius,[&](Graphics &out){
            draw_stick_layers(out,overlay,index,center,radius,solo);
        });
    }
    if(std::any_of(shared.begin(),shared.begin()+chromatic,[](bool b){return b;}))
        draw_stick_layers(g,overlay,index,center,radius,shared);
    if(shared[chromatic])g.Flush(FlushIntentionSync);
    for(int id=chromatic;id<velocity_color;id++)if(shared[id])
        composeWell(g,overlay,index,id,center,radius,[&](Graphics &out){
            accent7(out,overlay,index,id,center,radius,accent);
        });
    const auto &trailTune=cfg.tuning[index][trail_layer];
    const float lifetime=cfg.trail_seconds*trailTune.life;
    auto drawTrail=[&](Graphics &g){
    const auto &trail = overlay.trails[index];
    // Group adjacent cubic segments by fade level instead of allocating a
    // GDI+ pen and rasterizing a separate stroke for every input sample.
    PointF curves[49];
    int used=0,level=-1;
    auto stroke=[&]{
        if(used<4)return;
        float remaining=(level+.5f)/24.f;
        Pen pen(Color(BYTE(235 * remaining), accent.GetR(), accent.GetG(), accent.GetB()),
                (1.f + 2.2f * remaining)*trailTune.density*cfg.stickLineScale);
        pen.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
        pen.SetLineJoin(LineJoinRound);
        g.DrawBeziers(&pen,curves,used);
        used=0;
    };
    for (size_t i = 1; i < trail.size(); ++i) {
        const double age = overlay.time - trail[i].time;
        if (age >= lifetime)
            continue;
        const auto point = [&](size_t j) { return plot(trail[j].position, center, radius - 5); };
        const Point a = point(i - 1);
        const Point b = point(i);
        const float dx = b.x - a.x, dy = b.y - a.y;
        if (dx * dx + dy * dy < .04f)
            continue;
        const Point previous = point(i > 1 ? i - 2 : i - 1);
        const Point next = point(std::min(i + 1, trail.size() - 1));
        const int bucket=std::clamp(int(24*(1-age/lifetime)),0,23);
        if(bucket!=level || used==49)stroke();
        level=bucket;
        if(!used)curves[used++]=PointF(a.x,a.y);
        curves[used++]=PointF(a.x+(b.x-previous.x)/6,a.y+(b.y-previous.y)/6);
        curves[used++]=PointF(b.x-(next.x-a.x)/6,b.y-(next.y-a.y)/6);
        curves[used++]=PointF(b.x,b.y);
    }
    stroke();
    };
    if(shared[trail_layer] && style!=14 && overlay.trails[index].size()>1 && overlay.time<overlay.trail_visible_until[index])
        composeWell(g,overlay,index,trail_layer,center,radius,drawTrail);
    const auto &scene=overlay.scenes[index];
    if(scene.splashAge<.62f && (style==1 || style==4 || style==pond || style==16 || style==25)){
        float t=scene.splashAge/.62f,power=scene.splashPower*(1-t);
        float angle=std::atan2(scene.impact.y,scene.impact.x);
        auto tint=style==4 && cfg.mixInk?cfg.dyeA:Color(255,195,243,255);
        SolidBrush droplet(Color(BYTE(222*power),tint.GetR(),tint.GetG(),tint.GetB()));
        Pen crest(Color(BYTE(190*power),tint.GetR(),tint.GetG(),tint.GetB()),1.6f);
        float rim=radius*(.98f-.39f*t);
        g.DrawArc(&crest,center.x-rim,center.y-rim,2*rim,2*rim,angle*57.29578f-13-32*t,26+64*t);
        for(int j=0;j<14;++j){
            float a=angle+(speck(1261*j+5)-.5f)*(.35f+1.45f*t);
            float r=radius*(.97f-2.9f*t*(1-t)*speck(371*j+9));
            float d=(.75f+speck(103*j+2)*1.7f)*(1-t);
            g.FillEllipse(&droplet,center.x+r*std::cos(a)-d,center.y+r*std::sin(a)-d,2*d,2*d);
        }
    }
    const Point cursor = plot(position(overlay.pad, index), center, radius - 5);
    if(shared[velocity_color]){
        auto &t=cfg.tuning[index][velocity_color];
        if(t.power>0)for(int j=0;j<4;j++){
            float d=4+j*2.f;
            SolidBrush bloom(mix7(t.halo,t.halo,0,(51-10*j)*t.power*t.alpha));
            g.FillEllipse(&bloom,cursor.x-d,cursor.y-d,2*d,2*d);
        }
    }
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
    const int sw=int(std::ceil(screen.GetRight()))-left,sh=int(std::ceil(screen.GetBottom()))-top;
    const bool resize=!playback.scaled_frame || playback.scaled_frame->GetWidth()!=sw || playback.scaled_frame->GetHeight()!=sh;
    if (resize || playback.scaled_index != playback.frame) {
        if(resize)playback.scaled_frame=std::make_unique<Bitmap>(sw,sh,PixelFormat32bppPARGB);
        Graphics painter(playback.scaled_frame.get());
        painter.Clear(Color(0,0,0,0));
        painter.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        if (painter.DrawImage(&gif, RectF(x - left, y - top, w, h), 0, 0, iw, ih, UnitPixel) != Ok) {
            g.DrawImage(&gif, RectF(x, y, w, h), 0, 0, iw, ih, UnitPixel);
            return;
        }

        playback.scaled_index = playback.frame;
    }
    g.DrawImage(playback.scaled_frame.get(), left, top,
                int(playback.scaled_frame->GetWidth()), int(playback.scaled_frame->GetHeight()));
}

void draw_logo_lcd(Graphics &g, Overlay &overlay) {
    const auto &settings = overlay.settings;
    const float x = 400.f, y = settings.playstation ? 296.f : (settings.floating ? 118.f : 125.f);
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

#include "lcd-render.inl"
#include "lcd-scenes.inl"
void draw_panel_content(Graphics &g,Overlay &overlay,RectF screen,bool notched,int mode){
    const auto &settings=overlay.settings;
    const bool sharing=!overlay.stream.feed.empty() &&
        ((settings.panel.uses(settings.lcd_mode,3) && !overlay.track.title.empty()) ||
         (settings.panel.uses(settings.lcd_mode,album_mode) && overlay.cover));
    const auto safe=readable_panel(screen,notched);
    const float musicHeight=std::min(safe.Height*.61f,safe.Height-21.f);
    if(mode==aquarium_id){aquariumPanel(g,overlay,screen);return;}
    if(mode==chat_mode){
        auto area=safe;
        if(sharing){area.Y+=musicHeight;area.Height-=musicHeight;}
        chatPanel(g,overlay,area);return;
    }
    const bool backdrop=mode==6 && overlay.lcd_gif.image;
    if (backdrop) {
        draw_gif(g,overlay.lcd_gif,screen,settings.lcd_fill,settings.lcd_pan_x,settings.lcd_pan_y);
        if (!overlay.track.title.empty()) {
            SolidBrush shade(Color(BYTE((100-settings.gif_brightness)*255/100),6,8,11));
            g.FillRectangle(&shade,screen);
        }
    }
    const RectF full_glass = screen;
    // Keep readable content below the notch. Filled GIFs extend into both wings.
    if (notched && (mode != 1 || !settings.lcd_fill)) {
        screen.Height = screen.GetBottom() - 163.f;
        screen.Y = 163.f;
    }
    if(sharing && mode==album_mode)screen.Height=musicHeight;
    if(sharing && (mode==3 || mode==6)){
        const auto &song=overlay.track;
        const float factor=std::min(1.45f,musicHeight/35.f);
        const float side=28*factor,top=safe.Y+(musicHeight-30*factor)*.5f;
        float left=safe.X+6;
        if(overlay.cover){
            paintCover(g,overlay,RectF(left,top,side,side));
            left+=side+4;
        }
        const float w=safe.GetRight()-6-left;
        auto saved=g.Save();
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        auto caption=[&](const wchar_t *text,float y,float size,Color color){
            Font measure(L"Segoe UI",size*factor,FontStyleBold,UnitPixel);
            RectF bounds;g.MeasureString(text,-1,&measure,PointF(0,0),&bounds);
            const float fit=std::clamp((w-2)/std::max(bounds.Width,1.f),.76f,1.f);
            Font font(L"Segoe UI",size*factor*fit,FontStyleBold,UnitPixel);
            StringFormat fmt;fmt.SetAlignment(StringAlignmentCenter);fmt.SetLineAlignment(StringAlignmentCenter);
            fmt.SetFormatFlags(StringFormatFlagsNoWrap);fmt.SetTrimming(StringTrimmingEllipsisCharacter);
            SolidBrush ink(color);
            g.DrawString(text,-1,&font,RectF(left,top+y*factor,w,(size+4)*factor),&fmt,&ink);
        };
        caption(song.title.c_str(),0,12,settings.lcd_color);
        caption(song.playing?song.artist.c_str():L"Paused",14,10,Color(255,226,229,235));
        if(song.duration>0){
            SolidBrush rail(Color(180,83,89,96)),fill(settings.lcd_color);
            if(settings.spotify_bars && song.playing && musicHeight>57){
                const float spacing=w/overlay.spectrum.bars.size();
                SolidBrush bars(Color(215,245,248,255));
                for(size_t i=0;i<overlay.spectrum.bars.size();++i){
                    float h=1+7*overlay.spectrum.bars[i];
                    g.FillRectangle(&bars,left+(i+.2f)*spacing,top+30*factor+9-h,spacing*.6f,h);
                }
            }
            g.FillRectangle(&rail,left,top+28*factor,w,2.f);
            g.FillRectangle(&fill,left,top+28*factor,w*std::clamp(float(song.progress),0.f,1.f),2.f);
        }
        g.Restore(saved);return;
    }
    if(mode==history_mode){draw_inputs(g,overlay,screen);return;}
    if(mode==album_mode){album_panel(g,overlay,full_glass,screen);return;}
    if (mode >= 3) {
        const float x=screen.X+8, w=screen.Width-16, cy=screen.Y+screen.Height*.5f;
        SolidBrush ink(settings.lcd_color), white(Color(255,239,243,249)), dim(Color(255,52,59,68));
        const auto label = [&](const wchar_t *text, float left, float mid, float size, Brush *brush, bool center) {
            FontFamily family(L"Segoe UI");
            Font font(&family,size,FontStyleBold,UnitPixel);
            StringFormat fmt;
            fmt.SetFormatFlags(StringFormatFlagsNoWrap);
            fmt.SetTrimming(StringTrimmingEllipsisCharacter);
            fmt.SetAlignment(center ? StringAlignmentCenter : StringAlignmentNear);
            fmt.SetLineAlignment(StringAlignmentCenter);
            g.DrawString(text,-1,&font,RectF(left,mid-size,x+w-left,2*size),&fmt,brush);
        };
        if (mode == 4) {
            const float step=w/overlay.spectrum.bars.size();
            for (size_t i=0;i<overlay.spectrum.bars.size();++i) {
                const float h=2+(screen.Height-16)*overlay.spectrum.bars[i];
                g.FillRectangle(&ink,x+i*step,screen.GetBottom()-7-h,step-2,h);
            }
        } else if (mode == 5) {
            if (overlay.battery<0 || overlay.battery>3) {
                label(!overlay.connected ? L"Disconnected" : overlay.battery==4 ? L"Wired" : L"Battery N/A",x,cy,17,&ink,true);
            } else {
                const float left=x+(w-70)/2;
                Pen outline(settings.lcd_color,2.f);
                g.DrawRectangle(&outline,left,cy-19,66.f,18.f);
                g.FillRectangle(&ink,left+67,cy-14,4.f,8.f);
                for (int i=0;i<3;++i)
                    g.FillRectangle(i<overlay.battery ? &ink : &dim,left+3+i*21,cy-16,18.f,12.f);
                const wchar_t *levels[]={L"Empty",L"Low",L"Medium",L"Full"};
                label(levels[overlay.battery],x,cy+12,15,&white,true);
            }
        } else if (overlay.track.title.empty()) {
            if (!backdrop) label(overlay.thumbnailOnly?L"Spotify preview":overlay.track.status.c_str(),x,cy,15,&ink,true);
        } else {
            const auto &song=overlay.track;
            const bool large=settings.playstation, timed=song.duration>0;
            const float scale=large ? 1.28f : 1.f;
            const float mid=cy-(timed ? 2.f : 0.f);
            const float side=large ? 72.f : 42.f;
            float left=x;
            if (overlay.cover) {
                const RectF art(x,mid-side/2,side,side);
                GraphicsPath corners;
                lcd_outline(corners,art,4.f);
                const auto clip=g.Save();
                g.SetClip(&corners,CombineModeIntersect);
                paintCover(g,overlay,art);
                g.Restore(clip);
                left+=side+5;
            }
            const float span=x+w-left;
            const float axis=cy+(large ? 23.f : 12.f);
            const float textMid=cy-(large ? 13.f : 9.f);
            SolidBrush phosphor(Color(228,231,239,242)), secondary(Color(192,198,213,219));
            const auto textState=g.Save();
            g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
            label(song.title.c_str(),left,textMid-(large ? 11.f : 6.f),large ? 20.f : 14.f,&ink,true);
            label(song.playing ? song.artist.c_str() : L"Paused",left,textMid+(large ? 10.f : 7.f),
                  large ? 15.f : 11.f,&secondary,true);
            const float pad=timed ? (song.duration>=600 ? 35.f : 29.f)*scale : span*.13f;
            if (timed) {
                const auto stamp=[&](int secs, float origin, bool remaining) {
                    wchar_t buf[20];
                    swprintf_s(buf,remaining ? L"-%d:%02d" : L"%d:%02d",secs/60,secs%60);
                    FontFamily family(L"Consolas");
                    Font font(&family,10.f*scale,FontStyleBold,UnitPixel);
                    StringFormat fmt(StringFormat::GenericTypographic());
                    fmt.SetFormatFlags(StringFormatFlagsNoWrap);
                    fmt.SetAlignment(StringAlignmentCenter);
                    fmt.SetLineAlignment(StringAlignmentCenter);
                    g.DrawString(buf,-1,&font,RectF(origin,axis-7*scale,pad,14*scale),&fmt,&phosphor);
                };
                const int duration=int(std::min(359999.,song.duration));
                const int elapsed=int(duration*song.progress);
                stamp(elapsed,left,false);
                stamp(duration-elapsed,left+span-pad,true);
            }
            g.Restore(textState);
            if (settings.spotify_bars && song.playing) {
                const float step=(span-2*pad)/overlay.spectrum.bars.size();
                for (size_t k=0;k<overlay.spectrum.bars.size();++k) {
                    const float h=(1.3f+10*overlay.spectrum.bars[k])*scale;
                    g.FillRectangle(&phosphor,left+pad+(k+.22f)*step,axis-h/2,step*.56f,h);
                }
            }
            const float railY=cy+(large ? 43.f : 22.f);
            const float railX=x+3, railWidth=w-6;
            Pen rail(Color(132,119,136,145),2.3f*scale);
            rail.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
            g.DrawLine(&rail,railX,railY,railX+railWidth,railY);
            if (timed) {
                const float head=railX+railWidth*float(song.progress);
                Pen fill(settings.lcd_color,2.3f*scale);
                fill.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
                g.DrawLine(&fill,railX,railY,head,railY);
                g.FillEllipse(&phosphor,head-2*scale,railY-2*scale,4*scale,4*scale);
            }
        }
    } else if (mode == 1 && overlay.lcd_gif.image) {
        draw_gif(g, overlay.lcd_gif, screen, settings.lcd_fill, settings.lcd_pan_x,
                 settings.lcd_pan_y);
    } else if (mode == 2 && !settings.lcd_text.empty()) {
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
}

void draw_lcd(Graphics &g, Overlay &overlay) {
    const auto &settings = overlay.settings;
    const bool notched = !settings.playstation && !settings.floating;
    const float top = notched ? (settings.deep_notch ? 110.f : 125.f) : 158.f;
    const RectF bezel_box =
        settings.playstation ? RectF(280, 86, 240, 135) : RectF((width - 174.f) / 2.f, top, 174, 224.f - top);
    // Concentric lips leave a narrow strip of shell around the 30px guide button.
    const auto outline = [&](GraphicsPath &path, RectF box, float radius) {
        if (!notched) {
            lcd_outline(path, box, radius);
            return;
        }
        const float d = 2.f * radius, r = 35.f + box.X - bezel_box.X;
        const float cx = 400.f, cy = 125.f;
        path.AddArc(box.X, box.Y, d, d, 180, 90);
        path.AddArc(cx-r-4.f, box.Y, 4.f, 4.f, 270, 90);
        const float start = std::max(cy, box.Y+2.f);
        path.AddArc(cx-r, start-(cy+r-start), 2*r, 2*(cy+r-start), 180, -180);
        path.AddArc(cx+r, box.Y, 4.f, 4.f, 180, 90);
        path.AddArc(box.GetRight()-d, box.Y, d, d, 270, 90);
        path.AddArc(box.GetRight()-d, box.GetBottom()-d, d, d, 0, 90);
        path.AddArc(box.X, box.GetBottom()-d, d, d, 90, 90);
        path.CloseFigure();
    };

    GraphicsPath bezel;
    outline(bezel, bezel_box, settings.playstation ? 12.f : 16.f);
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
        outline(contact_edge, contact, (settings.playstation ? 12.f : 16.f) + i);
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
    outline(glass, screen, settings.playstation ? 8.f : 12.f);
    const auto saved = g.Save();
    g.SetClip(&glass, CombineModeIntersect);
    const auto drawContent=[&](Graphics &g){
    LinearGradientBrush black(PointF(screen.X, screen.Y), PointF(screen.X, screen.GetBottom()),
                              Color(255, 16, 18, 22), Color(255, 7, 8, 11));
    g.FillRectangle(&black, screen);
    const auto &p=settings.panel;
    const RectF safe=readable_panel(screen,notched);
    const auto content=[&](Graphics &out,int id){draw_panel_content(out,overlay,screen,notched,id);};
    float blend=overlay.sleep_mix;
    if(overlay.starting){
        const float left=p.duration-float(overlay.time-overlay.boot_at);
        blend=std::clamp(left/std::min(.32f,p.duration*.25f),0.f,1.f);
    }
    if(!overlay.stream.value.empty())streamCard(g,overlay.stream,safe,settings.stream);
    else if(blend<1 || !overlay.stream.feed.empty()){
        if(settings.lcd_mode==stack_mode){
            for(int i:p.order)if(p.layers[i].visible && (i!=chat_layer || !overlay.stream.feed.empty()))
                composite_panel(g,overlay,screen,p.layers[i],[&](Graphics &out){content(out,lcd_ids[i]);});
        }else{
            content(g,settings.lcd_mode);
            if(!overlay.stream.feed.empty())composite_panel(g,overlay,screen,p.layers[chat_layer],[&](Graphics &out){content(out,chat_mode);});
        }
    }
    if(blend>0 && overlay.stream.value.empty() && overlay.stream.feed.empty()){
        LcdLayer transition;
        transition.alpha=blend;
        composite_panel(g,overlay,screen,transition,[&](Graphics &out){panel_animation(out,overlay,screen,safe);});
    }

    };
    if(settings.panel.glass)curvedGlass(g,screen,settings.panel,overlay.lensCache,drawContent);
    else drawContent(g);
    Pen scanline(Color(spotify_mode(settings.lcd_mode) ? 28 : 9, 0, 0, 0), 1.f);
    for (float y = screen.Y + 1; y < screen.GetBottom(); y += 3)
        g.DrawLine(&scanline, screen.X, y, screen.GetRight(), y);
    // A broad, soft studio reflection stays fixed while the display content moves.
    const Color reflection[] = {Color(21, 228, 235, 247), Color(17, 225, 232, 243), Color(3, 211, 222, 240),
                                Color(0, 211, 222, 240)};
    const REAL stops[] = {0.f, .24f, .60f, 1.f};
    LinearGradientBrush shine(PointF(screen.X - 1, screen.Y - 1),
                              PointF(screen.GetRight(), screen.GetBottom()), reflection[0], reflection[3]);
    shine.SetInterpolationColors(reflection, stops, 4);
    g.FillRectangle(&shine, screen);
    LinearGradientBrush upper(PointF(screen.X, screen.Y), PointF(screen.X, screen.Y + 10),
                              Color(24, 243, 245, 252), Color(0, 238, 246, 255));
    g.FillRectangle(&upper, RectF(screen.X, screen.Y, screen.Width, 10));
    Pen insetShade(Color(44,3,6,13),5.f);
    g.DrawPath(&insetShade,&glass);
    LinearGradientBrush bevel(PointF(screen.X,screen.Y-1),PointF(screen.X,screen.GetBottom()+1),
                               Color(86,3,6,10),Color(68,222,237,255));
    Pen glassLip(&bevel,2.f);
    g.DrawPath(&glassLip,&glass);
    revealPanel(g,overlay,screen);
    g.Restore(saved);
    Pen inner(Color(52, 91, 99, 112), 1.f);
    g.DrawPath(&inner, &glass);
}

// Floating parts have their own molded edge instead of inheriting shell pixels.
void floating_cap(Graphics &g, GraphicsPath &shape, Color base=Color(255,34,35,40)) {
    RectF box;
    shape.GetBounds(&box);
    const auto state=g.Save();
    g.TranslateTransform(0,2);
    SolidBrush shadow(Color(230,6,7,10));
    g.FillPath(&shadow,&shape);
    g.Restore(state);
    const auto shade=[&](float f,int add) {
        const auto c=[&](int n){ return BYTE(std::min(255,int(n*f)+add)); };
        return Color(255,c(base.GetR()),c(base.GetG()),c(base.GetB()));
    };
    LinearGradientBrush finish(PointF(box.X,box.Y-1),PointF(box.X,box.GetBottom()+1),
                               shade(1,12),shade(.70f,0));
    g.FillPath(&finish,&shape);
    Pen border(Color(255,10,11,15),2.f);
    border.SetLineJoin(LineJoinRound);
    g.DrawPath(&border,&shape);
    LinearGradientBrush edge(PointF(box.X,box.Y-1),PointF(box.X,box.GetBottom()+1),
                             Color(110,228,232,246),Color(12,164,170,193));
    Pen lip(&edge,1.35f);
    lip.SetAlignment(PenAlignmentInset);
    lip.SetLineJoin(LineJoinRound);
    g.DrawPath(&lip,&shape);
}

#include "molded-controls.inl"
void floating_symbol(Graphics &g,const Overlay &o,GraphicsPath &shape,WORD mask,Color tint) {
    const auto &cfg=o.settings;
    const auto body=cfg.full_face_color ? tint : Color(255,34,35,40);
    RectF box;
    shape.GetBounds(&box);
    const float x=box.X+box.Width/2,y=box.Y+box.Height/2;
    const float r=std::min(box.Width,box.Height)*.246f;
    molded::cap(g,box,cfg,body);
    size_t i=0;
    while (i<4 && cap_masks[i]!=mask) ++i;
    if (i==4) return;
    if (cfg.icons && o.icons[i]) {
        auto *icon=o.icons[i].get();
        const float scale=2.55f*r/std::max(icon->GetWidth(),icon->GetHeight());
        const float w=icon->GetWidth()*scale,h=icon->GetHeight()*scale;
        g.DrawImage(icon,RectF(x-w/2,y-h/2,w,h));
        return;
    }
    auto pigment=[](BYTE c){return BYTE(9+c*.89f);};
    const Color color=cfg.full_face_color ? Color(255,24,25,30) : Color(255,pigment(tint.GetR()),pigment(tint.GetG()),pigment(tint.GetB()));
    if (!cfg.playstation) {
        const wchar_t *letters[]={L"A",L"B",L"X",L"Y"};
        const wchar_t *fonts[]={L"Segoe UI",L"Arial Narrow",L"Consolas",L"Georgia"};
        FontFamily chosen(fonts[cfg.lettering]),fallback(L"Segoe UI");
        auto &family=chosen.IsStyleAvailable(FontStyleBold)?chosen:fallback;
        GraphicsPath glyph;
        glyph.AddString(letters[i],1,&family,FontStyleBold,r*2.91f,PointF(0,0),nullptr);
        RectF bounds;
        glyph.GetBounds(&bounds);
        Matrix move;
        const float scale=cfg.lettering==1?.82f:1.f;
        move.Translate(x-scale*(bounds.X+bounds.Width/2),y-bounds.Y-bounds.Height/2);
        move.Scale(scale,1);
        glyph.Transform(&move);
        Pen recess(Color(132,4,4,6),1.5f);
        recess.SetLineJoin(LineJoinRound);
        g.DrawPath(&recess,&glyph);
        SolidBrush ink(color);
        g.FillPath(&ink,&glyph);
        return;
    }
    Pen pen(color,3.7f);
    pen.SetLineJoin(LineJoinRound);
    const float d=r*.89f;
    if (i==0) {
        g.DrawLine(&pen,x-d,y-d,x+d,y+d);
        g.DrawLine(&pen,x-d,y+d,x+d,y-d);
    } else if (i==1) g.DrawEllipse(&pen,x-r,y-r,r*2,r*2);
    else if (i==2) g.DrawRectangle(&pen,x-d,y-d,2*d,2*d);
    else {
        PointF corners[]={{x,y-r},{x-r,y+d},{x+r,y+d}};
        g.DrawPolygon(&pen,corners,3);
    }
}

void paint_display(Graphics &g,Overlay &o) {
    // Show the previous frame unmodified until the first tick. Reblending
    // through the curved glass mask twice would brighten its edge pixels.
    if(o.outgoing.bitmap && o.outgoing.box.Width>1 && o.time<=o.transitionAt){
        g.DrawImage(o.outgoing.bitmap.get(),o.outgoing.box);
        return;
    }
    const int mode=o.settings.lcd_mode;
    const auto &p=o.settings.panel;
    if (p.uses(mode,2) && !o.settings.lcd_text.empty() && o.sleep_mix<1) {
        if(!o.settings.transition){draw_lcd(g,o);return;}
        o.screen_cache={};
    }
    const bool audio=p.uses(mode,4) || (p.uses(mode,3) && o.settings.spotify_bars);
    const auto &song=o.track;
    if (o.screen_mode!=mode || (p.uses(mode,1) && o.screen_frame!=o.lcd_gif.frame) ||
        (audio && o.screen_bars!=o.spectrum.bars) ||
        (p.uses(mode,5) && (o.screen_battery!=o.battery || o.screen_connected!=o.connected)) ||
        ((p.uses(mode,3)||p.uses(mode,8)) && (o.screen_title!=song.title || o.screen_artist!=song.artist ||
                     o.screen_status!=song.status || o.screen_progress!=song.progress ||
                     o.screen_duration!=song.duration || o.screen_playing!=song.playing))) {
        o.screen_mode=mode;
        o.screen_frame=o.lcd_gif.frame;
        o.screen_bars=o.spectrum.bars;
        o.screen_battery=o.battery;
        o.screen_connected=o.connected;
        o.screen_title=song.title;
        o.screen_artist=song.artist;
        o.screen_status=song.status;
        o.screen_progress=song.progress;
        o.screen_duration=song.duration;
        o.screen_playing=song.playing;
        o.screen_cache={};
    }
    const Rect area=o.settings.playstation ? Rect(272,78,256,151) : Rect(305,102,190,130);
    o.screen_cache.paint(g,area,[&](Graphics &out){draw_lcd(out,o);});
}

#include "engraving.inl"
void render_artwork(Graphics &g, Overlay &overlay) {
    const auto &cfg=overlay.settings;
    const bool floating=cfg.floating;
    const auto place=[&](size_t i,Point origin) {
        if (!floating) return;
        cfg.place(g,int(i),origin);
    };
    const Color custom = overlay.settings.glow;
    const auto glow_color = [custom](Color standard) { return custom.GetA() ? custom : standard; };
    const bool ps = overlay.settings.playstation;

    auto at = [ps](float x, float y) {
        return Point{20.f + (x - 368.f) * .95f, 53.f + (y - (ps ? 0.f : 512.f)) * (467.f / 512.f)};
    };
    const auto depth=[&](unsigned mask) {
        if (!cfg.press_travel || !mask) return 0.f;
        unsigned i=0;
        while (mask>>=1) ++i;
        const float v=std::clamp(overlay.travel[i],0.f,1.f);
        return v*v*(3-2*v)*cfg.press_depth*.01f;
    };
    auto depress=[&](GraphicsPath &shape,float amount){shadeCap(g,shape,amount);};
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
    // The 3D hinge moves the cap and its shader draws the pressure light.
    // Keep the sampled artwork at rest so a second, white 2D highlight
    // cannot peek out along the top of a partially depressed trigger.
    const bool hinged=!floating && overlay.useStudio && cfg.studio.mode==2;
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
        const bool rightSide=edge[0].x>400;
        const unsigned shoulderKey=rightSide ? XINPUT_GAMEPAD_RIGHT_SHOULDER : XINPUT_GAMEPAD_LEFT_SHOULDER;
        const int fxId=(behind?16:8)+int(rightSide);
        const bool styled=cfg.fx[fxId].style!=0;
        const float hot=warmth(overlay,behind ? (1u<<(rightSide ? 17:16)) : shoulderKey);
        if (floating) {
            const size_t part=(behind ? 4 : 6)+int(rightSide);
            if (!cfg.visible[part]) return;
            const Point center=cfg.centers[part];
            place(part,center);
            GraphicsPath key;
            const float travel=styled ? fxDepth(overlay,fxId) : behind ? (cfg.press_travel ? overlay.triggerTravel[rightSide]*cfg.press_depth*.01f : 0.f) : depth(shoulderKey);
            const float y=center.y+travel*3;
            const float w=behind ? 92.f:122.f;
            lcd_outline(key,RectF(center.x-w/2,y-15,w,30.f),10.f);

            const float amount=behind ? value/255.f : (bumper_pressed ? 1.f:0.f);
            const Color c=glow_color(Color(235,243,255));
            SolidBrush light(amount>0 ? Color(BYTE(218*amount),c.GetR(),c.GetG(),c.GetB()) : heat_color(hot));

            const wchar_t *text=behind ? (ps ? (rightSide?L"R2":L"L2"):(rightSide?L"RT":L"LT"))
                                       : (ps ? (rightSide?L"R1":L"L1"):(rightSide?L"RB":L"LB"));
            auto draw=[&](Graphics &out) {
                floating_cap(out,key,cfg.partTint?(behind?cfg.triggerColor:cfg.bumper):Color(255,34,35,40));
                if (!styled && (amount>0 || hot>0)) out.FillPath(&light,&key);
                label(out,text,{center.x,y},15,!styled && amount>.65f ? Color(255,19,21,26):Color(255,227,231,239));
            };
            if (amount>0 || hot>0 || travel!=0) draw(g);
            else overlay.caps[part-4].paint(g,Rect(int(center.x)-65,int(y)-18,130,38),draw);
            fxPaint(g,overlay,fxId,key);
            return;
        }
        const auto level = [value,styled](int rest, int pressed) {
            return BYTE(rest + (pressed - rest) * (styled?0:value) / 255);
        };
        const Color active = glow_color(Color(231, 242, 255));
        SolidBrush trigger_fill(
            Color(255, level(cfg.partTint?cfg.triggerColor.GetR():19, active.GetR()), level(cfg.partTint?cfg.triggerColor.GetG():19, active.GetG()), level(cfg.partTint?cfg.triggerColor.GetB():21, active.GetB())));
        if (behind && (styled || (!hinged && cfg.press_travel)))
            for (auto &p:trigger_outline) p.Y+=4.f*(styled?fxDepth(overlay,fxId):overlay.triggerTravel[rightSide]*cfg.press_depth*.01f);
        if (behind){
            g.FillPolygon(&trigger_fill, trigger_outline, int(count * 2));
            if(cfg.partTint && !value){
                LinearGradientBrush roll(trigger_outline[0],trigger_outline[count-1],
                    Color(112,3,4,7),Color(60,5,6,8));
                Color tones[]={Color(104,5,5,7),Color(25,245,246,255),Color(88,4,5,8)};
                REAL stops[]={0,.48f,1};roll.SetInterpolationColors(tones,stops,3);
                g.FillPolygon(&roll,trigger_outline,int(count*2));
            }
        }
        if (behind && hot>0 && value<31) {
            SolidBrush glow(heat_color(hot));
            g.FillPolygon(&glow,trigger_outline,int(count*2));
        }
        if(!behind && fxActive(overlay,fxId+8)){
            for(auto &p:trigger_outline)p.Y+=4.f*fxDepth(overlay,fxId+8);
            GraphicsPath triggerPath;
            triggerPath.AddPolygon(trigger_outline,int(count*2));fxPaint(g,overlay,fxId+8,triggerPath);
        }
        if (!behind && (cfg.partTint || bumper_pressed || hot>0 || depth(shoulderKey)>0 || fxActive(overlay,fxId))) {
            const Point tip = at((edge[0].x < 400 ? 126.f : 670.f) + 368, 512.f + 75.f);
            if (!ps && edge[0].x < 400) {
                std::move_backward(bumper_outline, bumper_outline + count, bumper_outline + count + 1);
                bumper_outline[0] = PointF(tip.x, tip.y);
            } else if (!ps) {
                bumper_outline[count] = PointF(tip.x, tip.y);
            }
            if(cfg.partTint){
                // Extend the dye into the trigger seam to avoid a white hairline.
                GraphicsPath shellPart;
                shellPart.AddPolygon(bumper_outline,int(count*2+(ps?0:1)));
                RectF b;shellPart.GetBounds(&b);
                auto tone=[&](float k,int bias){
                    auto c=[&](int v){return BYTE(std::min(255,int(v*k)+bias));};
                    return Color(249,c(cfg.bumper.GetR()),c(cfg.bumper.GetG()),c(cfg.bumper.GetB()));
                };
                Color stops[]={tone(.74f,2),tone(1,16),tone(.82f,5),tone(.52f,1)};
                REAL t[]={0,.19f,.56f,1};
                LinearGradientBrush coat(PointF(b.X,b.Y-2),PointF(b.X,b.GetBottom()+1),stops[0],stops[3]);
                coat.SetInterpolationColors(stops,t,4);
                g.FillPath(&coat,&shellPart);
                Pen seamInk(tone(.52f,2),2.6f);
                g.DrawLines(&seamInk,bumper_outline+(!ps && !rightSide?1:0),int(count));
            }
            if(styled){
                GraphicsPath cap;cap.AddPolygon(bumper_outline,int(count*2+(ps?0:1)));
                fxPaint(g,overlay,fxId,cap);return;
            }
            const Color lit_color = glow_color(Color(239, 246, 255));
            SolidBrush bumper_fill(bumper_pressed ? Color(214,lit_color.GetR(),lit_color.GetG(),lit_color.GetB()) :
                                   heat_color(hot));
            if (const float travel=depth(shoulderKey); travel>0) {
                SolidBrush seat(Color(BYTE(140*travel),5,5,8));
                g.FillPolygon(&seat,bumper_outline,int(count*2+(ps?0:1)));
                for(size_t j=0;j<count;++j) bumper_outline[j].Y+=3*travel;
            }
            g.FillPolygon(&bumper_fill, bumper_outline, int(count * 2 + (ps ? 0 : 1)));
        }
    };

    auto drawShoulder=[&](int id){
        const bool rightSide=id==5 || id==7,behind=id<6;
        const BYTE amount=behind && (!hinged || cfg.fx[16+int(rightSide)].style)
            ?(rightSide?overlay.pad.bRightTrigger:overlay.pad.bLeftTrigger):0;
        const bool down=!behind && (overlay.pad.wButtons & (rightSide?XINPUT_GAMEPAD_RIGHT_SHOULDER:XINPUT_GAMEPAD_LEFT_SHOULDER));
        if(ps){
            if(rightSide)shoulder(ps_right,ps_right_seam,amount,down,behind);
            else shoulder(ps_left,ps_left_seam,amount,down,behind);
        }else{
            if(rightSide)shoulder(right,right_seam,amount,down,behind);
            else shoulder(left,left_seam,amount,down,behind);
        }
    };
    // Preserve the last stable pair of trigger pressures. Only the top strip
    // changes during travel, and a sustained pull costs the same as rest.
    if(!floating){
        const bool fixedArt=hinged && !cfg.fx[16].style && !cfg.fx[17].style;
        const int pair=fixedArt?0:(overlay.pad.bLeftTrigger | (int(overlay.pad.bRightTrigger)<<8));
        const bool settled=fixedArt || !cfg.press_travel || (overlay.triggerTravel[0]==overlay.pad.bLeftTrigger/255.f &&
            overlay.triggerTravel[1]==overlay.pad.bRightTrigger/255.f);
        const bool stable=settled && !overlay.heat[16] && !overlay.heat[17] && !fxActive(overlay,16) && !fxActive(overlay,17);
        const bool cold=overlay.shell_base.empty();
        if(!cold && stable && pair==overlay.baseTriggers){
            g.Flush(FlushIntentionSync);
            std::memcpy(overlay.pixels.data(),overlay.shell_base.data(),overlay.pixels.size());
        }else{
            constexpr int split=140;
            constexpr size_t bytes=split*width*4;
            if(!cold)std::memset(overlay.pixels.data(),0,bytes);
            drawShoulder(4);drawShoulder(5);
            Image *shell=overlay.scaled_artwork ? overlay.scaled_artwork.get() : overlay.artwork.get();
            const auto save=g.Save();
            if(!cold)g.SetClip(Rect(0,0,width,split),CombineModeIntersect);
            g.DrawImage(shell,Rect(20,53,760,467));
            g.Restore(save);
            g.Flush(FlushIntentionSync);
            if(cold){
                overlay.shell_base=overlay.pixels;
                overlay.baseTriggers=stable?pair:-1;
            }else{
                std::memcpy(overlay.pixels.data()+bytes,overlay.shell_base.data()+bytes,overlay.pixels.size()-bytes);
                if(stable && (!pair || pair==overlay.lastTriggers)){
                    std::memcpy(overlay.shell_base.data(),overlay.pixels.data(),bytes);
                    overlay.baseTriggers=pair;
                }
            }
        }
        overlay.lastTriggers=pair;
        apply_shell(g,overlay);
        engraveGrip(g,overlay);
        drawShoulder(6);drawShoulder(7);
    }
    auto lit = [&](float x, float y, WORD mask, float rx, float ry, int direction = -1) {
        const bool down=overlay.pad.wButtons & mask;
        const float hot=warmth(overlay,mask);
        if (floating && !cfg.visible[mask==XINPUT_GAMEPAD_BACK ? 10:11]) return;
        if (!cfg.partTint && !floating && !down && !hot && !depth(mask)) return;
        const Point p = at(x, y);
        place(mask==XINPUT_GAMEPAD_BACK ? 10:11,p);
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
        if (floating) {
            const bool back=mask==XINPUT_GAMEPAD_BACK;
            overlay.caps[back?4:5].paint(g,Rect(int(p.x)-23,int(p.y)-23,46,49),[&](Graphics &out){
                floating_cap(out,shape,cfg.partTint?cfg.menu:Color(255,34,35,40));
                label(out,back ? L"-" : L"+",p,12,Color(255,230,230,230));
            });
        }
        if(cfg.partTint && !floating && !ps){
            SolidBrush coat(Color(155,cfg.menu.GetR(),cfg.menu.GetG(),cfg.menu.GetB()));
            g.FillPath(&coat,&shape);
        }
        depress(shape,depth(mask));
        if (!down) {
            SolidBrush residual(heat_color(hot));
            g.FillPath(&residual,&shape);
            return;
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
        const float hot=warmth(overlay,mask);
        if (floating && !cfg.visible[mask>=XINPUT_GAMEPAD_A ? 2:3]) return;
        if (!paint_colors && !pressed && !hot && !depth(mask) && !fxActive(overlay,bitIndex(mask)) && (!floating || mask>=XINPUT_GAMEPAD_A))
            return;
        std::array<PointF, 16> points;
        for (size_t i = 0; i < points.size(); ++i) {
            const Point p = at(outline[i].x + 368, outline[i].y + (ps ? 0 : 512));
            points[i] = PointF(p.x, p.y);
        }
        GraphicsPath shape;
        shape.AddClosedCurve(points.data(), int(points.size()), .2f);
        if ((floating || cfg.capFinish || cfg.full_face_color || (!ps && cfg.lettering)) && mask>=XINPUT_GAMEPAD_A) {
            RectF bounds;
            shape.GetBounds(&bounds);
            const float radius=floating?(ps ? 25.5f:23.f):26.4f;
            shape.Reset();
            const float ry=floating?radius:25.1f;
            shape.AddEllipse(bounds.X+bounds.Width/2-radius,bounds.Y+bounds.Height/2-ry,2*radius,2*ry);
            if (paint_colors) {
                floating_symbol(*paint_colors,overlay,shape,mask,tint);
                return;
            }
        } else if (floating) {
            const int slot=mask==1 ? 6 : mask==2 ? 7 : mask==4 ? 8 : 9;
            RectF b;
            shape.GetBounds(&b);
            overlay.caps[slot].paint(g,Rect(int(b.X)-4,int(b.Y)-4,int(b.Width)+10,int(b.Height)+12),
                                     [&](Graphics &out){floating_cap(out,shape);});
        }
        if(cfg.partTint && floating && mask<=8){
            SolidBrush dye(Color(185,cfg.direction.GetR(),cfg.direction.GetG(),cfg.direction.GetB()));
            g.FillPath(&dye,&shape);
        }
        if(!paint_colors && cfg.fx[bitIndex(mask)].style){
            fxPaint(g,overlay,bitIndex(mask),shape);return;
        }
        if (!paint_colors) depress(shape,depth(mask));
        if (!paint_colors && !pressed && hot>0) {
            SolidBrush residual(heat_color(hot));
            g.FillPath(&residual,&shape);
        }
        if (paint_colors && overlay.settings.icons) {
            for (size_t i = 0; i < overlay.icons.size(); ++i) {
                auto *icon = overlay.icons[i].get();
                if (!icon || mask != cap_masks[i]) continue;
                SolidBrush cap(overlay.settings.full_face_color ? tint : Color(255, 30, 29, 31));
                paint_colors->FillPath(&cap, &shape);
                RectF box;
                shape.GetBounds(&box);
                const float scale = .66f * std::min(box.Width / icon->GetWidth(), box.Height / icon->GetHeight());
                const float w = icon->GetWidth() * scale, h = icon->GetHeight() * scale;
                paint_colors->DrawImage(icon, RectF(box.X+(box.Width-w)/2, box.Y+(box.Height-h)/2, w, h));
                return;
            }
        }
        if (paint_colors && !ps) return;
        if (paint_colors && tint.GetA()) {
            const float r = tint.GetR() / 255.f;
            const float green = tint.GetG() / 255.f;
            const float b = tint.GetB() / 255.f;
            // Select the bright painted glyph and preserve the dark cap underneath.

            ColorMatrix symbol = {{
                {0, 0, 0, .21f * 5.f, 0},
                {0, 0, 0, .72f * 5.f, 0},
                {0, 0, 0, .07f * 5.f, 0},
                {0, 0, 0, 0, 0},
                {r, green, b, -1.1f, 1},
            }};
            ImageAttributes tinted;
            tinted.SetColorMatrix(&symbol);
            const GraphicsState saved = paint_colors->Save();
            paint_colors->SetClip(&shape, CombineModeIntersect);
            {
                // Keep specular highlights outside the printed symbol mask.
                RectF glyph;
                shape.GetBounds(&glyph);
                glyph.Inflate(-4.f,-4.f);
                GraphicsPath inset;
                inset.AddEllipse(glyph);
                paint_colors->SetClip(&inset,CombineModeIntersect);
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
    const auto &face_outlines = ps ? ps_buttons : xbox_buttons;
    auto drawFaces=[&]{
    const WORD face_inputs[] = {XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y};
    place(2,ps ? at(1003,154) : at(967,669));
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
        constexpr int padding = 9;
        const int x = int(std::floor(left)) - padding, y = int(std::floor(top)) - padding;
        const Rect bounds(x, y, int(std::ceil(right)) - x + padding, int(std::ceil(bottom)) - y + padding);
        auto cache = std::make_unique<Bitmap>(bounds.Width, bounds.Height, PixelFormat32bppPARGB);
        if (cache->GetLastStatus() == Ok) {
            // Rasterize the vector legends at 3x once, then retain a native-size sprite.
            const bool detail=floating || cfg.capFinish || cfg.full_face_color || (!ps && cfg.lettering);
            std::unique_ptr<Bitmap> hi;
            if(detail)hi=std::make_unique<Bitmap>(bounds.Width*3,bounds.Height*3,PixelFormat32bppPARGB);
            if(hi && hi->GetLastStatus()!=Ok)hi.reset();
            {
            Graphics painter(hi?hi.get():cache.get());
            if(hi)painter.ScaleTransform(3,3);
            painter.Clear(Color(0, 0, 0, 0));
            painter.SetSmoothingMode(g.GetSmoothingMode());
            painter.SetInterpolationMode(g.GetInterpolationMode());
            painter.TranslateTransform(float(-x), float(-y));
            for (size_t i = 0; i < std::size(face_inputs); ++i)
                highlight(face_outlines[i], face_inputs[i], overlay.settings.face_colors[i], &painter);
            }
            if(hi){
                Graphics resolve(cache.get());
                resolve.SetPixelOffsetMode(PixelOffsetModeHalf);
                resolve.SetInterpolationMode(InterpolationModeHighQualityBicubic);
                resolve.DrawImage(hi.get(),Rect(0,0,bounds.Width,bounds.Height));
            }
            overlay.face_colors_bounds = bounds;
            overlay.face_colors_cache = std::move(cache);
        } else {
            for (size_t i = 0; i < std::size(face_inputs); ++i)
                highlight(face_outlines[i], face_inputs[i], overlay.settings.face_colors[i], &g);
        }
    }
    if (overlay.face_colors_cache && (!floating || cfg.visible[2]))
        g.DrawImage(overlay.face_colors_cache.get(), overlay.face_colors_bounds);
    for (size_t i = 0; i < std::size(face_inputs); ++i)
        highlight(face_outlines[i], face_inputs[i], overlay.settings.face_colors[i]);
    };
    auto drawPad=[&]{
    const Point dish=ps ? at(535,156) : at(667,792);
    place(3,dish);
    if(cfg.padStyle && (!floating || cfg.visible[3])){
        const auto style=cfg.padStyle;
        const Color base=cfg.partTint?cfg.direction:Color(255,53,54,60);
        const WORD masks[]={XINPUT_GAMEPAD_DPAD_UP,XINPUT_GAMEPAD_DPAD_RIGHT,
                            XINPUT_GAMEPAD_DPAD_DOWN,XINPUT_GAMEPAD_DPAD_LEFT};
        // Both the cached finish and the live press use the same rotated paths.
        auto segment=[&](GraphicsPath &path,int i){
            if(style>=3)path.AddPie(-60.5f,-60.5f,121.f,121.f,225.f,90.f);
            else {
                path.AddArc(-19.f,-59.f,10.f,10.f,180.f,90.f);
                path.AddArc(9.f,-59.f,10.f,10.f,270.f,90.f);
                if(style==2){
                    path.AddLine(19.f,-54.f,19.f,-26.f);
                    path.AddLine(19.f,-26.f,0.f,-7.f);
                    path.AddLine(0.f,-7.f,-19.f,-26.f);
                }else path.AddLine(19.f,-19.f,-19.f,-19.f);
                path.CloseFigure();
            }
            Matrix m;m.Translate(dish.x,dish.y);m.Rotate(i*90.f);path.Transform(&m);
        };
        overlay.caps[10].paint(g,Rect(int(dish.x)-72,int(dish.y)-72,144,144),[&](Graphics &out){
            molded::dish(out,dish,cfg,base);
        });
        for(int i=0;i<4;i++){
            const WORD mask=masks[i];const int id=bitIndex(mask);
            const float hot=warmth(overlay,mask);
            if(!(overlay.pad.wButtons&mask) && !hot && !depth(mask) && !fxActive(overlay,id))continue;
            GraphicsPath face;segment(face,i);
            if(cfg.fx[id].style){fxPaint(g,overlay,id,face);continue;}
            depress(face,depth(mask));
            const auto c=glow_color(Color(239,246,255));
            SolidBrush light(overlay.pad.wButtons&mask?Color(210,c.GetR(),c.GetG(),c.GetB()):heat_color(hot));
            g.FillPath(&light,&face);
        }
    } else if(!cfg.padStyle){
    if (floating && cfg.visible[3] && !ps) {
        GraphicsPath cut;
        cut.AddEllipse(dish.x-62,dish.y-60,124.f,120.f);
        overlay.caps[10].paint(g,Rect(int(dish.x)-68,int(dish.y)-68,136,136),[&](Graphics &out){
        floating_cap(out,cut,Color(255,24,25,29));
        GraphicsPath cross;
        const PointF profile[]={{-19,-55},{19,-55},{19,-19},{56,-19},{56,19},{19,19},
                                {19,55},{-19,55},{-19,19},{-56,19},{-56,-19},{-19,-19}};
        cross.AddPolygon(profile,12);
        Matrix move;
        move.Translate(dish.x,dish.y);
        cross.Transform(&move);
        floating_cap(out,cross,Color(255,46,47,52));
        });
    }
    if(cfg.partTint && !ps && floating && cfg.visible[3]){
        SolidBrush dye(Color(164,cfg.direction.GetR(),cfg.direction.GetG(),cfg.direction.GetB()));
        g.FillEllipse(&dye,dish.x-61,dish.y-59,122.f,118.f);
    }
    // Trace the four directional faces of the Xbox dish in artwork coordinates.
    const auto xbox_direction = [&](WORD mask, int turns) {
        const bool down=overlay.pad.wButtons & mask;
        const float hot=warmth(overlay,mask);
        if ((floating && !cfg.visible[3]) || (!down && !hot && !depth(mask) && !fxActive(overlay,bitIndex(mask)))) return;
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
        if(cfg.fx[bitIndex(mask)].style){
            GraphicsPath surface;surface.AddPolygon(outline,int(std::size(outline)));
            fxPaint(g,overlay,bitIndex(mask),surface);return;
        }
        if (depth(mask)>0) {
            GraphicsPath surface;
            surface.AddPolygon(outline,int(std::size(outline)));
            depress(surface,depth(mask));
            surface.GetPathPoints(outline,int(std::size(outline)));
        }
        const Color lit_color = glow_color(Color(239, 246, 255));
        if (!down) {
            SolidBrush residual(heat_color(hot));
            g.FillPolygon(&residual,outline,int(std::size(outline)));
            return;
        }
        SolidBrush fill(Color(175, lit_color.GetR(), lit_color.GetG(), lit_color.GetB()));
        Pen rim(Color(222, 250, 252, 255), 1.4f);
        g.FillPolygon(&fill, outline, static_cast<INT>(std::size(outline)));
        g.DrawPolygon(&rim, outline, static_cast<INT>(std::size(outline)));
    };
    if (ps) {
        const auto &directions=sonyPadContours;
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
        }
    };
    auto drawStick=[&](size_t i){
        const Point c=floating ? cfg.centers[i] : i==0 ? (ps ? at(641,269):at(570,670)) :
                                                        (ps ? at(894,269):at(872,788));
        place(i,c);
        const float r=stick_radius(cfg,i);
        stick(g,overlay,i,c,r);
        if(cfg.partTint){
            auto channel=[](BYTE v){return BYTE(10+v*.94f);};
            const Color trim=cfg.stickTrim;
            LinearGradientBrush roll(PointF(c.x-r*cfg.lx*.72f,c.y-r*cfg.ly*.72f),
                PointF(c.x+r*cfg.lx*.72f,c.y+r*cfg.ly*.72f),
                Color(245,channel(trim.GetR()),channel(trim.GetG()),channel(trim.GetB())),
                Color(240,trim.GetR()/2,trim.GetG()/2,trim.GetB()/2));
            Pen rim(&roll,2.2f);
            g.DrawEllipse(&rim,c.x-r+1.3f,c.y-r+1.3f,2*r-2.6f,2*r-2.6f);
        }
        if(albumActive(overlay) || (cfg.lighting.wells() && overlay.envelope.active())){
            const float x=i?.85f:.15f;
            const float power=std::max(albumActive(overlay)?.56f:0.f,cfg.lighting.wells()?overlay.envelope.power(x):0.f);
            Color tint=albumActive(overlay)?albumColor(overlay,int(i)):MusicEnvelope::tint(cfg.lighting,float(i));
            for(float thickness:{14.f,8.f,3.f}){
                BYTE alpha=BYTE(power*(thickness==3?255:thickness==8?80:36));
                Pen halo(Color(alpha,tint.GetR(),tint.GetG(),tint.GetB()),thickness);
                g.DrawEllipse(&halo,c.x-r,c.y-r,2*r,2*r);
            }
        }
        if(fxActive(overlay,int(6+i)) || depth(1u<<(6+i))){
            GraphicsPath well;well.AddEllipse(c.x-r,c.y-r,2*r,2*r);
            if(cfg.fx[6+i].style)fxPaint(g,overlay,int(6+i),well);
            else shadeCap(g,well,depth(1u<<(6+i)));
        }
        const float hot=warmth(overlay,i ? XINPUT_GAMEPAD_RIGHT_THUMB:XINPUT_GAMEPAD_LEFT_THUMB);
        if (hot>0) {
            Pen rim(heat_color(hot),3.f);
            g.DrawEllipse(&rim,c.x-r,c.y-r,2*r,2*r);
        }
    };
    for(int id:floating?cfg.order:stockOrder){
        if(floating && !cfg.visible[id])continue;
        switch(id){
        case 0:case 1:drawStick(id);break;
        case 2:drawFaces();break;
        case 3:drawPad();break;
        case 4:case 5:case 6:case 7:if(floating)drawShoulder(id);break;
        case 8:
            if(cfg.lcd_enabled){place(8,{400.f,ps?153.5f:191.f});paint_display(g,overlay);}
            break;
        case 9:
            if(cfg.logo_enabled){place(9,{400.f,ps?296.f:118.f});draw_logo_lcd(g,overlay);}
            break;
        case 10:case 11:
            if(floating || ps || !cfg.lcd_enabled){
                const bool back=id==10;
                lit(ps?(back?616:920):(back?715:824),ps?78:662,back?XINPUT_GAMEPAD_BACK:XINPUT_GAMEPAD_START,
                    ps?12.f:17.f,ps?19.f:16.f);
            }
            break;
        }
    }
    if(floating)g.ResetTransform();
    else if(cfg.lcd_enabled && aquariumCrossing(overlay)){
        auto state=g.Save();
        // The LCD portion is drawn in stack order, beneath any foreground layers.
        g.ExcludeClip(ps?RectF(280,86,240,135):RectF(313,cfg.deep_notch?110.f:125.f,174,cfg.deep_notch?114.f:99.f));
        migratingKoi(g,overlay);
        g.Restore(state);
    }
}
void paint_frame(Overlay &overlay) {
    Bitmap bitmap(width, height, width * 4, PixelFormat32bppARGB, overlay.pixels.data());
    Graphics g(&bitmap);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    if(overlay.shell_base.empty() || overlay.settings.floating || !overlay.artwork)
        g.Clear(Color(0, 0, 0, 0));
    if (overlay.artwork || overlay.settings.floating) {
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

// Sample input every visible OBS tick. Only throttle the expensive image composition.
bool frameDue(Overlay &o){
    if(!o.frame_dirty && !o.transformDirty && !o.presentationDirty)return false;
    // Profiles change effect cost. Only the user's explicit limit caps input.
    const int fps=o.settings.animationFps;
    if(fps && !o.forceFrame && o.time+.00001<o.nextFrame)return false;
    if(fps && o.time+.00001>=o.nextFrame){
        const double period=1./fps;
        o.nextFrame=(o.nextFrame<=0 || o.time-o.nextFrame>=period?o.time:o.nextFrame)+period;
    }
    o.forceFrame=false;
    return true;
}
void run_overlay_worker(Overlay &overlay) {
    // Only this source's CPU compositor yields to normal-priority work.
    SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
    try {
        for (;;) {
            float elapsed;
            decltype(overlay.pendingConfig) changes(nullptr,obs_data_release);
            {
                std::unique_lock lock(overlay.work_mutex);
                overlay.work_ready.wait(lock, [&] { return overlay.stopping || overlay.pendingConfig || overlay.pending_seconds > 0; });
                if (overlay.stopping)
                    return;
                changes=std::move(overlay.pendingConfig);
                elapsed = std::exchange(overlay.pending_seconds, 0.f);
            }
            if(changes){
                defaults(changes.get());
                update(&overlay,changes.get());
                std::lock_guard guard(overlay.work_mutex);
                if(overlay.stopping)return;
                elapsed+=std::exchange(overlay.pending_seconds,0.f);
            }
            if(elapsed<=0)continue;
            syncLayout(overlay);
            std::lock_guard lock(overlay.mutex);
            auto &budget=overlay.effectBudget;
            budget.configure(overlay.settings.effectBudgetMs);
            using Clock=std::chrono::steady_clock;
            const auto start=budget.limit ? Clock::now() : Clock::time_point{};
            advance_overlay(overlay, elapsed);
            const auto &cfg=overlay.settings;
            const unsigned renderer=overlay.useStudio?cfg.studio.mode+1:1;
            const unsigned music=cfg.lighting.enabled?cfg.lighting.track+1:0;
            const unsigned media=overlay.track.title.empty()?0:overlay.track.status==L"Spotify desktop"?2:1;
            overlay.diagnosticState=renderer | (unsigned(overlay.connected)<<3) | (music<<4) | (media<<8);
            // A visible tick is the request. Depending on render() to arm the
            // next paint skipped frames when tick and render traded places.
            if (!frameDue(overlay))
                continue;
            const bool hide = (!overlay.connected && overlay.settings.hide) || overlay.opacity<=0;
            const bool draw=!hide && overlay.frame_dirty;
            if (draw) {
                paint_frame(overlay);
                if(budget.limit)budget.sample(std::chrono::duration<double,std::milli>(Clock::now()-start).count());
                if (!overlay.fadeEffect && overlay.opacity<1.f) {
                    const unsigned alpha=unsigned(overlay.opacity*255+.5f);
                    for (size_t i=3;i<overlay.pixels.size();i+=4)
                        overlay.pixels[i]=BYTE((overlay.pixels[i]*alpha+127)/255);
                }
            }
            {
                std::lock_guard completed(overlay.completed_mutex);
                // Opacity and idle drift apply at presentation. Preserve any
                // unconsumed mesh update if the worker runs ahead of OBS.
                if(draw || overlay.transformDirty){
                    overlay.completedStudio=snapshotStudio(overlay);
                    overlay.completedScene=true;
                }
                overlay.completedAlpha=overlay.opacity;
                overlay.completed_tilt=overlay.tilt;
                overlay.completed_drift=overlay.drift;
                overlay.hide_completed = hide;
                overlay.completed_frame = true;
                if(draw){
                    overlay.pixels.swap(overlay.completed_pixels);
                    overlay.completedImage=true;
                }else if(hide)overlay.completedImage=false;
            }
            overlay.transformDirty=false;
            overlay.presentationDirty=false;
            overlay.frame_dirty = false;
        }
    } catch (...) {
        blog(LOG_ERROR, "[Gamepad Overlay] The drawing thread stopped unexpectedly.");
    }
}

void render(void *data, gs_effect_t *) {
    if(GameReflection::sampling)return;
    auto &overlay = *static_cast<Overlay *>(data);
    if(overlay.privacy.load())return;
    if(overlay.studioRequested && !overlay.gpu.tried)
        overlay.studioReady=overlay.gpu.init();
    bool upload = false;
    {
        std::unique_lock lock(overlay.completed_mutex, std::try_to_lock);
        if (lock && overlay.completed_frame) {
            if(std::exchange(overlay.completedScene,false)){
                ++overlay.visibleSerial;
                overlay.visibleStudio=overlay.completedStudio;
            }
            overlay.textureAlpha=overlay.completedAlpha;
            overlay.texture_tilt=overlay.completed_tilt;
            overlay.texture_drift=overlay.completed_drift;
            overlay.hide_texture = overlay.hide_completed;
            overlay.completed_frame = false;
            if (std::exchange(overlay.completedImage,false) && !overlay.hide_texture) {
                overlay.upload_pixels.swap(overlay.completed_pixels);
                upload = true;
            }
        }
    }
    if (upload) {
        gs_texture_set_image(overlay.texture, overlay.upload_pixels.data(), width * 4, false);
        overlay.texture_ready = true;
    }
    if(!overlay.visibleStudio.cfg.mode && !overlay.studioRequested && overlay.studioReady){
        overlay.studioReady=false;
        overlay.gpu.release();
        overlay.gpu.tried=false;
    }
    if(!overlay.visibleStudio.cfg.mode && overlay.reflection.target)overlay.reflection.release();
    if (overlay.hide_texture || !overlay.texture_ready)
        return;
    if(overlay.visibleStudio.cfg.mode && overlay.studioReady){
        const bool newScene=!overlay.gpu.resolved || overlay.gpu.resolvedSerial!=overlay.visibleSerial;
        if(overlay.reflection.update(overlay.visibleStudio.cfg,newScene))overlay.gpu.resolved=false;
        auto *game=overlay.reflection.valid?gs_texrender_get_texture(overlay.reflection.target):nullptr;
        if(overlay.gpu.draw(overlay.visibleStudio,overlay.texture,overlay.textureAlpha,overlay.texture_drift,overlay.visibleSerial,game))return;
        overlay.studioReady=false;
    }
    auto *effect = obs_get_base_effect(OBS_EFFECT_DEFAULT);
    if(overlay.fadeEffect && overlay.textureAlpha<1){
        effect=overlay.fadeEffect;
        gs_effect_set_float(gs_effect_get_param_by_name(effect,"opacity"),overlay.textureAlpha);
    }
    gs_effect_set_texture(gs_effect_get_param_by_name(effect, "image"), overlay.texture);
    const auto t=overlay.texture_tilt;
    const bool transformed=overlay.texture_drift || t.x || t.y;
    if (transformed) {
        gs_matrix_push();
        gs_matrix_translate3f(400+7*t.x,260+overlay.texture_drift+9*t.y,0);
        gs_matrix_rotaa4f(0,0,1,.06981317f*t.x);
        gs_matrix_translate3f(-400,-260,0);
    }
    while (gs_effect_loop(effect, "Draw"))
        gs_draw_sprite(overlay.texture, 0, width, height);
    if (transformed) gs_matrix_pop();
}

void defaults(obs_data_t *values) {
    livingDefaults(values);
    studioDefaults(values);
    streamDefaults(values);
    obs_data_set_default_int(values,"mold_depth",100);
    for(auto key:{"part_bumper","part_trigger","part_pad","part_stick","part_menu"})
        obs_data_set_default_int(values,key,0x363231);
    obs_data_set_default_int(values,"lcd_mode",stack_mode);
    obs_data_set_default_int(values,"lcd_transition_ms",320);
    tuneDefaults(values);
    fxDefaults(values);
    panel_defaults(values);
    for (size_t layout = 0; layout < std::size(face_color_keys); ++layout)
        for (size_t i = 0; i < std::size(face_color_keys[layout]); ++i)
            obs_data_set_default_int(values, face_color_keys[layout][i], face_color_defaults[layout][i]);
    obs_data_set_default_bool(values,"press_travel",false);
    obs_data_set_default_int(values,"press_depth",60);
    obs_data_set_default_int(values,"press_response",55);
    obs_data_set_default_int(values,"press_rebound",42);
    obs_data_set_default_bool(values,"gyro_tilt",false);
    obs_data_set_default_int(values,"tilt_amount",45);
    obs_data_set_default_int(values,"tilt_smooth",95);
    obs_data_set_default_bool(values,"well_light",false);
    obs_data_set_default_int(values,"light_power",65);
    obs_data_set_default_int(values,"light_width",40);
    obs_data_set_default_bool(values,"light_trail",true);
    obs_data_set_default_int(values,"light_tint",16772825);
    obs_data_set_default_int(values,"idle_delay",10);
    obs_data_set_default_int(values,"fade_ms",800);
    obs_data_set_default_int(values,"heat_decay",12);
    componentDefaults(values);
    obs_data_set_default_int(values, "ring_radius", 15);
    obs_data_set_default_int(values,"well_ink_a",0xffdd18);
    obs_data_set_default_int(values,"well_ink_b",0x952aff);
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
    obs_data_set_default_int(values, "layout", 2);
    obs_data_set_default_bool(values,"skin_enabled",true);
    for(auto &c:mapControls)obs_data_set_default_int(values,c.key,c.initial);
    for(auto k:{"well_left_color","well_right_color"})obs_data_set_default_int(values,k,0xffd48d);
    obs_data_set_default_bool(values, "xbox_grips", false);
    obs_data_set_default_int(values, "grip_color", 0x282525);
    obs_data_set_default_bool(values, "lcd_enabled", true);
    obs_data_set_default_int(values, "xbox_notch", 50);
    obs_data_set_default_int(values, "edge_a", 0xffcd34);
    obs_data_set_default_bool(values,"music_on",false);
    obs_data_set_default_int(values,"music_sensitivity",100);
    obs_data_set_default_int(values,"music_release",140);
    obs_data_set_default_int(values,"music_left",0xffdf17);
    obs_data_set_default_int(values,"music_right",0xc42aff);
    obs_data_set_default_int(values, "edge_b", 0xff4599);
    obs_data_set_default_int(values, "edge_speed", 15);
    obs_data_set_default_int(values,"gif_brightness",45);
    obs_data_set_default_bool(values,"spotify_bars",true);
    obs_data_set_default_int(values, "lcd_speed", 50);
    obs_data_set_default_int(values, "lcd_size", 22);
    obs_data_set_default_int(values, "lcd_text_color", 0xeee757);
    obs_data_set_default_int(values, "slot", pads110::automatic);
    obs_data_set_default_int(values, "left", 56);
    obs_data_set_default_int(values, "right", 76);
    obs_data_set_default_bool(values,layer_keys[trail_layer],true);
    obs_data_set_default_int(values, "trail", 330);
    obs_data_set_default_int(values, "well_line_width", 100);
    obs_data_set_default_int(values,"shell_clarity",85);
    obs_data_set_default_int(values,"resin_tint",0xffedde);
    obs_data_set_default_int(values,"led_color",0xffce96);
    obs_data_set_default_int(values,"led_level",72);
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
    const int selectedFx=fxSelected(values);
    livingVisibility(values,show);
    const bool customFx=obs_data_get_int(values,fxKey(selectedFx,fxFields[0]).c_str())!=0;
    for(int i:fxKeys)for(auto &f:fxFields)
        show("button_fx",fxKey(i,f).c_str(),selectedFx==i && (customFx || &f==fxFields));
    bool hasSkin=*obs_data_get_string(values,"skin")!=0;
    show("appearance","skin_enabled",hasSkin);
    bool mapping=hasSkin && obs_data_get_bool(values,"skin_enabled") && !obs_data_get_bool(values,"float_layout");
    show("appearance","skin_map",mapping);
    for(auto &c:mapControls)show("appearance",c.key,mapping);
    show("sticks","well_left_color",obs_data_get_bool(values,"well_left_custom"));
    show("sticks","well_right_color",obs_data_get_bool(values,"well_right_custom"));
    show("sticks","ring_radius",obs_data_get_bool(values,"stick_deadzone_ring"));
    const bool hasInk=obs_data_get_int(values,"left_void")==4 || obs_data_get_int(values,"right_void")==4;
    show("sticks","well_mix",hasInk);
    for(auto k:{"well_ink_a","well_ink_b"})show("sticks",k,hasInk && obs_data_get_bool(values,"well_mix"));
    show("sticks","well_spread",!obs_data_get_bool(values,"float_layout"));
    const auto renderer=obs_data_get_int(values,"studio_mode");
    show("activity","studio_profile",renderer!=0);
    for(auto key:{"studio_shell","studio_grips","studio_keys","studio_screen","studio_environment","studio_engrave","studio_emblem"})show("activity",key,renderer==2);
    show("activity","studio_sky",renderer!=0 && (renderer!=2 || !obs_data_get_int(values,"studio_environment")));
    show("activity","studio_map",renderer!=0);
    show("activity","studio_source",renderer!=0);
    for(auto &range:studioRanges){
        const std::string k=range.key;
        const bool spatial=k=="studio_yaw" || k=="studio_pitch" || k=="studio_roll" ||
            k=="studio_zoom" || k=="studio_perspective" || k=="studio_rock" ||
            k=="studio_explode" || k=="studio_caps" || k=="studio_direction" || k=="studio_gravity" || k=="studio_glass" || k=="studio_recess";
        show("activity",range.key,renderer && (!spatial || renderer==2) &&
            (k!="studio_live" || *obs_data_get_string(values,"studio_source")) &&
            (k!="studio_grid" || obs_data_get_int(values,"studio_profile")==3));
    }
    show("activity","press_depth",obs_data_get_bool(values,"press_travel"));
    show("activity","press_rebound",obs_data_get_bool(values,"press_travel"));
    show("activity","press_response",obs_data_get_bool(values,"press_travel"));
    show("activity","tilt_amount",obs_data_get_bool(values,"gyro_tilt"));
    show("activity","tilt_smooth",obs_data_get_bool(values,"gyro_tilt"));
    show("activity","light_power",obs_data_get_bool(values,"well_light"));
    show("activity","light_width",obs_data_get_bool(values,"well_light"));
    show("activity","light_trail",obs_data_get_bool(values,"well_light"));
    show("activity","light_tint",obs_data_get_bool(values,"well_light") && !obs_data_get_bool(values,"light_trail"));
    const bool fade=obs_data_get_bool(values,"auto_fade");
    show("activity","idle_delay",fade || obs_data_get_int(values,"idle_motion")!=0);
    show("activity","fade_ms",fade);
    show("activity","idle_alpha",fade);
    show("activity","heat_session",obs_data_get_bool(values,"input_heat"));
    show("activity","heat_decay",obs_data_get_bool(values,"input_heat") && !obs_data_get_bool(values,"heat_session"));
    const auto selected=obs_data_get_int(values,"edit_part");
    for (size_t i=0;i<std::size(parts);++i) {
        const auto key=std::string("float_")+parts[i].id;
        const bool unlocked=!obs_data_get_bool(values,(key+"_locked").c_str());
        show("float_layout",key.c_str(),selected==int(i) && unlocked);
        const bool edit=selected==int(i) && unlocked && obs_data_get_bool(values,key.c_str());
        show("float_layout",(key+"_x").c_str(),edit);
        show("float_layout",(key+"_y").c_str(),edit);
    }
    const bool lcd = obs_data_get_bool(values, "lcd_enabled");
    const auto mode = obs_data_get_int(values, "lcd_mode");
    const bool xbox = !pads110::isPS(values);
    for (auto key : icon_keys)
        show("appearance", key, obs_data_get_bool(values, "use_icons"));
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
    const bool transparent=resinMaterial(obs_data_get_int(values,"material"));
    show("appearance","finish",!transparent);
    for(auto key:{"part_bumper","part_trigger","part_pad","part_stick","part_menu"})
        show("appearance",key,obs_data_get_bool(values,"part_colors"));
    show("appearance","letter_style",obs_data_get_int(values,"layout")!=1);
    show("appearance","shell",!transparent && obs_data_get_int(values,"finish")==0);
    for(auto k:{"shell_clarity","resin_tint","internal_led"}) show("appearance",k,transparent);
    for(auto k:{"led_color","led_level"}) show("appearance",k,transparent && obs_data_get_bool(values,"internal_led"));
    show("appearance", "glow_color", obs_data_get_bool(values, "custom_glow"));
    const bool edge = obs_data_get_bool(values,"rgb_edge");
    const auto style = obs_data_get_int(values,"perimeter_mode");
    show("appearance","perimeter_mode",edge);
    show("appearance","edge_a",edge && style != 0);
    show("appearance","edge_b",edge && style == 2);
    show("appearance","edge_speed",edge && style != 1);
    const bool lighting=obs_data_get_bool(values,"music_on");
    for(auto key:{"music_mix","music_band","music_sensitivity","music_release","music_left","music_right"})
        show("appearance",key,lighting);
    if(livingSettings(values).equalizer)
        for(auto key:{"music_mix","music_left","music_right","music_sensitivity"})show("appearance",key,true);
    show("appearance","music_target",lighting && !obs_data_get_bool(values,"float_layout"));
    const auto panel=panel_options(values);
    const auto has=[&](int id){return lcd && panel.uses(int(mode),id);};
    const bool layers=lcd && mode==stack_mode;
    show("display","panel_edit",layers);
    for(int i=0;i<lcd_count;++i)for(auto suffix:{"x","y","size","opacity"})
        show("display",lcd_key(i,suffix).c_str(),layers && obs_data_get_int(values,"panel_edit")==i);
    show("display","album_bar",has(8));
    show("display","input_count",has(7));
    for(auto k:{"input_time","input_arrows"})show("display",k,has(7));
    for(auto k:{"album_fade","album_colors"})show("display",k,has(3)||has(8));
    show("display","glass_on",lcd);
    for(auto k:{"glass_curve","glass_bleed","glass_density"})
        show("display",k,lcd && obs_data_get_bool(values,"glass_on"));
    for(auto k:{"panel_boot","panel_saver"})show("display",k,lcd);
    for(auto k:{"boot_file","boot_ms"})show("display",k,lcd && panel.boot);
    for(auto k:{"saver_seconds","saver_fade"})show("display",k,lcd && panel.saver);
    const bool mark=lcd && (panel.boot || panel.saver==1 || panel.saver==4);
    show("display","panel_logo",mark);
    show("display","panel_png",mark && panel.logo==4);
    show("display","gif_brightness",lcd && mode==6);
    show("display","spotify_bars",has(3));
    show("display","visual_mix",has(4) || (has(3) && obs_data_get_bool(values,"spotify_bars")));
    show("display", "lcd_mode", lcd);
    show("display","lcd_transition",lcd);
    show("display","lcd_transition_ms",lcd && obs_data_get_int(values,"lcd_transition")!=0);
    show("display", "xbox_notch", lcd && xbox && !obs_data_get_bool(values,"float_layout"));
    for (const char *field : {"logo_gif", "logo_pan_x", "logo_pan_y"})
        show("display", field, obs_data_get_bool(values, "logo_lcd"));
    for (const char *field : {"lcd_gif", "lcd_fit", "lcd_pan_x", "lcd_pan_y"})
        show("display", field, has(1));
    for (const char *field : {"lcd_text", "lcd_speed", "lcd_size"})
        show("display", field, has(2));
    show("display","lcd_text_color",lcd && (mode >= 2 || panel.saver || panel.boot));
    return true;
}

namespace customizer { bool open(obs_properties_t *,obs_property_t *,void *); }
std::string sourceDiagnostics(const Overlay &o){
    const auto bits=o.diagnosticState.load();
    const char *modes[]={"Waiting for frames","Classic","GPU Studio","3D Studio"};
    std::string report="Last active renderer: ";
    report+=modes[bits&3];
    if((bits&3)>0){
        report+=bits&8?" | Controller connected":" | No controller";
        const unsigned mix=(bits>>4)&15;
        report+=mix?"\nLighting mix: "+std::to_string(mix):"\nAudio lighting off";
        report+=" | Spotify: ";
        report+=(bits>>8)==2?"Desktop window":(bits>>8)==1?"Windows media session":"No metadata";
    }
    report+=o.privacy?"\nPrivacy on (output hidden)":"\nPrivacy off";
    report+=o.muteReactions?" | Twitch effects paused":" | Twitch effects unpaused";
    return report;
}
obs_properties_t *properties(void *context) {
    auto *props = obs_properties_create();
#ifdef GAMEPAD_OVERLAY_VERSION
    obs_properties_add_text(props,"build_info","Gamepad Overlay " GAMEPAD_OVERLAY_VERSION "  |  Plugin only",OBS_TEXT_INFO);
#endif
    if (context)
        obs_properties_add_button2(props,"open_customizer","Open Controller Customizer",customizer::open,
                                   static_cast<Overlay *>(context)->source);
    if(context){
        auto &o=*static_cast<Overlay*>(context);
        obs_properties_add_text(props,"diagnostic_state",sourceDiagnostics(o).c_str(),OBS_TEXT_INFO);
        obs_properties_add_button2(props,"refresh_diagnostics","Refresh diagnostics",
            [](obs_properties_t *list,obs_property_t *,void *data){
                auto report=sourceDiagnostics(*static_cast<Overlay*>(data));
                obs_property_set_description(obs_properties_get(list,"diagnostic_state"),report.c_str());
                return true;
            },context);
    }
    return props;
}

// Private schema for the editor. OBS only needs the launch button.
obs_properties_t *customizer_fields() {
    auto *props=obs_properties_create();
    auto *controller = obs_properties_create();
    auto *appearance = obs_properties_create();
    auto *sticks = obs_properties_create();
    auto *display = obs_properties_create();
    auto *layout =
        obs_properties_add_list(controller, "layout", "Layout", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(layout, "Automatic", 2);
    obs_property_list_add_int(layout, "Xbox", 0);
    obs_property_list_add_int(layout, "PlayStation", 1);
    pads110::populate(obs_properties_add_list(controller,"slot","Input device",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT),-1);
    obs_properties_add_int_slider(sticks, "left", "Left stick radius", 30, 76, 1);
    obs_properties_add_int_slider(sticks, "right", "Right stick radius", 30, 90, 1);
    obs_properties_add_int_slider(sticks, "well_line_width", "Stick line thickness (%)", 25, 600, 5);
    for (const auto &option :
         {std::pair{"left_void", "Left stick style"}, std::pair{"right_void", "Right stick style"}}) {
        auto *style = obs_properties_add_list(sticks, option.first, option.second, OBS_COMBO_TYPE_LIST,
                                              OBS_COMBO_FORMAT_INT);
        for(int i=pond;i<=lastWell;i++)obs_property_list_add_int(style,newWells[i-pond],i);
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
    obs_properties_add_bool(sticks,"well_mix","Mix two pigments in Ink in Water");
    obs_properties_add_color(sticks,"well_ink_a","First pigment");
    obs_properties_add_color(sticks,"well_ink_b","Second pigment");
    obs_properties_add_int_slider(sticks,"well_spread","Spread onto shell (%)",0,100,1);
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
    obs_properties_add_bool(sticks,"well_left_custom","Custom left trail color");
    obs_properties_add_color(sticks,"well_left_color","Left trail color");
    obs_properties_add_bool(sticks,"well_right_custom","Custom right trail color");
    obs_properties_add_color(sticks,"well_right_color","Right trail color");
    obs_properties_add_color(sticks, "accent", "Shared trail color");
    for (size_t i = 0; i < layer_count; ++i) {
        if (i != rim_impact)
            obs_properties_add_bool(sticks, layer_keys[i], layer_labels[i]);
    }
    tuneProperties(sticks);
    obs_properties_add_int_slider(sticks, "ring_radius", "Deadzone ring radius (%)", 1, 95, 1);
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
    obs_properties_add_bool(appearance,"skin_enabled","Show shell skin");
    obs_properties_add_path(appearance, "skin", "Shell skin (PNG or GIF)", OBS_PATH_FILE,
                            "Shell images (*.png *.gif)", nullptr);
    mapProperties(appearance);

    auto *surface = obs_properties_add_list(appearance, "material", "Shell material", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_properties_add_int_slider(appearance,"mold_depth","Contour depth (%)",0,175,1);
    obs_properties_add_int_slider(appearance,"key_angle","Light rotation (degrees)",0,360,1);
    obs_properties_add_bool(appearance,"tilt_glint","Tilt reflections");
    auto choices=[&](const char *key,const char *title,std::initializer_list<const char*> items){
        auto list=obs_properties_add_list(appearance,key,title,OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
        int index=0;
        for(auto item:items)obs_property_list_add_int(list,item,index++);
    };
    choices("pad_design","D-pad design",{"Original","Classic cross","Segmented","Metallic disc","Faceted"});
    choices("cap_finish","Face button finish",{"Original","Matte","Glossy","Translucent","Metallic"});
    choices("letter_style","Xbox lettering",{"Original","Condensed","Monospace","Serif"});
    obs_properties_add_bool(appearance,"part_colors","Custom component colors");
    obs_properties_add_color(appearance,"part_bumper","Bumpers");
    obs_properties_add_color(appearance,"part_trigger","Triggers");
    obs_properties_add_color(appearance,"part_pad","D-pad");
    obs_properties_add_color(appearance,"part_stick","Stick rims");
    obs_properties_add_color(appearance,"part_menu","Center buttons");
    int preset = 0;
    for (auto name : {"Original", "Forged carbon", "Brushed aluminum", "Frosted glass", "Rubber", "Clear", "Frosted translucent", "Smoked", "Anodized metal", "Ceramic", "Pearlescent", "Woven carbon"})
        obs_property_list_add_int(surface, name, preset++);
    obs_properties_add_int_slider(appearance,"shell_clarity","Shell transparency (%)",0,100,1);
    obs_properties_add_color(appearance,"resin_tint","Shell tint");
    obs_properties_add_bool(appearance,"internal_led","Reactive internal lighting");
    obs_properties_add_color(appearance,"led_color","Internal light color");
    obs_properties_add_int_slider(appearance,"led_level","Internal brightness (%)",0,100,1);
    livingProperties(appearance);
    obs_properties_add_bool(appearance,"music_equalizer","Shell equalizer (OBS audio track)");
    obs_properties_add_bool(appearance,"music_on","Audio-reactive lighting");
    auto *track=obs_properties_add_list(appearance,"music_mix","Audio track",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(track,"Follow LCD audio track",0);
    for(int i=1;i<=6;++i)obs_property_list_add_int(track,("OBS track "+std::to_string(i)).c_str(),i);
    auto *band=obs_properties_add_list(appearance,"music_band","Respond to",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    int bandId=0;
    for(auto label:{"Full mix","Bass","Mids","Treble","Split across controller"})
        obs_property_list_add_int(band,label,bandId++);
    auto *zone=obs_properties_add_list(appearance,"music_target","Light up",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(zone,"Perimeter and stick wells",0);
    obs_property_list_add_int(zone,"Perimeter",1);
    obs_property_list_add_int(zone,"Stick wells",2);
    obs_properties_add_int_slider(appearance,"music_sensitivity","Sensitivity (%)",0,200,1);
    obs_properties_add_int_slider(appearance,"music_release","Fade time (ms)",40,500,10);
    obs_properties_add_color(appearance,"music_left","Left color");
    obs_properties_add_color(appearance,"music_right","Right color");
    obs_properties_add_bool(appearance, "reactive_shell", "Reactive shell lighting (face buttons)");
    obs_properties_add_bool(appearance, "rgb_edge", "RGB perimeter");
    auto *edge = obs_properties_add_list(appearance, "perimeter_mode", "Perimeter style", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(edge, "Rainbow", 0);
    obs_property_list_add_int(edge, "Solid color", 1);
    obs_property_list_add_int(edge, "Two-color gradient", 2);
    obs_properties_add_color(appearance, "edge_a", "Perimeter color");
    obs_properties_add_color(appearance, "edge_b", "Second perimeter color");
    obs_properties_add_int_slider(appearance, "edge_speed", "Perimeter speed (0 freezes)", 0, 100, 1);
    obs_properties_add_bool(appearance, "use_icons", "Custom face button icons");
    const char *labels[] = {"A / Cross", "B / Circle", "X / Square", "Y / Triangle"};
    for (size_t i = 0; i < 4; ++i)
        obs_properties_add_path(appearance, icon_keys[i], labels[i], OBS_PATH_FILE, "PNG icons (*.png)", nullptr);
    obs_properties_add_bool(display, "lcd_enabled", "Show LCD");
    auto *notch = obs_properties_add_list(display, "xbox_notch", "Xbox notch depth", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(notch, "50%", 50);
    obs_property_list_add_int(notch, "75%", 75);
    auto *lcd_mode = obs_properties_add_list(display, "lcd_mode", "LCD content", OBS_COMBO_TYPE_LIST,
                                             OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(lcd_mode, "Custom layers", stack_mode);
    obs_property_list_add_int(lcd_mode, "Blank glass", 0);
    obs_property_list_add_int(lcd_mode, "Spotify", 3);
    obs_property_list_add_int(lcd_mode, "Spotify + GIF", 6);
    obs_property_list_add_int(lcd_mode, "GIF", 1);
    auto *transition=obs_properties_add_list(display,"lcd_transition","LCD transition",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    int transitionId=0;
    for(auto label:{"Off","Crossfade","Wipe right","Wipe up","Open from center"})
        obs_property_list_add_int(transition,label,transitionId++);
    obs_properties_add_int_slider(display,"lcd_transition_ms","Transition time (ms)",100,1500,10);
    panel_fields(display);
    obs_properties_add_int_slider(display,"gif_brightness","GIF brightness during Spotify playback (%)",0,100,1);
    obs_properties_add_bool(display,"spotify_bars","Spotify waveform from OBS audio");
    auto *mix = obs_properties_add_list(display, "visual_mix", "OBS audio track", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
    for (int i=0; i<6; ++i)
        obs_property_list_add_int(mix, std::to_string(i+1).c_str(), i);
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
    obs_properties_add_color(display, "lcd_text_color", "LCD accent color");
    panel_idle_fields(display);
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
    streamProperties(props);
    fxProperties(props);
    auto *activity=obs_properties_create();
    studioProperties(activity);
    auto *rate=obs_properties_add_list(activity,"animation_fps","Animation frame limit",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(rate,"Match OBS",0);
    auto *budget=obs_properties_add_list(activity,"effect_budget_ms","Adaptive well backgrounds",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(budget,"Off",0);
    for(int ms:{4,8,12})obs_property_list_add_int(budget,(std::to_string(ms)+" ms CPU target").c_str(),ms);
    for(int fps:{60,45,30,24,15})obs_property_list_add_int(rate,(std::to_string(fps)+" FPS").c_str(),fps);
    obs_properties_add_bool(activity,"press_travel","Physical button depression");
    obs_properties_add_int_slider(activity,"press_depth","Button depth (%)",1,100,1);
    obs_properties_add_int_slider(activity,"press_rebound","Button rebound (%)",0,100,1);
    obs_properties_add_int_slider(activity,"press_response","Travel time (ms)",15,160,1);
    obs_properties_add_bool(activity,"gyro_tilt","Gyroscopic movement (sticks)");
    obs_properties_add_int_slider(activity,"tilt_amount","Tilt sensitivity (%)",1,100,1);
    obs_properties_add_int_slider(activity,"tilt_smooth","Tilt smoothing (ms)",10,350,1);
    obs_properties_add_bool(activity,"well_light","Stick well reflections");
    obs_properties_add_int_slider(activity,"light_power","Reflection intensity (%)",1,100,1);
    obs_properties_add_int_slider(activity,"light_width","Reflection width (%)",1,100,1);
    obs_properties_add_bool(activity,"light_trail","Match trail color");
    obs_properties_add_color(activity,"light_tint","Reflection color");
    obs_properties_add_bool(activity,"auto_fade","Fade when idle");
    obs_properties_add_int_slider(activity,"idle_delay","Idle delay (seconds)",1,120,1);
    obs_properties_add_int_slider(activity,"fade_ms","Fade duration (ms)",100,5000,100);
    obs_properties_add_int_slider(activity,"idle_alpha","Idle opacity (%)",0,100,1);
    auto *idle=obs_properties_add_list(activity,"idle_motion","Idle animation",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(idle,"Off",0);
    obs_property_list_add_int(idle,"Breathing",1);
    obs_property_list_add_int(idle,"Gentle float",2);
    obs_properties_add_bool(activity,"input_heat","Input heatmap");
    obs_properties_add_bool(activity,"heat_session","Accumulate presses for this session");
    obs_properties_add_int_slider(activity,"heat_decay","Full heat fade time (seconds)",1,120,1);
    obs_properties_add_group(props,"activity","Motion and idle behavior",OBS_GROUP_NORMAL,activity);
    for (auto key:{"studio_mode","studio_profile","studio_environment","auto_fade","idle_motion","input_heat","heat_session","press_travel","gyro_tilt","well_light","light_trail"})
        obs_property_set_modified_callback(obs_properties_get(activity,key),update_property_visibility);
    auto *layout_parts=obs_properties_create();
    auto *pick=obs_properties_add_list(layout_parts,"edit_part","Edit component",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    obs_property_set_modified_callback(pick,update_property_visibility);
    for (size_t i=0;i<std::size(parts);++i) {
        const auto key=std::string("float_")+parts[i].id;
        obs_property_list_add_int(pick,parts[i].label,int(i));
        auto *toggle=obs_properties_add_bool(layout_parts,key.c_str(),"Show component");
        obs_property_set_modified_callback(toggle,update_property_visibility);
        obs_properties_add_int_slider(layout_parts,(key+"_x").c_str(),"Horizontal position",0,width,1);
        obs_properties_add_int_slider(layout_parts,(key+"_y").c_str(),"Vertical position",0,height,1);
    }
    obs_properties_add_group(props,"float_layout","Floating components (hide shell)",OBS_GROUP_CHECKABLE,layout_parts);
    obs_property_set_modified_callback(obs_properties_get(sticks,"stick_deadzone_ring"),update_property_visibility);
    obs_property_set_modified_callback(layout, update_property_visibility);
    for (const char *field : {"living_water","living_weather","living_links","part_colors", "material", "internal_led", "xbox_grips", "finish", "custom_glow", "custom_face_colors", "use_icons", "rgb_edge", "perimeter_mode", "music_on","music_equalizer"})
        obs_property_set_modified_callback(obs_properties_get(appearance, field), update_property_visibility);
    for (const char *field : {"lcd_enabled", "lcd_mode", "logo_lcd", "spotify_bars","panel_boot","panel_saver","panel_logo","panel_edit"})
        obs_property_set_modified_callback(obs_properties_get(display, field), update_property_visibility);
    return props;
}

#include "customizer.inl"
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
    source.update = queueConfig;
    source.get_defaults = defaults;
    source.get_properties = properties;
    source.video_tick = tick;
    source.video_render = render;
    source.get_width = get_width;
    source.get_height = get_height;
    warmStudioEffects();
    obs_register_source(&source);
    pads110::start();
    start_update_check();
    return true;
}

void obs_module_unload() {
    twitch::stop();
    pads110::remoteInput::shutdown();
    pads110::stop();
    stop_update_check();
    GdiplusShutdown(gdiplus_token);
}
