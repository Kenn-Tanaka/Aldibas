#include "MonitorProfile.h"
#include "WicImageIO.h"
#include <fstream>
#include <cstring>
#include <icm.h>

namespace aldibas {
namespace {
MonitorProfile validateMonitorProfile(std::vector<std::uint8_t> data,const std::filesystem::path& path) {
    MonitorProfile result{{},path,MonitorProfileStatus::InvalidProfile};
    try {
        if(data.size()<132 || data.size()>16*1024*1024)return result;
        const auto declared=(std::uint32_t(data[0])<<24)|(std::uint32_t(data[1])<<16)|(std::uint32_t(data[2])<<8)|data[3];
        if(declared!=data.size() || memcmp(data.data()+16,"RGB ",4) || memcmp(data.data()+36,"acsp",4)) return result;
        // Force a real conversion: WIC's color transform is lazy. A syntactically
        // valid header alone does not establish that this output profile works.
        ComPtr<IWICImagingFactory> factory;
        check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)),"モニターICCを確認できません。");
        ComPtr<IWICColorContext> source,target;
        check(factory->CreateColorContext(&source),"sRGBを作成できません。");
        check(source->InitializeFromExifColorSpace(1),"sRGBを設定できません。");
        check(factory->CreateColorContext(&target),"モニターICCを作成できません。");
        check(target->InitializeFromMemory(data.data(),UINT(data.size())),"モニターICCを読み込めません。");
        BYTE pixel[]{64,128,192,255}; ComPtr<IWICBitmap> bitmap;
        check(factory->CreateBitmapFromMemory(1,1,GUID_WICPixelFormat32bppBGRA,4,4,pixel,&bitmap),"ICC確認画像を作成できません。");
        ComPtr<IWICColorTransform> transform;
        check(factory->CreateColorTransformer(&transform),"モニター色変換を作成できません。");
        check(transform->Initialize(bitmap.Get(),source.Get(),target.Get(),GUID_WICPixelFormat32bppBGRA),"モニターICCへ変換できません。");
        check(transform->CopyPixels(nullptr,4,4,pixel),"モニターICCの変換を確認できません。");
        result.icc=std::move(data);result.status=MonitorProfileStatus::Ready;
    } catch(const std::exception&) { /* Unusable output profiles fall back to sRGB. */ }
    return result;
}
MonitorProfile loadProfileName(std::wstring name) {
    const std::filesystem::path path=name;
    if(path.is_absolute())return loadMonitorProfileFile(path);
    // WCS may return an installed profile's basename. Let Windows resolve it;
    // do not assume the color directory or rely on deprecated directory APIs.
    PROFILE file{PROFILE_FILENAME,name.data(),DWORD((name.size()+1)*sizeof(wchar_t))};
    const auto handle=OpenColorProfileW(&file,PROFILE_READ,FILE_SHARE_READ,OPEN_EXISTING);
    if(!handle)return {{},path,MonitorProfileStatus::InvalidProfile};
    struct Guard{HPROFILE handle;~Guard(){CloseColorProfile(handle);}}guard{handle};
    DWORD bytes{};GetColorProfileFromHandle(handle,nullptr,&bytes);
    if(bytes<132 || bytes>16*1024*1024)return {{},path,MonitorProfileStatus::InvalidProfile};
    std::vector<std::uint8_t> data(bytes);
    if(!GetColorProfileFromHandle(handle,data.data(),&bytes))return {{},path,MonitorProfileStatus::InvalidProfile};
    data.resize(bytes);return validateMonitorProfile(std::move(data),path);
}
}
MonitorProfile loadMonitorProfileFile(const std::filesystem::path& path) {
    try {
        std::ifstream input(path,std::ios::binary|std::ios::ate);const auto bytes=input.tellg();
        if(!input || bytes<132 || bytes>16*1024*1024)return {{},path,MonitorProfileStatus::InvalidProfile};
        std::vector<std::uint8_t> data(static_cast<size_t>(bytes));input.seekg(0);
        if(!input.read(reinterpret_cast<char*>(data.data()),bytes))return {{},path,MonitorProfileStatus::InvalidProfile};
        return validateMonitorProfile(std::move(data),path);
    }catch(const std::exception&){return {{},path,MonitorProfileStatus::InvalidProfile};}
}
MonitorProfile loadMonitorProfile(HMONITOR monitor) {
    MONITORINFOEXW info{};info.cbSize=sizeof(info);
    if(!monitor || !GetMonitorInfoW(monitor,&info)) return {{},{},MonitorProfileStatus::Unavailable};
    DISPLAY_DEVICEW device{};device.cb=sizeof(device);
    BOOL perUser{};
    if(EnumDisplayDevicesW(info.szDevice,0,&device,0) && device.DeviceKey[0] &&
       WcsGetUsePerUserProfiles(device.DeviceKey,CLASS_MONITOR,&perUser)) {
        const auto scope=perUser?WCS_PROFILE_MANAGEMENT_SCOPE_CURRENT_USER:WCS_PROFILE_MANAGEMENT_SCOPE_SYSTEM_WIDE;
        DWORD bytes{};
        // CPST_NONE denotes the standard device default. Never ask for an
        // EXTENDED/HDR profile when the OS reports no standard association.
        if(!WcsGetDefaultColorProfileSize(scope,device.DeviceKey,CPT_ICC,CPST_NONE,0,&bytes) || !bytes)return {};
        if(bytes>65536 || bytes%sizeof(wchar_t))return {{},{},MonitorProfileStatus::Unavailable};
        std::wstring name(bytes/sizeof(wchar_t)+1,L'\0');
        if(!WcsGetDefaultColorProfile(scope,device.DeviceKey,CPT_ICC,CPST_NONE,0,bytes,name.data()))return {};
        name.resize(wcsnlen_s(name.c_str(),name.size()));
        if(name.empty())return {};
        return loadProfileName(std::move(name));
    }
    // Some virtual/remote displays do not expose a WCS monitor device. Retain
    // the existing DC query for those, not as a fallback from "no profile".
    auto dc=CreateDCW(L"DISPLAY",info.szDevice,nullptr,nullptr);
    if(!dc) return {{},{},MonitorProfileStatus::Unavailable};
    struct DcGuard {HDC value;~DcGuard(){DeleteDC(value);}} guard{dc};
    DWORD chars{};
    // Do not enumerate the physical/extended profiles when Windows reports no
    // standard profile. Advanced Color manages sRGB output itself in that case.
    GetICMProfileW(dc,&chars,nullptr);
    if(!chars || chars>32768) return {};
    std::wstring path(chars,L'\0');
    if(!GetICMProfileW(dc,&chars,path.data())) return {};
    path.resize(wcsnlen_s(path.c_str(),path.size()));
    if(path.empty()) return {};
    return loadMonitorProfileFile(path);
}
}
