#include "core/PaletteQuantizer.h"
#include "core/BackgroundJob.h"
#include "WicImageIO.h"
#include "SaveOutput.h"
#include "ResolutionMetadata.h"
#include "ProcessMemory.h"
#include "OwnedTemporaryFile.h"
#include "HandleStream.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <fstream>
#include <stdexcept>

namespace aldibas {
void check(HRESULT hr, const char* operation) {
    if (FAILED(hr)) throw std::runtime_error(std::format("{} (0x{:08X})", operation, static_cast<unsigned>(hr)));
}

IWICImagingFactory* WicImageIO::factory() {
    if (!factory_)
        check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                               IID_PPV_ARGS(factory_.GetAddressOf())), "WICを初期化できません。");
    return factory_.Get();
}

namespace {
void readExact(IStream* stream, void* buffer, ULONG size) {
    ULONG read{};
    check(stream->Read(buffer, size, &read), "PNGを読み取れません。");
    if (read != size) throw std::runtime_error("PNGのデータが途切れています。");
}

struct PngHeader { int depth; bool alpha; bool icc; bool gray; int grayKey{-1}; bool indexed{}; std::optional<ImageResolution> resolution; };
PngHeader inspect(IStream* stream) {
    ULARGE_INTEGER size{};
    check(stream->Seek({}, STREAM_SEEK_END, &size), "PNGのサイズを取得できません。");
    check(stream->Seek({}, STREAM_SEEK_SET, nullptr), "PNGを読み直せません。");
    BYTE header[33];
    readExact(stream, header, sizeof header);
    constexpr BYTE signature[]{137,80,78,71,13,10,26,10,0,0,0,13,'I','H','D','R'};
    if (std::memcmp(header, signature, sizeof signature) != 0)
        throw std::runtime_error("PNG画像を選んでください。");
    const bool gray = header[25] == 0 || header[25] == 4;
    PngHeader info{std::max(8,int(header[24])), header[25] == 6 || header[25] == 4, false, gray};
    info.indexed=header[25]==3;
    auto remaining=size.QuadPart>=sizeof(header)?size.QuadPart-sizeof(header):0;
    bool hasData=false;
    for (;;) {
        if (remaining<12) throw std::runtime_error("PNGのデータが途切れています。");
        BYTE chunk[8];
        readExact(stream, chunk, sizeof chunk);
        const auto* type = chunk + 4;
        const DWORD length=(DWORD(chunk[0])<<24)|(DWORD(chunk[1])<<16)|(DWORD(chunk[2])<<8)|chunk[3];
        if (length>remaining-12) throw std::runtime_error("PNGのデータが途切れています。");
        remaining-=12ull+length;
        if (std::memcmp(type, "IDAT", 4) == 0) hasData=true;
        if (std::memcmp(type, "IEND", 4) == 0) {
            if (!hasData || length!=0) throw std::runtime_error("PNGの終端が不正です。");
            break;
        }
        if (std::memcmp(type, "acTL", 4) == 0)
            throw std::runtime_error("アニメーションPNGの編集には対応していません。");
        if (std::memcmp(type, "tRNS", 4) == 0) info.alpha = true;
        if (std::memcmp(type, "iCCP", 4) == 0) info.icc = true;
        LARGE_INTEGER distance{};
        distance.QuadPart = 4ll + length;
        if (std::memcmp(type,"pHYs",4)==0 && length==9) {
            BYTE density[9];readExact(stream,density,9);
            auto number=[&](int p) {return (DWORD(density[p])<<24)|(DWORD(density[p+1])<<16)|(DWORD(density[p+2])<<8)|density[p+3];};
            if (density[8]==1) info.resolution=imageResolution(number(0)*.0254,number(4)*.0254);
            distance.QuadPart-=9;
        }
        if (gray && std::memcmp(type,"tRNS",4)==0) {
            if (distance.QuadPart != 6 || header[25]!=0) throw std::runtime_error("グレーPNGの透明色が不正です。");
            BYTE key[2];
            readExact(stream,key,2);
            info.grayKey=(int(key[0])<<8)|key[1];
            distance.QuadPart-=2;
        }
        check(stream->Seek(distance, STREAM_SEEK_CUR, nullptr), "PNGのチャンクが不正です。");
    }
    // Every PNG input uses this validation, independent of file/clipboard origin.
    const int bits=header[24],color=header[25];
    const bool valid=(color==0 && (bits==1 || bits==2 || bits==4 || bits==8 || bits==16)) ||
        (color==3 && (bits==1 || bits==2 || bits==4 || bits==8)) ||
        ((color==2 || color==4 || color==6) && (bits==8 || bits==16));
    if (!valid) throw std::runtime_error("PNGのビット深度または色形式が不正です。");
    if (info.grayKey>=0 && unsigned(info.grayKey)>((1u<<bits)-1))
        throw std::runtime_error("グレーPNGの透明色が不正です。");
    if (info.grayKey>=0 && bits<8) info.grayKey=info.grayKey*255/((1<<bits)-1);
    check(stream->Seek({}, STREAM_SEEK_SET, nullptr), "PNGを読み直せません。");
    return info;
}

ComPtr<IWICColorContext> colorContext(IWICImagingFactory* factory, const std::vector<BYTE>& icc) {
    ComPtr<IWICColorContext> context;
    check(factory->CreateColorContext(&context), "色プロファイルを作成できません。");
    check(context->InitializeFromMemory(icc.data(), static_cast<UINT>(icc.size())), "ICCが不正です。");
    return context;
}

unsigned orientation(IWICBitmapFrameDecode* frame, bool jpeg) {
    ComPtr<IWICMetadataQueryReader> metadata;
    HRESULT hr=frame->GetMetadataQueryReader(&metadata);
    if (hr==WINCODEC_ERR_UNSUPPORTEDOPERATION) return 1;
    check(hr,"画像の向きを取得できません。");
    PROPVARIANT value{};
    hr=metadata->GetMetadataByName(jpeg ? L"/app1/ifd/{ushort=274}" : L"/ifd/{ushort=274}",&value);
    unsigned result=1;
    if (SUCCEEDED(hr) && value.vt==VT_UI2 && value.uiVal>=1 && value.uiVal<=8)
        result=value.uiVal;
    PropVariantClear(&value);
    if (hr!=WINCODEC_ERR_PROPERTYNOTFOUND && hr!=WINCODEC_ERR_PROPERTYNOTSUPPORTED)
        check(hr,"画像の向きが不正です。");
    return result;
}

std::optional<ImageResolution> metadataResolution(IWICBitmapFrameDecode* frame,bool jpeg) {
    ComPtr<IWICMetadataQueryReader> reader;
    if (FAILED(frame->GetMetadataQueryReader(&reader))) return {};
    auto number=[&](const std::wstring& path)->double {
        PROPVARIANT v{};const auto hr=reader->GetMetadataByName(path.c_str(),&v);
        double result{};
        if (SUCCEEDED(hr)) {
            if (v.vt==VT_UI2) result=v.uiVal;
            else if (v.vt==VT_UI1) result=v.bVal;
            // Native TIFF/JPEG query readers expose numerator in LowPart.
            // Checked against independently generated asymmetric rational fixtures.
            else if (v.vt==VT_UI8) {const auto d=v.uhVal.HighPart;if(d)result=double(v.uhVal.LowPart)/d;}
        }
        PropVariantClear(&v);return result;
    };
    const std::wstring prefix=jpeg?L"/app1/ifd/":L"/ifd/";
    const auto unit=number(prefix+L"{ushort=296}");
    if (unit==2 || unit==3) {
        const auto factor=unit==3?2.54:1.;
        if (auto value=imageResolution(number(prefix+L"{ushort=282}")*factor,number(prefix+L"{ushort=283}")*factor)) return value;
    }
    if (jpeg) {
        const auto jfif=number(L"/app0/{ushort=1}");
        if (jfif==1 || jfif==2) {
            const auto factor=jfif==2?2.54:1.;
            return imageResolution(number(L"/app0/{ushort=2}")*factor,number(L"/app0/{ushort=3}")*factor);
        }
    }
    return {};
}

void setResolution(IWICBitmapFrameEncode* frame,const PngImage& image) {
    if (image.resolution) {
        const auto d=*image.resolution;
        if (!imageResolution(d.x,d.y)) throw std::runtime_error("印刷解像度が不正です。");
        check(frame->SetResolution(d.x,d.y),"印刷解像度を設定できません。");
    }
}

void unknownTiffResolution(IStream* stream) {
    // WIC writes default density at Commit, overriding the query writer's unit.
    // Mark that unit as relative in the completed, still-unpublished temp file.
    auto seek=[&](std::uint64_t p) {LARGE_INTEGER offset{};offset.QuadPart=p;check(stream->Seek(offset,STREAM_SEEK_SET,nullptr),"TIFF情報へ移動できません。");};
    BYTE header[8]{};seek(0);readExact(stream,header,8);
    const bool little=header[0]=='I' && header[1]=='I';
    if (!little && !(header[0]=='M' && header[1]=='M')) throw std::runtime_error("TIFFの出力ヘッダーが不正です。");
    auto number=[&](const BYTE* p,int n) {std::uint32_t v{};for(int i=0;i<n;++i)v|=std::uint32_t(p[i])<<(8*(little?i:n-1-i));return v;};
    if (number(header+2,2)!=42) throw std::runtime_error("TIFFの出力形式が不正です。");
    const auto offset=number(header+4,4);seek(offset);
    BYTE count[2]{};readExact(stream,count,2);
    for (unsigned i=0;i<number(count,2);++i) {
        BYTE entry[12]{};readExact(stream,entry,12);
        if (number(entry,2)!=296) continue;
        if (number(entry+2,2)!=3 || number(entry+4,4)!=1) throw std::runtime_error("TIFFの出力単位が不正です。");
        seek(std::uint64_t(offset)+2+12ull*i+8);
        BYTE unit[2]{BYTE(little?1:0),BYTE(little?0:1)};ULONG written{};
        check(stream->Write(unit,2,&written),"TIFFの単位を書き込めません。");
        if (written!=2) throw std::runtime_error("TIFFの単位を書き込めません。");
        return;
    }
}

bool paletteHasTransparency(IWICImagingFactory* factory, IWICBitmapFrameDecode* frame) {
    ComPtr<IWICPalette> palette;
    check(factory->CreatePalette(&palette),"カラーパレットを作成できません。");
    HRESULT hr=frame->CopyPalette(palette.Get());
    if (hr==WINCODEC_ERR_PALETTEUNAVAILABLE || hr==WINCODEC_ERR_UNSUPPORTEDOPERATION) return true;
    check(hr,"カラーパレットを読み取れません。");
    UINT count{};
    check(palette->GetColorCount(&count),"パレットの色数を取得できません。");
    std::vector<WICColor> colors(count);
    if (count) check(palette->GetColors(count,colors.data(),&count),"パレットの色を取得できません。");
    return std::any_of(colors.begin(),colors.end(),[](WICColor color){ return (color>>24)!=255; });
}

void normalizeOrientation(ImageBuffer& source, unsigned value) {
    if (value==1) return;
    const bool swapDimensions=value>=5;
    ImageBuffer output(swapDimensions ? source.height : source.width,
                       swapDimensions ? source.width : source.height,source.depth);
    for (int y=0;y<output.height;++y) {
        for (int x=0;x<output.width;++x) {
            int sx=x, sy=y;
            switch (value) {
            case 2: sx=source.width-1-x; break;
            case 3: sx=source.width-1-x; sy=source.height-1-y; break;
            case 4: sy=source.height-1-y; break;
            case 5: sx=y; sy=x; break;
            case 6: sx=y; sy=source.height-1-x; break;
            case 7: sx=source.width-1-y; sy=source.height-1-x; break;
            case 8: sx=source.width-1-y; sy=x; break;
            }
            std::memcpy(output.row(y)+size_t(x)*source.pixelBytes(),
                        source.row(sy)+size_t(sx)*source.pixelBytes(),source.pixelBytes());
        }
    }
    source=std::move(output);
}

} // namespace
bool isTiffPath(const std::filesystem::path& path) {
    auto ext=path.extension().wstring();
    return !_wcsicmp(ext.c_str(),L".tif") || !_wcsicmp(ext.c_str(),L".tiff");
}
bool isWebPPath(const std::filesystem::path& path) {
    auto ext=path.extension().wstring();
    return !_wcsicmp(ext.c_str(),L".webp");
}
bool isAvifPath(const std::filesystem::path& path) {
    auto ext=path.extension().wstring();
    return !_wcsicmp(ext.c_str(),L".avif");
}
void WicImageIO::encodePng(IStream* stream, const PngImage& image, bool interlaced) {
    encodeRaster(stream,image,interlaced,false,1);
}
void WicImageIO::encodeRaster(IStream* stream, const PngImage& image, bool interlaced, bool tiff, int compression,int requestedDepth) {
    auto* f = factory();
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    check(f->CreateEncoder(tiff ? GUID_ContainerFormatTiff : GUID_ContainerFormatPng, nullptr, &encoder), "PNGエンコーダを作成できません。");
    check(encoder->Initialize(stream, WICBitmapEncoderNoCache), "PNGエンコーダを初期化できません。");
    ComPtr<IPropertyBag2> options;
    check(encoder->CreateNewFrame(&frame, &options), "PNGフレームを作成できません。");
    if (tiff) {
        if (compression<0 || compression>2) throw std::invalid_argument("TIFF圧縮設定が不正です。");
        wchar_t name[]=L"TiffCompressionMethod";
        PROPBAG2 property{}; property.pstrName=name;
        VARIANT value{}; value.vt=VT_UI1;
        const BYTE methods[]{WICTiffCompressionNone,WICTiffCompressionLZW,WICTiffCompressionZIP};
        value.bVal=methods[compression];
        check(options->Write(1,&property,&value),"TIFF圧縮を設定できません。");
    }
    if (interlaced && !tiff) {
        wchar_t name[]=L"InterlaceOption";
        PROPBAG2 property{};
        property.pstrName=name;
        VARIANT value{};
        value.vt=VT_BOOL;
        value.boolVal=VARIANT_TRUE;
        check(options->Write(1,&property,&value),"Adam7を設定できません。");
    }
    check(frame->Initialize(options.Get()), "PNGフレームを初期化できません。");
    const auto& src = image.buffer;
    if (src.depth != 8 && src.depth != 16) throw std::invalid_argument("画像の編集深度が不正です。");
    if (requestedDepth != 0 && requestedDepth != 8 && requestedDepth != 16)
        throw std::invalid_argument("保存時のビット深度は8bitまたは16bitを指定してください。");
    const int outputDepth = requestedDepth ? requestedDepth : src.depth;
    check(frame->SetSize(src.width, src.height), "画像サイズを設定できません。");
    if (!tiff && image.resolution) {
        resolutionInteger(image.resolution->x,1/.0254,UINT32_MAX);
        resolutionInteger(image.resolution->y,1/.0254,UINT32_MAX);
    }
    setResolution(frame.Get(),image);
    const auto required = outputDepth == 16
        ? (image.hasAlpha ? GUID_WICPixelFormat64bppRGBA : GUID_WICPixelFormat48bppRGB)
        : (image.hasAlpha ? GUID_WICPixelFormat32bppBGRA : GUID_WICPixelFormat24bppBGR);
    auto accepted = required;
    check(frame->SetPixelFormat(&accepted), "PNGの画素形式を設定できません。");
    if (accepted != required) throw std::runtime_error("元のビット深度または透過を保持できません。");
    if (!image.icc.empty()) {
        auto context = colorContext(f, image.icc);
        IWICColorContext* profile = context.Get();
        check(frame->SetColorContexts(1, &profile), "ICCを埋め込めません。");
    }
    const int channels = image.hasAlpha ? 4 : 3;
    const std::uint64_t stride64=std::uint64_t(src.width)*channels*(outputDepth/8);
    if (stride64>UINT_MAX) throw std::length_error("画像の行データが大きすぎます。");
    const UINT stride=UINT(stride64);
    std::vector<BYTE> row(stride);
    for (int y = 0; y < src.height; ++y) {
        const BYTE* input = src.row(y);
        BYTE* output=row.data();
        if(outputDepth==8&&src.depth==8&&image.hasAlpha) output=const_cast<BYTE*>(input);
        else if(outputDepth==8&&src.depth==8) {
            for (int x = 0; x < src.width; ++x)
                std::memcpy(row.data()+std::size_t(x)*3,input+std::size_t(x)*4,3);
        } else {
            const int sourceUnit=src.depth/8,outputUnit=outputDepth/8;
            for(int x=0;x<src.width;++x) {
                const BYTE* in=input+std::size_t(x)*4*sourceUnit;
                BYTE* out=row.data()+std::size_t(x)*channels*outputUnit;
                std::uint16_t bgra[4]{};
                for(int c=0;c<4;++c) {
                    if(src.depth==8) bgra[c]=std::uint16_t(in[c])*257;
                    else std::memcpy(&bgra[c],in+2*c,2);
                }
                const int order[4]{outputDepth==16?2:0,1,outputDepth==16?0:2,3};
                for(int c=0;c<channels;++c) {
                    const auto sample=bgra[order[c]];
                    if(outputDepth==16) std::memcpy(out+2*c,&sample,2);
                    else out[c]=BYTE((std::uint32_t(sample)+128)/257);
                }
            }
        }
        check(frame->WritePixels(1, stride, stride, output), "PNG画素を書き込めません。");
    }
    check(frame->Commit(), "PNGフレームを確定できません。");
    check(encoder->Commit(), "PNGファイルを確定できません。");
    if (tiff && !image.resolution) unknownTiffResolution(stream);
    check(stream->Commit(STGC_DEFAULT), "PNGの書き込みに失敗しました。");
}

PngImage WicImageIO::load(const std::filesystem::path& path) {
    InputMemoryScope memory(checkProcessInputMemory);
    if (isWebPPath(path)) return decodeWebP(path);
    if (isAvifPath(path)) return decodeAvif(path);
    auto* f = factory();
    ComPtr<IWICStream> stream;

    check(f->CreateStream(&stream), "画像ストリームを作成できません。");
    check(stream->InitializeFromFilename(path.c_str(), GENERIC_READ), "画像を開けません。");
    return loadRasterStream(stream.Get(),path);
}

PngImage WicImageIO::loadJpegHandle(HANDLE handle) {
    ComPtr<IStream> stream;
    check(createHandleStream(handle,&stream),"プレビューを開けません。");
    check(stream->Seek({},STREAM_SEEK_SET,nullptr),"プレビューを読み直せません。");
    return loadRasterStream(stream.Get(),L"preview.jpg");
}

PngImage WicImageIO::loadRasterStream(IStream* stream,const std::filesystem::path& path) {
    InputMemoryScope memory(checkProcessInputMemory);
    auto* f=factory();
    const auto ext=path.extension().wstring();
    bool bmp=_wcsicmp(ext.c_str(),L".bmp")==0;
    bool jpeg=_wcsicmp(ext.c_str(),L".jpg")==0 || _wcsicmp(ext.c_str(),L".jpeg")==0;
    bool tiff=isTiffPath(path);
    bool gif=_wcsicmp(ext.c_str(),L".gif")==0;
    if (!bmp && !jpeg && !tiff && !gif) return decode(stream);

    std::optional<ImageResolution> bmpResolution;
    if (bmp) {
        BYTE header[54]{};ULONG read{};
        check(stream->Read(header,sizeof(header),&read),"BMPヘッダーを読めません。");
        if (read==sizeof(header)) {
            DWORD size{};LONG x{},y{};
            std::memcpy(&size,header+14,4);std::memcpy(&x,header+38,4);std::memcpy(&y,header+42,4);
            if (size>=40) bmpResolution=imageResolution(x*.0254,y*.0254);
        }
        check(stream->Seek({},STREAM_SEEK_SET,nullptr),"BMPを読み直せません。");
    }
    ComPtr<IWICBitmapDecoder> decoder;
    HRESULT decodeResult=f->CreateDecoderFromStream(stream,nullptr,WICDecodeMetadataCacheOnDemand,&decoder);
    check(decodeResult,"画像を開けません。");
    GUID container{};
    check(decoder->GetContainerFormat(&container),"形式を取得できません。");
    if (container!=(gif ? GUID_ContainerFormatGif : tiff ? GUID_ContainerFormatTiff : bmp ? GUID_ContainerFormatBmp : GUID_ContainerFormatJpeg))
        throw std::runtime_error("拡張子と画像形式が一致しません。");
    ComPtr<IWICBitmapFrameDecode> frame;
    check(decoder->GetFrame(0,&frame),"画像を読み取れません。");
    UINT w{},h{};
    check(frame->GetSize(&w,&h),"画像寸法を取得できません。");
    if (w>INT_MAX || h>INT_MAX) throw std::length_error("画像が大きすぎます。");
    GUID format{};
    check(frame->GetPixelFormat(&format),"画素形式を取得できません。");
    bool deep=tiff && (format==GUID_WICPixelFormat48bppRGB || format==GUID_WICPixelFormat64bppRGBA ||
        format==GUID_WICPixelFormat64bppPRGBA || format==GUID_WICPixelFormat16bppGray);
    bool alpha=format==GUID_WICPixelFormat32bppBGRA || format==GUID_WICPixelFormat32bppPBGRA ||
        format==GUID_WICPixelFormat32bppRGBA || format==GUID_WICPixelFormat64bppRGBA || format==GUID_WICPixelFormat64bppPRGBA;
    if (gif) alpha=paletteHasTransparency(f,frame.Get());
    if (tiff && !deep && format!=GUID_WICPixelFormat24bppBGR && format!=GUID_WICPixelFormat24bppRGB &&
        format!=GUID_WICPixelFormat8bppGray && !alpha)
        throw std::runtime_error("このTIFF画素形式は未対応です。");
    PngImage image{ImageBuffer(int(w),int(h),deep ? 16 : 8),alpha,{}};
    image.resolution=bmp?bmpResolution:(jpeg || tiff)?metadataResolution(frame.Get(),jpeg):std::optional<ImageResolution>{};
    UINT frames{};
    check(decoder->GetFrameCount(&frames),"ページ数を取得できません。");
    image.multiplePages=frames>1;
    UINT count{};
    HRESULT hr=frame->GetColorContexts(0,nullptr,&count);
    if (hr!=WINCODEC_ERR_UNSUPPORTEDOPERATION) check(hr,"色プロファイルを取得できません。");
    if (count) {
        ComPtr<IWICColorContext> context;
        check(f->CreateColorContext(&context),"色プロファイルを作成できません。");
        auto ptr=context.Get();
        check(frame->GetColorContexts(1,&ptr,&count),"色プロファイルを取得できません。");
        WICColorContextType type{};
        check(context->GetType(&type),"色プロファイルを判定できません。");
        if (type==WICColorContextProfile) {
            UINT size{};
            check(context->GetProfileBytes(0,nullptr,&size),"ICCサイズを取得できません。");
            if (size<128 || size>64*1024*1024) throw std::runtime_error("ICCサイズが不正です。");
            image.icc.resize(size);
            check(context->GetProfileBytes(size,image.icc.data(),&size),"ICCを取得できません。");
            if (std::memcmp(image.icc.data()+16,"RGB ",4)!=0)
                throw std::runtime_error("RGB以外の埋め込みICCには対応していません。");
        }
    }
    ComPtr<IWICBitmapSource> pixels;
    check(WICConvertBitmapSource(deep ? GUID_WICPixelFormat64bppRGBA : GUID_WICPixelFormat32bppBGRA,frame.Get(),&pixels),"画素を変換できません。");
    auto& b=image.buffer;
    check(pixels->CopyPixels(nullptr,UINT(b.stride()),UINT(b.pixels.size()),b.pixels.data()),"画素を取得できません。");
    if (deep) for (size_t p=0;p<b.pixels.size();p+=8) {
        std::swap(b.pixels[p],b.pixels[p+4]);
        std::swap(b.pixels[p+1],b.pixels[p+5]);
    }
    // AVIF uses its own container-normalization path before creating a WIC factory.
    if (jpeg || tiff) {
        const auto value=orientation(frame.Get(),jpeg);
        normalizeOrientation(image.buffer,value);
        if (value>=5 && image.resolution) std::swap(image.resolution->x,image.resolution->y);
    }
    return image;
}

void WicImageIO::encodeIndexed(IStream* stream,const PngImage& image,bool gif,const IndexedOptions& options,std::stop_token stop) {
    checkCancellation(stop);
    if (options.dither<0 || options.dither>2) throw std::invalid_argument("ディザリング設定が不正です。");
    if (options.threshold<0 || options.threshold>255) throw std::invalid_argument("2値化の閾値が不正です。");
    const auto& src=image.buffer;
    if (src.width<=0 || src.height<=0 || src.width>INT_MAX/4) throw std::invalid_argument("画像サイズが不正です。");
    if(options.perceptual&&!options.monochrome){const auto count=std::size_t(src.width)*src.height;if(count>(std::numeric_limits<std::size_t>::max()-(64ull<<20))/10)throw std::length_error("減色画像が大きすぎます。");checkProcessInputMemory(count*10+(64ull<<20));}
    std::vector<BYTE> pixels(std::size_t(src.width)*src.height*4);
    const bool perceptual=options.perceptual && !options.monochrome;
    const bool srgbGif=(gif || options.monochrome || perceptual) && !image.icc.empty();
    if (srgbGif) {
        // GIF cannot carry the input ICC through this encoder. Convert before
        // palette generation, using straight RGB; alpha is decided below from
        // the original native-depth samples, independently of colour conversion.
        const UINT pitch=UINT(src.width)*4;
        const int bandHeight=std::max(1,int((4u<<20)/src.stride()));
        for (int top=0;top<src.height;) {
            checkCancellation(stop);
            const int bottom=top+std::min(bandHeight,src.height-top);
            auto band=exportTileSrgb(image,{0,top,src.width,bottom},false);
            check(band->CopyPixels(nullptr,pitch,pitch*UINT(bottom-top),pixels.data()+size_t(top)*pitch),"GIF用のsRGB画素を取得できません。");
            top=bottom;
        }
    }
    const int unit=src.depth/8;
    for (int y=0;y<src.height;++y) for (int x=0;x<src.width;++x) {
        if(x==0)checkCancellation(stop);
        const auto* from=src.row(y)+std::size_t(x)*src.pixelBytes();
        auto* to=pixels.data()+(std::size_t(y)*src.width+x)*4;
        if (!srgbGif) {
            to[0]=from[unit==1?0:1]; to[1]=from[unit==1?1:3]; to[2]=from[unit==1?2:5];
        }
        // Indexed output has one transparent entry. Decide in native precision
        // before reducing 16-bit samples so the half-opacity boundary is exact.
        std::uint16_t alpha{};
        std::memcpy(&alpha,from+3*unit,unit);
        to[3]=perceptual && !gif && options.transparency && image.hasAlpha ? (unit==1?BYTE(alpha):BYTE((unsigned(alpha)+128)/257)) : options.transparency && image.hasAlpha && alpha<(1u<<(src.depth-1)) ? 0 : 255;
    }
    ComPtr<IWICBitmap> bitmap;
    check(factory()->CreateBitmapFromMemory(src.width,src.height,GUID_WICPixelFormat32bppBGRA,
        UINT(src.width*4),UINT(pixels.size()),pixels.data(),&bitmap),"減色用画像を作成できません。");
    ComPtr<IWICPalette> palette;
    check(factory()->CreatePalette(&palette),"減色パレットを作成できません。");
    std::vector<BYTE> indices;
    ComPtr<IWICBitmap> monochrome;
    if(options.monochrome){
        static constexpr int bayer[8][8]={{0,48,12,60,3,51,15,63},{32,16,44,28,35,19,47,31},{8,56,4,52,11,59,7,55},{40,24,36,20,43,27,39,23},{2,50,14,62,1,49,13,61},{34,18,46,30,33,17,45,29},{10,58,6,54,9,57,5,53},{42,26,38,22,41,25,37,21}};
        indices.resize(std::size_t(src.width)*src.height);std::vector<double> current(size_t(src.width)+2),next(size_t(src.width)+2);
        for(int y=0;y<src.height;++y){
            for(int x=0;x<src.width;++x){
                const auto* p=pixels.data()+(std::size_t(y)*src.width+x)*4;auto& index=indices[std::size_t(y)*src.width+x];
                if(p[3]==0){index=2;continue;}
                double gray=(299.0*p[2]+587.0*p[1]+114.0*p[0])/1000.0;
                if(options.dither==2)gray=std::clamp(gray+current[size_t(x)+1],0.0,255.0);
                const double threshold=options.dither==0?double(options.threshold):options.dither==1?(bayer[y%8][x%8]+0.5)*255.0/64.0:127.5;
                index=gray>=threshold?1:0;
                if(options.dither==2){const double error=gray-(index?255.0:0.0);current[size_t(x)+2]+=error*7/16;next[size_t(x)]+=error*3/16;next[size_t(x)+1]+=error*5/16;next[size_t(x)+2]+=error/16;}
            }
            current.swap(next);std::fill(next.begin(),next.end(),0.0);
        }
        WICColor colors[]{0xff000000,0xffffffff,0x00000000};
        check(palette->InitializeCustom(colors,options.transparency&&image.hasAlpha?3:2),"モノクロパレットを作成できません。");
        check(factory()->CreateBitmapFromMemory(src.width,src.height,GUID_WICPixelFormat8bppIndexed,UINT(src.width),UINT(indices.size()),indices.data(),&monochrome),"モノクロ画像を作成できません。");
        check(monochrome->SetPalette(palette.Get()),"モノクロパレットを設定できません。");
    }else if(perceptual){
        std::vector<Rgba8> rgba(size_t(src.width)*src.height);
        for(size_t i=0;i<rgba.size();++i){if((i&4095)==0)checkCancellation(stop);rgba[i]={pixels[i*4+2],pixels[i*4+1],pixels[i*4],pixels[i*4+3]};}
        auto quantized=quantizePalette(rgba,src.width,src.height,options.paletteColors,gif?PaletteFormat::Gif:PaletteFormat::Png8,
                                       options.dither==0?0.f:std::clamp(options.ditherPercent,0,100)/100.f,options.serpentine,stop);
        indices=std::move(quantized.indices);std::vector<WICColor> colors;colors.reserve(quantized.palette.size());
        for(auto p:quantized.palette)colors.push_back((UINT(p.a)<<24)|(UINT(p.r)<<16)|(UINT(p.g)<<8)|p.b);
        check(palette->InitializeCustom(colors.data(),UINT(colors.size())),"知覚減色のパレットを作成できません。");
        check(factory()->CreateBitmapFromMemory(src.width,src.height,GUID_WICPixelFormat8bppIndexed,UINT(src.width),UINT(indices.size()),indices.data(),&monochrome),"知覚減色の画像を作成できません。");
        check(monochrome->SetPalette(palette.Get()),"知覚減色のパレットを設定できません。");
    }else check(palette->InitializeFromBitmap(bitmap.Get(),256,options.transparency && image.hasAlpha ? TRUE : FALSE),"256色パレットを作成できません。");

    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    check(factory()->CreateEncoder(gif ? GUID_ContainerFormatGif : GUID_ContainerFormatPng,nullptr,&encoder),"減色画像エンコーダーを作成できません。");
    check(encoder->Initialize(stream,WICBitmapEncoderNoCache),"減色画像エンコーダーを初期化できません。");
    ComPtr<IPropertyBag2> properties;
    check(encoder->CreateNewFrame(&frame,&properties),"減色画像フレームを作成できません。");
    if (!gif && options.interlaced) {
        wchar_t name[]=L"InterlaceOption"; PROPBAG2 property{}; property.pstrName=name;
        VARIANT value{}; value.vt=VT_BOOL; value.boolVal=VARIANT_TRUE;
        check(properties->Write(1,&property,&value),"Adam7を設定できません。");
    }
    check(frame->Initialize(properties.Get()),"減色画像フレームを初期化できません。");
    check(frame->SetSize(src.width,src.height),"減色画像サイズを設定できません。");
    if (!gif && image.resolution) {
        resolutionInteger(image.resolution->x,1/.0254,UINT32_MAX);
        resolutionInteger(image.resolution->y,1/.0254,UINT32_MAX);
    }
    if (!gif) setResolution(frame.Get(),image);
    WICPixelFormatGUID format=GUID_WICPixelFormat8bppIndexed;
    check(frame->SetPixelFormat(&format),"256色形式を設定できません。");
    if (format!=GUID_WICPixelFormat8bppIndexed) throw std::runtime_error("このエンコーダーは8bitインデックスカラーに対応していません。");
    check(frame->SetPalette(palette.Get()),"減色パレットを設定できません。");
    if (!gif && !options.monochrome && !perceptual && !image.icc.empty()) {
        auto context=colorContext(factory(),image.icc);
        IWICColorContext* ptr=context.Get();
        check(frame->SetColorContexts(1,&ptr),"ICCを埋め込めません。");
    }
    if(options.monochrome||perceptual)check(frame->WriteSource(monochrome.Get(),nullptr),"減色画素を書き込めません。");
    else{
        ComPtr<IWICFormatConverter> converter;
        check(factory()->CreateFormatConverter(&converter),"減色変換器を作成できません。");
        const WICBitmapDitherType dithers[]{WICBitmapDitherTypeNone,WICBitmapDitherTypeOrdered8x8,WICBitmapDitherTypeErrorDiffusion};
        check(converter->Initialize(bitmap.Get(),GUID_WICPixelFormat8bppIndexed,dithers[options.dither],palette.Get(),options.transparency && image.hasAlpha ? 50.0 : 0.0,
            options.dither==1 ? WICBitmapPaletteTypeFixedHalftone256 : WICBitmapPaletteTypeCustom),"256色へ減色できません。");
        check(frame->WriteSource(converter.Get(),nullptr),"減色画素を書き込めません。");
    }
    check(frame->Commit(),"減色画像フレームを確定できません。");
    check(encoder->Commit(),"減色画像を確定できません。");
    check(stream->Commit(STGC_DEFAULT),"減色画像を書き込めません。");
}

PngImage WicImageIO::decode(IStream* stream) {
    InputMemoryScope memory(checkProcessInputMemory);
    auto* f = factory();
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    auto header = inspect(stream);
    check(f->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder), "PNGを読み込めません。");
    check(decoder->GetFrame(0, &frame), "PNGフレームを開けません。");
    UINT w{}, h{};
    check(frame->GetSize(&w, &h), "画像の寸法を取得できません。");
    if (w > INT_MAX || h > INT_MAX) throw std::length_error("画像が大きすぎます。");
    PngImage result{ImageBuffer(static_cast<int>(w), static_cast<int>(h), header.depth), header.alpha, {}};
    result.sourcePngIndexed=header.indexed;
    result.resolution=header.resolution;
    if (header.icc) {
        ComPtr<IWICColorContext> context;
        check(f->CreateColorContext(&context), "ICCを読み込めません。");
        IWICColorContext* ptr = context.Get();
        UINT count{}, bytes{};
        check(frame->GetColorContexts(1, &ptr, &count), "ICCを取得できません。");
        if (!count) throw std::runtime_error("埋め込みICCを保持できません。");
        check(context->GetProfileBytes(0, nullptr, &bytes), "ICCサイズを取得できません。");
        if (!bytes || bytes > 64 * 1024 * 1024) throw std::runtime_error("ICCサイズが不正です。");
        result.icc.resize(bytes);
        check(context->GetProfileBytes(bytes, result.icc.data(), &bytes), "ICCデータを取得できません。");
    }
    if (header.icc && (result.icc.size()<128 ||
        std::memcmp(result.icc.data()+16,header.gray ? "GRAY" : "RGB ",4)!=0))
        throw std::runtime_error("PNGの画素形式と埋め込みICCの色空間が一致しません。");
    ComPtr<IWICBitmapSource> src;
    const auto target = header.depth == 8 ? GUID_WICPixelFormat32bppBGRA : GUID_WICPixelFormat64bppRGBA;
    check(WICConvertBitmapSource(target, frame.Get(), &src), "編集用画素へ変換できません。");
    auto& buffer = result.buffer;
    const auto stride = static_cast<UINT>(buffer.stride());
    const int rowsPerBand = static_cast<int>(std::max(1u, (4u * 1024 * 1024) / stride));
    for (int y = 0; y < buffer.height;) {
        const int rows = std::min(rowsPerBand, buffer.height - y);
        WICRect band{0, y, buffer.width, rows};
        check(src->CopyPixels(&band, stride, rows * stride, buffer.row(y)), "PNG画素を取得できません。");
        y += rows;
    }
    if (header.depth == 16) {
        for (std::size_t pos = 0; pos < buffer.pixels.size(); pos += 8) {
            auto* p = buffer.pixels.data() + pos;
            std::swap(p[0], p[4]);
            std::swap(p[1], p[5]);
        }
    }
    if (header.grayKey>=0) {
        const int unit=header.depth/8;
        for (size_t p=0;p<buffer.pixels.size();p+=buffer.pixelBytes()) {
            std::uint16_t sample{};
            std::memcpy(&sample,buffer.pixels.data()+p,unit);
            std::uint16_t alpha{};
            std::memcpy(&alpha,buffer.pixels.data()+p+3*unit,unit);
            if (!alpha || sample==header.grayKey) {
                auto key=static_cast<std::uint16_t>(header.grayKey);
                for (int c=0;c<3;++c) std::memcpy(buffer.pixels.data()+p+c*unit,&key,unit);
                std::memset(buffer.pixels.data()+p+3*unit,0,unit);
            }
        }
    }
    if (header.gray && header.icc) convertGrayToRgb(result);
    return result;
}

void WicImageIO::encodeBmp(IStream* stream, const PngImage& image) {
    const auto& src=image.buffer;
    const int channels=image.hasAlpha ? 4 : 3;
    const size_t stride=(size_t(src.width)*channels+3)&~size_t(3);
    BITMAPV5HEADER header{};
    header.bV5Size=image.hasAlpha ? sizeof(header) : sizeof(BITMAPINFOHEADER);
    header.bV5Width=src.width;
    header.bV5Height=src.height;
    header.bV5Planes=1;
    header.bV5BitCount=WORD(channels*8);
    header.bV5Compression=image.hasAlpha ? BI_BITFIELDS : BI_RGB;
    header.bV5SizeImage=DWORD(stride*src.height);
    if (image.resolution) {
        header.bV5XPelsPerMeter=LONG(resolutionInteger(image.resolution->x,1/.0254,LONG_MAX));
        header.bV5YPelsPerMeter=LONG(resolutionInteger(image.resolution->y,1/.0254,LONG_MAX));
    }
    header.bV5RedMask=0xff0000;
    header.bV5GreenMask=0xff00;
    header.bV5BlueMask=0xff;
    header.bV5AlphaMask=0xff000000;
    header.bV5CSType=LCS_sRGB;
    BITMAPFILEHEADER file{};
    file.bfType=0x4d42;
    file.bfOffBits=sizeof(file)+header.bV5Size;
    file.bfSize=file.bfOffBits+header.bV5SizeImage;
    auto write=[&](const void* data, ULONG size) {
        ULONG written{};
        check(stream->Write(data,size,&written),"BMPを書き込めません。");
        if (written!=size) throw std::runtime_error("BMPの書き込みが途切れました。");
    };
    write(&file,sizeof(file));
    write(&header,header.bV5Size);
    std::vector<BYTE> row(stride);
    const int bandHeight=std::max(1,int((4u<<20)/src.stride()));
    for (int bottom=src.height;bottom>0;) {
        const int top=std::max(0,bottom-bandHeight);
        auto tile=exportTileSrgb(image,{0,top,src.width,bottom},false);
        UINT pitch=UINT(src.width)*4;
        std::vector<BYTE> bgra(size_t(pitch)*(bottom-top));
        check(tile->CopyPixels(nullptr,pitch,UINT(bgra.size()),bgra.data()),"BMP画素を変換できません。");
        for (int y=bottom-top-1;y>=0;--y) {
            auto in=bgra.data()+size_t(y)*pitch;
            if (image.hasAlpha) write(in,pitch);
            else {
                for (int x=0;x<src.width;++x) std::memcpy(row.data()+size_t(x)*3,in+size_t(x)*4,3);
                write(row.data(),ULONG(stride));
            }
        }
        bottom=top;
    }
    check(stream->Commit(STGC_DEFAULT),"BMPを書き込めません。");
}

void WicImageIO::save(const std::filesystem::path& path, const PngImage& image, bool interlaced, const JpegOptions& jpeg, int tiffCompression, const WebPOptions& webp, const IndexedOptions& indexed,std::stop_token stop,int outputDepth) {
    const auto output=describeSaveOutput(path,image,indexed,webp,outputDepth);
    const auto format=output.format;
    if(format==SaveFormat::Unsupported) throw std::invalid_argument("保存形式にはPNG・PNG-8・GIF・JPEG・BMP・TIFF・WebPを選んでください。");
    if(format==SaveFormat::Jpeg || format==SaveFormat::WebP){
        const auto destination=std::filesystem::absolute(path);
        GUID id{};
        check(CoCreateGuid(&id),"一時ファイル名を生成できません。");
        wchar_t name[40]{};
        StringFromGUID2(id,name,40);
        OwnedTemporaryFile temp(destination.parent_path()/(std::wstring(name)+L".tmp"));
        if(format==SaveFormat::Jpeg)encodeJpegHandle(temp.handle(),image,jpeg);
        else encodeWebPHandle(temp.handle(),image,webp,stop);
        if(!FlushFileBuffers(temp.handle()))
            check(HRESULT_FROM_WIN32(GetLastError()),"画像をディスクへ反映できません。");
        temp.publish(destination,FilePublishPolicy::ReplaceExisting,stop);
        return;
    }
    const auto destination=std::filesystem::absolute(path);
    GUID id{};check(CoCreateGuid(&id),"一時ファイル名を生成できません。");
    wchar_t name[40]{};StringFromGUID2(id,name,40);
    OwnedTemporaryFile temp(destination.parent_path()/(std::wstring(name)+L".tmp"),true);
    {
        ComPtr<IStream> stream;
        check(createHandleStream(temp.handle(),&stream),"保存ストリームを作成できません。");
        if (format==SaveFormat::Bmp) encodeBmp(stream.Get(),image);
        else if (format==SaveFormat::Tiff) encodeRaster(stream.Get(),image,false,true,tiffCompression,output.bitsPerChannel);
        else if (format==SaveFormat::Gif) encodeIndexed(stream.Get(),image,true,indexed,stop);
        else if (format==SaveFormat::Png) {
            auto options=indexed; options.interlaced=interlaced || indexed.interlaced;
            if (options.png8) encodeIndexed(stream.Get(),image,false,options,stop);
            else encodeRaster(stream.Get(),image,options.interlaced,false,1,output.bitsPerChannel);
        }
        else throw std::invalid_argument("保存形式を判定できません。");
        check(finishHandleStream(stream.Get()),"保存ストリームを完了できません。");
    } // Release encoder and stream before replacing the destination.
    if(!FlushFileBuffers(temp.handle()))
        check(HRESULT_FROM_WIN32(GetLastError()),"画像をディスクへ反映できません。");
    temp.publish(destination,FilePublishPolicy::ReplaceExisting,stop);
}

ComPtr<IWICBitmapSource> WicImageIO::exportTileSrgb(const PngImage& image, Rect rect, bool premultiply,const DisplayCorrection& correction) {
    return convertTileToOutputProfile(image,rect,premultiply,correction,{});
}
std::shared_ptr<const MonitorProfile> WicImageIO::screenProfile(HWND window) {
    // Start before the first query so assignments changed during loading are
    // covered. File-only IO and empty-canvas startup never open registry watches.
    if(!monitorChanges_)monitorChanges_=std::make_shared<MonitorProfileChanges>();
    const auto monitor=MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST);
    if(const auto found=monitorProfiles_.find(monitor);found!=monitorProfiles_.end()) return found->second;
    auto profile=std::make_shared<const MonitorProfile>(monitorLoader_(monitor));
    // A bounded cache is sufficient even during monitor detach/attach cycles.
    if(monitorProfiles_.size()>=16) monitorProfiles_.erase(monitorProfiles_.begin());
    monitorProfiles_.emplace(monitor,profile);return profile;
}
bool WicImageIO::pollScreenProfileChanges() {
    if(!monitorChanges_)return false;
    const auto generation=monitorChanges_->poll();
    if(generation==monitorGeneration_)return false;
    // Prepare all replacements first. An allocation/loader failure keeps the
    // old cache and generation, allowing the UI timer to retry later.
    auto next=monitorProfiles_;
    bool changed=false;
    for(auto& [monitor,profile]:next) {
        auto loaded=std::make_shared<const MonitorProfile>(monitorLoader_(monitor));
        changed=loaded->icc!=profile->icc || changed;
        profile=std::move(loaded);
    }
    monitorProfiles_.swap(next);monitorGeneration_=generation;
    return changed;
}
ComPtr<IWICBitmapSource> WicImageIO::screenTile(const PngImage& image,Rect rect,HWND window,bool premultiply,const DisplayCorrection& correction) {
    const auto profile=screenProfile(window);
    return convertTileToOutputProfile(image,rect,premultiply,correction,profile->icc);
}
ComPtr<IWICBitmapSource> WicImageIO::screenTile16(const PngImage& image,Rect rect,HWND window,bool premultiply,const DisplayCorrection& correction) {
    const auto profile=screenProfile(window);
    return convertTileToOutputProfile(image,rect,premultiply,correction,profile->icc,true);
}
ComPtr<IWICBitmapSource> WicImageIO::convertTileToOutputProfile(const PngImage& image, Rect rect, bool premultiply,const DisplayCorrection& correction,std::span<const std::uint8_t> outputIcc,bool highPrecision) {
    validateDisplayCorrection(correction);
    const auto& buffer = image.buffer;
    if(rect.left<0||rect.top<0||rect.right>buffer.width||rect.bottom>buffer.height||rect.width()<=0||rect.height()<=0)throw std::invalid_argument("表示タイルの範囲が不正です。");
    const auto& straightFormat=highPrecision?GUID_WICPixelFormat64bppRGBA:GUID_WICPixelFormat32bppBGRA;
    const UINT stride = rect.width() * buffer.pixelBytes();
    std::vector<BYTE> data(std::size_t(stride) * rect.height());
    for (int y = 0; y < rect.height(); ++y)
        std::memcpy(data.data() + y * stride, buffer.row(rect.top + y) + std::size_t(rect.left) * buffer.pixelBytes(), stride);
    auto* f = factory();
    ComPtr<IWICBitmap> bmp;
    auto format = buffer.depth == 8 ? GUID_WICPixelFormat32bppBGRA : GUID_WICPixelFormat64bppBGRA;
    check(f->CreateBitmapFromMemory(rect.width(), rect.height(), format, stride, static_cast<UINT>(data.size()), data.data(), &bmp), "表示タイルを作成できません。");
    ComPtr<IWICBitmapSource> source = bmp;
    const bool sameHighProfile=highPrecision && std::equal(image.icc.begin(),image.icc.end(),outputIcc.begin(),outputIcc.end());
    if ((!image.icc.empty() || !outputIcc.empty()) && !sameHighProfile) {
        ComPtr<IWICColorContext> input;
        if(!image.icc.empty()) input=colorContext(f,image.icc);
        else {
            check(f->CreateColorContext(&input),"入力sRGBを作成できません。");
            check(input->InitializeFromExifColorSpace(1),"入力sRGBを設定できません。");
        }
        ComPtr<IWICColorContext> srgb;
        ComPtr<IWICColorTransform> transform;
        check(f->CreateColorContext(&srgb), "表示色空間を作成できません。");
        if(outputIcc.empty()) check(srgb->InitializeFromExifColorSpace(1), "sRGBを設定できません。");
        else check(srgb->InitializeFromMemory(outputIcc.data(),UINT(outputIcc.size())),"モニターICCを設定できません。");
        check(f->CreateColorTransformer(&transform), "色変換を作成できません。");
        check(transform->Initialize(bmp.Get(), input.Get(), srgb.Get(), straightFormat), "表示色を変換できません。");
        source = transform;
    }
    if(correction.active()) {
        ComPtr<IWICBitmapSource> straight;
        check(WICConvertBitmapSource(straightFormat,source.Get(),&straight),"表示補正用の画素へ変換できません。");
        ComPtr<IWICBitmap> corrected;
        check(f->CreateBitmapFromSource(straight.Get(),WICBitmapCacheOnLoad,&corrected),"表示補正用の画像を作成できません。");
        {
            WICRect area{0,0,rect.width(),rect.height()};ComPtr<IWICBitmapLock> lock;
            check(corrected->Lock(&area,WICBitmapLockRead|WICBitmapLockWrite,&lock),"表示補正の画像をロックできません。");
            UINT pitch{},bytes{};BYTE* pixels{};
            check(lock->GetStride(&pitch),"表示補正の行幅を取得できません。");
            check(lock->GetDataPointer(&bytes,&pixels),"表示補正の画素を取得できません。");
            if(highPrecision)gamma16_.apply({pixels,bytes},pitch,rect.width(),rect.height(),correction);
            else correctDisplayBgra({pixels,bytes},pitch,rect.width(),rect.height(),correction);
        }
        source=corrected;
    }
    ComPtr<IWICBitmapSource> display;
    if(highPrecision){
        // Expand to straight 16-bit before premultiplication, including 8-bit
        // untagged sources. A converter must not premultiply at source depth.
        ComPtr<IWICBitmapSource> straight;
        check(WICConvertBitmapSource(GUID_WICPixelFormat64bppRGBA,source.Get(),&straight),"16bit表示形式を設定できません。");source=straight;
    }
    const auto& outputFormat=highPrecision?(premultiply?GUID_WICPixelFormat64bppPRGBA:GUID_WICPixelFormat64bppRGBA):(premultiply?GUID_WICPixelFormat32bppPBGRA:GUID_WICPixelFormat32bppBGRA);
    check(WICConvertBitmapSource(outputFormat, source.Get(), &display), "表示形式を変換できません。");
    return display;
}
}
