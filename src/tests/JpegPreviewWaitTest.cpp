// Hold the preview worker at the WIC boundary to exercise an uninterruptible wait.
#include "ui/JpegDialogInternal.h"
#include <commctrl.h>
#include <algorithm>
#include <format>
#include <fstream>
#include <cstdio>
using namespace aldibas;
namespace {
HANDLE entered{},releaseWorker{};HWND dialog{},owner{};JpegDialogState* active{};ImageDocument* document{};
std::filesystem::path folder,target;std::vector<BYTE> pixels,icc;int phase{},ticks{},waitingTicks{};bool passed{},viaClose{};
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
std::string bytes(const std::filesystem::path& p){std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
INT_PTR CALLBACK wrapper(HWND h,UINT msg,WPARAM w,LPARAM l){if(msg==WM_INITDIALOG)dialog=h;return jpegDialog(h,msg,w,l);}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){
    try{
        require(++ticks<200,"wait test timed out");if(!dialog)return;
        if(phase==0){
            if(WaitForSingleObject(entered,0)!=WAIT_OBJECT_0)return;
            require(!IsWindowEnabled(owner),"owner enabled while preview active");
            if(viaClose)SendMessageW(dialog,WM_CLOSE,0,0);else SendMessageW(dialog,WM_COMMAND,IDCANCEL,0);
            require(IsWindow(dialog) && active->closing && active->stop.stop_requested(),"dialog closed before worker stopped");
            wchar_t status[128]{};GetDlgItemTextW(dialog,107,status,128);
            require(std::wstring(status)==L"中止中… 処理の終了を待っています","waiting message missing");
            for(int id:{101,102,103,104,105,106,108,IDOK,IDCANCEL})require(!IsWindowEnabled(GetDlgItem(dialog,id)),"control enabled while stopping");
            const auto generation=active->generation;
            SendMessageW(dialog,WM_COMMAND,MAKEWPARAM(101,EN_CHANGE),0);SendMessageW(dialog,WM_COMMAND,IDOK,0);SendMessageW(dialog,WM_CLOSE,0,0);
            require(active->generation==generation && IsWindow(dialog) && !active->pending,"stopping dialog accepted input");
            phase=1;
        }else if(phase==1){
            require(IsWindow(dialog) && !IsWindowEnabled(owner),"dialog or owner unlocked while worker active");
            require(document->image().buffer.pixels==pixels && document->image().icc==icc && document->image().resolution==ImageResolution{300,150} && document->dirty() && document->canUndo() && document->canRedo() && document->path()==target && bytes(target)=="original target","waiting changed document or target");
            int owned=0;for(const auto& e:std::filesystem::directory_iterator(folder))if(e.path()!=target){++owned;require(!DeleteFileW(e.path().c_str()),"worker output not owned");}
            require(owned==1,"worker output missing");
            if(++waitingTicks>=5){phase=2;SetEvent(releaseWorker);KillTimer(nullptr,timer);}
        }
    }catch(const std::exception& e){fprintf(stderr,"phase %d: %s\n",phase,e.what());SetEvent(releaseWorker);KillTimer(nullptr,timer);if(dialog)EndDialog(dialog,IDCANCEL);}
}
}
namespace aldibas {void testJpegPreviewWait(){SetEvent(entered);if(WaitForSingleObject(releaseWorker,10000)!=WAIT_OBJECT_0)throw std::runtime_error("worker wait timeout");}}
int wmain(int argc,wchar_t** argv){
    if(argc!=2 || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    int code=1;
    try{
        viaClose=_wtoi(argv[1])!=0;folder=std::filesystem::temp_directory_path()/(L"aldibas-jpeg-wait-"+std::to_wstring(GetCurrentProcessId()));
        require(std::filesystem::create_directory(folder),"fixture exists");struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove_all(p,e);}}cleanup{folder};
        entered=CreateEventW(nullptr,TRUE,FALSE,nullptr);releaseWorker=CreateEventW(nullptr,TRUE,FALSE,nullptr);require(entered&&releaseWorker,"event creation");
        target=folder/L"target.jpg";{std::ofstream out(target,std::ios::binary);out<<"original target";require(bool(out),"target fixture");}
        auto image=ImageDocument::create(320,240,16,true).image();for(size_t i=0;i<image.buffer.pixels.size();++i)image.buffer.pixels[i]=BYTE(i*71);
        std::ifstream profile(L"C:/Windows/System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);image.icc.assign(std::istreambuf_iterator<char>(profile),{});require(image.icc.size()>128,"ICC fixture");image.resolution=ImageResolution{300,150};
        ImageDocument doc(std::move(image),target);doc.adjust({0,0,320,240},10,0);doc.adjust({0,0,320,240},20,0);require(doc.undo(),"redo fixture");document=&doc;pixels=doc.image().buffer.pixels;icc=doc.image().icc;
        owner=CreateWindowExW(0,L"STATIC",L"owner",WS_OVERLAPPEDWINDOW,0,0,200,100,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);require(owner!=nullptr,"owner creation");
        {
            WicImageIO io;JpegDialogState state{doc.image(),io,{}};state.temporary=folder/L"seed.jpg";state.previewOnly=viaClose;state.sourceId=1;active=&state;
            require(SetTimer(nullptr,0,50,drive)!=0,"timer");
            auto result=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(206),owner,wrapper,reinterpret_cast<LPARAM>(&state));
            require(result==IDCANCEL && phase==2 && waitingTicks>=5 && IsWindowEnabled(owner),"wait did not complete correctly");
            require(!state.job.valid() && !state.decoded,"cancelled worker published result");
        }
        require(bytes(target)=="original target" && std::distance(std::filesystem::directory_iterator(folder),std::filesystem::directory_iterator{})==1,"cancel leaked output");
        passed=true;DestroyWindow(owner);owner=nullptr;code=0;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());SetEvent(releaseWorker);if(owner)DestroyWindow(owner);}
    if(entered)CloseHandle(entered);if(releaseWorker)CloseHandle(releaseWorker);CoUninitialize();return code;
}
