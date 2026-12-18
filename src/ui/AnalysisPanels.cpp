#include "UiFont.h"
#include "MainFrame.h"
#include <commctrl.h>
#include <windowsx.h>
#include <chrono>
#include <cmath>
#include <format>
#include <stdexcept>

namespace aldibas {
namespace {
const wchar_t* componentNames[]{L"通常",L"R",L"G",L"B",L"H",L"L",L"S",L"Y",L"Cb",L"Cr"};
void placePanel(HWND panel,HWND owner,bool right) {
    RECT frame{},r{}; GetWindowRect(owner,&frame); GetWindowRect(panel,&r);
    MONITORINFO monitor{sizeof(monitor)}; GetMonitorInfoW(MonitorFromWindow(owner,MONITOR_DEFAULTTONEAREST),&monitor);
    const int x=std::clamp(right?frame.right+8:frame.left+20,monitor.rcWork.left,std::max(monitor.rcWork.left,monitor.rcWork.right-(r.right-r.left)));
    const int y=std::clamp(frame.top+(right?0:32),monitor.rcWork.top,std::max(monitor.rcWork.top,monitor.rcWork.bottom-(r.bottom-r.top)));
    SetWindowPos(panel,nullptr,x,y,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
}
void showError(HWND dlg,int id,const std::exception& error) noexcept {
    if(dynamic_cast<const std::bad_alloc*>(&error)) {SetDlgItemTextW(dlg,id,L"解析用のメモリを確保できません。閉じて再度開いてください。"); return;}
    wchar_t text[512]{};
    const int n=MultiByteToWideChar(CP_UTF8,0,error.what(),-1,text,512);
    SetDlgItemTextW(dlg,id,n?text:L"解析結果を表示できません。");
}
}
void MainFrame::showPixelInfo() {
    if(pixelInfoPanel_) {DestroyWindow(pixelInfoPanel_); return;}
    if(!appCreateDialog(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(216),window_,pixelInfoProc,reinterpret_cast<LPARAM>(this)))
        throw std::runtime_error("ピクセル情報を開けません。");
    placePanel(pixelInfoPanel_,window_,true); ShowWindow(pixelInfoPanel_,SW_SHOWNOACTIVATE); syncPixelInfo();
}
void MainFrame::showImageHistogram() {
    if(imageHistogramPanel_) {DestroyWindow(imageHistogramPanel_); return;}
    if(!appCreateDialog(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(217),window_,imageHistogramProc,reinterpret_cast<LPARAM>(this)))
        throw std::runtime_error("ヒストグラムを開けません。");
    placePanel(imageHistogramPanel_,window_,false); ShowWindow(imageHistogramPanel_,SW_SHOWNOACTIVATE); syncAnalysisPanels();
}
void MainFrame::syncPixelInfo() {
    if(!pixelInfoPanel_) return;
    try {
    if(!document_ || !inspectedClient_) {
        SetDlgItemTextW(pixelInfoPanel_,102,document_?L"画像上にカーソルを置いてください。":L"画像がありません。");
        for(int id:{103,104,105,106}) SetDlgItemTextW(pixelInfoPanel_,id,L"—"); return;
    }
    const auto& image=document_->image(); const auto& buffer=image.buffer;
    const double fx=(inspectedClient_->x-view_.x)/view_.scale,fy=(inspectedClient_->y-view_.y)/view_.scale;
    if(fx<0 || fy<0 || fx>=buffer.width || fy>=buffer.height) {
        SetDlgItemTextW(pixelInfoPanel_,102,L"画像の外です。"); for(int id:{103,104,105,106}) SetDlgItemTextW(pixelInfoPanel_,id,L"—"); return;
    }
    const int x=int(std::floor(fx)),y=int(std::floor(fy)),depth=inspectorFormat_==0?buffer.depth:inspectorFormat_==1?8:16;
    const auto pixel=inspectPixel(image,x,y); const auto& values=pixel.components;
    auto native=[&](uint16_t value) {return quantizeComponent(double(value)/((1u<<buffer.depth)-1),depth);};
    auto label=std::format(L"X: {}    Y: {}    原本: {}bit",x,y,buffer.depth); SetDlgItemTextW(pixelInfoPanel_,102,label.c_str());
    label=std::format(L"R: {}    G: {}    B: {}\nA: {} / {}{}",native(pixel.rgba[0]),native(pixel.rgba[1]),native(pixel.rgba[2]),native(pixel.rgba[3]),(1u<<depth)-1,image.hasAlpha?L"":L"（アルファなし）");
    SetDlgItemTextW(pixelInfoPanel_,103,label.c_str());
    label=std::format(L"H: {:.6f}°\nL: {:.6f}    S: {:.6f}",values[3]*360,values[4],values[5]); SetDlgItemTextW(pixelInfoPanel_,104,label.c_str());
    label=std::format(L"Y: {:.6f}    Cb: {:.6f}\nCr: {:.6f}",values[6],values[7],values[8]); SetDlgItemTextW(pixelInfoPanel_,105,label.c_str());
    if(overlays_.mask!=MaskView::None) label=L"表示: 選択マスク（上の数値は色変換前の原本RGBA）";
    else if(displayChannel_==DisplayChannel::Normal) label=L"表示: 通常RGB（上の数値は色変換前の原本）";
    else {
        const auto component=values[size_t(displayChannel_)-1];
        label=std::format(L"表示成分 {}: {:.8f}\n原本深度の灰度: {} / {}（アルファ合成前）",componentNames[int(displayChannel_)],component,quantizeComponent(component,buffer.depth),(1u<<buffer.depth)-1);
    }
    SetDlgItemTextW(pixelInfoPanel_,106,label.c_str());
    } catch(const std::exception& error) {
        showError(pixelInfoPanel_,102,error);
        for(int id:{103,104,105,106}) SetDlgItemTextW(pixelInfoPanel_,id,L"—");
    }
}
void MainFrame::syncAnalysisPanels() {
    syncPixelInfo();
    if(!imageHistogramPanel_) return;
    if(!document_) {
        KillTimer(imageHistogramPanel_,1); imageHistogram_.reset(); Counts{}.swap(imageHistogramCounts_); Counts{}.swap(imageHistogramPrefix_);
        histogramSerial_=UINT64_MAX; histogramRevision_=UINT64_MAX; histogramHovered_=-1;
        SetDlgItemTextW(imageHistogramPanel_,104,L"画像がありません。");
        for(int id:{103,105,106,107}) SetDlgItemTextW(imageHistogramPanel_,id,L"—");
        InvalidateRect(GetDlgItem(imageHistogramPanel_,102),nullptr,FALSE); return;
    }
    if(histogramSerial_==analysisDocumentSerial_ && histogramRevision_==document_->revision()) return;
    histogramSerial_=analysisDocumentSerial_; histogramRevision_=document_->revision(); histogramHovered_=-1;
    imageHistogramCounts_.clear(); imageHistogramPrefix_.clear(); imageHistogram_.reset();
    try {
    SetDlgItemTextW(imageHistogramPanel_,105,L"集計中…"); SetDlgItemTextW(imageHistogramPanel_,106,L"値: —    度数: —    以下: —    以上: —");
    auto domain=std::format(L"{}（{}bit原本の値）",(1u<<document_->image().buffer.depth)-1,document_->image().buffer.depth);
    SetDlgItemTextW(imageHistogramPanel_,103,L"0"); SetDlgItemTextW(imageHistogramPanel_,107,domain.c_str()); InvalidateRect(GetDlgItem(imageHistogramPanel_,102),nullptr,FALSE);
        imageHistogram_.emplace(document_->image().buffer);
        if(!SetTimer(imageHistogramPanel_,1,10,nullptr)) throw std::runtime_error("ヒストグラムの集計を開始できません。");
        advanceImageHistogram();
    } catch(const std::exception& error) {KillTimer(imageHistogramPanel_,1); imageHistogram_.reset(); showError(imageHistogramPanel_,104,error);}
}
void MainFrame::advanceImageHistogram() {
    if(!imageHistogramPanel_) return;
    if(!document_ || histogramSerial_!=analysisDocumentSerial_ || histogramRevision_!=document_->revision()) {syncAnalysisPanels(); return;}
    if(!imageHistogram_) return;
    try {
        auto& histogram=*imageHistogram_;
        const auto start=std::chrono::steady_clock::now();
        do {histogram.advance(document_->image().buffer,32768);} while(!histogram.complete() && std::chrono::steady_clock::now()-start<std::chrono::milliseconds(8));
        if(histogram.complete()) {
            KillTimer(imageHistogramPanel_,1);
            auto text=std::format(L"原本全体（透明画素を含む）: {} × {} / {}bit",document_->image().buffer.width,document_->image().buffer.height,histogram.depth);
            SetDlgItemTextW(imageHistogramPanel_,104,text.c_str()); publishImageHistogram();
        } else {
            auto text=std::format(L"原本全体を集計中… {}%",histogram.processed*100/histogram.pixels); SetDlgItemTextW(imageHistogramPanel_,104,text.c_str());
        }
    } catch(const std::exception& error) {KillTimer(imageHistogramPanel_,1); imageHistogram_.reset(); showError(imageHistogramPanel_,104,error);}
}
void MainFrame::publishImageHistogram() {
    if(!imageHistogramPanel_ || !imageHistogram_ || !imageHistogram_->complete()) return;
    imageHistogramCounts_=imageHistogram_->channel(histogramChannel_);
    imageHistogramPrefix_=imageHistogramCounts_;
    for(size_t i=1;i<imageHistogramPrefix_.size();++i) imageHistogramPrefix_[i]+=imageHistogramPrefix_[i-1];
    const auto stats=statistics(imageHistogramCounts_);
    auto text=std::format(L"標本数: {}    平均: {:.3f}    標準偏差: {:.3f}\n中央値: {}    最頻値: {}{}",stats.total,stats.mean,stats.deviation,stats.median,stats.mode,histogramChannel_==0?L"（RGB合計は3標本／画素）":L"");
    SetDlgItemTextW(imageHistogramPanel_,105,text.c_str()); histogramHover(); InvalidateRect(GetDlgItem(imageHistogramPanel_,102),nullptr,FALSE);
}
void MainFrame::histogramHover() {
    if(!imageHistogramPanel_) return;
    std::wstring text=L"値: —    度数: —\n以下: —    以上: —";
    if(histogramHovered_>=0 && size_t(histogramHovered_)<imageHistogramCounts_.size()) {
        const auto i=size_t(histogramHovered_),n=imageHistogramCounts_[i],below=imageHistogramPrefix_[i],above=imageHistogramPrefix_.back()-below+n;
        text=std::format(L"値: {}    度数: {}\n以下: {}    以上: {}",i,n,below,above);
    }
    SetDlgItemTextW(imageHistogramPanel_,106,text.c_str());
}
void MainFrame::drawImageHistogram(const DRAWITEMSTRUCT& item) {
    RECT r=item.rcItem; FillRect(item.hDC,&r,GetSysColorBrush(COLOR_WINDOW));
    const int width=r.right-r.left,height=r.bottom-r.top;
    if(imageHistogramCounts_.empty() || width<=0 || height<=0) return;
    std::vector<uint64_t> bars(size_t(width),0);
    for(size_t i=0;i<imageHistogramCounts_.size();++i) bars[i*width/imageHistogramCounts_.size()]+=imageHistogramCounts_[i];
    const auto peak=*std::max_element(bars.begin(),bars.end()); if(!peak) return;
    const COLORREF colors[]{RGB(80,80,80),RGB(190,45,45),RGB(30,145,60),RGB(40,90,190),RGB(110,75,135)};
    auto pen=CreatePen(PS_SOLID,1,colors[histogramChannel_]); if(!pen) return;
    auto old=SelectObject(item.hDC,pen);
    for(int x=0;x<width;++x) if(bars[x]) {
        const int h=std::max(1,int(double(bars[x])/peak*(height-1)));
        MoveToEx(item.hDC,r.left+x,r.bottom-1,nullptr); LineTo(item.hDC,r.left+x,r.bottom-1-h);
    }
    SelectObject(item.hDC,old); DeleteObject(pen);
}
INT_PTR CALLBACK MainFrame::pixelInfoProc(HWND dlg,UINT msg,WPARAM w,LPARAM l) {
    auto* self=reinterpret_cast<MainFrame*>(GetWindowLongPtrW(dlg,DWLP_USER));
    if(msg==WM_INITDIALOG) {
        self=reinterpret_cast<MainFrame*>(l); SetWindowLongPtrW(dlg,DWLP_USER,l); self->pixelInfoPanel_=dlg;
        for(auto label:{L"原本の深度",L"8bit（0～255）",L"16bit（0～65535）"}) SendDlgItemMessageW(dlg,101,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));
        SendDlgItemMessageW(dlg,101,CB_SETCURSEL,self->inspectorFormat_,0); return TRUE;
    }
    if(!self) return FALSE;
    if(msg==WM_COMMAND && LOWORD(w)==101 && HIWORD(w)==CBN_SELCHANGE) {self->inspectorFormat_=std::clamp(int(SendDlgItemMessageW(dlg,101,CB_GETCURSEL,0,0)),0,2); self->syncPixelInfo(); return TRUE;}
    if(msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(w)==IDCANCEL)) {DestroyWindow(dlg); return TRUE;}
    if(msg==WM_NCDESTROY) {self->pixelInfoPanel_=nullptr; SetWindowLongPtrW(dlg,DWLP_USER,0);}
    return FALSE;
}
LRESULT CALLBACK MainFrame::histogramGraphProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data) {
    auto& self=*reinterpret_cast<MainFrame*>(data);
    try {
    if(msg==WM_MOUSEMOVE) {
        RECT r{}; GetClientRect(hwnd,&r);
        if(r.right>0 && !self.imageHistogramCounts_.empty()) {
            self.histogramHovered_=int(std::clamp<int64_t>(int64_t(GET_X_LPARAM(l))*int64_t(self.imageHistogramCounts_.size())/r.right,0,int64_t(self.imageHistogramCounts_.size())-1)); self.histogramHover();
        }
        TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,hwnd,0}; TrackMouseEvent(&track);
    } else if(msg==WM_MOUSELEAVE) {self.histogramHovered_=-1; self.histogramHover();}
    else if(msg==WM_NCDESTROY) {RemoveWindowSubclass(hwnd,histogramGraphProc,1);}
    } catch(const std::exception& error) {showError(self.imageHistogramPanel_,106,error);}
    return DefSubclassProc(hwnd,msg,w,l);
}
INT_PTR CALLBACK MainFrame::imageHistogramProc(HWND dlg,UINT msg,WPARAM w,LPARAM l) {
    auto* self=reinterpret_cast<MainFrame*>(GetWindowLongPtrW(dlg,DWLP_USER));
    if(msg==WM_INITDIALOG) {
        self=reinterpret_cast<MainFrame*>(l); SetWindowLongPtrW(dlg,DWLP_USER,l); self->imageHistogramPanel_=dlg;
        for(auto label:{L"RGB合計",L"R（赤）",L"G（緑）",L"B（青）",L"Y（輝度）"}) SendDlgItemMessageW(dlg,101,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));
        SendDlgItemMessageW(dlg,101,CB_SETCURSEL,self->histogramChannel_,0);
        SetWindowSubclass(GetDlgItem(dlg,102),histogramGraphProc,1,reinterpret_cast<DWORD_PTR>(self)); return TRUE;
    }
    if(!self) return FALSE;
    try {
        if(msg==WM_TIMER && w==1) {self->advanceImageHistogram(); return TRUE;}
        if(msg==WM_COMMAND && LOWORD(w)==101 && HIWORD(w)==CBN_SELCHANGE) {
            self->histogramChannel_=std::clamp(int(SendDlgItemMessageW(dlg,101,CB_GETCURSEL,0,0)),0,4); self->histogramHovered_=-1; self->publishImageHistogram(); return TRUE;
        }
        if(msg==WM_DRAWITEM && w==102) {self->drawImageHistogram(*reinterpret_cast<DRAWITEMSTRUCT*>(l)); return TRUE;}
        if(msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(w)==IDCANCEL)) {DestroyWindow(dlg); return TRUE;}
        if(msg==WM_NCDESTROY) {
            KillTimer(dlg,1); self->imageHistogramPanel_=nullptr; self->imageHistogram_.reset();
            Counts{}.swap(self->imageHistogramCounts_); Counts{}.swap(self->imageHistogramPrefix_);
            self->histogramSerial_=UINT64_MAX; self->histogramRevision_=UINT64_MAX; SetWindowLongPtrW(dlg,DWLP_USER,0);
        }
    } catch(const std::exception& error) {KillTimer(dlg,1); self->imageHistogram_.reset(); showError(dlg,104,error);}
    return FALSE;
}
}
