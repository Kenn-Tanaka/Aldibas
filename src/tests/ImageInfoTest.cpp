#include "ui/MainFrame.h"
#include "ui/ImageInfoDialog.h"
#include <cstdio>
#include <format>
#include <fstream>
#include <cstring>
using namespace aldibas;
namespace {
HWND frame{},dialog{};int stage{},depth{};bool alpha{},passed{};BYTE keysBefore[256]{};
std::filesystem::path path;std::optional<PngImage> original;
void require(bool v,const char* m){if(!v)throw std::runtime_error(m);}
BOOL CALLBACK find(HWND h,LPARAM){wchar_t c[80]{},t[80]{};GetClassNameW(h,c,80);GetWindowTextW(h,t,80);if(wcscmp(c,L"Aldibas.Frame")==0)frame=h;if(wcscmp(t,L"画像情報")==0)dialog=h;return TRUE;}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){
 dialog=nullptr;EnumThreadWindows(GetCurrentThreadId(),find,0);if(!frame)return;
 auto command=[&](int id){SendMessageW(frame,WM_COMMAND,id,0);};
 try{switch(stage++){
 case 0:{command(130);command(116);BYTE keys[256]{};keys[VK_CONTROL]=0x80;SetKeyboardState(keys);PostMessageW(FindWindowExW(frame,nullptr,L"Aldibas.Canvas",nullptr),WM_KEYDOWN,'D',1);break;}
 case 1:{require(dialog&&!IsWindowEnabled(frame),"Ctrl+D modal");wchar_t data[8192]{};GetDlgItemTextW(dialog,100,data,8192);std::wstring text=data;
 require(text.find(L"129 × 97 px")!=text.npos&&text.find(std::format(L"{} bit/成分",depth))!=text.npos,"dimensions/depth");
 require(text.find(alpha?L"アルファチャンネル: あり":L"アルファチャンネル: なし")!=text.npos,"alpha");
 require(text.find(L"埋め込みICCプロファイルあり")!=text.npos&&text.find(path.wstring())!=text.npos,"ICC/path");
 if(text.find(L"やり直す: あり")==text.npos || text.find(L"横 300.00 / 縦 149.99")==text.npos) {fwprintf(stderr,L"%s\n",data);throw std::runtime_error("history/dpi");}
 require(GetWindowLongPtrW(GetDlgItem(dialog,100),GWL_STYLE)&ES_READONLY,"information editable");command(130);SendMessageW(dialog,WM_COMMAND,IDOK,0);break;}
 case 2:{require(!dialog&&IsWindowEnabled(frame),"dialog close");require((GetMenuState(GetMenu(frame),116,MF_BYCOMMAND)&MF_GRAYED)&&!(GetMenuState(GetMenu(frame),117,MF_BYCOMMAND)&MF_GRAYED),"history changed");
 command(105);WicImageIO io;auto saved=io.load(path);require(saved.buffer.pixels==original->buffer.pixels&&saved.icc==original->icc,"information changed pixels");require(saved.resolution&&std::abs(saved.resolution->x-300)<.03&&std::abs(saved.resolution->y-150)<.03,"information changed dpi");command(104);require(GetMenuState(GetMenu(frame),173,MF_BYCOMMAND)&MF_GRAYED,"info enabled without image");
 passed=true;KillTimer(nullptr,timer);DestroyWindow(frame);break;}
 default:throw std::runtime_error("timeout");
 }}catch(const std::exception& ex){fprintf(stderr,"image info stage %d: %s\n",stage,ex.what());KillTimer(nullptr,timer);PostQuitMessage(1);}
}
}
int wmain(int argc,wchar_t** argv){
 if(argc!=3||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
 depth=_wtoi(argv[1]);alpha=_wtoi(argv[2])!=0;GetKeyboardState(keysBefore);
 path=std::filesystem::temp_directory_path()/std::format(L"image-info-{}.png",GetCurrentProcessId());
 struct Cleanup{~Cleanup(){SetKeyboardState(keysBefore);DeleteFileW(path.c_str());}}cleanup;
 try{
 original.emplace(PngImage{ImageBuffer(129,97,depth),alpha,{}});for(size_t i=0;i<original->buffer.pixels.size();++i)original->buffer.pixels[i]=uint8_t(i*71+13);
 original->resolution=ImageResolution{300,150};
 if(!alpha)for(int y=0;y<97;++y)for(int x=0;x<129;++x){unsigned max=depth==16?65535:255;std::memcpy(original->buffer.row(y)+x*original->buffer.pixelBytes()+3*depth/8,&max,depth/8);}
 auto empty=ImageDocument::create(3,5,depth,true);auto summary=imageInformation(empty);require(summary.find(L"未保存の画像")!=summary.npos&&summary.find(L"ICCなし")!=summary.npos&&summary.find(L"指定なし／取得できる情報なし")!=summary.npos,"unsaved/no ICC/dpi");
 wchar_t root[MAX_PATH]{};GetWindowsDirectoryW(root,MAX_PATH);std::ifstream file(std::filesystem::path(root)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);original->icc.assign(std::istreambuf_iterator<char>(file),{});require(original->icc.size()>128,"profile");
 WicImageIO io;io.save(path,*original);SetTimer(nullptr,0,100,drive);MainFrame app;auto result=app.run(GetModuleHandleW(nullptr),SW_HIDE,path.c_str());CoUninitialize();return passed?result:1;
 }catch(const std::exception& ex){fprintf(stderr,"%s\n",ex.what());CoUninitialize();return 1;}
}
