#pragma once

// Day and night. Pure logic without OpenGL. A day is 24000 ticks = 20 minutes
// (1200 s). Tick 0 is sunrise (6:00), 6000 noon, 12000 sunset, 18000 midnight.
// `daylight` is 1 in full sun and 0 in the dead of night; the sun curve is the
// one the game uses (the sun moves a little slower around noon and midnight).

#include "block.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace minecpp {

inline constexpr float kDaySeconds = 1200.0F;
inline constexpr float kTicksPerDay = 24000.0F;
inline constexpr float kStartTicks = 1000.0F;   // a new world starts in the morning

class WorldClock {
public:
    WorldClock() = default;
    explicit WorldClock(float ticks) : ticks_(wrap(ticks)) {}

    // Advances by real seconds (20 ticks per second).
    void advance(float seconds) { ticks_ = wrap(ticks_ + seconds * 20.0F); }
    void set_ticks(float ticks) { ticks_ = wrap(ticks); }
    [[nodiscard]] float ticks() const { return ticks_; }

    [[nodiscard]] float daylight() const {
        const float t = ticks_ / kTicksPerDay - 0.25F;
        const float frac = t - std::floor(t);
        const float angle = frac + ((1.0F - (std::cos(frac * 3.14159265F) + 1.0F) * 0.5F) - frac) / 3.0F;
        return std::clamp(0.5F + 2.0F * std::cos(angle * 6.2831853F), 0.0F, 1.0F);
    }
    [[nodiscard]] bool is_night() const { return daylight() < 0.35F; }

    // 24-hour clock text, "06:00" at tick 0.
    [[nodiscard]] std::string text() const {
        const int minutes_total = static_cast<int>(ticks_ / 1000.0F * 60.0F) + 6 * 60;
        const int minutes = minutes_total % (24 * 60);
        char buffer[8];
        std::snprintf(buffer, sizeof buffer, "%02d:%02d", minutes / 60, minutes % 60);
        return buffer;
    }

    // Sky colour: blue by day, dark at night, warm at dawn and dusk.
    [[nodiscard]] Color3 sky_color() const {
        const float d = daylight();
        const Color3 day{0.53F, 0.76F, 0.94F};
        const Color3 night{0.02F, 0.03F, 0.09F};
        const Color3 warm{0.92F, 0.52F, 0.30F};
        const float twilight = 0.35F * (1.0F - std::fabs(2.0F * d - 1.0F));
        auto mix = [](float a, float b, float f) { return a + (b - a) * f; };
        const float r = mix(mix(night.r, day.r, d), warm.r, twilight);
        const float g = mix(mix(night.g, day.g, d), warm.g, twilight);
        const float b = mix(mix(night.b, day.b, d), warm.b, twilight);
        return {r, g, b};
    }

    // Opacity of the dark blue tint laid over the world at night (0 by day).
    [[nodiscard]] float night_tint() const { return (1.0F - daylight()) * 0.5F; }

private:
    static float wrap(float ticks) {
        const float w = std::fmod(ticks, kTicksPerDay);
        return w < 0.0F ? w + kTicksPerDay : w;
    }
    float ticks_ = kStartTicks;
};

}  // namespace minecpp
