#include "ui/MainFrame.h"
#include "ui/IndexedSaveDialogInternal.h"
#include <cstdio>
#include <cstring>
#include <format>
namespace aldibas {struct TabTestAccess {static ImageDocument& doc(MainFrame& a){return *a.document_;}};}
using namespace aldibas;
namespace {MainFrame* app{};HWND frame{},dialog{};int phase{},ticks{},depth{};bool alpha{},passed{};std::filesystem::path path,outputDir;bool supplied{},gifMode{};std::optional<PngImage> original;
void require(bool v,const char* s){if(!v)throw std::runtime_error(s);}
BOOL CALLBACK find(HWND h,LPARAM){wchar_t name[64]{};GetClassNameW(h,name,64);if(!wcscmp(name,L"Aldibas.Frame"))frame=h;if(!wcscmp(name,L"#32770")&&IsWindowVisible(h)&&GetDlgItem(h,113))dialog=h;return TRUE;}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){dialog=nullptr;EnumThreadWindows(GetCurrentThreadId(),find,0);if(!frame)return;try{require(++ticks<300,"timeout");auto& d=TabTestAccess::doc(*app);switch(phase){
 case 0:original=d.image();phase=1;PostMessageW(frame,WM_COMMAND,926,0);break;
 case 1:if(!dialog)return;require(IsDlgButtonChecked(dialog,113)==BST_CHECKED&&!IsWindowEnabled(GetDlgItem(dialog,102)),"edit mode");if(gifMode){SendDlgItemMessageW(dialog,120,CB_SETCURSEL,1,0);SendMessageW(dialog,WM_COMMAND,MAKEWPARAM(120,CBN_SELCHANGE),0);}SetDlgItemInt(dialog,115,2,FALSE);SetDlgItemInt(dialog,117,0,FALSE);phase=2;break;
 case 2:{if(!dialog)return;auto s=reinterpret_cast<IndexedDialogState*>(GetWindowLongPtrW(dialog,DWLP_USER));if(!s||!s->decoded||s->ready!=s->generation||!IsWindowEnabled(GetDlgItem(dialog,IDOK)))return;if(supplied)WicImageIO{}.save(outputDir/L"preview.png",*s->decoded);phase=3;SendMessageW(dialog,WM_COMMAND,IDOK,0);break;}
 case 3:if(dialog)return;require(d.image().buffer.depth==depth&&d.image().icc==original->icc&&d.image().buffer.pixels!=original->buffer.pixels&&d.canUndo(),"edit not applied");if(supplied)WicImageIO{}.save(outputDir/L"edited.png",d.image());require(d.undo()&&d.image().buffer.pixels==original->buffer.pixels&&d.image().icc==original->icc,"undo failed");require(d.redo(),"redo failed");passed=true;KillTimer(nullptr,timer);DestroyWindow(frame);break;
 }}catch(const std::exception& e){std::fprintf(stderr,"palette edit phase %d: %s\n",phase,e.what());KillTimer(nullptr,timer);if(dialog)PostMessageW(dialog,WM_CLOSE,0,0);PostQuitMessage(1);}}
}
int wmain(int argc,wchar_t** argv){if((argc!=3&&argc!=6)||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;depth=_wtoi(argv[1]);alpha=_wtoi(argv[2])!=0;supplied=argc==6;gifMode=supplied?_wtoi(argv[5])!=0:alpha;path=supplied?std::filesystem::path(argv[3]):std::filesystem::temp_directory_path()/std::format(L"aldibas-palette-edit-{}.png",GetCurrentProcessId());if(supplied)outputDir=argv[4];int result=1;try{PngImage im{ImageBuffer(8,8,depth),alpha,{}};const unsigned max=depth==16?65535:255;for(int y=0;y<8;++y)for(int x=0;x<8;++x)for(int c=0;c<4;++c){unsigned value=c==3?(!alpha?max:(x==0?0:max)):(unsigned(x*29+y*61+c*37)%256)*(depth==16?257:1);std::memcpy(im.buffer.row(y)+size_t(x)*im.buffer.pixelBytes()+c*depth/8,&value,depth/8);}if(!supplied)WicImageIO{}.save(path,im);require(SetTimer(nullptr,0,100,drive)!=0,"timer");{MainFrame instance;app=&instance;result=instance.run(GetModuleHandleW(nullptr),SW_HIDE,path.c_str());}}catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());}if(!supplied)DeleteFileW(path.c_str());CoUninitialize();return passed?result:1;}
