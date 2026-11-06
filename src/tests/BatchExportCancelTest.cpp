#include "ui/BatchExportDialog.h"
#include "ui/ScreenCapture.h"
#include <commctrl.h>
#include <dwmapi.h>
#include <format>
#include <cstdio>
using namespace aldibas;
namespace {
HWND settings{};int stage{},ticks{};bool passed{};std::filesystem::path folder,qa;
void require(bool v,const char* text){if(!v)throw std::runtime_error(text);}
BOOL CALLBACK find(HWND h,LPARAM){if(GetDlgItem(h,114)&&GetDlgItem(h,105))settings=h;return TRUE;}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){if(++ticks>400){fprintf(stderr,"cancel UI timeout at %d\n",stage);KillTimer(nullptr,timer);PostQuitMessage(1);return;}EnumThreadWindows(GetCurrentThreadId(),find,0);if(!settings)return;auto child=GetLastActivePopup(settings);
 try{switch(stage++){
 case 0:SetDlgItemTextW(settings,101,folder.c_str());break;
 case 1:if(!IsWindowEnabled(GetDlgItem(settings,114))){--stage;break;}SendMessageW(settings,WM_COMMAND,114,0);break;
 case 2:require(child!=settings&&GetDlgItem(child,101),"cancel progress absent");SendMessageW(child,WM_CLOSE,0,0);require(IsWindow(child),"close destroyed running job");break;
 case 3:{if(!IsWindowEnabled(GetDlgItem(child,IDOK))){--stage;break;}size_t success{},failed{},cancelled{},pending{};wchar_t text[64]{};require(ListView_GetItemCount(GetDlgItem(child,101))==500,"cancel results lost");for(int i=0;i<500;++i){ListView_GetItemText(GetDlgItem(child,101),i,0,text,64);auto status=std::wstring(text);if(status==L"成功")++success;else if(status==L"失敗")++failed;else if(status==L"中止")++cancelled;else if(status==L"未処理")++pending;else throw std::runtime_error("nonterminal cancel status");}require(!failed&&pending>0&&success+cancelled+pending==500,"cancel did not stop remaining work");size_t files{};for(const auto& entry:std::filesystem::directory_iterator(folder)){require(!entry.path().filename().wstring().starts_with(L".aldibas-export-"),"cancel left temporary");++files;}require(files==success,"cancel output/status mismatch");if(!qa.empty()){SetWindowPos(child,HWND_TOPMOST,80,80,0,0,SWP_NOSIZE|SWP_SHOWWINDOW);RedrawWindow(child,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);DwmFlush();WicImageIO io;io.save(qa/L"batch-export-cancel.bmp",captureScreen(captureBounds(child,CaptureMode::Window)));}SendMessageW(child,WM_COMMAND,IDOK,0);break;}
 case 4:passed=true;KillTimer(nullptr,timer);SendMessageW(settings,WM_COMMAND,IDOK,0);break;
 }}catch(const std::exception& e){fprintf(stderr,"cancel UI stage %d: %s\n",stage,e.what());KillTimer(nullptr,timer);PostQuitMessage(1);}
}
}
int wmain(int argc,wchar_t** argv){if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);INITCOMMONCONTROLSEX c{sizeof(c),ICC_LISTVIEW_CLASSES|ICC_PROGRESS_CLASS|ICC_BAR_CLASSES};InitCommonControlsEx(&c);try{folder=std::filesystem::temp_directory_path()/std::format(L"aldibas-cancel-ui-{}",GetCurrentProcessId());std::filesystem::create_directories(folder);struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove_all(p,e);}}cleanup{folder};if(argc>1){qa=argv[1];std::filesystem::create_directories(qa);}PngImage image{ImageBuffer(1024,1024,8),true,{}};std::fill(image.buffer.pixels.begin(),image.buffer.pixels.end(),BYTE{127});const auto original=image.buffer.pixels;std::vector<BatchDialogSource> sources;for(uint64_t i=1;i<=500;++i)sources.push_back({{i,{},true},std::format(L"未保存 [{}]",i),&image});SetTimer(nullptr,0,60,drive);showBatchJpegExport(nullptr,sources,{},[](HWND,uint64_t,const PngImage&,const JpegOptions&)->std::optional<BatchPreviewSummary>{return {};});require(image.buffer.pixels==original,"cancel changed original");CoUninitialize();return passed?0:1;}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}}
