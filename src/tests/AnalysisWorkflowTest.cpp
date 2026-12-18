#include "ui/MainFrame.h"
#include <commctrl.h>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <format>
#include <fstream>

using namespace aldibas;
namespace {
int step{},depth{},waits{}; bool alpha{},success{};
HWND frame{},inspector{},histogram{};
std::filesystem::path path;
std::optional<PngImage> original;
void require(bool v,const char* what) {if(!v) throw std::runtime_error(what);}
std::wstring text(HWND window,int id) {wchar_t value[2048]{}; GetDlgItemTextW(window,id,value,2048); return value;}
BOOL CALLBACK find(HWND hwnd,LPARAM) {
    wchar_t name[128]{},title[128]{}; GetClassNameW(hwnd,name,128); GetWindowTextW(hwnd,title,128);
    if(wcscmp(name,L"Aldibas.Frame")==0) frame=hwnd;
    if(wcscmp(title,L"ピクセル情報")==0) inspector=hwnd;
    if(wcscmp(title,L"RGB・輝度ヒストグラム")==0) histogram=hwnd;
    return TRUE;
}
void capture(HWND dlg,const wchar_t* filename) {
    wchar_t directory[32768]{}; if(!GetEnvironmentVariableW(L"ALDIBAS_ANALYSIS_CAPTURE_DIR",directory,32768)) return;
    RedrawWindow(dlg,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    RECT r{}; GetWindowRect(dlg,&r); const int width=r.right-r.left,height=r.bottom-r.top;
    auto screen=GetDC(nullptr),dc=CreateCompatibleDC(screen);
    BITMAPINFO info{}; info.bmiHeader={sizeof(BITMAPINFOHEADER),width,-height,1,32,BI_RGB};
    void* pixels{}; auto bitmap=CreateDIBSection(screen,&info,DIB_RGB_COLORS,&pixels,nullptr,0); require(bitmap && dc,"capture bitmap");
    auto old=SelectObject(dc,bitmap); const bool printed=PrintWindow(dlg,dc,PW_RENDERFULLCONTENT)!=FALSE; GdiFlush();
    BITMAPFILEHEADER header{}; header.bfType=0x4d42; header.bfOffBits=sizeof(header)+sizeof(BITMAPINFOHEADER); header.bfSize=header.bfOffBits+width*height*4;
    bool written{}; if(printed) {std::ofstream out(std::filesystem::path(directory)/filename,std::ios::binary); written=bool(out.write(reinterpret_cast<char*>(&header),sizeof(header)).write(reinterpret_cast<char*>(&info.bmiHeader),sizeof(BITMAPINFOHEADER)).write(static_cast<char*>(pixels),std::streamsize(width)*height*4));}
    SelectObject(dc,old); DeleteObject(bitmap); DeleteDC(dc); ReleaseDC(nullptr,screen); require(printed && written,"panel capture");
}
void choose(HWND panel,int value) {SendDlgItemMessageW(panel,101,CB_SETCURSEL,value,0); SendMessageW(panel,WM_COMMAND,MAKEWPARAM(101,CBN_SELCHANGE),reinterpret_cast<LPARAM>(GetDlgItem(panel,101)));}
std::wstring expectedPixel(int x,int y,int formatDepth,const PngImage* source=nullptr) {
    auto p=inspectPixel(source?*source:*original,x,y); auto convert=[&](int c){return quantizeComponent(double(p.rgba[c])/((1u<<depth)-1),formatDepth);};
    return std::format(L"R: {}    G: {}    B: {}\nA: {} / {}{}",convert(0),convert(1),convert(2),convert(3),(1u<<formatDepth)-1,alpha?L"":L"（アルファなし）");
}
std::wstring expectedStats(int channel,const PngImage* source=nullptr) {
    const auto& image=source?*source:*original;
    ImageHistogram h(image.buffer); h.advance(image.buffer,h.pixels); auto stats=statistics(h.channel(channel));
    return std::format(L"標本数: {}    平均: {:.3f}    標準偏差: {:.3f}\n中央値: {}    最頻値: {}{}",stats.total,stats.mean,stats.deviation,stats.median,stats.mode,channel==0?L"（RGB合計は3標本／画素）":L"");
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD) {
    inspector=nullptr; histogram=nullptr; EnumThreadWindows(GetCurrentThreadId(),find,0); if(!frame) return;
    auto canvas=FindWindowExW(frame,nullptr,L"Aldibas.Canvas",nullptr);
    auto command=[&](int id){SendMessageW(frame,WM_COMMAND,id,0);};
    auto enabled=[&](int id){return (GetMenuState(GetMenu(frame),id,MF_BYCOMMAND)&MF_GRAYED)==0;};
    auto saved=[&](){command(105); WicImageIO io; return io.load(path);};
    RECT r{}; GetClientRect(canvas,&r); View v; v.fit(original->buffer,r.right,r.bottom);
    auto point=[&](int x,int y) {return POINT{LONG(std::floor(v.x+(x+.5f)*v.scale)),LONG(std::floor(v.y+(y+.5f)*v.scale))};};
    auto move=[&](int x,int y){auto p=point(x,y); SendMessageW(canvas,WM_MOUSEMOVE,0,MAKELPARAM(p.x,p.y));};
    try {
        switch(step++) {
        case 0:
            require(!inspector && !histogram,"analysis windows created eagerly");
            command(130); command(116); require(!enabled(116) && enabled(117),"redo setup");
            PostMessageW(canvas,WM_KEYDOWN,VK_F2,0); break;
        case 1:
            require(inspector && !histogram,"F2 accelerator");
            move(2,3); require(text(inspector,102)==std::format(L"X: 2    Y: 3    原本: {}bit",depth),"F2 floor coordinate mapping");
            require(text(inspector,103)==expectedPixel(2,3,depth),"F2 native values");
            choose(inspector,1); require(text(inspector,103)==expectedPixel(2,3,8),"F2 8bit format");
            choose(inspector,2); require(text(inspector,103)==expectedPixel(2,3,16),"F2 16bit format");
            for(int channel=1;channel<10;++channel) {
                command(158+channel);
                require(GetMenuState(GetMenu(frame),158+channel,MF_BYCOMMAND)&MF_CHECKED,"channel checkmark");
                const auto p=inspectPixel(*original,2,3); const auto gray=quantizeComponent(p.components[channel-1],depth);
                require(text(inspector,106).find(std::format(L"灰度: {} / {}",gray,(1u<<depth)-1))!=std::wstring::npos,"F2 channel component/native gray");
                require(text(inspector,103)==expectedPixel(2,3,16),"display channel changes inspector RGB");
                RedrawWindow(canvas,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW);
            }
            command(162); capture(inspector,L"pixel-info.bmp");
            PostMessageW(GetDlgItem(inspector,101),WM_KEYDOWN,VK_F3,0); break;
        case 2:
            require(histogram && inspector,"F3 accelerator from modeless inspector");
            require(text(histogram,105)==expectedStats(0),"full image RGB histogram");
            for(int channel=1;channel<=4;++channel) {choose(histogram,channel); require(text(histogram,105)==expectedStats(channel),"RGB/Y statistics");}
            {auto graph=GetDlgItem(histogram,102); RECT gr{}; GetClientRect(graph,&gr); SendMessageW(graph,WM_MOUSEMOVE,0,MAKELPARAM(gr.right,1));
                require(text(histogram,106).find(std::format(L"値: {}",(1u<<depth)-1))!=std::wstring::npos,"native-depth graph hover");
                SendMessageW(graph,WM_MOUSELEAVE,0,0); require(text(histogram,106).find(L"値: —")!=std::wstring::npos,"histogram hover leave");}
            capture(histogram,L"image-histogram.bmp");
            command(903); {auto a=point(1,1),b=point(7,7); SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(a.x,a.y)); SendMessageW(canvas,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(b.x,b.y)); SendMessageW(canvas,WM_LBUTTONUP,0,MAKELPARAM(b.x,b.y));}
            require(text(histogram,105)==expectedStats(4),"F3 follows selection instead of whole image");
            command(122);
            {auto p=point(2,3),screen=p; ClientToScreen(canvas,&screen);
                SendMessageW(canvas,WM_MOUSEWHEEL,MAKEWPARAM(0,WHEEL_DELTA),MAKELPARAM(screen.x,screen.y));
                SendMessageW(canvas,WM_MOUSEMOVE,0,MAKELPARAM(p.x,p.y)); require(text(inspector,103)==expectedPixel(2,3,16),"F2 wheel-anchored coordinates");
                SendMessageW(canvas,WM_MBUTTONDOWN,MK_MBUTTON,MAKELPARAM(p.x,p.y)); SendMessageW(canvas,WM_MOUSEMOVE,MK_MBUTTON,MAKELPARAM(p.x+17,p.y+11)); SendMessageW(canvas,WM_MBUTTONUP,0,MAKELPARAM(p.x+17,p.y+11));
                require(text(inspector,103)==expectedPixel(2,3,16),"F2 pan coordinates");}
            command(141); move(0,0); require(text(inspector,103)==expectedPixel(0,0,16),"hidden RGB inspection");
            SendMessageW(canvas,WM_MOUSELEAVE,0,0); require(text(inspector,103)==L"—","F2 cursor leave");
            require(saved().buffer.pixels==original->buffer.pixels && !enabled(116) && enabled(117),"analysis changes image/history");
            PostMessageW(frame,WM_COMMAND,102,0); break;
        case 3: {
            auto dialog=GetLastActivePopup(frame); require(dialog!=frame && GetDlgItem(dialog,104),"new image dialog");
            require(!IsWindowEnabled(inspector) && !IsWindowEnabled(histogram),"analysis panels enabled during modal edit");
            SetDlgItemInt(dialog,101,3000,FALSE); SetDlgItemInt(dialog,102,2000,FALSE); SendDlgItemMessageW(dialog,103,CB_SETCURSEL,depth==8?1:0,0); CheckDlgButton(dialog,104,BST_UNCHECKED);
            SendMessageW(dialog,WM_COMMAND,IDOK,0);
            // This queued switch runs before subsequent low-priority histogram timer messages.
            PostMessageW(frame,WM_COMMAND,900,0); break;
        }
        case 4:
            require(text(histogram,105)==expectedStats(4),"stale histogram after same-revision document switch");
            require(IsWindowEnabled(inspector) && IsWindowEnabled(histogram),"modeless panels not reenabled");
            command(900); break;
        case 5:
            if(text(histogram,105).find(L"集計中")!=std::wstring::npos) {--step; require(++waits<100,"cooperative histogram did not finish"); break;}
            waits=0;
            {const unsigned max=depth==8?65535:255;
                require(text(histogram,105).find(L"標本数: 6000000")!=std::wstring::npos && text(histogram,105).find(std::format(L"平均: {}.000",max))!=std::wstring::npos,"new document native histogram");
                choose(inspector,0); SendMessageW(canvas,WM_MOUSEMOVE,0,MAKELPARAM(r.right/2,r.bottom/2));
                require(text(inspector,103).find(std::format(L"R: {}    G: {}    B: {}",max,max,max))!=std::wstring::npos,"F2 document/depth switch");}
            PostMessageW(frame,WM_COMMAND,104,0); break;
        case 6: {
            auto dialog=GetLastActivePopup(frame); require(GetDlgItem(dialog,IDNO)!=nullptr,"unsaved new image confirmation"); SendMessageW(dialog,WM_COMMAND,IDNO,0); break;
        }
        case 7:
            require(text(histogram,105)==expectedStats(4),"histogram not restored to original document");
            choose(inspector,0); move(2,3); require(text(inspector,103)==expectedPixel(2,3,depth),"native inspector format after document switch");
            require(saved().buffer.pixels==original->buffer.pixels && !enabled(116) && enabled(117),"document switching changes history");
            PostMessageW(frame,WM_COMMAND,407,0); break;
        case 8: {
            auto dialog=GetLastActivePopup(frame);
            if((dialog==frame || dialog==inspector || dialog==histogram) && ++waits<100) {--step; break;}
            waits=0;
            require(!IsWindowEnabled(histogram) && text(histogram,105)==expectedStats(4),"F3 must inspect original during preview");
            SendMessageW(dialog,WM_COMMAND,IDOK,0); break;
        }
        case 9: {
            if((!IsWindowEnabled(frame) || text(histogram,105).find(L"集計中")!=std::wstring::npos) && ++waits<100) {--step; break;}
            waits=0;
            ImageDocument altered(*original,{}); FilterOptions invert; invert.kind=FilterKind::Invert; altered.filter(invert);
            require(text(histogram,105)==expectedStats(4,&altered.image()),"F3 revision invalidation after patch edit");
            move(2,3); require(text(inspector,103)==expectedPixel(2,3,depth,&altered.image()),"F2 edit invalidation");
            command(116); move(2,3);
            require(text(histogram,105)==expectedStats(4) && text(inspector,103)==expectedPixel(2,3,depth),"analysis Undo invalidation");
            command(104); break;
        }
        case 10:
            require(text(histogram,104)==L"画像がありません。" && text(inspector,102)==L"画像がありません。","analysis panels retain closed document");
            command(175); command(174); break;
        case 11:
            require(!inspector && !histogram,"analysis toggle did not close panels");
            command(175); command(174); break;
        case 12:
            require(inspector && histogram && text(histogram,104)==L"画像がありません。","empty analysis panel reopen");
            success=true; KillTimer(nullptr,timer); DestroyWindow(frame); break;
        default: throw std::runtime_error("analysis workflow timeout");
        }
    } catch(const std::exception& error) {std::fprintf(stderr,"analysis step %d: %s\n",step,error.what()); KillTimer(nullptr,timer); PostQuitMessage(1);}
}
}
int wmain(int argc,wchar_t** argv) {
    if(argc!=3 || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); depth=_wtoi(argv[1]); alpha=_wtoi(argv[2])!=0;
    path=std::filesystem::temp_directory_path()/std::format(L"aldibas-analysis-ui-{}.png",GetCurrentProcessId());
    struct Cleanup {~Cleanup(){DeleteFileW(path.c_str());}} cleanup;
    int result=1;
    try {
        original.emplace(PngImage{ImageBuffer(9,9,depth),alpha,{}}); const unsigned max=depth==16?65535:255;
        for(int y=0;y<9;++y) for(int x=0;x<9;++x) for(int c=0;c<4;++c) {unsigned value=c==3?(!alpha?max:unsigned((x+y)%3)*max/2):unsigned(x*997+y*1297+c*7919+123)%(max+1); std::memcpy(original->buffer.row(y)+size_t(x)*original->buffer.pixelBytes()+c*depth/8,&value,depth/8);}
        wchar_t root[MAX_PATH]{}; GetWindowsDirectoryW(root,MAX_PATH); std::ifstream file(std::filesystem::path(root)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);
        original->icc.assign(std::istreambuf_iterator<char>(file),{}); require(original->icc.size()>128,"ICC fixture");
        WicImageIO io; io.save(path,*original); require(SetTimer(nullptr,0,100,drive)!=0,"timer");
        {MainFrame app; result=app.run(GetModuleHandleW(nullptr),SW_HIDE,path.c_str());}
    } catch(const std::exception& error) {std::fprintf(stderr,"%s\n",error.what()); success=false;}
    CoUninitialize(); return success?result:1;
}
