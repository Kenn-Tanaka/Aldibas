// Drive the production WebP dialog at the three publication boundaries.
#include "ui/MainFrame.h"
#include <commctrl.h>
#include <atomic>
#include <fstream>
#include <cstdio>
#include <cstring>
using namespace aldibas;
namespace aldibas {
struct TabTestAccess {
    static void seed(MainFrame& app,ImageDocument doc){app.addDocument(std::move(doc),true);}
    static const ImageDocument& doc(MainFrame& app){return *app.document_;}
};
}
namespace {
HANDLE reachedEvent{},releaseEvent{};std::atomic<int> hook{-1};
MainFrame* app{};HWND frame{};std::optional<ImageDocument> input;
std::filesystem::path directory,target;std::vector<BYTE> pixels,icc,expected;std::vector<char> original;
int stage{},ticks{},boundary{},depth{};bool existing{},passed{},failed{},precisionAccepted{};
void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
std::vector<char> bytes(const std::filesystem::path& p){
    auto h=CreateFileW(p.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);
    require(h!=INVALID_HANDLE_VALUE,"read file");struct Guard{HANDLE h;~Guard(){CloseHandle(h);}}guard{h};
    LARGE_INTEGER size{};require(GetFileSizeEx(h,&size) && size.QuadPart>=0 && size.QuadPart<MAXDWORD,"file size");
    std::vector<char> data(size_t(size.QuadPart));DWORD read{};require(ReadFile(h,data.data(),DWORD(data.size()),&read,nullptr) && read==data.size(),"read bytes");return data;
}
BOOL CALLBACK findFrame(HWND h,LPARAM){wchar_t cls[64]{};GetClassNameW(h,cls,64);if(wcscmp(cls,L"Aldibas.Frame")==0)frame=h;return TRUE;}
BOOL CALLBACK findProgress(HWND h,LPARAM result){wchar_t title[80]{};GetWindowTextW(h,title,80);if(wcscmp(title,L"WebPを保存")==0)*reinterpret_cast<HWND*>(result)=h;return TRUE;}
void checkDocument(bool saved){const auto& d=TabTestAccess::doc(*app);const auto& im=d.image();require(im.buffer.pixels==pixels && im.buffer.depth==depth && im.hasAlpha && im.icc==icc && im.resolution==ImageResolution{300,150} && d.path()==target && d.dirty()!=saved && d.canUndo() && d.canRedo() && d.webpOptions.quality==75 && d.webpOptions.method==4 && d.webpOptions.lossless,"document, metadata, settings or history changed");}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){
    try{
        require(++ticks<300,"boundary test timeout");
        if(!frame){EnumThreadWindows(GetCurrentThreadId(),findFrame,0);if(!frame)return;}
        if(stage==0){TabTestAccess::seed(*app,std::move(*input));input.reset();stage=1;PostMessageW(frame,WM_COMMAND,105,0);}
        else if(stage==1){
            if(depth==16 && !precisionAccepted) {
                const auto warning=GetLastActivePopup(frame);
                wchar_t title[80]{};
                GetWindowTextW(warning,title,80);
                if(warning!=frame && wcscmp(title,L"保存時の出力精度")==0 && GetDlgItem(warning,IDYES)) {
                    precisionAccepted=true;
                    SendMessageW(warning,WM_COMMAND,IDYES,0);
                    return;
                }
            }
            if(WaitForSingleObject(reachedEvent,0)!=WAIT_OBJECT_0)return;
            require(depth!=16 || precisionAccepted,"16-bit precision warning was not accepted");
            HWND progress{};EnumThreadWindows(GetCurrentThreadId(),findProgress,reinterpret_cast<LPARAM>(&progress));require(progress && !IsWindowEnabled(frame),"modal progress missing");
            checkDocument(false);if(existing)SendMessageW(progress,WM_COMMAND,IDCANCEL,0);else SendMessageW(progress,WM_CLOSE,0,0);
            wchar_t text[128]{};GetDlgItemTextW(progress,100,text,128);require(std::wstring(text).find(L"終了を待っています")!=std::wstring::npos && !IsWindowEnabled(GetDlgItem(progress,IDCANCEL)),"cancel wait not shown");
            SendMessageW(frame,WM_COMMAND,130,0);checkDocument(false);
            if(boundary<2)require(std::filesystem::exists(target)==existing && (!existing || bytes(target)==original),"target changed before publication");
            else {const auto data=bytes(target);require(std::vector<BYTE>(data.begin(),data.end())==expected,"published bytes differ");}
            stage=2;
        }else if(stage==2){checkDocument(false);SetEvent(releaseEvent);stage=3;}
        else if(stage==3){
            if(!IsWindowEnabled(frame))return;
            const bool saved=boundary!=0;checkDocument(saved);
            if(saved){auto data=bytes(target);require(std::vector<BYTE>(data.begin(),data.end())==expected,"successful output differs");}
            else require(std::filesystem::exists(target)==existing && (!existing || bytes(target)==original),"cancel changed destination");
            for(const auto& e:std::filesystem::directory_iterator(directory))require(e.path().extension()!=L".tmp","temporary output leaked");
            passed=true;KillTimer(nullptr,timer);DestroyWindow(frame);
        }
    }catch(const std::exception& e){fprintf(stderr,"stage %d: %s\n",stage,e.what());failed=true;SetEvent(releaseEvent);KillTimer(nullptr,timer);if(frame){auto popup=GetLastActivePopup(frame);if(popup!=frame)PostMessageW(popup,WM_CLOSE,0,0);PostQuitMessage(1);}}
}
}
namespace aldibas {
void testPublishBoundary(int checkpoint){
    if(checkpoint!=hook.load())return;
    SetEvent(reachedEvent);
    if(WaitForSingleObject(releaseEvent,10000)!=WAIT_OBJECT_0)throw std::runtime_error("publication barrier timeout");
}
}
int wmain(int argc,wchar_t** argv){
    if(argc!=4 || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    int result=1;
    try{
        depth=_wtoi(argv[1]);existing=_wtoi(argv[2])!=0;boundary=_wtoi(argv[3]);require((depth==8||depth==16)&&boundary>=0&&boundary<=2,"arguments");
        directory=std::filesystem::temp_directory_path()/(L"aldibas-webp-publish-"+std::to_wstring(GetCurrentProcessId()));
        require(std::filesystem::create_directory(directory),"fixture exists");struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove_all(p,e);}}cleanup{directory};
        reachedEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);releaseEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);require(reachedEvent&&releaseEvent,"event creation");
        target=directory/L"target.webp";if(existing){{std::ofstream out(target,std::ios::binary);out<<"original output";require(bool(out),"target fixture");}original=bytes(target);}
        auto image=ImageDocument::create(64,48,depth,true).image();for(size_t i=0;i<image.buffer.pixels.size();++i)image.buffer.pixels[i]=BYTE(i*43);
        std::ifstream profile(L"C:/Windows/System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);image.icc.assign(std::istreambuf_iterator<char>(profile),{});require(image.icc.size()>128,"ICC fixture");image.resolution=ImageResolution{300,150};
        ImageDocument doc(std::move(image),target);doc.webpOptions={75,4,true};doc.adjust({0,0,64,48},10,0);doc.adjust({0,0,64,48},20,0);require(doc.undo(),"redo fixture");pixels=doc.image().buffer.pixels;icc=doc.image().icc;
        auto reference=directory/L"reference.dat";encodeWebP(reference,doc.image(),doc.webpOptions);auto ref=bytes(reference);expected.assign(ref.begin(),ref.end());std::filesystem::remove(reference);
        input.emplace(std::move(doc));MainFrame main;app=&main;hook=boundary;require(SetTimer(nullptr,0,30,drive)!=0,"timer");main.run(GetModuleHandleW(nullptr),SW_HIDE,nullptr);
        require(passed && !failed,"boundary workflow failed");result=0;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());if(releaseEvent)SetEvent(releaseEvent);}
    if(reachedEvent)CloseHandle(reachedEvent);if(releaseEvent)CloseHandle(releaseEvent);CoUninitialize();return result;
}
