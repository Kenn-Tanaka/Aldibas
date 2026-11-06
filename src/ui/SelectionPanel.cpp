#include "UiFont.h"
#include "ScreenColor.h"
#include "MainFrame.h"
#include <commctrl.h>
#include <format>
#include <stdexcept>
#include <cmath>
#include <cwchar>

namespace aldibas {
namespace {
bool equal(Rect a,Rect b) { return a.left==b.left && a.top==b.top && a.right==b.right && a.bottom==b.bottom; }
struct FlagGuard { bool& flag; explicit FlagGuard(bool& v):flag(v){flag=true;} ~FlagGuard(){flag=false;} };
std::wstring errorText(const std::exception& error) {
    const int size=MultiByteToWideChar(CP_UTF8,0,error.what(),-1,nullptr,0);
    if (!size) return L"操作を完了できませんでした。";
    std::wstring result(size,L'\0'); MultiByteToWideChar(CP_UTF8,0,error.what(),-1,result.data(),size); result.pop_back(); return result;
}
}

void MainFrame::showSelectionPanel() {
    if (!selectionPanel_) {
        if (!appCreateDialog(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(210),window_,selectionPanelProc,reinterpret_cast<LPARAM>(this)))
            throw std::runtime_error("選択範囲パネルを開けません。");
        RECT frame{},panel{};
        GetWindowRect(window_,&frame); GetWindowRect(selectionPanel_,&panel);
        MONITORINFO monitor{sizeof(monitor)};
        GetMonitorInfoW(MonitorFromWindow(window_,MONITOR_DEFAULTTONEAREST),&monitor);
        int x=std::max(monitor.rcWork.left,std::min(frame.right+8,monitor.rcWork.right-(panel.right-panel.left)));
        int y=std::max(monitor.rcWork.top,std::min(frame.top,monitor.rcWork.bottom-(panel.bottom-panel.top)));
        SetWindowPos(selectionPanel_,nullptr,x,y,0,0,SWP_NOSIZE|SWP_NOZORDER);
    }
    ShowWindow(selectionPanel_,SW_SHOW);
    SetForegroundWindow(selectionPanel_);
    SetFocus(GetDlgItem(selectionPanel_,rotatedCropMode_?(cropPoints_.empty()?144:131):panelSupported_?(selectionRaster_?110:panelPolygon_?121:101):112));
}

void MainFrame::syncSelectionPanel(bool reset) {
    if (!selectionPanel_ || panelUpdating_) return;
    if(rotatedCropMode_) { syncRotatedCropPanel(reset); return; }
    if(panelCrop_) { setCropPanelMode(false); reset=true; }
    const bool polygon=!selectionPolygon_.empty() || (polygonMode_ && !selection_.width());
    const bool supported=document_.has_value() && polygonDraft_.empty() && (!polygon || selectionPolygon_.size()>=3);
    const int width=document_?document_->image().buffer.width:0;
    const int height=document_?document_->image().buffer.height:0;
    const bool changed=reset || supported!=panelSupported_ || polygon!=panelPolygon_ || width!=panelImageWidth_ || height!=panelImageHeight_ || !equal(selection_,panelObserved_) || selectionPolygon_!=panelObservedPolygon_ || selectionRaster_!=panelObservedRaster_;
    if (!changed && !panelEditControl_) return; // Preserve incomplete numeric input during pan/zoom.
    FlagGuard guard(panelUpdating_);
    panelSupported_=supported; panelPolygon_=polygon; panelImageWidth_=width; panelImageHeight_=height;
    panelObserved_=selection_; panelObservedPolygon_=selectionPolygon_; panelObservedRaster_=selectionRaster_;
    for (int id:{101,102,103,104,105,106,107,201,202,203,204,301,302,303,304}) {
        ShowWindow(GetDlgItem(selectionPanel_,id),polygon?SW_HIDE:SW_SHOW);
        EnableWindow(GetDlgItem(selectionPanel_,id),supported && !polygon && !selectionRaster_);
    }
    for (int id:{120,121,122,123,124,125,221,222}) {
        ShowWindow(GetDlgItem(selectionPanel_,id),polygon?SW_SHOW:SW_HIDE);
        EnableWindow(GetDlgItem(selectionPanel_,id),supported && polygon);
    }
    EnableWindow(GetDlgItem(selectionPanel_,108),supported);
    SetDlgItemTextW(selectionPanel_,108,polygon || selectionRaster_?L"外接範囲の四隅を表示":L"四隅の座標を表示");
    if (!supported) {
        panelValid_=false;
        for (int id:{101,102,103,104,121,122}) SetDlgItemTextW(selectionPanel_,id,L"");
        SendDlgItemMessageW(selectionPanel_,120,LB_RESETCONTENT,0,0);
        panelVertexIndex_=0;
        SetDlgItemTextW(selectionPanel_,125,L"");
        SetDlgItemTextW(selectionPanel_,109,document_?L"画像上で多角形を確定してから、頂点を数値指定できます。":L"画像を開くか、新規画像を作成してください。");
    } else if (polygon) {
        panelValid_=true; panelRange_=selection_;
        panelVertexIndex_=std::clamp(panelVertexIndex_,0,int(selectionPolygon_.size())-1);
        SendDlgItemMessageW(selectionPanel_,120,LB_RESETCONTENT,0,0);
        size_t longest{};
        for (size_t i=0;i<selectionPolygon_.size();++i) {
            const auto point=selectionPolygon_[i];
            auto label=std::format(L"{}: ({}, {})",i+1,point.x,point.y);
            longest=std::max(longest,label.size());
            SendDlgItemMessageW(selectionPanel_,120,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
        }
        SendDlgItemMessageW(selectionPanel_,120,LB_SETCURSEL,panelVertexIndex_,0);
        SendDlgItemMessageW(selectionPanel_,120,LB_SETHORIZONTALEXTENT,MulDiv(int(longest)*8,GetDpiForWindow(selectionPanel_),96),0);
        const auto point=selectionPolygon_[panelVertexIndex_];
        if(panelEditControl_!=121) SetDlgItemInt(selectionPanel_,121,point.x,FALSE);
        if(panelEditControl_!=122) SetDlgItemInt(selectionPanel_,122,point.y,FALSE);
        SendDlgItemMessageW(selectionPanel_,221,UDM_SETRANGE32,0,width);
        SendDlgItemMessageW(selectionPanel_,222,UDM_SETRANGE32,0,height);
        auto limits=std::format(L"X: 0～{} / Y: 0～{}",width,height);
        SetDlgItemTextW(selectionPanel_,125,limits.c_str());
        auto description=std::format(L"頂点 {} / {}（画像の辺の座標）\r\n外接範囲 {} × {} px",panelVertexIndex_+1,selectionPolygon_.size(),panelRange_.width(),panelRange_.height());
        SetDlgItemTextW(selectionPanel_,109,description.c_str());
    } else {
        if (!panelEditControl_) {
            panelRange_=selection_.width()>0 && selection_.height()>0?selection_:Rect{0,0,width,height};
            selectionGeometry_.basisFrom(panelRange_);
        }
        panelValid_=true;
        const int values[]{panelRange_.left,panelRange_.top,panelRange_.width(),panelRange_.height()};
        for (int i=0;i<4;++i) {
            if (panelEditControl_!=101+i) SetDlgItemInt(selectionPanel_,101+i,values[i],FALSE);
            SendDlgItemMessageW(selectionPanel_,201+i,UDM_SETRANGE32,i<2?0:1,(i%2)?height:width);
        }
        auto description=selectionRaster_ ? L"不定形マスクの外接範囲（参照のみ）\r\n切り抜き・新規画像はマスクの形を保ちます。" : std::format(L"左上 ({}, {}) → 右下 ({}, {})\r\n元画像 {} × {} px",panelRange_.left,panelRange_.top,panelRange_.right-1,panelRange_.bottom-1,width,height);
        SetDlgItemTextW(selectionPanel_,109,description.c_str());
    }
    EnableWindow(GetDlgItem(selectionPanel_,110),panelValid_);
    EnableWindow(GetDlgItem(selectionPanel_,111),panelValid_);
}

void MainFrame::editSelectionPanel(int control) {
    if (!selectionPanel_ || panelUpdating_ || !panelSupported_ || panelPolygon_ || selectionRaster_ || !document_) return;
    std::array<std::int64_t,4> fields{};
    bool valid=true;
    for (int i=0;i<4;++i) {
        BOOL ok{}; fields[i]=GetDlgItemInt(selectionPanel_,101+i,&ok,FALSE);
        valid=valid && ok && GetWindowTextLengthW(GetDlgItem(selectionPanel_,101+i))<16;
    }
    auto range=valid?selectionGeometry_.resolve(fields,control-101,document_->image().buffer.width,document_->image().buffer.height):std::optional<Rect>{};
    if (!range) {
        panelValid_=false;
        SetDlgItemTextW(selectionPanel_,109,L"画像内に収まる整数座標と、1以上の幅・高さを指定してください。");
        EnableWindow(GetDlgItem(selectionPanel_,110),FALSE); EnableWindow(GetDlgItem(selectionPanel_,111),FALSE);
        refresh();
        return;
    }
    panelRange_=*range;
    if (!selection_.width()) currentEllipse_=ellipseSelection_;
    selection_=*range;
    selectionPolygon_.clear();
    if (control==101 || control==102) selectionGeometry_.centerFrom(*range);
    panelValid_=true;
    panelEditControl_=control;
    refresh();
    panelEditControl_=0;
}

void MainFrame::editPolygonVertex(int control) {
    if (!selectionPanel_ || panelUpdating_ || !panelSupported_ || !panelPolygon_ || !document_) return;
    BOOL validX{},validY{};
    const auto x=GetDlgItemInt(selectionPanel_,121,&validX,FALSE);
    const auto y=GetDlgItemInt(selectionPanel_,122,&validY,FALSE);
    auto candidate=validX && validY && GetWindowTextLengthW(GetDlgItem(selectionPanel_,121))<16 && GetWindowTextLengthW(GetDlgItem(selectionPanel_,122))<16
        ? movePolygonVertex(selectionMask(),size_t(panelVertexIndex_),x,y,document_->image().buffer.width,document_->image().buffer.height)
        : std::optional<SelectionMask>{};
    if (!candidate) {
        panelValid_=false;
        SetDlgItemTextW(selectionPanel_,109,L"画像内の座標を指定してください。一直線や他の頂点との重複は確定できません。");
        EnableWindow(GetDlgItem(selectionPanel_,110),FALSE); EnableWindow(GetDlgItem(selectionPanel_,111),FALSE);
        refresh(); return;
    }
    selection_=candidate->region;
    selectionPolygon_=std::move(candidate->polygon);
    panelRange_=selection_; panelValid_=true;
    panelEditControl_=control;
    refresh(); panelEditControl_=0;
}

INT_PTR CALLBACK MainFrame::selectionPanelProc(HWND dlg,UINT msg,WPARAM w,LPARAM l) {
    if (msg==WM_INITDIALOG) {
        auto self=reinterpret_cast<MainFrame*>(l);
        SetWindowLongPtrW(dlg,DWLP_USER,l); self->selectionPanel_=dlg;
        self->setCropPanelMode(false);
        for (int i=0;i<4;++i) SendDlgItemMessageW(dlg,201+i,UDM_SETBUDDY,reinterpret_cast<WPARAM>(GetDlgItem(dlg,101+i)),0);
        for (int i=0;i<2;++i) SendDlgItemMessageW(dlg,221+i,UDM_SETBUDDY,reinterpret_cast<WPARAM>(GetDlgItem(dlg,121+i)),0);
        for(int id:{131,132,135,136,137}) {
            SendDlgItemMessageW(dlg,id+100,UDM_SETBUDDY,reinterpret_cast<WPARAM>(GetDlgItem(dlg,id)),0);
            SendDlgItemMessageW(dlg,id+100,UDM_SETRANGE32,-1000000,1000000);
            SendDlgItemMessageW(dlg,id+100,UDM_SETPOS32,0,0);
        }
        CheckDlgButton(dlg,105,self->selectionGeometry_.keepRatio?BST_CHECKED:BST_UNCHECKED);
        CheckDlgButton(dlg,106,self->selectionGeometry_.square?BST_CHECKED:BST_UNCHECKED);
        CheckDlgButton(dlg,107,self->selectionGeometry_.fixedCenter?BST_CHECKED:BST_UNCHECKED);
        CheckDlgButton(dlg,108,self->selectionCorners_?BST_CHECKED:BST_UNCHECKED);
        self->syncSelectionPanel(true);
        return TRUE;
    }
    auto self=reinterpret_cast<MainFrame*>(GetWindowLongPtrW(dlg,DWLP_USER));
    if (!self) return FALSE;
    screenColorMessage(self->io_,dlg,msg,w);
    try {
        if (msg==WM_NCDESTROY) { self->selectionPanel_=nullptr; self->panelObservedRaster_.reset(); self->panelCrop_=false; self->cropPreviewPixels_.clear(); self->cropPreviewGeometry_.reset(); return FALSE; }
        if(msg==WM_DRAWITEM && w==139 && self->panelCrop_) { self->drawRotatedCropPreview(*reinterpret_cast<DRAWITEMSTRUCT*>(l)); return TRUE; }
        if (msg==WM_CLOSE || (msg==WM_COMMAND && (LOWORD(w)==112 || LOWORD(w)==IDCANCEL))) { DestroyWindow(dlg); self->refresh(); return TRUE; }
        // Leave DPI messages to the PMv2 dialog manager, which scales controls and fonts.
        if (msg==WM_NOTIFY && reinterpret_cast<NMHDR*>(l)->code==UDN_DELTAPOS) {
            const auto& change=*reinterpret_cast<NMUPDOWN*>(l);
            const int edit=int(change.hdr.idFrom)-100;
            if(self->panelCrop_) {
                wchar_t text[80]{}; GetDlgItemTextW(dlg,edit,text,80); wchar_t* end{};
                const double value=std::wcstod(text,&end)+change.iDelta*(edit==135?.1:1);
                if(end!=text && *end==0 && std::isfinite(value)) {
                    auto label=std::format(L"{:.6f}",value);
                    while(label.size()>1 && label.back()==L'0') label.pop_back();
                    if(label.back()==L'.') label.pop_back();
                    SetDlgItemTextW(dlg,edit,label.c_str());
                }
                SetWindowLongPtrW(dlg,DWLP_MSGRESULT,TRUE); return TRUE;
            }
            BOOL valid{}; auto value=std::int64_t(GetDlgItemInt(dlg,edit,&valid,FALSE))+change.iDelta;
            if (valid && value>=0 && value<=INT32_MAX) SetDlgItemInt(dlg,edit,UINT(value),FALSE);
            SetWindowLongPtrW(dlg,DWLP_MSGRESULT,TRUE); // Buddy is updated once, through EN_CHANGE.
            return TRUE;
        }
        if (msg!=WM_COMMAND || self->panelUpdating_) return FALSE;
        const int id=LOWORD(w);
        if (id==IDOK) return TRUE; // Enter in a numeric field never crops.
        if(self->panelCrop_) {
            if(id==130 && HIWORD(w)==LBN_SELCHANGE) {
                self->cropPointIndex_=int(SendDlgItemMessageW(dlg,130,LB_GETCURSEL,0,0)); self->syncRotatedCropPanel(true); self->refresh(); return TRUE;
            }
            if((id==131 || id==132 || id==135 || id==136 || id==137) && HIWORD(w)==EN_CHANGE) { self->editRotatedCrop(id); return TRUE; }
            if(id==138) { self->cropPreviewEnabled_=IsDlgButtonChecked(dlg,138)==BST_CHECKED; InvalidateRect(GetDlgItem(dlg,139),nullptr,FALSE); return TRUE; }
            if((id==141 || id==142) && self->panelValid_) { self->finishRotatedCrop(id==142); return TRUE; }
            if(id==143) { DestroyWindow(dlg); self->refresh(); return TRUE; }
            if(id==144) { self->cancelCropDrag(); self->cropPoints_.clear(); self->rotatedCrop_.reset(); self->cropSizeManual_=false; ++self->cropRevision_; self->refresh(); return TRUE; }
            return FALSE;
        }
        if (id==120 && HIWORD(w)==LBN_SELCHANGE) {
            const auto index=SendDlgItemMessageW(dlg,120,LB_GETCURSEL,0,0);
            if (index>=0 && size_t(index)<self->selectionPolygon_.size()) {
                self->panelVertexIndex_=int(index);
                self->syncSelectionPanel(true); self->refresh();
            }
            return TRUE;
        }
        if ((id==121 || id==122) && HIWORD(w)==EN_CHANGE) { self->editPolygonVertex(id); return TRUE; }
        if (id>=101 && id<=104 && HIWORD(w)==EN_CHANGE) { self->editSelectionPanel(id); return TRUE; }
        if (id>=105 && id<=108 && HIWORD(w)==BN_CLICKED) {
            if ((self->panelPolygon_ || self->selectionRaster_) && id!=108) return TRUE;
            if (id==105) {
                self->selectionGeometry_.keepRatio=IsDlgButtonChecked(dlg,105)==BST_CHECKED;
                if (self->selectionGeometry_.keepRatio) { self->selectionGeometry_.square=false; CheckDlgButton(dlg,106,BST_UNCHECKED); }
                self->selectionGeometry_.ratioWidth=self->panelRange_.width(); self->selectionGeometry_.ratioHeight=self->panelRange_.height();
            }
            if (id==106) {
                self->selectionGeometry_.square=IsDlgButtonChecked(dlg,106)==BST_CHECKED;
                if (self->selectionGeometry_.square) { self->selectionGeometry_.keepRatio=false; CheckDlgButton(dlg,105,BST_UNCHECKED); }
            }
            if (id==107) {
                self->selectionGeometry_.fixedCenter=IsDlgButtonChecked(dlg,107)==BST_CHECKED;
                self->selectionGeometry_.centerFrom(self->panelRange_);
            }
            if (id==108) { self->selectionCorners_=IsDlgButtonChecked(dlg,108)==BST_CHECKED; InvalidateRect(self->canvasWindow_,nullptr,FALSE); }
            else self->editSelectionPanel(103);
            return TRUE;
        }
        if ((id==110 || id==111) && self->panelValid_ && self->panelSupported_ && self->document_) {
            if (id==110) {
                self->selection_=self->panelRange_;
                self->command(120);
                self->refresh();
            } else {
                auto mask=self->selectionMask(); mask.region=self->panelRange_;
                auto image=copySelection(self->document_->image(),self->panelRange_,mask);
                self->addDocument(ImageDocument(std::move(image),{},size_t(self->historyMiB_)<<20));
            }
            return TRUE;
        }
    } catch (const std::exception& error) {
        self->panelEditControl_=0;
        MessageBoxW(dlg,errorText(error).c_str(),L"Aldibas",MB_ICONERROR);
        return TRUE;
    }
    return FALSE;
}
}
