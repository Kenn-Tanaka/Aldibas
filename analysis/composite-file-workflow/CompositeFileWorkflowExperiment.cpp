#include "ui/MainFrame.h"
#include <commctrl.h>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <clocale>
namespace aldibas {struct TabTestAccess {static ImageDocument& doc(MainFrame& a){return *a.document_;}};}
using namespace aldibas;
namespace {
MainFrame* app{}; HWND frame{},popup{}; int phase{},ticks{},depth{}; bool alpha{},passed{};
std::filesystem::path folder,target,first,second; std::optional<PngImage> original,expected;
std::vector<unsigned char> firstBytes,secondBytes,targetBytes;
void require(bool value,const char* msg){if(!value)throw std::runtime_error(msg);}
std::vector<unsigned char> bytes(const std::filesystem::path& p){std::ifstream f(p,std::ios::binary);require(bool(f),"read fixture");return {std::istreambuf_iterator<char>(f),{}};}
BOOL CALLBACK find(HWND h,LPARAM){wchar_t n[64]{};GetClassNameW(h,n,64);if(!wcscmp(n,L"Aldibas.Frame"))frame=h;if(!wcscmp(n,L"#32770")&&IsWindowVisible(h)&&IsWindowEnabled(h))popup=h;return TRUE;}
HWND filenameEdit(HWND h){HWND edit{};EnumChildWindows(h,[](HWND c,LPARAM p)->BOOL{wchar_t n[32]{};GetClassNameW(c,n,32);if((GetDlgCtrlID(c)==1001||GetDlgCtrlID(c)==1148)&&!wcscmp(n,L"Edit"))*reinterpret_cast<HWND*>(p)=c;return TRUE;},reinterpret_cast<LPARAM>(&edit));return edit;}
void pick(HWND h,const std::filesystem::path& path){HWND edit=filenameEdit(h);require(edit,"file name edit missing");SetWindowTextW(edit,path.c_str());SendMessageW(GetParent(edit),WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(edit),EN_CHANGE),reinterpret_cast<LPARAM>(edit));PostMessageW(h,WM_COMMAND,IDOK,0);}
void protect(){auto& d=TabTestAccess::doc(*app);require(d.image().buffer.pixels==original->buffer.pixels && d.image().icc==original->icc && d.canRedo() && !d.canUndo(),"destination/history changed");require(bytes(first)==firstBytes&&bytes(second)==secondBytes&&bytes(target)==targetBytes,"input file changed");}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){popup=nullptr;EnumThreadWindows(GetCurrentThreadId(),find,0);if(!frame)return;
 try{require(++ticks<65,"workflow timeout");auto h=popup?popup:GetLastActivePopup(frame);if(phase==5&&ticks==45)EnumThreadWindows(GetCurrentThreadId(),[](HWND w,LPARAM)->BOOL{if(!IsWindowVisible(w))return TRUE;wchar_t n[80]{},t[512]{};GetClassNameW(w,n,80);GetWindowTextW(w,t,512);std::fwprintf(stderr,L"WINDOW %ls | %ls | enabled %d\n",n,t,IsWindowEnabled(w));EnumChildWindows(w,[](HWND q,LPARAM)->BOOL{wchar_t c[80]{},v[512]{};GetClassNameW(q,c,80);GetWindowTextW(q,v,512);if(!wcscmp(c,L"Edit")||!wcscmp(c,L"Static"))std::fwprintf(stderr,L"CHILD %ls id=%d text=%ls\n",c,GetDlgCtrlID(q),v);return TRUE;},0);return TRUE;},0);auto& d=TabTestAccess::doc(*app);
 switch(phase){
 case 0:d.transform(Transform::FlipH);d.undo();original=d.image();phase=1;PostMessageW(frame,WM_COMMAND,803,0);break;
 case 1:if(h==frame||!GetDlgItem(h,111))return;require(!IsWindowEnabled(GetDlgItem(h,IDOK)),"empty source accepted");phase=2;PostMessageW(h,WM_COMMAND,111,0);break;
 case 2:if(!h||GetDlgItem(h,111)||!GetDlgItem(h,IDOK)||!filenameEdit(h))return;phase=3;SendMessageW(h,WM_COMMAND,IDCANCEL,0);break;
 case 3:if(!GetDlgItem(h,111))return;require(!IsWindowEnabled(GetDlgItem(h,IDOK)),"cancel selected source");protect();phase=4;PostMessageW(h,WM_COMMAND,111,0);break;
 case 4:if(!h||GetDlgItem(h,111)||!GetDlgItem(h,IDOK)||!filenameEdit(h))return;phase=5;pick(h,first);break;
 case 5:if(!GetDlgItem(h,111)){if(filenameEdit(h)&&ticks%8==0)pick(h,first);return;}require(IsWindowEnabled(GetDlgItem(h,IDOK))&&SendDlgItemMessageW(h,101,CB_GETCOUNT,0,0)==1,"first source not selected");phase=6;PostMessageW(h,WM_COMMAND,111,0);break;
 case 6:if(!h||GetDlgItem(h,111)||!GetDlgItem(h,IDOK)||!filenameEdit(h))return;phase=7;SendMessageW(h,WM_COMMAND,IDCANCEL,0);break;
 case 7:if(!GetDlgItem(h,111))return;require(IsWindowEnabled(GetDlgItem(h,IDOK))&&SendDlgItemMessageW(h,101,CB_GETCOUNT,0,0)==1,"cancel lost source");phase=8;PostMessageW(h,WM_COMMAND,111,0);break;
 case 8:if(!h||GetDlgItem(h,111)||!GetDlgItem(h,IDOK)||!filenameEdit(h))return;phase=9;pick(h,second);break;
 case 9:if(!GetDlgItem(h,111)){if(filenameEdit(h)&&ticks%8==0)pick(h,second);return;}require(IsWindowEnabled(GetDlgItem(h,IDOK))&&SendDlgItemMessageW(h,101,CB_GETCOUNT,0,0)==1,"replacement source failed");phase=10;SendMessageW(h,WM_COMMAND,IDCANCEL,0);break;
 case 10:if(h!=frame)return;protect();phase=11;PostMessageW(frame,WM_COMMAND,803,0);break;
 case 11:if(!GetDlgItem(h,111))return;phase=12;PostMessageW(h,WM_COMMAND,111,0);break;
 case 12:if(!h||GetDlgItem(h,111)||!GetDlgItem(h,IDOK)||!filenameEdit(h))return;phase=13;pick(h,second);break;
 case 13:if(!GetDlgItem(h,111)){if(filenameEdit(h)&&ticks%8==0)pick(h,second);return;}require(IsWindowEnabled(GetDlgItem(h,IDOK)),"second source not ready");phase=14;SendMessageW(h,WM_COMMAND,IDOK,0);break;
 case 14:if(h!=frame)return;require(d.image().buffer.pixels==expected->buffer.pixels && d.canUndo()&&!d.canRedo(),"composite result/history mismatch");require(bytes(first)==firstBytes&&bytes(second)==secondBytes&&bytes(target)==targetBytes,"apply changed input file");require(d.undo()&&d.image().buffer.pixels==original->buffer.pixels,"undo failed");require(d.redo()&&d.image().buffer.pixels==expected->buffer.pixels,"redo failed");passed=true;KillTimer(nullptr,timer);DestroyWindow(frame);break;
 }
 }catch(const std::exception& e){std::fprintf(stderr,"composite file phase %d: %s\n",phase,e.what());KillTimer(nullptr,timer);if(popup)PostMessageW(popup,WM_CLOSE,0,0);PostQuitMessage(1);}}
}
int wmain(int argc,wchar_t** argv){std::setlocale(LC_ALL,".UTF8");if(argc!=3||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;depth=_wtoi(argv[1]);alpha=_wtoi(argv[2])!=0;int result=1;
 folder=std::filesystem::temp_directory_path()/std::format(L"aldibas composite 文件 {}",GetCurrentProcessId());
 try{std::filesystem::create_directories(folder);target=folder/L"target.png";first=folder/L"first.png";second=folder/L"second.png";
 PngImage base{ImageBuffer(9,9,depth),alpha,{}},a{ImageBuffer(9,9,depth),alpha,{}},b{ImageBuffer(9,9,depth),alpha,{}};const unsigned max=depth==16?65535:255;
 for(int y=0;y<9;++y)for(int x=0;x<9;++x)for(int c=0;c<4;++c)for(auto item:{std::pair{&base,0},std::pair{&a,1},std::pair{&b,2}}){unsigned v=c==3?(!alpha?max:unsigned((x+y+item.second)%3)*max/2):unsigned(x*123+y*37+c*71+item.second*127)%max;std::memcpy(item.first->buffer.row(y)+size_t(x)*item.first->buffer.pixelBytes()+c*depth/8,&v,depth/8);}
 WicImageIO io;io.save(target,base);io.save(first,a);io.save(second,b);targetBytes=bytes(target);firstBytes=bytes(first);secondBytes=bytes(second);auto loaded=io.load(second);expected=compositeTile(base,loaded,{}, {0,0,9,9});require(SetTimer(nullptr,0,100,drive)!=0,"timer");{MainFrame instance;app=&instance;result=instance.run(GetModuleHandleW(nullptr),SW_HIDE,target.c_str());}
 }catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());}std::error_code ec;std::filesystem::remove_all(folder,ec);CoUninitialize();return passed?result:1;}
