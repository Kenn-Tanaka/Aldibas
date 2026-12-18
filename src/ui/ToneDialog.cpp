#include "ToneDialog.h"
#include "UiFont.h"
#include <windowsx.h>
#include <commctrl.h>
#include <algorithm>
#include <cmath>
#include <format>

namespace aldibas {
void updateHistogram(HWND dlg, ToneSettings& tone) {
    if(!tone.histogramReady) {
        SetDlgItemTextW(dlg,110,L"ヒストグラムを計算中…");
        SetDlgItemTextW(dlg,109,L"値: —    ピクセル数: —    以下: —    以上: —");
        InvalidateRect(GetDlgItem(dlg,107),nullptr,FALSE);
        return;
    }
    const int channel = static_cast<int>(SendDlgItemMessageW(dlg,106,CB_GETCURSEL,0,0));
    tone.current = tone.histogram->channel(channel);
    const auto stats = statistics(tone.current);
    auto summary = std::format(L"平均: {:.1f}   標準偏差: {:.1f}   中央値: {}   最頻値: {}",
                               stats.mean, stats.deviation, stats.median, stats.mode);
    SetDlgItemTextW(dlg,110,summary.c_str());
    if (tone.hovered >= 0 && tone.hovered < static_cast<int>(tone.current.size())) {
        std::uint64_t below = 0, above = 0;
        for (int i = 0; i <= tone.hovered; ++i) below += tone.current[i];
        for (size_t i = tone.hovered; i < tone.current.size(); ++i) above += tone.current[i];
        auto label = std::format(L"値: {}    ピクセル数: {}    以下: {}    以上: {}",
                                 tone.hovered, tone.current[tone.hovered], below, above);
        SetDlgItemTextW(dlg,109,label.c_str());
    } else {
        SetDlgItemTextW(dlg,109,L"値: —    ピクセル数: —    以下: —    以上: —");
    }
    InvalidateRect(GetDlgItem(dlg,107),nullptr,FALSE);
}

LRESULT CALLBACK histogramProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
    auto& tone = *reinterpret_cast<ToneSettings*>(data);
    try {
        if (msg == WM_MOUSEMOVE) {
            RECT rect{};
            GetClientRect(hwnd,&rect);
            const int width = rect.right-rect.left;
            if (width > 0 && !tone.current.empty()) {
                tone.hovered = std::clamp(int((int64_t(GET_X_LPARAM(l)) * tone.current.size()) / width),
                                          0, static_cast<int>(tone.current.size())-1);
                updateHistogram(GetParent(hwnd),tone);
            }
            TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,hwnd,0};
            TrackMouseEvent(&tracking);
        } else if (msg == WM_MOUSELEAVE) {
            tone.hovered = -1;
            updateHistogram(GetParent(hwnd),tone);
        } else if (msg == WM_NCDESTROY) {
            RemoveWindowSubclass(hwnd,histogramProc,1);
        }
    } catch (const std::exception& error) {
        wchar_t buffer[512];
        SetDlgItemTextW(GetParent(hwnd),109,formatExceptionText(error,buffer));
    }
    return DefSubclassProc(hwnd,msg,w,l);
}

void drawHistogram(const DRAWITEMSTRUCT& item, const ToneSettings& tone) {
    RECT rect = item.rcItem;
    FillRect(item.hDC,&rect,static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
    const int width = rect.right-rect.left, height = rect.bottom-rect.top;
    if (width <= 0 || height <= 0) return;
    if(!tone.histogramReady) return;
    std::vector<std::uint64_t> bars(width);
    for (size_t i = 0; i < tone.current.size(); ++i)
        bars[i * width / tone.current.size()] += tone.current[i];
    const auto maximum = *std::max_element(bars.begin(),bars.end());
    if (!maximum) return;
    const int channel = static_cast<int>(SendDlgItemMessageW(item.hwndItem ? GetParent(item.hwndItem) : nullptr,106,CB_GETCURSEL,0,0));
    const COLORREF colors[]{RGB(80,80,80),RGB(190,45,45),RGB(30,145,60),RGB(40,90,190)};
    HPEN pen = CreatePen(PS_SOLID,1,colors[std::clamp(channel,0,3)]);
    if (!pen) return;
    auto previous = SelectObject(item.hDC,pen);
    for (int x=0; x<width; ++x) {
        int bar = bars[x] ? std::max(1,static_cast<int>(double(bars[x]) / maximum * (height-1))) : 0;
        MoveToEx(item.hDC,rect.left+x,rect.bottom-1,nullptr);
        LineTo(item.hDC,rect.left+x,rect.bottom-1-bar);
    }
    SelectObject(item.hDC,previous);
    DeleteObject(pen);
}
void resetToneFields(HWND dlg) {
    for (int field : {103,104,115,116}) SetDlgItemInt(dlg,field,0,TRUE);
    SetDlgItemTextW(dlg,112,L"1.00");
}

INT_PTR toneDialogImpl(HWND dlg, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_INITDIALOG) {
        SetWindowLongPtrW(dlg,DWLP_USER,l);
        auto& tone = *reinterpret_cast<ToneSettings*>(l);
        tone.owner=GetParent(dlg);
        SetDlgItemTextW(dlg,105,tone.selected ? (!tone.mask.polygon.empty() ? L"対象: 多角形選択" : tone.mask.ellipse ? L"対象: 楕円選択" : L"対象: 選択範囲") : L"対象: 画像全体");
        for (const wchar_t* name : {L"RGB合計",L"R（赤）",L"G（緑）",L"B（青）"})
            SendDlgItemMessageW(dlg,106,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name));
        SendDlgItemMessageW(dlg,106,CB_SETCURSEL,0,0);
        SetDlgItemInt(dlg,108,(1u << tone.source.depth)-1,FALSE);
        SetWindowSubclass(GetDlgItem(dlg,107),histogramProc,1,reinterpret_cast<DWORD_PTR>(&tone));
        for (int id : {101,102}) {
            SetScrollRange(GetDlgItem(dlg,id),SB_CTL,-100,100,FALSE);
            SetScrollPos(GetDlgItem(dlg,id),SB_CTL,0,TRUE);
        }
        SetScrollRange(GetDlgItem(dlg,111),SB_CTL,10,400,FALSE);
        SetScrollPos(GetDlgItem(dlg,111),SB_CTL,100,TRUE);
        SetScrollRange(GetDlgItem(dlg,113),SB_CTL,-180,180,TRUE);
        SetScrollRange(GetDlgItem(dlg,114),SB_CTL,-100,100,TRUE);
        resetToneFields(dlg);
        updateHistogram(dlg,tone);
        SetTimer(dlg,1,25,nullptr);
        SetFocus(GetDlgItem(dlg,tone.focus));
        return FALSE;
    }
    if (msg == WM_COMMAND && LOWORD(w)==117 && HIWORD(w)==BN_CLICKED) {
        resetToneFields(dlg);
        return TRUE;
    }
    if (msg == WM_DRAWITEM && w == 107) {
        drawHistogram(*reinterpret_cast<DRAWITEMSTRUCT*>(l),*reinterpret_cast<ToneSettings*>(GetWindowLongPtrW(dlg,DWLP_USER)));
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(w)==106 && HIWORD(w)==CBN_SELCHANGE) {
        updateHistogram(dlg,*reinterpret_cast<ToneSettings*>(GetWindowLongPtrW(dlg,DWLP_USER)));
        return TRUE;
    }
    if (msg == WM_COMMAND && HIWORD(w)==EN_CHANGE) {
        auto& tone=*reinterpret_cast<ToneSettings*>(GetWindowLongPtrW(dlg,DWLP_USER));
        SendMessageW(tone.owner,TonePreviewMessage,0,0);
        tone.patch.reset(); tone.accepting=false;
        tone.job.cancel(); tone.histogramReady=false; updateHistogram(dlg,tone);
        KillTimer(dlg,1);
        bool valid=true;
        for (int field : {103,104,112,115,116}) {
            wchar_t text[16]{};
            GetDlgItemTextW(dlg,field,text,16);
            wchar_t* end{};
            long value{};
            if (field == 112) {
                // Gamma is displayed in units of 1.00 and stored in hundredths.
                double gamma=wcstod(text,&end);
                const wchar_t* point=wcschr(text,L'.');
                if (wcsspn(text,L"0123456789.") != wcslen(text) ||
                    (point && wcslen(point+1)>2) || !(gamma>=0.10 && gamma<=4.00)) {
                    valid=false;
                    continue;
                }
                value=std::lround(gamma*100);
            } else value=wcstol(text,&end,10);
            int limit=field==115 ? 180 : field==112 ? 400 : 100;
            if (GetWindowTextLengthW(GetDlgItem(dlg,field))>=16 || end==text || *end || value < -limit || value > limit) {
                valid=false;
                continue;
            }
            SetScrollPos(GetDlgItem(dlg,field==112 ? 111 : field-2),SB_CTL,int(value),TRUE);
            if (field==115) tone.hue=int(value);
            if (field==116) tone.saturation=int(value);
        }
        EnableWindow(GetDlgItem(dlg,IDOK),valid);
        tone.valid=valid;
        if (valid) SetTimer(dlg,1,25,nullptr);
        return TRUE;
    }
    if (msg == WM_TIMER && w==1) {
        KillTimer(dlg,1);
        auto& tone=*reinterpret_cast<ToneSettings*>(GetWindowLongPtrW(dlg,DWLP_USER));
        tone.brightness=GetScrollPos(GetDlgItem(dlg,101),SB_CTL);
        tone.contrast=GetScrollPos(GetDlgItem(dlg,102),SB_CTL);
        tone.gamma=GetScrollPos(GetDlgItem(dlg,111),SB_CTL);
        if(!tone.valid) return TRUE;
        const bool changes=tone.brightness || tone.contrast || tone.gamma!=100 || tone.hue || tone.saturation;
        if(changes && size_t(tone.region.width())*tone.source.pixelBytes()>tone.budget/size_t(tone.region.height()))
            throw std::length_error("補正結果がUndo履歴のメモリ上限を超えます。");
        tone.histogramReady=false;
        tone.job.request([&image=tone.sourceImage,region=tone.region,mask=tone.mask,cached=tone.histogram,changes,
                          b=tone.brightness,c=tone.contrast,g=tone.gamma,h=tone.hue,s=tone.saturation](std::stop_token stop) {
            checkCancellation(stop);
            const auto& source=image.buffer;
            Histogram result=cached?*cached:Histogram(image,region,mask,stop);
            auto curve=toneCurve(source.depth,b,c,g);
            if(h || s) result.updateColor(image,region,curve,h,s,mask,stop);
            else result.update(b,c,g);
            std::optional<PngImage> patch;
            if(changes) patch.emplace(toneTile(image,region,curve,h,s,mask,stop));
            checkCancellation(stop);
            return ToneResult{std::move(result),std::move(patch)};
        });
        SetTimer(dlg,2,15,nullptr);
        updateHistogram(dlg,tone);
        return TRUE;
    }
    if(msg==WM_TIMER && w==2) {
        auto& tone=*reinterpret_cast<ToneSettings*>(GetWindowLongPtrW(dlg,DWLP_USER));
        if(auto result=tone.job.poll()) {
            tone.histogram=std::make_shared<Histogram>(std::move(result->histogram));
            tone.patch=std::move(result->patch);
            tone.histogramReady=true;
            SendMessageW(tone.owner,TonePreviewMessage,1,reinterpret_cast<LPARAM>(&tone));
            updateHistogram(dlg,tone);
            if(tone.accepting) {EndDialog(dlg,IDOK); return TRUE;}
        }
        if(!tone.job.busy()) KillTimer(dlg,2);
        return TRUE;
    }
    if (msg == WM_HSCROLL && l) {
        auto bar = reinterpret_cast<HWND>(l);
        int pos = GetScrollPos(bar,SB_CTL);
        int minimum{}, maximum{};
        GetScrollRange(bar,SB_CTL,&minimum,&maximum);
        switch (LOWORD(w)) {
        case SB_LINELEFT: --pos; break;
        case SB_LINERIGHT: ++pos; break;
        case SB_PAGELEFT: pos-=10; break;
        case SB_PAGERIGHT: pos+=10; break;
        case SB_LEFT: pos=minimum; break;
        case SB_RIGHT: pos=maximum; break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: pos=static_cast<short>(HIWORD(w)); break;
        default: return TRUE;
        }
        const int control=GetDlgCtrlID(bar);
        pos=std::clamp(pos,minimum,maximum);
        SetScrollPos(bar,SB_CTL,pos,TRUE);
        auto& tone = *reinterpret_cast<ToneSettings*>(GetWindowLongPtrW(dlg,DWLP_USER));
        const int id=control;
        if (id==111) {
            tone.gamma=pos;
            SetDlgItemTextW(dlg,112,std::format(L"{:.2f}",pos/100.0).c_str());
        } else {
            SetDlgItemInt(dlg,id+2,pos,TRUE);
        }
        SetTimer(dlg,1,25,nullptr);
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(w)==IDOK) {
        auto& tone = *reinterpret_cast<ToneSettings*>(GetWindowLongPtrW(dlg,DWLP_USER));
        if (!IsWindowEnabled(GetDlgItem(dlg,IDOK))) return TRUE;
        tone.brightness=GetScrollPos(GetDlgItem(dlg,101),SB_CTL);
        tone.contrast=GetScrollPos(GetDlgItem(dlg,102),SB_CTL);
        tone.gamma=GetScrollPos(GetDlgItem(dlg,111),SB_CTL);
        if(tone.histogramReady) EndDialog(dlg,IDOK);
        else {
            SendMessageW(dlg,WM_TIMER,1,0);
            if(tone.job.busy()) {
                tone.accepting=true;
                SetDlgItemTextW(dlg,110,L"適用結果を計算中… キャンセルできます。");
            }
        }
        return TRUE;
    }
    if (msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(w)==IDCANCEL)) {
        auto* tone=reinterpret_cast<ToneSettings*>(GetWindowLongPtrW(dlg,DWLP_USER));
        if (tone) SendMessageW(tone->owner,TonePreviewMessage,0,0);
        EndDialog(dlg,IDCANCEL);
        return TRUE;
    }
    return FALSE;
}
INT_PTR CALLBACK toneDialog(HWND dlg,UINT msg,WPARAM w,LPARAM l) {
    try {return toneDialogImpl(dlg,msg,w,l);}
    catch(const std::exception& error) {
        if(msg==WM_INITDIALOG) {EndDialog(dlg,-1); return TRUE;}
        auto* tone=reinterpret_cast<ToneSettings*>(GetWindowLongPtrW(dlg,DWLP_USER));
        if(tone) {tone->job.cancel(); tone->histogramReady=false; tone->accepting=false;}
        KillTimer(dlg,1); KillTimer(dlg,2);
        wchar_t buffer[512];
        SetDlgItemTextW(dlg,110,formatExceptionText(error,buffer,L"メモリを確保できません。",L"ヒストグラムを計算できません。設定を変更するかキャンセルしてください。"));
        EnableWindow(GetDlgItem(dlg,IDOK),FALSE);
        return TRUE;
    }
}
}
