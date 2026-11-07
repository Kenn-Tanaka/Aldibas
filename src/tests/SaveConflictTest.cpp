#include "ui/MainFrame.h"
#include <commctrl.h>
#include <cstdio>
#include <cstring>
#include <fstream>

namespace aldibas {
struct TabTestAccess {
    static void open(MainFrame& app,const std::filesystem::path& path){app.open(path);}
    static void select(MainFrame& app,size_t index){app.switchTab(index);}
    static ImageDocument& doc(MainFrame& app){return *app.document_;}
    static bool save(MainFrame& app){return app.save(false);}
    static bool stale(MainFrame& app,size_t index){return app.tabStore_.state(index).savedElsewhere;}
    static bool same(const std::filesystem::path& a,const std::filesystem::path& b){return MainFrame::sameSaveTarget(a,b);}
};
}
using namespace aldibas;
namespace {
MainFrame* app{};
HWND frame{};
bool running{},passed{};
int answer{},prompts{};
std::filesystem::path folder;
std::filesystem::path alternate;
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
std::vector<char> bytes(const std::filesystem::path& path){
    std::ifstream file(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(file),{}};
}
BOOL CALLBACK find(HWND window,LPARAM){
    wchar_t name[64]{};
    GetClassNameW(window,name,64);
    if(wcscmp(name,L"Aldibas.Frame")==0)frame=window;
    if(wcscmp(name,L"#32770")==0 && IsWindowVisible(window)){
        wchar_t title[100]{};
        GetWindowTextW(window,title,100);
        if(wcscmp(title,L"別のタブによる保存")==0){
            ++prompts;
            SendMessageW(window,WM_COMMAND,answer,0);
        }else if(answer==IDNO){
            if(alternate.empty())PostMessageW(window,WM_CLOSE,0,0);
            else {
                HWND edit{};
                EnumChildWindows(window,[](HWND child,LPARAM data)->BOOL{
                    wchar_t type[32]{};
                    GetClassNameW(child,type,32);
                    if(GetDlgCtrlID(child)==1001 && wcscmp(type,L"Edit")==0)
                        *reinterpret_cast<HWND*>(data)=child;
                    return TRUE;
                },reinterpret_cast<LPARAM>(&edit));
                if(edit){
                    SetWindowTextW(edit,alternate.c_str());
                    SendMessageW(GetDlgItem(window,IDOK),BM_CLICK,0,0);
                }
            }
        }
    }
    return TRUE;
}
void runCase(const std::filesystem::path& second,int depth){
    const auto path=folder/L"original.png";
    WicImageIO io;
    auto source=ImageDocument::create(7,5,depth,false).image();
    source.hasAlpha=true;
    source.resolution=ImageResolution{300,150};
    std::ifstream profile(L"C:/Windows/System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);
    source.icc.assign(std::istreambuf_iterator<char>(profile),{});
    require(source.icc.size()>128,"ICC fixture missing");
    for(int y=0;y<5;++y)for(int x=0;x<7;++x){
        const uint16_t alpha=x==0?0:x==1?uint16_t((1u<<depth)/2):uint16_t((1u<<depth)-1);
        memcpy(source.buffer.row(y)+size_t(x)*source.buffer.pixelBytes()+3*(depth/8),&alpha,depth/8);
    }
    io.save(path,source);
    if(second!=path)std::filesystem::create_hard_link(path,second);
    TabTestAccess::open(*app,path);
    TabTestAccess::open(*app,second);
    // The latest two tabs are selected by the caller's monotonically growing index.
    static size_t base{};
    TabTestAccess::doc(*app).adjust({0,0,7,5},-40,0,100);
    const auto secondPixels=TabTestAccess::doc(*app).image().buffer.pixels;
    TabTestAccess::select(*app,base);
    TabTestAccess::doc(*app).adjust({0,0,7,5},-20,0,100);
    const auto firstPixels=TabTestAccess::doc(*app).image().buffer.pixels;
    require(TabTestAccess::save(*app),"first save failed");
    require(TabTestAccess::stale(*app,base+1),"peer not marked stale");
    const auto output=bytes(path);
    TabTestAccess::select(*app,base+1);
    answer=IDCANCEL;
    const auto count=prompts;
    require(!TabTestAccess::save(*app),"cancel saved");
    require(prompts==count+1 && bytes(path)==output,"cancel changed output");
    auto& doc=TabTestAccess::doc(*app);
    require(doc.dirty() && doc.image().buffer.pixels==secondPixels,"cancel changed document");
    require(doc.undo() && doc.redo(),"cancel damaged history");
    answer=IDNO;
    require(!TabTestAccess::save(*app),"Save As cancel saved");
    require(doc.dirty() && doc.path()==second && bytes(path)==output,"Save As cancel changed state");
    answer=IDYES;
    auto lock=CreateFileW(second.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    require(lock!=INVALID_HANDLE_VALUE,"lock output failed");
    bool failed{};
    try{TabTestAccess::save(*app);}catch(const std::exception&){failed=true;}
    CloseHandle(lock);
    require(failed && doc.dirty() && TabTestAccess::stale(*app,base+1),"failed save cleared conflict");
    require(bytes(path)==output,"failed save changed output");
    require(TabTestAccess::save(*app),"explicit overwrite failed");
    require(!doc.dirty() && !TabTestAccess::stale(*app,base+1),"success remained stale");
    require(io.load(second).buffer.pixels==secondPixels,"wrong saved pixels");
    require(io.load(second).icc==source.icc && doc.image().hasAlpha,"save changed ICC/alpha");
    if(second==path)require(TabTestAccess::stale(*app,base),"reverse peer notification missing");
    else require(io.load(path).buffer.pixels==firstPixels,"hardlink replacement changed first output");
    require(TabTestAccess::same(path,path.parent_path()/L"."/path.filename()),"path alias mismatch");
    // Saving from the first tab marks a same-path peer stale again.
    if(second==path){
        TabTestAccess::select(*app,base);
        require(TabTestAccess::save(*app),"first tab resave failed");
        const auto original=bytes(path);
        TabTestAccess::select(*app,base+1);
        alternate=folder/(depth==8?L"別名 8.png":L"別名 16.png");
        answer=IDNO;
        require(TabTestAccess::save(*app),"alternate save failed");
        require(TabTestAccess::doc(*app).path()==alternate && bytes(path)==original,"alternate changed original");
        require(io.load(alternate).buffer.pixels==secondPixels,"alternate pixels mismatch");
        alternate.clear();
    }
    base+=2;
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){
    EnumThreadWindows(GetCurrentThreadId(),find,0);
    if(!frame || running)return;
    running=true;
    try{
        for(int depth:{8,16}){
            runCase(folder/L"original.png",depth);
            runCase(folder/(depth==8?L"link8.png":L"link16.png"),depth);
        }
        passed=true;
    }catch(const std::exception& error){fprintf(stderr,"%s\n",error.what());}
    KillTimer(nullptr,timer);
    PostQuitMessage(passed?0:1);
}
}
int wmain(){
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    folder=std::filesystem::temp_directory_path()/(L"aldibas-conflict-"+std::to_wstring(GetCurrentProcessId()));
    try{
        std::filesystem::create_directory(folder);
        MainFrame main;
        app=&main;
        SetTimer(nullptr,0,40,drive);
        main.run(GetModuleHandleW(nullptr),SW_HIDE,nullptr);
        std::filesystem::remove_all(folder);
        CoUninitialize();
        return passed?0:1;
    }catch(const std::exception& error){fprintf(stderr,"%s\n",error.what());CoUninitialize();return 1;}
}
