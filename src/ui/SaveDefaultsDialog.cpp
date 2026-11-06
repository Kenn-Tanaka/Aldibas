#include "UiFont.h"
#include "SaveDefaultsDialog.h"
#include <commctrl.h>

namespace aldibas {
namespace {
struct State {SaveDefaults value;bool updating{};};
std::optional<SaveDefaults> read(HWND h) {
    SaveDefaults s;bool valid=true;
    auto number=[&](int id,int low,int high){BOOL ok{};const auto value=GetDlgItemInt(h,id,&ok,FALSE);if(!ok||value<unsigned(low)||value>unsigned(high))valid=false;return int(value);};
    auto choice=[&](int id,int max){auto v=int(SendDlgItemMessageW(h,id,CB_GETCURSEL,0,0));if(v<0||v>max)valid=false;return v;};
    s.jpeg.quality=number(100,1,100);s.jpeg.sampling=choice(101,2);s.jpeg.progressive=IsDlgButtonChecked(h,102)==BST_CHECKED;
    for(int i=0;i<3;++i)s.jpeg.background[i]=BYTE(number(103+i,0,255));
    s.webp.quality=number(110,0,100);s.webp.lossless=IsDlgButtonChecked(h,111)==BST_CHECKED;s.webp.method=choice(112,6);
    s.tiffCompression=choice(120,2);s.indexed.interlaced=IsDlgButtonChecked(h,121)==BST_CHECKED;
    s.indexed.transparency=IsDlgButtonChecked(h,122)==BST_CHECKED;s.indexed.dither=choice(123,2);
    if(!valid)return {};return s;
}
void sync(HWND h) {
    const auto valid=read(h).has_value();EnableWindow(GetDlgItem(h,IDOK),valid);
    SetDlgItemTextW(h,200,valid?L"既存の画像には適用せず、新しく開く／作る画像の既定値にします。":L"JPEG品質1～100、WebP品質0～100、背景RGB 0～255を入力してください。");
    BOOL ok{};const auto quality=GetDlgItemInt(h,100,&ok,FALSE);if(ok&&quality>=1&&quality<=100)SendDlgItemMessageW(h,201,TBM_SETPOS,TRUE,quality);
}
void fill(HWND h,State& state,const SaveDefaults& s) {
    state.updating=true;
    SetDlgItemInt(h,100,s.jpeg.quality,FALSE);SendDlgItemMessageW(h,101,CB_SETCURSEL,s.jpeg.sampling,0);CheckDlgButton(h,102,s.jpeg.progressive?BST_CHECKED:BST_UNCHECKED);
    for(int i=0;i<3;++i)SetDlgItemInt(h,103+i,s.jpeg.background[i],FALSE);
    SetDlgItemInt(h,110,s.webp.quality,FALSE);CheckDlgButton(h,111,s.webp.lossless?BST_CHECKED:BST_UNCHECKED);SendDlgItemMessageW(h,112,CB_SETCURSEL,s.webp.method,0);
    SendDlgItemMessageW(h,120,CB_SETCURSEL,s.tiffCompression,0);CheckDlgButton(h,121,s.indexed.interlaced?BST_CHECKED:BST_UNCHECKED);
    CheckDlgButton(h,122,s.indexed.transparency?BST_CHECKED:BST_UNCHECKED);SendDlgItemMessageW(h,123,CB_SETCURSEL,s.indexed.dither,0);
    state.updating=false;sync(h);
}
INT_PTR CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l) {
    auto* state=reinterpret_cast<State*>(GetWindowLongPtrW(h,DWLP_USER));
    if(m==WM_INITDIALOG) {
        state=reinterpret_cast<State*>(l);SetWindowLongPtrW(h,DWLP_USER,l);state->updating=true;
        for(const auto* text:{L"4:4:4（色を間引かない）",L"4:2:2",L"4:2:0（通常）"})SendDlgItemMessageW(h,101,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(text));
        for(const auto* text:{L"0（速い）",L"1",L"2",L"3",L"4（通常）",L"5",L"6（高圧縮）"})SendDlgItemMessageW(h,112,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(text));
        for(const auto* text:{L"非圧縮",L"LZW",L"ZIP"})SendDlgItemMessageW(h,120,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(text));
        for(const auto* text:{L"なし",L"規則的",L"誤差拡散"})SendDlgItemMessageW(h,123,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(text));
        SendDlgItemMessageW(h,201,TBM_SETRANGE,TRUE,MAKELPARAM(1,100));fill(h,*state,state->value);return TRUE;
    }
    if(!state)return FALSE;
    if(m==WM_HSCROLL&&reinterpret_cast<HWND>(l)==GetDlgItem(h,201)){SetDlgItemInt(h,100,UINT(SendDlgItemMessageW(h,201,TBM_GETPOS,0,0)),FALSE);return TRUE;}
    if(m==WM_COMMAND) {
        const auto id=LOWORD(w);
        if(id==IDCANCEL){EndDialog(h,IDCANCEL);return TRUE;}
        if(id==202){fill(h,*state,SaveDefaults{});return TRUE;}
        if(id==IDOK){if(auto s=read(h)){state->value=*s;EndDialog(h,IDOK);}return TRUE;}
        if(!state->updating)sync(h);
    }
    if(m==WM_CLOSE){EndDialog(h,IDCANCEL);return TRUE;}
    return FALSE;
}
}
bool editSaveDefaults(HWND owner,SaveDefaults& settings) {
    State state{settings};const auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(222),owner,proc,reinterpret_cast<LPARAM>(&state));
    if(result==-1)throw std::runtime_error("保存設定を開けません。");
    if(result!=IDOK)return false;settings=state.value;return true;
}
}
