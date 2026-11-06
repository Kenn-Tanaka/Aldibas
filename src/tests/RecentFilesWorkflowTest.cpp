#include "ui/MainFrame.h"
#include "ui/ScreenCapture.h"
#include <dwmapi.h>
#include <cstdio>
#include <format>
#include <fstream>
namespace aldibas {struct RecentFilesTestAccess {
    static const RecentFiles& recent(const MainFrame& a){return a.settings_.recent;}
    static const ImageDocument& doc(const MainFrame& a){return *a.document_;}
    static void open(MainFrame& a,const std::filesystem::path& p){a.open(p);}
    static HMENU menu(const MainFrame& a){return a.recentMenu_;}
    static void select(MainFrame& a){a.setSelection({{1,1,4,3},true});}
    static SelectionMask selection(const MainFrame& a){return a.selectionMask();}
    static View view(const MainFrame& a){return a.view_;}
};}
using namespace aldibas;
namespace {
MainFrame* app{};HWND frame{};int stage{};bool passed{},reading{};HANDLE locked=INVALID_HANDLE_VALUE;
std::filesystem::path aPath,bPath,missing,config,qa;std::optional<PngImage> expectedB;View view{};std::string oldFile;
void require(bool v,const char* t){if(!v)throw std::runtime_error(t);}
std::string bytes(const std::filesystem::path& p){std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
BOOL CALLBACK find(HWND h,LPARAM){wchar_t c[80]{};GetClassNameW(h,c,80);if(wcscmp(c,L"Aldibas.Frame")==0)frame=h;return TRUE;}
void recent(std::initializer_list<std::filesystem::path> paths){require(RecentFilesTestAccess::recent(*app).paths==std::vector<std::filesystem::path>(paths),"MRU list mismatch");}
void verifyB(){const auto& d=RecentFilesTestAccess::doc(*app);require(d.path()==bPath&&d.image().buffer.pixels==expectedB->buffer.pixels&&d.image().icc==expectedB->icc&&d.image().resolution==expectedB->resolution&&!d.dirty()&&d.canRedo(),"failed open changed document/history");auto v=RecentFilesTestAccess::view(*app);require(v.x==view.x&&v.y==view.y&&v.scale==view.scale&&sameSelection(RecentFilesTestAccess::selection(*app),SelectionMask{{1,1,4,3},true}),"failed open changed selection/view");}
void screenshot(HWND h){if(qa.empty())return;BOOL disabled=TRUE;DwmSetWindowAttribute(h,DWMWA_TRANSITIONS_FORCEDISABLED,&disabled,sizeof(disabled));SetWindowPos(h,HWND_TOPMOST,300,200,0,0,SWP_NOSIZE|SWP_SHOWWINDOW);RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);DwmFlush();WicImageIO io;io.save(qa/L"recent-settings.bmp",captureScreen(captureBounds(h,CaptureMode::Window)));}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){
    EnumThreadWindows(GetCurrentThreadId(),find,0);if(!frame)return;auto cmd=[&](int id){SendMessageW(frame,WM_COMMAND,id,0);};auto popup=GetLastActivePopup(frame);
    try{
        if(reading){recent({bPath,aPath});require(RecentFilesTestAccess::recent(*app).limit==2&&GetMenuItemCount(RecentFilesTestAccess::menu(*app))==2,"startup recent menu");passed=true;KillTimer(nullptr,timer);DestroyWindow(frame);return;}
        switch(stage++){
        case 0:{recent({aPath,bPath,missing});auto menu=RecentFilesTestAccess::menu(*app);wchar_t label[512]{};GetMenuStringW(menu,940,label,512,MF_BYCOMMAND);require(GetMenuItemCount(menu)==3&&GetMenuItemID(menu,1)==941&&std::wstring(label).find(L"&&=1.png")!=std::wstring::npos,"recent menu labels/IDs");locked=CreateFileW(config.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);require(locked!=INVALID_HANDLE_VALUE,"lock config");cmd(941);break;}
        case 1:{recent({bPath,aPath,missing});require(RecentFilesTestAccess::doc(*app).path()==bPath&&loadAppSettings(config).recent.paths.front()==aPath,"history write failure rolled back image");wchar_t text[1024]{};GetWindowTextW(FindWindowExW(frame,nullptr,L"STATIC",nullptr),text,1024);require(std::wstring(text).find(L"履歴の保存に失敗")!=std::wstring::npos,"history warning missing");CloseHandle(locked);locked=INVALID_HANDLE_VALUE;cmd(940);cmd(130);cmd(116);cmd(934);RecentFilesTestAccess::select(*app);view=RecentFilesTestAccess::view(*app);cmd(942);break;}
        case 2:require(popup!=frame,"missing file error");SendMessageW(popup,WM_CLOSE,0,0);break;
        case 3:verifyB();recent({bPath,aPath,missing});cmd(187);break;
        case 4:require(popup!=frame&&SendDlgItemMessageW(popup,102,LB_GETCOUNT,0,0)==3,"recent settings list");screenshot(popup);SetDlgItemInt(popup,101,21,FALSE);require(!IsWindowEnabled(GetDlgItem(popup,IDOK)),"invalid limit accepted");SendMessageW(popup,WM_COMMAND,103,0);SendMessageW(popup,WM_COMMAND,IDCANCEL,0);break;
        case 5:recent({bPath,aPath,missing});verifyB();cmd(187);break;
        case 6:SendMessageW(popup,WM_COMMAND,103,0);SendMessageW(popup,WM_COMMAND,IDOK,0);break;
        case 7:recent({});require(loadAppSettings(config).recent.paths.empty(),"clear not persisted");oldFile=bytes(bPath);locked=CreateFileW(bPath.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);require(locked!=INVALID_HANDLE_VALUE,"lock image");cmd(130);cmd(105);break;
        case 8:require(popup!=frame,"save failure popup");SendMessageW(popup,WM_CLOSE,0,0);break;
        case 9:recent({});require(RecentFilesTestAccess::doc(*app).dirty()&&bytes(bPath)==oldFile,"failed save modified file/state");CloseHandle(locked);locked=INVALID_HANDLE_VALUE;cmd(105);recent({bPath});RecentFilesTestAccess::open(*app,aPath);recent({aPath,bPath});cmd(187);break;
        case 10:SetDlgItemInt(popup,101,1,FALSE);SendMessageW(popup,WM_COMMAND,IDOK,0);break;
        case 11:recent({aPath});require(std::filesystem::exists(bPath),"trim deleted image");cmd(187);break;
        case 12:SetDlgItemInt(popup,101,0,FALSE);SendMessageW(popup,WM_COMMAND,IDOK,0);break;
        case 13:recent({});require(loadAppSettings(config).recent.limit==0,"disabled not persisted");RecentFilesTestAccess::open(*app,bPath);cmd(105);recent({});cmd(187);break;
        case 14:SetDlgItemInt(popup,101,2,FALSE);SendMessageW(popup,WM_COMMAND,IDOK,0);break;
        case 15:RecentFilesTestAccess::open(*app,aPath);RecentFilesTestAccess::open(*app,bPath);RecentFilesTestAccess::open(*app,aPath);recent({aPath,bPath});oldFile=bytes(config);cmd(130);cmd(941);break;
        case 16:require(popup==frame&&RecentFilesTestAccess::doc(*app).path()==bPath,"recent open did not add tab");cmd(901);break;
        case 17:recent({bPath,aPath});require(RecentFilesTestAccess::doc(*app).path()==aPath&&RecentFilesTestAccess::doc(*app).dirty()&&RecentFilesTestAccess::doc(*app).canUndo(),"recent open changed previous tab");cmd(116);passed=true;KillTimer(nullptr,timer);SendMessageW(frame,WM_CLOSE,0,0);break;
        default:throw std::runtime_error("recent workflow timeout");
        }
    }catch(const std::exception& e){fprintf(stderr,"recent stage %d: %s\n",stage,e.what());if(locked!=INVALID_HANDLE_VALUE){CloseHandle(locked);locked=INVALID_HANDLE_VALUE;}passed=false;KillTimer(nullptr,timer);PostQuitMessage(1);}
}
}
int wmain(int argc,wchar_t** argv){
    if(argc<3||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    try{
        const std::filesystem::path folder=argv[2];std::filesystem::create_directories(folder);config=folder/L"settings.ini";
        aPath=normalizedRecentPath(folder/L"画像&=1.png");bPath=normalizedRecentPath(folder/L"別😀"/L"画像&=1.png");missing=normalizedRecentPath(folder/L"削除済み.png");reading=std::wstring(argv[1])==L"--read";
        if(!reading){std::filesystem::create_directories(bPath.parent_path());PngImage image{ImageBuffer(9,7,16),true,{}};image.resolution=ImageResolution{300,150};for(size_t i=0;i<image.buffer.pixels.size();++i)image.buffer.pixels[i]=BYTE(i*71+13);
            wchar_t root[MAX_PATH]{};GetWindowsDirectoryW(root,MAX_PATH);std::ifstream f(std::filesystem::path(root)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);image.icc.assign(std::istreambuf_iterator<char>(f),{});require(image.icc.size()>128,"ICC fixture");
            WicImageIO io;io.save(aPath,image);io.save(bPath,image);expectedB=io.load(bPath);AppSettings settings;settings.recent.limit=3;for(const auto& p:{missing,bPath,aPath})rememberRecentFile(settings.recent,p);saveAppSettings(config,settings);}
        if(argc==4){qa=argv[3];std::filesystem::create_directories(qa);}
        MainFrame main(config);app=&main;SetTimer(nullptr,0,90,drive);const auto result=main.run(GetModuleHandleW(nullptr),SW_HIDE,nullptr);CoUninitialize();return passed?result:1;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}
}
