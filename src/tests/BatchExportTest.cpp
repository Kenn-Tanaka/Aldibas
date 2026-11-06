#include "io/BatchExport.h"
#include "io/WicImageIO.h"
#include "core/BackgroundJob.h"
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <set>
using namespace aldibas;
namespace {
void require(bool v,const char* text){if(!v)throw std::runtime_error(text);}
std::vector<BYTE> bytes(const std::filesystem::path& p){std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
void write(const std::filesystem::path& p,const char* text){std::ofstream f(p,std::ios::binary);f<<text;require(bool(f),"fixture write");}
template<class F>void rejects(F f,const char* text){bool failed{};try{f();}catch(const std::exception&){failed=true;}require(failed,text);}
void clean(const std::filesystem::path& folder){for(const auto& e:std::filesystem::directory_iterator(folder))require(!e.path().filename().wstring().starts_with(L".aldibas-export-"),"temporary file leaked");}
PngImage fixture(int depth,bool alpha){PngImage image{ImageBuffer(9,7,depth),alpha,{}};const unsigned unit=depth/8,maximum=depth==8?255:65535;for(int y=0;y<7;++y)for(int x=0;x<9;++x)for(int c=0;c<4;++c){uint16_t v=uint16_t(c==3?(alpha?(x+y)%3*maximum/2:maximum):((x*13+y*23+c*31)%256)*(depth==8?1:257));memcpy(image.buffer.row(y)+size_t(x)*image.buffer.pixelBytes()+c*unit,&v,unit);}image.resolution=ImageResolution{300,150};wchar_t root[MAX_PATH]{};GetWindowsDirectoryW(root,MAX_PATH);std::ifstream profile(std::filesystem::path(root)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);image.icc.assign(std::istreambuf_iterator<char>(profile),{});require(image.icc.size()>128,"ICC fixture");return image;}
void planning(const std::filesystem::path& folder){
    write(folder/L"image.jpg","original");write(folder/L"IMAGE (2).JPG","existing");
    std::vector<BatchExportSource> sources{{1,folder/L"image.jpg"},{2,folder/L"image.PNG"},{3,{},true},{4,folder/L"画像-3.jpg",false}};
    auto plan=planBatchJpegExport(folder,sources);require(plan.items.size()==3&&plan.protectedInputs.size()==3,"selection/protected count");require(plan.items[0].id==1&&plan.items[0].output.filename()==L"image (3).jpg"&&plan.items[1].output.filename()==L"image (4).jpg"&&plan.items[2].output.filename()==L"画像-3 (2).jpg","naming/case/excluded source protection");
    require(bytes(folder/L"image.jpg")==std::vector<BYTE>({'o','r','i','g','i','n','a','l'}),"planner modified source");clean(folder);
    sources={{9,folder/L"CON.png"},{10,folder/L"com¹.png"},{11,folder/L"bad:name.png"},{12,folder/L"日本語😀.png"},{13,folder/(std::wstring(160,L'x')+L".png")}};
    auto names=planBatchJpegExport(folder,sources);require(names.items[0].output.filename()==L"_CON.jpg"&&names.items[1].output.filename()==L"_com¹.jpg"&&names.items[2].output.filename()==L"bad.jpg"&&names.items[3].output.filename()==L"日本語😀.jpg"&&names.items[4].output.filename().wstring().size()==124,"safe filenames");
    sources={{7,{},true},{7,{},false}};rejects([&]{planBatchJpegExport(folder,sources);},"duplicate id accepted");sources={{0,{},true}};rejects([&]{planBatchJpegExport(folder,sources);},"zero id accepted");sources={{1,{},false}};rejects([&]{planBatchJpegExport(folder,sources);},"empty selection accepted");sources[0].selected=true;rejects([&]{planBatchJpegExport(folder/L"missing",sources);},"missing directory accepted");
    std::stop_source stop;stop.request_stop();rejects([&]{planBatchJpegExport(folder,sources,stop.get_token());},"planning cancellation ignored");
    auto protectedPlan=plan;protectedPlan.items[0].output=folder/L"画像-3.jpg";rejects([&]{BatchExportFile file(protectedPlan,0);},"excluded missing input writable");
    protectedPlan.items[0].output=folder.parent_path()/L"escape.jpg";rejects([&]{BatchExportFile file(protectedPlan,0);},"output escaped directory");
}
void encoding(const std::filesystem::path& folder){
    unsigned serial{};
    for(int depth:{8,16})for(bool alpha:{false,true})for(int sampling:{0,1,2}){
        auto image=fixture(depth,alpha);const auto original=image.buffer.pixels;ImageDocument doc(image,folder/L"source.png");doc.transform(Transform::FlipH);doc.undo();const auto revision=doc.revision();const auto jpeg=doc.jpegOptions;
        std::vector<BatchExportSource> sources{{++serial,doc.path()}};auto plan=planBatchJpegExport(folder,sources);JpegOptions options;options.quality=73;options.sampling=sampling;options.progressive=sampling!=1;options.background={17,77,141};
        const auto reference=folder/L"reference.jpg";encodeJpeg(reference,image,options);
        std::filesystem::path temp;
        {BatchExportFile file(plan,0);temp=file.temporaryPath();require(std::filesystem::exists(temp)&&!std::filesystem::exists(plan.items[0].output),"reservation published output");encodeJpegHandle(file.handle(),doc.image(),options);file.commit();require(!std::filesystem::exists(temp),"commit left temporary name");rejects([&]{file.commit();},"duplicate commit accepted");}
        require(bytes(reference)==bytes(plan.items[0].output),"handle/path JPEG mismatch");WicImageIO io;auto decoded=io.load(plan.items[0].output);require(decoded.buffer.width==9&&decoded.buffer.height==7&&decoded.icc==image.icc,"JPEG metadata/size mismatch");
        require(doc.image().buffer.pixels==original&&doc.image().icc==image.icc&&doc.image().resolution==image.resolution&&doc.path()==sources[0].input&&doc.revision()==revision&&!doc.dirty()&&doc.canRedo()&&doc.jpegOptions.quality==jpeg.quality,"export changed source/history/settings");clean(folder);
    }
}
void failures(const std::filesystem::path& folder){
    const auto image=fixture(16,true);std::vector<BatchExportSource> sources{{100,{},true}};
    // Competition after planning, before reservation.
    auto plan=planBatchJpegExport(folder,sources);write(plan.items[0].output,"competitor");rejects([&]{BatchExportFile file(plan,0);},"existing output overwritten");require(bytes(plan.items[0].output).size()==10,"competitor changed");
    // Competition after successful encoding, immediately before the no-replace rename.
    plan=planBatchJpegExport(folder,sources);{BatchExportFile file(plan,0);encodeJpegHandle(file.handle(),image,{});write(plan.items[0].output,"racing writer");rejects([&]{file.commit();},"commit replaced competing output");require(bytes(plan.items[0].output).size()==13,"race file changed");}clean(folder);
    // Explicit cancellation removes the unfinished encoded output without publishing it.
    plan=planBatchJpegExport(folder,sources);{BatchExportFile file(plan,0);encodeJpegHandle(file.handle(),image,{});std::stop_source stop;stop.request_stop();bool cancelled{};try{file.commit(stop.get_token());}catch(const OperationCancelled&){cancelled=true;}require(cancelled,"commit ignored cancellation");}require(!std::filesystem::exists(plan.items[0].output),"cancel published output");clean(folder);
    // Encoder validation failure and abort both clean up, preserving an earlier successful output.
    const auto earlier=bytes(folder/L"source.jpg");
    {BatchExportFile file(plan,0);auto bad=JpegOptions{};bad.quality=0;rejects([&]{encodeJpegHandle(file.handle(),image,bad);},"invalid quality accepted");}clean(folder);require(bytes(folder/L"source.jpg")==earlier,"failure changed earlier success");
    {BatchExportFile file(plan,0);DWORD n{};const char raw[]="partial";require(WriteFile(file.handle(),raw,7,&n,nullptr)&&n==7,"partial write");rejects([&]{encodeJpegHandle(file.handle(),image,{});},"nonempty handle accepted");}clean(folder);
    // An output directory disappears between planning and reservation: do not recreate it.
    auto gone=folder/L"gone";std::filesystem::create_directory(gone);auto lost=planBatchJpegExport(gone,sources);std::filesystem::remove(gone);rejects([&]{BatchExportFile file(lost,0);},"missing parent recreated");
    // A hard link to an original is still an existing output and is never replaced.
    plan=planBatchJpegExport(folder,sources);
    if(CreateHardLinkW(plan.items[0].output.c_str(),(folder/L"image.jpg").c_str(),nullptr)){
        auto original=bytes(folder/L"image.jpg");rejects([&]{BatchExportFile file(plan,0);},"hardlink output replaced");require(bytes(folder/L"image.jpg")==original,"hardlink source changed");
    }else{const auto error=GetLastError();if(error!=ERROR_ACCESS_DENIED&&error!=ERROR_NOT_SUPPORTED&&error!=ERROR_PRIVILEGE_NOT_HELD)throw std::runtime_error(std::format("hardlink fixture: {}",error));printf("Hardlink fixture unavailable (Win32 %lu); actual alias testing remains V06\n",error);}
    // A collision can be recovered by explicit replanning, not by an overwrite retry.
    auto retry=planBatchJpegExport(folder,sources);{BatchExportFile file(retry,0);encodeJpegHandle(file.handle(),image,{});file.commit();}require(std::filesystem::exists(retry.items[0].output),"retry failed");clean(folder);
}
}
int wmain(){if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;try{auto folder=std::filesystem::temp_directory_path()/std::format(L"aldibas-batch-{}",GetCurrentProcessId());std::filesystem::create_directories(folder);struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove_all(p,e);}}cleanup{folder};planning(folder);encoding(folder);failures(folder);CoUninitialize();puts("Batch export planning, no-replace commit, cancellation, JPEG parity and original protection passed");return 0;}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}}
