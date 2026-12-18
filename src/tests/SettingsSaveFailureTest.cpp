#include "ui/MainFrame.h"
#include <commctrl.h>
#include <fstream>
#include <cstdio>

namespace {
int fault{-1},reached{-1};
std::filesystem::path candidate;
bool verifyOwnership{},ownershipChecked{};
std::filesystem::path observedTemporary;
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
std::string bytes(const std::filesystem::path& path){
    std::ifstream input(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(input),{}};
}
void write(const std::filesystem::path& path,const std::string& data){
    std::ofstream output(path,std::ios::binary);output<<data;
    require(bool(output),"fixture write");
}
}
namespace aldibas {
std::filesystem::path testSettingsTemporaryPath(const std::filesystem::path& generated){
    observedTemporary=candidate.empty()?generated:candidate;
    if(candidate.empty())return generated;
    if(fault==0)reached=0;
    return candidate;
}
BOOL testSettingsOutput(int stage,BOOL result){
    if(verifyOwnership && stage==4){
        require(!DeleteFileW(observedTemporary.c_str()),"settings temporary deletion permitted after writer close");
        auto other=CreateFileW(observedTemporary.c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
            nullptr,OPEN_EXISTING,0,nullptr);
        if(other!=INVALID_HANDLE_VALUE)CloseHandle(other);
        require(other==INVALID_HANDLE_VALUE,"settings temporary reopened for writing");
        ownershipChecked=true;
    }
    if(fault==stage){reached=stage;return FALSE;}
    return result;
}
struct SettingsWorkflowTestAccess {
    static void seed(MainFrame& frame){
        auto image=ImageDocument::create(9,7,16,true).image();
        {const std::uint16_t a=65535;std::memcpy(image.buffer.row(0)+6,&a,2);}
        std::ifstream profile(L"C:/Windows/System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);
        image.icc.assign(std::istreambuf_iterator<char>(profile),{});
        require(image.icc.size()>128,"ICC fixture");
        image.resolution=ImageResolution{300,150};
        ImageDocument document(std::move(image),L"source.png");
        document.adjust({0,0,9,7},10,0);
        document.adjust({0,0,9,7},20,0);
        require(document.undo(),"setup redo");
        frame.addDocument(std::move(document));
    }
    static const ImageDocument& doc(MainFrame& frame){return *frame.document_;}
    static bool unchanged(MainFrame& frame){return frame.settings_.save.jpeg.quality==77 && !frame.modalPreviewActive_;}
};
}
using namespace aldibas;
namespace {
const std::string marker="another file owns this temporary name";
void core(const std::filesystem::path& folder,int requested){
    for(bool existing:{false,true}){
        const auto directory=folder/(existing?L"existing":L"fresh");
        require(std::filesystem::create_directory(directory),"fixture directory");
        const auto target=directory/L"設定.ini";
        AppSettings before;before.save.jpeg.quality=77;
        if(existing)saveAppSettings(target,before);
        const auto original=bytes(target);
        candidate=directory/L"candidate.tmp";
        if(requested==0)write(candidate,marker);
        const auto collision=candidate;
        fault=requested;reached=-1;
        auto next=before;next.save.jpeg.quality=23;
        bool failed{};
        try{saveAppSettings(target,next);}catch(const std::exception&){failed=true;}
        require(failed && reached==requested,"failure not reached");
        require(std::filesystem::exists(target)==existing && bytes(target)==original,"failed write changed destination");
        if(requested==0)require(bytes(collision)==marker,"unowned collision deleted");
        else require(!std::filesystem::exists(collision),"owned temporary leaked");
        require(before.save.jpeg.quality==77 && next.save.jpeg.quality==23,"input settings changed");
        fault=-1;candidate.clear();
        saveAppSettings(target,next);
        require(loadAppSettings(target).save.jpeg.quality==23,"retry failed");
        if(requested==0)require(bytes(collision)==marker,"retry changed collision file");
    }
}
MainFrame* app{};
HWND frame{};
int stage{},ticks{},requested{};
bool passed{};
std::filesystem::path settingsPath,collision;
std::string original;
std::vector<BYTE> pixels,icc;
BOOL CALLBACK find(HWND window,LPARAM){
    wchar_t name[64]{};GetClassNameW(window,name,64);
    if(wcscmp(name,L"Aldibas.Frame")==0)frame=window;
    return TRUE;
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){
    EnumThreadWindows(GetCurrentThreadId(),find,0);
    if(!frame)return;
    auto popup=GetLastActivePopup(frame);
    try{
        require(++ticks<200,"settings failure UI timeout");
        switch(stage){
        case 0:
            SettingsWorkflowTestAccess::seed(*app);
            pixels=SettingsWorkflowTestAccess::doc(*app).image().buffer.pixels;
            icc=SettingsWorkflowTestAccess::doc(*app).image().icc;
            fault=requested;reached=-1;
            stage=1;
            SendMessageW(frame,WM_COMMAND,186,0);
            break;
        case 1:
            if(popup==frame || !GetDlgItem(popup,100))return;
            SetDlgItemInt(popup,100,23,FALSE);
            require(IsWindowEnabled(GetDlgItem(popup,IDOK))!=FALSE,"candidate invalid");
            stage=2;
            SendMessageW(popup,WM_COMMAND,IDOK,0);
            break;
        case 2:
            if(popup==frame || GetDlgItem(popup,100))return;
            require(reached==requested,"UI failure not injected");
            stage=3;
            SendMessageW(popup,WM_CLOSE,0,0);
            break;
        case 3:{
            if(!IsWindowEnabled(frame))return;
            const auto& document=SettingsWorkflowTestAccess::doc(*app);
            require(SettingsWorkflowTestAccess::unchanged(*app) && bytes(settingsPath)==original,"failed Apply adopted settings");
            require(document.image().buffer.pixels==pixels && document.image().icc==icc && document.image().hasAlpha &&
                document.image().resolution==ImageResolution{300,150} && document.path()==L"source.png" &&
                document.jpegOptions.quality==77 && document.dirty() && document.canUndo() && document.canRedo(),"failed settings save damaged document");
            if(requested==0)require(bytes(collision)==marker,"UI collision deleted");
            else require(!std::filesystem::exists(collision),"UI temporary leaked");
            passed=true;KillTimer(nullptr,timer);DestroyWindow(frame);
            break;
        }
        }
    }catch(const std::exception& error){
        fprintf(stderr,"settings failure stage %d: %s\n",stage,error.what());
        KillTimer(nullptr,timer);PostQuitMessage(1);
    }
}
}
int wmain(int argc,wchar_t** argv){
    if(argc!=3 || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    struct ComGuard{~ComGuard(){CoUninitialize();}}com;
    try{
        const auto folder=std::filesystem::temp_directory_path()/(L"aldibas-settings-failure-"+std::to_wstring(GetCurrentProcessId()));
        require(std::filesystem::create_directory(folder),"fixture exists");
        struct Cleanup{
            std::filesystem::path directory;
            ~Cleanup(){std::error_code error;std::filesystem::remove_all(directory,error);}
        }cleanup{folder};
        requested=_wtoi(argv[2]);require(requested>=0 && requested<=5,"invalid fault");
        if(std::wstring_view(argv[1])==L"--ownership"){
            verifyOwnership=true;
            const auto target=folder/L"設定.ini";
            saveAppSettings(target,AppSettings{});
            require(ownershipChecked && loadAppSettings(target).save.jpeg.quality==90 &&
                !std::filesystem::exists(observedTemporary),"settings publication lost owner");
            return 0;
        }
        if(std::wstring_view(argv[1])==L"--core"){core(folder,requested);return 0;}
        require(std::wstring_view(argv[1])==L"--ui","invalid mode");
        settingsPath=folder/L"設定.ini";
        AppSettings settings;settings.save.jpeg.quality=77;
        saveAppSettings(settingsPath,settings);original=bytes(settingsPath);
        candidate=collision=folder/L"candidate.tmp";
        if(requested==0)write(candidate,marker);
        MainFrame main(settingsPath);app=&main;
        require(SetTimer(nullptr,0,40,drive)!=0,"UI timer");
        main.run(GetModuleHandleW(nullptr),SW_HIDE,nullptr);
        return passed?0:1;
    }catch(const std::exception& error){fprintf(stderr,"%s\n",error.what());return 1;}
}
