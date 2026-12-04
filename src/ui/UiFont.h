#pragma once
#include <windows.h>
namespace aldibas {
struct UiFontSettings { int family{}, points{9}; bool operator==(const UiFontSettings&) const = default; };
const wchar_t* uiFontFace(int family);
void validateUiFont(const UiFontSettings& settings);
struct UiFontScope {
    explicit UiFontScope(UiFontSettings settings);
    ~UiFontScope();
    UiFontScope(const UiFontScope&)=delete;
    UiFontScope& operator=(const UiFontScope&)=delete;
private: UiFontSettings previous_;
};
HFONT createUiFont(unsigned dpi);
INT_PTR appDialogBox(HINSTANCE instance,LPCWSTR name,HWND owner,DLGPROC proc,LPARAM data);
HWND appCreateDialog(HINSTANCE instance,LPCWSTR name,HWND owner,DLGPROC proc,LPARAM data);
bool editUiFont(HWND owner,UiFontSettings& settings);
void placeImageDialog(HWND dialog,HWND canvas);
}
