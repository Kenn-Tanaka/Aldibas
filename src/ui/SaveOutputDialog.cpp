#include "SaveOutputDialog.h"
#include "UiFont.h"
#include "app/Resources.h"
#include <format>
#include <stdexcept>

namespace aldibas {
namespace {
struct State {
    const PngImage& image;
    bool tiff;
    int initialDepth;
    int selectedDepth;
};

void updateDescription(HWND dialog, const State& state) {
    const int selected = IsDlgButtonChecked(dialog, 101) == BST_CHECKED ? 8 : 16;
    const int channels = state.image.hasAlpha ? 4 : 3;
    std::wstring message = std::format(L"編集: {} bit/チャンネル\n出力: {} bit/チャンネル・{}チャンネル{}",
        state.image.buffer.depth, selected, channels, state.image.hasAlpha ? L"・アルファ保持" : L"");
    if (selected < state.image.buffer.depth) {
        message += L"\n16bit編集の細かな階調は8bitへ丸められます。編集画像は16bitのままです。";
    } else if (selected > state.image.buffer.depth) {
        message += L"\n8bit画像の元情報は増えません。保存後も編集深度は変わりません。";
    }
    SetDlgItemTextW(dialog, 100, message.c_str());
}

INT_PTR CALLBACK dialogProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    try {
        if (message == WM_INITDIALOG) {
            auto* state = reinterpret_cast<State*>(lParam);
            SetWindowLongPtrW(dialog, DWLP_USER, lParam);
            SetWindowTextW(dialog, state->tiff ? L"TIFF出力設定" : L"PNG出力設定");
            SetDlgItemTextW(dialog, 103, L"16 bit/チャンネル");
            CheckRadioButton(dialog, 101, 103, state->initialDepth == 8 ? 101 : 103);
            updateDescription(dialog, *state);
            return TRUE;
        }
        auto* state = reinterpret_cast<State*>(GetWindowLongPtrW(dialog, DWLP_USER));
        if (!state) return FALSE;
        if (message == WM_COMMAND) {
            const int id = LOWORD(wParam);
            if (id == 101 || id == 103) {
                CheckRadioButton(dialog, 101, 103, id);
                updateDescription(dialog, *state);
                return TRUE;
            }
            if (id == IDOK) {
                state->selectedDepth = IsDlgButtonChecked(dialog, 101) == BST_CHECKED ? 8 : 16;
                EndDialog(dialog, IDOK);
                return TRUE;
            }
            if (id == IDCANCEL) {
                EndDialog(dialog, IDCANCEL);
                return TRUE;
            }
        }
        if (message == WM_CLOSE) {
            EndDialog(dialog, IDCANCEL);
            return TRUE;
        }
    } catch (const std::exception& error) {
        if (message == WM_INITDIALOG) { EndDialog(dialog, -1); return TRUE; }
        wchar_t buffer[512];
        SetDlgItemTextW(dialog, 100, formatExceptionText(error, buffer));
        return TRUE;
    }
    return FALSE;
}
}

int showSaveOutputDialog(HWND owner, const PngImage& image, bool tiff, int& outputDepth) {
    if (image.buffer.depth != 8 && image.buffer.depth != 16)
        throw std::invalid_argument("画像の編集深度が不正です。");
    if (outputDepth != 8 && outputDepth != 16) outputDepth = image.buffer.depth;
    State state{image, tiff, outputDepth, outputDepth};
    const auto result = appDialogBox(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(233), owner,
                                     dialogProc, reinterpret_cast<LPARAM>(&state));
    if (result == IDOK) outputDepth = state.selectedDepth;
    return static_cast<int>(result);
}
}
