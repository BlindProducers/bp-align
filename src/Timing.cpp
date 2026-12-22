#include "Timing.h"
#if defined (BP_ALIGN_ACCELERATE)
 #include <Accelerate/Accelerate.h>
#elif defined (_M_X64)
 #include <xmmintrin.h>
#endif
#include <algorithm>
#include <cmath>
#include <numbers>

namespace timing
{
namespace
{
float square (float x) { return x * x; }
float unit (float x) { return std::clamp (x, 0.f, 1.f); }

float sumSquares (const float* x, int length)
{
    float result = 0;
   #if defined (BP_ALIGN_ACCELERATE)
    vDSP_svesq (x, 1, &result, length);
   #else
    for (int i = 0; i < length; ++i) result += square (x[i]);
   #endif
    return result;
}

void correlate (const float* samples, const float* reference, float* dots, int count, int length)
{
   #if defined (BP_ALIGN_ACCELERATE)
    vDSP_conv (samples, 1, reference, 1, dots, 1, count, length);
   #else
    int offset = 0;
   #if defined (_M_X64)
    // Four independent accumulators compare 16 splice positions using baseline x64 SIMD.
    for (; offset + 16 <= count; offset += 16)
    {
        auto a = _mm_setzero_ps(), b = a, c = a, d = a;
        for (int i = 0; i < length; ++i)
        {
            const auto* x = samples + offset + i;
            const auto r = _mm_set1_ps (reference[i]);
            a = _mm_add_ps (a, _mm_mul_ps (r, _mm_loadu_ps (x)));
            b = _mm_add_ps (b, _mm_mul_ps (r, _mm_loadu_ps (x + 4)));
            c = _mm_add_ps (c, _mm_mul_ps (r, _mm_loadu_ps (x + 8)));
            d = _mm_add_ps (d, _mm_mul_ps (r, _mm_loadu_ps (x + 12)));
        }
        _mm_storeu_ps (dots + offset, a);
        _mm_storeu_ps (dots + offset + 4, b);
        _mm_storeu_ps (dots + offset + 8, c);
        _mm_storeu_ps (dots + offset + 12, d);
    }
   #endif
    for (; offset < count; ++offset)
    {
        float sum = 0;
        for (int i = 0; i < length; ++i) sum += samples[offset + i] * reference[i];
        dots[offset] = sum;
    }
   #endif
}

float distance (const Frame& a, const Frame& b)
{
    float timbre = 0;
    for (size_t i = 0; i < a.tone.size(); ++i)
        timbre += std::abs (a.tone[i] - b.tone[i]);
    return 0.9f * std::abs (a.level - b.level) + 0.65f * std::abs (a.attack - b.attack)
         + 0.23f * timbre * std::min (a.level, b.level);
}

template <class Vector>
auto& at (Vector& v, int i) { return v[std::clamp (i, 0, (int) v.size() - 1)]; }
}

Track analyse (const Audio& audio)
{
    if (audio.size() == 0) return {};
    const int count = (int) std::ceil (audio.size() * (double) fps / audio.rate);
    Track raw (count);
    // Difference bands follow vowel colour and sibilance across different pitches.
    float coef[3]{};
    for (int i = 0; i < 3; ++i)
        coef[i] = (float) (1 - std::exp (-2 * std::numbers::pi * (400 << i * 2) / audio.rate));
    for (const auto& channel : audio.channels)
    {
        float low[3]{};
        int pos = 0;
        for (int i = 0; i < count; ++i)
        {
            const int end = std::min (audio.size(), (int) std::round ((i + 1) * audio.rate / fps));
            auto& f = raw[i];
            for (; pos < end; ++pos)
            {
                const float x = channel[pos];
                f.peak = std::max (f.peak, std::abs (x));
                f.level += x * x;
                for (int j = 0; j < 3; ++j) low[j] += coef[j] * (x - low[j]);
                f.tone[0] += square (low[0]);
                f.tone[1] += square (low[1] - low[0]);
                f.tone[2] += square (low[2] - low[1]);
                f.tone[3] += square (x - low[2]);
            }
        }
    }

    std::vector<float> voiced;
    float peak = 0;
    for (auto& f : raw) peak = std::max (peak, f.level);
    for (auto& f : raw) if (f.level > std::max (1.e-9f, peak * 0.0001f)) voiced.push_back (f.level);
    if (voiced.empty()) return raw;
    auto q = voiced.begin() + voiced.size() * 4 / 5;
    std::nth_element (voiced.begin(), q, voiced.end());
    const float ref = *q;
    Track result (count);
    for (int i = 0; i < count; ++i)
    {
        auto& f = result[i];
        f.peak = raw[i].peak;
        for (int k = -2; k <= 2; ++k)
        {
            const auto& r = at (raw, i + k);
            const float weight = (3 - std::abs (k)) / 9.f;
            f.level += weight * r.level;
            for (int b = 0; b < 4; ++b) f.tone[b] += weight * r.tone[b];
        }
        for (auto& band : f.tone)
            band = unit (1 + 0.115f * std::log (0.00001f + band / (f.level + ref * 0.00001f)));
        f.level = unit (0.85f + 0.105f * std::log (0.00001f + f.level / ref));
    }
    for (int i = 0; i < count; ++i)
        result[i].attack = at (result, i + 2).level - at (result, i - 2).level;
    return result;
}

Map align (std::span<const Frame> guide, std::span<const Frame> backing, int rangeMs)
{
    const int n = (int) std::min (guide.size(), backing.size());
    const int radius = std::min (n / 2, std::clamp (rangeMs, 0, 500) * fps / 1000);
    if (radius == 0) return {};
    const int width = 2 * radius + 3;
    constexpr float inf = 1.e12f;
    std::vector<float> last (width, inf), older (last), row (last), cost (last), prevCost (last);
    std::vector<unsigned char> trace ((size_t) n * width);
    last[radius + 1] = 0;
    // The path can advance one or two steps in either take. Penalise changes
    // of speed and prefer nearby syllables when several matches sound alike.
    for (int i = 0; i < n; ++i)
    {
        std::fill (row.begin(), row.end(), inf);
        std::fill (cost.begin(), cost.end(), inf);
        for (int d = std::max (-i, -radius); d <= std::min (radius, n - 1 - i); ++d)
        {
            const int j = i + d, k = d + radius + 1;
            const auto& a = guide[i];
            const auto& b = backing[j];
            cost[k] = distance (a, b) + 0.022f * square ((float) d / radius)
                    + 0.00032f * std::abs (d) * (1 + 2 * (1 - std::max (a.level, b.level)));
            const float fast = last[k - 1] + 0.105f + 0.5f * (cost[k - 1] - cost[k]);
            const float slow = older[k + 1] + 0.105f + prevCost[k + 1];
            const float best = std::min ({last[k], fast, slow});
            row[k] = best + cost[k];
            trace[(size_t) i * width + k] = best == last[k] ? 0 : (best == fast ? 1 : 2);
        }
        older.swap (last);
        last.swap (row);
        prevCost.swap (cost);
    }
    Map path (n);
    int matched = 0;
    for (int i = n - 1, d = 0; i >= 0;)
    {
        if (guide[i].level > 0.2f && backing[i + d].level > 0.2f) ++matched;
        const auto step = trace[(size_t) i * width + d + radius + 1];
        path[i--] = (float) d;
        if (step == 1) --d;
        if (step == 2 && i >= 0)
        {
            path[i--] = d + 0.5f;
            ++d;
        }
    }
    if (matched < std::min (12, n / 4 + 1)) return {};
    Map smooth (n);
    for (int i = 0; i < n; ++i)
    {
        for (int j = -5; j <= 5; ++j) smooth[i] += at (path, i + j) * ((6 - std::abs (j)) / 36.f);
        smooth[i] = std::clamp (smooth[i], -0.5f * std::min (i, n - 1 - i), 0.5f * std::min (i, n - 1 - i));
    }
    return smooth;
}

Audio apply (const Audio& in, const Map& offsets, float strength)
{
    const int n = in.size();
    const int hop = (int) std::round (in.rate * 0.012);
    const int search = (int) std::round (in.rate * 0.009);
    if (offsets.empty() || strength <= 0 || n < hop * 3) return in;
    Audio out { in.rate, std::vector<std::vector<float>> (in.channels.size()) };
    for (auto& channel : out.channels) channel.resize (n);
    std::vector<float> fade (hop), dots (search * 2 + 1);
    for (int k = 0; k < hop; ++k)
        fade[k] = (float) (0.5 - 0.5 * std::cos (std::numbers::pi * k / hop));

    // A shared splice position keeps the channels phase-locked. Search for a
    // matching cycle only when continuing the current waveform would drift.
    int old = 0;
    for (int t = 0; t < n; t += hop)
    {
        const int length = std::min (hop, n - t);
        const double frame = (t + hop) * (double) fps / in.rate;
        const int i = (int) frame;
        const float delta = std::lerp (at (offsets, i), at (offsets, i + 1), (float) (frame - i));
        const int desired = (int) std::round (delta * strength * in.rate / fps);
        const int target = std::clamp (desired, -t, std::max (0, n - t - 2 * hop));
        int shift = old;
        float correlation = 1;
        if (n - t <= 2 * hop || t == 0 || (target == 0 && std::abs (old) < search / 5))
            shift = 0;
        else if (std::abs (target - old) > search / 5 || (target == 0 && old != 0))
        {
            const int lo = std::max (-t, target - search);
            const int hi = std::min (n - t - 2 * hop, target + search);
            const float* samples = in.channels.front().data() + t;
            float energy = 0;
            for (const auto& c : in.channels)
            {
                const float e = sumSquares (c.data() + t + old, hop);
                if (e > energy) { samples = c.data() + t; energy = e; }
            }
            shift = target;
            if (energy > 1.e-9f)
            {
                correlate (samples + lo, samples + old, dots.data(), hi - lo + 1, hop);
                double running = sumSquares (samples + lo, hop);
                float best = -10;
                for (int d = lo; d <= hi; ++d)
                {
                    const float corr = std::clamp (dots[d - lo] / std::sqrt (energy * std::max (1.e-10f, (float) running)), -1.f, 1.f);
                    const float score = corr - 0.52f * square ((float) (d - target) / search);
                    if (score > best) { best = score; shift = d; correlation = corr; }
                    running += (double) square (samples[d + hop]) - square (samples[d]);
                }
            }
        }
        for (size_t c = 0; c < in.channels.size(); ++c)
        {
            const auto* x = in.channels[c].data() + t;
            auto* y = out.channels[c].data() + t;
            if (old == shift) std::copy_n (x + shift, length, y);
            else for (int k = 0; k < length; ++k)
            {
                const float w = fade[k];
                const float gain = 1.f / std::sqrt (1 - 2 * w * (1 - w) * (1 - std::max (0.f, correlation)));
                const float mixed = gain * std::lerp (x[k + old], x[k + shift], w);
                const float limit = std::max ({1.f, std::abs (x[k + old]), std::abs (x[k + shift])});
                y[k] = std::clamp (mixed, -limit, limit);
            }
        }
        old = shift;
    }
    return out;
}
}
