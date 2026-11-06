#include "ui/MainFrame.h"
#include "core/SelectionOperations.h"
#include <windowsx.h>
#include <cstdio>
#include <fstream>
#include <cstring>
#include <cmath>
#include <format>
namespace aldibas {struct ZoomTestAccess {
 static SelectionMask selection(const MainFrame& app){return app.selectionMask();}
 static void select(MainFrame& app,const SelectionMask& mask){app.setSelection(mask);}
 static bool dragging(const MainFrame& app){return app.zoomDragging_;}
 static bool tool(const MainFrame& app){return app.zoomTool_;}
 static void second(MainFrame& app){app.addDocument(ImageDocument::create(31,23,app.document_->image().buffer.depth,true));}
 static View view(const MainFrame& app){return app.view_;}
 static const ImageDocument& document(const MainFrame& app){return *app.document_;}
};}
using namespace aldibas;
namespace {
HWND frame{}; int stage{}; bool passed{}; MainFrame* application{}; std::optional<PngImage> original; std::filesystem::path fixture;
void require(bool v,const char* s){if(!v) throw std::runtime_error(s);}
BOOL CALLBACK find(HWND h,LPARAM){wchar_t s[64]{};GetClassNameW(h,s,64);if(wcscmp(s,L"Aldibas.Frame")==0)frame=h;return TRUE;}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){
 EnumThreadWindows(GetCurrentThreadId(),find,0);if(!frame)return;
 auto canvas=FindWindowExW(frame,nullptr,L"Aldibas.Canvas",nullptr);
 auto command=[&](int id){SendMessageW(frame,WM_COMMAND,id,0);};
 auto scale=[&](const wchar_t* expected){wchar_t s[512]{};GetWindowTextW(FindWindowExW(frame,nullptr,L"STATIC",nullptr),s,512);require(std::wstring_view(s).find(expected)!=std::wstring_view::npos,"zoom percentage");};
 auto down=[&](){SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(400,300));};
 auto move=[&](int y){SendMessageW(canvas,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(400,y));};
 auto up=[&](int y){SendMessageW(canvas,WM_LBUTTONUP,0,MAKELPARAM(400,y));};
 try {switch(stage++){
 case 0: command(102); break;
 case 1: {auto dlg=GetLastActivePopup(frame);SendMessageW(dlg,WM_COMMAND,IDOK,0);break;}
 case 2: {
 auto before=ZoomTestAccess::view(*application);
 RECT area{};GetClientRect(canvas,&area);
 const double centerX=area.right/2.,centerY=area.bottom/2.;
 const double imageX=(centerX-before.x)/before.scale,imageY=(centerY-before.y)/before.scale;
 command(937);
 auto after=ZoomTestAccess::view(*application);
 require(std::abs((centerX-after.x)/after.scale-imageX)<.001 && std::abs((centerY-after.y)/after.scale-imageY)<.001,"preset anchor changed");
 command(934);command(801);
 before=ZoomTestAccess::view(*application);down();move(200);up(200);
 after=ZoomTestAccess::view(*application);
 require(std::abs((400-after.x)/after.scale-(400-before.x)/before.scale)<.001 && std::abs((300-after.y)/after.scale-(300-before.y)/before.scale)<.001,"drag anchor changed");
 command(122);
 command(934);scale(L"100%");command(177);scale(L"800%");command(177);scale(L"100%");
 for(int i=0;i<9;++i){command(930+i);const wchar_t* values[]{L"6%",L"12%",L"25%",L"50%",L"100%",L"200%",L"400%",L"800%",L"1600%"};scale(values[i]);}
 command(934);command(801);down();up(300);scale(L"125%");
 SendMessageW(canvas,WM_RBUTTONDOWN,0,MAKELPARAM(400,300));scale(L"100%");
 down();move(200);scale(L"200%");up(200);scale(L"200%");
 down();move(400);scale(L"100%");command(122);scale(L"200%");
 down();move(200);ReleaseCapture();scale(L"200%");
 down();move(200);move(300);up(300);scale(L"200%");
 down();move(200);command(934);scale(L"100%");require(GetCapture()!=canvas,"command left capture active");
 command(801);command(801);
 down();move(200);SendMessageW(canvas,WM_SIZE,0,0);scale(L"100%");require(GetCapture()!=canvas,"resize left capture active");

 command(122);require((GetMenuState(GetMenu(frame),801,MF_BYCOMMAND)&MF_CHECKED)==0,"tool exit");
 require((GetMenuState(GetMenu(frame),116,MF_BYCOMMAND)&MF_GRAYED)!=0,"zoom created history");
 {
 const auto& doc=ZoomTestAccess::document(*application);
 require(doc.image().buffer.pixels==original->buffer.pixels && doc.image().icc==original->icc && doc.image().hasAlpha==original->hasAlpha,"zoom changed native image");
 require(!doc.dirty(),"zoom dirtied image");
 command(105);WicImageIO io;auto saved=io.load(fixture);
 require(saved.buffer.pixels==original->buffer.pixels && saved.icc==original->icc,"zoom changed saved pixels/ICC");
 }

 // Every supported selection shape must survive both zoom and interrupted gestures.
 command(130);command(116);
 std::vector<SelectionMask> masks{{{10,8,60,48},false},{{10,8,60,48},true},{{10,8,60,48},false,{{10,8},{60,8},{30,48}}}};
 masks.push_back(combineSelections(masks[1],{{20,8,40,48},false},SelectionOperation::Subtract,129,97));
 for(const auto& mask:masks){
   ZoomTestAccess::select(*application,mask);command(934);
   if(!ZoomTestAccess::tool(*application))command(801);
   down();move(200);up(200);
   SendMessageW(canvas,WM_LBUTTONDBLCLK,MK_LBUTTON,MAKELPARAM(400,300));up(300);
   require(ZoomTestAccess::document(*application).image().buffer.width==129,"zoom double click cropped image");
   down();move(200);command(122);
   require(sameSelection(mask,ZoomTestAccess::selection(*application)),"zoom changed selection");
   require(!ZoomTestAccess::document(*application).canUndo() && ZoomTestAccess::document(*application).canRedo(),"zoom changed redo history");
 }
 down();move(200);ZoomTestAccess::second(*application);
 require(!ZoomTestAccess::dragging(*application) && !ZoomTestAccess::tool(*application) && GetCapture()!=canvas,"new document kept zoom capture");
 require(ZoomTestAccess::document(*application).image().buffer.width==31,"new document");
 command(801);down();move(200);command(900);
 require(!ZoomTestAccess::dragging(*application) && GetCapture()!=canvas,"switch kept zoom capture");
 require(ZoomTestAccess::document(*application).image().buffer.pixels==original->buffer.pixels && ZoomTestAccess::document(*application).canRedo(),"switch damaged source/history");
 command(105);{WicImageIO io;auto saved=io.load(fixture);require(saved.buffer.pixels==original->buffer.pixels && saved.icc==original->icc,"final native save");}
 passed=true;KillTimer(nullptr,timer);DestroyWindow(frame);break;}
 default: throw std::runtime_error("timeout");
 }}catch(const std::exception& ex){fprintf(stderr,"zoom stage %d: %s\n",stage,ex.what());KillTimer(nullptr,timer);PostQuitMessage(1);}
}
}
int wmain(int argc,wchar_t** argv){
 if(argc!=3 || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
 int depth=_wtoi(argv[1]);bool alpha=_wtoi(argv[2])!=0;
 fixture=std::filesystem::temp_directory_path()/std::format(L"zoom-native-{}.png",GetCurrentProcessId());
 struct Cleanup{~Cleanup(){DeleteFileW(fixture.c_str());}} cleanup;
 try {
 original.emplace(PngImage{ImageBuffer(129,97,depth),alpha,{}});
 for(size_t i=0;i<original->buffer.pixels.size();++i)original->buffer.pixels[i]=uint8_t(i*71+13);
 wchar_t root[MAX_PATH]{};GetWindowsDirectoryW(root,MAX_PATH);
 std::ifstream profile(std::filesystem::path(root)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);
 original->icc.assign(std::istreambuf_iterator<char>(profile),{});require(original->icc.size()>128,"ICC fixture");
 if(!alpha)for(int y=0;y<97;++y)for(int x=0;x<129;++x) {unsigned maximum=depth==16?65535:255;std::memcpy(original->buffer.row(y)+x*original->buffer.pixelBytes()+3*depth/8,&maximum,depth/8);}
 WicImageIO io;io.save(fixture,*original);stage=2;SetTimer(nullptr,0,100,drive);
 MainFrame app;application=&app;auto result=app.run(GetModuleHandleW(nullptr),SW_HIDE,fixture.c_str());CoUninitialize();return passed?result:1;
 }catch(const std::exception& ex){fprintf(stderr,"%s\n",ex.what());CoUninitialize();return 1;}
}
