#include "WicImageIO.h"
#include "ResolutionMetadata.h"
#include <webp/decode.h>
#include <webp/demux.h>
#include <webp/encode.h>
#include <webp/mux.h>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <limits>
#include <memory>
#include <span>
#include <stdexcept>

namespace aldibas {
#ifdef ALDIBAS_TEST_WEBP_IO
// Only the fault-injection test target supplies this function; absent in the app.
void testWebPOutput(std::ofstream& file,int stage);
#endif
namespace {
constexpr std::size_t MaxMetadataBytes = 64ull * 1024 * 1024;

std::vector<BYTE> readFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) throw std::runtime_error("WebP画像を開けません。");
    const auto length = file.tellg();
    if (length <= 0 || static_cast<std::uint64_t>(length) > std::numeric_limits<std::size_t>::max())
        throw std::runtime_error("WebPファイルのサイズが不正です。");
    std::vector<BYTE> bytes(static_cast<std::size_t>(length));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        throw std::runtime_error("WebPファイルを読み取れません。");
    return bytes;
}

unsigned read16(std::span<const BYTE> data, std::size_t pos, bool little) {
    if (pos > data.size() || data.size() - pos < 2) throw std::runtime_error("WebPのExif情報が不正です。");
    return little ? unsigned(data[pos]) | (unsigned(data[pos + 1]) << 8)
                  : (unsigned(data[pos]) << 8) | unsigned(data[pos + 1]);
}

std::uint32_t read32(std::span<const BYTE> data, std::size_t pos, bool little) {
    if (pos > data.size() || data.size() - pos < 4) throw std::runtime_error("WebPのExif情報が不正です。");
    return little ? std::uint32_t(data[pos]) | (std::uint32_t(data[pos + 1]) << 8) |
                        (std::uint32_t(data[pos + 2]) << 16) | (std::uint32_t(data[pos + 3]) << 24)
                  : (std::uint32_t(data[pos]) << 24) | (std::uint32_t(data[pos + 1]) << 16) |
                        (std::uint32_t(data[pos + 2]) << 8) | std::uint32_t(data[pos + 3]);
}

unsigned webpOrientation(std::span<const BYTE> exif) {
    constexpr BYTE prefix[]{'E','x','i','f',0,0};
    if (exif.size() >= sizeof(prefix) && std::equal(std::begin(prefix), std::end(prefix), exif.begin()))
        exif=exif.subspan(sizeof(prefix));
    if (exif.size()<8) return 1;
    const bool little=exif[0]=='I' && exif[1]=='I';
    if ((!little && !(exif[0]=='M' && exif[1]=='M')) || read16(exif,2,little)!=42) return 1;
    const auto offset=read32(exif,4,little);
    if (offset>exif.size() || exif.size()-offset<2) throw std::runtime_error("WebPのExif情報が不正です。");
    const auto count=read16(exif,offset,little);
    if (count>(exif.size()-offset-2)/12) throw std::runtime_error("WebPのExif情報が不正です。");
    for (unsigned i=0;i<count;++i) {
        const auto entry=std::size_t(offset)+2+std::size_t(i)*12;
        if (read16(exif,entry,little)!=0x0112) continue;
        if (read16(exif,entry+2,little)!=3 || read32(exif,entry+4,little)<1)
            throw std::runtime_error("WebPのExif Orientationが不正です。");
        const auto value=read16(exif,entry+8,little);
        if (value<1 || value>8) return 1;
        return value;
    }
    return 1;
}

void normalizeOrientation(ImageBuffer& source, unsigned value) {
    if (value==1) return;
    const bool swap=value>=5;
    ImageBuffer output(swap ? source.height : source.width, swap ? source.width : source.height, source.depth);
    for (int y=0;y<output.height;++y) for (int x=0;x<output.width;++x) {
        int sx=x,sy=y;
        switch (value) {
        case 2: sx=source.width-1-x; break;
        case 3: sx=source.width-1-x; sy=source.height-1-y; break;
        case 4: sy=source.height-1-y; break;
        case 5: sx=y; sy=x; break;
        case 6: sx=y; sy=source.height-1-x; break;
        case 7: sx=source.width-1-y; sy=source.height-1-x; break;
        case 8: sx=source.width-1-y; sy=x; break;
        }
        std::memcpy(output.row(y)+std::size_t(x)*source.pixelBytes(),
                    source.row(sy)+std::size_t(sx)*source.pixelBytes(),source.pixelBytes());
    }
    source=std::move(output);
}

std::vector<BYTE> chunk(WebPDemuxer* demux, const char name[4]) {
    WebPChunkIterator iterator{};
    if (!WebPDemuxGetChunk(demux,name,1,&iterator)) return {};
    struct Release { WebPChunkIterator* value; ~Release(){ WebPDemuxReleaseChunkIterator(value); } } release{&iterator};
    if (iterator.chunk.bytes==nullptr || iterator.chunk.size>MaxMetadataBytes)
        throw std::runtime_error("WebPのメタデータが大きすぎます。");
    return {iterator.chunk.bytes,iterator.chunk.bytes+iterator.chunk.size};
}
}

PngImage decodeWebP(const std::filesystem::path& path) {
    auto bytes=readFile(path);
    int width{},height{};
    if (!WebPGetInfo(bytes.data(),bytes.size(),&width,&height) || width<=0 || height<=0)
        throw std::runtime_error("WebP画像を読み取れません。");
    WebPData data{bytes.data(),bytes.size()};
    std::unique_ptr<WebPDemuxer,decltype(&WebPDemuxDelete)> demux(WebPDemux(&data),WebPDemuxDelete);
    if (!demux) throw std::runtime_error("WebPコンテナを読み取れません。");
    const auto flags=WebPDemuxGetI(demux.get(),WEBP_FF_FORMAT_FLAGS);
    if (flags&ANIMATION_FLAG) throw std::runtime_error("アニメーションWebPの編集には対応していません。");
    const bool alpha=(flags&ALPHA_FLAG)!=0;
    if (width>INT_MAX/4) throw std::length_error("WebP画像が大きすぎます。");
    PngImage image{ImageBuffer(width,height,8),alpha,{}};
    if (!WebPDecodeRGBAInto(bytes.data(),bytes.size(),image.buffer.pixels.data(),image.buffer.pixels.size(),width*4))
        throw std::runtime_error("WebP画素を展開できません。");
    for (std::size_t p=0;p<image.buffer.pixels.size();p+=4)
        std::swap(image.buffer.pixels[p],image.buffer.pixels[p+2]);
    image.icc=chunk(demux.get(),"ICCP");
    if (!image.icc.empty() && (image.icc.size()<128 || std::memcmp(image.icc.data()+16,"RGB ",4)!=0))
        throw std::runtime_error("RGB以外の埋め込みICCには対応していません。");
    auto exif=chunk(demux.get(),"EXIF");
    image.resolution=exifResolution(exif);
    const auto orientation=webpOrientation(exif);
    normalizeOrientation(image.buffer,orientation);
    if (orientation>=5 && image.resolution) std::swap(image.resolution->x,image.resolution->y);
    return image;
}

void encodeWebP(const std::filesystem::path& path,const PngImage& image,const WebPOptions& options) {
    if (options.quality<0 || options.quality>100 || options.method<0 || options.method>6)
        throw std::invalid_argument("WebP保存設定が不正です。");
    if (image.buffer.width<=0 || image.buffer.height<=0)
        throw std::invalid_argument("画像サイズが不正です。");
    WebPConfig config{};
    if (!WebPConfigInit(&config)) throw std::runtime_error("WebP設定を初期化できません。");
    config.quality=float(options.quality);
    config.method=options.method;
    config.lossless=options.lossless ? 1 : 0;
    config.exact=1;
    if (!WebPValidateConfig(&config)) throw std::runtime_error("WebP設定がサポートされていません。");

    WebPPicture picture{};
    if (!WebPPictureInit(&picture)) throw std::runtime_error("WebP画像を初期化できません。");
    struct FreePicture { WebPPicture* value; ~FreePicture(){ WebPPictureFree(value); } } freePicture{&picture};
    picture.width=image.buffer.width;
    picture.height=image.buffer.height;
    picture.use_argb=1;
    WebPMemoryWriter writer{};
    WebPMemoryWriterInit(&writer);
    struct FreeWriter { WebPMemoryWriter* value; ~FreeWriter(){ WebPMemoryWriterClear(value); } } freeWriter{&writer};
    picture.writer=WebPMemoryWrite;
    picture.custom_ptr=&writer;
    std::vector<BYTE> converted;
    const BYTE* input=image.buffer.pixels.data();
    int stride=int(image.buffer.stride());
    if (image.buffer.depth==16 || !image.hasAlpha) {
        converted.resize(std::size_t(image.buffer.width)*image.buffer.height*4);
        const int unit=image.buffer.depth/8;
        for (int y=0;y<image.buffer.height;++y) for (int x=0;x<image.buffer.width;++x) {
            const auto* src=image.buffer.row(y)+std::size_t(x)*image.buffer.pixelBytes();
            auto* dst=converted.data()+(std::size_t(y)*image.buffer.width+x)*4;
            dst[0]=src[unit==1 ? 0 : 1]; dst[1]=src[unit==1 ? 1 : 3]; dst[2]=src[unit==1 ? 2 : 5];
            dst[3]=image.hasAlpha ? src[unit==1 ? 3 : 7] : 255;
        }
        input=converted.data();
        stride=image.buffer.width*4;
    }
    if (!WebPPictureImportBGRA(&picture,input,stride))
        throw std::runtime_error("WebP用画素を準備できません。");
    if (!WebPEncode(&config,&picture) || writer.size==0)
        throw std::runtime_error("WebP画像を圧縮できません。");

    WebPData encoded{writer.mem,writer.size};
    std::unique_ptr<WebPMux,decltype(&WebPMuxDelete)> mux(WebPMuxCreate(&encoded,1),WebPMuxDelete);
    if (!mux) throw std::runtime_error("WebP保存データを構成できません。");
    if (!image.icc.empty()) {
        if (image.icc.size()>MaxMetadataBytes) throw std::length_error("ICCが大きすぎます。");
        WebPData profile{image.icc.data(),image.icc.size()};
        if (WebPMuxSetChunk(mux.get(),"ICCP",&profile,1)!=WEBP_MUX_OK)
            throw std::runtime_error("WebPへICCを設定できません。");
    }
    if (image.resolution) {
        const auto exif=resolutionExif(*image.resolution);
        WebPData metadata{exif.data(),exif.size()};
        if (WebPMuxSetChunk(mux.get(),"EXIF",&metadata,1)!=WEBP_MUX_OK)
            throw std::runtime_error("WebPへ印刷解像度を設定できません。");
    }
    WebPData result{};
    if (WebPMuxAssemble(mux.get(),&result)!=WEBP_MUX_OK || !result.bytes)
        throw std::runtime_error("WebPファイルを生成できません。");
    struct FreeData { WebPData* value; ~FreeData(){ WebPDataClear(value); } } freeData{&result};
    std::ofstream file(path,std::ios::binary|std::ios::trunc);
    if (!file) throw std::runtime_error("WebP保存先を開けません。");
    file.write(reinterpret_cast<const char*>(result.bytes),static_cast<std::streamsize>(result.size));
#ifdef ALDIBAS_TEST_WEBP_IO
    testWebPOutput(file,0);
#endif
    if (!file)
        throw std::runtime_error("WebPファイルを書き込めません。");
    file.flush();
#ifdef ALDIBAS_TEST_WEBP_IO
    testWebPOutput(file,1);
#endif
    if (!file) throw std::runtime_error("WebPファイルの書き込みを完了できません。");
    file.close();
#ifdef ALDIBAS_TEST_WEBP_IO
    testWebPOutput(file,2);
#endif
    if (!file) throw std::runtime_error("WebPファイルを閉じられません。");
}
}
