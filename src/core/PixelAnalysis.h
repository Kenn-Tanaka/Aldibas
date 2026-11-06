#pragma once
#include "Histogram.h"

namespace aldibas {
enum class DisplayChannel { Normal, R, G, B, H, L, S, Y, Cb, Cr };
struct PixelSample {
    std::array<uint16_t,4> rgba{};
    std::array<double,9> components{}; // R,G,B,H,L,S,Y,Cb,Cr in [0,1].
};
double luminance(double r,double g,double b);
uint16_t quantizeComponent(double value,int depth);
PixelSample inspectPixel(const PngImage& image,int x,int y);
PngImage channelTile(const PngImage& image,DisplayChannel channel,Rect region);
class ImageHistogram {
public:
    explicit ImageHistogram(const ImageBuffer& image);
    void advance(const ImageBuffer& image,size_t budget);
    Counts channel(int selection) const; // 0 RGB sum, 1 R, 2 G, 3 B, 4 Y.
    bool complete() const {return processed==pixels;}
    int depth;
    size_t processed{},pixels;
    std::array<Counts,4> counts;
private:
    int width_,height_;
};
}
