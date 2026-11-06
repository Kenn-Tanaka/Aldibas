#include "AppSettings.h"
#include "io/WicImageIO.h"
#include <shlobj.h>
#include <charconv>
#include <fstream>
#include <map>
#include <sstream>
#include <type_traits>

namespace aldibas {
namespace {
template<class F>void fields(AppSettings& s,F f,bool display=true,bool font=true) {
    if(font){f("font.family",s.font.family,0,3);f("font.points",s.font.points,8,16);}
    if(display){f("display.enabled",s.display.enabled,0,1);f("display.red",s.display.gamma[0],10,400);f("display.green",s.display.gamma[1],10,400);f("display.blue",s.display.gamma[2],10,400);}
    auto& p=s.save;
    f("jpeg.quality",p.jpeg.quality,1,100);f("jpeg.sampling",p.jpeg.sampling,0,2);f("jpeg.progressive",p.jpeg.progressive,0,1);
    f("jpeg.red",p.jpeg.background[0],0,255);f("jpeg.green",p.jpeg.background[1],0,255);f("jpeg.blue",p.jpeg.background[2],0,255);
    f("webp.quality",p.webp.quality,0,100);f("webp.method",p.webp.method,0,6);f("webp.lossless",p.webp.lossless,0,1);
    f("tiff.compression",p.tiffCompression,0,2);f("png.interlaced",p.indexed.interlaced,0,1);
    f("indexed.transparency",p.indexed.transparency,0,1);f("indexed.dither",p.indexed.dither,0,2);
    f("history.mib",s.historyMiB,1,65536);f("view.toolbar",s.toolbar,0,1);f("view.status",s.status,0,1);
    f("grid.enabled",s.grid.enabled,0,1);f("grid.x",s.grid.spacingX,1,1000000);f("grid.y",s.grid.spacingY,1,1000000);
    f("grid.red",s.grid.color[0],0,255);f("grid.green",s.grid.color[1],0,255);f("grid.blue",s.grid.color[2],0,255);f("grid.opacity",s.grid.opacity,0,100);
    f("overlay.boundary",s.overlays.selectionBoundary,0,1);f("overlay.pixels",s.overlays.pixelGrid,0,1);
    int mask=int(s.overlays.mask);f("overlay.mask",mask,0,2);s.overlays.mask=MaskView(mask);
    f("paint.red",s.colors.foreground.rgb[0],0,65535);f("paint.green",s.colors.foreground.rgb[1],0,65535);f("paint.blue",s.colors.foreground.rgb[2],0,65535);
    f("background.red",s.colors.background.rgb[0],0,65535);f("background.green",s.colors.background.rgb[1],0,65535);f("background.blue",s.colors.background.rgb[2],0,65535);
    f("brush.width",s.brush.width,1,256);f("brush.opacity",s.brush.opacity,0,100);f("brush.square",s.brush.square,0,1);
    f("brush.accumulate",s.brush.accumulate,0,1);f("brush.density",s.brush.density,1,100);f("fill.tolerance",s.fillTolerance,0,100);
}
[[noreturn]]void invalid(){throw std::runtime_error("設定ファイルの形式・バージョン・値が不正です。");}
}
std::filesystem::path appSettingsPath() {
    wchar_t folder[MAX_PATH]{};
    check(SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,folder),"設定の保存場所を取得できません。");
    return std::filesystem::path(folder)/L"Aldibas"/L"settings.ini";
}
AppSettings loadAppSettings(const std::filesystem::path& path) {
    AppSettings result;
    if(!std::filesystem::exists(path))return result;
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    if(!file)throw std::runtime_error("設定ファイルを開けません。");
    auto length=file.tellg();if(length<0 || length>262144)invalid();
    std::string data(static_cast<size_t>(length),'\0');file.seekg(0);
    if(!file.read(data.data(),std::streamsize(data.size())))throw std::runtime_error("設定ファイルを読み取れません。");
    if(data.starts_with("\xEF\xBB\xBF"))data.erase(0,3);
    std::istringstream input(data);std::map<std::string,std::string> values;
    for(std::string line;std::getline(input,line);) {
        if(!line.empty()&&line.back()=='\r')line.pop_back();
        if(line.empty()||line[0]=='#')continue;
        auto pos=line.find('=');if(pos==std::string::npos||!pos)invalid();
        if(!values.emplace(line.substr(0,pos),line.substr(pos+1)).second)invalid();
    }
    auto integer=[](const std::string& text){int value{};auto parsed=std::from_chars(text.data(),text.data()+text.size(),value);if(parsed.ec!=std::errc{}||parsed.ptr!=text.data()+text.size())invalid();return value;};
    auto version=values.find("version");if(version==values.end())invalid();const int format=integer(version->second);
    if((format!=1&&format!=2&&format!=3&&format!=4)||(format==1&&length>65536))invalid();values.erase(version);
    fields(result,[&](const char* name,auto& value,int low,int high){
        auto it=values.find(name);if(it==values.end())return;
        const auto number=integer(it->second);if(number<low||number>high)invalid();
        value=static_cast<std::remove_reference_t<decltype(value)>>(number);values.erase(it);
    },format>=3,format>=4);
    if(format>=2) {
        auto number=[&](const char* key,int low,int high,int fallback){auto it=values.find(key);if(it==values.end())return fallback;const int v=integer(it->second);if(v<low||v>high)invalid();values.erase(it);return v;};
        result.recent.limit=unsigned(number("recent.limit",0,int(MaxRecentFiles),10));
        const auto count=number("recent.count",0,int(result.recent.limit),0);
        std::vector<std::filesystem::path> paths;
        for(int i=0;i<count;++i){auto it=values.find("recent."+std::to_string(i));if(it==values.end())invalid();paths.push_back(decodeRecentPath(it->second));values.erase(it);}
        for(auto it=paths.rbegin();it!=paths.rend();++it)rememberRecentFile(result.recent,*it);
        if(result.recent.paths.size()!=size_t(count))invalid();
    }
    if(!values.empty())invalid();
    return result;
}
void saveAppSettings(const std::filesystem::path& destination,const AppSettings& settings) {
    auto copy=settings;std::string data="version=4\n";
    fields(copy,[&](const char* name,auto& value,int low,int high){
        const auto number=static_cast<long long>(value);if(number<low||number>high)invalid();
        data+=name;data+='=';data+=std::to_string(number);data+='\n';
    });
    if(copy.recent.limit>MaxRecentFiles||copy.recent.paths.size()>copy.recent.limit)invalid();
    data+="recent.limit="+std::to_string(copy.recent.limit)+"\nrecent.count="+std::to_string(copy.recent.paths.size())+"\n";
    RecentFiles normalized;normalized.limit=copy.recent.limit;
    for(auto it=copy.recent.paths.rbegin();it!=copy.recent.paths.rend();++it){if(!it->is_absolute())invalid();rememberRecentFile(normalized,*it);}
    if(normalized.paths.size()!=copy.recent.paths.size())invalid();
    for(size_t i=0;i<normalized.paths.size();++i)data+="recent."+std::to_string(i)+"="+encodeRecentPath(normalized.paths[i])+"\n";
    if(data.size()>262144)invalid();
    const auto path=std::filesystem::absolute(destination);
    std::filesystem::create_directories(path.parent_path());
    GUID id{};check(CoCreateGuid(&id),"設定の一時名を作成できません。");wchar_t name[40]{};StringFromGUID2(id,name,40);
    struct Temp {std::filesystem::path path;HANDLE handle{INVALID_HANDLE_VALUE};~Temp(){if(handle!=INVALID_HANDLE_VALUE)CloseHandle(handle);if(!path.empty())DeleteFileW(path.c_str());}} temp{path.parent_path()/(std::wstring(name)+L".tmp")};
    temp.handle=CreateFileW(temp.path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(temp.handle==INVALID_HANDLE_VALUE)throw std::runtime_error("設定の一時ファイルを作成できません。");
    DWORD written{};
    if(!WriteFile(temp.handle,data.data(),DWORD(data.size()),&written,nullptr)||written!=data.size()||!FlushFileBuffers(temp.handle))throw std::runtime_error("設定を書き込めません。");
    const auto closed=CloseHandle(temp.handle);temp.handle=INVALID_HANDLE_VALUE;if(!closed)throw std::runtime_error("設定ファイルを閉じられません。");
    if(!MoveFileExW(temp.path.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))throw std::runtime_error("設定ファイルを置き換えられません。");
    temp.path.clear();
}
void applySaveDefaults(ImageDocument& document,const SaveDefaults& settings) {
    const bool png8=document.indexedOptions.png8;
    document.jpegOptions=settings.jpeg;document.webpOptions=settings.webp;document.tiffCompression=settings.tiffCompression;
    document.indexedOptions=settings.indexed;document.indexedOptions.png8=png8;
}
}
