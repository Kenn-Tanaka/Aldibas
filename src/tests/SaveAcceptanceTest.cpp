// Production save dialogs and MainFrame::save; only fixture installation uses a friend.
#include "ui/JpegDialogInternal.h"
#include <commctrl.h>
#include <algorithm>
#include <format>
#include "ui/MainFrame.h"
#include <fstream>
#include <cstdio>
#include <cstring>
namespace aldibas {struct TabTestAccess {
    static ImageDocument& doc(MainFrame& a){return *a.document_;}
    static bool detailed(MainFrame& a){return a.save(false,true);}
};}
using namespace aldibas;
namespace {
MainFrame* app{};HWND frame{};std::filesystem::path folder,target;int phase{},item{},ticks{},depth{};bool webp{},passed{};
std::optional<PngImage> source;std::vector<uint8_t> before,previewBytes;JpegOptions wantedJpeg;WebPOptions wantedWebp;
void require(bool v,const char* text){if(!v)throw std::runtime_error(text);}
std::vector<uint8_t> bytes(const std::filesystem::path& p){std::ifstream f(p,std::ios::binary);require(bool(f),"read output");return {std::istreambuf_iterator<char>(f),{}};}
std::vector<uint8_t> previewData(HANDLE h){LARGE_INTEGER size{},pos{},zero{};require(GetFileSizeEx(h,&size)&&SetFilePointerEx(h,zero,&pos,FILE_CURRENT)&&SetFilePointerEx(h,zero,nullptr,FILE_BEGIN),"preview seek");std::vector<uint8_t> out(size_t(size.QuadPart));DWORD got{};require(ReadFile(h,out.data(),DWORD(out.size()),&got,nullptr)&&got==out.size()&&SetFilePointerEx(h,pos,nullptr,FILE_BEGIN),"preview read");return out;}
bool same(const JpegOptions& a,const JpegOptions& b){return a.quality==b.quality&&a.sampling==b.sampling&&a.progressive==b.progressive&&a.background==b.background;}
bool same(const WebPOptions& a,const WebPOptions& b){return a.quality==b.quality&&a.method==b.method&&a.lossless==b.lossless;}
void unchanged(bool dirty){const auto& d=TabTestAccess::doc(*app);require(d.image().buffer.pixels==source->buffer.pixels&&d.image().icc==source->icc&&d.image().resolution==source->resolution&&d.image().buffer.depth==depth&&d.image().hasAlpha&&d.canUndo()&&d.canRedo()&&d.dirty()==dirty&&d.path()==target,"save changed image/metadata/history/path");}
BOOL CALLBACK find(HWND h,LPARAM){wchar_t c[64]{};GetClassNameW(h,c,64);if(!wcscmp(c,L"Aldibas.Frame"))frame=h;return TRUE;}
void configure(HWND h){
    if(webp){SendDlgItemMessageW(h,101,CB_SETCURSEL,wantedWebp.lossless?1:0,0);SetDlgItemInt(h,102,wantedWebp.quality,FALSE);SendDlgItemMessageW(h,103,CB_SETCURSEL,wantedWebp.method,0);}
    else{SetDlgItemInt(h,101,wantedJpeg.quality,FALSE);SendDlgItemMessageW(h,102,CB_SETCURSEL,wantedJpeg.sampling,0);CheckDlgButton(h,103,wantedJpeg.progressive?BST_CHECKED:BST_UNCHECKED);SendMessageW(h,WM_COMMAND,MAKEWPARAM(102,CBN_SELCHANGE),0);}
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){EnumThreadWindows(GetCurrentThreadId(),find,0);if(!frame)return;
    try{require(++ticks<1800,"save workflow timeout");auto& d=TabTestAccess::doc(*app);const auto popup=GetLastActivePopup(frame);
        wchar_t title[80]{};GetWindowTextW(popup,title,80);if(wcscmp(title,L"WebPを保存")==0)return;
        if(wcscmp(title,L"保存時の出力精度")==0){
            if(phase==1){SendMessageW(popup,WM_COMMAND,IDNO,0);return;}
            if(phase==3||phase==12){SendMessageW(popup,WM_COMMAND,IDYES,0);return;}
        }
        if(phase==0){
            target=folder/(std::to_wstring(item)+(webp?L".webp":L".jpg"));
            wantedJpeg={item%2?37:91,item/2,item%2!=0,{23,75,131}};
            const WebPOptions cases[]{{15,0,false},{90,6,false},{35,0,true},{90,6,true},{0,4,false},{100,4,false}};wantedWebp=cases[item];
            d.markSaved(target);d.jpegOptions={90,2,false,{23,75,131}};d.webpOptions={90,4,false};
            d.clearHistory();d.transform(Transform::FlipH);d.transform(Transform::FlipV);d.undo();source=d.image();
            WicImageIO io;io.save(target,d.image(),false,d.jpegOptions,1,d.webpOptions);before=bytes(target);
            phase=1;const bool saved=TabTestAccess::detailed(*app);require(!saved,"cancel accepted");unchanged(true);
            require(bytes(target)==before&&d.jpegOptions.quality==90&&d.jpegOptions.sampling==2&&!d.jpegOptions.progressive&&d.webpOptions.quality==90&&d.webpOptions.method==4&&!d.webpOptions.lossless,"cancel changed file/settings");phase=2;
        }else if(phase==1){require(popup!=frame,"cancel dialog missing");configure(popup);SendMessageW(popup,WM_COMMAND,IDCANCEL,0);}
        else if(phase==2){phase=3;require(TabTestAccess::detailed(*app),"detailed save failed");unchanged(false);require(same(d.jpegOptions,webp?JpegOptions{90,2,false,{23,75,131}}:wantedJpeg)&&same(d.webpOptions,webp?wantedWebp:WebPOptions{}),"accepted settings mismatch");
            const auto saved=bytes(target);if(!webp)require(saved==previewBytes,"saved JPEG differs from preview bytes");
            auto expected=folder/L"direct.tmp";if(webp)encodeWebP(expected,d.image(),wantedWebp);else encodeJpeg(expected,d.image(),wantedJpeg);require(saved==bytes(expected),"UI options not used by encoder");std::filesystem::remove(expected);
            // Ordinary Save must reuse the accepted settings and preserve Redo.
            phase=5;SendMessageW(frame,WM_COMMAND,105,0);unchanged(false);require(bytes(target)==saved,"ordinary save did not reuse settings");
            PngImage reference{ImageBuffer(source->buffer.width,source->buffer.height,8),true,source->icc};reference.resolution=source->resolution;
            for(int y=0;y<reference.buffer.height;++y)for(int x=0;x<reference.buffer.width;++x){const auto* p=source->buffer.row(y)+size_t(x)*source->buffer.pixelBytes();auto* q=reference.buffer.row(y)+x*4;for(int c=0;c<4;++c)q[c]=p[c*(depth/8)+(depth==16?1:0)];if(!webp){auto rgb=jpegPixel(p,depth,wantedJpeg);q[0]=rgb[2];q[1]=rgb[1];q[2]=rgb[0];q[3]=255;}}
            WicImageIO{}.save(folder/(std::to_wstring(item)+L"-reference.png"),reference);
            if(++item==6){passed=true;KillTimer(nullptr,timer);DestroyWindow(frame);}else phase=0;
        }else if(phase==3){require(popup!=frame,"save dialog missing");configure(popup);if(webp)SendMessageW(popup,WM_COMMAND,IDOK,0);else phase=4;}
        else if(phase==4||phase==5){
            // Phase 5 is a transparency confirmation on ordinary JPEG Save.
            require(!webp&&popup!=frame,"JPEG preview missing");auto* state=reinterpret_cast<JpegDialogState*>(GetWindowLongPtrW(popup,DWLP_USER));require(state,"JPEG preview state");
            if(!state->decoded||state->ready!=state->generation||!IsWindowEnabled(GetDlgItem(popup,IDOK)))return;
            require(same(state->options,wantedJpeg),"preview uses stale settings");previewBytes=previewData(state->output->handle());wchar_t label[128]{};GetDlgItemTextW(popup,107,label,128);require(std::wstring(label).starts_with(std::to_wstring(previewBytes.size())+L" bytes"),"displayed byte count differs");
            auto decoded=WicImageIO{}.loadJpegHandle(state->output->handle());require(decoded.buffer.pixels==state->decoded->buffer.pixels,"preview pixels differ from encoded output");
            CheckDlgButton(popup,108,BST_CHECKED);SendMessageW(popup,WM_COMMAND,108,0);require(state->zoom,"1:1 preview toggle");SendMessageW(popup,WM_COMMAND,IDOK,0);
        }
    }catch(const std::exception& e){fprintf(stderr,"save acceptance phase %d item %d: %s\n",phase,item,e.what());KillTimer(nullptr,timer);PostQuitMessage(1);}
}
}
int wmain(int argc,wchar_t** argv){if(argc!=4||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;try{
    depth=_wtoi(argv[1]);webp=_wtoi(argv[2])!=0;folder=argv[3];std::filesystem::create_directories(folder);
    PngImage im{ImageBuffer(128,96,depth),true,{}};im.resolution=ImageResolution{300,150};
    for(int y=0;y<96;++y)for(int x=0;x<128;++x)for(int c=0;c<4;++c){unsigned v=c==3?(x<16?0:x<48?128:255):40+unsigned((x*(c+1)+y*(3-c))/8)%160;uint16_t sample=uint16_t(depth==8?v:c==3?v*257:v*256+(x*13+y*7+c*31)%256);memcpy(im.buffer.row(y)+size_t(x)*im.buffer.pixelBytes()+c*(depth/8),&sample,depth/8);}
    wchar_t root[MAX_PATH]{};GetWindowsDirectoryW(root,MAX_PATH);im.icc=bytes(std::filesystem::path(root)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm");require(im.icc.size()>128,"ICC fixture");auto input=folder/L"input.png";WicImageIO{}.save(input,im);MainFrame main(folder/L"settings.ini");app=&main;require(SetTimer(nullptr,0,40,drive)!=0,"timer");main.run(GetModuleHandleW(nullptr),SW_HIDE,input.c_str());CoUninitialize();return passed?0:1;
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}}
