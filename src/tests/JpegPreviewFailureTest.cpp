// Exercise asynchronous encoder failures through the production JPEG dialog.
#include "ui/JpegDialogInternal.h"
#include <commctrl.h>
#include <algorithm>
#include <format>
#include <atomic>
#include <fstream>
#include <cstdio>
using namespace aldibas;
namespace {
std::atomic<int> fault{-1},reached{-1};
JpegDialogState* state{}; ImageDocument* doc{}; HWND dialog{};
std::filesystem::path folder,target,previous,latest;
std::vector<BYTE> pixels,icc; int depth{},phase{},ticks{},requestedFault{}; bool passed{};
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
std::string bytes(const std::filesystem::path& p){std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
INT_PTR CALLBACK wrapper(HWND h,UINT msg,WPARAM w,LPARAM l){if(msg==WM_INITDIALOG)dialog=h;return jpegDialog(h,msg,w,l);}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){
    try {
        require(++ticks<200,"preview failure test timeout");if(!dialog)return;
        if(phase==0){
            if(!state->decoded || state->ready!=state->generation)return;
            previous=state->temporary;require(std::filesystem::exists(previous),"initial preview missing");
            fault=requestedFault;phase=1;SetDlgItemInt(dialog,101,43,FALSE);require(!IsWindowEnabled(GetDlgItem(dialog,IDOK)),"changed preview save enabled");
        } else if(phase==1){
            if(reached.load()<0 || state->job.valid() || state->pending)return;
            require(!IsWindowEnabled(GetDlgItem(dialog,IDOK)) && !state->decoded,"failed preview save enabled");
            wchar_t status[256]{};GetDlgItemTextW(dialog,107,status,256);
            require(status[0]!=L'\0' && std::wstring(status)!=L"圧縮結果を計算中…","failure message missing");
            require(bytes(target)=="original target","failure damaged target");
            require(doc->image().buffer.pixels==pixels && doc->image().icc==icc && doc->image().buffer.depth==depth && doc->image().hasAlpha && doc->image().resolution==ImageResolution{300,150} && doc->dirty() && doc->canUndo() && doc->canRedo() && doc->path()==target,"failure damaged document");
            int files=0;for(auto& e:std::filesystem::directory_iterator(folder)){if(e.path()!=target){++files;require(e.path()==previous,"failed preview leaked");}}
            require(files==1,"previous preview missing");
            fault=-1;phase=2;SetDlgItemInt(dialog,101,44,FALSE);
        } else if(phase==2){
            if(!state->decoded || state->ready!=state->generation || !IsWindowEnabled(GetDlgItem(dialog,IDOK)))return;
            latest=state->temporary;require(latest!=previous && !std::filesystem::exists(previous),"retry retained old output");
            require(bytes(target)=="original target","retry damaged target");
            SendMessageW(dialog,WM_COMMAND,IDCANCEL,0);passed=true;KillTimer(nullptr,timer);
        }
    }catch(const std::exception& e){fprintf(stderr,"phase %d: %s\n",phase,e.what());KillTimer(nullptr,timer);if(dialog)EndDialog(dialog,IDCANCEL);}
}
}
namespace aldibas {
int testBatchOutput(int step,int result){
    if(step!=fault.load())return result;
    reached=step;if(step==0)throw std::bad_alloc();return step==1?1:EOF;
}
}
int wmain(int argc,wchar_t** argv){
    if(argc!=3 || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    int exitCode=1;
    try{
        depth=_wtoi(argv[1]);const int requested=_wtoi(argv[2]);requestedFault=requested;require((depth==8 || depth==16) && requested>=0 && requested<4,"arguments");
        folder=std::filesystem::temp_directory_path()/(L"aldibas-preview-failure-"+std::to_wstring(GetCurrentProcessId()));
        require(std::filesystem::create_directory(folder),"fixture exists");
        struct Cleanup{std::filesystem::path path;~Cleanup(){std::error_code e;std::filesystem::remove_all(path,e);}}cleanup{folder};
        target=folder/L"target.jpg";{std::ofstream out(target,std::ios::binary);out<<"original target";require(bool(out),"target fixture");}
        auto image=ImageDocument::create(320,240,depth,true).image();
        for(size_t i=0;i<image.buffer.pixels.size();++i)image.buffer.pixels[i]=BYTE(i*71);
        std::ifstream profile(L"C:/Windows/System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);image.icc.assign(std::istreambuf_iterator<char>(profile),{});require(image.icc.size()>128,"ICC fixture");image.resolution=ImageResolution{300,150};
        ImageDocument document(std::move(image),target);document.adjust({0,0,320,240},10,0);document.adjust({0,0,320,240},20,0);require(document.undo(),"redo fixture");doc=&document;pixels=document.image().buffer.pixels;icc=document.image().icc;
        {
            WicImageIO io;JpegDialogState current{document.image(),io,{}};current.temporary=folder/L"seed.jpg";state=&current;
            // Fail only the second generation, after the first preview has succeeded.
            require(SetTimer(nullptr,0,50,drive)!=0,"timer");
            DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(206),nullptr,wrapper,reinterpret_cast<LPARAM>(&current));
        }
        require(passed && reached==requested,"failure/retry not observed");
        require(!std::filesystem::exists(previous) && !std::filesystem::exists(latest) && bytes(target)=="original target","cancel cleanup failed");
        exitCode=0;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());}
    CoUninitialize();return exitCode;
}
