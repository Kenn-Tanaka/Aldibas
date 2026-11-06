#include "ui/ScreenCapture.h"
#include "ui/Wallpaper.h"
#include <windowsx.h>
#include <dwmapi.h>
#include <cstdio>
#include <format>
#include <fstream>
#include <cstring>
using namespace aldibas;
namespace {
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
HWND fixture{},owner{},popup{},hiddenPopup{};CaptureMode mode{};int phase{},cancelKind{};bool failed{};
LRESULT CALLBACK fixtureProc(HWND h,UINT m,WPARAM w,LPARAM l) {
    if(m==WM_PAINT){PAINTSTRUCT p{};auto dc=BeginPaint(h,&p);RECT r{};GetClientRect(h,&r);auto brush=CreateSolidBrush(RGB(37,109,211));FillRect(dc,&r,brush);DeleteObject(brush);EndPaint(h,&p);return 0;}
    return DefWindowProcW(h,m,w,l);
}
void CALLBACK drive(HWND,UINT,UINT_PTR,DWORD) {
    auto picker=FindWindowW(L"Aldibas.ScreenPicker",nullptr);
    auto options=FindWindowW(L"#32770",L"スクリーンキャプチャー");
    try {
        if(phase==0 && options){
            ++phase;
            if(cancelKind==1){SendMessageW(options,WM_COMMAND,IDCANCEL,0);return;}
            const int id=mode==CaptureMode::Window?101:mode==CaptureMode::Client?102:100;
            CheckRadioButton(options,100,102,id);SendMessageW(options,WM_COMMAND,IDOK,0);
        }else if(phase==1 && picker){
            require(!IsWindowVisible(owner)&&!IsWindowEnabled(owner)&&!IsWindowVisible(popup)&&!IsWindowVisible(hiddenPopup),"capture did not hide/disable owner and owned popups");
            ++phase;RECT screen{};GetWindowRect(picker,&screen);
            if(cancelKind==2){SendMessageW(picker,WM_KEYDOWN,VK_ESCAPE,0);return;}
            if(cancelKind==3){SendMessageW(picker,WM_RBUTTONDOWN,0,0);return;}
            if(cancelKind==4){SendMessageW(picker,WM_DISPLAYCHANGE,0,0);return;}
            RECT r=captureBounds(fixture,CaptureMode::Client);
            POINT point{r.left+25-screen.left,r.top+25-screen.top};
            if(mode==CaptureMode::Rectangle){
                SendMessageW(picker,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(point.x+40,point.y+30));
                SendMessageW(picker,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(point.x,point.y));
                if(cancelKind==5){SendMessageW(picker,WM_CAPTURECHANGED,0,0);return;}
            }else SendMessageW(picker,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(point.x,point.y));
            SendMessageW(picker,WM_LBUTTONUP,0,MAKELPARAM(point.x,point.y));
        }else if(phase>3)throw std::runtime_error("capture timeout");
    }catch(const std::exception& e){fprintf(stderr,"drive: %s\n",e.what());failed=true;if(picker)PostMessageW(picker,WM_CLOSE,0,0);if(options)PostMessageW(options,WM_CLOSE,0,0);}
}
std::vector<char> bytes(const std::filesystem::path& path){std::ifstream f(path,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
}
int wmain(int argc,wchar_t** argv) {
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    try {
        if(argc==3){WicImageIO io;io.save(argv[2],wallpaperImage(io,io.load(argv[1])));CoUninitialize();return 0;}
        WNDCLASSW wc{};wc.lpfnWndProc=fixtureProc;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"Aldibas.CaptureFixture";RegisterClassW(&wc);
        MONITORINFO monitor{sizeof(monitor)};GetMonitorInfoW(MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY),&monitor);
        fixture=CreateWindowExW(WS_EX_TOPMOST,wc.lpszClassName,L"Capture fixture",WS_OVERLAPPEDWINDOW,monitor.rcWork.left+80,monitor.rcWork.top+100,240,200,nullptr,nullptr,wc.hInstance,nullptr);
        owner=CreateWindowW(L"STATIC",L"capture owner",WS_OVERLAPPEDWINDOW,0,0,100,100,nullptr,nullptr,wc.hInstance,nullptr);
        require(fixture&&owner,"fixture windows");
        struct Windows {~Windows(){DestroyWindow(hiddenPopup);DestroyWindow(popup);DestroyWindow(owner);DestroyWindow(fixture);}} windows;
        BOOL disabled=TRUE;DwmSetWindowAttribute(fixture,DWMWA_TRANSITIONS_FORCEDISABLED,&disabled,sizeof(disabled));
        ShowWindow(fixture,SW_SHOWNOACTIVATE);UpdateWindow(fixture);DwmFlush();
        const auto client=captureBounds(fixture,CaptureMode::Client),whole=captureBounds(fixture,CaptureMode::Window);
        popup=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_TOPMOST,L"STATIC",L"owned capture popup",WS_POPUP|SS_WHITERECT,client.left+15,client.top+15,90,80,owner,nullptr,wc.hInstance,nullptr);
        hiddenPopup=CreateWindowExW(WS_EX_TOOLWINDOW,L"STATIC",L"hidden owned popup",WS_POPUP|SS_WHITERECT,client.left+10,client.top+10,80,70,owner,nullptr,wc.hInstance,nullptr);
        require(popup&&hiddenPopup,"owned popup fixtures");
        require(client.right-client.left<whole.right-whole.left && client.bottom-client.top<whole.bottom-whole.top,"client bounds");
        auto sample=captureScreen({client.left+25,client.top+25,client.left+65,client.top+55});
        // Only settle the newly shown reference fixture, before opening any
        // capture dialog. Do not wait/retry the frozen capture under test.
        // This also excludes closing animations from a preceding test process.
        for(int attempt=0;attempt<100 && (sample.buffer.pixels[0]!=211||sample.buffer.pixels[1]!=109||sample.buffer.pixels[2]!=37);++attempt){
            Sleep(10);DwmFlush();sample=captureScreen({client.left+25,client.top+25,client.left+65,client.top+55});
        }
        fprintf(stderr,"sample at %ld/%ld: BGR %u/%u/%u\n",client.left+25,client.top+25,unsigned(sample.buffer.pixels[0]),unsigned(sample.buffer.pixels[1]),unsigned(sample.buffer.pixels[2]));
        require(sample.buffer.pixels[0]==211&&sample.buffer.pixels[1]==109&&sample.buffer.pixels[2]==37,"GDI pixel color");
        for(bool ownerVisible:{false,true})for(auto m:{CaptureMode::Rectangle,CaptureMode::Window,CaptureMode::Client}) {
            if(ownerVisible){
                // Cover the sampled area with Aldibas' visible stand-in. The
                // frozen image must reveal the blue fixture, not a fading owner.
                SetWindowPos(owner,HWND_TOPMOST,client.left+5,client.top+5,160,130,SWP_SHOWWINDOW);
                ShowWindow(popup,SW_SHOWNOACTIVATE);
                RedrawWindow(owner,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);DwmFlush();
                BOOL old{};const auto hr=DwmGetWindowAttribute(owner,DWMWA_TRANSITIONS_FORCEDISABLED,&old,sizeof(old));
                fprintf(stderr,"visible owner transition query HRESULT: 0x%08lx\n",static_cast<unsigned long>(hr));
            }
            mode=m;cancelKind=0;phase=0;const auto timer=SetTimer(nullptr,0,40,drive);
            auto result=showScreenCapture(owner);KillTimer(nullptr,timer);
            require(result.has_value()&&!failed,"picker result");
            require((IsWindowVisible(owner)!=FALSE)==ownerVisible&&IsWindowEnabled(owner),"owner state restore");
            require((IsWindowVisible(popup)!=FALSE)==ownerVisible&&!IsWindowVisible(hiddenPopup),"owned popup visibility not restored");
            require(result->buffer.depth==8&&!result->hasAlpha&&result->icc.empty()&&!result->resolution,"capture metadata");
            auto expected=m==CaptureMode::Window?whole:client;
            require(result->buffer.width==(m==CaptureMode::Rectangle?40:expected.right-expected.left)&&result->buffer.height==(m==CaptureMode::Rectangle?30:expected.bottom-expected.top),"picker dimensions");
            const auto offset=m==CaptureMode::Window?size_t(client.top-whole.top+25)*result->buffer.stride()+size_t(client.left-whole.left+25)*4:m==CaptureMode::Client?size_t(25)*result->buffer.stride()+25*4:0;
            fprintf(stderr,"owner visible=%d mode=%d captured BGR=%u/%u/%u\n",ownerVisible,int(m),unsigned(result->buffer.pixels[offset]),unsigned(result->buffer.pixels[offset+1]),unsigned(result->buffer.pixels[offset+2]));
            require(result->buffer.pixels[offset]==211&&result->buffer.pixels[offset+1]==109&&result->buffer.pixels[offset+2]==37,"owner/selection overlay leaked into frozen capture");
            for(size_t i=3;i<result->buffer.pixels.size();i+=4)require(result->buffer.pixels[i]==255,"screen alpha");
        }
        ShowWindow(popup,SW_HIDE);
        ShowWindow(owner,SW_HIDE);
        mode=CaptureMode::Rectangle;
        for(cancelKind=1;cancelKind<=5;++cancelKind){phase=0;auto timer=SetTimer(nullptr,0,40,drive);auto result=showScreenCapture(owner);KillTimer(nullptr,timer);require(!result&&IsWindowEnabled(owner)&&!IsWindowVisible(owner)&&!failed,"capture cancellation");}
        ShowWindow(owner,SW_SHOWMAXIMIZED);DwmFlush();require(IsZoomed(owner),"owner maximize");
        cancelKind=2;phase=0;{auto timer=SetTimer(nullptr,0,40,drive);auto result=showScreenCapture(owner);KillTimer(nullptr,timer);require(!result&&IsWindowVisible(owner)&&IsWindowEnabled(owner)&&IsZoomed(owner),"visible/maximized owner restore");}
        ShowWindow(owner,SW_HIDE);
        bool invalid{};try{captureScreen({0,0,0,10});}catch(const std::runtime_error&){invalid=true;}require(invalid,"invalid bounds");

        WicImageIO io;const auto folder=std::filesystem::temp_directory_path()/std::format(L"aldibas-wallpaper-test-{}",GetCurrentProcessId());
        std::filesystem::create_directories(folder);
        struct Folder{std::filesystem::path path;~Folder(){std::error_code e;std::filesystem::remove_all(path,e);}} cleanup{folder};
        std::filesystem::path current;bool reject{};int applied{};
        WallpaperTarget target{[&]{return current;},[&](const auto& path){require(std::filesystem::exists(path),"wallpaper applied before save");if(reject)throw std::runtime_error("injected wallpaper error");current=path;++applied;}};
        for(int depth:{8,16})for(bool alpha:{false,true}) {
            PngImage image{ImageBuffer(4,3,depth),alpha,{}};image.resolution=ImageResolution{300,150};const int unit=depth/8;
            for(int y=0;y<3;++y)for(int x=0;x<4;++x){unsigned values[]{37u,109u,211u,x==0?0u:x==1?128u:255u};for(int c=0;c<4;++c){auto value=values[c]*(unit==2?257:1);std::memcpy(image.buffer.row(y)+x*image.buffer.pixelBytes()+c*unit,&value,unit);}}
            auto original=image.buffer.pixels;auto converted=wallpaperImage(io,image);
            require(!converted.hasAlpha&&converted.icc.empty()&&!converted.resolution,"wallpaper metadata");
            for(int x=0;x<4;++x){const auto p=converted.buffer.row(0)+4*x;unsigned a=alpha?(x==0?0:x==1?128:255):255;const unsigned values[]{37,109,211};for(int c=0;c<3;++c)require(p[c]==(values[c]*a+255*(255-a)+127)/255,"wallpaper compositing");require(p[3]==255,"wallpaper alpha");}
            const auto previous=current;auto path=setImageWallpaper(io,image,folder,target);require(current==path&&std::filesystem::exists(path),"wallpaper output");if(!previous.empty())require(!std::filesystem::exists(previous),"old managed wallpaper retained");
            const auto data=bytes(path);reject=true;bool rejected{};try{setImageWallpaper(io,image,folder,target);}catch(const std::runtime_error&){rejected=true;}reject=false;
            require(rejected&&current==path&&bytes(path)==data,"wallpaper failure changed old output");
            require(std::distance(std::filesystem::directory_iterator(folder),std::filesystem::directory_iterator{})==1,"wallpaper candidate leaked");
            auto saved=io.load(path);require(saved.buffer.pixels==converted.buffer.pixels,"wallpaper BMP pixels");
            require(image.buffer.pixels==original&&image.resolution==ImageResolution{300,150},"wallpaper changed source");
        }
        require(applied==4,"unexpected wallpaper calls");
        const auto external=folder/L"user-wallpaper.bmp";std::ofstream(external)<<"user data";current=external;
        auto sampleImage=ImageDocument::create(3,2,8,false).image();
        setImageWallpaper(io,sampleImage,folder,target);require(std::filesystem::exists(external)&&bytes(external)==std::vector<char>({'u','s','e','r',' ','d','a','t','a'}),"external wallpaper removed");
        puts("Capture modes/cancel/GDI pixels and wallpaper conversion/cache/failure passed; no system wallpaper changes.");
        CoUninitialize();return 0;
    }catch(const std::exception& e){fprintf(stderr,"desktop tools: %s\n",e.what());CoUninitialize();return 1;}
}
