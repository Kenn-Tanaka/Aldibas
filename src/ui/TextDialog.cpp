#include "TextDialog.h"
#include "AppSettings.h"
#include "CanvasDialogInput.h"
#include "ColorPicker.h"
#include "UiFont.h"
#include "app/Resources.h"
#include "core/BackgroundJob.h"
#include "gfx/Canvas.h"
#include <algorithm>
#include <cmath>
#include <cwchar>
#include <utility>
#include <windowsx.h>

namespace aldibas {
namespace {
enum Control { Text=101, Font=102, Favorites=103, Add=104, Remove=105, Size=106, Width=107,
    X=108, Y=109, Color=110, Shadow=111, ShadowX=112, ShadowY=113, Blur=114, Opacity=115, Status=116,
    Height=117, ShadowColor=118, Spacing=119, WidthPercent=120, LineSpacing=121, Alignment=122,
    Background=123, BackgroundColor=124, BackgroundOpacity=125, PaddingLeft=126, PaddingTop=127,
    PaddingRight=128, PaddingBottom=129, SampleBackground=130 };
constexpr UINT_PTR InputTimer=1, RenderTimer=2, CanvasTimer=3, SampleTimer=4;
constexpr int BoxCoordinateLimit=1000000000, BoxSizeLimit=1000000;
enum class Drag { None, Move, TopLeft, TopRight, BottomLeft, BottomRight };
enum class Sampling { Off, Armed, Dragging, Reading };
struct State {
    HWND canvas;
    const PngImage& target;
    const View& view;
    TextOptions options;
    const std::vector<std::wstring> fonts;
    std::vector<std::wstring>& favorites;
    const TextBoxPreview& preview;
    Rect box, renderBox, overlayBox;
    CanvasDialogInput input;
    HWND dialog{};
    Drag drag{Drag::None};
    Rect dragBase;
    POINT dragStart{};
    BackgroundJob<std::optional<TextOverlay>> job;
    std::optional<TextOverlay> overlay;
    bool updating{true},ready{},inputPending{},inputSetupFailed{};
    Sampling sampling{Sampling::Off};
    POINT sampleStart{};
    std::optional<Rect> sampleRect;
    BackgroundJob<std::optional<TextBackgroundRgb>> sampleJob;
    void show() const {
        if(sampling!=Sampling::Off || !overlay) { preview(nullptr,box,0,0,sampleRect); return; }
        const int x=overlay->x+(box.left-overlayBox.left);
        const int y=overlay->y+(box.top-overlayBox.top);
        preview(&overlay->image,box,x,y,{});
    }
};

void addItem(HWND dlg,int id,const std::wstring& name) {
    SendDlgItemMessageW(dlg,id,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name.c_str()));
}
int row(HWND dlg,int id) { return int(SendDlgItemMessageW(dlg,id,CB_GETCURSEL,0,0)); }
void chooseFont(HWND dlg,const std::wstring& font) {
    const auto exact=SendDlgItemMessageW(dlg,Font,CB_FINDSTRINGEXACT,WPARAM(-1),reinterpret_cast<LPARAM>(font.c_str()));
    if(exact!=CB_ERR) SendDlgItemMessageW(dlg,Font,CB_SETCURSEL,exact,0);
}
void syncFavorites(HWND dlg,const State& s) {
    SendDlgItemMessageW(dlg,Favorites,CB_RESETCONTENT,0,0);
    for(const auto& name:s.favorites) addItem(dlg,Favorites,name);
    const auto font=row(dlg,Font);
    if(font>=0) {
        const auto& name=s.fonts[font];
        const auto match=std::find(s.favorites.begin(),s.favorites.end(),name);
        if(match!=s.favorites.end()) SendDlgItemMessageW(dlg,Favorites,CB_SETCURSEL,match-s.favorites.begin(),0);
    }
    EnableWindow(GetDlgItem(dlg,Favorites),!s.favorites.empty());
    EnableWindow(GetDlgItem(dlg,Remove),row(dlg,Favorites)>=0);
}
void shadowControls(HWND dlg,bool enabled) {
    for(int id:{ShadowX,ShadowY,Blur,Opacity,ShadowColor}) EnableWindow(GetDlgItem(dlg,id),enabled);
}
void backgroundControls(HWND dlg,bool enabled) {
    for(int id:{BackgroundColor,BackgroundOpacity,SampleBackground}) EnableWindow(GetDlgItem(dlg,id),enabled);
}
PickerRgb colorFor(const State& s,int id) {
    if(id==Color) return s.options.rgb;
    if(id==ShadowColor) return s.options.shadowRgb;
    const auto& rgb=s.options.backgroundRgb;
    return {uint8_t((rgb[0]+128u)/257u),uint8_t((rgb[1]+128u)/257u),uint8_t((rgb[2]+128u)/257u)};
}
std::wstring field(HWND dlg,int id) {
    const auto control=GetDlgItem(dlg,id);
    std::wstring value(GetWindowTextLengthW(control)+1,L'\0');
    value.resize(GetWindowTextW(control,value.data(),int(value.size())));
    return value;
}
int number(HWND dlg,int id,int low,int high,const char* error="位置、サイズ、影の数値を確認してください。") {
    auto value=field(dlg,id);
    wchar_t* end{};
    const auto n=std::wcstoll(value.c_str(),&end,10);
    if(end!=value.c_str()+value.size() || value.empty() || n<low || n>high)
        throw std::invalid_argument(error);
    return int(n);
}
Rect readBox(HWND dlg) {
    const int x=number(dlg,X,-BoxCoordinateLimit,BoxCoordinateLimit);
    const int y=number(dlg,Y,-BoxCoordinateLimit,BoxCoordinateLimit);
    return {x,y,x+number(dlg,Width,1,BoxSizeLimit),y+number(dlg,Height,1,BoxSizeLimit)};
}
void showError(HWND dlg,const std::exception& error) {
    const int count=MultiByteToWideChar(CP_UTF8,0,error.what(),-1,nullptr,0);
    std::wstring text(std::max(1,count),L'\0');
    if(count>0) MultiByteToWideChar(CP_UTF8,0,error.what(),-1,text.data(),count);
    SetDlgItemTextW(dlg,Status,dynamic_cast<const std::bad_alloc*>(&error)?L"文字の描画メモリを確保できません。":text.c_str());
}
void queue(HWND dlg,State& s) {
    s.job.cancel();
    s.ready=false;
    EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
    if(s.inputPending) return;
    s.inputPending=SetTimer(dlg,InputTimer,75,nullptr)!=0;
    if(!s.inputPending) throw std::runtime_error("プレビューの更新を開始できません。");
}
void start(HWND dlg,State& s) {
    KillTimer(dlg,InputTimer);
    s.inputPending=false;
    s.box=readBox(dlg);
    auto options=s.options;
    options.text=field(dlg,Text);
    options.background=IsDlgButtonChecked(dlg,Background)==BST_CHECKED;
    if(options.background)
        options.backgroundOpacity=number(dlg,BackgroundOpacity,0,100,"背景の不透明度は0～100%で指定してください。");
    const bool hasText=options.hasText();
    if(!hasText && (!options.background || options.backgroundOpacity==0)) {
        s.preview(nullptr,s.box,0,0,s.sampleRect);
        s.overlay.reset();
        if(s.sampling==Sampling::Off) SetDlgItemTextW(dlg,Status,L"テキストを入力するか、枠の背景を指定してください。");
        return;
    }
    if(hasText) {
        const auto font=row(dlg,Font);
        if(font<0) throw std::invalid_argument("登録済みフォントを選択してください。");
        options.font=s.fonts[font];
        options.size=number(dlg,Size,1,1024);
        options.spacing=number(dlg,Spacing,MinTextSpacing,MaxTextSpacing,
            "文字間隔は−64～256 pxで指定してください。");
        options.widthPercent=number(dlg,WidthPercent,MinTextWidthPercent,MaxTextWidthPercent,
            "文字幅は25～400%で指定してください。");
        options.lineSpacingPercent=number(dlg,LineSpacing,MinLineSpacingPercent,MaxLineSpacingPercent,
            "行間隔は50～300%で指定してください。");
        options.alignment=TextAlignment(row(dlg,Alignment));
        for(auto [id,value]:{std::pair{PaddingLeft,&options.paddingLeft},std::pair{PaddingTop,&options.paddingTop},
                std::pair{PaddingRight,&options.paddingRight},std::pair{PaddingBottom,&options.paddingBottom}})
            *value=number(dlg,id,MinTextPadding,MaxTextPadding,"余白は−1000000～1000000 pxで指定してください。");
    }
    options.width=s.box.width();
    options.height=s.box.height();
    options.x=s.box.left;
    options.y=s.box.top;
    options.shadow=hasText && IsDlgButtonChecked(dlg,Shadow)==BST_CHECKED;
    if(options.shadow) {
        options.shadowX=number(dlg,ShadowX,-256,256);
        options.shadowY=number(dlg,ShadowY,-256,256);
        options.blur=number(dlg,Blur,0,64);
        options.shadowOpacity=number(dlg,Opacity,0,100);
    }
    if(!SetTimer(dlg,RenderTimer,20,nullptr)) throw std::runtime_error("プレビューの更新を監視できません。");
    s.renderBox=s.box;
    s.job.request([options=std::move(options),&target=s.target](std::stop_token stop) {
        return renderTextOverlay(options,target,stop);
    });
    if(s.sampling==Sampling::Off) SetDlgItemTextW(dlg,Status,L"プレビューを更新しています…");
}
void chooseColor(HWND dlg,State& s,int id) {
    const auto color=colorFor(s,id);
    struct Pause {
        CanvasDialogInput& input;
        explicit Pause(CanvasDialogInput& value):input(value) { input.suppress(true); }
        ~Pause() { input.suppress(false); }
    } pause{s.input};
    if(auto selected=chooseRgbColor(dlg,color);selected && *selected!=color) {
        if(id==BackgroundColor) {
            for(int c=0;c<3;++c) s.options.backgroundRgb[c]=uint16_t((*selected)[c]*257u);
        } else if(id==Color) s.options.rgb=*selected;
        else s.options.shadowRgb=*selected;
        InvalidateRect(GetDlgItem(dlg,id),nullptr,FALSE);
        queue(dlg,s);
    }
}
void endSampling(HWND dlg,State& s) {
    const bool captured=s.sampling==Sampling::Dragging;
    s.sampling=Sampling::Off;
    s.sampleJob.cancel();
    s.sampleRect.reset();
    if(captured && GetCapture()==dlg) ReleaseCapture();
    CheckDlgButton(dlg,SampleBackground,BST_UNCHECKED);
    EnableWindow(GetDlgItem(dlg,IDOK),s.ready);
    s.show();
}
void updateSample(HWND dlg,State& s,POINT point) {
    MapWindowPoints(dlg,s.canvas,&point,1);
    point=s.view.imagePoint(point,s.target.buffer);
    s.sampleRect=Rect{std::min(s.sampleStart.x,point.x),std::min(s.sampleStart.y,point.y),
        std::max(s.sampleStart.x,point.x),std::max(s.sampleStart.y,point.y)};
    s.show();
}
void readSample(HWND dlg,State& s) {
    const auto region=*s.sampleRect;
    s.sampling=Sampling::Armed;
    if(GetCapture()==dlg) ReleaseCapture();
    if(region.width()<=0 || region.height()<=0 || (region.width()==1 && region.height()==1)) {
        s.sampleRect.reset();
        s.show();
        SetDlgItemTextW(dlg,Status,L"台紙で2画素以上の範囲をドラッグしてください。");
        return;
    }
    if(!SetTimer(dlg,SampleTimer,20,nullptr)) throw std::runtime_error("採色を開始できません。");
    s.sampling=Sampling::Reading;
    s.sampleJob.request([&target=s.target,region](std::stop_token stop) {
        return sampleTextBackground(target,region,stop);
    });
    SetDlgItemTextW(dlg,Status,L"矩形範囲の平均色を計算しています…");
}
Drag hitBox(const State& s,POINT point) {
    const auto bounds=s.view.tileBounds(s.box);
    const double radius=std::max(4,MulDiv(TextBoxHandleRadiusDip+2,GetDpiForWindow(s.canvas),96));
    Drag result=Drag::None;
    double best=radius*radius;
    const D2D1_POINT_2F corners[]{{bounds.left,bounds.top},{bounds.right,bounds.top},
        {bounds.left,bounds.bottom},{bounds.right,bounds.bottom}};
    for(int i=0;i<4;++i) {
        const double x=point.x-corners[i].x,y=point.y-corners[i].y;
        const double distance=x*x+y*y;
        if(distance<=best) { best=distance; result=Drag(int(Drag::TopLeft)+i); }
    }
    if(result!=Drag::None) return result;
    if(point.x>=bounds.left && point.x<=bounds.right && point.y>=bounds.top && point.y<=bounds.bottom)
        return Drag::Move;
    return Drag::None;
}
LRESULT CALLBACK canvasProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data) {
    auto& s=*reinterpret_cast<State*>(data);
    if(IsWindowEnabled(s.dialog) && s.sampling!=Sampling::Off) {
        if(msg==WM_SETCURSOR) {
            const auto cursor=LoadCursorW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDC_EYEDROPPER));
            SetCursor(cursor?cursor:LoadCursorW(nullptr,IDC_CROSS));
            return TRUE;
        }
        if(msg==WM_LBUTTONDOWN || msg==WM_LBUTTONDBLCLK) {
            if(s.sampling==Sampling::Armed) {
                s.sampleStart=s.view.imagePoint({GET_X_LPARAM(l),GET_Y_LPARAM(l)},s.target.buffer);
                SetFocus(s.dialog);
                SetCapture(s.dialog);
                if(GetCapture()==s.dialog) s.sampling=Sampling::Dragging;
            }
            return 0;
        }
    }
    if(IsWindowEnabled(s.dialog) && (msg==WM_LBUTTONDOWN || msg==WM_LBUTTONDBLCLK) && s.drag==Drag::None) {
        s.dragStart={GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        s.drag=hitBox(s,s.dragStart);
        if(s.drag!=Drag::None) {
            s.dragBase=s.box;
            SetFocus(s.dialog);
            SetCapture(s.dialog);
            if(GetCapture()!=s.dialog) s.drag=Drag::None;
            return 0;
        }
    }
    if(msg==WM_SETCURSOR && IsWindowEnabled(s.dialog)) {
        POINT point{};
        if(GetCursorPos(&point) && ScreenToClient(s.canvas,&point)) {
            const auto hit=hitBox(s,point);
            if(hit!=Drag::None) {
                auto cursor=hit==Drag::Move?IDC_SIZEALL:
                    (hit==Drag::TopLeft || hit==Drag::BottomRight)?IDC_SIZENWSE:IDC_SIZENESW;
                SetCursor(LoadCursorW(nullptr,cursor));
                return TRUE;
            }
        }
    }
    return DefSubclassProc(hwnd,msg,w,l);
}
void setBox(HWND dlg,State& s,Rect box) {
    s.box=box;
    s.updating=true;
    SetDlgItemInt(dlg,X,UINT(box.left),TRUE);
    SetDlgItemInt(dlg,Y,UINT(box.top),TRUE);
    SetDlgItemInt(dlg,Width,box.width(),FALSE);
    SetDlgItemInt(dlg,Height,box.height(),FALSE);
    s.updating=false;
    s.show();
    queue(dlg,s);
}
void updateDrag(HWND dlg,State& s,POINT point) {
    MapWindowPoints(dlg,s.canvas,&point,1);
    const auto dx=std::llround((double(point.x)-s.dragStart.x)/s.view.scale);
    const auto dy=std::llround((double(point.y)-s.dragStart.y)/s.view.scale);
    auto box=s.dragBase;
    auto bound=[](int64_t value,int low,int high) { return int(std::clamp(value,int64_t(low),int64_t(high))); };
    if(s.drag==Drag::Move) {
        const int width=box.width(),height=box.height();
        box.left=bound(box.left+dx,-BoxCoordinateLimit,BoxCoordinateLimit);
        box.top=bound(box.top+dy,-BoxCoordinateLimit,BoxCoordinateLimit);
        box.right=box.left+width;
        box.bottom=box.top+height;
    } else {
        if(s.drag==Drag::TopLeft || s.drag==Drag::BottomLeft)
            box.left=bound(box.left+dx,std::max(-BoxCoordinateLimit,box.right-BoxSizeLimit),std::min(BoxCoordinateLimit,box.right-1));
        else box.right=bound(box.right+dx,box.left+1,box.left+BoxSizeLimit);
        if(s.drag==Drag::TopLeft || s.drag==Drag::TopRight)
            box.top=bound(box.top+dy,std::max(-BoxCoordinateLimit,box.bottom-BoxSizeLimit),std::min(BoxCoordinateLimit,box.bottom-1));
        else box.bottom=bound(box.bottom+dy,box.top+1,box.top+BoxSizeLimit);
    }
    if(box.left==s.box.left && box.top==s.box.top && box.right==s.box.right && box.bottom==s.box.bottom) return;
    setBox(dlg,s,box);
}
void finishDrag(HWND dlg,State& s,bool restore) {
    s.drag=Drag::None;
    if(GetCapture()==dlg) ReleaseCapture();
    if(restore) setBox(dlg,s,s.dragBase);
}
void initialize(HWND dlg,State& s) {
    for(const auto& name:s.fonts) addItem(dlg,Font,name);
    SendDlgItemMessageW(dlg,Font,CB_SETCURSEL,0,0);
    chooseFont(dlg,L"Yu Gothic UI");
    chooseFont(dlg,L"游ゴシック UI");
    for(const auto& name:s.favorites) {
        if(std::find(s.fonts.begin(),s.fonts.end(),name)==s.fonts.end()) continue;
        chooseFont(dlg,name);
        break;
    }
    syncFavorites(dlg,s);
    SendDlgItemMessageW(dlg,Text,EM_SETLIMITTEXT,MaxTextLength,0);
    for(int id:{Size,Width,Height,X,Y,ShadowX,ShadowY,Blur,Opacity,Spacing,WidthPercent,LineSpacing,BackgroundOpacity,
                PaddingLeft,PaddingTop,PaddingRight,PaddingBottom})
        SendDlgItemMessageW(dlg,id,EM_SETLIMITTEXT,11,0);
    SetDlgItemInt(dlg,Size,s.options.size,FALSE);
    SetDlgItemInt(dlg,Spacing,s.options.spacing,TRUE);
    SetDlgItemInt(dlg,WidthPercent,s.options.widthPercent,FALSE);
    SetDlgItemInt(dlg,LineSpacing,s.options.lineSpacingPercent,FALSE);
    for(const auto* name:{L"左寄せ",L"中央寄せ",L"右寄せ"}) addItem(dlg,Alignment,name);
    SendDlgItemMessageW(dlg,Alignment,CB_SETCURSEL,WPARAM(s.options.alignment),0);
    SetDlgItemInt(dlg,Width,s.options.width,FALSE);
    SetDlgItemInt(dlg,Height,s.options.height,FALSE);
    SetDlgItemInt(dlg,X,s.options.x,TRUE);
    SetDlgItemInt(dlg,Y,s.options.y,TRUE);
    SetDlgItemInt(dlg,ShadowX,s.options.shadowX,TRUE);
    SetDlgItemInt(dlg,ShadowY,s.options.shadowY,TRUE);
    SetDlgItemInt(dlg,Blur,s.options.blur,FALSE);
    SetDlgItemInt(dlg,Opacity,s.options.shadowOpacity,FALSE);
    shadowControls(dlg,false);
    SetDlgItemInt(dlg,BackgroundOpacity,s.options.backgroundOpacity,FALSE);
    for(int id:{PaddingLeft,PaddingTop,PaddingRight,PaddingBottom}) SetDlgItemInt(dlg,id,0,FALSE);
    backgroundControls(dlg,false);
    EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
    SetDlgItemTextW(dlg,Status,L"テキストを入力するか、枠の背景を指定してください。");
    placeImageDialog(dlg,s.canvas);
    s.dialog=dlg;
    if(!s.input.open(dlg,s.canvas,canvasProc,reinterpret_cast<DWORD_PTR>(&s)) || !SetTimer(dlg,CanvasTimer,150,nullptr)) {
        s.input.close();
        s.inputSetupFailed=true;
        SetDlgItemTextW(dlg,Status,L"台紙をドラッグできません。位置とサイズは数値で指定できます。");
    }
    s.show();
    s.updating=false;
}

INT_PTR CALLBACK dialogProc(HWND dlg,UINT msg,WPARAM w,LPARAM l) {
    auto* s=reinterpret_cast<State*>(GetWindowLongPtrW(dlg,DWLP_USER));
    if(msg==WM_INITDIALOG) {
        s=reinterpret_cast<State*>(l);
        SetWindowLongPtrW(dlg,DWLP_USER,l);
        initialize(dlg,*s);
        return TRUE;
    }
    if(!s || s->updating) return FALSE;
    try {
        if(msg==WM_DRAWITEM && (w==Color || w==ShadowColor || w==BackgroundColor)) {
            const auto& item=*reinterpret_cast<DRAWITEMSTRUCT*>(l);
            auto area=item.rcItem;
            FillRect(item.hDC,&area,GetSysColorBrush(COLOR_BTNFACE));
            DrawEdge(item.hDC,&area,EDGE_RAISED,BF_RECT|BF_ADJUST);
            InflateRect(&area,-5,-3);
            const auto rgb=colorFor(*s,int(w));
            auto brush=CreateSolidBrush(RGB(rgb[0],rgb[1],rgb[2]));
            if(brush) { FillRect(item.hDC,&area,brush); DeleteObject(brush); }
            if(item.itemState&ODS_FOCUS) DrawFocusRect(item.hDC,&area);
            return TRUE;
        }
        if((msg==WM_MOUSEMOVE || msg==WM_LBUTTONUP) && s->sampling==Sampling::Dragging) {
            updateSample(dlg,*s,{GET_X_LPARAM(l),GET_Y_LPARAM(l)});
            if(msg==WM_LBUTTONUP) readSample(dlg,*s);
            return TRUE;
        }
        if(msg==WM_CAPTURECHANGED && s->sampling==Sampling::Dragging) {
            endSampling(dlg,*s);
            SetDlgItemTextW(dlg,Status,L"採色を中止しました。");
            return TRUE;
        }
        if((msg==WM_MOUSEMOVE || msg==WM_LBUTTONUP) && s->drag!=Drag::None) {
            updateDrag(dlg,*s,{GET_X_LPARAM(l),GET_Y_LPARAM(l)});
            if(msg==WM_LBUTTONUP) finishDrag(dlg,*s,false);
            return TRUE;
        }
        if(msg==WM_CAPTURECHANGED && s->drag!=Drag::None) { finishDrag(dlg,*s,true); return TRUE; }
        if(msg==WM_WINDOWPOSCHANGED || (msg==WM_TIMER && w==CanvasTimer)) s->input.sync();
        if(msg==WM_DESTROY) { KillTimer(dlg,CanvasTimer); KillTimer(dlg,SampleTimer); s->input.close(); }
        if(msg==WM_TIMER && w==InputTimer) { start(dlg,*s); return TRUE; }
        if(msg==WM_TIMER && w==RenderTimer) {
            if(auto result=s->job.poll()) {
                s->preview(nullptr,s->box,0,0,s->sampleRect);
                s->overlay=std::move(*result);
                s->overlayBox=s->renderBox;
                s->show();
                s->ready=s->overlay.has_value();
                EnableWindow(GetDlgItem(dlg,IDOK),s->ready && s->sampling==Sampling::Off);
                if(s->sampling!=Sampling::Off) {
                    if(!s->job.busy()) KillTimer(dlg,RenderTimer);
                    return TRUE;
                }
                if(s->inputSetupFailed || s->input.unavailable())
                    SetDlgItemTextW(dlg,Status,L"台紙をドラッグできません。位置とサイズは数値で指定できます。");
                else SetDlgItemTextW(dlg,Status,s->ready?L"枠内をドラッグして移動、四隅をドラッグしてサイズ変更。":L"画像に重なる文字、影、背景がありません。");
            }
            if(!s->job.busy()) KillTimer(dlg,RenderTimer);
            return TRUE;
        }
        if(msg==WM_TIMER && w==SampleTimer) {
            if(auto result=s->sampleJob.poll()) {
                endSampling(dlg,*s);
                if(*result) {
                    s->options.backgroundRgb=**result;
                    InvalidateRect(GetDlgItem(dlg,BackgroundColor),nullptr,FALSE);
                    queue(dlg,*s);
                } else SetDlgItemTextW(dlg,Status,L"指定範囲の画素がすべて透明です。");
            }
            if(!s->sampleJob.busy()) KillTimer(dlg,SampleTimer);
            return TRUE;
        }
        if(msg==WM_CLOSE && IsWindowEnabled(dlg)) { finishDrag(dlg,*s,false); EndDialog(dlg,IDCANCEL); return TRUE; }
        if(msg==WM_COMMAND && IsWindowEnabled(dlg)) {
            const int id=LOWORD(w),event=HIWORD(w);
            if(id==IDCANCEL && s->drag!=Drag::None) { finishDrag(dlg,*s,true); return TRUE; }
            if((id==IDCANCEL || (id==SampleBackground && event==BN_CLICKED)) && s->sampling!=Sampling::Off) {
                endSampling(dlg,*s);
                SetDlgItemTextW(dlg,Status,L"採色を中止しました。");
                return TRUE;
            }
            if(id==IDCANCEL || (id==IDOK && s->ready && s->drag==Drag::None && s->sampling==Sampling::Off)) {
                EndDialog(dlg,id); return TRUE;
            }
            if(id==SampleBackground && event==BN_CLICKED) {
                if(s->inputSetupFailed || s->input.unavailable()) {
                    CheckDlgButton(dlg,SampleBackground,BST_UNCHECKED);
                    SetDlgItemTextW(dlg,Status,L"台紙から採色できません。");
                } else {
                    s->sampling=Sampling::Armed;
                    EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
                    s->show();
                    SetDlgItemTextW(dlg,Status,L"台紙をドラッグして採色範囲を指定してください。Escで中止できます。");
                }
                return TRUE;
            }
            if((id==Color || id==ShadowColor || id==BackgroundColor) && event==BN_CLICKED) { chooseColor(dlg,*s,id); return TRUE; }
            if(id==Font || id==Favorites || id==Alignment) {
                if(event==CBN_DROPDOWN) s->input.suppress(true);
                if(event==CBN_CLOSEUP) s->input.suppress(false);
            }
            if(id==Shadow && event==BN_CLICKED) shadowControls(dlg,IsDlgButtonChecked(dlg,Shadow)==BST_CHECKED);
            if(id==Background && event==BN_CLICKED) {
                const bool enabled=IsDlgButtonChecked(dlg,Background)==BST_CHECKED;
                if(!enabled && s->sampling!=Sampling::Off) endSampling(dlg,*s);
                backgroundControls(dlg,enabled);
            }
            if(id==Add && row(dlg,Font)>=0) {
                const auto& name=s->fonts[row(dlg,Font)];
                std::erase(s->favorites,name);
                s->favorites.insert(s->favorites.begin(),name);
                if(s->favorites.size()>MaxFavoriteTextFonts) s->favorites.pop_back();
                syncFavorites(dlg,*s);
                return TRUE;
            }
            if(id==Remove && row(dlg,Favorites)>=0) {
                s->favorites.erase(s->favorites.begin()+row(dlg,Favorites));
                syncFavorites(dlg,*s);
                return TRUE;
            }
            if(id==Favorites && event==CBN_SELCHANGE && row(dlg,Favorites)>=0) {
                EnableWindow(GetDlgItem(dlg,Remove),TRUE);
                const auto& name=s->favorites[row(dlg,Favorites)];
                if(std::find(s->fonts.begin(),s->fonts.end(),name)==s->fonts.end()) {
                    s->job.cancel();
                    KillTimer(dlg,InputTimer);
                    s->inputPending=false;
                    s->ready=false;
                    EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
                    SetDlgItemTextW(dlg,Status,L"このフォントはWindowsに登録されていません。");
                    return TRUE;
                }
                chooseFont(dlg,name);
                queue(dlg,*s);
                return TRUE;
            }
            if(id==Font && event==CBN_SELCHANGE) syncFavorites(dlg,*s);
            if(event==EN_CHANGE && (id==Width || id==Height || id==X || id==Y)) {
                queue(dlg,*s);
                s->box=readBox(dlg);
                s->show();
                return TRUE;
            }
            if(((id==Font || id==Alignment) && event==CBN_SELCHANGE) ||
               ((id==Shadow || id==Background) && event==BN_CLICKED) ||
               (event==EN_CHANGE && (id==Text || id==Size || id==Spacing || id==WidthPercent ||
                   id==LineSpacing || id==BackgroundOpacity ||
                   (id>=PaddingLeft && id<=PaddingBottom) ||
                   (id>=ShadowX && id<=Opacity)))) {
                queue(dlg,*s);
                return TRUE;
            }
        }
    } catch(const std::exception& error) {
        if((msg==WM_TIMER && w==SampleTimer) || (msg==WM_LBUTTONUP && s->sampling!=Sampling::Off)) {
            KillTimer(dlg,SampleTimer);
            endSampling(dlg,*s);
        }
        if(!s->job.busy()) KillTimer(dlg,RenderTimer);
        showError(dlg,error);
    }
    return FALSE;
}
}

std::optional<TextOverlay> editTextOverlay(HWND owner,HWND canvas,const PngImage& target,const View& view,Rect visible,
    std::vector<std::wstring>& favorites,const TextBoxPreview& preview) {
    auto fonts=textFontFamilies();
    if(fonts.empty()) throw std::runtime_error("Windowsに登録済みのフォントがありません。");
    TextOptions options;
    options.x=visible.left+std::min(16,std::max(0,visible.width()/16));
    options.y=visible.top+std::min(16,std::max(0,visible.height()/16));
    options.width=std::clamp(visible.right-options.x,1,400);
    options.height=std::clamp(visible.bottom-options.y,1,200);
    options.size=std::clamp(options.width/4,1,48);
    const Rect box{options.x,options.y,options.x+options.width,options.y+options.height};
    State state{canvas,target,view,std::move(options),std::move(fonts),favorites,preview,box};
    const auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(234),owner,dialogProc,reinterpret_cast<LPARAM>(&state));
    state.job.shutdown();
    state.sampleJob.shutdown();
    preview(nullptr,state.box,0,0,{});
    if(result==-1) throw std::runtime_error("文字入れ画面を開けません。");
    return result==IDOK?std::move(state.overlay):std::nullopt;
}
}
