#include "ui/MainFrame.h"
#include "core/ImageGeometry.h"
#include <commctrl.h>
#include <commdlg.h>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>

using namespace aldibas;
namespace aldibas {
struct TabTestAccess {
    static const PngImage& source(const MainFrame& frame) { return frame.tabStore_.document(1).image(); }
    static auto resizePreview(const MainFrame& frame) { return frame.compositeResizePreview_; }
    static bool previewBitmapReady(const MainFrame& frame) { return frame.canvas_.resizeCompositeBitmap_!=nullptr; }
};
}
namespace {
int step{-1},depth{}; bool alpha{},success{};
std::filesystem::path path;
std::optional<PngImage> original,source,expected;
void demand(bool ok,const char* text) { if(!ok) throw std::runtime_error(text); }
void capture(HWND dlg) {
    wchar_t name[32768]{}; if(!GetEnvironmentVariableW(L"ALDIBAS_COMPOSITE_CAPTURE",name,32768)) return;
    RedrawWindow(dlg,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    RECT r{}; GetWindowRect(dlg,&r); const int width=r.right-r.left,height=r.bottom-r.top;
    auto screen=GetDC(nullptr),dc=CreateCompatibleDC(screen);
    BITMAPINFO info{}; info.bmiHeader={sizeof(BITMAPINFOHEADER),width,-height,1,32,BI_RGB};
    void* pixels{}; auto bitmap=CreateDIBSection(screen,&info,DIB_RGB_COLORS,&pixels,nullptr,0); demand(bitmap && dc,"capture bitmap");
    auto old=SelectObject(dc,bitmap); const bool printed=PrintWindow(dlg,dc,PW_RENDERFULLCONTENT)!=FALSE; GdiFlush();
    BITMAPFILEHEADER header{}; header.bfType=0x4d42; header.bfOffBits=sizeof(header)+sizeof(BITMAPINFOHEADER); header.bfSize=header.bfOffBits+width*height*4;
    bool written{};
    if(printed) { std::ofstream out(std::filesystem::path(name),std::ios::binary); written=bool(out.write(reinterpret_cast<char*>(&header),sizeof(header)).write(reinterpret_cast<char*>(&info.bmiHeader),sizeof(BITMAPINFOHEADER)).write(static_cast<char*>(pixels),std::streamsize(width)*height*4)); }
    SelectObject(dc,old); DeleteObject(bitmap); DeleteDC(dc); ReleaseDC(nullptr,screen); demand(printed && written,"dialog capture");
}
HWND frame{},inputWindow{};
MainFrame* app{};
BOOL CALLBACK find(HWND hwnd,LPARAM) { wchar_t name[64]{}; GetClassNameW(hwnd,name,64); if(wcscmp(name,L"Aldibas.Frame")==0) frame=hwnd; return TRUE; }
BOOL CALLBACK findInput(HWND hwnd,LPARAM param) {
    auto dialog=reinterpret_cast<HWND>(param);
    if(GetWindow(hwnd,GW_OWNER)==dialog && (GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&WS_EX_NOREDIRECTIONBITMAP)) inputWindow=hwnd;
    return TRUE;
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD) {
    EnumThreadWindows(GetCurrentThreadId(),find,0); if(!frame) return;
    auto canvas=FindWindowExW(frame,nullptr,L"Aldibas.Canvas",nullptr),dlg=GetLastActivePopup(frame);
    for(int i=0;i<4;++i) {auto next=GetLastActivePopup(dlg); if(next==dlg) break; dlg=next;}
    auto command=[&](int id){SendMessageW(frame,WM_COMMAND,id,0);};
    auto enabled=[&](int id){return (GetMenuState(GetMenu(frame),id,MF_BYCOMMAND)&MF_GRAYED)==0;};
    auto saved=[&](){command(105); WicImageIO io; return io.load(path);};
    auto tick=[&](){SendMessageW(dlg,WM_TIMER,1,0);};
    auto slide=[&](int id,int value) {
        auto slider=GetDlgItem(dlg,id);
        demand(slider!=nullptr,"source size slider missing");
        SendMessageW(slider,TBM_SETPOS,TRUE,value);
        SendMessageW(dlg,WM_HSCROLL,TB_THUMBTRACK,reinterpret_cast<LPARAM>(slider));
    };
    auto drag=[&](int x,int y,bool finish) {
        RECT r{}; GetClientRect(canvas,&r); POINT p{(r.right-9)/2+x,(r.bottom-9)/2+y}; MapWindowPoints(canvas,dlg,&p,1);
        SendMessageW(GetDlgItem(dlg,106),WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(2,2));
        demand(GetCapture()==dlg,"source thumbnail did not capture drag");
        SendMessageW(dlg,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(p.x,p.y));
        if(finish) SendMessageW(dlg,WM_LBUTTONUP,0,MAKELPARAM(p.x,p.y));
    };
    try {
        switch(step++) {
        case -1:
            demand(enabled(803),"file composition unavailable with one document");
            PostMessageW(frame,WM_COMMAND,803,0); break;
        case 0:
            demand(dlg!=frame && GetDlgItem(dlg,111) && !IsWindowEnabled(GetDlgItem(dlg,IDOK)),"empty source dialog");
            demand(!IsWindowEnabled(GetDlgItem(dlg,113)),"resize available without a source");
            SendMessageW(dlg,WM_COMMAND,IDCANCEL,0); break;
        case 1:
            // The duplicate is an independent source document, while the saved original is the destination.
            command(199); command(130); command(900);
            command(131); command(116);
            demand(!enabled(116) && enabled(117) && enabled(803),"setup/source availability");
            PostMessageW(frame,WM_COMMAND,803,0); break;
        case 2:
            demand(dlg!=frame && GetDlgItem(dlg,108) && !IsWindowEnabled(frame),"composite dialog missing");
            demand(SendDlgItemMessageW(dlg,101,CB_GETCOUNT,0,0)==1,"source document list");
            SetDlgItemInt(dlg,102,UINT(-2),TRUE); SetDlgItemInt(dlg,103,3,TRUE); SetDlgItemInt(dlg,104,37,FALSE);
            SendDlgItemMessageW(dlg,105,CB_SETCURSEL,3,0); CheckDlgButton(dlg,107,BST_CHECKED); tick();
            demand(IsWindowEnabled(GetDlgItem(dlg,IDOK)),"valid settings rejected");
            SetDlgItemTextW(dlg,102,L"-"); tick(); demand(!IsWindowEnabled(GetDlgItem(dlg,IDOK)),"invalid coordinate accepted");
            SetDlgItemInt(dlg,102,UINT(-2),TRUE); tick();
            SendMessageW(GetDlgItem(dlg,102),WM_KEYDOWN,VK_RETURN,0); SendMessageW(GetDlgItem(dlg,102),WM_CHAR,VK_RETURN,0);
            command(130); // A direct reentrant command must not modify the modal destination.
            break;
        case 3:
            demand(IsWindow(dlg) && !IsWindowEnabled(frame),"Enter applied from numeric edit");
            inputWindow=nullptr; EnumThreadWindows(GetCurrentThreadId(),findInput,reinterpret_cast<LPARAM>(dlg));
            demand(inputWindow && IsWindow(inputWindow),"composite input window missing");
            capture(dlg);
            drag(2,1,false); demand(GetDlgItemInt(dlg,102,nullptr,TRUE)==2 && GetDlgItemInt(dlg,103,nullptr,TRUE)==1,"drag/image coordinates");
            ReleaseCapture(); demand(int(GetDlgItemInt(dlg,102,nullptr,TRUE))==-2 && GetDlgItemInt(dlg,103,nullptr,TRUE)==3,"capture loss did not restore position");
            drag(1,-1,true); demand(GetCapture()!=dlg && GetDlgItemInt(dlg,102,nullptr,TRUE)==1 && int(GetDlgItemInt(dlg,103,nullptr,TRUE))==-1,"drag placement");
            {
                CheckDlgButton(dlg,112,BST_CHECKED);
                RECT r{}; GetClientRect(canvas,&r); const int ox=(r.right-9)/2,oy=(r.bottom-9)/2;
                SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(ox+3,oy+1));
                demand(GetCapture()==dlg,"placed source did not capture drag");
                demand(!IsWindowEnabled(GetDlgItem(dlg,112)),"frame mode changed during drag");
                POINT p{ox+6,oy+4}; MapWindowPoints(canvas,dlg,&p,1);
                SendMessageW(dlg,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(p.x,p.y));
                SendMessageW(dlg,WM_LBUTTONUP,0,MAKELPARAM(p.x,p.y));
                demand(IsWindowEnabled(GetDlgItem(dlg,112)),"frame mode remained disabled");
                demand(int(GetDlgItemInt(dlg,102,nullptr,TRUE))==4 && int(GetDlgItemInt(dlg,103,nullptr,TRUE))==2,"placed source offset changed");
                SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(ox+5,oy+3));
                demand(GetCapture()==dlg,"placed source could not be dragged again");
                p={ox+7,oy+4}; MapWindowPoints(canvas,dlg,&p,1);
                SendMessageW(dlg,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(p.x,p.y));
                ReleaseCapture();
                demand(int(GetDlgItemInt(dlg,102,nullptr,TRUE))==4 && int(GetDlgItemInt(dlg,103,nullptr,TRUE))==2,"placed source capture loss did not restore position");
                drag(2,1,false);
                SendMessageW(dlg,WM_COMMAND,IDCANCEL,0);
                demand(IsWindow(dlg) && GetCapture()!=dlg && IsWindowEnabled(GetDlgItem(dlg,112)),"frame drag cancel closed dialog or kept capture");
                demand(int(GetDlgItemInt(dlg,102,nullptr,TRUE))==4 && int(GetDlgItemInt(dlg,103,nullptr,TRUE))==2,"frame drag cancel did not restore position");
                drag(2,1,false);
                POINT outside{-1,-1}; MapWindowPoints(canvas,dlg,&outside,1);
                SendMessageW(dlg,WM_LBUTTONUP,0,MAKELPARAM(outside.x,outside.y));
                demand(GetCapture()!=dlg && int(GetDlgItemInt(dlg,102,nullptr,TRUE))==4 && int(GetDlgItemInt(dlg,103,nullptr,TRUE))==2,"outside drop did not restore position");
                drag(0,0,true);
                demand(int(GetDlgItemInt(dlg,102,nullptr,TRUE))==0 && int(GetDlgItemInt(dlg,103,nullptr,TRUE))==0,"frame thumbnail placement failed after cancellation");
                SendMessageW(GetDlgItem(dlg,106),WM_LBUTTONDBLCLK,MK_LBUTTON,MAKELPARAM(2,2));
                demand(GetCapture()==dlg,"thumbnail double-click did not start drag");
                p={ox+2,oy+1}; MapWindowPoints(canvas,dlg,&p,1);
                SendMessageW(dlg,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(p.x,p.y));
                SendMessageW(dlg,WM_LBUTTONUP,0,MAKELPARAM(p.x,p.y));
                demand(int(GetDlgItemInt(dlg,102,nullptr,TRUE))==2 && int(GetDlgItemInt(dlg,103,nullptr,TRUE))==1,"thumbnail double-click drag position");
                SendMessageW(canvas,WM_LBUTTONDBLCLK,MK_LBUTTON,MAKELPARAM(ox+3,oy+2));
                demand(GetCapture()==dlg,"canvas double-click did not start drag");
                SendMessageW(dlg,WM_COMMAND,IDCANCEL,0);
                demand(GetCapture()!=dlg && int(GetDlgItemInt(dlg,102,nullptr,TRUE))==2 && int(GetDlgItemInt(dlg,103,nullptr,TRUE))==1,"double-click drag cancel did not restore position");
            }
            SendMessageW(dlg,WM_COMMAND,IDCANCEL,0); break;
        case 4:
            demand(inputWindow && !IsWindow(inputWindow),"composite input window survived dialog");
            demand(saved().buffer.pixels==original->buffer.pixels && !enabled(116) && enabled(117),"preview/cancel changed original/Redo");
            PostMessageW(frame,WM_COMMAND,803,0); break;
        case 5:
            SetDlgItemInt(dlg,102,UINT(-2),TRUE); SetDlgItemInt(dlg,103,3,TRUE); SetDlgItemInt(dlg,104,37,FALSE);
            SendDlgItemMessageW(dlg,105,CB_SETCURSEL,3,0); CheckDlgButton(dlg,107,BST_CHECKED); tick();
            demand(GetDlgItemInt(dlg,113,nullptr,FALSE)==9 && GetDlgItemInt(dlg,115,nullptr,FALSE)==9,
                "original dimensions missing from the composite dialog");
            demand(SendDlgItemMessageW(dlg,117,CB_GETCOUNT,0,0)==5,"source resampling choices");
            slide(118,13);
            demand(GetDlgItemInt(dlg,113,nullptr,FALSE)==13 && GetDlgItemInt(dlg,115,nullptr,FALSE)==13,
                "width slider did not preserve aspect ratio");
            tick();
            demand(TabTestAccess::resizePreview(*app)==GeometrySize{13,13},"width slider did not update the canvas");
            SendMessageW(canvas,WM_PAINT,0,0);
            demand(TabTestAccess::previewBitmapReady(*app),"live composite preview did not render");
            demand(int(GetDlgItemInt(dlg,102,nullptr,TRUE))==-2 && GetDlgItemInt(dlg,103,nullptr,TRUE)==3,
                "source resize moved the anchor");
            CheckDlgButton(dlg,116,BST_UNCHECKED);
            SetDlgItemInt(dlg,115,0,FALSE); tick();
            demand(!IsWindowEnabled(GetDlgItem(dlg,IDOK)) &&
                TabTestAccess::resizePreview(*app)==GeometrySize{13,13},"invalid dimensions replaced the preview");
            SetDlgItemInt(dlg,115,1000000000,FALSE); tick();
            demand(!IsWindowEnabled(GetDlgItem(dlg,IDOK)),"oversized source accepted");
            slide(119,7); tick();
            demand(IsWindowEnabled(GetDlgItem(dlg,IDOK)) &&
                TabTestAccess::resizePreview(*app)==GeometrySize{13,7},"height slider did not resize independently");
            SetDlgItemInt(dlg,113,14,FALSE); tick();
            demand(SendDlgItemMessageW(dlg,118,TBM_GETPOS,0,0)==14 &&
                TabTestAccess::resizePreview(*app)==GeometrySize{14,7},"numeric width did not update slider and preview");
            SendMessageW(dlg,WM_COMMAND,IDOK,0);
            demand(!IsWindowEnabled(GetDlgItem(dlg,113)),"resize controls remained enabled during rendering");
            SendMessageW(dlg,WM_COMMAND,IDCANCEL,0); break;
        case 6:
            if(dlg!=frame) { --step; break; }
            demand(!TabTestAccess::resizePreview(*app) && saved().buffer.pixels==original->buffer.pixels &&
                !enabled(116) && enabled(117),"cancelled resize changed document or Redo");
            PostMessageW(frame,WM_COMMAND,803,0); break;
        case 7:
            demand(dlg!=frame && GetDlgItemInt(dlg,113,nullptr,FALSE)==9,"reopened composite kept cancelled size");
            SetDlgItemInt(dlg,102,UINT(-2),TRUE); SetDlgItemInt(dlg,103,3,TRUE); SetDlgItemInt(dlg,104,37,FALSE);
            SendDlgItemMessageW(dlg,105,CB_SETCURSEL,3,0); CheckDlgButton(dlg,107,BST_CHECKED);
            CheckDlgButton(dlg,116,BST_UNCHECKED);
            SetDlgItemInt(dlg,113,13,FALSE); SetDlgItemInt(dlg,115,7,FALSE); tick();
            SendDlgItemMessageW(dlg,117,CB_SETCURSEL,4,0);
            SendMessageW(dlg,WM_COMMAND,109,0); RedrawWindow(canvas,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW);
            SendMessageW(dlg,WM_COMMAND,IDOK,0); break;
        case 8: {
            if(dlg!=frame) { --step; break; }
            auto result=saved(); demand(result.buffer.width==13 && result.buffer.height==10 && result.hasAlpha && result.buffer.pixels==expected->buffer.pixels,"resized composite result/expanded alpha");
            const auto& sourceTab=TabTestAccess::source(*app);
            demand(sourceTab.buffer.width==9 && sourceTab.buffer.height==9 && sourceTab.buffer.pixels==source->buffer.pixels,
                "resizing the composite source modified its tab");
            demand(enabled(116) && !enabled(117),"composite Undo/Redo availability");
            command(116); demand(!enabled(116) && saved().buffer.pixels==original->buffer.pixels,"composite must be one undo");
            command(117); demand(saved().buffer.pixels==expected->buffer.pixels,"composite redo");
            command(116); saved();
            // Selected composition uses the common mask and prevents expansion.
            command(902); RECT r{}; GetClientRect(canvas,&r); int ox=(r.right-9)/2,oy=(r.bottom-9)/2;
            SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(ox+2,oy+2)); SendMessageW(canvas,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(ox+7,oy+7)); SendMessageW(canvas,WM_LBUTTONUP,0,MAKELPARAM(ox+7,oy+7));
            PostMessageW(frame,WM_COMMAND,803,0); break;
        }
        case 9:
            demand(!IsWindowEnabled(GetDlgItem(dlg,107)),"selection did not fix canvas size");
            SendMessageW(dlg,WM_COMMAND,IDOK,0); break;
        case 10: {
            auto result=saved(); CompositeOptions o; o.mask={{2,2,7,7}};
            auto masked=compositeTile(*original,*source,o,{0,0,9,9});
            demand(result.buffer.pixels==masked.buffer.pixels,"selection mask not applied");
            success=true; KillTimer(nullptr,timer); DestroyWindow(frame); break;
        }
        default: throw std::runtime_error("composite workflow timeout");
        }
    } catch(const std::exception& ex) { std::fprintf(stderr,"composite step %d: %s\n",step,ex.what()); KillTimer(nullptr,timer); PostQuitMessage(1); }
}
}
int wmain(int argc,wchar_t** argv) {
    if(argc!=3 || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    depth=_wtoi(argv[1]); alpha=_wtoi(argv[2])!=0;
    path=std::filesystem::temp_directory_path()/std::format(L"aldibas-composite-ui-{}.png",GetCurrentProcessId());
    struct Cleanup { ~Cleanup(){DeleteFileW(path.c_str());} } cleanup;
    int result=1;
    try {
        original.emplace(PngImage{ImageBuffer(9,9,depth),alpha,{}}); const unsigned max=depth==16?65535:255;
        for(int y=0;y<9;++y) for(int x=0;x<9;++x) for(int c=0;c<4;++c) {
            unsigned value=c==3?(!alpha?max:unsigned((x+y)%3)*max/2):unsigned(x*123+y*37+c*71)%max;
            std::memcpy(original->buffer.row(y)+size_t(x)*original->buffer.pixelBytes()+c*depth/8,&value,depth/8);
        }
        ImageDocument flipped(*original,{}); flipped.transform(Transform::FlipH); source.emplace(flipped.image());
        const auto resized=renderResize(*source,13,7,Resampling::Lanczos3);
        expected.emplace(compositeTile(*original,resized,{-2,3,37,BlendMode::Multiply,true},{-2,0,11,10}));
        WicImageIO io; io.save(path,*original); demand(SetTimer(nullptr,0,100,drive)!=0,"UI timer");
        { MainFrame frameInstance; app=&frameInstance; result=frameInstance.run(GetModuleHandleW(nullptr),SW_HIDE,path.c_str()); }
    } catch(const std::exception& ex) { std::fprintf(stderr,"%s\n",ex.what()); success=false; }
    CoUninitialize(); return success?result:1;
}
