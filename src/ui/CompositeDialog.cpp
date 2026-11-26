#include "UiFont.h"
#include "ScreenColor.h"
#include "ScreenImage.h"
#include "CompositeDialog.h"
#include <commctrl.h>
#include <cmath>
#include <cstring>
#include <format>
#include <stdexcept>
#include <windowsx.h>
#include <commdlg.h>

namespace aldibas {
namespace {
struct State {
    HWND canvas;
    WicImageIO& io;
    const PngImage& target;
    std::span<const ImageDocument* const> sources;
    View view;
    std::optional<PngImage>& prepared;
    CompositeOptions& options;
    const CompositePreview& preview;
    DisplayCorrection correction;
    std::span<const std::wstring> labels;
    HWND dialog{};
    HWND inputWindow{};
    RECT inputCanvasRect{},inputDialogRect{};
    bool inputGeometryValid{},inputSuppressed{},inputProblem{};
    int source{-1};
    bool updating{},dragging{};
    CompositeOptions dragBase;
    int dragOffsetX{},dragOffsetY{};
    std::optional<PngImage> fileSource;
};
std::wstring errorText(const std::exception& ex) {
    if(dynamic_cast<const std::bad_alloc*>(&ex)) return L"プレビュー用のメモリを確保できません。";
    const auto n=MultiByteToWideChar(CP_UTF8,0,ex.what(),-1,nullptr,0);
    std::wstring text(size_t(std::max(1,n)),L'\0');
    MultiByteToWideChar(CP_UTF8,0,ex.what(),-1,text.data(),int(text.size())); text.pop_back(); return text;
}
bool update(HWND dlg,State& s) {
    KillTimer(dlg,1);
    try {
        BOOL a{},b{},c{};
        const int x=int(GetDlgItemInt(dlg,102,&a,TRUE)),y=int(GetDlgItemInt(dlg,103,&b,TRUE)),opacity=int(GetDlgItemInt(dlg,104,&c,FALSE));
        const int source=int(SendDlgItemMessageW(dlg,101,CB_GETCURSEL,0,0)),mode=int(SendDlgItemMessageW(dlg,105,CB_GETCURSEL,0,0));
        if(source<0 || (size_t(source)>=s.sources.size() && !s.fileSource)) throw std::invalid_argument("合成元を一覧または「ファイルから…」で選択してください。");
        if(!a || !b || !c || opacity<0 || opacity>100 || mode<0 || mode>6)
            throw std::invalid_argument("X・Yは整数、不透明度は0～100%で指定してください。");
        CompositeOptions next{x,y,opacity,BlendMode(mode),IsDlgButtonChecked(dlg,107)==BST_CHECKED};
        next.mask=s.options.mask;
        if(source!=s.source) {
            auto converted=prepareCompositeSource(size_t(source)<s.sources.size()?s.sources[source]->image():*s.fileSource,s.target);
            compositeBounds(s.target,converted,next);
            // Clear the borrowed preview pointer before replacing its storage.
            s.preview(nullptr,s.options,s.view,false);
            s.prepared.emplace(std::move(converted)); s.source=source;
            InvalidateRect(GetDlgItem(dlg,106),nullptr,TRUE);
        }
        const auto bounds=compositeBounds(s.target,*s.prepared,next);
        s.options=next;
        s.updating=true; SendDlgItemMessageW(dlg,108,TBM_SETPOS,TRUE,opacity); s.updating=false;
        s.preview(&*s.prepared,s.options,s.view,false);
        auto text=std::format(L"出力: {} × {} px / {}bit\n{}",bounds.width(),bounds.height(),s.target.buffer.depth,
                              s.inputProblem?L"台紙上の移動を利用できません。見本から配置してください。":L"元画像と台紙は「適用」まで変更しません。");
        SetDlgItemTextW(dlg,110,text.c_str()); EnableWindow(GetDlgItem(dlg,IDOK),TRUE); return true;
    } catch(const std::exception& ex) {
        s.updating=false;
        SetDlgItemTextW(dlg,110,errorText(ex).c_str()); EnableWindow(GetDlgItem(dlg,IDOK),FALSE); return false;
    }
}
void positions(HWND dlg,State& s,int x,int y) {
    s.updating=true; SetDlgItemInt(dlg,102,UINT(x),TRUE); SetDlgItemInt(dlg,103,UINT(y),TRUE); s.updating=false;
    if(s.dragging && IsDlgButtonChecked(dlg,112)==BST_CHECKED) { s.options.x=x; s.options.y=y; s.preview(&*s.prepared,s.options,s.view,true); }
    else update(dlg,s);
}
void beginDrag(HWND dlg,State& s) {
    s.dragBase=s.options; s.dragging=true; EnableWindow(GetDlgItem(dlg,112),FALSE);
    if(IsDlgButtonChecked(dlg,112)==BST_CHECKED) s.preview(&*s.prepared,s.options,s.view,true);
    SetFocus(dlg); SetCapture(dlg);
}
LRESULT CALLBACK editProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR) {
    if(msg==WM_GETDLGCODE && l && reinterpret_cast<MSG*>(l)->message==WM_KEYDOWN && reinterpret_cast<MSG*>(l)->wParam==VK_RETURN) return DLGC_WANTALLKEYS;
    if((msg==WM_KEYDOWN || msg==WM_CHAR) && w==VK_RETURN) return 0;
    return DefSubclassProc(hwnd,msg,w,l);
}
LRESULT CALLBACK sourceProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data) {
    auto dlg=GetParent(hwnd); auto& s=*reinterpret_cast<State*>(data);
    if((msg==WM_LBUTTONDOWN || msg==WM_LBUTTONDBLCLK) && s.prepared && IsWindowEnabled(GetDlgItem(dlg,IDOK))) {
        s.dragOffsetX=s.dragOffsetY=0; beginDrag(dlg,s); return 0;
    }
    return DefSubclassProc(hwnd,msg,w,l);
}
LRESULT CALLBACK canvasProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data) {
    auto& s=*reinterpret_cast<State*>(data);
    if((msg==WM_LBUTTONDOWN || msg==WM_LBUTTONDBLCLK) && s.prepared && !s.dragging && IsWindowEnabled(GetDlgItem(s.dialog,IDOK))) {
        POINT p{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        const int x=int(std::lround((p.x-s.view.x)/s.view.scale));
        const int y=int(std::lround((p.y-s.view.y)/s.view.scale));
        if(x>=s.options.x && y>=s.options.y && x<s.options.x+int(s.prepared->buffer.width) && y<s.options.y+int(s.prepared->buffer.height)) {
            s.dragOffsetX=x-s.options.x; s.dragOffsetY=y-s.options.y;
            beginDrag(s.dialog,s); return 0;
        }
    }
    return DefSubclassProc(hwnd,msg,w,l);
}
bool syncInputWindow(State& s) {
    if(!s.inputWindow || s.inputSuppressed) return false;
    RECT client{},dialog{}; POINT origin{};
    if(!GetClientRect(s.canvas,&client) || !ClientToScreen(s.canvas,&origin) || !GetWindowRect(s.dialog,&dialog)) {
        ShowWindow(s.inputWindow,SW_HIDE); s.inputProblem=true; return false;
    }
    OffsetRect(&client,origin.x,origin.y);
    if(client.right<=client.left || client.bottom<=client.top || !IsWindowVisible(s.canvas) || !IsWindowVisible(s.dialog) || IsIconic(GetAncestor(s.canvas,GA_ROOT))) {
        ShowWindow(s.inputWindow,SW_HIDE); s.inputGeometryValid=false; return false;
    }
    if(!s.inputGeometryValid || !EqualRect(&client,&s.inputCanvasRect) || !EqualRect(&dialog,&s.inputDialogRect)) {
        auto outer=CreateRectRgn(0,0,client.right-client.left,client.bottom-client.top);
        auto cut=CreateRectRgn(dialog.left-client.left,dialog.top-client.top,dialog.right-client.left,dialog.bottom-client.top);
        if(!outer || !cut || CombineRgn(outer,outer,cut,RGN_DIFF)==ERROR) {
            if(outer) DeleteObject(outer); if(cut) DeleteObject(cut);
            ShowWindow(s.inputWindow,SW_HIDE); s.inputProblem=true; return false;
        }
        DeleteObject(cut);
        if(!SetWindowRgn(s.inputWindow,outer,TRUE)) { DeleteObject(outer); ShowWindow(s.inputWindow,SW_HIDE); s.inputProblem=true; return false; }
        if(!SetWindowPos(s.inputWindow,nullptr,client.left,client.top,client.right-client.left,client.bottom-client.top,SWP_NOZORDER|SWP_NOACTIVATE)) {
            ShowWindow(s.inputWindow,SW_HIDE); s.inputProblem=true; return false;
        }
        s.inputCanvasRect=client; s.inputDialogRect=dialog; s.inputGeometryValid=true;
    }
    s.inputProblem=false; if(!IsWindowVisible(s.inputWindow)) ShowWindow(s.inputWindow,SW_SHOWNOACTIVATE); return true;
}
INT_PTR CALLBACK dialogProc(HWND dlg,UINT msg,WPARAM w,LPARAM l) {
    auto* state=reinterpret_cast<State*>(GetWindowLongPtrW(dlg,DWLP_USER));
    if(msg==WM_INITDIALOG) {
        state=reinterpret_cast<State*>(l); SetWindowLongPtrW(dlg,DWLP_USER,l); auto& s=*state; s.dialog=dlg;
        s.updating=true;
        for(size_t i=0;i<s.sources.size();++i) {
            const auto& doc=*s.sources[i];
            auto name=std::format(L"{}: {} ({} × {})",i+1,i<s.labels.size()?s.labels[i]:(doc.path().empty()?L"名称未設定":doc.path().filename().wstring()),doc.image().buffer.width,doc.image().buffer.height);
            SendDlgItemMessageW(dlg,101,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name.c_str()));
        }
        for(auto name:{L"通常",L"加算",L"減算（台紙－合成元）",L"乗算",L"差の絶対値",L"比較（明）",L"比較（暗）"})
            SendDlgItemMessageW(dlg,105,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name));
        SendDlgItemMessageW(dlg,101,CB_SETCURSEL,0,0); SendDlgItemMessageW(dlg,105,CB_SETCURSEL,0,0);
        SendDlgItemMessageW(dlg,108,TBM_SETRANGE,TRUE,MAKELPARAM(0,100));
        for(int id:{102,103,104}) {
            SendDlgItemMessageW(dlg,id+100,UDM_SETBUDDY,reinterpret_cast<WPARAM>(GetDlgItem(dlg,id)),0);
            SendDlgItemMessageW(dlg,id+100,UDM_SETRANGE32,id==104?0:-1000000000,id==104?100:1000000000);
            SetWindowSubclass(GetDlgItem(dlg,id),editProc,1,0);
        }
        SetDlgItemInt(dlg,102,0,TRUE); SetDlgItemInt(dlg,103,0,TRUE); SetDlgItemInt(dlg,104,100,FALSE);
        if(s.options.mask.active() || s.options.mask.raster) EnableWindow(GetDlgItem(dlg,107),FALSE);
        SetWindowSubclass(GetDlgItem(dlg,106),sourceProc,1,reinterpret_cast<DWORD_PTR>(state));
        SetWindowSubclass(s.canvas,canvasProc,1,reinterpret_cast<DWORD_PTR>(state));
        s.inputWindow=CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,L"STATIC",L"",WS_POPUP|SS_NOTIFY,0,0,1,1,dlg,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!s.inputWindow || !SetWindowSubclass(s.inputWindow,canvasProc,1,reinterpret_cast<DWORD_PTR>(state)) || !SetTimer(dlg,2,150,nullptr)) {
            if(s.inputWindow) DestroyWindow(s.inputWindow); s.inputWindow=nullptr; s.inputProblem=true;
        } else syncInputWindow(s);
        s.updating=false; update(dlg,s); return TRUE;
    }
    if(!state) return FALSE;
    auto& s=*state;
    screenColorMessage(s.io,dlg,msg,w);
    try {
        if(msg==WM_DRAWITEM && w==106) {
            auto& item=*reinterpret_cast<DRAWITEMSTRUCT*>(l);
            FillRect(item.hDC,&item.rcItem,GetSysColorBrush(COLOR_WINDOW));
            if(s.prepared) {
                const auto& src=*s.prepared; const int width=item.rcItem.right,height=item.rcItem.bottom;
                const double scale=std::min(double(width)/src.buffer.width,double(height)/src.buffer.height);
                int tw=std::max(1,int(src.buffer.width*scale)),th=std::max(1,int(src.buffer.height*scale));
                const int left=(width-tw)/2,top=(height-th)/2;
                drawScreenImage(s.io,src,item.hwndItem,item.hDC,{left,top,left+tw,top+th},item.rcItem,s.correction);
            }
            return TRUE;
        }
        if(msg==WM_TIMER && w==1) { update(dlg,s); return TRUE; }
        if(msg==WM_TIMER && w==2) { syncInputWindow(s); return TRUE; }
        if(msg==WM_WINDOWPOSCHANGED) syncInputWindow(s);
        if(msg==WM_HSCROLL && reinterpret_cast<HWND>(l)==GetDlgItem(dlg,108) && !s.updating) {
            s.updating=true; SetDlgItemInt(dlg,104,UINT(SendDlgItemMessageW(dlg,108,TBM_GETPOS,0,0)),FALSE); s.updating=false;
            EnableWindow(GetDlgItem(dlg,IDOK),FALSE); SetTimer(dlg,1,75,nullptr); return TRUE;
        }
        if(s.dragging && (msg==WM_MOUSEMOVE || msg==WM_LBUTTONUP)) {
            POINT p{GET_X_LPARAM(l),GET_Y_LPARAM(l)}; ClientToScreen(dlg,&p); ScreenToClient(s.canvas,&p); RECT r{}; GetClientRect(s.canvas,&r);
            if(PtInRect(&r,p)) positions(dlg,s,int(std::lround((p.x-s.view.x)/s.view.scale))-s.dragOffsetX,int(std::lround((p.y-s.view.y)/s.view.scale))-s.dragOffsetY);
            if(msg==WM_LBUTTONUP) {
                s.dragging=false; ReleaseCapture(); EnableWindow(GetDlgItem(dlg,112),TRUE); SetFocus(dlg);
                if(!PtInRect(&r,p)) positions(dlg,s,s.dragBase.x,s.dragBase.y);
                else if(IsDlgButtonChecked(dlg,112)==BST_CHECKED && !update(dlg,s)) positions(dlg,s,s.dragBase.x,s.dragBase.y);
            }
            return TRUE;
        }
        if(msg==WM_CAPTURECHANGED && s.dragging) { s.dragging=false; EnableWindow(GetDlgItem(dlg,112),TRUE); positions(dlg,s,s.dragBase.x,s.dragBase.y); return TRUE; }
        if(msg==WM_COMMAND) {
            const int id=LOWORD(w),notification=HIWORD(w);
            if((id==101 || id==105) && notification==CBN_DROPDOWN) {s.inputSuppressed=true; if(s.inputWindow) ShowWindow(s.inputWindow,SW_HIDE);}
            if((id==101 || id==105) && notification==CBN_CLOSEUP) {s.inputSuppressed=false; syncInputWindow(s);}
            if(id==IDCANCEL && s.dragging) { s.dragging=false; ReleaseCapture(); EnableWindow(GetDlgItem(dlg,112),TRUE); positions(dlg,s,s.dragBase.x,s.dragBase.y); return TRUE; }
            if(id==IDCANCEL) { EndDialog(dlg,IDCANCEL); return TRUE; }
            if(id==111) {
                std::vector<wchar_t> path(32768);
                OPENFILENAMEW ofn{}; ofn.lStructSize=sizeof(ofn); ofn.hwndOwner=dlg;
                ofn.lpstrFilter=L"画像\0*.png;*.jpg;*.jpeg;*.bmp;*.tif;*.tiff;*.gif;*.webp;*.avif;*.heic;*.heif\0すべてのファイル\0*.*\0";
                ofn.lpstrFile=path.data(); ofn.nMaxFile=DWORD(path.size()); ofn.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST;
                s.inputSuppressed=true; if(s.inputWindow) ShowWindow(s.inputWindow,SW_HIDE);
                const bool selected=GetOpenFileNameW(&ofn)!=FALSE;
                const auto commonError=selected?0:CommDlgExtendedError();
                s.inputSuppressed=false; syncInputWindow(s);
                if(selected) {
                    auto loaded=s.io.load(path.data());
                    auto converted=prepareCompositeSource(loaded,s.target);
                    compositeBounds(s.target,converted,s.options);
                    s.preview(nullptr,s.options,s.view,false);
                    if(s.fileSource) SendDlgItemMessageW(dlg,101,CB_DELETESTRING,s.sources.size(),0);
                    s.fileSource.emplace(std::move(loaded));
                    auto name=std::filesystem::path(path.data()).filename().wstring();
                    SendDlgItemMessageW(dlg,101,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name.c_str()));
                    SendDlgItemMessageW(dlg,101,CB_SETCURSEL,s.sources.size(),0);
                    s.prepared.emplace(std::move(converted)); s.source=int(s.sources.size());
                    InvalidateRect(GetDlgItem(dlg,106),nullptr,TRUE); update(dlg,s);
                } else if(commonError) throw std::runtime_error("合成元のファイル選択を開けません。");
                return TRUE;
            }
            if(id==IDOK) { if(!s.dragging && update(dlg,s)) EndDialog(dlg,IDOK); return TRUE; }
            if(id==109 && s.prepared && update(dlg,s)) {
                const auto b=compositeBounds(s.target,*s.prepared,s.options); RECT r{}; GetClientRect(s.canvas,&r);
                s.view.scale=std::min({1.f,std::max(1.f,r.right-24.f)/b.width(),std::max(1.f,r.bottom-24.f)/b.height()});
                s.view.x=(r.right-b.width()*s.view.scale)/2-b.left*s.view.scale;
                s.view.y=(r.bottom-b.height()*s.view.scale)/2-b.top*s.view.scale;
                s.preview(&*s.prepared,s.options,s.view,false); return TRUE;
            }
            if(!s.updating && ((id>=102 && id<=104 && notification==EN_CHANGE) || ((id==101 || id==105) && notification==CBN_SELCHANGE) || id==107)) {
                EnableWindow(GetDlgItem(dlg,IDOK),FALSE); SetTimer(dlg,1,75,nullptr); return TRUE;
            }
        }
        if(msg==WM_CLOSE) { s.dragging=false; if(GetCapture()==dlg) ReleaseCapture(); EndDialog(dlg,IDCANCEL); return TRUE; }
        if(msg==WM_DESTROY) { KillTimer(dlg,2); if(s.inputWindow) DestroyWindow(s.inputWindow); s.inputWindow=nullptr; RemoveWindowSubclass(s.canvas,canvasProc,1); }
    } catch(const std::exception& ex) { SetDlgItemTextW(dlg,110,errorText(ex).c_str()); EnableWindow(GetDlgItem(dlg,IDOK),FALSE); }
    return FALSE;
}
}
bool editComposite(HWND owner,HWND canvas,WicImageIO& io,const PngImage& target,std::span<const ImageDocument* const> sources,
                   const View& view,std::optional<PngImage>& prepared,CompositeOptions& options,const CompositePreview& preview,const DisplayCorrection& correction,std::span<const std::wstring> labels) {
    for(const auto* source:sources)if(!source)throw std::invalid_argument("合成元の文書がありません。");
    State state{canvas,io,target,sources,view,prepared,options,preview,correction,labels};
    auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(214),owner,dialogProc,reinterpret_cast<LPARAM>(&state));
    preview(nullptr,options,view,false);
    if(result==-1) throw std::runtime_error("画像合成の画面を開けません。");
    return result==IDOK;
}
}
