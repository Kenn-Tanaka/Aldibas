#include "ui/MainFrame.h"
#include "ScreenReadback.h"
#include "ui/ScreenCapture.h"
#include <dwmapi.h>
#include <commctrl.h>
#include <cstdio>
#include <format>
#include <fstream>
#include <algorithm>
#include <cstring>
namespace aldibas {struct DisplayCorrectionTestAccess {
    static const ImageDocument& doc(const MainFrame& a){return *a.document_;}
    static DisplayCorrection correction(const MainFrame& a){return a.displayCorrection_;}
    static View view(const MainFrame& a){return a.view_;}
    static SelectionMask selection(const MainFrame& a){return a.selectionMask();}
    static void select(MainFrame& a){a.setSelection({{1,1,4,3},true});}
    static std::array<BYTE,4> gpu(MainFrame& a){
        auto& c=a.canvas_;c.draw(a.canvasWindow_,a.io_,a.document_->image(),a.view_,{});
        if(c.tiles_.empty())throw std::runtime_error("canvas did not build image tiles");auto tile=c.tiles_.begin()->second;
        const auto props=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ|D2D1_BITMAP_OPTIONS_CANNOT_DRAW,tile->GetPixelFormat(),96,96);
        ComPtr<ID2D1Bitmap1> cpu;check(c.context_->CreateBitmap(tile->GetPixelSize(),nullptr,0,&props,&cpu),"readback bitmap");check(cpu->CopyFromBitmap(nullptr,tile.Get(),nullptr),"readback copy");
        D2D1_MAPPED_RECT mapped{};check(cpu->Map(D2D1_MAP_OPTIONS_READ,&mapped),"readback map");const auto result=test::screenSample16(mapped.bits);check(cpu->Unmap(),"readback unmap");return result;
    }
};}
using namespace aldibas;
namespace {
MainFrame* app{};HWND frame{};int stage{};bool passed{},reading{};HANDLE locked=INVALID_HANDLE_VALUE;
std::filesystem::path folder,path,config,qa;std::optional<PngImage> original;View before{};std::array<BYTE,4> baseline{};
DisplayCorrection chosen{true,{200,50,100}};
void require(bool v,const char* s){if(!v)throw std::runtime_error(s);}
BOOL CALLBACK find(HWND h,LPARAM){wchar_t c[80]{};GetClassNameW(h,c,80);if(wcscmp(c,L"Aldibas.Frame")==0)frame=h;return TRUE;}
void unchanged(){const auto& d=DisplayCorrectionTestAccess::doc(*app);auto v=DisplayCorrectionTestAccess::view(*app);require(d.image().buffer.pixels==original->buffer.pixels&&d.image().icc==original->icc&&d.image().resolution==original->resolution&&d.path()==path&&!d.dirty()&&d.canRedo(),"display changed document/history");require(v.x==before.x&&v.y==before.y&&v.scale==before.scale&&sameSelection(DisplayCorrectionTestAccess::selection(*app),SelectionMask{{1,1,4,3},true}),"display changed view/selection");}
void set(HWND h){CheckDlgButton(h,100,BST_CHECKED);SendMessageW(h,WM_COMMAND,MAKEWPARAM(100,BN_CLICKED),0);SetDlgItemTextW(h,101,L"2.00");SetDlgItemTextW(h,102,L"0.50");SetDlgItemTextW(h,103,L"1.00");}
void screenshot(HWND h){if(qa.empty())return;BOOL disabled=TRUE;DwmSetWindowAttribute(h,DWMWA_TRANSITIONS_FORCEDISABLED,&disabled,sizeof(disabled));SetWindowPos(h,HWND_TOPMOST,300,200,0,0,SWP_NOSIZE|SWP_SHOWWINDOW);RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);DwmFlush();WicImageIO io;io.save(qa/L"display-gamma.bmp",captureScreen(captureBounds(h,CaptureMode::Window)));}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){
    EnumThreadWindows(GetCurrentThreadId(),find,0);if(!frame)return;auto cmd=[&](int id){SendMessageW(frame,WM_COMMAND,id,0);};auto popup=GetLastActivePopup(frame);
    try{
        if(reading){require(DisplayCorrectionTestAccess::correction(*app)==chosen&&loadAppSettings(config).display==chosen,"restart gamma");auto actual=DisplayCorrectionTestAccess::gpu(*app);WicImageIO io;auto source=io.screenTile16(*original,{0,0,1,1},frame,true,chosen);std::array<BYTE,8> expected{};check(source->CopyPixels(nullptr,8,8,expected.data()),"expected gamma pixel");require(actual==test::screenSample16(expected.data()),"restart GPU gamma");passed=true;KillTimer(nullptr,timer);DestroyWindow(frame);return;}
        switch(stage++){
        case 0:cmd(130);cmd(116);cmd(934);DisplayCorrectionTestAccess::select(*app);before=DisplayCorrectionTestAccess::view(*app);baseline=DisplayCorrectionTestAccess::gpu(*app);cmd(188);break;
        case 1:{
            require(popup!=frame,"gamma dialog");set(popup);require(DisplayCorrectionTestAccess::correction(*app)==chosen,"live gamma");const auto corrected=DisplayCorrectionTestAccess::gpu(*app);require(corrected!=baseline&&corrected[3]==baseline[3],"GPU candidate/alpha");
            require(SendDlgItemMessageW(popup,201,TBM_GETPOS,0,0)==200&&SendDlgItemMessageW(popup,202,TBM_GETPOS,0,0)==50,"numeric slider sync");SetDlgItemTextW(popup,101,L"4.01");require(!IsWindowEnabled(GetDlgItem(popup,IDOK))&&DisplayCorrectionTestAccess::correction(*app)==chosen,"invalid gamma preview");SendMessageW(popup,WM_COMMAND,IDOK,0);require(IsWindow(popup),"invalid applied");
            SendMessageW(popup,WM_COMMAND,104,0);require(!DisplayCorrectionTestAccess::correction(*app).enabled&&DisplayCorrectionTestAccess::gpu(*app)==baseline,"reset gamma");set(popup);SendDlgItemMessageW(popup,203,TBM_SETPOS,TRUE,150);SendMessageW(popup,WM_HSCROLL,TB_THUMBPOSITION,reinterpret_cast<LPARAM>(GetDlgItem(popup,203)));wchar_t text[20]{};GetDlgItemTextW(popup,103,text,20);require(std::wstring(text)==L"1.50","slider numeric sync");SetDlgItemTextW(popup,103,L"1.00");screenshot(popup);cmd(199);unchanged();SendMessageW(popup,WM_COMMAND,IDCANCEL,0);break;
        }
        case 2:unchanged();require(DisplayCorrectionTestAccess::gpu(*app)==baseline&&!loadAppSettings(config).display.enabled,"cancel restore");cmd(188);break;
        case 3:set(popup);SendMessageW(popup,WM_COMMAND,IDOK,0);break;
        case 4:unchanged();require(loadAppSettings(config).display==chosen&&DisplayCorrectionTestAccess::gpu(*app)!=baseline,"apply gamma");cmd(188);break;
        case 5:locked=CreateFileW(config.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);require(locked!=INVALID_HANDLE_VALUE,"lock settings");set(popup);SetDlgItemTextW(popup,101,L"3.00");SendMessageW(popup,WM_COMMAND,IDOK,0);break;
        case 6:require(popup!=frame&&DisplayCorrectionTestAccess::correction(*app)==chosen&&loadAppSettings(config).display==chosen,"failed settings apply changed gamma");CloseHandle(locked);locked=INVALID_HANDLE_VALUE;SendMessageW(popup,WM_CLOSE,0,0);break;
        case 7:{unchanged();cmd(105);WicImageIO io;auto saved=io.load(path);require(saved.buffer.pixels==original->buffer.pixels&&saved.icc==original->icc&&saved.resolution==original->resolution,"display gamma leaked into save");require(DisplayCorrectionTestAccess::doc(*app).canRedo(),"save lost redo");passed=true;KillTimer(nullptr,timer);SendMessageW(frame,WM_CLOSE,0,0);break;}
        default:throw std::runtime_error("gamma workflow timeout");
        }
    }catch(const std::exception& e){fprintf(stderr,"gamma stage %d: %s\n",stage,e.what());if(locked!=INVALID_HANDLE_VALUE){CloseHandle(locked);locked=INVALID_HANDLE_VALUE;}passed=false;KillTimer(nullptr,timer);PostQuitMessage(1);}
}
}
int wmain(int argc,wchar_t** argv){
    if(argc<5||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    try{
        reading=std::wstring(argv[1])==L"--read";folder=argv[2];std::filesystem::create_directories(folder);path=folder/L"image.png";config=folder/L"settings.ini";const int depth=_wtoi(argv[3]);const bool alpha=_wtoi(argv[4])!=0;WicImageIO io;
        if(!reading){PngImage image{ImageBuffer(9,7,depth),alpha,{}};image.resolution=ImageResolution{300,150};for(size_t i=0;i<image.buffer.pixels.size();++i)image.buffer.pixels[i]=BYTE(i*71+13);if(!alpha)for(int y=0;y<7;++y)for(int x=0;x<9;++x)std::memset(image.buffer.row(y)+size_t(x)*image.buffer.pixelBytes()+3*depth/8,255,depth/8);
            wchar_t root[MAX_PATH]{};GetWindowsDirectoryW(root,MAX_PATH);std::ifstream f(std::filesystem::path(root)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);image.icc.assign(std::istreambuf_iterator<char>(f),{});require(image.icc.size()>128,"ICC fixture");io.save(path,image);std::ofstream(config)<<"version=2\nhistory.mib=128\n";}
        original=io.load(path);if(argc==6){qa=argv[5];std::filesystem::create_directories(qa);}
        MainFrame main(config);app=&main;SetTimer(nullptr,0,100,drive);const auto result=main.run(GetModuleHandleW(nullptr),SW_HIDE,path.c_str());CoUninitialize();return passed?result:1;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}
}
