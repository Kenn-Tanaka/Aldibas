#include "ui/MainFrame.h"
#include "ui/CommandCompatibility.h"
#include <commctrl.h>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <format>
#include <limits>
namespace aldibas {struct CommandCompatibilityTestAccess {
    static const ImageDocument& doc(MainFrame& a){return *a.document_;}
    static size_t count(MainFrame& a){return a.tabStore_.size();}
    static size_t active(MainFrame& a){return a.tabStore_.activeIndex();}
    static View view(MainFrame& a){return a.view_;}
    static void view(MainFrame& a,View v){a.fitView_=false;a.view_=v;a.refresh();}
    static SelectionMask selection(MainFrame& a){return a.selectionMask();}
    static void select(MainFrame& a){a.setSelection({{1,2,8,9},true});a.refresh();}
    static HWND panel(MainFrame& a){return a.selectionPanel_;}
    static bool idle(MainFrame& a){return a.noTool_&&!a.zoomTool_&&!a.eyedropper_&&a.paintTool_==MainFrame::PaintTool::None&&!a.paintStroke_&&!a.selectionGesture_&&!a.cropDragging_&&!a.rotatedCropMode_;}
    static bool painting(MainFrame& a){return a.paintStroke_.has_value();}
    static void history(MainFrame& a){a.document_->transform(Transform::FlipH);a.document_->undo();a.refresh(true);}
    static void modal(MainFrame& a,bool value){a.modalPreviewActive_=value;}
    static DisplayChannel channel(MainFrame& a){return a.displayChannel_;}
};}
using namespace aldibas;
namespace {
MainFrame* app{};HWND frame{},canvas{};int stage{};bool passed{};std::filesystem::path folder,path;
std::optional<PngImage> original;uint64_t revision{};View sourceView;SelectionMask sourceSelection;Rect copied{};BYTE keyboard[256]{};
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
bool same(Rect a,Rect b){return a.left==b.left&&a.top==b.top&&a.right==b.right&&a.bottom==b.bottom;}
BOOL CALLBACK find(HWND h,LPARAM){wchar_t c[64]{};GetClassNameW(h,c,64);if(wcscmp(c,L"Aldibas.Frame")==0)frame=h;return TRUE;}
void unchanged(){const auto& d=CommandCompatibilityTestAccess::doc(*app);require(d.image().buffer.pixels==original->buffer.pixels,"source pixels changed");require(d.image().icc==original->icc&&d.image().resolution==original->resolution&&d.image().hasAlpha==original->hasAlpha,"source metadata changed");require(d.path()==path&&d.revision()==revision&&d.canRedo()&&!d.dirty(),"source history/path changed");}
void shortcut(HWND target,WORD key,bool control,bool shift=false){BYTE state[256]{};memcpy(state,keyboard,256);state[VK_CONTROL]=control?0x80:0;state[VK_SHIFT]=shift?0x80:0;require(SetKeyboardState(state)!=FALSE,"keyboard state");PostMessageW(target,WM_KEYDOWN,key,0);}
Rect visibleByPixelIntersection(View v,int width,int height){
    Rect r{64,48,0,0};for(int x=0;x<64;++x)if(v.x+(x+1)*double(v.scale)>0&&v.x+x*double(v.scale)<width){r.left=std::min(r.left,x);r.right=x+1;}
    for(int y=0;y<48;++y)if(v.y+(y+1)*double(v.scale)>0&&v.y+y*double(v.scale)<height){r.top=std::min(r.top,y);r.bottom=y+1;}
    return r;
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){
    EnumThreadWindows(GetCurrentThreadId(),find,0);if(!frame)return;canvas=FindWindowExW(frame,nullptr,L"Aldibas.Canvas",nullptr);auto cmd=[&](int id){SendMessageW(frame,WM_COMMAND,id,0);};
    try{switch(stage++){
    case 0:{
        CommandCompatibilityTestAccess::history(*app);revision=CommandCompatibilityTestAccess::doc(*app).revision();CommandCompatibilityTestAccess::select(*app);
        const float expected[]{.06f,.13f,.25f,.5f,.75f,1,1.33f,1.5f,2,3,4,8,16};RECT area{};GetClientRect(canvas,&area);
        for(int i=0;i<13;++i){auto before=CommandCompatibilityTestAccess::view(*app);cmd(145+i);auto after=CommandCompatibilityTestAccess::view(*app);require(after.scale==expected[i],"native preset value");require(std::abs((area.right/2.-before.x)/before.scale-(area.right/2.-after.x)/after.scale)<.001&&std::abs((area.bottom/2.-before.y)/before.scale-(area.bottom/2.-after.y)/after.scale)<.001,"preset moved image anchor");require(GetMenuState(GetMenu(frame),145+i,MF_BYCOMMAND)&MF_CHECKED,"preset menu check missing");}
        const float earlier[]{.06f,.12f,.25f,.5f,1,2,4,8,16};for(int i=0;i<9;++i){cmd(930+i);require(CommandCompatibilityTestAccess::view(*app).scale==earlier[i],"earlier Aldibas preset changed");}
        unchanged();CommandCompatibilityTestAccess::view(*app,{0,0,4});cmd(805);SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(12,20));SendMessageW(canvas,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(24,24));require(CommandCompatibilityTestAccess::painting(*app),"stroke not started");cmd(800);
        require(CommandCompatibilityTestAccess::idle(*app)&&GetCapture()!=canvas,"no-tool did not cancel gesture");auto selection=CommandCompatibilityTestAccess::selection(*app);
        SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(12,20));SendMessageW(canvas,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(48,40));SendMessageW(canvas,WM_LBUTTONUP,0,MAKELPARAM(48,40));SendMessageW(canvas,WM_LBUTTONDBLCLK,0,MAKELPARAM(12,20));
        require(same(selection.region,CommandCompatibilityTestAccess::selection(*app).region)&&GetCapture()!=canvas,"no-tool selected/cropped");unchanged();
        const auto before=CommandCompatibilityTestAccess::view(*app);SendMessageW(canvas,WM_MBUTTONDOWN,MK_MBUTTON,MAKELPARAM(100,100));SendMessageW(canvas,WM_MOUSEMOVE,MK_MBUTTON,MAKELPARAM(120,110));SendMessageW(canvas,WM_MBUTTONUP,0,MAKELPARAM(120,110));auto after=CommandCompatibilityTestAccess::view(*app);require(after.x==before.x+20&&after.y==before.y+10,"no-tool disabled pan");
        cmd(802);auto panel=CommandCompatibilityTestAccess::panel(*app);require(panel&&IsWindowVisible(panel)&&!CommandCompatibilityTestAccess::idle(*app),"802 did not open selection panel");cmd(804);require(panel==CommandCompatibilityTestAccess::panel(*app)&&same(selection.region,CommandCompatibilityTestAccess::selection(*app).region),"804 changed selection or created duplicate panel");unchanged();SendMessageW(panel,WM_CLOSE,0,0);
        CommandCompatibilityTestAccess::modal(*app,true);cmd(800);cmd(201);cmd(145);cmd(119);require(!CommandCompatibilityTestAccess::idle(*app)&&CommandCompatibilityTestAccess::count(*app)==1&&CommandCompatibilityTestAccess::view(*app).scale==after.scale,"compat command bypassed modal guard");CommandCompatibilityTestAccess::modal(*app,false);
        shortcut(canvas,VK_DELETE,true);break;
    }
    case 1:
        SetKeyboardState(keyboard);require(!CommandCompatibilityTestAccess::selection(*app).active(),"Ctrl+Delete did not clear selection");unchanged();shortcut(canvas,VK_NUMPAD3,true);break;
    case 2:
        SetKeyboardState(keyboard);require(CommandCompatibilityTestAccess::channel(*app)==DisplayChannel::B,"Ctrl+numpad3 was not routed");cmd(802);shortcut(GetDlgItem(CommandCompatibilityTestAccess::panel(*app),101),VK_NUMPAD1,true);break;
    case 3:{
        SetKeyboardState(keyboard);require(CommandCompatibilityTestAccess::channel(*app)==DisplayChannel::R,"modeless edit consumed channel shortcut");SendMessageW(CommandCompatibilityTestAccess::panel(*app),WM_CLOSE,0,0);
        CommandCompatibilityTestAccess::select(*app);CommandCompatibilityTestAccess::view(*app,{-82.5f,-123.25f,30.f});sourceView=CommandCompatibilityTestAccess::view(*app);sourceSelection=CommandCompatibilityTestAccess::selection(*app);
        cmd(924);cmd(168);RECT area{};GetClientRect(canvas,&area);copied=visibleByPixelIntersection(sourceView,area.right,area.bottom);require(copied.left>0&&copied.top>0&&copied.right<64&&copied.bottom<48,"partial viewport fixture");cmd(119);
        require(CommandCompatibilityTestAccess::count(*app)==2&&CommandCompatibilityTestAccess::active(*app)==1,"viewport did not create a new tab");const auto& d=CommandCompatibilityTestAccess::doc(*app);const auto& im=d.image();require(im.buffer.width==copied.width()&&im.buffer.height==copied.height()&&im.buffer.depth==original->buffer.depth&&im.hasAlpha==original->hasAlpha&&im.icc==original->icc&&im.resolution==original->resolution&&d.path().empty()&&!d.canUndo()&&!d.canRedo(),"viewport precision/metadata/new-document state");
        for(int y=0;y<im.buffer.height;++y)require(memcmp(im.buffer.row(y),original->buffer.row(y+copied.top)+size_t(copied.left)*original->buffer.pixelBytes(),im.buffer.stride())==0,"viewport baked selection/overlay/channel or changed pixels");
        WicImageIO io;io.save(folder/L"viewport.png",im);auto read=io.load(folder/L"viewport.png");require(read.buffer.pixels==im.buffer.pixels&&read.icc==im.icc&&read.resolution==im.resolution,"viewport PNG roundtrip");cmd(201);
        require(CommandCompatibilityTestAccess::active(*app)==0,"legacy 201 did not switch");unchanged();auto view=CommandCompatibilityTestAccess::view(*app);require(view.x==sourceView.x&&view.y==sourceView.y&&view.scale==sourceView.scale&&same(CommandCompatibilityTestAccess::selection(*app).region,sourceSelection.region)&&CommandCompatibilityTestAccess::selection(*app).ellipse,"viewport changed source view/selection");
        CommandCompatibilityTestAccess::view(*app,{10000,10000,1});require(GetMenuState(GetMenu(frame),119,MF_BYCOMMAND)&MF_GRAYED,"empty viewport menu enabled");cmd(119);require(CommandCompatibilityTestAccess::count(*app)==2,"empty viewport created a tab");CommandCompatibilityTestAccess::view(*app,sourceView);
        cmd(923);require(!(GetMenuState(GetMenu(frame),800,MF_BYCOMMAND)&MF_GRAYED),"no-tool disabled in crop mode");cmd(800);require(CommandCompatibilityTestAccess::idle(*app),"no-tool did not end crop mode");
        cmd(801);auto before=CommandCompatibilityTestAccess::view(*app);SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(200,200));SendMessageW(canvas,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(200,100));cmd(800);auto after=CommandCompatibilityTestAccess::view(*app);require(CommandCompatibilityTestAccess::idle(*app)&&GetCapture()!=canvas&&before.x==after.x&&before.y==after.y&&before.scale==after.scale,"no-tool did not roll back zoom gesture");unchanged();
        RECT window{},client{};GetWindowRect(frame,&window);GetClientRect(canvas,&client);CommandCompatibilityTestAccess::view(*app,{float(client.right-1),100,1});require(!(GetMenuState(GetMenu(frame),119,MF_BYCOMMAND)&MF_GRAYED),"edge viewport disabled");SetWindowPos(frame,nullptr,0,0,window.right-window.left-200,window.bottom-window.top,SWP_NOMOVE|SWP_NOZORDER);require(GetMenuState(GetMenu(frame),119,MF_BYCOMMAND)&MF_GRAYED,"resize did not disable invisible viewport");SetWindowPos(frame,nullptr,0,0,window.right-window.left,window.bottom-window.top,SWP_NOMOVE|SWP_NOZORDER);require(!(GetMenuState(GetMenu(frame),119,MF_BYCOMMAND)&MF_GRAYED),"resize did not restore visible viewport");
        cmd(158);cmd(924);cmd(141);shortcut(canvas,VK_TAB,true);break;
    }
    case 4:
        SetKeyboardState(keyboard);require(CommandCompatibilityTestAccess::active(*app)==1,"Ctrl+Tab was not dispatched exactly once");shortcut(canvas,VK_F6,true,true);break;
    case 5:
        SetKeyboardState(keyboard);require(CommandCompatibilityTestAccess::active(*app)==0,"Ctrl+Shift+F6 did not select previous tab");unchanged();passed=true;KillTimer(nullptr,timer);DestroyWindow(frame);break;
    }}catch(const std::exception& e){fprintf(stderr,"compat stage %d: %s\n",stage,e.what());SetKeyboardState(keyboard);KillTimer(nullptr,timer);PostQuitMessage(1);}
}
void geometry(){ImageBuffer b(64,48,8);require(same(View{-5,-7,2}.visibleRect(b,12,8),{2,3,9,8}),"partial pixel bounds");require(same(View{0,0,1}.visibleRect(b,100,100),{0,0,64,48}),"full visible bounds");for(auto v:{View{-128,0,2},View{13,0,1},View{0,0,0},View{std::numeric_limits<float>::quiet_NaN(),0,1}})require(v.visibleRect(b,12,8).width()==0,"invalid/empty viewport accepted");}
}
int wmain(int argc,wchar_t** argv){
    if(argc<3||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    try{geometry();GetKeyboardState(keyboard);SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);folder=std::filesystem::temp_directory_path()/std::format(L"aldibas-compat-{}",GetCurrentProcessId());std::filesystem::create_directories(folder);struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove_all(p,e);}}cleanup{folder};
        original.emplace(PngImage{ImageBuffer(64,48,_wtoi(argv[1])),_wtoi(argv[2])!=0,{}});const int unit=original->buffer.depth/8;for(size_t i=0;i<original->buffer.pixels.size();++i)original->buffer.pixels[i]=BYTE(i*37+11);if(!original->hasAlpha)for(int y=0;y<48;++y)for(int x=0;x<64;++x)memset(original->buffer.row(y)+size_t(x)*original->buffer.pixelBytes()+3*unit,255,unit);
        original->resolution=ImageResolution{300,150};wchar_t root[MAX_PATH]{};GetWindowsDirectoryW(root,MAX_PATH);std::ifstream f(std::filesystem::path(root)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);original->icc.assign(std::istreambuf_iterator<char>(f),{});require(original->icc.size()>128,"ICC fixture");path=folder/L"input.png";WicImageIO io;io.save(path,*original);
        original.emplace(io.load(path)); // PNG stores dpi as rounded integer pixels/metre.
        MainFrame main;app=&main;SetTimer(nullptr,0,60,drive);const auto result=main.run(GetModuleHandleW(nullptr),SW_HIDE,path.c_str());SetKeyboardState(keyboard);CoUninitialize();return passed?result:1;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());SetKeyboardState(keyboard);CoUninitialize();return 1;}
}
