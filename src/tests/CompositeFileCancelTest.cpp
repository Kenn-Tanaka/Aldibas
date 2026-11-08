#include "ui/MainFrame.h"
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
namespace aldibas {struct TabTestAccess {static ImageDocument& doc(MainFrame& a){return *a.document_;}};}
using namespace aldibas;
namespace {
MainFrame* app{};HWND frame{},popup{};int phase{},ticks{},depth{};bool alpha{},passed{};
std::filesystem::path path;std::optional<PngImage> original;std::vector<unsigned char> originalFile;
void require(bool value,const char* msg){if(!value)throw std::runtime_error(msg);}
std::vector<unsigned char> bytes(){std::ifstream f(path,std::ios::binary);require(bool(f),"read fixture");return {std::istreambuf_iterator<char>(f),{}};}
BOOL CALLBACK find(HWND h,LPARAM){wchar_t n[64]{};GetClassNameW(h,n,64);if(!wcscmp(n,L"Aldibas.Frame"))frame=h;if(!wcscmp(n,L"#32770")&&IsWindowVisible(h)&&IsWindowEnabled(h))popup=h;return TRUE;}
bool hasFilenameEdit(HWND h){bool found=false;EnumChildWindows(h,[](HWND c,LPARAM p)->BOOL{wchar_t n[32]{};GetClassNameW(c,n,32);if((GetDlgCtrlID(c)==1001||GetDlgCtrlID(c)==1148)&&!wcscmp(n,L"Edit")&&IsWindowVisible(c))*reinterpret_cast<bool*>(p)=true;return TRUE;},reinterpret_cast<LPARAM>(&found));return found;}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){popup=nullptr;EnumThreadWindows(GetCurrentThreadId(),find,0);if(!frame)return;
 try{require(++ticks<200,"workflow timeout");auto h=popup?popup:GetLastActivePopup(frame);auto& d=TabTestAccess::doc(*app);
 switch(phase){
 case 0:d.transform(Transform::FlipH);d.undo();original=d.image();phase=1;PostMessageW(frame,WM_COMMAND,803,0);break;
 case 1:if(h==frame||!GetDlgItem(h,111))return;require(!IsWindowEnabled(GetDlgItem(h,IDOK)),"empty source accepted");phase=2;PostMessageW(h,WM_COMMAND,111,0);break;
 case 2:if(!h||GetDlgItem(h,111)||!GetDlgItem(h,IDOK)||!hasFilenameEdit(h))return;phase=3;SendMessageW(h,WM_COMMAND,IDCANCEL,0);break;
 case 3:if(!GetDlgItem(h,111))return;require(!IsWindowEnabled(GetDlgItem(h,IDOK)),"cancel selected source");require(d.image().buffer.pixels==original->buffer.pixels&&d.image().icc==original->icc&&d.canRedo()&&!d.canUndo()&&bytes()==originalFile,"file cancel changed destination/history");phase=4;SendMessageW(h,WM_COMMAND,IDCANCEL,0);break;
 case 4:if(h!=frame)return;require(d.image().buffer.pixels==original->buffer.pixels&&d.image().icc==original->icc&&d.canRedo()&&!d.canUndo()&&bytes()==originalFile,"composite cancel changed destination/history");require(d.redo()&&d.undo()&&d.image().buffer.pixels==original->buffer.pixels,"history damaged");passed=true;KillTimer(nullptr,timer);DestroyWindow(frame);break;
 }
 }catch(const std::exception& e){std::fprintf(stderr,"composite file cancel phase %d: %s\n",phase,e.what());KillTimer(nullptr,timer);if(popup)PostMessageW(popup,WM_CLOSE,0,0);PostQuitMessage(1);}}
}
int wmain(int argc,wchar_t** argv){if(argc!=3||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;depth=_wtoi(argv[1]);alpha=_wtoi(argv[2])!=0;int result=1;
 path=std::filesystem::temp_directory_path()/std::format(L"aldibas-composite-file-cancel-{}.png",GetCurrentProcessId());
 try{PngImage image{ImageBuffer(9,9,depth),alpha,{}};const unsigned max=depth==16?65535:255;
 for(int y=0;y<9;++y)for(int x=0;x<9;++x)for(int c=0;c<4;++c){unsigned v=c==3?(!alpha?max:unsigned((x+y)%3)*max/2):unsigned(x*123+y*37+c*71)%max;std::memcpy(image.buffer.row(y)+size_t(x)*image.buffer.pixelBytes()+c*depth/8,&v,depth/8);}
 WicImageIO io;io.save(path,image);originalFile=bytes();require(SetTimer(nullptr,0,100,drive)!=0,"timer");{MainFrame instance;app=&instance;result=instance.run(GetModuleHandleW(nullptr),SW_HIDE,path.c_str());}
 }catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());}DeleteFileW(path.c_str());CoUninitialize();return passed?result:1;}
