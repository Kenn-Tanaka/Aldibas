#include "ui/MainFrame.h"
#include <commctrl.h>
#include <cmath>
#include <cstdio>
#include <format>
#include <fstream>

using namespace aldibas;
namespace {
int step{},depth{}; bool alpha{},success{};
std::filesystem::path sourcePath; std::optional<PngImage> original;
void demand(bool ok,const char* text) { if(!ok) throw std::runtime_error(text); }
struct Windows { HWND frame{},panel{}; };
BOOL CALLBACK find(HWND hwnd,LPARAM data) {
    auto& result=*reinterpret_cast<Windows*>(data); wchar_t name[64]{},title[64]{}; GetClassNameW(hwnd,name,64); GetWindowTextW(hwnd,title,64);
    if(wcscmp(name,L"Aldibas.Frame")==0) result.frame=hwnd;
    if(wcscmp(title,L"選択範囲")==0) result.panel=hwnd; return TRUE;
}
double value(HWND dlg,int id) { wchar_t text[80]{}; GetDlgItemTextW(dlg,id,text,80); return std::wcstod(text,nullptr); }
void capture(HWND dlg) {
    wchar_t path[32768]{}; if(!GetEnvironmentVariableW(L"ALDIBAS_ROTATED_CROP_CAPTURE",path,32768)) return;
    RedrawWindow(dlg,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    RECT r{}; GetWindowRect(dlg,&r); const int width=r.right-r.left,height=r.bottom-r.top;
    auto screen=GetDC(nullptr),dc=CreateCompatibleDC(screen);
    BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER); info.bmiHeader.biWidth=width; info.bmiHeader.biHeight=-height; info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32;
    void* pixels{}; auto bitmap=CreateDIBSection(screen,&info,DIB_RGB_COLORS,&pixels,nullptr,0); demand(bitmap && dc,"crop capture bitmap");
    auto old=SelectObject(dc,bitmap); const bool printed=PrintWindow(dlg,dc,PW_RENDERFULLCONTENT)!=FALSE; GdiFlush();
    BITMAPFILEHEADER header{}; header.bfType=0x4d42; header.bfOffBits=sizeof(header)+sizeof(BITMAPINFOHEADER); header.bfSize=header.bfOffBits+width*height*4;
    bool written{};
    if(printed) { std::ofstream output(std::filesystem::path(path),std::ios::binary); written=bool(output.write(reinterpret_cast<char*>(&header),sizeof(header)).write(reinterpret_cast<char*>(&info.bmiHeader),sizeof(BITMAPINFOHEADER)).write(static_cast<char*>(pixels),std::streamsize(width)*height*4)); }
    SelectObject(dc,old); DeleteObject(bitmap); DeleteDC(dc); ReleaseDC(nullptr,screen); demand(printed && written,"crop capture");
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD) {
    Windows windows; EnumThreadWindows(GetCurrentThreadId(),find,reinterpret_cast<LPARAM>(&windows));
    auto [frame,panel]=windows; if(!frame) return;
    auto canvas=FindWindowExW(frame,nullptr,L"Aldibas.Canvas",nullptr);
    auto command=[&](int id){SendMessageW(frame,WM_COMMAND,id,0);};
    auto enabled=[&](int id){return (GetMenuState(GetMenu(frame),id,MF_BYCOMMAND)&MF_GRAYED)==0;};
    auto dimensions=[&](int width,int height){wchar_t text[512]{}; GetWindowTextW(FindWindowExW(frame,nullptr,L"STATIC",nullptr),text,512); demand(std::wstring_view(text).starts_with(std::format(L"{} × {}",width,height)),"document dimensions");};
    RECT r{}; GetClientRect(canvas,&r); const int ox=(r.right-9)/2,oy=(r.bottom-9)/2;
    auto mouse=[&](UINT msg,int x,int y,WPARAM keys=0){SendMessageW(canvas,msg,keys,MAKELPARAM(ox+x,oy+y));};
    auto click=[&](int x,int y){mouse(WM_LBUTTONDOWN,x,y,MK_LBUTTON); mouse(WM_LBUTTONUP,x,y);};
    auto pick=[&](int index){SendDlgItemMessageW(panel,130,LB_SETCURSEL,index,0); SendMessageW(panel,WM_COMMAND,MAKEWPARAM(130,LBN_SELCHANGE),reinterpret_cast<LPARAM>(GetDlgItem(panel,130)));};
    auto saved=[&](){command(105); WicImageIO io; return io.load(sourcePath);};
    auto output=[&](int width,int height){demand(value(panel,136)==width && value(panel,137)==height,"crop output dimensions");};
    try {
        switch(step++) {
        case 0: {
            command(903); mouse(WM_LBUTTONDOWN,1,1,MK_LBUTTON); mouse(WM_MOUSEMOVE,8,8,MK_LBUTTON); mouse(WM_LBUTTONUP,8,8);
            command(905); command(923); windows={}; EnumThreadWindows(GetCurrentThreadId(),find,reinterpret_cast<LPARAM>(&windows)); panel=windows.panel;
            demand(panel && IsWindowVisible(GetDlgItem(panel,130)) && !IsWindowVisible(GetDlgItem(panel,101)),"common panel did not switch to 4c");
            demand(!enabled(120) && !enabled(123),"editing enabled before third point");
            click(3,2); click(6,2); demand(!enabled(120),"crop enabled with two points"); click(6,5);
            output(3,3); demand(enabled(120) && SendDlgItemMessageW(panel,130,LB_GETCOUNT,0,0)==3,"three-point selection incomplete");
            pick(0); SetDlgItemInt(panel,131,4,FALSE); output(2,3);
            NMUPDOWN delta{}; delta.hdr={GetDlgItem(panel,231),231,UDN_DELTAPOS}; delta.iDelta=-1;
            SendMessageW(panel,WM_NOTIFY,231,reinterpret_cast<LPARAM>(&delta)); output(3,3);
            SetDlgItemTextW(panel,131,L"-1"); demand(!enabled(120) && !IsWindowEnabled(GetDlgItem(panel,141)),"outside point accepted");
            SetDlgItemInt(panel,131,3,FALSE); demand(enabled(120),"valid point not restored");
            SetDlgItemTextW(panel,135,L"nan"); demand(!enabled(120),"NaN angle accepted");
            SetDlgItemInt(panel,135,180,FALSE); demand(!enabled(120),"outside rotated corner accepted");
            SetDlgItemInt(panel,135,45,FALSE); demand(enabled(120),"valid angle rejected");
            SetDlgItemInt(panel,135,0,FALSE); output(3,3);
            SetDlgItemTextW(panel,136,L""); demand(!enabled(120),"empty output accepted");
            SetDlgItemTextW(panel,136,L"999999999999999999999"); demand(!enabled(120),"overflow output accepted");
            SetDlgItemInt(panel,136,3,FALSE); output(3,3);
            pick(1); SetDlgItemInt(panel,132,3,FALSE); demand(value(panel,135)>1,"point edit did not change angle");
            SetDlgItemInt(panel,132,2,FALSE); output(3,3);
            SetFocus(GetDlgItem(panel,135)); PostMessageW(GetDlgItem(panel,135),WM_KEYDOWN,VK_RETURN,1); break;
        }
        case 1: {
            demand(!enabled(116),"numeric Enter cropped or created history"); output(3,3);
            InvalidateRect(canvas,nullptr,FALSE); SendMessageW(canvas,WM_PAINT,0,0);
            wchar_t status[512]{}; GetWindowTextW(FindWindowExW(frame,nullptr,L"STATIC",nullptr),status,512);
            demand(std::wstring_view(status).find(L"3点切り抜き")!=std::wstring_view::npos,"crop overlay draw failed");
            pick(0); mouse(WM_LBUTTONDOWN,3,2,MK_LBUTTON|MK_CONTROL); mouse(WM_MOUSEMOVE,4,3,MK_LBUTTON|MK_CONTROL); mouse(WM_LBUTTONUP,4,3);
            demand(value(panel,131)==3 && value(panel,132)==2,"Ctrl drag at rotation pivot moved P1");
            mouse(WM_LBUTTONDOWN,6,2,MK_LBUTTON|MK_CONTROL); mouse(WM_MOUSEMOVE,6,3,MK_LBUTTON|MK_CONTROL);
            demand(!IsWindowEnabled(panel),"panel enabled during crop drag"); command(122); demand(std::abs(value(panel,135))<1e-5,"Esc did not restore angle");
            mouse(WM_LBUTTONDOWN,6,2,MK_LBUTTON|MK_CONTROL); mouse(WM_MOUSEMOVE,6,3,MK_LBUTTON|MK_CONTROL); mouse(WM_LBUTTONUP,6,3);
            demand(std::abs(value(panel,135)-18.434949)<1e-4,"Ctrl drag angle"); SetDlgItemInt(panel,135,0,FALSE);
            mouse(WM_LBUTTONDOWN,6,2,MK_LBUTTON); mouse(WM_MOUSEMOVE,7,2,MK_LBUTTON); mouse(WM_LBUTTONUP,7,2); output(3,3);
            mouse(WM_LBUTTONDOWN,7,2,MK_LBUTTON); mouse(WM_MOUSEMOVE,6,2,MK_LBUTTON); mouse(WM_LBUTTONUP,6,2);
            mouse(WM_LBUTTONDOWN,3,2,MK_LBUTTON); mouse(WM_MOUSEMOVE,2,2,MK_LBUTTON); ReleaseCapture();
            pick(0); demand(value(panel,131)==3 && value(panel,132)==2,"capture loss did not restore point");
            pick(2); SetDlgItemInt(panel,131,7,FALSE); output(3,3); demand(value(panel,131)==7,"raw P3 coordinate not preserved"); SetDlgItemInt(panel,131,6,FALSE);
            demand(saved().buffer.pixels==original->buffer.pixels && !enabled(116),"candidate modified original");
            SendMessageW(panel,WM_CLOSE,0,0); demand(enabled(120),"closing panel lost valid crop"); command(905);
            windows={}; EnumThreadWindows(GetCurrentThreadId(),find,reinterpret_cast<LPARAM>(&windows)); panel=windows.panel;
            output(3,3); break;
        }
        case 2: {
            capture(panel); SendMessageW(GetDlgItem(panel,142),BM_CLICK,0,0);
            dimensions(3,3); demand(!enabled(116) && !IsWindowVisible(GetDlgItem(panel,130)),"new image retained crop history/panel");
            command(900); dimensions(9,9); demand(!enabled(116) && saved().buffer.pixels==original->buffer.pixels,"new image changed source");
            command(923); click(1,1); click(7,1); click(7,7); output(6,6);
            SetDlgItemInt(panel,136,4,FALSE); SetDlgItemInt(panel,137,2,FALSE); output(4,2);
            mouse(WM_LBUTTONDBLCLK,4,4); demand(!enabled(116),"double click cropped unexpectedly");
            SendMessageW(GetDlgItem(panel,141),BM_CLICK,0,0); dimensions(4,2); demand(enabled(116),"crop missing Undo");
            const auto expected=renderRotatedCrop(*original,{{1,1},6,6,0,4,2});
            auto actual=saved(); demand(actual.buffer.pixels==expected.buffer.pixels && actual.icc==original->icc && actual.hasAlpha==alpha,"crop output / precision / ICC");
            command(116); dimensions(9,9); demand(!enabled(116) && saved().buffer.pixels==original->buffer.pixels,"one-crop Undo");
            command(117); dimensions(4,2); demand(saved().buffer.pixels==expected.buffer.pixels,"crop Redo");
            command(116); saved(); command(923); click(1,1); click(1,1); demand(!enabled(120),"duplicate points accepted"); command(122);
            demand(!enabled(116) && enabled(117),"cancelled points changed history");
            command(104); dimensions(3,3); PostMessageW(frame,WM_COMMAND,104,0); break;
        }
        case 3: {
            auto dialog=GetLastActivePopup(frame); demand(dialog!=frame && GetDlgItem(dialog,IDNO),"unsaved cutout close confirmation");
            SendMessageW(dialog,WM_COMMAND,IDNO,0); break;
        }
        case 4:
            demand(!enabled(923) && !IsWindowEnabled(GetDlgItem(panel,101)),"no-image panel remained active");
            success=true; KillTimer(nullptr,timer); DestroyWindow(frame); break;
        default: throw std::runtime_error("rotated crop workflow timeout");
        }
    } catch(const std::exception& error) { std::fprintf(stderr,"rotated crop step %d: %s\n",step,error.what()); KillTimer(nullptr,timer); PostQuitMessage(1); }
}
}
int wmain(int argc,wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if(argc!=3 || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    wchar_t temp[32768]{}; GetTempPathW(32768,temp); sourcePath=std::filesystem::path(temp)/std::format(L"aldibas-rotated-crop-{}.png",GetCurrentProcessId());
    struct Cleanup { ~Cleanup(){DeleteFileW(sourcePath.c_str());} } cleanup; int result=1;
    try {
        depth=_wtoi(argv[1]); alpha=_wtoi(argv[2])!=0; original.emplace(PngImage{ImageBuffer(9,9,depth),alpha,{}});
        wchar_t windows[MAX_PATH]{}; demand(GetWindowsDirectoryW(windows,MAX_PATH)>0,"Windows directory");
        std::ifstream profile(std::filesystem::path(windows)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary|std::ios::ate);
        demand(bool(profile),"ICC fixture"); original->icc.resize(size_t(profile.tellg())); profile.seekg(0); demand(bool(profile.read(reinterpret_cast<char*>(original->icc.data()),std::streamsize(original->icc.size()))),"ICC read");
        const unsigned maximum=(1u<<depth)-1;
        for(int y=0;y<9;++y) for(int x=0;x<9;++x) for(int c=0;c<4;++c) {
            const auto value=std::uint16_t(c==3?(alpha?unsigned((x+y)%3)*maximum/2:maximum):unsigned((x*37+y*17+c*61+31)*123)%maximum);
            std::memcpy(original->buffer.row(y)+size_t(x)*original->buffer.pixelBytes()+c*(depth/8),&value,depth/8);
        }
        WicImageIO io; io.save(sourcePath,*original); demand(SetTimer(nullptr,0,100,drive)!=0,"crop workflow timer");
        { MainFrame frame; result=frame.run(GetModuleHandleW(nullptr),SW_HIDE,sourcePath.c_str()); }
    } catch(const std::exception& error) { std::fprintf(stderr,"%s\n",error.what()); success=false; }
    CoUninitialize(); return success?result:1;
}
