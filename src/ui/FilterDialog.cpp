#include "UiFont.h"
#include "FilterDialog.h"
#include <commctrl.h>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include <stdexcept>
#include <string>
#include <format>

namespace aldibas {
namespace {
const wchar_t* names[]{L"シャープ（Laplacian）",L"平滑化（Gaussian）",L"平均化",L"ぼかし",L"中間値（メディアン）",L"ノイズを加える",L"輪郭検出（Sobel）",L"モザイク",L"階調反転（ネガポジ）",L"ぶれ（モーションブラー）",L"カスタム畳み込み",L"SG平滑化（Savitzky–Golay）",L"SG微分・輪郭・強調",L"Hampel（外れ値の選択除去）"};
const wchar_t* descriptions[]{
    L"3×3のLaplacianで細部を強調します。\n適用率で強さを調整できます。",
    L"二項係数のGaussian近似で滑らかにします。\nサイズは3×3、5×5、7×7です。",
    L"近傍の色を均等に平均します。\nサイズは3×3、5×5、7×7です。",
    L"中心に近い色を強く混ぜてぼかします。\nサイズは3×3、5×5、7×7です。",
    L"近傍のRGBそれぞれの中間値を採用します。\n完全透明の近傍画素は数に含めません。",
    L"各RGBに最大±指定%の一様ノイズを加えます。\n幅は0～100%。プレビューと適用でパターンを保ちます。",
    L"3×3のSobelでRGBそれぞれの輪郭を抽出します。",
    L"画像の左上を基準に、ブロックごとの平均色にします。\nブロックの大きさは1～128pxです。",
    L"RGBの階調を反転します。\n適用率50%では中間の灰色になります。",
    L"指定方向の線上で平均します。\nサイズは3、5、7pxです。",
    L""};
struct Computation { PngImage image;FilterDiagnostics diagnostics; };
struct State {
    FilterOptions& options;
    const PngImage& source;
    size_t budget;
    const std::function<void(const PngImage*,Rect)>& preview;
    bool updating{},accepting{};
    uint32_t seed;
    std::optional<PngImage> result;
    BackgroundJob<Computation> job;
    std::array<bool,3> hampelChannels{true,true,true};bool hampelGroupShown{};
};
double number(HWND dlg,int id) {
    wchar_t text[128]{}; GetDlgItemTextW(dlg,id,text,128); wchar_t* end{};
    const double value=std::wcstod(text,&end);
    if(end==text) throw std::invalid_argument("空欄または数値でない入力があります。");
    while(*end && std::iswspace(*end)) ++end;
    if(*end || !std::isfinite(value)) throw std::invalid_argument("有限な数値を入力してください。小数点は . を使います。");
    return value;
}
void put(HWND dlg,int id,double value) {wchar_t text[64]{}; swprintf_s(text,L"%.17g",value); SetDlgItemTextW(dlg,id,text);}
void status(HWND dlg,const std::exception& ex) noexcept {
    wchar_t buffer[512];
    SetDlgItemTextW(dlg,115,formatExceptionText(ex,buffer,L"プレビュー用のメモリを確保できません。"));
}
int sizeValue(HWND dlg) {const int index=int(SendDlgItemMessageW(dlg,102,CB_GETCURSEL,0,0)); return index<0?3:3+index*2;}
void layout(HWND dlg) {
    const int kind=int(SendDlgItemMessageW(dlg,101,CB_GETCURSEL,0,0)),size=sizeValue(dlg);
    const bool custom=kind==10,sg=kind==11,detail=kind==12,hampel=kind==13,grid=custom || sg;
    for(int y=0;y<7;++y) for(int x=0;x<7;++x) {
        ShowWindow(GetDlgItem(dlg,1000+y*7+x),grid && x<size && y<size?SW_SHOW:SW_HIDE);
        SendDlgItemMessageW(dlg,1000+y*7+x,EM_SETREADONLY,sg,0);
    }
    ShowWindow(GetDlgItem(dlg,120),grid || detail || hampel?SW_HIDE:SW_SHOW);
    if(kind>=0 && kind<11) SetDlgItemTextW(dlg,120,descriptions[kind]);
    SetDlgItemTextW(dlg,118,hampel?L"Hampel：外れ値と判定した画素だけを置換":detail?L"SG：微分は表示画像として適用します":sg?L"SG係数（読取り専用・7×7）":custom?L"係数（小数点は . ）":L"処理の説明");
    for(int id:{110,111,112,119,121}) ShowWindow(GetDlgItem(dlg,id),grid?SW_SHOW:SW_HIDE);
    ShowWindow(GetDlgItem(dlg,113),custom?SW_SHOW:SW_HIDE);
    for(int id:{110,111}) SendDlgItemMessageW(dlg,id,EM_SETREADONLY,sg,0);
    ShowWindow(GetDlgItem(dlg,112),grid || detail || hampel?SW_SHOW:SW_HIDE);
    SetDlgItemTextW(dlg,112,hampel?L"Hampelをリセット":detail?L"SG設定をリセット":sg?L"SG既定値に戻す":L"単位行列に戻す");
    for(int id:{136,137,138,139,140,141,142,143})ShowWindow(GetDlgItem(dlg,id),hampel?SW_SHOW:SW_HIDE);
    const bool grouped=hampel&&SendDlgItemMessageW(dlg,137,CB_GETCURSEL,0,0)==1;
    for(int id:{104,105,106})EnableWindow(GetDlgItem(dlg,id),!grouped);
    SetDlgItemTextW(dlg,142,grouped?L"明るさ近似で判定し、近傍のRGB組へ置換します。等明度の色ノイズを見逃す場合があります。\n最小偏差は8bit基準（16bitでは257倍）。細線や微小な点を除去することもあります。":L"RGBごとに判定・置換します。独立の中央値から新しい色が生じる場合があります。\n最小偏差は8bit基準（16bitでは257倍）。細線や微小な点を除去することもあります。");
    for(int id:{122,123,124}) ShowWindow(GetDlgItem(dlg,id),sg || detail?SW_SHOW:SW_HIDE);
    for(int id:{125,126,127,128,129,130,135})ShowWindow(GetDlgItem(dlg,id),detail?SW_SHOW:SW_HIDE);
    const auto operation=SendDlgItemMessageW(dlg,125,CB_GETCURSEL,0,0);
    const bool sharpen=operation==int(SgOperation::Sharpen),gradient=operation==int(SgOperation::Gradient);
    for(int id:{131,132})ShowWindow(GetDlgItem(dlg,id),detail && !sharpen?SW_SHOW:SW_HIDE);
    for(int id:{133,134})ShowWindow(GetDlgItem(dlg,id),detail && sharpen?SW_SHOW:SW_HIDE);
    SetDlgItemTextW(dlg,135,sharpen?L"原画像 − λ×(XX＋YY) で強調します。\n強い輪郭では明暗の縁が出ることがあります。":gradient?L"黒が勾配0。ゲインを掛けた表示画像を適用します。\nRGB独立処理。浮動小数点の微分データは保存しません。":L"灰色が微分0。正は明、負は暗になります。\nゲインを掛けた表示画像を適用します。Xは右・Yは下。\n浮動小数点の微分データは保存しません。");
    SetDlgItemTextW(dlg,IDOK,detail && !sharpen?L"表示を適用":L"適用");
    EnableWindow(GetDlgItem(dlg,102),kind==1 || kind==2 || kind==3 || kind==4 || kind==9 || custom || hampel);
    for(int id:{107,116}) ShowWindow(GetDlgItem(dlg,id),kind==5 || kind==7?SW_SHOW:SW_HIDE);
    for(int id:{108,117}) ShowWindow(GetDlgItem(dlg,id),kind==9?SW_SHOW:SW_HIDE);
    ShowWindow(GetDlgItem(dlg,109),kind==5?SW_SHOW:SW_HIDE);
    SetDlgItemTextW(dlg,116,kind==5?L"ノイズ幅 (%)":kind==7?L"ブロック (px)":L"補助設定");
}
void hampelChannels(HWND dlg,State& s){
    const bool grouped=SendDlgItemMessageW(dlg,101,CB_GETCURSEL,0,0)==13&&SendDlgItemMessageW(dlg,137,CB_GETCURSEL,0,0)==1;
    s.updating=true;
    if(grouped&&!s.hampelGroupShown){for(int c=0;c<3;++c){s.hampelChannels[c]=IsDlgButtonChecked(dlg,104+c)==BST_CHECKED;CheckDlgButton(dlg,104+c,BST_CHECKED);}}
    if(!grouped&&s.hampelGroupShown)for(int c=0;c<3;++c)CheckDlgButton(dlg,104+c,s.hampelChannels[c]?BST_CHECKED:BST_UNCHECKED);
    s.hampelGroupShown=grouped;s.updating=false;
}
void hampelFields(HWND dlg,State& s){
    s.updating=true;SendDlgItemMessageW(dlg,102,CB_SETCURSEL,(s.options.size-3)/2,0);
    SendDlgItemMessageW(dlg,137,CB_SETCURSEL,int(s.options.hampel.color),0);put(dlg,139,s.options.hampel.k);put(dlg,141,s.options.hampel.minimum);s.updating=false;
}
void detailFields(HWND dlg,State& s) {
    s.options.kind=FilterKind::SgDetail;s.options.size=7;
    s.updating=true;
    SendDlgItemMessageW(dlg,102,CB_SETCURSEL,2,0);
    SendDlgItemMessageW(dlg,123,CB_SETCURSEL,s.options.sgDegree==SgDegree::Quartic?1:0,0);
    SendDlgItemMessageW(dlg,125,CB_SETCURSEL,int(s.options.sgOperation),0);
    put(dlg,128,s.options.sgHx);put(dlg,130,s.options.sgHy);put(dlg,132,s.options.sgGain);put(dlg,134,s.options.sgStrength);
    s.updating=false;
}
void sgFields(HWND dlg,State& s,SgDegree degree) {
    setSgSmoothing(s.options,degree);
    s.updating=true;
    SendDlgItemMessageW(dlg,102,CB_SETCURSEL,2,0);
    SendDlgItemMessageW(dlg,123,CB_SETCURSEL,degree==SgDegree::Quartic?1:0,0);
    for(int i=0;i<49;++i) put(dlg,1000+i,s.options.coefficients[i]);
    put(dlg,110,1); put(dlg,111,0); s.updating=false;
}
void kernelFields(HWND dlg,State& s) {
    auto options=s.options; options.kind=FilterKind::Custom;options.size=sizeValue(dlg); resetFilterKernel(options);
    s.updating=true;
    for(int i=0;i<49;++i) put(dlg,1000+i,options.coefficients[i]);
    put(dlg,110,1); put(dlg,111,0); s.updating=false;
}
bool update(HWND dlg,State& s,bool accepting=false) {
    KillTimer(dlg,1);
    s.accepting=false;
    s.job.cancel();
    s.preview(nullptr,{});
    s.result.reset();
    SetDlgItemTextW(dlg,143,L"");
    try {
        auto next=s.options;
        next.kind=FilterKind(SendDlgItemMessageW(dlg,101,CB_GETCURSEL,0,0)); next.size=sizeValue(dlg);
        BOOL valid{}; next.amount=int(GetDlgItemInt(dlg,103,&valid,FALSE));
        if(!valid || next.amount>100) throw std::invalid_argument("適用率は0～100%で指定してください。");
        for(int c=0;c<3;++c) next.channels[c]=IsDlgButtonChecked(dlg,104+c)==BST_CHECKED;
        if(next.kind==FilterKind::Noise || next.kind==FilterKind::Mosaic) {
            next.parameter=int(GetDlgItemInt(dlg,107,&valid,FALSE));
            if(!valid) throw std::invalid_argument("ノイズ幅・ブロックサイズは整数で指定してください。");
        } else next.parameter=8;
        next.angle=int(SendDlgItemMessageW(dlg,108,CB_GETCURSEL,0,0)); next.seed=s.seed;
        if(next.kind==FilterKind::SgSmooth) {
            const auto index=SendDlgItemMessageW(dlg,123,CB_GETCURSEL,0,0);
            if(index!=0 && index!=1) throw std::invalid_argument("SGの次数を選択してください。");
            setSgSmoothing(next,index==0?SgDegree::Quadratic:SgDegree::Quartic);
        } else if(next.kind==FilterKind::SgDetail){
            const auto degree=SendDlgItemMessageW(dlg,123,CB_GETCURSEL,0,0);
            if(degree!=0 && degree!=1)throw std::invalid_argument("SGの次数を選択してください。");
            next.sgDegree=degree==0?SgDegree::Quadratic:SgDegree::Quartic;next.size=7;
            next.sgOperation=SgOperation(SendDlgItemMessageW(dlg,125,CB_GETCURSEL,0,0));
            next.sgHx=number(dlg,128);next.sgHy=number(dlg,130);
            if(next.sgOperation==SgOperation::Sharpen)next.sgStrength=number(dlg,134);
            else next.sgGain=number(dlg,132);
        } else if(next.kind==FilterKind::Hampel){
            next.hampel.color=HampelColor(SendDlgItemMessageW(dlg,137,CB_GETCURSEL,0,0));
            next.hampel.k=number(dlg,139);next.hampel.minimum=number(dlg,141);
        } else if(next.kind==FilterKind::Custom) {
            next.coefficients.fill(0);
            for(int y=0;y<next.size;++y) for(int x=0;x<next.size;++x) next.coefficients[y*7+x]=number(dlg,1000+y*7+x);
            next.divisor=number(dlg,110); next.bias=number(dlg,111);
        }
        validateFilter(next);
        s.options=next;
        s.updating=true; SendDlgItemMessageW(dlg,203,TBM_SETPOS,TRUE,next.amount); s.updating=false;
        s.accepting=accepting;
        if(accepting || IsDlgButtonChecked(dlg,114)==BST_CHECKED) {
            const auto region=filterRegion(s.source,next);
            if(region.width()<=0 || region.height()<=0) throw std::invalid_argument("処理する選択範囲がありません。");
            if(size_t(region.width())*s.source.buffer.pixelBytes()>s.budget/size_t(region.height()))
                throw std::length_error("フィルタ結果がUndo履歴のメモリ上限を超えます。");
            s.job.request([&source=s.source,next,region](std::stop_token stop){FilterDiagnostics diagnostics;auto image=filterTile(source,next,region,stop,next.kind==FilterKind::Hampel?&diagnostics:nullptr);return Computation{std::move(image),diagnostics};});
            SetTimer(dlg,2,15,nullptr);
            SetDlgItemTextW(dlg,115,accepting?L"適用結果を計算中… キャンセルできます。":L"プレビューを計算中… 設定変更・キャンセルできます。");
        } else SetDlgItemTextW(dlg,115,L"プレビューはオフです。適用するまで原本とUndo／Redoは変更しません。");
        EnableWindow(GetDlgItem(dlg,IDOK),TRUE); return true;
    } catch(const std::exception& ex) {s.updating=false; status(dlg,ex); EnableWindow(GetDlgItem(dlg,IDOK),FALSE); return false;}
}
LRESULT CALLBACK editProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR) noexcept {
    if(msg==WM_NCDESTROY) { RemoveWindowSubclass(hwnd,editProc,id); return DefSubclassProc(hwnd,msg,w,l); }
    if(msg==WM_GETDLGCODE && l && reinterpret_cast<MSG*>(l)->message==WM_KEYDOWN && reinterpret_cast<MSG*>(l)->wParam==VK_RETURN) return DLGC_WANTALLKEYS;
    if((msg==WM_KEYDOWN || msg==WM_CHAR) && w==VK_RETURN) return 0;
    return DefSubclassProc(hwnd,msg,w,l);
}
INT_PTR CALLBACK dialogProc(HWND dlg,UINT msg,WPARAM w,LPARAM l) {
    auto* state=reinterpret_cast<State*>(GetWindowLongPtrW(dlg,DWLP_USER));
    try {
    if(msg==WM_INITDIALOG) {
        state=reinterpret_cast<State*>(l); SetWindowLongPtrW(dlg,DWLP_USER,l); auto& s=*state; s.updating=true;
        for(auto name:names) SendDlgItemMessageW(dlg,101,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name));
        for(auto name:{L"3 × 3",L"5 × 5",L"7 × 7"}) SendDlgItemMessageW(dlg,102,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name));
        for(auto name:{L"水平",L"右下45°",L"垂直",L"右上45°"}) SendDlgItemMessageW(dlg,108,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name));
        for(auto name:{L"2次（標準）",L"4次（細部重視）"}) SendDlgItemMessageW(dlg,123,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name));
        for(auto name:{L"偏微分 X（1次）",L"偏微分 Y（1次）",L"偏微分 XX（2次）",L"偏微分 YY（2次）",L"偏微分 XY（混合2次）",L"輪郭：勾配強度（X・Y）",L"輪郭：ラプラシアン（XX＋YY）",L"輪郭強調（原画像 − λ×ラプラシアン）"})SendDlgItemMessageW(dlg,125,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name));
        for(auto name:{L"RGB独立",L"明るさ判定・RGB組置換（標準）"})SendDlgItemMessageW(dlg,137,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name));
        hampelFields(dlg,s);s.updating=true;
        SendDlgItemMessageW(dlg,125,CB_SETCURSEL,int(s.options.sgOperation),0);
        put(dlg,128,s.options.sgHx);put(dlg,130,s.options.sgHy);put(dlg,132,s.options.sgGain);put(dlg,134,s.options.sgStrength);
        SendDlgItemMessageW(dlg,123,CB_SETCURSEL,s.options.sgDegree==SgDegree::Quartic?1:0,0);
        SendDlgItemMessageW(dlg,101,CB_SETCURSEL,int(s.options.kind),0); SendDlgItemMessageW(dlg,102,CB_SETCURSEL,(s.options.size-3)/2,0);
        SendDlgItemMessageW(dlg,108,CB_SETCURSEL,s.options.angle,0); SendDlgItemMessageW(dlg,203,TBM_SETRANGE,TRUE,MAKELPARAM(0,100));
        SetDlgItemInt(dlg,103,s.options.amount,FALSE); SetDlgItemInt(dlg,107,s.options.parameter,FALSE);
        for(int c=0;c<3;++c) CheckDlgButton(dlg,104+c,s.options.channels[c]?BST_CHECKED:BST_UNCHECKED);
        CheckDlgButton(dlg,114,BST_CHECKED);
        const auto font=SendMessageW(dlg,WM_GETFONT,0,0);
        HWND previous=GetDlgItem(dlg,120);
        for(int y=0;y<7;++y) for(int x=0;x<7;++x) {
            const int id=1000+y*7+x; RECT r{8+x*36,161+y*19,42+x*36,178+y*19}; MapDialogRect(dlg,&r);
            auto edit=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",L"",WS_CHILD|WS_TABSTOP|ES_AUTOHSCROLL,r.left,r.top,r.right-r.left,r.bottom-r.top,dlg,reinterpret_cast<HMENU>(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);
            if(!edit) {EndDialog(dlg,-1); return TRUE;}
            SetWindowPos(edit,previous,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE); previous=edit;
            SendMessageW(edit,WM_SETFONT,font,TRUE); SendMessageW(edit,EM_SETLIMITTEXT,63,0); SetWindowSubclass(edit,editProc,1,0);
            put(dlg,id,s.options.coefficients[y*7+x]);
        }
        for(int id:{103,107,110,111,128,130,132,134,139,141}) {SetWindowSubclass(GetDlgItem(dlg,id),editProc,1,0); SendDlgItemMessageW(dlg,id,EM_SETLIMITTEXT,63,0);}
        put(dlg,110,s.options.divisor); put(dlg,111,s.options.bias);
        s.updating=false;hampelChannels(dlg,s);layout(dlg);update(dlg,s);return TRUE;
    }
    if(!state) return FALSE;
    auto& s=*state;
    {
        if(msg==WM_TIMER && w==2) {
            if(auto result=s.job.poll()) {
                s.result.emplace(std::move(result->image));
                if(s.options.kind==FilterKind::Hampel){const auto& d=result->diagnostics;const auto percentage=[&](uint64_t count){return d.eligible?100.*double(count)/double(d.eligible):0.;};const auto text=std::format(L"検出: {} / {} ({:.2f}%)\n変更: {} / {} ({:.2f}%)",d.detected,d.eligible,percentage(d.detected),d.changed,d.eligible,percentage(d.changed));SetDlgItemTextW(dlg,143,text.c_str());}
                if(s.accepting) {EndDialog(dlg,IDOK); return TRUE;}
                s.preview(&*s.result,filterRegion(s.source,s.options));
                SetDlgItemTextW(dlg,115,L"プレビュー更新完了。適用するまで原本とUndo／Redoは変更しません。");
            }
            if(!s.job.busy()) KillTimer(dlg,2);
            return TRUE;
        }
        if(msg==WM_TIMER && w==1) {update(dlg,s); return TRUE;}
        if(msg==WM_HSCROLL && reinterpret_cast<HWND>(l)==GetDlgItem(dlg,203) && !s.updating) {
            s.accepting=false; s.job.cancel(); s.preview(nullptr,{}); s.result.reset();
            SetDlgItemTextW(dlg,143,L"");
            s.updating=true; SetDlgItemInt(dlg,103,UINT(SendDlgItemMessageW(dlg,203,TBM_GETPOS,0,0)),FALSE); s.updating=false;
            EnableWindow(GetDlgItem(dlg,IDOK),FALSE); SetTimer(dlg,1,75,nullptr); return TRUE;
        }
        if(msg==WM_COMMAND) {
            const int id=LOWORD(w),event=HIWORD(w);
            if(id==IDCANCEL) {EndDialog(dlg,IDCANCEL); return TRUE;}
            if(id==IDOK) {
                if(s.result && !s.job.busy() && IsWindowEnabled(GetDlgItem(dlg,IDOK))) EndDialog(dlg,IDOK);
                else update(dlg,s,true);
                return TRUE;
            }
            if(s.updating) return FALSE;
            if((id==101 || id==102 || id==108 || id==123 || id==125 || id==137) && event==CBN_SELCHANGE) {
                const auto kind=SendDlgItemMessageW(dlg,101,CB_GETCURSEL,0,0);
                if(id==101 && kind==12)detailFields(dlg,s);
                if(id==101 && kind==10 && (s.options.kind==FilterKind::SgDetail||s.options.kind==FilterKind::Hampel))kernelFields(dlg,s);
                if(id==101 && SendDlgItemMessageW(dlg,101,CB_GETCURSEL,0,0)==11)
                    sgFields(dlg,s,s.options.sgDegree);
                if(id==123 && kind==11) sgFields(dlg,s,SendDlgItemMessageW(dlg,123,CB_GETCURSEL,0,0)==1?SgDegree::Quartic:SgDegree::Quadratic);
                if(id==101&&kind==13)hampelFields(dlg,s);
                if(id==102&&kind!=13)kernelFields(dlg,s);
                hampelChannels(dlg,s);
                layout(dlg); update(dlg,s); return TRUE;
            }
            if(id==112) {
                if(s.options.kind==FilterKind::SgSmooth) sgFields(dlg,s,SgDegree::Quadratic);
                else if(s.options.kind==FilterKind::SgDetail){resetFilterKernel(s.options);detailFields(dlg,s);}
                else if(s.options.kind==FilterKind::Hampel){resetFilterKernel(s.options);hampelFields(dlg,s);hampelChannels(dlg,s);}
                else kernelFields(dlg,s);
                layout(dlg); update(dlg,s); return TRUE;
            }
            if(id==113) {
                double sum=0; const int size=sizeValue(dlg);
                for(int y=0;y<size;++y) for(int x=0;x<size;++x) sum+=number(dlg,1000+y*7+x);
                s.updating=true; put(dlg,110,sum==0?1:sum); s.updating=false; update(dlg,s); return TRUE;
            }
            if(id==109) {s.seed+=0x9e3779b9u; update(dlg,s); return TRUE;}
            if(id>=104 && id<=106) {update(dlg,s); return TRUE;}
            if(id==114) {update(dlg,s); return TRUE;}
            if((id==103 || id==107 || id==110 || id==111 || id==128 || id==130 || id==132 || id==134 || id==139 || id==141 || (id>=1000 && id<1049)) && event==EN_CHANGE) {
                s.accepting=false; s.job.cancel(); s.preview(nullptr,{}); s.result.reset();
                SetDlgItemTextW(dlg,143,L"");
                EnableWindow(GetDlgItem(dlg,IDOK),FALSE); SetTimer(dlg,1,75,nullptr); return TRUE;
            }
        }
        if(msg==WM_CLOSE) {EndDialog(dlg,IDCANCEL); return TRUE;}
    }
    } catch(const std::exception& ex) {
        if(state) state->updating=false;
        if(msg==WM_INITDIALOG) {EndDialog(dlg,-1); return TRUE;}
        status(dlg,ex); EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
    }
    return FALSE;
}
}
std::optional<PngImage> editFilter(HWND owner,const PngImage& source,size_t budget,FilterOptions& options,
    const std::function<void(const PngImage*,Rect)>& preview) {
    State state{options,source,budget,preview,false,false,options.seed};
    const auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(215),owner,dialogProc,reinterpret_cast<LPARAM>(&state));
    state.job.shutdown();
    preview(nullptr,{});
    if(result==-1) throw std::runtime_error("フィルタ設定を開けません。");
    if(result==IDOK) return std::move(state.result);
    return {};
}
}
