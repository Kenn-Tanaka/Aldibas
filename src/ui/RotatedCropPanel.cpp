#include "MainFrame.h"
#include "ScreenImage.h"
#include "core/MemoryAdmission.h"
#include "io/ProcessMemory.h"
#include <commctrl.h>
#include <cmath>
#include <cwchar>
#include <format>

namespace aldibas {
namespace {
bool cropControl(int id) { return (id>=130 && id<=144) || id==231 || id==232 || id==235 || id==236 || id==237 || (id>=400 && id<=404); }
std::wstring number(double value) {
    if(std::abs(value)<.0000005) value=0;
    auto text=std::format(L"{:.6f}",value);
    while(text.size()>1 && text.back()==L'0') text.pop_back();
    if(text.back()==L'.') text.pop_back(); return text;
}
std::optional<double> readNumber(HWND dlg,int id) {
    wchar_t text[80]{}; GetDlgItemTextW(dlg,id,text,80);
    if(GetWindowTextLengthW(GetDlgItem(dlg,id))>=79) return {};
    wchar_t* end{}; const double value=std::wcstod(text,&end);
    if(end==text || *end || !std::isfinite(value)) return {}; return value;
}
}
void MainFrame::setCropPanelMode(bool enabled) {
    if(!selectionPanel_) return;
    for(auto child=GetWindow(selectionPanel_,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT))
        ShowWindow(child,cropControl(GetDlgCtrlID(child))==enabled?SW_SHOW:SW_HIDE);
    RECT rect{0,0,242,enabled?278:150}; MapDialogRect(selectionPanel_,&rect);
    AdjustWindowRectExForDpi(&rect,DWORD(GetWindowLongPtrW(selectionPanel_,GWL_STYLE)),FALSE,DWORD(GetWindowLongPtrW(selectionPanel_,GWL_EXSTYLE)),GetDpiForWindow(selectionPanel_));
    SetWindowPos(selectionPanel_,nullptr,0,0,rect.right-rect.left,rect.bottom-rect.top,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
    RECT window{}; GetWindowRect(selectionPanel_,&window); MONITORINFO monitor{sizeof(monitor)};
    if(GetMonitorInfoW(MonitorFromWindow(selectionPanel_,MONITOR_DEFAULTTONEAREST),&monitor)) {
        const int x=std::max(monitor.rcWork.left,std::min(window.left,monitor.rcWork.right-(window.right-window.left)));
        const int y=std::max(monitor.rcWork.top,std::min(window.top,monitor.rcWork.bottom-(window.bottom-window.top)));
        SetWindowPos(selectionPanel_,nullptr,x,y,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
    }
    panelCrop_=enabled;
}
bool MainFrame::setCropPoints(std::vector<CropPoint> points) {
    if(!document_ || points.size()>3) return false;
    const auto& image=document_->image().buffer;
    for(auto p:points) if(!std::isfinite(p.x) || !std::isfinite(p.y) || p.x<0 || p.y<0 || p.x>image.width || p.y>image.height) return false;
    if(points.size()>=2 && std::hypot(points[1].x-points[0].x,points[1].y-points[0].y)<1-1e-9) return false;
    if(points.size()==3) {
        auto candidate=cropFromThreePoints({points[0],points[1],points[2]},image.width,image.height);
        if(!candidate) return false;
        if(cropSizeManual_ && rotatedCrop_) { candidate->outputWidth=rotatedCrop_->outputWidth; candidate->outputHeight=rotatedCrop_->outputHeight; }
        if(!setCropGeometry(*candidate)) return false;
        cropPoints_=std::move(points); return true;
    }
    cropPoints_=std::move(points); rotatedCrop_.reset(); ++cropRevision_; return true;
}
bool MainFrame::setCropGeometry(RotatedCrop crop) {
    if(!document_ || !validRotatedCrop(crop,document_->image().buffer.width,document_->image().buffer.height)) return false;
    const auto& image=document_->image().buffer;
    if(size_t(crop.outputWidth)*image.pixelBytes()>(2ull*1024*1024*1024)/size_t(crop.outputHeight)) return false;
    const auto points=crop.corners();
    std::vector<CropPoint> candidate;
    for(int i=0;i<3;++i) candidate.push_back({std::clamp(points[i].x,0.,double(image.width)),std::clamp(points[i].y,0.,double(image.height))});
    rotatedCrop_=crop; cropPoints_=std::move(candidate); ++cropRevision_; return true;
}
void MainFrame::cancelCropDrag() {
    if(!cropDragging_) return;
    rotatedCrop_=cropDragBase_; cropPoints_=std::move(cropDragPoints_);
    cropDragging_=cropRotating_=false; cropDragPoint_=-1; cropDragBase_.reset(); ++cropRevision_;
    if(GetCapture()==canvasWindow_) ReleaseCapture();
}
void MainFrame::syncRotatedCropPanel(bool reset) {
    const bool changed=!panelCrop_ || reset || cropPanelRevision_!=cropRevision_;
    if(!changed) return;
    panelUpdating_=true;
    struct Guard { bool& flag; ~Guard(){flag=false;} } guard{panelUpdating_};
    if(!panelCrop_) setCropPanelMode(true);
    cropPanelRevision_=cropRevision_; panelSupported_=document_!=nullptr; panelPolygon_=false;
    const bool complete=document_ && rotatedCrop_.has_value(); panelValid_=complete;
    SendDlgItemMessageW(selectionPanel_,130,LB_RESETCONTENT,0,0);
    const wchar_t* labels[]{L"P1 左上",L"P2 右上",L"P3 右下"};
    for(size_t i=0;i<cropPoints_.size();++i) SendDlgItemMessageW(selectionPanel_,130,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(labels[i]));
    cropPointIndex_=cropPoints_.empty()?0:std::clamp(cropPointIndex_,0,int(cropPoints_.size())-1);
    if(!cropPoints_.empty()) SendDlgItemMessageW(selectionPanel_,130,LB_SETCURSEL,cropPointIndex_,0);
    for(int id:{131,132,231,232}) EnableWindow(GetDlgItem(selectionPanel_,id),!cropPoints_.empty());
    for(int id:{135,136,137,235,236,237,141,142}) EnableWindow(GetDlgItem(selectionPanel_,id),complete && !cropDragging_);
    for(int id:{131,132,135,136,137}) {
        std::wstring text;
        if((id==131 || id==132) && !cropPoints_.empty()) text=number(id==131?cropPoints_[cropPointIndex_].x:cropPoints_[cropPointIndex_].y);
        if(complete && id>=135) text=id==135?number(rotatedCrop_->angle):std::to_wstring(id==136?rotatedCrop_->outputWidth:rotatedCrop_->outputHeight);
        if(panelEditControl_!=id) SetDlgItemTextW(selectionPanel_,id,text.c_str());
    }
    CheckDlgButton(selectionPanel_,138,cropPreviewEnabled_?BST_CHECKED:BST_UNCHECKED);
    std::wstring description;
    if(complete) description=std::format(L"範囲 {:.3f} × {:.3f} px / 補正角 {:.3f}°\r\nP3で高さを決定。出力サイズの変更で拡大縮小。",rotatedCrop_->width,rotatedCrop_->height,-rotatedCrop_->angle);
    else description=std::format(L"左上 → 右上 → 右下の順にクリック（{}/3点）。\r\n3点確定後、点のドラッグ／Ctrl+ドラッグで微調整。",cropPoints_.size());
    SetDlgItemTextW(selectionPanel_,140,description.c_str());
    InvalidateRect(GetDlgItem(selectionPanel_,139),nullptr,FALSE);
}
void MainFrame::editRotatedCrop(int control) {
    if(panelUpdating_ || !document_ || !panelCrop_ || cropDragging_) return;
    bool valid{};
    if((control==131 || control==132) && size_t(cropPointIndex_)<cropPoints_.size()) {
        auto x=readNumber(selectionPanel_,131),y=readNumber(selectionPanel_,132);
        if(x && y) { auto points=cropPoints_; points[cropPointIndex_]={*x,*y}; valid=setCropPoints(std::move(points)); }
    } else if(rotatedCrop_) {
        auto candidate=*rotatedCrop_;
        if(control==135) { if(auto angle=readNumber(selectionPanel_,135)) { candidate.angle=*angle; valid=setCropGeometry(candidate); } }
        else {
            auto width=readNumber(selectionPanel_,136),height=readNumber(selectionPanel_,137);
            if(width && height && *width>=1 && *width<=INT_MAX && *height>=1 && *height<=INT_MAX && std::floor(*width)==*width && std::floor(*height)==*height) {
                candidate.outputWidth=int(*width); candidate.outputHeight=int(*height);
                auto points=cropPoints_; valid=setCropGeometry(candidate); if(valid) { cropSizeManual_=true; cropPoints_=std::move(points); }
            }
        }
    }
    if(!valid) {
        panelValid_=false;
        SetDlgItemTextW(selectionPanel_,140,L"画像内の有効な3点・角度と、1以上の出力サイズを指定してください。最後の有効な枠を保持します。");
        EnableWindow(GetDlgItem(selectionPanel_,141),FALSE); EnableWindow(GetDlgItem(selectionPanel_,142),FALSE);
        refresh(); return;
    }
    panelEditControl_=control; refresh(); panelEditControl_=0;
}
void MainFrame::finishRotatedCrop(bool newImage) {
    if(!document_ || !rotatedCropMode_ || !rotatedCrop_ || cropDragging_ || (selectionPanel_ && !panelValid_)) return;
    if(newImage) {
        InputMemoryScope memory(checkProcessInputMemory);
        auto image=renderRotatedCrop(document_->image(),*rotatedCrop_);
        addDocument(ImageDocument(std::move(image),{},size_t(historyMiB_)<<20)); return;
    }
    const bool changed=document_->rotatedCrop(*rotatedCrop_);
    rotatedCropMode_=false; rotatedCrop_.reset(); cropPoints_.clear(); cropPreviewGeometry_.reset(); cropPreviewPixels_.clear(); ++cropRevision_;
    refresh(changed);
}
void MainFrame::drawRotatedCropPreview(const DRAWITEMSTRUCT& item) {
    FillRect(item.hDC,&item.rcItem,GetSysColorBrush(COLOR_APPWORKSPACE));
    if(!document_ || !rotatedCrop_ || !cropPreviewEnabled_) return;
    try {
        const auto profile=io_.screenProfile(item.hwndItem);
        if(cropPreviewGeometry_!=rotatedCrop_ || cropPreviewPixels_.empty() || !cropPreviewProfile_ || cropPreviewProfile_->icc!=profile->icc) {
            auto image=renderRotatedCrop(document_->image(),*rotatedCrop_,336,160);
            auto bitmap=io_.screenTile16(image,{0,0,image.buffer.width,image.buffer.height},item.hwndItem,true,displayCorrection_);
            std::vector<BYTE> pixels(size_t(image.buffer.width)*image.buffer.height*8);
            check(bitmap->CopyPixels(nullptr,UINT(image.buffer.width)*8,UINT(pixels.size()),pixels.data()),"切り抜きプレビューを取得できません。");
            cropPreviewWidth_=image.buffer.width; cropPreviewHeight_=image.buffer.height; cropPreviewPixels_=std::move(pixels); cropPreviewGeometry_=rotatedCrop_;
            cropPreviewProfile_=profile;
        }
        const int width=item.rcItem.right-item.rcItem.left,height=item.rcItem.bottom-item.rcItem.top;
        const double scale=std::min(double(width)/cropPreviewWidth_,double(height)/cropPreviewHeight_);
        const int w=std::max(1,int(cropPreviewWidth_*scale)),h=std::max(1,int(cropPreviewHeight_*scale));
        const int left=item.rcItem.left+(width-w)/2,top=item.rcItem.top+(height-h)/2;
        drawScreenPixels(item.hDC,{left,top,left+w,top+h},item.rcItem,cropPreviewPixels_,cropPreviewWidth_,cropPreviewHeight_);
    } catch(const std::exception&) {
        auto rect=item.rcItem; DrawTextW(item.hDC,L"プレビューを表示できません。",-1,&rect,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    }
}
}
