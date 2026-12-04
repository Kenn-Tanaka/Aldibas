#include "GeometryDialog.h"
#include "UiFont.h"
#include "core/BackgroundJob.h"
#include "core/MemoryAdmission.h"
#include "io/ProcessMemory.h"
#include <commctrl.h>
#include <cwchar>
#include <cmath>
#include <climits>
#include <format>
namespace aldibas {
namespace {
struct State {
    const PngImage& image;
    const ImageDocument& document;
    bool rotation;
    RotationOptions options;
    GeometrySize initialSize;
    int last{101};
    bool updating{true},closing{};
    BackgroundJob<PngImage> job;std::optional<PngImage> result;
};
std::wstring message(const std::exception& e){if(dynamic_cast<const std::bad_alloc*>(&e))return L"変形用のメモリを確保できません。元画像は変更していません。";const int n=MultiByteToWideChar(CP_UTF8,0,e.what(),-1,nullptr,0);if(n<1)return L"変形できません。元画像は変更していません。";std::wstring text(n,L'\0');MultiByteToWideChar(CP_UTF8,0,e.what(),-1,text.data(),n);text.pop_back();return text;}
double angle(HWND h){wchar_t text[96]{};GetDlgItemTextW(h,101,text,96);wchar_t* end{};auto value=std::wcstod(text,&end);if(end==text||*end||!std::isfinite(value)||value< -360||value>360)throw std::invalid_argument("角度は−360～360度の数値で指定してください。");return value;}
int dimension(HWND h,int id) {
    wchar_t text[11]{};
    const int count=GetDlgItemTextW(h,id,text,_countof(text));
    BOOL valid{};
    const auto value=GetDlgItemInt(h,id,&valid,FALSE);
    if(!valid || !value || value>INT_MAX || GetWindowTextLengthW(GetDlgItem(h,id))!=count ||
       !std::all_of(text,text+count,[](wchar_t ch){return ch>=L'0' && ch<=L'9';}))
        throw std::invalid_argument("幅と高さには正の整数を指定してください。");
    return int(value);
}
void controls(HWND h,State&,bool enabled){for(int id:{101,102,103,104,201})if(auto control=GetDlgItem(h,id))EnableWindow(control,enabled);EnableWindow(GetDlgItem(h,IDOK),enabled);SetDlgItemTextW(h,IDCANCEL,enabled?L"キャンセル":L"中止");if(!enabled)EnableWindow(GetDlgItem(h,IDCANCEL),TRUE);}
GeometrySize read(HWND h,State& s){
    auto selected=SendDlgItemMessageW(h,104,CB_GETCURSEL,0,0);if(selected==CB_ERR)throw std::invalid_argument("補間方式を選択してください。");s.options.method=Resampling(SendDlgItemMessageW(h,104,CB_GETITEMDATA,selected,0));
    GeometrySize size;
    const auto& source=s.image.buffer;
    if(s.rotation){s.options.angle=angle(h);s.options.transparent=IsDlgButtonChecked(h,103)==BST_CHECKED;size=rotationSize(source.width,source.height,s.options.angle);}
    else size=readResizeDimensions(h,101,102);
    if(s.rotation?normalizedRotation(s.options.angle)!=0:(size.width!=source.width||size.height!=source.height))
        s.document.checkGeometrySize(size.width,size.height);
    SetDlgItemTextW(h,111,std::format(L"出力 {} × {} px",size.width,size.height).c_str());
    return size;
}
void validate(HWND h,State& s){if(s.updating||s.job.busy()||s.closing)return;try{read(h,s);EnableWindow(GetDlgItem(h,IDOK),TRUE);SetDlgItemTextW(h,110,s.rotation?L"右回りが正の角度です。画像全体を残すように余白を追加します。":L"縦横比は元画像を基準に計算します。");}catch(const std::exception& e){EnableWindow(GetDlgItem(h,IDOK),FALSE);SetDlgItemTextW(h,110,message(e).c_str());SetDlgItemTextW(h,111,L"出力サイズを確認してください。");}}
void cancel(HWND h,State& s){if(s.job.busy()){s.closing=true;s.job.cancel();EnableWindow(GetDlgItem(h,IDCANCEL),FALSE);SetDlgItemTextW(h,110,L"中止しています… 元画像は変更しません。");}else EndDialog(h,IDCANCEL);}
INT_PTR CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l){auto* s=reinterpret_cast<State*>(GetWindowLongPtrW(h,DWLP_USER));
    if(m==WM_INITDIALOG){s=reinterpret_cast<State*>(l);SetWindowLongPtrW(h,DWLP_USER,l);
        addResamplingChoices(GetDlgItem(h,104),s->rotation);
        if(s->rotation){SetDlgItemTextW(h,101,L"0");CheckDlgButton(h,103,BST_CHECKED);SendDlgItemMessageW(h,104,CB_SETCURSEL,2,0);SendDlgItemMessageW(h,201,UDM_SETBUDDY,reinterpret_cast<WPARAM>(GetDlgItem(h,101)),0);SendDlgItemMessageW(h,201,UDM_SETRANGE32,static_cast<WPARAM>(-360),360);}
        else {
            SetDlgItemInt(h,101,s->initialSize.width,FALSE);
            SetDlgItemInt(h,102,s->initialSize.height,FALSE);
            const auto& source=s->image.buffer;
            const auto ratioError=int64_t(s->initialSize.width)*source.height-int64_t(s->initialSize.height)*source.width;
            CheckDlgButton(h,103,std::abs(ratioError)<=std::max(source.width,source.height)/2?BST_CHECKED:BST_UNCHECKED);
            SendDlgItemMessageW(h,104,CB_SETCURSEL,static_cast<WPARAM>(s->options.method),0);
        }
        SendDlgItemMessageW(h,101,EM_SETLIMITTEXT,s->rotation?40:10,0);if(!s->rotation)SendDlgItemMessageW(h,102,EM_SETLIMITTEXT,10,0);s->updating=false;validate(h,*s);return TRUE;
    }
    if(!s)return FALSE;
    try{
        if(m==WM_TIMER&&w==1){if(auto result=s->job.poll()){s->result.emplace(std::move(*result));EndDialog(h,IDOK);return TRUE;}if(!s->job.busy()){KillTimer(h,1);if(s->closing)EndDialog(h,IDCANCEL);}return TRUE;}
        if(m==WM_CLOSE){cancel(h,*s);return TRUE;}
        if(m==WM_NOTIFY&&s->rotation&&reinterpret_cast<NMHDR*>(l)->code==UDN_DELTAPOS){if(s->job.busy()||s->closing)return TRUE;auto* delta=reinterpret_cast<NMUPDOWN*>(l);try{auto value=std::clamp(angle(h)-delta->iDelta,-360.,360.);SetDlgItemTextW(h,101,std::format(L"{:.3f}",value).c_str());}catch(...){}SetWindowLongPtrW(h,DWLP_MSGRESULT,1);return TRUE;}
        if(m==WM_COMMAND){const auto id=LOWORD(w),event=HIWORD(w);if(id==IDCANCEL){cancel(h,*s);return TRUE;}if(s->job.busy()||s->closing||s->updating)return TRUE;
            if(id==IDOK) {
                const auto size=read(h,*s);
                const auto& image=s->image;
                const bool originalSize=size.width==image.buffer.width && size.height==image.buffer.height;
                const bool alreadyOriginal=s->initialSize.width==image.buffer.width && s->initialSize.height==image.buffer.height;
                if(s->rotation?normalizedRotation(s->options.angle)==0:originalSize && alreadyOriginal) {
                    EndDialog(h,IDCANCEL); return TRUE;
                }
                const auto options=s->options;const bool rotation=s->rotation;
                controls(h,*s,false);SetDlgItemTextW(h,110,L"変形を計算しています… 中止できます。");
                s->job.request([&image,options,size,rotation](std::stop_token stop) {
                    return rotation?renderRotation(image,options,stop):renderResize(image,size.width,size.height,options.method,stop);
                });
                if(!SetTimer(h,1,20,nullptr)){s->job.shutdown();throw std::runtime_error("変形の完了を監視できません。");}return TRUE;
            }
            if(!s->rotation){const bool edited=(id==101||id==102)&&event==EN_CHANGE;if(edited)s->last=id;
                if((edited||id==103)&&IsDlgButtonChecked(h,103)==BST_CHECKED){BOOL ok{};auto value=GetDlgItemInt(h,s->last,&ok,FALSE);const bool width=s->last==101;const auto& b=s->image.buffer;const auto calculated=(int64_t(value)*(width?b.height:b.width)+(width?b.width:b.height)/2)/(width?b.width:b.height);s->updating=true;if(ok&&value&&value<=INT_MAX&&calculated<=INT_MAX)SetDlgItemInt(h,width?102:101,UINT(std::max<int64_t>(1,calculated)),FALSE);else SetDlgItemTextW(h,width?102:101,L"");s->updating=false;}
            }
            validate(h,*s);return TRUE;
        }
    }catch(const std::exception& e){KillTimer(h,1);s->job.shutdown();s->closing=false;controls(h,*s,true);validate(h,*s);SetDlgItemTextW(h,110,message(e).c_str());}
    return FALSE;
}
std::optional<PngImage> runGeometry(HWND owner,State& state) {
    const auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(state.rotation?133:132),owner,proc,reinterpret_cast<LPARAM>(&state));
    state.job.shutdown();
    if(result==-1) throw std::runtime_error("変形の画面を開けません。");
    return result==IDOK?std::move(state.result):std::nullopt;
}
}
std::optional<PngImage> editGeometry(HWND owner,const ImageDocument& document,bool rotation,std::array<uint16_t,3> background){
    const auto& image=document.image();
    State state{image,document,rotation,RotationOptions{0,rotation?Resampling::Bicubic:Resampling::Smooth,true,background},
        {image.buffer.width,image.buffer.height}};
    return runGeometry(owner,state);
}
GeometrySize readResizeDimensions(HWND dialog,int widthId,int heightId) {
    return {dimension(dialog,widthId),dimension(dialog,heightId)};
}
void addResamplingChoices(HWND combo,bool rotation) {
    const wchar_t* labels[]{L"最近傍",L"滑らか（従来方式）",L"バイリニア",L"バイキュービック",L"Lanczos-3"};
    for(int i=0;i<5;++i) {
        if(rotation && (i==1 || i==4)) continue;
        const auto row=SendMessageW(combo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(labels[i]));
        if(row>=0) SendMessageW(combo,CB_SETITEMDATA,row,i);
    }
}

namespace {
struct PromotionState {
    const ImageBuffer& source;
    BackgroundJob<ImageBuffer> job;
    std::optional<ImageBuffer> result;
    std::exception_ptr error;
    bool closing{};
};
INT_PTR CALLBACK promotionProc(HWND h,UINT m,WPARAM w,LPARAM l) {
    auto* s=reinterpret_cast<PromotionState*>(GetWindowLongPtrW(h,DWLP_USER));
    if(m==WM_INITDIALOG) {
        s=reinterpret_cast<PromotionState*>(l);SetWindowLongPtrW(h,DWLP_USER,l);
        try {
            const auto& source=s->source;
            s->job.request([&source](std::stop_token stop){InputMemoryScope memory(checkProcessInputMemory);return render16BitPromotion(source,stop);});
            if(!SetTimer(h,1,20,nullptr))throw std::runtime_error("変換の完了を監視できません。");
        } catch(...) {s->error=std::current_exception();s->job.shutdown();EndDialog(h,IDCANCEL);}
        return TRUE;
    }
    if(!s)return FALSE;
    if(m==WM_CLOSE||(m==WM_COMMAND&&LOWORD(w)==IDCANCEL)) {
        if(!s->closing){s->closing=true;s->job.cancel();EnableWindow(GetDlgItem(h,IDCANCEL),FALSE);SetDlgItemTextW(h,100,L"中止しています… 元画像は変更しません。");}
        return TRUE;
    }
    if(m==WM_TIMER&&w==1) {
        try {
            if(auto result=s->job.poll()){s->result.emplace(std::move(*result));KillTimer(h,1);EndDialog(h,IDOK);}
            else if(s->closing&&!s->job.busy()){KillTimer(h,1);EndDialog(h,IDCANCEL);}
        } catch(...) {s->error=std::current_exception();KillTimer(h,1);s->job.shutdown();EndDialog(h,IDCANCEL);}
        return TRUE;
    }
    return FALSE;
}
}
std::optional<ImageBuffer> prepare16BitPromotion(HWND owner,const ImageDocument& document) {
    document.check16BitPromotion();
    return prepare16BitPromotionForOpen(owner,document.image().buffer);
}
std::optional<ImageBuffer> prepare16BitPromotionForOpen(HWND owner,const ImageBuffer& source) {
    if(source.depth!=8)throw std::invalid_argument("8bit画像を指定してください。");
    PromotionState state{source};
    const auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(232),owner,promotionProc,reinterpret_cast<LPARAM>(&state));
    state.job.shutdown();
    if(state.error)std::rethrow_exception(state.error);
    if(result==-1)throw std::runtime_error("16bit変換の画面を開けません。");
    return result==IDOK?std::move(state.result):std::nullopt;
}
}
