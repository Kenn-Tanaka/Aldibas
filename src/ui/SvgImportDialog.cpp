#include "SvgImportDialog.h"
#include "UiFont.h"
#include "app/Resources.h"
#include "core/BackgroundJob.h"
#include "io/ProcessMemory.h"
#include <algorithm>
#include <cmath>
#include <commctrl.h>
#include <objbase.h>
#include <windowsx.h>

namespace aldibas {
namespace {
enum Control { Width=101, Height, LockRatio, Remove, Tolerance, Preview, Status, Progress, Diagnostics };
struct PreviewResult {
    std::shared_ptr<const PngImage> image;
    std::string warnings;
};
struct State {
    SvgSource source;
    std::shared_ptr<const PngImage> original,display;
    std::optional<PngImage> result;
    std::optional<POINT> sample;
    std::string diagnostics;
    double ratio{1};
    bool updating{},closing{},renderQueued{},showingProgress{};
    BackgroundJob<PreviewResult> job;
};

RECT fitted(HWND preview,const PngImage& image) {
    RECT client{};
    GetClientRect(preview,&client);
    const auto& buffer=image.buffer;
    const auto scale=std::min(double(client.right)/buffer.width,double(client.bottom)/buffer.height);
    const auto width=std::max(1L,long(buffer.width*scale));
    const auto height=std::max(1L,long(buffer.height*scale));
    const auto x=(client.right-width)/2,y=(client.bottom-height)/2;
    return {x,y,x+width,y+height};
}

LRESULT CALLBACK previewProcedure(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data) {
    auto& state=*reinterpret_cast<State*>(data);
    if(message==WM_PAINT) {
        PAINTSTRUCT paint{};
        const auto dc=BeginPaint(hwnd,&paint);
        RECT client{};
        GetClientRect(hwnd,&client);
        FillRect(dc,&client,GetSysColorBrush(COLOR_APPWORKSPACE));
        if(state.display && client.right>0 && client.bottom>0) {
            try {
                const auto rect=fitted(hwnd,*state.display);
                const int width=rect.right-rect.left,height=rect.bottom-rect.top;
                const auto& image=state.display->buffer;
                std::vector<uint8_t> pixels(size_t(width)*height*4);
                for(int y=0;y<height;++y) for(int x=0;x<width;++x) {
                    const auto* input=image.row(int64_t(y)*image.height/height)+4*(int64_t(x)*image.width/width);
                    auto* output=pixels.data()+4*(size_t(y)*width+x);
                    const int background=((x/8+y/8)&1)?210:250;
                    for(int c=0;c<3;++c) output[c]=uint8_t((input[c]*input[3]+background*(255-input[3])+127)/255);
                }
                BITMAPINFO bitmap{};
                bitmap.bmiHeader={sizeof(BITMAPINFOHEADER),width,-height,1,32,BI_RGB};
                StretchDIBits(dc,rect.left,rect.top,width,height,0,0,width,height,pixels.data(),&bitmap,DIB_RGB_COLORS,SRCCOPY);
            } catch(...) {}
        }
        EndPaint(hwnd,&paint);
        return 0;
    }
    if(message==WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd,previewProcedure,1);
        return DefSubclassProc(hwnd,message,w,l);
    }
    if(message==WM_LBUTTONDOWN) {
        SendMessageW(GetParent(hwnd),WM_APP+4,w,l);
        return 0;
    }
    return DefSubclassProc(hwnd,message,w,l);
}

LRESULT CALLBACK progressProcedure(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR animate) noexcept {
    if(message==WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd,progressProcedure,id);
        return DefSubclassProc(hwnd,message,w,l);
    }
    if(message!=WM_PAINT) return DefSubclassProc(hwnd,message,w,l);
    PAINTSTRUCT paint{};
    const auto dc=BeginPaint(hwnd,&paint);
    RECT track{};
    GetClientRect(hwnd,&track);
    FillRect(dc,&track,GetSysColorBrush(COLOR_WINDOW));
    const auto width=std::max(1L,track.right/4);
    const auto travel=track.right+width;
    const auto left=animate?long((GetTickCount64()/8)%travel)-width:(track.right-width)/2;
    const RECT marker{left,0,left+width,track.bottom};
    FillRect(dc,&marker,GetSysColorBrush(COLOR_HIGHLIGHT));
    EndPaint(hwnd,&paint);
    return 0;
}

std::wstring wideText(std::string_view text) {
    if(text.empty()) return {};
    const int length=MultiByteToWideChar(CP_UTF8,0,text.data(),int(text.size()),nullptr,0);
    std::wstring result(size_t(length),L'\0');
    if(length) MultiByteToWideChar(CP_UTF8,0,text.data(),int(text.size()),result.data(),length);
    return result;
}

INT_PTR CALLBACK diagnosticProcedure(HWND dlg,UINT message,WPARAM w,LPARAM l) {
    if(message==WM_INITDIALOG) {
        SendDlgItemMessageW(dlg,101,EM_SETLIMITTEXT,0x7ffffffe,0);
        SetDlgItemTextW(dlg,101,reinterpret_cast<const wchar_t*>(l));
        SendDlgItemMessageW(dlg,101,EM_SETSEL,0,0);
        return TRUE;
    }
    if(message==WM_CLOSE || (message==WM_COMMAND && (LOWORD(w)==IDOK || LOWORD(w)==IDCANCEL))) {
        EndDialog(dlg,IDOK);
        return TRUE;
    }
    return FALSE;
}

void showDiagnostics(HWND owner,std::string_view text) {
    const auto wide=wideText(text);
    std::wstring formatted;
    wchar_t previous{};
    for(const auto character:wide) {
        if(character==L'\n' && previous!=L'\r') formatted+=L'\r';
        formatted+=character;
        previous=character;
    }
    if(appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_SVG_DIAGNOSTICS),owner,
        diagnosticProcedure,reinterpret_cast<LPARAM>(formatted.c_str()))<0)
        MessageBoxW(owner,formatted.c_str(),L"SVGの検査結果",MB_OK|MB_ICONINFORMATION);
}

void setDiagnostics(HWND dlg,State& state,std::string details) {
    state.diagnostics=std::move(details);
    EnableWindow(GetDlgItem(dlg,Diagnostics),!state.diagnostics.empty());
}

const wchar_t* readyStatus(const State& state) {
    return state.diagnostics.empty()?L"":L"警告があります。「検査結果…」で確認できます。";
}

void updateProgress(HWND dlg,State& state) {
    const bool active=state.renderQueued || state.job.busy();
    if(active==state.showingProgress) return;
    state.showingProgress=active;
    const auto progress=GetDlgItem(dlg,Progress);
    ShowWindow(progress,active?SW_SHOW:SW_HIDE);
    SetDlgItemTextW(dlg,IDCANCEL,active?L"中止":L"キャンセル");
}

void refreshPreview(HWND dlg,State& state) {
    EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
    const bool remove=IsDlgButtonChecked(dlg,Remove)==BST_CHECKED;
    EnableWindow(GetDlgItem(dlg,Tolerance),remove);
    if(!state.original) return;
    state.job.cancel();
    if(!remove || !state.sample) {
        state.display=state.original;
        SetDlgItemTextW(dlg,Status,remove?L"透明にする背景をクリックしてください。":readyStatus(state));
        EnableWindow(GetDlgItem(dlg,IDOK),!remove);
        InvalidateRect(GetDlgItem(dlg,Preview),nullptr,FALSE);
        return;
    }
    BOOL valid{};
    const auto tolerance=GetDlgItemInt(dlg,Tolerance,&valid,FALSE);
    if(!valid || tolerance>100) {
        SetDlgItemTextW(dlg,Status,L"許容差は0～100%で指定してください。");
        return;
    }
    SetDlgItemTextW(dlg,Status,L"背景を選択しています…");
    state.job.request([image=state.original,point=*state.sample,tolerance](std::stop_token stop) {
        return PreviewResult{std::make_shared<const PngImage>(
            removeSvgBackground(*image,point.x,point.y,int(tolerance),stop)),{}};
    });
    updateProgress(dlg,state);
}

void requestRender(HWND dlg,State& state) {
    state.renderQueued=false;
    state.job.cancel();
    state.original.reset();
    state.display.reset();
    state.sample.reset();
    setDiagnostics(dlg,state,{});
    InvalidateRect(GetDlgItem(dlg,Preview),nullptr,FALSE);
    EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
    BOOL validWidth{},validHeight{};
    const auto width=GetDlgItemInt(dlg,Width,&validWidth,FALSE);
    const auto height=GetDlgItemInt(dlg,Height,&validHeight,FALSE);
    if(!validWidth || !validHeight || width<1 || height<1 || width>SvgMaxEdge || height>SvgMaxEdge) {
        SetDlgItemTextW(dlg,Status,L"幅と高さを1～8192 pxで指定してください。");
        updateProgress(dlg,state);
        return;
    }
    SetDlgItemTextW(dlg,Status,L"SVGを描画しています…");
    state.job.request([&source=state.source,width,height](std::stop_token stop) {
        const auto apartment=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        if(FAILED(apartment)) throw std::runtime_error("SVGの作業スレッドを初期化できません。");
        struct Apartment { ~Apartment(){CoUninitialize();} } guard;
        PreviewResult result;
        result.image=std::make_shared<const PngImage>(renderSvg(source,int(width),int(height),stop,&result.warnings));
        return result;
    });
    updateProgress(dlg,state);
}

INT_PTR CALLBACK procedure(HWND dlg,UINT message,WPARAM w,LPARAM l) {
    if(message==WM_INITDIALOG) SetWindowLongPtrW(dlg,DWLP_USER,l);
    auto* state=reinterpret_cast<State*>(GetWindowLongPtrW(dlg,DWLP_USER));
    if(!state) return FALSE;
    try {
        if(message==WM_INITDIALOG) {
            state->updating=true;
            const auto& source=state->source;
            const bool hasRatio=source.width>0 && source.height>0 && std::isfinite(source.width/source.height);
            if(hasRatio) state->ratio=source.width/source.height;
            const auto fit=std::min(1.0,SvgMaxEdge/std::max({source.width,source.height,1.0}));
            const auto set=[&](int control,double value) {
                if(std::isfinite(value) && value>0) SetDlgItemInt(dlg,control,UINT(std::max(1.0,std::round(value*fit))),FALSE);
            };
            set(Width,source.width);
            set(Height,source.height);
            CheckDlgButton(dlg,LockRatio,hasRatio?BST_CHECKED:BST_UNCHECKED);
            SetDlgItemInt(dlg,Tolerance,0,FALSE);
            EnableWindow(GetDlgItem(dlg,Tolerance),FALSE);
#ifndef ALDIBAS_RESVG
            ShowWindow(GetDlgItem(dlg,Diagnostics),SW_HIDE);
#endif
            BOOL animate=TRUE;
            SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animate,0);
            if(!SetWindowSubclass(GetDlgItem(dlg,Preview),previewProcedure,1,reinterpret_cast<DWORD_PTR>(state)) ||
                !SetWindowSubclass(GetDlgItem(dlg,Progress),progressProcedure,1,DWORD_PTR(animate)) ||
                !SetTimer(dlg,1,25,nullptr)) throw std::runtime_error("SVGのプレビューを初期化できません。");
            state->updating=false;
            requestRender(dlg,*state);
            return TRUE;
        }
        if(message==WM_TIMER && w==2) {
            KillTimer(dlg,2);
            if(!state->closing) requestRender(dlg,*state);
            return TRUE;
        }
        if(message==WM_TIMER && w==1) {
            if(auto image=state->job.poll();image && !state->closing) {
                if(!state->original) {
                    state->original=std::move(image->image);
                    if(!image->warnings.empty()) setDiagnostics(dlg,*state,
                        "resvg の警告\n原文に対象の要素や位置が含まれる場合に表示します。\n\n"+image->warnings);
                    refreshPreview(dlg,*state);
                } else {
                    state->display=std::move(image->image);
                    EnableWindow(GetDlgItem(dlg,IDOK),TRUE);
                    SetDlgItemTextW(dlg,Status,readyStatus(*state));
                    InvalidateRect(GetDlgItem(dlg,Preview),nullptr,FALSE);
                }
            }
            updateProgress(dlg,*state);
            if(state->showingProgress) InvalidateRect(GetDlgItem(dlg,Progress),nullptr,FALSE);
            if(state->closing && !state->job.busy()) EndDialog(dlg,IDCANCEL);
            return TRUE;
        }
        if(message==WM_CLOSE || (message==WM_COMMAND && LOWORD(w)==IDCANCEL)) {
            if(state->closing) return TRUE;
            state->closing=true;
            KillTimer(dlg,2);
            state->renderQueued=false;
            state->job.cancel();
            if(!state->job.busy()) EndDialog(dlg,IDCANCEL);
            else {
                EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
                EnableWindow(GetDlgItem(dlg,IDCANCEL),FALSE);
                SetDlgItemTextW(dlg,Status,L"中止しています…");
                updateProgress(dlg,*state);
            }
            return TRUE;
        }
        if(state->closing || state->updating) return FALSE;
        if(message==WM_APP+4 && state->original && IsDlgButtonChecked(dlg,Remove)==BST_CHECKED) {
            const auto rect=fitted(GetDlgItem(dlg,Preview),*state->original);
            const POINT clicked{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
            if(!PtInRect(&rect,clicked)) return TRUE;
            const auto& image=state->original->buffer;
            state->sample=POINT{
                (clicked.x-rect.left)*image.width/(rect.right-rect.left),
                (clicked.y-rect.top)*image.height/(rect.bottom-rect.top)};
            refreshPreview(dlg,*state);
            return TRUE;
        }
        if(message!=WM_COMMAND) return FALSE;
        const auto id=LOWORD(w),notification=HIWORD(w);
        if(id==Diagnostics && notification==BN_CLICKED && !state->diagnostics.empty()) {
            showDiagnostics(dlg,state->diagnostics);
            return TRUE;
        }
        if((id==Width || id==Height) && notification==EN_CHANGE) {
            if(IsDlgButtonChecked(dlg,LockRatio)==BST_CHECKED) {
                BOOL valid{};
                const auto value=GetDlgItemInt(dlg,id,&valid,FALSE);
                const double other=id==Width?value/state->ratio:value*state->ratio;
                state->updating=true;
                if(valid && std::isfinite(other) && other<=UINT_MAX)
                    SetDlgItemInt(dlg,id==Width?Height:Width,UINT(std::max(1.0,std::round(other))),FALSE);
                state->updating=false;
            }
            state->job.cancel();
            state->original.reset();
            state->display.reset();
            setDiagnostics(dlg,*state,{});
            InvalidateRect(GetDlgItem(dlg,Preview),nullptr,FALSE);
            EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
            state->renderQueued=SetTimer(dlg,2,180,nullptr)!=0;
            if(state->renderQueued) {
                SetDlgItemTextW(dlg,Status,L"SVGの描画を準備しています…");
                updateProgress(dlg,*state);
            } else requestRender(dlg,*state);
            return TRUE;
        }
        if(id==LockRatio && notification==BN_CLICKED) {
            BOOL validWidth{},validHeight{};
            const auto width=GetDlgItemInt(dlg,Width,&validWidth,FALSE);
            const auto height=GetDlgItemInt(dlg,Height,&validHeight,FALSE);
            if(validWidth && validHeight && width && height) state->ratio=double(width)/height;
            return TRUE;
        }
        if(id==Remove || (id==Tolerance && notification==EN_CHANGE)) {
            refreshPreview(dlg,*state);
            return TRUE;
        }
        if(id==IDOK && state->display && IsWindowEnabled(GetDlgItem(dlg,IDOK))) {
            checkProcessInputMemory(state->display->buffer.pixels.size());
            state->result=*state->display;
            EndDialog(dlg,IDOK);
            return TRUE;
        }
    } catch(const SvgDiagnosticError& error) {
        state->updating=false;
        updateProgress(dlg,*state);
        EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
        try {
            setDiagnostics(dlg,*state,std::string(error.what())+
                "\n\nresvg の警告・エラー\n原文に対象の要素や位置が含まれる場合に表示します。\n\n"+
                (error.details().empty()?"追加の詳細はありません。":error.details()));
        } catch(...) {}
        SetDlgItemTextW(dlg,Status,L"SVGを取り込めません。「検査結果…」で確認できます。");
    } catch(const std::exception& error) {
        state->updating=false;
        if(message==WM_INITDIALOG) { EndDialog(dlg,-1); return TRUE; }
        updateProgress(dlg,*state);
        EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
        wchar_t buffer[512];
        SetDlgItemTextW(dlg,Status,formatExceptionText(error,buffer,L"SVGの描画メモリを確保できません。"));
    }
    return FALSE;
}
}

std::optional<PngImage> importSvg(HWND owner,const std::filesystem::path& path) {
    State state;
    try {
        state.source=readSvg(path);
    } catch(const SvgDiagnosticError& error) {
        const auto name=path.filename().u8string();
        showDiagnostics(owner,"入力検査  "+std::string(name.begin(),name.end())+"\n"+
            "SVGを取り込めません。\n\n"+error.details());
        return {};
    }
    const auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_SVG_IMPORT),owner,procedure,reinterpret_cast<LPARAM>(&state));
    if(result==-1) throw std::runtime_error("SVGの取り込み画面を開けません。");
    return std::move(state.result);
}
}
