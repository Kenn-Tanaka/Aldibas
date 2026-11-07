#include "UiFont.h"
#include "ScreenCapture.h"
#include "io/ProcessMemory.h"
#include <windowsx.h>
#include <algorithm>
#include <cstring>
#include <exception>
#include <stdexcept>
#include <dwmapi.h>

namespace aldibas {
namespace {
void require(bool value,const char* text) {if(!value)throw std::runtime_error(text);}
RECT desktopBounds() {
    const LONG x=GetSystemMetrics(SM_XVIRTUALSCREEN),y=GetSystemMetrics(SM_YVIRTUALSCREEN);
    return {x,y,x+GetSystemMetrics(SM_CXVIRTUALSCREEN),y+GetSystemMetrics(SM_CYVIRTUALSCREEN)};
}
RECT clipped(RECT rect,RECT bounds) {RECT result{};IntersectRect(&result,&rect,&bounds);return result;}
struct ScreenDC {HDC value{GetDC(nullptr)};~ScreenDC(){if(value)ReleaseDC(nullptr,value);}};
struct MemoryDC {HDC value{};~MemoryDC(){if(value)DeleteDC(value);}};
struct Bitmap {HBITMAP value{};~Bitmap(){if(value)DeleteObject(value);}};
// TRANSITIONS_FORCEDISABLED is a set-only attribute. Querying it with
// DwmGetWindowAttribute returns E_INVALIDARG, so must not gate the setter.
// Aldibas owns these windows and normally leaves this override disabled;
// FALSE restores that application default without changing Windows settings.
struct WindowTransitions {
    std::vector<HWND> windows;
    void disable(HWND window) {
        windows.push_back(window);
        const BOOL disabled=TRUE;
        if(FAILED(DwmSetWindowAttribute(window,DWMWA_TRANSITIONS_FORCEDISABLED,&disabled,sizeof(disabled))))windows.pop_back();
    }
    ~WindowTransitions(){const BOOL disabled=FALSE;for(auto window:windows)if(IsWindow(window))DwmSetWindowAttribute(window,DWMWA_TRANSITIONS_FORCEDISABLED,&disabled,sizeof(disabled));}
};
struct OwnedTransitions { HWND owner;WindowTransitions& transitions;std::exception_ptr failure; };
BOOL CALLBACK disableOwnedTransitions(HWND window,LPARAM parameter) {
    auto& state=*reinterpret_cast<OwnedTransitions*>(parameter);
    if(!IsWindowVisible(window))return TRUE;
    for(auto parent=GetWindow(window,GW_OWNER);parent;parent=GetWindow(parent,GW_OWNER))if(parent==state.owner){
        try{state.transitions.disable(window);}catch(...){state.failure=std::current_exception();return FALSE;}
        break;
    }
    return TRUE;
}
struct OwnerGuard {
    HWND owner;bool visible,enabled;
    WindowTransitions transitions;
    explicit OwnerGuard(HWND h):owner(h),visible(IsWindowVisible(h)!=FALSE),enabled(IsWindowEnabled(h)!=FALSE) {
        transitions.disable(owner);
        OwnedTransitions owned{owner,transitions};
        EnumThreadWindows(GetWindowThreadProcessId(owner,nullptr),disableOwnedTransitions,reinterpret_cast<LPARAM>(&owned));
        if(owned.failure)std::rethrow_exception(owned.failure);
        EnableWindow(owner,FALSE);ShowOwnedPopups(owner,FALSE);
        if(visible)ShowWindow(owner,SW_HIDE);
    }
    ~OwnerGuard(){
        if(!IsWindow(owner))return;
        EnableWindow(owner,enabled);
        if(visible){ShowWindow(owner,SW_SHOWNA);SetForegroundWindow(owner);}
        ShowOwnedPopups(owner,TRUE);
    }
};
struct Candidate {HWND window;RECT hit,bounds;};
struct Picker {
    CaptureMode mode{};RECT desktop{},selection{};POINT start{};bool dragging{},done{},accepted{};
    PngImage snapshot;std::vector<Candidate> candidates;std::exception_ptr failure;
    explicit Picker(CaptureMode m):mode(m),desktop(desktopBounds()),snapshot(captureScreen(desktop)){}
    POINT screenPoint(LPARAM l)const{return {desktop.left+GET_X_LPARAM(l),desktop.top+GET_Y_LPARAM(l)};}
    void update(POINT point) {
        if(mode==CaptureMode::Rectangle) {
            if(!dragging)return;
            selection=clipped({std::min(start.x,point.x),std::min(start.y,point.y),std::max(start.x,point.x),std::max(start.y,point.y)},desktop);
        } else {
            selection={};
            for(const auto& c:candidates)if(PtInRect(&c.hit,point)){selection=c.bounds;break;}
        }
    }
};
BOOL CALLBACK enumerate(HWND h,LPARAM l) {
    auto& picker=*reinterpret_cast<Picker*>(l);
    try {
        if(!IsWindowVisible(h)||IsIconic(h))return TRUE;
        DWORD cloaked{};if(SUCCEEDED(DwmGetWindowAttribute(h,DWMWA_CLOAKED,&cloaked,sizeof(cloaked)))&&cloaked)return TRUE;
        RECT hit{};if(!GetWindowRect(h,&hit))return TRUE;
        auto bounds=captureBounds(h,picker.mode);
        if(!IsRectEmpty(&bounds))picker.candidates.push_back({h,hit,bounds});
    }catch(...){picker.failure=std::current_exception();return FALSE;}
    return TRUE;
}
LRESULT CALLBACK pickerProc(HWND h,UINT m,WPARAM w,LPARAM l) {
    auto* p=reinterpret_cast<Picker*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if(m==WM_NCCREATE){p=static_cast<Picker*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(p));}
    if(!p)return DefWindowProcW(h,m,w,l);
    switch(m) {
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT paint{};auto dc=BeginPaint(h,&paint);
        const auto& b=p->snapshot.buffer;
        BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=b.width;info.bmiHeader.biHeight=-b.height;
        info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
        SetDIBitsToDevice(dc,0,0,b.width,b.height,0,0,0,b.height,b.pixels.data(),&info,DIB_RGB_COLORS);
        if(!IsRectEmpty(&p->selection)) {
            RECT r=p->selection;OffsetRect(&r,-p->desktop.left,-p->desktop.top);
            FrameRect(dc,&r,static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
            InflateRect(&r,-1,-1);FrameRect(dc,&r,static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        }
        RECT hint{16,16,570,48};FillRect(dc,&hint,static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(255,255,255));hint.left+=8;
        DrawTextW(dc,p->mode==CaptureMode::Rectangle?L"ドラッグして範囲を指定  •  Esc／右クリックで中止":L"取り込むウィンドウをクリック  •  Esc／右クリックで中止",-1,&hint,DT_LEFT|DT_SINGLELINE|DT_VCENTER);
        EndPaint(h,&paint);return 0;
    }
    case WM_LBUTTONDOWN:
        p->start=p->screenPoint(l);p->dragging=true;SetCapture(h);p->update(p->start);InvalidateRect(h,nullptr,FALSE);return 0;
    case WM_MOUSEMOVE:p->update(p->screenPoint(l));InvalidateRect(h,nullptr,FALSE);return 0;
    case WM_LBUTTONUP:
        if(!p->dragging)return 0;
        p->update(p->screenPoint(l));p->dragging=false;
        p->accepted=!IsRectEmpty(&p->selection);p->done=p->accepted;
        if(GetCapture()==h)ReleaseCapture();
        return 0;
    case WM_KEYDOWN:if(w!=VK_ESCAPE)return 0;[[fallthrough]];
    case WM_RBUTTONDOWN:case WM_CLOSE:case WM_DISPLAYCHANGE:case WM_DPICHANGED:p->accepted=false;p->done=true;return 0;
    case WM_CAPTURECHANGED:if(p->dragging){p->accepted=false;p->done=true;p->dragging=false;}return 0;
    case WM_ACTIVATE:if(LOWORD(w)==WA_INACTIVE){p->accepted=false;p->done=true;}return 0;
    }
    return DefWindowProcW(h,m,w,l);
}
INT_PTR CALLBACK optionsProc(HWND h,UINT m,WPARAM w,LPARAM l) {
    if(m==WM_INITDIALOG){
        // A closing options dialog must not remain in the desktop snapshot.
        const BOOL disabled=TRUE;DwmSetWindowAttribute(h,DWMWA_TRANSITIONS_FORCEDISABLED,&disabled,sizeof(disabled));
        SetWindowLongPtrW(h,DWLP_USER,l);CheckRadioButton(h,100,102,100);return TRUE;
    }
    if(m==WM_COMMAND && LOWORD(w)==IDOK){
        auto& mode=*reinterpret_cast<CaptureMode*>(GetWindowLongPtrW(h,DWLP_USER));
        mode=IsDlgButtonChecked(h,101)==BST_CHECKED?CaptureMode::Window:IsDlgButtonChecked(h,102)==BST_CHECKED?CaptureMode::Client:CaptureMode::Rectangle;
        EndDialog(h,IDOK);return TRUE;
    }
    if(m==WM_CLOSE || (m==WM_COMMAND && LOWORD(w)==IDCANCEL)){EndDialog(h,IDCANCEL);return TRUE;}
    return FALSE;
}
}
RECT captureBounds(HWND target,CaptureMode mode) {
    RECT bounds{};
    if(!target||!IsWindow(target)||IsIconic(target))return bounds;
    if(mode==CaptureMode::Client) {
        if(!GetClientRect(target,&bounds))return {};
        SetLastError(0);if(!MapWindowPoints(target,nullptr,reinterpret_cast<POINT*>(&bounds),2)&&GetLastError())return {};
    } else if(FAILED(DwmGetWindowAttribute(target,DWMWA_EXTENDED_FRAME_BOUNDS,&bounds,sizeof(bounds))) && !GetWindowRect(target,&bounds))return {};
    return clipped(bounds,desktopBounds());
}
PngImage captureScreen(RECT bounds) {
    InputMemoryScope admission(checkProcessInputMemory);
    RECT clippedBounds=clipped(bounds,desktopBounds());
    require(!IsRectEmpty(&bounds)&&EqualRect(&bounds,&clippedBounds),"キャプチャー範囲が画面外です。");
    PngImage result{ImageBuffer(bounds.right-bounds.left,bounds.bottom-bounds.top,8),false,{}};
    ScreenDC screen;require(screen.value!=nullptr,"画面を取得できません。");
    MemoryDC memory{CreateCompatibleDC(screen.value)};require(memory.value!=nullptr,"キャプチャー用DCを作成できません。");
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=result.buffer.width;info.bmiHeader.biHeight=-result.buffer.height;
    info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    checkInputAllocation(result.buffer.pixels.size());
    void* pixels{};Bitmap bitmap{CreateDIBSection(screen.value,&info,DIB_RGB_COLORS,&pixels,nullptr,0)};
    require(bitmap.value&&pixels,"キャプチャー用画像を作成できません。");
    auto previous=SelectObject(memory.value,bitmap.value);require(previous&&previous!=HGDI_ERROR,"キャプチャー用画像を選べません。");
    const auto copied=BitBlt(memory.value,0,0,result.buffer.width,result.buffer.height,screen.value,bounds.left,bounds.top,SRCCOPY|CAPTUREBLT);
    GdiFlush();SelectObject(memory.value,previous);require(copied!=FALSE,"画面をキャプチャーできません。");
    std::memcpy(result.buffer.pixels.data(),pixels,result.buffer.pixels.size());
    for(size_t i=3;i<result.buffer.pixels.size();i+=4)result.buffer.pixels[i]=255;
    return result;
}
std::optional<PngImage> showScreenCapture(HWND owner) {
    InputMemoryScope admission(checkProcessInputMemory);
    CaptureMode mode{};
    const auto choice=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(220),owner,optionsProc,reinterpret_cast<LPARAM>(&mode));
    if(choice==-1)throw std::runtime_error("キャプチャー設定を開けません。");
    if(choice!=IDOK)return {};
    OwnerGuard guard(owner);
    // Flush composition after hiding Aldibas, before taking the frozen desktop.
    DwmFlush();GdiFlush();
    Picker picker(mode);
    if(mode!=CaptureMode::Rectangle){EnumWindows(enumerate,reinterpret_cast<LPARAM>(&picker));if(picker.failure)std::rethrow_exception(picker.failure);}
    WNDCLASSW wc{};wc.lpfnWndProc=pickerProc;wc.hInstance=GetModuleHandleW(nullptr);wc.hCursor=LoadCursorW(nullptr,IDC_CROSS);wc.lpszClassName=L"Aldibas.ScreenPicker";
    if(!RegisterClassW(&wc)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)throw std::runtime_error("キャプチャー画面を登録できません。");
    const auto& r=picker.desktop;
    HWND h=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW,wc.lpszClassName,L"スクリーンキャプチャー",WS_POPUP,r.left,r.top,r.right-r.left,r.bottom-r.top,owner,nullptr,wc.hInstance,&picker);
    require(h!=nullptr,"キャプチャー画面を開けません。");
    struct WindowGuard {HWND window;~WindowGuard(){if(GetCapture()==window)ReleaseCapture();if(IsWindow(window))DestroyWindow(window);}} windowGuard{h};
    ShowWindow(h,SW_SHOW);SetForegroundWindow(h);SetFocus(h);UpdateWindow(h);
    MSG message{};int result{};
    while(!picker.done && (result=GetMessageW(&message,nullptr,0,0))>0){TranslateMessage(&message);DispatchMessageW(&message);}
    if(result==0 && message.message==WM_QUIT){PostQuitMessage(int(message.wParam));return {};}
    if(result<0)throw std::runtime_error("キャプチャー中のメッセージ処理に失敗しました。");
    if(!picker.accepted)return {};
    const auto selection=picker.selection;
    return copySelection(picker.snapshot,{selection.left-r.left,selection.top-r.top,selection.right-r.left,selection.bottom-r.top});
}
}
