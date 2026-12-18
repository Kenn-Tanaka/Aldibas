#include "WicImageIO.h"
#include "ResolutionMetadata.h"
#include "core/BackgroundJob.h"
#include <csetjmp>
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
constexpr size_t IccChunkPayload=65533-14;

void validateJpeg(const PngImage& image,const JpegOptions& options) {
    if (options.quality<1 || options.quality>100 || options.sampling<0 || options.sampling>2)
        throw std::invalid_argument("JPEG保存設定が不正です。");
    size_t chunks=(image.icc.size()+IccChunkPayload-1)/IccChunkPayload;
    if (chunks>255) throw std::length_error("ICCがJPEGの上限を超えています。");
}

#pragma warning(push)
#pragma warning(disable: 4324 4611)
struct JpegError {
    jpeg_error_mgr pub{};
    std::jmp_buf jump{};
    char detail[JMSG_LENGTH_MAX]{};
};

// Pure-POD frame around setjmp/longjmp so libjpeg errors never throw C++ exceptions across extern "C".
bool compressJpegStream(jpeg_compress_struct& encoder,JpegError& errors,FILE* stream,const PngImage& image,
                        const JpegOptions& options,const BYTE* exifData,size_t exifSize,
                        BYTE* markerBuffer,BYTE* rowBuffer,const std::stop_token* stop,bool& cancelled) noexcept {
    encoder.err=jpeg_std_error(&errors.pub);
    errors.pub.error_exit=[](j_common_ptr info) {
        auto* err=reinterpret_cast<JpegError*>(info->err);
        info->err->format_message(info,err->detail);
        std::longjmp(err->jump,1);
    };
    if (setjmp(errors.jump)!=0) return false;

    jpeg_create_compress(&encoder);
    jpeg_stdio_dest(&encoder,stream);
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
    if (exifData && exifSize)
        jpeg_write_marker(&encoder,JPEG_APP0+1,exifData,unsigned(exifSize));

    const size_t chunks=(image.icc.size()+IccChunkPayload-1)/IccChunkPayload;
    for (size_t i=0;i<chunks;++i) {
        const size_t bytes=std::min(IccChunkPayload,image.icc.size()-i*IccChunkPayload);
        std::memcpy(markerBuffer,"ICC_PROFILE",12);
        markerBuffer[12]=BYTE(i+1);
        markerBuffer[13]=BYTE(chunks);
        std::memcpy(markerBuffer+14,image.icc.data()+i*IccChunkPayload,bytes);
        jpeg_write_marker(&encoder,JPEG_APP0+2,markerBuffer,unsigned(14+bytes));
    }
    const BYTE* base=image.buffer.pixels.data();
    const size_t stride=image.buffer.stride();
    const size_t pixelBytes=image.buffer.pixelBytes();
    for (int y=0;y<image.buffer.height;++y) {
        if (stop->stop_requested()) { cancelled=true; return false; }
        const BYTE* pixel=base+size_t(y)*stride;
        for (int x=0;x<image.buffer.width;++x,pixel+=pixelBytes) {
            const auto rgb=jpegPixel(pixel,image.buffer.depth,options);
            std::memcpy(rowBuffer+size_t(x)*3,rgb.data(),3);
        }
        JSAMPROW ptr=rowBuffer;
        jpeg_write_scanlines(&encoder,&ptr,1);
#ifdef ALDIBAS_BATCH_OUTPUT_TEST
        if(y==0&&testBatchOutput(1,0))ERREXIT(&encoder,JERR_FILE_WRITE);
#endif
    }
    if (stop->stop_requested()) { cancelled=true; return false; }
    jpeg_finish_compress(&encoder);
    return true;
}
#pragma warning(pop)

void encodeJpegFile(FILE* stream,const PngImage& image,const JpegOptions& options,std::stop_token stop={}){
    std::unique_ptr<FILE,decltype(&fclose)> file(stream,fclose);
#ifdef ALDIBAS_BATCH_OUTPUT_TEST
    testBatchOutput(0,0); // May simulate allocation failure after opening output.
#endif
    const size_t chunks=(image.icc.size()+IccChunkPayload-1)/IccChunkPayload;
    const auto exif=image.resolution ? resolutionExif(*image.resolution) : std::vector<BYTE>{};
    std::vector<BYTE> marker(chunks ? 14+std::min(IccChunkPayload,image.icc.size()) : 0);
    std::vector<BYTE> row(size_t(image.buffer.width)*3);
    jpeg_compress_struct encoder{};
    JpegError errors{};
    struct Cleanup { jpeg_compress_struct& c; ~Cleanup(){ jpeg_destroy_compress(&c); } } cleanup{encoder};
    bool cancelled{};
    const bool ok=compressJpegStream(encoder,errors,file.get(),image,options,
        exif.empty()?nullptr:exif.data(),exif.size(),
        marker.empty()?nullptr:marker.data(),row.data(),&stop,cancelled);
    if (cancelled) throw OperationCancelled{};
    if (!ok) throw std::runtime_error(errors.detail[0] ? errors.detail : "JPEGエンコードに失敗しました。");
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
    validateJpeg(image,options);FILE* file{};if(_wfopen_s(&file,path.c_str(),L"wb")!=0||!file)throw std::runtime_error("JPEG保存先を開けません。");encodeJpegFile(file,image,options);
}
void encodeJpegHandle(HANDLE output,const PngImage& image,const JpegOptions& options,std::stop_token stop){
    checkCancellation(stop);validateJpeg(image,options);LARGE_INTEGER length{};if(!GetFileSizeEx(output,&length)||length.QuadPart!=0)throw std::invalid_argument("JPEG出力には空の一時ファイルが必要です。");
    LARGE_INTEGER start{};if(!SetFilePointerEx(output,start,nullptr,FILE_BEGIN))check(HRESULT_FROM_WIN32(GetLastError()),"JPEG出力位置を設定できません。");
    HANDLE duplicate{};if(!DuplicateHandle(GetCurrentProcess(),output,GetCurrentProcess(),&duplicate,0,FALSE,DUPLICATE_SAME_ACCESS))check(HRESULT_FROM_WIN32(GetLastError()),"JPEG出力ハンドルを複製できません。");
    const auto fd=_open_osfhandle(reinterpret_cast<intptr_t>(duplicate),_O_WRONLY|_O_BINARY);if(fd==-1){CloseHandle(duplicate);throw std::runtime_error("JPEG出力を開けません。");}
    auto* file=_fdopen(fd,"wb");if(!file){_close(fd);throw std::runtime_error("JPEG出力ストリームを作成できません。");}encodeJpegFile(file,image,options,stop);
}

}
