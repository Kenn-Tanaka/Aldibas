#include "Clipboard.h"
#include "io/ResolutionMetadata.h"
#include <array>
#include <cstring>
#include <stdexcept>
#include <memory>

namespace aldibas {
namespace {
using Bytes = std::vector<BYTE>;
struct Clipboard {
    explicit Clipboard(HWND owner) {
        if (!OpenClipboard(owner)) throw std::runtime_error("クリップボードを使用中です。");
    }
    ~Clipboard() { CloseClipboard(); }
};
struct FreeBlock { void operator()(void* p) const { GlobalFree(p); } };
using Block = std::unique_ptr<void, FreeBlock>;
Block block(const Bytes& bytes) {
    Block result(GlobalAlloc(GMEM_MOVEABLE, bytes.size()));
    auto p = result ? GlobalLock(result.get()) : nullptr;
    if (!p) throw std::bad_alloc();
    memcpy(p, bytes.data(), bytes.size());
    GlobalUnlock(result.get());
    return result;
}
UINT pngFormat() {
    auto id = RegisterClipboardFormatW(L"PNG");
    if (!id) throw std::runtime_error("PNG形式を登録できません。");
    return id;
}
Bytes dib(const ImageBuffer& pixels, bool alpha,const std::optional<ImageResolution>& resolution) {
    const size_t stride = (size_t(pixels.width)*(alpha ? 4 : 3)+3)&~size_t(3);
    BITMAPV5HEADER h{};
    h.bV5Size = alpha ? sizeof(h) : sizeof(BITMAPINFOHEADER);
    h.bV5Width = pixels.width;
    h.bV5Height = pixels.height;
    h.bV5Planes = 1;
    h.bV5BitCount = alpha ? 32 : 24;
    h.bV5Compression = alpha ? BI_BITFIELDS : BI_RGB;
    h.bV5RedMask=0xff0000; h.bV5GreenMask=0xff00; h.bV5BlueMask=0xff; h.bV5AlphaMask=0xff000000;
    h.bV5CSType=LCS_sRGB;
    if (resolution) {
        h.bV5XPelsPerMeter=LONG(resolutionInteger(resolution->x,1/.0254,LONG_MAX));
        h.bV5YPelsPerMeter=LONG(resolutionInteger(resolution->y,1/.0254,LONG_MAX));
    }
    Bytes data(h.bV5Size+stride*pixels.height);
    memcpy(data.data(), &h, h.bV5Size);
    for (int y=0; y<pixels.height; ++y) {
        auto dst=data.data()+h.bV5Size+stride*(pixels.height-1-y);
        auto src=pixels.row(y);
        if (alpha) memcpy(dst,src,pixels.stride());
        else for (int x=0; x<pixels.width; ++x,src+=4,dst+=3)
            for (int c=0;c<3;++c) dst[c]=static_cast<BYTE>((src[c]*src[3]+255*(255-src[3])+127)/255);
    }
    return data;
}
PngImage parseDib(const Bytes& data) {
    BITMAPV5HEADER h{};
    if (data.size()<sizeof(BITMAPINFOHEADER)) throw std::runtime_error("DIBヘッダーが不正です。");
    memcpy(&h,data.data(),std::min(sizeof(h),data.size()));
    if ((h.bV5Size!=40 && h.bV5Size!=108 && h.bV5Size!=124) || h.bV5Size>data.size() ||
        h.bV5Width<=0 || !h.bV5Height || h.bV5Height==LONG_MIN || h.bV5Planes!=1 ||
        (h.bV5BitCount!=24 && h.bV5BitCount!=32) || (h.bV5Compression!=BI_RGB && h.bV5Compression!=BI_BITFIELDS))
        throw std::runtime_error("未対応のDIB形式です。");
    size_t offset=h.bV5Size+size_t(h.bV5ClrUsed)*4;
    bool alpha=false;
    if (h.bV5Compression==BI_BITFIELDS) {
        if (h.bV5Size==40) offset+=12;
        if (data.size()<52 || h.bV5BitCount!=32 || h.bV5RedMask!=0xff0000 ||
            h.bV5GreenMask!=0xff00 || h.bV5BlueMask!=255) throw std::runtime_error("未対応の色マスクです。");
        alpha=h.bV5Size>=108 && h.bV5AlphaMask==0xff000000;
    }
    if (h.bV5Size==124 && h.bV5ProfileSize) throw std::runtime_error("埋め込みプロファイル付きDIBは未対応です。");
    const int height=std::abs(h.bV5Height), bytes=h.bV5BitCount/8;
    size_t stride=(size_t(h.bV5Width)*bytes+3)&~size_t(3);
    if (offset>data.size() || stride>(data.size()-offset)/height) throw std::runtime_error("DIB画素が不足しています。");
    PngImage result{ImageBuffer(h.bV5Width,height,8),alpha,{}};
    result.resolution=imageResolution(h.bV5XPelsPerMeter*.0254,h.bV5YPelsPerMeter*.0254);
    for (int y=0;y<height;++y) {
        auto src=data.data()+offset+stride*(h.bV5Height<0 ? y : height-1-y);
        auto dst=result.buffer.row(y);
        for (int x=0;x<h.bV5Width;++x,src+=bytes,dst+=4) {
            memcpy(dst,src,3); dst[3]=alpha ? src[3] : 255;
        }
    }
    return result;
}
}

void copyImage(HWND owner,WicImageIO& io,const PngImage& image,Rect r,const SelectionMask& mask) {
    auto crop=copySelection(image,r,mask);
    r={0,0,crop.buffer.width,crop.buffer.height};
    ComPtr<IStream> stream;
    check(CreateStreamOnHGlobal(nullptr,TRUE,&stream),"PNGストリーム");
    io.encodePng(stream.Get(),crop);
    STATSTG stat{};
    check(stream->Stat(&stat,STATFLAG_NONAME),"PNGサイズ");
    if (stat.cbSize.QuadPart>MAXDWORD) throw std::length_error("PNGが大きすぎます。");
    Bytes png(stat.cbSize.LowPart);
    check(stream->Seek({},STREAM_SEEK_SET,nullptr),"PNG読み戻し");
    ULONG read{};
    check(stream->Read(png.data(),stat.cbSize.LowPart,&read),"PNG読み戻し");
    if (read!=png.size()) throw std::runtime_error("PNGが不足しています。");
    ImageBuffer rgb(r.width(),r.height(),8);
    auto preview=io.displayTile(crop,{0,0,r.width(),r.height()},false);
    check(preview->CopyPixels(nullptr,static_cast<UINT>(rgb.stride()),static_cast<UINT>(rgb.pixels.size()),rgb.pixels.data()),"sRGB変換");
    std::array<UINT,3> formats{pngFormat(),CF_DIBV5,CF_DIB};
    std::array<Block,3> payload{block(png),block(dib(rgb,true,crop.resolution)),block(dib(rgb,false,crop.resolution))};
    Clipboard clipboard(owner);
    if (!EmptyClipboard()) throw std::runtime_error("コピーできません。");
    for (size_t i=0;i<formats.size();++i) {
        if (!SetClipboardData(formats[i],payload[i].get())) throw std::runtime_error("画像形式を公開できません。");
        payload[i].release();
    }
}

PngImage pasteImage(HWND owner,WicImageIO& io) {
    const std::array<UINT,3> formats{pngFormat(),CF_DIBV5,CF_DIB};
    std::array<Bytes,3> inputs;
    {
        Clipboard clipboard(owner);
        for (size_t i=0;i<formats.size();++i) {
            if (!IsClipboardFormatAvailable(formats[i])) continue;
            auto handle=GetClipboardData(formats[i]);
            auto size=GlobalSize(handle);
            if (!size || size>2ull*1024*1024*1024) continue;
            inputs[i].resize(size);
            auto ptr=GlobalLock(handle);
            if (!ptr) { inputs[i].clear(); continue; }
            memcpy(inputs[i].data(),ptr,size);
            GlobalUnlock(handle);
        }
    }
    return detail::decodeClipboardImages(io,inputs);
}

PngImage detail::decodeClipboardImages(WicImageIO& io,const std::array<std::vector<BYTE>,3>& inputs) {
    for (size_t i=0;i<inputs.size();++i) {
        if (inputs[i].empty()) continue;
        try {
            if (i) return parseDib(inputs[i]);
            auto data=block(inputs[i]);
            ComPtr<IStream> stream;
            check(CreateStreamOnHGlobal(data.get(),TRUE,&stream),"PNGストリーム");
            data.release();
            return io.decode(stream.Get());
        } catch (const std::runtime_error&) { /* Try the next advertised format. */ }
          catch (const std::length_error&) { /* Decoded image exceeds the size budget. */ }
    }
    throw std::runtime_error("貼り付け可能な画像がありません。");
}
}
