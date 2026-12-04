#include "VideoReader.h"
#include "OwnedTemporaryFile.h"
#include "ProcessMemory.h"
#include "WicImageIO.h"
#include "core/BackgroundJob.h"
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <algorithm>
#include <bit>
#include <cstring>
#include <cwctype>

namespace aldibas {
namespace {
constexpr uint64_t MaxVideoPixels=8192ull*4320;
void admitFrame(UINT width,UINT height,unsigned copies) {
    const uint64_t pixels=uint64_t(width)*height;
    if(!width || !height || width>8192 || height>8192 || pixels>MaxVideoPixels)
        throw std::length_error("動画のフレーム寸法が上限を超えています。");
    InputMemoryScope memory(checkProcessInputMemory);
    checkInputAllocation(pixels*4*copies);
}

class SystemLibrary {
public:
    explicit SystemLibrary(const wchar_t* name):module_(LoadLibraryExW(name,nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32)) {
        if(!module_) throw std::runtime_error("Windows Media Foundation がありません。Windows Nでは Media Feature Pack を確認してください。");
    }
    ~SystemLibrary() { FreeLibrary(module_); }
    SystemLibrary(const SystemLibrary&)=delete;
    template <typename Function> Function get(const char* name) const {
        const auto address=GetProcAddress(module_,name);
        if(!address) throw std::runtime_error("Windows Media Foundation の機能を読み込めません。");
        static_assert(sizeof(address)==sizeof(Function));
        Function function;
        std::memcpy(&function,&address,sizeof(function));
        return function;
    }
private:
    HMODULE module_;
};
struct MediaFoundation {
    SystemLibrary platform{L"mfplat.dll"}, reader{L"mfreadwrite.dll"};
    decltype(&MFShutdown) shutdown=platform.get<decltype(&MFShutdown)>("MFShutdown");
    MediaFoundation() {
        const auto start=platform.get<decltype(&MFStartup)>("MFStartup");
        check(start(MF_VERSION,MFSTARTUP_LITE),"Media Foundation を開始できません。");
    }
    ~MediaFoundation() { shutdown(); }
};
constexpr DWORD VideoStream=DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM);

class Mp4Reader final : public VideoReader {
public:
    explicit Mp4Reader(const std::filesystem::path& path) {
        auto attributes=mf_.platform.get<decltype(&MFCreateAttributes)>("MFCreateAttributes");
        auto type=mf_.platform.get<decltype(&MFCreateMediaType)>("MFCreateMediaType");
        auto open=mf_.reader.get<decltype(&MFCreateSourceReaderFromURL)>("MFCreateSourceReaderFromURL");
        ComPtr<IMFAttributes> settings;
        check(attributes(&settings,1),"動画デコーダーを設定できません。");
        check(settings->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING,TRUE),"動画の色変換を設定できません。");
        check(open(path.c_str(),settings.Get(),&reader_),"MP4動画を開けません。");
        check(reader_->SetStreamSelection(DWORD(MF_SOURCE_READER_ALL_STREAMS),FALSE),"動画トラックを選べません。");
        check(reader_->SetStreamSelection(VideoStream,TRUE),"映像トラックがありません。");
        ComPtr<IMFMediaType> native;
        check(reader_->GetNativeMediaType(VideoStream,0,&native),"映像形式を判定できません。");
        GUID subtype{};
        check(native->GetGUID(MF_MT_SUBTYPE,&subtype),"映像形式を判定できません。");
        if(subtype!=MFVideoFormat_H264) throw std::runtime_error("MP4の映像はH.264のみ対応しています。");
        UINT32 transfer{};
        native->GetUINT32(MF_MT_TRANSFER_FUNCTION,&transfer);
        UINT32 primaries{};
        native->GetUINT32(MF_MT_VIDEO_PRIMARIES,&primaries);
        if(transfer==MFVideoTransFunc_2084 || transfer==MFVideoTransFunc_HLG || primaries==MFVideoPrimaries_BT2020)
            throw std::runtime_error("HDR動画は未対応です。");
        UINT32 width{},height{};
        check(MFGetAttributeSize(native.Get(),MF_MT_FRAME_SIZE,&width,&height),"動画の寸法を取得できません。");
        admitFrame(width,height,4);
        native->GetUINT32(MF_MT_VIDEO_ROTATION,&rotation_);
        if(rotation_!=0 && rotation_!=90 && rotation_!=180 && rotation_!=270)
            throw std::runtime_error("動画の回転情報に対応していません。");
        ComPtr<IMFMediaType> rgb;
        check(type(&rgb),"映像形式を設定できません。");
        check(rgb->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video),"映像形式を設定できません。");
        check(rgb->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_RGB32),"映像形式を設定できません。");
        check(rgb->SetUINT32(MF_MT_VIDEO_PRIMARIES,MFVideoPrimaries_BT709),"映像の色域を設定できません。");
        check(rgb->SetUINT32(MF_MT_TRANSFER_FUNCTION,MFVideoTransFunc_sRGB),"映像のガンマを設定できません。");
        check(rgb->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE,MFNominalRange_0_255),"映像の黒レベルを設定できません。");
        check(reader_->SetCurrentMediaType(VideoStream,nullptr,rgb.Get()),"H.264デコーダーまたは映像の色変換を利用できません。");
        updateType();
        PROPVARIANT length{};
        if(SUCCEEDED(reader_->GetPresentationAttribute(DWORD(MF_SOURCE_READER_MEDIASOURCE),MF_PD_DURATION,&length)) &&
            length.vt==VT_UI8 && length.uhVal.QuadPart<=INT64_MAX)
            duration_=int64_t(length.uhVal.QuadPart);
        PropVariantClear(&length);
        if(duration_<=0) throw std::runtime_error("動画の長さを取得できません。");
    }
    int64_t duration() const override { return duration_; }
    void seek(int64_t time) override {
        PROPVARIANT position{};
        position.vt=VT_I8;
        position.hVal.QuadPart=time;
        check(reader_->SetCurrentPosition(GUID_NULL,position),"動画の位置を変更できません。");
    }
    std::optional<VideoFrame> next(std::stop_token stop) override {
        for(;;) {
            checkCancellation(stop);
            DWORD flags{};
            LONGLONG timestamp{};
            ComPtr<IMFSample> sample;
            check(reader_->ReadSample(VideoStream,0,nullptr,&flags,&timestamp,&sample),"動画のコマを復号できません。");
            if(flags&MF_SOURCE_READERF_ERROR) throw std::runtime_error("動画の復号に失敗しました。");
            if(flags&MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) updateType();
            if(sample) {
                LONGLONG length{};
                sample->GetSampleDuration(&length);
                return VideoFrame{copyFrame(*sample.Get(),stop),timestamp,length};
            }
            if(flags&MF_SOURCE_READERF_ENDOFSTREAM) return {};
        }
    }
private:
    void updateType() {
        ComPtr<IMFMediaType> mediaType;
        check(reader_->GetCurrentMediaType(VideoStream,&mediaType),"復号後の映像形式を取得できません。");
        check(MFGetAttributeSize(mediaType.Get(),MF_MT_FRAME_SIZE,&width_,&height_),"復号後の寸法を取得できません。");
        admitFrame(width_,height_,4);
        UINT32 rawStride{};
        stride_=SUCCEEDED(mediaType->GetUINT32(MF_MT_DEFAULT_STRIDE,&rawStride))?std::bit_cast<LONG>(rawStride):LONG(width_*4);
    }
    PngImage copyFrame(IMFSample& sample,std::stop_token stop) const {
        ComPtr<IMFMediaBuffer> buffer;
        check(sample.ConvertToContiguousBuffer(&buffer),"動画の画素を取得できません。");
        const bool swap=rotation_==90 || rotation_==270;
        PngImage image{ImageBuffer(swap?height_:width_,swap?width_:height_,8),false,{}};
        auto copy=[&](const BYTE* top,LONG pitch) {
            if(std::abs(int64_t(pitch))<int64_t(width_)*4) throw std::runtime_error("動画の画素行が不正です。");
            for(UINT y=0;y<height_;++y) {
                checkCancellation(stop);
                const auto* source=top+ptrdiff_t(pitch)*y;
                if(!rotation_) {
                    auto* row=image.buffer.row(y);
                    std::memcpy(row,source,size_t(width_)*4);
                    for(UINT x=0;x<width_;++x) row[4*x+3]=255;
                    continue;
                }
                for(UINT x=0;x<width_;++x) {
                    UINT rx=x,ry=y;
                    if(rotation_==90) { rx=y; ry=width_-1-x; }
                    else if(rotation_==180) { rx=width_-1-x; ry=height_-1-y; }
                    else if(rotation_==270) { rx=height_-1-y; ry=x; }
                    auto* pixel=image.buffer.row(ry)+4*rx;
                    std::memcpy(pixel,source+4*x,3);
                    pixel[3]=255;
                }
            }
        };
        ComPtr<IMF2DBuffer> rows;
        if(SUCCEEDED(buffer.As(&rows))) {
            BYTE* top{};
            LONG pitch{};
            check(rows->Lock2D(&top,&pitch),"動画の画素行を取得できません。");
            struct Unlock { IMF2DBuffer& value; ~Unlock(){value.Unlock2D();} } unlock{*rows.Get()};
            copy(top,pitch);
        } else {
            BYTE* data{};
            DWORD length{};
            check(buffer->Lock(&data,nullptr,&length),"動画の画素を取得できません。");
            struct Unlock { IMFMediaBuffer& value; ~Unlock(){value.Unlock();} } unlock{*buffer.Get()};
            const auto pitch=std::abs(int64_t(stride_));
            if(pitch*(height_-1)+width_*4>length) throw std::runtime_error("動画の画素データが不足しています。");
            copy(stride_<0?data+pitch*(height_-1):data,stride_);
        }
        return image;
    }
    MediaFoundation mf_;
    ComPtr<IMFSourceReader> reader_;
    int64_t duration_{};
    UINT width_{},height_{},rotation_{};
    LONG stride_{};
};

UINT gifNumber(IWICMetadataQueryReader* metadata,const wchar_t* name,UINT fallback=0) {
    if(!metadata) return fallback;
    PROPVARIANT value{};
    UINT result=fallback;
    if(SUCCEEDED(metadata->GetMetadataByName(name,&value))) {
        if(value.vt==VT_UI1) result=value.bVal;
        else if(value.vt==VT_UI2) result=value.uiVal;
        else if(value.vt==VT_BOOL) result=value.boolVal!=VARIANT_FALSE;
    }
    PropVariantClear(&value);
    return result;
}
std::optional<unsigned> gifRepeats(IWICMetadataQueryReader& metadata) {
    PROPVARIANT app{}, data{};
    const auto known=SUCCEEDED(metadata.GetMetadataByName(L"/appext/Application",&app)) &&
        app.vt==(VT_VECTOR|VT_UI1) && app.caub.cElems==11 &&
        (std::memcmp(app.caub.pElems,"NETSCAPE2.0",11)==0 || std::memcmp(app.caub.pElems,"ANIMEXTS1.0",11)==0);
    std::optional<unsigned> count=0;
    if(known && SUCCEEDED(metadata.GetMetadataByName(L"/appext/Data",&data)) && data.vt==(VT_VECTOR|VT_UI1)) {
        const unsigned start=data.caub.cElems>=4 && data.caub.pElems[0]==3?1:0;
        if(data.caub.cElems>=start+3 && data.caub.pElems[start]==1) {
            const unsigned repeats=data.caub.pElems[start+1]|(unsigned(data.caub.pElems[start+2])<<8);
            count=repeats?std::optional<unsigned>(repeats):std::nullopt;
        }
    }
    PropVariantClear(&data);
    PropVariantClear(&app);
    return count;
}
struct GifFrameInfo {
    Rect bounds;
    int64_t time{}, duration{};
    UINT disposal{};
    bool transparent{};
};
class GifReader final : public VideoReader {
public:
    explicit GifReader(const std::filesystem::path& path) {
        check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory_)),"WICを初期化できません。");
        check(factory_->CreateDecoderFromFilename(nativeFilePath(path).c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,
            &decoder_),"GIFを開けません。");
        GUID format{};
        check(decoder_->GetContainerFormat(&format),"GIFの形式を取得できません。");
        if(format!=GUID_ContainerFormatGif) throw std::runtime_error("GIF形式ではありません。");
        UINT count{};
        check(decoder_->GetFrameCount(&count),"GIFのコマ数を取得できません。");
        if(!count || count>10000) throw std::length_error("GIFのコマ数は1～10000に対応しています。");
        ComPtr<IWICMetadataQueryReader> global;
        check(decoder_->GetMetadataQueryReader(&global),"GIFのメタデータを取得できません。");
        repeats_=gifRepeats(*global.Get());
        width_=gifNumber(global.Get(),L"/logscrdesc/Width");
        height_=gifNumber(global.Get(),L"/logscrdesc/Height");
        admitFrame(width_,height_,4);
        ComPtr<IWICPalette> palette;
        check(factory_->CreatePalette(&palette),"GIFのパレットを作成できません。");
        if(SUCCEEDED(decoder_->CopyPalette(palette.Get()))) {
            WICColor colors[256]{};
            UINT copied{};
            const UINT index=gifNumber(global.Get(),L"/logscrdesc/BackgroundColorIndex",256);
            if(SUCCEEDED(palette->GetColors(256,colors,&copied)) && index<copied) background_=colors[index];
        }
        for(UINT i=0;i<count;++i) {
            ComPtr<IWICBitmapFrameDecode> frame;
            check(decoder_->GetFrame(i,&frame),"GIFのコマを取得できません。");
            UINT width{},height{};
            check(frame->GetSize(&width,&height),"GIFのコマ寸法を取得できません。");
            ComPtr<IWICMetadataQueryReader> metadata;
            frame->GetMetadataQueryReader(&metadata);
            const auto left=gifNumber(metadata.Get(),L"/imgdesc/Left");
            const auto top=gifNumber(metadata.Get(),L"/imgdesc/Top");
            if(!width || !height || uint64_t(left)+width>width_ || uint64_t(top)+height>height_)
                throw std::runtime_error("GIFのコマが画像範囲を超えています。");
            const UINT delay=gifNumber(metadata.Get(),L"/grctlext/Delay");
            const int64_t length=int64_t(delay?delay:10)*100000;
            frames_.push_back({{int(left),int(top),int(left+width),int(top+height)},duration_,length,
                gifNumber(metadata.Get(),L"/grctlext/Disposal"),gifNumber(metadata.Get(),L"/grctlext/TransparencyFlag")!=0});
            duration_+=length;
        }
        reset();
    }
    int64_t duration() const override { return duration_; }
    std::optional<unsigned> repeats() const override { return repeats_; }
    void seek(int64_t time) override {
        const auto next=std::upper_bound(frames_.begin(),frames_.end(),time,
            [](int64_t value,const GifFrameInfo& frame){return value<frame.time;});
        seekIndex_=next==frames_.begin()?0:size_t(next-frames_.begin()-1);
        if(seekIndex_<index_) reset();
    }
    std::optional<VideoFrame> next(std::stop_token stop) override {
        while(index_<frames_.size()) {
            checkCancellation(stop);
            const size_t i=index_++;
            const auto& info=frames_[i];
            if(i) {
                const auto& previous=frames_[i-1];
                if(previous.disposal==2) fill(previous.bounds,previous.transparent?0:background_);
                if(previous.disposal==3) canvas_.pixels.swap(restore_);
            }
            if(info.disposal==3) restore_=canvas_.pixels;
            ComPtr<IWICBitmapFrameDecode> frame;
            check(decoder_->GetFrame(UINT(i),&frame),"GIFのコマを取得できません。");
            ComPtr<IWICFormatConverter> converter;
            check(factory_->CreateFormatConverter(&converter),"GIFの画素形式を変換できません。");
            check(converter->Initialize(frame.Get(),GUID_WICPixelFormat32bppBGRA,WICBitmapDitherTypeNone,
                nullptr,0,WICBitmapPaletteTypeCustom),"GIFの画素形式を変換できません。");
            ImageBuffer pixels(info.bounds.width(),info.bounds.height(),8);
            check(converter->CopyPixels(nullptr,UINT(pixels.stride()),UINT(pixels.pixels.size()),pixels.pixels.data()),"GIFの画素を取得できません。");
            for(int y=0;y<pixels.height;++y) {
                checkCancellation(stop);
                auto* row=canvas_.row(info.bounds.top+y)+size_t(info.bounds.left)*4;
                const auto* source=pixels.row(y);
                for(int x=0;x<pixels.width;++x) if(source[x*4+3]) std::memcpy(row+x*4,source+x*4,4);
            }
            if(i>=seekIndex_) return VideoFrame{PngImage{canvas_,true,{}},info.time,info.duration};
        }
        return {};
    }
private:
    void fill(Rect rect,uint32_t color) {
        for(int y=rect.top;y<rect.bottom;++y)
            for(int x=rect.left;x<rect.right;++x)
                std::memcpy(canvas_.row(y)+size_t(x)*4,&color,4);
    }
    void reset() {
        index_=0;
        canvas_=ImageBuffer(width_,height_,8);
        if(!frames_.front().transparent) fill({0,0,int(width_),int(height_)},background_);
        restore_.clear();
    }
    ComPtr<IWICImagingFactory> factory_;
    ComPtr<IWICBitmapDecoder> decoder_;
    ImageBuffer canvas_{1,1,8};
    std::vector<uint8_t> restore_;
    std::vector<GifFrameInfo> frames_;
    size_t index_{},seekIndex_{};
    int64_t duration_{};
    UINT width_{},height_{};
    uint32_t background_{};
    std::optional<unsigned> repeats_{0};
};
}

std::unique_ptr<VideoReader> openVideo(const std::filesystem::path& path) {
    const auto size=std::filesystem::file_size(path);
    if(size==0 || size>2ull*1024*1024*1024)
        throw std::length_error("動画のファイルサイズは2 GiBまでです。");
    auto extension=path.extension().wstring();
    std::transform(extension.begin(),extension.end(),extension.begin(),[](wchar_t c){return wchar_t(std::towlower(c));});
    if(extension==L".gif") return std::make_unique<GifReader>(path);
    if(extension==L".mp4") return std::make_unique<Mp4Reader>(path);
    throw std::invalid_argument("動画はMP4またはGIFを選んでください。");
}
std::optional<VideoFrame> readVideoAt(VideoReader& reader,int64_t time,std::stop_token stop) {
    reader.seek(std::clamp<int64_t>(time,0,reader.duration()-1));
    std::optional<VideoFrame> previous;
    while(auto frame=reader.next(stop)) {
        if(frame->time>=time || (frame->duration>0 && time-frame->time<frame->duration)) return frame;
        previous=std::move(frame);
    }
    return previous;
}
}
