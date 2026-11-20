#pragma once

#include <algorithm>
#include <cmath>

// The DS sound driver's level, envelope and LFO curves, shared by playback and the SoundFont export.
// They are closed-form fits of the driver's behaviour, not copies of its tables.
namespace ds_studio::detail::driver {

// The driver updates envelopes and levels every 64 * 2728 cycles of the 33.51 MHz ARM7 clock.
constexpr double driver_update_seconds = 64.0 * 2728.0 / 33513982.0;
// Driver levels are centibels (tenths of a decibel); the hardware is silent at -72.3 dB.
constexpr int silent_level = -723;
// Envelope levels keep 7 fraction bits below the centibel.
constexpr int envelope_floor = silent_level * 128;

// Centibels for a 0-127 volume, velocity or sustain value: 40 log10(value / 127), so the amplitude is
// the squared fraction. Zero is silent.
inline int squared_level(unsigned value) {
    value = std::min(value, 127u);
    if (value == 0) return -32768;
    return std::max(static_cast<int>(std::lround(400.0 * std::log10(value / 127.0))), silent_level + 1);
}

// Centibels for a sequence's INFO volume, which scales amplitude linearly.
inline int linear_level(unsigned value) {
    value = std::min(value, 127u);
    if (value == 0) return -32768;
    return static_cast<int>(std::lround(200.0 * std::log10(value / 127.0)));
}

// Envelope level lost per driver update in decay and release (1/128 cB).
inline int fall_rate(unsigned value) {
    value = std::min(value, 127u);
    if (value == 127) return 0xffff;
    if (value == 126) return 0x3c00;
    if (value < 50) return static_cast<int>(value) * 2 + 1;
    return 0x1e00 / (126 - static_cast<int>(value));
}

// Attack multiplier per driver update, out of 256. Values up to 108 step linearly; the fast end is a
// smooth curve that reaches zero (an instant attack) at 127.
inline int attack_rate(unsigned value) {
    value = std::min(value, 127u);
    if (value < 109) return 255 - static_cast<int>(value);
    const double x = (127 - value) / 18.0;
    return static_cast<int>(std::lround(146.0 * x * x * (3.0 - 2.0 * x)));
}

// One attack update: multiply the (negative) envelope level until its whole centibel changes.
inline int attack_step(int level, int rate) {
    const int previous = level >> 7;
    do {
        level = level * rate / 256;
    } while (level != 0 && (level >> 7) == previous);
    return level;
}

// The LFO's 128-point sine, scaled to +-127.
inline int lfo_sine(unsigned index) {
    return static_cast<int>(std::lround(127.0 * std::sin(index * 6.283185307179586 / 128.0)));
}

}
