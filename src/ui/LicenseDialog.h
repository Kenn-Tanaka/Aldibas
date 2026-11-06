#pragma once
#include <windows.h>
#include <functional>
#include <string_view>

namespace aldibas {
using LicenseCopyHandler=std::function<void(HWND,std::wstring_view)>;
void showLicenseDialog(HWND owner,LicenseCopyHandler copy={});
}
