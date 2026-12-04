#include "ColorPicker.h"
#include <commdlg.h>
#include <stdexcept>

namespace aldibas {
std::optional<PickerRgb> chooseRgbColor(HWND owner,PickerRgb initial) {
    static thread_local std::array<COLORREF,16> custom=[] {
        std::array<COLORREF,16> palette;
        palette.fill(RGB(255,255,255));
        return palette;
    }();
    auto candidate=custom;
    CHOOSECOLORW color{sizeof(color)};
    color.hwndOwner=owner;
    color.rgbResult=RGB(initial[0],initial[1],initial[2]);
    color.lpCustColors=candidate.data();
    color.Flags=CC_FULLOPEN|CC_RGBINIT;
    if(!ChooseColorW(&color)) {
        if(CommDlgExtendedError()) throw std::runtime_error("色の選択画面を開けません。");
        return {};
    }
    custom=candidate;
    return PickerRgb{GetRValue(color.rgbResult),GetGValue(color.rgbResult),GetBValue(color.rgbResult)};
}
}
