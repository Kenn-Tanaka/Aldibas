#include "UiFont.h"
#include "GridDialog.h"
#include <commctrl.h>
#include <commdlg.h>
#include <cwchar>
#include <stdexcept>

namespace aldibas {
namespace {
struct State {
    GridSettings draft;
    const std::function<void(const GridSettings&)>& preview;
    bool updating{};
    COLORREF custom[16]{};
};
bool read(HWND dlg,int id,int maximum,int& value) {
    wchar_t text[32]{}; GetDlgItemTextW(dlg,id,text,32);
    if(GetWindowTextLengthW(GetDlgItem(dlg,id))>=32 || !*text || std::wcsspn(text,L"0123456789")!=std::wcslen(text)) return false;
    wchar_t* end{}; const auto parsed=std::wcstoul(text,&end,10);
    if(*end || parsed>unsigned(maximum)) return false;
    value=int(parsed); return true;
}
void update(HWND dlg,State& s) {
    auto next=s.draft;
    next.enabled=IsDlgButtonChecked(dlg,101)==BST_CHECKED;
    bool valid=read(dlg,102,1000000,next.spacingX) && next.spacingX>0;
    valid=read(dlg,103,1000000,next.spacingY) && next.spacingY>0 && valid;
    valid=read(dlg,104,100,next.opacity) && valid;
    for(int c=0;c<3;++c) {int value{}; const bool colorValid=read(dlg,105+c,255,value); valid=valid && colorValid; if(colorValid) next.color[c]=uint8_t(value);}
    EnableWindow(GetDlgItem(dlg,IDOK),valid);
    SetDlgItemTextW(dlg,110,valid?L"画像の左上が基準です。縮小時は線を間引きます。\n保存・コピー・Undoには含まれません。":L"間隔は1～1000000px、RGBは0～255、\n不透明度は0～100%の整数を入力してください。");
    if(valid) {
        s.draft=next;
        SendDlgItemMessageW(dlg,204,TBM_SETPOS,TRUE,next.opacity);
        s.preview(next);
        InvalidateRect(GetDlgItem(dlg,109),nullptr,TRUE);
    }
}
INT_PTR CALLBACK proc(HWND dlg,UINT msg,WPARAM w,LPARAM l) {
    auto* s=reinterpret_cast<State*>(GetWindowLongPtrW(dlg,DWLP_USER));
    try {
        if(msg==WM_INITDIALOG) {
            s=reinterpret_cast<State*>(l); SetWindowLongPtrW(dlg,DWLP_USER,l); s->updating=true;
            CheckDlgButton(dlg,101,s->draft.enabled?BST_CHECKED:BST_UNCHECKED);
            SetDlgItemInt(dlg,102,s->draft.spacingX,FALSE); SetDlgItemInt(dlg,103,s->draft.spacingY,FALSE);
            SetDlgItemInt(dlg,104,s->draft.opacity,FALSE);
            for(int c=0;c<3;++c) SetDlgItemInt(dlg,105+c,s->draft.color[c],FALSE);
            for(int id:{102,103,104,105,106,107}) SendDlgItemMessageW(dlg,id,EM_SETLIMITTEXT,10,0);
            SendDlgItemMessageW(dlg,204,TBM_SETRANGE,TRUE,MAKELPARAM(0,100));
            s->updating=false; update(dlg,*s); return TRUE;
        }
        if(!s) return FALSE;
        if(msg==WM_DRAWITEM && w==109) {
            auto& item=*reinterpret_cast<DRAWITEMSTRUCT*>(l); const auto& c=s->draft.color;
            const auto brush=CreateSolidBrush(RGB(c[0],c[1],c[2]));
            if(brush) {FillRect(item.hDC,&item.rcItem,brush); DeleteObject(brush); FrameRect(item.hDC,&item.rcItem,static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));}
            return TRUE;
        }
        if(msg==WM_HSCROLL && reinterpret_cast<HWND>(l)==GetDlgItem(dlg,204)) {
            SetDlgItemInt(dlg,104,UINT(SendDlgItemMessageW(dlg,204,TBM_GETPOS,0,0)),FALSE); return TRUE;
        }
        if(msg==WM_COMMAND) {
            const int id=LOWORD(w);
            if(id==IDCANCEL) {EndDialog(dlg,IDCANCEL); return TRUE;}
            if(id==IDOK) {update(dlg,*s); if(IsWindowEnabled(GetDlgItem(dlg,IDOK))) EndDialog(dlg,IDOK); return TRUE;}
            if(s->updating) return FALSE;
            if(id==108) {
                const auto& c=s->draft.color;
                CHOOSECOLORW choose{sizeof(choose)}; choose.hwndOwner=dlg; choose.rgbResult=RGB(c[0],c[1],c[2]); choose.lpCustColors=s->custom; choose.Flags=CC_FULLOPEN|CC_RGBINIT;
                if(ChooseColorW(&choose)) {
                    s->updating=true;
                    SetDlgItemInt(dlg,105,GetRValue(choose.rgbResult),FALSE); SetDlgItemInt(dlg,106,GetGValue(choose.rgbResult),FALSE); SetDlgItemInt(dlg,107,GetBValue(choose.rgbResult),FALSE);
                    s->updating=false; update(dlg,*s);
                }
                return TRUE;
            }
            if(id==101 || (id>=102 && id<=107 && HIWORD(w)==EN_CHANGE)) {update(dlg,*s); return TRUE;}
        }
        if(msg==WM_CLOSE) {EndDialog(dlg,IDCANCEL); return TRUE;}
    } catch(...) {
        if(s) s->updating=false;
        if(msg==WM_INITDIALOG) {EndDialog(dlg,-1); return TRUE;}
        SetDlgItemTextW(dlg,110,L"グリッドを更新できません。設定を変更するかキャンセルしてください。");
        EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
    }
    return FALSE;
}
}
bool editGrid(HWND owner,GridSettings& settings,const std::function<void(const GridSettings&)>& preview) {
    State state{settings,preview};
    const auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(218),owner,proc,reinterpret_cast<LPARAM>(&state));
    if(result==IDOK) settings=state.draft;
    preview(settings);
    if(result==-1) throw std::runtime_error("グリッド設定を開けません。");
    return result==IDOK;
}
}
