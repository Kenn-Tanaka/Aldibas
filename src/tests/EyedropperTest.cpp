#include "app/Resources.h"
#include "ui/MainFrame.h"
#include <commctrl.h>
#include <dlgs.h>
#include <ColorDlg.h>
#include <cmath>
#include <cstdio>
#include <format>
#include <fstream>

namespace {
int step{},depth{};
bool success{};
using Samples=std::array<unsigned,3>;
Samples fixture(int x,int y) {
    if(depth==16) return {unsigned(1000+x*137+y*179),unsigned(20000+x*373+y*419),unsigned(65534-x*101-y*257)};
    return {unsigned((3+x*17+y*11)%256),unsigned((7+x*23+y*13)%256),unsigned((251-x*7-y*19+512)%256)};
}
void demand(bool ok,const char* text) { if(!ok) throw std::runtime_error(text); }
void capture(HWND dialog) {
    wchar_t path[32768]{};
    if(!GetEnvironmentVariableW(L"ALDIBAS_COLOR_CAPTURE",path,32768)) return;
    RECT r{}; GetWindowRect(dialog,&r); const int width=r.right-r.left,height=r.bottom-r.top;
    auto screen=GetDC(nullptr); auto dc=CreateCompatibleDC(screen);
    BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=width; info.bmiHeader.biHeight=-height;
    info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32;
    void* pixels{};
    auto bitmap=CreateDIBSection(screen,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    demand(bitmap && dc,"colour dialog capture bitmap");
    auto previous=SelectObject(dc,bitmap);
    const bool printed=PrintWindow(dialog,dc,PW_RENDERFULLCONTENT)!=FALSE; GdiFlush();
    BITMAPFILEHEADER header{}; header.bfType=0x4d42;
    header.bfOffBits=sizeof(header)+sizeof(BITMAPINFOHEADER); header.bfSize=header.bfOffBits+width*height*4;
    bool written{};
    if(printed) {
        std::ofstream output(std::filesystem::path(path),std::ios::binary);
        written=bool(output.write(reinterpret_cast<char*>(&header),sizeof(header)).write(reinterpret_cast<char*>(&info.bmiHeader),sizeof(BITMAPINFOHEADER)).write(static_cast<char*>(pixels),std::streamsize(width)*height*4));
    }
    SelectObject(dc,previous); DeleteObject(bitmap); DeleteDC(dc); ReleaseDC(nullptr,screen);
    demand(printed && written,"colour dialog capture failed");
}
struct Windows { HWND frame{},panel{}; };
BOOL CALLBACK find(HWND window,LPARAM data) {
    auto& result=*reinterpret_cast<Windows*>(data);
    wchar_t name[64]{},title[64]{}; GetClassNameW(window,name,64); GetWindowTextW(window,title,64);
    if(wcscmp(name,L"Aldibas.Frame")==0) result.frame=window;
    if(wcscmp(title,L"選択範囲")==0) result.panel=window;
    return TRUE;
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD) {
    Windows windows; EnumThreadWindows(GetCurrentThreadId(),find,reinterpret_cast<LPARAM>(&windows));
    auto [frame,panel]=windows; if(!frame) return;
    auto canvas=FindWindowExW(frame,nullptr,L"Aldibas.Canvas",nullptr);
    auto command=[&](int id){SendMessageW(frame,WM_COMMAND,id,0);};
    auto expectCursor=[&](HCURSOR expected){
        const auto previous=GetCursor();
        SendMessageW(canvas,WM_SETCURSOR,reinterpret_cast<WPARAM>(canvas),MAKELPARAM(HTCLIENT,WM_MOUSEMOVE));
        const auto actual=GetCursor();
        SetCursor(previous);
        demand(expected && actual==expected,"unexpected eyedropper canvas cursor");
    };
    auto clean=[&](){demand((GetMenuState(GetMenu(frame),116,MF_BYCOMMAND)&MF_GRAYED)!=0,"colour operation changed Undo history");};
    auto fields=[&](HWND dialog,Samples fg,Samples bg){
        for(int i=0;i<6;++i) demand(GetDlgItemInt(dialog,101+i,nullptr,FALSE)==(i<3?fg[i]:bg[i-3]),"RGB colour fields");
    };
    auto selection=[&](){
        const int values[]{1,1,5,6};
        for(int i=0;i<4;++i) demand(GetDlgItemInt(panel,101+i,nullptr,FALSE)==UINT(values[i]),"eyedropper changed selection");
    };
    auto pick=[&](int x,int y,bool background){
        RECT r{}; GetClientRect(canvas,&r); const int ox=(r.right-9)/2,oy=(r.bottom-9)/2;
        SendMessageW(canvas,background?WM_RBUTTONDOWN:WM_LBUTTONDOWN,background?MK_RBUTTON:MK_LBUTTON,MAKELPARAM(ox+x,oy+y));
        SendMessageW(canvas,background?WM_RBUTTONUP:WM_LBUTTONUP,0,MAKELPARAM(ox+x,oy+y));
    };
    try {
        auto dialog=GetLastActivePopup(frame);
        if(step>=15 && step<=19) {
            const auto popup=GetLastActivePopup(dialog);
            if(popup!=dialog && IsWindowVisible(popup)) dialog=popup;
        }
        switch(step++) {
        case 0: {
            command(905);
            RECT r{}; GetClientRect(canvas,&r); int x=(r.right-9)/2,y=(r.bottom-9)/2;
            SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x+1,y+1));
            SendMessageW(canvas,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(x+6,y+7));
            SendMessageW(canvas,WM_LBUTTONUP,0,MAKELPARAM(x+6,y+7));
            command(806); pick(2,3,false); pick(7,6,true); pick(-1,0,false);
            expectCursor(LoadCursorW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDC_EYEDROPPER)));
            SendMessageW(canvas,WM_LBUTTONDBLCLK,0,MAKELPARAM(x+2,y+3));
            PostMessageW(frame,WM_COMMAND,915,0); break;
        }
        case 1:
            demand(dialog!=frame && GetDlgItem(dialog,106),"colour dialog missing");
            fields(dialog,fixture(2,3),fixture(7,6));
            capture(dialog);
            demand(!IsWindowEnabled(panel),"selection panel enabled during colour dialog");
            SetDlgItemTextW(dialog,101,L""); demand(!IsWindowEnabled(GetDlgItem(dialog,IDOK)),"empty RGB accepted");
            SetDlgItemInt(dialog,101,fixture(2,3)[0],FALSE);
            SendDlgItemMessageW(dialog,201,UDM_SETPOS32,0,11);
            demand(GetDlgItemInt(dialog,101,nullptr,FALSE)==11,"RGB spinner did not update");
            SendMessageW(dialog,WM_COMMAND,IDCANCEL,0); break;
        case 2:
            clean(); selection(); demand(IsWindowEnabled(panel),"selection panel not restored");
            command(122); selection(); demand((GetMenuState(GetMenu(frame),806,MF_BYCOMMAND)&MF_CHECKED)==0,"Esc did not leave eyedropper");
            expectCursor(LoadCursorW(nullptr,IDC_CROSS));
            command(806); PostMessageW(frame,WM_COMMAND,915,0); break;
        case 3:
            fields(dialog,fixture(2,3),fixture(7,6));
            SetDlgItemInt(dialog,103,depth==16?65536:256,FALSE);
            demand(!IsWindowEnabled(GetDlgItem(dialog,IDOK)),"out-of-range RGB accepted");
            SetDlgItemInt(dialog,103,fixture(2,3)[2],FALSE);
            SetDlgItemInt(dialog,101,depth==16?54321:123,FALSE);
            demand(IsWindowEnabled(GetDlgItem(dialog,IDOK)),"valid RGB rejected");
            SendMessageW(dialog,WM_COMMAND,IDOK,0); break;
        case 4:
            clean(); selection(); command(916); PostMessageW(frame,WM_COMMAND,915,0); break;
        case 5: {
            auto fg=fixture(2,3); fg[0]=depth==16?54321:123;
            fields(dialog,fixture(7,6),fg);
            SendMessageW(GetDlgItem(dialog,110),BM_CLICK,0,0); fields(dialog,fg,fixture(7,6));
            SendMessageW(GetDlgItem(dialog,110),BM_CLICK,0,0); fields(dialog,fixture(7,6),fg);
            SendMessageW(GetDlgItem(dialog,111),BM_CLICK,0,0);
            const unsigned maximum=depth==16?65535:255; fields(dialog,{0,0,0},{maximum,maximum,maximum});
            SendMessageW(dialog,WM_COMMAND,IDCANCEL,0); break;
        }
        case 6:
            clean(); command(917); PostMessageW(frame,WM_COMMAND,915,0); break;
        case 7: {
            const unsigned maximum=depth==16?65535:255; fields(dialog,{0,0,0},{maximum,maximum,maximum});
            SendMessageW(dialog,WM_COMMAND,IDCANCEL,0); break;
        }
        case 8: {
            RECT r{}; GetClientRect(canvas,&r);
            float vx=float((r.right-9)/2),vy=float((r.bottom-9)/2),scale=1;
            for(int i=0;i<4;++i) {
                command(142); scale*=1.25f;
                vx=r.right/2-(r.right/2-vx)*1.25f; vy=r.bottom/2-(r.bottom/2-vy)*1.25f;
            }
            SendMessageW(canvas,WM_MBUTTONDOWN,MK_MBUTTON,MAKELPARAM(20,20));
            SendMessageW(canvas,WM_MOUSEMOVE,MK_MBUTTON,MAKELPARAM(37,11));
            SendMessageW(canvas,WM_MBUTTONUP,0,MAKELPARAM(37,11)); vx+=17; vy-=9;
            for(bool bg:{false,true}) {
                const int x=bg?7:2,y=bg?6:3;
                const int px=int(std::floor(vx+(x+.5f)*scale)),py=int(std::floor(vy+(y+.5f)*scale));
                SendMessageW(canvas,bg?WM_RBUTTONDOWN:WM_LBUTTONDOWN,bg?MK_RBUTTON:MK_LBUTTON,MAKELPARAM(px,py));
                SendMessageW(canvas,bg?WM_RBUTTONUP:WM_LBUTTONUP,0,MAKELPARAM(px,py));
            }
            selection(); clean();
            PostMessageW(frame,WM_COMMAND,102,0); break;
        }
        case 9:
            demand(GetDlgItem(dialog,103)!=nullptr,"new image dialog missing");
            SetDlgItemInt(dialog,101,2,FALSE); SetDlgItemInt(dialog,102,2,FALSE);
            SendDlgItemMessageW(dialog,103,CB_SETCURSEL,0,0); SendMessageW(dialog,WM_COMMAND,IDOK,0); break;
        case 10: clean(); PostMessageW(frame,WM_COMMAND,915,0); break;
        case 11: {
            auto fg=fixture(2,3),bg=fixture(7,6);
            if(depth==16) for(int i=0;i<3;++i) { fg[i]=(fg[i]+128)/257; bg[i]=(bg[i]+128)/257; }
            fields(dialog,fg,bg); SendMessageW(dialog,WM_COMMAND,IDOK,0); break;
        }
        case 12: command(900); clean(); PostMessageW(frame,WM_COMMAND,915,0); break;
        case 13:
            fields(dialog,fixture(2,3),fixture(7,6));
            SendMessageW(dialog,WM_COMMAND,IDCANCEL,0); break;
        case 14:
            clean(); PostMessageW(frame,WM_COMMAND,915,0); break;
        case 15:
            SetDlgItemInt(dialog,101,depth==16?12345:43,FALSE);
            PostMessageW(dialog,WM_COMMAND,107,0); break;
        case 16:
            demand(GetDlgItem(dialog,COLOR_RED)!=nullptr,"foreground swatch did not open the common picker");
            SendMessageW(dialog,WM_COMMAND,IDOK,0); break;
        case 17:
            demand(GetDlgItemInt(dialog,101,nullptr,FALSE)==unsigned(depth==16?12345:43),
                "choosing the current RGB rounded the document color");
            PostMessageW(dialog,WM_COMMAND,108,0); break;
        case 18:
            demand(GetDlgItem(dialog,COLOR_RED)!=nullptr,"background swatch did not open the common picker");
            SetDlgItemInt(dialog,COLOR_RED,220,FALSE);
            SetDlgItemInt(dialog,COLOR_GREEN,33,FALSE);
            SetDlgItemInt(dialog,COLOR_BLUE,90,FALSE);
            SendMessageW(dialog,WM_COMMAND,IDOK,0); break;
        case 19: {
            const unsigned scale=depth==16?257:1;
            fields(dialog,{unsigned(depth==16?12345:43),fixture(2,3)[1],fixture(2,3)[2]},
                {220*scale,33*scale,90*scale});
            SendMessageW(dialog,WM_COMMAND,IDOK,0); break;
        }
        case 20:
            clean(); success=true; KillTimer(nullptr,timer); DestroyWindow(frame); break;
        default: throw std::runtime_error("eyedropper workflow timeout");
        }
    } catch(const std::exception& error) {
        std::fprintf(stderr,"eyedropper step %d: %s\n",step,error.what()); KillTimer(nullptr,timer); PostQuitMessage(1);
    }
}
}
int wmain(int argc,wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if(argc!=3 || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    wchar_t temp[32768]{}; GetTempPathW(32768,temp);
    auto path=std::filesystem::path(temp)/std::format(L"aldibas-eyedropper-{}.png",GetCurrentProcessId());
    struct Cleanup { std::filesystem::path path; ~Cleanup(){DeleteFileW(path.c_str());} } cleanup{path};
    int result=1;
    try {
        depth=_wtoi(argv[1]); const bool alpha=_wtoi(argv[2])!=0;
        aldibas::PngImage image{aldibas::ImageBuffer(9,9,depth),alpha,{}};
        wchar_t windows[MAX_PATH]{}; demand(GetWindowsDirectoryW(windows,MAX_PATH)>0,"Windows directory");
        std::ifstream profile(std::filesystem::path(windows)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary|std::ios::ate);
        demand(bool(profile),"ICC fixture"); image.icc.resize(size_t(profile.tellg())); profile.seekg(0);
        demand(bool(profile.read(reinterpret_cast<char*>(image.icc.data()),std::streamsize(image.icc.size()))),"read ICC fixture");
        for(int y=0;y<9;++y) for(int x=0;x<9;++x) {
            auto rgb=fixture(x,y);
            const unsigned maximum=depth==16?65535:255;
            std::uint16_t values[]{std::uint16_t(rgb[2]),std::uint16_t(rgb[1]),std::uint16_t(rgb[0]),std::uint16_t(alpha?(x==2 && y==3?0:maximum/2):maximum)};
            for(int c=0;c<4;++c) std::memcpy(image.buffer.row(y)+size_t(x)*image.buffer.pixelBytes()+c*(depth/8),values+c,depth/8);
        }
        aldibas::WicImageIO io; io.save(path,image);
        demand(SetTimer(nullptr,0,100,drive)!=0,"workflow timer");
        { aldibas::MainFrame frame; result=frame.run(GetModuleHandleW(nullptr),SW_HIDE,path.c_str()); }
        auto reloaded=io.load(path);
        demand(reloaded.buffer.pixels==image.buffer.pixels && reloaded.icc==image.icc && reloaded.hasAlpha==alpha,"eyedropper changed source file");
    } catch(const std::exception& error) { std::fprintf(stderr,"%s\n",error.what()); success=false; }
    CoUninitialize(); return success?result:1;
}
