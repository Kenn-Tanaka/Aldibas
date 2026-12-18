#include "ui/MainFrame.h"
#include <commctrl.h>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <shellapi.h>
#include <shlobj.h>

using namespace aldibas;
namespace {
int step{},depth{},entry{}; bool alpha{},success{};
HWND frame{},panel{},dialog{};
std::filesystem::path path,secondPath;
std::optional<PngImage> original,expected;
void require(bool v,const char* what) {if(!v) throw std::runtime_error(what);}
BOOL CALLBACK find(HWND hwnd,LPARAM) {
    wchar_t name[128]{},title[128]{}; GetClassNameW(hwnd,name,128); GetWindowTextW(hwnd,title,128);
    if(wcscmp(name,L"Aldibas.Frame")==0) frame=hwnd;
    if(wcscmp(title,L"選択範囲")==0) panel=hwnd;
    if(wcscmp(title,L"フィルタ")==0) dialog=hwnd;
    return TRUE;
}
void capture(HWND dlg) {
    wchar_t name[32768]{}; if(!GetEnvironmentVariableW(L"ALDIBAS_FILTER_CAPTURE",name,32768)) return;
    RedrawWindow(dlg,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    RECT r{}; GetWindowRect(dlg,&r); const int width=r.right-r.left,height=r.bottom-r.top;
    auto screen=GetDC(nullptr),dc=CreateCompatibleDC(screen);
    BITMAPINFO info{}; info.bmiHeader={sizeof(BITMAPINFOHEADER),width,-height,1,32,BI_RGB};
    void* pixels{}; auto bitmap=CreateDIBSection(screen,&info,DIB_RGB_COLORS,&pixels,nullptr,0); require(bitmap && dc,"capture bitmap");
    auto old=SelectObject(dc,bitmap); const bool printed=PrintWindow(dlg,dc,PW_RENDERFULLCONTENT)!=FALSE; GdiFlush();
    BITMAPFILEHEADER header{}; header.bfType=0x4d42; header.bfOffBits=sizeof(header)+sizeof(BITMAPINFOHEADER); header.bfSize=header.bfOffBits+width*height*4;
    bool written{};
    if(printed) {std::ofstream out(std::filesystem::path(name),std::ios::binary); written=bool(out.write(reinterpret_cast<char*>(&header),sizeof(header)).write(reinterpret_cast<char*>(&info.bmiHeader),sizeof(BITMAPINFOHEADER)).write(static_cast<char*>(pixels),std::streamsize(width)*height*4));}
    SelectObject(dc,old); DeleteObject(bitmap); DeleteDC(dc); ReleaseDC(nullptr,screen); require(printed && written,"filter capture");
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD) {
    dialog=nullptr; panel=nullptr; EnumThreadWindows(GetCurrentThreadId(),find,0); if(!frame) return;
    auto canvas=FindWindowExW(frame,nullptr,L"Aldibas.Canvas",nullptr);
    auto command=[&](int id){SendMessageW(frame,WM_COMMAND,id,0);};
    auto enabled=[&](int id){return (GetMenuState(GetMenu(frame),id,MF_BYCOMMAND)&MF_GRAYED)==0;};
    auto saved=[&](){command(105); WicImageIO io; return io.load(path);};
    auto tick=[&](){SendMessageW(dialog,WM_TIMER,1,0);};
    auto choose=[&](int id,int selection){SendDlgItemMessageW(dialog,id,CB_SETCURSEL,selection,0); SendMessageW(dialog,WM_COMMAND,MAKEWPARAM(id,CBN_SELCHANGE),reinterpret_cast<LPARAM>(GetDlgItem(dialog,id)));};
    try {
        switch(step++) {
        case 0:
            command(130); command(116); require(!enabled(116) && enabled(117),"redo setup");
            PostMessageW(frame,WM_COMMAND,407,0); break;
        case 1:
            require(dialog && !IsWindowEnabled(frame) && SendDlgItemMessageW(dialog,101,CB_GETCURSEL,0,0)==8,"filter menu entry");
            require(!IsWindowVisible(GetDlgItem(dialog,1000)),"standard filter shows custom fields");
            SetDlgItemInt(dialog,103,101,FALSE); tick(); require(!IsWindowEnabled(GetDlgItem(dialog,IDOK)),"invalid amount accepted");
            SetDlgItemInt(dialog,103,37,FALSE); tick();
            CheckDlgButton(dialog,114,BST_UNCHECKED); SendMessageW(dialog,WM_COMMAND,114,0);
            command(130); PostMessageW(GetDlgItem(dialog,103),WM_KEYDOWN,VK_RETURN,0); PostMessageW(GetDlgItem(dialog,103),WM_CHAR,VK_RETURN,0); break;
        case 2:
            require(dialog && !IsWindowEnabled(frame),"numeric Enter applied filter");
            SendMessageW(dialog,WM_COMMAND,IDCANCEL,0); break;
        case 3:
            require(saved().buffer.pixels==original->buffer.pixels && !enabled(116) && enabled(117),"cancel changed pixels/history");
            command(903); {
                RECT r{}; GetClientRect(canvas,&r); const int x=(r.right-9)/2,y=(r.bottom-9)/2;
                SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x+2,y+2)); SendMessageW(canvas,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(x+8,y+8)); SendMessageW(canvas,WM_LBUTTONUP,0,MAKELPARAM(x+8,y+8));
            }
            command(905); PostMessageW(frame,WM_COMMAND,411,0); break;
        case 4:
            if(!dialog || !IsWindowVisible(dialog)) {--step; break;}
            require(dialog && panel && !IsWindowEnabled(panel),"selection panel active during modal filter");
            require(IsWindowVisible(GetDlgItem(dialog,1008)) && !IsWindowVisible(GetDlgItem(dialog,1048)) && GetDlgItemInt(dialog,1008,nullptr,FALSE)==1,"3x3 identity default");
            choose(102,1); require(IsWindowVisible(GetDlgItem(dialog,1032)) && GetDlgItemInt(dialog,1016,nullptr,FALSE)==1,"5x5 grid reset");
            choose(102,2); require(IsWindowVisible(GetDlgItem(dialog,1048)) && GetDlgItemInt(dialog,1024,nullptr,FALSE)==1,"7x7 grid reset");
            for(int i=0;i<49;++i) SetDlgItemTextW(dialog,1000+i,L"1");
            SendMessageW(dialog,WM_COMMAND,113,0); require(GetDlgItemInt(dialog,110,nullptr,FALSE)==49,"automatic divisor");
            SetDlgItemTextW(dialog,110,L"0"); tick(); require(!IsWindowEnabled(GetDlgItem(dialog,IDOK)),"zero divisor accepted");
            SetDlgItemTextW(dialog,110,L"49"); SetDlgItemTextW(dialog,1000,L"nan"); tick(); require(!IsWindowEnabled(GetDlgItem(dialog,IDOK)),"NaN coefficient accepted");
            SetDlgItemTextW(dialog,1000,L"1"); SetDlgItemTextW(dialog,111,L"-10.5"); SetDlgItemInt(dialog,103,37,FALSE);
            CheckDlgButton(dialog,105,BST_UNCHECKED); tick();
            require(IsWindowEnabled(GetDlgItem(dialog,IDOK)),"valid matrix rejected");
            PostMessageW(GetDlgItem(dialog,1000),WM_KEYDOWN,VK_RETURN,0); PostMessageW(GetDlgItem(dialog,1000),WM_CHAR,VK_RETURN,0); break;
        case 5:
            require(dialog,"matrix Enter applied"); capture(dialog);
            RedrawWindow(canvas,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW);
            SendMessageW(dialog,WM_COMMAND,IDOK,0); break;
        case 6: {
            if(dialog) {--step; break;} // Apply completes asynchronously.
            FilterOptions o; o.kind=FilterKind::Custom; o.size=7; o.coefficients.fill(1); o.divisor=49; o.bias=-10.5; o.amount=37; o.channels={true,false,true}; o.mask={{2,2,8,8},true};
            expected.emplace(filterTile(*original,o,{0,0,9,9})); auto result=saved();
            require(result.buffer.pixels==expected->buffer.pixels && result.icc==original->icc && result.hasAlpha==alpha,"custom filter/mask/metadata");
            require(panel && IsWindowEnabled(panel) && enabled(120),"selection/panel not restored after filter");
            command(116); require(!enabled(116) && saved().buffer.pixels==original->buffer.pixels,"filter not one undo");
            command(117); require(saved().buffer.pixels==expected->buffer.pixels,"filter redo"); command(116); saved(); command(122);
            PostMessageW(frame,WM_COMMAND,406,0); break;
        }
        case 7:
            require(dialog && IsWindowEnabled(GetDlgItem(dialog,109)),"noise entry/options");
            SetDlgItemInt(dialog,107,20,FALSE); SendMessageW(dialog,WM_COMMAND,109,0);
            SendMessageW(dialog,WM_COMMAND,IDOK,0); break;
        case 8: {
            if(dialog) {--step; break;}
            FilterOptions o; o.kind=FilterKind::Noise; o.parameter=20; o.seed+=0x9e3779b9u;
            auto expectedNoise=filterTile(*original,o,{0,0,9,9});
            require(saved().buffer.pixels==expectedNoise.buffer.pixels,"noise preview seed/commit mismatch");
            command(116); saved(); step=9; break;
        }
        case 9: {
            const int commands[]{402,403,404,414,405,406,410,409,407,415,411,416,417,418};
            if(entry==14) {PostMessageW(frame,WM_COMMAND,408,0); step=11; break;}
            require(enabled(commands[entry]),"filter entry disabled with image");
            PostMessageW(frame,WM_COMMAND,commands[entry],0); break;
        }
        case 10:
            require(dialog && SendDlgItemMessageW(dialog,101,CB_GETCURSEL,0,0)==entry,"filter entry selects wrong kind");
            if(entry==10) {SendMessageW(dialog,WM_COMMAND,112,0); require(GetDlgItemInt(dialog,1008,nullptr,FALSE)==1,"identity reset button");}
            SendMessageW(dialog,WM_COMMAND,IDCANCEL,0); ++entry; step=9; break;
        case 11: {
            auto tone=GetLastActivePopup(frame); wchar_t title[32]{}; GetWindowTextW(tone,title,32);
            require(wcscmp(title,L"色調整")==0,"brightness compatibility command");
            SendMessageW(tone,WM_COMMAND,IDCANCEL,0); break;
        }
        case 12: {
            require(saved().buffer.pixels==original->buffer.pixels,"menu/compatibility cancellation changed original");
            secondPath=path.parent_path()/std::format(L"aldibas-filter-sibling-{}.png",GetCurrentProcessId());
            std::filesystem::copy_file(path,secondPath,std::filesystem::copy_options::overwrite_existing);
            const auto name=secondPath.wstring();const auto memory=GlobalAlloc(GHND,sizeof(DROPFILES)+(name.size()+2)*sizeof(wchar_t));require(memory!=nullptr,"sibling drop allocation");
            auto* drop=static_cast<DROPFILES*>(GlobalLock(memory));require(drop!=nullptr,"sibling drop lock");drop->pFiles=sizeof(DROPFILES);drop->fWide=TRUE;memcpy(reinterpret_cast<BYTE*>(drop)+sizeof(DROPFILES),name.c_str(),(name.size()+1)*sizeof(wchar_t));GlobalUnlock(memory);
            SendMessageW(frame,WM_DROPFILES,reinterpret_cast<WPARAM>(memory),0);command(900);
            auto tabs=FindWindowExW(frame,nullptr,WC_TABCONTROLW,nullptr);require(TabCtrl_GetItemCount(tabs)==2&&TabCtrl_GetCurSel(tabs)==0,"SG sibling setup");
            PostMessageW(frame,WM_COMMAND,417,0);break;
        }
        case 13: {
            require(dialog&&SendDlgItemMessageW(dialog,101,CB_GETCURSEL,0,0)==12,"SG detail menu entry");
            command(900);command(199);command(104);command(130);
            auto tabs=FindWindowExW(frame,nullptr,WC_TABCONTROLW,nullptr);require(TabCtrl_GetItemCount(tabs)==2&&TabCtrl_GetCurSel(tabs)==0,"SG modal changed/switched/closed tabs");
            choose(125,5);choose(123,1);SetDlgItemTextW(dialog,132,L"2");tick();
            FilterOptions o;setSgDetail(o,SgOperation::Gradient,SgDegree::Quartic);o.sgGain=2;expected.emplace(filterTile(*original,o,{0,0,9,9}));
            SendMessageW(dialog,WM_COMMAND,IDOK,0);break;
        }
        case 14: {
            if(dialog){--step;break;}
            require(saved().buffer.pixels==expected->buffer.pixels,"SG actual document/preview mismatch");
            command(116);require(!enabled(116)&&enabled(117)&&saved().buffer.pixels==original->buffer.pixels,"SG not one Undo");
            command(117);require(saved().buffer.pixels==expected->buffer.pixels,"SG actual document Redo");command(116);saved();
            command(900);command(105);auto sibling=WicImageIO{}.load(secondPath);require(sibling.buffer.pixels==original->buffer.pixels&&sibling.icc==original->icc&&sibling.hasAlpha==alpha,"SG changed sibling document");
            command(900);PostMessageW(frame,WM_COMMAND,417,0);break;
        }
        case 15:
            require(dialog,"SG cancel menu entry");command(900);SendMessageW(dialog,WM_COMMAND,IDCANCEL,0);break;
        case 16:
            require(saved().buffer.pixels==original->buffer.pixels&&!enabled(116)&&enabled(117),"SG cancel lost original/Redo");
            PostMessageW(frame,WM_COMMAND,418,0);break;
        case 17:{
            require(dialog&&SendDlgItemMessageW(dialog,101,CB_GETCURSEL,0,0)==13,"Hampel actual menu");command(900);command(199);command(104);command(130);auto tabs=FindWindowExW(frame,nullptr,WC_TABCONTROLW,nullptr);require(TabCtrl_GetItemCount(tabs)==2&&TabCtrl_GetCurSel(tabs)==0,"Hampel modal protection");
            SetDlgItemTextW(dialog,139,L"0.75");tick();FilterOptions o;o.kind=FilterKind::Hampel;o.hampel.k=.75;expected.emplace(filterTile(*original,o,{0,0,9,9}));SendMessageW(dialog,WM_COMMAND,IDOK,0);break;
        }
        case 18:{
            if(dialog){--step;break;}require(saved().buffer.pixels==expected->buffer.pixels,"Hampel actual apply differs");command(116);require(!enabled(116)&&enabled(117)&&saved().buffer.pixels==original->buffer.pixels,"Hampel one Undo");command(900);command(105);require(WicImageIO{}.load(secondPath).buffer.pixels==original->buffer.pixels,"Hampel changed sibling tab");command(900);PostMessageW(frame,WM_COMMAND,418,0);break;
        }
        case 19:require(dialog,"Hampel cancel entry");command(900);SendMessageW(dialog,WM_COMMAND,IDCANCEL,0);break;
        case 20:
            require(saved().buffer.pixels==original->buffer.pixels&&!enabled(116)&&enabled(117),"Hampel cancel lost original/Redo");
            success=true; KillTimer(nullptr,timer); DestroyWindow(frame); break;
        default: throw std::runtime_error("filter workflow timeout");
        }
    } catch(const std::exception& ex) {std::fprintf(stderr,"filter step %d: %s\n",step,ex.what()); KillTimer(nullptr,timer); PostQuitMessage(1);}
}
}
int wmain(int argc,wchar_t** argv) {
    if(argc!=3 || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    depth=_wtoi(argv[1]); alpha=_wtoi(argv[2])!=0;
    path=std::filesystem::temp_directory_path()/std::format(L"aldibas-filter-ui-{}.png",GetCurrentProcessId());
    struct Cleanup {~Cleanup(){DeleteFileW(path.c_str());if(!secondPath.empty())DeleteFileW(secondPath.c_str());}} cleanup;
    int result=1;
    try {
        original.emplace(PngImage{ImageBuffer(9,9,depth),alpha,{}}); const unsigned max=depth==16?65535:255;
        for(int y=0;y<9;++y) for(int x=0;x<9;++x) for(int c=0;c<4;++c) {
            unsigned v=c==3?(!alpha?max:unsigned((x+y)%3)*max/2):unsigned(x*7919+y*1601+c*4297+123)%(max+1);
            std::memcpy(original->buffer.row(y)+size_t(x)*original->buffer.pixelBytes()+c*depth/8,&v,depth/8);
        }
        wchar_t root[MAX_PATH]{}; GetWindowsDirectoryW(root,MAX_PATH);
        std::ifstream file(std::filesystem::path(root)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);
        original->icc.assign(std::istreambuf_iterator<char>(file),{}); require(original->icc.size()>128,"ICC fixture");
        WicImageIO io; io.save(path,*original); require(SetTimer(nullptr,0,100,drive)!=0,"timer");
        {MainFrame app; result=app.run(GetModuleHandleW(nullptr),SW_HIDE,path.c_str());}
    } catch(const std::exception& ex) {std::fprintf(stderr,"%s\n",ex.what()); success=false;}
    CoUninitialize(); return success?result:1;
}
