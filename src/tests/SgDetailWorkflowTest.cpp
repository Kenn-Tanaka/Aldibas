#include "ui/FilterDialog.h"
#include "ui/UiFont.h"
#include "io/WicImageIO.h"
#include <commctrl.h>
#include <cstdio>
#include <cstring>

using namespace aldibas;
namespace {
HWND dialog{};FilterOptions* options{};std::optional<PngImage> preview;const PngImage* source{};int stage{},mode{},ticks{},captureMode{6};bool failed{},cancelling{};std::filesystem::path shot;
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
BOOL CALLBACK find(HWND h,LPARAM){wchar_t title[32]{};GetWindowTextW(h,title,32);if(!wcscmp(title,L"フィルタ"))dialog=h;return TRUE;}
void choose(int id,int index){SendDlgItemMessageW(dialog,id,CB_SETCURSEL,index,0);SendMessageW(dialog,WM_COMMAND,MAKEWPARAM(id,CBN_SELCHANGE),0);}
void tick(){SendMessageW(dialog,WM_TIMER,1,0);}
void capture(){if(shot.empty())return;RECT r{};GetWindowRect(dialog,&r);auto dc=GetWindowDC(dialog),mem=CreateCompatibleDC(dc);BITMAPINFO info{};info.bmiHeader={sizeof(BITMAPINFOHEADER),r.right-r.left,-(r.bottom-r.top),1,32,BI_RGB};void* pixels{};auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);require(bitmap&&mem,"capture allocation");auto old=SelectObject(mem,bitmap);const auto printed=PrintWindow(dialog,mem,PW_RENDERFULLCONTENT);GdiFlush();PngImage image{ImageBuffer(r.right-r.left,r.bottom-r.top,8),false,{}};if(printed)memcpy(image.buffer.pixels.data(),pixels,image.buffer.pixels.size());SelectObject(mem,old);DeleteObject(bitmap);DeleteDC(mem);ReleaseDC(dialog,dc);require(printed!=FALSE,"capture");for(size_t i=3;i<image.buffer.pixels.size();i+=4)image.buffer.pixels[i]=255;WicImageIO{}.save(shot,image);}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){try{
    require(++ticks<600,"SG detail UI timeout");dialog=nullptr;EnumThreadWindows(GetCurrentThreadId(),find,0);if(!dialog||!IsWindowVisible(dialog))return;
    if(cancelling){SendMessageW(dialog,WM_COMMAND,IDCANCEL,0);return;}
    if(stage==0){
        require(SendDlgItemMessageW(dialog,101,CB_GETCURSEL,0,0)==12&&!IsWindowEnabled(GetDlgItem(dialog,102)),"SG detail entry");
        require(!IsWindowVisible(GetDlgItem(dialog,1000))&&SendDlgItemMessageW(dialog,125,CB_GETCOUNT,0,0)==8,"SG detail controls");
        choose(125,4);SetDlgItemTextW(dialog,128,L"0");tick();require(!IsWindowEnabled(GetDlgItem(dialog,IDOK))&&!preview,"invalid spacing accepted/stale preview");
        SendMessageW(dialog,WM_COMMAND,112,0);require(options->sgOperation==SgOperation::XY&&options->sgDegree==SgDegree::Quadratic&&options->sgHx==1&&options->sgGain==1,"SG detail reset changed operation");
        choose(101,10);require(GetDlgItemInt(dialog,1024,nullptr,FALSE)==1,"SG detail to Custom not identity");choose(101,12);
        SetDlgItemTextW(dialog,132,L"0");tick();require(!IsWindowEnabled(GetDlgItem(dialog,IDOK)),"zero gain accepted");SetDlgItemTextW(dialog,132,L"3.25");tick();stage=1;
    }
    if(stage==1){
        choose(125,mode);choose(123,mode%2);
        require((IsWindowVisible(GetDlgItem(dialog,132))!=FALSE)==(mode!=7)&&(IsWindowVisible(GetDlgItem(dialog,134))!=FALSE)==(mode==7),"gain/strength visibility");
        SetDlgItemTextW(dialog,128,L"1.5");SetDlgItemTextW(dialog,130,L"0.75");SetDlgItemTextW(dialog,132,L"3.25");SetDlgItemTextW(dialog,134,L"0.8");SetDlgItemInt(dialog,103,37,FALSE);CheckDlgButton(dialog,105,BST_UNCHECKED);tick();stage=2;return;
    }
    if(stage==2){
        if(!preview)return;
        require(options->sgOperation==SgOperation(mode)&&preview->buffer.pixels==filterTile(*source,*options,filterRegion(*source,*options)).buffer.pixels,"latest SG detail preview differs");
        if(mode==captureMode)capture();
        if(++mode<8){stage=1;return;}
        SetDlgItemTextW(dialog,134,L"2.1");tick();require(!IsWindowEnabled(GetDlgItem(dialog,IDOK))&&!preview,"invalid lambda accepted/stale preview");
        SendMessageW(dialog,WM_COMMAND,112,0);require(options->sgOperation==SgOperation::Sharpen&&options->sgStrength==.5&&options->sgHx==1&&options->amount==37&&!options->channels[1],"SG reset lost amount/channel");stage=3;return;
    }
    if(stage==3&&preview){SendMessageW(dialog,WM_COMMAND,IDOK,0);stage=4;}
}catch(const std::exception& e){fprintf(stderr,"SG detail UI: %s\n",e.what());failed=true;KillTimer(nullptr,timer);if(dialog)SendMessageW(dialog,WM_COMMAND,IDCANCEL,0);}}
}
int wmain(int argc,wchar_t** argv){if(argc<4||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;try{
    const int depth=_wtoi(argv[1]);const bool alpha=_wtoi(argv[2])!=0;UiFontScope font({0,_wtoi(argv[3])});if(argc>4)shot=argv[4];if(argc>5)captureMode=_wtoi(argv[5]);
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_STANDARD_CLASSES|ICC_BAR_CLASSES};InitCommonControlsEx(&controls);
    PngImage image{ImageBuffer(19,17,depth),alpha,{}};image.resolution=ImageResolution{300,150};for(size_t i=0;i<image.buffer.pixels.size();++i)image.buffer.pixels[i]=uint8_t(i*37+11);source=&image;
    ImageDocument document(image,{});document.transform(Transform::FlipH);document.undo();const auto original=image.buffer.pixels;
    FilterOptions config;setSgDetail(config,SgOperation::X);config.mask={{2,2,17,15},true};options=&config;
    auto callback=[&](const PngImage* p,Rect){if(p)preview=*p;else preview.reset();};auto timer=SetTimer(nullptr,0,30,drive);require(timer!=0,"timer");
    auto result=editFilter(nullptr,image,document.historyLimit(),config,callback);KillTimer(nullptr,timer);
    require(!failed&&stage==4&&result&&image.buffer.pixels==original&&document.canRedo(),"SG detail preview altered original/history");
    require(result->buffer.pixels==filterTile(image,config,filterRegion(image,config)).buffer.pixels,"SG detail apply differs from preview");
    require(document.commitFilter(config,std::move(result->buffer))&&document.undo()&&!document.canUndo()&&document.canRedo()&&document.image().buffer.pixels==original,"SG detail one Undo");
    cancelling=true;timer=SetTimer(nullptr,0,30,drive);auto cancelled=editFilter(nullptr,image,document.historyLimit(),config,callback);KillTimer(nullptr,timer);require(!cancelled&&!preview&&document.canRedo(),"SG detail cancel loses Redo");
    puts("All 8 SG modes: latest preview, invalid input, defaults, Custom isolation, commit, cancel and Undo passed");
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}CoUninitialize();}
