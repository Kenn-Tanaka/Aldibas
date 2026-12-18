#include "ui/MainFrame.h"
#include <commctrl.h>
#include <cstdio>
#include <format>
#include <fstream>

using namespace aldibas;
namespace {
int step{},depth{},sprayTicks{},waits{};
bool alpha{},success{};
std::filesystem::path sourcePath;
std::optional<PngImage> original;
void demand(bool ok,const char* text) { if(!ok) throw std::runtime_error(text); }
unsigned sample(const PngImage& image,int x,int y,int c) {
    std::uint16_t value{}; std::memcpy(&value,image.buffer.row(y)+size_t(x)*image.buffer.pixelBytes()+c*(depth/8),depth/8); return value;
}
LRESULT CALLBACK observe(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR) {
    if(msg==WM_TIMER && w==2) ++sprayTicks;
    return DefSubclassProc(hwnd,msg,w,l);
}
void capture(HWND dlg) {
    wchar_t path[32768]{}; if(!GetEnvironmentVariableW(L"ALDIBAS_ADVANCED_BRUSH_CAPTURE",path,32768)) return;
    RECT r{}; GetWindowRect(dlg,&r); const int width=r.right-r.left,height=r.bottom-r.top;
    auto screen=GetDC(nullptr),dc=CreateCompatibleDC(screen);
    BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER); info.bmiHeader.biWidth=width; info.bmiHeader.biHeight=-height; info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32;
    void* pixels{}; auto bitmap=CreateDIBSection(screen,&info,DIB_RGB_COLORS,&pixels,nullptr,0); demand(bitmap && dc,"advanced brush capture bitmap");
    auto old=SelectObject(dc,bitmap); const bool printed=PrintWindow(dlg,dc,PW_RENDERFULLCONTENT)!=FALSE; GdiFlush();
    BITMAPFILEHEADER header{}; header.bfType=0x4d42; header.bfOffBits=sizeof(header)+sizeof(BITMAPINFOHEADER); header.bfSize=header.bfOffBits+width*height*4;
    bool written{};
    if(printed) { std::ofstream output(std::filesystem::path(path),std::ios::binary); written=bool(output.write(reinterpret_cast<char*>(&header),sizeof(header)).write(reinterpret_cast<char*>(&info.bmiHeader),sizeof(BITMAPINFOHEADER)).write(static_cast<char*>(pixels),std::streamsize(width)*height*4)); }
    SelectObject(dc,old); DeleteObject(bitmap); DeleteDC(dc); ReleaseDC(nullptr,screen); demand(printed && written,"advanced brush capture");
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
    auto enabled=[&](int id){return (GetMenuState(GetMenu(frame),id,MF_BYCOMMAND)&MF_GRAYED)==0;};
    auto saved=[&](){command(105); WicImageIO io; return io.load(sourcePath);};
    RECT r{}; GetClientRect(canvas,&r); const int ox=(r.right-9)/2,oy=(r.bottom-9)/2;
    auto mouse=[&](UINT msg,int x,int y,WPARAM keys=0){SendMessageW(canvas,msg,keys,MAKELPARAM(ox+x,oy+y));};
    auto stroke=[&](int x,int y){mouse(WM_LBUTTONDOWN,x,y,MK_LBUTTON); mouse(WM_LBUTTONUP,x,y);};
    try {
        auto dialog=GetLastActivePopup(frame); const unsigned maximum=(1u<<depth)-1;
        switch(step++) {
        case 0:
            demand(!enabled(922),"undo pen enabled without history");
            PostMessageW(frame,WM_COMMAND,920,0); break;
        case 1:
            SetDlgItemInt(dialog,101,1,FALSE); SetDlgItemInt(dialog,102,50,FALSE); SetDlgItemInt(dialog,106,100,FALSE);
            CheckDlgButton(dialog,105,BST_CHECKED); capture(dialog);
            SendMessageW(dialog,WM_COMMAND,IDOK,0); break;
        case 2: {
            command(805); mouse(WM_LBUTTONDOWN,2,2,MK_LBUTTON); mouse(WM_MOUSEMOVE,3,2,MK_LBUTTON); mouse(WM_MOUSEMOVE,2,2,MK_LBUTTON); mouse(WM_LBUTTONUP,2,2);
            auto image=saved(); demand(sample(image,2,2,0)==(maximum+2)/4 && sample(image,3,2,0)==(maximum+1)/2,"buildup / duplicate endpoint");
            demand(enabled(922),"undo pen unavailable after paint"); command(116); demand(!enabled(116),"buildup split into multiple Undo records");
            demand(saved().buffer.pixels==original->buffer.pixels,"buildup Undo pixels");
            PostMessageW(frame,WM_COMMAND,920,0); break;
        }
        case 3:
            demand(IsDlgButtonChecked(dialog,105)==BST_CHECKED && GetDlgItemInt(dialog,106,nullptr,FALSE)==100,"advanced settings not retained");
            CheckDlgButton(dialog,105,BST_UNCHECKED); SendMessageW(dialog,WM_COMMAND,IDOK,0); break;
        case 4: {
            command(921); mouse(WM_LBUTTONDOWN,4,4,MK_LBUTTON);
            for(int i=0;i<20;++i) mouse(WM_MOUSEMOVE,4,4,MK_LBUTTON);
            SendMessageW(canvas,WM_TIMER,2,0); SendMessageW(canvas,WM_TIMER,2,0);
            InvalidateRect(canvas,nullptr,FALSE); SendMessageW(canvas,WM_PAINT,0,0);
            mouse(WM_LBUTTONUP,4,4); auto image=saved();
            demand(sample(image,4,4,0)==(alpha?0:(maximum+4)/8),"spray depends on mouse event frequency");
            demand(sample(image,4,4,3)==(alpha?(maximum*7+4)/8:maximum),"spray alpha buildup");
            command(116); demand(!enabled(116),"spray split into multiple Undo records"); saved();
            mouse(WM_LBUTTONDOWN,6,6,MK_LBUTTON); SendMessageW(canvas,WM_TIMER,2,0); command(122); SendMessageW(canvas,WM_TIMER,2,0);
            demand(!enabled(116) && enabled(117) && saved().buffer.pixels==original->buffer.pixels,"cancelled spray changed original or Redo");
            mouse(WM_LBUTTONDOWN,6,6,MK_LBUTTON); ReleaseCapture(); SendMessageW(canvas,WM_TIMER,2,0);
            demand(!enabled(116) && enabled(117),"capture loss left spray active"); break;
        }
        case 5:
            sprayTicks=0; demand(SetWindowSubclass(canvas,observe,1,0)!=FALSE,"timer observer");
            mouse(WM_LBUTTONDOWN,1,1,MK_LBUTTON); break;
        case 6: {
            if(sprayTicks<1) { --step; demand(++waits<20,"stationary spray timer did not run"); break; }
            mouse(WM_LBUTTONUP,1,1); RemoveWindowSubclass(canvas,observe,1);
            auto image=saved(); demand(sample(image,1,1,0)<(maximum+1)/2,"holding spray did not increase density");
            command(116); demand(!enabled(116),"stationary spray history unit"); saved();
            PostMessageW(frame,WM_COMMAND,920,0); break;
        }
        case 7:
            SetDlgItemInt(dialog,102,100,FALSE); SendMessageW(dialog,WM_COMMAND,IDOK,0); break;
        case 8: {
            command(903); mouse(WM_LBUTTONDOWN,1,1,MK_LBUTTON); mouse(WM_MOUSEMOVE,8,8,MK_LBUTTON); mouse(WM_LBUTTONUP,8,8); command(905);
            windows={}; EnumThreadWindows(GetCurrentThreadId(),find,reinterpret_cast<LPARAM>(&windows)); panel=windows.panel;
            demand(panel!=nullptr,"selection panel missing");
            command(805); mouse(WM_LBUTTONDOWN,2,4,MK_LBUTTON); mouse(WM_MOUSEMOVE,6,4,MK_LBUTTON); mouse(WM_LBUTTONUP,6,4); saved();
            command(922); stroke(2,4); auto first=saved();
            demand(sample(first,2,4,0)==maximum && sample(first,6,4,0)==0,"first undo pen stroke");
            stroke(4,4); auto second=saved();
            for(int c=0;c<4;++c) demand(sample(second,4,4,c)==sample(*original,4,4,c),"frozen undo source / transparent RGB");
            demand(sample(second,6,4,0)==0,"undo pen changed outside stroke");
            const int values[]{1,1,7,7}; for(int i=0;i<4;++i) demand(GetDlgItemInt(panel,101+i,nullptr,FALSE)==UINT(values[i]),"undo pen changed selection");
            command(116); demand(saved().buffer.pixels==first.buffer.pixels,"undo pen stroke Undo");
            command(117); demand(saved().buffer.pixels==second.buffer.pixels,"undo pen stroke Redo");
            PostMessageW(frame,WM_COMMAND,132,0); break;
        }
        case 9:
            CheckDlgButton(dialog,103,BST_UNCHECKED); SetDlgItemInt(dialog,101,10,FALSE); SetDlgItemInt(dialog,102,9,FALSE);
            SendMessageW(dialog,WM_COMMAND,IDOK,0); break;
        case 10:
            if(dialog!=frame) {--step; break;}
            demand(!enabled(922),"undo pen enabled for dimension-changing history");
            command(116); demand(enabled(922),"undo pen not restored for compatible history"); command(922);
            PostMessageW(frame,WM_COMMAND,138,0); break;
        case 11:
            demand(dialog!=frame && GetDlgItem(dialog,IDYES),"history release confirmation");
            SendMessageW(dialog,WM_COMMAND,IDYES,0); break;
        case 12:
            demand(!enabled(922) && !enabled(116) && !(GetMenuState(GetMenu(frame),922,MF_BYCOMMAND)&MF_CHECKED),"history release kept frozen undo source active");
            success=true; KillTimer(nullptr,timer); DestroyWindow(frame); break;
        default: throw std::runtime_error("advanced painting workflow timeout");
        }
    } catch(const std::exception& error) { std::fprintf(stderr,"advanced painting step %d: %s\n",step,error.what()); KillTimer(nullptr,timer); PostQuitMessage(1); }
}
}
int wmain(int argc,wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if(argc!=3 || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    wchar_t temp[32768]{}; GetTempPathW(32768,temp); sourcePath=std::filesystem::path(temp)/std::format(L"aldibas-advanced-painting-{}.png",GetCurrentProcessId());
    struct Cleanup { ~Cleanup(){DeleteFileW(sourcePath.c_str());} } cleanup;
    int result=1;
    try {
        depth=_wtoi(argv[1]); alpha=_wtoi(argv[2])!=0; original.emplace(PngImage{ImageBuffer(9,9,depth),alpha,{}});
        const auto maximum=std::uint16_t((1u<<depth)-1);
        for(int y=0;y<9;++y) for(int x=0;x<9;++x) for(int c=0;c<4;++c) {
            const auto value=std::uint16_t(c==3 && alpha && x==4 && y==4?0:maximum);
            std::memcpy(original->buffer.row(y)+size_t(x)*original->buffer.pixelBytes()+c*(depth/8),&value,depth/8);
        }
        WicImageIO io; io.save(sourcePath,*original); demand(SetTimer(nullptr,0,100,drive)!=0,"advanced painting timer");
        { MainFrame frame; result=frame.run(GetModuleHandleW(nullptr),SW_HIDE,sourcePath.c_str()); }
    } catch(const std::exception& error) { std::fprintf(stderr,"%s\n",error.what()); success=false; }
    CoUninitialize(); return success?result:1;
}
