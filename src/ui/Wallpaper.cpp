#include "UiFont.h"
#include "Wallpaper.h"
#include <shlobj.h>
#include <algorithm>
#include <stdexcept>

namespace aldibas {
namespace {
constexpr wchar_t Prefix[]=L"AldibasWallpaper-";
bool ownedWallpaper(const std::filesystem::path& path,const std::filesystem::path& cache) {
    std::error_code error;
    if(path.empty() || !std::filesystem::equivalent(path.parent_path(),cache,error) || error)return false;
    const auto name=path.filename().wstring();
    if(!name.starts_with(Prefix) || name.size()!=std::size(Prefix)-1+38+4 || name.substr(name.size()-4)!=L".bmp")return false;
    GUID id{};return SUCCEEDED(CLSIDFromString(name.substr(std::size(Prefix)-1,38).c_str(),&id));
}
INT_PTR CALLBACK dialog(HWND h,UINT m,WPARAM w,LPARAM) {
    if(m==WM_COMMAND&&(LOWORD(w)==IDOK||LOWORD(w)==IDCANCEL)){EndDialog(h,LOWORD(w));return TRUE;}
    if(m==WM_CLOSE){EndDialog(h,IDCANCEL);return TRUE;}
    return FALSE;
}
}
PngImage wallpaperImage(WicImageIO& io,const PngImage& image) {
    const auto& src=image.buffer;
    PngImage result{ImageBuffer(src.width,src.height,8),false,{}};
    const int rows=std::max(1,int((4u<<20)/src.stride()));
    for(int top=0;top<src.height;) {
        const int bottom=top+std::min(rows,src.height-top);
        auto tile=io.exportTileSrgb(image,{0,top,src.width,bottom},false);
        auto* start=result.buffer.row(top);
        check(tile->CopyPixels(nullptr,UINT(result.buffer.stride()),UINT(result.buffer.stride()*(bottom-top)),start),"壁紙用の色変換に失敗しました。");
        for(size_t i=0;i<result.buffer.stride()*size_t(bottom-top);i+=4) {
            const unsigned alpha=image.hasAlpha?start[i+3]:255;
            for(int c=0;c<3;++c)start[i+c]=BYTE((unsigned(start[i+c])*alpha+255*(255-alpha)+127)/255);
            start[i+3]=255;
        }
        top=bottom;
    }
    return result;
}
std::filesystem::path setImageWallpaper(WicImageIO& io,const PngImage& image,const std::filesystem::path& cache,const WallpaperTarget& target) {
    if(!target.current||!target.apply)throw std::invalid_argument("壁紙の設定先がありません。");
    const auto previous=target.current();
    std::filesystem::create_directories(cache);
    GUID id{};check(CoCreateGuid(&id),"壁紙のファイル名を作成できません。");
    wchar_t name[40]{};StringFromGUID2(id,name,40);
    const auto path=std::filesystem::absolute(cache)/(std::wstring(Prefix)+name+L".bmp");
    struct Cleanup {std::filesystem::path path;~Cleanup(){if(!path.empty())DeleteFileW(path.c_str());}} cleanup{path};
    io.save(path,wallpaperImage(io,image));
    target.apply(path);
    cleanup.path.clear();
    if(ownedWallpaper(previous,cache))DeleteFileW(previous.c_str());
    return path;
}
void showWallpaper(HWND owner,WicImageIO& io,const PngImage& image) {
    const auto result=appDialogBox(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(221),owner,dialog,0);
    if(result==-1)throw std::runtime_error("壁紙の設定画面を開けません。");
    if(result!=IDOK)return;
    wchar_t folder[MAX_PATH]{};
    check(SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA|CSIDL_FLAG_CREATE,nullptr,SHGFP_TYPE_CURRENT,folder),"壁紙の保存場所を取得できません。");
    WallpaperTarget target{
        []{wchar_t path[MAX_PATH]{};if(!SystemParametersInfoW(SPI_GETDESKWALLPAPER,MAX_PATH,path,0))throw std::runtime_error("現在の壁紙を取得できません。");return std::filesystem::path(path);},
        [](const std::filesystem::path& path){if(!SystemParametersInfoW(SPI_SETDESKWALLPAPER,0,const_cast<wchar_t*>(path.c_str()),SPIF_UPDATEINIFILE|SPIF_SENDCHANGE))throw std::runtime_error("Windowsの壁紙を変更できません。");}
    };
    setImageWallpaper(io,image,std::filesystem::path(folder)/L"Aldibas"/L"Wallpaper",target);
}
}
