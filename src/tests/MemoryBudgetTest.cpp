#include "core/MemoryAdmission.h"
#include "ui/MainFrame.h"
#include "ui/Clipboard.h"
#include <cstdio>
#include <fstream>

using namespace aldibas;
namespace {
constexpr uint64_t MiB=1024ull*1024;
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
bool rejected(MemorySnapshot snapshot,size_t bytes){
    try{checkMemoryAdmission(snapshot,bytes);return false;}catch(const std::length_error&){return true;}
}
void deny(size_t){throw MemoryBudgetExceeded("test budget exhausted");}
void allow(size_t){}
}
namespace aldibas {
struct TabTestAccess {
    static void open(MainFrame& app,const std::filesystem::path& path){app.open(path);}
    static void add(MainFrame& app,ImageDocument document){app.addDocument(std::move(document));}
    static size_t count(const MainFrame& app){return app.tabStore_.size();}
    static ImageDocument& doc(MainFrame& app){return *app.document_;}
    static const ImageDocument& at(MainFrame& app,size_t index){return app.tabDocument(index);}
};
}
int wmain(){
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    struct ComGuard {~ComGuard(){CoUninitialize();}} com;
    try{
        const MemorySnapshot roomy{128*MiB,32768*MiB,8192*MiB,8192*MiB};
        require(!rejected(roomy,2688*MiB),"exact process boundary rejected");
        require(rejected(roomy,2688*MiB+1),"process budget overflow accepted");
        auto low=roomy;low.availableCommit=512*MiB;
        require(!rejected(low,256*MiB) && rejected(low,256*MiB+1),"commit reserve boundary");
        low=roomy;low.availablePhysical=256*MiB;
        require(rejected(low,1),"physical pressure accepted");
        low=roomy;low.physicalBytes=4096*MiB;
        require(!rejected(low,1152*MiB) && rejected(low,1152*MiB+1),"half-RAM boundary");
        low=roomy;low.privateBytes=UINT64_MAX;
        require(rejected(low,SIZE_MAX),"overflow accepted");
        require(rejected({},1),"unknown capacity accepted");
        {
            InputMemoryScope scope(deny);
            bool failed{};
            try{ImageDocument::create(2,2,16,true);}catch(const std::length_error&){failed=true;}
            require(failed,"new image bypassed budget");
            InputMemoryScope nested(allow);
            failed=false;
            try{ImageDocument::create(2,2,8,true);}catch(const std::length_error&){failed=true;}
            require(failed,"nested scope replaced operation budget");
        }
        auto image=ImageDocument::create(7,5,16,true).image();
        {const std::uint16_t a=65535;std::memcpy(image.buffer.row(0)+6,&a,2);}
        std::ifstream profile(L"C:/Windows/System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);
        image.icc.assign(std::istreambuf_iterator<char>(profile),{});
        require(image.icc.size()>128,"ICC fixture missing");
        image.resolution=ImageResolution{300,150};
        ImageDocument document(std::move(image),L"original.png");
        document.adjust({0,0,7,5},20,0);
        document.adjust({0,0,7,5},30,0);
        require(document.undo(),"setup redo");
        const auto pixels=document.image().buffer.pixels;
        const auto icc=document.image().icc;
        const auto resolution=document.image().resolution;
        WicImageIO io;
        {
            InputMemoryScope scope(deny);
            bool failed{};
            try{document.duplicate();}catch(const std::length_error&){failed=true;}
            require(failed && document.canUndo() && document.canRedo() && document.image().buffer.pixels==pixels,"duplicate failure damaged history");
            size_t reads{};
            failed=false;
            try{
                detail::readClipboardImages(io,[&](size_t,std::optional<DWORD>){
                    ++reads;return detail::ClipboardInput{{1,2,3},42};
                });
            }catch(const MemoryBudgetExceeded&){failed=true;}
            require(failed && reads==1,"budget failure downgraded clipboard format");
        }
        const auto folder=std::filesystem::temp_directory_path()/(L"aldibas-budget-"+std::to_wstring(GetCurrentProcessId()));
        require(std::filesystem::create_directory(folder),"fixture exists");
        const auto path=folder/L"source.png";
        io.save(path,document.image());
        MainFrame frame;
        auto otherImage=ImageDocument::create(3,3,8,true).image();
        otherImage.buffer.pixels[3]=255;
        ImageDocument other(std::move(otherImage),{});
        other.adjust({0,0,3,3},10,0);other.adjust({0,0,3,3},20,0);
        require(other.undo(),"other tab redo");
        const auto otherPixels=other.image().buffer.pixels;
        TabTestAccess::add(frame,std::move(other));
        TabTestAccess::add(frame,std::move(document));
        {
            InputMemoryScope scope(deny);
            bool failed{};
            try{TabTestAccess::open(frame,path);}catch(const std::length_error&){failed=true;}
            const auto& current=TabTestAccess::doc(frame);
            require(failed && TabTestAccess::count(frame)==2 && current.image().buffer.pixels==pixels &&
                current.image().icc==icc && current.image().resolution==resolution && current.image().hasAlpha &&
                current.path()==L"original.png" && current.canUndo() && current.canRedo() && current.dirty(),"open failure changed current tab");
            const auto& waiting=TabTestAccess::at(frame,0);
            require(waiting.image().buffer.pixels==otherPixels && waiting.canUndo() && waiting.canRedo(),"other tab history evicted");
        }
        require(io.load(path).buffer.pixels==pixels,"budget scope not restored");
        TabTestAccess::open(frame,path);
        require(TabTestAccess::count(frame)==3 && TabTestAccess::at(frame,1).canRedo(),"input retry failed");
        std::filesystem::remove_all(folder);
        return 0;
    }catch(const std::exception& error){fprintf(stderr,"%s\n",error.what());return 1;}
}
