#include "UiFont.h"
#include "RecentFilesDialog.h"
#include <stdexcept>
#include <algorithm>

namespace aldibas {
namespace {
struct State {RecentFiles value;std::vector<std::wstring> labels;};
void list(HWND h,const State& state) {
    SendDlgItemMessageW(h,102,LB_RESETCONTENT,0,0);
    for(const auto& label:state.labels)SendDlgItemMessageW(h,102,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
    const auto control=GetDlgItem(h,102);const auto dc=GetDC(control);int width{};
    if(dc){const auto font=reinterpret_cast<HFONT>(SendMessageW(control,WM_GETFONT,0,0));const auto old=font?SelectObject(dc,font):nullptr;
        for(const auto& label:state.labels){SIZE size{};if(GetTextExtentPoint32W(dc,label.c_str(),int(label.size()),&size))width=std::max(width,int(size.cx));}
        if(old)SelectObject(dc,old);ReleaseDC(control,dc);}
    SendDlgItemMessageW(h,102,LB_SETHORIZONTALEXTENT,width+8,0);
    EnableWindow(GetDlgItem(h,103),!state.value.paths.empty());
}
bool valid(HWND h){BOOL ok{};const auto n=GetDlgItemInt(h,101,&ok,FALSE);return ok&&n<=MaxRecentFiles;}
INT_PTR CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l) {
    auto* s=reinterpret_cast<State*>(GetWindowLongPtrW(h,DWLP_USER));
    if(m==WM_INITDIALOG){s=reinterpret_cast<State*>(l);SetWindowLongPtrW(h,DWLP_USER,l);SetDlgItemInt(h,101,s->value.limit,FALSE);list(h,*s);return TRUE;}
    if(!s)return FALSE;
    if(m==WM_COMMAND){
        switch(LOWORD(w)){
        case IDCANCEL:EndDialog(h,IDCANCEL);return TRUE;
        case 103:s->value.paths.clear();s->labels.clear();list(h,*s);return TRUE;
        case IDOK:if(valid(h)){resizeRecentFiles(s->value,GetDlgItemInt(h,101,nullptr,FALSE));EndDialog(h,IDOK);}return TRUE;
        case 101:if(HIWORD(w)==EN_CHANGE){const bool ok=valid(h);EnableWindow(GetDlgItem(h,IDOK),ok);SetDlgItemTextW(h,104,ok?L"0にすると既存履歴を消去し、記録を停止します。":L"0～20の整数を入力してください。");}return TRUE;
        }
    }
    if(m==WM_CLOSE){EndDialog(h,IDCANCEL);return TRUE;}return FALSE;
}
}
bool editRecentFiles(HWND owner,RecentFiles& recent) {
    State s{recent,{}};
    for(const auto& path:recent.paths)s.labels.push_back(path.filename().wstring()+L"  ("+path.parent_path().filename().wstring()+L")  —  "+path.wstring());
    const auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(223),owner,proc,reinterpret_cast<LPARAM>(&s));
    if(result==-1)throw std::runtime_error("ファイル履歴の設定を開けません。");if(result!=IDOK)return false;recent=std::move(s.value);return true;
}
}
