#include "CanvasDialogInput.h"

namespace aldibas {
CanvasDialogInput::~CanvasDialogInput() { close(); }
bool CanvasDialogInput::open(HWND dialog,HWND canvas,SUBCLASSPROC procedure,DWORD_PTR data) {
    dialog_=dialog;
    canvas_=canvas;
    procedure_=procedure;
    const auto subclassId=reinterpret_cast<UINT_PTR>(this);
    window_=CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,
        L"STATIC",L"",WS_POPUP|SS_NOTIFY,0,0,1,1,dialog,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!window_ || !SetWindowSubclass(window_,procedure,subclassId,data) ||
       !SetWindowSubclass(canvas_,procedure,subclassId,data)) {
        close();
        unavailable_=true;
        return false;
    }
    sync();
    return true;
}
void CanvasDialogInput::close() {
    if(window_ && procedure_) RemoveWindowSubclass(window_,procedure_,reinterpret_cast<UINT_PTR>(this));
    if(window_) DestroyWindow(window_);
    if(canvas_ && procedure_) RemoveWindowSubclass(canvas_,procedure_,reinterpret_cast<UINT_PTR>(this));
    window_=nullptr;
    canvas_=nullptr;
    geometryValid_=false;
}
void CanvasDialogInput::suppress(bool suppressed) {
    suppressed_=suppressed;
    if(suppressed && window_) ShowWindow(window_,SW_HIDE);
    else sync();
}
void CanvasDialogInput::sync() {
    if(!window_ || suppressed_) return;
    RECT client{},dialog{};
    POINT origin{};
    if(!GetClientRect(canvas_,&client) || !ClientToScreen(canvas_,&origin) || !GetWindowRect(dialog_,&dialog)) {
        ShowWindow(window_,SW_HIDE);
        unavailable_=true;
        return;
    }
    OffsetRect(&client,origin.x,origin.y);
    if(client.right<=client.left || client.bottom<=client.top || !IsWindowVisible(canvas_) ||
       !IsWindowVisible(dialog_) || IsIconic(GetAncestor(canvas_,GA_ROOT))) {
        ShowWindow(window_,SW_HIDE);
        geometryValid_=false;
        return;
    }
    if(!geometryValid_ || !EqualRect(&client,&client_) || !EqualRect(&dialog,&dialogRect_)) {
        auto outer=CreateRectRgn(0,0,client.right-client.left,client.bottom-client.top);
        auto cut=CreateRectRgn(dialog.left-client.left,dialog.top-client.top,dialog.right-client.left,dialog.bottom-client.top);
        const bool regions=outer && cut && CombineRgn(outer,outer,cut,RGN_DIFF)!=ERROR;
        if(cut) DeleteObject(cut);
        if(!regions || !SetWindowRgn(window_,outer,TRUE)) {
            if(outer) DeleteObject(outer);
            ShowWindow(window_,SW_HIDE);
            unavailable_=true;
            return;
        }
        if(!SetWindowPos(window_,nullptr,client.left,client.top,client.right-client.left,client.bottom-client.top,
                         SWP_NOZORDER|SWP_NOACTIVATE)) {
            ShowWindow(window_,SW_HIDE);
            unavailable_=true;
            return;
        }
        client_=client;
        dialogRect_=dialog;
        geometryValid_=true;
    }
    unavailable_=false;
    if(!IsWindowVisible(window_)) ShowWindow(window_,SW_SHOWNOACTIVATE);
}
}
