#include "ui/MainFrame.h"
#include "ui/ScreenCapture.h"
#include <dwmapi.h>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
namespace aldibas {struct DesktopWorkflowTestAccess {
    static const ImageDocument& doc(const MainFrame& a){return *a.document_;}
    static std::vector<const ImageDocument*> others(const MainFrame& a){return a.tabStore_.inactive();}
    static View view(const MainFrame& a){return a.view_;}
    static SelectionMask selection(const MainFrame& a){return a.selectionMask();}
    static std::array<HWND,3> panels(const MainFrame& a){return {a.selectionPanel_,a.pixelInfoPanel_,a.imageHistogramPanel_};}
    static void select(MainFrame& a){a.setSelection({{2,3,20,25},true});}
};}
using namespace aldibas;
namespace {
MainFrame* app{};HWND frame{},fixture{};int stage{};bool passed{};View before{};std::optional<PngImage> original;std::filesystem::path path,qa;
void require(bool v,const char* text){if(!v)throw std::runtime_error(text);}
BOOL CALLBACK find(HWND h,LPARAM){wchar_t c[80]{};GetClassNameW(h,c,80);if(wcscmp(c,L"Aldibas.Frame")==0)frame=h;return TRUE;}
LRESULT CALLBACK fixtureProc(HWND h,UINT m,WPARAM w,LPARAM l){if(m==WM_PAINT){PAINTSTRUCT p{};auto dc=BeginPaint(h,&p);RECT r{};GetClientRect(h,&r);auto b=CreateSolidBrush(RGB(27,84,161));FillRect(dc,&r,b);DeleteObject(b);EndPaint(h,&p);return 0;}return DefWindowProcW(h,m,w,l);}
void document(const ImageDocument& doc){require(doc.image().buffer.pixels==original->buffer.pixels&&doc.image().icc==original->icc&&doc.image().resolution==original->resolution&&doc.path()==path&&!doc.dirty()&&!doc.canUndo()&&doc.canRedo(),"source document/history changed");}
void panelState(bool visible){for(auto panel:DesktopWorkflowTestAccess::panels(*app))require(panel&&(IsWindowVisible(panel)!=FALSE)==visible&&(IsWindowEnabled(panel)!=FALSE)==visible,"owned panel visibility/enabled state");}
void unchanged(){document(DesktopWorkflowTestAccess::doc(*app));require(IsWindowVisible(frame)&&IsWindowEnabled(frame),"capture did not restore visible MainFrame");panelState(true);require(DesktopWorkflowTestAccess::others(*app).empty(),"cancel added document");auto v=DesktopWorkflowTestAccess::view(*app);require(v.x==before.x&&v.y==before.y&&v.scale==before.scale,"cancel changed view");require(sameSelection(DesktopWorkflowTestAccess::selection(*app),SelectionMask{{2,3,20,25},true}),"cancel changed selection");}
void screenshot(HWND dialog,const wchar_t* name){
    if(qa.empty())return;
    BOOL disabled=TRUE;DwmSetWindowAttribute(dialog,DWMWA_TRANSITIONS_FORCEDISABLED,&disabled,sizeof(disabled));
    MONITORINFO monitor{sizeof(monitor)};GetMonitorInfoW(MonitorFromWindow(fixture,MONITOR_DEFAULTTOPRIMARY),&monitor);
    SetWindowPos(dialog,HWND_TOPMOST,monitor.rcWork.left+300,monitor.rcWork.top+250,0,0,SWP_NOSIZE|SWP_SHOWWINDOW);
    RedrawWindow(dialog,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);DwmFlush();
    WicImageIO io;io.save(qa/name,captureScreen(captureBounds(dialog,CaptureMode::Window)));
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){
    EnumThreadWindows(GetCurrentThreadId(),find,0);if(!frame)return;
    auto cmd=[&](int id){SendMessageW(frame,WM_COMMAND,id,0);};
    auto options=FindWindowW(L"#32770",L"スクリーンキャプチャー"),wallpaper=FindWindowW(L"#32770",L"壁紙にする"),picker=FindWindowW(L"Aldibas.ScreenPicker",nullptr);
    try {switch(stage++){
    case 0:{
        // Run the real frame visibly over the capture target. SW_HIDE-only
        // tests cannot detect a fading editor baked into the desktop snapshot.
        RECT r{};GetWindowRect(fixture,&r);SetWindowPos(frame,HWND_TOPMOST,r.left-20,r.top-20,600,460,SWP_SHOWWINDOW);
        RedrawWindow(frame,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);DwmFlush();
        cmd(130);cmd(116);cmd(934);DesktopWorkflowTestAccess::select(*app);cmd(905);cmd(175);cmd(174);panelState(true);before=DesktopWorkflowTestAccess::view(*app);cmd(109);break;
    }
    case 1:require(options&&!IsWindowEnabled(frame),"capture menu dialog");screenshot(options,L"capture-options.bmp");cmd(130);SendMessageW(options,WM_COMMAND,IDCANCEL,0);break;
    case 2:unchanged();cmd(114);break;
    case 3:require(wallpaper&&!IsWindowEnabled(frame),"wallpaper menu dialog");screenshot(wallpaper,L"wallpaper-options.bmp");cmd(130);SendMessageW(wallpaper,WM_COMMAND,IDCANCEL,0);break;
    case 4:unchanged();cmd(109);break;
    case 5:require(options!=nullptr,"capture settings");SendMessageW(options,WM_COMMAND,IDOK,0);break;
    case 6:require(picker&&!IsWindowVisible(frame)&&!IsWindowEnabled(frame),"visible MainFrame not hidden during capture");panelState(false);cmd(130);SendMessageW(picker,WM_KEYDOWN,VK_ESCAPE,0);break;
    case 7:unchanged();cmd(109);break;
    case 8:require(options!=nullptr,"capture settings repeat");SendMessageW(options,WM_COMMAND,IDOK,0);break;
    case 9:{require(picker&&!IsWindowVisible(frame)&&!IsWindowEnabled(frame),"capture picker/visible MainFrame repeat");panelState(false);RECT screen{};GetWindowRect(picker,&screen);const auto r=captureBounds(fixture,CaptureMode::Client);const int x=r.left+30-screen.left,y=r.top+30-screen.top;SendMessageW(picker,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));SendMessageW(picker,WM_LBUTTONUP,0,MAKELPARAM(x+32,y+24));break;}
    case 10:{
        const auto& doc=DesktopWorkflowTestAccess::doc(*app);const auto& image=doc.image();
        require(DesktopWorkflowTestAccess::others(*app).size()==1,"capture did not add independent document");document(*DesktopWorkflowTestAccess::others(*app).back());
        require(doc.path().empty()&&!doc.canUndo()&&!doc.canRedo()&&image.buffer.width==32&&image.buffer.height==24&&image.buffer.depth==8&&!image.hasAlpha&&image.icc.empty()&&!image.resolution,"capture document metadata");
        require(image.buffer.pixels[0]==161&&image.buffer.pixels[1]==84&&image.buffer.pixels[2]==27&&image.buffer.pixels[3]==255,"capture document pixels");
        require(IsWindowVisible(frame)&&IsWindowEnabled(frame),"MainFrame not restored after capture success");
        cmd(900);document(DesktopWorkflowTestAccess::doc(*app));passed=true;KillTimer(nullptr,timer);DestroyWindow(frame);break;
    }
    default:throw std::runtime_error("desktop workflow timeout");
    }}catch(const std::exception& e){fprintf(stderr,"desktop workflow stage %d: %s\n",stage,e.what());KillTimer(nullptr,timer);PostQuitMessage(1);}
}
}
int wmain(int argc,wchar_t** argv){
    if((argc!=3&&argc!=4)||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    path=std::filesystem::temp_directory_path()/std::format(L"desktop-workflow-{}.png",GetCurrentProcessId());
    struct Cleanup{~Cleanup(){DeleteFileW(path.c_str());if(fixture)DestroyWindow(fixture);}}cleanup;
    try{
        if(argc==4){qa=argv[3];std::filesystem::create_directories(qa);}
        const int depth=_wtoi(argv[1]);const bool alpha=_wtoi(argv[2])!=0;
        original.emplace(PngImage{ImageBuffer(129,97,depth),alpha,{}});original->resolution=ImageResolution{300,150};
        for(size_t i=0;i<original->buffer.pixels.size();++i)original->buffer.pixels[i]=std::uint8_t(i*71+13);
        if(!alpha)for(int y=0;y<97;++y)for(int x=0;x<129;++x){unsigned maximum=depth==16?65535:255;std::memcpy(original->buffer.row(y)+x*original->buffer.pixelBytes()+3*depth/8,&maximum,depth/8);}
        wchar_t root[MAX_PATH]{};GetWindowsDirectoryW(root,MAX_PATH);std::ifstream profile(std::filesystem::path(root)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);original->icc.assign(std::istreambuf_iterator<char>(profile),{});require(original->icc.size()>128,"fixture ICC");
        WicImageIO io;io.save(path,*original);*original=io.load(path);
        WNDCLASSW wc{};wc.lpfnWndProc=fixtureProc;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"Aldibas.WorkflowFixture";RegisterClassW(&wc);
        MONITORINFO monitor{sizeof(monitor)};GetMonitorInfoW(MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY),&monitor);
        fixture=CreateWindowExW(WS_EX_TOPMOST,wc.lpszClassName,L"Capture workflow fixture",WS_OVERLAPPEDWINDOW,monitor.rcWork.left+80,monitor.rcWork.top+100,240,200,nullptr,nullptr,wc.hInstance,nullptr);require(fixture!=nullptr,"fixture window");
        BOOL disabled=TRUE;DwmSetWindowAttribute(fixture,DWMWA_TRANSITIONS_FORCEDISABLED,&disabled,sizeof(disabled));ShowWindow(fixture,SW_SHOWNOACTIVATE);UpdateWindow(fixture);DwmFlush();
        MainFrame main;app=&main;SetTimer(nullptr,0,70,drive);auto result=main.run(GetModuleHandleW(nullptr),SW_SHOWNORMAL,path.c_str());CoUninitialize();return passed?result:1;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}
}
