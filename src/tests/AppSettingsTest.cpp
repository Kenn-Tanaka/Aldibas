#include "ui/MainFrame.h"
#include "ui/ScreenCapture.h"
#include <dwmapi.h>
#include <commctrl.h>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
namespace aldibas {struct SettingsWorkflowTestAccess {
    static const AppSettings& settings(const MainFrame& a){return a.settings_;}
    static AppSettings session(const MainFrame& a){return a.sessionSettings();}
    static bool writable(const MainFrame& a){return a.settingsWritable_;}
    static const ImageDocument& doc(const MainFrame& a){return *a.document_;}
    static void seed(MainFrame& a){PngImage image{ImageBuffer(9,7,16),true,{}};image.sourcePngIndexed=true;image.resolution=ImageResolution{300,150};
        std::fill(image.buffer.pixels.begin(),image.buffer.pixels.end(),std::uint8_t{127});
        ImageDocument d(std::move(image),L"source.png",size_t(a.historyMiB_)<<20);d.transform(Transform::FlipH);d.undo();a.addDocument(std::move(d));a.document_->jpegOptions.quality=81;a.document_->webpOptions.quality=37;}
    static void add(MainFrame& a){a.addDocument(ImageDocument::create(5,4,8,false,size_t(a.historyMiB_)<<20));}
};}
using namespace aldibas;
namespace {
void require(bool v,const char* text){if(!v)throw std::runtime_error(text);}
std::string bytes(const std::filesystem::path& p){std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
void write(const std::filesystem::path& p,const std::string& s){std::ofstream f(p,std::ios::binary);f<<s;}
AppSettings preset(){AppSettings s;s.save.jpeg.quality=77;s.save.jpeg.sampling=0;s.save.jpeg.progressive=true;s.save.webp.quality=29;s.save.webp.method=6;s.save.webp.lossless=true;s.save.tiffCompression=2;s.save.indexed.interlaced=true;s.save.indexed.dither=1;s.save.indexed.transparency=false;
    s.historyMiB=128;s.grid={true,32,48,{17,77,141},73};s.toolbar=false;s.status=false;s.colors.foreground.rgb={12345,22222,33333};s.brush={7,45,true,true,23};s.fillTolerance=40;return s;}
void core(const std::filesystem::path& folder){
    const auto path=folder/L"設定.ini",other=folder/L"roundtrip.ini";auto expected=preset();
    require(loadAppSettings(path).save.jpeg.quality==90,"missing defaults");saveAppSettings(path,expected);
    auto actual=loadAppSettings(path);require(actual.save.jpeg.quality==77&&actual.save.jpeg.sampling==0&&actual.save.jpeg.progressive&&actual.save.webp.quality==29&&actual.save.webp.lossless&&actual.save.webp.method==6&&actual.save.tiffCompression==2&&actual.save.indexed.interlaced&&actual.save.indexed.dither==1&&!actual.save.indexed.transparency,"save defaults roundtrip");
    require(actual.colors==expected.colors&&actual.grid==expected.grid&&actual.brush.width==7&&actual.brush.density==23&&actual.brush.square&&actual.brush.accumulate&&actual.historyMiB==128&&!actual.toolbar&&!actual.status&&actual.fillTolerance==40,"session roundtrip");
    saveAppSettings(other,actual);require(bytes(path)==bytes(other),"serialization roundtrip");
    const auto original=bytes(path);auto lock=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);require(lock!=INVALID_HANDLE_VALUE,"config lock");
    bool failed{};try{saveAppSettings(path,AppSettings{});}catch(const std::exception&){failed=true;}CloseHandle(lock);
    require(failed&&bytes(path)==original,"atomic save protection");require(std::distance(std::filesystem::directory_iterator(folder),std::filesystem::directory_iterator{})==2,"temporary settings leaked");
    for(const auto& data:{std::string("version=5\n"),std::string("version=1\njpeg.quality=101\n"),std::string("version=1\njpeg.quality=70\njpeg.quality=60\n"),std::string("version=1\nfuture.key=1\n"),std::string("version=1\nview.toolbar=2\n"),std::string("version=1\njpeg.quality=90junk\n"),std::string(65537,'x')}) {
        write(path,data);bool rejected{};try{loadAppSettings(path);}catch(const std::exception&){rejected=true;}require(rejected&&bytes(path)==data,"invalid settings accepted or overwritten");
    }
    write(path,"\xEF\xBB\xBFversion=1\r\njpeg.quality=65\r\n");auto partial=loadAppSettings(path);require(partial.save.jpeg.quality==65&&partial.save.webp.quality==90,"BOM/CRLF/missing fields");
    saveAppSettings(path,expected);expected.save.jpeg.quality=0;failed=false;try{saveAppSettings(path,expected);}catch(const std::exception&){failed=true;}require(failed&&loadAppSettings(path).save.jpeg.quality==77,"invalid write destroyed config");
    auto doc=ImageDocument::create(2,2,16,true);doc.indexedOptions.png8=true;applySaveDefaults(doc,actual.save);require(doc.indexedOptions.png8&&doc.jpegOptions.quality==77,"PNG-8 hint overwritten");
    puts("Settings validation, Unicode path, defaults, roundtrip and atomic failure passed.");
}
MainFrame* app{};HWND frame{};int stage{};bool passed{},reading{},invalidMode{};std::filesystem::path path,qa;std::string original;
BOOL CALLBACK find(HWND h,LPARAM){wchar_t c[80]{};GetClassNameW(h,c,80);if(wcscmp(c,L"Aldibas.Frame")==0)frame=h;return TRUE;}
void unchanged(bool redo=true){const auto& d=SettingsWorkflowTestAccess::doc(*app);require(d.jpegOptions.quality==81&&d.webpOptions.quality==37&&d.indexedOptions.png8&&d.canRedo()==redo&&!d.dirty()&&d.image().resolution==ImageResolution{300,150},"common defaults changed existing document");}
void setControls(HWND h){SetDlgItemInt(h,100,73,FALSE);SendDlgItemMessageW(h,101,CB_SETCURSEL,1,0);CheckDlgButton(h,102,BST_UNCHECKED);
    for(int i=0;i<3;++i)SetDlgItemInt(h,103+i,12+22*i,FALSE);SetDlgItemInt(h,110,19,FALSE);CheckDlgButton(h,111,BST_UNCHECKED);SendDlgItemMessageW(h,112,CB_SETCURSEL,2,0);SendDlgItemMessageW(h,120,CB_SETCURSEL,0,0);CheckDlgButton(h,121,BST_UNCHECKED);CheckDlgButton(h,122,BST_CHECKED);SendDlgItemMessageW(h,123,CB_SETCURSEL,0,0);SendMessageW(h,WM_COMMAND,MAKEWPARAM(123,CBN_SELCHANGE),0);}
void screenshot(HWND h){if(qa.empty())return;BOOL disabled=TRUE;DwmSetWindowAttribute(h,DWMWA_TRANSITIONS_FORCEDISABLED,&disabled,sizeof(disabled));SetWindowPos(h,HWND_TOPMOST,300,200,0,0,SWP_NOSIZE|SWP_SHOWWINDOW);RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);DwmFlush();WicImageIO io;io.save(qa/L"save-defaults.bmp",captureScreen(captureBounds(h,CaptureMode::Window)));}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){
    EnumThreadWindows(GetCurrentThreadId(),find,0);if(!frame)return;auto cmd=[&](int id){SendMessageW(frame,WM_COMMAND,id,0);};auto popup=GetLastActivePopup(frame);
    try{
        if(invalidMode){
            if(stage++==0){if(popup==frame){--stage;return;}require(!SettingsWorkflowTestAccess::writable(*app),"invalid config writable");SendMessageW(popup,WM_CLOSE,0,0);}
            else{require(SettingsWorkflowTestAccess::settings(*app).save.jpeg.quality==90&&bytes(path)==original,"invalid startup recovery");passed=true;KillTimer(nullptr,timer);PostMessageW(frame,WM_CLOSE,0,0);}return;
        }
        if(reading){const auto s=SettingsWorkflowTestAccess::session(*app);require(s.save.jpeg.quality==73&&s.save.jpeg.sampling==1&&!s.save.jpeg.progressive&&s.save.jpeg.background==std::array<std::uint8_t,3>{12,34,56}&&s.save.webp.quality==19&&s.save.webp.method==2&&!s.save.webp.lossless&&s.save.tiffCompression==0&&!s.save.indexed.interlaced&&s.save.indexed.transparency&&s.save.indexed.dither==0,"restarted save defaults");require(s.toolbar&&s.status&&!s.grid.enabled&&s.overlays.pixelGrid&&s.colors.foreground.rgb==std::array<std::uint16_t,3>{65535,65535,65535}&&s.colors.background.rgb==std::array<std::uint16_t,3>{12345,22222,33333}&&s.brush.width==7&&s.brush.density==23&&s.historyMiB==96&&s.fillTolerance==40,"restarted session");SettingsWorkflowTestAccess::add(*app);require(SettingsWorkflowTestAccess::doc(*app).jpegOptions.quality==73&&!SettingsWorkflowTestAccess::doc(*app).indexedOptions.png8,"restarted new document");passed=true;KillTimer(nullptr,timer);DestroyWindow(frame);return;}
        switch(stage++){
        case 0:{auto s=SettingsWorkflowTestAccess::session(*app);require(s.save.jpeg.quality==77&&s.grid.enabled&&s.grid.spacingX==32&&!s.toolbar&&!s.status&&s.brush.width==7&&s.colors.foreground.rgb[0]==12345&&s.historyMiB==128,"startup settings");SettingsWorkflowTestAccess::seed(*app);original=bytes(path);cmd(186);break;}
        case 1:require(popup!=frame&&GetDlgItemInt(popup,100,nullptr,FALSE)==77,"common settings dialog");SendMessageW(popup,WM_COMMAND,202,0);require(GetDlgItemInt(popup,100,nullptr,FALSE)==90&&GetDlgItemInt(popup,103,nullptr,FALSE)==255,"factory reset");SetDlgItemInt(popup,100,0,FALSE);require(!IsWindowEnabled(GetDlgItem(popup,IDOK)),"invalid input accepted");SendMessageW(popup,WM_COMMAND,IDOK,0);require(IsWindow(popup),"invalid dialog closed");SendDlgItemMessageW(popup,201,TBM_SETPOS,TRUE,75);SendMessageW(popup,WM_HSCROLL,TB_THUMBPOSITION,reinterpret_cast<LPARAM>(GetDlgItem(popup,201)));require(GetDlgItemInt(popup,100,nullptr,FALSE)==75,"slider numeric sync");setControls(popup);screenshot(popup);cmd(199);unchanged();SendMessageW(popup,WM_COMMAND,IDCANCEL,0);break;
        case 2:require(bytes(path)==original&&SettingsWorkflowTestAccess::settings(*app).save.jpeg.quality==77,"cancel changed settings");unchanged();cmd(186);break;
        case 3:setControls(popup);require(SendDlgItemMessageW(popup,201,TBM_GETPOS,0,0)==73,"numeric slider sync");SendMessageW(popup,WM_COMMAND,IDOK,0);break;
        case 4:require(loadAppSettings(path).save.jpeg.quality==73,"apply not persisted");unchanged();cmd(199);unchanged(false);SettingsWorkflowTestAccess::add(*app);require(SettingsWorkflowTestAccess::doc(*app).jpegOptions.quality==73&&!SettingsWorkflowTestAccess::doc(*app).indexedOptions.png8,"new defaults not applied");cmd(180);cmd(181);cmd(924);cmd(172);cmd(916);cmd(185);break;
        case 5:require(popup!=frame,"history dialog");SetDlgItemInt(popup,101,96,FALSE);SendMessageW(popup,WM_COMMAND,IDOK,0);break;
        case 6:passed=true;PostMessageW(frame,WM_CLOSE,0,0);break;
        default:--stage;require(popup!=frame&&GetDlgItem(popup,IDNO),"close confirmation");SendMessageW(popup,WM_COMMAND,IDNO,0);break;
        }
    }catch(const std::exception& e){fprintf(stderr,"settings workflow stage %d: %s\n",stage,e.what());KillTimer(nullptr,timer);PostQuitMessage(1);passed=false;}
}
}
int wmain(int argc,wchar_t** argv){
    if(argc<2||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    try{
        if(std::wstring(argv[1])==L"--core"){
            const auto folder=std::filesystem::temp_directory_path()/std::format(L"app-settings-{}",GetCurrentProcessId());std::filesystem::create_directories(folder);
            struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove_all(p,e);}} cleanup{folder};core(folder);CoUninitialize();return 0;
        }
        if(argc<3)return 2;path=argv[2];reading=std::wstring(argv[1])==L"--read";invalidMode=std::wstring(argv[1])==L"--invalid";
        if(invalidMode){write(path,"version=5\njpeg.quality=55\n");original=bytes(path);}else if(!reading)saveAppSettings(path,preset());if(argc==4){qa=argv[3];std::filesystem::create_directories(qa);}
        MainFrame main(path);app=&main;SetTimer(nullptr,0,80,drive);const auto result=main.run(GetModuleHandleW(nullptr),SW_HIDE,nullptr);if(invalidMode)require(bytes(path)==original,"invalid settings overwritten at exit");CoUninitialize();return passed?result:1;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}
}
