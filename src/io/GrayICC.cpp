#include "WicImageIO.h"
#include "core/BackgroundJob.h"
#include <icm.h>
#include <cstring>
#include <format>
#include <stdexcept>

namespace aldibas {
namespace {
struct ProfileHandle {
    HPROFILE value{};
    ~ProfileHandle() { if (value) CloseColorProfile(value); }
};
struct TransformHandle {
    HTRANSFORM value{};
    ~TransformHandle() { if (value) DeleteColorTransform(value); }
};
void requireColor(bool success,const char* message) {
    if (!success) throw std::runtime_error(std::format("{} (Windows error {})",message,GetLastError()));
}
}

PngImage prepareCompositeSource(const PngImage& source,const PngImage& destination,std::stop_token stop) {
    checkCancellation(stop);
    PngImage result{ImageBuffer(source.buffer.width,source.buffer.height,destination.buffer.depth),source.hasAlpha,destination.icc};
    ProfileHandle input,output;
    TransformHandle transform;
    auto open=[](const std::vector<uint8_t>& icc) {
        if(!icc.empty()) {
            PROFILE profile{PROFILE_MEMBUFFER,const_cast<uint8_t*>(icc.data()),DWORD(icc.size())};
            return OpenColorProfileW(&profile,PROFILE_READ,FILE_SHARE_READ,OPEN_EXISTING);
        }
        DWORD bytes{};
        GetStandardColorSpaceProfileW(nullptr,LCS_sRGB,nullptr,&bytes);
        requireColor(bytes>0 && bytes<=65536,"sRGBプロファイルを取得できません。");
        std::vector<wchar_t> name((bytes+1)/sizeof(wchar_t));
        requireColor(GetStandardColorSpaceProfileW(nullptr,LCS_sRGB,name.data(),&bytes)!=FALSE,"sRGBプロファイルを取得できません。");
        PROFILE profile{PROFILE_FILENAME,name.data(),bytes};
        return OpenColorProfileW(&profile,PROFILE_READ,FILE_SHARE_READ,OPEN_EXISTING);
    };
    if(source.icc!=destination.icc) {
        input.value=open(source.icc); output.value=open(destination.icc);
        requireColor(input.value && output.value,"合成用のICCプロファイルを開けません。");
        auto profileData=[](HPROFILE profile) {
            DWORD bytes{}; GetColorProfileFromHandle(profile,nullptr,&bytes);
            requireColor(bytes>=128 && bytes<=64*1024*1024,"合成用ICCのサイズが不正です。");
            std::vector<BYTE> data(bytes);
            requireColor(GetColorProfileFromHandle(profile,data.data(),&bytes)!=FALSE,"合成用ICCを読み取れません。");
            data.resize(bytes); return data;
        };
        // An untagged sRGB source and an explicitly tagged standard sRGB image
        // can refer to identical profiles. Avoid a lossy CMM round trip in that case.
        if(profileData(input.value)!=profileData(output.value)) {
            HPROFILE profiles[]{input.value,output.value}; DWORD intent=INTENT_RELATIVE_COLORIMETRIC;
            transform.value=CreateMultiProfileTransform(profiles,2,&intent,1,BEST_MODE,0);
            requireColor(transform.value!=nullptr,"合成用の色変換を作成できません。");
        }
    }
    constexpr size_t batch=4096;
    std::vector<COLOR> from(batch),to(batch);
    const int inputUnit=source.buffer.depth/8,outputUnit=result.buffer.depth/8;
    const size_t count=size_t(source.buffer.width)*source.buffer.height;
    for(size_t first=0;first<count;first+=batch) {
        checkCancellation(stop);
        const auto n=std::min(batch,count-first);
        for(size_t i=0;i<n;++i) {
            const auto* p=source.buffer.pixels.data()+(first+i)*source.buffer.pixelBytes();
            WORD values[4]{};
            for(int c=0;c<4;++c) { std::memcpy(&values[c],p+c*inputUnit,inputUnit); if(inputUnit==1) values[c]*=257; }
            from[i].rgb={values[2],values[1],values[0]};
            auto* out=result.buffer.pixels.data()+(first+i)*result.buffer.pixelBytes();
            WORD alpha=source.hasAlpha?values[3]:65535;
            if(outputUnit==1) alpha=WORD((unsigned(alpha)+128)/257);
            std::memcpy(out+3*outputUnit,&alpha,outputUnit);
        }
        if(transform.value) requireColor(TranslateColors(transform.value,from.data(),DWORD(n),COLOR_RGB,to.data(),COLOR_RGB)!=FALSE,"合成元の色変換に失敗しました。");
        for(size_t i=0;i<n;++i) {
            const auto& rgb=(transform.value?to:from)[i].rgb;
            WORD values[]{rgb.blue,rgb.green,rgb.red};
            auto* out=result.buffer.pixels.data()+(first+i)*result.buffer.pixelBytes();
            for(int c=0;c<3;++c) {
                if(outputUnit==1) values[c]=WORD((unsigned(values[c])+128)/257);
                std::memcpy(out+c*outputUnit,&values[c],outputUnit);
            }
        }
    }
    checkCancellation(stop);
    return result;
}

void convertGrayToRgb(PngImage& image) {
    if (image.icc.size()<128 || std::memcmp(image.icc.data()+16,"GRAY",4)!=0)
        throw std::runtime_error("グレーPNGのICC色空間がGRAYではありません。");
    PROFILE input{PROFILE_MEMBUFFER,image.icc.data(),DWORD(image.icc.size())};
    ProfileHandle gray{OpenColorProfileW(&input,PROFILE_READ,FILE_SHARE_READ,OPEN_EXISTING)};
    requireColor(gray.value!=nullptr,"グレーICCを開けません。");
    DWORD nameBytes{};
    GetStandardColorSpaceProfileW(nullptr,LCS_sRGB,nullptr,&nameBytes);
    requireColor(nameBytes>0 && nameBytes<=65536,"sRGBプロファイルの場所を取得できません。");
    std::vector<wchar_t> name((nameBytes+sizeof(wchar_t)-1)/sizeof(wchar_t));
    requireColor(GetStandardColorSpaceProfileW(nullptr,LCS_sRGB,name.data(),&nameBytes)!=FALSE,
                 "sRGBプロファイルを取得できません。");
    PROFILE output{PROFILE_FILENAME,name.data(),nameBytes};
    ProfileHandle srgb{OpenColorProfileW(&output,PROFILE_READ,FILE_SHARE_READ,OPEN_EXISTING)};
    requireColor(srgb.value!=nullptr,"sRGBプロファイルを開けません。");
    DWORD profileBytes{};
    GetColorProfileFromHandle(srgb.value,nullptr,&profileBytes);
    requireColor(profileBytes>=128 && profileBytes<=64*1024*1024,"sRGBプロファイルサイズが不正です。");
    std::vector<BYTE> rgbProfile(profileBytes);
    requireColor(GetColorProfileFromHandle(srgb.value,rgbProfile.data(),&profileBytes)!=FALSE,
                 "sRGBプロファイルを読み取れません。");
    rgbProfile.resize(profileBytes);
    requireColor(std::memcmp(rgbProfile.data()+16,"RGB ",4)==0,"sRGBの出力プロファイルがRGBではありません。");
    HPROFILE profiles[]{gray.value,srgb.value};
    DWORD intent=INTENT_RELATIVE_COLORIMETRIC;
    TransformHandle transform{CreateMultiProfileTransform(profiles,2,&intent,1,BEST_MODE,0)};
    requireColor(transform.value!=nullptr,"グレーICCからsRGBへの色変換を作成できません。");
    const bool deep=image.buffer.depth==16;
    const DWORD count=deep ? 65536 : 256;
    std::vector<COLOR> from(count),to(count);
    for (DWORD i=0;i<count;++i) from[i].gray.gray=WORD(deep ? i : i*257);
    requireColor(TranslateColors(transform.value,from.data(),count,COLOR_GRAY,to.data(),COLOR_RGB)!=FALSE,
                 "グレーICCからsRGBへ変換できません。");
    // Transform a gray ramp once; copy RGB from the lookup table without touching alpha.
    auto& buffer=image.buffer;
    const int unit=deep ? 2 : 1;
    for (std::size_t p=0;p<buffer.pixels.size();p+=buffer.pixelBytes()) {
        WORD sample{};
        std::memcpy(&sample,buffer.pixels.data()+p,unit);
        const auto& rgb=to[sample].rgb;
        const WORD values[]{rgb.blue,rgb.green,rgb.red};
        for (int c=0;c<3;++c) {
            if (deep) std::memcpy(buffer.pixels.data()+p+c*2,&values[c],2);
            else buffer.pixels[p+c]=BYTE((unsigned(values[c])+128)/257);
        }
    }
    image.icc=std::move(rgbProfile);
}
}
