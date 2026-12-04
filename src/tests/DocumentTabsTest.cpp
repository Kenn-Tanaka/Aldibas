#include "ui/MainFrame.h"
#include "ui/ScreenCapture.h"
#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <format>
#include <string_view>
namespace aldibas {struct TabTestAccess {
 static void add(MainFrame& a,ImageDocument d){a.addDocument(std::move(d));}
 static void open(MainFrame& a,const std::filesystem::path& p){a.open(p);}
 static size_t count(MainFrame& a){return a.tabStore_.size();}
 static size_t index(MainFrame& a){return a.tabStore_.activeIndex();}
 static const ImageDocument& doc(MainFrame& a){return *a.document_;}
 static const ImageDocument* at(MainFrame& a,size_t i){return &a.tabDocument(i);}
 static uint64_t id(MainFrame& a){return a.tabStore_.state(a.tabStore_.activeIndex()).id;}
 static HWND tabs(MainFrame& a){return a.tabsWindow_;}
 static void view(MainFrame& a,float x){a.fitView_=false;a.view_={x,42,2};a.setSelection({{1,1,5,4},true});a.refresh();}
 static void polygon(MainFrame& a){a.setSelection({{1,1,5,4},false,{{1,1},{5,1},{2,4}}});a.refresh();}
 static View view(MainFrame& a){return a.view_;}
 static SelectionMask selection(MainFrame& a){return a.selectionMask();}
 static bool close(MainFrame& a){return a.closeCurrent();}
 static HWND canvas(MainFrame& a){return a.canvasWindow_;}
 static bool graphics(MainFrame& a){return a.canvas_.swap_!=nullptr;}
 static void resetGraphics(MainFrame& a){a.canvas_.reset();}
 static void fillView(MainFrame& a){a.fitView_=false;a.view_={0,0,100};a.refresh();}
 static std::array<BYTE,3> pixel(MainFrame& a){
    auto& c=a.canvas_;if(!c.target_)throw std::runtime_error("empty canvas has no presented GPU frame");
    auto props=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ|D2D1_BITMAP_OPTIONS_CANNOT_DRAW,c.target_->GetPixelFormat(),96,96);
    ComPtr<ID2D1Bitmap1> cpu;check(c.context_->CreateBitmap(D2D1::SizeU(1,1),nullptr,0,&props,&cpu),"readback bitmap");
    D2D1_RECT_U rect{24,24,25,25};check(cpu->CopyFromBitmap(nullptr,c.target_.Get(),&rect),"readback copy");
    D2D1_MAPPED_RECT mapped{};check(cpu->Map(D2D1_MAP_OPTIONS_READ,&mapped),"readback map");
    std::array<BYTE,3> result{mapped.bits[0],mapped.bits[1],mapped.bits[2]};check(cpu->Unmap(),"readback unmap");return result;
 }
};}
using namespace aldibas;
namespace {
MainFrame* app{};HWND frame{};int stage{};bool passed{},initialMode{};const ImageDocument* firstAddress{};PngImage source{ImageBuffer(1,1,8),false,{}};std::filesystem::path folder,qa;std::vector<BYTE> pixels;
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
void repaint(){RedrawWindow(frame,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);DwmFlush();}
void emptyCanvas(){
    require(TabTestAccess::count(*app)==0&&TabCtrl_GetItemCount(TabTestAccess::tabs(*app))==0,"close left tabs");
    repaint();
    POINT p{24,24};ClientToScreen(TabTestAccess::canvas(*app),&p);auto dc=GetDC(nullptr);auto pixel=GetPixel(dc,p.x,p.y);ReleaseDC(nullptr,dc);
    require(pixel==RGB(48,52,58),"closed image remains visible on screen");
    // FLIP_SEQUENTIAL rotates two buffers; repaint both before GPU readback.
    repaint();require(TabTestAccess::pixel(*app)==std::array<BYTE,3>{58,52,48},"closed image remains in GPU frame");
}
BOOL CALLBACK find(HWND h,LPARAM){wchar_t text[64]{};GetClassNameW(h,text,64);if(std::wstring(text)==L"Aldibas.Frame")frame=h;return TRUE;}
void screenshot(){if(qa.empty())return;ShowWindow(frame,SW_SHOW);SetWindowPos(frame,HWND_TOPMOST,100,100,900,600,SWP_SHOWWINDOW);RedrawWindow(frame,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);DwmFlush();WicImageIO io;io.save(qa/L"tabs.bmp",captureScreen(captureBounds(frame,CaptureMode::Window)));}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){EnumThreadWindows(GetCurrentThreadId(),find,0);if(!frame)return;auto cmd=[&](int id){SendMessageW(frame,WM_COMMAND,id,0);};auto popup=GetLastActivePopup(frame);
 try {switch(stage++){
 case 0:{
    if(initialMode)require(TabTestAccess::count(*app)==1&&TabTestAccess::id(*app)==1,"initial file missing from tabs");
    else{
        require(TabCtrl_GetItemCount(TabTestAccess::tabs(*app))==0,"tabs not empty");
        require(!TabTestAccess::graphics(*app),"empty startup eagerly initialized graphics");
        auto path=(folder/L"A/image.png").wstring();auto bytes=sizeof(DROPFILES)+(path.size()+2)*sizeof(wchar_t);auto drop=GlobalAlloc(GMEM_MOVEABLE|GMEM_ZEROINIT,bytes);require(drop!=nullptr,"first drop allocation");auto* data=static_cast<DROPFILES*>(GlobalLock(drop));data->pFiles=sizeof(DROPFILES);data->fWide=TRUE;memcpy(reinterpret_cast<BYTE*>(data)+sizeof(DROPFILES),path.c_str(),(path.size()+1)*sizeof(wchar_t));GlobalUnlock(drop);SendMessageW(frame,WM_DROPFILES,reinterpret_cast<WPARAM>(drop),0);
        require(TabTestAccess::count(*app)==1&&TabTestAccess::id(*app)==1,"first drop missing from tabs");
    }
    firstAddress=TabTestAccess::at(*app,0);TabTestAccess::view(*app,17);
    TabTestAccess::add(*app,ImageDocument(source,folder/L"B/image.png"));TabTestAccess::view(*app,71);TabTestAccess::polygon(*app);
    TabTestAccess::add(*app,ImageDocument(source,folder/L"C/image.png"));
    require(TabTestAccess::count(*app)==3&&TabTestAccess::id(*app)==3,"append order");
    RECT first{};require(TabCtrl_GetItemRect(TabTestAccess::tabs(*app),0,&first)!=0,"first tab rectangle");auto point=MAKELPARAM((first.left+first.right)/2,(first.top+first.bottom)/2);SendMessageW(TabTestAccess::tabs(*app),WM_LBUTTONDOWN,MK_LBUTTON,point);SendMessageW(TabTestAccess::tabs(*app),WM_LBUTTONUP,0,point);require(TabTestAccess::id(*app)==1,"native first-tab click failed");cmd(901);require(TabTestAccess::id(*app)==3,"previous did not wrap from first");cmd(900);
    require(TabTestAccess::id(*app)==1&&TabTestAccess::view(*app).x==17&&TabTestAccess::selection(*app).ellipse&&TabTestAccess::selection(*app).region.right==5,"restored first state");
    cmd(130);cmd(116);require(TabTestAccess::doc(*app).canRedo(),"history missing");cmd(900);
    require(TabTestAccess::id(*app)==2&&TabTestAccess::view(*app).x==71&&TabTestAccess::selection(*app).polygon.size()==3,"restored second state");
    TabCtrl_SetCurSel(TabTestAccess::tabs(*app),2);NMHDR n{TabTestAccess::tabs(*app),961,TCN_SELCHANGE};SendMessageW(frame,WM_NOTIFY,961,reinterpret_cast<LPARAM>(&n));require(TabTestAccess::id(*app)==3,"tab click mapping");cmd(901);require(TabTestAccess::id(*app)==2,"previous mapping");cmd(104);
    require(TabTestAccess::id(*app)==3&&TabTestAccess::count(*app)==2,"close right neighbor");cmd(900);require(TabTestAccess::id(*app)==1&&TabTestAccess::doc(*app).canRedo()&&TabTestAccess::doc(*app).image().buffer.pixels==source.buffer.pixels,"source/history independent");
    cmd(199);require(TabTestAccess::id(*app)==4&&TabTestAccess::doc(*app).path().empty()&&!TabTestAccess::doc(*app).canUndo()&&TabTestAccess::doc(*app).image().buffer.pixels==source.buffer.pixels,"duplicate independence");cmd(104);break;}
 case 1:require(popup!=frame,"close confirmation absent");SendMessageW(popup,WM_COMMAND,IDCANCEL,0);break;
 case 2:require(TabTestAccess::count(*app)==3&&TabTestAccess::id(*app)==4,"cancel closed tab");cmd(104);break;
 case 3:SendMessageW(popup,WM_COMMAND,IDNO,0);break;
 case 4:{require(TabTestAccess::count(*app)==2&&TabTestAccess::id(*app)==3,"close left neighbor");
    const auto longPath = folder / (L"長い名前-" + std::wstring(72, L'W') + L".png");
    WicImageIO io;
    io.save(longPath, source);
    TabTestAccess::open(*app, longPath);
    require(TabTestAccess::count(*app)==3&&TabTestAccess::id(*app)==5,"open replaced document");
    const HWND tabs = TabTestAccess::tabs(*app);
    RECT shortTab{}, longTab{};
    require(TabCtrl_GetItemRect(tabs, 0, &shortTab) && TabCtrl_GetItemRect(tabs, 2, &longTab),
            "tab rectangles");
    require(longTab.right - longTab.left <= MulDiv(240, GetDpiForWindow(frame), 96),
            "long filename made the tab too wide");
    require(shortTab.right - shortTab.left < longTab.right - longTab.left,
            "short filename tab lost its compact width");
    wchar_t label[256]{};
    TCITEMW item{};
    item.mask = TCIF_TEXT;
    item.pszText = label;
    item.cchTextMax = _countof(label);
    require(TabCtrl_GetItem(tabs, 0, &item) && std::wstring_view(label) == L"image.png [1]",
            "short filename was shortened");
    require(TabCtrl_GetItem(tabs, 2, &item) && std::wstring_view(label).ends_with(L"… [5]"),
            "long filename was not shortened with its ID intact");
    cmd(130);
    require(TabCtrl_GetItem(tabs, 2, &item) && std::wstring_view(label).ends_with(L"… [5] *"),
            "long filename tab lost the unsaved marker");
    cmd(116);
    NMTTDISPINFOW tooltip{};
    tooltip.hdr.hwndFrom = TabCtrl_GetToolTips(tabs);
    tooltip.hdr.code = TTN_GETDISPINFOW;
    tooltip.hdr.idFrom = 2;
    SendMessageW(frame, WM_NOTIFY, 0, reinterpret_cast<LPARAM>(&tooltip));
    require(tooltip.lpszText && std::wstring_view(tooltip.lpszText) == longPath.native(),
            "shortened tab tooltip lost the full path");
    tooltip.hdr.idFrom = 0;
    SendMessageW(frame, WM_NOTIFY, 0, reinterpret_cast<LPARAM>(&tooltip));
    require(tooltip.lpszText && std::wstring_view(tooltip.lpszText) == (folder / L"A/image.png").native(),
            "short tab tooltip lost the full path");
    io.save(folder/L"opened.png",source);
    bool failed{};try{TabTestAccess::open(*app,folder/L"missing.png");}catch(...){failed=true;}require(failed&&TabTestAccess::count(*app)==3&&TabTestAccess::id(*app)==5,"failed open changed tabs");
    auto dropPaths=(folder/L"opened.png").wstring()+L'\0'+(folder/L"opened.png").wstring()+L'\0'+L'\0';
    auto drop=GlobalAlloc(GMEM_MOVEABLE|GMEM_ZEROINIT,sizeof(DROPFILES)+dropPaths.size()*sizeof(wchar_t));require(drop!=nullptr,"drop allocation");auto* data=static_cast<DROPFILES*>(GlobalLock(drop));data->pFiles=sizeof(DROPFILES);data->fWide=TRUE;memcpy(reinterpret_cast<BYTE*>(data)+sizeof(DROPFILES),dropPaths.data(),dropPaths.size()*sizeof(wchar_t));GlobalUnlock(drop);SendMessageW(frame,WM_DROPFILES,reinterpret_cast<WPARAM>(drop),0);require(TabTestAccess::count(*app)==5&&TabTestAccess::id(*app)==7,"multiple drop order");
    for(int i=0;i<20;++i)TabTestAccess::add(*app,ImageDocument(source,folder/std::format(L"image-{}.png",i)));
    require(TabTestAccess::at(*app,0)==firstAddress,"adding or switching relocated the first document");
    require(TabCtrl_GetItemCount(TabTestAccess::tabs(*app))==25,"overflow tabs lost");screenshot();
    TabCtrl_SetCurSel(TabTestAccess::tabs(*app),0);NMHDR n{TabTestAccess::tabs(*app),961,TCN_SELCHANGE};SendMessageW(frame,WM_NOTIFY,961,reinterpret_cast<LPARAM>(&n));require(TabTestAccess::id(*app)==1,"overflow selection");cmd(803);break;}
 case 5:{require(popup!=frame,"composite absent");wchar_t text[512]{};SendDlgItemMessageW(popup,101,CB_GETLBTEXT,0,reinterpret_cast<LPARAM>(text));require(std::wstring(text).find(L"[3]")!=std::wstring::npos,"composite tab identity");cmd(900);require(TabTestAccess::id(*app)==1,"modal tab switch");SendMessageW(popup,WM_COMMAND,IDCANCEL,0);break;}
 case 6:{require(TabTestAccess::doc(*app).image().buffer.pixels==source.buffer.pixels&&TabTestAccess::doc(*app).image().icc==source.icc,"composite cancel source changed");
    BOOL disable=TRUE;DwmSetWindowAttribute(frame,DWMWA_TRANSITIONS_FORCEDISABLED,&disable,sizeof(disable));
    ShowWindow(frame,SW_SHOW);SetWindowPos(frame,HWND_TOPMOST,100,100,900,600,SWP_SHOWWINDOW);
    TabTestAccess::fillView(*app);repaint();repaint();require(TabTestAccess::pixel(*app)!=std::array<BYTE,3>{58,52,48},"image was never rendered");
    cmd(197);emptyCanvas();
    SetWindowPos(frame,nullptr,0,0,850,550,SWP_NOMOVE|SWP_NOZORDER);emptyCanvas();
    TabTestAccess::open(*app,folder/L"A/image.png");TabTestAccess::fillView(*app);repaint();repaint();require(TabTestAccess::pixel(*app)!=std::array<BYTE,3>{58,52,48},"reopened image not rendered");
    cmd(104);emptyCanvas();TabTestAccess::resetGraphics(*app);emptyCanvas();
    if(!qa.empty()){WicImageIO io;io.save(qa/L"empty-canvas.bmp",captureScreen(captureBounds(frame,CaptureMode::Window)));}
    passed=true;KillTimer(nullptr,timer);DestroyWindow(frame);break;}
 }}catch(const std::exception& e){fprintf(stderr,"tabs stage %d: %s\n",stage,e.what());KillTimer(nullptr,timer);PostQuitMessage(1);}
}
}
int wmain(int argc,wchar_t** argv){if(argc<3||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);try{folder=std::filesystem::temp_directory_path()/std::format(L"aldibas-tabs-{}",GetCurrentProcessId());std::filesystem::create_directories(folder);struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove_all(p,e);}}cleanup{folder};source=PngImage{ImageBuffer(9,7,_wtoi(argv[1])),_wtoi(argv[2])!=0,{}};source.resolution=ImageResolution{300,150};wchar_t root[MAX_PATH]{};GetWindowsDirectoryW(root,MAX_PATH);std::ifstream profile(std::filesystem::path(root)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);source.icc.assign(std::istreambuf_iterator<char>(profile),{});require(source.icc.size()>128,"ICC fixture");for(size_t i=0;i<source.buffer.pixels.size();++i)source.buffer.pixels[i]=BYTE(i*37+11);if(!source.hasAlpha)for(int y=0;y<7;++y)for(int x=0;x<9;++x){uint16_t a=source.buffer.depth==16?65535:255;memcpy(source.buffer.row(y)+size_t(x)*source.buffer.pixelBytes()+3*(source.buffer.depth/8),&a,source.buffer.depth/8);}
WicImageIO io;std::filesystem::create_directories(folder/L"A");io.save(folder/L"A/image.png",source);
initialMode=argc>3&&std::wstring(argv[3])==L"--initial";
if(argc>3&&!initialMode){qa=argv[3];std::filesystem::create_directories(qa);}MainFrame main;app=&main;SetTimer(nullptr,0,80,drive);auto result=main.run(GetModuleHandleW(nullptr),SW_HIDE,initialMode?(folder/L"A/image.png").c_str():nullptr);CoUninitialize();return passed?result:1;}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}}
