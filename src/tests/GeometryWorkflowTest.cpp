#include "ui/MainFrame.h"
#include "core/ImageGeometry.h"
#include <commctrl.h>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
namespace aldibas {struct GeometryTestAccess {
    static const ImageDocument& doc(MainFrame& a){return *a.document_;}
    static void seed(MainFrame& a){a.document_->transform(Transform::FlipH);a.document_->undo();a.document_->jpegOptions.quality=73;a.fitView_=false;a.view_={17,31,2};a.setSelection({{1,1,5,4},true});a.paintColors_.background={0x1234,0xabcd,0x5678};a.refresh();}
    static bool view(MainFrame& a){return a.view_.x==17&&a.view_.y==31&&a.view_.scale==2&&a.selection_.right==5&&a.currentEllipse_;}
    static size_t count(MainFrame& a){return a.tabStore_.size();}
    static void budget(MainFrame& a){a.document_->clearHistory();a.document_->setHistoryLimit(a.document_->image().buffer.pixels.size());a.document_->transform(Transform::FlipH);a.document_->undo();}
};}
using namespace aldibas;
namespace {
MainFrame* app{};HWND frame{};int stage{},ticks{};bool passed{};std::filesystem::path path,qa;std::optional<PngImage> original;
void require(bool v,const char* text){if(!v)throw std::runtime_error(text);}
BOOL CALLBACK find(HWND h,LPARAM){wchar_t c[64]{};GetClassNameW(h,c,64);if(wcscmp(c,L"Aldibas.Frame")==0)frame=h;return TRUE;}
void unchanged(){const auto& d=GeometryTestAccess::doc(*app);require(d.image().buffer.pixels==original->buffer.pixels&&d.image().icc==original->icc&&d.image().resolution==original->resolution&&d.image().hasAlpha==original->hasAlpha&&d.path()==path&&!d.dirty()&&d.canRedo()&&d.jpegOptions.quality==73,"cancel/failure changed document/history/settings");}
void matches(const PngImage& expected){const auto& d=GeometryTestAccess::doc(*app);const auto& im=d.image();require(im.buffer.width==expected.buffer.width&&im.buffer.height==expected.buffer.height&&im.buffer.depth==expected.buffer.depth&&im.buffer.pixels==expected.buffer.pixels&&im.hasAlpha==expected.hasAlpha&&im.icc==expected.icc&&im.resolution==expected.resolution&&d.path()==path&&d.jpegOptions.quality==73&&d.canUndo()&&!d.canRedo(),"UI geometry result/settings mismatch");}
void method(HWND h,int row){SendDlgItemMessageW(h,104,CB_SETCURSEL,row,0);SendMessageW(h,WM_COMMAND,MAKEWPARAM(104,CBN_SELCHANGE),0);}
void capture(HWND h,const wchar_t* name){
    if(qa.empty())return;RECT r{};GetWindowRect(h,&r);const int width=r.right-r.left,height=r.bottom-r.top;
    auto window=GetWindowDC(h),dc=CreateCompatibleDC(window);BITMAPINFO info{};info.bmiHeader={sizeof(BITMAPINFOHEADER),width,-height,1,32,BI_RGB};void* bits{};auto bitmap=CreateDIBSection(window,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    require(dc&&bitmap&&bits,"dialog capture allocation");auto old=SelectObject(dc,bitmap);PngImage shot{ImageBuffer(width,height,8),false,{}};
    const bool printed=PrintWindow(h,dc,PW_RENDERFULLCONTENT)!=FALSE;GdiFlush();if(printed)memcpy(shot.buffer.pixels.data(),bits,shot.buffer.pixels.size());SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);ReleaseDC(h,window);require(printed,"native dialog print failed");
    for(size_t i=3;i<shot.buffer.pixels.size();i+=4)shot.buffer.pixels[i]=255;WicImageIO io;io.save(qa/name,shot);
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){EnumThreadWindows(GetCurrentThreadId(),find,0);if(!frame)return;auto cmd=[&](int id){SendMessageW(frame,WM_COMMAND,id,0);};const auto child=GetLastActivePopup(frame);
    try{require(++ticks<500,"geometry workflow timeout");switch(stage++){
    case 0:GeometryTestAccess::seed(*app);cmd(132);break;
    case 1:{require(child!=frame&&SendDlgItemMessageW(child,104,CB_GETCOUNT,0,0)==5,"resize method list");SetDlgItemTextW(child,101,L"0");require(!IsWindowEnabled(GetDlgItem(child,IDOK)),"zero width accepted");SetDlgItemInt(child,101,10,FALSE);require(GetDlgItemInt(child,102,nullptr,FALSE)==8,"aspect ratio update");SetDlgItemInt(child,102,5,FALSE);require(GetDlgItemInt(child,101,nullptr,FALSE)==6,"original ratio update");method(child,4);cmd(199);cmd(115);unchanged();require(GeometryTestAccess::count(*app)==1&&!IsWindowEnabled(frame)&&GeometryTestAccess::view(*app),"geometry modal reentry/view");SendMessageW(child,WM_CLOSE,0,0);break;}
    case 2:unchanged();require(GeometryTestAccess::view(*app),"cancel changed selection/view");cmd(132);break;
    case 3:SendMessageW(GetDlgItem(child,103),BM_CLICK,0,0);SetDlgItemInt(child,101,6,FALSE);SetDlgItemInt(child,102,4,FALSE);method(child,3);capture(child,L"resize.png");SendMessageW(child,WM_COMMAND,IDOK,0);break;
    case 4:if(child!=frame){--stage;break;}matches(renderResize(*original,6,4,Resampling::Bicubic));cmd(116);unchanged();require(!GeometryTestAccess::doc(*app).canUndo(),"resize created multiple undo records");cmd(117);matches(renderResize(*original,6,4,Resampling::Bicubic));cmd(116);cmd(133);break;
    case 5:{require(child!=frame&&SendDlgItemMessageW(child,104,CB_GETCOUNT,0,0)==3,"rotation method list");for(auto value:{L"",L"nan",L"361",L"90x"}){SetDlgItemTextW(child,101,value);require(!IsWindowEnabled(GetDlgItem(child,IDOK)),"invalid angle accepted");}SetDlgItemTextW(child,101,L"89");NMUPDOWN n{};n.hdr.hwndFrom=GetDlgItem(child,201);n.hdr.code=UDN_DELTAPOS;n.iDelta=-1;SendMessageW(child,WM_NOTIFY,201,reinterpret_cast<LPARAM>(&n));require(GetDlgItemInt(child,101,nullptr,FALSE)==90,"angle spin");SendMessageW(child,WM_COMMAND,IDOK,0);break;}
    case 6:if(child!=frame){--stage;break;}matches(renderRotation(*original,{90}));cmd(116);unchanged();require(!GeometryTestAccess::doc(*app).canUndo(),"rotation created multiple undo records");cmd(133);break;
    case 7:SetDlgItemTextW(child,101,L"33");method(child,1);capture(child,L"rotation.png");SendMessageW(child,WM_COMMAND,IDOK,0);break;
    case 8:if(child!=frame){--stage;break;}matches(renderRotation(*original,{33,Resampling::Bilinear,true,{0x1234,0xabcd,0x5678}}));cmd(116);unchanged();cmd(133);break;
    case 9:SetDlgItemTextW(child,101,L"-23");CheckDlgButton(child,103,BST_UNCHECKED);method(child,0);SendMessageW(child,WM_COMMAND,IDOK,0);break;
    case 10:if(child!=frame){--stage;break;}matches(renderRotation(*original,{-23,Resampling::Nearest,false,{0x1234,0xabcd,0x5678}}));cmd(116);unchanged();cmd(133);break;
    case 11:SetDlgItemTextW(child,101,L"360");SendMessageW(child,WM_COMMAND,IDOK,0);break;
    case 12:unchanged();GeometryTestAccess::budget(*app);unchanged();cmd(133);break;
    case 13:SetDlgItemTextW(child,101,L"45");require(!IsWindowEnabled(GetDlgItem(child,IDOK)),"over-budget rotation accepted");SendMessageW(child,WM_COMMAND,IDCANCEL,0);break;
    case 14:unchanged();passed=true;KillTimer(nullptr,timer);DestroyWindow(frame);break;
    }}catch(const std::exception& e){fprintf(stderr,"geometry UI stage %d: %s\n",stage,e.what());KillTimer(nullptr,timer);PostQuitMessage(1);}
}
}
int wmain(int argc,wchar_t** argv){if(argc<3||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;try{
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);auto folder=std::filesystem::temp_directory_path()/std::format(L"aldibas-geometry-ui-{}",GetCurrentProcessId());std::filesystem::create_directories(folder);struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove_all(p,e);}}cleanup{folder};
    PngImage im{ImageBuffer(9,7,_wtoi(argv[1])),_wtoi(argv[2])!=0,{}};for(size_t i=0;i<im.buffer.pixels.size();++i)im.buffer.pixels[i]=uint8_t(i*37+11);if(!im.hasAlpha)for(int y=0;y<7;++y)for(int x=0;x<9;++x)memset(im.buffer.row(y)+size_t(x)*im.buffer.pixelBytes()+3*(im.buffer.depth/8),255,im.buffer.depth/8);im.resolution=ImageResolution{300,150};wchar_t root[MAX_PATH]{};GetWindowsDirectoryW(root,MAX_PATH);std::ifstream f(std::filesystem::path(root)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);im.icc.assign(std::istreambuf_iterator<char>(f),{});require(im.icc.size()>128,"ICC fixture");path=folder/L"input.png";WicImageIO io;io.save(path,im);original.emplace(io.load(path));std::filesystem::path config;if(argc>3){qa=argv[3];std::filesystem::create_directories(qa);}if(argc>4){config=folder/L"settings.ini";AppSettings settings;settings.font.points=_wtoi(argv[4]);saveAppSettings(config,settings);}MainFrame main(config);app=&main;SetTimer(nullptr,0,70,drive);auto result=main.run(GetModuleHandleW(nullptr),SW_HIDE,path.c_str());CoUninitialize();return passed?result:1;
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}}
