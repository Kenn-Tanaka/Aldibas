#include "MainFrame.h"
#include <commctrl.h>
#include <algorithm>
#include <format>
namespace aldibas {
const ImageDocument& MainFrame::tabDocument(size_t index) const {return index==activeTab_?*document_:others_.at(index<activeTab_?index:index-1);}
std::wstring MainFrame::tabName(size_t index) const {
    const auto& d=tabDocument(index);
    auto name=d.path().empty()?L"未保存の画像":d.path().filename().wstring();
    return std::format(L"{} [{}]{}",name,tabs_.at(index).id,d.dirty()||d.path().empty()?L" *":L"");
}
void MainFrame::stopTabGesture(){cancelZoom();cancelCropDrag();cancelPaint();cancelSelectionGesture();pendingSelection_=selecting_=panning_=false;if(GetCapture()==canvasWindow_)ReleaseCapture();}
void MainFrame::rememberTab(){if(document_&&!tabs_.empty()){auto selection=selectionMask();auto& state=tabs_.at(activeTab_);state.selection=std::move(selection);state.view=view_;state.fit=fitView_;}}
void MainFrame::restoreTab(){
    refresh(true);
    if(document_){auto state=tabs_.at(activeTab_);setSelection(std::move(state.selection));fitView_=state.fit;if(fitView_)fit();else view_=state.view;refresh();}
}
void MainFrame::switchTab(size_t index){
    if(modalPreviewActive_||!IsWindowEnabled(window_)||index>=tabs_.size()||index==activeTab_){syncTabs();return;}
    stopTabGesture();rememberTab();
    const size_t slot=index<activeTab_?index:index-1;
    const size_t destination=activeTab_<index?activeTab_:activeTab_-1;
    std::swap(*document_,others_.at(slot));
    if(destination<slot)std::rotate(others_.begin()+destination,others_.begin()+slot,others_.begin()+slot+1);
    else if(destination>slot)std::rotate(others_.begin()+slot,others_.begin()+slot+1,others_.begin()+destination+1);
    activeTab_=index;restoreTab();SetFocus(canvasWindow_);
}
void MainFrame::syncTabs(){
    if(!tabsWindow_)return;
    const int count=int(tabs_.size());
    while(TabCtrl_GetItemCount(tabsWindow_)>count)TabCtrl_DeleteItem(tabsWindow_,TabCtrl_GetItemCount(tabsWindow_)-1);
    for(int i=0;i<count;++i){auto name=tabName(size_t(i));TCITEMW item{};item.mask=TCIF_TEXT;item.pszText=name.data();if(i<TabCtrl_GetItemCount(tabsWindow_))TabCtrl_SetItem(tabsWindow_,i,&item);else TabCtrl_InsertItem(tabsWindow_,i,&item);}
    TabCtrl_SetCurSel(tabsWindow_,count?int(activeTab_):-1);
    const bool visible=count!=0;
    ShowWindow(tabsWindow_,visible?SW_SHOWNA:SW_HIDE);ShowWindow(tabClose_,visible?SW_SHOWNA:SW_HIDE);ShowWindow(tabList_,visible?SW_SHOWNA:SW_HIDE);
    if(tabsVisible_!=visible){tabsVisible_=visible;layout();if(document_&&fitView_)fit();}
}
void MainFrame::showTabList(){
    if(modalPreviewActive_||!IsWindowEnabled(window_)||tabs_.empty())return;
    HMENU menu=CreatePopupMenu();if(!menu)throw std::runtime_error("画像一覧を作成できません。");
    struct Guard{HMENU menu;~Guard(){DestroyMenu(menu);}} guard{menu};
    for(size_t i=0;i<tabs_.size();++i){auto name=tabName(i);for(size_t p=0;(p=name.find(L'&',p))!=std::wstring::npos;p+=2)name.insert(p,1,L'&');AppendMenuW(menu,MF_STRING|(i==activeTab_?MF_CHECKED:0),UINT_PTR(i+1),name.c_str());}
    RECT r{};GetWindowRect(tabList_,&r);modalPreviewActive_=true;auto chosen=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,r.left,r.bottom,0,window_,nullptr);modalPreviewActive_=false;if(chosen)switchTab(size_t(chosen-1));
}
}
