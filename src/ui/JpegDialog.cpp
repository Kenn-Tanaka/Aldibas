#include "JpegDialogInternal.h"
#include "UiFont.h"
#include "ScreenColor.h"
#include "ScreenImage.h"
#include "core/BackgroundJob.h"
#include <windowsx.h>
#include <commdlg.h>
#include <commctrl.h>
#include <algorithm>
#include <chrono>
#include <format>

namespace aldibas {
#ifdef ALDIBAS_TEST_JPEG_PREVIEW_WAIT
void testJpegPreviewWait();
#endif
JpegDialogState::~JpegDialogState() {
    stop.request_stop();
    if(job.valid())job.wait();
}
namespace {
std::wstring message(const std::exception& ex) {
    if (dynamic_cast<const std::bad_alloc*>(&ex)) return L"画像を処理するメモリを確保できません。";
    const char* s = ex.what();
    const int size = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    if (!size) return L"操作を完了できませんでした。";
    std::wstring result(size, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s, -1, result.data(), size);
    result.pop_back();
    return result;
}

void requestJpegPreview(HWND dlg,JpegDialogState& state) {
    state.stop.request_stop();
    ++state.generation;
    state.pending=true;
    state.decoded.reset();
    EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
    SetDlgItemTextW(dlg,107,L"圧縮結果を計算中…");
    InvalidateRect(GetDlgItem(dlg,105),nullptr,FALSE);
    SetTimer(dlg,1,80,nullptr);
}

LRESULT CALLBACK jpegPreviewProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data) {
    auto& state=*reinterpret_cast<JpegDialogState*>(data);
    if (msg==WM_LBUTTONDOWN && state.zoom) { state.drag={GET_X_LPARAM(l),GET_Y_LPARAM(l)}; SetCapture(hwnd); }
    if (msg==WM_MOUSEMOVE && GetCapture()==hwnd) {
        POINT point{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        state.pan.x+=point.x-state.drag.x; state.pan.y+=point.y-state.drag.y; state.drag=point;
        InvalidateRect(hwnd,nullptr,FALSE);
    }
    if (msg==WM_LBUTTONUP && GetCapture()==hwnd) ReleaseCapture();
    if (msg==WM_NCDESTROY) RemoveWindowSubclass(hwnd,jpegPreviewProc,1);
    return DefSubclassProc(hwnd,msg,w,l);
}

} // namespace

INT_PTR CALLBACK jpegDialog(HWND dlg, UINT msg, WPARAM w, LPARAM l) {
    if (msg==WM_INITDIALOG) {
        SetWindowLongPtrW(dlg,DWLP_USER,l);
        auto& state=*reinterpret_cast<JpegDialogState*>(l);
        SetScrollRange(GetDlgItem(dlg,106),SB_CTL,1,100,TRUE);
        SetScrollPos(GetDlgItem(dlg,106),SB_CTL,state.options.quality,TRUE);
        SetDlgItemInt(dlg,101,state.options.quality,FALSE);
        for (auto label : {L"4:4:4",L"4:2:2",L"4:2:0"})
            SendDlgItemMessageW(dlg,102,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));
        SendDlgItemMessageW(dlg,102,CB_SETCURSEL,state.options.sampling,0);
        CheckDlgButton(dlg,103,state.options.progressive ? BST_CHECKED : BST_UNCHECKED);
        SetWindowSubclass(GetDlgItem(dlg,105),jpegPreviewProc,1,reinterpret_cast<DWORD_PTR>(&state));
        if(state.previewOnly){SetWindowTextW(dlg,std::format(L"代表タブ [{}] のJPEGプレビュー・共通設定",state.sourceId).c_str());SetDlgItemTextW(dlg,IDOK,L"設定を採用");}
        state.initializing=false;
        requestJpegPreview(dlg,state);
        return TRUE;
    }
    auto* state=reinterpret_cast<JpegDialogState*>(GetWindowLongPtrW(dlg,DWLP_USER));
    if (!state) return FALSE;
    if (state->initializing) return FALSE;
    if(state->closing){
        if(msg==WM_TIMER && w==1 && (!state->job.valid() || state->job.wait_for(std::chrono::seconds(0))==std::future_status::ready)){
            if(state->job.valid()){try{state->job.get();}catch(...){}}
            KillTimer(dlg,1);EndDialog(dlg,IDCANCEL);
        }
        if(msg==WM_CLOSE || msg==WM_COMMAND || (msg==WM_TIMER && w==1))return TRUE;
        return FALSE;
    }
    screenColorMessage(state->io,dlg,msg,w);
    if (msg==WM_TIMER && w==1) {
        try {
            if (state->job.valid() && state->job.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
                try {
                auto result=state->job.get();
                if (result.generation==state->generation && !state->pending) {
                    state->decoded.emplace(std::move(result.image));
                    state->ready=result.generation;state->bytes=result.bytes;
                    state->output=std::move(result.output);
                    state->temporary=state->output->path();
                    auto label=std::format(L"{} bytes ({:.2f} KiB)",result.bytes,result.bytes/1024.0);
                    SetDlgItemTextW(dlg,107,label.c_str());
                    EnableWindow(GetDlgItem(dlg,IDOK),TRUE);
                    InvalidateRect(GetDlgItem(dlg,105),nullptr,FALSE);
                }
                } catch (const OperationCancelled&) {}
            }
            if (!state->job.valid() && state->pending) {
                state->pending=false;
                auto options=state->options;
                auto folder=std::filesystem::absolute(state->temporary).parent_path();
                auto image=&state->image;
                unsigned generation=state->generation;
                state->stop=std::stop_source{};auto stop=state->stop.get_token();
                state->job=std::async(std::launch::async,[options,folder,image,generation,stop] {
                    check(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED),"プレビューを初期化できません。");
                    struct ComGuard { ~ComGuard(){ CoUninitialize(); } } guard;
                    GUID id{};check(CoCreateGuid(&id),"プレビュー名を作成できません。");
                    wchar_t name[40]{};StringFromGUID2(id,name,40);
                    auto output=std::make_unique<OwnedTemporaryFile>(folder/(std::wstring(name)+L".jpg"),true);
                    encodeJpegHandle(output->handle(),*image,options,stop);
                    checkCancellation(stop);
                    if(!FlushFileBuffers(output->handle()))check(HRESULT_FROM_WIN32(GetLastError()),"プレビューを確定できません。");
                    WicImageIO io;
#ifdef ALDIBAS_TEST_JPEG_PREVIEW_WAIT
                    testJpegPreviewWait();
#endif
                    auto decoded=io.loadJpegHandle(output->handle());
                    checkCancellation(stop);
                    LARGE_INTEGER size{};if(!GetFileSizeEx(output->handle(),&size))check(HRESULT_FROM_WIN32(GetLastError()),"プレビューのサイズを取得できません。");
                    return JpegPreviewResult{std::move(decoded),static_cast<std::uintmax_t>(size.QuadPart),generation,std::move(output)};
                });
            }
        } catch (const std::exception& ex) {
            SetDlgItemTextW(dlg,107,message(ex).c_str());
            EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
        }
        return TRUE;
    }
    if (msg==WM_DRAWITEM && w==105) {
        auto& item=*reinterpret_cast<DRAWITEMSTRUCT*>(l);
        FillRect(item.hDC,&item.rcItem,GetSysColorBrush(COLOR_3DFACE));
        if (!state->decoded) return TRUE;
        try {
            const auto& image=*state->decoded;
            const auto& src=image.buffer;
            int width=item.rcItem.right,height=item.rcItem.bottom;
            double scale=state->zoom ? 1.0 : std::min(double(width)/src.width,double(height)/src.height);
            int dw=std::max(1,int(src.width*scale)),dh=std::max(1,int(src.height*scale));
            int dx=(width-dw)/2,dy=(height-dh)/2;
            if (state->zoom) {
                dx=std::clamp(dx+int(state->pan.x),std::min(0,width-dw),std::max(0,width-dw));
                dy=std::clamp(dy+int(state->pan.y),std::min(0,height-dh),std::max(0,height-dh));
            }
            drawScreenImage(state->io,image,item.hwndItem,item.hDC,{dx,dy,dx+dw,dy+dh},item.rcItem,state->correction);
        } catch (const std::exception& ex) { SetDlgItemTextW(dlg,107,message(ex).c_str()); }
        return TRUE;
    }
    if (msg==WM_HSCROLL && reinterpret_cast<HWND>(l)==GetDlgItem(dlg,106)) {
        int pos=GetScrollPos(GetDlgItem(dlg,106),SB_CTL);
        switch (LOWORD(w)) {
        case SB_LINELEFT: --pos; break; case SB_LINERIGHT: ++pos; break;
        case SB_PAGELEFT: pos-=10; break; case SB_PAGERIGHT: pos+=10; break;
        case SB_LEFT: pos=1; break; case SB_RIGHT: pos=100; break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: pos=HIWORD(w); break;
        default: return TRUE;
        }
        SetDlgItemInt(dlg,101,std::clamp(pos,1,100),FALSE);
        return TRUE;
    }
    if (msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(w)==IDCANCEL)) {
        state->stop.request_stop();state->pending=false;state->closing=true;
        for(int id:{101,102,103,104,105,106,108,IDOK,IDCANCEL})EnableWindow(GetDlgItem(dlg,id),FALSE);
        SetDlgItemTextW(dlg,107,L"中止中… 処理の終了を待っています");
        if(!state->job.valid() || state->job.wait_for(std::chrono::seconds(0))==std::future_status::ready){
            if(state->job.valid()){try{state->job.get();}catch(...){}}
            KillTimer(dlg,1);EndDialog(dlg,IDCANCEL);
        }else if(!SetTimer(dlg,1,20,nullptr))EndDialog(dlg,IDCANCEL);
        return TRUE;
    }
    if (msg!=WM_COMMAND) return FALSE;
    if (LOWORD(w)==108) {
        state->zoom=IsDlgButtonChecked(dlg,108)==BST_CHECKED; state->pan={};
        InvalidateRect(GetDlgItem(dlg,105),nullptr,FALSE); return TRUE;
    }
    if (LOWORD(w)==IDOK) {
        if (IsWindowEnabled(GetDlgItem(dlg,IDOK)) && state->ready==state->generation) EndDialog(dlg,IDOK);
        return TRUE;
    }
    if (LOWORD(w)==104) {
        auto& bg=state->options.background;
        CHOOSECOLORW cc{sizeof(cc)};
        cc.hwndOwner=dlg; cc.rgbResult=RGB(bg[0],bg[1],bg[2]); cc.lpCustColors=state->customColors;
        cc.Flags=CC_RGBINIT|CC_FULLOPEN;
        if (ChooseColorW(&cc)) {
            bg={GetRValue(cc.rgbResult),GetGValue(cc.rgbResult),GetBValue(cc.rgbResult)};
            requestJpegPreview(dlg,*state);
        }
        return TRUE;
    }
    if ((LOWORD(w)==101 && HIWORD(w)==EN_CHANGE) ||
        (LOWORD(w)==102 && HIWORD(w)==CBN_SELCHANGE) || LOWORD(w)==103) {
        BOOL valid{};
        UINT quality=GetDlgItemInt(dlg,101,&valid,FALSE);
        if (!valid || quality<1 || quality>100) {
            state->stop.request_stop();
            ++state->generation; state->pending=false; state->decoded.reset();
            EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
            SetDlgItemTextW(dlg,107,L"品質は1〜100で入力してください。");
            InvalidateRect(GetDlgItem(dlg,105),nullptr,FALSE);
            return TRUE;
        }
        state->options.quality=int(quality);
        state->options.sampling=std::max(0,int(SendDlgItemMessageW(dlg,102,CB_GETCURSEL,0,0)));
        state->options.progressive=IsDlgButtonChecked(dlg,103)==BST_CHECKED;
        SetScrollPos(GetDlgItem(dlg,106),SB_CTL,int(quality),TRUE);
        requestJpegPreview(dlg,*state);
        return TRUE;
    }
    return FALSE;
}

std::optional<JpegDialogResult> showJpegDialog(HWND owner,const PngImage& image,WicImageIO& io,
    const JpegOptions& options,const DisplayCorrection& correction,
    const std::filesystem::path& outputLocation,bool previewOnly,uint64_t sourceId) {
    JpegDialogState state{image,io,options,correction};
    state.temporary=outputLocation;state.previewOnly=previewOnly;state.sourceId=sourceId;
    const auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(206),owner,
        jpegDialog,reinterpret_cast<LPARAM>(&state));
    if(result<0)throw std::runtime_error(previewOnly?"代表画像のプレビューを開けません。":"JPEG保存プレビューを表示できません。");
    if(result!=IDOK)return {};
    if(!state.output || state.ready!=state.generation)throw std::logic_error("最新のプレビューがありません。");
    return JpegDialogResult{state.options,state.bytes,std::move(state.output)};
}
}
