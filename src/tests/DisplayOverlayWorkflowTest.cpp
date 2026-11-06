#include "ui/MainFrame.h"
#include <windowsx.h>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>

using namespace aldibas;
namespace {
int stage{},depth{}; bool alpha{},success{};
HWND frame{},inspector{};
std::filesystem::path path;
std::optional<PngImage> original;
BYTE oldKeys[256]{};
void require(bool v,const char* message) {if(!v) throw std::runtime_error(message);}
BOOL CALLBACK find(HWND hwnd,LPARAM) {wchar_t name[80]{},title[80]{}; GetClassNameW(hwnd,name,80); GetWindowTextW(hwnd,title,80); if(wcscmp(name,L"Aldibas.Frame")==0) frame=hwnd; if(wcscmp(title,L"ピクセル情報")==0) inspector=hwnd; return TRUE;}
void key(HWND canvas,WORD value,bool shift=false,bool ctrl=false) {
    BYTE keys[256]{}; keys[VK_SHIFT]=shift?0x80:0; keys[VK_CONTROL]=ctrl?0x80:0;
    require(SetKeyboardState(keys)!=FALSE,"keyboard state"); PostMessageW(canvas,WM_KEYDOWN,value,1);
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD) {
    EnumThreadWindows(GetCurrentThreadId(),find,0); if(!frame) return;
    auto canvas=FindWindowExW(frame,nullptr,L"Aldibas.Canvas",nullptr);
    auto command=[&](int id){SendMessageW(frame,WM_COMMAND,id,0);};
    auto checked=[&](int id){return (GetMenuState(GetMenu(frame),id,MF_BYCOMMAND)&MF_CHECKED)!=0;};
    auto enabled=[&](int id){return (GetMenuState(GetMenu(frame),id,MF_BYCOMMAND)&MF_GRAYED)==0;};
    auto select=[&](bool ellipse) {
        command(141); command(ellipse?903:902);
        RECT r{}; GetClientRect(canvas,&r); const int left=(r.right-129)/2,top=(r.bottom-97)/2;
        SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(left+10,top+8)); SendMessageW(canvas,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(left+60,top+48)); SendMessageW(canvas,WM_LBUTTONUP,0,MAKELPARAM(left+60,top+48));
    };
    auto verify=[&]() {
        wchar_t title[256]{}; GetWindowTextW(frame,title,256); require(title[0]!=L'*',"display changed dirty state");
        require(!enabled(116) && enabled(117),"display changed history"); command(105);
        WicImageIO io; auto saved=io.load(path); require(saved.buffer.pixels==original->buffer.pixels && saved.icc==original->icc && saved.hasAlpha==alpha,"display mixed into output");
        ComPtr<IStream> stream; check(CreateStreamOnHGlobal(nullptr,TRUE,&stream),"stream"); io.encodePng(stream.Get(),saved);
        LARGE_INTEGER zero{}; check(stream->Seek(zero,STREAM_SEEK_SET,nullptr),"seek"); auto copy=io.decode(stream.Get());
        require(copy.buffer.pixels==original->buffer.pixels,"display mixed into clipboard PNG path");
        RedrawWindow(canvas,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW);
        wchar_t status[512]{}; GetWindowTextW(FindWindowExW(frame,nullptr,L"STATIC",nullptr),status,512);
        require(std::wstring_view(status).find(L"129 × 97")!=std::wstring_view::npos,"canvas reported a rendering error");
    };
    try {
        switch(stage++) {
        case 0:
            require(checked(171) && !checked(172) && !checked(168) && !checked(169),"initial overlay settings");
            command(130); command(116); select(false); key(canvas,VK_F5); break;
        case 1:
            require(!checked(171) && enabled(120),"F5 changed selection or failed to hide"); verify(); key(canvas,VK_F5); break;
        case 2:
            require(checked(171),"F5 restore"); command(172); require(checked(172),"pixel grid menu");
            for(int i=0;i<16;++i) command(142);
            key(canvas,'1',true); break;
        case 3:
            require(checked(168) && !checked(169) && !checked(158),"Shift+1 dispatch"); verify(); key(canvas,'2',true); break;
        case 4:
            require(checked(169) && !checked(168),"Shift+2 exclusivity"); verify();
            command(169); require(!checked(169) && checked(158),"mask toggle restores channel"); command(168); key(canvas,'1',false,true); break;
        case 5:
            require(checked(159) && !checked(168) && !checked(169),"Ctrl+1 did not exit mask display"); key(canvas,'2',true); break;
        case 6:
            require(checked(169) && !checked(159),"mask/channel checks"); command(169); require(checked(159),"previous component lost");
            select(true); command(168); verify(); command(175);
            {
                EnumThreadWindows(GetCurrentThreadId(),find,0); require(inspector!=nullptr,"pixel inspector");
                RECT r{}; GetClientRect(canvas,&r); SendMessageW(canvas,WM_MOUSEMOVE,0,MAKELPARAM((r.right-129)/2+1,(r.bottom-97)/2+1));
                auto sample=inspectPixel(*original,1,1);
                auto expected=std::format(L"R: {}    G: {}    B: {}",sample.rgba[0],sample.rgba[1],sample.rgba[2]);
                wchar_t text[512]{}; GetDlgItemTextW(inspector,103,text,512); require(std::wstring_view(text).starts_with(expected),"mask display changed F2 original pixels");
                GetDlgItemTextW(inspector,106,text,512); require(std::wstring_view(text).find(L"選択マスク")!=std::wstring_view::npos,"F2 mask display label");
            }
            command(175); command(141); break;
        case 7:
            command(122); require(!enabled(120) && checked(168),"clear selection changed display setting");
            command(169); command(924); verify(); key(canvas,'0',false,true); break;
        case 8:
            require(checked(158) && !checked(168) && !checked(169),"Ctrl+0 restore"); verify(); command(104); key(canvas,VK_F5); break;
        case 9:
            require(!checked(171) && checked(172) && enabled(168) && enabled(169),"settings without image"); key(canvas,'2',true); break;
        case 10:
            require(checked(169),"mask setting without image"); success=true; KillTimer(nullptr,timer); DestroyWindow(frame); break;
        default: throw std::runtime_error("overlay workflow timeout");
        }
    } catch(const std::exception& ex) {std::fprintf(stderr,"overlay stage %d: %s\n",stage,ex.what()); KillTimer(nullptr,timer); PostQuitMessage(1);}
}
}
int wmain(int argc,wchar_t** argv) {
    if(argc!=3 || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    depth=_wtoi(argv[1]); alpha=_wtoi(argv[2])!=0; GetKeyboardState(oldKeys);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    path=std::filesystem::temp_directory_path()/std::format(L"aldibas-overlays-{}.png",GetCurrentProcessId());
    struct Cleanup {~Cleanup(){SetKeyboardState(oldKeys); DeleteFileW(path.c_str());}} cleanup;
    try {
        original.emplace(PngImage{ImageBuffer(129,97,depth),alpha,{}});
        wchar_t root[MAX_PATH]{}; GetWindowsDirectoryW(root,MAX_PATH);
        std::ifstream profile(std::filesystem::path(root)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);
        original->icc.assign(std::istreambuf_iterator<char>(profile),{}); require(original->icc.size()>128,"ICC fixture");
        const unsigned maximum=depth==16?65535:255;
        for(int y=0;y<97;++y) for(int x=0;x<129;++x) for(int c=0;c<4;++c) {
            unsigned value=c==3?(alpha?unsigned((x+y)%3)*maximum/2:maximum):unsigned(x*71+y*13+c*97)%(maximum+1);
            std::memcpy(original->buffer.row(y)+size_t(x)*original->buffer.pixelBytes()+c*depth/8,&value,depth/8);
        }
        WicImageIO io; io.save(path,*original); require(SetTimer(nullptr,0,100,drive)!=0,"timer");
        MainFrame app; const auto result=app.run(GetModuleHandleW(nullptr),SW_HIDE,path.c_str()); CoUninitialize(); return success?result:1;
    } catch(const std::exception& ex) {std::fprintf(stderr,"%s\n",ex.what()); CoUninitialize(); return 1;}
}
