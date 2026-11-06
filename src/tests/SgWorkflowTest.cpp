#include "ui/FilterDialog.h"
#include "ui/UiFont.h"
#include "io/WicImageIO.h"
#include <commctrl.h>
#include <cstdio>
#include <cstring>
#include <cwchar>

using namespace aldibas;
namespace {
int stage{},ticks{},mode{};bool failed{},seen{};HWND dialog{};FilterOptions* options{};std::optional<PngImage> preview;std::filesystem::path shot;
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
BOOL CALLBACK find(HWND h,LPARAM){wchar_t title[32]{};GetWindowTextW(h,title,32);if(!wcscmp(title,L"フィルタ"))dialog=h;return TRUE;}
void choose(int id,int index){SendDlgItemMessageW(dialog,id,CB_SETCURSEL,index,0);SendMessageW(dialog,WM_COMMAND,MAKEWPARAM(id,CBN_SELCHANGE),0);}
void capture(){if(shot.empty())return;RECT r{};GetWindowRect(dialog,&r);auto dc=GetWindowDC(dialog),mem=CreateCompatibleDC(dc);BITMAPINFO info{};info.bmiHeader={sizeof(BITMAPINFOHEADER),r.right-r.left,-(r.bottom-r.top),1,32,BI_RGB};void* pixels{};auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);require(bitmap&&mem,"capture allocation");auto old=SelectObject(mem,bitmap);const auto printed=PrintWindow(dialog,mem,PW_RENDERFULLCONTENT);GdiFlush();PngImage image{ImageBuffer(r.right-r.left,r.bottom-r.top,8),false,{}};if(printed)memcpy(image.buffer.pixels.data(),pixels,image.buffer.pixels.size());SelectObject(mem,old);DeleteObject(bitmap);DeleteDC(mem);ReleaseDC(dialog,dc);require(printed!=FALSE,"capture");for(size_t i=3;i<image.buffer.pixels.size();i+=4)image.buffer.pixels[i]=255;WicImageIO{}.save(shot,image);}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){try{
    require(++ticks<200,"SG workflow timeout");dialog=nullptr;EnumThreadWindows(GetCurrentThreadId(),find,0);if(!dialog||!IsWindowVisible(dialog))return;
    if(mode==1){SendMessageW(dialog,WM_COMMAND,IDCANCEL,0);return;}
    switch(stage){
    case 0:
        require(SendDlgItemMessageW(dialog,101,CB_GETCURSEL,0,0)==11&&!IsWindowEnabled(GetDlgItem(dialog,102)),"SG entry/fixed size");
        require(IsWindowVisible(GetDlgItem(dialog,1048))&&(GetWindowLongPtrW(GetDlgItem(dialog,1000),GWL_STYLE)&ES_READONLY),"SG grid not read-only");
        choose(123,1);require(options->sgDegree==SgDegree::Quartic,"SG degree switch");
        SendMessageW(dialog,WM_COMMAND,112,0);require(options->sgDegree==SgDegree::Quadratic&&SendDlgItemMessageW(dialog,123,CB_GETCURSEL,0,0)==0,"SG reset");
        choose(123,1);choose(101,10);require(!(GetWindowLongPtrW(GetDlgItem(dialog,1000),GWL_STYLE)&ES_READONLY),"Custom remains read-only");
        require(options->coefficients==sgKernel(SgDegree::Quartic),"SG to Custom loses precision");
        choose(101,11);SetDlgItemTextW(dialog,1000,L"0.123456789");
        SetDlgItemInt(dialog,103,37,FALSE);CheckDlgButton(dialog,105,BST_UNCHECKED);SendMessageW(dialog,WM_TIMER,1,0);
        require(options->coefficients==sgKernel(SgDegree::Quartic),"SG uses edited/rounded fields");
        choose(123,1);++stage;break; // Restore displayed fields after deliberate programmatic tampering.
    case 1:
        if(!preview)return;
        require(options->sgDegree==SgDegree::Quartic&&options->amount==37&&!options->channels[1],"SG settings");
        seen=true;capture();SendMessageW(dialog,WM_COMMAND,IDOK,0);++stage;break;
    }
}catch(const std::exception& e){fprintf(stderr,"SG UI: %s\n",e.what());failed=true;KillTimer(nullptr,timer);if(dialog)SendMessageW(dialog,WM_COMMAND,IDCANCEL,0);}}
}
int wmain(int argc,wchar_t** argv){if(argc<4||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;try{
    const int depth=_wtoi(argv[1]);const bool alpha=_wtoi(argv[2])!=0;UiFontScope font({0,_wtoi(argv[3])});if(argc>4)shot=argv[4];
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_STANDARD_CLASSES|ICC_BAR_CLASSES};InitCommonControlsEx(&controls);
    PngImage image{ImageBuffer(19,17,depth),alpha,{}};image.resolution=ImageResolution{300,150};for(size_t i=0;i<image.buffer.pixels.size();++i)image.buffer.pixels[i]=uint8_t(i*37+11);
    const auto original=image.buffer.pixels;ImageDocument document(image,{});document.transform(Transform::FlipH);document.undo();
    FilterOptions config;setSgSmoothing(config,SgDegree::Quadratic);config.mask={{2,2,17,15},true};options=&config;
    auto callback=[&](const PngImage* p,Rect){if(p)preview=*p;else preview.reset();};
    auto timer=SetTimer(nullptr,0,30,drive);require(timer!=0,"timer");auto result=editFilter(nullptr,image,document.historyLimit(),config,callback);KillTimer(nullptr,timer);
    require(!failed&&seen&&result&&image.buffer.pixels==original&&document.canRedo(),"SG preview changed source/history");
    require(result->buffer.pixels==filterTile(image,config,filterRegion(image,config)).buffer.pixels,"SG preview/apply mismatch");
    require(document.commitFilter(config,std::move(result->buffer))&&document.undo()&&document.canRedo()&&!document.canUndo(),"SG apply/one Undo");
    mode=1;preview.reset();timer=SetTimer(nullptr,0,30,drive);auto cancelled=editFilter(nullptr,image,document.historyLimit(),config,callback);KillTimer(nullptr,timer);
    require(!cancelled&&!preview&&document.canRedo()&&document.image().buffer.pixels==original,"SG cancel loses original/Redo");
    puts("SG UI degree/reset/read-only precision/Custom transition/preview/apply/cancel passed");
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}CoUninitialize();}
