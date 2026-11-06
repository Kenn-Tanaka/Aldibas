#include "LicenseDialog.h"
#include "LicenseDocuments.h"
#include "LicenseClipboard.h"
#include "UiFont.h"
#include <stdexcept>

namespace aldibas {
namespace {
struct State {std::vector<LicenseDocument> documents;LicenseCopyHandler copy;size_t displayed{};bool displayReady{};};
bool display(HWND h,const std::wstring& text){return SendDlgItemMessageW(h,101,WM_SETTEXT,0,reinterpret_cast<LPARAM>(text.c_str()))!=0 && GetWindowTextLengthW(GetDlgItem(h,101))==int(text.size());}
std::wstring error(const std::exception& ex){
    const char* text=ex.what();const int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text,-1,nullptr,0);
    if(!n)return L"文書をコピーできませんでした。";
    std::wstring result(n,L'\0');MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text,-1,result.data(),n);result.pop_back();return result;
}
INT_PTR CALLBACK proc(HWND h,UINT message,WPARAM w,LPARAM l){
    auto* state=reinterpret_cast<State*>(GetWindowLongPtrW(h,DWLP_USER));
    try{
        if(message==WM_INITDIALOG){
            state=reinterpret_cast<State*>(l);SetWindowLongPtrW(h,DWLP_USER,l);
            SendDlgItemMessageW(h,101,EM_SETLIMITTEXT,0x7ffffffe,0);
            for(const auto& document:state->documents)if(SendDlgItemMessageW(h,100,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(document.title.c_str()))<0)throw std::bad_alloc();
            SendDlgItemMessageW(h,100,LB_SETCURSEL,0,0);
            if(!display(h,state->documents.front().text))throw std::runtime_error("ライセンスを表示できません。");
            state->displayReady=true;
            return TRUE;
        }
        if(message==WM_CLOSE){EndDialog(h,IDOK);return TRUE;}
        if(message!=WM_COMMAND || !state)return FALSE;
        const auto id=LOWORD(w);
        if(id==IDOK || id==IDCANCEL){EndDialog(h,IDOK);return TRUE;}
        if(id==100 && HIWORD(w)==LBN_SELCHANGE){
            const auto index=SendDlgItemMessageW(h,100,LB_GETCURSEL,0,0);
            if(index<0 || size_t(index)>=state->documents.size())return TRUE;
            state->displayReady=false;EnableWindow(GetDlgItem(h,102),FALSE);
            if(!display(h,state->documents[index].text)){SendDlgItemMessageW(h,100,LB_SETCURSEL,state->displayed,0);throw std::runtime_error("ライセンスを表示できません。");}
            state->displayed=size_t(index);state->displayReady=true;EnableWindow(GetDlgItem(h,102),TRUE);
            SetDlgItemTextW(h,104,L"");return TRUE;
        }
        if(id==102 || id==103){
            auto documents=std::span<const LicenseDocument>(state->documents);
            if(id==102){if(!state->displayReady)throw std::runtime_error("文書を表示し直してからコピーしてください。");documents=documents.subspan(state->displayed,1);}
            const auto text=licenseText(documents);state->copy(h,text);
            SetDlgItemTextW(h,104,id==102?L"表示中の文書をコピーしました。":L"全ての文書をコピーしました。");return TRUE;
        }
    }catch(const std::exception& ex){
        try{const auto text=error(ex);SetDlgItemTextW(h,104,text.c_str());}
        catch(...){SetDlgItemTextW(h,104,L"メモリが不足しています。コピーできませんでした。");}
        if(message==WM_INITDIALOG)EndDialog(h,-2);
        return TRUE;
    }
    return FALSE;
}
}
void showLicenseDialog(HWND owner,LicenseCopyHandler copy){
    State state{loadLicenseDocuments(),copy?std::move(copy):LicenseCopyHandler([](HWND h,std::wstring_view t){copyLicenseText(h,t);})};
    const auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(230),owner,proc,reinterpret_cast<LPARAM>(&state));
    if(result<0)throw std::runtime_error("ライセンス・謝辞の画面を開けません。");
}
}
