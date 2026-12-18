#include "BatchExportDialog.h"
#include "UiFont.h"
#include "core/BackgroundJob.h"
#include <commctrl.h>
#include <shlobj.h>
#include <format>
namespace aldibas {
namespace {
const wchar_t* statusText(BatchExportStatus status){switch(status){case BatchExportStatus::Pending:return L"待機";case BatchExportStatus::Running:return L"処理中";case BatchExportStatus::Success:return L"成功";case BatchExportStatus::Failure:return L"失敗";case BatchExportStatus::Cancelled:return L"中止";case BatchExportStatus::NotProcessed:return L"未処理";}return L"";}
struct ProgressState {const BatchExportPlan& plan;std::span<const BatchDialogSource> sources;JpegOptions options;std::unique_ptr<BatchExportJob> job;bool stopping{};std::vector<BatchExportStatus> shown;};
void stopExport(HWND h,ProgressState& state){if(!state.job)return;state.job->requestStop();state.stopping=true;EnableWindow(GetDlgItem(h,IDCANCEL),FALSE);SetDlgItemTextW(h,102,L"中止を要求しました。処理中のJPEGの終了を待っています…");}
INT_PTR CALLBACK progressProc(HWND h,UINT m,WPARAM w,LPARAM l){auto* state=reinterpret_cast<ProgressState*>(GetWindowLongPtrW(h,DWLP_USER));
    try{
        if(m==WM_INITDIALOG){state=reinterpret_cast<ProgressState*>(l);SetWindowLongPtrW(h,DWLP_USER,l);auto list=GetDlgItem(h,101);ListView_SetExtendedListViewStyle(list,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER);
            const wchar_t* names[]{L"結果",L"タブ",L"出力先",L"詳細"};const int widths[]{70,70,300,350};for(int i=0;i<4;++i){LVCOLUMNW column{};column.mask=LVCF_TEXT|LVCF_WIDTH;column.pszText=const_cast<wchar_t*>(names[i]);column.cx=MulDiv(widths[i],int(GetDpiForWindow(h)),96);ListView_InsertColumn(list,i,&column);}
            std::vector<BatchExportImage> images;for(const auto& source:state->sources)images.push_back({source.source.id,source.image});state->job=std::make_unique<BatchExportJob>(state->plan,images,state->options);
            for(size_t i=0;i<state->plan.items.size();++i){const auto& item=state->plan.items[i];LVITEMW row{};row.mask=LVIF_TEXT;row.iItem=int(i);row.pszText=const_cast<wchar_t*>(L"待機");ListView_InsertItem(list,&row);auto id=std::format(L"[{}]",item.id);ListView_SetItemText(list,int(i),1,id.data());auto path=item.output.wstring();ListView_SetItemText(list,int(i),2,path.data());}
            state->shown.resize(state->plan.items.size(),BatchExportStatus::Pending);EnableWindow(GetDlgItem(h,IDOK),FALSE);SendDlgItemMessageW(h,100,PBM_SETRANGE32,0,LPARAM(state->plan.items.size()));state->job->start();SetTimer(h,1,33,nullptr);return TRUE;
        }
        if(!state)return FALSE;
        if(m==WM_TIMER&&w==1){auto snapshot=state->job->snapshot();size_t success{},failure{},cancelled{},remaining{},completed{};std::wstring current;
            for(size_t i=0;i<snapshot.results.size();++i){const auto& item=snapshot.results[i];if(state->shown[i]!=item.status){state->shown[i]=item.status;ListView_SetItemText(GetDlgItem(h,101),int(i),0,const_cast<wchar_t*>(statusText(item.status)));
                if(item.error[0]){const int n=MultiByteToWideChar(CP_UTF8,0,item.error.data(),-1,nullptr,0);if(n){std::wstring error(size_t(n),L'\0');MultiByteToWideChar(CP_UTF8,0,item.error.data(),-1,error.data(),n);ListView_SetItemText(GetDlgItem(h,101),int(i),3,error.data());}}
                }
                switch(item.status){case BatchExportStatus::Success:++success;++completed;break;case BatchExportStatus::Failure:++failure;++completed;break;case BatchExportStatus::Cancelled:++cancelled;++completed;break;case BatchExportStatus::NotProcessed:++remaining;break;case BatchExportStatus::Running:current=std::format(L"[{}] {}",item.id,item.output.filename().wstring());break;default:break;}}
            SendDlgItemMessageW(h,100,PBM_SETPOS,WPARAM(completed),0);
            if(snapshot.finished){KillTimer(h,1);SetDlgItemTextW(h,102,cancelled||remaining?L"中止しました。成功したファイルは残しています。":L"書き出しが終了しました。");SetDlgItemTextW(h,103,std::format(L"成功 {} ／ 失敗 {} ／ 中止 {} ／ 未処理 {}",success,failure,cancelled,remaining).c_str());EnableWindow(GetDlgItem(h,IDCANCEL),FALSE);EnableWindow(GetDlgItem(h,IDOK),TRUE);}
            else if(!state->stopping)SetDlgItemTextW(h,102,std::format(L"{} / {}枚を処理済み　{}",completed,snapshot.results.size(),current).c_str());return TRUE;
        }
        if(m==WM_CLOSE||(m==WM_COMMAND&&(LOWORD(w)==IDCANCEL||LOWORD(w)==IDOK))){if(state->job&&!state->job->finished()){stopExport(h,*state);return TRUE;}EndDialog(h,IDOK);return TRUE;}
    }catch(...){if(m==WM_INITDIALOG){EndDialog(h,-1);return TRUE;}if(state){stopExport(h,*state);SetDlgItemTextW(h,102,L"結果表示を更新できません。処理の終了を待っています。");if(state->job&&state->job->finished()){KillTimer(h,1);EnableWindow(GetDlgItem(h,IDOK),TRUE);}}return TRUE;}
    return FALSE;
}
void runExport(HWND owner,const BatchExportPlan& plan,std::span<const BatchDialogSource> sources,const JpegOptions& options,const std::function<void(const std::filesystem::path&)>& exported){ProgressState state{plan,sources,options};const auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(229),owner,progressProc,reinterpret_cast<LPARAM>(&state));
    if(state.job && exported){const auto snap=state.job->snapshot();for(const auto& item:snap.results)if(item.status==BatchExportStatus::Success)exported(item.output);}
    state.job.reset();if(result==-1)throw std::runtime_error("一括書き出しを開始できません。");}
struct State {
    std::span<const BatchDialogSource> sources;JpegOptions options;const BatchPreview& preview;
    const std::function<void(const std::filesystem::path&)>& exported;
    BackgroundJob<BatchExportPlan> job;std::optional<BatchExportPlan> plan;
    bool updating{true};
};
std::wstring text(HWND h,int id){auto control=GetDlgItem(h,id);int length=GetWindowTextLengthW(control);std::wstring value(size_t(length)+1,L'\0');GetWindowTextW(control,value.data(),length+1);value.resize(size_t(length));return value;}
bool quality(HWND h,State& s){BOOL valid{};auto q=GetDlgItemInt(h,103,&valid,FALSE);if(!valid||q<1||q>100||GetWindowTextLengthW(GetDlgItem(h,103))>3)return false;s.options.quality=int(q);return true;}
int representative(HWND h){auto row=SendDlgItemMessageW(h,105,CB_GETCURSEL,0,0);if(row==CB_ERR)return -1;return int(SendDlgItemMessageW(h,105,CB_GETITEMDATA,row,0));}
void buttons(HWND h,State& s){bool valid=quality(h,s);EnableWindow(GetDlgItem(h,106),valid&&representative(h)>=0);EnableWindow(GetDlgItem(h,113),valid&&s.plan.has_value());EnableWindow(GetDlgItem(h,114),valid&&s.plan.has_value());if(valid)SendDlgItemMessageW(h,104,TBM_SETPOS,TRUE,s.options.quality);}
void summary(HWND h,State& s){SetDlgItemTextW(h,109,std::format(L"サンプリング {} ／ プログレッシブ {} ／ 背景 RGB({},{},{})",s.options.sampling==0?L"4:4:4":s.options.sampling==1?L"4:2:2":L"4:2:0",s.options.progressive?L"有効":L"無効",s.options.background[0],s.options.background[1],s.options.background[2]).c_str());}
void invalidatePreview(HWND h){SetDlgItemTextW(h,107,L"代表画像の圧縮結果は未確認です。プレビューで実測サイズを確認できます。");}
void clearOutputs(HWND h,State& s){s.plan.reset();for(size_t i=0;i<s.sources.size();++i)ListView_SetItemText(GetDlgItem(h,100),int(i),2,const_cast<wchar_t*>(L""));EnableWindow(GetDlgItem(h,113),FALSE);EnableWindow(GetDlgItem(h,114),FALSE);}
void requestPlan(HWND h,State& s){if(s.updating)return;s.job.cancel();clearOutputs(h,s);KillTimer(h,1);SetTimer(h,1,100,nullptr);SetDlgItemTextW(h,108,L"出力名を確認中…");}
void selections(HWND h,State& s){const auto old=representative(h);SendDlgItemMessageW(h,105,CB_RESETCONTENT,0,0);unsigned selected{},alpha{};int choice=-1;
    for(size_t i=0;i<s.sources.size();++i)if(ListView_GetCheckState(GetDlgItem(h,100),int(i))){const auto& item=s.sources[i];auto row=SendDlgItemMessageW(h,105,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(item.name.c_str()));SendDlgItemMessageW(h,105,CB_SETITEMDATA,row,LPARAM(i));if(choice<0||int(i)==old)choice=int(row);++selected;if(item.image->hasAlpha)++alpha;}
    if(choice>=0)SendDlgItemMessageW(h,105,CB_SETCURSEL,choice,0);
    SetDlgItemTextW(h,110,std::format(L"対象 {} / {}枚 ／ アルファ付き {}枚（JPEGでは透過を背景色へ合成）",selected,s.sources.size(),alpha).c_str());
    invalidatePreview(h);buttons(h,s);requestPlan(h,s);
}
INT_PTR CALLBACK planProc(HWND h,UINT m,WPARAM w,LPARAM l){if(m==WM_INITDIALOG){SetDlgItemTextW(h,100,reinterpret_cast<const wchar_t*>(l));return TRUE;}if(m==WM_CLOSE||(m==WM_COMMAND&&(LOWORD(w)==IDOK||LOWORD(w)==IDCANCEL))){EndDialog(h,IDOK);return TRUE;}return FALSE;}
void browse(HWND h){BROWSEINFOW info{};info.hwndOwner=h;info.lpszTitle=L"JPEGの出力フォルダーを選択してください";info.ulFlags=BIF_RETURNONLYFSDIRS|BIF_NEWDIALOGSTYLE;auto id=SHBrowseForFolderW(&info);if(!id)return;struct Guard{PIDLIST_ABSOLUTE p;~Guard(){CoTaskMemFree(p);}}guard{id};std::vector<wchar_t> path(32768);if(!SHGetPathFromIDListEx(id,path.data(),DWORD(path.size()),0))throw std::runtime_error("フォルダーのパスを取得できません。");SetDlgItemTextW(h,101,path.data());}
LRESULT CALLBACK ignoreEnterProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR) noexcept {
    if(msg==WM_NCDESTROY) { RemoveWindowSubclass(hwnd,ignoreEnterProc,id); return DefSubclassProc(hwnd,msg,w,l); }
    if(msg==WM_GETDLGCODE && l && reinterpret_cast<MSG*>(l)->message==WM_KEYDOWN && reinterpret_cast<MSG*>(l)->wParam==VK_RETURN) return DLGC_WANTALLKEYS;
    if((msg==WM_KEYDOWN || msg==WM_CHAR) && w==VK_RETURN) return 0;
    return DefSubclassProc(hwnd,msg,w,l);
}
INT_PTR CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l){auto* s=reinterpret_cast<State*>(GetWindowLongPtrW(h,DWLP_USER));
    try {
    if(m==WM_INITDIALOG){s=reinterpret_cast<State*>(l);SetWindowLongPtrW(h,DWLP_USER,l);auto list=GetDlgItem(h,100);ListView_SetExtendedListViewStyle(list,LVS_EX_CHECKBOXES|LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER);
        const wchar_t* titles[]{L"タブ（チェックした画像が対象）",L"寸法・深度",L"出力ファイル名"};const int widths[]{230,145,240};
        for(int i=0;i<3;++i){LVCOLUMNW column{};column.mask=LVCF_TEXT|LVCF_WIDTH;column.pszText=const_cast<wchar_t*>(titles[i]);column.cx=MulDiv(widths[i],int(GetDpiForWindow(h)),96);ListView_InsertColumn(list,i,&column);}
        for(size_t i=0;i<s->sources.size();++i){const auto& item=s->sources[i];LVITEMW row{};row.mask=LVIF_TEXT;row.iItem=int(i);row.pszText=const_cast<wchar_t*>(item.name.c_str());ListView_InsertItem(list,&row);auto size=std::format(L"{} × {} / {}bit",item.image->buffer.width,item.image->buffer.height,item.image->buffer.depth);ListView_SetItemText(list,int(i),1,size.data());ListView_SetCheckState(list,int(i),TRUE);}
        for(const int id:{101,103})SetWindowSubclass(GetDlgItem(h,id),ignoreEnterProc,1,0);
        SendDlgItemMessageW(h,104,TBM_SETRANGE,TRUE,MAKELPARAM(1,100));SendDlgItemMessageW(h,103,EM_SETLIMITTEXT,3,0);SendDlgItemMessageW(h,101,EM_SETLIMITTEXT,32766,0);SetDlgItemInt(h,103,s->options.quality,FALSE);summary(h,*s);s->updating=false;selections(h,*s);return TRUE;}
    if(!s)return FALSE;
    if(m==WM_TIMER&&w==1){KillTimer(h,1);auto directory=text(h,101);if(directory.empty()){SetDlgItemTextW(h,108,L"出力フォルダーを指定してください。");return TRUE;}
        std::vector<BatchExportSource> sources;for(size_t i=0;i<s->sources.size();++i){auto item=s->sources[i].source;item.selected=ListView_GetCheckState(GetDlgItem(h,100),int(i))!=FALSE;sources.push_back(std::move(item));}
        s->job.request([directory=std::move(directory),sources=std::move(sources)](std::stop_token stop){return planBatchJpegExport(directory,sources,stop);});SetTimer(h,2,15,nullptr);return TRUE;}
    if(m==WM_TIMER&&w==2){if(auto result=s->job.poll()){s->plan.emplace(std::move(*result));for(size_t i=0;i<s->sources.size();++i)for(const auto& item:s->plan->items)if(item.id==s->sources[i].source.id){auto name=item.output.filename().wstring();ListView_SetItemText(GetDlgItem(h,100),int(i),2,name.data());}SetDlgItemTextW(h,108,std::format(L"{}枚の出力名を確認済み。入力元と既存ファイルは上書きしません。",s->plan->items.size()).c_str());buttons(h,*s);}if(!s->job.busy())KillTimer(h,2);return TRUE;}
    if(m==WM_NOTIFY&&reinterpret_cast<NMHDR*>(l)->hwndFrom==GetDlgItem(h,100)&&reinterpret_cast<NMHDR*>(l)->code==LVN_ITEMCHANGED&&!s->updating&&IsWindowEnabled(h)){auto* n=reinterpret_cast<NMLISTVIEW*>(l);if((n->uOldState&LVIS_STATEIMAGEMASK)!=(n->uNewState&LVIS_STATEIMAGEMASK))selections(h,*s);return TRUE;}
    if(m==WM_HSCROLL&&reinterpret_cast<HWND>(l)==GetDlgItem(h,104)&&IsWindowEnabled(h)){SetDlgItemInt(h,103,UINT(SendDlgItemMessageW(h,104,TBM_GETPOS,0,0)),FALSE);return TRUE;}
    if(m==WM_CLOSE){EndDialog(h,IDCANCEL);return TRUE;}
    if(m!=WM_COMMAND||!IsWindowEnabled(h))return FALSE;
    const int id=LOWORD(w),event=HIWORD(w);
    if(id==IDOK||id==IDCANCEL){EndDialog(h,IDCANCEL);return TRUE;}
    if(s->updating)return FALSE;
    if(id==102){browse(h);return TRUE;}
    if(id==101&&event==EN_CHANGE){requestPlan(h,*s);return TRUE;}
    if(id==103&&event==EN_CHANGE){invalidatePreview(h);buttons(h,*s);if(!quality(h,*s))SetDlgItemTextW(h,107,L"品質は1～100の整数で入力してください。");return TRUE;}
    if(id==105&&event==CBN_SELCHANGE){invalidatePreview(h);buttons(h,*s);return TRUE;}
    if(id==111||id==112){s->updating=true;for(size_t i=0;i<s->sources.size();++i)ListView_SetCheckState(GetDlgItem(h,100),int(i),id==111);s->updating=false;selections(h,*s);return TRUE;}
    if(id==106){int index=representative(h);if(index<0||!quality(h,*s))return TRUE;const auto& item=s->sources[size_t(index)];if(auto result=s->preview(h,item.source.id,*item.image,s->options)){s->options=result->options;s->updating=true;SetDlgItemInt(h,103,s->options.quality,FALSE);s->updating=false;summary(h,*s);buttons(h,*s);SetDlgItemTextW(h,107,std::format(L"代表タブ [{}]：{} bytes（{:.2f} KiB）。他の画像のサイズは異なります。",item.source.id,result->bytes,result->bytes/1024.0).c_str());}return TRUE;}
    if(id==114&&s->plan&&quality(h,*s)){auto plan=*s->plan;auto options=s->options;runExport(h,plan,s->sources,options,s->exported);requestPlan(h,*s);return TRUE;}
    if(id==113&&s->plan&&quality(h,*s)){std::wstring list=L"以下の出力名で書き出します。入力元と既存ファイルは上書きしません。\r\n\r\n";for(const auto& item:s->plan->items)list+=std::format(L"[{}] {}\r\n",item.id,item.output.wstring());if(appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(228),h,planProc,reinterpret_cast<LPARAM>(list.c_str()))==-1)throw std::runtime_error("出力計画を表示できません。");return TRUE;}
    }catch(const std::exception& e){if(s)s->updating=false;if(m==WM_INITDIALOG){EndDialog(h,-1);return TRUE;}if(s){s->plan.reset();EnableWindow(GetDlgItem(h,113),FALSE);EnableWindow(GetDlgItem(h,114),FALSE);wchar_t buffer[512];SetDlgItemTextW(h,108,formatExceptionText(e,buffer));}return TRUE;}
    return FALSE;
}
}
void showBatchJpegExport(HWND owner,std::span<const BatchDialogSource> sources,const JpegOptions& initial,const BatchPreview& preview,const std::function<void(const std::filesystem::path&)>& exported){
    if(sources.empty())return;for(const auto& item:sources)if(!item.source.id||!item.image)throw std::invalid_argument("タブの画像情報が不正です。");
    State state{sources,initial,preview,exported};auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(227),owner,proc,reinterpret_cast<LPARAM>(&state));state.job.shutdown();if(result==-1)throw std::runtime_error("一括JPEGの出力計画を開けません。");
}
}
