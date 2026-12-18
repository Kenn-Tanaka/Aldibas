#include "MainFrame.h"
#include <commctrl.h>
#include <algorithm>
#include <format>
namespace aldibas {
namespace {
constexpr int TabLabelWidthDip = 216; // Leave room for the native tab padding.

void shortenTabName(HDC dc, int maxWidth, std::wstring& name, const std::wstring& suffix) {
    const auto fullLabel = name + suffix;
    SIZE extent{};
    if (!GetTextExtentPoint32W(dc, fullLabel.c_str(), int(fullLabel.size()), &extent) ||
        extent.cx <= maxWidth) return;

    const auto end = L"…" + suffix;
    if (!GetTextExtentPoint32W(dc, end.c_str(), int(end.size()), &extent)) return;
    int fit{};
    if (!GetTextExtentExPointW(dc, name.c_str(), int(name.size()),
                               std::max(0, maxWidth - int(extent.cx)),
                               &fit, nullptr, &extent)) return;
    if (fit > 0 && IS_HIGH_SURROGATE(name[fit - 1])) --fit;
    name.resize(fit);
    name += L'…';
}
}

bool MainFrame::sameSaveTarget(const std::filesystem::path& left,const std::filesystem::path& right) {
    if(left.empty() || right.empty()) return false;
    std::error_code ec;
    const auto absLeft=std::filesystem::absolute(left,ec);
    if(ec) return false;
    const auto absRight=std::filesystem::absolute(right,ec);
    if(ec) return false;
    const auto a=absLeft.lexically_normal().wstring();
    const auto b=absRight.lexically_normal().wstring();
    if(CompareStringOrdinal(a.c_str(),-1,b.c_str(),-1,TRUE)==CSTR_EQUAL) return true;
    const bool leftExists=std::filesystem::exists(left,ec);
    if(ec || !leftExists) return false;
    const bool rightExists=std::filesystem::exists(right,ec);
    if(ec || !rightExists) return false;
    const bool eq=std::filesystem::equivalent(left,right,ec);
    return !ec && eq;
}
std::vector<uint64_t> MainFrame::savingPeers(const std::filesystem::path& path) const {
    std::vector<uint64_t> peers;
    for(size_t i=0;i<tabStore_.size();++i)
        if(i!=tabStore_.activeIndex() && sameSaveTarget(path,tabDocument(i).path())) peers.push_back(tabStore_.state(i).id);
    return peers;
}
void MainFrame::notifySaved(const std::vector<uint64_t>& peers) {
    for(const auto id:peers)if(const auto index=tabStore_.find(id))tabStore_.state(*index).savedElsewhere=true;
    tabStore_.state(tabStore_.activeIndex()).savedElsewhere=false;
}
void MainFrame::notifyExternalOutput(const std::filesystem::path& path) {
    if(path.empty()) return;
    for(size_t i=0;i<tabStore_.size();++i)
        if(sameSaveTarget(path,tabDocument(i).path())) tabStore_.state(i).savedElsewhere=true;
}
const ImageDocument& MainFrame::tabDocument(size_t index) const {return tabStore_.document(index);}
std::wstring MainFrame::tabName(size_t index, HDC tabDc, int maxWidth) const {
    const auto& d=tabDocument(index);
    auto name=d.path().empty()?L"未保存の画像":d.path().filename().wstring();
    const auto suffix = std::format(L" [{}]{}", tabStore_.state(index).id,
                                    d.dirty() || d.path().empty() ? L" *" : L"");
    if (tabDc) shortenTabName(tabDc, maxWidth, name, suffix);
    return name + suffix;
}
void MainFrame::stopTabGesture(){cancelZoom();cancelCropDrag();cancelPaint();cancelSelectionGesture();pendingSelection_=selecting_=panning_=false;if(GetCapture()==canvasWindow_)ReleaseCapture();}
void MainFrame::rememberTab(){if(document_&&tabStore_.size()){auto selection=selectionMask();auto& state=tabStore_.state(tabStore_.activeIndex());state.selection=std::move(selection);state.view=view_;state.fit=fitView_;}}
void MainFrame::restoreTab(){
    refresh(true);
    if(document_){auto state=tabStore_.state(tabStore_.activeIndex());setSelection(std::move(state.selection));fitView_=state.fit;if(fitView_)fit();else view_=state.view;refresh();}
}
void MainFrame::switchTab(size_t index){
    if(modalPreviewActive_||!IsWindowEnabled(window_)||index>=tabStore_.size()||index==tabStore_.activeIndex()){syncTabs();return;}
    stopTabGesture();rememberTab();
    tabStore_.select(index);document_=tabStore_.current();restoreTab();SetFocus(canvasWindow_);
}
void MainFrame::syncTabs(){
    if(!tabsWindow_)return;
    const int count=int(tabStore_.size());
    while(TabCtrl_GetItemCount(tabsWindow_)>count)TabCtrl_DeleteItem(tabsWindow_,TabCtrl_GetItemCount(tabsWindow_)-1);
    if (count) {
        const auto dc = GetDC(tabsWindow_);
        struct TabDcGuard {
            HWND window;
            HDC dc;
            HGDIOBJ oldFont;
            ~TabDcGuard() {
                if (dc) {
                    if (oldFont) SelectObject(dc, oldFont);
                    ReleaseDC(window, dc);
                }
            }
        } guard{tabsWindow_, dc, dc ? SelectObject(dc, uiFont_) : nullptr};
        const int maxWidth = MulDiv(TabLabelWidthDip, GetDpiForWindow(window_), 96);
        const int existingCount = TabCtrl_GetItemCount(tabsWindow_);
        for (int i = 0; i < count; ++i) {
            auto name = tabName(size_t(i), dc, maxWidth);
            TCITEMW item{};
            item.mask = TCIF_TEXT;
            item.pszText = name.data();
            if (i < existingCount) TabCtrl_SetItem(tabsWindow_, i, &item);
            else TabCtrl_InsertItem(tabsWindow_, i, &item);
        }
    }
    TabCtrl_SetCurSel(tabsWindow_,count?int(tabStore_.activeIndex()):-1);
    const bool visible=count!=0;
    ShowWindow(tabsWindow_,visible?SW_SHOWNA:SW_HIDE);ShowWindow(tabClose_,visible?SW_SHOWNA:SW_HIDE);ShowWindow(tabList_,visible?SW_SHOWNA:SW_HIDE);
    if(tabsVisible_!=visible){tabsVisible_=visible;layout();if(document_&&fitView_)fit();}
}
void MainFrame::showTabList(){
    if(modalPreviewActive_||!IsWindowEnabled(window_)||!tabStore_.size())return;
    HMENU menu=CreatePopupMenu();if(!menu)throw std::runtime_error("画像一覧を作成できません。");
    struct Guard{HMENU menu;~Guard(){DestroyMenu(menu);}} guard{menu};
    for(size_t i=0;i<tabStore_.size();++i){auto name=tabName(i);for(size_t p=0;(p=name.find(L'&',p))!=std::wstring::npos;p+=2)name.insert(p,1,L'&');AppendMenuW(menu,MF_STRING|(i==tabStore_.activeIndex()?MF_CHECKED:0),UINT_PTR(i+1),name.c_str());}
    RECT r{};GetWindowRect(tabList_,&r);modalPreviewActive_=true;auto chosen=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,r.left,r.bottom,0,window_,nullptr);modalPreviewActive_=false;if(chosen)switchTab(size_t(chosen-1));
}
}
