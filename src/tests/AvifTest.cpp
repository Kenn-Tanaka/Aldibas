#include "io/WicImageIO.h"
#include <avif/avif.h>
#include <cstdio>
#include <memory>
#include <fstream>
#include <cmath>
#include <set>
#include <algorithm>
#include <cstring>
#include <chrono>
#include <psapi.h>

using namespace aldibas;
using Decoder=std::unique_ptr<avifDecoder,decltype(&avifDecoderDestroy)>;
Decoder read(const std::filesystem::path& path) {
    Decoder d(avifDecoderCreate(),avifDecoderDestroy);
    d->codecChoice=AVIF_CODEC_CHOICE_DAV1D;
    const auto name=path.string();
    if(avifDecoderSetIOFile(d.get(),name.c_str()) || avifDecoderParse(d.get()) || avifDecoderNextImage(d.get()))throw std::runtime_error("fixture decode failed");
    return d;
}
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
unsigned sample(const uint8_t* p,unsigned depth){if(depth==8)return *p;uint16_t v{};memcpy(&v,p,2);return v;}
std::vector<uint8_t> bytes(const std::filesystem::path& p){std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
void write(const std::filesystem::path& p,const std::vector<uint8_t>& data){std::ofstream f(p,std::ios::binary);f.write(reinterpret_cast<const char*>(data.data()),data.size());require(bool(f),"fixture write");}
size_t field(const std::vector<uint8_t>& data,const char* name){auto p=std::search(data.begin(),data.end(),name,name+4);require(p!=data.end(),"fixture property missing");return size_t(p-data.begin())+4;}
void corpus(const std::filesystem::path& folder,const std::filesystem::path& work){
    WicImageIO io;
    auto ten=bytes(folder/L"clop_irot_imor.avif");ten[field(ten,"irot")]=0;
    const auto unicode=work/L"透過_10bit.AVIF";write(unicode,ten);
    auto tenImage=io.load(unicode);auto tenRaw=read(unicode);
    require(tenImage.buffer.width==12 && tenImage.buffer.height==34 && tenImage.buffer.depth==16,"Unicode/case-insensitive AVIF path");
    std::set<unsigned> alphaLevels,rgbLevels;
    for(unsigned y=0;y<34;++y)for(unsigned x=0;x<12;++x){const auto& raw=*tenRaw->image;
        const auto a=sample(raw.alphaPlane+y*raw.alphaRowBytes+x*2,10);const auto actual=sample(tenImage.buffer.row(y)+x*8+6,16);
        require(actual==unsigned(std::lround(a*65535./1023)),"10bit alpha precision");alphaLevels.insert(actual%257);
        for(int c=0;c<3;++c)rgbLevels.insert(sample(tenImage.buffer.row(y)+x*8+c*2,16)%257);
    }
    require(alphaLevels.size()>2 && rgbLevels.size()>2,"10bit RGB/alpha collapsed to 8bit");
    const char* names[]{"white_1x1.avif","colors_sdr_srgb.avif","abc_color_irot_alpha_irot.avif","abc_color_irot_alpha_NOirot.avif","clop_irot_imor.avif","colors-animated-12bpc-keyframes-0-2-3.avif","weld_sato_12B_8B_q0.avif","colors-animated-8bpc-alpha-exif-xmp.avif","colors-animated-8bpc-depth-exif-xmp.avif","paris_icc_exif_xmp.avif","color_grid_alpha_nogrid.avif","sofa_grid1x5_420.avif","seine_sdr_gainmap_srgb_icc.avif","extended_pixi.avif"};
    for(auto name:names){
        auto d=read(folder/name);const auto& raw=*d->image;auto out=io.load(folder/name);
        require(out.buffer.depth==(raw.depth==8?8:16),"native depth lost");
        require(out.hasAlpha==bool(d->alphaPresent),"alpha flag lost");
        require(out.multiplePages==(d->imageCount>1 || d->imageSequenceTrackPresent),"sequence protection lost");
        require(out.icc.size()==raw.icc.size && (!raw.icc.size || !memcmp(out.icc.data(),raw.icc.data,raw.icc.size)),"ICC bytes changed");
        if(raw.yuvFormat==AVIF_PIXEL_FORMAT_YUV444 && !(raw.transformFlags&(AVIF_TRANSFORM_IROT|AVIF_TRANSFORM_IMIR|AVIF_TRANSFORM_CLAP))){
            // Independent BT.601 reconstruction, not avifImageYUVToRGB.
            require(raw.matrixCoefficients==2 || raw.matrixCoefficients==6,"unexpected reference matrix");
            const double max=(1u<<raw.depth)-1,shift=double(1u<<(raw.depth-8));std::set<unsigned> low;
            for(unsigned y=0;y<raw.height;++y)for(unsigned x=0;x<raw.width;++x){
                const auto at=[&](int c){return sample(raw.yuvPlanes[c]+size_t(y)*raw.yuvRowBytes[c]+x*(raw.depth>8?2:1),raw.depth);};
                const bool full=raw.yuvRange==AVIF_RANGE_FULL;
                const double Y=(at(0)-(full?0:16*shift))/(full?max:219*shift);
                const double cb=(double(at(1))-(1u<<(raw.depth-1)))/(full?max:224*shift),cr=(double(at(2))-(1u<<(raw.depth-1)))/(full?max:224*shift);
                const double r=Y+1.402*cr,b=Y+1.772*cb,g=(Y-.299*r-.114*b)/.587;
                const double values[]{b,g,r};const auto p=out.buffer.row(y)+size_t(x)*out.buffer.pixelBytes();
                const unsigned target=out.buffer.depth==8?255:65535;
                for(int c=0;c<3;++c){const auto actual=sample(p+c*out.buffer.depth/8,out.buffer.depth);const auto expected=std::lround(std::clamp(values[c],0.,1.)*target);require(std::abs(double(actual)-expected)<=2,"independent native YUV/RGB reference");low.insert(actual%257);}
                unsigned a=target;if(d->alphaPresent){auto alpha=sample(raw.alphaPlane+size_t(y)*raw.alphaRowBytes+x*(raw.depth>8?2:1),raw.depth);a=unsigned(std::lround(alpha*double(target)/max));}
                require(sample(p+3*out.buffer.depth/8,out.buffer.depth)==a,"alpha scaling/straight data");
            }
            if(raw.depth>8)require(low.size()>2,"10/12bit data collapsed to 8bit");
        }
        const auto png=work/L"roundtrip.png";io.save(png,out);auto restored=io.load(png);
        require(restored.buffer.pixels==out.buffer.pixels && restored.buffer.depth==out.buffer.depth && restored.hasAlpha==out.hasAlpha && restored.icc==out.icc,"native PNG roundtrip");
        ImageDocument document(out,folder/name);document.transform(Transform::FlipH);require(document.undo() && document.image().buffer.pixels==out.buffer.pixels,"AVIF Undo changed source");
        const auto protectedPath=work/L"protected.avif";write(protectedPath,bytes(folder/name));const auto before=bytes(protectedPath);bool rejected=false;
        try{io.save(protectedPath,out);}catch(const std::invalid_argument&){rejected=true;}require(rejected && bytes(protectedPath)==before,"AVIF source overwritten by unsupported save");
        printf("PASS %s native=%d ICC=%zu sequence=%d\n",name,out.buffer.depth,out.icc.size(),out.multiplePages);
    }
    // Use forward coordinate mapping, independently of the decoder's inverse mapping.
    auto encoded=bytes(folder/L"clop_irot_imor.avif");
    auto rotation=field(encoded,"irot");encoded[rotation]=0;
    auto mirror=field(encoded,"imor");encoded[mirror-2]='i'; // imor -> imir
    auto aperture=field(encoded,"clop");encoded[aperture-2]='a'; // clop -> clap
    const auto association=field(encoded,"ipma");
    encoded[association+15]=0x85;encoded[association+17]=0x87; // clap and imir must be essential.
    auto plain=encoded;plain[aperture-2]='o';plain[mirror-2]='o';plain[association+15]=5;plain[association+17]=7;
    write(work/L"plain.avif",plain);auto full=io.load(work/L"plain.avif");
    for(int turn=0;turn<4;++turn)for(int axis=0;axis<2;++axis){
        encoded[rotation]=uint8_t(turn);encoded[mirror]=uint8_t(axis);const auto p=work/L"transformed.avif";write(p,encoded);auto im=io.load(p);
        const int w=8,h=10,ow=(turn%2)?h:w,oh=(turn%2)?w:h;require(im.buffer.width==ow && im.buffer.height==oh,"clean aperture dimensions");
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){int tx=x,ty=y;switch(turn){case 1:tx=y;ty=w-1-x;break;case 2:tx=w-1-x;ty=h-1-y;break;case 3:tx=h-1-y;ty=x;break;}if(axis==0)ty=oh-1-ty;else tx=ow-1-tx;
            require(!memcmp(im.buffer.row(ty)+tx*8,full.buffer.row(y+6)+(x+4)*8,8),"clap/irot/imir order or orientation");}
    }
    const char* bad[]{"alpha_noispe.avif","sofa_grid1x5_420_dimg_repeat.avif","colors_hdr_srgb.avif","colors_text_wcg_sdr_rec2020.avif","draw_points_idat.avif"};
    for(auto name:bad){bool rejected=false;try{io.load(folder/name);}catch(const std::exception&){rejected=true;}require(rejected,"unsupported/corrupt corpus accepted");}
    auto valid=bytes(folder/L"colors_sdr_srgb.avif");
    for(size_t length:{size_t(0),size_t(12),size_t(200),valid.size()/2}){auto truncated=valid;truncated.resize(length);write(work/L"truncated.avif",truncated);bool rejected=false;try{io.load(work/L"truncated.avif");}catch(const std::exception&){rejected=true;}require(rejected,"truncated input accepted");}
    auto tooBig=valid;const auto ispe=field(tooBig,"ispe");tooBig[ispe+4]=0x7f;write(work/L"oversize.avif",tooBig);bool rejected=false;try{io.load(work/L"oversize.avif");}catch(const std::exception&){rejected=true;}require(rejected,"oversize metadata accepted");
    printf("PASS transforms=8 unsupported=5 truncated=4 oversize=1\n");
}
void reference(const std::filesystem::path& folder){
    WicImageIO io;
    for(int orientation=1;orientation<=8;++orientation){
        const auto name=std::to_wstring(orientation);auto im=io.load(folder/(name+L".avif"));auto ref=io.load(folder/(name+L".png"));
        require(im.buffer.width==ref.buffer.width && im.buffer.height==ref.buffer.height && im.buffer.depth==8,"Pillow orientation reference dimensions");
        require(im.icc==ref.icc && !im.icc.empty(),"Pillow ICC reference");
        require(im.resolution.has_value(),"AVIF Exif dpi missing");const bool swap=orientation>=5;
        require(std::abs(im.resolution->x-(swap?150:300))<.001 && std::abs(im.resolution->y-(swap?300:150))<.001,"dpi rotation or precision");
        for(size_t p=0;p<im.buffer.pixels.size();++p)require(std::abs(int(im.buffer.pixels[p])-ref.buffer.pixels[p])<=(p%4==3?0:2),"Pillow AVIF independent pixel/alpha reference");
        printf("PASS independent orientation=%d dpi=%g/%g\n",orientation,im.resolution->x,im.resolution->y);
    }
}
int wmain(int argc,wchar_t** argv) {
    try {
        WicImageIO io;
        if(argc==3 && std::wstring_view(argv[1])==L"--measure"){
            PROCESS_MEMORY_COUNTERS_EX before{},after{};before.cb=sizeof(before);after.cb=sizeof(after);
            require(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&before),sizeof(before))!=FALSE,"memory before");
            const auto start=std::chrono::steady_clock::now();auto im=io.load(argv[2]);
            const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
            require(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&after),sizeof(after))!=FALSE,"memory after");
            printf("{\"width\":%d,\"height\":%d,\"depth\":%d,\"alpha\":%d,\"decode_ms\":%.3f,\"before_working_set\":%zu,\"after_working_set\":%zu,\"peak_working_set\":%zu,\"private_bytes\":%zu}\n",im.buffer.width,im.buffer.height,im.buffer.depth,im.hasAlpha,elapsed,size_t(before.WorkingSetSize),size_t(after.WorkingSetSize),size_t(after.PeakWorkingSetSize),size_t(after.PrivateUsage));return 0;
        }
        if(argc==3 && std::wstring_view(argv[1])==L"--inspect") {
            for(const auto& f:std::filesystem::directory_iterator(argv[2]))if(f.path().extension()==L".avif"){
                try{auto d=read(f.path());auto& i=*d->image;
                    printf("%s %ux%u depth%u format%d CICP=%d/%d/%d ICC%zu alpha%d count%d transforms%u turn%u mirror%u ",f.path().filename().string().c_str(),i.width,i.height,i.depth,i.yuvFormat,i.colorPrimaries,i.transferCharacteristics,i.matrixCoefficients,i.icc.size,d->alphaPresent,d->imageCount,i.transformFlags,i.irot.angle,i.imir.axis);
                    try {auto output=io.load(f.path());printf("OK %dx%d/%d\n",output.buffer.width,output.buffer.height,output.buffer.depth);}catch(const std::exception& e){printf("REJECT %s\n",e.what());}
                }catch(const std::exception& e){printf("%s INVALID %s\n",f.path().filename().string().c_str(),e.what());}
            }return 0;
        }
        require(SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)),"COM initialization");
        if(argc==4 && std::wstring_view(argv[1])==L"--corpus"){std::filesystem::create_directories(argv[3]);corpus(argv[2],argv[3]);}
        else if(argc==3 && std::wstring_view(argv[1])==L"--reference")reference(argv[2]);
        else throw std::runtime_error("invalid AVIF test arguments");
        for(int id=303;id<=308;++id){auto r=FindResourceW(nullptr,MAKEINTRESOURCEW(id),RT_RCDATA);require(r && SizeofResource(nullptr,r)>100,"missing static codec license resource");}
        require(avifCodecName(AVIF_CODEC_CHOICE_DAV1D,AVIF_CODEC_FLAG_CAN_DECODE)!=nullptr && avifCodecName(AVIF_CODEC_CHOICE_AUTO,AVIF_CODEC_FLAG_CAN_ENCODE)==nullptr,"static decoder-only configuration");
        CoUninitialize();return 0;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}
}
