// Real common save/color dialogs through production commands 106 and 107.
#include "../ui/MainFrame.cpp"
#include <dlgs.h>
#include <ColorDlg.h>
#include <fstream>
#include <cstdio>
namespace aldibas {struct TabTestAccess {static ImageDocument& doc(MainFrame& a){return *a.document_;}};}
using namespace aldibas;
namespace {
MainFrame* app{};HWND frame{},popup{};int phase{},ticks{},depth{};bool webp{},passed{};
std::filesystem::path input,target,folder;std::optional<PngImage> source;std::vector<uint8_t> inputBytes,previewBytes;
void require(bool v,const char* message){if(!v)throw std::runtime_error(message);}
std::vector<uint8_t> bytes(const std::filesystem::path& p){std::ifstream f(p,std::ios::binary);require(bool(f),"read file");return {std::istreambuf_iterator<char>(f),{}};}
std::vector<uint8_t> previewData(HANDLE h){LARGE_INTEGER size{},pos{},zero{};require(GetFileSizeEx(h,&size)&&SetFilePointerEx(h,zero,&pos,FILE_CURRENT)&&SetFilePointerEx(h,zero,nullptr,FILE_BEGIN),"preview seek");std::vector<uint8_t> out(size_t(size.QuadPart));DWORD got{};require(ReadFile(h,out.data(),DWORD(out.size()),&got,nullptr)&&got==out.size()&&SetFilePointerEx(h,pos,nullptr,FILE_BEGIN),"preview read");return out;}
BOOL CALLBACK find(HWND h,LPARAM){wchar_t name[64]{};GetClassNameW(h,name,64);if(!wcscmp(name,L"Aldibas.Frame"))frame=h;if(!wcscmp(name,L"#32770")&&IsWindowVisible(h)&&IsWindowEnabled(h))popup=h;return TRUE;}
void protectedState(bool saved){const auto& d=TabTestAccess::doc(*app);const auto& im=d.image();require(im.buffer.pixels==source->buffer.pixels&&im.buffer.depth==depth&&im.icc==source->icc&&im.resolution==source->resolution&&im.hasAlpha&&d.canUndo()&&d.canRedo()&&d.dirty()!=saved&&d.path()==(saved?target:input)&&bytes(input)==inputBytes,"save dialog changed original/path/history/metadata");}
void fileName(HWND h){
    require(h!=frame,"file dialog missing");
    struct Controls{HWND name{},type{};}controls;
    EnumChildWindows(h,[](HWND child,LPARAM data)->BOOL{auto& c=*reinterpret_cast<Controls*>(data);wchar_t cls[64]{};GetClassNameW(child,cls,64);if(!wcscmp(cls,L"Edit")&&GetDlgCtrlID(child)==1001)c.name=child;if(!wcscmp(cls,L"ComboBox")&&SendMessageW(child,CB_GETCOUNT,0,0)==6)c.type=child;return TRUE;},reinterpret_cast<LPARAM>(&controls));
    require(controls.name&&controls.type,"modern common file controls missing");
    SendMessageW(controls.type,CB_SETCURSEL,webp?4:2,0);SendMessageW(GetParent(controls.type),WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(controls.type),CBN_SELCHANGE),reinterpret_cast<LPARAM>(controls.type));
    SetWindowTextW(controls.name,target.c_str());wchar_t selected[32768]{};GetWindowTextW(controls.name,selected,32768);require(std::filesystem::path(selected)==target,"common file dialog path not selected");
    SendMessageW(GetDlgItem(h,IDOK),BM_CLICK,0,0);
}
void color(HWND h,bool accept){require(GetDlgItem(h,COLOR_RED)&&GetDlgItem(h,COLOR_GREEN)&&GetDlgItem(h,COLOR_BLUE),"common color dialog missing");SetDlgItemInt(h,COLOR_RED,220,FALSE);SetDlgItemInt(h,COLOR_GREEN,33,FALSE);SetDlgItemInt(h,COLOR_BLUE,90,FALSE);SendMessageW(h,WM_COMMAND,accept?IDOK:IDCANCEL,0);}
void options(HWND h){if(webp){SendDlgItemMessageW(h,101,CB_SETCURSEL,1,0);SetDlgItemInt(h,102,77,FALSE);SendDlgItemMessageW(h,103,CB_SETCURSEL,6,0);}else{SetDlgItemInt(h,101,73,FALSE);SendDlgItemMessageW(h,102,CB_SETCURSEL,0,0);CheckDlgButton(h,103,BST_CHECKED);SendMessageW(h,WM_COMMAND,MAKEWPARAM(102,CBN_SELCHANGE),0);}}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){popup=nullptr;EnumThreadWindows(GetCurrentThreadId(),find,0);if(!frame)return;
    try{require(++ticks<400,"save file workflow timeout");auto& d=TabTestAccess::doc(*app);const auto h=popup?popup:GetLastActivePopup(frame);
        wchar_t title[80]{};GetWindowTextW(h,title,80);if(wcscmp(title,L"WebPを保存")==0)return;
        if(h==frame&&phase!=0&&phase!=2&&phase!=7&&phase!=12&&phase!=14)return;
        switch(phase){
        case 0:d.transform(Transform::FlipH);d.transform(Transform::FlipV);d.undo();source=d.image();phase=1;PostMessageW(frame,WM_COMMAND,106,0);break;
        case 1:require(h!=frame,"first file dialog missing");phase=2;SendMessageW(h,WM_COMMAND,IDCANCEL,0);break;
        case 2:protectedState(false);phase=3;PostMessageW(frame,WM_COMMAND,106,0);break;
        case 3:phase=4;fileName(h);break;
        case 4:require(h!=frame,"settings dialog missing");options(h);if(webp){phase=7;SendMessageW(h,WM_COMMAND,IDCANCEL,0);}else{phase=5;SendMessageW(h,WM_COMMAND,104,0);}break;
        case 5:phase=6;color(h,false);break;
        case 6:{auto* s=reinterpret_cast<JpegDialogState*>(GetWindowLongPtrW(h,DWLP_USER));require(s&&s->options.background==std::array<uint8_t,3>{255,255,255},"cancel color modified background");phase=7;SendMessageW(h,WM_COMMAND,IDCANCEL,0);break;}
        case 7:protectedState(false);require(!std::filesystem::exists(target)&&d.jpegOptions.quality==90&&d.webpOptions.quality==90&&!d.webpOptions.lossless,"cancel detailed Save As changed settings/output");phase=8;PostMessageW(frame,WM_COMMAND,106,0);break;
        case 8:phase=9;fileName(h);break;
        case 9:options(h);if(webp){phase=12;SendMessageW(h,WM_COMMAND,IDOK,0);}else{phase=10;SendMessageW(h,WM_COMMAND,104,0);}break;
        case 10:phase=11;color(h,true);break;
        case 11:{auto* s=reinterpret_cast<JpegDialogState*>(GetWindowLongPtrW(h,DWLP_USER));require(s&&s->options.background==std::array<uint8_t,3>{220,33,90},"chosen background not reflected");if(!s->decoded||s->ready!=s->generation||!IsWindowEnabled(GetDlgItem(h,IDOK)))return;previewBytes=previewData(s->output->handle());phase=12;SendMessageW(h,WM_COMMAND,IDOK,0);break;}
        case 12:{protectedState(true);WicImageIO io;if(webp){require(d.webpOptions.lossless&&d.webpOptions.quality==77&&d.webpOptions.method==6,"WebP settings not adopted");auto reference=folder/L"direct.webp";encodeWebP(reference,d.image(),d.webpOptions);require(bytes(target)==bytes(reference),"WebP output mismatch");std::filesystem::remove(reference);}else require(d.jpegOptions.quality==73&&d.jpegOptions.sampling==0&&d.jpegOptions.progressive&&d.jpegOptions.background==std::array<uint8_t,3>{220,33,90}&&bytes(target)==previewBytes,"JPEG chosen background/output mismatch");
            PngImage reference{ImageBuffer(source->buffer.width,source->buffer.height,8),webp,source->icc};reference.resolution=source->resolution;
            for(int y=0;y<reference.buffer.height;++y)for(int x=0;x<reference.buffer.width;++x){const auto* p=source->buffer.row(y)+size_t(x)*source->buffer.pixelBytes();auto* q=reference.buffer.row(y)+x*4;if(webp)for(int c=0;c<4;++c)q[c]=p[c*(depth/8)+(depth==16?1:0)];else{auto rgb=jpegPixel(p,depth,d.jpegOptions);q[0]=rgb[2];q[1]=rgb[1];q[2]=rgb[0];q[3]=255;}}
            io.save(folder/L"reference.png",reference);phase=13;PostMessageW(frame,WM_COMMAND,107,0);break;}
        case 13:phase=14;require(h!=frame,"ordinary Save As dialog missing");SendMessageW(h,WM_COMMAND,IDCANCEL,0);break;
        case 14:protectedState(true);require(webp?d.webpOptions.lossless:d.jpegOptions.background==std::array<uint8_t,3>{220,33,90},"Save As cancel lost accepted settings");passed=true;KillTimer(nullptr,timer);DestroyWindow(frame);break;
        }
    }catch(const std::exception& e){fprintf(stderr,"save file workflow phase %d: %s\n",phase,e.what());KillTimer(nullptr,timer);if(popup)PostMessageW(popup,WM_CLOSE,0,0);PostQuitMessage(1);}
}
}
int wmain(int argc,wchar_t** argv){if(argc!=4||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;try{
    depth=_wtoi(argv[1]);webp=_wtoi(argv[2])!=0;folder=argv[3];std::filesystem::create_directories(folder);input=folder/L"input.png";target=folder/(webp?L"保存テスト 空白.webp":L"保存テスト 空白.jpg");
    PngImage im{ImageBuffer(64,48,depth),true,{}};im.resolution=ImageResolution{300,150};for(int y=0;y<48;++y)for(int x=0;x<64;++x)for(int c=0;c<4;++c){unsigned v=c==3?(x<16?0:x<32?128:255):unsigned(40+c*40+x+y);uint16_t sample=uint16_t(depth==8?v:c==3?v*257:v*256+(x*13+y*7+c*31)%256);memcpy(im.buffer.row(y)+size_t(x)*im.buffer.pixelBytes()+c*(depth/8),&sample,depth/8);}
    wchar_t root[MAX_PATH]{};GetWindowsDirectoryW(root,MAX_PATH);im.icc=bytes(std::filesystem::path(root)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm");require(im.icc.size()>128,"ICC fixture");WicImageIO{}.save(input,im);inputBytes=bytes(input);MainFrame main(folder/L"settings.ini");app=&main;require(SetTimer(nullptr,0,70,drive)!=0,"timer");main.run(GetModuleHandleW(nullptr),SW_HIDE,input.c_str());CoUninitialize();return passed?0:1;
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}}
