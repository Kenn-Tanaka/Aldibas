#include "WicImageIO.h"
#include "ResolutionMetadata.h"
#include "core/BackgroundJob.h"
#include <cstdio>
#include <cstring>
#include <memory>
#include <io.h>
#include <fcntl.h>
#include <stdexcept>
extern "C" {
#include <jpeglib.h>
#ifdef ALDIBAS_BATCH_OUTPUT_TEST
#include <jerror.h>
#endif
}

namespace aldibas {
#ifdef ALDIBAS_BATCH_OUTPUT_TEST
int testBatchOutput(int stage,int result);
#endif
bool isJpegPath(const std::filesystem::path& path) {
    auto ext=path.extension().wstring();
    return !_wcsicmp(ext.c_str(),L".jpg") || !_wcsicmp(ext.c_str(),L".jpeg");
}

std::array<BYTE,3> jpegPixel(const BYTE* pixel,int depth,const JpegOptions& options) {
    const unsigned unit=depth/8;
    const unsigned maximum=(1u<<depth)-1;
    std::uint16_t alpha{};
    std::memcpy(&alpha,pixel+3*unit,unit);
    std::array<BYTE,3> rgb{};
    for (int c=0;c<3;++c) {
        std::uint16_t value{};
        std::memcpy(&value,pixel+(2-c)*unit,unit);
        const std::uint64_t mixed=std::uint64_t(value)*alpha*255 +
            std::uint64_t(options.background[c])*(maximum-alpha)*maximum;
        const std::uint64_t divisor=std::uint64_t(maximum)*maximum;
        rgb[c]=BYTE((mixed+divisor/2)/divisor);
    }
    return rgb;
}

namespace {
void validateJpeg(const PngImage& image,const JpegOptions& options) {
    if (options.quality<1 || options.quality>100 || options.sampling<0 || options.sampling>2)
        throw std::invalid_argument("JPEG保存設定が不正です。");
    constexpr size_t payload=65533-14;
    size_t chunks=(image.icc.size()+payload-1)/payload;
    if (chunks>255) throw std::length_error("ICCがJPEGの上限を超えています。");
}
void encodeJpegFile(FILE* stream,const PngImage& image,const JpegOptions& options,std::stop_token stop={}){
    std::unique_ptr<FILE,decltype(&fclose)> file(stream,fclose);
#ifdef ALDIBAS_BATCH_OUTPUT_TEST
    testBatchOutput(0,0); // May simulate allocation failure after opening output.
#endif
    constexpr size_t payload=65533-14;
    const size_t chunks=(image.icc.size()+payload-1)/payload;
    jpeg_compress_struct encoder{};
    jpeg_error_mgr errors{};
    encoder.err=jpeg_std_error(&errors);
    errors.error_exit=[](j_common_ptr info) {
        char detail[JMSG_LENGTH_MAX]{};
        info->err->format_message(info,detail);
        throw std::runtime_error(detail);
    };
    struct Cleanup { jpeg_compress_struct& c; ~Cleanup(){ jpeg_destroy_compress(&c); } } cleanup{encoder};
    jpeg_create_compress(&encoder);
    jpeg_stdio_dest(&encoder,file.get());
    encoder.image_width=image.buffer.width;
    encoder.image_height=image.buffer.height;
    encoder.input_components=3;
    encoder.in_color_space=JCS_RGB;
    jpeg_set_defaults(&encoder);
    jpeg_set_quality(&encoder,options.quality,TRUE);
    encoder.comp_info[0].h_samp_factor=options.sampling==0 ? 1 : 2;
    encoder.comp_info[0].v_samp_factor=options.sampling==2 ? 2 : 1;
    if (options.progressive) jpeg_simple_progression(&encoder);
    jpeg_start_compress(&encoder,TRUE);
    if (image.resolution) {
        const auto metadata=resolutionExif(*image.resolution);
        jpeg_write_marker(&encoder,JPEG_APP0+1,metadata.data(),unsigned(metadata.size()));
    }
    for (size_t i=0;i<chunks;++i) {
        size_t bytes=std::min(payload,image.icc.size()-i*payload);
        std::vector<BYTE> marker(14+bytes);
        std::memcpy(marker.data(),"ICC_PROFILE",12);
        marker[12]=BYTE(i+1); marker[13]=BYTE(chunks);
        std::memcpy(marker.data()+14,image.icc.data()+i*payload,bytes);
        jpeg_write_marker(&encoder,JPEG_APP0+2,marker.data(),unsigned(marker.size()));
    }
    std::vector<BYTE> row(size_t(image.buffer.width)*3);
    for (int y=0;y<image.buffer.height;++y) {
        checkCancellation(stop);
        auto pixel=image.buffer.row(y);
        for (int x=0;x<image.buffer.width;++x,pixel+=image.buffer.pixelBytes()) {
            auto rgb=jpegPixel(pixel,image.buffer.depth,options);
            std::memcpy(row.data()+size_t(x)*3,rgb.data(),3);
        }
        auto ptr=row.data();
        jpeg_write_scanlines(&encoder,&ptr,1);
#ifdef ALDIBAS_BATCH_OUTPUT_TEST
        if(y==0&&testBatchOutput(1,0))ERREXIT(&encoder,JERR_FILE_WRITE);
#endif
    }
    checkCancellation(stop);
    jpeg_finish_compress(&encoder);
    checkCancellation(stop);
    auto flushed=fflush(file.get());
#ifdef ALDIBAS_BATCH_OUTPUT_TEST
    flushed=testBatchOutput(2,flushed);
#endif
    if(flushed!=0)throw std::runtime_error("JPEGの書き込みを完了できません。");
    auto closed=fclose(file.release());
#ifdef ALDIBAS_BATCH_OUTPUT_TEST
    closed=testBatchOutput(3,closed);
#endif
    if(closed!=0)throw std::runtime_error("JPEGの出力を閉じられません。");
}
} // namespace
void encodeJpeg(const std::filesystem::path& path,const PngImage& image,const JpegOptions& options){
    validateJpeg(image,options);auto* file=_wfopen(path.c_str(),L"wb");if(!file)throw std::runtime_error("JPEG保存先を開けません。");encodeJpegFile(file,image,options);
}
void encodeJpegHandle(HANDLE output,const PngImage& image,const JpegOptions& options,std::stop_token stop){
    checkCancellation(stop);validateJpeg(image,options);LARGE_INTEGER length{};if(!GetFileSizeEx(output,&length)||length.QuadPart!=0)throw std::invalid_argument("JPEG出力には空の一時ファイルが必要です。");
    LARGE_INTEGER start{};if(!SetFilePointerEx(output,start,nullptr,FILE_BEGIN))check(HRESULT_FROM_WIN32(GetLastError()),"JPEG出力位置を設定できません。");
    HANDLE duplicate{};if(!DuplicateHandle(GetCurrentProcess(),output,GetCurrentProcess(),&duplicate,0,FALSE,DUPLICATE_SAME_ACCESS))check(HRESULT_FROM_WIN32(GetLastError()),"JPEG出力ハンドルを複製できません。");
    const auto fd=_open_osfhandle(reinterpret_cast<intptr_t>(duplicate),_O_WRONLY|_O_BINARY);if(fd==-1){CloseHandle(duplicate);throw std::runtime_error("JPEG出力を開けません。");}
    auto* file=_fdopen(fd,"wb");if(!file){_close(fd);throw std::runtime_error("JPEG出力ストリームを作成できません。");}encodeJpegFile(file,image,options,stop);
}

}
