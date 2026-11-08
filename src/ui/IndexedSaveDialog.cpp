#include "IndexedSaveDialogInternal.h"
#include "core/BackgroundJob.h"
#include "app/Resources.h"
#include "UiFont.h"
#include "ScreenColor.h"
#include "ScreenImage.h"
#include <commctrl.h>
#include <windowsx.h>
#include <algorithm>
#include <chrono>
#include <future>
#include <optional>

namespace aldibas {
namespace {
using State=IndexedDialogState;
std::wstring message(const std::exception& e){
    if(dynamic_cast<const std::bad_alloc*>(&e))return L"プレビュー用メモリを確保できません。";
    int n=MultiByteToWideChar(CP_UTF8,0,e.what(),-1,nullptr,0);if(!n)return L"プレビューを作成できません。";
    std::wstring s(n,L'\0');MultiByteToWideChar(CP_UTF8,0,e.what(),-1,s.data(),n);s.pop_back();return s;
}
IndexedOptions controls(HWND dlg){IndexedOptions o;
    o.png8=SendDlgItemMessageW(dlg,102,CB_GETCURSEL,0,0)==1;
    o.dither=int(SendDlgItemMessageW(dlg,103,CB_GETCURSEL,0,0));
    o.monochrome=IsDlgButtonChecked(dlg,109)==BST_CHECKED;
    o.perceptual=IsDlgButtonChecked(dlg,113)==BST_CHECKED;BOOL ok1{},ok2{};o.paletteColors=GetDlgItemInt(dlg,115,&ok1,FALSE);o.ditherPercent=GetDlgItemInt(dlg,117,&ok2,FALSE);if(!ok1)o.paletteColors=0;if(!ok2)o.ditherPercent=-1;o.serpentine=IsDlgButtonChecked(dlg,118)==BST_CHECKED;if(o.perceptual&&!o.monochrome)o.dither=2;
    o.threshold=GetScrollPos(GetDlgItem(dlg,110),SB_CTL);
    o.interlaced=IsDlgButtonChecked(dlg,101)==BST_CHECKED;
    o.transparency=IsDlgButtonChecked(dlg,104)==BST_CHECKED;return o;
}
void updateMonoControls(HWND dlg,const State& s){
    bool indexed=s.gif||SendDlgItemMessageW(dlg,102,CB_GETCURSEL,0,0)==1;
    bool mono=indexed&&IsDlgButtonChecked(dlg,109)==BST_CHECKED;
    EnableWindow(GetDlgItem(dlg,109),indexed&&!s.editing);
    bool perceptual=indexed&&!mono&&IsDlgButtonChecked(dlg,113)==BST_CHECKED;EnableWindow(GetDlgItem(dlg,113),indexed&&!mono&&!s.editing);for(int id:{114,115,116,117,118})EnableWindow(GetDlgItem(dlg,id),perceptual);EnableWindow(GetDlgItem(dlg,103),!perceptual);
    bool threshold=mono&&SendDlgItemMessageW(dlg,103,CB_GETCURSEL,0,0)==0;
    for(int id:{110,111,112})EnableWindow(GetDlgItem(dlg,id),threshold);
}
void request(HWND dlg,State& s){
    s.stop.request_stop();
    auto value=controls(dlg);if(value.perceptual&&!value.monochrome&&(value.paletteColors<2||value.paletteColors>256||value.ditherPercent<0||value.ditherPercent>100)){++s.generation;s.pending=false;s.decoded.reset();EnableWindow(GetDlgItem(dlg,IDOK),FALSE);SetDlgItemTextW(dlg,107,L"色数は2～256、拡散強度は0～100を指定してください。");return;}
    ++s.generation;s.pending=true;s.decoded.reset();EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
    SetDlgItemTextW(dlg,107,L"プレビューを作成中…");InvalidateRect(GetDlgItem(dlg,106),nullptr,FALSE);
    if(!SetTimer(dlg,1,80,nullptr)){s.pending=false;SetDlgItemTextW(dlg,107,L"プレビューを開始できません。");}
}
IndexedPreviewResult render(const PngImage& image,IndexedOptions options,bool gif,unsigned generation,std::stop_token stop){
    check(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED),"プレビューを初期化できません。");
    struct Com {~Com(){CoUninitialize();}} com;
    GUID id{};check(CoCreateGuid(&id),"プレビュー名を作成できません。");wchar_t text[40]{};StringFromGUID2(id,text,40);
    auto folder=std::filesystem::temp_directory_path()/(std::wstring(L"Aldibas-indexed-")+text);
    if(!std::filesystem::create_directory(folder))throw std::runtime_error("プレビュー用フォルダーを作成できません。");
    const auto path=folder/(gif?L"preview.gif":L"preview.png");
    struct Cleanup {std::filesystem::path folder,path;~Cleanup(){std::error_code e;std::filesystem::remove(path,e);std::filesystem::remove(folder,e);}} cleanup{folder,path};
    WicImageIO io;io.save(path,image,options.interlaced,{},1,{},options,stop);
    checkCancellation(stop);auto decoded=io.load(path);checkCancellation(stop);return {std::move(decoded),generation};
}
LRESULT CALLBACK previewProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data){
    auto& s=*reinterpret_cast<State*>(data);
    if(msg==WM_LBUTTONDOWN&&s.zoom){s.drag={GET_X_LPARAM(l),GET_Y_LPARAM(l)};SetCapture(hwnd);}
    if(msg==WM_MOUSEMOVE&&GetCapture()==hwnd){POINT p{GET_X_LPARAM(l),GET_Y_LPARAM(l)};s.pan.x+=p.x-s.drag.x;s.pan.y+=p.y-s.drag.y;s.drag=p;InvalidateRect(hwnd,nullptr,FALSE);}
    if(msg==WM_LBUTTONUP&&GetCapture()==hwnd)ReleaseCapture();
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(hwnd,previewProc,1);
    return DefSubclassProc(hwnd,msg,w,l);
}
INT_PTR CALLBACK dialogProc(HWND dlg,UINT msg,WPARAM w,LPARAM l){
    if(msg==WM_INITDIALOG){
        SetWindowLongPtrW(dlg,DWLP_USER,l);auto& s=*reinterpret_cast<State*>(l);auto& o=s.options;
        if(s.gif){ShowWindow(GetDlgItem(dlg,105),SW_HIDE);ShowWindow(GetDlgItem(dlg,102),SW_HIDE);ShowWindow(GetDlgItem(dlg,101),SW_HIDE);}
        auto format=GetDlgItem(dlg,102);SendMessageW(format,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"フルカラー（PNG）"));SendMessageW(format,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"256色パレット"));SendMessageW(format,CB_SETCURSEL,o.png8?1:0,0);
        auto dither=GetDlgItem(dlg,103);for(auto label:{L"なし（2値は閾値）",L"規則的",L"誤差拡散"})SendMessageW(dither,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));SendMessageW(dither,CB_SETCURSEL,o.dither,0);
        CheckDlgButton(dlg,101,o.interlaced?BST_CHECKED:BST_UNCHECKED);CheckDlgButton(dlg,104,o.transparency?BST_CHECKED:BST_UNCHECKED);
        CheckDlgButton(dlg,113,o.perceptual?BST_CHECKED:BST_UNCHECKED);CheckDlgButton(dlg,118,o.serpentine?BST_CHECKED:BST_UNCHECKED);SetDlgItemInt(dlg,115,o.paletteColors,FALSE);SetDlgItemInt(dlg,117,o.ditherPercent,FALSE);
        CheckDlgButton(dlg,109,o.monochrome?BST_CHECKED:BST_UNCHECKED);SetScrollRange(GetDlgItem(dlg,110),SB_CTL,0,255,FALSE);SetScrollPos(GetDlgItem(dlg,110),SB_CTL,std::clamp(o.threshold,0,255),TRUE);SetDlgItemInt(dlg,112,std::clamp(o.threshold,0,255),FALSE);updateMonoControls(dlg,s);
        auto mode=GetDlgItem(dlg,120);for(auto label:{L"PNG-8（半透明）",L"GIF（二値透過）"})SendMessageW(mode,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));SendMessageW(mode,CB_SETCURSEL,0,0);if(!s.editing){ShowWindow(GetDlgItem(dlg,119),SW_HIDE);ShowWindow(mode,SW_HIDE);}
        if(s.editing){SetWindowTextW(dlg,L"画像を減色");SetDlgItemTextW(dlg,IDOK,L"適用");EnableWindow(GetDlgItem(dlg,102),FALSE);EnableWindow(GetDlgItem(dlg,101),FALSE);}
        s.initializing=false;if(s.image&&s.io){SetWindowSubclass(GetDlgItem(dlg,106),previewProc,1,reinterpret_cast<DWORD_PTR>(&s));request(dlg,s);}else {ShowWindow(GetDlgItem(dlg,106),SW_HIDE);ShowWindow(GetDlgItem(dlg,108),SW_HIDE);}
        return TRUE;
    }
    auto* s=reinterpret_cast<State*>(GetWindowLongPtrW(dlg,DWLP_USER));if(!s||s->initializing)return FALSE;
    if(s->io)screenColorMessage(*s->io,dlg,msg,w);
    if(msg==WM_TIMER&&w==1){
        try{
            if(s->job.valid()&&s->job.wait_for(std::chrono::seconds(0))==std::future_status::ready){auto result=s->job.get();if(!s->closing&&result.generation==s->generation&&!s->pending){s->decoded.emplace(std::move(result.image));s->ready=result.generation;SetDlgItemTextW(dlg,107,L"保存結果のプレビュー（透明部分は白）");EnableWindow(GetDlgItem(dlg,IDOK),TRUE);InvalidateRect(GetDlgItem(dlg,106),nullptr,FALSE);}}
            if(s->closing&&!s->job.valid()){KillTimer(dlg,1);EndDialog(dlg,IDCANCEL);return TRUE;}
            if(!s->job.valid()&&s->pending&&!s->closing){s->pending=false;auto o=controls(dlg);auto image=s->image;auto gen=s->generation;bool gif=s->gif;s->stop=std::stop_source{};auto token=s->stop.get_token();s->job=std::async(std::launch::async,[image,o,gif,gen,token]{return render(*image,o,gif,gen,token);});}
        }catch(const OperationCancelled&){if(s->closing){KillTimer(dlg,1);EndDialog(dlg,IDCANCEL);}}catch(const std::exception& e){if(s->closing){KillTimer(dlg,1);EndDialog(dlg,IDCANCEL);}else{SetDlgItemTextW(dlg,107,message(e).c_str());EnableWindow(GetDlgItem(dlg,IDOK),FALSE);}}
        return TRUE;
    }
    if(msg==WM_DRAWITEM&&w==106){auto& item=*reinterpret_cast<DRAWITEMSTRUCT*>(l);FillRect(item.hDC,&item.rcItem,GetSysColorBrush(COLOR_3DFACE));if(!s->decoded||!s->io)return TRUE;
        try{const auto& im=*s->decoded;int width=item.rcItem.right,height=item.rcItem.bottom;double scale=s->zoom?1.0:std::min(double(width)/im.buffer.width,double(height)/im.buffer.height);int dw=std::max(1,int(im.buffer.width*scale)),dh=std::max(1,int(im.buffer.height*scale));int dx=(width-dw)/2,dy=(height-dh)/2;if(s->zoom){dx=std::clamp(dx+int(s->pan.x),std::min(0,width-dw),std::max(0,width-dw));dy=std::clamp(dy+int(s->pan.y),std::min(0,height-dh),std::max(0,height-dh));}drawScreenImage(*s->io,im,item.hwndItem,item.hDC,{dx,dy,dx+dw,dy+dh},item.rcItem,s->correction);}catch(const std::exception& e){SetDlgItemTextW(dlg,107,message(e).c_str());}return TRUE;}
    if(s->closing)return msg==WM_COMMAND||msg==WM_CLOSE;
    if(msg==WM_CLOSE||(msg==WM_COMMAND&&LOWORD(w)==IDCANCEL)){s->pending=false;s->closing=true;s->stop.request_stop();if(s->job.valid()){SetDlgItemTextW(dlg,107,L"中止中… 処理の終了を待っています");for(int id:{101,102,103,104,108,109,110,IDOK,IDCANCEL})EnableWindow(GetDlgItem(dlg,id),FALSE);if(!SetTimer(dlg,1,30,nullptr))EndDialog(dlg,IDCANCEL);}else EndDialog(dlg,IDCANCEL);return TRUE;}
    if(msg==WM_HSCROLL&&reinterpret_cast<HWND>(l)==GetDlgItem(dlg,110)){
        int p=GetScrollPos(GetDlgItem(dlg,110),SB_CTL);switch(LOWORD(w)){case SB_LINELEFT:--p;break;case SB_LINERIGHT:++p;break;case SB_PAGELEFT:p-=16;break;case SB_PAGERIGHT:p+=16;break;case SB_LEFT:p=0;break;case SB_RIGHT:p=255;break;case SB_THUMBPOSITION:case SB_THUMBTRACK:p=HIWORD(w);break;default:return TRUE;}
        p=std::clamp(p,0,255);SetScrollPos(GetDlgItem(dlg,110),SB_CTL,p,TRUE);SetDlgItemInt(dlg,112,p,FALSE);if(s->image)request(dlg,*s);return TRUE;
    }
    if(msg!=WM_COMMAND)return FALSE;
    if(s->editing&&LOWORD(w)==120&&HIWORD(w)==CBN_SELCHANGE){s->gif=SendDlgItemMessageW(dlg,120,CB_GETCURSEL,0,0)==1;if(s->image)request(dlg,*s);return TRUE;}
    if(LOWORD(w)==108){s->zoom=IsDlgButtonChecked(dlg,108)==BST_CHECKED;s->pan={};InvalidateRect(GetDlgItem(dlg,106),nullptr,FALSE);return TRUE;}
    if(LOWORD(w)==IDOK){auto o=controls(dlg);if((o.perceptual&&!o.monochrome&&(o.paletteColors<2||o.paletteColors>256||o.ditherPercent<0||o.ditherPercent>100))||o.dither<0||o.dither>2||SendDlgItemMessageW(dlg,102,CB_GETCURSEL,0,0)<0){MessageBoxW(dlg,L"保存形式またはディザリングを選択してください。",L"Aldibas",MB_ICONINFORMATION);return TRUE;}if(s->image&&s->ready!=s->generation)return TRUE;s->options=o;EndDialog(dlg,IDOK);return TRUE;}
    if((LOWORD(w)==102&&HIWORD(w)==CBN_SELCHANGE)||(LOWORD(w)==103&&HIWORD(w)==CBN_SELCHANGE)||LOWORD(w)==109||LOWORD(w)==113){updateMonoControls(dlg,*s);if(s->image)request(dlg,*s);return TRUE;}
    if(s->image&&((LOWORD(w)==115||LOWORD(w)==117)&&HIWORD(w)==EN_CHANGE||LOWORD(w)==118)){request(dlg,*s);return TRUE;}
    if(s->image&&(LOWORD(w)==101||LOWORD(w)==104)){request(dlg,*s);return TRUE;}
    return FALSE;
}
}
int showIndexedSaveDialog(HWND owner,IndexedOptions& options,bool gif,const PngImage* image,WicImageIO* io,const DisplayCorrection& correction,std::optional<PngImage>* edited){
    State state{options,gif,image,io,correction};state.editing=edited!=nullptr;int result=static_cast<int>(appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(106),owner,dialogProc,reinterpret_cast<LPARAM>(&state)));if(result==IDOK&&edited&&state.decoded)*edited=std::move(state.decoded);return result;
}
}
