#pragma once
#include "core/ImageDocument.h"
#include <filesystem>
#include <memory>
#include <stop_token>

namespace aldibas {
inline constexpr int64_t VideoSecond=10000000;
struct VideoFrame {
    PngImage image;
    int64_t time{}, duration{};
};
// The caller creates, uses and destroys the reader in the same COM apartment.
class VideoReader {
public:
    virtual ~VideoReader()=default;
    virtual int64_t duration() const=0;
    virtual std::optional<unsigned> repeats() const { return 0; }
    virtual std::optional<VideoFrame> next(std::stop_token stop)=0;
    virtual void seek(int64_t time)=0;
};
std::unique_ptr<VideoReader> openVideo(const std::filesystem::path& path);
std::optional<VideoFrame> readVideoAt(VideoReader&,int64_t time,std::stop_token stop={});
}
