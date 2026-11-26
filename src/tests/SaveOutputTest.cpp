#include "io/SaveOutput.h"
#include "io/WicImageIO.h"
#include <windows.h>
#include <gdiplus.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <utility>
#include <vector>

using namespace aldibas;
namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
void writeBe32(std::vector<std::uint8_t>& bytes,size_t at,std::uint32_t value) {
    for(int i=0;i<4;++i) bytes.at(at+size_t(i))=std::uint8_t(value>>(24-8*i));
}
void appendBe32(std::vector<std::uint8_t>& bytes,std::uint32_t value) {
    const size_t at=bytes.size();bytes.resize(at+4);writeBe32(bytes,at,value);
}
std::vector<std::uint8_t> linearRgbProfile() {
    using Tag=std::pair<std::array<char,4>,std::vector<std::uint8_t>>;
    auto xyz=[](std::array<std::int32_t,3> values) {
        std::vector<std::uint8_t> out{'X','Y','Z',' ',0,0,0,0};
        for(auto value:values) appendBe32(out,std::uint32_t(value));
        return out;
    };
    auto curve=[] {
        std::vector<std::uint8_t> out{'c','u','r','v',0,0,0,0};
        appendBe32(out,1);out.push_back(1);out.push_back(0);return out;
    };
    auto desc=[] {
        const char text[]="Aldibas generated linear RGB test profile";
        std::vector<std::uint8_t> out{'d','e','s','c',0,0,0,0};
        appendBe32(out,sizeof(text));out.insert(out.end(),text,text+sizeof(text));out.resize(out.size()+78);return out;
    };
    auto copyright=[] {
        const char text[]="Public domain test fixture";
        std::vector<std::uint8_t> out{'t','e','x','t',0,0,0,0};
        out.insert(out.end(),text,text+sizeof(text));return out;
    };
    std::vector<Tag> tags{
        {{{'r','X','Y','Z'}},xyz({28611,14582,913})},
        {{{'g','X','Y','Z'}},xyz({25236,46981,6363})},
        {{{'b','X','Y','Z'}},xyz({9370,3973,46869})},
        {{{'w','t','p','t'}},xyz({63190,65536,54061})},
        {{{'r','T','R','C'}},curve()},{{{'g','T','R','C'}},curve()},{{{'b','T','R','C'}},curve()},
        {{{'d','e','s','c'}},desc()},{{{'c','p','r','t'}},copyright()}
    };
    std::vector<std::uint8_t> profile(128,0);
    profile[8]=2;profile[9]=0x10;
    std::memcpy(profile.data()+12,"mntr",4);std::memcpy(profile.data()+16,"RGB ",4);
    std::memcpy(profile.data()+20,"XYZ ",4);profile[24]=7;profile[25]=0xea;profile[27]=1;
    std::memcpy(profile.data()+36,"acsp",4);std::memcpy(profile.data()+40,"MSFT",4);
    writeBe32(profile,64,1);writeBe32(profile,68,63190);writeBe32(profile,72,65536);writeBe32(profile,76,54061);
    appendBe32(profile,std::uint32_t(tags.size()));
    const size_t tableStart=profile.size();profile.resize(profile.size()+12*tags.size());
    for(size_t i=0;i<tags.size();++i) {
        const size_t entry=tableStart+12*i;
        std::memcpy(profile.data()+entry,tags[i].first.data(),4);
        writeBe32(profile,entry+4,std::uint32_t(profile.size()));
        writeBe32(profile,entry+8,std::uint32_t(tags[i].second.size()));
        profile.insert(profile.end(),tags[i].second.begin(),tags[i].second.end());
        while(profile.size()%4)profile.push_back(0);
    }
    writeBe32(profile,0,std::uint32_t(profile.size()));return profile;
}
std::uint16_t readSample(const ImageBuffer& image,int x,int channel) {
    const auto* p=image.row(0)+size_t(x)*image.pixelBytes()+size_t(channel)*(image.depth/8);
    if(image.depth==8)return *p;
    std::uint16_t value{};std::memcpy(&value,p,2);return value;
}
std::uint16_t convertSample(std::uint16_t value,int sourceDepth,int outputDepth) {
    if(sourceDepth==outputDepth)return value;
    if(sourceDepth==8&&outputDepth==16)return std::uint16_t(value*257);
    return std::uint16_t((std::uint32_t(value)+128)/257);
}

void expect(const wchar_t* extension, int depth, bool hasAlpha, bool png8, SaveFormat format,
            SavePixelModel pixels, int bitsPerChannel, int channelCount, SaveAlphaModel alpha,
            bool reduced, bool lossy) {
    PngImage image{ImageBuffer(1, 1, depth), hasAlpha, {}};
    IndexedOptions indexed;
    indexed.png8 = png8;
    WebPOptions webp;
    const auto info = describeSaveOutput(std::filesystem::path(std::wstring(L"sample") + extension), image, indexed, webp);
    require(info.format == format, "format");
    require(info.pixels == pixels, "pixel model");
    require(info.bitsPerChannel == bitsPerChannel && info.channelCount == channelCount, "output depth");
    require(info.alpha == alpha, "alpha model");
    require(info.reducesChannelDepth == reduced, "channel precision");
    require(info.lossyColorEncoding == lossy, "lossy encoding");
}
}

void verifyEncoderDepths() {
    const auto folder = std::filesystem::temp_directory_path() /
        (L"aldibas-save-output-" + std::to_wstring(GetCurrentProcessId()));
    if (!std::filesystem::create_directory(folder)) throw std::runtime_error("temporary folder");
    struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code error; std::filesystem::remove_all(path, error); } } cleanup{folder};

    WicImageIO io;
    for (int depth : {8, 16}) for (bool sourceAlpha : {false, true}) {
        PngImage image{ImageBuffer(3, 2, depth), sourceAlpha, {}};
        const int unit = depth / 8;
        const std::uint16_t samples[4][4] = {
            {0, 12000, 65535, 0}, {7000, 33000, 51000, 16000},
            {65535, 42000, 5000, 65535}, {25000, 25000, 25000, 65535}
        };
        for (size_t i = 0; i < 6; ++i) for (int c = 0; c < 4; ++c) {
            const auto value = depth == 8 ? std::uint16_t((samples[i % 4][c] + 128) / 257) : samples[i % 4][c];
            std::memcpy(image.buffer.pixels.data() + i * image.buffer.pixelBytes() + c * unit, &value, unit);
        }

        struct Case { const wchar_t* extension; int depth; bool alpha; bool png8; };
        const Case cases[] = {
            {L".png", depth, sourceAlpha, false}, {L".tif", depth, sourceAlpha, false},
            {L".indexed.png", 8, sourceAlpha, true}, {L".gif", 8, sourceAlpha, false},
            {L".jpg", 8, false, false}, {L".bmp", 8, sourceAlpha, false}, {L".webp", 8, sourceAlpha, false}
        };
        for (const auto& item : cases) {
            const auto path = folder / (std::wstring(L"output") + item.extension);
            IndexedOptions indexed; indexed.png8 = item.png8;
            io.save(path, image, false, {}, 1, {}, indexed);
            const auto decoded = io.load(path);
            require(decoded.buffer.depth == item.depth, "encoder output channel depth mismatch");
            require(decoded.hasAlpha == item.alpha, "encoder output alpha mismatch");
            const auto declared = describeSaveOutput(path, image, indexed, {});
            require(declared.bitsPerChannel == (item.png8 || std::wstring(item.extension) == L".gif" ? 0 : item.depth), "descriptor depth mismatch");
            const bool declaredAlpha = declared.alpha == SaveAlphaModel::Straight ||
                declared.alpha == SaveAlphaModel::Palette || declared.alpha == SaveAlphaModel::BinaryTransparency;
            require(declaredAlpha == item.alpha, "descriptor alpha mismatch");
        }
    }

    PngImage alphaImage{ImageBuffer(2, 2, 8), true, {}};
    std::fill(alphaImage.buffer.pixels.begin(), alphaImage.buffer.pixels.end(), std::uint8_t{0});
    for (const wchar_t* extension : {L".png", L".gif"}) {
        const auto path = folder / (std::wstring(L"no-transparency") + extension);
        IndexedOptions indexed; indexed.png8 = std::wstring(extension) == L".png"; indexed.transparency = false;
        io.save(path, alphaImage, false, {}, 1, {}, indexed);
        require(!io.load(path).hasAlpha, "disabled transparency emitted an alpha channel");
        require(describeSaveOutput(path, alphaImage, indexed, {}).alpha == SaveAlphaModel::None,
                "disabled transparency descriptor");
    }
}

void verifyRequestedDepths() {
    const auto folder=std::filesystem::temp_directory_path()/(L"aldibas-save-depth-"+std::to_wstring(GetCurrentProcessId()));
    if(!std::filesystem::create_directory(folder))throw std::runtime_error("depth temporary folder");
    struct Cleanup{std::filesystem::path path;~Cleanup(){std::error_code error;std::filesystem::remove_all(path,error);}}cleanup{folder};
    const auto profile=linearRgbProfile();
    const std::array<std::array<std::uint16_t,4>,5> pattern{{
        {{0,1,65535,0}},{{65535,32896,32767,1}},{{257,32768,32767,65535}},
        {{65534,65278,254,32768}},{{12345,54321,1,32768}}
    }};
    WicImageIO io;
    for(int sourceDepth:{8,16})for(int outputDepth:{8,16})for(bool alpha:{false,true})for(const wchar_t* ext:{L".png",L".tif"}) {
        PngImage image{ImageBuffer(5,1,sourceDepth),alpha,profile};image.resolution=ImageResolution{300,150};
        for(int x=0;x<5;++x)for(int c=0;c<4;++c) {
            const auto native=sourceDepth==8?std::uint16_t((std::uint32_t(pattern[x][c])+128)/257):pattern[x][c];
            auto* p=image.buffer.row(0)+size_t(x)*image.buffer.pixelBytes()+size_t(c)*(sourceDepth/8);
            if(sourceDepth==8)*p=std::uint8_t(native);else std::memcpy(p,&native,2);
        }
        const auto original=image.buffer.pixels;
        const std::wstring name=L"converted-"+std::to_wstring(sourceDepth)+L"-"+std::to_wstring(outputDepth)+L"-"+
            std::to_wstring(alpha?1:0)+ext;
        const auto path=folder/name;
        IndexedOptions indexed;WebPOptions webp;
        const auto description=describeSaveOutput(path,image,indexed,webp,outputDepth);
        require(description.bitsPerChannel==outputDepth&&description.reducesChannelDepth==(outputDepth<sourceDepth),"selected depth descriptor");
        io.save(path,image,false,{},1,{},indexed,{},outputDepth);
        const auto decoded=io.load(path);
        require(decoded.buffer.depth==outputDepth&&decoded.hasAlpha==alpha,"selected depth output format");
        require(decoded.icc==profile,"selected depth changed ICC");
        require(decoded.resolution&&std::abs(decoded.resolution->x-300)<.04&&std::abs(decoded.resolution->y-150)<.04,"selected depth changed resolution");
        for(int x=0;x<5;++x)for(int c=0;c<4;++c) {
            const auto source=sourceDepth==8?std::uint16_t((std::uint32_t(pattern[x][c])+128)/257):pattern[x][c];
            const auto expected=c==3&&!alpha?std::uint16_t((1u<<outputDepth)-1):convertSample(source,sourceDepth,outputDepth);
            require(readSample(decoded.buffer,x,c)==expected,"selected depth sample/hidden RGB mismatch");
        }

        ImageDocument document(image,L"source.png");
        require(document.adjust({0,0,1,1},1,0)&&document.undo()&&document.canRedo(),"history fixture");
        const auto revision=document.revision();const auto savedPath=document.path();const auto dirty=document.dirty();
        const auto before=document.image().buffer.pixels;
        io.save(folder/(L"document-copy-"+name),document.image(),false,{},1,{},indexed,{},outputDepth);
        require(document.image().buffer.pixels==before&&document.image().buffer.depth==sourceDepth&&document.path()==savedPath&&
                document.revision()==revision&&document.dirty()==dirty&&document.canRedo(),"depth save changed source document/history");
        require(image.buffer.pixels==original,"depth save changed caller pixels");
    }

    const auto protectedPath=folder/L"protected.png";
    {std::ofstream file(protectedPath,std::ios::binary);file<<"existing destination";}
    const auto readFile=[&] {std::ifstream file(protectedPath,std::ios::binary);return std::vector<char>(std::istreambuf_iterator<char>(file),{});};
    const auto before=readFile();const auto count=std::distance(std::filesystem::directory_iterator(folder),std::filesystem::directory_iterator{});
    PngImage image{ImageBuffer(2,1,16),false,{}};bool rejected{};
    try{io.save(protectedPath,image,false,{},1,{}, {},{},12);}catch(const std::invalid_argument&){rejected=true;}
    require(rejected&&readFile()==before,"invalid output depth replaced existing file");
    require(count==std::distance(std::filesystem::directory_iterator(folder),std::filesystem::directory_iterator{}),"invalid output depth leaked temporary file");
}

// Exercise every possible source value against GDI+, independently of WIC's decoder.
void verifyIndependentQuantization() {
    const auto folder=std::filesystem::temp_directory_path()/(L"aldibas-quantization-"+std::to_wstring(GetCurrentProcessId()));
    if(!std::filesystem::create_directory(folder))throw std::runtime_error("quantization temporary folder");
    struct Cleanup{std::filesystem::path path;~Cleanup(){std::error_code error;std::filesystem::remove_all(path,error);}}cleanup{folder};
    Gdiplus::GdiplusStartupInput startup; ULONG_PTR token{};
    require(Gdiplus::GdiplusStartup(&token,&startup,nullptr)==Gdiplus::Ok,"GDI+ startup");
    struct Shutdown{ULONG_PTR token;~Shutdown(){Gdiplus::GdiplusShutdown(token);}}shutdown{token};
    PngImage image{ImageBuffer(256,256,16),false,{}};
    for(unsigned v=0;v<65536;++v) {
        const std::uint16_t channels[]{std::uint16_t(v),std::uint16_t(65535-v),std::uint16_t((v*251u)&65535),65535};
        std::memcpy(image.buffer.row(v/256)+size_t(v%256)*8,channels,sizeof(channels));
    }
    const auto before=image.buffer.pixels;
    WicImageIO io;
    for(const wchar_t* ext:{L".png",L".tif"}) {
        const auto path=folder/(std::wstring(L"quantized")+ext);
        io.save(path,image,false,{},1,{}, {},{},8);
        Gdiplus::Bitmap decoded(path.c_str());
        require(decoded.GetLastStatus()==Gdiplus::Ok&&decoded.GetWidth()==256&&decoded.GetHeight()==256,"GDI+ decode");
        const auto expected=[](unsigned value){return (value*255u+32767u)/65535u;};
        for(unsigned v=0;v<65536;++v) {
            Gdiplus::Color pixel;
            require(decoded.GetPixel(v%256,v/256,&pixel)==Gdiplus::Ok,"GDI+ pixel");
            require(pixel.GetBlue()==expected(v)&&pixel.GetGreen()==expected(65535-v)&&
                    pixel.GetRed()==expected((v*251u)&65535),"independent quantization mismatch");
        }
        require(image.buffer.pixels==before&&image.buffer.depth==16,"quantization changed source");
    }
}

int wmain() {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(com)) return 2;
    try {
        require(saveFormatForPath(L"IMAGE.PNG") == SaveFormat::Png, "uppercase PNG");
        require(saveFormatForPath(L"image.TIFF") == SaveFormat::Tiff, "uppercase TIFF");
        require(saveFormatForPath(L"image.JpEg") == SaveFormat::Jpeg, "mixed-case JPEG");
        require(saveFormatForPath(L"image.avif") == SaveFormat::Unsupported, "unsupported extension");
        require(saveFormatForPath(L"image") == SaveFormat::Unsupported, "missing extension");

        for (int depth : {8, 16}) for (bool alpha : {false, true}) {
            expect(L".png", depth, alpha, false, SaveFormat::Png, SavePixelModel::FullColor,
                   depth, alpha ? 4 : 3, alpha ? SaveAlphaModel::Straight : SaveAlphaModel::None, false, false);
            expect(L".tif", depth, alpha, false, SaveFormat::Tiff, SavePixelModel::FullColor,
                   depth, alpha ? 4 : 3, alpha ? SaveAlphaModel::Straight : SaveAlphaModel::None, false, false);
            expect(L".png", depth, alpha, true, SaveFormat::Png, SavePixelModel::Indexed,
                   0, 0, alpha ? SaveAlphaModel::Palette : SaveAlphaModel::None, depth == 16, false);
            expect(L".gif", depth, alpha, false, SaveFormat::Gif, SavePixelModel::Indexed,
                   0, 0, alpha ? SaveAlphaModel::BinaryTransparency : SaveAlphaModel::None, depth == 16, false);
            expect(L".bmp", depth, alpha, false, SaveFormat::Bmp, SavePixelModel::FullColor,
                   8, alpha ? 4 : 3, alpha ? SaveAlphaModel::Straight : SaveAlphaModel::None, depth == 16, false);
            expect(L".jpg", depth, alpha, false, SaveFormat::Jpeg, SavePixelModel::FullColor,
                   8, 3, alpha ? SaveAlphaModel::Composited : SaveAlphaModel::None, depth == 16, true);
            expect(L".webp", depth, alpha, false, SaveFormat::WebP, SavePixelModel::FullColor,
                   8, alpha ? 4 : 3, alpha ? SaveAlphaModel::Straight : SaveAlphaModel::None, depth == 16, true);
        }

        PngImage image{ImageBuffer(1, 1, 8), true, {}};
        IndexedOptions indexed; indexed.png8 = true; indexed.transparency = false;
        WebPOptions webp; webp.lossless = true;
        auto png = describeSaveOutput(L"opaque.png", image, indexed, webp);
        require(png.alpha == SaveAlphaModel::None && png.maximumPaletteEntries == 256, "PNG-8 transparency disabled");
        indexed.monochrome = true;
        indexed.perceptual = true;
        auto mono = describeSaveOutput(L"mono.png", image, indexed, webp);
        require(mono.maximumPaletteEntries == 2, "monochrome palette size");
        indexed.monochrome = false;
        indexed.paletteColors = 999;
        require(describeSaveOutput(L"large-palette.png", image, indexed, webp).maximumPaletteEntries == 256,
                "palette maximum clamp");
        indexed.paletteColors = 1;
        require(describeSaveOutput(L"small-palette.png", image, indexed, webp).maximumPaletteEntries == 2,
                "palette minimum clamp");
        auto lossless = describeSaveOutput(L"lossless.webp", image, {}, webp);
        require(!lossless.lossyColorEncoding, "lossless WebP");
        bool invalidDepth{};
        try { PngImage invalid{ImageBuffer(1, 1, 8), false, {}}; invalid.buffer.depth = 12; (void)describeSaveOutput(L"x.png", invalid, {}, webp); }
        catch (const std::invalid_argument&) { invalidDepth = true; }
        require(invalidDepth, "invalid input depth");
        bool fixedDepth{},indexedDepth{};
        try { (void)describeSaveOutput(L"x.jpg",image,{},webp,8); } catch(const std::invalid_argument&) { fixedDepth=true; }
        indexed.png8=true;
        try { (void)describeSaveOutput(L"x.png",image,indexed,webp,16); } catch(const std::invalid_argument&) { indexedDepth=true; }
        require(fixedDepth&&indexedDepth,"unsupported output-depth request");

        verifyEncoderDepths();
        verifyRequestedDepths();
        verifyIndependentQuantization();

        puts("Save output descriptors and encoder round trips passed.");
        CoUninitialize();
        return 0;
    } catch (const std::exception& ex) {
        std::fprintf(stderr, "save output: %s\n", ex.what());
        CoUninitialize();
        return 1;
    }
}
