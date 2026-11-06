#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <span>

namespace aldibas {
struct LicenseDocument {int resource; std::wstring title,text;};
std::vector<LicenseDocument> loadLicenseDocuments(HMODULE module=GetModuleHandleW(nullptr));
std::wstring licenseText(std::span<const LicenseDocument> documents);
}
