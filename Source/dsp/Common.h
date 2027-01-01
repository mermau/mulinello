#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

// Motore di Mulinello: C++ senza JUCE, per poterlo provare da solo.
// Le costanti vengono dall'app web F:Loop 1.17.
namespace mul
{
constexpr double pi = 3.14159265358979323846;
constexpr int numHeads = 4;
constexpr double maxLoopSeconds = 60.0;

template <typename T> inline T clampT (T v, T lo, T hi) { return v < lo ? lo : (v > hi ? hi : v); }

// come AudioParam.setTargetAtTime: avvicinamento esponenziale con costante di tempo tau
struct Smooth
{
    float value = 0.0f, target = 0.0f, k = 1.0f;
    void prepare (double rate, double tau) { k = (float) (1.0 - std::exp (-1.0 / (tau * rate))); }
    void snap (float v) { value = target = v; }
    float next()
    {
        value += (target - value) * k;
        if (std::abs (target - value) < 1.0e-6f) value = target;
        return value;
    }
};

// rampa lineare fino al bersaglio in un tempo fisso
struct Ramp
{
    float value = 0.0f, target = 0.0f, step = 1.0f;
    void prepare (double rate, double seconds) { step = (float) (1.0 / std::max (1.0, seconds * rate)); }
    void snap (float v) { value = target = v; }
    float next()
    {
        if (value < target) value = std::min (target, value + step);
        else if (value > target) value = std::max (target, value - step);
        return value;
    }
};

struct Stereo
{
    float l = 0.0f, r = 0.0f;
    Stereo& operator+= (Stereo o) { l += o.l; r += o.r; return *this; }
    Stereo operator* (float g) const { return { l * g, r * g }; }
};

struct HeadParams
{
    float speed = 1.0f, volume = 0.5f, pan = 0.0f, pitch = 0.0f;
    float delayTimeMs = 375.0f, delayFeedback = 0.35f;
    bool pingPong = false, muted = false, delayOn = false;
};

struct Params
{
    std::array<HeadParams, numHeads> heads;
    float level = 0.75f, reverb = 0.0f, shimmer = 0.0f, glitch = 0.0f;
    float filter = 0.0f;      // -100 passa-basso ... 0 spento ... +100 passa-alto
    float drift = 0.0f;       // 0..100
    bool reverse = false, freeze = false;
};

inline Params defaultParams()
{
    Params p;
    const float speed[numHeads]  { 0.75f, 0.4f, 0.5f, 1.0f };
    const float volume[numHeads] { 0.72f, 0.48f, 0.42f, 0.34f };
    for (int i = 0; i < numHeads; ++i)
    {
        p.heads[(size_t) i].speed = speed[i];
        p.heads[(size_t) i].volume = volume[i];
    }
    p.heads[3].pingPong = true;
    return p;
}
} // namespace mul
