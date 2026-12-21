#pragma once
#include <array>
#include <span>
#include <vector>

namespace timing
{
constexpr int fps = 200;
struct Audio
{
    double rate = 48000;
    std::vector<std::vector<float>> channels;
    int size() const { return channels.empty() ? 0 : (int) channels.front().size(); }
};

struct Frame
{
    float level{}, attack{}, peak{};
    std::array<float, 4> tone{};
};
using Track = std::vector<Frame>;
// For each output frame, the offset into the original recording in frames.
using Map = std::vector<float>;
Track analyse (const Audio&);
Map align (std::span<const Frame> guide, std::span<const Frame> backing, int rangeMs);
Audio apply (const Audio&, const Map&, float strength);
}
