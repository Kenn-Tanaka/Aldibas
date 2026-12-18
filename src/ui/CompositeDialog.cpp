#include "UiFont.h"
#include "ScreenColor.h"
#include "ScreenImage.h"
#include "CompositeDialog.h"
#include "GeometryDialog.h"
#include "CanvasDialogInput.h"
#include "core/BackgroundJob.h"
#include "core/InputLimits.h"
#include "io/ProcessMemory.h"
#include <commctrl.h>
#include <cmath>
#include <cstring>
#include <format>
#include <stdexcept>
#include <windowsx.h>
#include <commdlg.h>

namespace aldibas {
namespace {
constexpr int SourceWidth=113, SourceSizeText=114, SourceHeight=115, SourceAspect=116, SourceMethod=117;
constexpr int WidthSlider=118, HeightSlider=119;
constexpr UINT_PTR PreviewTimer=1, ResizeTimer=3;
struct State {
    HWND canvas;
    WicImageIO& io;
    const PngImage& target;
    std::span<const ImageDocument* const> sources;
    View view;
    std::optional<PngImage>& prepared;
    CompositeOptions& options;
    const CompositePreview& preview;
    DisplayCorrection correction;
    std::span<const std::wstring> labels;
    HWND dialog{};
    CanvasDialogInput input;
    bool inputSetupFailed{};
    int source{-1};
    bool updating{},dragging{};
    CompositeOptions dragBase;
    int dragOffsetX{},dragOffsetY{};
    std::optional<PngImage> fileSource;
    GeometrySize size;
    int lastSizeEdit{SourceWidth};
    bool previewPending{},closing{};
    BackgroundJob<PngImage> resize;
    void show(const PngImage* image,bool frameOnly=false,std::optional<GeometrySize> resized={}) const {
        preview(image,options,view,frameOnly,resized);
    }
    void showCurrent(bool frameOnly=false) const {
        const auto& b=prepared->buffer;
        const auto resized=size==GeometrySize{b.width,b.height}?std::nullopt:std::optional{size};
        show(&*prepared,frameOnly,resized);
    }
};
void setErrorStatus(HWND dlg,const std::exception& ex) noexcept {
    wchar_t buffer[512];
    SetDlgItemTextW(dlg,110,formatExceptionText(ex,buffer,L"プレビュー用のメモリを確保できません。"));
}
const PngImage& sourceImage(const State& s,int source) {
    return size_t(source)<s.sources.size()?s.sources[source]->image():*s.fileSource;
}
void enableSizing(HWND dlg,bool enabled) {
    for(int id:{SourceWidth,SourceHeight,SourceAspect,SourceMethod,WidthSlider,HeightSlider})
        EnableWindow(GetDlgItem(dlg,id),enabled);
}
void setSliderRange(HWND dlg,int id,int original) {
    const int maximum=int(std::min<int64_t>(INT_MAX,4LL*original));
    SendDlgItemMessageW(dlg,id,TBM_SETRANGEMIN,FALSE,1);
    SendDlgItemMessageW(dlg,id,TBM_SETRANGEMAX,TRUE,maximum);
    SendDlgItemMessageW(dlg,id,TBM_SETPAGESIZE,0,std::max(1,original/4));
}
void replacePrepared(State& s,PngImage image,int source) {
    // Clear the borrowed preview pointer before replacing its storage.
    s.show(nullptr);
    s.prepared.emplace(std::move(image));
    s.source=source;
    const auto& buffer=s.prepared->buffer;
    s.size={buffer.width,buffer.height};
    s.updating=true;
    s.lastSizeEdit=SourceWidth;
    SetDlgItemInt(s.dialog,SourceWidth,buffer.width,FALSE);
    SetDlgItemInt(s.dialog,SourceHeight,buffer.height,FALSE);
    CheckDlgButton(s.dialog,SourceAspect,BST_CHECKED);
    SendDlgItemMessageW(s.dialog,SourceMethod,CB_SETCURSEL,static_cast<WPARAM>(Resampling::Smooth),0);
    setSliderRange(s.dialog,WidthSlider,buffer.width);
    setSliderRange(s.dialog,HeightSlider,buffer.height);
    SetDlgItemTextW(s.dialog,SourceSizeText,std::format(L"元のサイズ\n{} × {} px",buffer.width,buffer.height).c_str());
    s.updating=false;
    enableSizing(s.dialog,true);
    InvalidateRect(GetDlgItem(s.dialog,106),nullptr,TRUE);
}
bool update(HWND dlg,State& s) {
    KillTimer(dlg,PreviewTimer);
    s.previewPending=false;
    try {
        BOOL a{},b{},c{};
        const int x=int(GetDlgItemInt(dlg,102,&a,TRUE)),y=int(GetDlgItemInt(dlg,103,&b,TRUE)),opacity=int(GetDlgItemInt(dlg,104,&c,FALSE));
        const int source=int(SendDlgItemMessageW(dlg,101,CB_GETCURSEL,0,0)),mode=int(SendDlgItemMessageW(dlg,105,CB_GETCURSEL,0,0));
        if(source<0 || (size_t(source)>=s.sources.size() && !s.fileSource)) throw std::invalid_argument("合成元を一覧または「ファイルから…」で選択してください。");
        if(!a || !b || !c || opacity<0 || opacity>100 || mode<0 || mode>6)
            throw std::invalid_argument("X・Yは整数、不透明度は0～100%で指定してください。");
        CompositeOptions next{x,y,opacity,BlendMode(mode),IsDlgButtonChecked(dlg,107)==BST_CHECKED};
        next.mask=s.options.mask;
        if(source!=s.source) {
            auto converted=prepareCompositeSource(sourceImage(s,source),s.target);
            compositeBounds(s.target,converted,next);
            replacePrepared(s,std::move(converted),source);
        }
        const auto size=readResizeDimensions(dlg,SourceWidth,SourceHeight);
        const auto pixelBytes=std::max(sourceImage(s,source).buffer.pixelBytes(),s.target.buffer.pixelBytes());
        if(size_t(size.width)*pixelBytes>MaxImageBytes/size_t(size.height))
            throw std::length_error("合成元が展開後の上限（2 GiB）を超えます。");
        const auto bounds=compositeBounds(s.target,size,next);
        s.options=std::move(next);
        if(size!=s.size) InvalidateRect(GetDlgItem(dlg,106),nullptr,FALSE);
        s.size=size;
        s.updating=true; SendDlgItemMessageW(dlg,108,TBM_SETPOS,TRUE,opacity); s.updating=false;
        SendDlgItemMessageW(dlg,WidthSlider,TBM_SETPOS,TRUE,size.width);
        SendDlgItemMessageW(dlg,HeightSlider,TBM_SETPOS,TRUE,size.height);
        s.showCurrent();
        auto text=std::format(L"出力: {} × {} px / {}bit\n{}",bounds.width(),bounds.height(),s.target.buffer.depth,
            (s.inputSetupFailed || s.input.unavailable())?L"台紙上の移動を利用できません。見本から配置してください。":
            size!=GeometrySize{s.prepared->buffer.width,s.prepared->buffer.height}?
                L"簡易プレビュー: 最近傍。適用時は選択した補間方式。":
                (s.options.mask.active() || s.options.mask.raster)?L"選択範囲内だけに適用します。":L"");
        SetDlgItemTextW(dlg,110,text.c_str()); EnableWindow(GetDlgItem(dlg,IDOK),TRUE); return true;
    } catch(const std::exception& ex) {
        s.updating=false;
        setErrorStatus(dlg,ex); EnableWindow(GetDlgItem(dlg,IDOK),FALSE); return false;
    }
}
void queuePreview(HWND dlg,State& s) {
    EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
    if(s.previewPending) return;
    s.previewPending=SetTimer(dlg,PreviewTimer,35,nullptr)!=0;
    if(!s.previewPending) update(dlg,s);
}
void matchAspect(HWND dlg,State& s) {
    if(s.source<0 || IsDlgButtonChecked(dlg,SourceAspect)!=BST_CHECKED) return;
    const bool editingWidth=s.lastSizeEdit==SourceWidth;
    const auto& source=sourceImage(s,s.source).buffer;
    const auto base=editingWidth?source.width:source.height;
    const auto other=editingWidth?source.height:source.width;
    BOOL valid{};
    const auto value=GetDlgItemInt(dlg,s.lastSizeEdit,&valid,FALSE);
    const auto result=(int64_t(value)*other+base/2)/base;
    const int otherId=editingWidth?SourceHeight:SourceWidth;
    s.updating=true;
    if(valid && value && value<=INT_MAX && result<=INT_MAX)
        SetDlgItemInt(dlg,otherId,UINT(std::max<int64_t>(1,result)),FALSE);
    else SetDlgItemTextW(dlg,otherId,L"");
    s.updating=false;
}
void positions(HWND dlg,State& s,int x,int y) {
    s.updating=true; SetDlgItemInt(dlg,102,UINT(x),TRUE); SetDlgItemInt(dlg,103,UINT(y),TRUE); s.updating=false;
    if(s.dragging && IsDlgButtonChecked(dlg,112)==BST_CHECKED) { s.options.x=x; s.options.y=y; s.showCurrent(true); }
    else update(dlg,s);
}
void beginDrag(HWND dlg,State& s) {
    s.dragBase=s.options; s.dragging=true; EnableWindow(GetDlgItem(dlg,112),FALSE);
    if(IsDlgButtonChecked(dlg,112)==BST_CHECKED) s.showCurrent(true);
    SetFocus(dlg); SetCapture(dlg);
}
LRESULT CALLBACK editProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR) noexcept {
    if(msg==WM_NCDESTROY) { RemoveWindowSubclass(hwnd,editProc,id); return DefSubclassProc(hwnd,msg,w,l); }
    if(msg==WM_GETDLGCODE && l && reinterpret_cast<MSG*>(l)->message==WM_KEYDOWN && reinterpret_cast<MSG*>(l)->wParam==VK_RETURN) return DLGC_WANTALLKEYS;
    if((msg==WM_KEYDOWN || msg==WM_CHAR) && w==VK_RETURN) return 0;
    return DefSubclassProc(hwnd,msg,w,l);
}
LRESULT CALLBACK sourceProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR data) {
    if(msg==WM_NCDESTROY) { RemoveWindowSubclass(hwnd,sourceProc,id); return DefSubclassProc(hwnd,msg,w,l); }
    auto dlg=GetParent(hwnd); auto& s=*reinterpret_cast<State*>(data);
    try {
        if((msg==WM_LBUTTONDOWN || msg==WM_LBUTTONDBLCLK) && s.prepared && IsWindowEnabled(GetDlgItem(dlg,IDOK))) {
            s.dragOffsetX=s.dragOffsetY=0; beginDrag(dlg,s); return 0;
        }
    } catch(const std::exception& ex) { setErrorStatus(dlg,ex); }
    return DefSubclassProc(hwnd,msg,w,l);
}
LRESULT CALLBACK canvasProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data) {
    auto& s=*reinterpret_cast<State*>(data);
    try {
        if((msg==WM_LBUTTONDOWN || msg==WM_LBUTTONDBLCLK) && s.prepared && !s.dragging && IsWindowEnabled(GetDlgItem(s.dialog,IDOK))) {
            POINT p{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
            const int x=int(std::lround((p.x-s.view.x)/s.view.scale));
            const int y=int(std::lround((p.y-s.view.y)/s.view.scale));
            if(x>=s.options.x && y>=s.options.y &&
               x<int64_t(s.options.x)+s.size.width && y<int64_t(s.options.y)+s.size.height) {
                s.dragOffsetX=x-s.options.x; s.dragOffsetY=y-s.options.y;
                beginDrag(s.dialog,s); return 0;
            }
        }
    } catch(const std::exception& ex) { setErrorStatus(s.dialog,ex); }
    return DefSubclassProc(hwnd,msg,w,l);
}
struct InputPause {
    CanvasDialogInput& input;
    explicit InputPause(CanvasDialogInput& value):input(value) { input.suppress(true); }
    ~InputPause() { input.suppress(false); }
};
void resizeControls(HWND dlg,bool enabled) {
    enableSizing(dlg,enabled);
    for(int id:{101,102,103,104,105,107,108,109,111,112,202,203,204,IDOK})
        EnableWindow(GetDlgItem(dlg,id),enabled);
    SetDlgItemTextW(dlg,IDCANCEL,enabled?L"キャンセル":L"中止");
}
void applyComposite(HWND dlg,State& s) {
    if(s.dragging || !update(dlg,s)) return;
    const auto& original=sourceImage(s,s.source);
    if(s.size==GeometrySize{original.buffer.width,original.buffer.height}) {
        EndDialog(dlg,IDOK);
        return;
    }
    const auto selected=SendDlgItemMessageW(dlg,SourceMethod,CB_GETCURSEL,0,0);
    if(selected==CB_ERR) throw std::invalid_argument("補間方式を選択してください。");
    const auto method=Resampling(SendDlgItemMessageW(dlg,SourceMethod,CB_GETITEMDATA,selected,0));
    if(!SetTimer(dlg,ResizeTimer,20,nullptr)) throw std::runtime_error("サイズ変更を監視できません。");
    s.resize.request([&original,&target=s.target,size=s.size,method](std::stop_token stop) {
        InputMemoryScope memory(checkProcessInputMemory);
        const auto resized=renderResize(original,size.width,size.height,method,stop);
        return prepareCompositeSource(resized,target,stop);
    });
    resizeControls(dlg,false);
    SetDlgItemTextW(dlg,110,L"選択した補間方式で計算しています…");
}
void cancelComposite(HWND dlg,State& s) {
    if(!s.resize.busy()) { EndDialog(dlg,IDCANCEL); return; }
    s.closing=true;
    s.resize.cancel();
    EnableWindow(GetDlgItem(dlg,IDCANCEL),FALSE);
    SetDlgItemTextW(dlg,110,L"サイズ変更を中止しています…");
}
INT_PTR CALLBACK dialogProc(HWND dlg,UINT msg,WPARAM w,LPARAM l) {
    auto* state=reinterpret_cast<State*>(GetWindowLongPtrW(dlg,DWLP_USER));
    try {
    if(msg==WM_INITDIALOG) {
        state=reinterpret_cast<State*>(l); SetWindowLongPtrW(dlg,DWLP_USER,l); auto& s=*state; s.dialog=dlg;
        s.updating=true;
        for(size_t i=0;i<s.sources.size();++i) {
            const auto& doc=*s.sources[i];
            auto name=std::format(L"{}: {} ({} × {})",i+1,i<s.labels.size()?s.labels[i]:(doc.path().empty()?L"名称未設定":doc.path().filename().wstring()),doc.image().buffer.width,doc.image().buffer.height);
            SendDlgItemMessageW(dlg,101,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name.c_str()));
        }
        for(auto name:{L"通常",L"加算",L"減算（台紙－合成元）",L"乗算",L"差の絶対値",L"比較（明）",L"比較（暗）"})
            SendDlgItemMessageW(dlg,105,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name));
        addResamplingChoices(GetDlgItem(dlg,SourceMethod));
        for(int id:{SourceWidth,SourceHeight}) {
            SendDlgItemMessageW(dlg,id,EM_SETLIMITTEXT,10,0);
            SetWindowSubclass(GetDlgItem(dlg,id),editProc,1,0);
        }
        enableSizing(dlg,false);
        SendDlgItemMessageW(dlg,101,CB_SETCURSEL,0,0); SendDlgItemMessageW(dlg,105,CB_SETCURSEL,0,0);
        SendDlgItemMessageW(dlg,108,TBM_SETRANGE,TRUE,MAKELPARAM(0,100));
        for(int id:{102,103,104}) {
            SendDlgItemMessageW(dlg,id+100,UDM_SETBUDDY,reinterpret_cast<WPARAM>(GetDlgItem(dlg,id)),0);
            SendDlgItemMessageW(dlg,id+100,UDM_SETRANGE32,id==104?0:-1000000000,id==104?100:1000000000);
            SetWindowSubclass(GetDlgItem(dlg,id),editProc,1,0);
        }
        SetDlgItemInt(dlg,102,0,TRUE); SetDlgItemInt(dlg,103,0,TRUE); SetDlgItemInt(dlg,104,100,FALSE);
        if(s.options.mask.active() || s.options.mask.raster) EnableWindow(GetDlgItem(dlg,107),FALSE);
        placeImageDialog(dlg,s.canvas);
        SetWindowSubclass(GetDlgItem(dlg,106),sourceProc,1,reinterpret_cast<DWORD_PTR>(state));
        if(!s.input.open(dlg,s.canvas,canvasProc,reinterpret_cast<DWORD_PTR>(state)) || !SetTimer(dlg,2,150,nullptr)) {
            s.input.close();
            s.inputSetupFailed=true;
        }
        s.updating=false; update(dlg,s); return TRUE;
    }
    if(!state) return FALSE;
    auto& s=*state;
    screenColorMessage(s.io,dlg,msg,w);
    {
        if(msg==WM_DRAWITEM && w==106) {
            auto& item=*reinterpret_cast<DRAWITEMSTRUCT*>(l);
            FillRect(item.hDC,&item.rcItem,GetSysColorBrush(COLOR_WINDOW));
            if(s.prepared) {
                const auto& src=*s.prepared; const int width=item.rcItem.right,height=item.rcItem.bottom;
                const double scale=std::min(double(width)/s.size.width,double(height)/s.size.height);
                int tw=std::max(1,int(s.size.width*scale)),th=std::max(1,int(s.size.height*scale));
                const int left=(width-tw)/2,top=(height-th)/2;
                drawScreenImage(s.io,src,item.hwndItem,item.hDC,{left,top,left+tw,top+th},item.rcItem,s.correction);
            }
            return TRUE;
        }
        if(msg==WM_TIMER && w==PreviewTimer) { if(!s.resize.busy()) update(dlg,s); return TRUE; }
        if(msg==WM_TIMER && w==2) { s.input.sync(); return TRUE; }
        if(msg==WM_TIMER && w==ResizeTimer) {
            if(auto resized=s.resize.poll()) {
                s.show(nullptr);
                s.prepared.emplace(std::move(*resized));
                KillTimer(dlg,ResizeTimer);
                EndDialog(dlg,IDOK);
            } else if(!s.resize.busy()) {
                KillTimer(dlg,ResizeTimer);
                if(s.closing) EndDialog(dlg,IDCANCEL);
            }
            return TRUE;
        }
        if(msg==WM_WINDOWPOSCHANGED) s.input.sync();
        if(msg==WM_HSCROLL && l && !s.updating && !s.resize.busy()) {
            const auto control=reinterpret_cast<HWND>(l);
            const int slider=GetDlgCtrlID(control);
            if(slider==108 || slider==WidthSlider || slider==HeightSlider) {
                const int edit=slider==108?104:slider==WidthSlider?SourceWidth:SourceHeight;
                SetDlgItemInt(dlg,edit,UINT(SendMessageW(control,TBM_GETPOS,0,0)),FALSE);
                return TRUE;
            }
        }
        if(s.dragging && (msg==WM_MOUSEMOVE || msg==WM_LBUTTONUP)) {
            POINT p{GET_X_LPARAM(l),GET_Y_LPARAM(l)}; ClientToScreen(dlg,&p); ScreenToClient(s.canvas,&p); RECT r{}; GetClientRect(s.canvas,&r);
            if(PtInRect(&r,p)) positions(dlg,s,int(std::lround((p.x-s.view.x)/s.view.scale))-s.dragOffsetX,int(std::lround((p.y-s.view.y)/s.view.scale))-s.dragOffsetY);
            if(msg==WM_LBUTTONUP) {
                s.dragging=false; ReleaseCapture(); EnableWindow(GetDlgItem(dlg,112),TRUE); SetFocus(dlg);
                if(!PtInRect(&r,p)) positions(dlg,s,s.dragBase.x,s.dragBase.y);
                else if(IsDlgButtonChecked(dlg,112)==BST_CHECKED && !update(dlg,s)) positions(dlg,s,s.dragBase.x,s.dragBase.y);
            }
            return TRUE;
        }
        if(msg==WM_CAPTURECHANGED && s.dragging) { s.dragging=false; EnableWindow(GetDlgItem(dlg,112),TRUE); positions(dlg,s,s.dragBase.x,s.dragBase.y); return TRUE; }
        if(msg==WM_COMMAND) {
            if(!IsWindowEnabled(dlg)) return TRUE;
            const int id=LOWORD(w),notification=HIWORD(w);
            if(id==IDCANCEL && s.dragging) { s.dragging=false; ReleaseCapture(); EnableWindow(GetDlgItem(dlg,112),TRUE); positions(dlg,s,s.dragBase.x,s.dragBase.y); return TRUE; }
            if(id==IDCANCEL) { cancelComposite(dlg,s); return TRUE; }
            if(s.resize.busy()) return TRUE;
            if((id==101 || id==105 || id==SourceMethod) && notification==CBN_DROPDOWN) s.input.suppress(true);
            if((id==101 || id==105 || id==SourceMethod) && notification==CBN_CLOSEUP) s.input.suppress(false);
            if(id==111) {
                std::vector<wchar_t> path(32768);
                OPENFILENAMEW ofn{}; ofn.lStructSize=sizeof(ofn); ofn.hwndOwner=dlg;
                ofn.lpstrFilter=L"画像\0*.png;*.jpg;*.jpeg;*.bmp;*.tif;*.tiff;*.gif;*.webp;*.avif\0すべてのファイル\0*.*\0";
                ofn.lpstrFile=path.data(); ofn.nMaxFile=DWORD(path.size()); ofn.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST;
                bool selected;
                DWORD commonError;
                {
                    InputPause pause(s.input);
                    selected=GetOpenFileNameW(&ofn)!=FALSE;
                    commonError=selected?0:CommDlgExtendedError();
                }
                if(selected) {
                    auto loaded=s.io.load(path.data());
                    auto converted=prepareCompositeSource(loaded,s.target);
                    compositeBounds(s.target,converted,s.options);
                    if(s.fileSource) SendDlgItemMessageW(dlg,101,CB_DELETESTRING,s.sources.size(),0);
                    s.fileSource.emplace(std::move(loaded));
                    auto name=std::filesystem::path(path.data()).filename().wstring();
                    SendDlgItemMessageW(dlg,101,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name.c_str()));
                    SendDlgItemMessageW(dlg,101,CB_SETCURSEL,s.sources.size(),0);
                    replacePrepared(s,std::move(converted),int(s.sources.size()));
                    update(dlg,s);
                } else if(commonError) throw std::runtime_error("合成元のファイル選択を開けません。");
                return TRUE;
            }
            if(id==IDOK) { applyComposite(dlg,s); return TRUE; }
            if(id==109 && s.prepared && update(dlg,s)) {
                const auto b=compositeBounds(s.target,s.size,s.options); RECT r{}; GetClientRect(s.canvas,&r);
                s.view.scale=std::min({1.f,std::max(1.f,r.right-24.f)/b.width(),std::max(1.f,r.bottom-24.f)/b.height()});
                s.view.x=(r.right-b.width()*s.view.scale)/2-b.left*s.view.scale;
                s.view.y=(r.bottom-b.height()*s.view.scale)/2-b.top*s.view.scale;
                s.showCurrent(); return TRUE;
            }
            if(!s.updating && (((id==SourceWidth || id==SourceHeight) && notification==EN_CHANGE) || id==SourceAspect)) {
                if(id!=SourceAspect) s.lastSizeEdit=id;
                matchAspect(dlg,s);
                queuePreview(dlg,s);
                return TRUE;
            }
            if(!s.updating && ((id>=102 && id<=104 && notification==EN_CHANGE) || ((id==101 || id==105) && notification==CBN_SELCHANGE) || id==107)) {
                queuePreview(dlg,s); return TRUE;
            }
        }
        if(msg==WM_CLOSE) { if(!IsWindowEnabled(dlg)) return TRUE; s.dragging=false; if(GetCapture()==dlg) ReleaseCapture(); cancelComposite(dlg,s); return TRUE; }
        if(msg==WM_DESTROY) { KillTimer(dlg,2); s.input.close(); }
    }
    } catch(const std::exception& ex) {
        if(state) state->updating=false;
        if(msg==WM_INITDIALOG) { if(state) state->input.close(); EndDialog(dlg,-1); return TRUE; }
        if(state && ((msg==WM_TIMER && w==ResizeTimer) || (msg==WM_COMMAND && LOWORD(w)==IDOK))) {
            KillTimer(dlg,ResizeTimer);
            resizeControls(dlg,true);
            if(state->options.mask.active() || state->options.mask.raster) EnableWindow(GetDlgItem(dlg,107),FALSE);
            try { update(dlg,*state); } catch(...) {}
        } else EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
        setErrorStatus(dlg,ex);
    }
    return FALSE;
}
}
bool editComposite(HWND owner,HWND canvas,WicImageIO& io,const PngImage& target,std::span<const ImageDocument* const> sources,
                   const View& view,std::optional<PngImage>& prepared,CompositeOptions& options,const CompositePreview& preview,const DisplayCorrection& correction,std::span<const std::wstring> labels) {
    for(const auto* source:sources)if(!source)throw std::invalid_argument("合成元の文書がありません。");
    State state{canvas,io,target,sources,view,prepared,options,preview,correction,labels};
    auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(214),owner,dialogProc,reinterpret_cast<LPARAM>(&state));
    state.resize.shutdown();
    preview(nullptr,options,view,false,{});
    if(result==-1) throw std::runtime_error("画像合成の画面を開けません。");
    return result==IDOK;
}
}
