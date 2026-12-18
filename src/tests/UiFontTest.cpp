#include "ui/MainFrame.h"
#include "ui/UiFont.h"
#include "ui/ScreenCapture.h"
#include "app/Resources.h"
#include "app/Version.h"
#include <commctrl.h>
#include <dwmapi.h>
#include <fstream>
#include <cstdio>
using namespace aldibas;
namespace aldibas {struct FontTestAccess {static const AppSettings& settings(MainFrame& f){return f.settings_;}static HWND status(MainFrame& f){return f.status_;}static bool document(MainFrame& f){return f.document_!=nullptr;}};}
namespace {
void require(bool v,const char* text){if(!v)throw std::runtime_error(text);}
LOGFONTW font(HWND h){LOGFONTW f{};require(GetObjectW(reinterpret_cast<HFONT>(SendMessageW(h,WM_GETFONT,0,0)),sizeof(f),&f)!=0,"missing font");return f;}
INT_PTR CALLBACK dummy(HWND,UINT,WPARAM,LPARAM){return FALSE;}
void core(const std::filesystem::path& path){
 for(int v=1;v<=3;++v){std::ofstream(path)<<"version="<<v<<"\njpeg.quality=71\n";auto s=loadAppSettings(path);require(s.font==UiFontSettings{}&&s.save.jpeg.quality==71,"old config migration");}
 for(int family=0;family<4;++family)for(int points:{8,16}){
    UiFontSettings chosen{family,points};AppSettings s;s.font=chosen;saveAppSettings(path,s);require(loadAppSettings(path).font==chosen,"font persistence");UiFontScope scope(chosen);
    for(unsigned dpi:{96u,144u,192u}){auto f=createUiFont(dpi);LOGFONTW lf{};GetObjectW(f,sizeof(lf),&lf);DeleteObject(f);require(lf.lfHeight==-MulDiv(points,int(dpi),72),"dpi font height");}
    for(int id:{210,102,123,127,132,133,185,106,206,207,208,211,212,213,214,215,216,217,218,219,220,221,222,223,224,225,226,227,228,229,230,231,232,233,234,235,IDD_USER_HELP,IDD_SVG_IMPORT,IDD_SVG_DIAGNOSTICS}){
        auto h=appCreateDialog(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(id),nullptr,dummy,0);require(h!=nullptr,"resource template creation");auto lf=font(h);require(lf.lfHeight>=-MulDiv(points,int(GetDpiForWindow(h)),72)&&lf.lfHeight<=-MulDiv(8,int(GetDpiForWindow(h)),72),"dialog point size");require(std::wstring(lf.lfFaceName)==uiFontFace(family),"dialog family");DestroyWindow(h);
    }
 }
 for(auto text:{"version=4\nfont.family=4\n","version=4\nfont.points=7\n","version=4\nfont.points=17\n","version=3\nfont.points=12\n"}){std::ofstream(path)<<text;bool rejected{};try{loadAppSettings(path);}catch(...){rejected=true;}require(rejected,"invalid font accepted");}
}
MainFrame* app{};HWND frame{};int stage=-2;bool passed{},reading{};std::filesystem::path config,qa;HANDLE locked=INVALID_HANDLE_VALUE;
BOOL CALLBACK find(HWND h,LPARAM){wchar_t name[64]{};GetClassNameW(h,name,64);if(std::wstring(name)==L"Aldibas.Frame")frame=h;return TRUE;}
void set(HWND h){SendDlgItemMessageW(h,100,CB_SETCURSEL,1,0);SendMessageW(h,WM_COMMAND,MAKEWPARAM(100,CBN_SELCHANGE),0);SetDlgItemInt(h,101,16,FALSE);}
std::wstring helpTopic(HWND dialog,const wchar_t* title) {
    const auto found=SendDlgItemMessageW(dialog,IDC_USER_HELP_TOPICS,LB_FINDSTRINGEXACT,WPARAM(-1),reinterpret_cast<LPARAM>(title));
    require(found>=0,"help topic missing");
    SendDlgItemMessageW(dialog,IDC_USER_HELP_TOPICS,LB_SETCURSEL,found,0);
    SendMessageW(dialog,WM_COMMAND,MAKEWPARAM(IDC_USER_HELP_TOPICS,LBN_SELCHANGE),0);
    const auto body=GetDlgItem(dialog,IDC_USER_HELP_BODY);
    std::wstring text(size_t(GetWindowTextLengthW(body))+1,L'\0');
    text.resize(GetWindowTextW(body,text.data(),int(text.size())));
    return text;
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){EnumThreadWindows(GetCurrentThreadId(),find,0);if(!frame)return;auto popup=GetLastActivePopup(frame);auto cmd=[&]{SendMessageW(frame,WM_COMMAND,191,0);};
 try{
 if(reading){auto lf=font(FontTestAccess::status(*app));require(FontTestAccess::settings(*app).font==UiFontSettings{1,16}&&std::wstring(lf.lfFaceName)==L"Meiryo"&&lf.lfHeight==-MulDiv(16,int(GetDpiForWindow(frame)),72),"restart font");passed=true;KillTimer(nullptr,timer);DestroyWindow(frame);return;}
 switch(stage++){
 case -2:
    require((GetMenuState(GetMenu(frame),963,MF_BYCOMMAND)&(MF_DISABLED|MF_GRAYED))==0,"help menu disabled");
    SendMessageW(frame,WM_COMMAND,963,0);
    break;
 case -1:
    require(popup!=frame&&!IsWindowEnabled(frame),"help modal missing");
    require((GetWindowLongPtrW(GetDlgItem(popup,IDC_USER_HELP_BODY),GWL_STYLE)&ES_READONLY)!=0,"help is editable");
    require(helpTopic(popup,L"基本操作").find(L"Ctrl+O")!=std::wstring::npos,"basic help missing");
    require(helpTopic(popup,L"背景を透明にする").find(L"選択範囲を反転")!=std::wstring::npos,"background help missing");
    require(helpTopic(popup,L"透明色付きGIF").find(L"最大255色")!=std::wstring::npos,"GIF transparency help missing");
    require(helpTopic(popup,L"半透明PNG").find(L"Oklab知覚減色")!=std::wstring::npos,"PNG transparency help missing");
    require(helpTopic(popup,L"SVGを取り込む").find(L"取り込む")!=std::wstring::npos,"SVG help missing");
    require(helpTopic(popup,L"文字を入れる").find(L"文字入れ")!=std::wstring::npos,"text help missing");
    require(helpTopic(popup,L"動画とアニメーションの書き出し").find(L"このコマを新しい画像へ")!=std::wstring::npos,"video help missing");
    SendMessageW(frame,WM_COMMAND,102,0);
    require(!FontTestAccess::document(*app),"help reentry changed document");
    SendMessageW(popup,WM_COMMAND,IDCANCEL,0);
    break;
 case 0:require((GetMenuState(GetMenu(frame),205,MF_BYCOMMAND)&(MF_DISABLED|MF_GRAYED))==0,"about menu disabled");SendMessageW(frame,WM_COMMAND,205,0);break;
 case 1:{require(popup!=frame&&!IsWindowEnabled(frame),"about modal missing");wchar_t text[64]{};GetDlgItemTextW(popup,100,text,64);require(std::wstring(text)==L"Aldibas  " ALDIBAS_VERSION_WIDE,"about version");SendMessageW(frame,WM_COMMAND,102,0);require(!FontTestAccess::document(*app),"about reentry changed document");
 if(!qa.empty()){SetWindowPos(popup,HWND_TOPMOST,250,150,0,0,SWP_NOSIZE|SWP_SHOWWINDOW);RedrawWindow(popup,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);DwmFlush();WicImageIO io;io.save(qa/L"about.bmp",captureScreen(captureBounds(popup,CaptureMode::Window)));}
 SendMessageW(popup,WM_COMMAND,IDCANCEL,0);break;}

 case 2:require(!FontTestAccess::document(*app),"unexpected document");cmd();break;
 case 3:require(popup!=frame,"font dialog absent");set(popup);require(std::wstring(font(GetDlgItem(popup,110)).lfFaceName)==L"Meiryo","sample font");SetDlgItemInt(popup,101,17,FALSE);require(!IsWindowEnabled(GetDlgItem(popup,IDOK)),"invalid size enabled");SendMessageW(popup,WM_COMMAND,IDOK,0);require(IsWindow(popup),"invalid size applied");SendMessageW(popup,WM_COMMAND,104,0);require(GetDlgItemInt(popup,101,nullptr,FALSE)==9,"font reset");set(popup);
 if(!qa.empty()){SetWindowPos(popup,HWND_TOPMOST,250,150,0,0,SWP_NOSIZE|SWP_SHOWWINDOW);RedrawWindow(popup,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);DwmFlush();WicImageIO io;io.save(qa/L"font-settings.bmp",captureScreen(captureBounds(popup,CaptureMode::Window)));}
 SendMessageW(popup,WM_COMMAND,IDCANCEL,0);break;
 case 4:require(loadAppSettings(config).font==UiFontSettings{},"cancel persisted");cmd();break;
 case 5:set(popup);SendMessageW(popup,WM_COMMAND,IDOK,0);break;
 case 6:require(loadAppSettings(config).font==UiFontSettings{1,16},"apply missing");require(font(FontTestAccess::status(*app)).lfHeight==-MulDiv(9,int(GetDpiForWindow(frame)),72),"applied before restart");cmd();break;
 case 7:locked=CreateFileW(config.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);require(locked!=INVALID_HANDLE_VALUE,"lock failed");SetDlgItemInt(popup,101,8,FALSE);SendMessageW(popup,WM_COMMAND,IDOK,0);break;
 case 8:require(popup!=frame&&loadAppSettings(config).font==UiFontSettings{1,16}&&FontTestAccess::settings(*app).font==UiFontSettings{1,16},"failed commit changed font");CloseHandle(locked);locked=INVALID_HANDLE_VALUE;SendMessageW(popup,WM_CLOSE,0,0);break;
 case 9:require(!FontTestAccess::document(*app),"font created document");passed=true;KillTimer(nullptr,timer);SendMessageW(frame,WM_CLOSE,0,0);break;
 }
 }catch(const std::exception& e){fprintf(stderr,"font workflow %d: %s\n",stage,e.what());KillTimer(nullptr,timer);PostQuitMessage(1);}
}
}
int wmain(int argc,wchar_t** argv){if(argc<3||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);try{config=argv[2];std::filesystem::create_directories(config.parent_path());if(std::wstring(argv[1])==L"--core"){INITCOMMONCONTROLSEX c{sizeof(c),ICC_UPDOWN_CLASS|ICC_BAR_CLASSES|ICC_LISTVIEW_CLASSES|ICC_PROGRESS_CLASS};InitCommonControlsEx(&c);core(config);CoUninitialize();return 0;}reading=std::wstring(argv[1])==L"--read";if(!reading)saveAppSettings(config,AppSettings{});if(argc>3){qa=argv[3];std::filesystem::create_directories(qa);}MainFrame main(config);app=&main;SetTimer(nullptr,0,80,drive);auto result=main.run(GetModuleHandleW(nullptr),SW_HIDE,nullptr);CoUninitialize();return passed?result:1;}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}}
