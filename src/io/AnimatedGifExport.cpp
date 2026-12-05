#include "AnimatedGifExport.h"
#include "OwnedTemporaryFile.h"
#include "SaveOutput.h"
#include "VideoReader.h"
#include "WicImageIO.h"
#include "core/BackgroundJob.h"
#include "core/ImageGeometry.h"
#include "core/PaletteQuantizer.h"
#include <algorithm>
#include <array>
#include <cstring>

namespace aldibas {
namespace {
constexpr int64_t GifTick=VideoSecond/100;
constexpr int MaxGifFrames=10000, MaxGifEdge=4096;
constexpr uint64_t MaxGifOutputBytes=2ull*1024*1024*1024;
using Bytes=std::vector<uint8_t>;
void word(Bytes& bytes,unsigned value) {
    bytes.push_back(uint8_t(value));
    bytes.push_back(uint8_t(value>>8));
}
unsigned readWord(std::span<const uint8_t> bytes,size_t offset) {
    if(offset+2>bytes.size()) throw std::runtime_error("GIFのフレーム構造が不正です。");
    return unsigned(bytes[offset])|(unsigned(bytes[offset+1])<<8);
}
size_t skipBlocks(std::span<const uint8_t> bytes,size_t cursor) {
    while(cursor<bytes.size()) {
        const size_t count=bytes[cursor++];
        if(!count) return cursor;
        cursor+=count;
    }
    throw std::runtime_error("GIFのフレームブロックが不正です。");
}

class GifWriter {
public:
    GifWriter(HANDLE file,int width,int height,std::span<const Rgba8> palette,bool loop)
        :file_(file),width_(width),height_(height),transparent_(palette.front().a==0) {
        check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory_)),"WICを初期化できません。");
        unsigned tableSize=2,tableCode=0;
        while(tableSize<palette.size()) { tableSize*=2; ++tableCode; }
        table_.resize(tableSize);
        for(size_t i=0;i<palette.size();++i) {
            const auto p=palette[i];
            table_[i]=0xff000000u|(unsigned(p.r)<<16)|(unsigned(p.g)<<8)|p.b;
        }
        check(factory_->CreatePalette(&palette_),"GIFの共通パレットを作成できません。");
        check(palette_->InitializeCustom(table_.data(),UINT(table_.size())),"GIFの共通パレットを設定できません。");
        Bytes header{'G','I','F','8','9','a'};
        word(header,width_);
        word(header,height_);
        header.insert(header.end(),{uint8_t(0xf0|tableCode),0,0});
        for(const auto color:table_)
            header.insert(header.end(),{uint8_t(color>>16),uint8_t(color>>8),uint8_t(color)});
        if(loop) header.insert(header.end(),{0x21,0xff,11,'N','E','T','S','C','A','P','E','2','.','0',3,1,0,0,0});
        write(header);
    }
    void frame(Bytes& indices,unsigned delay) {
        ComPtr<IStream> stream;
        check(CreateStreamOnHGlobal(nullptr,TRUE,&stream),"GIFフレーム用ストリームを作成できません。");
        ComPtr<IWICBitmapEncoder> encoder;
        check(factory_->CreateEncoder(GUID_ContainerFormatGif,nullptr,&encoder),"GIFエンコーダーを作成できません。");
        check(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache),"GIFエンコーダーを設定できません。");
        ComPtr<IWICBitmapFrameEncode> frame;
        check(encoder->CreateNewFrame(&frame,nullptr),"GIFフレームを作成できません。");
        check(frame->Initialize(nullptr),"GIFフレームを初期化できません。");
        check(frame->SetSize(width_,height_),"GIFフレームの寸法を設定できません。");
        WICPixelFormatGUID format=GUID_WICPixelFormat8bppIndexed;
        check(frame->SetPixelFormat(&format),"GIFのインデックス形式を設定できません。");
        if(format!=GUID_WICPixelFormat8bppIndexed) throw std::runtime_error("GIFのインデックス形式を利用できません。");
        check(frame->SetPalette(palette_.Get()),"GIFの共通パレットを設定できません。");
        check(frame->WritePixels(height_,width_,UINT(indices.size()),indices.data()),"GIFフレームの画素を書き込めません。");
        check(frame->Commit(),"GIFフレームを確定できません。");
        check(encoder->Commit(),"GIFフレームを符号化できません。");
        STATSTG stat{};
        check(stream->Stat(&stat,STATFLAG_NONAME),"GIFフレームのサイズを取得できません。");
        HGLOBAL storage{};
        check(GetHGlobalFromStream(stream.Get(),&storage),"GIFフレームを取得できません。");
        const auto* bytes=static_cast<const uint8_t*>(GlobalLock(storage));
        if(!bytes) throw std::runtime_error("GIFフレームへアクセスできません。");
        struct Unlock { HGLOBAL storage; ~Unlock(){GlobalUnlock(storage);} } unlock{storage};
        appendFrame({bytes,size_t(stat.cbSize.QuadPart)},delay,transparent_);
    }
    void finish() {
        const uint8_t trailer=0x3b;
        write({&trailer,1});
        if(!FlushFileBuffers(file_)) check(HRESULT_FROM_WIN32(GetLastError()),"GIFをディスクへ反映できません。");
    }
private:
    void write(std::span<const uint8_t> bytes) {
        if(bytes.size()>MaxGifOutputBytes-written_) throw std::length_error("GIF出力が2 GiBの上限を超えました。");
        DWORD count{};
        if(!WriteFile(file_,bytes.data(),DWORD(bytes.size()),&count,nullptr))
            check(HRESULT_FROM_WIN32(GetLastError()),"GIFを書き込めません。");
        if(count!=bytes.size()) throw std::runtime_error("GIFの書き込みが途中で終了しました。");
        written_+=count;
    }
    bool matchesTable(std::span<const uint8_t> bytes,size_t position,UINT count) const {
        if(count!=table_.size() || position+3*count>bytes.size()) return false;
        for(UINT i=0;i<count;++i) {
            const auto color=(unsigned(bytes[position+3*i])<<16)|(unsigned(bytes[position+3*i+1])<<8)|bytes[position+3*i+2];
            if(color!=(table_[i]&0xffffffu)) return false;
        }
        return true;
    }
    // WIC handles LZW. Add the animation blocks independently of its metadata writer.
    void appendFrame(std::span<const uint8_t> bytes,unsigned delay,bool transparent) {
        if(bytes.size()<13 || readWord(bytes,6)!=unsigned(width_) || readWord(bytes,8)!=unsigned(height_))
            throw std::runtime_error("WICが不正なGIFフレームを返しました。");
        const UINT globalCount=bytes[10]&0x80?2u<<(bytes[10]&7):0;
        size_t cursor=13+3*globalCount;
        while(cursor+2<=bytes.size() && bytes[cursor]==0x21) cursor=skipBlocks(bytes,cursor+2);
        if(cursor+11>bytes.size() || bytes[cursor]!=0x2c)
            throw std::runtime_error("WICのGIFフレームを取り出せません。");
        const auto packed=bytes[cursor+9];
        const UINT localCount=packed&0x80?2u<<(packed&7):0;
        if(!matchesTable(bytes,localCount?cursor+10:13,localCount?localCount:globalCount))
            throw std::runtime_error("WICのGIFパレットが共通パレットと一致しません。");
        const size_t data=cursor+10+3*localCount;
        if(data+1>=bytes.size()) throw std::runtime_error("GIFの圧縮データがありません。");
        const auto end=skipBlocks(bytes,data+1);
        Bytes control{0x21,0xf9,4,uint8_t(transparent?9:4)};
        word(control,delay);
        control.insert(control.end(),{0,0});
        write(control);
        write(bytes.subspan(cursor,9));
        const uint8_t imageFlags=packed&0x40;
        write({&imageFlags,1});
        write(bytes.subspan(data,end-data));
    }
    HANDLE file_;
    int width_,height_;
    bool transparent_;
    uint64_t written_{};
    std::vector<WICColor> table_;
    ComPtr<IWICImagingFactory> factory_;
    ComPtr<IWICPalette> palette_;
};

std::vector<Rgba8> scaledPixels(const ImageBuffer& input,int width,int height,std::stop_token stop) {
    std::vector<Rgba8> pixels(size_t(width)*height);
    for(int y=0;y<height;++y) {
        checkCancellation(stop);
        const auto* row=input.row((int64_t(y)*input.height+input.height/2)/height);
        for(int x=0;x<width;++x) {
            const auto* pixel=row+4*((int64_t(x)*input.width+input.width/2)/width);
            pixels[size_t(y)*width+x]={pixel[2],pixel[1],pixel[0],pixel[3]};
        }
    }
    return pixels;
}

template<class Options,class Callback> void forFrames(VideoReader& reader,const Options& options,int count,
    const Callback& callback,std::stop_token stop) {
    auto current=readVideoAt(reader,options.start,stop);
    if(!current) throw std::runtime_error("指定区間のコマを取得できません。");
    auto next=reader.next(stop);
    for(int i=0;i<count;++i) {
        checkCancellation(stop);
        const auto time=options.start+int64_t(i)*VideoSecond/options.fps;
        while(next && next->time<=time) {
            current=std::move(next);
            next=reader.next(stop);
        }
        callback(i,current->image);
    }
}

void bigEndian(Bytes& bytes,uint32_t value,int size=4) {
    for(int shift=(size-1)*8;shift>=0;shift-=8) bytes.push_back(uint8_t(value>>shift));
}

uint32_t pngCrc(std::span<const uint8_t> bytes) {
    static constexpr auto table=[] {
        std::array<uint32_t,256> result{};
        for(uint32_t i=0;i<result.size();++i) {
            auto value=i;
            for(int bit=0;bit<8;++bit) value=(value>>1)^((value&1)?0xedb88320u:0u);
            result[i]=value;
        }
        return result;
    }();
    uint32_t crc=0xffffffffu;
    for(auto byte:bytes) crc=(crc>>8)^table[(crc^byte)&255];
    return crc^0xffffffffu;
}

class ApngWriter {
public:
    ApngWriter(HANDLE file,int width,int height,int frames,bool loop,uint64_t maximumBytes)
        :file_(file),width_(width),height_(height),maximumBytes_(maximumBytes) {
        check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory_)),
            "WICを初期化できません。");
        write(Bytes{137,80,78,71,13,10,26,10});
        Bytes header;
        bigEndian(header,width);
        bigEndian(header,height);
        header.insert(header.end(),{8,6,0,0,0});
        chunk("IHDR",header);
        chunk("sRGB",Bytes{0});
        Bytes animation;
        bigEndian(animation,frames);
        bigEndian(animation,loop?0:1);
        chunk("acTL",animation);
    }

    void frame(const ImageBuffer& image,unsigned numerator,unsigned denominator,bool first,std::stop_token stop) {
        ComPtr<IStream> stream;
        check(CreateStreamOnHGlobal(nullptr,TRUE,&stream),"PNG用ストリームを作成できません。");
        ComPtr<IWICBitmapEncoder> encoder;
        check(factory_->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder),"PNGエンコーダーを作成できません。");
        check(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache),"PNGエンコーダーを初期化できません。");
        ComPtr<IWICBitmapFrameEncode> frame;
        check(encoder->CreateNewFrame(&frame,nullptr),"PNGフレームを作成できません。");
        check(frame->Initialize(nullptr),"PNGフレームを初期化できません。");
        check(frame->SetSize(width_,height_),"PNGの寸法を設定できません。");
        auto format=GUID_WICPixelFormat32bppBGRA;
        check(frame->SetPixelFormat(&format),"PNG画素形式を設定できません。");
        if(format!=GUID_WICPixelFormat32bppBGRA) throw std::runtime_error("PNGのRGBA形式を利用できません。");
        for(int y=0;y<height_;++y) {
            checkCancellation(stop);
            check(frame->WritePixels(1,UINT(image.stride()),UINT(image.stride()),const_cast<BYTE*>(image.row(y))),
                "PNGの画素を書き込めません。");
        }
        check(frame->Commit(),"PNGフレームを確定できません。");
        check(encoder->Commit(),"PNGフレームを圧縮できません。");
        checkCancellation(stop);
        STATSTG stat{};
        check(stream->Stat(&stat,STATFLAG_NONAME),"PNGフレームの長さを取得できません。");
        HGLOBAL storage{};
        check(GetHGlobalFromStream(stream.Get(),&storage),"PNGフレームを取得できません。");
        const auto* data=static_cast<const uint8_t*>(GlobalLock(storage));
        if(!data) throw std::runtime_error("PNGフレームにアクセスできません。");
        struct Unlock { HGLOBAL handle; ~Unlock(){GlobalUnlock(handle);} } unlock{storage};

        Bytes control;
        bigEndian(control,sequence_++);
        bigEndian(control,width_);
        bigEndian(control,height_);
        bigEndian(control,0);
        bigEndian(control,0);
        bigEndian(control,numerator,2);
        bigEndian(control,denominator,2);
        control.insert(control.end(),{0,0}); // Full canvas, SOURCE blend.
        chunk("fcTL",control);
        const auto size=stat.cbSize.QuadPart;
        if(size<33 || std::memcmp(data+12,"IHDR",4)!=0 ||
            data[24]!=8 || data[25]!=6 || data[26]!=0 || data[27]!=0 || data[28]!=0)
            throw std::runtime_error("WICのPNGフレームが非インターレースRGBA8ではありません。");
        bool hasData=false;
        for(size_t offset=8;offset+12<=size;) {
            checkCancellation(stop);
            uint32_t length=0;
            for(int i=0;i<4;++i) length=(length<<8)|data[offset+i];
            if(length>size-offset-12) throw std::runtime_error("PNGチャンクの長さが不正です。");
            if(std::memcmp(data+offset+4,"IDAT",4)==0) {
                hasData=true;
                const std::span<const uint8_t> compressed(data+offset+8,length);
                if(first) chunk("IDAT",compressed);
                else {
                    Bytes payload;
                    bigEndian(payload,sequence_++);
                    payload.insert(payload.end(),compressed.begin(),compressed.end());
                    chunk("fdAT",payload);
                }
            }
            offset+=size_t(length)+12;
        }
        if(!hasData) throw std::runtime_error("PNGの圧縮データがありません。");
    }

    void finish() {
        chunk("IEND",{});
        if(!FlushFileBuffers(file_))
            check(HRESULT_FROM_WIN32(GetLastError()),"APNGをディスクへ反映できません。");
    }

private:
    void chunk(const char* type,std::span<const uint8_t> data) {
        if(data.size()+12>maximumBytes_-written_) throw std::length_error("APNG出力が容量の上限を超えました。");
        Bytes bytes;
        bytes.reserve(data.size()+12);
        bigEndian(bytes,uint32_t(data.size()));
        bytes.insert(bytes.end(),type,type+4);
        bytes.insert(bytes.end(),data.begin(),data.end());
        bigEndian(bytes,pngCrc(std::span<const uint8_t>(bytes).subspan(4)));
        write(bytes);
    }
    void write(std::span<const uint8_t> bytes) {
        DWORD count{};
        if(!WriteFile(file_,bytes.data(),DWORD(bytes.size()),&count,nullptr))
            check(HRESULT_FROM_WIN32(GetLastError()),"APNGを書き込めません。");
        if(count!=bytes.size()) throw std::runtime_error("APNGの書き込みが途中で終了しました。");
        written_+=count;
    }
    HANDLE file_;
    int width_,height_;
    uint64_t maximumBytes_;
    uint32_t sequence_{};
    uint64_t written_{};
    ComPtr<IWICImagingFactory> factory_;
};
}

void exportAnimatedGif(const std::filesystem::path& source,const std::filesystem::path& destination,
    const AnimatedGifOptions& options,const std::function<void(int,int)>& progress,std::stop_token stop) {
    if(options.start<0 || options.end<=options.start || options.fps<1 || options.fps>30 ||
        options.width<1 || options.width>MaxGifEdge || options.colors<2 || options.colors>256 ||
        options.dither<0 || options.dither>100) throw std::invalid_argument("GIF書き出しの指定が範囲外です。");
    if(saveFormatForPath(destination)!=SaveFormat::Gif) throw std::invalid_argument("出力先はGIFファイルにしてください。");
    const auto output=std::filesystem::absolute(destination);
    if(_wcsicmp(std::filesystem::absolute(source).lexically_normal().c_str(),output.lexically_normal().c_str())==0 ||
        (std::filesystem::exists(output) && std::filesystem::equivalent(source,output)))
        throw std::invalid_argument("元のファイルとは別の保存先を指定してください。");
    auto reader=openVideo(source);
    if(options.end>reader->duration()) throw std::invalid_argument("終了位置が動画の長さを超えています。");
    const auto length=options.end-options.start;
    if(length>int64_t(MaxGifFrames)*VideoSecond/options.fps)
        throw std::length_error("GIF出力は最大10000コマです。区間を短くしてください。");
    const int count=int((length*options.fps+VideoSecond-1)/VideoSecond);
    std::vector<Rgba8> samples;
    int height{};
    int sampled=0;
    const int sampleStep=(count+119)/120;
    forFrames(*reader,options,count,[&](int i,const PngImage& frame) {
        const auto& image=frame.buffer;
        if(!height) {
            height=std::max(1,int((int64_t(options.width)*image.height+image.width/2)/image.width));
            if(height>MaxGifEdge) throw std::length_error("GIFの出力高さは4096pxまでです。");
        }
        if(i%sampleStep==0 || i==count-1) {
            const auto sample=scaledPixels(image,std::min(48,image.width),std::min(48,image.height),stop);
            samples.insert(samples.end(),sample.begin(),sample.end());
            ++sampled;
        }
        if(progress) progress(i+1,2*count);
    },stop);
    if(!sampled) throw std::runtime_error("減色用のコマを取得できません。");
    // Reserve a transparent index for GIF sources even when sample points miss transparent pixels.
    if(saveFormatForPath(source)==SaveFormat::Gif) {
        samples.push_back({0,0,0,0});
        if(std::ranges::none_of(samples,[](Rgba8 p){return p.a>=128;})) samples.push_back({0,0,0,255});
    }
    const auto palette=buildPalette(samples,options.colors,PaletteFormat::Gif,stop);
    GUID id{};
    check(CoCreateGuid(&id),"一時ファイル名を生成できません。");
    wchar_t name[40]{};
    StringFromGUID2(id,name,40);
    OwnedTemporaryFile temporary(output.parent_path()/(std::wstring(name)+L".tmp"));
    GifWriter writer(temporary.handle(),options.width,height,palette,options.loop);
    reader=openVideo(source);
    forFrames(*reader,options,count,[&](int i,const PngImage& frame) {
        std::optional<PngImage> resized;
        if(options.width!=frame.buffer.width || height!=frame.buffer.height)
            resized=renderResize(frame,options.width,height,Resampling::Lanczos3,stop);
        auto pixels=scaledPixels(resized?resized->buffer:frame.buffer,options.width,height,stop);
        auto indices=mapPalette(pixels,options.width,height,palette,PaletteFormat::Gif,options.dither/100.f,true,stop);
        const auto boundary=[&](int n) {return (std::min(length,int64_t(n)*VideoSecond/options.fps)+GifTick/2)/GifTick;};
        writer.frame(indices,unsigned(std::max<int64_t>(1,boundary(i+1)-boundary(i))));
        if(progress) progress(count+i+1,2*count);
    },stop);
    writer.finish();
    if(std::filesystem::exists(output) && std::filesystem::equivalent(source,output))
        throw std::invalid_argument("元のファイルとは別の保存先を指定してください。");
    temporary.publish(output,FilePublishPolicy::ReplaceExisting,stop);
}

void exportAnimatedPng(const std::filesystem::path& source,const std::filesystem::path& destination,
    const AnimatedPngOptions& options,const std::function<void(int,int)>& progress,std::stop_token stop) {
    if(options.start<0 || options.end<=options.start || options.fps<1 || options.fps>30 ||
        options.width<1 || options.width>MaxGifEdge || options.maximumBytes<8 ||
        options.maximumBytes>AnimatedPngOptions::MaxOutputBytes)
        throw std::invalid_argument("APNG書き出しの指定が範囲外です。");
    if(_wcsicmp(destination.extension().c_str(),L".png")!=0)
        throw std::invalid_argument("APNGの保存先は .png を指定してください。");
    const auto output=std::filesystem::absolute(destination);
    const auto protectSource=[&] {
        if(std::filesystem::exists(output) && std::filesystem::equivalent(source,output))
            throw std::invalid_argument("元のファイルとは別の保存先を指定してください。");
    };
    protectSource();
    auto reader=openVideo(source);
    if(options.end>reader->duration()) throw std::invalid_argument("終了位置が動画の長さを超えています。");
    const auto length=options.end-options.start;
    if(length>int64_t(MaxGifFrames)*VideoSecond/options.fps)
        throw std::length_error("APNG出力は最大10000コマです。区間を短くしてください。");
    const int count=int((length*options.fps+VideoSecond-1)/VideoSecond);
    GUID id{};
    check(CoCreateGuid(&id),"一時ファイル名を生成できません。");
    wchar_t name[40]{};
    StringFromGUID2(id,name,40);
    OwnedTemporaryFile temporary(output.parent_path()/(std::wstring(name)+L".tmp"));
    std::optional<ApngWriter> writer;
    int height{};
    forFrames(*reader,options,count,[&](int i,const PngImage& frame) {
        const auto& image=frame.buffer;
        if(!writer) {
            height=std::max(1,int((int64_t(options.width)*image.height+image.width/2)/image.width));
            if(height>MaxGifEdge) throw std::length_error("APNGの出力高さは4096pxまでです。");
            writer.emplace(temporary.handle(),options.width,height,count,options.loop,options.maximumBytes);
        }
        std::optional<PngImage> resized;
        if(options.width!=image.width || height!=image.height)
            resized=renderResize(frame,options.width,height,Resampling::Lanczos3,stop);
        unsigned numerator=1,denominator=unsigned(options.fps);
        if(i==count-1) {
            const auto remainder=length*options.fps-int64_t(i)*VideoSecond;
            const auto divisor=VideoSecond*options.fps;
            denominator=60000;
            numerator=unsigned(std::max<int64_t>(1,(remainder*denominator+divisor/2)/divisor));
        }
        writer->frame(resized?resized->buffer:image,numerator,denominator,i==0,stop);
        if(progress) progress(i+1,count);
    },stop);
    writer->finish();
    protectSource();
    temporary.publish(output,FilePublishPolicy::ReplaceExisting,stop);
}
}
