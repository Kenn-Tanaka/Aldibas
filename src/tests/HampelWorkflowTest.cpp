#include "ui/FilterDialog.h"
#include "ui/UiFont.h"
#include "io/WicImageIO.h"
#include <commctrl.h>
#include <cstdio>
#include <cstring>
#include <format>

using namespace aldibas;
namespace {
HWND dialog{};FilterOptions* options{};const PngImage* source{};std::optional<PngImage> preview;int stage{},ticks{};bool failed{},cancelRun{};std::filesystem::path shot;
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
BOOL CALLBACK find(HWND h,LPARAM){wchar_t title[32]{};GetWindowTextW(h,title,32);if(!wcscmp(title,L"フィルタ"))dialog=h;return TRUE;}
void choose(int id,int value){SendDlgItemMessageW(dialog,id,CB_SETCURSEL,value,0);SendMessageW(dialog,WM_COMMAND,MAKEWPARAM(id,CBN_SELCHANGE),0);}
void tick(){SendMessageW(dialog,WM_TIMER,1,0);}
std::wstring text(int id){wchar_t buffer[512]{};GetDlgItemTextW(dialog,id,buffer,512);return buffer;}
void capture(){if(shot.empty())return;RECT r{};GetWindowRect(dialog,&r);auto dc=GetWindowDC(dialog),mem=CreateCompatibleDC(dc);BITMAPINFO info{};info.bmiHeader={sizeof(BITMAPINFOHEADER),r.right-r.left,-(r.bottom-r.top),1,32,BI_RGB};void* pixels{};auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);require(bitmap&&mem,"capture allocation");auto old=SelectObject(mem,bitmap);const auto printed=PrintWindow(dialog,mem,PW_RENDERFULLCONTENT);GdiFlush();PngImage image{ImageBuffer(r.right-r.left,r.bottom-r.top,8),false,{}};if(printed)memcpy(image.buffer.pixels.data(),pixels,image.buffer.pixels.size());SelectObject(mem,old);DeleteObject(bitmap);DeleteDC(mem);ReleaseDC(dialog,dc);require(printed!=FALSE,"capture");for(size_t i=3;i<image.buffer.pixels.size();i+=4)image.buffer.pixels[i]=255;WicImageIO{}.save(shot,image);}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){try{
    require(++ticks<300,"Hampel UI timeout");dialog=nullptr;EnumThreadWindows(GetCurrentThreadId(),find,0);if(!dialog||!IsWindowVisible(dialog))return;
    if(cancelRun){SendMessageW(dialog,WM_COMMAND,IDCANCEL,0);return;}
    switch(stage){
    case 0:
        require(SendDlgItemMessageW(dialog,101,CB_GETCURSEL,0,0)==13&&IsWindowEnabled(GetDlgItem(dialog,102)),"Hampel entry/size");
        require(!IsWindowEnabled(GetDlgItem(dialog,104))&&IsDlgButtonChecked(dialog,105)==BST_CHECKED,"group channels");
        choose(137,0);CheckDlgButton(dialog,105,BST_UNCHECKED);SendMessageW(dialog,WM_COMMAND,105,0);choose(137,1);require(!IsWindowEnabled(GetDlgItem(dialog,105))&&IsDlgButtonChecked(dialog,105)==BST_CHECKED,"group channel override");choose(137,0);require(IsWindowEnabled(GetDlgItem(dialog,105))&&IsDlgButtonChecked(dialog,105)==BST_UNCHECKED,"independent channel restore");
        SetDlgItemTextW(dialog,139,L"0");tick();require(!IsWindowEnabled(GetDlgItem(dialog,IDOK))&&!preview&&text(143).empty(),"invalid k/stale diagnostics");
        SendMessageW(dialog,WM_COMMAND,112,0);require(options->hampel.color==HampelColor::LumaRgb&&options->size==3&&options->hampel.k==3&&options->hampel.minimum==1,"Hampel defaults");
        choose(137,0);require(IsDlgButtonChecked(dialog,105)==BST_UNCHECKED,"reset lost independent channel memory");
        choose(102,2);SetDlgItemTextW(dialog,139,L"0.75");SetDlgItemTextW(dialog,141,L"0");SetDlgItemInt(dialog,103,0,FALSE);tick();++stage;break;
    case 1:
        if(!preview)return;
        require(preview->buffer.pixels==filterTile(*source,*options,filterRegion(*source,*options)).buffer.pixels,"zero amount preview");
        require(text(143).find(L"変更: 0 /")!=std::wstring::npos,"zero amount changed count");
        SetDlgItemTextW(dialog,141,L"256");tick();require(!IsWindowEnabled(GetDlgItem(dialog,IDOK))&&!preview&&text(143).empty(),"invalid floor/stale stats");
        SetDlgItemTextW(dialog,141,L"1");SetDlgItemInt(dialog,103,37,FALSE);choose(137,1);tick();++stage;break;
    case 2:
        if(!preview)return;
        {FilterDiagnostics d;auto expected=filterTile(*source,*options,filterRegion(*source,*options),{},&d);require(preview->buffer.pixels==expected.buffer.pixels,"Hampel latest preview");require(text(143).find(std::format(L"検出: {} / {}",d.detected,d.eligible))!=std::wstring::npos&&text(143).find(std::format(L"変更: {} / {}",d.changed,d.eligible))!=std::wstring::npos,"Hampel diagnostics differ");}
        capture();SendMessageW(dialog,WM_COMMAND,IDOK,0);++stage;break;
    }
}catch(const std::exception& e){fprintf(stderr,"Hampel UI: %s\n",e.what());failed=true;KillTimer(nullptr,timer);if(dialog)SendMessageW(dialog,WM_COMMAND,IDCANCEL,0);}}
}
int wmain(int argc,wchar_t** argv){if(argc<4||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;try{
    const int depth=_wtoi(argv[1]);UiFontScope font({0,_wtoi(argv[3])});if(argc>4)shot=argv[4];INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_STANDARD_CLASSES|ICC_BAR_CLASSES};InitCommonControlsEx(&controls);
    PngImage image{ImageBuffer(19,17,depth),_wtoi(argv[2])!=0,{}};image.resolution=ImageResolution{300,150};for(size_t i=0;i<image.buffer.pixels.size();++i)image.buffer.pixels[i]=uint8_t(i*37+11);source=&image;const auto original=image.buffer.pixels;
    ImageDocument document(image,{});document.transform(Transform::FlipH);document.undo();FilterOptions config;config.kind=FilterKind::Hampel;config.mask={{2,2,17,15},true};options=&config;
    auto callback=[&](const PngImage* p,Rect){if(p)preview=*p;else preview.reset();};auto timer=SetTimer(nullptr,0,30,drive);require(timer!=0,"timer");auto result=editFilter(nullptr,image,document.historyLimit(),config,callback);KillTimer(nullptr,timer);
    require(!failed&&stage==3&&result&&image.buffer.pixels==original&&document.canRedo(),"Hampel original/history changed before apply");require(result->buffer.pixels==filterTile(image,config,filterRegion(image,config)).buffer.pixels,"Hampel apply differs");require(document.commitFilter(config,std::move(result->buffer))&&document.undo()&&!document.canUndo()&&document.canRedo()&&document.image().buffer.pixels==original,"Hampel one Undo");
    cancelRun=true;timer=SetTimer(nullptr,0,30,drive);auto cancelled=editFilter(nullptr,image,document.historyLimit(),config,callback);KillTimer(nullptr,timer);require(!cancelled&&!preview&&document.canRedo(),"Hampel cancel/Redo");puts("Hampel UI: channels, validation, reset, diagnostics, latest preview, apply/cancel and Undo passed");
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}CoUninitialize();}
