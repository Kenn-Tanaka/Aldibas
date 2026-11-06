#include "UiFont.h"
#include "ImageInfoDialog.h"
#include <format>
#include <stdexcept>
namespace aldibas {
std::wstring imageInformation(const ImageDocument& document) {
    const auto& image=document.image(); const auto& b=image.buffer;
    const auto color=image.icc.empty()?L"RGB（ICCなし。表示ではsRGBとして扱います）":L"RGB（埋め込みICCプロファイルあり）";
    const auto resolution=image.resolution ? std::format(L"横 {:.2f} / 縦 {:.2f}",image.resolution->x,image.resolution->y) : L"指定なし／取得できる情報なし";
    return std::format(L"保存先: {}\r\n状態: {}\r\n\r\n解像度（画素寸法）: {} × {} px\r\n深度: {} bit/成分（{} bitカラー）\r\nアルファチャンネル: {}\r\n色空間: {}\r\nICCデータ: {} bytes\r\n\r\n編集画素のメモリ: {} bytes（{:.2f} MiB）\r\nUndo上限: {} MiB\r\n元に戻す: {} / やり直す: {}\r\n\r\n印刷解像度（dpi）: {}\r\n{}表示倍率や選択範囲に依存しない、編集画像全体の情報です。",
        document.path().empty()?L"未保存の画像":document.path().wstring(),
        document.dirty()?L"変更あり":L"変更なし",b.width,b.height,b.depth,b.depth*3,
        image.hasAlpha?L"あり":L"なし",color,image.icc.size(),b.pixels.size(),double(b.pixels.size())/(1024*1024),
        document.historyLimit()/(1024*1024),document.canUndo()?L"あり":L"なし",document.canRedo()?L"あり":L"なし",resolution,
        image.multiplePages?L"複数ページ・フレームの先頭画像のみを編集中です。\r\n":L"");
}
namespace {
INT_PTR CALLBACK proc(HWND dlg,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_INITDIALOG) {SetDlgItemTextW(dlg,100,reinterpret_cast<const wchar_t*>(l));return TRUE;}
    if(msg==WM_CLOSE || (msg==WM_COMMAND && (LOWORD(w)==IDOK || LOWORD(w)==IDCANCEL))) {EndDialog(dlg,IDCANCEL);return TRUE;}
    return FALSE;
}
}
void showImageInformation(HWND owner,const ImageDocument& document) {
    const auto text=imageInformation(document);
    if(appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(219),owner,proc,reinterpret_cast<LPARAM>(text.c_str()))==-1)
        throw std::runtime_error("画像情報を開けません。");
}
}
