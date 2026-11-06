#include "ui/MainFrame.h"
#include <cstdio>
#include <cmath>
#include <format>
#include <fstream>
#include <cstring>
namespace aldibas {struct WindowDisplayTestAccess {
 static View view(const MainFrame& a){return a.view_;}
 static const ImageDocument& doc(const MainFrame& a){return *a.document_;}
 static void select(MainFrame& a){a.setSelection({{2,3,20,25},true});}
 static SelectionMask selection(const MainFrame& a){return a.selectionMask();}
};}
using namespace aldibas;
namespace {
MainFrame* app{};HWND frame{};int stage{};bool passed{};BYTE keysBefore[256]{};
std::filesystem::path path;std::optional<PngImage> image;RECT placement{};View before{};D2D1_POINT_2F center{};
void require(bool v,const char* m){if(!v)throw std::runtime_error(m);}
BOOL CALLBACK find(HWND h,LPARAM){wchar_t c[80]{};GetClassNameW(h,c,80);if(wcscmp(c,L"Aldibas.Frame")==0)frame=h;return TRUE;}
void key(HWND h,WORD k,bool shift=false){BYTE keys[256]{};keys[VK_SHIFT]=shift?0x80:0;SetKeyboardState(keys);PostMessageW(h,WM_KEYDOWN,k,1);}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){
 EnumThreadWindows(GetCurrentThreadId(),find,0);if(!frame)return;
 auto canvas=FindWindowExW(frame,nullptr,L"Aldibas.Canvas",nullptr);
 auto status=FindWindowExW(frame,nullptr,L"STATIC",nullptr);
 auto command=[&](int id){SendMessageW(frame,WM_COMMAND,id,0);};
 auto checked=[&](int id){return (GetMenuState(GetMenu(frame),id,MF_BYCOMMAND)&MF_CHECKED)!=0;};
 auto visible=[](HWND h){return (GetWindowLongPtrW(h,GWL_STYLE)&WS_VISIBLE)!=0;};
 try{switch(stage++){
 case 0:
 require(checked(180)&&checked(181)&&!checked(178),"defaults");
 command(130);command(116);WindowDisplayTestAccess::select(*app);command(934);
 before=WindowDisplayTestAccess::view(*app);{RECT r{};GetClientRect(canvas,&r);center={r.right/2.f,r.bottom/2.f};}
 key(canvas,VK_F9);break;
 case 1:{
 require(!checked(180)&&!visible(GetDlgItem(frame,103)),"F9 toolbar");
 RECT r{};GetClientRect(canvas,&r);auto view=WindowDisplayTestAccess::view(*app);
 require(std::abs((r.right/2.f-view.x)/view.scale-(center.x-before.x)/before.scale)<.001&&std::abs((r.bottom/2.f-view.y)/view.scale-(center.y-before.y)/before.scale)<.001,"bar changed centre");
 key(canvas,VK_F8);break;}
 case 2:
 require(!checked(181)&&!visible(status),"F8 status");GetWindowRect(frame,&placement);key(canvas,VK_F9,true);break;
 case 3:{
 require(checked(178)&&!checked(180)&&!checked(181),"full screen checks");
 MONITORINFO monitor{sizeof(monitor)};GetMonitorInfoW(MonitorFromWindow(frame,MONITOR_DEFAULTTONEAREST),&monitor);RECT r{};GetWindowRect(frame,&r);
 require(EqualRect(&r,&monitor.rcMonitor)&&!(GetWindowLongPtrW(frame,GWL_STYLE)&WS_CAPTION),"monitor coverage");
 key(canvas,VK_F9,true);break;}
 case 4:{
 RECT r{};GetWindowRect(frame,&r);require(!checked(178)&&EqualRect(&r,&placement)&&(GetWindowLongPtrW(frame,GWL_STYLE)&WS_CAPTION),"window restore");
 command(180);command(181);require(visible(status)&&visible(GetDlgItem(frame,103)),"bar restore");
 require(sameSelection(WindowDisplayTestAccess::selection(*app),SelectionMask{{2,3,20,25},true}),"selection changed");
 const auto& doc=WindowDisplayTestAccess::doc(*app);require(!doc.dirty()&&!doc.canUndo()&&doc.canRedo()&&doc.image().buffer.pixels==image->buffer.pixels&&doc.image().icc==image->icc,"display changed document/history");
 command(105);{WicImageIO io;auto saved=io.load(path);require(saved.buffer.pixels==image->buffer.pixels&&saved.icc==image->icc&&saved.hasAlpha==image->hasAlpha,"saved image");}
 ShowWindow(frame,SW_MAXIMIZE);command(178);command(178);require(IsZoomed(frame),"maximized restore");
 passed=true;KillTimer(nullptr,timer);DestroyWindow(frame);break;}
 default:throw std::runtime_error("timeout");
 }}catch(const std::exception& ex){fprintf(stderr,"display stage %d: %s\n",stage,ex.what());KillTimer(nullptr,timer);PostQuitMessage(1);}
}
}
int wmain(int argc,wchar_t** argv){
 if(argc!=3||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
 GetKeyboardState(keysBefore);int depth=_wtoi(argv[1]);bool alpha=_wtoi(argv[2])!=0;
 path=std::filesystem::temp_directory_path()/std::format(L"window-display-{}.png",GetCurrentProcessId());
 struct Cleanup{~Cleanup(){SetKeyboardState(keysBefore);DeleteFileW(path.c_str());}}cleanup;
 try{
 image.emplace(PngImage{ImageBuffer(129,97,depth),alpha,{}});
 for(size_t i=0;i<image->buffer.pixels.size();++i)image->buffer.pixels[i]=uint8_t(i*71+13);
 if(!alpha)for(int y=0;y<97;++y)for(int x=0;x<129;++x){unsigned maximum=depth==16?65535:255;std::memcpy(image->buffer.row(y)+x*image->buffer.pixelBytes()+3*depth/8,&maximum,depth/8);}
 wchar_t root[MAX_PATH]{};GetWindowsDirectoryW(root,MAX_PATH);std::ifstream profile(std::filesystem::path(root)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);image->icc.assign(std::istreambuf_iterator<char>(profile),{});require(image->icc.size()>128,"profile");
 WicImageIO io;io.save(path,*image);SetTimer(nullptr,0,100,drive);MainFrame main;app=&main;int result=main.run(GetModuleHandleW(nullptr),SW_HIDE,path.c_str());CoUninitialize();return passed?result:1;
 }catch(const std::exception& ex){fprintf(stderr,"%s\n",ex.what());CoUninitialize();return 1;}
}
