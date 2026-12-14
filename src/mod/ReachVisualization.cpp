#include "ReachVisualization.hpp"
#include <pl/ModMenu.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace reach_vis {
namespace {
constexpr const char* kModule = "c2g.reach_visualization";
constexpr const char* kDot    = "c2g.reach_dot";
constexpr const char* kRedDot = "c2g.reach_dot_red";
constexpr float kPi = 3.14159265f, kEye = 1.62f; // standing eye height

struct Settings {
    bool enabled = false;
    float radius = 3.0f, thickness = 4.0f;
    int opacity = 80;
    unsigned rgb = 0xFFFFFF;
} s;

std::mutex lock;
bool dirty = true, imageDirty = true, shown = false, lastRed = false;
int lastW = 0, lastH = 0;
float lastPitch = 999, lastFov = 0;

void hide() {
    if (shown) pl::modmenu::submitDrawCommands(kModule, {});
    shown = false;
    dirty = true;
}

void onToggle(std::string_view, bool on) {
    std::lock_guard g(lock);
    s.enabled = on;
    dirty = true;
    if (!on) hide();
}

void onConfig(std::string_view, std::string_view key, std::string_view value) {
    std::lock_guard g(lock);
    const std::string v(value);
    if (key == "radius")    s.radius = std::clamp(std::strtof(v.c_str(), nullptr), 0.5f, 8.0f);
    if (key == "thickness") s.thickness = std::clamp(std::strtof(v.c_str(), nullptr), 1.0f, 12.0f);
    if (key == "opacity") { s.opacity = std::clamp(std::atoi(v.c_str()), 5, 100); imageDirty = true; }
    if (key == "color" && v.size() >= 6) { // accepts #RRGGBB or #AARRGGBB
        s.rgb = std::strtoul(v.substr(v.size() - 6).c_str(), nullptr, 16);
        imageDirty = true;
    }
    dirty = true;
}

// One tinted pixel, stretched to make each dot.
bool uploadDot(const char* id, unsigned rgb) {
    const std::vector<unsigned char> px{
        static_cast<unsigned char>(rgb >> 16), static_cast<unsigned char>(rgb >> 8),
        static_cast<unsigned char>(rgb), static_cast<unsigned char>(s.opacity * 255 / 100)};
    return pl::modmenu::registerImage(id, px, 1, 1);
}
} // namespace

bool enable(const char* modId) {
    using pl::modmenu::ConfigType;
    return pl::modmenu::ModuleBuilder(kModule, "Reach Visualization")
        .modId(modId)
        .description("By C2G. Visual range circle; does not change reach.")
        .defaultEnabled(false)
        .onToggle(onToggle)
        .onConfigChanged(onConfig)
        .config("radius", "Range (blocks)", ConfigType::SliderFloat, "3.0", "0.5", "8.0")
        .config("color", "Circle colour", ConfigType::Color, "#FFFFFF")
        .config("opacity", "Opacity (%)", ConfigType::SliderInt, "80", "5", "100")
        .config("thickness", "Line thickness", ConfigType::SliderFloat, "4.0", "1.0", "12.0")
        .registerModule();
}

void disable() {
    std::lock_guard g(lock);
    hide();
    pl::modmenu::unregisterModule(kModule);
}

void clear() {
    std::lock_guard g(lock);
    hide();
}

void onFrame(int width, int height, float pitchDeg, float vfovDeg,
             float yawDeg, const std::vector<Target>& players) {
    std::lock_guard g(lock);
    if (!s.enabled || width <= 0 || height <= 0 || vfovDeg <= 1 || vfovDeg >= 179) return;
    // Red only for a player in range AND in front of you, so it is not a radar.
    const float yaw = yawDeg * kPi / 180;
    const float halfWidth = std::tan(vfovDeg * kPi / 360) * width / height;
    bool red = false;
    for (const auto& t : players) {
        const float ahead = -t.dx * std::sin(yaw) + t.dz * std::cos(yaw);
        const float side  = -t.dx * std::cos(yaw) - t.dz * std::sin(yaw);
        if (ahead > 0 && std::fabs(side) <= ahead * halfWidth &&
            std::fabs(t.dy) <= 2.0f && std::hypot(t.dx, t.dz) <= s.radius) {
            red = true;
            break;
        }
    }
    // Skip the rebuild when nothing visible has changed.
    if (!dirty && red == lastRed && width == lastW && height == lastH &&
        std::fabs(pitchDeg - lastPitch) < 0.05f && std::fabs(vfovDeg - lastFov) < 0.05f) return;
    if (imageDirty)
        imageDirty = !(uploadDot(kDot, s.rgb) && uploadDot(kRedDot, 0xFF0000));
    if (imageDirty) return;

    const float p = pitchDeg * kPi / 180, sp = std::sin(p), cp = std::cos(p);
    const float focal = height * 0.5f / std::tan(vfovDeg * kPi / 360);
    const float size = s.thickness * height / 1080.0f; // scales with resolution

    // The circle is symmetric around the player, so yaw is not needed.
    auto project = [&](float a, float& x, float& y) {
        const float side = s.radius * std::sin(a), ahead = s.radius * std::cos(a);
        const float depth = kEye * sp + ahead * cp;
        if (depth < 0.1f) return false; // behind the camera
        x = width * 0.5f + side / depth * focal;
        y = height * 0.5f - (ahead * sp - kEye * cp) / depth * focal;
        return x > -width && x < 2 * width && y > -height && y < 2 * height;
    };

    std::vector<pl::modmenu::DrawCommand> out;
    out.reserve(700);
    constexpr int kSegments = 180;
    float x0 = 0, y0 = 0;
    bool ok0 = project(0, x0, y0);
    for (int i = 1; i <= kSegments && out.size() < 700; ++i) {
        float x1 = 0, y1 = 0;
        const bool ok1 = project(i * 2 * kPi / kSegments, x1, y1);
        if (ok0 && ok1) {
            const int n = std::max(1, static_cast<int>(std::hypot(x1 - x0, y1 - y0) / (size * 0.7f)));
            for (int k = 0; k < n && out.size() < 700; ++k) {
                const float x = x0 + (x1 - x0) * k / n, y = y0 + (y1 - y0) * k / n;
                if (x < 0 || y < 0 || x > width || y > height) continue;
                out.push_back({.type = pl::modmenu::DrawCommandType::Image,
                               .x = x - size / 2, .y = y - size / 2,
                               .w = size, .h = size, .imageId = red ? kRedDot : kDot});
            }
        }
        x0 = x1; y0 = y1; ok0 = ok1;
    }
    pl::modmenu::submitDrawCommands(kModule, out);
    shown = true;
    dirty = false;
    lastRed = red;
    lastW = width; lastH = height; lastPitch = pitchDeg; lastFov = vfovDeg;
}
} // namespace reach_vis
