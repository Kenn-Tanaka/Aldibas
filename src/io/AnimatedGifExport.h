#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <stop_token>

namespace aldibas {
struct AnimatedGifOptions {
    int64_t start{}, end{}; // 100 ns ticks; end is exclusive.
    int width{}, fps{12}, colors{128}, dither{60};
    bool loop{true};
};
void exportAnimatedGif(const std::filesystem::path& source,const std::filesystem::path& destination,
    const AnimatedGifOptions&,const std::function<void(int,int)>& progress={},std::stop_token stop={});
struct AnimatedPngOptions {
    static constexpr uint64_t MaxOutputBytes=2ull*1024*1024*1024;
    int64_t start{}, end{};
    int width{}, fps{12};
    bool loop{true};
    uint64_t maximumBytes{MaxOutputBytes};
};
void exportAnimatedPng(const std::filesystem::path& source,const std::filesystem::path& destination,
    const AnimatedPngOptions&,const std::function<void(int,int)>& progress={},std::stop_token stop={});
}
