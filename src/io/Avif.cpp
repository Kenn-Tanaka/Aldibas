#include "WicImageIO.h"
#include "ResolutionMetadata.h"
#include "core/MemoryAdmission.h"
#include <avif/avif.h>
#include <algorithm>
#include <cstring>
#include <format>
#include <fstream>
#include <memory>
#include <thread>

namespace aldibas {
namespace {
constexpr uint64_t MaxFileBytes=2ull*1024*1024*1024;
constexpr size_t MaxReadBytes=256ull*1024*1024;
constexpr size_t MaxMetadataBytes=64ull*1024*1024;
struct FileIO:avifIO {
    std::ifstream file;
    std::vector<uint8_t> buffer;
    explicit FileIO(const std::filesystem::path& path):avifIO{},file(path,std::ios::binary|std::ios::ate) {
        const auto size=file.tellg();
        if(!file || size<=0 || uint64_t(size)>MaxFileBytes)throw std::runtime_error("AVIFを開けないか、ファイルサイズが上限（2 GiB）を超えています。");
        sizeHint=uint64_t(size);persistent=AVIF_FALSE;
        destroy=[](avifIO* io){delete static_cast<FileIO*>(io);};
        read=[](avifIO* io,uint32_t flags,uint64_t offset,size_t size,avifROData* output)->avifResult {
            auto& input=*static_cast<FileIO*>(io);output->data=nullptr;output->size=0;
            if(flags || offset>io->sizeHint || size>MaxReadBytes)return AVIF_RESULT_IO_ERROR;
            try {
                size=size_t(std::min<uint64_t>(size,io->sizeHint-offset));input.buffer.resize(size);
                input.file.clear();input.file.seekg(std::streamoff(offset));
                if(!input.file || (size && !input.file.read(reinterpret_cast<char*>(input.buffer.data()),std::streamsize(size))))return AVIF_RESULT_IO_ERROR;
                output->data=input.buffer.data();output->size=size;return AVIF_RESULT_OK;
            }catch(const std::bad_alloc&){return AVIF_RESULT_OUT_OF_MEMORY;}catch(...){return AVIF_RESULT_IO_ERROR;}
        };
    }
};
void requireAvif(avifResult result,const char* text,const avifDiagnostics* diagnostic=nullptr) {
    if(result!=AVIF_RESULT_OK)throw std::runtime_error(std::format("{} ({}) {}",text,avifResultToString(result),diagnostic?diagnostic->error:""));
}
void validate(const avifImage& image) {
    if(!image.width || !image.height || image.width>INT_MAX || image.height>INT_MAX || (image.depth!=8 && image.depth!=10 && image.depth!=12))
        throw std::runtime_error("AVIFの寸法または有効深度が未対応です（8／10／12bit対応）。");
    const size_t pixelBytes=image.depth==8?4:8;
    if(size_t(image.width)>size_t(MaxFileBytes)/pixelBytes/image.height)throw std::length_error("AVIFの展開後サイズが上限（2 GiB）を超えます。");
    if(image.icc.size>MaxMetadataBytes || image.exif.size>MaxMetadataBytes)throw std::runtime_error("AVIFのメタデータが上限（64 MiB）を超えています。");
    if(image.transferCharacteristics==AVIF_TRANSFER_CHARACTERISTICS_SMPTE2084 || image.transferCharacteristics==AVIF_TRANSFER_CHARACTERISTICS_HLG)
        throw std::runtime_error("HDR（PQ／HLG）のAVIF入力は未対応です。SDRへの変換方針を確定後に対応します。");
    if(image.icc.size) {
        if(image.icc.size<128 || memcmp(image.icc.data+16,"RGB ",4) || memcmp(image.icc.data+36,"acsp",4))throw std::runtime_error("AVIFの埋め込みICCがRGB形式ではありません。");
    }else if((image.colorPrimaries!=AVIF_COLOR_PRIMARIES_BT709 && image.colorPrimaries!=AVIF_COLOR_PRIMARIES_UNSPECIFIED) ||
             (image.transferCharacteristics!=AVIF_TRANSFER_CHARACTERISTICS_SRGB && image.transferCharacteristics!=AVIF_TRANSFER_CHARACTERISTICS_UNSPECIFIED)) {
        throw std::runtime_error(std::format("ICCのないAVIFの色特性は未対応です（primaries={}, transfer={}）。",unsigned(image.colorPrimaries),unsigned(image.transferCharacteristics)));
    }
    if((image.transformFlags&AVIF_TRANSFORM_PASP) && (!image.pasp.hSpacing || !image.pasp.vSpacing || image.pasp.hSpacing!=image.pasp.vSpacing))
        throw std::runtime_error("非正方画素のAVIF（pasp）は未対応です。");
}
void normalize(PngImage& image,const avifImage& source) {
    avifCropRect crop{0,0,source.width,source.height};avifDiagnostics diagnostic{};
    if((source.transformFlags&AVIF_TRANSFORM_CLAP) && !avifCropRectFromCleanApertureBox(&crop,&source.clap,source.width,source.height,&diagnostic))throw std::runtime_error("AVIFの表示範囲（clap）が不正です。");
    const unsigned turn=(source.transformFlags&AVIF_TRANSFORM_IROT)?source.irot.angle:0;
    const bool mirror=(source.transformFlags&AVIF_TRANSFORM_IMIR)!=0;
    if(turn>3 || (mirror && source.imir.axis>1))throw std::runtime_error("AVIFの回転・鏡映が不正です。");
    if(!turn && !mirror && !crop.x && !crop.y && crop.width==source.width && crop.height==source.height)return;
    const bool swap=(turn%2)!=0;
    ImageBuffer output(int(swap?crop.height:crop.width),int(swap?crop.width:crop.height),image.buffer.depth);
    for(int y=0;y<output.height;++y)for(int x=0;x<output.width;++x){
        const int mx=mirror && source.imir.axis==1?output.width-1-x:x;
        const int my=mirror && source.imir.axis==0?output.height-1-y:y;
        int sx=mx,sy=my;
        switch(turn){case 1:sx=int(crop.width)-1-my;sy=mx;break;case 2:sx=int(crop.width)-1-mx;sy=int(crop.height)-1-my;break;case 3:sx=my;sy=int(crop.height)-1-mx;break;}
        memcpy(output.row(y)+size_t(x)*output.pixelBytes(),image.buffer.row(int(crop.y)+sy)+size_t(crop.x+sx)*output.pixelBytes(),output.pixelBytes());
    }
    image.buffer=std::move(output);if(swap && image.resolution)std::swap(image.resolution->x,image.resolution->y);
}
}
PngImage decodeAvif(const std::filesystem::path& path) {
    std::unique_ptr<avifDecoder,decltype(&avifDecoderDestroy)> decoder(avifDecoderCreate(),avifDecoderDestroy);
    if(!decoder)throw std::bad_alloc();
    decoder->codecChoice=AVIF_CODEC_CHOICE_DAV1D;
    decoder->maxThreads=int(std::clamp(std::thread::hardware_concurrency(),1u,8u));
    decoder->imageSizeLimit=uint32_t(MaxFileBytes/8);decoder->imageDimensionLimit=32768;decoder->imageCountLimit=10000;
    decoder->ignoreXMP=AVIF_TRUE;decoder->allowProgressive=AVIF_FALSE;
    avifDecoderSetIO(decoder.get(),new FileIO(path));
    requireAvif(avifDecoderParse(decoder.get()),"AVIFコンテナを読み取れません。",&decoder->diag);
    validate(*decoder->image);
    checkInputAllocation(size_t(decoder->image->width)*decoder->image->height*(decoder->image->depth==8?6:12));
    requireAvif(avifDecoderNextImage(decoder.get()),"AV1画素を展開できません。",&decoder->diag);
    // The AV1 sequence header may refine container metadata. Check both.
    const auto& source=*decoder->image;validate(source);
    PngImage image{ImageBuffer(int(source.width),int(source.height),source.depth==8?8:16),decoder->alphaPresent!=AVIF_FALSE,{}};
    avifRGBImage rgb{};avifRGBImageSetDefaults(&rgb,&source);
    rgb.format=AVIF_RGB_FORMAT_BGRA;rgb.depth=uint32_t(image.buffer.depth);rgb.alphaPremultiplied=AVIF_FALSE;
    rgb.avoidLibYUV=AVIF_TRUE;rgb.chromaUpsampling=AVIF_CHROMA_UPSAMPLING_BEST_QUALITY;rgb.maxThreads=decoder->maxThreads;
    rgb.pixels=image.buffer.pixels.data();rgb.rowBytes=uint32_t(image.buffer.stride());
    requireAvif(avifImageYUVToRGB(&source,&rgb),"AVIFを非乗算RGBへ変換できません。");
    if(source.icc.size)image.icc.assign(source.icc.data,source.icc.data+source.icc.size);
    if(source.exif.size){size_t offset{};if(avifGetExifTiffHeaderOffset(source.exif.data,source.exif.size,&offset)==AVIF_RESULT_OK && offset<source.exif.size)image.resolution=exifResolution({source.exif.data+offset,source.exif.size-offset});}
    image.multiplePages=decoder->imageCount>1 || decoder->imageSequenceTrackPresent!=AVIF_FALSE;
    // AVIF's clap/irot/imir are authoritative. Exif orientation is not applied.
    normalize(image,source);return image;
}
}
