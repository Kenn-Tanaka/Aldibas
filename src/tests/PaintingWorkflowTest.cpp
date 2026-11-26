#include "app/Resources.h"
#include "ui/MainFrame.h"
#include <commctrl.h>
#include <cmath>
#include <cstdio>
#include <format>
#include <fstream>

using namespace aldibas;
namespace {
int step{},depth{};
bool alpha{},success{};
std::filesystem::path sourcePath;
std::optional<PngImage> original,painted;
void demand(bool ok,const char* text) { if(!ok) throw std::runtime_error(text); }
unsigned sample(const PngImage& image,int x,int y,int c) {
    std::uint16_t value{}; std::memcpy(&value,image.buffer.row(y)+size_t(x)*image.buffer.pixelBytes()+c*(depth/8),depth/8); return value;
}
void capture(HWND dlg) {
    wchar_t path[32768]{}; if(!GetEnvironmentVariableW(L"ALDIBAS_BRUSH_CAPTURE",path,32768)) return;
    RECT r{}; GetWindowRect(dlg,&r); const int width=r.right-r.left,height=r.bottom-r.top;
    auto screen=GetDC(nullptr),dc=CreateCompatibleDC(screen);
    BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER); info.bmiHeader.biWidth=width; info.bmiHeader.biHeight=-height; info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32;
    void* pixels{}; auto bitmap=CreateDIBSection(screen,&info,DIB_RGB_COLORS,&pixels,nullptr,0); demand(bitmap && dc,"brush capture bitmap");
    auto old=SelectObject(dc,bitmap); const bool printed=PrintWindow(dlg,dc,PW_RENDERFULLCONTENT)!=FALSE; GdiFlush();
    BITMAPFILEHEADER header{}; header.bfType=0x4d42; header.bfOffBits=sizeof(header)+sizeof(BITMAPINFOHEADER); header.bfSize=header.bfOffBits+width*height*4;
    bool written{};
    if(printed) { std::ofstream output(std::filesystem::path(path),std::ios::binary); written=bool(output.write(reinterpret_cast<char*>(&header),sizeof(header)).write(reinterpret_cast<char*>(&info.bmiHeader),sizeof(BITMAPINFOHEADER)).write(static_cast<char*>(pixels),std::streamsize(width)*height*4)); }
    SelectObject(dc,old); DeleteObject(bitmap); DeleteDC(dc); ReleaseDC(nullptr,screen); demand(printed && written,"brush capture");
}
struct Windows { HWND frame{},panel{}; };
BOOL CALLBACK find(HWND window,LPARAM data) {
    auto& result=*reinterpret_cast<Windows*>(data); wchar_t name[64]{},title[64]{}; GetClassNameW(window,name,64); GetWindowTextW(window,title,64);
    if(wcscmp(name,L"Aldibas.Frame")==0) result.frame=window;
    if(wcscmp(title,L"選択範囲")==0) result.panel=window;
    return TRUE;
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD) {
    Windows windows; EnumThreadWindows(GetCurrentThreadId(),find,reinterpret_cast<LPARAM>(&windows));
    auto [frame,panel]=windows; if(!frame) return;
    auto canvas=FindWindowExW(frame,nullptr,L"Aldibas.Canvas",nullptr);
    auto command=[&](int id){SendMessageW(frame,WM_COMMAND,id,0);};
    auto expectCursor=[&](LPCWSTR resource,HINSTANCE module=nullptr){
        const auto expected=LoadCursorW(module,resource);
        const auto previous=GetCursor();
        SendMessageW(canvas,WM_SETCURSOR,reinterpret_cast<WPARAM>(canvas),MAKELPARAM(HTCLIENT,WM_MOUSEMOVE));
        const auto actual=GetCursor();
        SetCursor(previous);
        demand(expected && actual==expected,"unexpected canvas cursor");
    };
    auto selectPaintTool=[&](int id,int cursorResource){
        command(id);
        expectCursor(MAKEINTRESOURCEW(cursorResource),GetModuleHandleW(nullptr));
    };
    auto enabled=[&](int id){return (GetMenuState(GetMenu(frame),id,MF_BYCOMMAND)&MF_GRAYED)==0;};
    auto clean=[&](){demand(!enabled(116),"more than one Undo for a stroke");};
    RECT r{}; GetClientRect(canvas,&r); const int ox=(r.right-9)/2,oy=(r.bottom-9)/2;
    auto mouse=[&](UINT message,int x,int y,WPARAM keys=0){SendMessageW(canvas,message,keys,MAKELPARAM(ox+x,oy+y));};
    auto selectEllipse=[&](){command(903); mouse(WM_LBUTTONDOWN,1,1,MK_LBUTTON); mouse(WM_MOUSEMOVE,8,8,MK_LBUTTON); mouse(WM_LBUTTONUP,8,8);};
    auto selection=[&](){const int values[]{1,1,7,7}; for(int i=0;i<4;++i) demand(GetDlgItemInt(panel,101+i,nullptr,FALSE)==UINT(values[i]),"paint changed selection");};
    auto saved=[&](){command(105); WicImageIO io; return io.load(sourcePath);};
    try {
        auto dialog=GetLastActivePopup(frame);
        const unsigned maximum=(1u<<depth)-1;
        switch(step++) {
        case 0:
            selectEllipse();
            command(905); PostMessageW(frame,WM_COMMAND,920,0); break;
        case 1:
            demand(dialog!=frame && GetDlgItem(dialog,104),"brush dialog missing");
            SetDlgItemInt(dialog,101,3,FALSE); SetDlgItemInt(dialog,102,50,FALSE); SendDlgItemMessageW(dialog,103,CB_SETCURSEL,1,0);
            capture(dialog); SendMessageW(dialog,WM_COMMAND,IDOK,0); break;
        case 2: {
            selectPaintTool(805,IDC_PAINT_PEN);
            mouse(WM_LBUTTONDOWN,2,4,MK_LBUTTON); mouse(WM_MOUSEMOVE,6,4,MK_LBUTTON); mouse(WM_MOUSEMOVE,2,4,MK_LBUTTON);
            demand(!IsWindowEnabled(panel) && !enabled(105) && enabled(122),"stroke commands not isolated");
            command(105); WicImageIO io; demand(io.load(sourcePath).buffer.pixels==original->buffer.pixels,"preview changed file");
            InvalidateRect(canvas,nullptr,FALSE); SendMessageW(canvas,WM_PAINT,0,0);
            wchar_t status[512]{}; GetWindowTextW(FindWindowExW(frame,nullptr,L"STATIC",nullptr),status,512);
            demand(std::wstring_view(status).starts_with(L"9 × 9"),"painting preview draw failed");
            command(122); clean(); selection(); demand(IsWindowEnabled(panel),"panel disabled after cancel");
            mouse(WM_LBUTTONDOWN,2,4,MK_LBUTTON); mouse(WM_MOUSEMOVE,6,4,MK_LBUTTON); mouse(WM_MOUSEMOVE,2,4,MK_LBUTTON); mouse(WM_LBUTTONUP,6,4);
            demand(enabled(116),"stroke did not commit"); painted=saved();
            for(int y=0;y<9;++y) for(int x=0;x<9;++x) for(int c=0;c<4;++c) {
                const bool inside=x>=1 && x<=7 && y>=3 && y<=5;
                const unsigned expected=!inside?sample(*original,x,y,c):c==3?(alpha && x==4 && y==4?(maximum+1)/2:maximum):(alpha && x==4 && y==4?0:(maximum+1)/2);
                demand(sample(*painted,x,y,c)==expected,"stroke pixel / overlap opacity / alpha");
            }
            selection(); command(116); clean(); demand(saved().buffer.pixels==original->buffer.pixels,"single Undo did not restore source");
            command(117); demand(saved().buffer.pixels==painted->buffer.pixels,"stroke Redo mismatch");
            mouse(WM_LBUTTONDOWN,4,4,MK_LBUTTON); mouse(WM_MOUSEMOVE,6,6,MK_LBUTTON); ReleaseCapture();
            demand(IsWindowEnabled(panel) && saved().buffer.pixels==painted->buffer.pixels,"capture loss committed stroke");
            command(116); clean(); demand(enabled(117),"capture loss destroyed Redo");
            selectEllipse();
            PostMessageW(frame,WM_COMMAND,920,0); break;
        }
        case 3:
            demand(GetDlgItemInt(dialog,101,nullptr,FALSE)==3 && GetDlgItemInt(dialog,102,nullptr,FALSE)==50,"brush settings not retained");
            SetDlgItemInt(dialog,101,1,FALSE); SetDlgItemInt(dialog,102,100,FALSE); SetDlgItemInt(dialog,104,100,FALSE);
            SendMessageW(dialog,WM_COMMAND,IDOK,0); break;
        case 4: {
            selectPaintTool(918,IDC_PAINT_LINE);
            mouse(WM_LBUTTONDOWN,0,0,MK_LBUTTON); mouse(WM_MOUSEMOVE,8,0,MK_LBUTTON); mouse(WM_MOUSEMOVE,8,8,MK_LBUTTON); mouse(WM_LBUTTONUP,8,8);
            auto result=saved();
            for(int y=0;y<9;++y) for(int x=0;x<9;++x) for(int c=0;c<4;++c) {
                const bool inside=x==y && x>=2 && x<=6;
                demand(sample(result,x,y,c)==(inside?(c==3?maximum:0):sample(*original,x,y,c)),"straight line preview left previous path");
            }
            command(116); clean(); selectEllipse(); selectPaintTool(919,IDC_PAINT_FILL);
            mouse(WM_LBUTTONDOWN,4,4,MK_LBUTTON); mouse(WM_LBUTTONUP,4,4);
            mouse(WM_LBUTTONDBLCLK,4,4); auto filled=saved();
            SelectionMask ellipse{{1,1,8,8},true};
            for(int y=0;y<9;++y) for(int x=0;x<9;++x) for(int c=0;c<4;++c)
                demand(sample(filled,x,y,c)==(ellipse.contains(x,y)?(c==3?maximum:0):sample(*original,x,y,c)),"fill selection or alpha mismatch");
            selection(); command(116); clean(); demand(saved().buffer.pixels==original->buffer.pixels,"single fill Undo");
            selectEllipse(); command(919);
            mouse(WM_RBUTTONDOWN,4,4,MK_RBUTTON); mouse(WM_RBUTTONUP,4,4); auto background=saved();
            demand(sample(background,4,4,0)==maximum && sample(background,4,4,3)==maximum,"right-button background fill");
            if(enabled(116)) command(116);
            selectEllipse(); command(805);
            float vx=float(ox),vy=float(oy),scale=1;
            for(int i=0;i<4;++i) {
                command(142); scale*=1.25f;
                vx=r.right/2-(r.right/2-vx)*1.25f; vy=r.bottom/2-(r.bottom/2-vy)*1.25f;
            }
            SendMessageW(canvas,WM_MBUTTONDOWN,MK_MBUTTON,MAKELPARAM(20,20));
            SendMessageW(canvas,WM_MOUSEMOVE,MK_MBUTTON,MAKELPARAM(37,11));
            SendMessageW(canvas,WM_MBUTTONUP,0,MAKELPARAM(37,11)); vx+=17; vy-=9;
            const int px=int(std::floor(vx+4.5f*scale)),py=int(std::floor(vy+4.5f*scale));
            SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(px,py));
            SendMessageW(canvas,WM_LBUTTONUP,0,MAKELPARAM(px,py));
            auto zoomed=saved();
            for(int y=0;y<9;++y) for(int x=0;x<9;++x) for(int c=0;c<4;++c)
                demand(sample(zoomed,x,y,c)==(x==4 && y==4?(c==3?maximum:0):sample(*original,x,y,c)),"zoom/pan pen coordinates");
            command(122); selection();
            selectPaintTool(921,IDC_PAINT_SPRAY);
            selectPaintTool(922,IDC_PAINT_UNDO);
            command(122);
            expectCursor(IDC_CROSS);
            command(800);
            expectCursor(IDC_ARROW);
            success=true; KillTimer(nullptr,timer); DestroyWindow(frame); break;
        }
        default: throw std::runtime_error("painting workflow timeout");
        }
    } catch(const std::exception& error) { std::fprintf(stderr,"painting step %d: %s\n",step,error.what()); KillTimer(nullptr,timer); PostQuitMessage(1); }
}
}
int wmain(int argc,wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if(argc!=3 || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    wchar_t temp[32768]{}; GetTempPathW(32768,temp); sourcePath=std::filesystem::path(temp)/std::format(L"aldibas-painting-{}.png",GetCurrentProcessId());
    struct Cleanup { ~Cleanup(){DeleteFileW(sourcePath.c_str());} } cleanup;
    int result=1;
    try {
        depth=_wtoi(argv[1]); alpha=_wtoi(argv[2])!=0;
        original.emplace(PngImage{ImageBuffer(9,9,depth),alpha,{}});
        const auto maximum=std::uint16_t((1u<<depth)-1);
        for(int y=0;y<9;++y) for(int x=0;x<9;++x) for(int c=0;c<4;++c) {
            const auto value=std::uint16_t(c==3 && alpha && x==4 && y==4?0:maximum);
            std::memcpy(original->buffer.row(y)+size_t(x)*original->buffer.pixelBytes()+c*(depth/8),&value,depth/8);
        }
        WicImageIO io; io.save(sourcePath,*original);
        demand(SetTimer(nullptr,0,100,drive)!=0,"painting timer");
        { MainFrame frame; result=frame.run(GetModuleHandleW(nullptr),SW_HIDE,sourcePath.c_str()); }
    } catch(const std::exception& error) { std::fprintf(stderr,"%s\n",error.what()); success=false; }
    CoUninitialize(); return success?result:1;
}
