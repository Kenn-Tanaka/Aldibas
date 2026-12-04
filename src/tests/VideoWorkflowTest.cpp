#include "io/AnimatedGifExport.h"
#include "io/VideoReader.h"
#include "core/BackgroundJob.h"
#include "ui/MainFrame.h"
#include "ui/VideoDialog.h"
#include <windows.h>
#include <objbase.h>
#include <commctrl.h>
#include <array>
#include <cstdio>
#include <fstream>

using namespace aldibas;
namespace {
void require(bool condition,const char* message) {
    if(!condition) throw std::runtime_error(message);
}
void makeGif(const std::filesystem::path& path) {
    // Transparent 2x1 canvas, then a red and a green one-pixel patch, with restore to previous.
    constexpr unsigned char gif[]{
        'G','I','F','8','9','a',2,0,1,0,0x81,0,0, 0,0,0,255,0,0,0,255,0,0,0,0,
        0x21,0xf9,4,0x0d,5,0,0,0, 0x2c,0,0,0,0,1,0,1,0,0, 2,2,0x4c,0x01,0,
        0x21,0xf9,4,0x05,10,0,0,0, 0x2c,1,0,0,0,1,0,1,0,0, 2,2,0x54,0x01,0, 0x3b
    };
    std::ofstream out(path,std::ios::binary);
    out.write(reinterpret_cast<const char*>(gif),sizeof(gif));
    require(bool(out),"GIF fixture could not be written");
}
struct DialogTest {
    HWND owner{};
    const PngImage* displayed{};
    bool stepped{},timedOut{};
    int ticks{};
};
DialogTest* dialogTest{};
void CALLBACK driveDialog(HWND,UINT,UINT_PTR,DWORD) {
    auto& test=*dialogTest;
    const auto dlg=GetLastActivePopup(test.owner);
    if(dlg==test.owner || !GetDlgItem(dlg,102)) return;
    if(++test.ticks>150) {
        test.timedOut=true;
        SendMessageW(dlg,WM_COMMAND,IDCANCEL,0);
        return;
    }
    if(!test.displayed || !IsWindowEnabled(GetDlgItem(dlg,IDOK))) return;
    if(!test.stepped) {
        test.stepped=true;
        SendMessageW(dlg,WM_COMMAND,102,0);
    } else SendMessageW(dlg,WM_COMMAND,IDOK,0);
}
void checkDialog(const std::filesystem::path& input,const PngImage& expected) {
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_BAR_CLASSES};
    require(InitCommonControlsEx(&controls)!=FALSE,"video controls could not be initialized");
    DialogTest test;
    test.owner=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,50,50,400,300,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    require(test.owner!=nullptr,"video test window");
    dialogTest=&test;
    const auto timer=SetTimer(nullptr,0,20,driveDialog);
    require(timer!=0,"video test timer");
    const auto captured=editVideo(test.owner,test.owner,input,[&](const PngImage* image){test.displayed=image;});
    KillTimer(nullptr,timer);
    DestroyWindow(test.owner);
    dialogTest=nullptr;
    require(!test.timedOut && test.stepped && captured && captured->buffer.pixels==expected.buffer.pixels,
        "video dialog did not capture the displayed next frame");
}
struct MenuTest {
    HWND frame{},picker{};
    bool invoked{},opened{};
    int ticks{};
};
MenuTest* menuTest{};
BOOL CALLBACK findVideoWindows(HWND hwnd,LPARAM data) {
    auto& test=*reinterpret_cast<MenuTest*>(data);
    wchar_t name[80]{};
    GetClassNameW(hwnd,name,_countof(name));
    if(std::wstring_view(name)==L"Aldibas.Frame") test.frame=hwnd;
    else if(std::wstring_view(name)==L"#32770" && IsWindowVisible(hwnd)) {
        GetWindowTextW(hwnd,name,_countof(name));
        if(std::wstring_view(name)==L"動画ファイルを開く") test.picker=hwnd;
    }
    return TRUE;
}
void CALLBACK driveMenu(HWND,UINT,UINT_PTR timer,DWORD) {
    auto& test=*menuTest;
    test.picker=nullptr;
    EnumThreadWindows(GetCurrentThreadId(),findVideoWindows,reinterpret_cast<LPARAM>(&test));
    if(test.opened && !test.picker && IsWindowEnabled(test.frame)) {
        KillTimer(nullptr,timer);
        DestroyWindow(test.frame);
        return;
    }
    if(++test.ticks>150) {
        KillTimer(nullptr,timer);
        test.opened=false;
        if(test.picker) SendMessageW(test.picker,WM_COMMAND,IDCANCEL,0);
        if(test.frame) DestroyWindow(test.frame);
        else PostQuitMessage(1);
        return;
    }
    if(test.picker) {
        test.opened=true;
        PostMessageW(test.picker,WM_COMMAND,IDCANCEL,0);
        return;
    }
    if(!test.frame || test.invoked) return;
    const auto fileMenu=GetSubMenu(GetMenu(test.frame),0);
    for(int index=0;index<GetMenuItemCount(fileMenu);++index) {
        wchar_t label[80]{};
        GetMenuStringW(fileMenu,index,label,_countof(label),MF_BYPOSITION);
        if(std::wstring_view(label)!=L"動画から画像を取り込む…") continue;
        const auto id=GetMenuItemID(fileMenu,index);
        if(GetMenuState(fileMenu,index,MF_BYPOSITION)&MF_GRAYED) break;
        test.invoked=true;
        PostMessageW(test.frame,WM_COMMAND,id,0);
        return;
    }
}
void checkMenu() {
    MenuTest test;
    menuTest=&test;
    require(SetTimer(nullptr,0,25,driveMenu)!=0,"video menu test timer");
    MainFrame frame;
    const int exitCode=frame.run(GetModuleHandleW(nullptr),SW_HIDE,nullptr);
    menuTest=nullptr;
    require(exitCode==0 && test.invoked && test.opened,"File menu did not open the video file picker");
}
void checkGif(const std::filesystem::path& folder) {
    const auto input=folder/L"input.gif",output=folder/L"output.gif";
    makeGif(input);
    auto reader=openVideo(input);
    require(reader->duration()==1500000,"GIF duration");
    const auto first=reader->next({}), second=reader->next({});
    require(first && second && first->duration==500000 && second->time==500000,"GIF frame times");
    require(first->image.buffer.pixels==std::vector<uint8_t>({0,0,255,255,0,0,0,0}),"GIF first partial frame");
    require(second->image.buffer.pixels==std::vector<uint8_t>({0,0,0,0,0,255,0,255}),"GIF restore to previous");
    checkDialog(input,second->image);
    const auto seek=readVideoAt(*reader,200000);
    require(seek && seek->time==0,"GIF backward seek");
    const AnimatedGifOptions options{0,1500000,2,20,4,0,true};
    exportAnimatedGif(input,output,options);
    auto converted=openVideo(output);
    require(converted->duration()==reader->duration(),"GIF output duration");
    require(!converted->repeats(),"GIF infinite loop metadata");
    const auto red=converted->next({}), green=converted->next({}), greenAgain=converted->next({});
    require(red && green && greenAgain && !converted->next({}),"GIF output frame count");
    require(red->image.buffer.pixels==first->image.buffer.pixels &&
        green->image.buffer.pixels==second->image.buffer.pixels &&
        greenAgain->image.buffer.pixels==second->image.buffer.pixels,"GIF output colors or transparency");
    converted.reset();
    std::ifstream stream(output,std::ios::binary);
    const std::string encoded{std::istreambuf_iterator<char>(stream),{}};
    require(encoded.find("NETSCAPE2.0")!=std::string::npos,"GIF loop block missing");
    stream.close();
    bool sameFile=false;
    try { exportAnimatedGif(input,input,options); } catch(const std::invalid_argument&) { sameFile=true; }
    require(sameFile,"GIF input could be overwritten");
    std::stop_source stop;
    bool cancelled=false;
    try {
        exportAnimatedGif(input,output,options,[&](int done,int total){if(done>total/2) stop.request_stop();},stop.get_token());
    } catch(const OperationCancelled&) { cancelled=true; }
    std::ifstream after(output,std::ios::binary);
    require(cancelled && std::string(std::istreambuf_iterator<char>(after),{})==encoded,"cancellation changed existing GIF");
}
void checkMp4(const std::filesystem::path& input,const std::filesystem::path& folder) {
    auto reader=openVideo(input);
    const auto first=reader->next({}), second=reader->next({});
    require(first && second && second->time>first->time,"MP4 ordered decoding");
    require(first->image.buffer.pixels!=second->image.buffer.pixels,"MP4 identical first frames");
    const auto seek=readVideoAt(*reader,reader->duration()/2);
    require(seek && seek->time>second->time,"MP4 seek");
    const auto output=folder/L"mp4-preview.gif";
    const int64_t length=std::min<int64_t>(reader->duration(),VideoSecond);
    exportAnimatedGif(input,output,{0,length,160,10,32,50,true});
    auto gif=openVideo(output);
    const auto frame=gif->next({});
    require(frame && frame->image.buffer.width==160 && gif->duration()==length,"MP4 to GIF dimensions or duration");
    std::printf("MP4 %dx%d; test GIF %dx%d, %.2f s\n",first->image.buffer.width,first->image.buffer.height,
        frame->image.buffer.width,frame->image.buffer.height,double(gif->duration())/VideoSecond);
}
}
int wmain(int argc,wchar_t** argv) {
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    const auto folder=std::filesystem::temp_directory_path()/(L"aldibas-video-"+std::to_wstring(GetCurrentProcessId()));
    int result=1;
    bool ownsFolder=false;
    try {
        ownsFolder=std::filesystem::create_directory(folder);
        require(ownsFolder,"test folder already exists");
        checkGif(folder);
        checkMenu();
        for(int i=1;i<argc;++i) checkMp4(argv[i],folder);
        result=0;
    } catch(const std::exception& error) { std::fprintf(stderr,"%s\n",error.what()); }
    std::error_code ec;
    if(ownsFolder) std::filesystem::remove_all(folder,ec);
    CoUninitialize();
    return result;
}
